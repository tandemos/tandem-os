/* Tandem OS compat - math functions for the software CPU and the built-in C libraries. */
#include "x64.h"
typedef union { double d; u64 u; } DU;
static int isnan_(double x) { return x != x; }
static double inf_(void) { DU v; v.u = 0x7FF0000000000000ull; return v.d; }
static double nan_(void) { DU v; v.u = 0x7FF8000000000000ull; return v.d; }
double km_trunc(double x) {
    DU v = {x};
    int e = (int)(v.u >> 52 & 0x7FF) - 1023;
    if (e >= 52) return x;
    if (e < 0) { v.u &= 1ull << 63; return v.d; }
    v.u &= ~((1ull << (52 - e)) - 1);
    return v.d;
}
double km_floor(double x) { double t = km_trunc(x); return t > x ? t - 1 : t; }
double km_ceil(double x) { double t = km_trunc(x); return t < x ? t + 1 : t; }
double km_rint(double x) {
    DU v = {x};
    int e = (int)(v.u >> 52 & 0x7FF) - 1023;
    if (e >= 52) return x;
    volatile double big = v.u >> 63 ? -4503599627370496.0 : 4503599627370496.0;
    volatile double t = x + big;
    DU r = {t - big};
    r.u = (r.u & ~(1ull << 63)) | (v.u & (1ull << 63));
    return r.d;
}
double km_sqrt(double x) { return __builtin_sqrt(x); }
double km_frexp(double x, int *e) {
    DU v = {x};
    int ex = (int)(v.u >> 52 & 0x7FF);
    *e = 0;
    if (ex == 0x7FF || x == 0) return x;
    if (!ex) { v.d *= 18014398509481984.0; ex = (int)(v.u >> 52 & 0x7FF) - 54; }
    *e = ex - 1022;
    v.u = (v.u & ~(0x7FFull << 52)) | 1022ull << 52;
    return v.d;
}
static double p2(int n) { DU v; v.u = (u64)(n + 1023) << 52; return v.d; }
double km_ldexp(double x, int n) {
    if (n > 2100) n = 2100;
    if (n < -2200) n = -2200;
    while (n > 1023) { x *= p2(1023); n -= 1023; }
    while (n < -1000) { x *= p2(-1000); n += 1000; }
    return x * p2(n);
}
double km_fmod(double x, double y) {
    if (isnan_(x) || isnan_(y) || y == 0 || x - x != 0) return nan_();
    double ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ay - ay != 0 || ax < ay) return x;
    int ex, ey;
    km_frexp(ax, &ex); km_frexp(ay, &ey);
    for (int k = ex - ey; k >= 0; k--) { double t = km_ldexp(ay, k); if (ax >= t) ax -= t; }
    return x < 0 ? -ax : ax;
}
#define LN2HI 6.93147180369123816490e-01
#define LN2LO 1.90821492927058770002e-10
double km_exp(double x) {
    if (isnan_(x)) return x;
    if (x > 709.782712893384) return inf_();
    if (x < -745.2) return 0;
    double k = km_rint(x * 1.4426950408889634), r = (x - k * LN2HI) - k * LN2LO, s = 1, t = 1;
    for (int i = 1; i < 18; i++) { t *= r / i; s += t; }
    return km_ldexp(s, (int)k);
}
double km_log(double x) {
    if (isnan_(x) || x < 0) return nan_();
    if (x == 0) return -inf_();
    if (x - x != 0) return x;
    int e;
    double m = km_frexp(x, &e);
    if (m < 0.70710678118654752) { m *= 2; e--; }
    double f = m - 1, z = f / (2 + f), z2 = z * z, s = 0;
    for (int i = 23; i >= 3; i -= 2) s = (s + 1.0 / i) * z2;
    return e * LN2HI + (2 * z + (2 * z * s + e * LN2LO));
}
double km_log2(double x) { int e; double m = km_frexp(x, &e); if (x > 0 && m == 0.5) return e - 1; return km_log(x) * 1.4426950408889634; }
double km_log10(double x) { double r = km_log(x) * 0.43429448190325182765, n = km_rint(r); if (n - r < 1e-13 && r - n < 1e-13) return n; return r; }
double km_pow(double x, double y) {
    if (y == 0 || x == 1) return 1;
    if (isnan_(x) || isnan_(y)) return nan_();
    double iy = km_trunc(y);
    int odd = iy == y && y < 9e15 && y > -9e15 && ((i64)y & 1);
    if (iy == y && y < 1025 && y > -1025) {
        int n = (int)y, neg = n < 0;
        double b = x, r = 1;
        if (neg) n = -n;
        while (n) { if (n & 1) r *= b; b *= b; n >>= 1; }
        return neg ? 1 / r : r;
    }
    if (x == 0) return y < 0 ? (odd ? 1 / x : inf_()) : odd ? x : 0;
    if (x < 0) { if (iy != y) return nan_(); double r = km_pow(-x, y); return odd ? -r : r; }
    return km_exp(y * km_log(x));
}
double km_cbrt(double x) { if (x == 0) return x; double r = x < 0 ? -km_exp(km_log(-x) / 3) : km_exp(km_log(x) / 3); return r - (r * r * r - x) / (3 * r * r); }
static double ksin(double r) { double z = r * r, t = r, s = r; for (int i = 1; i < 11; i++) { t *= -z / ((2 * i) * (2 * i + 1)); s += t; } return s; }
static double kcos(double r) { double z = r * r, t = 1, s = 1; for (int i = 1; i < 11; i++) { t *= -z / ((2 * i - 1) * (2 * i)); s += t; } return s; }
static double red(double x, int *q) {
    double k = km_rint(x * 0.63661977236758134308);
    *q = (int)((i64)k & 3);
    return ((x - k * 1.57079632673412561417e+00) - k * 6.07710050630396597660e-11) - k * 2.02226624879595063154e-21;
}
double km_sin(double x) { if (x - x != 0) return nan_(); int q; double r = red(x, &q); double v = q & 1 ? kcos(r) : ksin(r); return q & 2 ? -v : v; }
double km_cos(double x) { if (x - x != 0) return nan_(); int q; double r = red(x, &q); double v = q & 1 ? ksin(r) : kcos(r); return q == 1 || q == 2 ? -v : v; }
double km_tan(double x) { return km_sin(x) / km_cos(x); }
double km_atan(double x) {
    if (isnan_(x)) return x;
    if (x < 0) return -km_atan(-x);
    if (x > 1) return 1.57079632679489661923 - km_atan(1 / x);
    double base = 0;
    if (x > 0.41421356237309503) { base = 0.78539816339744830962; x = (x - 1) / (x + 1); }
    double x2 = x / (1 + km_sqrt(1 + x * x)), z = x2 * x2, s = 0;    /* halve the angle once more */
    for (int i = 27; i >= 1; i -= 2) s = 1.0 / i - z * s;
    return base + 2 * x2 * s;
}
double km_atan2(double y, double x) {
    DU ux = {x}, uy = {y};
    if (isnan_(x) || isnan_(y)) return nan_();
    if (y == 0) return ux.u >> 63 ? (uy.u >> 63 ? -3.14159265358979323846 : 3.14159265358979323846) : y;
    if (x == 0) return y > 0 ? 1.57079632679489661923 : -1.57079632679489661923;
    double a = km_atan(y / x);
    return x > 0 ? a : y > 0 ? a + 3.14159265358979323846 : a - 3.14159265358979323846;
}
double km_asin(double x) { return km_atan2(x, km_sqrt((1 - x) * (1 + x))); }
double km_acos(double x) { return km_atan2(km_sqrt((1 - x) * (1 + x)), x); }
double km_sinh(double x) { if (x < 0.1 && x > -0.1) { double z = x * x; return x * (1 + z / 6 * (1 + z / 20 * (1 + z / 42 * (1 + z / 72)))); } double e = km_exp(x); return (e - 1 / e) / 2; }
double km_cosh(double x) { double e = km_exp(x); return (e + 1 / e) / 2; }
double km_tanh(double x) { if (x > 20) return 1; if (x < -20) return -1; return km_sinh(x) / km_cosh(x); }
