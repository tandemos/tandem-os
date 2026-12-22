/* Tandem OS compat - x86-64 user-mode CPU and sparse guest memory.
 * Foreign programs (Linux ELF, Windows PE, Mac Mach-O) run on this interpreter, so one x86-64
 * program works on both the x86_64 and the ARM64 build and can only touch its own memory. */
#pragma once
#include "../os.h"
typedef long long i64;
typedef short i16;
typedef int i32;
typedef union { u8 b[16]; i8 sb[16]; u16 w[8]; i16 sw[8]; u32 d[4]; i32 sd[4]; u64 q[2]; i64 sq[2]; float f[4]; double D[2]; } Xmm;

enum { P_R = 1, P_W = 2, P_X = 4 };
typedef struct { u64 s, e; u32 prot, tag; } Vma;
typedef struct { u64 tr, tw; u8 *h; } Tlb;
#define TLBN 1024
typedef struct PChunk { struct PChunk *next; } PChunk;
typedef struct Space {
    u64 *root;
    Vma *v;
    int nv, cv;
    PChunk *chunks;
    u8 *freep;
    u32 pages, maxpages;
    int oom;
    Tlb tlb[TLBN];
} Space;
int sp_init(Space *s);
void sp_free(Space *s);
int sp_map(Space *s, u64 a, u64 len, u32 prot);          /* fresh zero pages, replaces what was there */
void sp_unmap(Space *s, u64 a, u64 len);
int sp_protect(Space *s, u64 a, u64 len, u32 prot);      /* 0 if part of the range is not mapped */
u64 sp_find(Space *s, u64 hint, u64 len);                /* free range at or above hint */
Vma *sp_vma(Space *s, u64 a);
int sp_get(Space *s, u64 a, void *buf, u64 n);           /* 1 = ok; copies respect read permission */
int sp_put(Space *s, u64 a, const void *buf, u64 n);     /* respects write permission */
int sp_poke(Space *s, u64 a, const void *buf, u64 n);    /* loader: ignores write permission */
u8 *sp_page(Space *s, u64 a, u32 need);                  /* host page for a guest address, or 0 */

enum { X_NONE, X_FAULT, X_ILL, X_DIV, X_SYSCALL, X_THUNK, X_INT3, X_INTN, X_FETCH };
typedef struct Cpu {
    u64 r[16], rip;
    u64 zr; i64 sr;                                      /* ZF = !zr, SF = sr < 0 */
    u8 cf, of, af, pb, df;
    u8 ftop, fused, fcc;
    u16 fcw;
    u32 mxcsr;
    u64 fsb, gsb;
    Xmm x[16];
    double st[8];
    Space *sp;
    int exc, intn;
    u64 fa, n;                                           /* fault address, instructions run */
} Cpu;
enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15 };
#define THUNK_BASE 0x7FFE00000000ull                     /* calls into here run a host function: 16 bytes per slot */
#define THUNK_MAX 8192
void x64_init(Cpu *c, Space *s);
int x64_run(Cpu *c, u32 n);                              /* runs up to n instructions; returns the reason it stopped */
u64 x64_flags(const Cpu *c);
void x64_setflags(Cpu *c, u64 f);
u64 x64_ld(Cpu *c, u64 a, int sz);
void x64_st(Cpu *c, u64 a, u64 v, int sz);

/* kmath.c */
double km_floor(double), km_ceil(double), km_trunc(double), km_rint(double), km_fmod(double, double), km_sqrt(double);
double km_exp(double), km_log(double), km_log2(double), km_log10(double), km_pow(double, double);
double km_sin(double), km_cos(double), km_tan(double), km_atan(double), km_atan2(double, double), km_asin(double), km_acos(double);
double km_sinh(double), km_cosh(double), km_tanh(double), km_frexp(double, int *), km_ldexp(double, int), km_cbrt(double);
