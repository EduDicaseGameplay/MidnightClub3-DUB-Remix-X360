#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <unordered_set>
#include <vector>

#include "core/log.h"
#include "cpu/x86_ops.h"
#include "kernel/kernel.h"
#include "host.h"


namespace {

std::vector<X86Func*> g_table;  // one slot per code byte
std::vector<bool> g_continuation;
uint32_t g_lo = 0, g_hi = 0;

struct Export {
    const char* name;
    kernel::KernelFn fn;
    uint32_t data;
};
Export g_exports[400];

}  // namespace

// synthetic guest addresses for kernel functions reached through a pointer
const uint32_t kKernelThunkBase = 0xFE000000;

namespace dispatch {

void Init() {
    g_lo = X86CodeBase;
    g_hi = X86CodeEnd;
    g_table.assign(g_hi - g_lo, nullptr);
    size_t n = 0;
    for (const X86FuncMapping* m = X86FuncMappings; m->host; m++, n++)
        if (m->guest >= g_lo && m->guest < g_hi) g_table[m->guest - g_lo] = m->host;
    g_continuation.assign(g_hi - g_lo, false);
    for (const uint32_t* c = X86Continuations; *c; c++)
        if (*c >= g_lo && *c < g_hi) g_continuation[*c - g_lo] = true;
    LOGI("dispatch: %u functions over %08X..%08X", n, g_lo, g_hi);
}

X86Func* Find(uint32_t guest) {
    if (guest >= g_lo && guest < g_hi) return g_table[guest - g_lo];
    return nullptr;
}

// host code the guest may call through a pointer gets an address in this range
const uint32_t kHostThunkBase = 0xFD000000;
static std::vector<X86Func*> g_host_thunks;
static std::mutex g_host_lock;

uint32_t HostThunk(X86Func* fn) {
    std::lock_guard<std::mutex> lock(g_host_lock);
    for (size_t i = 0; i < g_host_thunks.size(); i++)
        if (g_host_thunks[i] == fn) return kHostThunkBase + uint32_t(i) * 4;
    g_host_thunks.push_back(fn);
    return kHostThunkBase + uint32_t(g_host_thunks.size() - 1) * 4;
}

uint32_t KernelThunkAddress(uint32_t ordinal) { return kKernelThunkBase + ordinal * 4; }

}  // namespace dispatch

// JSRF, diagnostico: ultimas chamadas indiretas de cada thread, para quem achar um esp fora da pilha (main360.cpp)
namespace kernel {
static uint32_t g_recent[64][16], g_recent_esp[64][16];
static volatile uint32_t g_recent_n[64];
void LogRecentCalls(uint32_t id) {
    uint32_t s = (id >> 2) & 63, n = g_recent_n[s];
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t k = (n - 16 + i) & 15;
        LOGE("pilha:   recente %08X esp %08X", g_recent[s][k], g_recent_esp[s][k]);
    }
}
}  // namespace kernel
static inline void NoteCall(X86Context& ctx, uint32_t target) {
    kernel::Thread* me = kernel::Current();
    if (!me) return;
    uint32_t s = (me->id >> 2) & 63, n = kernel::g_recent_n[s];
    kernel::g_recent[s][n & 15] = target;
    kernel::g_recent_esp[s][n & 15] = ctx.esp;
    kernel::g_recent_n[s] = n + 1;
}

// JSRF, diagnostico: funcao cujo esp andou demais desde a entrada
extern "C" void x86_esp_jump(const char* fn, uint32_t esp0, uint32_t esp, uint32_t ebp) {
    static volatile long told = 0;
    if (told >= 8) return;
    told++;
    LOGE("pilha: %s entrou com esp %08X e esta com %08X, ebp %08X", fn, esp0, esp, ebp);
}

// JSRF: o jogo e C++ e usa muita funcao virtual. Cada uma consultava g_continuation e g_table, tabelas de varios MB com uma
// posicao por byte de codigo, com falta de cache quase sempre. Agora passa antes por 4096 pares endereco/funcao, em 64 bits para
// uma thread nunca ler metade de um par escrito por outra.
__declspec(align(128)) static volatile uint64_t g_icall_cache[4096];

void x86_icall(X86Context& ctx, uint8_t* base, uint32_t target) {
    if (g_guest_preempt) kernel::GuestYield();
    volatile uint64_t& slot = g_icall_cache[(target ^ (target >> 12)) & 4095];
    uint64_t e = slot;
    // MC3: an empty slot (0) matched target 0 and called a null pointer (jmp far 0x0008:x lifted as icall 0)
    if (uint32_t(e >> 32) == target && uint32_t(e)) {
        ctx.last_icall = target;  // MC3 rodada 13: the profiler names the function a sample is in by it (main360.cpp)
        reinterpret_cast<X86Func*>(uintptr_t(uint32_t(e)))(ctx, base);
        return;
    }
    ctx.last_icall = target;
    if (target >= g_lo && target < g_hi && g_continuation[target - g_lo]) { X86Resume r = {target, ctx.esp}; throw r; }
    if (X86Func* f = dispatch::Find(target)) {
        slot = uint64_t(target) << 32 | uint32_t(uintptr_t(f));
        f(ctx, base);
        return;
    }
    if (target >= kKernelThunkBase && target < kKernelThunkBase + 400 * 4) {
        x86_kernel(ctx, base, (target - kKernelThunkBase) / 4);
        return;
    }
    if (target >= dispatch::kHostThunkBase) {
        size_t i = (target - dispatch::kHostThunkBase) / 4;
        X86Func* f = nullptr;
        {
            std::lock_guard<std::mutex> lock(dispatch::g_host_lock);
            if (i < dispatch::g_host_thunks.size()) f = dispatch::g_host_thunks[i];
        }
        if (f) {
            f(ctx, base);
            return;
        }
    }
    uint32_t ret = kernel::R32(ctx.esp);
    LOGE("indirect call to %08X has no recompiled function (return address %08X, esp %08X)", target, ret, ctx.esp);
    LOGE("add 0x%X to [functions] in the image's config/*.toml and rebuild", target);
    x86_trap(ctx, ret, "indirect call to unknown code");
}

void x86_resume(X86Context& ctx, uint8_t* base, const X86Resume& r) {
    ctx.esp = r.esp;
    dispatch::Find(r.target)(ctx, base);
}

extern uint64_t g_kernel_ticks[400];
extern uint32_t g_kernel_calls[400];
static volatile long g_watch_armed = 1;  // MC3 diagnostic (X86_FUNC_ENTER builds only)
void x86_kernel(X86Context& ctx, uint8_t* base, uint32_t ordinal) {
    if (ordinal < 400 && g_exports[ordinal].fn) {
        kernel::GuardTlsIndex("kernel call");  // MC3 X-08
        ctx.last_kernel = ordinal | 0x80000000u;  // MC3: shown by the profiler
        ctx.kernel_calls++;
        uint64_t t0 = __mftb();  // MC3 (2026-11-12): hle::ProfReport (xdk/hle_prof.cpp)
        g_exports[ordinal].fn(ctx, base);
        g_kernel_ticks[ordinal] += __mftb() - t0;
        g_kernel_calls[ordinal]++;
        ctx.last_kernel = ordinal;
        return;
    }
    LOGE("kernel export %u (%s) is not implemented, return address %08X", ordinal, kernel::ExportName(ordinal),
         kernel::R32(ctx.esp));
    x86_trap(ctx, kernel::R32(ctx.esp), "unimplemented kernel export");
}

namespace kernel {

void RegisterExport(uint32_t ordinal, const char* name, KernelFn fn) {
    g_exports[ordinal].name = name;
    g_exports[ordinal].fn = fn;
}

static uint32_t g_kdata_next = mem::kKernelDataBase + 0x1000;

uint32_t RegisterData(uint32_t ordinal, const char* name, uint32_t size) {
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    if (g_exports[ordinal].data) return g_exports[ordinal].data;
    uint32_t a = (g_kdata_next + 15) & ~15u;
    g_kdata_next = a + ((size + 15) & ~15u);
    g_exports[ordinal].name = name;
    g_exports[ordinal].data = a;
    return a;
}

uint32_t DataAddress(uint32_t ordinal) { return ordinal < 400 ? g_exports[ordinal].data : 0; }
const char* ExportName(uint32_t ordinal) { return ordinal < 400 && g_exports[ordinal].name ? g_exports[ordinal].name : OrdinalName(ordinal); }
bool HasExport(uint32_t ordinal) { return ordinal < 400 && (g_exports[ordinal].fn || g_exports[ordinal].data); }

uint32_t CallGuest(X86Context& ctx, uint32_t fn, const uint32_t* args, size_t count) {
    // the D3D and DirectSound hooks call this several times a draw: no heap, only the registers put back are kept
    struct Saved {
        uint32_t eax, ecx, edx, ebx, esi, edi, ebp;
    } saved = {ctx.eax, ctx.ecx, ctx.edx, ctx.ebx, ctx.esi, ctx.edi, ctx.ebp};
    uint32_t esp = ctx.esp;
    const bool took = !GuestHeld();  // entrada vinda do host: thread nova, DPC, callback
    if (took) GuestAcquire();
    for (const uint32_t* p = args + count; p != args;) {
        ctx.esp -= 4;
        W32(ctx.esp, *--p);
    }
    ctx.esp -= 4;
    W32(ctx.esp, 0xFFFFFFF0u);  // never used as a target, calls return through the host stack
    x86_icall(ctx, g_base, fn);
    uint32_t result = ctx.eax;
    ctx.eax = saved.eax;
    ctx.ecx = saved.ecx;
    ctx.edx = saved.edx;
    ctx.ebx = saved.ebx;
    ctx.esi = saved.esi;
    ctx.edi = saved.edi;
    ctx.ebp = saved.ebp;
    ctx.esp = esp;
    if (took) GuestRelease();
    return result;
}

}  // namespace kernel

namespace kernel {
// return addresses found on the guest stack, the cheapest way to place a guest event
void LogGuestStack(X86Context& ctx, int words) {
    LOGE("  eax %08X ecx %08X edx %08X ebx %08X esp %08X ebp %08X esi %08X edi %08X", ctx.eax, ctx.ecx, ctx.edx, ctx.ebx,
         ctx.esp, ctx.ebp, ctx.esi, ctx.edi);
    for (int i = 0; i < words; i++) {
        uint32_t a = ctx.esp + uint32_t(i) * 4;
        if (!mem::IsCommitted(a)) break;
        uint32_t v = R32(a);
        if (v >= X86CodeBase && v < X86CodeEnd) LOGE("  [esp+%03X] %08X", i * 4, v);
    }
}
}  // namespace kernel

void x86_trap(X86Context& ctx, uint32_t va, const char* what) {
    LOGE("guest trap at %08X: %s", va, what);
    kernel::LogGuestStack(ctx, 64);
    logx::Flush();
    // JSRF: __debugbreak e abort reiniciam o console. Voltar ao painel, com o log ja gravado.
    kernel::Shutdown(2);
    for (;;) {}
}

uint32_t x86_trace(X86Context& ctx, uint32_t va, uint32_t ret) {
    using kernel::R32;
    if (!ret) {
        ret = R32(ctx.esp);
        LOGI("trace %08X from %08X (%08X, %08X, %08X, %08X) ecx %08X", va, ret, R32(ctx.esp + 4), R32(ctx.esp + 8),
             R32(ctx.esp + 12), R32(ctx.esp + 16), ctx.ecx);
    } else {
        LOGI("trace %08X returned %08X to %08X", va, ctx.eax, ret);
    }
    return ret;
}

void x86_priv(X86Context& ctx, uint32_t va, const char* what) {
    static std::mutex m;
    static std::unordered_set<uint32_t> seen;
    std::lock_guard<std::mutex> lock(m);
    if (seen.insert(va).second) LOGW("privileged instruction %s at %08X ignored", what, va);
    (void)ctx;
}

// the guest measured time against a 733.33 MHz time stamp counter
uint64_t x86_rdtsc() {
    static const int64_t start = host::NowNs();
    int64_t ns = host::NowNs() - start;
    uint64_t sec = uint64_t(ns) / 1000000000ull, rem = uint64_t(ns) % 1000000000ull;
    return sec * 733333333ull + rem * 733333333ull / 1000000000ull;
}

void x86_cpuid(X86Context& ctx) {
    switch (ctx.eax) {
        case 0:
            ctx.eax = 2;
            ctx.ebx = 0x756E6547;  // GenuineIntel
            ctx.edx = 0x49656E69;
            ctx.ecx = 0x6C65746E;
            break;
        case 1:
            ctx.eax = 0x0000068A;  // family 6 model 8, Pentium III Coppermine
            ctx.ebx = 0;
            ctx.ecx = 0;
            ctx.edx = 0x0383F9FF;  // fpu tsc cx8 cmov mmx fxsr sse
            break;
        default:
            ctx.eax = ctx.ebx = ctx.ecx = ctx.edx = 0;
            break;
    }
}

// MC3 diagnostic (2026-11-11): first change of the watched guest word, with the function being entered (its caller
// changed the word since the previous function entry, or this function's caller did)
extern "C" volatile uint32_t g_watch_addr = 0, g_watch_value = 0xFFFFFFDB;  // 0x4CB678 to arm
extern "C" void x86_watch_hit(X86Context& ctx, uint32_t func) {
    if (!g_watch_armed) return;
    static volatile long once = 0;
    if (InterlockedExchange(&once, 1)) return;
    LOGW("watch: [%08X] became %08X entering %08X (previous func %08X), esp %08X, stack %08X %08X %08X %08X", g_watch_addr,
         kernel::R32(g_watch_addr), func, ctx.last_func, ctx.esp, kernel::R32(ctx.esp), kernel::R32(ctx.esp + 4),
         kernel::R32(ctx.esp + 8), kernel::R32(ctx.esp + 12));
    g_watch_addr = 0;
}

// MC3 rodada 15 (2026-12-13): game:\stoscheck.txt (set at boot by xdk/d3d8.cpp): every fast rep stos (cpu/x86_ops.h)
// read back word by word as the old path's loads see them
bool g_stos_check = false;
void x86_stos_check(uint8_t* base, uint32_t at, uint32_t n, uint32_t w, uint32_t v) {
    static uint32_t calls = 0, bad = 0;
    static uint64_t words = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t got = w == 4 ? uint32_t(X86_MEM32(at + i * 4)) : uint32_t(uint16_t(X86_MEM16(at + i * 2)));
        if (got != v) {
            if (++bad <= 8) LOGE("stos check: rep stos%c at %08X word %u of %u is %08X, not %08X", w == 4 ? 'd' : 'w', at, i, n, got, v);
            break;
        }
    }
    words += n;
    if ((++calls & 0x3FFFF) == 0)
        LOGI("stos check: %u fast rep stos, %llu words, %u differ", calls, (unsigned long long)words, bad);
}
