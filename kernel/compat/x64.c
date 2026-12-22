/* Tandem OS compat - x86-64 user-mode interpreter: integer ISA, x87 (at double precision),
 * SSE to SSE4.1. No AVX or MMX: CPUID says so, and programs pick other code paths. */
#include "x64.h"

#define INL static inline __attribute__((always_inline))
#define NOINL __attribute__((noinline))
#define LIKELY(x) __builtin_expect(!!(x), 1)
typedef struct { u16 v; } __attribute__((packed)) U16;
typedef struct { u32 v; } __attribute__((packed)) U32;
typedef struct { u64 v; } __attribute__((packed)) U64;
static u8 junk[64];

void x64_init(Cpu *c, Space *s) {
    memset(c, 0, sizeof *c);
    c->sp = s;
    c->fcw = 0x37F;
    c->mxcsr = 0x1F80;
    c->zr = 1; c->pb = 1;
}

/* ---------------------------------------------------------------- memory */
static NOINL u8 *slow(Cpu *c, u64 a, int wr) {
    u8 *h = sp_page(c->sp, a, wr ? P_W : P_R);
    if (!h) { if (!c->exc) { c->exc = X_FAULT; c->fa = a; c->intn = wr; } return 0; }
    Tlb *t = &c->sp->tlb[a >> 12 & (TLBN - 1)];
    if (t->h != h) { t->tr = t->tw = ~0ull; t->h = h; }
    if (wr) t->tw = a >> 12; else t->tr = a >> 12;
    return h;
}
static NOINL void rdx(Cpu *c, u64 a, void *d, int n) {
    for (int i = 0; i < n;) {
        int k = 4096 - (int)((a + i) & 4095);
        if (k > n - i) k = n - i;
        u8 *h = slow(c, a + i, 0);
        if (h) memcpy((u8 *)d + i, h + ((a + i) & 4095), k); else memset((u8 *)d + i, 0, k);
        i += k;
    }
}
static NOINL void wrx(Cpu *c, u64 a, const void *s, int n) {
    int first = 4096 - (int)(a & 4095);
    if (first < n && (!slow(c, a, 1) || !slow(c, a + n - 1, 1))) return;
    for (int i = 0; i < n;) {
        int k = 4096 - (int)((a + i) & 4095);
        if (k > n - i) k = n - i;
        u8 *h = slow(c, a + i, 1);
        if (h) memcpy(h + ((a + i) & 4095), (const u8 *)s + i, k);
        i += k;
    }
}
INL u8 *hr(Cpu *c, u64 a, int n) { Tlb *t = &c->sp->tlb[a >> 12 & (TLBN - 1)]; return LIKELY(t->tr == a >> 12 && (a & 4095) <= (u64)(4096 - n)) ? t->h + (a & 4095) : 0; }
INL u8 *hw(Cpu *c, u64 a, int n) { Tlb *t = &c->sp->tlb[a >> 12 & (TLBN - 1)]; return LIKELY(t->tw == a >> 12 && (a & 4095) <= (u64)(4096 - n)) ? t->h + (a & 4095) : 0; }
INL u64 ld8(Cpu *c, u64 a) { u8 *h = hr(c, a, 8); if (LIKELY(h)) return ((U64 *)h)->v; u64 v; rdx(c, a, &v, 8); return v; }
INL u64 ld4(Cpu *c, u64 a) { u8 *h = hr(c, a, 4); if (LIKELY(h)) return ((U32 *)h)->v; u32 v; rdx(c, a, &v, 4); return v; }
INL u64 ld2(Cpu *c, u64 a) { u8 *h = hr(c, a, 2); if (LIKELY(h)) return ((U16 *)h)->v; u16 v; rdx(c, a, &v, 2); return v; }
INL u64 ld1(Cpu *c, u64 a) { u8 *h = hr(c, a, 1); if (LIKELY(h)) return *h; u8 v; rdx(c, a, &v, 1); return v; }
INL u64 ld(Cpu *c, u64 a, int sz) { return sz == 4 ? ld4(c, a) : sz == 8 ? ld8(c, a) : sz == 1 ? ld1(c, a) : ld2(c, a); }
INL void st(Cpu *c, u64 a, u64 v, int sz) {
    u8 *h = hw(c, a, sz);
    if (!LIKELY(h)) { wrx(c, a, &v, sz); return; }
    if (sz == 8) ((U64 *)h)->v = v; else if (sz == 4) ((U32 *)h)->v = (u32)v; else if (sz == 1) *h = (u8)v; else ((U16 *)h)->v = (u16)v;
}
u64 x64_ld(Cpu *c, u64 a, int sz) { return ld(c, a, sz); }
void x64_st(Cpu *c, u64 a, u64 v, int sz) { st(c, a, v, sz); }
INL Xmm ldx(Cpu *c, u64 a) { Xmm x; u8 *h = hr(c, a, 16); if (LIKELY(h)) { x.q[0] = ((U64 *)h)->v; x.q[1] = ((U64 *)(h + 8))->v; } else rdx(c, a, &x, 16); return x; }
INL void stx(Cpu *c, u64 a, const Xmm *x) { u8 *h = hw(c, a, 16); if (LIKELY(h)) { ((U64 *)h)->v = x->q[0]; ((U64 *)(h + 8))->v = x->q[1]; } else wrx(c, a, x, 16); }

/* ---------------------------------------------------------------- flags and ALU */
INL u64 mk(int sz) { return sz == 8 ? ~0ull : (1ull << (sz * 8)) - 1; }
INL i64 sx(u64 v, int sz) { return sz == 8 ? (i64)v : sz == 4 ? (i32)v : sz == 1 ? (i8)v : (i16)v; }
INL void szp(Cpu *c, u64 r, int sz) { c->zr = r; c->sr = sx(r, sz); c->pb = (u8)r; }
INL int par(u8 v) { v ^= v >> 4; return !((0x6996 >> (v & 15)) & 1); }
INL u64 logic(Cpu *c, u64 r, int sz) { r &= mk(sz); szp(c, r, sz); c->cf = c->of = c->af = 0; return r; }
INL u64 add(Cpu *c, u64 a, u64 b, u64 ci, int sz) {
    u64 m = mk(sz); a &= m; b &= m;
    u64 r = (a + b + ci) & m;
    c->cf = ci ? r <= a : r < a;
    c->of = ((a ^ r) & (b ^ r)) >> (sz * 8 - 1) & 1;
    c->af = (a ^ b ^ r) >> 4 & 1;
    szp(c, r, sz);
    return r;
}
INL u64 sub(Cpu *c, u64 a, u64 b, u64 ci, int sz) {
    u64 m = mk(sz); a &= m; b &= m;
    u64 r = (a - b - ci) & m;
    c->cf = ci ? a <= b : a < b;
    c->of = ((a ^ b) & (a ^ r)) >> (sz * 8 - 1) & 1;
    c->af = (a ^ b ^ r) >> 4 & 1;
    szp(c, r, sz);
    return r;
}
INL u64 alu(Cpu *c, int op, u64 a, u64 b, int sz) {
    switch (op) {
    case 0: return add(c, a, b, 0, sz);
    case 1: return logic(c, a | b, sz);
    case 2: return add(c, a, b, c->cf, sz);
    case 3: return sub(c, a, b, c->cf, sz);
    case 4: return logic(c, a & b, sz);
    case 6: return logic(c, a ^ b, sz);
    default: return sub(c, a, b, 0, sz);                  /* 5 sub, 7 cmp */
    }
}
INL int cond(const Cpu *c, int cc) {
    int r;
    switch (cc >> 1) {
    case 0: r = c->of; break;
    case 1: r = c->cf; break;
    case 2: r = !c->zr; break;
    case 3: r = c->cf || !c->zr; break;
    case 4: r = c->sr < 0; break;
    case 5: r = par(c->pb); break;
    case 6: r = (c->sr < 0) != c->of; break;
    default: r = !c->zr || (c->sr < 0) != c->of; break;
    }
    return r ^ (cc & 1);
}
u64 x64_flags(const Cpu *c) {
    return 2 | c->cf | (u64)par(c->pb) << 2 | (u64)c->af << 4 | (u64)!c->zr << 6 | (u64)(c->sr < 0) << 7 | 0x200 | (u64)c->df << 10 | (u64)c->of << 11;
}
void x64_setflags(Cpu *c, u64 f) {
    c->cf = f & 1; c->pb = f & 4 ? 0 : 1; c->af = f >> 4 & 1; c->zr = !(f & 0x40); c->sr = f & 0x80 ? -1 : 0; c->df = f >> 10 & 1; c->of = f >> 11 & 1;
}
static u64 shift(Cpu *c, int op, u64 a, u32 n, int sz) {
    int bits = sz * 8;
    u64 m = mk(sz), r;
    n &= sz == 8 ? 63 : 31;
    a &= m;
    if (!n) return a;
    switch (op) {
    case 0: { u32 k = n % bits; r = k ? ((a << k) | (a >> (bits - k))) & m : a; c->cf = r & 1; c->of = (r >> (bits - 1) & 1) ^ c->cf; return r; }
    case 1: { u32 k = n % bits; r = k ? ((a >> k) | (a << (bits - k))) & m : a; c->cf = r >> (bits - 1) & 1; c->of = (r >> (bits - 1) ^ r >> (bits - 2)) & 1; return r; }
    case 2: { n %= bits + 1; r = a; for (u32 i = 0; i < n; i++) { u64 t = r >> (bits - 1) & 1; r = (r << 1 | c->cf) & m; c->cf = (u8)t; } c->of = (r >> (bits - 1) & 1) ^ c->cf; return r; }
    case 3: { n %= bits + 1; r = a; c->of = (r >> (bits - 1) & 1) ^ c->cf; for (u32 i = 0; i < n; i++) { u64 t = r & 1; r = r >> 1 | (u64)c->cf << (bits - 1); c->cf = (u8)t; } return r; }
    case 5: r = n >= (u32)bits ? 0 : a >> n; c->cf = n > (u32)bits ? 0 : a >> (n - 1) & 1; c->of = a >> (bits - 1) & 1; break;
    case 7: { i64 s = sx(a, sz); r = (u64)(s >> (n > 63 ? 63 : n)) & m; c->cf = s >> (n - 1) & 1; c->of = 0; break; }
    default: r = n >= (u32)bits ? 0 : (a << n) & m; c->cf = n > (u32)bits ? 0 : a >> (bits - n) & 1; c->of = (r >> (bits - 1) & 1) ^ c->cf; break;
    }
    c->af = 0;
    szp(c, r, sz);
    return r;
}

/* ---------------------------------------------------------------- x87, values held as doubles */
typedef union { double d; u64 u; } DU;
typedef union { float f; u32 u; } FU;
static double ld80(Cpu *c, u64 a) {
    u64 m = ld8(c, a), e = ld2(c, a + 8);
    int s = e >> 15 & 1, x = (int)(e & 0x7FFF);
    DU v;
    if (x == 0x7FFF) v.u = (u64)s << 63 | 0x7FFull << 52 | (m << 1 ? 1ull << 51 | (m << 1) >> 12 : 0);
    else if (!m) v.u = (u64)s << 63;
    else { double d = (double)(m >> 11) + (double)(m & 0x7FF) / 2048.0; v.d = km_ldexp(d, x - 16383 - 63 + 11); if (s) v.d = -v.d; }
    return v.d;
}
static void st80(Cpu *c, u64 a, double d) {
    DU v = {d};
    u64 m = v.u & ((1ull << 52) - 1);
    int x = (int)(v.u >> 52 & 0x7FF), s = (int)(v.u >> 63);
    if (x == 0x7FF) { m = 1ull << 63 | m << 11; x = 0x7FFF; }
    else if (!x && !m) m = 0;
    else if (!x) { x = 1 - 1023 + 16383; m <<= 11; while (!(m >> 63)) { m <<= 1; x--; } }
    else { m = 1ull << 63 | m << 11; x += 16383 - 1023; }
    st(c, a, m, 8); st(c, a + 8, (u64)(s << 15 | x), 2);
}
#define ST(i) c->st[(c->ftop + (i)) & 7]
static void fpush(Cpu *c, double v) { c->ftop = (c->ftop - 1) & 7; c->st[c->ftop] = v; c->fused |= 1 << c->ftop; }
static double fpop(Cpu *c) { double v = c->st[c->ftop]; c->fused &= ~(1 << c->ftop); c->ftop = (c->ftop + 1) & 7; return v; }
static double fround(Cpu *c, double v) { switch (c->fcw >> 10 & 3) { case 1: return km_floor(v); case 2: return km_ceil(v); case 3: return km_trunc(v); } return km_rint(v); }
static double farith(int op, double a, double b) {
    switch (op) { case 0: return a + b; case 1: return a * b; case 4: return a - b; case 5: return b - a; case 6: return a / b; case 7: return b / a; }
    return a;
}
static void fcmp(Cpu *c, double a, double b) { c->fcc = a != a || b != b ? 0x45 : a < b ? 1 : a == b ? 0x40 : 0; }   /* C3 C2 C0 as bits 6,2,0 */
static void fcmpf(Cpu *c, double a, double b) { x64_setflags(c, (u64)c->df << 10 | (a != a || b != b ? 0x45 : a < b ? 1 : a == b ? 0x40 : 0)); }
static u16 fsw(Cpu *c) { return (u16)(c->ftop << 11 | (c->fcc & 1) << 8 | (c->fcc >> 1 & 1) << 9 | (c->fcc >> 2 & 1) << 10 | (c->fcc >> 6 & 1) << 14); }
static i64 toi(double v, int bits) {
    if (bits == 64) return v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (i64)v : (i64)(1ull << 63);
    if (bits == 32) return v > -2147483649.0 && v < 2147483648.0 ? (i32)v : (i32)0x80000000;
    return v > -32769.0 && v < 32768.0 ? (i16)(i32)v : (i16)0x8000;
}
static int x87(Cpu *c, int op, int mod, int reg, int rm, u64 ea) {
    op &= 7;
    if (mod != 3) {
        switch (op << 3 | reg) {
        case 001 ... 007: case 000: { FU f = {.u = (u32)ld4(c, ea)}; if (reg == 2 || reg == 3) { fcmp(c, ST(0), f.f); if (reg == 3) fpop(c); } else ST(0) = farith(reg, ST(0), f.f); return 1; }
        case 040 ... 047: { DU f = {.u = ld8(c, ea)}; if (reg == 2 || reg == 3) { fcmp(c, ST(0), f.d); if (reg == 3) fpop(c); } else ST(0) = farith(reg, ST(0), f.d); return 1; }
        case 020 ... 027: { double f = (i32)ld4(c, ea); if (reg == 2 || reg == 3) { fcmp(c, ST(0), f); if (reg == 3) fpop(c); } else ST(0) = farith(reg, ST(0), f); return 1; }
        case 060 ... 067: { double f = (i16)ld2(c, ea); if (reg == 2 || reg == 3) { fcmp(c, ST(0), f); if (reg == 3) fpop(c); } else ST(0) = farith(reg, ST(0), f); return 1; }
        case 010: { FU f = {.u = (u32)ld4(c, ea)}; fpush(c, f.f); return 1; }
        case 012: case 013: { FU f = {(float)ST(0)}; st(c, ea, f.u, 4); if (reg == 3) fpop(c); return 1; }
        case 014: c->fcw = (u16)ld2(c, ea); return 1;
        case 015: c->fcw = (u16)ld2(c, ea); return 1;
        case 016: st(c, ea, c->fcw, 4); st(c, ea + 4, fsw(c), 4); for (int i = 8; i < 28; i += 4) st(c, ea + i, 0, 4); return 1;
        case 017: st(c, ea, c->fcw, 2); return 1;
        case 030: fpush(c, (i32)ld4(c, ea)); return 1;
        case 031: st(c, ea, (u64)toi(km_trunc(ST(0)), 32), 4); fpop(c); return 1;
        case 032: case 033: st(c, ea, (u64)toi(fround(c, ST(0)), 32), 4); if (reg == 3) fpop(c); return 1;
        case 035: fpush(c, ld80(c, ea)); return 1;
        case 037: st80(c, ea, ST(0)); fpop(c); return 1;
        case 050: { DU f = {.u = ld8(c, ea)}; fpush(c, f.d); return 1; }
        case 051: st(c, ea, (u64)toi(km_trunc(ST(0)), 64), 8); fpop(c); return 1;
        case 052: case 053: { DU f = {ST(0)}; st(c, ea, f.u, 8); if (reg == 3) fpop(c); return 1; }
        case 057: st(c, ea, fsw(c), 2); return 1;
        case 070: fpush(c, (i16)ld2(c, ea)); return 1;
        case 071: st(c, ea, (u64)toi(km_trunc(ST(0)), 16), 2); fpop(c); return 1;
        case 072: case 073: st(c, ea, (u64)toi(fround(c, ST(0)), 16), 2); if (reg == 3) fpop(c); return 1;
        case 075: fpush(c, (double)(i64)ld8(c, ea)); return 1;
        case 077: st(c, ea, (u64)toi(fround(c, ST(0)), 64), 8); fpop(c); return 1;
        }
        return 0;
    }
    switch (op << 3 | reg) {
    case 000: case 001: case 004 ... 007: ST(0) = farith(reg, ST(0), ST(rm)); return 1;
    case 002: case 003: fcmp(c, ST(0), ST(rm)); if (reg == 3) fpop(c); return 1;
    case 010: fpush(c, ST(rm)); return 1;
    case 011: { double t = ST(0); ST(0) = ST(rm); ST(rm) = t; return 1; }
    case 012: return 1;
    case 014:
        if (rm == 0) ST(0) = -ST(0);
        else if (rm == 1) ST(0) = ST(0) < 0 || (DU){ST(0)}.u >> 63 ? -ST(0) : ST(0);
        else if (rm == 4) fcmp(c, ST(0), 0);
        else if (rm == 5) {
            DU v = {ST(0)};
            int e = (int)(v.u >> 52 & 0x7FF);
            c->fcc = (v.u >> 63 ? 2 : 0) | (!(c->fused >> c->ftop & 1) ? 0x41 : e == 0x7FF ? (v.u << 12 ? 1 : 5) : !(v.u << 1) ? 0x40 : !e ? 0x44 : 4);
        } else return 0;
        return 1;
    case 015: {
        static const double k[7] = {1, 3.32192809488736234787, 1.44269504088896340736, 3.14159265358979323846, 0.30102999566398119521, 0.69314718055994530942, 0};
        if (rm > 6) return 0;
        fpush(c, k[rm]);
        return 1;
    }
    case 016:
        switch (rm) {
        case 0: ST(0) = km_exp(ST(0) * 0.69314718055994530942) - 1; return 1;
        case 1: { double x = fpop(c); ST(0) = ST(0) * km_log2(x); return 1; }
        case 2: ST(0) = km_tan(ST(0)); fpush(c, 1); c->fcc = 0; return 1;
        case 3: { double x = fpop(c); ST(0) = km_atan2(ST(0), x); return 1; }
        case 5: { double q = km_rint(ST(0) / ST(1)); ST(0) = km_fmod(ST(0), ST(1)); (void)q; c->fcc = 0; return 1; }
        case 6: c->ftop = (c->ftop - 1) & 7; return 1;
        case 7: c->ftop = (c->ftop + 1) & 7; return 1;
        }
        return 0;
    case 017:
        switch (rm) {
        case 0: { double a = ST(0), b = ST(1); i64 q = (i64)km_trunc(a / b); ST(0) = km_fmod(a, b); c->fcc = (q & 1 ? 2 : 0) | (q & 2 ? 0x40 : 0) | (q & 4 ? 1 : 0); return 1; }
        case 1: { double x = fpop(c); ST(0) = ST(0) * km_log(1 + x) * 1.44269504088896340736; return 1; }
        case 2: ST(0) = km_sqrt(ST(0)); return 1;
        case 3: { double x = ST(0); ST(0) = km_sin(x); fpush(c, km_cos(x)); c->fcc = 0; return 1; }
        case 4: ST(0) = fround(c, ST(0)); return 1;
        case 5: { double e = km_trunc(ST(1)); ST(0) = km_ldexp(ST(0), e > 30000 ? 30000 : e < -30000 ? -30000 : (int)e); return 1; }
        case 6: ST(0) = km_sin(ST(0)); c->fcc = 0; return 1;
        default: ST(0) = km_cos(ST(0)); c->fcc = 0; return 1;
        }
    case 020: if (c->cf) ST(0) = ST(rm); return 1;
    case 021: if (!c->zr) ST(0) = ST(rm); return 1;
    case 022: if (c->cf || !c->zr) ST(0) = ST(rm); return 1;
    case 023: if (par(c->pb)) ST(0) = ST(rm); return 1;
    case 025: if (rm != 1) return 0; fcmp(c, ST(0), ST(1)); fpop(c); fpop(c); return 1;
    case 030: if (!c->cf) ST(0) = ST(rm); return 1;
    case 031: if (c->zr) ST(0) = ST(rm); return 1;
    case 032: if (!c->cf && c->zr) ST(0) = ST(rm); return 1;
    case 033: if (!par(c->pb)) ST(0) = ST(rm); return 1;
    case 034: if (rm == 3) { c->fcw = 0x37F; c->ftop = c->fused = c->fcc = 0; } return 1;
    case 035: case 036: fcmpf(c, ST(0), ST(rm)); return 1;
    case 040: case 041: case 044 ... 047: { int o = reg >= 4 ? reg ^ 1 : reg; ST(rm) = farith(o, ST(rm), ST(0)); return 1; }
    case 050: c->fused &= ~(1 << ((c->ftop + rm) & 7)); return 1;
    case 052: case 053: ST(rm) = ST(0); if (reg == 3) fpop(c); return 1;
    case 054: case 055: fcmp(c, ST(0), ST(rm)); if (reg == 5) fpop(c); return 1;
    case 060: case 061: case 064 ... 067: { int o = reg >= 4 ? reg ^ 1 : reg; ST(rm) = farith(o, ST(rm), ST(0)); fpop(c); return 1; }
    case 063: if (rm != 1) return 0; fcmp(c, ST(0), ST(1)); fpop(c); fpop(c); return 1;
    case 074: if (rm) return 0; c->r[RAX] = (c->r[RAX] & ~0xFFFFull) | fsw(c); return 1;
    case 075: case 076: fcmpf(c, ST(0), ST(rm)); fpop(c); return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- SSE */
static double sround(Cpu *c, double v) { switch (c->mxcsr >> 13 & 3) { case 1: return km_floor(v); case 2: return km_ceil(v); case 3: return km_trunc(v); } return km_rint(v); }
static double fop(int op, double a, double b) {
    switch (op) { case 0x58: return a + b; case 0x59: return a * b; case 0x5C: return a - b; case 0x5D: return a < b ? a : b; case 0x5E: return a / b; case 0x5F: return a > b ? a : b; case 0x51: return km_sqrt(b); }
    return b;
}
static float fopf(int op, float a, float b) {
    switch (op) { case 0x58: return a + b; case 0x59: return a * b; case 0x5C: return a - b; case 0x5D: return a < b ? a : b; case 0x5E: return a / b; case 0x5F: return a > b ? a : b;
    case 0x51: return __builtin_sqrtf(b); case 0x52: return 1.0f / __builtin_sqrtf(b); case 0x53: return 1.0f / b; }
    return b;
}
static int fcc(int p, double a, double b) {
    int r;
    switch (p & 3) { case 0: r = a == b; break; case 1: r = a < b; break; case 2: r = a <= b; break; default: r = a != a || b != b; }
    return p & 4 ? !r : r;
}
#define EACH(n) for (int i = 0; i < (n); i++)
INL i32 satw(i32 v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
INL i32 satb(i32 v) { return v > 127 ? 127 : v < -128 ? -128 : v; }
INL i32 satub(i32 v) { return v > 255 ? 255 : v < 0 ? 0 : v; }
INL i32 satuw(i32 v) { return v > 65535 ? 65535 : v < 0 ? 0 : v; }
/* 66-prefixed integer ops with the plain xmm, xmm/m128 form */
static int sseint(int op, Xmm *d, const Xmm *sp_) {
    Xmm s = *sp_, a = *d, r = a;
    switch (op) {
    case 0x60: EACH(8) { r.b[i * 2] = a.b[i]; r.b[i * 2 + 1] = s.b[i]; } break;
    case 0x61: EACH(4) { r.w[i * 2] = a.w[i]; r.w[i * 2 + 1] = s.w[i]; } break;
    case 0x62: r.d[0] = a.d[0]; r.d[1] = s.d[0]; r.d[2] = a.d[1]; r.d[3] = s.d[1]; break;
    case 0x63: EACH(8) { r.sb[i] = (i8)satb(a.sw[i]); r.sb[i + 8] = (i8)satb(s.sw[i]); } break;
    case 0x64: EACH(16) r.b[i] = a.sb[i] > s.sb[i] ? 255 : 0; break;
    case 0x65: EACH(8) r.w[i] = a.sw[i] > s.sw[i] ? 0xFFFF : 0; break;
    case 0x66: EACH(4) r.d[i] = a.sd[i] > s.sd[i] ? ~0u : 0; break;
    case 0x67: EACH(8) { r.b[i] = (u8)satub(a.sw[i]); r.b[i + 8] = (u8)satub(s.sw[i]); } break;
    case 0x68: EACH(8) { r.b[i * 2] = a.b[i + 8]; r.b[i * 2 + 1] = s.b[i + 8]; } break;
    case 0x69: EACH(4) { r.w[i * 2] = a.w[i + 4]; r.w[i * 2 + 1] = s.w[i + 4]; } break;
    case 0x6A: r.d[0] = a.d[2]; r.d[1] = s.d[2]; r.d[2] = a.d[3]; r.d[3] = s.d[3]; break;
    case 0x6B: EACH(4) { r.sw[i] = (i16)satw(a.sd[i]); r.sw[i + 4] = (i16)satw(s.sd[i]); } break;
    case 0x6C: r.q[1] = s.q[0]; break;
    case 0x6D: r.q[0] = a.q[1]; r.q[1] = s.q[1]; break;
    case 0x74: EACH(16) r.b[i] = a.b[i] == s.b[i] ? 255 : 0; break;
    case 0x75: EACH(8) r.w[i] = a.w[i] == s.w[i] ? 0xFFFF : 0; break;
    case 0x76: EACH(4) r.d[i] = a.d[i] == s.d[i] ? ~0u : 0; break;
    case 0xD1: EACH(8) r.w[i] = s.q[0] > 15 ? 0 : a.w[i] >> s.q[0]; break;
    case 0xD2: EACH(4) r.d[i] = s.q[0] > 31 ? 0 : a.d[i] >> s.q[0]; break;
    case 0xD3: EACH(2) r.q[i] = s.q[0] > 63 ? 0 : a.q[i] >> s.q[0]; break;
    case 0xD4: EACH(2) r.q[i] = a.q[i] + s.q[i]; break;
    case 0xD5: EACH(8) r.w[i] = (u16)(a.sw[i] * s.sw[i]); break;
    case 0xD8: EACH(16) r.b[i] = a.b[i] > s.b[i] ? a.b[i] - s.b[i] : 0; break;
    case 0xD9: EACH(8) r.w[i] = a.w[i] > s.w[i] ? a.w[i] - s.w[i] : 0; break;
    case 0xDA: EACH(16) r.b[i] = a.b[i] < s.b[i] ? a.b[i] : s.b[i]; break;
    case 0xDB: r.q[0] = a.q[0] & s.q[0]; r.q[1] = a.q[1] & s.q[1]; break;
    case 0xDC: EACH(16) r.b[i] = (u8)satub(a.b[i] + s.b[i]); break;
    case 0xDD: EACH(8) r.w[i] = (u16)satuw(a.w[i] + s.w[i]); break;
    case 0xDE: EACH(16) r.b[i] = a.b[i] > s.b[i] ? a.b[i] : s.b[i]; break;
    case 0xDF: r.q[0] = ~a.q[0] & s.q[0]; r.q[1] = ~a.q[1] & s.q[1]; break;
    case 0xE0: EACH(16) r.b[i] = (u8)((a.b[i] + s.b[i] + 1) >> 1); break;
    case 0xE1: EACH(8) r.sw[i] = a.sw[i] >> (s.q[0] > 15 ? 15 : s.q[0]); break;
    case 0xE2: EACH(4) r.sd[i] = a.sd[i] >> (s.q[0] > 31 ? 31 : s.q[0]); break;
    case 0xE3: EACH(8) r.w[i] = (u16)((a.w[i] + s.w[i] + 1) >> 1); break;
    case 0xE4: EACH(8) r.w[i] = (u16)(((u32)a.w[i] * s.w[i]) >> 16); break;
    case 0xE5: EACH(8) r.w[i] = (u16)((a.sw[i] * s.sw[i]) >> 16); break;
    case 0xE8: EACH(16) r.sb[i] = (i8)satb(a.sb[i] - s.sb[i]); break;
    case 0xE9: EACH(8) r.sw[i] = (i16)satw(a.sw[i] - s.sw[i]); break;
    case 0xEA: EACH(8) r.sw[i] = a.sw[i] < s.sw[i] ? a.sw[i] : s.sw[i]; break;
    case 0xEB: r.q[0] = a.q[0] | s.q[0]; r.q[1] = a.q[1] | s.q[1]; break;
    case 0xEC: EACH(16) r.sb[i] = (i8)satb(a.sb[i] + s.sb[i]); break;
    case 0xED: EACH(8) r.sw[i] = (i16)satw(a.sw[i] + s.sw[i]); break;
    case 0xEE: EACH(8) r.sw[i] = a.sw[i] > s.sw[i] ? a.sw[i] : s.sw[i]; break;
    case 0xEF: r.q[0] = a.q[0] ^ s.q[0]; r.q[1] = a.q[1] ^ s.q[1]; break;
    case 0xF1: EACH(8) r.w[i] = s.q[0] > 15 ? 0 : (u16)(a.w[i] << s.q[0]); break;
    case 0xF2: EACH(4) r.d[i] = s.q[0] > 31 ? 0 : a.d[i] << s.q[0]; break;
    case 0xF3: EACH(2) r.q[i] = s.q[0] > 63 ? 0 : a.q[i] << s.q[0]; break;
    case 0xF4: EACH(2) r.q[i] = (u64)a.d[i * 2] * s.d[i * 2]; break;
    case 0xF5: EACH(4) r.d[i] = (u32)(a.sw[i * 2] * s.sw[i * 2]) + (u32)(a.sw[i * 2 + 1] * s.sw[i * 2 + 1]); break;
    case 0xF6: EACH(2) { u32 t = 0; for (int k = 0; k < 8; k++) { int x = a.b[i * 8 + k] - s.b[i * 8 + k]; t += x < 0 ? -x : x; } r.q[i] = t; } break;
    case 0xF8: EACH(16) r.b[i] = a.b[i] - s.b[i]; break;
    case 0xF9: EACH(8) r.w[i] = a.w[i] - s.w[i]; break;
    case 0xFA: EACH(4) r.d[i] = a.d[i] - s.d[i]; break;
    case 0xFB: EACH(2) r.q[i] = a.q[i] - s.q[i]; break;
    case 0xFC: EACH(16) r.b[i] = a.b[i] + s.b[i]; break;
    case 0xFD: EACH(8) r.w[i] = a.w[i] + s.w[i]; break;
    case 0xFE: EACH(4) r.d[i] = a.d[i] + s.d[i]; break;
    default: return 0;
    }
    *d = r;
    return 1;
}
static int sse38(Cpu *c, int op, Xmm *d, const Xmm *sp_) {
    Xmm s = *sp_, a = *d, r = a;
    switch (op) {
    case 0x00: EACH(16) r.b[i] = s.b[i] & 0x80 ? 0 : a.b[s.b[i] & 15]; break;
    case 0x01: EACH(4) { r.w[i] = a.w[i * 2] + a.w[i * 2 + 1]; r.w[i + 4] = s.w[i * 2] + s.w[i * 2 + 1]; } break;
    case 0x02: EACH(2) { r.d[i] = a.d[i * 2] + a.d[i * 2 + 1]; r.d[i + 2] = s.d[i * 2] + s.d[i * 2 + 1]; } break;
    case 0x03: EACH(4) { r.sw[i] = (i16)satw(a.sw[i * 2] + a.sw[i * 2 + 1]); r.sw[i + 4] = (i16)satw(s.sw[i * 2] + s.sw[i * 2 + 1]); } break;
    case 0x04: EACH(8) r.sw[i] = (i16)satw(a.b[i * 2] * s.sb[i * 2] + a.b[i * 2 + 1] * s.sb[i * 2 + 1]); break;
    case 0x05: EACH(4) { r.w[i] = a.w[i * 2] - a.w[i * 2 + 1]; r.w[i + 4] = s.w[i * 2] - s.w[i * 2 + 1]; } break;
    case 0x06: EACH(2) { r.d[i] = a.d[i * 2] - a.d[i * 2 + 1]; r.d[i + 2] = s.d[i * 2] - s.d[i * 2 + 1]; } break;
    case 0x07: EACH(4) { r.sw[i] = (i16)satw(a.sw[i * 2] - a.sw[i * 2 + 1]); r.sw[i + 4] = (i16)satw(s.sw[i * 2] - s.sw[i * 2 + 1]); } break;
    case 0x08: EACH(16) r.b[i] = s.sb[i] < 0 ? -a.b[i] : s.b[i] ? a.b[i] : 0; break;
    case 0x09: EACH(8) r.w[i] = s.sw[i] < 0 ? -a.w[i] : s.w[i] ? a.w[i] : 0; break;
    case 0x0A: EACH(4) r.d[i] = s.sd[i] < 0 ? -a.d[i] : s.d[i] ? a.d[i] : 0; break;
    case 0x0B: EACH(8) r.w[i] = (u16)((((a.sw[i] * s.sw[i]) >> 14) + 1) >> 1); break;
    case 0x10: EACH(16) if (c->x[0].b[i] & 0x80) r.b[i] = s.b[i]; break;
    case 0x14: EACH(4) if (c->x[0].d[i] >> 31) r.d[i] = s.d[i]; break;
    case 0x15: EACH(2) if (c->x[0].q[i] >> 63) r.q[i] = s.q[i]; break;
    case 0x17: { u64 z = (s.q[0] & a.q[0]) | (s.q[1] & a.q[1]), y = (s.q[0] & ~a.q[0]) | (s.q[1] & ~a.q[1]); c->zr = z != 0; c->sr = 0; c->pb = 1; c->of = c->af = 0; c->cf = !y; return 1; }
    case 0x1C: EACH(16) r.b[i] = s.sb[i] < 0 ? -s.b[i] : s.b[i]; break;
    case 0x1D: EACH(8) r.w[i] = s.sw[i] < 0 ? -s.w[i] : s.w[i]; break;
    case 0x1E: EACH(4) r.d[i] = s.sd[i] < 0 ? -s.d[i] : s.d[i]; break;
    case 0x20: EACH(8) r.sw[i] = s.sb[i]; break;
    case 0x21: EACH(4) r.sd[i] = s.sb[i]; break;
    case 0x22: EACH(2) r.sq[i] = s.sb[i]; break;
    case 0x23: EACH(4) r.sd[i] = s.sw[i]; break;
    case 0x24: EACH(2) r.sq[i] = s.sw[i]; break;
    case 0x25: EACH(2) r.sq[i] = s.sd[i]; break;
    case 0x28: EACH(2) r.sq[i] = (i64)a.sd[i * 2] * s.sd[i * 2]; break;
    case 0x29: EACH(2) r.q[i] = a.q[i] == s.q[i] ? ~0ull : 0; break;
    case 0x2A: r = s; break;
    case 0x2B: EACH(4) { r.w[i] = (u16)satuw(a.sd[i]); r.w[i + 4] = (u16)satuw(s.sd[i]); } break;
    case 0x30: EACH(8) r.w[i] = s.b[i]; break;
    case 0x31: EACH(4) r.d[i] = s.b[i]; break;
    case 0x32: EACH(2) r.q[i] = s.b[i]; break;
    case 0x33: EACH(4) r.d[i] = s.w[i]; break;
    case 0x34: EACH(2) r.q[i] = s.w[i]; break;
    case 0x35: EACH(2) r.q[i] = s.d[i]; break;
    case 0x37: EACH(2) r.q[i] = a.sq[i] > s.sq[i] ? ~0ull : 0; break;
    case 0x38: EACH(16) r.sb[i] = a.sb[i] < s.sb[i] ? a.sb[i] : s.sb[i]; break;
    case 0x39: EACH(4) r.sd[i] = a.sd[i] < s.sd[i] ? a.sd[i] : s.sd[i]; break;
    case 0x3A: EACH(8) r.w[i] = a.w[i] < s.w[i] ? a.w[i] : s.w[i]; break;
    case 0x3B: EACH(4) r.d[i] = a.d[i] < s.d[i] ? a.d[i] : s.d[i]; break;
    case 0x3C: EACH(16) r.sb[i] = a.sb[i] > s.sb[i] ? a.sb[i] : s.sb[i]; break;
    case 0x3D: EACH(4) r.sd[i] = a.sd[i] > s.sd[i] ? a.sd[i] : s.sd[i]; break;
    case 0x3E: EACH(8) r.w[i] = a.w[i] > s.w[i] ? a.w[i] : s.w[i]; break;
    case 0x3F: EACH(4) r.d[i] = a.d[i] > s.d[i] ? a.d[i] : s.d[i]; break;
    case 0x40: EACH(4) r.d[i] = a.d[i] * s.d[i]; break;
    case 0x41: { int m = 0; for (int i = 1; i < 8; i++) if (s.w[i] < s.w[m]) m = i; r.q[0] = s.w[m] | (u64)m << 16; r.q[1] = 0; break; }
    default: return 0;
    }
    *d = r;
    return 1;
}

static void cpuid(Cpu *c) {
    u32 l = (u32)c->r[RAX], a = 0, b = 0, cx = 0, d = 0;
    if (l == 0) { a = 7; b = 0x756E6547; d = 0x49656E69; cx = 0x6C65746E; }         /* GenuineIntel */
    else if (l == 1) { a = 0x000106A5; b = 0x00010800; cx = 1 | 1 << 9 | 1 << 13 | 1 << 19 | 1 << 23; d = 0x078BF9FF & ~(1u << 23); d |= 1u << 23; }
    else if (l == 4) { a = 0; }
    else if (l == 0x80000000) a = 0x80000008;
    else if (l == 0x80000001) { cx = 1; d = 1 << 11 | 1 << 20 | 1 << 27 | 1 << 29; }
    else if (l >= 0x80000002 && l <= 0x80000004) {
        static const char nm[49] = "Tandem x86-64 software CPU\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0";
        const char *p = nm + (l - 0x80000002) * 16;
        a = ((U32 *)p)->v; b = ((U32 *)(p + 4))->v; cx = ((U32 *)(p + 8))->v; d = ((U32 *)(p + 12))->v;
    } else if (l == 0x80000008) a = 48 << 8 | 40;
    c->r[RAX] = a; c->r[RBX] = b; c->r[RCX] = cx; c->r[RDX] = d;
}

/* ---------------------------------------------------------------- decode helpers */
typedef struct { int mod, reg, rm; u64 ea; } M;
#define REXW (rex & 8)
INL u64 gr(Cpu *c, int r, int sz, int rex) {
    if (sz == 1 && !rex && r >= 4) return c->r[r - 4] >> 8 & 0xFF;
    return c->r[r] & mk(sz);
}
INL void sr(Cpu *c, int r, u64 v, int sz, int rex) {
    if (sz == 8) c->r[r] = v;
    else if (sz == 4) c->r[r] = (u32)v;
    else if (sz == 2) c->r[r] = (c->r[r] & ~0xFFFFull) | (u16)v;
    else if (!rex && r >= 4) c->r[r - 4] = (c->r[r - 4] & ~0xFF00ull) | (u64)(u8)v << 8;
    else c->r[r] = (c->r[r] & ~0xFFull) | (u8)v;
}
#define F8() (*ip++)
#define F16() (ip += 2, ((U16 *)(ip - 2))->v)
#define F32() (ip += 4, ((U32 *)(ip - 4))->v)
#define F64() (ip += 8, ((U64 *)(ip - 8))->v)
#define MODRM(imm) do { \
    int mb = *ip++; m.mod = mb >> 6; m.reg = (mb >> 3 & 7) | (rex & 4) << 1; m.rm = mb & 7; \
    if (m.mod == 3) { m.rm |= (rex & 1) << 3; m.ea = 0; } else { \
        u64 e; int rm_ = m.rm; \
        if (rm_ == 4) { \
            int s_ = *ip++, ix = (s_ >> 3 & 7) | (rex & 2) << 2, ba = (s_ & 7) | (rex & 1) << 3; \
            e = ix == 4 ? 0 : c->r[ix] << (s_ >> 6); \
            if ((s_ & 7) == 5 && m.mod == 0) e += (u64)(i64)(i32)F32(); else e += c->r[ba]; \
        } else if (rm_ == 5 && m.mod == 0) { i32 dd = (i32)F32(); e = c->rip + (u64)(ip - ip0) + (imm) + (u64)(i64)dd; } \
        else e = c->r[rm_ | (rex & 1) << 3]; \
        if (m.mod == 1) e += (u64)(i64)(i8)F8(); else if (m.mod == 2) e += (u64)(i64)(i32)F32(); \
        if (asz) e = (u32)e; \
        m.ea = e + seg; } } while (0)
#define RD(sz) (m.mod == 3 ? gr(c, m.rm, sz, rex) : ld(c, m.ea, sz))
#define WR(v, sz) do { if (m.mod == 3) sr(c, m.rm, v, sz, rex); else st(c, m.ea, v, sz); } while (0)
#define OPSZ (REXW ? 8 : osz ? 2 : 4)
#define XM() (m.mod == 3 ? c->x[m.rm] : ldx(c, m.ea))
#define PUSH(v) do { u64 v_ = (v); st(c, c->r[RSP] - 8, v_, 8); c->r[RSP] -= 8; } while (0)
#define ILL do { c->exc = X_ILL; goto out; } while (0)

/* rare and wide ops, kept out of the main loop: returns 0 for an illegal instruction */
static NOINL int op0f(Cpu *c, const u8 **ipp, const u8 *ip0, int rex, int osz, int rep, int asz, u64 seg) {
    const u8 *ip = *ipp;
    int op = *ip++, pp = rep == 0xF3 ? 2 : rep == 0xF2 ? 3 : osz ? 1 : 0;
    M m;
    Xmm s, *d;
    switch (op) {
    case 0x10: case 0x11:
        MODRM(0);
        if (op == 0x10) {
            d = &c->x[m.reg];
            if (pp < 2) *d = XM();
            else if (pp == 2) { if (m.mod == 3) d->d[0] = c->x[m.rm].d[0]; else { d->q[0] = ld4(c, m.ea); d->q[1] = 0; } }
            else { if (m.mod == 3) d->q[0] = c->x[m.rm].q[0]; else { d->q[0] = ld8(c, m.ea); d->q[1] = 0; } }
        } else {
            d = &c->x[m.reg];
            if (m.mod == 3) { if (pp < 2) c->x[m.rm] = *d; else if (pp == 2) c->x[m.rm].d[0] = d->d[0]; else c->x[m.rm].q[0] = d->q[0]; }
            else if (pp < 2) stx(c, m.ea, d); else if (pp == 2) st(c, m.ea, d->d[0], 4); else st(c, m.ea, d->q[0], 8);
        }
        break;
    case 0x12: MODRM(0); d = &c->x[m.reg];
        if (pp == 3) { u64 v = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea); d->q[0] = d->q[1] = v; }
        else if (pp == 2) { s = XM(); d->d[0] = d->d[1] = s.d[0]; d->d[2] = d->d[3] = s.d[2]; }
        else d->q[0] = m.mod == 3 ? c->x[m.rm].q[1] : ld8(c, m.ea);
        break;
    case 0x13: MODRM(0); st(c, m.ea, c->x[m.reg].q[0], 8); break;
    case 0x14: MODRM(0); s = XM(); d = &c->x[m.reg];
        if (pp == 1) d->q[1] = s.q[0]; else { Xmm r; r.d[0] = d->d[0]; r.d[1] = s.d[0]; r.d[2] = d->d[1]; r.d[3] = s.d[1]; *d = r; } break;
    case 0x15: MODRM(0); s = XM(); d = &c->x[m.reg];
        if (pp == 1) { d->q[0] = d->q[1]; d->q[1] = s.q[1]; } else { Xmm r; r.d[0] = d->d[2]; r.d[1] = s.d[2]; r.d[2] = d->d[3]; r.d[3] = s.d[3]; *d = r; } break;
    case 0x16: MODRM(0); d = &c->x[m.reg];
        if (pp == 2) { s = XM(); d->d[0] = d->d[1] = s.d[1]; d->d[2] = d->d[3] = s.d[3]; }
        else d->q[1] = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea);
        break;
    case 0x17: MODRM(0); st(c, m.ea, c->x[m.reg].q[1], 8); break;
    case 0x28: MODRM(0); c->x[m.reg] = XM(); break;
    case 0x29: case 0x2B: case 0xE7: MODRM(0); if (m.mod == 3) c->x[m.rm] = c->x[m.reg]; else stx(c, m.ea, &c->x[m.reg]); break;
    case 0x2A: { MODRM(0); if (pp < 2) return 0; u64 v = RD(REXW ? 8 : 4); i64 iv = REXW ? (i64)v : (i32)v; if (pp == 2) c->x[m.reg].f[0] = (float)iv; else c->x[m.reg].D[0] = (double)iv; break; }
    case 0x2C: case 0x2D: {
        MODRM(0);
        if (pp < 2) return 0;
        double v;
        if (pp == 2) { FU f = {.u = m.mod == 3 ? c->x[m.rm].d[0] : (u32)ld4(c, m.ea)}; v = f.f; } else { DU f = {.u = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea)}; v = f.d; }
        v = op == 0x2C ? km_trunc(v) : sround(c, v);
        sr(c, m.reg, (u64)toi(v, REXW ? 64 : 32), REXW ? 8 : 4, 1);
        break;
    }
    case 0x2E: case 0x2F: {
        MODRM(0);
        double a, b;
        if (pp == 1) { DU f = {.u = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea)}; a = c->x[m.reg].D[0]; b = f.d; } else { FU f = {.u = m.mod == 3 ? c->x[m.rm].d[0] : (u32)ld4(c, m.ea)}; a = c->x[m.reg].f[0]; b = f.f; }
        fcmpf(c, a, b);
        break;
    }
    case 0x50: MODRM(0); s = c->x[m.rm]; { u32 v = 0; if (pp == 1) EACH(2) v |= (u32)(s.q[i] >> 63) << i; else EACH(4) v |= (s.d[i] >> 31) << i; c->r[m.reg] = v; } break;
    case 0x51: case 0x52: case 0x53: case 0x58: case 0x59: case 0x5C: case 0x5D: case 0x5E: case 0x5F:
        MODRM(0); d = &c->x[m.reg];
        if (pp == 3) { DU f = {.u = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea)}; d->D[0] = fop(op, d->D[0], f.d); }
        else if (pp == 2) { FU f = {.u = m.mod == 3 ? c->x[m.rm].d[0] : (u32)ld4(c, m.ea)}; d->f[0] = fopf(op, d->f[0], f.f); }
        else { s = XM(); if (pp == 1) EACH(2) d->D[i] = fop(op, d->D[i], s.D[i]); else EACH(4) d->f[i] = fopf(op, d->f[i], s.f[i]); }
        break;
    case 0x54: MODRM(0); s = XM(); d = &c->x[m.reg]; d->q[0] &= s.q[0]; d->q[1] &= s.q[1]; break;
    case 0x55: MODRM(0); s = XM(); d = &c->x[m.reg]; d->q[0] = ~d->q[0] & s.q[0]; d->q[1] = ~d->q[1] & s.q[1]; break;
    case 0x56: MODRM(0); s = XM(); d = &c->x[m.reg]; d->q[0] |= s.q[0]; d->q[1] |= s.q[1]; break;
    case 0x57: MODRM(0); s = XM(); d = &c->x[m.reg]; d->q[0] ^= s.q[0]; d->q[1] ^= s.q[1]; break;
    case 0x5A: MODRM(0); d = &c->x[m.reg];
        if (pp == 3) { DU f = {.u = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea)}; d->f[0] = (float)f.d; }
        else if (pp == 2) { FU f = {.u = m.mod == 3 ? c->x[m.rm].d[0] : (u32)ld4(c, m.ea)}; d->D[0] = f.f; }
        else if (pp == 1) { s = XM(); d->f[0] = (float)s.D[0]; d->f[1] = (float)s.D[1]; d->q[1] = 0; }
        else { if (m.mod == 3) s = c->x[m.rm]; else s.q[0] = ld8(c, m.ea); float a = s.f[0], b = s.f[1]; d->D[0] = a; d->D[1] = b; }
        break;
    case 0x5B: MODRM(0); s = XM(); d = &c->x[m.reg];
        if (pp == 0) EACH(4) d->f[i] = (float)s.sd[i]; else EACH(4) d->sd[i] = (i32)toi(pp == 2 ? km_trunc(s.f[i]) : sround(c, s.f[i]), 32);
        break;
    case 0xE6: MODRM(0); d = &c->x[m.reg];
        if (pp == 2) { if (m.mod == 3) s = c->x[m.rm]; else s.q[0] = ld8(c, m.ea); i32 a = s.sd[0], b = s.sd[1]; d->D[0] = a; d->D[1] = b; }
        else { s = XM(); EACH(2) d->sd[i] = (i32)toi(pp == 1 ? km_trunc(s.D[i]) : sround(c, s.D[i]), 32); d->q[1] = 0; }
        break;
    case 0x6E: { MODRM(0); if (pp != 1) return 0; u64 v = RD(REXW ? 8 : 4); c->x[m.reg].q[0] = v; c->x[m.reg].q[1] = 0; break; }
    case 0x7E: MODRM(0);
        if (pp == 2) { u64 v = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea); c->x[m.reg].q[0] = v; c->x[m.reg].q[1] = 0; }
        else if (pp == 1) { int z = REXW ? 8 : 4; u64 v = c->x[m.reg].q[0]; if (m.mod == 3) sr(c, m.rm, v, z, 1); else st(c, m.ea, v, z); }
        else return 0;
        break;
    case 0xD6: MODRM(0); if (pp != 1) return 0; if (m.mod == 3) { c->x[m.rm].q[0] = c->x[m.reg].q[0]; c->x[m.rm].q[1] = 0; } else st(c, m.ea, c->x[m.reg].q[0], 8); break;
    case 0x6F: MODRM(0); if (!pp) return 0; c->x[m.reg] = XM(); break;
    case 0x7F: MODRM(0); if (!pp) return 0; if (m.mod == 3) c->x[m.rm] = c->x[m.reg]; else stx(c, m.ea, &c->x[m.reg]); break;
    case 0x70: { MODRM(1); s = XM(); int k = F8(); d = &c->x[m.reg]; if (!pp) return 0;
        Xmm r = s;
        if (pp == 1) EACH(4) r.d[i] = s.d[k >> (i * 2) & 3]; else if (pp == 2) EACH(4) r.w[i + 4] = s.w[4 + (k >> (i * 2) & 3)]; else EACH(4) r.w[i] = s.w[k >> (i * 2) & 3];
        *d = r; break; }
    case 0x71: case 0x72: case 0x73: {
        MODRM(1);
        u32 k = F8();
        if (pp != 1 || m.mod != 3) return 0;
        d = &c->x[m.rm];
        int g = m.reg & 7;
        if (op == 0x73 && (g == 3 || g == 7)) {
            Xmm r = {{0}};
            if (k > 15) k = 16;
            if (g == 3) EACH(16 - (int)k) r.b[i] = d->b[i + k]; else EACH(16 - (int)k) r.b[i + k] = d->b[i];
            *d = r;
        } else {
            Xmm cnt = {.q = {k, 0}};
            int o = op == 0x71 ? (g == 2 ? 0xD1 : g == 4 ? 0xE1 : g == 6 ? 0xF1 : 0) : op == 0x72 ? (g == 2 ? 0xD2 : g == 4 ? 0xE2 : g == 6 ? 0xF2 : 0) : g == 2 ? 0xD3 : g == 6 ? 0xF3 : 0;
            if (!o || !sseint(o, d, &cnt)) return 0;
        }
        break;
    }
    case 0x7C: case 0x7D: case 0xD0: { MODRM(0); s = XM(); d = &c->x[m.reg]; Xmm r, a = *d;
        if (pp == 1) { if (op == 0x7C) { r.D[0] = a.D[0] + a.D[1]; r.D[1] = s.D[0] + s.D[1]; } else if (op == 0x7D) { r.D[0] = a.D[0] - a.D[1]; r.D[1] = s.D[0] - s.D[1]; } else { r.D[0] = a.D[0] - s.D[0]; r.D[1] = a.D[1] + s.D[1]; } }
        else if (op == 0xD0) EACH(4) r.f[i] = i & 1 ? a.f[i] + s.f[i] : a.f[i] - s.f[i];
        else EACH(2) { r.f[i] = op == 0x7C ? a.f[i * 2] + a.f[i * 2 + 1] : a.f[i * 2] - a.f[i * 2 + 1]; r.f[i + 2] = op == 0x7C ? s.f[i * 2] + s.f[i * 2 + 1] : s.f[i * 2] - s.f[i * 2 + 1]; }
        *d = r; break; }
    case 0xC2: { MODRM(1);
        if (pp == 3) { DU f = {.u = m.mod == 3 ? c->x[m.rm].q[0] : ld8(c, m.ea)}; int k = F8(); c->x[m.reg].q[0] = fcc(k, c->x[m.reg].D[0], f.d) ? ~0ull : 0; }
        else if (pp == 2) { FU f = {.u = m.mod == 3 ? c->x[m.rm].d[0] : (u32)ld4(c, m.ea)}; int k = F8(); c->x[m.reg].d[0] = fcc(k, c->x[m.reg].f[0], f.f) ? ~0u : 0; }
        else { s = XM(); int k = F8(); d = &c->x[m.reg]; if (pp) EACH(2) d->q[i] = fcc(k, d->D[i], s.D[i]) ? ~0ull : 0; else EACH(4) d->d[i] = fcc(k, d->f[i], s.f[i]) ? ~0u : 0; }
        break; }
    case 0xC4: { MODRM(1); u64 v = m.mod == 3 ? c->r[m.rm] : ld2(c, m.ea); int k = F8(); if (pp != 1) return 0; c->x[m.reg].w[k & 7] = (u16)v; break; }
    case 0xC5: { MODRM(1); int k = F8(); if (pp != 1) return 0; c->r[m.reg] = c->x[m.rm].w[k & 7]; break; }
    case 0xC6: { MODRM(1); s = XM(); int k = F8(); d = &c->x[m.reg]; Xmm r;
        if (pp == 1) { r.q[0] = d->q[k & 1]; r.q[1] = s.q[k >> 1 & 1]; } else { r.d[0] = d->d[k & 3]; r.d[1] = d->d[k >> 2 & 3]; r.d[2] = s.d[k >> 4 & 3]; r.d[3] = s.d[k >> 6 & 3]; }
        *d = r; break; }
    case 0xD7: { MODRM(0); if (pp != 1) return 0; u32 v = 0; EACH(16) v |= (u32)(c->x[m.rm].b[i] >> 7) << i; c->r[m.reg] = v; break; }
    case 0xF0: MODRM(0); c->x[m.reg] = XM(); break;
    case 0xF7: MODRM(0); if (pp != 1) return 0; EACH(16) if (c->x[m.rm].b[i] & 0x80) st(c, c->r[RDI] + i + seg, c->x[m.reg].b[i], 1); break;
    case 0x60 ... 0x6D: case 0x74 ... 0x76: case 0xD1 ... 0xD5: case 0xD8 ... 0xE5: case 0xE8 ... 0xEF: case 0xF1 ... 0xF6: case 0xF8 ... 0xFE:
        MODRM(0);
        if (pp != 1) return 0;
        s = XM();
        if (!sseint(op, &c->x[m.reg], &s)) return 0;
        break;
    case 0x38: {
        op = F8();
        MODRM(0);
        if (op == 0xF0 || op == 0xF1) {
            if (rep == 0xF2) {                                       /* crc32 */
                int z = op == 0xF0 ? 1 : OPSZ;
                u64 v = RD(z);
                u32 r = (u32)c->r[m.reg];
                for (int i = 0; i < z; i++) { r ^= (u8)(v >> (i * 8)); for (int k = 0; k < 8; k++) r = r >> 1 ^ (r & 1 ? 0x82F63B78 : 0); }
                c->r[m.reg] = r;
                break;
            }
            int z = OPSZ;
            u64 v = op == 0xF0 ? ld(c, m.ea, z) : gr(c, m.reg, z, 1);
            v = z == 8 ? __builtin_bswap64(v) : z == 4 ? __builtin_bswap32((u32)v) : __builtin_bswap16((u16)v);
            if (op == 0xF0) sr(c, m.reg, v, z, 1); else st(c, m.ea, v, z);
            break;
        }
        if (pp != 1) return 0;
        if (m.mod == 3) s = c->x[m.rm];
        else {                                                       /* pmovsx/zx read less than 16 bytes */
            int k = op & 15, part = (op >= 0x20 && op <= 0x25) || (op >= 0x30 && op <= 0x35) ? (k == 0 || k == 3 || k == 5 ? 8 : k == 1 || k == 4 ? 4 : 2) : 16;
            s.q[0] = s.q[1] = 0;
            if (part == 16) s = ldx(c, m.ea); else s.q[0] = ld(c, m.ea, part);
        }
        if (!sse38(c, op, &c->x[m.reg], &s)) return 0;
        break;
    }
    case 0x3A: {
        op = F8();
        MODRM(1);
        if (pp != 1) return 0;
        d = &c->x[m.reg];
        switch (op) {
        case 0x08: case 0x09: case 0x0A: case 0x0B: {
            if (m.mod == 3) s = c->x[m.rm]; else if (op == 0x0A) s.q[0] = ld4(c, m.ea); else if (op == 0x0B) s.q[0] = ld8(c, m.ea); else s = ldx(c, m.ea);
            int k = F8();
#define RN(v) (k & 4 ? sround(c, v) : (k & 3) == 0 ? km_rint(v) : (k & 3) == 1 ? km_floor(v) : (k & 3) == 2 ? km_ceil(v) : km_trunc(v))
            if (op == 0x08) EACH(4) d->f[i] = (float)RN(s.f[i]); else if (op == 0x09) EACH(2) d->D[i] = RN(s.D[i]); else if (op == 0x0A) d->f[0] = (float)RN(s.f[0]); else d->D[0] = RN(s.D[0]);
            break;
        }
        case 0x0C: { s = XM(); int k = F8(); EACH(4) if (k >> i & 1) d->d[i] = s.d[i]; break; }
        case 0x0D: { s = XM(); int k = F8(); EACH(2) if (k >> i & 1) d->q[i] = s.q[i]; break; }
        case 0x0E: { s = XM(); int k = F8(); EACH(8) if (k >> i & 1) d->w[i] = s.w[i]; break; }
        case 0x0F: { s = XM(); int k = F8(); u8 t[48]; memset(t, 0, 48); memcpy(t, &s, 16); memcpy(t + 16, d, 16); if (k > 32) k = 32; memcpy(d, t + k, 16); break; }
        case 0x14: { int k = F8() & 15; if (m.mod == 3) c->r[m.rm] = c->x[m.reg].b[k]; else st(c, m.ea, c->x[m.reg].b[k], 1); break; }
        case 0x15: { int k = F8() & 7; if (m.mod == 3) c->r[m.rm] = c->x[m.reg].w[k]; else st(c, m.ea, c->x[m.reg].w[k], 2); break; }
        case 0x16: { int k = F8(), z = REXW ? 8 : 4; u64 v = REXW ? c->x[m.reg].q[k & 1] : c->x[m.reg].d[k & 3]; if (m.mod == 3) c->r[m.rm] = v; else st(c, m.ea, v, z); break; }
        case 0x17: { int k = F8() & 3; if (m.mod == 3) c->r[m.rm] = c->x[m.reg].d[k]; else st(c, m.ea, c->x[m.reg].d[k], 4); break; }
        case 0x20: { u64 v = m.mod == 3 ? c->r[m.rm] : ld1(c, m.ea); d->b[F8() & 15] = (u8)v; break; }
        case 0x21: { u32 v; int k; if (m.mod == 3) { k = F8(); v = c->x[m.rm].d[k >> 6]; } else { v = (u32)ld4(c, m.ea); k = F8(); } d->d[k >> 4 & 3] = v; EACH(4) if (k >> i & 1) d->d[i] = 0; break; }
        case 0x22: { u64 v = m.mod == 3 ? c->r[m.rm] : ld(c, m.ea, REXW ? 8 : 4); int k = F8(); if (REXW) d->q[k & 1] = v; else d->d[k & 3] = (u32)v; break; }
        case 0x40: { s = XM(); int k = F8(); float t = 0; EACH(4) if (k >> (i + 4) & 1) t += d->f[i] * s.f[i]; EACH(4) d->f[i] = k >> i & 1 ? t : 0; break; }
        case 0x41: { s = XM(); int k = F8(); double t = 0; EACH(2) if (k >> (i + 4) & 1) t += d->D[i] * s.D[i]; EACH(2) d->D[i] = k >> i & 1 ? t : 0; break; }
        default: return 0;
        }
        break;
    }
    case 0x31: { u64 t = cycles(); c->r[RAX] = (u32)t; c->r[RDX] = t >> 32; break; }
    case 0xA2: cpuid(c); break;
    case 0x01: { int b = F8(); if (b == 0xF9) { u64 t = cycles(); c->r[RAX] = (u32)t; c->r[RDX] = t >> 32; c->r[RCX] = 0; } else if (b == 0xD0) { c->r[RAX] = 3; c->r[RDX] = 0; } else return 0; break; }
    case 0xAE: {
        MODRM(0);
        int g = m.reg & 7;
        if (m.mod == 3) { if (g >= 5) break; if (rep == 0xF3) { if (g == 0) sr(c, m.rm, c->fsb, REXW ? 8 : 4, 1); else if (g == 1) sr(c, m.rm, c->gsb, REXW ? 8 : 4, 1); else if (g == 2) c->fsb = gr(c, m.rm, REXW ? 8 : 4, 1); else c->gsb = gr(c, m.rm, REXW ? 8 : 4, 1); break; } return 0; }
        if (g == 0) {
            st(c, m.ea, c->fcw, 2); st(c, m.ea + 2, fsw(c), 2); st(c, m.ea + 4, c->fused, 1); st(c, m.ea + 24, c->mxcsr, 4); st(c, m.ea + 28, 0xFFFF, 4);
            EACH(8) st80(c, m.ea + 32 + i * 16, ST(i));
            EACH(16) stx(c, m.ea + 160 + i * 16, &c->x[i]);
        } else if (g == 1) {
            c->fcw = (u16)ld2(c, m.ea); c->ftop = ld2(c, m.ea + 2) >> 11 & 7; c->fused = (u8)ld1(c, m.ea + 4); c->mxcsr = (u32)ld4(c, m.ea + 24);
            EACH(8) ST(i) = ld80(c, m.ea + 32 + i * 16);
            EACH(16) c->x[i] = ldx(c, m.ea + 160 + i * 16);
        } else if (g == 2) c->mxcsr = (u32)ld4(c, m.ea);
        else if (g == 3) st(c, m.ea, c->mxcsr, 4);
        else if (g != 7) return 0;
        break;
    }
    case 0xC7: {
        MODRM(0);
        int g = m.reg & 7;
        if (m.mod == 3) return 0;
        if (g != 1) return 0;
        if (REXW) {
            u64 lo = ld8(c, m.ea), hi = ld8(c, m.ea + 8);
            if (lo == c->r[RAX] && hi == c->r[RDX]) { st(c, m.ea, c->r[RBX], 8); st(c, m.ea + 8, c->r[RCX], 8); c->zr = 0; } else { c->r[RAX] = lo; c->r[RDX] = hi; c->zr = 1; }
        } else {
            u64 v = ld8(c, m.ea), w = (u32)c->r[RAX] | c->r[RDX] << 32;
            if (v == w) { st(c, m.ea, (u32)c->r[RBX] | c->r[RCX] << 32, 8); c->zr = 0; } else { c->r[RAX] = (u32)v; c->r[RDX] = v >> 32; c->zr = 1; }
        }
        break;
    }
    case 0xC3: { MODRM(0); st(c, m.ea, c->r[m.reg], REXW ? 8 : 4); break; }
    default: return 0;
    }
    *ipp = ip;
    return 1;
}
static NOINL void string_op(Cpu *c, int op, int rep, int sz, int asz, u64 seg) {
    i64 dl = c->df ? -sz : sz;
    (void)asz;
    int cmp = op == 0xA6 || op == 0xAE;
    /* fast block moves and fills */
    if (rep && !cmp && !c->df && (op == 0xA4 || op == 0xAA)) {
        while (c->r[RCX]) {
            u64 di = c->r[RDI], si = c->r[RSI] + seg, n = c->r[RCX] * sz, k = 4096 - (di & 4095);
            if (op == 0xA4 && 4096 - (si & 4095) < k) k = 4096 - (si & 4095);
            if (n < k) k = n;
            k -= k % sz;
            if (!k) break;
            u8 *d = hw(c, di, 1);
            if (!d && !(d = slow(c, di, 1))) return;
            else if (!hw(c, di, 1)) return;
            d = hw(c, di, 1);
            if (op == 0xA4) {
                u8 *s = hr(c, si, 1);
                if (!s) { if (!slow(c, si, 0)) return; s = hr(c, si, 1); }
                d = hw(c, di, 1);
                if (!d) { slow(c, di, 1); d = hw(c, di, 1); s = hr(c, si, 1); }
                if (!s || !d) break;                                 /* the two pages share a TLB slot */
                if (d > s && d < s + k) for (u64 i = 0; i < k; i++) d[i] = s[i]; else memcpy(d, s, k);
                c->r[RSI] += k;
            } else {
                u64 v = c->r[RAX];
                if (sz == 1) memset(d, (int)(u8)v, k); else for (u64 i = 0; i < k; i++) d[i] = (u8)(v >> (i % sz * 8));
            }
            c->r[RDI] += k;
            c->r[RCX] -= k / sz;
        }
        if (!c->r[RCX]) return;
    }
    for (;;) {
        if (rep) { if (!c->r[RCX]) return; }
        switch (op) {
        case 0xA4: st(c, c->r[RDI], ld(c, c->r[RSI] + seg, sz), sz); if (c->exc) return; c->r[RSI] += dl; c->r[RDI] += dl; break;
        case 0xA6: { u64 a = ld(c, c->r[RSI] + seg, sz), b = ld(c, c->r[RDI], sz); if (c->exc) return; sub(c, a, b, 0, sz); c->r[RSI] += dl; c->r[RDI] += dl; break; }
        case 0xAA: st(c, c->r[RDI], c->r[RAX], sz); if (c->exc) return; c->r[RDI] += dl; break;
        case 0xAC: { u64 v = ld(c, c->r[RSI] + seg, sz); if (c->exc) return; sr(c, RAX, v, sz, 1); c->r[RSI] += dl; break; }
        case 0xAE: { u64 b = ld(c, c->r[RDI], sz); if (c->exc) return; sub(c, c->r[RAX], b, 0, sz); c->r[RDI] += dl; break; }
        }
        if (!rep) return;
        c->r[RCX]--;
        if (cmp && (rep == 0xF3 ? c->zr != 0 : c->zr == 0)) return;
    }
}
static NOINL int muldiv(Cpu *c, int g, u64 v, int sz) {
    u64 *ax = &c->r[RAX], *dx = &c->r[RDX];
    if (g == 4 || g == 5) {
        if (sz == 8) {
            unsigned __int128 p = g == 4 ? (unsigned __int128)*ax * v : (unsigned __int128)((__int128)(i64)*ax * (i64)v);
            *ax = (u64)p; *dx = (u64)(p >> 64);
            c->cf = c->of = g == 4 ? *dx != 0 : *dx != (u64)((i64)*ax >> 63);
        } else {
            u64 a = g == 4 ? *ax & mk(sz) : (u64)sx(*ax, sz), p = a * (g == 4 ? v : (u64)sx(v, sz));
            if (sz == 1) *ax = (*ax & ~0xFFFFull) | (u16)p; else { sr(c, RAX, p, sz, 1); sr(c, RDX, p >> (sz * 8), sz, 1); }
            c->cf = c->of = g == 4 ? (p >> (sz * 8) & mk(sz)) != 0 : (i64)p != sx(p, sz);
        }
        return 1;
    }
    if (!v) return 0;
    if (g == 6) {
        if (sz == 8) {
            if (*dx >= v) return 0;
            u64 q, r;
            if (!*dx) { q = *ax / v; r = *ax % v; }
            else {                                                   /* 128 / 64, bit by bit: no compiler runtime here */
                u64 hi = *dx, lo = *ax;
                q = 0;
                for (int i = 0; i < 64; i++) { u64 top = hi >> 63; hi = hi << 1 | lo >> 63; lo <<= 1; q <<= 1; if (top || hi >= v) { hi -= v; q |= 1; } }
                r = hi;
            }
            *ax = q; *dx = r;
        } else {
            u64 n = sz == 1 ? *ax & 0xFFFF : (*dx & mk(sz)) << (sz * 8) | (*ax & mk(sz)), q = n / v, r = n % v;
            if (q > mk(sz)) return 0;
            if (sz == 1) *ax = (*ax & ~0xFFFFull) | q | r << 8; else { sr(c, RAX, q, sz, 1); sr(c, RDX, r, sz, 1); }
        }
    } else {
        if (sz == 8) {
            int nn = (i64)*dx < 0, nv = (i64)v < 0;
            u64 hi = *dx, lo = *ax, dv = nv ? -v : v, q, r;
            if (nn) { lo = -lo; hi = ~hi + !lo; }
            if (hi >= dv) return 0;
            if (!hi) { q = lo / dv; r = lo % dv; }
            else { q = 0; for (int i = 0; i < 64; i++) { u64 top = hi >> 63; hi = hi << 1 | lo >> 63; lo <<= 1; q <<= 1; if (top || hi >= dv) { hi -= dv; q |= 1; } } r = hi; }
            if (nn != nv ? q > 1ull << 63 : q >> 63) return 0;
            *ax = nn != nv ? -q : q; *dx = nn ? -r : r;
        } else {
            i64 n = sz == 1 ? (i16)*ax : sz == 2 ? (i32)((u32)(u16)*dx << 16 | (u16)*ax) : (i64)(*dx << 32 | (u32)*ax), dv = sx(v, sz);
            if (dv == -1 && n == (i64)(1ull << 63)) return 0;
            i64 q = n / dv, r = n % dv;
            if (q != sx((u64)q, sz)) return 0;
            if (sz == 1) *ax = (*ax & ~0xFFFFull) | (u8)q | (u64)(u8)r << 8; else { sr(c, RAX, (u64)q, sz, 1); sr(c, RDX, (u64)r, sz, 1); }
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- the main loop */
int x64_run(Cpu *c, u32 budget) {
    u8 edge[32];
    const u8 *cpg = 0;
    u64 cpn = ~0ull;
    u32 left = budget;
    c->exc = 0;
    while (left--) {
        u64 pn = c->rip >> 12;
        if (pn != cpn) {
            cpg = sp_page(c->sp, c->rip, P_X);
            if (!cpg) { c->exc = c->rip - THUNK_BASE < THUNK_MAX * 16ull ? X_THUNK : X_FETCH; c->fa = c->rip; left++; break; }
            cpn = pn;
        }
        u32 off = (u32)(c->rip & 4095);
        const u8 *ip = cpg + off;
        if (off > 4096 - 16) {
            u32 k = 4096 - off;
            memset(edge, 0x06, sizeof edge);                         /* an invalid opcode, if the next page is missing */
            memcpy(edge, ip, k);
            u8 *nx = sp_page(c->sp, c->rip + k, P_X);
            if (nx) memcpy(edge + k, nx, 16);
            ip = edge;
        }
        const u8 *ip0 = ip;
        int rex = 0, osz = 0, rep = 0, asz = 0;
        u64 seg = 0;
        M m;
        int op;
        for (;;) {
            op = *ip++;
            if (op == 0x66) osz = 1;
            else if (op == 0xF3 || op == 0xF2) rep = op;
            else if (op == 0x64) seg = c->fsb;
            else if (op == 0x65) seg = c->gsb;
            else if (op == 0x67) asz = 1;
            else if (op == 0xF0 || op == 0x2E || op == 0x36 || op == 0x3E || op == 0x26) ;
            else break;
            if (ip - ip0 > 14) ILL;
        }
        if ((op & 0xF0) == 0x40) { rex = op; op = *ip++; }
        u64 next;
#define NEXT(x) do { next = (x); goto jump; } while (0)
#define HERE (c->rip + (u64)(ip - ip0))
        switch (op) {
#define ALUROW(b, n) \
        case b: { MODRM(0); u64 y = gr(c, m.reg, 1, rex), r = alu(c, n, RD(1), y, 1); if (n != 7) WR(r, 1); break; } \
        case b + 1: { MODRM(0); int z = OPSZ; u64 y = gr(c, m.reg, z, 1), r = alu(c, n, RD(z), y, z); if (n != 7) WR(r, z); break; } \
        case b + 2: { MODRM(0); u64 y = RD(1), r = alu(c, n, gr(c, m.reg, 1, rex), y, 1); if (n != 7) sr(c, m.reg, r, 1, rex); break; } \
        case b + 3: { MODRM(0); int z = OPSZ; u64 y = RD(z), r = alu(c, n, gr(c, m.reg, z, 1), y, z); if (n != 7) sr(c, m.reg, r, z, 1); break; } \
        case b + 4: { u64 y = F8(), r = alu(c, n, c->r[RAX], y, 1); if (n != 7) sr(c, RAX, r, 1, 1); break; } \
        case b + 5: { int z = OPSZ; u64 y = z == 2 ? F16() : (u64)(i64)(i32)F32(), r = alu(c, n, c->r[RAX], y, z); if (n != 7) sr(c, RAX, r, z, 1); break; }
        ALUROW(0x00, 0) ALUROW(0x08, 1) ALUROW(0x10, 2) ALUROW(0x18, 3) ALUROW(0x20, 4) ALUROW(0x28, 5) ALUROW(0x30, 6) ALUROW(0x38, 7)
        case 0x50 ... 0x57: PUSH(c->r[(op & 7) | (rex & 1) << 3]); break;
        case 0x58 ... 0x5F: { u64 v = ld8(c, c->r[RSP]); c->r[RSP] += 8; if (c->exc) { c->r[RSP] -= 8; break; } c->r[(op & 7) | (rex & 1) << 3] = v; break; }
        case 0x63: { MODRM(0); u64 v = (u64)(i64)(i32)RD(4); sr(c, m.reg, v, OPSZ, 1); break; }
        case 0x68: { u64 v = (u64)(i64)(i32)F32(); PUSH(v); break; }
        case 0x6A: { u64 v = (u64)(i64)(i8)F8(); PUSH(v); break; }
        case 0x69: case 0x6B: {
            int z = OPSZ;
            MODRM(op == 0x6B ? 1 : z == 2 ? 2 : 4);
            i64 a = sx(RD(z), z), b = op == 0x6B ? (i8)F8() : z == 2 ? (i16)F16() : (i32)F32();
            __int128 p = (__int128)a * b;
            c->cf = c->of = p != (__int128)sx((u64)p, z);
            sr(c, m.reg, (u64)p, z, 1);
            break;
        }
        case 0x70 ... 0x7F: { i64 d = (i8)F8(); if (cond(c, op & 15)) NEXT(HERE + d); break; }
        case 0x80: { MODRM(1); u64 a = RD(1), y = F8(); int n = m.reg & 7; u64 r = alu(c, n, a, y, 1); if (n != 7) WR(r, 1); break; }
        case 0x81: { int z = OPSZ; MODRM(z == 2 ? 2 : 4); u64 a = RD(z), y = z == 2 ? F16() : (u64)(i64)(i32)F32(); int n = m.reg & 7; u64 r = alu(c, n, a, y, z); if (n != 7) WR(r, z); break; }
        case 0x83: { int z = OPSZ; MODRM(1); u64 a = RD(z), y = (u64)(i64)(i8)F8(); int n = m.reg & 7; u64 r = alu(c, n, a, y, z); if (n != 7) WR(r, z); break; }
        case 0x84: MODRM(0); logic(c, RD(1) & gr(c, m.reg, 1, rex), 1); break;
        case 0x85: { MODRM(0); int z = OPSZ; logic(c, RD(z) & c->r[m.reg], z); break; }
        case 0x86: { MODRM(0); u64 a = RD(1), b = gr(c, m.reg, 1, rex); WR(b, 1); if (!c->exc) sr(c, m.reg, a, 1, rex); break; }
        case 0x87: { MODRM(0); int z = OPSZ; u64 a = RD(z), b = gr(c, m.reg, z, 1); WR(b, z); if (!c->exc) sr(c, m.reg, a, z, 1); break; }
        case 0x88: MODRM(0); WR(gr(c, m.reg, 1, rex), 1); break;
        case 0x89: { MODRM(0); int z = OPSZ; WR(gr(c, m.reg, z, 1), z); break; }
        case 0x8A: { MODRM(0); u64 v = RD(1); sr(c, m.reg, v, 1, rex); break; }
        case 0x8B: { MODRM(0); int z = OPSZ; u64 v = RD(z); if (c->exc) break; sr(c, m.reg, v, z, 1); break; }
        case 0x8C: { static const u8 sel[8] = {0x2B, 0x33, 0x2B, 0x2B, 0, 0, 0, 0}; MODRM(0); if (m.mod == 3) sr(c, m.rm, sel[m.reg & 7], OPSZ, 1); else st(c, m.ea, sel[m.reg & 7], 2); break; }
        case 0x8D: { seg = 0; MODRM(0); if (m.mod == 3) ILL; sr(c, m.reg, m.ea, OPSZ, 1); break; }
        case 0x8E: MODRM(0); break;
        case 0x8F: { u64 v = ld8(c, c->r[RSP]); c->r[RSP] += 8; MODRM(0); WR(v, 8); break; }
        case 0x90: if (!(rex & 1)) break; /* fall through */
        case 0x91 ... 0x97: { int z = OPSZ, r = (op & 7) | (rex & 1) << 3; u64 a = gr(c, RAX, z, 1), b = gr(c, r, z, 1); sr(c, RAX, b, z, 1); sr(c, r, a, z, 1); break; }
        case 0x98: if (REXW) c->r[RAX] = (u64)(i64)(i32)c->r[RAX]; else if (osz) sr(c, RAX, (u64)(i8)c->r[RAX], 2, 1); else sr(c, RAX, (u64)(i16)c->r[RAX], 4, 1); break;
        case 0x99: { int z = OPSZ; sr(c, RDX, sx(c->r[RAX], z) < 0 ? ~0ull : 0, z, 1); break; }
        case 0x9B: break;
        case 0x9C: PUSH(x64_flags(c)); break;
        case 0x9D: x64_setflags(c, ld8(c, c->r[RSP])); c->r[RSP] += 8; break;
        case 0x9E: { u8 o = c->of; x64_setflags(c, (c->r[RAX] >> 8 & 0xD5) | (u64)c->df << 10); c->of = o; break; }
        case 0x9F: c->r[RAX] = (c->r[RAX] & ~0xFF00ull) | (x64_flags(c) & 0xD7) << 8; break;
        case 0xA0: { u64 a = F64() + seg, v = ld1(c, a); sr(c, RAX, v, 1, 1); break; }
        case 0xA1: { int z = OPSZ; u64 a = F64() + seg, v = ld(c, a, z); sr(c, RAX, v, z, 1); break; }
        case 0xA2: { u64 a = F64() + seg; st(c, a, c->r[RAX], 1); break; }
        case 0xA3: { int z = OPSZ; u64 a = F64() + seg; st(c, a, c->r[RAX], z); break; }
        case 0xA4: case 0xA6: case 0xAA: case 0xAC: case 0xAE: string_op(c, op, rep, 1, asz, seg); break;
        case 0xA5: case 0xA7: case 0xAB: case 0xAD: case 0xAF: string_op(c, op - 1, rep, OPSZ, asz, seg); break;
        case 0xA8: logic(c, c->r[RAX] & F8(), 1); break;
        case 0xA9: { int z = OPSZ; u64 y = z == 2 ? F16() : (u64)(i64)(i32)F32(); logic(c, c->r[RAX] & y, z); break; }
        case 0xB0 ... 0xB7: { u64 v = F8(); sr(c, (op & 7) | (rex & 1) << 3, v, 1, rex); break; }
        case 0xB8 ... 0xBF: { int r = (op & 7) | (rex & 1) << 3; if (REXW) c->r[r] = F64(); else if (osz) sr(c, r, F16(), 2, 1); else c->r[r] = F32(); break; }
        case 0xC0: { MODRM(1); u64 a = RD(1); u32 n = F8(); if (n & 31) { a = shift(c, m.reg & 7, a, n, 1); WR(a, 1); } break; }
        case 0xC1: { MODRM(1); int z = OPSZ; u64 a = RD(z); u32 n = F8(); a = shift(c, m.reg & 7, a, n, z); WR(a, z); break; }
        case 0xC2: { u32 n = F16(); u64 a = ld8(c, c->r[RSP]); if (c->exc) break; c->r[RSP] += 8 + n; NEXT(a); }
        case 0xC3: { u64 a = ld8(c, c->r[RSP]); if (c->exc) break; c->r[RSP] += 8; NEXT(a); }
        case 0xC6: { MODRM(1); u64 v = F8(); WR(v, 1); break; }
        case 0xC7: { int z = OPSZ; MODRM(z == 2 ? 2 : 4); u64 v = z == 2 ? F16() : (u64)(i64)(i32)F32(); WR(v, z); break; }
        case 0xC8: { u32 n = F16(); F8(); PUSH(c->r[RBP]); c->r[RBP] = c->r[RSP]; c->r[RSP] -= n; break; }
        case 0xC9: { u64 v = ld8(c, c->r[RBP]); if (c->exc) break; c->r[RSP] = c->r[RBP] + 8; c->r[RBP] = v; break; }
        case 0xCC: c->rip = HERE; c->exc = X_INT3; goto out;
        case 0xCD: c->intn = F8(); c->rip = HERE; c->exc = X_INTN; goto out;
        case 0xD0: { MODRM(0); u64 a = shift(c, m.reg & 7, RD(1), 1, 1); WR(a, 1); break; }
        case 0xD1: { MODRM(0); int z = OPSZ; u64 a = shift(c, m.reg & 7, RD(z), 1, z); WR(a, z); break; }
        case 0xD2: { MODRM(0); u64 a = shift(c, m.reg & 7, RD(1), (u32)c->r[RCX] & 0xFF, 1); WR(a, 1); break; }
        case 0xD3: { MODRM(0); int z = OPSZ; u64 a = shift(c, m.reg & 7, RD(z), (u32)c->r[RCX] & 0xFF, z); WR(a, z); break; }
        case 0xD8 ... 0xDF: MODRM(0); if (!x87(c, op, m.mod, m.reg & 7, m.rm & 7, m.ea)) ILL; break;
        case 0xE0 ... 0xE2: { i64 d = (i8)F8(); u64 n = --c->r[RCX]; if (n && (op == 0xE2 || (op == 0xE1) == !c->zr)) NEXT(HERE + d); break; }
        case 0xE3: { i64 d = (i8)F8(); if (!(asz ? (u32)c->r[RCX] : c->r[RCX])) NEXT(HERE + d); break; }
        case 0xE8: { i64 d = (i32)F32(); u64 h = HERE; PUSH(h); if (c->exc) break; NEXT(h + d); }
        case 0xE9: { i64 d = (i32)F32(); NEXT(HERE + d); }
        case 0xEB: { i64 d = (i8)F8(); NEXT(HERE + d); }
        case 0xF5: c->cf ^= 1; break;
        case 0xF8: c->cf = 0; break;
        case 0xF9: c->cf = 1; break;
        case 0xFC: c->df = 0; break;
        case 0xFD: c->df = 1; break;
        case 0xF6: case 0xF7: {
            int z = op == 0xF6 ? 1 : OPSZ;
            int g = *ip >> 3 & 7;
            MODRM(g < 2 ? (z == 1 ? 1 : z == 2 ? 2 : 4) : 0);
            u64 a = RD(z);
            if (g < 2) { u64 y = z == 1 ? F8() : z == 2 ? F16() : (u64)(i64)(i32)F32(); logic(c, a & y, z); }
            else if (g == 2) WR(~a, z);
            else if (g == 3) { u64 r = sub(c, 0, a, 0, z); WR(r, z); }
            else { if (c->exc) break; if (!muldiv(c, g, a, z)) { c->exc = X_DIV; goto out; } }
            break;
        }
        case 0xFE: case 0xFF: {
            int z = op == 0xFE ? 1 : OPSZ;
            MODRM(0);
            int g = m.reg & 7;
            if (g < 2) { u8 cf = c->cf; u64 a = RD(z); a = g ? sub(c, a, 1, 0, z) : add(c, a, 1, 0, z); c->cf = cf; WR(a, z); break; }
            if (op == 0xFE) ILL;
            if (g == 2) { u64 t = RD(8), h = HERE; if (c->exc) break; PUSH(h); if (c->exc) break; NEXT(t); }
            if (g == 4) { u64 t = RD(8); if (c->exc) break; NEXT(t); }
            if (g == 6) { u64 t = RD(8); PUSH(t); break; }
            ILL;
        }
        case 0x0F: {
            int o2 = *ip;
            switch (o2) {
            case 0x05: ip++; c->r[RCX] = HERE; c->r[R11] = x64_flags(c); c->rip = HERE; c->exc = X_SYSCALL; goto out;
            case 0x0B: ILL;
            case 0x0D: case 0x18 ... 0x1F: ip++; MODRM(0); break;
            case 0x40 ... 0x4F: { ip++; MODRM(0); int z = OPSZ; u64 v = RD(z); if (cond(c, o2 & 15)) sr(c, m.reg, v, z, 1); else if (z == 4) c->r[m.reg] = (u32)c->r[m.reg]; break; }
            case 0x80 ... 0x8F: { ip++; i64 d = (i32)F32(); if (cond(c, o2 & 15)) NEXT(HERE + d); break; }
            case 0x90 ... 0x9F: ip++; MODRM(0); WR(cond(c, o2 & 15), 1); break;
            case 0xA0: case 0xA8: ip++; PUSH(0); break;
            case 0xA1: case 0xA9: ip++; c->r[RSP] += 8; break;
            case 0xA3: case 0xAB: case 0xB3: case 0xBB: case 0xBA: {
                ip++;
                int z = OPSZ, g;
                i64 n;
                if (o2 == 0xBA) { MODRM(1); g = m.reg & 3; if ((m.reg & 7) < 4) ILL; n = *ip & (z * 8 - 1); }
                else { MODRM(0); g = o2 >> 3 & 3; n = sx(c->r[m.reg], z); if (m.mod != 3) m.ea += (u64)((n >> (z == 8 ? 6 : z == 4 ? 5 : 4)) * z); n &= z * 8 - 1; }
                u64 a = RD(z), b = 1ull << n;
                if (o2 == 0xBA) ip++;
                c->cf = (a & b) != 0;
                if (g == 1) WR(a | b, z); else if (g == 2) WR(a & ~b, z); else if (g == 3) WR(a ^ b, z);
                break;
            }
            case 0xA4: case 0xA5: case 0xAC: case 0xAD: {
                ip++;
                int z = OPSZ, bits = z * 8, imm = !(o2 & 1);
                MODRM(imm);
                u64 a = RD(z), b = gr(c, m.reg, z, 1), r;
                u32 n = (imm ? F8() : (u32)c->r[RCX]) & (z == 8 ? 63 : 31);
                if (!n) { if (z == 4 && m.mod == 3) WR(a, z); break; }
                if (z == 2 && n > 16) n &= 15;
                if (o2 < 0xA8) { r = (a << n | b >> (bits - n)) & mk(z); c->cf = a >> (bits - n) & 1; }
                else { r = (a >> n | b << (bits - n)) & mk(z); c->cf = a >> (n - 1) & 1; }
                c->of = (a ^ r) >> (bits - 1) & 1;
                c->af = 0;
                szp(c, r, z);
                WR(r, z);
                break;
            }
            case 0xAF: { ip++; MODRM(0); int z = OPSZ; __int128 p = (__int128)sx(c->r[m.reg], z) * sx(RD(z), z); c->cf = c->of = p != (__int128)sx((u64)p, z); if (c->exc) break; sr(c, m.reg, (u64)p, z, 1); break; }
            case 0xB0: case 0xB1: { ip++; MODRM(0); int z = o2 == 0xB0 ? 1 : OPSZ; u64 a = RD(z); sub(c, c->r[RAX], a, 0, z); if (!c->zr) WR(gr(c, m.reg, z, z == 1 ? rex : 1), z); else sr(c, RAX, a, z, 1); break; }
            case 0xB6: { ip++; MODRM(0); u64 v = RD(1); if (osz && !REXW) sr(c, m.reg, v, 2, 1); else c->r[m.reg] = v; break; }
            case 0xB7: { ip++; MODRM(0); u64 v = RD(2); c->r[m.reg] = v; break; }
            case 0xBE: { ip++; MODRM(0); u64 v = (u64)(i64)(i8)RD(1); sr(c, m.reg, v, OPSZ, 1); break; }
            case 0xBF: { ip++; MODRM(0); u64 v = (u64)(i64)(i16)RD(2); sr(c, m.reg, v, OPSZ, 1); break; }
            case 0xB8: { ip++; if (rep != 0xF3) ILL; MODRM(0); int z = OPSZ; u64 v = RD(z); int n = 0; while (v) { v &= v - 1; n++; } logic(c, n, z); c->pb = 1; c->sr = 0; sr(c, m.reg, n, z, 1); break; }
            case 0xBC: case 0xBD: {                                  /* bsf/bsr; tzcnt/lzcnt are not in our CPUID, and old CPUs run them as bsf/bsr */
                ip++; MODRM(0);
                int z = OPSZ;
                u64 v = RD(z);
                c->cf = c->of = c->af = 0;
                szp(c, v, z);
                if (v) sr(c, m.reg, o2 == 0xBC ? __builtin_ctzll(v) : 63 - __builtin_clzll(v), z, 1);
                else if (z == 4) c->r[m.reg] = (u32)c->r[m.reg];
                break;
            }
            case 0xC0: case 0xC1: { ip++; MODRM(0); int z = o2 == 0xC0 ? 1 : OPSZ, rx = z == 1 ? rex : 1; u64 a = RD(z), b = gr(c, m.reg, z, rx), r = add(c, a, b, 0, z); if (m.mod == 3) { sr(c, m.reg, a, z, rx); WR(r, z); } else { WR(r, z); if (!c->exc) sr(c, m.reg, a, z, rx); } break; }
            case 0xC8 ... 0xCF: { ip++; int r = (o2 & 7) | (rex & 1) << 3; if (REXW) c->r[r] = __builtin_bswap64(c->r[r]); else c->r[r] = __builtin_bswap32((u32)c->r[r]); break; }
            default: if (!op0f(c, &ip, ip0, rex, osz, rep, asz, seg)) ILL;
            }
            break;
        }
        default: ILL;
        }
        if (c->exc) { left++; break; }
        c->rip = HERE;
        continue;
jump:
        c->rip = next;
    }
out:
    if ((int)left < 0) left = 0;
    c->n += budget - left;
    (void)junk;
    return c->exc;
}
