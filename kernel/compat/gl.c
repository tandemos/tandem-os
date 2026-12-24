/* Tandem OS compat - the OpenGL engine: transform, light, clip, fill. See gl.h. */
#include "gl.h"
#include "x64.h"
#define ON(e) (c->s.en >> (e) & 1)
static float absf(float v) { return v < 0 ? -v : v; }
static float clampf(float v) { return !(v > 0) ? 0 : v > 1 ? 1 : v; }
static float sqf(float v) { return __builtin_sqrtf(v > 0 ? v : 0); }
static float powf_(float a, float b) { return a <= 0 ? (b == 0) : b == 0 ? 1 : (float)km_pow(a, b); }
static int ifloor(float v) { int i = (int)v; return i - ((float)i > v); }
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static float dot4(const float *a, const float *b) { return dot3(a, b) + a[3] * b[3]; }
static void norm3(float *v) { float l = sqf(dot3(v, v)); if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; } }
static void cp(float *d, const float *s, int n) { for (int i = 0; i < n; i++) d[i] = s[i]; }
void gl_err(Gl *c, int e) { if (!c->err) c->err = e; }

/* ---------------------------------------------------------------- matrices, column by column as OpenGL keeps them */
void gl_ident(float *m) { for (int i = 0; i < 16; i++) m[i] = i % 5 == 0; }
void gl_mul(float *a, const float *b) { float r[16]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r[j * 4 + i] = a[i] * b[j * 4] + a[4 + i] * b[j * 4 + 1] + a[8 + i] * b[j * 4 + 2] + a[12 + i] * b[j * 4 + 3]; cp(a, r, 16); }
static void xf(const float *m, const float *v, float *o) { float r[4]; for (int i = 0; i < 4; i++) r[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3]; cp(o, r, 4); }
int gl_invert(const float *m, float *o) {
    double a[4][8];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 8; j++) a[i][j] = j < 4 ? m[j * 4 + i] : j - 4 == i;
    for (int k = 0; k < 4; k++) {
        int p = k; for (int i = k + 1; i < 4; i++) if ((a[i][k] < 0 ? -a[i][k] : a[i][k]) > (a[p][k] < 0 ? -a[p][k] : a[p][k])) p = i;
        if (a[p][k] == 0) return 0;
        for (int j = 0; j < 8; j++) { double x = a[k][j]; a[k][j] = a[p][j]; a[p][j] = x; }
        double d = a[k][k]; for (int j = 0; j < 8; j++) a[k][j] /= d;
        for (int i = 0; i < 4; i++) if (i != k) { double f = a[i][k]; for (int j = 0; j < 8; j++) a[i][j] -= f * a[k][j]; }
    }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) o[j * 4 + i] = (float)a[i][j + 4];
    return 1;
}
void gl_rotm(float *m, float a, float x, float y, float z) {
    float l = sqf(x * x + y * y + z * z), r = a * 0.017453292519943295f, s = (float)km_sin(r), co = (float)km_cos(r), t = 1 - co;
    gl_ident(m); if (l == 0) return; x /= l; y /= l; z /= l;
    m[0] = x * x * t + co; m[1] = y * x * t + z * s; m[2] = x * z * t - y * s; m[4] = x * y * t - z * s; m[5] = y * y * t + co; m[6] = y * z * t + x * s; m[8] = x * z * t + y * s; m[9] = y * z * t - x * s; m[10] = z * z * t + co;
}
float *gl_top(Gl *c) { return c->s.mmode == 0x1701 ? c->pr[c->npr] : c->s.mmode == 0x1702 ? c->tm[c->ntm] : c->mv[c->nmv]; }
static void fresh(Gl *c) {
    if (!c->dirty) return;
    c->dirty = 0; cp(c->mvp, c->pr[c->npr], 16); gl_mul(c->mvp, c->mv[c->nmv]);
    float i[16]; if (!gl_invert(c->mv[c->nmv], i)) gl_ident(i);
    for (int k = 0; k < 3; k++) for (int j = 0; j < 3; j++) c->nm[k * 3 + j] = i[j * 4 + k];     /* transpose of the inverse: nm[k*3+j] is row j, column k swapped */
}

/* ---------------------------------------------------------------- pixels: tests, blending */
static int cmp(int f, float a, float b) { switch (f) { case 0x200: return 0; case 0x201: return a < b; case 0x202: return a == b; case 0x203: return a <= b; case 0x204: return a > b; case 0x205: return a != b; case 0x206: return a >= b; } return 1; }
static u8 sop(int op, u8 v, int ref) { switch (op) { case 0: return 0; case 0x1E01: return (u8)ref; case 0x1E02: return v < 255 ? v + 1 : 255; case 0x1E03: return v ? v - 1 : 0; case 0x150A: return (u8)~v; case 0x8507: return v + 1; case 0x8508: return v - 1; } return v; }
static float bf(int f, int k, const float *s, const float *d, const float *cc) {
    switch (f) { case 0: return 0; case 1: return 1; case 0x300: return s[k]; case 0x301: return 1 - s[k]; case 0x302: return s[3]; case 0x303: return 1 - s[3]; case 0x304: return d[3]; case 0x305: return 1 - d[3]; case 0x306: return d[k]; case 0x307: return 1 - d[k];
    case 0x308: { float a = s[3] < 1 - d[3] ? s[3] : 1 - d[3]; return k == 3 ? 1 : a; } case 0x8001: return cc[k]; case 0x8002: return 1 - cc[k]; case 0x8003: return cc[3]; case 0x8004: return 1 - cc[3]; }
    return 1;
}
static void put(Gl *c, int i, float z, float *f) {                           /* one finished colour at place i, through all the tests */
    St *s = &c->s;
    if (ON(E_ALPHA) && !cmp(s->afunc, f[3], s->aref)) return;
    if (ON(E_STENCIL)) {
        u8 v = c->st[i], n; u32 a = s->sref & s->smask, b = v & s->smask; int zok = !ON(E_DEPTH) || cmp(s->dfunc, z, c->z[i]);
        int ok = cmp(s->sfunc, (float)(a & 255), (float)(b & 255));
        n = sop(!ok ? s->sfail : zok ? s->zpass : s->zfail, v, s->sref); c->st[i] = (u8)((v & ~s->swmask) | (n & s->swmask));
        if (!ok || !zok) return;
    } else if (ON(E_DEPTH) && !cmp(s->dfunc, z, c->z[i])) return;
    if (ON(E_DEPTH) && s->dmask) c->z[i] = z;
    u32 o = c->col[i];
    if (ON(E_BLEND)) {
        float d[4] = {(o >> 16 & 255) / 255.f, (o >> 8 & 255) / 255.f, (o & 255) / 255.f, (o >> 24) / 255.f}, r[4];
        for (int k = 0; k < 4; k++) f[k] = clampf(f[k]);
        if (s->bsrc == 0x302 && s->bdst == 0x303 && s->bsrca == 0x302 && s->bdsta == 0x303 && s->beq == 0x8006) for (int k = 0; k < 4; k++) r[k] = f[k] * f[3] + d[k] * (1 - f[3]);
        else for (int k = 0; k < 4; k++) {
            float a = f[k] * bf(k == 3 ? s->bsrca : s->bsrc, k, f, d, s->bcol), b = d[k] * bf(k == 3 ? s->bdsta : s->bdst, k, f, d, s->bcol);
            switch (s->beq) { case 0x800A: r[k] = a - b; break; case 0x800B: r[k] = b - a; break; case 0x8007: r[k] = f[k] < d[k] ? f[k] : d[k]; break; case 0x8008: r[k] = f[k] > d[k] ? f[k] : d[k]; break; default: r[k] = a + b; }
        }
        cp(f, r, 4);
    }
    u32 v = (u32)(clampf(f[3]) * 255 + .5f) << 24 | (u32)(clampf(f[0]) * 255 + .5f) << 16 | (u32)(clampf(f[1]) * 255 + .5f) << 8 | (u32)(clampf(f[2]) * 255 + .5f);
    if (!(s->cmask[0] & s->cmask[1] & s->cmask[2] & s->cmask[3])) { u32 m = (s->cmask[3] ? 0xFF000000u : 0) | (s->cmask[0] ? 0xFF0000 : 0) | (s->cmask[1] ? 0xFF00 : 0) | (s->cmask[2] ? 0xFF : 0); v = (v & m) | (o & ~m); }
    c->col[i] = v;
}

/* ---------------------------------------------------------------- textures */
static int wrapi(int i, int n, int m) { if (m == 0x2901) { i %= n; return i < 0 ? i + n : i; } if (m == 0x8370) { int p = 2 * n; i %= p; if (i < 0) i += p; return i < n ? i : p - 1 - i; } if (m == 0x812D) return i < 0 || i >= n ? -1 : i; return i < 0 ? 0 : i >= n ? n - 1 : i; }
static void texel(const Tex *t, const Lvl *l, int x, int y, float *o) {
    x = wrapi(x, l->w, t->ws); y = wrapi(y, l->h, t->wt);
    if (x < 0 || y < 0) { cp(o, t->border, 4); return; }
    u32 v = l->p[y * l->w + x]; o[0] = (float)(v >> 16 & 255); o[1] = (float)(v >> 8 & 255); o[2] = (float)(v & 255); o[3] = (float)(v >> 24);
    for (int k = 0; k < 4; k++) o[k] *= 1 / 255.f;
}
static void lvl(const Tex *t, const Lvl *l, int linear, float s, float r, float *o) {
    if (!(s > -1e6f && s < 1e6f)) s = 0; if (!(r > -1e6f && r < 1e6f)) r = 0;
    if (t->ws == 0x2900) s = clampf(s); if (t->wt == 0x2900) r = clampf(r);
    float u = s * (float)l->w, v = r * (float)l->h;
    if (!linear) { texel(t, l, ifloor(u), ifloor(v), o); return; }
    u -= .5f; v -= .5f; int x = ifloor(u), y = ifloor(v); float a = u - (float)x, b = v - (float)y, p[4][4];
    if (x >= 0 && y >= 0 && x + 1 < l->w && y + 1 < l->h) {                  /* inside: whole numbers are quicker */
        const u32 *q = l->p + y * l->w + x; u32 A = (u32)(a * 256), B = (u32)(b * 256), w0 = (256 - A) * (256 - B), w1 = A * (256 - B), w2 = (256 - A) * B, w3 = A * B, q0 = q[0], q1 = q[1], q2 = q[l->w], q3 = q[l->w + 1];
        #define MIX(sh) (float)((q0 >> sh & 255) * w0 + (q1 >> sh & 255) * w1 + (q2 >> sh & 255) * w2 + (q3 >> sh & 255) * w3) * (1 / (255.f * 65536))
        o[0] = MIX(16); o[1] = MIX(8); o[2] = MIX(0); o[3] = MIX(24); return;
    }
    texel(t, l, x, y, p[0]); texel(t, l, x + 1, y, p[1]); texel(t, l, x, y + 1, p[2]); texel(t, l, x + 1, y + 1, p[3]);
    for (int k = 0; k < 4; k++) o[k] = (p[0][k] * (1 - a) + p[1][k] * a) * (1 - b) + (p[2][k] * (1 - a) + p[3][k] * a) * b;
}
static float log2f_(float v) { union { float f; u32 i; } u = {v}; float e = (float)((int)(u.i >> 23) - 127); u.i = (u.i & 0x7FFFFF) | 0x3F800000; float m = u.f; return e + (-1.7417939f + (2.8212026f + (-1.4699568f + (0.44717955f - 0.056570851f * m) * m) * m) * m); }
static void sample(const Tex *t, float s, float r, float rho2, float *o) {   /* rho2: how many texels one pixel covers, squared */
    int mip = t->minf >= 0x2700; float lod = rho2 > 0 ? .5f * log2f_(rho2) : -99;
    if (lod <= (t->magf == 0x2601 && (t->minf == 0x2700 || t->minf == 0x2702) ? .5f : 0)) { lvl(t, &t->l[0], t->magf == 0x2601, s, r, o); return; }
    int lin = t->minf == 0x2601 || t->minf == 0x2701 || t->minf == 0x2703, top = 0;
    if (!mip) { lvl(t, &t->l[0], lin, s, r, o); return; }
    while (top < 11 && t->l[top + 1].p) top++;
    if (t->minf <= 0x2701) { int l = (int)(lod + .5f); lvl(t, &t->l[l < 0 ? 0 : l > top ? top : l], lin, s, r, o); return; }
    if (lod >= (float)top) { lvl(t, &t->l[top], lin, s, r, o); return; }
    if (lod < 0) lod = 0;
    int l = (int)lod; float f = lod - (float)l, a[4]; lvl(t, &t->l[l], lin, s, r, o); lvl(t, &t->l[l + 1], lin, s, r, a);
    for (int k = 0; k < 4; k++) o[k] = o[k] * (1 - f) + a[k] * f;
}
static void env(const Gl *c, const Tex *t, const float *x, float *f) {       /* how the texture and the colour go together */
    int b = t->base; const float *e = c->s.envc;                              /* 1 alpha, 2 luminance, 3 luminance+alpha, 4 intensity, 5 rgb, 6 rgba */
    int hc = b != 1, ha = b == 1 || b == 3 || b == 4 || b == 6;
    switch (c->s.envm) {
    case 0x1E01: if (hc) cp(f, x, 3); if (ha) f[3] = x[3]; return;
    case 0x2101: if (b == 6) for (int k = 0; k < 3; k++) f[k] = f[k] * (1 - x[3]) + x[k] * x[3]; else if (hc) cp(f, x, 3); return;
    case 0x0BE2: if (hc) for (int k = 0; k < 3; k++) f[k] = f[k] * (1 - x[k]) + e[k] * x[k]; if (b == 4) f[3] = f[3] * (1 - x[3]) + e[3] * x[3]; else if (ha) f[3] *= x[3]; return;
    case 0x0104: if (hc) for (int k = 0; k < 3; k++) f[k] = clampf(f[k] + x[k]); if (b == 4) f[3] = clampf(f[3] + x[3]); else if (ha) f[3] *= x[3]; return;
    }
    if (hc) for (int k = 0; k < 3; k++) f[k] *= x[k];
    if (ha) f[3] *= x[3];
}
static const Tex *curtex(Gl *c) {
    int n = ON(E_TEX2) ? c->s.tex2d : ON(E_TEX1) ? c->s.tex1d : -1;
    if (n < 0) return 0;
    const Tex *t = &c->tex[n]; if (!t->l[0].p) return 0;
    if (t->minf >= 0x2700) { int w = t->l[0].w, h = t->l[0].h; for (int k = 1; w > 1 || h > 1; k++) { w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; if (k > 11 || !t->l[k].p || t->l[k].w != w || t->l[k].h != h) return 0; } }      /* incomplete: as if off */
    return t;
}
static float fog(const Gl *c, float d) { const St *s = &c->s; d = absf(d); if (s->fogm == 0x2601) return s->foge == s->fogs ? 1 : clampf((s->foge - d) / (s->foge - s->fogs)); float q = s->fogd * d; return clampf((float)km_exp(-(s->fogm == 0x801 ? q * q : q))); }

/* ---------------------------------------------------------------- filling */
typedef struct { float x, y, z, q; const float *v, *col; } P2;               /* on the picture: x, y, depth 0..1, 1/w */
static void bounds(Gl *c, int *b) {
    b[0] = b[1] = 0; b[2] = c->w; b[3] = c->h;
    if (ON(E_SCISSOR)) { int *s = c->s.sc; if (s[0] > b[0]) b[0] = s[0]; if (s[1] > b[1]) b[1] = s[1]; if (s[0] + s[2] < b[2]) b[2] = s[0] + s[2]; if (s[1] + s[3] < b[3]) b[3] = s[1] + s[3]; }
}
static i64 fdiv(i64 a, i64 b) { i64 q = a / b; return q - (a % b != 0 && (a < 0) != (b < 0)); }
static void tri(Gl *c, const P2 *a, const P2 *b, const P2 *d, int zoff) {
    i64 X[3], Y[3]; const P2 *p[3] = {a, b, d}; int bd[4];
    for (int i = 0; i < 3; i++) { if (!(p[i]->x > -30000 && p[i]->x < 30000 && p[i]->y > -30000 && p[i]->y < 30000)) return; X[i] = (i64)ifloor(p[i]->x * 256 + .5f); Y[i] = (i64)ifloor(p[i]->y * 256 + .5f); }
    i64 ar = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
    if (!ar) return;
    if (ar < 0) { const P2 *t = p[1]; p[1] = p[2]; p[2] = t; i64 s = X[1]; X[1] = X[2]; X[2] = s; s = Y[1]; Y[1] = Y[2]; Y[2] = s; ar = -ar; }
    bounds(c, bd);
    i64 lo = Y[0] < Y[1] ? Y[0] : Y[1], hi = Y[0] > Y[1] ? Y[0] : Y[1]; if (Y[2] < lo) lo = Y[2]; if (Y[2] > hi) hi = Y[2];
    int y0 = (int)fdiv(lo - 128 + 255, 256), y1 = (int)fdiv(hi - 128, 256); if (y0 < bd[1]) y0 = bd[1]; if (y1 >= bd[3]) y1 = bd[3] - 1;
    const Tex *tx = curtex(c); int fg = ON(E_FOG), flat = p[0]->col == p[1]->col && p[1]->col == p[2]->col;
    /* what changes over the triangle, as value + x step + y step: 0 depth, 1 1/w, 2-5 colour, 6-8 texture s t q, 9 fog distance; all but depth divided by w */
    float g0[10], gx[10], gy[10]; double ia = 65536.0 / (double)ar, x0 = X[0] / 256.0, yy0 = Y[0] / 256.0, e1x = (X[1] - X[0]) / 256.0, e1y = (Y[1] - Y[0]) / 256.0, e2x = (X[2] - X[0]) / 256.0, e2y = (Y[2] - Y[0]) / 256.0;
    for (int k = 0; k < 10; k++) {
        double v[3];
        for (int i = 0; i < 3; i++) { const P2 *q = p[i]; v[i] = k == 0 ? q->z : k == 1 ? q->q : k < 6 ? q->col[k - 2] * q->q : k < 8 ? q->v[V_TEX + k - 6] * q->q : k == 8 ? q->v[V_TEX + 3] * q->q : q->v[V_EYE + 2] * q->q; }
        double d1 = v[1] - v[0], d2 = v[2] - v[0], dx = (d1 * e2y - d2 * e1y) * ia, dy = (d2 * e1x - d1 * e2x) * ia;
        gx[k] = (float)dx; gy[k] = (float)dy; g0[k] = (float)(v[0] + (.5 - x0) * dx + (.5 - yy0) * dy);
    }
    if (zoff) { float m = absf(gx[0]) > absf(gy[0]) ? absf(gx[0]) : absf(gy[0]); g0[0] += m * c->s.offf + c->s.offu * (1 / 16777216.f); }
    int simple = !ON(E_ALPHA) && !ON(E_STENCIL) && ON(E_DEPTH), lod = tx && (tx->minf != tx->magf); float tw = tx ? (float)tx->l[0].w : 1, th = tx ? (float)tx->l[0].h : 1;
    c->tris++;
    for (int y = y0; y <= y1; y++) {
        i64 py = (i64)y * 256 + 128; int l = bd[0], r = bd[2] - 1;
        for (int i = 0; i < 3; i++) {                                        /* where this row is inside each side; a pixel exactly on a shared side belongs to one triangle only */
            int j = (i + 1) % 3; i64 dx = X[j] - X[i], dy = Y[j] - Y[i], e = dx * (py - Y[i]) - dy * (128 - X[i]), th_ = dy < 0 || (dy == 0 && dx < 0) ? 0 : 1;
            if (!dy) { if (e < th_) r = -1; } else if (dy < 0) { i64 q = -fdiv(-(th_ - e), -dy * 256); if (q > l) l = q > r ? r + 1 : (int)q; } else { i64 q = fdiv(e - th_, dy * 256); if (q < r) r = q < l ? l - 1 : (int)q; }
        }
        if (l > r) continue;
        float w[10]; for (int k = 0; k < 10; k++) w[k] = g0[k] + gy[k] * (float)y + gx[k] * (float)l;
        int i = (c->h - 1 - y) * c->w + l; c->pix += (u64)(r - l + 1);
        for (int x = l; x <= r; x++, i++) {
            float z = clampf(w[0]), f[4];
            if (!simple || cmp(c->s.dfunc, z, c->z[i])) {
                float iw = 1 / w[1];
                if (flat) cp(f, p[0]->col, 4); else for (int k = 0; k < 4; k++) f[k] = clampf(w[2 + k] * iw);
                if (tx) {
                    float iq = w[8] != 0 ? 1 / w[8] : 0, s = w[6] * iq, t = w[7] * iq, rho = 0, o[4];
                    if (lod) { float ux = (gx[6] - s * gx[8]) * iq * tw, vx = (gx[7] - t * gx[8]) * iq * th, uy = (gy[6] - s * gy[8]) * iq * tw, vy = (gy[7] - t * gy[8]) * iq * th, ra = ux * ux + vx * vx, rb = uy * uy + vy * vy; rho = ra > rb ? ra : rb; }
                    sample(tx, s, t, rho, o); env(c, tx, o, f);
                }
                if (fg) { float k = fog(c, w[9] * iw); for (int n = 0; n < 3; n++) f[n] = f[n] * k + c->s.fogc[n] * (1 - k); }
                put(c, i, z, f);
            }
            for (int k = 0; k < 10; k++) w[k] += gx[k];
        }
    }
}
static void dot(Gl *c, const P2 *p) {
    float n = c->s.ps < 1 ? 1 : c->s.ps; int s = (int)(n + .5f), bd[4], x0 = s & 1 ? ifloor(p->x) - s / 2 : ifloor(p->x + .5f) - s / 2, y0 = s & 1 ? ifloor(p->y) - s / 2 : ifloor(p->y + .5f) - s / 2; const Tex *t = curtex(c);
    bounds(c, bd); if (!(p->x > -100 && p->x < 20000 && p->y > -100 && p->y < 20000)) return; c->pix += (u64)(s * s);
    for (int y = y0; y < y0 + s; y++) for (int x = x0; x < x0 + s; x++) if (x >= bd[0] && x < bd[2] && y >= bd[1] && y < bd[3]) {
        float f[4], o[4]; for (int k = 0; k < 4; k++) f[k] = clampf(p->col[k]);
        if (t) { float q = p->v[V_TEX + 3]; sample(t, p->v[V_TEX] / (q != 0 ? q : 1), p->v[V_TEX + 1] / (q != 0 ? q : 1), 0, o); env(c, t, o, f); }
        if (ON(E_FOG)) { float k = fog(c, p->v[V_EYE + 2]); for (int n = 0; n < 3; n++) f[n] = f[n] * k + c->s.fogc[n] * (1 - k); }
        put(c, (c->h - 1 - y) * c->w + x, clampf(p->z), f);
    }
}
static void seg(Gl *c, const P2 *a, const P2 *b) {                           /* one pixel per column or row, thicker lines repeat it sideways */
    float dx = b->x - a->x, dy = b->y - a->y; int bd[4], ym = absf(dy) > absf(dx), wd = (int)(c->s.lw + .5f); const Tex *t = curtex(c);
    if (wd < 1) wd = 1;
    bounds(c, bd);
    float A = ym ? a->y : a->x, B = ym ? b->y : b->x, len = B - A; if (!(absf(len) > 0) || !(absf(A) < 1e6f && absf(B) < 1e6f)) return;
    int s = len > 0 ? 1 : -1, n0 = s > 0 ? ifloor(A + .5f) : ifloor(A - .5f), n1 = s > 0 ? ifloor(B + .5f) : ifloor(B - .5f);
    int lo = bd[ym], hi = bd[ym + 2] - 1, skip = s > 0 ? lo - n0 : n0 - hi;   /* only the part that can be seen */
    if (skip > 0) { n0 += s * skip; c->stipc += (u32)skip; }
    if (s > 0 ? n1 > hi + 1 : n1 < lo - 1) n1 = s > 0 ? hi + 1 : lo - 1;
    for (int n = n0; s > 0 ? n < n1 : n > n1; n += s, c->stipc++) {
        float k = ((float)n + .5f - A) / len; k = clampf(k); float o = ym ? a->x + dx * k : a->y + dy * k; if (!(o > (float)(bd[!ym] - 40) && o < (float)(bd[!ym + 2] + 40))) continue; int m = ifloor(o) - (wd - 1) / 2; c->pix += (u64)wd;
        if (ON(E_STIPPLE) && !(c->s.stip >> (c->stipc / (u32)(c->s.stipf ? c->s.stipf : 1) & 15) & 1)) continue;
        float q = a->q + (b->q - a->q) * k, wa = a->q * (1 - k) / q, wb = b->q * k / q, z = clampf(a->z + (b->z - a->z) * k), f[4], u[4];
        for (int j = 0; j < 4; j++) f[j] = clampf(a->col[j] * wa + b->col[j] * wb);
        if (t) { float tq = a->v[V_TEX + 3] * wa + b->v[V_TEX + 3] * wb; if (tq == 0) tq = 1; sample(t, (a->v[V_TEX] * wa + b->v[V_TEX] * wb) / tq, (a->v[V_TEX + 1] * wa + b->v[V_TEX + 1] * wb) / tq, 0, u); env(c, t, u, f); }
        if (ON(E_FOG)) { float g = fog(c, a->v[V_EYE + 2] * wa + b->v[V_EYE + 2] * wb); for (int j = 0; j < 3; j++) f[j] = f[j] * g + c->s.fogc[j] * (1 - g); }
        for (int w = 0; w < wd; w++) { int x = ym ? m + w : n, y = ym ? n : m + w; float h[4]; cp(h, f, 4); if (x >= bd[0] && x < bd[2] && y >= bd[1] && y < bd[3]) put(c, (c->h - 1 - y) * c->w + x, z, h); }
    }
}

/* ---------------------------------------------------------------- clipping and shapes */
static float side(const Gl *c, const float *v, int p) { switch (p) { case 0: return v[3] - 1e-6f; case 1: return v[3] + v[2]; case 2: return v[3] - v[2]; case 3: return v[3] * 8 + v[0]; case 4: return v[3] * 8 - v[0]; case 5: return v[3] * 8 + v[1]; case 6: return v[3] * 8 - v[1]; } return dot4(v + V_EYE, c->s.clipp[p - 7]); }      /* the left, right, top and bottom are wide: filling cuts there anyway */
static void mixv(const float *a, const float *b, float t, float *o) { for (int i = 0; i < VN; i++) o[i] = a[i] + (b[i] - a[i]) * t; }
static void place(Gl *c, const float *v, P2 *p, const float *col) { float q = 1 / v[3]; int *w = c->s.vp; p->x = (float)w[0] + (v[0] * q + 1) * .5f * (float)w[2]; p->y = (float)w[1] + (v[1] * q + 1) * .5f * (float)w[3]; p->z = c->s.dn + (v[2] * q + 1) * .5f * (c->s.df - c->s.dn); p->q = q; p->v = v; p->col = col; }
static int planes(Gl *c, int p) { return p < 7 || ON(E_CLIP0 + p - 7); }
static void lineseg(Gl *c, const float *a, const float *b);
static void point(Gl *c, const float *v);
static void poly(Gl *c, float (*in)[VN], int n, int prov) {                   /* a flat shape with n corners; prov gives its colour when shading is flat */
    static float buf[2][96][VN]; int cur = 0, m = n; float flat[2][4];
    if (n < 3 || n > 80) return;
    cp(flat[0], in[prov] + V_COL, 4); cp(flat[1], in[prov] + V_BACK, 4);
    for (int i = 0; i < n; i++) cp(buf[0][i], in[i], VN);
    for (int p = 0; p < 13 && m > 2; p++) {
        if (!planes(c, p)) continue;
        int k = 0, any = 0; for (int i = 0; i < m; i++) any |= side(c, buf[cur][i], p) < 0;
        if (!any) continue;
        for (int i = 0; i < m && k < 94; i++) { float *a = buf[cur][i], *b = buf[cur][(i + 1) % m], x = side(c, a, p), y = side(c, b, p); if (x >= 0) cp(buf[!cur][k++], a, VN); if ((x >= 0) != (y >= 0)) { if (x >= 0) mixv(a, b, x / (x - y), buf[!cur][k++]); else mixv(b, a, y / (y - x), buf[!cur][k++]); } }
        cur = !cur; m = k;
    }
    if (m < 3) return;
    P2 q[96]; float area = 0;
    for (int i = 0; i < m; i++) place(c, buf[cur][i], &q[i], buf[cur][i] + V_COL);
    for (int i = 0; i < m; i++) { const P2 *a = &q[i], *b = &q[(i + 1) % m]; area += (a->x - q[0].x) * (b->y - q[0].y) - (b->x - q[0].x) * (a->y - q[0].y); }
    int back = (area > 0) != (c->s.frontf == 0x901);
    if (ON(E_CULL) && (c->s.cullf == 0x408 || (c->s.cullf == 0x405) == back)) return;
    int two = back && c->s.two && ON(E_LIGHTING), pm = c->s.pmode[back];
    for (int i = 0; i < m; i++) q[i].col = !c->s.smooth ? flat[two] : buf[cur][i] + (two ? V_BACK : V_COL);
    if (!c->s.smooth) for (int k = 0; k < 4; k++) flat[two][k] = clampf(flat[two][k]);
    if (pm != 0x1B02) {                                                      /* outlines and corners are cut as lines and points, so no lines appear along the cut */
        for (int i = 0; i < n; i++) { float a[VN], b[VN]; cp(a, in[i], VN); cp(b, in[(i + 1) % n], VN); if (!c->s.smooth) { cp(a + V_COL, flat[two], 4); cp(b + V_COL, flat[two], 4); } else if (two) { cp(a + V_COL, a + V_BACK, 4); cp(b + V_COL, b + V_BACK, 4); } if (pm == 0x1B01) lineseg(c, a, b); else point(c, a); }
        return;
    }
    for (int i = 1; i + 1 < m; i++) tri(c, &q[0], &q[i], &q[i + 1], (int)ON(E_OFFFILL));
}
static void lineseg(Gl *c, const float *a, const float *b) {
    float u[VN], v[VN], fc[4]; P2 p, q; cp(u, a, VN); cp(v, b, VN); cp(fc, b + V_COL, 4);
    for (int k = 0; k < 13; k++) { if (!planes(c, k)) continue; float x = side(c, u, k), y = side(c, v, k), t[VN]; if (x < 0 && y < 0) return; if (x < 0) { mixv(v, u, y / (y - x), t); cp(u, t, VN); } else if (y < 0) { mixv(u, v, x / (x - y), t); cp(v, t, VN); } }
    place(c, u, &p, c->s.smooth ? u + V_COL : fc); place(c, v, &q, c->s.smooth ? v + V_COL : fc); seg(c, &p, &q);
}
static void point(Gl *c, const float *v) { for (int k = 0; k < 13; k++) if (planes(c, k) && (k > 2 && k < 7 ? absf(v[k < 5 ? 0 : 1]) > v[3] : side(c, v, k) < 0)) return; P2 p; place(c, v, &p, v + V_COL); dot(c, &p); }

/* ---------------------------------------------------------------- one corner: light it, move it, put shapes together */
static void light(Gl *c, const float *e, const float *n, int face, const float *cur, float *o) {
    St *s = &c->s; Mat *m = &s->m[face]; float am[4], di[4], sp[4], em[4], r[3], V[3]; cp(am, m->amb, 4); cp(di, m->dif, 4); cp(sp, m->spe, 4); cp(em, m->emi, 4);
    if (ON(E_COLMAT) && (s->cmface == 0x408 || (s->cmface == 0x405) == face)) { if (s->cmmode == 0x1602 || s->cmmode == 0x1200) cp(am, cur, 4); if (s->cmmode == 0x1602 || s->cmmode == 0x1201) cp(di, cur, 4); if (s->cmmode == 0x1202) cp(sp, cur, 4); if (s->cmmode == 0x1600) cp(em, cur, 4); }
    for (int k = 0; k < 3; k++) r[k] = em[k] + am[k] * s->lma[k];
    if (s->local) { for (int k = 0; k < 3; k++) V[k] = -e[k]; norm3(V); } else { V[0] = V[1] = 0; V[2] = 1; }
    for (int i = 0; i < 8; i++) {
        if (!ON(E_LIGHT0 + i)) continue;
        Light *l = &s->li[i]; float L[3], at = 1;
        if (l->pos[3] == 0) { cp(L, l->pos, 3); norm3(L); }
        else { for (int k = 0; k < 3; k++) L[k] = l->pos[k] / l->pos[3] - e[k]; float d = sqf(dot3(L, L)); norm3(L); at = 1 / (l->att[0] + l->att[1] * d + l->att[2] * d * d);
            if (l->cut != 180) { float D[3], cs; cp(D, l->dir, 3); norm3(D); cs = -dot3(L, D); at = cs < l->coscut ? 0 : at * powf_(cs, l->spot); } }
        float nl = dot3(n, L), hs = 0;
        if (nl > 0) { float H[3]; for (int k = 0; k < 3; k++) H[k] = L[k] + V[k]; norm3(H); float nh = dot3(n, H); hs = m->shi == 0 ? 1 : nh > 0 ? powf_(nh, m->shi) : 0; } else nl = 0;
        for (int k = 0; k < 3; k++) r[k] += at * (am[k] * l->amb[k] + nl * di[k] * l->dif[k] + hs * sp[k] * l->spe[k]);
    }
    for (int k = 0; k < 3; k++) o[k] = clampf(r[k]);
    o[3] = clampf(di[3]);
}
static void shade(Gl *c, const float *ob, float *v) {
    St *s = &c->s; fresh(c); xf(c->mvp, ob, v); xf(c->mv[c->nmv], ob, v + V_EYE);
    float n[3]; int gen = (int)(s->en >> E_GENS & 15);
    if (ON(E_LIGHTING) || gen) { for (int j = 0; j < 3; j++) n[j] = c->nm[j] * s->nrm[0] + c->nm[3 + j] * s->nrm[1] + c->nm[6 + j] * s->nrm[2]; if (ON(E_NORMALIZE) || ON(E_RESCALE)) norm3(n); }
    if (ON(E_LIGHTING)) { light(c, v + V_EYE, n, 0, s->col, v + V_COL); if (s->two) { float b[3] = {-n[0], -n[1], -n[2]}; light(c, v + V_EYE, b, 1, s->col, v + V_BACK); } else cp(v + V_BACK, v + V_COL, 4); }
    else { for (int k = 0; k < 4; k++) v[V_COL + k] = v[V_BACK + k] = clampf(s->col[k]); }
    float t[4]; cp(t, s->tex, 4);
    for (int k = 0; k < 4; k++) if (gen >> k & 1) {
        if (s->genm[k] == 0x2401) t[k] = dot4(s->geno[k], ob); else if (s->genm[k] == 0x2400) t[k] = dot4(s->gene[k], v + V_EYE);
        else { float u[3], r[3]; cp(u, v + V_EYE, 3); norm3(u); float d = 2 * dot3(n, u); for (int q = 0; q < 3; q++) r[q] = u[q] - n[q] * d; if (s->genm[k] == 0x2402) { float m = 2 * sqf(r[0] * r[0] + r[1] * r[1] + (r[2] + 1) * (r[2] + 1)); t[k] = r[k] / (m > 0 ? m : 1) + .5f; } else t[k] = k < 3 ? s->genm[k] == 0x8511 ? n[k] : r[k] : 1; }
    }
    xf(c->tm[c->ntm], t, v + V_TEX);
}
static void corner(Gl *c, const float *ob) {
    float (*v)[VN] = c->v; int n = c->nv;
    if (c->prim < 0) return;
    shade(c, ob, v[n]); c->nv = ++n; c->cnt++;
    switch (c->prim) {
    case 0: point(c, v[0]); c->nv = 0; break;
    case 1: if (n == 2) { c->stipc = 0; lineseg(c, v[0], v[1]); c->nv = 0; } break;
    case 2: case 3: if (c->cnt == 1) cp(c->first, v[0], VN); if (n == 2) { lineseg(c, v[0], v[1]); cp(v[0], v[1], VN); c->nv = 1; } break;
    case 4: if (n == 3) { poly(c, v, 3, 2); c->nv = 0; } break;
    case 5: if (n == 3) { if (c->cnt & 1) poly(c, v, 3, 2); else { float t[3][VN]; cp(t[0], v[1], VN); cp(t[1], v[0], VN); cp(t[2], v[2], VN); poly(c, t, 3, 2); } cp(v[0], v[1], VN); cp(v[1], v[2], VN); c->nv = 2; } break;
    case 6: if (n == 3) { poly(c, v, 3, 2); cp(v[1], v[2], VN); c->nv = 2; } break;
    case 7: if (n == 4) { poly(c, v, 4, 3); c->nv = 0; } break;
    case 8: if (n == 4) { float t[4][VN]; cp(t[0], v[0], VN); cp(t[1], v[1], VN); cp(t[2], v[3], VN); cp(t[3], v[2], VN); poly(c, t, 4, 2); cp(v[0], v[2], VN); cp(v[1], v[3], VN); c->nv = 2; } break;
    case 9: if (n == 64) { poly(c, v, 64, 0); cp(v[1], v[63], VN); c->nv = 2; } break;
    }
}
static void finish(Gl *c) { if (c->prim == 9 && c->nv > 2) poly(c, c->v, c->nv, 0); if (c->prim == 2 && c->cnt > 1) lineseg(c, c->v[0], c->first); c->prim = -1; c->nv = 0; }

/* ---------------------------------------------------------------- pictures */
int gl_typesz(int t) { switch (t) { case 0x1400: case 0x1401: return 1; case 0x1402: case 0x1403: return 2; case 0x1404: case 0x1405: case 0x1406: return 4; case 0x140A: return 8; } return 0; }
int gl_base(int f) {
    switch (f) {
    case 0x1906: case 0x803B: case 0x803C: case 0x803D: case 0x803E: return 1; case 1: case 0x1909: case 0x803F: case 0x8040: case 0x8041: case 0x8042: return 2; case 2: case 0x190A: case 0x8043: case 0x8044: case 0x8045: case 0x8047: case 0x8048: return 3;
    case 0x8049: case 0x804A: case 0x804B: case 0x804C: case 0x804D: return 4; case 3: case 0x1907: case 0x80E0: case 0x2A10: case 0x804F: case 0x8050: case 0x8051: case 0x8052: case 0x8053: case 0x8054: case 0x1903: return 5;
    case 4: case 0x1908: case 0x80E1: case 0x8055: case 0x8056: case 0x8057: case 0x8058: case 0x8059: case 0x805A: case 0x805B: return 6; }
    return 0;
}
static int comps(int f) { switch (f) { case 0x1903: case 0x1904: case 0x1905: case 0x1906: case 0x1909: return 1; case 0x190A: return 2; case 0x1907: case 0x80E0: return 3; case 0x1908: case 0x80E1: return 4; } return 0; }
static int packed(int t) { return t == 0x8033 || t == 0x8034 || t == 0x8363 || t == 0x8365 || t == 0x8366 ? 2 : t == 0x8035 || t == 0x8367 ? 4 : 0; }
static u32 ex(u32 v, int sh, int n) { u32 m = (1u << n) - 1; return ((v >> sh & m) * 255 + m / 2) / m; }
u32 *gl_unpack(Gl *c, int w, int h, int fmt, int type, u64 p, int room) {
    int nc = comps(fmt), pk = packed(type), bp = pk ? pk : nc * gl_typesz(type), rl = c->urow > 0 ? c->urow : w, st = (rl * bp + c->ualign - 1) / c->ualign * c->ualign;
    if (!nc || !bp) { gl_err(c, 0x500); return 0; }
    u32 *o = kmalloc((u32)(w * h + room) * 4 + 4); u8 *row = kmalloc((u32)(w * bp) + 8);
    if (!o || !row) { kfree(o); kfree(row); gl_err(c, 0x505); return 0; }
    memset(o, 0, (u32)(w * h + room) * 4);
    for (int y = 0; y < h && p; y++) {
        if (!c->rd(c->u, p + (u64)(y + c->uskipr) * (u64)st + (u64)(c->uskipp * bp), row, (u32)(w * bp))) break;
        u32 *d = o + room + y * w;
        for (int x = 0; x < w; x++) {
            u32 k[4] = {0, 0, 0, 255}; const u8 *s = row + x * bp;
            if (pk) {
                u32 v = pk == 2 ? (u32)(s[0] | s[1] << 8) : (u32)(s[0] | s[1] << 8 | s[2] << 16) | (u32)s[3] << 24;
                switch (type) { case 0x8363: k[0] = ex(v, 11, 5); k[1] = ex(v, 5, 6); k[2] = ex(v, 0, 5); break; case 0x8033: for (int i = 0; i < 4; i++) k[i] = ex(v, 12 - i * 4, 4); break; case 0x8034: k[0] = ex(v, 11, 5); k[1] = ex(v, 6, 5); k[2] = ex(v, 1, 5); k[3] = v & 1 ? 255 : 0; break;
                case 0x8365: for (int i = 0; i < 4; i++) k[i] = ex(v, i * 4, 4); break; case 0x8366: k[0] = ex(v, 0, 5); k[1] = ex(v, 5, 5); k[2] = ex(v, 10, 5); k[3] = v >> 15 ? 255 : 0; break; case 0x8035: for (int i = 0; i < 4; i++) k[i] = v >> (24 - i * 8) & 255; break; default: for (int i = 0; i < 4; i++) k[i] = v >> (i * 8) & 255; }
            } else for (int i = 0; i < nc; i++) {
                float f; union { u32 i; float f; } u;
                switch (type) { case 0x1401: k[i] = s[i]; continue; case 0x1400: f = (float)(i8)s[i] / 127; break; case 0x1403: k[i] = s[i * 2 + 1]; continue; case 0x1402: f = (float)(i16)(s[i * 2] | s[i * 2 + 1] << 8) / 32767; break;
                default: u.i = (u32)(s[i * 4] | s[i * 4 + 1] << 8 | s[i * 4 + 2] << 16) | (u32)s[i * 4 + 3] << 24; f = type == 0x1406 ? u.f : type == 0x1405 ? (float)u.i / 4294967295.f : (float)(i32)u.i / 2147483647.f; }
                k[i] = (u32)(clampf(f) * 255 + .5f);
            }
            u32 t;
            switch (fmt) { case 0x80E0: case 0x80E1: t = k[0]; k[0] = k[2]; k[2] = t; break; case 0x1909: k[1] = k[2] = k[0]; break; case 0x190A: k[3] = k[1]; k[1] = k[2] = k[0]; break; case 0x1906: k[3] = k[0]; k[0] = 0; break; case 0x1904: k[1] = k[0]; k[0] = 0; break; case 0x1905: k[2] = k[0]; k[0] = 0; break; }
            d[x] = k[3] << 24 | k[0] << 16 | k[1] << 8 | k[2];
        }
    }
    kfree(row);
    return o;
}
int gl_pack(Gl *c, int fmt, int type, const u32 *s, int w, u8 *d) {
    int nc = comps(fmt), n = 0; (void)c;
    if (!nc || (type != 0x1401 && type != 0x1406 && type != 0x8035 && type != 0x8367)) return 0;
    for (int x = 0; x < w; x++) {
        u32 v = s[x]; u8 k[4] = {(u8)(v >> 16), (u8)(v >> 8), (u8)v, (u8)(v >> 24)}, o[4];
        switch (fmt) { case 0x80E0: case 0x80E1: o[0] = k[2]; o[1] = k[1]; o[2] = k[0]; o[3] = k[3]; break; case 0x1909: case 0x190A: { int l = k[0] + k[1] + k[2]; o[0] = (u8)(l > 255 ? 255 : l); o[1] = k[3]; break; } case 0x1906: o[0] = k[3]; break; case 0x1904: o[0] = k[1]; break; case 0x1905: o[0] = k[2]; break; default: memcpy(o, k, 4); }
        if (type == 0x8035) { for (int i = 0; i < 4; i++) d[n++] = o[3 - i]; continue; }
        for (int i = 0; i < nc; i++) { if (type == 0x1406) { float f = o[i] / 255.f; memcpy(d + n, &f, 4); n += 4; } else d[n++] = o[i]; }
    }
    return n;
}
static u32 tobase(u32 v, int b) { u32 r = v >> 16 & 255, a = v >> 24; switch (b) { case 1: return a << 24; case 2: return 0xFF000000u | r << 16 | r << 8 | r; case 3: return a << 24 | r << 16 | r << 8 | r; case 4: return r << 24 | r << 16 | r << 8 | r; case 5: return v | 0xFF000000u; } return v; }
static Tex *bound(Gl *c, int target) { return &c->tex[target == 0xDE0 ? c->s.tex1d : c->s.tex2d]; }
static void halve(Tex *t, int k) {                                           /* the next smaller level, made from this one */
    Lvl *a = &t->l[k], *b = &t->l[k + 1]; int w = a->w > 1 ? a->w / 2 : 1, h = a->h > 1 ? a->h / 2 : 1; kfree(b->p); b->p = kmalloc((u32)(w * h) * 4); b->w = w; b->h = h; if (!b->p) return;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int x1 = a->w > 1, y1 = a->h > 1; const u32 *p = a->p + (y << y1) * a->w + (x << x1); u32 q[4] = {p[0], p[x1], p[y1 * a->w], p[y1 * a->w + x1]}, o = 0; for (int s = 0; s < 32; s += 8) o |= ((q[0] >> s & 255) + (q[1] >> s & 255) + (q[2] >> s & 255) + (q[3] >> s & 255) + 2) / 4 << s; b->p[y * w + x] = o; }
}
static u32 vers;
static void teximg(Gl *c, const int *a, const u32 *px) {                     /* target, level, base, w, h */
    Tex *t = bound(c, a[0]); int k = a[1], w = a[3], h = a[4];
    t->ver = ++vers; if (k < 0 || k > 11 || w < 0 || h < 0 || w > GL_MAXDIM || h > GL_MAXDIM) { gl_err(c, 0x501); return; }
    kfree(t->l[k].p); t->l[k] = (Lvl){0, 0, 0}; if (!k) t->base = a[2];
    if (!w || !h) return;
    if (!(t->l[k].p = kmalloc((u32)(w * h) * 4))) { gl_err(c, 0x505); return; }
    t->l[k].w = w; t->l[k].h = h; for (int i = 0; i < w * h; i++) t->l[k].p[i] = tobase(px[i], a[2]);
    if (!k && t->gen) for (int i = 0; i < 11 && (t->l[i].w > 1 || t->l[i].h > 1) && t->l[i].p; i++) halve(t, i);
}
static void texsub(Gl *c, const int *a, const u32 *px) {                     /* target, level, x, y, w, h */
    Tex *t = bound(c, a[0]); Lvl *l = a[1] >= 0 && a[1] < 12 ? &t->l[a[1]] : 0;
    if (!l || !l->p || a[2] < 0 || a[3] < 0 || a[4] < 0 || a[5] < 0 || a[2] > l->w - a[4] || a[3] > l->h - a[5]) { gl_err(c, 0x501); return; }
    t->ver = ++vers; for (int y = 0; y < a[5]; y++) for (int x = 0; x < a[4]; x++) l->p[(a[3] + y) * l->w + a[2] + x] = tobase(px[y * a[4] + x], t->base);
    if (!a[1] && t->gen) for (int i = 0; i < 11 && (t->l[i].w > 1 || t->l[i].h > 1) && t->l[i].p; i++) halve(t, i);
}
static u32 *grab(Gl *c, int x, int y, int w, int h) { u32 *p = kmalloc((u32)(w * h) * 4 + 4); if (!p) return 0; for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { int X = x + i, Y = y + j; p[j * w + i] = X >= 0 && Y >= 0 && X < c->w && Y < c->h ? c->col[(c->h - 1 - Y) * c->w + X] : 0; } return p; }
static void rasterpix(Gl *c, int w, int h, float ox, float oy, float mx, float my, const u32 *px, const u8 *bits) {
    St *s = &c->s; int bd[4], x0 = ifloor(s->rpos[0] - ox), y0 = ifloor(s->rpos[1] - oy);
    if (!s->rok) return;
    bounds(c, bd);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { int X = x0 + x, Y = y0 + y; float f[4]; if (X < bd[0] || X >= bd[2] || Y < bd[1] || Y >= bd[3]) continue; if (bits) { if (!(bits[y * ((w + 7) / 8) + x / 8] >> (7 - x % 8) & 1)) continue; cp(f, s->rcol, 4); } else { u32 v = px[y * w + x]; f[0] = (v >> 16 & 255) / 255.f; f[1] = (v >> 8 & 255) / 255.f; f[2] = (v & 255) / 255.f; f[3] = (v >> 24) / 255.f; } put(c, (c->h - 1 - Y) * c->w + X, clampf(s->rpos[2]), f); }
    s->rpos[0] += mx; s->rpos[1] += my;
}

/* ---------------------------------------------------------------- commands */
static void clear(Gl *c, int m) {
    int b[4]; St *s = &c->s; bounds(c, b);
    u32 v = (u32)(s->cclr[3] * 255 + .5f) << 24 | (u32)(s->cclr[0] * 255 + .5f) << 16 | (u32)(s->cclr[1] * 255 + .5f) << 8 | (u32)(s->cclr[2] * 255 + .5f), k = (s->cmask[3] ? 0xFF000000u : 0) | (s->cmask[0] ? 0xFF0000 : 0) | (s->cmask[1] ? 0xFF00 : 0) | (s->cmask[2] ? 0xFF : 0);
    for (int y = b[1]; y < b[3]; y++) { int o = (c->h - 1 - y) * c->w; for (int x = b[0]; x < b[2]; x++) { if (m & 0x4000) c->col[o + x] = (v & k) | (c->col[o + x] & ~k); if (m & 0x100 && s->dmask) c->z[o + x] = s->zclr; if (m & 0x400) c->st[o + x] = (u8)((c->st[o + x] & ~s->swmask) | ((u32)s->sclr & s->swmask)); } }
}
static void texpar(Gl *c, int target, int pn, const float *f) {
    Tex *t = bound(c, target); int v = (int)f[0];
    switch (pn) { case 0x2801: t->minf = v; break; case 0x2800: t->magf = v; break; case 0x2802: t->ws = v; break; case 0x2803: t->wt = v; break; case 0x1004: for (int i = 0; i < 4; i++) t->border[i] = clampf(f[i]); break; case 0x8191: t->gen = v; break; }
}
static void popattr(Gl *c) {
    if (!c->nstk) { gl_err(c, 0x504); return; }
    St *o = c->stk[--c->nstk], *s = &c->s; u32 m = o->pushed;
    #define BACK(f) memcpy(&s->f, &o->f, sizeof s->f)
    #define EN(a, n) s->en = (s->en & ~(((1ull << (n)) - 1) << (a))) | (o->en & (((1ull << (n)) - 1) << (a)))
    if (m & 1) { BACK(col); BACK(nrm); BACK(tex); BACK(rpos); BACK(rcol); BACK(rok); }
    if (m & 2) BACK(ps);
    if (m & 4) { BACK(lw); BACK(stip); BACK(stipf); EN(E_STIPPLE, 1); }
    if (m & 8) { BACK(cullf); BACK(frontf); BACK(pmode); BACK(offf); BACK(offu); EN(E_CULL, 1); EN(E_OFFFILL, 3); }
    if (m & 0x40) { BACK(li); BACK(m); BACK(lma); BACK(two); BACK(local); BACK(cmface); BACK(cmmode); BACK(smooth); EN(E_LIGHT0, 9); EN(E_COLMAT, 1); }
    if (m & 0x80) { BACK(fogm); BACK(fogc); BACK(fogd); BACK(fogs); BACK(foge); EN(E_FOG, 1); }
    if (m & 0x100) { BACK(dfunc); BACK(dmask); BACK(zclr); EN(E_DEPTH, 1); }
    if (m & 0x400) { BACK(sfunc); BACK(sref); BACK(sfail); BACK(zfail); BACK(zpass); BACK(smask); BACK(swmask); BACK(sclr); EN(E_STENCIL, 1); }
    if (m & 0x800) { BACK(vp); BACK(dn); BACK(df); }
    if (m & 0x1000) { BACK(mmode); BACK(clipp); EN(E_CLIP0, 6); EN(E_NORMALIZE, 1); EN(E_RESCALE, 1); }
    if (m & 0x2000) s->en = o->en;
    if (m & 0x4000) { BACK(cmask); BACK(cclr); BACK(bsrc); BACK(bdst); BACK(bsrca); BACK(bdsta); BACK(beq); BACK(bcol); BACK(afunc); BACK(aref); EN(E_BLEND, 1); EN(E_ALPHA, 1); }
    if (m & 0x40000) { BACK(tex2d); BACK(tex1d); BACK(envm); BACK(envc); BACK(genm); BACK(geno); BACK(gene); EN(E_TEX1, 2); EN(E_GENS, 4); for (int k = 0; k < 2; k++) { Tex *x = &c->tex[k ? o->tex1d : o->tex2d]; x->minf = o->tp[k].minf; x->magf = o->tp[k].magf; x->ws = o->tp[k].ws; x->wt = o->tp[k].wt; x->gen = o->tp[k].gen; cp(x->border, o->tp[k].border, 4); } }
    if (m & 0x80000) { BACK(sc); EN(E_SCISSOR, 1); }
    kfree(o);
}
static void run(Gl *c, const u32 *d, u32 n);
static void act(Gl *c, int op, const void *arg, int n) {
    St *s = &c->s; const float *f = arg; const int *i = arg; (void)n;
    if (c->hook && c->hook(c, op, i, n)) return;
    if (c->prim >= 0 && op != OP_VERTEX && op != OP_COLOR && op != OP_NORMAL && op != OP_TEXC && op != OP_FINISH && op != OP_MATERIAL && op != OP_CALL && op != OP_LBASE) { gl_err(c, 0x502); return; }
    switch (op) {
    case OP_BEGIN: if (i[0] < 0 || i[0] > 9) { gl_err(c, 0x500); return; } c->prim = i[0]; c->nv = c->cnt = 0; c->stipc = 0; break;
    case OP_FINISH: if (c->prim < 0) gl_err(c, 0x502); else finish(c); break;
    case OP_VERTEX: corner(c, f); break;
    case OP_COLOR: cp(s->col, f, 4); break;
    case OP_NORMAL: cp(s->nrm, f, 3); break;
    case OP_TEXC: cp(s->tex, f, 4); break;
    case OP_ENABLE: s->en |= 1ull << i[0]; if (i[0] == E_COLMAT) act(c, OP_COLOR, (float[4]){s->col[0], s->col[1], s->col[2], s->col[3]}, 4); break;
    case OP_DISABLE: s->en &= ~(1ull << i[0]); break;
    case OP_MMODE: if (i[0] < 0x1700 || i[0] > 0x1702) { gl_err(c, 0x500); return; } s->mmode = i[0]; break;
    case OP_LOADID: gl_ident(gl_top(c)); c->dirty = 1; break;
    case OP_LOADM: cp(gl_top(c), f, 16); c->dirty = 1; break;
    case OP_MULTM: gl_mul(gl_top(c), f); c->dirty = 1; break;
    case OP_PUSHM: { int *k = s->mmode == 0x1701 ? &c->npr : s->mmode == 0x1702 ? &c->ntm : &c->nmv; if (*k + 1 >= (s->mmode == 0x1700 ? 32 : 8)) { gl_err(c, 0x503); return; } float *t = gl_top(c); cp(t + 16, t, 16); ++*k; break; }
    case OP_POPM: { int *k = s->mmode == 0x1701 ? &c->npr : s->mmode == 0x1702 ? &c->ntm : &c->nmv; if (!*k) { gl_err(c, 0x504); return; } --*k; c->dirty = 1; break; }
    case OP_CLEAR: clear(c, i[0]); break;
    case OP_CLEARC: for (int k = 0; k < 4; k++) s->cclr[k] = clampf(f[k]); break;
    case OP_CLEARZ: s->zclr = clampf(f[0]); break;
    case OP_CLEARS: s->sclr = i[0] & 255; break;
    case OP_VIEWPORT: if (i[2] < 0 || i[3] < 0) { gl_err(c, 0x501); return; } memcpy(s->vp, i, 16); break;
    case OP_SCISSOR: if (i[2] < 0 || i[3] < 0) { gl_err(c, 0x501); return; } memcpy(s->sc, i, 16); break;
    case OP_DRANGE: s->dn = clampf(f[0]); s->df = clampf(f[1]); break;
    case OP_DFUNC: s->dfunc = i[0]; break;
    case OP_DMASK: s->dmask = i[0] != 0; break;
    case OP_CMASK: for (int k = 0; k < 4; k++) s->cmask[k] = i[k] != 0; break;
    case OP_BFUNC: s->bsrc = i[0]; s->bdst = i[1]; s->bsrca = i[2]; s->bdsta = i[3]; break;
    case OP_BEQ: s->beq = i[0]; break;
    case OP_BCOL: for (int k = 0; k < 4; k++) s->bcol[k] = clampf(f[k]); break;
    case OP_AFUNC: s->afunc = i[0]; s->aref = clampf(f[1]); break;
    case OP_CULLF: s->cullf = i[0]; break;
    case OP_FRONTF: s->frontf = i[0]; break;
    case OP_PMODE: if (i[0] != 0x405) s->pmode[0] = i[1]; if (i[0] != 0x404) s->pmode[1] = i[1]; break;
    case OP_OFFSET: s->offf = f[0]; s->offu = f[1]; break;
    case OP_LWIDTH: if (!(f[0] > 0)) gl_err(c, 0x501); else s->lw = f[0] < 16 ? f[0] : 16; break;
    case OP_PSIZE: if (!(f[0] > 0)) gl_err(c, 0x501); else s->ps = f[0] < 64 ? f[0] : 64; break;
    case OP_STIPPLE: s->stipf = i[0] < 1 ? 1 : i[0]; s->stip = i[1] & 0xFFFF; break;
    case OP_SHADE: s->smooth = i[0] != 0x1D00; break;
    case OP_SFUNC: s->sfunc = i[0]; s->sref = i[1]; s->smask = (u32)i[2]; break;
    case OP_SOP: s->sfail = i[0]; s->zfail = i[1]; s->zpass = i[2]; break;
    case OP_SMASK: s->swmask = (u32)i[0]; break;
    case OP_LIGHT: { int k = i[0]; if (k < 0 || k > 7) { gl_err(c, 0x500); return; } Light *l = &s->li[k]; const float *v = f + 2; switch (i[1]) { case 0x1200: cp(l->amb, v, 4); break; case 0x1201: cp(l->dif, v, 4); break; case 0x1202: cp(l->spe, v, 4); break; case 0x1203: xf(c->mv[c->nmv], v, l->pos); break; case 0x1204: { float *m = c->mv[c->nmv]; for (int j = 0; j < 3; j++) l->dir[j] = m[j] * v[0] + m[4 + j] * v[1] + m[8 + j] * v[2]; break; } case 0x1205: l->spot = v[0]; break; case 0x1206: l->cut = v[0]; l->coscut = (float)km_cos(v[0] * 0.017453292519943295); break; case 0x1207: case 0x1208: case 0x1209: l->att[i[1] - 0x1207] = v[0]; break; default: gl_err(c, 0x500); } break; }
    case OP_LMODEL: if (i[0] == 0xB53) cp(s->lma, f + 1, 4); else if (i[0] == 0xB52) s->two = f[1] != 0; else if (i[0] == 0xB51) s->local = f[1] != 0; break;
    case OP_MATERIAL: for (int k = 0; k < 2; k++) { if (i[0] == (k ? 0x404 : 0x405)) continue; Mat *m = &s->m[k]; const float *v = f + 2; switch (i[1]) { case 0x1200: cp(m->amb, v, 4); break; case 0x1201: cp(m->dif, v, 4); break; case 0x1202: cp(m->spe, v, 4); break; case 0x1600: cp(m->emi, v, 4); break; case 0x1601: m->shi = v[0]; break; case 0x1602: cp(m->amb, v, 4); cp(m->dif, v, 4); break; } } break;
    case OP_COLMAT: s->cmface = i[0]; s->cmmode = i[1]; break;
    case OP_FOG: switch (i[0]) { case 0xB65: s->fogm = (int)f[1]; break; case 0xB62: s->fogd = f[1]; break; case 0xB63: s->fogs = f[1]; break; case 0xB64: s->foge = f[1]; break; case 0xB66: cp(s->fogc, f + 1, 4); break; } break;
    case OP_BINDTEX: if (i[1] < 0 || i[1] >= GL_MAXTEX) { gl_err(c, 0x505); return; } if (i[0] == 0xDE0) s->tex1d = i[1]; else if (i[0] == 0xDE1) s->tex2d = i[1]; else { gl_err(c, 0x500); return; } c->tex[i[1]].used = 1; break;
    case OP_TEXPAR: texpar(c, i[0], i[1], f + 2); break;
    case OP_TEXENV: if (i[0] == 0x2200) s->envm = (int)f[1]; else if (i[0] == 0x2201) cp(s->envc, f + 1, 4); break;
    case OP_TEXGEN: { int k = i[0] & 3; if (i[1] == 0x2500) s->genm[k] = (int)f[2]; else if (i[1] == 0x2501) cp(s->geno[k], f + 2, 4); else if (i[1] == 0x2502) { float v[16]; if (!gl_invert(c->mv[c->nmv], v)) gl_ident(v); for (int j = 0; j < 4; j++) s->gene[k][j] = dot4(f + 2, v + j * 4); } break; }
    case OP_TEXIMG: teximg(c, i, (const u32 *)i + 5); break;
    case OP_TEXSUB: texsub(c, i, (const u32 *)i + 6); break;
    case OP_COPYTEX: { u32 *p = grab(c, i[3], i[4], i[5], i[6]); if (p) teximg(c, (int[5]){i[0], i[1], i[2], i[5], i[6]}, p); kfree(p); break; }
    case OP_COPYSUB: { u32 *p = grab(c, i[4], i[5], i[6], i[7]); if (p) texsub(c, (int[6]){i[0], i[1], i[2], i[3], i[6], i[7]}, p); kfree(p); break; }
    case OP_CALL: { int k = i[0] + (i[1] ? c->lbase : 0); if (k > 0 && k < GL_LISTS - 1 && c->ls[k].d && c->depth < 64) { c->depth++; run(c, c->ls[k].d, c->ls[k].n); c->depth--; } break; }
    case OP_LBASE: c->lbase = i[0]; break;
    case OP_PUSHA: { if (c->nstk >= 16) { gl_err(c, 0x503); return; } St *o = kmalloc(sizeof(St)); if (!o) { gl_err(c, 0x505); return; } *o = *s; o->pushed = (u32)i[0]; for (int k = 0; k < 2; k++) { Tex *x = &c->tex[k ? s->tex1d : s->tex2d]; o->tp[k].minf = x->minf; o->tp[k].magf = x->magf; o->tp[k].ws = x->ws; o->tp[k].wt = x->wt; o->tp[k].gen = x->gen; cp(o->tp[k].border, x->border, 4); } c->stk[c->nstk++] = o; break; }
    case OP_POPA: popattr(c); break;
    case OP_RPOS: { float v[VN]; P2 p; shade(c, f, v); s->rok = v[3] > 0 && absf(v[0]) <= v[3] && absf(v[1]) <= v[3] && absf(v[2]) <= v[3]; if (s->rok) { place(c, v, &p, v); s->rpos[0] = p.x; s->rpos[1] = p.y; s->rpos[2] = p.z; s->rpos[3] = v[3]; cp(s->rcol, v + V_COL, 4); } break; }
    case OP_BITMAP: rasterpix(c, i[0], i[1], f[2], f[3], f[4], f[5], 0, (const u8 *)(i + 6)); break;
    case OP_DRAWPIX: rasterpix(c, i[0], i[1], 0, 0, 0, 0, (const u32 *)i + 2, 0); break;
    case OP_CLIPP: { float v[16]; if (i[0] < 0 || i[0] > 5) { gl_err(c, 0x500); return; } if (!gl_invert(c->mv[c->nmv], v)) gl_ident(v); for (int j = 0; j < 4; j++) s->clipp[i[0]][j] = dot4(f + 1, v + j * 4); break; }
    case OP_RECT: act(c, OP_BEGIN, (int[1]){7}, 1); for (int k = 0; k < 4; k++) corner(c, (float[4]){f[k == 1 || k == 2 ? 2 : 0], f[k > 1 ? 3 : 1], 0, 1}); act(c, OP_FINISH, 0, 0); break;
    }
}
static void run(Gl *c, const u32 *d, u32 n) {                                 /* a list; the work in one go is limited, in commands and in pixels, because nothing else runs meanwhile */
    for (u32 i = 0; i + 2 <= n && c->left > 0;) { u32 op = d[i], l = d[i + 1]; u64 p = c->pix; if (i + 2 + l > n) return; if (op == OP_CLEAR || op == OP_COPYTEX || op == OP_COPYSUB || op == OP_DRAWPIX || op == OP_TEXIMG) c->pix += (u64)(c->w * c->h) + l; act(c, (int)op, d + i + 2, (int)l); i += 2 + l; if (op != OP_CALL) c->left -= 1 + (int)((c->pix - p) / 64); else c->left--; }
}
void gl_do(Gl *c, int op, const void *a, int n) {
    if (c->lcur) {
        List *l = &c->ls[GL_LISTS - 1];                                      /* the list being made: takes its number's place at glEndList */
        if (l->n + (u32)n + 2 > l->cap) { u32 k = (l->cap ? l->cap * 2 : 256) + (u32)n; u32 *d = kmalloc(k * 4); if (!d) { gl_err(c, 0x505); return; } if (l->n) memcpy(d, l->d, l->n * 4); kfree(l->d); l->d = d; l->cap = k; }
        l->d[l->n++] = (u32)op; l->d[l->n++] = (u32)n; if (n) memcpy(l->d + l->n, a, (u32)n * 4); l->n += (u32)n;
        if (c->lmode == 0x1300) return;
    }
    c->left = 1000000; act(c, op, a, n);
}
void gl_newlist(Gl *c, int n, int mode) { if (c->lcur || c->prim >= 0) { gl_err(c, 0x502); return; } if (n <= 0 || n >= GL_LISTS - 1) { gl_err(c, 0x501); return; } c->lcur = n; c->lmode = mode; }
void gl_endlist(Gl *c) { if (!c->lcur) { gl_err(c, 0x502); return; } List *w = &c->ls[GL_LISTS - 1], *l = &c->ls[c->lcur]; kfree(l->d); *l = *w; l->used = 1; memset(w, 0, sizeof *w); c->lcur = 0; }

/* ---------------------------------------------------------------- arrays */
static int fetch(Gl *c, const Arr *a, int i, float *o, int nrm) {
    int z = gl_typesz(a->type), st = a->stride ? a->stride : a->size * z; u8 b[32]; u64 at = a->p + (u64)((i64)i * st); u32 n = (u32)(a->size * z);
    if (a->buf) { Buf *u = &c->buf[a->buf]; if (at + n > u->n) return 0; memcpy(b, u->d + at, n); } else if (!c->rd(c->u, at, b, n)) return 0;
    for (int k = 0; k < a->size; k++) {
        const u8 *p = b + k * z; float v; union { u32 i; float f; } u; union { u64 i; double f; } w; i16 h;
        switch (a->type) { case 0x1406: memcpy(&u, p, 4); v = u.f; break; case 0x140A: memcpy(&w, p, 8); v = (float)w.f; break; case 0x1401: v = nrm ? p[0] / 255.f : p[0]; break; case 0x1400: v = nrm ? (2 * (float)(i8)p[0] + 1) / 255 : (float)(i8)p[0]; break;
        case 0x1402: memcpy(&h, p, 2); v = nrm ? (2 * (float)h + 1) / 65535 : h; break; case 0x1403: memcpy(&h, p, 2); v = nrm ? (float)(u16)h / 65535 : (float)(u16)h; break; default: memcpy(&u, p, 4); v = a->type == 0x1405 ? (nrm ? (float)u.i / 4294967295.f : (float)u.i) : nrm ? (2 * (float)(i32)u.i + 1) / 4294967295.f : (float)(i32)u.i; }
        o[k] = v;
    }
    return 1;
}
void gl_draw(Gl *c, int mode, int first, int count, int type, u64 idx, int elements) {     /* elements 2: one corner, for glArrayElement */
    int z = elements == 1 ? gl_typesz(type) : 0; u8 b[1024]; int have = 0, base = 0; u64 p0 = c->pix;
    if (count < 0) { gl_err(c, 0x501); return; }
    if (elements != 2) gl_do(c, OP_BEGIN, &mode, 1);
    for (int n = 0; n < count && c->av.on && c->pix - p0 < 150000000; n++) {                /* nothing else runs meanwhile, so one call may not draw for ever */
        int i = first + n; float v[4];
        if (elements == 1) {
            if (n >= base + have) { base = n; have = count - n; if (have > 1024 / z) have = 1024 / z; u64 at = idx + (u64)(n * z); u32 l = (u32)(have * z); if (c->ebuf) { Buf *u = &c->buf[c->ebuf]; if (at + l > u->n) break; memcpy(b, u->d + at, l); } else if (!c->rd(c->u, at, b, l)) break; }
            const u8 *p = b + (n - base) * z; i = z == 1 ? p[0] : z == 2 ? p[0] | p[1] << 8 : (int)(p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24);
        }
        if (c->ac.on) { v[3] = 1; if (fetch(c, &c->ac, i, v, 1)) gl_do(c, OP_COLOR, v, 4); }
        if (c->an.on && fetch(c, &c->an, i, v, 1)) gl_do(c, OP_NORMAL, v, 3);
        if (c->at.on) { v[1] = v[2] = 0; v[3] = 1; if (fetch(c, &c->at, i, v, 0)) gl_do(c, OP_TEXC, v, 4); }
        if (c->av.on) { v[2] = 0; v[3] = 1; if (!fetch(c, &c->av, i, v, 0)) break; gl_do(c, OP_VERTEX, v, 4); }
    }
    if (elements != 2) gl_do(c, OP_FINISH, 0, 0);
}

/* ---------------------------------------------------------------- names, contexts */
static int taken(Gl *c, int w, int i) { return w == 0 ? c->tex[i].used : w == 1 ? c->buf[i].d != 0 || c->buf[i].n == 1 : c->ls[i].used; }
int gl_gen(Gl *c, int w, int n) {
    int max = w == 0 ? GL_MAXTEX : w == 1 ? GL_BUFS : GL_LISTS - 1, run_ = 0;
    if (n <= 0) return 0;
    for (int i = 1; i < max; i++) { run_ = taken(c, w, i) ? 0 : run_ + 1; if (run_ == n) { int f = i - n + 1; for (int k = f; k <= i; k++) { if (w == 0) c->tex[k].used = 1; else if (w == 1) c->buf[k].n = 1; else c->ls[k].used = 1; } return f; } }
    return 0;
}
static void texinit(Tex *t) { *t = (Tex){.minf = 0x2702, .magf = 0x2601, .ws = 0x2901, .wt = 0x2901, .base = 6}; }
void gl_del(Gl *c, int w, int i) {
    if (i <= 0) return;
    if (w == 0 && i < GL_MAXTEX) { for (int k = 0; k < 12; k++) kfree(c->tex[i].l[k].p); texinit(&c->tex[i]); if (c->s.tex2d == i) c->s.tex2d = 0; if (c->s.tex1d == i) c->s.tex1d = 0; }
    if (w == 1 && i < GL_BUFS) { kfree(c->buf[i].d); c->buf[i] = (Buf){0, 0}; if (c->abuf == i) c->abuf = 0; if (c->ebuf == i) c->ebuf = 0; }
    if (w == 2 && i < GL_LISTS - 1) { kfree(c->ls[i].d); memset(&c->ls[i], 0, sizeof(List)); }
}
int gl_size(Gl *c, int w, int h) {
    if (w < 1) w = 1; if (h < 1) h = 1;
    if (w == c->w && h == c->h) return 1;
    u32 n = (u32)(w * h), *p = kmalloc(n * 4); float *z = kmalloc(n * 4); u8 *s = kmalloc(n);
    if (!p || !z || !s) { kfree(p); kfree(z); kfree(s); return 0; }
    memset(p, 0, n * 4); memset(s, 0, n); for (u32 i = 0; i < n; i++) z[i] = 1;
    int first = !c->col; kfree(c->col); kfree(c->z); kfree(c->st); c->col = p; c->z = z; c->st = s; c->w = w; c->h = h;
    if (first) { int v[4] = {0, 0, w, h}; memcpy(c->s.vp, v, 16); memcpy(c->s.sc, v, 16); }
    return 1;
}
Gl *gl_new(int (*rd)(void *, u64, void *, u32), void *u) {
    Gl *c = kmalloc(sizeof(Gl)); if (!c) return 0;
    memset(c, 0, sizeof *c); c->rd = rd; c->u = u; c->prim = -1; c->ualign = c->palign = 4; c->dirty = 1;
    gl_ident(c->mv[0]); gl_ident(c->pr[0]); gl_ident(c->tm[0]);
    for (int i = 0; i < GL_MAXTEX; i++) texinit(&c->tex[i]);
    c->tex[0].used = 1;
    St *s = &c->s; for (int i = 0; i < 4; i++) { s->col[i] = s->rcol[i] = 1; s->cmask[i] = 1; s->lma[i] = i < 3 ? .2f : 1; s->genm[i] = 0x2400; s->geno[i][i] = s->gene[i][i] = i < 2; }
    s->nrm[2] = 1; s->tex[3] = s->rpos[3] = 1; s->rok = 1; s->df = 1; s->zclr = 1; s->smooth = 1; s->cmface = 0x408; s->cmmode = 0x1602; s->dfunc = 0x201; s->dmask = 1; s->bsrc = s->bsrca = 1; s->beq = 0x8006; s->afunc = 0x207;
    s->cullf = 0x405; s->frontf = 0x901; s->pmode[0] = s->pmode[1] = 0x1B02; s->lw = s->ps = 1; s->stip = 0xFFFF; s->stipf = 1; s->sfunc = 0x207; s->smask = s->swmask = ~0u; s->sfail = s->zfail = s->zpass = 0x1E00; s->fogm = 0x800; s->fogd = 1; s->foge = 1; s->envm = 0x2100; s->mmode = 0x1700;
    for (int i = 0; i < 8; i++) { Light *l = &s->li[i]; l->amb[3] = 1; l->dif[3] = l->spe[3] = 1; if (!i) for (int k = 0; k < 3; k++) l->dif[k] = l->spe[k] = 1; l->pos[2] = 1; l->dir[2] = -1; l->cut = 180; l->coscut = -1; l->att[0] = 1; }
    for (int i = 0; i < 2; i++) { Mat *m = &s->m[i]; for (int k = 0; k < 4; k++) { m->amb[k] = k < 3 ? .2f : 1; m->dif[k] = k < 3 ? .8f : 1; m->spe[k] = m->emi[k] = k == 3; } }
    c->av = c->ac = c->at = (Arr){0, 4, 0x1406, 0, 0, 0}; c->an = (Arr){0, 3, 0x1406, 0, 0, 0};
    return c;
}
void gl_free(Gl *c) {
    if (!c) return;
#ifndef GL_ALONE
    gl2_free(c);
#endif
    for (int i = 0; i < GL_MAXTEX; i++) for (int k = 0; k < 12; k++) kfree(c->tex[i].l[k].p);
    for (int i = 0; i < GL_BUFS; i++) kfree(c->buf[i].d);
    for (int i = 0; i < GL_LISTS; i++) kfree(c->ls[i].d);
    while (c->nstk) kfree(c->stk[--c->nstk]);
    kfree(c->col); kfree(c->z); kfree(c->st); kfree(c);
}
