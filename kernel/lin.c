/* Tandem OS - Linux beside Tandem. A small computer made of software, written from the RISC-V manuals (RV64GC, Sv39), on which an unchanged Linux
 * kernel runs while the desktop goes on. It has one processor, memory, a timer, an interrupt controller (PLIC) and a serial port (16550); what a
 * RISC-V board's firmware does (SBI) is done here too. Linux only ever sees the memory set aside for it: every address is checked. */
#include "lin.h"
typedef long long s64;
#define RAMAT 0x80000000ull
#define UART 0x10000000ull
#define PLIC 0x0C000000ull
#define NT 256
typedef struct { u64 tag; u8 *p; } Tl;
static struct {
    u64 x[32], f[32], pc, fpage; u8 *fp;
    u64 sstatus, stvec, sscratch, sepc, scause, stval, satp, sie, sip, scounteren, senvcfg, tcmp, res, ninst; u32 fcsr;
    int s, resok, hasu, idle, off;                                            /* s: supervisor mode; hasu: the S side of the table holds pages of programs */
    Tl t[2][3][NT];                                                           /* [supervisor][fetch, load, store] */
    u8 *ram; u64 size;
    u8 rx[256]; u32 rh, rt; u8 ier, lcr, mcr, scr, thre;
    u32 pend, claimed, en, prio, thr;
    void (*out)(void *, const char *, int); void *ctx; char ob[256]; int on;
} c;
static u16 cinit; static u32 *ctab;                                          /* the short 16-bit instructions, written out as 32-bit ones */
u64 plat_ns(void);
static u64 now(void) { return plat_ns() / 100; }                              /* 10 MHz */
static void flushtl(void) { for (int a = 0; a < 2; a++) for (int b = 0; b < 3; b++) for (int i = 0; i < NT; i++) c.t[a][b][i].tag = ~0ull; c.fpage = ~0ull; c.hasu = 0; }
static void oflush(void) { if (c.on && c.out) c.out(c.ctx, c.ob, c.on); c.on = 0; }
static void put(char ch) { c.ob[c.on++] = ch; if (c.on == sizeof c.ob) oflush(); }

/* ---------------------------------------------------------------- devices */
static void lines(void) {                                                     /* what the serial port wants to say to the processor */
    int want = ((c.ier & 1) && c.rh != c.rt) || ((c.ier & 2) && c.thre);
    if (want && !(c.claimed & 1u << 10)) c.pend |= 1u << 10; else if (!want) c.pend &= ~(1u << 10);
    if ((c.pend & c.en) && c.prio > c.thr) c.sip |= 1u << 9; else c.sip &= ~(1ull << 9);
}
static u32 ioread(u64 a) {
    if (a >= UART && a < UART + 8) {
        u32 v = 0;
        switch (a - UART) {
        case 0: if (c.lcr & 128) break; if (c.rh != c.rt) v = c.rx[c.rt++ & 255]; break;
        case 1: v = c.lcr & 128 ? 0 : c.ier; break;
        case 2: v = (c.ier & 1) && c.rh != c.rt ? 0xC4 : (c.ier & 2) && c.thre ? 0xC2 : 0xC1; if ((v & 15) == 2) c.thre = 0; break;
        case 3: v = c.lcr; break; case 4: v = c.mcr; break;
        case 5: v = 0x60 | (c.rh != c.rt); break; case 6: v = 0xB0; break; case 7: v = c.scr;
        }
        lines(); return v;
    }
    a -= PLIC;
    if (a == 40) return c.prio; if (a == 0x1000) return c.pend; if (a == 0x2000) return c.en; if (a == 0x200000) return c.thr;
    if (a == 0x200004) { u32 v = 0; if ((c.pend & c.en & 1u << 10) && c.prio) { v = 10; c.pend &= ~(1u << 10); c.claimed |= 1u << 10; } lines(); return v; }
    return 0;
}
static void iowrite(u64 a, u32 v) {
    if (a >= UART && a < UART + 8) {
        switch (a - UART) {
        case 0: if (!(c.lcr & 128)) { put((char)v); c.thre = 1; } break;
        case 1: if (!(c.lcr & 128)) { if ((v & 2) && !(c.ier & 2)) c.thre = 1; c.ier = v & 15; } break;
        case 2: if (v & 2) c.rt = c.rh; break;
        case 3: c.lcr = (u8)v; break; case 4: c.mcr = (u8)v; break; case 7: c.scr = (u8)v;
        }
        lines(); return;
    }
    a -= PLIC;
    if (a == 40) c.prio = v & 7; else if (a == 0x2000) c.en = v; else if (a == 0x200000) c.thr = v & 7; else if (a == 0x200004 && v < 32) c.claimed &= ~(1u << v);
    lines();
}

/* ---------------------------------------------------------------- memory. 0 is fine, otherwise the cause of the exception */
static u8 *ramp(u64 pa, u64 n) { return pa >= RAMAT && pa - RAMAT < c.size && n <= c.size - (pa - RAMAT) ? c.ram + (pa - RAMAT) : 0; }
static const u8 pf[3] = {12, 13, 15}, af[3] = {1, 5, 7};
static int walk(u64 va, int ty, u64 *pa, int *upage) {
    *upage = 0;
    if (!(c.satp >> 60)) { *pa = va; return 0; }
    if ((s64)(va << 25) >> 25 != (s64)va) return pf[ty];
    u64 at = (c.satp & 0xFFFFFFFFFFFull) << 12;
    for (int l = 2; l >= 0; l--) {
        u8 *q = ramp(at + ((va >> (12 + 9 * l)) & 511) * 8, 8); if (!q) return af[ty];
        u64 e; __builtin_memcpy(&e, q, 8);
        if (!(e & 1) || (!(e & 2) && (e & 4)) || e >> 54) return pf[ty];
        if (!(e & 10)) { at = (e >> 10 & 0xFFFFFFFFFFFull) << 12; continue; }
        if (e & 16) { *upage = 1; if (c.s && (!ty || !(c.sstatus & 1 << 18))) return pf[ty]; } else if (!c.s) return pf[ty];
        if (ty == 0 ? !(e & 8) : ty == 2 ? !(e & 4) : !(e & 2) && !((c.sstatus & 1 << 19) && (e & 8))) return pf[ty];
        u64 low = (1ull << (9 * l)) - 1, ppn = e >> 10 & 0xFFFFFFFFFFFull; if (ppn & low) return pf[ty];
        u64 w = e | 64 | (ty == 2 ? 128 : 0); if (w != e) __builtin_memcpy(q, &w, 8);
        *pa = (ppn | (va >> 12 & low)) << 12 | (va & 4095); return 0;
    }
    return pf[ty];
}
static __attribute__((noinline)) int slow(u64 va, int n, void *d, int ty) {
    if ((va & 4095) + (u64)n > 4096) { for (int i = 0; i < n; i++) { int e = slow(va + (u64)i, 1, (u8 *)d + i, ty); if (e) return e; } return 0; }     /* over the edge of a page */
    u64 pa; int up, e = walk(va, ty, &pa, &up); if (e) { c.stval = va; return e; }
    u8 *p = ramp(pa, (u64)n);
    if (p) {
        u8 *pg = ramp(pa & ~4095ull, 4096);
        if (pg) { Tl *t = &c.t[c.s][ty][va >> 12 & (NT - 1)]; t->tag = va >> 12; t->p = pg; if (up && c.s) c.hasu = 1; }
        if (ty == 2) memcpy(p, d, (size_t)n); else memcpy(d, p, (size_t)n);
        return 0;
    }
    if ((pa >= UART && pa < UART + 8) || (pa >= PLIC && pa < PLIC + 0x4000000)) { if (ty == 2) { u32 v = 0; memcpy(&v, d, n < 4 ? (size_t)n : 4); iowrite(pa, v); } else { u64 v = ioread(pa); memcpy(d, &v, (size_t)n); } return 0; }
    c.stval = va; return af[ty];
}
#define ACC(name, ty, copy) static inline __attribute__((always_inline)) int name(u64 va, void *d, int n) { \
    const Tl *t = &c.t[c.s][ty][va >> 12 & (NT - 1)]; u64 o = va & 4095; if (t->tag == va >> 12 && o + (u64)n <= 4096) { copy; return 0; } return slow(va, n, d, ty); }
ACC(ld, 1, __builtin_memcpy(d, t->p + o, (size_t)n))
ACC(st, 2, __builtin_memcpy(t->p + o, d, (size_t)n))

/* ---------------------------------------------------------------- exceptions and interrupts */
static void trap(u64 cause, u64 pc, u64 val) {
    c.scause = cause; c.sepc = pc; c.stval = val;
    c.sstatus = (c.sstatus & ~0x122ull) | (c.s ? 0x100 : 0) | (c.sstatus & 2 ? 0x20 : 0);
    c.s = 1; c.fpage = ~0ull; c.pc = (c.stvec & ~3ull) + ((c.stvec & 1) && cause >> 63 ? (cause & 63) * 4 : 0);
}
static int irq(void) {
    if (now() >= c.tcmp) c.sip |= 32;
    u64 p = c.sip & c.sie; if (!p) return 0;
    c.idle = 0;
    if (c.s && !(c.sstatus & 2)) return 0;
    int k = p & 1 << 9 ? 9 : p & 2 ? 1 : 5; trap(1ull << 63 | (u64)k, c.pc, 0); return 1;
}
static void sbi(void) {
    u64 e = c.x[17], f = c.x[16], a = c.x[10], v = 0; s64 r = 0;
    switch (e) {
    case 0x10: if (f == 0) v = 2u << 24; else if (f == 1) v = 0x7A; else if (f == 2) v = 1; else if (f == 3) v = a == 0x10 || a == 0x54494D45 || a == 0x735049 || a == 0x52464E43 || a == 0x53525354 || a == 0x4442434E; break;
    case 0: case 0x54494D45: c.tcmp = a; c.sip &= ~32ull; break;
    case 1: put((char)a); break;
    case 2: r = c.rh != c.rt ? c.rx[c.rt++ & 255] : -1; break;
    case 0x735049: c.sip |= 2; break;
    case 0x52464E43: flushtl(); break;
    case 0x4442434E: if (f == 0) { u8 *p = ramp(c.x[11], a); if (!p) { r = -3; break; } for (u64 i = 0; i < a; i++) put((char)p[i]); v = a; } else if (f == 2) put((char)a); break;
    case 8: case 0x53525354: c.off = 1; break;
    default: r = -2;
    }
    c.x[10] = (u64)r; if (e >= 0x10) c.x[11] = v;
}

/* ---------------------------------------------------------------- control registers. 0: there is none like that */
#define SMASK 0xC6122ull
static int csrr(u32 n, u64 *v) {
    if (n >= 0x100 && n < 0x200 && !c.s) return 0;
    switch (n) {
    case 1: *v = c.fcsr & 31; break; case 2: *v = c.fcsr >> 5 & 7; break; case 3: *v = c.fcsr; break;
    case 0xC00: case 0xC02: *v = c.ninst; break; case 0xC01: *v = now(); break;
    case 0x100: *v = c.sstatus | 2ull << 32 | ((c.sstatus >> 13 & 3) == 3 ? 1ull << 63 : 0); break;
    case 0x104: *v = c.sie; break; case 0x105: *v = c.stvec; break; case 0x106: *v = c.scounteren; break; case 0x10A: *v = c.senvcfg; break;
    case 0x140: *v = c.sscratch; break; case 0x141: *v = c.sepc; break; case 0x142: *v = c.scause; break; case 0x143: *v = c.stval; break; case 0x144: *v = c.sip; break; case 0x180: *v = c.satp; break;
    default: return 0;
    }
    return 1;
}
static int csrw(u32 n, u64 v) {
    switch (n) {
    case 1: c.fcsr = (c.fcsr & ~31u) | (v & 31); c.sstatus |= 3 << 13; break; case 2: c.fcsr = (c.fcsr & 31) | (u32)(v & 7) << 5; c.sstatus |= 3 << 13; break; case 3: c.fcsr = v & 255; c.sstatus |= 3 << 13; break;
    case 0x100: if ((c.sstatus ^ v) & (3u << 18) && c.hasu) flushtl(); if ((c.sstatus ^ v) & 1 << 19) flushtl(); c.sstatus = v & (SMASK | 3u << 13); break;
    case 0x104: c.sie = v & 0x222; break; case 0x105: c.stvec = v & ~2ull; break; case 0x106: c.scounteren = v & 7; break; case 0x10A: c.senvcfg = v & 1; break;
    case 0x140: c.sscratch = v; break; case 0x141: c.sepc = v & ~1ull; break; case 0x142: c.scause = v; break; case 0x143: c.stval = v; break; case 0x144: c.sip = (c.sip & ~2ull) | (v & 2); break;
    case 0x180: if (v >> 60 != 0 && v >> 60 != 8) break; c.satp = v & ~(0xFFFFull << 44); flushtl(); break;     /* only Sv39; other modes are ignored, as the manual allows */
    default: return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- 16-bit instructions -> 32-bit ones */
#define B(h, l) ((i >> (l)) & ((1u << ((h) - (l) + 1)) - 1))
static u32 I_(u32 imm, u32 rs, u32 f, u32 rd, u32 op) { return (imm & 0xFFF) << 20 | rs << 15 | f << 12 | rd << 7 | op; }
static u32 S_(u32 imm, u32 r2, u32 r1, u32 f, u32 op) { return (imm >> 5 & 127) << 25 | r2 << 20 | r1 << 15 | f << 12 | (imm & 31) << 7 | op; }
static u32 R_(u32 f7, u32 r2, u32 r1, u32 f, u32 rd, u32 op) { return f7 << 25 | r2 << 20 | r1 << 15 | f << 12 | rd << 7 | op; }
static u32 rvc(u32 i) {
    u32 f = B(15, 13), rd = B(11, 7), r2 = B(6, 2), d = B(4, 2) + 8, s = B(9, 7) + 8, im6 = B(6, 2) | (B(12, 12) ? ~31u : 0), sh = B(12, 12) << 5 | B(6, 2), w = B(5, 5) << 6 | B(12, 10) << 3 | B(6, 6) << 2, dw = B(6, 5) << 6 | B(12, 10) << 3;
    switch ((i & 3) << 3 | f) {
    case 0: { u32 n = B(10, 7) << 6 | B(12, 11) << 4 | B(5, 5) << 3 | B(6, 6) << 2; return n ? I_(n, 2, 0, d, 0x13) : 0; }
    case 1: return I_(dw, s, 3, d, 0x07); case 2: return I_(w, s, 2, d, 0x03); case 3: return I_(dw, s, 3, d, 0x03);
    case 5: return S_(dw, d, s, 3, 0x27); case 6: return S_(w, d, s, 2, 0x23); case 7: return S_(dw, d, s, 3, 0x23);
    case 8: return I_(im6, rd, 0, rd, 0x13); case 9: return rd ? I_(im6, rd, 0, rd, 0x1B) : 0; case 10: return I_(im6, 0, 0, rd, 0x13);
    case 11: if (rd == 2) { u32 n = B(4, 3) << 7 | B(5, 5) << 6 | B(2, 2) << 5 | B(6, 6) << 4 | (B(12, 12) ? ~511u : 0); return n ? I_(n, 2, 0, 2, 0x13) : 0; } return im6 ? (im6 << 12) | rd << 7 | 0x37 : 0;
    case 12: switch (B(11, 10)) {
        case 0: return R_(sh >> 5, sh & 31, s, 5, s, 0x13); case 1: return R_(32 | sh >> 5, sh & 31, s, 5, s, 0x13); case 2: return I_(im6, s, 7, s, 0x13);
        default: { static const u8 fn[4] = {0, 4, 6, 7}; u32 k = B(6, 5); if (!B(12, 12)) return R_(k ? 0 : 32, d, s, fn[k], s, 0x33); return k < 2 ? R_(k ? 0 : 32, d, s, 0, s, 0x3B) : 0; } }
    case 13: { u32 o = B(12, 12) << 11 | B(8, 8) << 10 | B(10, 9) << 8 | B(6, 6) << 7 | B(7, 7) << 6 | B(2, 2) << 5 | B(11, 11) << 4 | B(5, 3) << 1; if (B(12, 12)) o |= 0x1FF000; return (o >> 20 & 1) << 31 | (o >> 1 & 1023) << 21 | (o >> 11 & 1) << 20 | (o >> 12 & 255) << 12 | 0x6F; }
    case 14: case 15: { u32 o = B(6, 5) << 6 | B(2, 2) << 5 | B(11, 10) << 3 | B(4, 3) << 1; if (B(12, 12)) o |= 0x1F00; return (o >> 12 & 1) << 31 | (o >> 5 & 63) << 25 | s << 15 | (f == 7) << 12 | (o >> 1 & 15) << 8 | (o >> 11 & 1) << 7 | 0x63; }
    case 16: return R_(sh >> 5, sh & 31, rd, 1, rd, 0x13);
    case 17: return I_(B(4, 2) << 6 | B(12, 12) << 5 | B(6, 5) << 3, 2, 3, rd, 0x07); case 18: return rd ? I_(B(3, 2) << 6 | B(12, 12) << 5 | B(6, 4) << 2, 2, 2, rd, 0x03) : 0; case 19: return rd ? I_(B(4, 2) << 6 | B(12, 12) << 5 | B(6, 5) << 3, 2, 3, rd, 0x03) : 0;
    case 20: if (!B(12, 12)) return r2 ? R_(0, r2, 0, 0, rd, 0x33) : rd ? I_(0, rd, 0, 0, 0x67) : 0; return r2 ? R_(0, r2, rd, 0, rd, 0x33) : rd ? I_(0, rd, 0, 1, 0x67) : 0x00100073;
    case 21: return S_(B(9, 7) << 6 | B(12, 10) << 3, r2, 2, 3, 0x27); case 22: return S_(B(8, 7) << 6 | B(12, 9) << 2, r2, 2, 2, 0x23); case 23: return S_(B(9, 7) << 6 | B(12, 10) << 3, r2, 2, 3, 0x23);
    }
    return 0;
}

/* ---------------------------------------------------------------- floating point */
typedef union { u64 i; double d; } Ud; typedef union { u32 i; float f; } Uf;
static inline double gd(u64 v) { Ud u; u.i = v; return u.d; } static inline u64 pd(double d) { Ud u; u.d = d; return d != d ? 0x7FF8000000000000ull : u.i; }
static inline float gs(u64 v) { Uf u; u.i = v >> 32 == 0xFFFFFFFFu ? (u32)v : 0x7FC00000u; return u.f; } static inline u64 ps(float f) { Uf u; u.f = f; return 0xFFFFFFFF00000000ull | (f != f ? 0x7FC00000u : u.i); }
static double rnd_(double x, u32 rm) {
    if (rm == 7) rm = c.fcsr >> 5 & 7;
    if (!(x < 4503599627370496.0 && x > -4503599627370496.0)) return x;
    double t = (double)(s64)x, d = x - t;                                     /* t: towards zero */
    if (rm == 1 || d == 0) return t; if (rm == 2) return d < 0 ? t - 1 : t; if (rm == 3) return d > 0 ? t + 1 : t;
    double a = d < 0 ? -d : d; if (a > 0.5 || (a == 0.5 && (rm == 4 || ((s64)t & 1)))) t += d < 0 ? -1 : 1; return t;
}
static u64 toint(double x, u32 kind, u32 rm) {                                /* 0 w, 1 wu, 2 l, 3 lu */
    int nan = x != x; x = rnd_(x, rm); u64 r;
    if (kind == 0) r = (u64)(s64)(nan || x >= 2147483648.0 ? 2147483647 : x < -2147483648.0 ? (int)0x80000000 : (int)x);
    else if (kind == 1) r = (u64)(s64)(int)(nan || x >= 4294967296.0 ? 0xFFFFFFFFu : x < 0 ? 0 : (u32)x);
    else if (kind == 2) r = nan || x >= 9223372036854775808.0 ? 0x7FFFFFFFFFFFFFFFull : x < -9223372036854775808.0 ? 1ull << 63 : (u64)(s64)x;
    else r = nan || x >= 18446744073709551616.0 ? ~0ull : x < 0 ? 0 : (u64)x;
    if (nan || (kind < 2 ? (kind ? x < 0 || x >= 4294967296.0 : x < -2147483648.0 || x >= 2147483648.0) : 0)) c.fcsr |= 16;
    return r;
}
static u64 fclass(u64 v, int dbl) {
    u64 m = dbl ? v & 0xFFFFFFFFFFFFFull : v & 0x7FFFFF; int e = dbl ? (int)(v >> 52 & 2047) : (int)(v >> 23 & 255), top = dbl ? 2047 : 255, neg = (int)(v >> (dbl ? 63 : 31) & 1);
    if (e == top) return m ? (m >> (dbl ? 51 : 22) & 1 ? 512 : 256) : neg ? 1 : 128;
    if (!e) return m ? (neg ? 4 : 32) : neg ? 8 : 16;
    return neg ? 2 : 64;
}
static int fpop(u32 i) {                                                      /* opcode 0x53. 0: unknown */
    u32 f7 = i >> 25, rd = i >> 7 & 31, r1 = i >> 15 & 31, r2 = i >> 20 & 31, rm = i >> 12 & 7; int D = f7 & 1; if (f7 & 2) return 0;
    double a = D ? gd(c.f[r1]) : gs(c.f[r1]), b = D ? gd(c.f[r2]) : gs(c.f[r2]); float fa = (float)a, fb = (float)b;
#define OUT(e) (c.f[rd] = D ? pd(e) : ps((float)(e)))
    switch (f7 >> 2) {
    case 0: if (D) OUT(a + b); else c.f[rd] = ps(fa + fb); break; case 1: if (D) OUT(a - b); else c.f[rd] = ps(fa - fb); break; case 2: if (D) OUT(a * b); else c.f[rd] = ps(fa * fb); break;
    case 3: if (b == 0 && a == a && a != 0) c.fcsr |= 8; if (D) OUT(a / b); else c.f[rd] = ps(fa / fb); break; case 11: if (D) OUT(__builtin_sqrt(a)); else c.f[rd] = ps(__builtin_sqrtf(fa)); break;
    case 4: { u64 sg = D ? 1ull << 63 : 1ull << 31, x = D || c.f[r1] >> 32 == 0xFFFFFFFFu ? c.f[r1] : 0xFFFFFFFF7FC00000ull, y = D || c.f[r2] >> 32 == 0xFFFFFFFFu ? c.f[r2] : 0xFFFFFFFF7FC00000ull; if (rm > 2) return 0; c.f[rd] = (x & ~sg) | ((rm == 0 ? y : rm == 1 ? ~y : x ^ y) & sg); break; }
    case 5: { if (rm > 1) return 0; double r; if (a != a) r = b; else if (b != b) r = a; else if (a == b) { u64 sa = c.f[r1] >> (D ? 63 : 31) & 1; r = rm ? (sa ? b : a) : sa ? a : b; } else r = (a < b) == !rm ? a : b; OUT(r); break; }
    case 8: if (D) c.f[rd] = pd(gs(c.f[r1])); else c.f[rd] = ps((float)gd(c.f[r1])); break;
    case 20: { u64 r = rm == 2 ? a == b : rm == 1 ? a < b : a <= b; if (rm > 2) return 0; if (rm < 2 && (a != a || b != b)) c.fcsr |= 16; if (rd) c.x[rd] = r; return 1; }
    case 24: { u64 r = toint(a, r2 & 3, rm); if (rd) c.x[rd] = r; return 1; }
    case 26: { u64 v = c.x[r1]; u32 k = r2 & 3; if (D) c.f[rd] = pd(k == 0 ? (double)(int)v : k == 1 ? (double)(u32)v : k == 2 ? (double)(s64)v : (double)v); else c.f[rd] = ps(k == 0 ? (float)(int)v : k == 1 ? (float)(u32)v : k == 2 ? (float)(s64)v : (float)v); break; }
    case 28: { u64 r = rm == 0 ? (D ? c.f[r1] : (u64)(s64)(int)c.f[r1]) : fclass(D || c.f[r1] >> 32 == 0xFFFFFFFFu ? c.f[r1] : 0x7FC00000u, D); if (rm > 1) return 0; if (rd) c.x[rd] = r; return 1; }
    case 30: c.f[rd] = D ? c.x[r1] : 0xFFFFFFFF00000000ull | (u32)c.x[r1]; break;
    default: return 0;
    }
    return 1;
}
static u64 mulh(u64 a, u64 b) { return (u64)((unsigned __int128)a * b >> 64); }
static u64 muldiv(u32 f, u64 a, u64 b) {
    s64 x = (s64)a, y = (s64)b;
    switch (f) {
    case 0: return a * b; case 1: return mulh(a, b) - (x < 0 ? b : 0) - (y < 0 ? a : 0); case 2: return mulh(a, b) - (x < 0 ? b : 0); case 3: return mulh(a, b);
    case 4: return !b ? ~0ull : y == -1 ? 0 - a : (u64)(x / y); case 5: return b ? a / b : ~0ull; case 6: return !b ? a : y == -1 ? 0 : (u64)(x % y); default: return b ? a % b : a;
    }
}
static u64 muldivw(u32 f, u32 a, u32 b) {
    int x = (int)a, y = (int)b; u32 r;
    switch (f) { case 0: r = a * b; break; case 4: r = !b ? ~0u : y == -1 ? 0 - a : (u32)(x / y); break; case 5: r = b ? a / b : ~0u; break; case 6: r = !b ? a : y == -1 ? 0 : (u32)(x % y); break; default: r = b ? a % b : a; }
    return (u64)(s64)(int)r;
}

/* ---------------------------------------------------------------- the processor: n instructions */
static void steps(int n) {
    u64 *const x = c.x; u64 pc = c.pc; int e; c.ninst += (u64)n;
#define FAULT(k) do { e = (k); goto fault; } while (0)
#define SEXT(v, b) ((u64)((s64)((u64)(v) << (64 - (b))) >> (64 - (b))))
    while (n-- > 0) {
        if (pc >> 12 != c.fpage) {
            u64 pa; int up; e = walk(pc & ~4095ull, 0, &pa, &up); if (e) { c.stval = pc; goto fault; }
            u8 *p = ramp(pa, 4096); if (!p) { c.stval = pc; FAULT(1); }
            c.fpage = pc >> 12; c.fp = p;
        }
        u32 o = pc & 4095, i, len = 4; u16 lo; __builtin_memcpy(&lo, c.fp + o, 2);
        if ((lo & 3) != 3) { i = ctab[lo]; len = 2; }
        else if (o < 4094) __builtin_memcpy(&i, c.fp + o, 4);
        else { u64 pa; int up; u16 hi; e = walk(pc + 2, 0, &pa, &up); u8 *p = e ? 0 : ramp(pa, 2); if (e || !p) { c.stval = pc + 2; FAULT(e ? e : 1); } __builtin_memcpy(&hi, p, 2); i = lo | (u32)hi << 16; }
        u64 next = pc + len, a = x[i >> 15 & 31], b = x[i >> 20 & 31], r; u32 rd = i >> 7 & 31, f3 = i >> 12 & 7, f7 = i >> 25;
        switch (i & 127) {
        case 0x13: {
            u64 m = (u64)(s64)((int)i >> 20);
            switch (f3) { case 0: r = a + m; break; case 1: if (f7 >> 1) goto bad; r = a << (i >> 20 & 63); break; case 2: r = (s64)a < (s64)m; break; case 3: r = a < m; break; case 4: r = a ^ m; break;
            case 5: if (f7 >> 1 == 0) r = a >> (i >> 20 & 63); else if (f7 >> 1 == 16) r = (u64)((s64)a >> (i >> 20 & 63)); else goto bad; break; case 6: r = a | m; break; default: r = a & m; }
            break;
        }
        case 0x03: { u64 v = 0, at = a + (u64)(s64)((int)i >> 20);
            switch (f3) { case 0: e = ld(at, &v, 1); r = SEXT(v, 8); break; case 1: e = ld(at, &v, 2); r = SEXT(v, 16); break; case 2: e = ld(at, &v, 4); r = SEXT(v, 32); break; case 3: e = ld(at, &v, 8); r = v; break; case 4: e = ld(at, &v, 1); r = v; break; case 5: e = ld(at, &v, 2); r = v; break; case 6: e = ld(at, &v, 4); r = v; break; default: goto bad; }
            if (e) goto fault; break; }
        case 0x23: { u64 at = a + (u64)(s64)((int)(i & 0xFE000000) >> 20 | (int)rd); switch (f3) { case 0: e = st(at, &b, 1); break; case 1: e = st(at, &b, 2); break; case 2: e = st(at, &b, 4); break; case 3: e = st(at, &b, 8); break; default: goto bad; } if (e) goto fault; pc = next; continue; }
        case 0x63: { int t; switch (f3) { case 0: t = a == b; break; case 1: t = a != b; break; case 4: t = (s64)a < (s64)b; break; case 5: t = (s64)a >= (s64)b; break; case 6: t = a < b; break; case 7: t = a >= b; break; default: goto bad; }
            pc = t ? pc + (u64)(s64)((int)(i & 0x80000000) >> 19 | (int)((i & 0x80) << 4 | (i >> 20 & 0x7E0) | (i >> 7 & 0x1E))) : next; continue; }
        case 0x33: switch (f7) {
            case 0: switch (f3) { case 0: r = a + b; break; case 1: r = a << (b & 63); break; case 2: r = (s64)a < (s64)b; break; case 3: r = a < b; break; case 4: r = a ^ b; break; case 5: r = a >> (b & 63); break; case 6: r = a | b; break; default: r = a & b; } break;
            case 32: if (f3 == 0) r = a - b; else if (f3 == 5) r = (u64)((s64)a >> (b & 63)); else goto bad; break;
            case 1: r = muldiv(f3, a, b); break; default: goto bad; } break;
        case 0x1B: { int m = (int)i >> 20; u32 sh = i >> 20 & 31; if (f3 == 0) r = (u64)(s64)(int)((u32)a + (u32)m); else if (f3 == 1 && !f7) r = (u64)(s64)(int)((u32)a << sh); else if (f3 == 5 && !f7) r = (u64)(s64)(int)((u32)a >> sh); else if (f3 == 5 && f7 == 32) r = (u64)(s64)((int)a >> sh); else goto bad; break; }
        case 0x3B: if (f7 == 1) { if (f3 && f3 < 4) goto bad; r = muldivw(f3, (u32)a, (u32)b); } else if (!f7 && !f3) r = (u64)(s64)(int)((u32)a + (u32)b); else if (f7 == 32 && !f3) r = (u64)(s64)(int)((u32)a - (u32)b); else if (!f7 && f3 == 1) r = (u64)(s64)(int)((u32)a << (b & 31)); else if (!f7 && f3 == 5) r = (u64)(s64)(int)((u32)a >> (b & 31)); else if (f7 == 32 && f3 == 5) r = (u64)(s64)((int)a >> (b & 31)); else goto bad; break;
        case 0x37: r = (u64)(s64)(int)(i & 0xFFFFF000); break;
        case 0x17: r = pc + (u64)(s64)(int)(i & 0xFFFFF000); break;
        case 0x6F: r = next; next = pc + (u64)(s64)((int)(i & 0x80000000) >> 11 | (int)((i & 0xFF000) | (i >> 9 & 0x800) | (i >> 20 & 0x7FE))); break;
        case 0x67: if (f3) goto bad; r = next; next = (a + (u64)(s64)((int)i >> 20)) & ~1ull; break;
        case 0x0F: pc = next; continue;
        case 0x2F: {
            int w = f3 == 2 ? 4 : f3 == 3 ? 8 : 0; u64 v = 0; if (!w) goto bad;
            if (a & (u64)(w - 1)) { c.stval = a; FAULT((i >> 27) == 2 ? 4 : 6); }
            if (i >> 27 == 2) { e = ld(a, &v, w); if (e) goto fault; c.res = a; c.resok = 1; r = w == 4 ? SEXT(v, 32) : v; break; }
            if (i >> 27 == 3) { r = 1; if (c.resok && c.res == a) { e = st(a, &b, w); if (e) goto fault; r = 0; } c.resok = 0; break; }
            e = ld(a, &v, w); if (e) { if (e == 13) e = 15; if (e == 5) e = 7; goto fault; }
            u64 q = w == 4 ? SEXT(v, 32) : v, s2 = w == 4 ? SEXT(b, 32) : b, z;
            switch (i >> 27) { case 1: z = s2; break; case 0: z = q + s2; break; case 4: z = q ^ s2; break; case 12: z = q & s2; break; case 8: z = q | s2; break; case 16: z = (s64)q < (s64)s2 ? q : s2; break; case 20: z = (s64)q > (s64)s2 ? q : s2; break;
            case 24: z = (w == 4 ? (u32)q < (u32)s2 : q < s2) ? q : s2; break; case 28: z = (w == 4 ? (u32)q > (u32)s2 : q > s2) ? q : s2; break; default: goto bad; }
            e = st(a, &z, w); if (e) goto fault; r = q; break;
        }
        case 0x07: case 0x27: {
            if (!(c.sstatus >> 13 & 3) || (f3 != 2 && f3 != 3)) goto bad;
            if ((i & 127) == 7) { u64 v = 0; e = ld(a + (u64)(s64)((int)i >> 20), &v, f3 == 2 ? 4 : 8); if (e) goto fault; c.f[rd] = f3 == 2 ? v | 0xFFFFFFFF00000000ull : v; c.sstatus |= 3 << 13; }
            else { e = st(a + (u64)(s64)((int)(i & 0xFE000000) >> 20 | (int)rd), &c.f[i >> 20 & 31], f3 == 2 ? 4 : 8); if (e) goto fault; }
            pc = next; continue;
        }
        case 0x43: case 0x47: case 0x4B: case 0x4F: {
            if (!(c.sstatus >> 13 & 3) || (f7 & 2)) goto bad; u32 k = i >> 2 & 3; u64 A = c.f[i >> 15 & 31], M = c.f[i >> 20 & 31], C = c.f[i >> 27]; c.sstatus |= 3 << 13;
            if (f7 & 1) { double p = gd(A), q = gd(M), z = gd(C); if (k >= 2) p = -p; if (k == 1 || k == 3) z = -z; c.f[rd] = pd(lin_fma(p, q, z)); }
            else { double p = gs(A), q = gs(M), z = gs(C); if (k >= 2) p = -p; if (k == 1 || k == 3) z = -z; c.f[rd] = ps((float)(p * q + z)); }
            pc = next; continue;
        }
        case 0x53: if (!(c.sstatus >> 13 & 3) || !fpop(i)) goto bad; c.sstatus |= 3 << 13; x[0] = 0; pc = next; continue;
        case 0x73: {
            c.pc = pc;
            if (f3) {
                u32 k = i >> 20; u64 old = 0, v = f3 & 4 ? i >> 15 & 31 : a; int wr = (f3 & 3) == 1 || (i >> 15 & 31);
                if (!csrr(k, &old)) goto bad;
                if ((f3 & 3) == 2) v = old | v; else if ((f3 & 3) == 3) v = old & ~v;
                if ((f3 & 3) == 2 && k == 0x144) v = (old & ~32ull) | v;
                if (wr && !csrw(k, v)) goto bad;
                if (rd) x[rd] = old;
                pc = next; if (wr) { c.pc = pc; if (irq()) pc = c.pc; } continue;
            }
            if (i == 0x73) { if (!c.s) { c.stval = 0; FAULT(8); } sbi(); pc = next; if (c.off) { c.pc = pc; return; } continue; }
            if (i == 0x00100073) { c.stval = pc; FAULT(3); }
            if (!c.s) goto bad;
            if (i == 0x10200073) { pc = c.sepc; c.s = c.sstatus >> 8 & 1; c.sstatus = (c.sstatus & ~0x122ull) | 0x20 | (c.sstatus & 0x20 ? 2 : 0); c.fpage = ~0ull; c.pc = pc; if (irq()) pc = c.pc; continue; }
            if (i == 0x10500073) { pc = next; c.pc = pc; c.idle = 1; if (irq()) pc = c.pc; c.pc = pc; if (c.idle) return; continue; }
            if (f7 == 9) { flushtl(); pc = next; continue; }
            goto bad;
        }
        default: bad: c.stval = i; e = 2; fault: { u64 v = e == 8 ? 0 : c.stval; trap((u64)e, pc, v); pc = c.pc; continue; }
        }
        if (rd) x[rd] = r;
        pc = next;
    }
    c.pc = pc;
}

/* ---------------------------------------------------------------- the board, as Linux wants it described (a flattened device tree) */
static struct { u8 *b; u32 n; char s[600]; u32 sn; } dt;
static void w32(u32 v) { u8 *p = dt.b + dt.n; p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; dt.n += 4; }
static void node(const char *n) { w32(1); u32 l = (u32)slen(n) + 1; memcpy(dt.b + dt.n, n, l); dt.n += l; while (dt.n & 3) dt.b[dt.n++] = 0; }
static void endn(void) { w32(2); }
static void prop_(const char *n, const void *d, u32 l) { u32 o = 0; while (o < dt.sn && scmp(dt.s + o, n)) o += (u32)slen(dt.s + o) + 1; if (o >= dt.sn) { memcpy(dt.s + dt.sn, n, (size_t)slen(n) + 1); dt.sn += (u32)slen(n) + 1; } w32(3); w32(l); w32(o); if (l) memcpy(dt.b + dt.n, d, l); dt.n += l; while (dt.n & 3) dt.b[dt.n++] = 0; }
static void pstr(const char *n, const char *v) { prop_(n, v, (u32)slen(v) + 1); }
static void pnum(const char *n, int k, const u32 *v) { u8 t[48]; for (int i = 0; i < k; i++) { t[i * 4] = v[i] >> 24; t[i * 4 + 1] = v[i] >> 16; t[i * 4 + 2] = v[i] >> 8; t[i * 4 + 3] = v[i]; } prop_(n, t, (u32)k * 4); }
#define NUM(n, ...) pnum(n, sizeof (u32[]){__VA_ARGS__} / 4, (u32[]){__VA_ARGS__})
static void board(u8 *at, u64 ist, u64 iend, const char *args) {
    dt.b = at; dt.n = 56; dt.sn = 0; memset(at, 0, 4096);
    node(""); NUM("#address-cells", 2); NUM("#size-cells", 2); pstr("compatible", "riscv-virtio"); pstr("model", "Tandem OS");
    node("chosen"); pstr("bootargs", args); pstr("stdout-path", "/soc/serial@10000000"); NUM("linux,initrd-start", (u32)(ist >> 32), (u32)ist); NUM("linux,initrd-end", (u32)(iend >> 32), (u32)iend); { u32 seed[8]; rand_bytes(seed, 32); pnum("rng-seed", 8, seed); } endn();
    node("memory@80000000"); pstr("device_type", "memory"); NUM("reg", 0, (u32)RAMAT, (u32)(c.size >> 32), (u32)c.size); endn();
    node("cpus"); NUM("#address-cells", 1); NUM("#size-cells", 0); NUM("timebase-frequency", 10000000); node("cpu@0"); pstr("device_type", "cpu"); NUM("reg", 0); pstr("status", "okay"); pstr("compatible", "riscv"); pstr("riscv,isa", "rv64imafdc_zicntr_zicsr_zifencei"); pstr("riscv,isa-base", "rv64i");
    { static const char x[] = "i\0m\0a\0f\0d\0c\0zicntr\0zicsr\0zifencei"; prop_("riscv,isa-extensions", x, sizeof x); } pstr("mmu-type", "riscv,sv39");
    node("interrupt-controller"); NUM("#interrupt-cells", 1); prop_("interrupt-controller", 0, 0); pstr("compatible", "riscv,cpu-intc"); NUM("phandle", 1); endn(); endn(); endn();
    node("soc"); NUM("#address-cells", 2); NUM("#size-cells", 2); pstr("compatible", "simple-bus"); prop_("ranges", 0, 0);
    node("plic@c000000"); { static const char x[] = "sifive,plic-1.0.0\0riscv,plic0"; prop_("compatible", x, sizeof x); } NUM("reg", 0, (u32)PLIC, 0, 0x4000000); NUM("#interrupt-cells", 1); NUM("#address-cells", 0); prop_("interrupt-controller", 0, 0); NUM("interrupts-extended", 1, 9); NUM("riscv,ndev", 31); NUM("phandle", 2); endn();
    node("serial@10000000"); pstr("compatible", "ns16550a"); NUM("reg", 0, (u32)UART, 0, 0x100); NUM("clock-frequency", 3686400); NUM("interrupts", 10); NUM("interrupt-parent", 2); endn(); endn(); endn(); w32(9);
    u32 so = dt.n; memcpy(at + so, dt.s, dt.sn); u32 total = (so + dt.sn + 7) & ~7u; dt.n = 0; w32(0xD00DFEED); w32(total); w32(56); w32(so); w32(40); w32(17); w32(16); w32(0); w32(dt.sn); w32(so - 56);
}

/* ---------------------------------------------------------------- from outside */
int lin_boot(const u8 *image, u32 il, const u8 *rd, u32 rl, u32 mb, const char *args, void (*out)(void *, const char *, int), void *ctx) {
    u64 size = (u64)mb << 20, top = size - (2u << 20), rat = (top - rl) & ~4095ull;
    if (il < 64 || mb < 64 || mb > 2000 || (u64)il + (2u << 20) + rl + (32u << 20) > size) return 0;
    lin_stop(); memset(&c, 0, sizeof c);
    if (!cinit) { if (!ctab) ctab = kmalloc(65536 * 4); if (!ctab) return 0; for (u32 i = 0; i < 65536; i++) ctab[i] = (i & 3) == 3 ? 0 : rvc(i); cinit = 1; }
    c.ram = kmalloc((u32)size + 4096); if (!c.ram) return 0;
    c.size = size; memset(c.ram, 0, size); c.out = out; c.ctx = ctx;
    memcpy(c.ram + (2u << 20), image, il); memcpy(c.ram + rat, rd, rl); board(c.ram + top, RAMAT + rat, RAMAT + rat + rl, args);
    c.pc = RAMAT + (2u << 20); c.s = 1; c.x[11] = RAMAT + top; c.tcmp = ~0ull; c.lcr = 3; c.thre = 1; flushtl(); return 1;
}
int lin_on(void) { return c.ram != 0; }
int lin_idle(void) { return c.idle; }
u64 lin_count(void) { return c.ninst; }
void lin_stop(void) { oflush(); u8 *r = c.ram; c.ram = 0; kfree(r); }
void lin_out(void (*out)(void *, const char *, int), void *ctx) { c.out = out; c.ctx = ctx; }
void lin_key(int k) { if (c.ram && c.rh - c.rt < 256) { c.rx[c.rh++ & 255] = (u8)k; lines(); } }
int lin_run(u64 ns) {                                                         /* for about this long. 0 when Linux switched itself off */
    if (!c.ram) return 0;
    for (u64 end = plat_ns() + ns;;) {
        if (irq()) c.idle = 0;
        if (!c.idle) steps(20000);
        if (c.off) { oflush(); return 0; }
        if (c.idle || plat_ns() >= end) break;
    }
    oflush(); return 1;
}
