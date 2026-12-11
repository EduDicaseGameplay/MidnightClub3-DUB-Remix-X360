// MC3 (2026-12-10): the three hottest routines of the car simulation, in host code with the same results.
//
// Xenia profile of a race, only the samples taken inside the physics hooks (the sampler's "pphys:" lines,
// logs\xenia\20261210_232527_rodada13_gpu_buffers): the physics was 17% of the title's thread, and of that 5.6% in
// 0x8F720 (a box against a triangle or quad, separating axes), 4.4% in 0x85930 (two 3x4 transforms composed) and 3.7% in
// 0x8E700 (a segment against a triangle). The rest is spread thin (0x237550, the tree walk that calls 0x8F720, 3.6%).
//
// Each is done with the operations the recompiled body does, in the same order: scalar SSE as VMX on one lane
// (vsubfp, vmulfp, vaddfp, never fused), comiss as x86_xs_comi, x87 in double without rounding between steps, and the
// two sums the recompiled body fuses (fmadd of a double by a float, 0x8F720) fused here too. Where the routine's own
// writes could change what it reads later (an output over an input or over the argument slots it reuses), the
// recompiled body runs. The scratch it writes below the stack pointer is not written; the argument slots it writes are.
// With game:\physcheck.txt the host result is worked out, then the recompiled body runs as before and the two are
// compared ("phys:" in the log). Off with the other optimizations (game:\ab_test.txt: every other 10 s).
#include <stdio.h>
#include <math.h>
#include <string.h>

#include "cpu/x86_ops.h"
#include "core/log.h"
#include "kernel/kernel.h"

extern bool g_perf_opt;

// no product fused into a sum (the recompiled body rounds after every SSE multiply and add)
// ... except the one the recompiled body has, a product of a double by a float added in one rounding (fmadd): this
// compiler has no intrinsic for it, so it fuses a * b + c here as it does in the recompiled body
#pragma fp_contract(on)
__declspec(noinline) static double Fmadd(double a, double b, double c) { return a * b + c; }
#pragma fp_contract(off)

extern "C" void __imp__sub_0008F720(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00085930(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0008E700(X86Context& ctx, uint8_t* base);

namespace {

bool PhysCheck() {
    static const bool on = GetFileAttributesA("game:\\physcheck.txt") != DWORD(-1);
    return on;
}
// game:\physmask.txt: a hexadecimal mask of the routines done here (1 box x triangle, 2 transform x transform,
// 4 segment x triangle; all by default)
uint32_t Mask() {
    static uint32_t mask = 0xFFFFFFFFu;
    static bool read = false;
    if (!read) {
        read = true;
        if (FILE* f = fopen("game:\\physmask.txt", "rb")) {
            unsigned m = 0;
            if (fscanf(f, "%x", &m) == 1) mask = m;
            fclose(f);
        }
        LOGI("phys: host routines mask %X (1 box x triangle 0x8F720, 2 transform x transform 0x85930, 4 segment x "
             "triangle 0x8E700)", mask);
    }
    return mask;
}
inline bool On(uint32_t bit) { return g_perf_opt && (Mask() & bit); }

enum { kBox, kXform, kSeg, kKinds };
const char* const kNames[kKinds] = {"box x triangle 0x8F720", "transform x transform 0x85930",
                                    "segment x triangle 0x8E700"};
uint32_t g_checked[kKinds], g_differ[kKinds];
void Checked(int kind, bool same) {
    g_checked[kind]++;
    if (!same) g_differ[kind]++;
    if ((g_checked[kind] & 0x3FFFF) == 0 || (!same && g_differ[kind] <= 16))
        LOGI("phys: %s: %u compared with the game's code, %u differ", kNames[kind], g_checked[kind], g_differ[kind]);
}

inline bool Overlap(uint32_t a, uint32_t alen, uint32_t b, uint32_t blen) { return a < b + blen && b < a + alen; }

// what a routine leaves: the registers and the words it writes into game memory
struct Out {
    uint32_t eax, ecx, edx, esp;
    int n;
    uint32_t addr[12], val[12];
    void Put(uint32_t a, uint32_t v) {
        addr[n] = a;
        val[n] = v;
        n++;
    }
};

// lane 0 of a vector as the guest's float bits
inline uint32_t Bits(__vector4 v) {
    __declspec(align(16)) uint32_t w[4];
    __stvx(v, w, 0);
    return w[0];
}
#define Lane(v, k) __vspltw(v, k)
inline __vector4 FromBits(uint32_t u) {
    __declspec(align(16)) uint32_t w[4] = {u, 0, 0, 0};
    return __lvx(w, 0);
}
inline bool Gt(__vector4 a, __vector4 b) {  // comiss a, b then ja / jnbe
    uint32_t zf, pf, cf;
    x86_xs_comi(a, b, zf, pf, cf);
    return !(cf | zf);
}
// three products summed (p[i0] + p[i1]) + p[i2], each a lane of p
#define Sum3(p, i0, i1, i2) __vaddfp(__vaddfp(__vspltw(p, i0), __vspltw(p, i1)), __vspltw(p, i2))

// Compare what the recompiled body left with what the host worked out
bool Same(const X86Context& ctx, const Out& o) {
    if (ctx.eax != o.eax || ctx.ecx != o.ecx || ctx.edx != o.edx || ctx.esp != o.esp) return false;
    for (int i = 0; i < o.n; i++)
        if (kernel::R32(o.addr[i]) != o.val[i]) return false;
    return true;
}
void Apply(X86Context& ctx, const Out& o) {
    for (int i = 0; i < o.n; i++) kernel::W32(o.addr[i], o.val[i]);
    ctx.eax = o.eax;
    ctx.ecx = o.ecx;
    ctx.edx = o.edx;
    ctx.esp = o.esp;
}
void LogDiffer(int kind, const X86Context& ctx, const Out& o) {
    LOG_FIRST(16, "phys: %s differs: game eax %08X ecx %08X edx %08X, host %08X %08X %08X; words %08X game %08X host %08X",
              kNames[kind], ctx.eax, ctx.ecx, ctx.edx, o.eax, o.ecx, o.edx, o.n ? o.addr[0] : 0,
              o.n ? kernel::R32(o.addr[0]) : 0, o.n ? o.val[0] : 0);
}

// 0x8F720, cdecl (c, p1, p2, p3, n, p0, m, e): does a box (centre c, rows m[0..2] of three floats, half sizes e) touch
// the triangle p0 p1 p2 (or the quad with p3 when p3 is not null) whose plane has the normal n? al = 1 when no axis
// separates them. The box's radius along n is done by the x87 (|m_i . n| * e_i summed), the rest with scalar SSE.
// It writes the radius and then each row's p0 projection into its own argument slots c and p0.
bool BoxTriangle(X86Context& ctx, uint8_t* base, Out& o) {
    const uint32_t E = ctx.esp;
    const uint32_t c = kernel::R32(E + 4), p1 = kernel::R32(E + 8), p2 = kernel::R32(E + 12), p3 = kernel::R32(E + 16),
                   n = kernel::R32(E + 20), p0 = kernel::R32(E + 24), m = kernel::R32(E + 28), e = kernel::R32(E + 32);
    const uint32_t ins[6] = {c, p1, p2, n, p0, e};
    for (int i = 0; i < 6; i++)
        if (Overlap(ins[i], 12, E + 4, 4) || Overlap(ins[i], 12, E + 24, 4)) return false;
    if (Overlap(m, 36, E + 4, 4) || Overlap(m, 36, E + 24, 4)) return false;
    if (p3 && (Overlap(p3, 12, E + 4, 4) || Overlap(p3, 12, E + 24, 4))) return false;

    const __vector4 vc = x86_xs_ldu(base, c);
    const __vector4 d0 = __vsubfp(vc, x86_xs_ldu(base, p0));  // c - p0
    const __vector4 v1 = __vsubfp(x86_xs_ldu(base, p1), vc);  // p1 - c
    const __vector4 v2 = __vsubfp(x86_xs_ldu(base, p2), vc);
    const __vector4 v3 = p3 ? __vsubfp(x86_xs_ldu(base, p3), vc) : __vzero();
    const __vector4 vn = x86_xs_ldu(base, n);

    // x87: S2 = (m8*n2 + m7*n1) + n0*m6 and so on; the float products are exact in double, the two sums with |S1|
    // and |S0| are fused in the recompiled body
    double mf[9], nf[3], ef[3];
    for (int i = 0; i < 9; i++) {
        const uint32_t u = kernel::R32(m + 4 * i);
        mf[i] = *reinterpret_cast<const float*>(&u);
    }
    for (int i = 0; i < 3; i++) {
        const uint32_t u = kernel::R32(n + 4 * i), w = kernel::R32(e + 4 * i);
        nf[i] = *reinterpret_cast<const float*>(&u);
        ef[i] = *reinterpret_cast<const float*>(&w);
    }
    const double s2 = (mf[8] * nf[2] + mf[7] * nf[1]) + nf[0] * mf[6];
    const double s1 = (mf[5] * nf[2] + mf[4] * nf[1]) + mf[3] * nf[0];
    const double s0 = (mf[2] * nf[2] + mf[1] * nf[1]) + nf[0] * mf[0];
    const double t2 = fabs(s2) * ef[2];
    const double u = Fmadd(fabs(s1), ef[1], t2);
    const float radius = float(Fmadd(fabs(s0), ef[0], u));
    uint32_t rbits;
    memcpy(&rbits, &radius, 4);

    // d = (n0*d0x + n2*d0z) + n1*d0y
    const __vector4 nd = __vmulfp(vn, d0);
    const __vector4 d = Sum3(nd, 0, 2, 1);
    uint32_t slot_c = rbits, slot_p0 = Bits(d);
    o.edx = p3;
    o.esp = E + 4;
    const __vector4 r = FromBits(rbits);
    const __vector4 zero = __vzero();
    bool hit = !Gt(d, r) && !Gt(__vsubfp(zero, r), d);
    uint32_t i = 0;
    if (!hit) {
        o.eax = n & 0xFFFFFF00u;
        o.ecx = m;
    } else {
        for (; i < 3; i++) {
            const __vector4 row = x86_xs_ldu(base, m + 12 * i);  // rx ry rz
            const __vector4 q0 = __vmulfp(row, d0), q1 = __vmulfp(row, v1), q2 = __vmulfp(row, v2);
            const __vector4 pr0 = Sum3(q0, 2, 1, 0);                         // (rz*d0z + ry*d0y) + rx*d0x
            const __vector4 pr1 = __vaddfp(Sum3(q1, 2, 1, 0), pr0);
            const __vector4 pr2 = __vaddfp(Sum3(q2, 2, 1, 0), pr0);
            slot_c = slot_p0 = Bits(pr0);
            __vector4 mn = Gt(pr1, pr0) ? pr0 : pr1;
            __vector4 mx = Gt(pr0, pr1) ? pr0 : pr1;
            if (!Gt(pr2, mn)) mn = pr2;
            if (!Gt(mx, pr2)) mx = pr2;
            if (p3) {
                const __vector4 pr3 = __vaddfp(Sum3(__vmulfp(row, v3), 2, 1, 0), pr0);
                if (!Gt(pr3, mn)) mn = pr3;
                if (!Gt(mx, pr3)) mx = pr3;
            }
            const __vector4 ei = x86_xs_lds(base, e + 4 * i);
            if (Gt(mn, ei) || Gt(__vsubfp(zero, ei), mx)) break;
        }
        hit = i == 3;
        o.eax = ((m + 4 + 12 * i) & 0xFFFFFF00u) | (hit ? 1u : 0u);
        o.ecx = i;
    }
    o.Put(E + 4, slot_c);
    o.Put(E + 24, slot_p0);
    return true;
}

// 0x85930, thiscall (ecx: out), arguments a and b, ret 8: out = a * b for 3x4 transforms (three rows of three floats,
// then the position). Each element is three products summed: rows 0, 1 and the position in column 0 as
// (p0 + p1) + p2, row 2 in column 0 as (p0 + p2) + p1, columns 1 and 2 as (p1 + p2) + p0, where pk = a_ik * b_kj;
// the position then adds b's own.
bool XformXform(X86Context& ctx, uint8_t* base, Out& o) {
    const uint32_t out = ctx.ecx, a = kernel::R32(ctx.esp + 4), b = kernel::R32(ctx.esp + 8);
    if (Overlap(out, 48, a, 48) || Overlap(out, 48, b, 48) || Overlap(out, 48, ctx.esp, 12)) return false;
    const __vector4 b0 = x86_xs_ldu(base, b), b1 = x86_xs_ldu(base, b + 12), b2 = x86_xs_ldu(base, b + 24);
    const __vector4 bt = x86_xs_ldu(base, b + 36);
    for (int i = 0; i < 4; i++) {
        const __vector4 ar = x86_xs_ldu(base, a + 12 * i);
        const __vector4 p0 = __vmulfp(Lane(ar, 0), b0), p1 = __vmulfp(Lane(ar, 1), b1), p2 = __vmulfp(Lane(ar, 2), b2);
        const __vector4 rest = __vaddfp(__vaddfp(p1, p2), p0);
        const __vector4 first = i == 2 ? __vaddfp(__vaddfp(p0, p2), p1) : __vaddfp(__vaddfp(p0, p1), p2);
        __vector4 res = __vrlimi(rest, first, 8, 0);
        if (i == 3) res = __vaddfp(res, bt);
        __declspec(align(16)) uint32_t w[4];
        __stvx(res, w, 0);
        for (int j = 0; j < 3; j++) o.Put(out + 12 * i + 4 * j, w[j]);
    }
    o.eax = b;
    o.ecx = out;
    o.edx = a;
    o.esp = ctx.esp + 12;  // ret 8
    return true;
}

// 0x8E700, cdecl (a, dir, b, n, v0, v1, v2, *da, *db, *t): the segment a-b against the triangle v0 v1 v2 (normal n,
// the segment's direction dir). Writes da = n.(a - v0), then db = n.(b - v0), then t = da / (da - db); eax: 2 when a
// is behind the plane or b is not, 3 when t is outside [0, the constant at 0x447C1C], 1 when the determinant is under
// the constant at 0x44AC78, 4 and 5 when the point is outside the triangle, 0 when it hits. It keeps the determinant
// and the first barycentric in its own argument slots a and v0.
bool SegTriangle(X86Context& ctx, uint8_t* base, Out& o) {
    const uint32_t E = ctx.esp;
    const uint32_t a = kernel::R32(E + 4), dir = kernel::R32(E + 8), b = kernel::R32(E + 12), n = kernel::R32(E + 16),
                   v0 = kernel::R32(E + 20), v1 = kernel::R32(E + 24), v2 = kernel::R32(E + 28),
                   pda = kernel::R32(E + 32), pdb = kernel::R32(E + 36), pt = kernel::R32(E + 40);
    const uint32_t ins[7] = {a, dir, b, n, v0, v1, v2}, outs[3] = {pda, pdb, pt};
    for (int i = 0; i < 7; i++) {
        if (Overlap(ins[i], 12, E + 4, 4) || Overlap(ins[i], 12, E + 20, 4)) return false;
        for (int k = 0; k < 3; k++)
            if (Overlap(ins[i], 12, outs[k], 4)) return false;
    }
    for (int k = 0; k < 3; k++) {
        if (Overlap(outs[k], 4, E + 4, 4) || Overlap(outs[k], 4, E + 20, 4) || Overlap(outs[k], 4, E, 44)) return false;
        for (int j = k + 1; j < 3; j++)
            if (Overlap(outs[k], 4, outs[j], 4)) return false;
    }
    o.esp = E + 4;
    o.edx = ctx.edx;
    const __vector4 zero = __vzero();
    const __vector4 vv0 = x86_xs_ldu(base, v0), vn = x86_xs_ldu(base, n);
    const __vector4 av = __vsubfp(x86_xs_ldu(base, a), vv0);  // a - v0
    const __vector4 da = Sum3(__vmulfp(vn, av), 2, 1, 0);       // (nz*az + ny*ay) + nx*ax
    o.Put(pda, Bits(da));
    if (Gt(zero, da)) {
        o.eax = 2;
        o.ecx = n;
        return true;
    }
    const __vector4 bv = __vsubfp(x86_xs_ldu(base, b), vv0);
    const __vector4 db = Sum3(__vmulfp(vn, bv), 2, 1, 0);
    o.Put(pdb, Bits(db));
    o.ecx = pdb;
    o.edx = b;
    {
        uint32_t zf, pf, cf;
        x86_xs_comi(db, zero, zf, pf, cf);
        if (!cf) {  // jnb
            o.eax = 2;
            return true;
        }
    }
    const uint32_t den_bits = Bits(__vsubfp(da, db)), da_bits = Bits(da);
    float fa, fb;
    memcpy(&fa, &da_bits, 4);
    memcpy(&fb, &den_bits, 4);
    const float ft = fa / fb;
    uint32_t t_bits;
    memcpy(&t_bits, &ft, 4);
    o.Put(pt, t_bits);
    o.edx = pt;
    const __vector4 t = FromBits(t_bits);
    if (Gt(zero, t) || Gt(t, x86_xs_lds(base, 0x447C1C))) {
        o.eax = 3;
        return true;
    }
    o.ecx = v2;
    const __vector4 vd = x86_xs_ldu(base, dir);
    const __vector4 e1 = __vsubfp(x86_xs_ldu(base, v1), vv0), e2 = __vsubfp(x86_xs_ldu(base, v2), vv0);
    const __vector4 dx = Lane(vd, 0), dy = Lane(vd, 1), dz = Lane(vd, 2);
    const __vector4 e1x = Lane(e1, 0), e1y = Lane(e1, 1), e1z = Lane(e1, 2);
    const __vector4 e2x = Lane(e2, 0), e2y = Lane(e2, 1), e2z = Lane(e2, 2);
    const __vector4 ax = Lane(av, 0), ay = Lane(av, 1), az = Lane(av, 2);
    const __vector4 cx = __vsubfp(__vmulfp(e2z, dy), __vmulfp(e2y, dz));
    const __vector4 cy = __vsubfp(__vmulfp(e2x, dz), __vmulfp(dx, e2z));
    const __vector4 cz = __vsubfp(__vmulfp(dx, e2y), __vmulfp(e2x, dy));
    const __vector4 det = __vaddfp(__vaddfp(__vmulfp(cz, e1z), __vmulfp(cy, e1y)), __vmulfp(cx, e1x));
    o.Put(E + 4, Bits(det));
    if (Gt(x86_xs_lds(base, 0x44AC78), det)) {
        o.eax = 1;
        return true;
    }
    const __vector4 uu = __vaddfp(__vaddfp(__vmulfp(cz, az), __vmulfp(cy, ay)), __vmulfp(cx, ax));
    o.Put(E + 20, Bits(uu));
    if (Gt(zero, uu) || Gt(uu, det)) {
        o.eax = 4;
        return true;
    }
    const __vector4 qx = __vsubfp(__vmulfp(e1z, ay), __vmulfp(e1y, az));
    const __vector4 qz = __vsubfp(__vmulfp(e1y, ax), __vmulfp(ay, e1x));
    const __vector4 qy = __vsubfp(__vmulfp(az, e1x), __vmulfp(e1z, ax));
    const __vector4 vb = __vaddfp(__vaddfp(__vmulfp(dx, qx), __vmulfp(qz, dz)), __vmulfp(qy, dy));
    if (Gt(zero, vb) || Gt(__vaddfp(vb, uu), det)) {
        o.eax = 5;
        return true;
    }
    o.eax = 0;
    return true;
}

typedef bool (*Native)(X86Context&, uint8_t*, Out&);
typedef void (*Game)(X86Context&, uint8_t*);

void Run(int kind, Native native, Game game, X86Context& ctx, uint8_t* base) {
    const bool check = PhysCheck();
    if (!On(1u << kind) && !check) {
        game(ctx, base);
        return;
    }
    Out o;
    o.n = 0;
    if (!native(ctx, base, o)) {
        game(ctx, base);
        return;
    }
    if (check) {
        game(ctx, base);
        const bool same = Same(ctx, o);
        if (!same) LogDiffer(kind, ctx, o);
        Checked(kind, same);
        return;
    }
    Apply(ctx, o);
}

}  // namespace

X86_FUNC(sub_0008F720) { Run(kBox, BoxTriangle, __imp__sub_0008F720, ctx, base); }
X86_FUNC(sub_00085930) { Run(kXform, XformXform, __imp__sub_00085930, ctx, base); }
X86_FUNC(sub_0008E700) { Run(kSeg, SegTriangle, __imp__sub_0008E700, ctx, base); }
