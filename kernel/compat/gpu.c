/* Tandem OS compat - the shared 3D engine: shader processor, pictures, triangles. See gpu.h. */
#include "gpu.h"
u64 plat_ns(void);
int cores(void); void spread(int n, void (*fn)(void *, int), void *arg);
#define INL static inline __attribute__((always_inline))
#define V(x) ((v4f){(x), (x), (x), (x)})
#define VI(x) ((v4i){(x), (x), (x), (x)})
#define VU(x) ((v4u){(x), (x), (x), (x)})
INL v4f pk(v4i m, v4f a, v4f b) { return (v4f)((m & (v4i)a) | (~m & (v4i)b)); }
INL v4f vabs(v4f a) { return (v4f)((v4i)a & 0x7FFFFFFF); }
INL v4f vmin(v4f a, v4f b) { return pk(b < a, b, a); }
INL v4f vmax(v4f a, v4f b) { return pk(b > a, b, a); }
INL v4i toi(v4f a) { a = vmin(vmax(pk(a == a, a, V(0)), V(-2147483648.f)), V(2147483520.f)); return __builtin_convertvector(a, v4i); }
INL v4f tof(v4i a) { return __builtin_convertvector(a, v4f); }
INL v4f vtrunc(v4f a) { v4f t = tof(toi(a)); return pk(vabs(a) < V(8388608.f), (v4f)((v4i)t | ((v4i)a & (i32)0x80000000)), a); }
INL v4f vfloor(v4f a) { v4f t = vtrunc(a); return pk(t > a, t - V(1), t); }
INL v4f vceil(v4f a) { v4f t = vtrunc(a); return pk(t < a, t + V(1), t); }
INL v4f vrint(v4f a) { v4f s = (v4f)((v4i)V(8388608.f) | ((v4i)a & (i32)0x80000000)), r = (a + s) - s; return pk(vabs(a) < V(8388608.f), (v4f)(((v4i)r & 0x7FFFFFFF) | ((v4i)a & (i32)0x80000000)), a); }
INL v4f vsqrt(v4f a) { return (v4f){__builtin_sqrtf(a[0]), __builtin_sqrtf(a[1]), __builtin_sqrtf(a[2]), __builtin_sqrtf(a[3])}; }
/* the usual polynomials (Cephes), good to the last digit or two */
static v4f vsincos(v4f x, int cosine) {
    v4f q = vrint(x * V(0.636619772f)); v4i k = toi(q) + cosine;
    v4f r = ((x - q * V(1.5703125f)) - q * V(4.837512969970703125e-4f)) - q * V(7.549789948768648e-8f), z = r * r;
    v4f s = ((V(-1.9515295891e-4f) * z + V(8.3321608736e-3f)) * z + V(-1.6666654611e-1f)) * z * r + r;
    v4f c = ((V(2.443315711809948e-5f) * z + V(-1.388731625493765e-3f)) * z + V(4.166664568298827e-2f)) * z * z - V(.5f) * z + V(1);
    v4f o = pk((k & 1) != 0, c, s); return (v4f)((v4i)o ^ ((k & 2) << 30));
}
static v4f vexp2(v4f x) {
    v4f y = vmin(vmax(x, V(-126.9f)), V(128)), n = vrint(y), f = y - n;
    v4f p = ((((V(1.535336188319500e-4f) * f + V(1.339887440266574e-3f)) * f + V(9.618437357674640e-3f)) * f + V(5.550332471162809e-2f)) * f + V(2.402264791363012e-1f)) * f; p = (p + V(6.931472028550421e-1f)) * f + V(1);
    v4i e = toi(n), a = e >> 1, b = e - a; v4f r = p * (v4f)((a + 127) << 23) * (v4f)((b + 127) << 23);
    r = pk(x < V(-126.9f), V(0), r); return pk(x != x, x, r);
}
static v4f vlog2(v4f x) {
    v4i big = (v4i)x - 0x3F3504F3, e = big >> 23; v4f m = (v4f)((big & 0x007FFFFF) + 0x3F3504F3) - V(1), z = m * m;
    v4f p = V(7.0376836292e-2f); static const float c[8] = {-1.1514610310e-1f, 1.1676998740e-1f, -1.2420140846e-1f, 1.4249322787e-1f, -1.6668057665e-1f, 2.0000714765e-1f, -2.4999993993e-1f, 3.3333331174e-1f};
    for (int i = 0; i < 8; i++) p = p * m + V(c[i]);
    v4f y = p * z * m - V(.5f) * z, r = (y + m) * V(1.44269504088896f) + tof(e);
    r = pk(x == V(0), V(-__builtin_inff()), r); r = pk(x < V(0), V(__builtin_nanf("")), r); return pk((v4i)x == 0x7F800000, x, pk(x != x, x, r));
}
static v4f vpow(v4f a, v4f b) { v4f r = vexp2(b * vlog2(a)); r = pk(a == V(0), pk(b > V(0), V(0), pk(b == V(0), V(1), V(__builtin_inff()))), r); return pk(b == V(0), V(1), r); }
static v4f vatan(v4f x) {
    v4f a = vabs(x); v4i hi = a > V(2.414213562f), mid = ~hi & (a > V(0.4142135624f));
    v4f y = pk(hi, V(1.5707963268f), pk(mid, V(.7853981634f), V(0))), t = pk(hi, V(-1) / vmax(a, V(1e-30f)), pk(mid, (a - V(1)) / (a + V(1)), a)), z = t * t;
    y += (((V(8.05374449538e-2f) * z - V(1.38776856032e-1f)) * z + V(1.99777106478e-1f)) * z - V(3.33329491539e-1f)) * z * t + t; return (v4f)((v4i)y | ((v4i)x & (i32)0x80000000));
}
static v4f vatan2(v4f y, v4f x) {
    v4f ax = vabs(x), ay = vabs(y); v4i sw = ay > ax; v4f d = pk(sw, ay, ax), q = pk(sw, ax, ay) / pk(d == V(0), V(1), d), r = vatan(q);
    r = pk(sw, V(1.5707963268f) - r, r); r = pk((v4i)x < 0, V(3.14159265359f) - r, r); return (v4f)((v4i)r | ((v4i)y & (i32)0x80000000));
}
static v4f vasin(v4f x) { v4f a = vabs(x), big = V(.5f) * (V(1) - a), z, t, r; v4i b = a > V(.5f); z = pk(b, big, a * a); t = pk(b, vsqrt(vmax(big, V(0))), a);
    r = ((((V(4.2163199048e-2f) * z + V(2.4181311049e-2f)) * z + V(4.5470025998e-2f)) * z + V(7.4953002686e-2f)) * z + V(1.6666752422e-1f)) * z * t + t; r = pk(b, V(1.5707963268f) - (r + r), r); r = pk(a > V(1), V(__builtin_nanf("")), r); return (v4f)((v4i)r ^ ((v4i)x & (i32)0x80000000)); }
static float half2f(u32 h) { union { u32 u; float f; } r; u32 s = (h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023; if (!e) { r.f = (float)m * 5.9604644775390625e-8f; r.u |= s; return r.f; } r.u = s | (e == 31 ? 0x7F800000 : (e + 112) << 23) | m << 13; return r.f; }
static u32 f2half(float f) {
    union { float f; u32 u; } v = {f}; u32 s = v.u >> 16 & 0x8000, a = v.u & 0x7FFFFFFF; if (a > 0x7F800000) return s | 0x7E00; if (a >= 0x477FF000) return s | 0x7C00;
    if (a < 0x38800000) { v.u = a; float x = v.f * 16777216.f; u32 i = (u32)x; float r = x - (float)i; if (r > .5f || (r == .5f && i & 1)) i++; return s | i; }
    u32 r = a - 0x38000000, m = r >> 13, l = r & 0x1FFF; if (l > 0x1000 || (l == 0x1000 && m & 1)) m++; return s | m;
}

/* ================================================================ pictures */
static const struct { u8 size, block, isint; } GFI[GF_COUNT] = {[GF_RGBA8] = {4, 0, 0}, [GF_BGRA8] = {4, 0, 0}, [GF_RGBA8S] = {4, 0, 0}, [GF_BGRA8S] = {4, 0, 0}, [GF_R8] = {1, 0, 0}, [GF_RG8] = {2, 0, 0}, [GF_R16F] = {2, 0, 0}, [GF_RG16F] = {4, 0, 0}, [GF_RGBA16F] = {8, 0, 0},
    [GF_R32F] = {4, 0, 0}, [GF_RG32F] = {8, 0, 0}, [GF_RGBA32F] = {16, 0, 0}, [GF_D32F] = {4, 0, 0}, [GF_S8] = {1, 0, 2}, [GF_RGB10A2] = {4, 0, 0}, [GF_RG11B10F] = {4, 0, 0}, [GF_R16] = {2, 0, 0}, [GF_RG16] = {4, 0, 0}, [GF_RGBA16] = {8, 0, 0}, [GF_RGBA8N] = {4, 0, 0},
    [GF_R8UI] = {1, 0, 2}, [GF_RGBA8UI] = {4, 0, 2}, [GF_R16UI] = {2, 0, 2}, [GF_R32UI] = {4, 0, 2}, [GF_RG32UI] = {8, 0, 2}, [GF_RGBA32UI] = {16, 0, 2}, [GF_R32I] = {4, 0, 1}, [GF_RG32I] = {8, 0, 1}, [GF_RGBA32I] = {16, 0, 1}, [GF_RGB32F] = {12, 0, 0},
    [GF_BC1] = {0, 8, 0}, [GF_BC2] = {0, 16, 0}, [GF_BC3] = {0, 16, 0}, [GF_BC4] = {0, 8, 0}, [GF_BC5] = {0, 16, 0}};
int gf_size(int f) { return f > 0 && f < GF_COUNT ? GFI[f].size : 0; }
int gf_block(int f) { return f > 0 && f < GF_COUNT ? GFI[f].block : 0; }
int gf_int(int f) { return f > 0 && f < GF_COUNT ? GFI[f].isint : 0; }
u32 gt_pitch(const GpTex *t, int l) { return GFI[t->fmt].block ? (u32)(gt_w(t, l) + 3) / 4 * GFI[t->fmt].block : (u32)gt_w(t, l) * GFI[t->fmt].size; }
u32 gt_slice(const GpTex *t, int l) { return gt_pitch(t, l) * (GFI[t->fmt].block ? (u32)(gt_h(t, l) + 3) / 4 : (u32)gt_h(t, l)); }
u8 *gt_at(const GpTex *t, int l, int layer) { return t->px + t->off[l] + (u64)gt_slice(t, l) * (u32)layer; }
int gt_make(GpTex *t, int fmt, int w, int h, int d, int layers, int levels) {
    memset(t, 0, sizeof *t); if (fmt <= 0 || fmt >= GF_COUNT || w < 1 || h < 1 || d < 1 || layers < 1 || levels < 1 || w > 16384 || h > 16384 || d > 2048 || layers > 2048) return 0;
    int most = 1; while (((w | h | d) >> most) && most < 15) most++; if (levels > most) levels = most;
    t->fmt = fmt; t->w = w; t->h = h; t->d = d; t->layers = layers; t->levels = levels; t->dim = 2; u64 n = 0;
    for (int l = 0; l < levels; l++) { t->off[l] = (u32)n; n += (((u64)gt_slice(t, l) * (u32)(gt_d(t, l) * layers)) + 15) & ~15ull; if (n > 768u << 20) return 0; }
    t->px = kmalloc((u32)n + 32); if (!t->px) return 0; memset(t->px, 0, (u32)n); t->bytes = (u32)n; t->used = 1; return 1;
}
void gt_drop(GpTex *t) { kfree(t->px); memset(t, 0, sizeof *t); }
static float srgbt[256]; static int tabs;
static void tables(void) { if (tabs) return; for (int i = 0; i < 256; i++) { float c = (float)i / 255; srgbt[i] = c <= .04045f ? c / 12.92f : vpow(V((c + .055f) / 1.055f), V(2.4f))[0]; } tabs = 1; }
static float tosrgb(float c) { if (!(c > 0)) return 0; if (c >= 1) return 1; return c <= .0031308f ? c * 12.92f : 1.055f * vpow(V(c), V(1 / 2.4f))[0] - .055f; }
static float uf(u32 v, int mb) { u32 e = v >> mb & 31, m = v & ((1u << mb) - 1); return half2f(e << 10 | m << (10 - mb)); }
static u32 fu(float f, int mb) { if (!(f > 0)) return 0; u32 h = f2half(f); if (h >= 0x7C00) return 31u << mb; return h >> (10 - mb); }
static void load4(int f, const u8 *p, float *o) {
    const u16 *w = (const u16 *)p; const u32 *u = (const u32 *)p; u32 *O = (u32 *)(void *)o; const float *fl = (const float *)p; o[0] = o[1] = o[2] = 0; o[3] = 1;
    switch (f) {
    case GF_RGBA8: for (int i = 0; i < 4; i++) o[i] = (float)p[i] * (1 / 255.f); break;
    case GF_BGRA8: o[0] = (float)p[2] * (1 / 255.f); o[1] = (float)p[1] * (1 / 255.f); o[2] = (float)p[0] * (1 / 255.f); o[3] = (float)p[3] * (1 / 255.f); break;
    case GF_RGBA8S: o[0] = srgbt[p[0]]; o[1] = srgbt[p[1]]; o[2] = srgbt[p[2]]; o[3] = (float)p[3] * (1 / 255.f); break;
    case GF_BGRA8S: o[0] = srgbt[p[2]]; o[1] = srgbt[p[1]]; o[2] = srgbt[p[0]]; o[3] = (float)p[3] * (1 / 255.f); break;
    case GF_RGBA8N: for (int i = 0; i < 4; i++) { float v = (float)(signed char)p[i] / 127; o[i] = v < -1 ? -1 : v; } break;
    case GF_RG8: o[1] = (float)p[1] * (1 / 255.f); __attribute__((fallthrough)); case GF_R8: o[0] = (float)p[0] * (1 / 255.f); break;
    case GF_RGBA16F: o[3] = half2f(w[3]); o[2] = half2f(w[2]); __attribute__((fallthrough)); case GF_RG16F: o[1] = half2f(w[1]); __attribute__((fallthrough)); case GF_R16F: o[0] = half2f(w[0]); break;
    case GF_RGBA16: o[3] = (float)w[3] / 65535; o[2] = (float)w[2] / 65535; __attribute__((fallthrough)); case GF_RG16: o[1] = (float)w[1] / 65535; __attribute__((fallthrough)); case GF_R16: o[0] = (float)w[0] / 65535; break;
    case GF_RGBA32F: o[3] = fl[3]; __attribute__((fallthrough)); case GF_RGB32F: o[2] = fl[2]; __attribute__((fallthrough)); case GF_RG32F: o[1] = fl[1]; __attribute__((fallthrough)); case GF_R32F: case GF_D32F: o[0] = fl[0]; break;
    case GF_RGB10A2: o[0] = (float)(u[0] & 1023) / 1023; o[1] = (float)(u[0] >> 10 & 1023) / 1023; o[2] = (float)(u[0] >> 20 & 1023) / 1023; o[3] = (float)(u[0] >> 30) / 3; break;
    case GF_RG11B10F: o[0] = uf(u[0] & 2047, 6); o[1] = uf(u[0] >> 11 & 2047, 6); o[2] = uf(u[0] >> 22, 5); break;
    case GF_R8UI: case GF_S8: O[0] = p[0]; O[3] = 1; break; case GF_R16UI: O[0] = w[0]; O[3] = 1; break; case GF_RGBA8UI: for (int i = 0; i < 4; i++) O[i] = p[i]; break;
    case GF_R32UI: case GF_R32I: O[0] = u[0]; O[3] = 1; break; case GF_RG32UI: case GF_RG32I: O[0] = u[0]; O[1] = u[1]; O[3] = 1; break; case GF_RGBA32UI: case GF_RGBA32I: memcpy(o, p, 16); break;
    }
}
void gf_load(int f, const u8 *p, Rg *o, int l) { float c[4]; tables(); load4(f, p, c); for (int i = 0; i < 4; i++) o[i].F[l] = c[i]; }
INL u32 un(float v, float m) { return (u32)((v > 0 ? v < 1 ? v : 1 : 0) * m + .5f); }
void gf_store(int f, u8 *p, const float *c) {
    u16 *w = (u16 *)p; u32 *u = (u32 *)p; const u32 *C = (const u32 *)(const void *)c;
    switch (f) {
    case GF_RGBA8: for (int i = 0; i < 4; i++) p[i] = (u8)un(c[i], 255); break; case GF_BGRA8: p[2] = (u8)un(c[0], 255); p[1] = (u8)un(c[1], 255); p[0] = (u8)un(c[2], 255); p[3] = (u8)un(c[3], 255); break;
    case GF_RGBA8S: for (int i = 0; i < 3; i++) p[i] = (u8)un(tosrgb(c[i]), 255); p[3] = (u8)un(c[3], 255); break; case GF_BGRA8S: for (int i = 0; i < 3; i++) p[2 - i] = (u8)un(tosrgb(c[i]), 255); p[3] = (u8)un(c[3], 255); break;
    case GF_RGBA8N: for (int i = 0; i < 4; i++) { float v = c[i] > -1 ? c[i] < 1 ? c[i] : 1 : -1; p[i] = (u8)(signed char)(v * 127 + (v < 0 ? -.5f : .5f)); } break;
    case GF_RG8: p[1] = (u8)un(c[1], 255); __attribute__((fallthrough)); case GF_R8: p[0] = (u8)un(c[0], 255); break;
    case GF_RGBA16F: w[3] = (u16)f2half(c[3]); w[2] = (u16)f2half(c[2]); __attribute__((fallthrough)); case GF_RG16F: w[1] = (u16)f2half(c[1]); __attribute__((fallthrough)); case GF_R16F: w[0] = (u16)f2half(c[0]); break;
    case GF_RGBA16: w[3] = (u16)un(c[3], 65535); w[2] = (u16)un(c[2], 65535); __attribute__((fallthrough)); case GF_RG16: w[1] = (u16)un(c[1], 65535); __attribute__((fallthrough)); case GF_R16: w[0] = (u16)un(c[0], 65535); break;
    case GF_RGBA32F: case GF_RGBA32UI: case GF_RGBA32I: memcpy(p, c, 16); break; case GF_RGB32F: memcpy(p, c, 12); break; case GF_RG32F: case GF_RG32UI: case GF_RG32I: memcpy(p, c, 8); break; case GF_R32F: case GF_D32F: case GF_R32UI: case GF_R32I: u[0] = C[0]; break;
    case GF_RGB10A2: u[0] = un(c[0], 1023) | un(c[1], 1023) << 10 | un(c[2], 1023) << 20 | un(c[3], 3) << 30; break; case GF_RG11B10F: u[0] = fu(c[0], 6) | fu(c[1], 6) << 11 | fu(c[2], 5) << 22; break;
    case GF_S8: case GF_R8UI: p[0] = (u8)C[0]; break; case GF_R16UI: w[0] = (u16)C[0]; break; case GF_RGBA8UI: for (int i = 0; i < 4; i++) p[i] = (u8)C[i]; break;
    }
}
static void bcchan(const u8 *b, int i, float *o) { int a = b[0], c = b[1], k = 0; u64 bits = 0; for (int j = 0; j < 6; j++) bits |= (u64)b[2 + j] << (8 * j); k = (int)(bits >> (3 * i) & 7); *o = (k == 0 ? a : k == 1 ? c : a > c ? ((8 - k) * a + (k - 1) * c) / 7.f : k < 6 ? ((6 - k) * a + (k - 1) * c) / 5.f : k == 6 ? 0 : 255) / 255.f; }
static void bctexel(int f, const u8 *b, int i, float *o) {
    o[0] = o[1] = o[2] = 0; o[3] = 1; if (f == GF_BC4 || f == GF_BC5) { bcchan(b, i, o); if (f == GF_BC5) bcchan(b + 8, i, o + 1); return; }
    if (f == GF_BC2) o[3] = (float)(b[i / 2] >> (i & 1 ? 4 : 0) & 15) / 15; if (f == GF_BC3) bcchan(b, i, o + 3); if (f != GF_BC1) b += 8;
    u32 c0 = b[0] | (u32)b[1] << 8, c1 = b[2] | (u32)b[3] << 8, k = b[4 + i / 4] >> (i & 3) * 2 & 3; float A[3] = {(float)(c0 >> 11) / 31, (float)(c0 >> 5 & 63) / 63, (float)(c0 & 31) / 31}, B[3] = {(float)(c1 >> 11) / 31, (float)(c1 >> 5 & 63) / 63, (float)(c1 & 31) / 31};
    if (f == GF_BC1 && c0 <= c1) { if (k == 3) { o[3] = 0; return; } for (int j = 0; j < 3; j++) o[j] = k == 0 ? A[j] : k == 1 ? B[j] : (A[j] + B[j]) / 2; return; }
    for (int j = 0; j < 3; j++) o[j] = k == 0 ? A[j] : k == 1 ? B[j] : k == 2 ? (2 * A[j] + B[j]) / 3 : (A[j] + 2 * B[j]) / 3;
}
/* one pixel of a level; z is the slice or layer. The caller keeps x, y, z inside */
INL void texel(const GpTex *t, int l, int x, int y, int z, float *o) {
    if (!GFI[t->fmt].size) bctexel(t->fmt, gt_at(t, l, z) + (u32)(y / 4) * gt_pitch(t, l) + (u32)(x / 4) * GFI[t->fmt].block, (y & 3) * 4 + (x & 3), o);
    else load4(t->fmt, gt_at(t, l, z) + (u64)((u32)y * (u32)gt_w(t, l) + (u32)x) * GFI[t->fmt].size, o);
    if (t->sw[0] | t->sw[1] | t->sw[2] | t->sw[3]) { float c[4]; union { u32 u; float f; } one; memcpy(c, o, 16); if (GFI[t->fmt].isint) one.u = 1; else one.f = 1; for (int i = 0; i < 4; i++) { int s = t->sw[i]; o[i] = !s ? c[i] : s == 1 ? 0 : s == 2 ? one.f : c[(s - 3) & 3]; } }
}
void gt_mips(GpTex *t) {
    tables(); if (!GFI[t->fmt].size || GFI[t->fmt].isint) return; int z = GFI[t->fmt].size; u8 sw[4]; memcpy(sw, t->sw, 4); memset(t->sw, 0, 4);
    for (int l = 1; l < t->levels; l++) { int W = gt_w(t, l), H = gt_h(t, l), D = gt_d(t, l), pw = gt_w(t, l - 1), ph = gt_h(t, l - 1), pd = gt_d(t, l - 1);
        for (int k = 0; k < D * t->layers; k++) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { float s[4] = {0, 0, 0, 0}, c[4]; int m = pd > 1 ? 8 : 4;
            for (int j = 0; j < m; j++) { int X = x * 2 + (j & 1), Y = y * 2 + (j >> 1 & 1), Z = pd > 1 ? k * 2 + (j >> 2) : k; if (X >= pw) X = pw - 1; if (Y >= ph) Y = ph - 1; if (pd > 1 && Z >= pd) Z = pd - 1; texel(t, l - 1, X, Y, Z, c); for (int i = 0; i < 4; i++) s[i] += c[i] / (float)m; }
            gf_store(t->fmt, gt_at(t, l, k) + (u32)(y * W + x) * (u32)z, s); } }
    memcpy(t->sw, sw, 4);
}
static int wrapi(int i, int n, int m) {                                       /* -1: the border */
    if ((u32)i < (u32)n) return i;
    switch (m) { case 0: i %= n; return i < 0 ? i + n : i; case 1: i %= 2 * n; if (i < 0) i += 2 * n; return i < n ? i : 2 * n - 1 - i; case 3: return -1; case 4: if (i < 0) i = -1 - i; return i < n ? i : n - 1; }
    return i < 0 ? 0 : n - 1;
}
static int fl(float f) { if (f != f) return 0; if (f > 1e9f) f = 1e9f; if (f < -1e9f) f = -1e9f; int i = (int)f; return (float)i > f ? i - 1 : i; }
INL int cmpf(int f, float a, float b) { return (a < b ? f & 1 : a == b ? f >> 1 & 1 : f >> 2 & 1) != 0; }
static void cubeface(const float *d, int *f, float *uv);
static void tap(const GpTex *t, const GpSmp *s, int l, int x, int y, int z, int cube, float *o) {
    int w = gt_w(t, l), h = gt_h(t, l);
    if (cube && ((u32)x >= (u32)w || (u32)y >= (u32)h)) {                     /* over the edge of a cube's face: go on on the next one */
        float a = ((float)x + .5f) * 2 / (float)w - 1, b = ((float)y + .5f) * 2 / (float)h - 1, d[3], uv[2]; int f = z % 6;
        switch (f) { case 0: d[0] = 1; d[1] = -b; d[2] = -a; break; case 1: d[0] = -1; d[1] = -b; d[2] = a; break; case 2: d[0] = a; d[1] = 1; d[2] = b; break; case 3: d[0] = a; d[1] = -1; d[2] = -b; break; case 4: d[0] = a; d[1] = -b; d[2] = 1; break; default: d[0] = -a; d[1] = -b; d[2] = -1; }
        cubeface(d, &f, uv); z = z / 6 * 6 + f; x = fl(uv[0] * (float)w); y = fl(uv[1] * (float)h); }
    x = wrapi(x, w, cube ? 2 : s->ws); y = t->dim == 1 ? 0 : wrapi(y, h, cube ? 2 : s->wt); if (t->dim == 3) z = wrapi(z, gt_d(t, l), s->wr);
    if ((x | y | z) < 0) memcpy(o, s->border, 16); else texel(t, l, x, y, z < gt_d(t, l) * t->layers ? z : 0, o);      /* the shader may think it is another kind of picture */
}
static void filt(const GpTex *t, const GpSmp *s, int l, int smooth, const float *uv, int layer, int cube, const float *ref, float *o) {
    float u = uv[0] * (float)gt_w(t, l), v = uv[1] * (float)gt_h(t, l), w = t->dim == 3 ? uv[2] * (float)gt_d(t, l) : 0, c[4];
    if (!smooth) { tap(t, s, l, fl(u), fl(v), t->dim == 3 ? fl(w) : layer, cube, o); if (ref) { o[0] = cmpf(s->func, *ref, o[0]); } return; }
    u -= .5f; v -= .5f; int x = fl(u), y = fl(v), z = layer, nz = 1; float a = u - (float)x, b = v - (float)y, e = 0; if (t->dim == 3) { w -= .5f; z = fl(w); e = w - (float)z; nz = 2; } if (t->dim == 1) b = 0;
    if (!(a >= 0 && a <= 1)) a = 0; if (!(b >= 0 && b <= 1)) b = 0; if (!(e >= 0 && e <= 1)) e = 0;
    v4f r = V(0);
    for (int k = 0; k < nz; k++) for (int j = 0; j < (t->dim == 1 ? 1 : 2); j++) for (int i = 0; i < 2; i++) { float q = (i ? a : 1 - a) * (j ? b : 1 - b) * (nz == 1 ? 1 : k ? e : 1 - e); if (q == 0) continue; tap(t, s, l, x + i, y + j, z + k, cube, c); if (ref) c[0] = cmpf(s->func, *ref, c[0]); r += (v4f){c[0], c[1], c[2], c[3]} * V(q); }
    for (int i = 0; i < 4; i++) o[i] = r[i];
}
static void cubeface(const float *d, int *f, float *uv) {
    float x = d[0], y = d[1], z = d[2], ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, az = z < 0 ? -z : z, m, s, t;
    if (az >= ax && az >= ay) { *f = z < 0 ? 5 : 4; m = az; s = z < 0 ? -x : x; t = -y; } else if (ay >= ax) { *f = y < 0 ? 3 : 2; m = ay; s = x; t = y < 0 ? -z : z; } else { *f = x < 0 ? 1 : 0; m = ax; s = x < 0 ? z : -z; t = -y; }
    if (!(m > 0)) m = 1; uv[0] = (s / m + 1) * .5f; uv[1] = (t / m + 1) * .5f;
}

/* ================================================================ the shader processor */
typedef struct { GpSh *s; Rg *r; const GpBind *b; u32 cover; int flip; u64 end; int late; } Vm;
static const GpSmp SMP0 = {0, 0, 0, 2, 2, 2, 0, 0, 0, 1000, 0, {0, 0, 0, 0}};
static void dotex(Vm *m, const Gi *i, u32 live) {
    const Gts *q = &m->s->ts[i->k]; Rg *r = m->r, *d = r + i->d; const GpTex *t = q->tex >= 0 ? m->b->tex[q->tex] : 0; const GpSmp *s = q->smp >= 0 ? m->b->smp[q->smp] : 0; Rg out[4];
    memset(out, 0, sizeof out); out[3].f = V(1); if (!s) s = &SMP0;
    if (t && t->px) {
        int nc = q->dim == 4 ? 3 : q->dim, cube = q->dim == 4; float P[4][4]; int L[4], face[4]; float lam[4] = {0, 0, 0, 0};
        for (int l = 0; l < 4; l++) { P[l][1] = P[l][2] = 0; L[l] = 0; face[l] = 0; }
        if (q->kind == GT_FETCH) {
            for (int l = 0; l < 4; l++) if (live >> l & 1) {
                int x = r[i->a].I[l], y = q->dim > 1 ? r[i->a + 1].I[l] : 0, z = q->dim == 3 ? r[i->a + 2].I[l] : 0, lv = q->lod ? r[q->lod].I[l] : 0; if (q->arr) z = r[i->a + (u32)nc].I[l]; if (cube) z = r[i->a + 2].I[l];
                if (q->off >= 0) { x += r[q->off].I[l]; if (q->dim > 1) y += r[q->off + 1].I[l]; } float c[4] = {0, 0, 0, 0};
                if (lv >= 0 && lv < t->levels && (u32)x < (u32)gt_w(t, lv) && (u32)y < (u32)gt_h(t, lv) && (u32)z < (u32)(gt_d(t, lv) * t->layers)) texel(t, lv, x, y, z, c);
                for (int k = 0; k < 4; k++) out[k].F[l] = c[k]; }
            goto put;
        }
        for (int l = 0; l < 4; l++) {
            float pr = q->proj ? r[i->a + (u32)q->proj].F[l] : 1; for (int k = 0; k < nc; k++) P[l][k] = r[i->a + (u32)k].F[l] / pr;
            if (cube) { float uv[2]; cubeface(P[l], &face[l], uv); P[l][0] = uv[0]; P[l][1] = uv[1]; P[l][2] = 0; }
            if (q->arr) { int a = fl(r[i->a + (u32)nc].F[l] + .5f), n = cube ? t->layers / 6 : t->layers; L[l] = a < 0 ? 0 : a >= n ? n - 1 : a; }
            if (cube) L[l] = L[l] * 6 + face[l];
            if (L[l] >= t->layers) L[l] = 0;
        }
        if (q->kind == GT_LOD) for (int l = 0; l < 4; l++) lam[l] = r[q->lod].F[l];
        else if (t->levels > 1 || s->min != s->mag) {
            float W[3] = {(float)t->w, (float)t->h, (float)t->d}, a = 0, b = 0; int k3 = cube ? 2 : nc;
            if (q->kind == GT_GRAD) { for (int l = 0; l < 4; l++) { a = b = 0; for (int k = 0; k < k3; k++) { float x = r[q->grad + (u32)k].F[l] * W[k], y = r[q->grad + (u32)(nc + k)].F[l] * W[k]; a += x * x; b += y * y; } lam[l] = .5f * vlog2(V(a > b ? a : b))[0]; } }
            else if (m->s->stage == 1) { if (!cube || (face[0] == face[1] && face[0] == face[2])) for (int k = 0; k < k3; k++) { float x = (P[1][k] - P[0][k]) * W[k], y = (P[2][k] - P[0][k]) * W[k]; a += x * x; b += y * y; } a = .5f * vlog2(V(a > b ? a : b))[0]; for (int l = 0; l < 4; l++) lam[l] = a; }
            if (q->kind == GT_BIAS) for (int l = 0; l < 4; l++) lam[l] += r[q->lod].F[l];
        }
        for (int l = 0; l < 4; l++) if (live >> l & 1) {
            float g = lam[l] + s->bias, c[4], e[4], ref, *rp = 0; if (g != g) g = 0; if (g < s->lod0) g = s->lod0; if (g > s->lod1) g = s->lod1;
            if (q->cmp) { ref = r[q->ref].F[l]; if (q->proj) ref /= r[i->a + (u32)q->proj].F[l]; if (t->fmt != GF_R32F) ref = ref < 0 ? 0 : ref > 1 ? 1 : ref; rp = &ref; }
            int sm = g > 0 ? s->min : s->mag, lv = 0, l2 = 0; float fr = 0; if (g > 0 && s->mip) { float mx = (float)(t->levels - 1); if (g > mx) g = mx; if (s->mip == 1) { lv = (int)(g + .5f); if (g + .5f == (float)lv && lv) lv--; } else { lv = (int)g; fr = g - (float)lv; l2 = lv + 1 < t->levels ? lv + 1 : lv; } }
            if (q->off >= 0) { float ow[3] = {(float)gt_w(t, lv), (float)gt_h(t, lv), (float)gt_d(t, lv)}; for (int k = 0; k < nc && !cube; k++) P[l][k] += (float)r[q->off + (u32)k].I[l] / ow[k]; }
            if (q->kind == GT_GATHER) { int x = fl(P[l][0] * (float)t->w - .5f), y = fl(P[l][1] * (float)t->h - .5f); static const u8 gx[4] = {0, 1, 1, 0}, gy[4] = {1, 1, 0, 0}; for (int k = 0; k < 4; k++) { tap(t, s, 0, x + gx[k], y + gy[k], L[l], cube, c); out[k].F[l] = rp ? (float)cmpf(s->func, ref, c[0]) : c[q->comp & 3]; } continue; }
            filt(t, s, lv, sm, P[l], L[l], cube, rp, c); if (fr > 0 && l2 != lv) { filt(t, s, l2, sm, P[l], L[l], cube, rp, e); for (int k = 0; k < 4; k++) c[k] += (e[k] - c[k]) * fr; }
            if (rp) { c[1] = c[2] = 0; c[3] = 1; }
            for (int k = 0; k < 4; k++) out[k].F[l] = c[k];
        }
    }
put:;
    v4i mk = {-(i32)(live & 1), -(i32)(live >> 1 & 1), -(i32)(live >> 2 & 1), -(i32)(live >> 3 & 1)}; for (int k = 0; k < 4; k++) d[k].f = pk(mk, out[k].f, d[k].f);
}
static float det_(float a[4][4], int n) { float d = 1; for (int c = 0; c < n; c++) { int p = c; for (int r = c + 1; r < n; r++) if ((a[r][c] < 0 ? -a[r][c] : a[r][c]) > (a[p][c] < 0 ? -a[p][c] : a[p][c])) p = r; if (a[p][c] == 0) return 0; if (p != c) { d = -d; for (int k = 0; k < n; k++) { float t = a[p][k]; a[p][k] = a[c][k]; a[c][k] = t; } } d *= a[c][c]; for (int r = c + 1; r < n; r++) { float f = a[r][c] / a[c][c]; for (int k = c; k < n; k++) a[r][k] -= f * a[c][k]; } } return d; }
static void inv_(float a[4][4], float o[4][4], int n) {
    for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) o[i][j] = i == j;
    for (int c = 0; c < n; c++) { int p = c; for (int r = c + 1; r < n; r++) if ((a[r][c] < 0 ? -a[r][c] : a[r][c]) > (a[p][c] < 0 ? -a[p][c] : a[p][c])) p = r; if (p != c) for (int k = 0; k < n; k++) { float t = a[p][k]; a[p][k] = a[c][k]; a[c][k] = t; t = o[p][k]; o[p][k] = o[c][k]; o[c][k] = t; }
        float q = 1 / a[c][c]; for (int k = 0; k < n; k++) { a[c][k] *= q; o[c][k] *= q; } for (int r = 0; r < n; r++) if (r != c) { float f = a[r][c]; if (f != 0) for (int k = 0; k < n; k++) { a[r][k] -= f * a[c][k]; o[r][k] -= f * o[c][k]; } } }
}
static void odd(Vm *m, const Gi *i, u32 live) {                               /* the rarer instructions, one pixel at a time */
    Rg *r = m->r, *d = r + i->d, *a = r + i->a, *b = r + i->b, *c = r + i->c;
    if (i->op == G_TEX) { dotex(m, i, live); return; }
    for (int l = 0; l < 4; l++) if (live >> l & 1) switch (i->op) {
    case G_LDX: { u32 x = b->U[l]; for (int k = 0; k < i->n; k++) d[k].U[l] = x < i->c && x + (u32)k < i->c ? a[x + (u32)k].U[l] : 0; break; }
    case G_STX: { u32 x = b->U[l]; for (int k = 0; k < i->n; k++) if (x < i->k && x + (u32)k < i->k) d[x + (u32)k].U[l] = c[k * i->sc].U[l]; break; }
    case G_LDB: { const GpBuf *f = &m->b->buf[i->k]; u64 o = (u64)b->U[l] + i->a; static const u8 Z[6] = {4, 1, 1, 2, 2, 2}; int z = Z[i->x]; if (i->n == 4 && !i->x && f->n >= 16 && o <= f->n - 16) { u32 v[4]; memcpy(v, f->p + o, 16); d[0].U[l] = v[0]; d[1].U[l] = v[1]; d[2].U[l] = v[2]; d[3].U[l] = v[3]; break; }
        for (int k = 0; k < i->n; k++, o += (u32)z) { u32 v = 0; if (o + (u32)z <= f->n) { const u8 *p = f->p + o; switch (i->x) { case 0: memcpy(&v, p, 4); break; case 1: v = *p; break; case 2: v = (u32)(i32)(signed char)*p; break; case 3: v = (u32)(p[0] | p[1] << 8); break; case 4: v = (u32)(i32)(short)(p[0] | p[1] << 8); break; case 5: { union { float f; u32 u; } h = {half2f((u32)(p[0] | p[1] << 8))}; v = h.u; } } } d[k].U[l] = v; } break; }
    case G_STB: { const GpBuf *f = &m->b->buf[i->k]; if (!(m->cover >> l & 1)) break; u64 o = (u64)b->U[l] + i->a; int z = i->x == 0 ? 4 : i->x < 3 ? 1 : 2; for (int k = 0; k < i->n; k++, o += (u32)z) if (o + (u32)z <= f->n) { u32 v = c[k * i->sc].U[l]; if (i->x == 5) v = f2half(c[k * i->sc].F[l]); memcpy(f->p + o, &v, (u32)z); } break; }
    case G_ATOM: { const GpBuf *f = &m->b->buf[i->k]; u64 o = (u64)b->U[l] + i->a; if (!(m->cover >> l & 1) || o + 4 > f->n || o & 3) { d->U[l] = 0; break; } u32 *p = (u32 *)(void *)(f->p + o), v = c->U[l], w = c[1].U[l], old = __atomic_load_n(p, __ATOMIC_RELAXED), nw;
        do { switch (i->x) { case 0: nw = old + v; break; case 1: nw = (i32)v < (i32)old ? v : old; break; case 2: nw = (i32)v > (i32)old ? v : old; break; case 3: nw = v < old ? v : old; break; case 4: nw = v > old ? v : old; break; case 5: nw = old & v; break; case 6: nw = old | v; break; case 7: nw = old ^ v; break; case 9: nw = old == w ? v : old; break; case 10: nw = old - v; break; default: nw = v; } } while (!__atomic_compare_exchange_n(p, &old, nw, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
        d->U[l] = old; break; }
    case G_BLEN: { u64 n = m->b->buf[i->k].n; d->U[l] = i->b && n > i->a ? (u32)((n - i->a) / i->b) : 0; break; }
    case G_TXSIZE: { const GpTex *t = m->b->tex[i->k]; int lv = i->x & 1 ? a->I[l] : 0, dm = i->x >> 1 & 7, n = 0; if (i->x & 32) { d->U[l] = t ? (u32)t->levels : 0; break; } if (!t || lv < 0 || lv >= t->levels) { for (int k = 0; k < i->n; k++) d[k].U[l] = 0; break; } d[n++].I[l] = gt_w(t, lv); if (dm != 1 && n < i->n) d[n++].I[l] = gt_h(t, lv); if (dm == 3 && n < i->n) d[n++].I[l] = gt_d(t, lv); if (i->x & 16 && n < i->n) d[n++].I[l] = dm == 4 ? t->layers / 6 : t->layers; for (; n < i->n; n++) d[n].U[l] = 0; break; }
    case G_TXSTORE: { const GpTex *t = m->b->tex[i->k]; int x = a[0].I[l], y = i->x > 1 ? a[1].I[l] : 0, z = i->x > 2 ? a[2].I[l] : 0; float v[4] = {c[0].F[l], c[1].F[l], c[2].F[l], c[3].F[l]}; if (t && t->px && m->cover >> l & 1 && GFI[t->fmt].size && (u32)x < (u32)t->w && (u32)y < (u32)t->h && (u32)z < (u32)(t->d * t->layers)) gf_store(t->fmt, gt_at(t, 0, z) + (u64)((u32)y * (u32)t->w + (u32)x) * GFI[t->fmt].size, v); break; }
    case G_MINV: case G_MDET: { int n = i->x; float M[4][4], N[4][4]; for (int j = 0; j < n; j++) for (int k = 0; k < n; k++) M[j][k] = a[j * n + k].F[l]; if (i->op == G_MDET) { d->F[l] = det_(M, n); break; } inv_(M, N, n); for (int j = 0; j < n; j++) for (int k = 0; k < n; k++) d[j * n + k].F[l] = N[j][k]; break; }
    case G_F16TO32: d[0].F[l] = half2f(a->U[l] & 65535); if (i->n > 1) d[1].F[l] = half2f(a->U[l] >> 16); break;
    case G_F32TO16: d->U[l] = f2half(a->F[l]) | (i->x ? f2half(a[1].F[l]) << 16 : 0); break;
    case G_PACK: { u32 v = 0; int n = i->x & 7, bits = 32 / n, sg = i->x & 8; for (int k = 0; k < n; k++) { float f = a[k].F[l], lo = sg ? -1 : 0, mx = sg ? (float)((1u << (bits - 1)) - 1) : (float)((1ull << bits) - 1); f = f > lo ? f < 1 ? f : 1 : lo; i32 q = (i32)(f * mx + (f < 0 ? -.5f : .5f)); v |= ((u32)q & (u32)((1ull << bits) - 1)) << (k * bits); } d->U[l] = v; break; }
    case G_UNPACK: { u32 v = a->U[l]; int n = i->x & 7, bits = 32 / n, sg = i->x & 8; float o[4]; for (int k = 0; k < n; k++) { u32 q = v >> (k * bits) & (u32)((1ull << bits) - 1); if (sg) { i32 z = (i32)(q << (32 - bits)) >> (32 - bits); float f = (float)z / (float)((1u << (bits - 1)) - 1); o[k] = f < -1 ? -1 : f; } else o[k] = (float)q / (float)((1ull << bits) - 1); } for (int k = 0; k < n; k++) d[k].F[l] = o[k]; break; }
    }
}
/* Pixels may part ways at a jump. Always the ones that are furthest behind go on, until they are where others wait: so they meet again after an if or a loop. */
static u32 run(Vm *m, u32 live) {
    const Gi *code = m->s->code; Rg *r = m->r; u32 pc[4], gone = 0, start = live; u32 loops = 0;
    for (int l = 0; l < 4; l++) pc[l] = live >> l & 1 ? 0 : ~0u;
    u32 p = 0, wait = ~0u, cur = live; v4i mk; int full;
again:
    if (!live) return start & ~gone;
    p = ~0u; for (int l = 0; l < 4; l++) if (pc[l] < p) p = pc[l]; cur = 0; wait = ~0u; for (int l = 0; l < 4; l++) if (live >> l & 1) { if (pc[l] == p) cur |= 1u << l; else if (pc[l] < wait) wait = pc[l]; }
    full = cur == 15; mk = (v4i){-(i32)(cur & 1), -(i32)(cur >> 1 & 1), -(i32)(cur >> 2 & 1), -(i32)(cur >> 3 & 1)};
#define PARK() do { for (int l_ = 0; l_ < 4; l_++) if (cur >> l_ & 1) pc[l_] = p; goto again; } while (0)
#define EACH(expr) for (u32 k = 0; k < i->n; k++) { v4f A = r[i->a + k * i->sa].f, B = r[i->b + k * i->sb].f; Rg *D = &r[i->d + k]; v4i a = (v4i)A, b = (v4i)B; v4u ua = (v4u)A, ub = (v4u)B; (void)a; (void)b; (void)ua; (void)ub; v4f R = (v4f)(expr); D->f = full ? R : pk(mk, R, D->f); } break
#define LANES(T, expr) T R_; v4f Q_ = V(0); for (int l = 0; l < 4; l++) { R_ = (expr); union { T t; float f; } z_; z_.t = R_; Q_[l] = z_.f; } Q_;
    for (;;) {
        if (p >= wait) PARK();
        const Gi *i = &code[p++];
        switch (i->op) {
        case G_END: live &= ~cur; for (int l = 0; l < 4; l++) if (cur >> l & 1) pc[l] = ~0u; goto again;
        case G_KILL: gone |= cur; live &= ~cur; for (int l = 0; l < 4; l++) if (cur >> l & 1) pc[l] = ~0u; goto again;
        case G_BR: if (i->d < p) { if (!(++loops & 1023) && (loops > 100000000 || plat_ns() > m->end)) { m->late = 1; return 0; } p = i->d; PARK(); } p = i->d; if (p > wait) PARK(); break;
        case G_BZ: case G_BNZ: {
            v4u v = r[i->a].u; u32 t = 0; for (int l = 0; l < 4; l++) if ((v[l] != 0) == (i->op == G_BNZ)) t |= 1u << l; t &= cur; if (!t) break;
            if (i->d < p && !(++loops & 1023) && (loops > 100000000 || plat_ns() > m->end)) { m->late = 1; return 0; }
            if (t == cur) { if (i->d < p) { p = i->d; PARK(); } p = i->d; if (p > wait) PARK(); break; }
            for (int l = 0; l < 4; l++) if (cur >> l & 1) pc[l] = t >> l & 1 ? i->d : p; goto again; }
        case G_MOV: EACH(A); case G_FADD: EACH(A + B); case G_FSUB: EACH(A - B); case G_FMUL: EACH(A * B); case G_FDIV: EACH(A / B); case G_MAD: EACH(A * B + r[i->c + k * i->sc].f);
        case G_FNEG: EACH(ua ^ 0x80000000u); case G_FABS: EACH(vabs(A)); case G_FSIGN: EACH(pk(A > V(0), V(1), pk(A < V(0), V(-1), V(0)))); case G_FMIN: EACH(vmin(A, B)); case G_FMAX: EACH(vmax(A, B));
        case G_FLOOR: EACH(vfloor(A)); case G_CEIL: EACH(vceil(A)); case G_TRUNC: EACH(vtrunc(A)); case G_RINT: EACH(vrint(A)); case G_FRACT: EACH(A - vfloor(A)); case G_FMOD: EACH(A - B * vfloor(A / B)); case G_FREM: EACH(A - B * vtrunc(A / B));
        case G_SQRT: EACH(vsqrt(A)); case G_RSQ: EACH(V(1) / vsqrt(A)); case G_SIN: EACH(vsincos(A, 0)); case G_COS: EACH(vsincos(A, 1)); case G_TAN: EACH(vsincos(A, 0) / vsincos(A, 1)); case G_ASIN: EACH(vasin(A)); case G_ACOS: EACH(V(1.5707963268f) - vasin(A));
        case G_ATAN: EACH(vatan(A)); case G_ATAN2: EACH(vatan2(A, B));
        case G_SINH: EACH(pk(vabs(A) < V(.05f), A + A * A * A * V(1 / 6.f), (vexp2(A * V(1.44269504f)) - vexp2(A * V(-1.44269504f))) * V(.5f))); case G_COSH: EACH((vexp2(A * V(1.44269504f)) + vexp2(A * V(-1.44269504f))) * V(.5f));
        case G_TANH: EACH(pk(vabs(A) < V(.02f), A - A * A * A * V(1 / 3.f), V(1) - V(2) / (vexp2(A * V(2.88539008f)) + V(1)))); case G_ASINH: EACH((v4f)((v4i)(vlog2(vabs(A) + vsqrt(A * A + V(1))) * V(.693147181f)) | (a & (i32)0x80000000))); case G_ACOSH: EACH(vlog2(A + vsqrt(A * A - V(1))) * V(.693147181f)); case G_ATANH: EACH(vlog2((V(1) + A) / (V(1) - A)) * V(.34657359f));
        case G_EXP2: EACH(vexp2(A)); case G_LOG2: EACH(vlog2(A)); case G_POW: EACH(vpow(A, B));
        case G_IADD: EACH(ua + ub); case G_ISUB: EACH(ua - ub); case G_IMUL: EACH(ua * ub); case G_INEG: EACH(-ua); case G_IABS: EACH((v4u)pk(a < 0, (v4f)-ua, A)); case G_ISIGN: EACH(((v4i)(a > 0) & 1) | (a >> 31));
        case G_SDIV: EACH(({ LANES(i32, b[l] == 0 || (b[l] == -1 && a[l] == (i32)0x80000000) ? 0 : a[l] / b[l]) })); case G_UDIV: EACH(({ LANES(u32, ub[l] == 0 ? 0xFFFFFFFFu : ua[l] / ub[l]) }));
        case G_SREM: EACH(({ LANES(i32, b[l] == 0 || b[l] == -1 ? 0 : a[l] % b[l]) })); case G_SMOD: EACH(({ LANES(i32, b[l] == 0 || b[l] == -1 ? 0 : (a[l] % b[l] != 0 && (a[l] ^ b[l]) < 0) ? a[l] % b[l] + b[l] : a[l] % b[l]) })); case G_UREM: EACH(({ LANES(u32, ub[l] == 0 ? 0 : ua[l] % ub[l]) }));
        case G_SMIN: EACH(pk(b < a, B, A)); case G_SMAX: EACH(pk(b > a, B, A)); case G_UMIN: EACH(pk((v4i)(ub < ua), B, A)); case G_UMAX: EACH(pk((v4i)(ub > ua), B, A));
        case G_AND: EACH(ua & ub); case G_OR: EACH(ua | ub); case G_XOR: EACH(ua ^ ub); case G_NOT: EACH(~ua); case G_SHL: EACH(ua << (ub & 31)); case G_SHR: EACH(ua >> (ub & 31)); case G_SAR: EACH(a >> (b & 31));
        case G_POPC: EACH(({ LANES(u32, (u32)({ u32 x = ua[l]; x -= x >> 1 & 0x55555555; x = (x & 0x33333333) + (x >> 2 & 0x33333333); (x + (x >> 4) & 0x0F0F0F0F) * 0x01010101 >> 24; })) }));
        case G_BREV: EACH(({ LANES(u32, ({ u32 x = ua[l]; x = (x >> 1 & 0x55555555) | (x & 0x55555555) << 1; x = (x >> 2 & 0x33333333) | (x & 0x33333333) << 2; x = (x >> 4 & 0x0F0F0F0F) | (x & 0x0F0F0F0F) << 4; __builtin_bswap32(x); })) }));
        case G_CTZ: EACH(({ LANES(i32, ua[l] ? __builtin_ctz(ua[l]) : i->x ? 32 : -1) })); case G_CLZ: EACH(({ LANES(i32, i->x == 1 ? (ua[l] ? __builtin_clz(ua[l]) : 32) : ({ u32 q = i->x == 2 && a[l] < 0 ? ~ua[l] : ua[l]; q ? 31 - __builtin_clz(q) : -1; })) }));
        case G_MULHU: EACH(({ LANES(u32, (u32)((u64)ua[l] * ub[l] >> 32)) })); case G_MULHS: EACH(({ LANES(u32, (u32)((long long)a[l] * b[l] >> 32)) }));
        case G_FEQ: EACH(A == B); case G_FNE: EACH(A != B); case G_FLT: EACH(A < B); case G_FLE: EACH(A <= B); case G_IEQ: EACH(a == b); case G_INE: EACH(a != b); case G_SLT: EACH(a < b); case G_SLE: EACH(a <= b); case G_ULT: EACH(ua < ub); case G_ULE: EACH(ua <= ub);
        case G_ISNAN: EACH(A != A); case G_ISINF: EACH((a & 0x7FFFFFFF) == 0x7F800000);
        case G_SEL: EACH(pk(a != 0, B, r[i->c + k * i->sc].f)); case G_F2I: EACH(toi(A)); case G_F2U: EACH(({ LANES(u32, A[l] > 0 ? A[l] < 4294967040.f ? (u32)A[l] : 0xFFFFFFFFu : 0) })); case G_I2F: EACH(tof(a)); case G_U2F: EACH(__builtin_convertvector(ua, v4f));
        case G_DOT: { v4f s = r[i->a].f * r[i->b].f; for (u32 k = 1; k < i->n; k++) s += r[i->a + k * i->sa].f * r[i->b + k * i->sb].f; r[i->d].f = full ? s : pk(mk, s, r[i->d].f); break; }
        case G_ANY: case G_ALL: { v4u s = r[i->a].u; for (u32 k = 1; k < i->n; k++) s = i->op == G_ANY ? s | r[i->a + k].u : s & r[i->a + k].u; r[i->d].f = pk(mk, (v4f)s, r[i->d].f); break; }
        case G_DDX: EACH(__builtin_shufflevector(A, A, 1, 1, 3, 3) - __builtin_shufflevector(A, A, 0, 0, 2, 2)); case G_DDY: EACH((__builtin_shufflevector(A, A, 2, 3, 2, 3) - __builtin_shufflevector(A, A, 0, 1, 0, 1)) * V(m->flip ? -1.f : 1.f));
        case G_FWIDTH: EACH(vabs(__builtin_shufflevector(A, A, 1, 1, 3, 3) - __builtin_shufflevector(A, A, 0, 0, 2, 2)) + vabs(__builtin_shufflevector(A, A, 2, 3, 2, 3) - __builtin_shufflevector(A, A, 0, 1, 0, 1)));
        default: odd(m, i, cur);
        }
    }
}
static void vm_init(GpSh *s, Rg *r) { memset(r, 0, s->nreg * 16u); for (int i = 0; i < s->nk; i++) r[s->k[i].reg].u = VU(s->k[i].v); }

/* ================================================================ triangles */
typedef struct { i32 x[3], y[3]; float z[3], iw[3], pc[3], zb; const float *v[3], *flat; u8 front, pt; } Tri;       /* x, y: 1/256 of a pixel. pt: a point; pc: its middle and size */
#define NBIN 4096
typedef struct {
    GpDraw *d; int nv; struct { u16 src; u8 flat, n; u32 reg; } lk[GP_IO]; int nlk;                 /* corner numbers -> fragment registers */
    float *vt; int nvt, cvt, stride; Tri *bin; int nbin; float pzs;
    Rg *fr; int workers, x0, y0, x1, y1; volatile int late; int early, fcreg, frreg, pcreg, fdreg, out[8]; volatile u64 pix;
    int W, H, psize;
} Dr;
INL float bfac(int f, int k, const float *s, const float *d, const float *c) {
    switch (f) { case GB_ZERO: return 0; case GB_ONE: return 1; case GB_SC: return s[k]; case GB_1SC: return 1 - s[k]; case GB_DC: return d[k]; case GB_1DC: return 1 - d[k]; case GB_SA: return s[3]; case GB_1SA: return 1 - s[3]; case GB_DA: return d[3]; case GB_1DA: return 1 - d[3];
        case GB_CC: return c[k]; case GB_1CC: return 1 - c[k]; case GB_CA: return c[3]; case GB_1CA: return 1 - c[3]; case GB_SAT: return k == 3 ? 1 : s[3] < 1 - d[3] ? s[3] : 1 - d[3]; }
    return 1;
}
static void out1(const GpTex *t, u8 *p, const GpBlend *b, const float *in, const float *bc) {
    float s[4], d[4], o[4]; int f = t->fmt; if (!b->mask) return;
    if (GFI[f].isint) { if (b->mask == 15) { gf_store(f, p, in); return; } load4(f, p, d); for (int k = 0; k < 4; k++) o[k] = b->mask >> k & 1 ? in[k] : d[k]; gf_store(f, p, o); return; }
    int clampit = !(f == GF_RGBA16F || f == GF_RGBA32F || f == GF_R16F || f == GF_RG16F || f == GF_R32F || f == GF_RG32F || f == GF_RG11B10F || f == GF_RGBA8N);
    for (int k = 0; k < 4; k++) s[k] = clampit ? (in[k] > 0 ? in[k] < 1 ? in[k] : 1 : 0) : in[k];
    if (!b->on && b->mask == 15) { gf_store(f, p, s); return; }
    load4(f, p, d);
    if (b->on) { if (b->on == 1 && b->sc == GB_SA && b->dc == GB_1SA && b->oc == GBO_ADD && s[3] == 0 && b->dc == b->da) { if (b->sa == GB_ONE || b->sa == GB_SA || b->sa == GB_ZERO) return; }
        for (int k = 0; k < 4; k++) { int op = k < 3 ? b->oc : b->oa; float x = s[k], y = d[k]; if (op < GBO_MIN) { x *= bfac(k < 3 ? b->sc : b->sa, k, s, d, bc); y *= bfac(k < 3 ? b->dc : b->da, k, s, d, bc); } o[k] = op == GBO_ADD ? x + y : op == GBO_SUB ? x - y : op == GBO_RSUB ? y - x : op == GBO_MIN ? (x < y ? x : y) : x > y ? x : y; } } else memcpy(o, s, 16);
    for (int k = 0; k < 4; k++) if (!(b->mask >> k & 1)) o[k] = d[k];
    gf_store(f, p, o);
}
static u8 sop(int op, u8 v, u32 ref) { switch (op) { case 1: return 0; case 2: return (u8)ref; case 3: return v < 255 ? v + 1 : v; case 4: return v ? v - 1 : 0; case 5: return (u8)~v; case 6: return (u8)(v + 1); case 7: return (u8)(v - 1); } return v; }
INL float *zat(GpDraw *d, int x, int y) { return (float *)(void *)gt_at(d->z, d->zlevel, d->zlayer) + (u32)(y * gt_w(d->z, d->zlevel) + x); }
static void raster(Dr *D, const Tri *t, int Y0, int Y1, Vm *m, u64 *pix) {
    GpDraw *d = D->d; long long ax = t->x[0], ay = t->y[0], bx = t->x[1], by = t->y[1], cx = t->x[2], cy = t->y[2], area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (area <= 0) return;
    long long mnx = ax < bx ? ax : bx, mxx = ax > bx ? ax : bx, mny = ay < by ? ay : by, mxy = ay > by ? ay : by; if (cx < mnx) mnx = cx; if (cx > mxx) mxx = cx; if (cy < mny) mny = cy; if (cy > mxy) mxy = cy;
    long long lx0 = (mnx + 127) >> 8, lx1 = (mxx + 128) >> 8, ly0 = (mny + 127) >> 8, ly1 = (mxy + 128) >> 8;       /* pixels whose middle can be inside */
    int x0 = lx0 > D->x0 ? (int)lx0 : D->x0, x1 = lx1 < D->x1 ? (int)lx1 : D->x1, y0 = ly0 > Y0 ? (int)ly0 : Y0, y1 = ly1 < Y1 ? (int)ly1 : Y1; if (x0 >= x1 || y0 >= y1) return;
    long long A[3] = {-(cy - by), -(ay - cy), -(by - ay)}, B[3] = {cx - bx, ax - cx, bx - ax}, P[3][2] = {{bx, by}, {cx, cy}, {ax, ay}}, E0[3], bi[3];
    int qx = x0 & ~1, qy = y0 & ~1; long long px = (long long)qx * 256 + 128, py = (long long)qy * 256 + 128;
    for (int k = 0; k < 3; k++) { long long dy = -A[k], dx = B[k]; bi[k] = dy < 0 || (dy == 0 && dx > 0) ? 0 : -1; E0[k] = B[k] * (py - P[k][1]) + A[k] * (px - P[k][0]) + bi[k]; }
    double ia = 1.0 / (double)area; float zA = t->z[0]; double dz1 = (double)t->z[1] - zA, dz2 = (double)t->z[2] - zA;
    GpSh *fs = d->fs; Rg *r = m->r; const GpSten *sn = t->front ? &d->sf : &d->sb; int persp = !(t->iw[0] == t->iw[1] && t->iw[1] == t->iw[2]), zon = d->ztest && d->z, son = d->stest && d->st, nomore = 0;
    float *zb = zon ? (float *)(void *)gt_at(d->z, d->zlevel, d->zlayer) : 0; int zw = zon ? gt_w(d->z, d->zlevel) : 0; u8 *sb = son ? gt_at(d->st, 0, d->slayer) : 0; int sw = son ? d->st->w : 0;
    for (int y = qy; y < y1; y += 2) {
        if (D->late || (!(y & 14) && plat_ns() > d->end)) { D->late = 1; return; }
        /* where the row begins and ends, with a pixel to spare */
        double lo = x0, hi = x1; long long e0[3];
        for (int k = 0; k < 3; k++) { e0[k] = E0[k] + (long long)(y - qy) * 256 * B[k]; long long top = e0[k] > e0[k] + 256 * B[k] ? e0[k] : e0[k] + 256 * B[k]; if (A[k] == 0) { if (top < 0) lo = hi; continue; } double x = (double)qx - (double)top / (256.0 * (double)A[k]); if (A[k] > 0) { if (x - 2 > lo) lo = x - 2; } else if (x + 2 < hi) hi = x + 2; }
        if (lo >= hi) continue;
        int xs = (int)lo & ~1, xe = (int)hi + 1; if (xs < qx) xs = qx; if (xe > x1) xe = x1; nomore = 0;
        for (int x = xs; x < xe; x += 2) {
            long long e[3][4]; u32 c = 0;
            for (int k = 0; k < 3; k++) { long long q = e0[k] + (long long)(x - qx) * 256 * A[k]; e[k][0] = q; e[k][1] = q + 256 * A[k]; e[k][2] = q + 256 * B[k]; e[k][3] = q + 256 * (A[k] + B[k]); }
            for (int l = 0; l < 4; l++) { int X = x + (l & 1), Y = y + (l >> 1); if ((e[0][l] | e[1][l] | e[2][l]) >= 0 && X >= x0 && X < x1 && Y >= y0 && Y < y1) c |= 1u << l; }
            if (!c) { if (nomore) break; continue; } nomore = 1;
            float w1[4], w2[4]; Rg z; for (int l = 0; l < 4; l++) { w1[l] = (float)((double)(e[1][l] - bi[1]) * ia); w2[l] = (float)((double)(e[2][l] - bi[2]) * ia); double q = zA + dz1 * w1[l] + dz2 * w2[l] + t->zb; z.F[l] = q < 0 ? 0 : q > 1 ? 1 : (float)q; }
            if (son) for (int l = 0; l < 4; l++) if (c >> l & 1) { int X = x + (l & 1), Y = y + (l >> 1); u8 *s = sb + Y * sw + X; if (cmpf(sn->func, (float)(sn->ref & sn->rmask), (float)(*s & sn->rmask))) continue; c &= ~(1u << l); *s = (u8)((*s & ~sn->wmask) | (sop(sn->fail, *s, sn->ref) & sn->wmask)); }
            int dl = fs && fs->fdepth && !fs->early;
            if (zon && !dl) { for (int l = 0; l < 4; l++) if (c >> l & 1) { int X = x + (l & 1), Y = y + (l >> 1); float *q = zb + Y * zw + X; int ok = cmpf(d->zfunc, z.F[l], *q); if (ok && d->zwrite && D->early) *q = z.F[l]; if (son && (!ok || D->early)) { u8 *s = sb + Y * sw + X; *s = (u8)((*s & ~sn->wmask) | (sop(ok ? sn->pass : sn->zfail, *s, sn->ref) & sn->wmask)); } if (!ok) c &= ~(1u << l); } }
            else if (son && !zon && D->early) for (int l = 0; l < 4; l++) if (c >> l & 1) { int X = x + (l & 1), Y = y + (l >> 1); u8 *s = sb + Y * sw + X; *s = (u8)((*s & ~sn->wmask) | (sop(sn->pass, *s, sn->ref) & sn->wmask)); }
            if (!c) continue;
            if (fs) {
                v4f W1 = {w1[0], w1[1], w1[2], w1[3]}, W2 = {w2[0], w2[1], w2[2], w2[3]}, i0 = V(t->iw[0]), iw = i0 + W1 * V(t->iw[1] - t->iw[0]) + W2 * V(t->iw[2] - t->iw[0]), w = V(1) / iw, k1 = W1, k2 = W2; if (persp) { k1 = W1 * V(t->iw[1]) * w; k2 = W2 * V(t->iw[2]) * w; }
                for (int k = 0; k < D->nlk; k++) { int s = D->lk[k].src; Rg *o = r + D->lk[k].reg; if (D->lk[k].flat) { for (int j = 0; j < D->lk[k].n; j++) { union { float f; u32 u; } q = {t->flat[s + j]}; o[j].u = VU(q.u); } continue; } for (int j = 0; j < D->lk[k].n; j++) { float a = t->v[0][s + j]; o[j].f = V(a) + k1 * V(t->v[1][s + j] - a) + k2 * V(t->v[2][s + j] - a); } }
                if (D->fcreg >= 0) { Rg *o = r + D->fcreg; float fx = (float)x + .5f, fy = (float)y + .5f; o[0].f = (v4f){fx, fx + 1, fx, fx + 1}; o[1].f = (v4f){fy, fy, fy + 1, fy + 1}; if (d->fcflip) o[1].f = V((float)d->fcflip) - o[1].f; o[2].f = z.f; o[3].f = iw; }
                if (D->frreg >= 0) r[D->frreg].u = VU(t->front ? ~0u : 0);
                if (D->pcreg >= 0) { float sx = t->pt ? 1 / t->pc[2] : 0; v4f fx = {0, 1, 0, 1}, fy = {0, 0, 1, 1}; r[D->pcreg].f = (fx + V((float)x + .5f - t->pc[0])) * V(sx) + V(.5f); r[D->pcreg + 1].f = (fy + V((float)y + .5f - t->pc[1])) * V(sx) + V(.5f); }
                m->cover = c; u32 ok = run(m, 15); if (m->late) { D->late = 1; return; } c &= ok; if (!c && !son) continue;
                if (dl) { z = r[D->fdreg]; for (int l = 0; l < 4; l++) if (!(z.F[l] >= 0)) z.F[l] = 0; else if (z.F[l] > 1) z.F[l] = 1; }
            }
            if (!D->early) for (int l = 0; l < 4; l++) if (c >> l & 1) { int X = x + (l & 1), Y = y + (l >> 1), ok = 1; if (zon) { float *q = zb + Y * zw + X; if (dl) ok = cmpf(d->zfunc, z.F[l], *q); if (ok && d->zwrite) *q = z.F[l]; } if (son) { u8 *s = sb + Y * sw + X; *s = (u8)((*s & ~sn->wmask) | (sop(ok ? sn->pass : sn->zfail, *s, sn->ref) & sn->wmask)); } if (!ok) c &= ~(1u << l); }
            for (int k = 0; k < d->ncol; k++) if (d->col[k] && D->out[k] >= 0) { const GpTex *T = d->col[k]; Rg *o = r + D->out[k]; u8 *base = gt_at(T, d->level[k], d->layer[k]); int tw = gt_w(T, d->level[k]), zz = GFI[T->fmt].size;
                for (int l = 0; l < 4; l++) if (c >> l & 1) { float v[4] = {o[0].F[l], o[1].F[l], o[2].F[l], o[3].F[l]}; out1(T, base + (u32)((y + (l >> 1)) * tw + x + (l & 1)) * (u32)zz, &d->bl[k], v, d->bc); } }
            for (u32 q = c; q; q &= q - 1) ++*pix;
        }
    }
}
/* the picture is cut into strips; every core draws all triangles in its own, in the right order, so nobody touches the same pixel */
static void band(void *x, int w) {
    Dr *D = x; int h = D->y1 - D->y0, n = D->workers, a = D->y0 + (int)((long long)h * w / n), b = D->y0 + (int)((long long)h * (w + 1) / n); if (w) a &= ~1; if (w < n - 1) b &= ~1; u64 pix = 0;
    Vm m = {D->d->fs, D->fr ? D->fr + (u32)w * (D->d->fs->nreg + 1) : 0, D->d->fb, 15, D->d->fcflip != 0, D->d->end, 0};
    for (int i = 0; i < D->nbin && !D->late; i++) raster(D, &D->bin[i], a, b, &m, &pix);
    __atomic_add_fetch(&D->pix, pix, __ATOMIC_RELAXED);
}
static void flush(Dr *D) { if (D->nbin) { long long ar = 0; for (int i = 0; i < D->nbin && ar < 4000000; i++) { Tri *t = &D->bin[i]; long long q = ((long long)(t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (long long)(t->y[1] - t->y[0]) * (t->x[2] - t->x[0])) >> 17; ar += q; } int full = D->workers; if (ar < 3000) D->workers = 1; if (D->workers > 1) spread(D->workers, band, D); else band(D, 0); D->workers = full; } D->nbin = 0; D->nvt = 0; }

static i32 fx8(float v) { v *= 256; return (i32)(v < 0 ? v - .5f : v + .5f); }
static void scr(Dr *D, const float *v, float *o) { GpDraw *d = D->d; float iw = 1 / v[3]; o[0] = d->vx + (v[0] * iw + 1) * .5f * d->vw; o[1] = d->vy + (v[1] * iw + 1) * .5f * d->vh; float z = v[2] * iw; if (d->zneg) z = (z + 1) * .5f; o[2] = d->z0 + z * (d->z1 - d->z0); o[3] = iw; }
static void put(Dr *D, const float *s[3], const float *v[3], const float *flat, int front, int pt, const float *pc, float zb) {
    if (D->nbin >= NBIN) return; Tri *t = &D->bin[D->nbin]; for (int k = 0; k < 3; k++) { t->x[k] = fx8(s[k][0]); t->y[k] = fx8(s[k][1]); t->z[k] = s[k][2]; t->iw[k] = s[k][3]; t->v[k] = v[k]; }
    long long a = (long long)(t->x[1] - t->x[0]) * (t->y[2] - t->y[0]) - (long long)(t->y[1] - t->y[0]) * (t->x[2] - t->x[0]); if (!a) return;
    if (a < 0) { i32 q = t->x[1]; t->x[1] = t->x[2]; t->x[2] = q; q = t->y[1]; t->y[1] = t->y[2]; t->y[2] = q; float f = t->z[1]; t->z[1] = t->z[2]; t->z[2] = f; f = t->iw[1]; t->iw[1] = t->iw[2]; t->iw[2] = f; const float *p = t->v[1]; t->v[1] = t->v[2]; t->v[2] = p; }
    t->front = (u8)front; t->flat = flat; t->pt = (u8)pt; t->zb = zb; if (pc) memcpy(t->pc, pc, 12); D->nbin++; D->d->tris++;
}
static void gline(Dr *D, const float *a, const float *b, const float *flat, float zb);
static float *room(Dr *D) { return D->nvt < D->cvt ? D->vt + (u32)(D->nvt++ * D->stride) : 0; }
static void tri(Dr *D, const float *a, const float *b, const float *c, const float *flat) {
    GpDraw *d = D->d; const float *in[3] = {a, b, c}; float s[12][4]; const float *P[12], *Q[12]; int n = 3; u32 all = ~0u, any = 0;
    for (int k = 0; k < 3; k++) { const float *v = in[k]; float w = v[3], g = 8 * w; u32 o = 0; if (!(w > 1e-7f)) o |= 1; if (!d->zclamp) { if (!(d->zneg ? v[2] >= -w : v[2] >= 0)) o |= 2; if (!(v[2] <= w)) o |= 4; } if (v[0] < -w) o |= 64; if (v[0] > w) o |= 128; if (v[1] < -w) o |= 256; if (v[1] > w) o |= 512; if (v[0] < -g) o |= 8; if (v[0] > g) o |= 16; if (v[1] < -g) o |= 32; if (v[1] > g) o |= 1024; if (v[0] != v[0] || v[1] != v[1] || v[2] != v[2] || w != w) return; all &= o; any |= o; P[k] = v; }
    if (all) return;
    if (any & (1 | 2 | 4 | 8 | 16 | 32 | 1024)) {                             /* cut off what sticks out behind the eye, in front, at the back, or very far to the side */
        static const u16 bit[7] = {1, 2, 4, 8, 16, 32, 1024};
        for (int p = 0; p < 7 && n; p++) { if (!(any & bit[p])) continue; int m = 0; float dist[12];
            for (int k = 0; k < n; k++) { const float *v = P[k]; switch (p) { case 0: dist[k] = v[3] - 1e-6f; break; case 1: dist[k] = d->zneg ? v[2] + v[3] : v[2]; break; case 2: dist[k] = v[3] - v[2]; break; case 3: dist[k] = v[0] + 8 * v[3]; break; case 4: dist[k] = 8 * v[3] - v[0]; break; case 5: dist[k] = v[1] + 8 * v[3]; break; default: dist[k] = 8 * v[3] - v[1]; } }
            for (int k = 0; k < n && m < 10; k++) { int j = (k + 1) % n; if (dist[k] >= 0) Q[m++] = P[k]; if ((dist[k] >= 0) != (dist[j] >= 0)) { float *o = room(D); if (!o) return; int i0 = dist[k] >= 0 ? k : j, i1 = k + j - i0; float f = dist[i0] / (dist[i0] - dist[i1]); for (int q = 0; q < D->stride; q++) o[q] = P[i0][q] + (P[i1][q] - P[i0][q]) * f; Q[m++] = o; } }
            n = m; for (int k = 0; k < n; k++) P[k] = Q[k]; }
        if (n < 3) return;
    }
    for (int k = 0; k < n; k++) scr(D, P[k], s[k]);
    double ar = 0; for (int k = 0; k < n; k++) { int j = (k + 1) % n; ar += (double)s[k][0] * s[j][1] - (double)s[j][0] * s[k][1]; } if (ar == 0) return;
    int front = (ar < 0) == (d->ccw != 0); if (d->cull & (front ? 1 : 2)) return;                      /* y goes down: a positive area is clockwise to the eye */
    float zb = 0; if (d->bias != 0 || d->slope != 0) { float x1 = s[1][0] - s[0][0], y1 = s[1][1] - s[0][1], x2 = s[2][0] - s[0][0], y2 = s[2][1] - s[0][1], q = x1 * y2 - x2 * y1, z1 = s[1][2] - s[0][2], z2 = s[2][2] - s[0][2]; if (q != 0) { float gx = (z1 * y2 - z2 * y1) / q, gy = (x1 * z2 - x2 * z1) / q; if (gx < 0) gx = -gx; if (gy < 0) gy = -gy; zb = d->slope * (gx > gy ? gx : gy); } zb += d->bias * (1 / 16777216.f); if (d->biasclamp > 0 && zb > d->biasclamp) zb = d->biasclamp; if (d->biasclamp < 0 && zb < d->biasclamp) zb = d->biasclamp; }
    if (d->wire) { for (int k = 0; k < n; k++) gline(D, P[k], P[(k + 1) % n], flat, zb); return; }
    for (int k = 1; k + 1 < n; k++) { const float *S[3] = {s[0], s[k], s[k + 1]}, *U[3] = {P[0] + 4, P[k] + 4, P[k + 1] + 4}; put(D, S, U, flat + 4, front, 0, 0, zb); }
}
static void gline(Dr *D, const float *a, const float *b, const float *flat, float zb) {
    GpDraw *d = D->d; float s[2][4], q[4][4]; const float *P[2] = {a, b};
    for (int p = 0; p < 3; p++) { float e[2]; for (int k = 0; k < 2; k++) e[k] = p == 0 ? P[k][3] - 1e-6f : p == 1 ? (d->zneg ? P[k][2] + P[k][3] : P[k][2]) : P[k][3] - P[k][2]; if (p && d->zclamp) break; if (!(e[0] >= 0) && !(e[1] >= 0)) return; if (e[0] >= 0 && e[1] >= 0) continue; float *o = room(D); if (!o) return; float f = e[0] / (e[0] - e[1]); for (int k = 0; k < D->stride; k++) o[k] = P[0][k] + (P[1][k] - P[0][k]) * f; P[e[0] >= 0] = o; }
    scr(D, P[0], s[0]); scr(D, P[1], s[1]); float dx = s[1][0] - s[0][0], dy = s[1][1] - s[0][1], w = (d->lw > 1 ? d->lw : 1) * .5f; if ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) > 60000 || dx != dx || dy != dy) return;
    int flatl = (dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy); for (int k = 0; k < 4; k++) { memcpy(q[k], s[k >> 1], 16); float m = k & 1 ? w : -w; if (flatl) q[k][1] += m; else q[k][0] += m; }
    const float *S1[3] = {q[0], q[1], q[2]}, *S2[3] = {q[2], q[1], q[3]}, *U1[3] = {P[0] + 4, P[0] + 4, P[1] + 4}, *U2[3] = {P[1] + 4, P[0] + 4, P[1] + 4}; put(D, S1, U1, flat + 4, 1, 0, 0, zb); put(D, S2, U2, flat + 4, 1, 0, 0, zb);
}
static void point(Dr *D, const float *a) {
    GpDraw *d = D->d; float s[4], q[4][4], w = D->psize >= 0 ? a[4 + D->psize] : d->ps; if (!(a[3] > 1e-7f) || (!d->zclamp && (a[2] > a[3] || (d->zneg ? a[2] < -a[3] : a[2] < 0)))) return; scr(D, a, s); if (!(w > 0)) return; if (w < 1) w = 1; if (w > 1024) w = 1024; if (!(s[0] > -4000 && s[0] < 20000 && s[1] > -4000 && s[1] < 20000)) return;
    float pc[3] = {s[0], s[1], w}; for (int k = 0; k < 4; k++) { memcpy(q[k], s, 16); q[k][0] += (k & 1 ? w : -w) * .5f; q[k][1] += (k & 2 ? w : -w) * .5f; } const float *S1[3] = {q[0], q[1], q[2]}, *S2[3] = {q[2], q[1], q[3]}, *U[3] = {a + 4, a + 4, a + 4}; put(D, S1, U, a + 4, 1, 1, pc, 0); put(D, S2, U, a + 4, 1, 1, pc, 0);
}

/* ---- corners */
static const u8 ATS[12] = {4, 1, 1, 2, 2, 4, 4, 2, 8, 4, 1, 4};
static void attr(const GpAttr *a, u64 idx, Rg *o, int n, int l) {
    u32 v[4] = {0, 0, 0, 0}; float *f = (float *)(void *)v; if (a->isint) v[3] = 1; else f[3] = 1; if (!a->on || !a->buf) { memcpy(v, a->cur, 16); goto out; }
    { u64 at = a->off + idx * a->stride; int z = ATS[a->fmt], cnt = a->fmt == 9 || a->fmt == 11 ? 1 : a->n; if (at + (u32)(z * cnt) > a->blen) goto out; const u8 *p = a->buf + at;
    for (int k = 0; k < cnt && k < 4; k++, p += z) { i32 i = 0; double q = 0; u32 w = 0;
        switch (a->fmt) { case 0: memcpy(&v[k], p, 4); continue; case 1: i = p[0]; q = 255; break; case 2: i = (signed char)p[0]; q = 127; break; case 3: i = p[0] | p[1] << 8; q = 65535; break; case 4: i = (short)(p[0] | p[1] << 8); q = 32767; break;
            case 5: memcpy(&w, p, 4); if (a->isint) v[k] = w; else f[k] = a->norm ? (float)((double)w / 4294967295.0) : (float)w; continue; case 6: memcpy(&i, p, 4); q = 2147483647.0; break; case 7: f[k] = half2f((u32)(p[0] | p[1] << 8)); continue; case 8: { double dd; memcpy(&dd, p, 8); f[k] = (float)dd; continue; }
            case 9: memcpy(&w, p, 4); f[0] = (float)(w & 1023) / (a->norm ? 1023 : 1); f[1] = (float)(w >> 10 & 1023) / (a->norm ? 1023 : 1); f[2] = (float)(w >> 20 & 1023) / (a->norm ? 1023 : 1); f[3] = (float)(w >> 30) / (a->norm ? 3 : 1); goto out;
            case 11: memcpy(&w, p, 4); for (int j = 0; j < 4; j++) { i32 s = j < 3 ? (i32)(w << (22 - 10 * j)) >> 22 : (i32)w >> 30; f[j] = a->norm ? (float)s / (j < 3 ? 511.f : 1.f) : (float)s; if (a->norm && f[j] < -1) f[j] = -1; } goto out;
            case 10: { static const u8 sw[4] = {2, 1, 0, 3}; f[sw[k]] = (float)p[0] / 255; continue; } }
        if (a->isint) v[k] = (u32)i; else { double g = a->norm ? i / q : i; f[k] = (float)(g < -1 && a->norm ? -1 : g); } } }
out: for (int k = 0; k < n; k++) o[k].U[l] = v[k];
}
typedef struct { Dr *D; const u32 *ids; int n; int inst; float *out; Rg *mem; int parts; volatile int late; } Vj;
static void corners(void *x, int w) {
    Vj *j = x; GpDraw *d = j->D->d; GpSh *s = d->vs; Vm m = {s, j->mem + (u32)w * (s->nreg + 1), d->vb, 15, 0, d->end, 0}; int a = (int)((long long)(j->n + 3) / 4 * w / j->parts) * 4, b = (int)((long long)(j->n + 3) / 4 * (w + 1) / j->parts) * 4; if (b > j->n) b = j->n; Rg *r = m.r;
    for (int i = a; i < b; i += 4) {
        if (!(i & 252) && plat_ns() > d->end) { j->late = 1; return; } int c = b - i < 4 ? b - i : 4;
        for (int k = 0; k < s->nin; k++) { Gio *q = &s->in[k];
            if (q->bi) { u32 v[3] = {0, 0, 0}; for (int l = 0; l < c; l++) { switch (q->bi) { case BI_VID: v[0] = j->ids[i + l]; break; case BI_IID: v[0] = (u32)j->inst + (u32)d->basei; break; case BI_BVID: v[0] = (u32)(d->isz ? d->basev : d->first); break; case BI_BIID: v[0] = (u32)d->basei; break; } r[q->reg].U[l] = v[0]; } continue; }
            const GpAttr *at = 0; for (int e = 0; e < d->nat; e++) if (d->at[e].loc == q->loc) { at = &d->at[e]; break; }
            for (int l = 0; l < 4; l++) if (at) attr(at, at->step ? (u64)((u32)j->inst / (u32)at->step) + (u32)d->basei : j->ids[i + (l < c ? l : 0)], r + q->reg, q->n, l); else for (int e = 0; e < q->n; e++) r[q->reg + (u32)e].F[l] = e == 3 ? 1 : 0; }
        m.cover = (1u << c) - 1; run(&m, m.cover); if (m.late) { j->late = 1; return; }
        for (int l = 0; l < c; l++) { float *o = j->out + (u32)((i + l) * j->D->stride); int at = 4; for (int k = 0; k < s->nout; k++) { Gio *q = &s->out[k]; if (q->bi == BI_POS) for (int e = 0; e < 4; e++) o[e] = r[q->reg + (u32)e].F[l]; else if (q->bi == BI_NONE || q->bi == BI_PSIZE) for (int e = 0; e < q->n; e++) o[at++] = r[q->reg + (u32)e].F[l]; } }
    }
}
static u32 ixat(const GpDraw *d, u64 i) { u64 o = i * (u32)d->isz; if (o + (u32)d->isz > d->ilen) return 0; const u8 *p = d->idx + o; return d->isz == 1 ? p[0] : d->isz == 2 ? (u32)(p[0] | p[1] << 8) : p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
int gp_draw(GpDraw *d, char *err) {
    GpSh *s = d->vs, *f = d->fs; Dr D; int ok = 0; tables(); err[0] = 0; if (!s || s->err[0] || (f && f->err[0])) { fmt(err, 200, "%s", !s ? "no shader" : s->err[0] ? s->err : f->err); return 0; }
    if (d->count < 1 || d->ninst < 1) return 1; memset(&D, 0, sizeof D); D.d = d; D.fcreg = D.frreg = D.pcreg = D.fdreg = D.psize = -1;
    int W = 1 << 30, H = W; for (int k = 0; k < d->ncol; k++) if (d->col[k]) { if (!d->col[k]->px || !GFI[d->col[k]->fmt].size || d->level[k] >= d->col[k]->levels || d->layer[k] >= d->col[k]->layers * gt_d(d->col[k], d->level[k])) { scpy(err, "a picture to draw into isn't usable", 200); return 0; } int w = gt_w(d->col[k], d->level[k]), h = gt_h(d->col[k], d->level[k]); if (w < W) W = w; if (h < H) H = h; }
    if (d->z) { if (!d->z->px || d->z->fmt != GF_D32F || d->zlevel >= d->z->levels || d->zlayer >= d->z->layers * d->z->d) { scpy(err, "the depth picture isn't usable", 200); return 0; } int w = gt_w(d->z, d->zlevel), h = gt_h(d->z, d->zlevel); if (w < W) W = w; if (h < H) H = h; }
    if (d->st) { if (!d->st->px || d->st->fmt != GF_S8 || d->slayer >= d->st->layers * d->st->d) { scpy(err, "the stencil picture isn't usable", 200); return 0; } if (d->st->w < W) W = d->st->w; if (d->st->h < H) H = d->st->h; }
    if (W == 1 << 30) W = H = 0;
    D.x0 = d->sx0 > 0 ? d->sx0 : 0; D.y0 = d->sy0 > 0 ? d->sy0 : 0; D.x1 = d->sx1 < W ? d->sx1 : W; D.y1 = d->sy1 < H ? d->sy1 : H; float vl = d->vw < 0 ? d->vx + d->vw : d->vx, vr = d->vw < 0 ? d->vx : d->vx + d->vw, vt = d->vh < 0 ? d->vy + d->vh : d->vy, vb = d->vh < 0 ? d->vy : d->vy + d->vh; int points = d->topo <= GP_TFAN && d->topo == GP_POINTS;
    if (!points) { if ((float)D.x0 < vl - .5f) D.x0 = (int)vl; if ((float)D.x1 > vr + .5f) D.x1 = (int)(vr + .5f); if ((float)D.y0 < vt - .5f) D.y0 = (int)vt; if ((float)D.y1 > vb + .5f) D.y1 = (int)(vb + .5f); }
    for (int k = 0; k < s->nout; k++) { Gio *q = &s->out[k]; if (q->bi == BI_PSIZE) { D.psize = D.nv; D.nv += q->n; } else if (!q->bi) { if (f) for (int e = 0; e < f->nin; e++) if (!f->in[e].bi && f->in[e].loc == q->loc && D.nlk < GP_IO) { D.lk[D.nlk].src = (u16)D.nv; D.lk[D.nlk].reg = f->in[e].reg; D.lk[D.nlk].n = f->in[e].n < q->n ? f->in[e].n : q->n; D.lk[D.nlk++].flat = f->in[e].flat || f->in[e].base; } D.nv += q->n; } }
    D.stride = 4 + D.nv; D.early = !f || (f->early || (!f->kill && !f->fdepth && !f->writes));
    for (int k = 0; k < 8; k++) D.out[k] = -1;
    if (f) { for (int k = 0; k < f->nin; k++) { if (f->in[k].bi == BI_FCOORD) D.fcreg = (int)f->in[k].reg; if (f->in[k].bi == BI_FRONT) D.frreg = (int)f->in[k].reg; if (f->in[k].bi == BI_PCOORD) D.pcreg = (int)f->in[k].reg; } for (int k = 0; k < f->nout; k++) { if (f->out[k].bi == BI_FDEPTH) D.fdreg = (int)f->out[k].reg; else if (!f->out[k].bi && f->out[k].loc >= 0 && f->out[k].loc < 8) D.out[f->out[k].loc] = (int)f->out[k].reg; } if (f->fdepth && D.fdreg < 0) f->fdepth = 0; }
    int nc = cores(), h = D.y1 - D.y0; D.workers = nc > 1 && h > 15 ? (nc * 3 < h / 4 ? nc * 3 : h / 4) : 1; if (D.workers > 48) D.workers = 48;
    int lo = 0, uniq = 0; u32 mn = ~0u, mx = 0;
    if (d->isz) { u32 cut = d->isz == 1 ? 255 : d->isz == 2 ? 65535 : ~0u; for (int i = 0; i < d->count; i++) { u32 v = ixat(d, (u64)(u32)d->first + (u32)i); if (d->restart && v == cut) continue; if (v < mn) mn = v; if (v > mx) mx = v; } if (mn > mx) return 1; if (mx - mn < (u32)d->count * 2 + 64 && mx - mn < 4000000) { uniq = 1; lo = (int)mn; } }
    int nid = uniq ? (int)(mx - mn + 1) : d->count; u32 *ids = kmalloc((u32)nid * 4 + 16); D.cvt = nid * (nid < 4096 ? 8 : 1) + 8192; int vparts = nc > 1 && nid > 256 ? (nid / 128 < nc ? nid / 128 : nc) : 1; if (vparts > 16) vparts = 16;
    D.vt = (u64)D.cvt * (u32)D.stride * 4 < 1u << 30 ? kmalloc((u32)D.cvt * (u32)D.stride * 4) : 0; D.bin = kmalloc(NBIN * sizeof(Tri)); Rg *vr_ = kmalloc((u32)vparts * (s->nreg + 1) * 16 + 16); if (f) D.fr = kmalloc((u32)D.workers * (f->nreg + 1) * 16 + 16);
    if (!ids || !D.vt || !D.bin || !vr_ || (f && !D.fr)) { scpy(err, "not enough memory to draw", 200); goto done; }
    for (int i = 0; i < vparts; i++) vm_init(s, vr_ + (u32)i * (s->nreg + 1)); if (f) for (int i = 0; i < D.workers; i++) vm_init(f, D.fr + (u32)i * (f->nreg + 1));
    for (int i = 0; i < nid; i++) ids[i] = d->isz ? (uniq ? mn + (u32)i : ixat(d, (u64)(u32)d->first + (u32)i)) + (u32)d->basev : (u32)(d->first + i);
    for (int in = 0; in < d->ninst && !D.late; in++) {
        if (D.nvt + nid + 2048 > D.cvt) flush(&D);
        float *base = D.vt + (u32)(D.nvt * D.stride); D.nvt += nid; Vj j = {&D, ids, nid, in, base, vr_, vparts, 0}; if (vparts > 1) spread(vparts, corners, &j); else corners(&j, 0); if (j.late) { D.late = 1; break; }
        if (D.x0 >= D.x1 || D.y0 >= D.y1) continue;
        u32 cut = d->isz == 1 ? 255 : d->isz == 2 ? 65535 : ~0u; int run_ = 0; const float *q[3] = {0, 0, 0}, *fst = 0; int T = d->topo;
        for (int i = 0; i < d->count && !D.late; i++) {
            if (D.nbin > NBIN - 32 || D.cvt - D.nvt < 24) { int keep = D.nvt; flush(&D); D.nvt = keep; if (D.cvt - D.nvt < 24) D.nvt = (int)((base - D.vt) / D.stride) + nid; }
            const float *v; if (d->isz) { u32 x = uniq || d->restart ? ixat(d, (u64)(u32)d->first + (u32)i) : 0; if (d->restart && x == cut) { if (T == GP_LLOOP && run_ > 2) gline(&D, q[2], fst, d->pvlast ? fst : q[2], 0); run_ = 0; continue; } v = base + (u64)(uniq ? x - (u32)lo : (u32)i) * (u32)D.stride; } else v = base + (u64)(u32)i * (u32)D.stride;
            if (!run_) fst = v; q[0] = q[1]; q[1] = q[2]; q[2] = v; run_++;
            switch (T) {
            case GP_POINTS: point(&D, v); break; case GP_LINES: if (!(run_ & 1)) gline(&D, q[1], q[2], d->pvlast ? q[2] : q[1], 0); break; case GP_LSTRIP: case GP_LLOOP: if (run_ > 1) gline(&D, q[1], q[2], d->pvlast ? q[2] : q[1], 0); break;
            case GP_TRIS: if (run_ % 3 == 0) tri(&D, q[0], q[1], q[2], d->pvlast ? q[2] : q[0]); break;
            case GP_TSTRIP: if (run_ > 2) { if (run_ & 1) tri(&D, q[0], q[1], q[2], d->pvlast ? q[2] : q[0]); else tri(&D, q[1], q[0], q[2], d->pvlast ? q[2] : q[0]); } break;
            case GP_TFAN: if (run_ > 2) tri(&D, fst, q[1], q[2], d->pvlast ? q[2] : q[1]); break; }
        }
        if (T == GP_LLOOP && run_ > 2) gline(&D, q[2], fst, d->pvlast ? fst : q[2], 0);
    }
    if (!D.late) flush(&D); ok = !D.late; if (D.late) scpy(err, "the drawing took too long and was stopped", 200); d->pix += D.pix;
done: kfree(ids); kfree(D.vt); kfree(D.bin); kfree(vr_); kfree(D.fr); return ok;
}
void gp_clear(GpTex *t, int lv, int layer, const float *c, int mask, int x0, int y0, int x1, int y1) {
    if (!t || !t->px || lv >= t->levels || !GFI[t->fmt].size) return; tables(); int w = gt_w(t, lv), h = gt_h(t, lv), z = GFI[t->fmt].size; if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > w) x1 = w; if (y1 > h) y1 = h; if (x0 >= x1 || y0 >= y1 || layer >= t->layers * gt_d(t, lv)) return;
    float v[4]; gf_store(t->fmt, (u8 *)v, c); u8 *p = gt_at(t, lv, layer); GpBlend b = {0, 0, 0, 0, 0, 0, 0, (u8)mask};
    for (int y = y0; y < y1; y++) { u8 *q = p + (u64)(u32)(y * w + x0) * (u32)z; if (mask != 15) { for (int x = x0; x < x1; x++, q += z) out1(t, q, &b, c, c); } else if (z == 4) { u32 u; memcpy(&u, v, 4); memset32((u32 *)(void *)q, u, (size_t)(x1 - x0)); } else for (int x = x0; x < x1; x++, q += z) memcpy(q, v, (size_t)z); }
}
typedef struct { GpSh *s; GpBind *b; const u32 *g, *b0; Rg *mem; int parts; u64 end; volatile int late; } Cj;
static void groups(void *x, int w) {
    Cj *j = x; GpSh *s = j->s; Vm m = {s, j->mem + (u32)w * (s->nreg + 1), j->b, 15, 0, j->end, 0}; Rg *r = m.r; u64 all = (u64)j->g[0] * j->g[1] * j->g[2], a = all * (u32)w / (u32)j->parts, b = all * (u32)(w + 1) / (u32)j->parts; u32 L[3] = {(u32)s->local[0], (u32)s->local[1], (u32)s->local[2]}, n = L[0] * L[1] * L[2];
    for (u64 q = a; q < b; q++) { u32 G[3] = {(u32)(q % j->g[0]), (u32)(q / j->g[0] % j->g[1]), (u32)(q / j->g[0] / j->g[1])}; if (plat_ns() > j->end || j->late) { j->late = 1; return; }
        for (u32 i = 0; i < n; i += 4) { m.cover = 0;
            for (u32 l = 0; l < 4 && i + l < n; l++) { m.cover |= 1u << l; u32 id = i + l, I[3] = {id % L[0], id / L[0] % L[1], id / L[0] / L[1]}; for (int k = 0; k < s->nin; k++) { Gio *e = &s->in[k]; for (int c = 0; c < e->n && c < 3; c++) { u32 v = 0; switch (e->bi) { case BI_GID: v = (G[c] + j->b0[c]) * L[c] + I[c]; break; case BI_LID: v = I[c]; break; case BI_WGID: v = G[c] + j->b0[c]; break; case BI_LIDX: v = id; break; case BI_NWG: v = j->g[c]; break; case BI_WGSIZE: v = L[c]; break; case BI_GSIZE: v = j->g[c] * L[c]; break; } r[e->reg + (u32)c].U[l] = v; } } }
            run(&m, m.cover); if (m.late) { j->late = 1; return; } } }
}
int gp_compute(GpSh *s, GpBind *b, const u32 g[3], const u32 b0[3], u64 end, char *err) {
    err[0] = 0; tables(); if (!s || s->err[0]) { fmt(err, 200, "%s", s ? s->err : "no shader"); return 0; } u64 all = (u64)g[0] * g[1] * g[2]; if (!all) return 1; if (g[0] > 65535 * 16 || g[1] > 65535 * 16 || g[2] > 65535 * 16) { scpy(err, "too much work at once", 200); return 0; }
    int n = cores(); if (n > 1) n *= 2; if (n > 32) n = 32; if ((u64)n > all) n = (int)all; Cj j = {s, b, g, b0, kmalloc((u32)n * (s->nreg + 1) * 16 + 16), n, end, 0}; if (!j.mem) { scpy(err, "not enough memory", 200); return 0; }
    for (int i = 0; i < n; i++) vm_init(s, j.mem + (u32)i * (s->nreg + 1)); if (n > 1) spread(n, groups, &j); else groups(&j, 0); kfree(j.mem); if (j.late) scpy(err, "the calculation took too long and was stopped", 200); return !j.late;
}

/* ================================================================ making instructions */
void gpsh_free(GpSh *s) { if (!s) return; kfree(s->code); kfree(s->k); kfree(s->ts); kfree(s->uni); kfree(s); }
GpSh *cg_new(int stage) { GpSh *s = kmalloc(sizeof *s); if (!s) return 0; memset(s, 0, sizeof *s); s->stage = stage; s->nreg = 1; s->local[0] = s->local[1] = s->local[2] = 1; return s; }
void cg_err(Cg *c, const char *f, ...) { if (!c->s->err[0]) { va_list a; va_start(a, f); vfmt(c->s->err, sizeof c->s->err, f, a); va_end(a); } c->bad = 1; }
u32 cg_reg(Cg *c, int n) { u32 r = c->s->nreg; if (n < 0 || n > 65536 || r + (u32)n > 100000) { cg_err(c, "the shader needs too much memory"); return 0; } c->s->nreg += (u32)n; if (c->s->nreg > c->top) c->top = c->s->nreg; return r; }
u32 cg_last(Cg *c, int n) { u32 r = c->last; if (n < 0 || n > 65536 || r + (u32)n > 100000) { cg_err(c, "the shader needs too much memory"); return CG_LAST; } c->last += (u32)n; return CG_LAST + r; }
u32 cg_kn(Cg *c, const u32 *v, int n) {
    GpSh *s = c->s; for (int i = s->nk - 1; i >= 0 && i > s->nk - 600; i--) if (i + n <= s->nk) { int k = 0; while (k < n && s->k[i + k].v == v[k] && s->k[i + k].reg == s->k[i].reg + (u32)k) k++; if (k == n) return s->k[i].reg; }
    while (s->nk + n > s->ck) { int m = s->ck ? s->ck * 2 : 128; Gk *q = kmalloc((u32)m * sizeof *q); if (!q) { cg_err(c, "out of memory"); return 0; } if (s->k) memcpy(q, s->k, (u32)s->nk * sizeof *q); kfree(s->k); s->k = q; s->ck = m; }
    if (s->nk + n > 100000) { cg_err(c, "too many constants"); return CG_CONST; } u32 r = CG_CONST + (u32)s->nk; for (int i = 0; i < n; i++) { s->k[s->nk] = (Gk){CG_CONST + (u32)s->nk, v[i]}; s->nk++; } return r;
}
u32 cg_k(Cg *c, u32 b) { return cg_kn(c, &b, 1); }
u32 cg_kf(Cg *c, float f) { union { float f; u32 u; } v = {f}; return cg_k(c, v.u); }
Gi *cg_op(Cg *c, int op, int n, u32 d, u32 a, u32 b, u32 cc) {
    GpSh *s = c->s; static Gi none; if (s->n == s->cap) { int m = s->cap ? s->cap * 2 : 256; Gi *q = m <= 262144 ? kmalloc((u32)m * sizeof *q) : 0; if (!q) { cg_err(c, "the shader is too long"); return &none; } if (s->code) memcpy(q, s->code, (u32)s->n * sizeof *q); kfree(s->code); s->code = q; s->cap = m; }
    Gi *i = &s->code[s->n++]; memset(i, 0, sizeof *i); i->op = (u8)op; i->n = (u8)n; i->sa = i->sb = i->sc = 1; i->d = d; i->a = a; i->b = b; i->c = cc; return i;
}
u32 cg_op1(Cg *c, int op, int n, u32 a) { u32 d = cg_reg(c, n); cg_op(c, op, n, d, a, 0, 0); return d; }
u32 cg_op2(Cg *c, int op, int n, u32 a, u32 b) { u32 d = cg_reg(c, n); cg_op(c, op, n, d, a, b, 0); return d; }
u32 cg_op3(Cg *c, int op, int n, u32 a, u32 b, u32 e) { u32 d = cg_reg(c, n); cg_op(c, op, n, d, a, b, e); return d; }
int cg_ts(Cg *c, Gts t) { GpSh *s = c->s; if (s->nts % 32 == 0) { if (s->nts > 4000) { cg_err(c, "too many texture reads"); return 0; } Gts *q = kmalloc((u32)(s->nts + 32) * sizeof *q); if (!q) { cg_err(c, "out of memory"); return 0; } if (s->ts) memcpy(q, s->ts, (u32)s->nts * sizeof *q); kfree(s->ts); s->ts = q; } s->ts[s->nts] = t; return s->nts++; }
u32 cg_dot(Cg *c, int n, u32 a, u32 b) { u32 d = cg_reg(c, 1); cg_op(c, G_DOT, n, d, a, b, 0); return d; }
u32 cg_norm(Cg *c, int n, u32 a) { u32 l = cg_op1(c, G_RSQ, 1, cg_dot(c, n, a, a)), d = cg_reg(c, n); cg_op(c, G_FMUL, n, d, a, l, 0)->sb = 0; return d; }
u32 cg_reflect(Cg *c, int n, u32 i, u32 N) { u32 k = cg_op2(c, G_FMUL, 1, cg_dot(c, n, N, i), cg_kf(c, -2)), d = cg_reg(c, n); cg_op(c, G_MAD, n, d, N, k, i)->sb = 0; return d; }
u32 cg_refract(Cg *c, int n, u32 I, u32 N, u32 eta) {
    u32 dt = cg_dot(c, n, N, I), one = cg_kf(c, 1), k = cg_op2(c, G_FSUB, 1, one, cg_op2(c, G_FMUL, 1, cg_op2(c, G_FMUL, 1, eta, eta), cg_op2(c, G_FSUB, 1, one, cg_op2(c, G_FMUL, 1, dt, dt)))), z = cg_kf(c, 0);
    u32 q = cg_op1(c, G_FNEG, 1, cg_op3(c, G_MAD, 1, eta, dt, cg_op1(c, G_SQRT, 1, cg_op2(c, G_FMAX, 1, k, z)))), e = cg_reg(c, n), d = cg_reg(c, n); cg_op(c, G_FMUL, n, e, I, eta, 0)->sb = 0; cg_op(c, G_MAD, n, d, N, q, e)->sb = 0;
    u32 neg = cg_op2(c, G_FLT, 1, k, z), o = cg_reg(c, n); Gi *s = cg_op(c, G_SEL, n, o, neg, z, d); s->sa = s->sb = 0; return o;
}
u32 cg_cross(Cg *c, u32 a, u32 b) { u32 d = cg_reg(c, 3); for (u32 k = 0; k < 3; k++) { u32 i = (k + 1) % 3, j = (k + 2) % 3, t = cg_op1(c, G_FNEG, 1, cg_op2(c, G_FMUL, 1, a + j, b + i)); cg_op(c, G_MAD, 1, d + k, a + i, b + j, t); } return d; }
u32 cg_smooth(Cg *c, int n, u32 a, u32 b, u32 x) { u32 t = cg_op2(c, G_FDIV, n, cg_op2(c, G_FSUB, n, x, a), cg_op2(c, G_FSUB, n, b, a)), u = cg_reg(c, n), v = cg_reg(c, n), w = cg_reg(c, n); cg_op(c, G_FMAX, n, u, t, cg_kf(c, 0), 0)->sb = 0; cg_op(c, G_FMIN, n, u, u, cg_kf(c, 1), 0)->sb = 0; Gi *i = cg_op(c, G_MAD, n, v, u, cg_kf(c, -2), cg_kf(c, 3)); i->sb = i->sc = 0; cg_op(c, G_FMUL, n, w, u, u, 0); cg_op(c, G_FMUL, n, w, w, v, 0); return w; }
u32 cg_matmul(Cg *c, u32 a, int ar, int ac, u32 b, int bc) { u32 d = cg_reg(c, ar * bc); for (int j = 0; j < bc; j++) for (int k = 0; k < ac; k++) { Gi *i = cg_op(c, k ? G_MAD : G_FMUL, ar, d + (u32)(j * ar), a + (u32)(k * ar), b + (u32)(j * ac + k), d + (u32)(j * ar)); i->sb = 0; } return d; }
u32 cg_transpose(Cg *c, u32 a, int r, int cc) { u32 d = cg_reg(c, r * cc); for (int i = 0; i < r; i++) for (int j = 0; j < cc; j++) cg_op(c, G_MOV, 1, d + (u32)(i * cc + j), a + (u32)(j * r + i), 0, 0); return d; }
/* the last look before a shader may run: whatever the compilers did, no instruction can reach outside its registers, slots or program */
int cg_done(Cg *c) {
    GpSh *s = c->s; cg_op(c, G_END, 0, 0, 0, 0, 0); if (c->bad || s->err[0]) { if (!s->err[0]) scpy(s->err, "the shader can't be used", 256); return 0; }
    u32 T = c->top > 1 ? c->top : 1, K = T + c->last, R = K + (u32)s->nk + 1; const char *why = 0; s->nreg = R; if (!s->nk) { cg_k(c, 0); R++; s->nreg = R; }
#define FIX(x) do { if ((x) >= CG_CONST) (x) = (x) - CG_CONST + K; else if ((x) >= CG_LAST) (x) = (x) - CG_LAST + T; } while (0)
    for (int k = 0; k < s->nk; k++) FIX(s->k[k].reg); for (int k = 0; k < s->nin; k++) FIX(s->in[k].reg); for (int k = 0; k < s->nout; k++) FIX(s->out[k].reg);
    for (int k = 0; k < s->nts; k++) { Gts *t = &s->ts[k]; FIX(t->lod); FIX(t->ref); FIX(t->grad); if (t->off >= 0) { u32 q = (u32)t->off; FIX(q); t->off = (i32)q; } }
    for (int k = 0; k < s->n; k++) { Gi *i = &s->code[k]; int op = i->op; if (op != G_BR && op != G_BZ && op != G_BNZ) FIX(i->d); if (op != G_LDB && op != G_STB && op != G_ATOM && op != G_BLEN) FIX(i->a); if (op != G_BLEN) FIX(i->b); if (op != G_LDX) FIX(i->c); }
    for (int k = 0; k < s->n && !why; k++) { Gi *i = &s->code[k]; u32 n = i->n, dn = n, an = i->sa ? n : 1, bn = i->sb ? n : 1, cn = i->sc ? n : 1; if (i->op >= G_NOPS) { why = "instruction"; break; }
        switch (i->op) {
        case G_END: case G_KILL: continue; case G_BR: if (i->d >= (u32)s->n) why = "jump"; continue; case G_BZ: case G_BNZ: if (i->d >= (u32)s->n || i->a >= R) why = "jump"; continue;
        case G_DOT: case G_ANY: case G_ALL: dn = 1; if (i->op != G_DOT) { an = n; bn = 0; } cn = 0; break; case G_LDX: an = 0; bn = 1; cn = 0; if (i->c > R || i->a > R - i->c) why = "array"; break; case G_STX: dn = 0; an = 0; bn = 1; if (i->d > R || i->k > R - i->d) why = "array"; break;
        case G_LDB: an = 0; bn = 1; cn = 0; if (i->k >= GP_SLOTS || i->x > 5) why = "buffer"; break; case G_STB: dn = 0; an = 0; bn = 1; if (i->k >= GP_SLOTS || i->x > 5) why = "buffer"; break; case G_ATOM: dn = 1; an = 0; bn = 1; cn = 2; if (i->k >= GP_SLOTS) why = "buffer"; break; case G_BLEN: dn = 1; an = bn = cn = 0; if (i->k >= GP_SLOTS) why = "buffer"; break;
        case G_TXSIZE: an = i->x & 1; bn = cn = 0; if (i->k >= GP_SLOTS || n > 4) why = "texture"; break; case G_TXSTORE: dn = bn = 0; an = i->x; cn = 4; if (i->k >= GP_SLOTS) why = "texture"; break;
        case G_MINV: case G_MDET: if (i->x < 2 || i->x > 4) why = "matrix"; an = (u32)i->x * i->x; dn = i->op == G_MINV ? an : 1; bn = cn = 0; break; case G_F16TO32: an = 1; bn = cn = 0; break; case G_F32TO16: dn = 1; an = 2; bn = cn = 0; break; case G_PACK: dn = 1; an = 4; bn = cn = 0; if ((i->x & 7) != 2 && (i->x & 7) != 4) why = "pack"; break; case G_UNPACK: dn = 4; an = 1; bn = cn = 0; if ((i->x & 7) != 2 && (i->x & 7) != 4) why = "pack"; break;
        case G_TEX: { dn = 4; bn = cn = 0; if (i->k >= s->nts) { why = "texture"; break; } Gts *t = &s->ts[i->k]; an = 5; if (i->a + 5 > R) an = (u32)(t->dim == 4 ? 3 : t->dim) + (t->arr ? 1u : 0); if (t->proj && i->a + t->proj >= R) why = "texture"; if (t->dim < 1 || t->dim > 4 || t->tex >= GP_SLOTS || t->smp >= GP_SLOTS || t->lod >= R || t->ref >= R || (t->off >= 0 && (u32)t->off + 3 > R) || (t->kind == GT_GRAD && t->grad + 6 > R) || t->proj > 4) why = "texture"; break; }
        default: if (i->op != G_MAD && i->op != G_SEL) cn = 0; }
        if (!why && (i->d > R || dn > R - i->d || (an && (i->a > R || an > R - i->a)) || (bn && (i->b > R || bn > R - i->b)) || (cn && (i->c > R || cn > R - i->c)))) why = "register"; }
    for (int k = 0; k < s->nin + s->nout && !why; k++) { Gio *q = k < s->nin ? &s->in[k] : &s->out[k - s->nin]; u32 need = q->bi == BI_POS || q->bi == BI_FCOORD || (!q->bi && s->stage == 1 && k >= s->nin) ? 4 : q->bi == BI_PCOORD ? 2 : q->n; if (q->reg > R || need > R - q->reg || q->n > 16) why = "input or output"; }
    if (why) { fmt(s->err, 256, "the shader uses a %s that isn't there", why); return 0; } return 1;
}
