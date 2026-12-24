/* Tandem OS - Linux beside Tandem (kernel/lin.c) */
#pragma once
#include "os.h"
void rand_bytes(void *b, u32 n);
int lin_boot(const u8 *image, u32 il, const u8 *initrd, u32 rl, u32 mb, const char *args, void (*out)(void *, const char *, int), void *ctx);
int lin_run(u64 ns);                    /* run for this long; 0: Linux switched itself off */
int lin_on(void);
int lin_idle(void);
u64 lin_count(void);                    /* instructions so far */
void lin_stop(void);
void lin_key(int k);
void lin_out(void (*out)(void *, const char *, int), void *ctx);
/* a * b + c, rounded once: the product is split so nothing is lost (Dekker, Knuth) */
static inline double lin_fma(double a, double b, double c) {
    double p = a * b; if (!(p < 1e290 && p > -1e290) || (p < 1e-250 && p > -1e-250)) return p + c;
    double t = a * 134217729.0, ah = t - (t - a), al = a - ah; t = b * 134217729.0; double bh = t - (t - b), bl = b - bh, e = ((ah * bh - p) + ah * bl + al * bh) + al * bl, s = p + c, v = s - p, d = (p - (s - v)) + (c - v); return s + (d + e);
}
