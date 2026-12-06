// JSRF: so uma thread do jogo roda por vez, como no Xbox original, que tem um nucleo. O CRI ADX protege suas estruturas
// com SuspendThread e prioridades (ADXM_Lock, 0x13B0E0), o que nao protege nada com threads rodando em paralelo: erro
// ADXT -2 e congelamento intermitentes (2026-11-04). Mesma solucao do Unleashed (xbox_guest_lock em kernel_bridge.c):
// bloqueio unico, fila em ordem de chegada e fatia de 4 ms. A troca acontece em esperas do kernel, chamadas indiretas e
// saltos para tras do codigo gerado (X86_BACKEDGE). Quem pede SuspendThread agora para mesmo: a thread alvo so volta a
// rodar quando pega o bloqueio, e e ai que o pedido e cumprido.
#include "kernel/kernel.h"

#include <deque>

#include "core/log.h"
#include "cpu/x86_ops.h"
#include "host.h"

volatile long g_guest_preempt = 0;
// xdk/d3d8.cpp: game:\ab_test.txt switches the title's spin with the other optimizations, game:\otim_off.txt turns it off
extern bool g_perf_opt;

namespace kernel {
volatile uint32_t g_guest_owner = 0;  // MC3

namespace {

const int64_t kSliceNs = 4000000;
// MC3 test (X-08): game:\nopreempt.txt never asks the holder to yield at a back edge
const bool kNoPreempt = GetFileAttributesA("game:\\nopreempt.txt") != DWORD(-1);

CRITICAL_SECTION* Cs() {
    static CRITICAL_SECTION cs;
    static volatile long state = 0;
    if (InterlockedCompareExchange(&state, 1, 0) == 0) {
        InitializeCriticalSection(&cs);
        state = 2;
    }
    while (state != 2) Sleep(0);
    return &cs;
}

bool g_busy = false;
volatile int g_owner_priority = 8;  // MC3: of the thread holding the guest lock
std::deque<HANDLE>* g_queue = NULL;
volatile int64_t g_handed = 0;
__declspec(thread) HANDLE t_event = NULL;
__declspec(thread) bool t_held = false;
__declspec(thread) int64_t t_wait_ns = 0;
// JSRF: a thread do jogo tem um nucleo so dela (render_thread.cpp). Dormir no evento e ser acordada pelo sistema custava cada
// troca de vez com as threads do CRI: no console, 12 a 20% do tempo dela na corrida de Dogenzaka (console_boot15). Ela espera
// a vez girando por ate 2 ms antes de dormir. As outras threads seguem dormindo, porque dividem o nucleo 0 com o audio.
__declspec(thread) bool t_spin = false;
// MC3 (2026-12-06): the turns, for the log (GuestLockStats): the waits of a thread and how many ended in its spin, and
// the hand overs with the time from Give's signal to the next holder having the lock
__declspec(thread) uint32_t t_waits = 0, t_spun = 0;
volatile uint32_t g_handovers = 0;
volatile int64_t g_handover_ns = 0;
// MC3 (2026-12-06): the event Give signalled last, for the title's spin: it reads this word instead of asking the kernel
// on every round (the spin shares its core with hardware thread 3, below)
volatile HANDLE g_handoff_to = NULL;

// MC3 (2026-12-06), console log of 2026-12-06 09:41: in a race the title waited 5 to 18 ms a frame for the guest lock and
// a hand over took 85 to 374 us, against 6 to 24 us with few sounds playing: the other threads that run the title's
// code were on hardware threads 0 and 1 (host::Spawn), where XAudio2 and the runtime's mixer run (hardware thread 1),
// and a woken one waited for the mixer. Only one of them runs at a time (this lock), so they all fit on hardware
// thread 3, idle beside the title's thread (2), whose spin yields its issue slots (YieldProcessor). Each thread moves
// itself when it takes the lock; with g_perf_opt off they go back to 0 and 1 (game:\ab_test.txt measures it).
__declspec(thread) int t_core = -1;  // hardware thread this thread put itself on (-1: where host::Spawn did)
__declspec(thread) int t_home = -1;  // the one it goes back to
volatile long g_home_next = 0;
void PlaceSelf() {
    if (t_spin) return;  // the title's own core (gpu/render_thread.cpp)
    // MC3 (2026-12-06, second console log): on hardware thread 3 the wait fell from 8.3 to 1.8 ms a frame but the frame
    // did not get shorter (-11% at 1000 draws, +6% at 1600): sharing the title's core cost what the wake ups gave back.
    // Hardware thread 5 shares the renderer's core, and the title never waits for the renderer
    const int want = g_perf_opt ? 5 : (t_home >= 0 ? t_home : -1);
    if (want < 0 || want == t_core) return;
    if (t_home < 0) t_home = int(InterlockedIncrement(&g_home_next) & 1);
    XSetThreadProcessor(GetCurrentThread(), DWORD(want));
    t_core = want;
}

void Take() {
    if (!t_event) t_event = CreateEvent(NULL, FALSE, FALSE, NULL);
    CRITICAL_SECTION* cs = Cs();
    EnterCriticalSection(cs);
    if (!g_queue) g_queue = new std::deque<HANDLE>();
    Thread* me = Current();
    if (!g_busy) {
        g_busy = true;
        g_handed = host::NowNs();
        LeaveCriticalSection(cs);
    } else {
        g_queue->push_back(t_event);
        LeaveCriticalSection(cs);
        if (me) me->lock_wait = 1;
        int64_t t0 = host::NowNs();
        bool got = false;
        // MC3 (2026-12-06): the title's thread spins too (GuestSpinHere, gpu/render_thread.cpp), as JSRF-22; it never
        // did here. Off with g_perf_opt, so the console A/B measures it
        if (t_spin && g_perf_opt) {
            while (host::NowNs() - t0 < 2000000) {
                // the kernel only once Give named this thread's event (it sets the word before signalling)
                if (g_handoff_to == t_event && WaitForSingleObject(t_event, 0) == WAIT_OBJECT_0) {
                    got = true;
                    break;
                }
                for (int k = 0; k < 8; k++) YieldProcessor();
            }
        }
        // MC3 (2026-11-11): like the console's scheduler, a waiting thread cuts the holder's slice only at the same or a
        // higher priority. The title takes no lock in its heap and vectors while loading and counts on that: cut at
        // every 4 ms by lower priority threads, its loader corrupted a vector and copied over the XBE image (X-08). A
        // thread waiting 50 ms still gets its turn, as the NT kernel's boost of starved threads does.
        const int my_priority = me ? me->eff_priority : 8;
        if (!got)
            while (WaitForSingleObject(t_event, 4) == WAIT_TIMEOUT) {
                int64_t held = host::NowNs() - g_handed;
                if (!kNoPreempt && held >= kSliceNs && (my_priority >= g_owner_priority || held >= 50000000)) g_guest_preempt = 1;
            }
        const int64_t t1 = host::NowNs();
        t_wait_ns += t1 - t0;
        t_waits++;
        if (got) t_spun++;
        g_handover_ns += t1 - g_handed;  // this thread holds the lock now: no other writer
        if (me) me->lock_wait = 0;
    }
    t_held = true;
    g_guest_owner = me ? me->id : 0xFFFFFFFF;
    g_owner_priority = me ? me->eff_priority : 8;
    PlaceSelf();
}

}  // namespace

uint32_t g_tls_index_addr = 0;
static uint32_t g_tls_index_value = 0;
void GuardTlsIndex(const char* where) {
    if (!g_tls_index_addr) return;
    uint32_t now = R32(g_tls_index_addr);
    if (!g_tls_index_value) {  // the XAPI entry sets it once, a small negative number of dwords below StackBase
        if (int32_t(now) < 0 && int32_t(now) > -4096) g_tls_index_value = now;
        return;
    }
    if (now == g_tls_index_value) return;
    static long told = 0;
    if (told < 8) {
        told++;
        Thread* me = Current();
        LOGW("x08: TLS index at %08X was %08X, put back to %08X (%s, thread %X, esp %08X)", g_tls_index_addr, now,
             g_tls_index_value, where, me ? me->id : 0, me && me->ctx ? me->ctx->esp : 0);
        if (me && me->ctx && told == 1) LogGuestStack(*me->ctx, 32);
    }
    W32(g_tls_index_addr, g_tls_index_value);
}

namespace {

void Give() {
    GuardTlsIndex("lock hand over");
    t_held = false;
    g_guest_owner = 0;
    CRITICAL_SECTION* cs = Cs();
    EnterCriticalSection(cs);
    g_guest_preempt = 0;
    if (g_queue->empty()) {
        g_busy = false;
    } else {
        HANDLE next = g_queue->front();
        g_queue->pop_front();
        g_handed = host::NowNs();
        g_handovers++;
        g_handoff_to = next;
        ::SetEvent(next);
    }
    LeaveCriticalSection(cs);
}

}  // namespace

bool GuestHeld() { return t_held; }
void GuestSpinHere() { t_spin = true; }
int64_t GuestWaitNs() {
    int64_t v = t_wait_ns;
    t_wait_ns = 0;
    return v;
}
// MC3 (2026-12-06): running totals, for readers that keep their own last values (the A/B line and the 5 s statistics,
// both on the title's thread): the calling thread's wait for the lock, its waits and spun waits, and all hand overs
void GuestLockStats(GuestLockTotals& out) {
    out.spinner = t_spin;  // the title's thread (the others' waits are not the title's)
    out.wait_ns = t_wait_ns;
    out.waits = t_waits;
    out.spun = t_spun;
    out.handovers = g_handovers;
    out.handover_ns = g_handover_ns;
}

void GuestAcquire() {
    if (t_held) return;
    for (;;) {
        Take();
        Thread* t = Current();
        if (!t || t->suspend.load() <= 0) return;
        Give();
        std::unique_lock<std::mutex> lock(t->apc_lock);
        while (t->suspend.load() > 0) t->resume_cv.wait(lock);
    }
}

void GuestRelease() {
    if (t_held) Give();
}

// MC3 X-08 (2026-11-11): a back edge does not hand the guest lock over while this thread is inside code that must
// run as one piece (the title's heap, which takes no lock while loading: preempted halfway, its free list was left
// inconsistent, the next allocation returned null, and a vector copy from address 0 ran over the XBE image)
__declspec(thread) int t_no_yield = 0;
void NoYieldEnter() { t_no_yield++; }
void NoYieldLeave() { t_no_yield--; }

// MC3 X-08 (2026-11-11): on the console a thread that signals an object a higher priority thread waits on loses the
// processor right there, inside the kernel call. Here the woken thread only asked for the guest lock and took it at
// the signaller's next back edge, ~4 ms later and anywhere: the MC3 loader (priority 15) then ran in the middle of
// the main thread's (8) next vector update, which takes no lock. After a signal, a higher priority thread that was
// waiting gets the lock before the signaller goes on (it has 0.5 ms to wake up on the host).
void YieldAfterSignal(uint32_t guest) {
    if (!t_held || t_no_yield || !guest) return;
    Thread* me = Current();
    if (!me) return;
    // only threads that were waiting on the object just signalled (first object of their wait)
    std::vector<ThreadRef> ts = Threads(), higher;
    for (size_t i = 0; i < ts.size(); i++)
        if (ts[i].get() != me && ts[i]->eff_priority > me->eff_priority && ts[i]->wait_guest == guest &&
            (ts[i]->wait_count || ts[i]->lock_wait))
            higher.push_back(ts[i]);
    if (higher.empty()) return;
    int64_t t0 = host::NowNs();
    do {
        for (size_t i = 0; i < higher.size(); i++)
            if (higher[i]->lock_wait) {
                Give();
                GuestAcquire();
                return;
            }
        YieldProcessor();
    } while (host::NowNs() - t0 < 500000);
}

// MC3 X-19 (2026-11-11): on the Xbox a thread at DISPATCH_LEVEL or above is never switched out. XACT and DirectSound
// raise the IRQL (KfRaiseIrql, KeRaiseIrqlToDpcLevel) as their lock between the title's thread and the XACT worker;
// the runtime only kept the number, and a back edge handed the guest lock over inside such a region. The other
// thread then changed the same sound engine data (the console restarted 2 to 4 s after the title's music or a
// movie's sound started, with or without sound output). A raised thread keeps the lock; KfLowerIrql yields.
volatile long g_raised_keeps = 0;  // switches put off at a raised IRQL, for the log pulse
bool GuestRaised() {
    Thread* me = Current();
    return me && me->kpcr && G8(me->kpcr + 0x24) >= 2;
}

void GuestYield() {
    if (!t_held || t_no_yield) return;
    if (GuestRaised()) {
        Thread* me = Current();
        g_raised_keeps++;
        LOG_FIRST(8, "guestlock: thread %X at IRQL %u keeps the guest lock (last icall %08X, kernel %u)", me->id,
                  unsigned(G8(me->kpcr + 0x24)), me->ctx ? me->ctx->last_icall : 0,
                  me->ctx ? me->ctx->last_kernel & 0x7FFFFFFF : 0);
        return;
    }
    Give();
    GuestAcquire();
}

}  // namespace kernel

extern "C" void x86_guest_yield() { kernel::GuestYield(); }
// MC3 (2026-11-13), the loop profiler (cpu/x86_ops.h X86_BACKEDGE): the host address a back edge was taken from, by
// thread, in a ring main360 drains every 10 s. The address is in the generated function holding the loop (bre360.map).
extern "C" volatile long g_prof_req = 0;
extern "C" volatile long g_prof_pos = 0;
extern "C" volatile uint32_t g_prof_ring[2 * 65536] = {0};
extern "C" void* _ReturnAddress(void);
#pragma intrinsic(_ReturnAddress)
extern "C" __declspec(noinline) void x86_prof_hit(const char* func) {
    if (InterlockedExchange(&g_prof_req, 0) == 0) return;
    const long i = (InterlockedIncrement(&g_prof_pos) - 1) & 65535;
    g_prof_ring[2 * i] = uint32_t(uintptr_t(func));  // the generated function's name (a string in .rdata)
    g_prof_ring[2 * i + 1] = GetCurrentThreadId();
}

