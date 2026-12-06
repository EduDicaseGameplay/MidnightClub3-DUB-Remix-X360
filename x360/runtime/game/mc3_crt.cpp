// MC3 (2026-11-30): small routines of the title's that its main thread calls all the time, in host code with the same
// results.
//
// Xenia profile of a race by function (the sampler's "pfunc:" lines, logs\xenia\20261130_043435_perfil_funcoes2): the
// main thread spent 8.6% of its samples in _stricmp (0x2DB20D), all of it from one caller, a lookup of a name in a
// linked list (0x64C90, 3.6% more) that 0x64DC0 runs on its own list and then on two global ones; and 1.1% in _ftol2
// (0x2DAE60), the C runtime's float to integer conversion.
//
// Each is done word for word as the recompiled body does it, registers included (eax, ecx and the x87 stack as the
// x86 code leaves them; the scratch it writes below the stack pointer is not written). With game:\crtcheck.txt the
// host result is worked out, then the recompiled body runs as before and the two are compared ("crt:" in the log).
// Off with the other optimizations (game:\otim_off.txt, and every other 10 s with game:\ab_test.txt: xdk/d3d8.cpp).
#include <stdio.h>
#include <string.h>

#include "cpu/x86_ops.h"
#include "core/log.h"
#include "kernel/kernel.h"

extern bool g_perf_opt;

// no product fused into a sum (vmaddfp rounds once): the x86 code and the recompiled body round after every multiply
// and every add. Without this the compiler fused two of the vector x matrix sums and their last bits differed (Xenia,
// game:\crtcheck.txt, 2026-11-30: half of the calls)
#pragma fp_contract(off)

extern "C" void __imp__sub_002DB20D(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00064C90(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_002DAE60(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0008B5F0(X86Context& ctx, uint8_t* base);

namespace {

bool CrtCheck() {
    static const bool on = GetFileAttributesA("game:\\crtcheck.txt") != DWORD(-1);
    return on;
}
enum { kStricmp, kLookup, kFtol, kVecMat, kKinds };
const char* const kNames[kKinds] = {"_stricmp", "lookup 0x64C90", "_ftol2", "vector x matrix 0x8B5F0"};
uint32_t g_checked[kKinds], g_differ[kKinds];
void Checked(int kind, bool same) {
    g_checked[kind]++;
    if (!same) g_differ[kind]++;
    if ((g_checked[kind] & 0xFFFF) == 0 || (!same && g_differ[kind] <= 16))
        LOGI("crt: %s: %u compared with the game's code, %u differ", kNames[kind], g_checked[kind], g_differ[kind]);
}

// The C locale's path of _stricmp (0x2DB20D jumps to 0x2DEA80 while [0x55C2D8] is 0): bytes of s2 and s1 compared;
// where they differ each is folded A-Z to a-z (sub 0x41, cmp 0x1A, sbb cl, and cl 0x20) and compared again. The
// result is -1, 0 or 1 (movsx of sbb al,al / sbb al,0xFF). cl keeps the last fold's 0x20 or 0, the rest of ecx stays.
inline int32_t StricmpC(uint32_t s1, uint32_t s2, uint32_t& ecx) {
    const uint8_t* a = static_cast<const uint8_t*>(kernel::HostPtr(s1));
    const uint8_t* b = static_cast<const uint8_t*>(kernel::HostPtr(s2));
    for (;;) {
        const uint8_t c2 = *b++, c1 = *a++;
        if (c1 == c2) {
            if (!c2) return 0;
            continue;
        }
        const uint8_t l2 = uint8_t(c2 + (uint8_t(c2 - 0x41) < 0x1A ? 0x20 : 0));
        const uint8_t cl = uint8_t(c1 - 0x41) < 0x1A ? 0x20 : 0;
        const uint8_t l1 = uint8_t(c1 + cl);
        ecx = (ecx & 0xFFFFFF00u) | cl;
        if (l1 == l2) continue;
        return l1 < l2 ? -1 : 1;
    }
}

bool CLocale() { return kernel::R32(0x55C2D8) == 0; }

// game:\crtmask.txt: a hexadecimal mask of the routines done here (1 _stricmp, 2 lookup, 4 _ftol2, 8 vector x matrix;
// all by default), to tell one from another when something differs
uint32_t Mask() {
    static uint32_t mask = 0xFFFFFFFFu;
    static bool read = false;
    if (!read) {
        read = true;
        if (FILE* f = fopen("game:\\crtmask.txt", "rb")) {
            unsigned m = 0;
            if (fscanf(f, "%x", &m) == 1) mask = m;
            fclose(f);
        }
        LOGI("crt: host routines mask %X (1 _stricmp, 2 lookup, 4 _ftol2, 8 vector x matrix)", mask);
    }
    return mask;
}
inline bool On(uint32_t bit) { return g_perf_opt && (Mask() & bit); }

}  // namespace

// _stricmp(s1, s2), cdecl
X86_FUNC(sub_002DB20D) {
    const bool check = CrtCheck();
    if ((!On(1) && !check) || !CLocale()) {
        __imp__sub_002DB20D(ctx, base);
        return;
    }
    const uint32_t s1 = kernel::R32(ctx.esp + 4), s2 = kernel::R32(ctx.esp + 8);
    uint32_t ecx = ctx.ecx;
    const uint32_t eax = uint32_t(StricmpC(s1, s2, ecx));
    if (check) {
        const uint32_t esp = ctx.esp;
        __imp__sub_002DB20D(ctx, base);
        const bool same = ctx.eax == eax && ctx.ecx == ecx && ctx.esp == esp + 4;
        if (!same)
            LOG_FIRST(16, "crt: _stricmp(%08X, %08X): game eax %08X ecx %08X, host eax %08X ecx %08X", s1, s2, ctx.eax,
                      ctx.ecx, eax, ecx);
        Checked(kStricmp, same);
        return;
    }
    ctx.eax = eax;
    ctx.ecx = ecx;
    ctx.esp += 4;  // ret
}

// 0x64C90, thiscall (ecx: the list's head pointer), one argument (the name): the first node whose name is that very
// pointer or the same text without case (_stricmp), [node] name, [node+4] value, [node+0xC] next. Returns &node->value
// or 0. ret 4
X86_FUNC(sub_00064C90) {
    const bool check = CrtCheck();
    if ((!On(2) && !check) || !CLocale()) {
        __imp__sub_00064C90(ctx, base);
        return;
    }
    const uint32_t name = kernel::R32(ctx.esp + 4);
    uint32_t ecx = ctx.ecx, found = 0;
    for (uint32_t node = kernel::R32(ctx.ecx); node; node = kernel::R32(node + 0x0C)) {
        const uint32_t n = kernel::R32(node);
        if (n == name || StricmpC(n, name, ecx) == 0) {
            found = node + 4;
            break;
        }
    }
    if (check) {
        const uint32_t esp = ctx.esp;
        __imp__sub_00064C90(ctx, base);
        const bool same = ctx.eax == found && ctx.ecx == ecx && ctx.esp == esp + 8;
        if (!same)
            LOG_FIRST(16, "crt: lookup(%08X, %08X): game eax %08X ecx %08X, host eax %08X ecx %08X", ctx.ecx, name,
                      ctx.eax, ctx.ecx, found, ecx);
        Checked(kLookup, same);
        return;
    }
    ctx.eax = found;
    ctx.ecx = ecx;
    ctx.esp += 8;  // ret 4
}

// _ftol2: ST(0) to a 64 bit integer toward zero in edx:eax, popped. The x86 code: fst the value as a float to
// [esp+0x18], fistp it with the control word's rounding to [esp+0x10], fild that back; when the integer's low word is
// not 0 (or its high word has more than the sign), the difference value - integer, stored as a float, says whether
// the rounding went past zero: adc/sbb of the carry of bits + 0x7FFFFFFF (the sign tested is the float's, or the high
// word's when the low word was 0). Out of range and NaN give 0x80000000:00000000, as fistp's indefinite.
X86_FUNC(sub_002DAE60) {
    const bool check = CrtCheck();
    if (!On(4) && !check) {
        __imp__sub_002DAE60(ctx, base);
        return;
    }
    const double v = X87_ST(0);
    const int64_t r = x87_to_i64(ctx, v);
    uint32_t eax = uint32_t(uint64_t(r)), edx = uint32_t(uint64_t(r) >> 32), ecx = ctx.ecx;
    double slot = v;  // what the popped register holds afterwards
    union {
        float f;
        uint32_t u;
    } c;
    c.f = float(v);
    uint32_t sign = c.u;
    bool correct = true;
    if (!eax) {
        if (!(edx & 0x7FFFFFFFu)) correct = false;
        else sign = edx;
    }
    if (correct) {
        const double d = v - double(r);  // fsubp st1, st0 (fild of r, then the difference)
        slot = d;
        c.f = float(d);
        if (int32_t(sign) < 0) {
            const uint32_t x = c.u ^ 0x80000000u;
            const uint32_t carry = uint32_t((uint64_t(x) + 0x7FFFFFFFu) >> 32);
            ecx = x + 0x7FFFFFFFu;
            const uint64_t lo = uint64_t(eax) + carry;
            eax = uint32_t(lo);
            edx += uint32_t(lo >> 32);
        } else {
            const uint32_t carry = uint32_t((uint64_t(c.u) + 0x7FFFFFFFu) >> 32);
            ecx = c.u + 0x7FFFFFFFu;
            const uint32_t borrow = eax < carry ? 1u : 0u;
            eax -= carry;
            edx -= borrow;
        }
    }
    if (check) {
        const uint32_t esp = ctx.esp, top = ctx.top, at = (ctx.top) & 7;
        __imp__sub_002DAE60(ctx, base);
        union {
            double d;
            uint64_t u;
        } g, h;
        g.d = ctx.st[at];
        h.d = slot;
        const bool same = ctx.eax == eax && ctx.edx == edx && ctx.ecx == ecx && ctx.esp == esp + 4 &&
                          ctx.top == ((top + 1) & 7) && g.u == h.u;
        if (!same)
            LOG_FIRST(16, "crt: _ftol2(%.17g): game %08X:%08X ecx %08X, host %08X:%08X ecx %08X", v, ctx.edx, ctx.eax,
                      ctx.ecx, edx, eax, ecx);
        Checked(kFtol, same);
        return;
    }
    ctx.st[ctx.top & 7] = slot;
    x87_pop(ctx);
    ctx.eax = eax;
    ctx.edx = edx;
    ctx.ecx = ecx;
    ctx.esp += 4;  // ret
}

// 0x8B5F0, thiscall (ecx: out), arguments v and M, ret 8: out = v * M, a row of four floats times a 4x4 matrix (rows of
// four), as scalar SSE products and sums (1.5% of the main thread in the Xenia race). out[0] is
// ((M30*v3 + M10*v1) + M20*v2) + v0*M00 and out[1..3] ((M0i*v0 + M3i*v3) + M1i*v1) + M2i*v2. The recompiled body does
// each with VMX on lane 0 (vmulfp, vaddfp, not fused) after an unaligned load, a byte swap and a mask per float; here
// the four lanes at once, with the same operations in the same order on each (lane 0 from its own sum). When out
// overlaps an input the x86 code reads back what it wrote, and the recompiled body runs.
X86_FUNC(sub_0008B5F0) {
    const bool check = CrtCheck();
    const uint32_t out = ctx.ecx, v = kernel::R32(ctx.esp + 4), m = kernel::R32(ctx.esp + 8);
    if ((!On(8) && !check) || (out < v + 16 && v < out + 16) || (out < m + 64 && m < out + 64)) {
        __imp__sub_0008B5F0(ctx, base);
        return;
    }
    const __vector4 vv = x86_xs_ldu(base, v);
    const __vector4 r0 = x86_xs_ldu(base, m), r1 = x86_xs_ldu(base, m + 16), r2 = x86_xs_ldu(base, m + 32),
                    r3 = x86_xs_ldu(base, m + 48);
    const __vector4 v0 = __vspltw(vv, 0), v1 = __vspltw(vv, 1), v2 = __vspltw(vv, 2), v3 = __vspltw(vv, 3);
    const __vector4 p1 = __vmulfp(r1, v1), p2 = __vmulfp(r2, v2), p3 = __vmulfp(r3, v3);
    __vector4 rest = __vaddfp(__vmulfp(r0, v0), p3);
    rest = __vaddfp(rest, p1);
    rest = __vaddfp(rest, p2);
    __vector4 first = __vaddfp(p3, p1);
    first = __vaddfp(first, p2);
    first = __vaddfp(first, __vmulfp(v0, r0));
    const __vector4 res = __vrlimi(rest, first, 8, 0);  // element 0 from its own order
    if (check) {
        const uint32_t esp = ctx.esp;
        __imp__sub_0008B5F0(ctx, base);
        __declspec(align(16)) uint32_t want[4];
        __stvx(__vperm(res, res, x86_xs_swap()), want, 0);  // as guest bytes
        const bool same = !memcmp(want, kernel::HostPtr(out), 16) && ctx.eax == out && ctx.edx == v && ctx.esp == esp + 12;
        if (!same)
            LOG_FIRST(16, "crt: vec*mat out %08X v %08X m %08X: game %08X %08X %08X %08X, host %08X %08X %08X %08X", out, v,
                      m, kernel::R32(out), kernel::R32(out + 4), kernel::R32(out + 8), kernel::R32(out + 12),
                      _byteswap_ulong(want[0]), _byteswap_ulong(want[1]), _byteswap_ulong(want[2]), _byteswap_ulong(want[3]));
        Checked(kVecMat, same);
        return;
    }
    // four word stores, the recompiled body's own (movss: stvewx), not one 16 byte store: the same memory accesses
    x86_xs_sts(base, out, res);
    x86_xs_sts(base, out + 4, __vspltw(res, 1));
    x86_xs_sts(base, out + 8, __vspltw(res, 2));
    x86_xs_sts(base, out + 12, __vspltw(res, 3));
    ctx.eax = out;  // mov eax, ecx
    ctx.edx = v;
    ctx.esp += 12;  // ret 8
}

// MC3 (2026-11-30): the rounding of cpu/x86_ops.h without the C runtime (x86_rint, x86_floor, x86_ceil, x86_trunc)
// against the references it replaced (x86_rint_ref, floor, ceil, x86_trunc_ref), bit for bit: special values, halves,
// random bit patterns (NaN, infinities, subnormals) and random magnitudes. With game:\crtcheck.txt, once, at boot
// (app/main360.cpp calls it before the title starts).
void Mc3RoundSelfTest() {
    if (!CrtCheck()) return;
    union Bits {
        double d;
        uint64_t u;
    };
    uint64_t seed = 0x9E3779B97F4A7C15ull;
    uint32_t tested = 0, differ = 0;
    const double specials[] = {0.0, -0.0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 0.49999999999999994, -0.49999999999999994,
                               4503599627370495.5, -4503599627370495.5, 4503599627370496.0, -4503599627370496.0,
                               9007199254740993.0, 1e300, -1e300, 0.3, -0.3, 0.7, -0.7, 1.0, -1.0, 2147483647.5,
                               -2147483648.5, 4.9e-324, -4.9e-324};
    for (int i = 0; i < 4000000; i++) {
        Bits x;
        if (i < int(sizeof(specials) / sizeof(specials[0]))) {
            x.d = specials[i];
        } else {
            seed = seed * 6364136223846793005ull + 1442695040888963407ull;
            const uint64_t r = seed;
            switch (i & 3) {
                case 0: x.u = r; break;                                                             // any bits
                case 1: x.d = double(int64_t(r >> 11) - (int64_t(1) << 52)) / double(1u << (r & 31)); break;  // halves, quarters...
                case 2: x.d = (double(int64_t(r >> 1)) / 9.2233720368547758e18) * 1e6; break;       // ordinary sizes
                default: x.d = double(int32_t(r >> 32)) + 0.5; break;                              // exact halves
            }
        }
        const double v = x.d;
        Bits got[4], want[4];
        got[0].d = x86_rint(v);
        want[0].d = x86_rint_ref(v);
        got[1].d = x86_floor(v);
        want[1].d = floor(v);
        got[2].d = x86_ceil(v);
        want[2].d = ceil(v);
        got[3].d = x86_trunc(v);
        want[3].d = x86_trunc_ref(v);
        for (int k = 0; k < 4; k++) {
            tested++;
            // NaNs: any NaN for a NaN (the payload is not the x87's anyway)
            const bool nan_g = (got[k].u & 0x7FF0000000000000ull) == 0x7FF0000000000000ull && (got[k].u & 0xFFFFFFFFFFFFFull);
            const bool nan_w = (want[k].u & 0x7FF0000000000000ull) == 0x7FF0000000000000ull && (want[k].u & 0xFFFFFFFFFFFFFull);
            if (nan_g && nan_w) continue;
            if (got[k].u != want[k].u) {
                differ++;
                static const char* const kFn[4] = {"rint", "floor", "ceil", "trunc"};
                if (differ <= 16)
                    LOGI("crt: round self test: %s(%.17g = %016llX): new %016llX, reference %016llX", kFn[k], v,
                         (unsigned long long)x.u, (unsigned long long)got[k].u, (unsigned long long)want[k].u);
            }
        }
    }
    LOGI("crt: round self test: %u results compared with the C runtime's, %u differ", tested, differ);
}
