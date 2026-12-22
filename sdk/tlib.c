/* Tandem OS app SDK - a tiny C runtime for WebAssembly apps (no libc needed). */
#include "tandem.h"
#include <stdarg.h>

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { unsigned char *a = d; const unsigned char *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, size_t n) {
    unsigned char *a = d; const unsigned char *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
int strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (unsigned char)*a - (unsigned char)*b; }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }

int t_fmt(char *b, int n, const char *f, ...) {
    va_list ap;
    va_start(ap, f);
    int o = 0;
#define PUT(ch) do { if (o < n - 1) b[o] = (ch); o++; } while (0)
    for (; *f; f++) {
        if (*f != '%') { PUT(*f); continue; }
        f++;
        int z = 0, w = 0;
        if (*f == '0') { z = 1; f++; }
        while (*f >= '0' && *f <= '9') w = w * 10 + (*f++ - '0');
        char t[16]; const char *s = t; int l = 0;
        if (*f == 'd' || *f == 'u' || *f == 'x') {
            unsigned u; int neg = 0;
            if (*f == 'd') { int v = va_arg(ap, int); neg = v < 0; u = neg ? 0u - (unsigned)v : (unsigned)v; }
            else u = va_arg(ap, unsigned);
            unsigned base = *f == 'x' ? 16 : 10;
            char r[12]; int k = 0;
            do { r[k++] = "0123456789abcdef"[u % base]; u /= base; } while (u);
            if (neg) r[k++] = '-';
            while (k) t[l++] = r[--k];
        } else if (*f == 's') { s = va_arg(ap, const char *); if (!s) s = ""; l = strlen(s); }
        else if (*f == 'c') { t[0] = (char)va_arg(ap, int); l = 1; }
        else { t[0] = *f; l = 1; }
        while (l < w) { PUT(z ? '0' : ' '); w--; }
        for (int i = 0; i < l; i++) PUT(s[i]);
    }
    if (n > 0) b[o < n ? o : n - 1] = 0;
    va_end(ap);
    return o;
#undef PUT
}

float t_sqrt(float x) { return __builtin_sqrtf(x); }      /* compiles to the f32.sqrt instruction */
float t_abs(float x) { return x < 0 ? -x : x; }
float t_sin(float x) {
    const float PI = 3.14159265f, TAU = 6.2831853f;
    x -= TAU * (float)(int)(x / TAU);
    if (x > PI) x -= TAU;
    if (x < -PI) x += TAU;
    float x2 = x * x;                       /* odd polynomial, good to about 1e-4 on [-pi, pi] */
    return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72))));
}
float t_cos(float x) { return t_sin(x + 1.5707963f); }
int t_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
float t_clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
int t_randi(int lo, int hi) { return hi <= lo ? lo : lo + (int)(t_rand() % (unsigned)(hi - lo + 1)); }
