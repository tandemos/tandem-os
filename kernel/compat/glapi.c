/* Tandem OS compat - OpenGL 1.x, GLU and WGL as programs call them. The drawing itself is in gl.c; shaders and all that is newer are in glapi2.c. */
#include "win.h"
#include "gl.h"
#define NCTX 8
typedef struct { Gl *c[NCTX]; int cur, win, iv; u64 due, str[6]; u8 pf[256]; } GS;
#define S ((GS *)g->gl)
static GS *gs(Guest *g) { if (!g->gl) { g->gl = kmalloc(sizeof(GS)); if (g->gl) { memset(g->gl, 0, sizeof(GS)); S->cur = S->win = -1; S->iv = 1; } } return S; }
static Gl *cur(Guest *g) { return g->gl && S->cur >= 0 ? S->c[S->cur] : 0; }
Gl *gl_cur(void *g) { return cur(g); }
int gl2_read(Guest *g, Gl *c, int x, int y, int w, int h, int f, int ty, u64 p);
extern const Sym gl2_syms[];
static int rdmem(void *u, u64 a, void *b, u32 n) { return a && sp_get(&((Guest *)u)->sp, a, b, n); }
void glapi_free(Guest *g) { if (!g->gl) return; for (int i = 0; i < NCTX; i++) gl_free(S->c[i]); kfree(g->gl); g->gl = 0; }
/* decimals: place i in the whole list of arguments, place fi among the decimals only (the two systems count differently) */
static double fa(Guest *g, Thr *t, int i, int fi, int dbl) {
    u64 v; union { u32 i; float f; } a; union { u64 i; double f; } b;
    if (g->os == OS_WIN) v = i < 4 ? t->c.x[i].q[0] : LD(t->c.r[RSP] + 8 + 8 * i, 8); else v = fi < 8 ? t->c.x[fi].q[0] : LD(t->c.r[RSP] + 8 + 8 * (fi - 8), 8);
    if (dbl) { b.i = v; return b.f; } a.i = (u32)v; return a.f;
}
static u64 ia(Guest *g, Thr *t, int i, int ii) { return A(g->os == OS_WIN ? i : ii); }      /* the same for whole numbers between decimals */
#define F1(i, fi) ((float)fa(g, t, i, fi, 0))
#define D1(i, fi) fa(g, t, i, fi, 1)
#define G(n) static u64 g_##n(Guest *g, Thr *t) { Gl *c = cur(g); (void)t; if (!c) return 0;
#define DO(op, a, n) gl_do(c, op, a, n)
static float ldf(Thr *t, u64 a, int ty, int norm) {
    union { u32 i; float f; } u; union { u64 i; double f; } w;
    switch (ty) { case 'f': u.i = (u32)LD(a, 4); return u.f; case 'd': w.i = LD(a, 8); return (float)w.f; case 'B': { u8 v = (u8)LD(a, 1); return norm ? v / 255.f : v; } case 'b': { i8 v = (i8)LD(a, 1); return norm ? (2 * (float)v + 1) / 255 : v; }
    case 'S': { u16 v = (u16)LD(a, 2); return norm ? v / 65535.f : v; } case 's': { i16 v = (i16)LD(a, 2); return norm ? (2 * (float)v + 1) / 65535 : v; } case 'I': { u32 v = (u32)LD(a, 4); return norm ? (float)v / 4294967295.f : (float)v; } default: { i32 v = (i32)LD(a, 4); return norm ? (2 * (float)v + 1) / 4294967295.f : (float)v; } }
}
static int tz(int ty) { return ty == 'd' ? 8 : ty == 'b' || ty == 'B' ? 1 : ty == 's' || ty == 'S' ? 2 : 4; }
static u64 vec(Guest *g, Thr *t, int op, int n, int ty, int ptr, int skip) {
    Gl *c = cur(g); float v[4] = {0, 0, 0, 1}; int norm = op == OP_COLOR || op == OP_NORMAL;
    if (!c) return 0;
    for (int i = 0; i < n; i++) {
        if (ptr) { v[i] = ldf(t, A(skip) + (u64)(i * tz(ty)), ty, norm); continue; }
        if (ty == 'f' || ty == 'd') { v[i] = (float)fa(g, t, i + skip, i, ty == 'd'); continue; }
        u64 a = A(i + skip); float k;
        switch (ty) { case 'B': k = norm ? (u8)a / 255.f : (u8)a; break; case 'b': k = norm ? (2 * (float)(i8)a + 1) / 255 : (i8)a; break; case 'S': k = norm ? (u16)a / 65535.f : (u16)a; break; case 's': k = norm ? (2 * (float)(i16)a + 1) / 65535 : (i16)a; break; case 'I': k = norm ? (float)(u32)a / 4294967295.f : (float)(u32)a; break; default: k = norm ? (2 * (float)(i32)a + 1) / 4294967295.f : (float)(i32)a; }
        v[i] = k;
    }
    gl_do(c, op, v, op == OP_NORMAL ? 3 : 4);
    return 0;
}
#define VEC(nm, op, n, ty, p) static u64 g_##nm(Guest *g, Thr *t) { return vec(g, t, op, n, ty, p, 0); }
#define VT(X, nm, op, n) X(nm##n##f, op, n, 'f', 0) X(nm##n##fv, op, n, 'f', 1) X(nm##n##d, op, n, 'd', 0) X(nm##n##dv, op, n, 'd', 1) X(nm##n##i, op, n, 'i', 0) X(nm##n##iv, op, n, 'i', 1) X(nm##n##s, op, n, 's', 0) X(nm##n##sv, op, n, 's', 1)
#define VC(X, nm, op, n) VT(X, nm, op, n) X(nm##n##b, op, n, 'b', 0) X(nm##n##bv, op, n, 'b', 1) X(nm##n##ub, op, n, 'B', 0) X(nm##n##ubv, op, n, 'B', 1) X(nm##n##us, op, n, 'S', 0) X(nm##n##usv, op, n, 'S', 1) X(nm##n##ui, op, n, 'I', 0) X(nm##n##uiv, op, n, 'I', 1)
#define ALLV(X) VT(X, Vertex, OP_VERTEX, 2) VT(X, Vertex, OP_VERTEX, 3) VT(X, Vertex, OP_VERTEX, 4) VC(X, Color, OP_COLOR, 3) VC(X, Color, OP_COLOR, 4) VT(X, TexCoord, OP_TEXC, 1) VT(X, TexCoord, OP_TEXC, 2) VT(X, TexCoord, OP_TEXC, 3) VT(X, TexCoord, OP_TEXC, 4) VT(X, Normal, OP_NORMAL, 3) X(Normal3b, OP_NORMAL, 3, 'b', 0) X(Normal3bv, OP_NORMAL, 3, 'b', 1) VT(X, RasterPos, OP_RPOS, 2) VT(X, RasterPos, OP_RPOS, 3) VT(X, RasterPos, OP_RPOS, 4)
ALLV(VEC)
static u64 ints(Guest *g, Thr *t, int op, int n) { Gl *c = cur(g); int v[4]; if (!c) return 0; for (int i = 0; i < n; i++) v[i] = (int)A(i); gl_do(c, op, v, n); return 0; }
#define INTS(nm, op, n) static u64 g_##nm(Guest *g, Thr *t) { return ints(g, t, op, n); }
#define ALLI(X) X(Begin, OP_BEGIN, 1) X(End, OP_FINISH, 0) X(MatrixMode, OP_MMODE, 1) X(LoadIdentity, OP_LOADID, 0) X(PushMatrix, OP_PUSHM, 0) X(PopMatrix, OP_POPM, 0) X(Clear, OP_CLEAR, 1) X(ClearStencil, OP_CLEARS, 1) X(Viewport, OP_VIEWPORT, 4) X(Scissor, OP_SCISSOR, 4) \
    X(DepthFunc, OP_DFUNC, 1) X(BlendEquation, OP_BEQ, 1) X(CullFace, OP_CULLF, 1) X(FrontFace, OP_FRONTF, 1) X(PolygonMode, OP_PMODE, 2) X(ShadeModel, OP_SHADE, 1) X(StencilFunc, OP_SFUNC, 3) X(StencilOp, OP_SOP, 3) X(StencilMask, OP_SMASK, 1) X(ColorMaterial, OP_COLMAT, 2) X(BindTexture, OP_BINDTEX, 2) X(ListBase, OP_LBASE, 1) X(PushAttrib, OP_PUSHA, 1) X(PopAttrib, OP_POPA, 0) X(BlendFuncSeparate, OP_BFUNC, 4)
ALLI(INTS)
G(BlendFunc) int v[4] = {(int)A(0), (int)A(1), (int)A(0), (int)A(1)}; DO(OP_BFUNC, v, 4); return 0; }
G(DepthMask) int v = (u8)A(0); DO(OP_DMASK, &v, 1); return 0; }
G(ColorMask) int v[4]; for (int i = 0; i < 4; i++) v[i] = (u8)A(i); DO(OP_CMASK, v, 4); return 0; }
G(LineStipple) int v[2] = {(int)A(0), (int)(A(1) & 0xFFFF)}; DO(OP_STIPPLE, v, 2); return 0; }
static u64 flts(Guest *g, Thr *t, int op, int n, int dbl) { Gl *c = cur(g); float v[6]; if (!c) return 0; for (int i = 0; i < n; i++) v[i] = (float)fa(g, t, i, i, dbl); gl_do(c, op, v, n); return 0; }
#define FLTS(nm, op, n, d) static u64 g_##nm(Guest *g, Thr *t) { return flts(g, t, op, n, d); }
#define ALLF(X) X(ClearColor, OP_CLEARC, 4, 0) X(ClearDepth, OP_CLEARZ, 1, 1) X(DepthRange, OP_DRANGE, 2, 1) X(LineWidth, OP_LWIDTH, 1, 0) X(PointSize, OP_PSIZE, 1, 0) X(PolygonOffset, OP_OFFSET, 2, 0) X(BlendColor, OP_BCOL, 4, 0) X(Rectf, OP_RECT, 4, 0) X(Rectd, OP_RECT, 4, 1)
ALLF(FLTS)
G(Recti) float v[4]; for (int i = 0; i < 4; i++) v[i] = (float)(i32)A(i); DO(OP_RECT, v, 4); return 0; }
G(AlphaFunc) u32 v[2]; float f = F1(1, 0); v[0] = (u32)A(0); memcpy(v + 1, &f, 4); DO(OP_AFUNC, v, 2); return 0; }

/* ---- switches */
static int cap(int e) {
    switch (e) { case 0xB50: return E_LIGHTING; case 0xB71: return E_DEPTH; case 0xBE2: return E_BLEND; case 0xDE0: return E_TEX1; case 0xDE1: return E_TEX2; case 0xB44: return E_CULL; case 0xBC0: return E_ALPHA; case 0xC11: return E_SCISSOR; case 0xB90: return E_STENCIL; case 0xB60: return E_FOG; case 0xBA1: return E_NORMALIZE; case 0xB57: return E_COLMAT;
    case 0x8037: return E_OFFFILL; case 0x2A02: return E_OFFLINE; case 0x2A01: return E_OFFPOINT; case 0xC60: case 0xC61: case 0xC62: case 0xC63: return E_GENS + e - 0xC60; case 0xB24: return E_STIPPLE; case 0x803A: return E_RESCALE;
    case 0xBD0: case 0xB10: case 0xB20: case 0xB41: case 0xB42: case 0xBF2: case 0xBF1: case 0x809D: return E_OTHER; }              /* smoothing, dithering: accepted, no difference */
    if (e >= 0x4000 && e < 0x4008) return E_LIGHT0 + e - 0x4000;
    if (e >= 0x3000 && e < 0x3006) return E_CLIP0 + e - 0x3000;
    return -1;
}
G(Enable) int k = cap((int)A(0)); if (k < 0 && gl2_cap(c, (int)A(0), 1)) return 0; if (k < 0) { gl_err(c, 0x500); if (!c->refused++) klog("[%s] OpenGL: can't switch on %x", g->name, (u32)A(0)); } else if (k != E_OTHER) DO(OP_ENABLE, &k, 1); return 0; }
G(Disable) int k = cap((int)A(0)); if (k < 0 && gl2_cap(c, (int)A(0), 0)) return 0; if (k < 0) gl_err(c, 0x500); else if (k != E_OTHER) DO(OP_DISABLE, &k, 1); return 0; }
G(IsEnabled) int k = cap((int)A(0)); if (k < 0) return (u64)gl2_cap(c, (int)A(0), 2); return k >= 0 && k != E_OTHER ? c->s.en >> k & 1 : 0; }
static Arr *arr(Gl *c, int e) { return e == 0x8074 ? &c->av : e == 0x8075 ? &c->an : e == 0x8076 ? &c->ac : e == 0x8078 ? &c->at : 0; }
G(EnableClientState) Arr *a = arr(c, (int)A(0)); if (a) a->on = 1; return 0; }
G(DisableClientState) Arr *a = arr(c, (int)A(0)); if (a) a->on = 0; return 0; }
static u64 setarr(Guest *g, Thr *t, int e, int sized) { Gl *c = cur(g); if (!c) return 0; Arr *a = arr(c, e); int k = sized; a->size = sized ? (int)A(0) : 3; a->type = (int)A(k); a->stride = (int)A(k + 1); a->p = A(k + 2); a->buf = c->abuf; if (a->size < 1 || a->size > 4 || !gl_typesz(a->type)) { gl_err(c, 0x501); a->size = 3; a->type = 0x1406; } return 0; }
G(VertexPointer) return setarr(g, t, 0x8074, 1); }
G(NormalPointer) return setarr(g, t, 0x8075, 0); }
G(ColorPointer) return setarr(g, t, 0x8076, 1); }
G(TexCoordPointer) return setarr(g, t, 0x8078, 1); }
G(InterleavedArrays) static const struct { u8 tc, cc, ct, n, vc; } I[14] = {{0, 0, 0, 0, 2}, {0, 0, 0, 0, 3}, {0, 4, 1, 0, 2}, {0, 4, 1, 0, 3}, {0, 3, 0, 0, 3}, {0, 0, 0, 1, 3}, {0, 4, 0, 1, 3}, {2, 0, 0, 0, 3}, {4, 0, 0, 0, 4}, {2, 4, 1, 0, 3}, {2, 3, 0, 0, 3}, {2, 0, 0, 1, 3}, {2, 4, 0, 1, 3}, {4, 4, 0, 1, 4}};
    u32 k = (u32)A(0) - 0x2A20; u64 p = A(2); int o = 0, st = (int)A(1); if (k > 13) { gl_err(c, 0x500); return 0; }
    int sz = I[k].tc * 4 + (I[k].ct ? 4 : I[k].cc * 4) + I[k].n * 12 + I[k].vc * 4; if (!st) st = sz;
    c->at.on = c->ac.on = c->an.on = 0; if (I[k].tc) { c->at = (Arr){1, I[k].tc, 0x1406, st, p, c->abuf}; o += I[k].tc * 4; } if (I[k].cc) { c->ac = (Arr){1, I[k].cc, I[k].ct ? 0x1401 : 0x1406, st, p + (u64)o, c->abuf}; o += I[k].ct ? 4 : I[k].cc * 4; } if (I[k].n) { c->an = (Arr){1, 3, 0x1406, st, p + (u64)o, c->abuf}; o += 12; } c->av = (Arr){1, I[k].vc, 0x1406, st, p + (u64)o, c->abuf}; return 0; }
G(DrawArrays) if (gl2_draw(c, (int)A(0), (int)A(1), (int)A(2), 0, 0, 0, 1, 0, 0)) return 0; gl_draw(c, (int)A(0), (int)A(1), (int)A(2), 0, 0, 0); return 0; }
G(DrawElements) if (gl2_draw(c, (int)A(0), 0, (int)A(1), (int)A(2), A(3), 1, 1, 0, 0)) return 0; gl_draw(c, (int)A(0), 0, (int)A(1), (int)A(2), A(3), 1); return 0; }
G(DrawRangeElements) if (gl2_draw(c, (int)A(0), 0, (int)A(3), (int)A(4), A(5), 1, 1, 0, 0)) return 0; gl_draw(c, (int)A(0), 0, (int)A(3), (int)A(4), A(5), 1); return 0; }
G(ArrayElement) gl_draw(c, 0, (int)A(0), 1, 0, 0, 2); return 0; }

/* ---- matrices */
static void mult(Guest *g, Gl *c, const double *m) { float f[16]; (void)g; for (int i = 0; i < 16; i++) f[i] = (float)m[i]; gl_do(c, OP_MULTM, f, 16); }
static u64 mtx(Guest *g, Thr *t, int op, int ty) { Gl *c = cur(g); float m[16]; if (!c) return 0; for (int i = 0; i < 16; i++) m[i] = ldf(t, A(0) + (u64)(i * tz(ty)), ty, 0); gl_do(c, op, m, 16); return 0; }
G(LoadMatrixf) return mtx(g, t, OP_LOADM, 'f'); }
G(LoadMatrixd) return mtx(g, t, OP_LOADM, 'd'); }
G(MultMatrixf) return mtx(g, t, OP_MULTM, 'f'); }
G(MultMatrixd) return mtx(g, t, OP_MULTM, 'd'); }
static u64 rot(Guest *g, Thr *t, int d) { Gl *c = cur(g); float m[16]; if (!c) return 0; gl_rotm(m, (float)fa(g, t, 0, 0, d), (float)fa(g, t, 1, 1, d), (float)fa(g, t, 2, 2, d), (float)fa(g, t, 3, 3, d)); gl_do(c, OP_MULTM, m, 16); return 0; }
static u64 mov(Guest *g, Thr *t, int d, int scale) { Gl *c = cur(g); float m[16]; if (!c) return 0; gl_ident(m); for (int i = 0; i < 3; i++) m[scale ? i * 5 : 12 + i] = (float)fa(g, t, i, i, d); gl_do(c, OP_MULTM, m, 16); return 0; }
G(Rotatef) return rot(g, t, 0); }
G(Rotated) return rot(g, t, 1); }
G(Translatef) return mov(g, t, 0, 0); }
G(Translated) return mov(g, t, 1, 0); }
G(Scalef) return mov(g, t, 0, 1); }
G(Scaled) return mov(g, t, 1, 1); }
static void frustum(Guest *g, Gl *c, double l, double r, double b, double T, double n, double f) { double m[16] = {2 * n / (r - l), 0, 0, 0, 0, 2 * n / (T - b), 0, 0, (r + l) / (r - l), (T + b) / (T - b), -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0}; mult(g, c, m); }
static void ortho(Guest *g, Gl *c, double l, double r, double b, double T, double n, double f) { double m[16] = {2 / (r - l), 0, 0, 0, 0, 2 / (T - b), 0, 0, 0, 0, -2 / (f - n), 0, -(r + l) / (r - l), -(T + b) / (T - b), -(f + n) / (f - n), 1}; mult(g, c, m); }
G(Frustum) double v[6]; for (int i = 0; i < 6; i++) v[i] = D1(i, i); if (v[0] == v[1] || v[2] == v[3] || v[4] <= 0 || v[5] <= 0 || v[4] == v[5]) gl_err(c, 0x501); else frustum(g, c, v[0], v[1], v[2], v[3], v[4], v[5]); return 0; }
G(Ortho) double v[6]; for (int i = 0; i < 6; i++) v[i] = D1(i, i); if (v[0] == v[1] || v[2] == v[3] || v[4] == v[5]) gl_err(c, 0x501); else ortho(g, c, v[0], v[1], v[2], v[3], v[4], v[5]); return 0; }

/* ---- light, material, fog, texture settings: (what, name, value) or (name, value) */
static int plen(int pn) { switch (pn) { case 0x1200: case 0x1201: case 0x1202: case 0x1203: case 0x1600: case 0x1602: case 0xB53: case 0xB66: case 0x2201: case 0x1004: case 0x2501: case 0x2502: case 0x8E46: return 4; case 0x1204: return 3; } return 1; }
static u64 par(Guest *g, Thr *t, int op, int pre, int ty, int ptr) {
    Gl *c = cur(g); union { int i[8]; float f[8]; } v; int pn = (int)A(pre - 1), n = ptr ? plen(pn) : 1;
    if (!c) return 0;
    memset(&v, 0, sizeof v);
    for (int i = 0; i < pre; i++) v.i[i] = (int)A(i);
    if (op == OP_TEXENV) { if (v.i[0] != 0x2300) return 0; v.i[0] = v.i[1]; pre = 1; }
    if (op == OP_LIGHT) v.i[0] -= 0x4000;
    int at = op == OP_TEXENV ? 2 : pre;
    for (int i = 0; i < n; i++) v.f[pre + i] = ptr ? ldf(t, A(at) + (u64)(i * tz(ty)), ty, ty == 'i' && n == 4 && pn != 0x1203 && pn != 0x2501 && pn != 0x2502) : ty == 'i' ? (float)(i32)A(at) : (float)fa(g, t, at, 0, ty == 'd');
    gl_do(c, op, &v, pre + 4);
    return 0;
}
#define PAR(nm, op, pre) static u64 g_##nm##f(Guest *g, Thr *t) { return par(g, t, op, pre, 'f', 0); } static u64 g_##nm##i(Guest *g, Thr *t) { return par(g, t, op, pre, 'i', 0); } static u64 g_##nm##fv(Guest *g, Thr *t) { return par(g, t, op, pre, 'f', 1); } static u64 g_##nm##iv(Guest *g, Thr *t) { return par(g, t, op, pre, 'i', 1); }
#define ALLP(X) X(Light, OP_LIGHT, 2) X(LightModel, OP_LMODEL, 1) X(Material, OP_MATERIAL, 2) X(Fog, OP_FOG, 1) X(TexParameter, OP_TEXPAR, 2) X(TexEnv, OP_TEXENV, 2) X(TexGen, OP_TEXGEN, 2)
ALLP(PAR)
static u64 g_TexGend(Guest *g, Thr *t) { return par(g, t, OP_TEXGEN, 2, 'd', 0); }
static u64 g_TexGendv(Guest *g, Thr *t) { return par(g, t, OP_TEXGEN, 2, 'd', 1); }
G(ClipPlane) union { int i; float f; } v[5]; v[0].i = (int)A(0) - 0x3000; for (int i = 0; i < 4; i++) v[i + 1].f = ldf(t, A(1) + (u64)i * 8, 'd', 0); DO(OP_CLIPP, v, 5); return 0; }

/* ---- textures and pictures */
static u64 names(Guest *g, Thr *t, int what, int del) { Gl *c = cur(g); int n = (int)A(0); u64 p = A(1); if (!c) return 0; if (n < 0) { gl_err(c, 0x501); return 0; } for (int i = 0; i < n && i < 65536; i++) { if (del && !what) gl2_deltex(c, (int)LD(p + (u64)i * 4, 4)); if (del && what == 1) gl2_delbuf(c, (int)LD(p + (u64)i * 4, 4)); if (del) gl_del(c, what, (int)LD(p + (u64)i * 4, 4)); else { int k = gl_gen(c, what, 1); if (!k) gl_err(c, 0x505); STO(p + (u64)i * 4, k, 4); } } return 0; }
G(GenTextures) return names(g, t, 0, 0); }
G(DeleteTextures) return names(g, t, 0, 1); }
G(GenBuffers) return names(g, t, 1, 0); }
G(DeleteBuffers) return names(g, t, 1, 1); }
G(IsTexture) u32 i = (u32)A(0); return i && i < GL_MAXTEX && c->tex[i].used; }
static u64 teximage(Guest *g, Thr *t, int one) {
    Gl *c = cur(g); if (!c) return 0;
    int tg = (int)A(0), w = (int)A(3), h = one ? 1 : (int)A(4), k = one ? 5 : 6, b = gl_base((int)A(2)), lv = (int)A(1);
    if (!one && tg != 0x8064 && gl2_teximage(c, tg, lv, (int)A(2), w, h, (int)A(6), (int)A(7), A(8))) return 0;
    if (tg == 0x8064 || tg == 0x8063) return 0;                              /* "would it fit?": the size limit answers that */
    if (tg != 0xDE1 && tg != 0xDE0) { gl_err(c, 0x500); return 0; }
    if (!b || w < 0 || h < 0 || w > GL_MAXDIM || h > GL_MAXDIM || (int)A(k - 1)) { gl_err(c, 0x501); return 0; }
    u32 *p = gl_unpack(c, w, h, (int)A(k), (int)A(k + 1), A(k + 2), 5); if (!p) return 0;
    int v[5] = {tg, lv, b, w, h}; memcpy(p, v, 20); gl_do(c, OP_TEXIMG, p, w * h + 5); kfree(p); return 0;
}
G(TexImage2D) return teximage(g, t, 0); }
G(TexImage1D) return teximage(g, t, 1); }
G(TexSubImage2D) int w = (int)A(4), h = (int)A(5); if (gl2_texsub(c, (int)A(0), (int)A(1), (int)A(2), (int)A(3), w, h, (int)A(6), (int)A(7), A(8))) return 0; if (w < 0 || h < 0 || w > GL_MAXDIM || h > GL_MAXDIM) { gl_err(c, 0x501); return 0; } u32 *p = gl_unpack(c, w, h, (int)A(6), (int)A(7), A(8), 6); if (!p) return 0; int v[6] = {(int)A(0), (int)A(1), (int)A(2), (int)A(3), w, h}; memcpy(p, v, 24); gl_do(c, OP_TEXSUB, p, w * h + 6); kfree(p); return 0; }
G(TexSubImage1D) int w = (int)A(3); if (w < 0 || w > GL_MAXDIM) { gl_err(c, 0x501); return 0; } u32 *p = gl_unpack(c, w, 1, (int)A(4), (int)A(5), A(6), 6); if (!p) return 0; int v[6] = {(int)A(0), (int)A(1), (int)A(2), 0, w, 1}; memcpy(p, v, 24); gl_do(c, OP_TEXSUB, p, w + 6); kfree(p); return 0; }
G(CopyTexImage2D) int v[7] = {(int)A(0), (int)A(1), gl_base((int)A(2)), (int)A(3), (int)A(4), (int)A(5), (int)A(6)}; if (!v[2] || v[5] < 0 || v[6] < 0 || v[5] > GL_MAXDIM || v[6] > GL_MAXDIM) gl_err(c, 0x501); else DO(OP_COPYTEX, v, 7); return 0; }
G(CopyTexSubImage2D) int v[8]; for (int i = 0; i < 8; i++) v[i] = (int)A(i); if (v[6] < 0 || v[7] < 0 || v[6] > GL_MAXDIM || v[7] > GL_MAXDIM) gl_err(c, 0x501); else DO(OP_COPYSUB, v, 8); return 0; }
G(DrawPixels) int w = (int)A(0), h = (int)A(1); if (w < 0 || h < 0 || w > 4096 || h > 4096) { gl_err(c, 0x501); return 0; } u32 *p = gl_unpack(c, w, h, (int)A(2), (int)A(3), A(4), 2); if (!p) return 0; int v[2] = {w, h}; memcpy(p, v, 8); gl_do(c, OP_DRAWPIX, p, w * h + 2); kfree(p); return 0; }
static void bitmap(Gl *c, int w, int h, const float *o, const u8 *bits) { int n = (w + 7) / 8 * h, k = (n + 3) / 4 + 6; u32 *p = kmalloc((u32)k * 4); if (!p) return; memset(p, 0, (u32)k * 4); int v[2] = {w, h}; memcpy(p, v, 8); memcpy(p + 2, o, 16); if (bits) memcpy(p + 6, bits, (u32)n); gl_do(c, OP_BITMAP, p, k); kfree(p); }
G(Bitmap) int w = (int)A(0), h = (int)A(1); float o[4]; u64 p = ia(g, t, 6, 2); for (int i = 0; i < 4; i++) o[i] = F1(2 + i, i); if (w < 0 || h < 0 || w > 4096 || h > 4096) { gl_err(c, 0x501); return 0; }
    int rb = (w + 7) / 8, st = ((c->urow > 0 ? (c->urow + 7) / 8 : rb) + c->ualign - 1) / c->ualign * c->ualign; u8 *b = kmalloc((u32)(rb * h) + 1); if (!b) return 0; memset(b, 0, (u32)(rb * h) + 1); for (int y = 0; y < h && p; y++) rdmem(g, p + (u64)(y * st), b + y * rb, (u32)rb); bitmap(c, w, h, o, b); kfree(b); return 0; }
static u64 pixst(Guest *g, Thr *t, int v) { Gl *c = cur(g); if (!c) return 0; switch ((int)A(0)) { case 0xCF5: if (v == 1 || v == 2 || v == 4 || v == 8) c->ualign = v; else gl_err(c, 0x501); break; case 0xCF2: c->urow = v; break; case 0xCF3: c->uskipr = v; break; case 0xCF4: c->uskipp = v; break; case 0xD05: if (v == 1 || v == 2 || v == 4 || v == 8) c->palign = v; else gl_err(c, 0x501); break; case 0xD02: c->prow = v; break; } return 0; }
G(PixelStorei) return pixst(g, t, (int)A(1)); }
G(PixelStoref) return pixst(g, t, (int)F1(1, 0)); }
G(ReadPixels) int x = (int)A(0), y = (int)A(1), w = (int)A(2), h = (int)A(3), f = (int)A(4), ty = (int)A(5); u64 p = A(6); if (w < 0 || h < 0 || w > 8192 || h > 8192) { gl_err(c, 0x501); return 0; } if (gl2_read(g, c, x, y, w, h, f, ty, p)) return 0;
    u32 *r = kmalloc((u32)w * 4 + 4); u8 *o = kmalloc((u32)w * 16 + 16);
    for (int j = 0; j < h && r && o; j++) {
        int Y = y + j, n = 0; float *zr = (float *)o;
        for (int i = 0; i < w; i++) { int X = x + i, in = X >= 0 && Y >= 0 && X < c->w && Y < c->h, k = (c->h - 1 - Y) * c->w + X; if (f == 0x1902) { float z = in ? c->z[k] : 0; if (ty == 0x1406) zr[i] = z; else if (ty == 0x1403) ((u16 *)o)[i] = (u16)(z * 65535 + .5f); else if (ty == 0x1405) ((u32 *)o)[i] = (u32)((double)z * 4294967295.0); else o[i] = (u8)(z * 255 + .5f); } else if (f == 0x1901) o[i] = in ? c->st[k] : 0; else r[i] = in ? c->col[k] : 0; }
        n = f == 0x1902 ? w * gl_typesz(ty) : f == 0x1901 ? w : gl_pack(c, f, ty, r, w, o); if (!n) { gl_err(c, 0x500); break; }
        int st = c->prow > 0 && w ? n / w * c->prow : n; st = (st + c->palign - 1) / c->palign * c->palign; if (!sp_put(&g->sp, p + (u64)(j * st), o, (u64)n)) break;
    }
    kfree(r); kfree(o); return 0; }
G(GetTexImage) Tex *x = &c->tex[(int)A(0) == 0xDE0 ? c->s.tex1d : c->s.tex2d]; int l = (int)A(1); u64 p = A(4); if (l < 0 || l > 11 || !x->l[l].p) { gl_err(c, 0x501); return 0; } int w = x->l[l].w; u8 *o = kmalloc((u32)w * 16 + 16); for (int y = 0; y < x->l[l].h && o; y++) { int n = gl_pack(c, (int)A(2), (int)A(3), x->l[l].p + y * w, w, o), st = (n + c->palign - 1) / c->palign * c->palign; if (!n) { gl_err(c, 0x500); break; } sp_put(&g->sp, p + (u64)(y * st), o, (u64)n); } kfree(o); return 0; }
G(GetTexLevelParameteriv) Tex *x = &c->tex[(int)A(0) == 0xDE0 ? c->s.tex1d : c->s.tex2d]; int l = (int)A(1), pn = (int)A(2); if ((int)A(0) == 0x8064) { STO(A(3), 1, 4); return 0; } if (l < 0 || l > 11) return 0; STO(A(3), pn == 0x1000 ? x->l[l].w : pn == 0x1001 ? x->l[l].h : pn == 0x1003 ? 0x1908 : 8, 4); return 0; }

/* ---- buffers in "graphics" memory */
static int *bb_(Gl *c, int tg) { return tg == 0x8892 ? &c->abuf : tg == 0x8893 ? &c->ebuf : gl2_buf(c, tg); }
G(BindBuffer) int *b = bb_(c, (int)A(0)); u32 n = (u32)A(1); if (!b || n >= GL_BUFS) { gl_err(c, 0x500); return 0; } *b = (int)n; if (n && !c->buf[n].d) c->buf[n].n = 1; return 0; }
G(BufferData) int *b = bb_(c, (int)A(0)); u64 n = A(1), p = A(2); if (!b || !*b) { gl_err(c, 0x502); return 0; } if (n > 256u << 20) { gl_err(c, 0x505); return 0; } Buf *u = &c->buf[*b]; kfree(u->d); u->d = kmalloc((u32)n + 1); u->n = u->d ? (u32)n : 0; if (!u->d) { gl_err(c, 0x505); return 0; } if (p) rdmem(g, p, u->d, (u32)n); else memset(u->d, 0, (size_t)n); return 0; }
G(BufferSubData) int *b = bb_(c, (int)A(0)); u64 o = A(1), n = A(2); if (!b || !*b) { gl_err(c, 0x502); return 0; } Buf *u = &c->buf[*b]; if (!u->d || o > u->n || n > u->n - o) { gl_err(c, 0x501); return 0; } rdmem(g, A(3), u->d + o, (u32)n); return 0; }

/* ---- lists */
G(NewList) gl_newlist(c, (int)A(0), (int)A(1)); return 0; }
G(EndList) gl_endlist(c); return 0; }
G(GenLists) return (u32)gl_gen(c, 2, (int)A(0)); }
G(DeleteLists) int f = (int)A(0), n = (int)A(1); for (int i = 0; i < n && i < GL_LISTS; i++) gl_del(c, 2, f + i); return 0; }
G(IsList) u32 i = (u32)A(0); return i && i < GL_LISTS - 1 && c->ls[i].used; }
G(CallList) int v[2] = {(int)A(0), 0}; DO(OP_CALL, v, 2); return 0; }
G(CallLists) int n = (int)A(0), ty = (int)A(1); u64 p = A(2); for (int i = 0; i < n && i < 65536; i++) { int v[2] = {0, 1}; switch (ty) { case 0x1400: v[0] = (i8)LD(p + (u64)i, 1); break; case 0x1401: v[0] = (u8)LD(p + (u64)i, 1); break; case 0x1402: v[0] = (i16)LD(p + (u64)i * 2, 2); break; case 0x1403: v[0] = (u16)LD(p + (u64)i * 2, 2); break; case 0x1406: v[0] = (int)ldf(t, p + (u64)i * 4, 'f', 0); break; case 0x1404: case 0x1405: v[0] = (int)LD(p + (u64)i * 4, 4); break; default: gl_err(c, 0x500); return 0; } DO(OP_CALL, v, 2); } return 0; }

/* ---- questions */
G(GetError) int e = c->err; c->err = 0; return (u32)e; }
static u64 str(Guest *g, Thr *t, int i, const char *s) { gs(g); if (!S->str[i]) S->str[i] = g_dup(g, t, s); return S->str[i]; }
static u64 g_GetString(Guest *g, Thr *t) { switch ((int)A(0)) { case 0x1F00: return str(g, t, 0, "Tandem OS"); case 0x1F01: return str(g, t, 1, "Tandem software renderer"); case 0x1F02: return str(g, t, 2, "3.3.0 Tandem"); case 0x1F03: return str(g, t, 3, gl2_ext()); case 0x8B8C: return str(g, t, 5, "3.30 Tandem"); } if (cur(g)) gl_err(cur(g), 0x500); return 0; }
static int get(Gl *c, int pn, double *o) {
    St *s = &c->s; int n = 1;
    #define FV(p, k) n = k; for (int i = 0; i < k; i++) o[i] = (p)[i]; break
    switch (pn) {
    case 0xBA2: FV(s->vp, 4); case 0xC10: FV(s->sc, 4); case 0xBA6: FV(c->mv[c->nmv], 16); case 0xBA7: FV(c->pr[c->npr], 16); case 0xBA8: FV(c->tm[c->ntm], 16); case 0xB00: FV(s->col, 4); case 0xB02: FV(s->nrm, 3); case 0xB03: FV(s->tex, 4); case 0xC22: FV(s->cclr, 4); case 0xB07: FV(s->rpos, 4); case 0xB53: FV(s->lma, 4); case 0xB66: FV(s->fogc, 4);
    case 0xB70: o[0] = s->dn; o[1] = s->df; n = 2; break; case 0xC23: FV(s->cmask, 4); case 0xB40: FV(s->pmode, 2); case 0x846D: case 0xB12: o[0] = 1; o[1] = 64; n = 2; break; case 0x846E: case 0xB22: o[0] = 1; o[1] = 16; n = 2; break; case 0xD3A: o[0] = o[1] = 8192; n = 2; break;
    case 0xBA0: o[0] = s->mmode; break; case 0xBA3: o[0] = c->nmv + 1; break; case 0xBA4: o[0] = c->npr + 1; break; case 0xBA5: o[0] = c->ntm + 1; break; case 0xD33: o[0] = GL_MAXDIM; break; case 0xD31: o[0] = 8; break; case 0xD32: o[0] = 6; break; case 0xD36: o[0] = 32; break; case 0xD38: case 0xD39: o[0] = 8; break; case 0xD35: case 0xD3B: o[0] = 16; break; case 0xB31: o[0] = 64; break;
    case 0xD52: case 0xD53: case 0xD54: case 0xD55: case 0xD57: o[0] = 8; break; case 0xD56: o[0] = 24; break; case 0xC32: o[0] = 1; break; case 0xC30: o[0] = 0; break; case 0xC31: o[0] = 1; break; case 0x8069: o[0] = s->tex2d; break; case 0x8068: o[0] = s->tex1d; break; case 0x8894: o[0] = c->abuf; break; case 0x8895: o[0] = c->ebuf; break;
    case 0xB74: o[0] = s->dfunc; break; case 0xB72: o[0] = s->dmask; break; case 0xB73: o[0] = s->zclr; break; case 0xBE0: case 0x80C9: o[0] = s->bdst; break; case 0xBE1: case 0x80C8: o[0] = s->bsrc; break; case 0xBC1: o[0] = s->afunc; break; case 0xBC2: o[0] = s->aref; break; case 0xB54: o[0] = s->smooth ? 0x1D01 : 0x1D00; break; case 0xB45: o[0] = s->cullf; break; case 0xB46: o[0] = s->frontf; break; case 0xB21: o[0] = s->lw; break; case 0xB11: o[0] = s->ps; break;
    case 0xB32: o[0] = c->lbase; break; case 0xB33: o[0] = c->lcur; break; case 0xCF5: o[0] = c->ualign; break; case 0xD05: o[0] = c->palign; break; case 0xB91: o[0] = s->sclr; break; case 0xB92: o[0] = s->sfunc; break; case 0xB97: o[0] = s->sref; break; case 0xC01: case 0xC02: o[0] = 0x405; break; case 0x84E2: case 0x8871: o[0] = 1; break; case 0xB08: o[0] = s->rok; break; case 0xBB0: o[0] = c->nstk; break;
    default: { int k = cap(pn); if (k < 0) { int q = gl2_get(c, pn, o); if (q) return q; gl_err(c, 0x500); return 0; } o[0] = k != E_OTHER && (s->en >> k & 1); } }
    return n;
}
static u64 getv(Guest *g, Thr *t, int ty) { Gl *c = cur(g); double v[16]; u64 p = A(1); if (!c) return 0; int n = get(c, (int)A(0), v); for (int i = 0; i < n; i++) { union { double d; u64 u; } w; union { float f; u32 u; } f; w.d = v[i]; f.f = (float)v[i]; switch (ty) { case 'b': STO(p + (u64)i, v[i] != 0, 1); break; case 'i': STO(p + (u64)i * 4, (u32)(i32)(v[i] < 0 ? v[i] - .5 : v[i] + .5), 4); break; case 'f': STO(p + (u64)i * 4, f.u, 4); break; default: STO(p + (u64)i * 8, w.u, 8); } } return 0; }
G(GetBooleanv) return getv(g, t, 'b'); }
G(GetIntegerv) return getv(g, t, 'i'); }
G(GetFloatv) return getv(g, t, 'f'); }
G(GetDoublev) return getv(g, t, 'd'); }
G(DrawBuffer) gl2_drawbuf(c, (int)A(0)); return 0; }
G(ReadBuffer) gl2_readbuf(c, (int)A(0)); return 0; }
static u64 g_none(Guest *g, Thr *t) { (void)g; (void)t; return 0; }          /* accepted: nothing to do */
static u64 g_yes(Guest *g, Thr *t) { (void)g; (void)t; return 1; }

/* ---------------------------------------------------------------- GLU */
static u64 u_Perspective(Guest *g, Thr *t) { Gl *c = cur(g); if (!c) return 0; double r = D1(0, 0) * 0.0087266462599716477, n = D1(2, 2), f = D1(3, 3), k = km_cos(r) / km_sin(r); double m[16] = {k / D1(1, 1), 0, 0, 0, 0, k, 0, 0, 0, 0, (f + n) / (n - f), -1, 0, 0, 2 * f * n / (n - f), 0}; mult(g, c, m); return 0; }
static u64 u_Ortho2D(Guest *g, Thr *t) { Gl *c = cur(g); if (c) ortho(g, c, D1(0, 0), D1(1, 1), D1(2, 2), D1(3, 3), -1, 1); return 0; }
static void nrm(double *v) { double l = km_sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 0) for (int i = 0; i < 3; i++) v[i] /= l; }
static void cross(const double *a, const double *b, double *o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static u64 u_LookAt(Guest *g, Thr *t) { Gl *c = cur(g); double a[9], f[3], s[3], u[3]; if (!c) return 0; for (int i = 0; i < 9; i++) a[i] = D1(i, i); for (int i = 0; i < 3; i++) f[i] = a[3 + i] - a[i]; nrm(f); cross(f, a + 6, s); nrm(s); cross(s, f, u); double m[16] = {s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0, 0, 0, 0, 1}, k[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -a[0], -a[1], -a[2], 1}; mult(g, c, m); mult(g, c, k); return 0; }
static double ldd(Thr *t, u64 a) { union { u64 u; double d; } v; v.u = LD(a, 8); return v.d; }
static void std_(Thr *t, u64 a, double d) { union { u64 u; double d; } v; v.d = d; STO(a, v.u, 8); }
static void md(Thr *t, u64 a, double *m) { for (int i = 0; i < 16; i++) m[i] = ldd(t, a + (u64)i * 8); }
static void mvd(const double *m, const double *v, double *o) { for (int i = 0; i < 4; i++) o[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3]; }
static u64 u_Project(Guest *g, Thr *t) { double M[16], P[16], a[4] = {D1(0, 0), D1(1, 1), D1(2, 2), 1}, b[4], c[4]; u64 vp = ia(g, t, 5, 2); md(t, ia(g, t, 3, 0), M); md(t, ia(g, t, 4, 1), P); mvd(M, a, b); mvd(P, b, c); if (c[3] == 0) return 0; for (int i = 0; i < 3; i++) { double v = c[i] / c[3] * .5 + .5; std_(t, ia(g, t, 6 + i, 3 + i), i < 2 ? v * (i32)LD(vp + 8 + (u64)i * 4, 4) + (i32)LD(vp + (u64)i * 4, 4) : v); } return 1; }
static u64 u_UnProject(Guest *g, Thr *t) { double M[16], P[16]; float a[16], b[16], v[4], o[4]; u64 vp = ia(g, t, 5, 2); md(t, ia(g, t, 3, 0), M); md(t, ia(g, t, 4, 1), P); for (int i = 0; i < 16; i++) { a[i] = (float)P[i]; b[i] = (float)M[i]; } gl_mul(a, b); if (!gl_invert(a, b)) return 0; for (int i = 0; i < 3; i++) v[i] = (float)((i < 2 ? (D1(i, i) - (i32)LD(vp + (u64)i * 4, 4)) / (i32)LD(vp + 8 + (u64)i * 4, 4) : D1(i, i)) * 2 - 1); v[3] = 1; for (int i = 0; i < 4; i++) o[i] = b[i] * v[0] + b[4 + i] * v[1] + b[8 + i] * v[2] + b[12 + i]; if (o[3] == 0) return 0; for (int i = 0; i < 3; i++) std_(t, ia(g, t, 6 + i, 3 + i), o[i] / o[3]); return 1; }
static u64 u_ErrorString(Guest *g, Thr *t) { int e = (int)A(0); return g_dup(g, t, e == 0 ? "no error" : e == 0x500 ? "invalid enumerant" : e == 0x501 ? "invalid value" : e == 0x502 ? "invalid operation" : e == 0x503 ? "stack overflow" : e == 0x504 ? "stack underflow" : e == 0x505 ? "out of memory" : "unknown error"); }
static u64 u_Build2DMipmaps(Guest *g, Thr *t) {                              /* target, components, w, h, format, type, data */
    Gl *c = cur(g); int w = (int)A(2), h = (int)A(3), b = gl_base((int)A(1)), pw = 1, ph = 1; if (!c) return 0; if (w < 1 || h < 1 || w > 8192 || h > 8192 || !b) return 0x18A21;
    u32 *p = gl_unpack(c, w, h, (int)A(4), (int)A(5), A(6), 0); if (!p) return 0x18A20;
    while (pw < w && pw < GL_MAXDIM && pw * 3 / 2 <= w) pw *= 2; while (ph < h && ph < GL_MAXDIM && ph * 3 / 2 <= h) ph *= 2;
    for (int l = 0;; l++) {
        u32 *q = kmalloc((u32)(pw * ph + 5) * 4); if (!q) break; int v[5] = {(int)A(0), l, b, pw, ph}; memcpy(q, v, 20);
        for (int y = 0; y < ph; y++) for (int x = 0; x < pw; x++) { int x0 = (int)((i64)x * w / pw), x1 = (int)((i64)(x + 1) * w / pw), y0 = (int)((i64)y * h / ph), y1 = (int)((i64)(y + 1) * h / ph); if (x1 <= x0) x1 = x0 + 1; if (y1 <= y0) y1 = y0 + 1; u64 s[4] = {0, 0, 0, 0}; for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) for (int k = 0; k < 4; k++) s[k] += p[j * w + i] >> (k * 8) & 255; u64 n = (u64)((x1 - x0) * (y1 - y0)); q[5 + y * pw + x] = (u32)((s[0] + n / 2) / n | (s[1] + n / 2) / n << 8 | (s[2] + n / 2) / n << 16 | (s[3] + n / 2) / n << 24); }
        gl_do(c, OP_TEXIMG, q, pw * ph + 5); kfree(q); if (pw == 1 && ph == 1) break; if (pw > 1) pw /= 2; if (ph > 1) ph /= 2;
    }
    kfree(p); return 0;
}
/* quadrics: a small block in the program's memory holds style, normals, texture, orientation */
static u64 u_NewQuadric(Guest *g, Thr *t) { u64 q = g_alloc(g, 32); STO(q, 100012, 4); STO(q + 4, 100000, 4); STO(q + 8, 0, 4); STO(q + 12, 100020, 4); return q; }
static u64 u_DeleteQuadric(Guest *g, Thr *t) { g_mfree(g, A(0)); return 0; }
static u64 u_DrawStyle(Guest *g, Thr *t) { STO(A(0), A(1), 4); return 0; }
static u64 u_Normals(Guest *g, Thr *t) { STO(A(0) + 4, A(1), 4); return 0; }
static u64 u_QTexture(Guest *g, Thr *t) { STO(A(0) + 8, (u8)A(1), 4); return 0; }
static u64 u_Orient(Guest *g, Thr *t) { STO(A(0) + 12, A(1), 4); return 0; }
static void qv(Gl *c, int nk, int tk, float s, const double *n, const double *p, double u, double v) { float a[4]; if (nk != 100002) { for (int i = 0; i < 3; i++) a[i] = (float)n[i] * s; gl_do(c, OP_NORMAL, a, 3); } if (tk) { a[0] = (float)u; a[1] = (float)v; a[2] = 0; a[3] = 1; gl_do(c, OP_TEXC, a, 4); } a[0] = (float)p[0]; a[1] = (float)p[1]; a[2] = (float)p[2]; a[3] = 1; gl_do(c, OP_VERTEX, a, 4); }
static u64 surf_(Guest *g, Thr *t, int kind) {                               /* 0 sphere(r, slices, stacks), 1 cylinder(base, top, height, slices, stacks), 2 disk(inner, outer, slices, loops) */
    Gl *c = cur(g); u64 q = A(0); if (!c || !q) return 0; int nf = kind == 0 ? 1 : kind == 1 ? 3 : 2, sl = (int)ia(g, t, 1 + nf, 1), st = (int)ia(g, t, 2 + nf, 2), ds = (int)LD(q, 4), nk = (int)LD(q + 4, 4), tk = (int)LD(q + 8, 4); float sg = (int)LD(q + 12, 4) == 100021 ? -1 : 1; double r[3] = {0, 0, 0};
    for (int i = 0; i < nf; i++) r[i] = D1(1 + i, i);
    if (sl < 2 || st < 1 || sl > 1024 || st > 1024) return 0;
    double zn = kind == 1 && r[2] != 0 ? (r[0] - r[1]) / r[2] : 0, zl = km_sqrt(1 + zn * zn); int mode = ds == 100012 ? 8 : ds == 100010 ? 0 : 3;
    for (int j = 0; j < st; j++) {
        gl_do(c, OP_BEGIN, &mode, 1);
        for (int i = 0; i <= sl; i++) for (int k = 0; k < 2; k++) {
            double a = 6.283185307179586 * (i == sl ? 0 : i) / sl, v = (double)(j + (k ^ (kind == 2))) / st, n[3], p[3], cs = km_cos(a), sn = km_sin(a), uu = (double)i / sl;
            if (kind == 0) { double b = 3.141592653589793 * v, sb = km_sin(b), cb = km_cos(b); n[0] = -sn * sb; n[1] = cs * sb; n[2] = -cb; for (int e = 0; e < 3; e++) p[e] = n[e] * r[0]; }
            else if (kind == 1) { double R = r[0] + (r[1] - r[0]) * v; n[0] = sn / zl; n[1] = cs / zl; n[2] = zn / zl; p[0] = sn * R; p[1] = cs * R; p[2] = r[2] * v; }
            else { double R = r[0] + (r[1] - r[0]) * v; n[0] = n[1] = 0; n[2] = 1; p[0] = sn * R; p[1] = cs * R; p[2] = 0; if (r[1] != 0) { uu = p[0] / r[1] * .5 + .5; v = p[1] / r[1] * .5 + .5; } }
            qv(c, nk, tk, sg, n, p, uu, v);
        }
        gl_do(c, OP_FINISH, 0, 0);
    }
    return 0;
}
static u64 u_Sphere(Guest *g, Thr *t) { return surf_(g, t, 0); }
static u64 u_Cylinder(Guest *g, Thr *t) { return surf_(g, t, 1); }
static u64 u_Disk(Guest *g, Thr *t) { return surf_(g, t, 2); }

/* ---------------------------------------------------------------- Windows: contexts and showing the picture */
#define HGLRC(i) (0x60000ull + (u64)((i) + 1) * 4)
static int rc(Guest *g, u64 h) { int i = (int)((h - 0x60000) / 4) - 1; return g->gl && h > 0x60000 && i >= 0 && i < NCTX && S->c[i] ? i : -1; }
static int fit(Guest *g) { int cw, ch, x, y, w, h, n; Gl *c = cur(g); if (!c || !wu_area(g, S->win, &cw, &ch, &x, &y, &w, &h, &n)) return 0; return gl_size(c, w, h); }
static u64 l_CreateContext(Guest *g, Thr *t) { if (!gs(g) || wu_dc(g, A(0)) < 0) return werr(g, t, 6); for (int i = 0; i < NCTX; i++) if (!S->c[i]) { if (!(S->c[i] = gl_new(rdmem, g)) || !gl_size(S->c[i], 1, 1)) { gl_free(S->c[i]); S->c[i] = 0; return werr(g, t, 8); } S->c[i]->s.vp[2] = 0; gl2_new(S->c[i]); return HGLRC(i); } return werr(g, t, 8); }
static u64 l_CreateAttribs(Guest *g, Thr *t) { int ma = 1, mi = 0; for (u64 p = A(2); p; p += 8) { int k = (int)LD(p, 4), v = (int)LD(p + 4, 4); if (!k) break; if (k == 0x2091) ma = v; if (k == 0x2092) mi = v; } if (ma > 3 || (ma == 3 && mi > 3)) { klog("[%s] OpenGL: the program wants version %d.%d; there is 3.3", g->name, ma, mi); return werr(g, t, 0x2095); } return l_CreateContext(g, t); }
static u64 l_ChooseARB(Guest *g, Thr *t) { for (u64 p = A(1); p; p += 8) { int k = (int)LD(p, 4), v = (int)LD(p + 4, 4); if (!k) break; if ((k == 0x2041 || k == 0x2042) && v) { STO(A(5), 0, 4); return 1; } } if ((u32)A(3)) STO(A(4), 1, 4); STO(A(5), 1, 4); return 1; }      /* no samples: the only format fits */
static u64 l_PFAttr(Guest *g, Thr *t) { u32 n = (u32)A(3); for (u32 i = 0; i < n && i < 256; i++) { int k = (int)LD(A(4) + i * 4, 4), v = 0; switch (k) { case 0x2000: v = 1; break; case 0x2001: case 0x2010: case 0x2011: v = 1; break; case 0x2003: v = 0x2027; break; case 0x2013: v = 0x202B; break; case 0x2014: v = 32; break; case 0x2015: case 0x2017: case 0x2019: case 0x201B: v = 8; break; case 0x2022: v = 24; break; case 0x2023: v = 8; break; } STO(A(5) + i * 4, v, 4); } return 1; }
static u64 l_DeleteContext(Guest *g, Thr *t) { int i = rc(g, A(0)); if (i < 0) return werr(g, t, 6); if (S->cur == i) S->cur = -1; gl_free(S->c[i]); S->c[i] = 0; return 1; }
static u64 l_MakeCurrent(Guest *g, Thr *t) {
    int i = rc(g, A(1)), w = wu_dc(g, A(0)); if (!A(1)) { if (g->gl) S->cur = -1; return 1; }
    if (i < 0 || w < 0) return werr(g, t, 6);
    S->cur = i; S->win = w; Gl *c = S->c[i]; int first = !c->s.vp[2];
    if (!fit(g)) { S->cur = -1; return werr(g, t, 8); }
    if (first) { int v[4] = {0, 0, c->w, c->h}; memcpy(c->s.vp, v, 16); memcpy(c->s.sc, v, 16); }
    return 1;
}
static u64 l_GetCurrentContext(Guest *g, Thr *t) { (void)t; return cur(g) ? HGLRC(S->cur) : 0; }
static u64 l_GetCurrentDC(Guest *g, Thr *t) { (void)t; for (u64 i = 0; cur(g) && i < 48; i++) if (wu_dc(g, 0x40000 + i * 4) == S->win) return 0x40000 + i * 4; return 0; }
static u64 l_SwapBuffers(Guest *g, Thr *t) {
    if (!t->b0) {
        Gl *c = cur(g); int cw, ch, x, y, w, h, n; u32 *p; if (!c || wu_dc(g, A(0)) != S->win || !(p = wu_area(g, S->win, &cw, &ch, &x, &y, &w, &h, &n))) return 0;
        for (int j = 0; j < h && j < c->h; j++) { int Y = y + j, a = x < 0 ? -x : 0, b = c->w < w ? c->w : w; if (Y < 0 || Y >= ch) continue; if (x + b > cw) b = cw - x; if (b > a) memcpy32(p + Y * cw + x + a, c->col + j * c->w + a, b - a); }
        gw_present(g, n); fit(g);
        u64 now = g_ms(); S->due = S->due + 16 * (u64)S->iv > now ? S->due + 16 * (u64)S->iv : now;
    }
    if (S->iv && g_ms() < S->due) return block(t);
    t->act = ACT_RET; return 1;
}
static u64 l_SwapInterval(Guest *g, Thr *t) { if (!gs(g)) return 0; S->iv = (int)A(0) < 0 ? 0 : (int)A(0) > 10 ? 10 : (int)A(0); return 1; }
static u64 l_GetSwapInterval(Guest *g, Thr *t) { (void)t; return gs(g) ? (u32)S->iv : 0; }
static u64 l_ExtString(Guest *g, Thr *t) { return str(g, t, 4, "WGL_EXT_swap_control WGL_EXT_extensions_string WGL_ARB_extensions_string WGL_ARB_create_context WGL_ARB_create_context_profile WGL_ARB_pixel_format"); }
static u64 l_GetProc(Guest *g, Thr *t) { char b[128]; g_s(g, t, A(0), b, 128); if (!g_sym(gl_syms, b) && !g_sym(gl2_syms, b) && !g_sym(wgl_syms, b)) return werr(g, t, 127); return win_fn(g, b); }
static u64 l_ChoosePF(Guest *g, Thr *t) { return wu_dc(g, A(0)) >= 0; }
static u64 l_SetPF(Guest *g, Thr *t) { int w = wu_dc(g, A(0)); if (w < 0 || !gs(g)) return werr(g, t, 6); if ((int)A(1) != 1) return werr(g, t, 2000); S->pf[w & 255] = 1; return 1; }
static u64 l_GetPF(Guest *g, Thr *t) { int w = wu_dc(g, A(0)); (void)t; return w >= 0 && g->gl && S->pf[w & 255]; }
static u64 l_DescribePF(Guest *g, Thr *t) {                                  /* the only one: 32-bit colour, 24 depth, 8 stencil, two pictures */
    u64 p = A(3); u32 n = (u32)A(2); if (!p) return 1; u8 d[40] = {40, 0, 1, 0, 0x25, 0, 0, 0, 0, 32, 8, 16, 8, 8, 8, 0, 8, 24, 0, 0, 0, 0, 0, 24, 8}; if ((int)A(1) != 1) return 0;
    sp_put(&g->sp, p, d, n < 40 ? n : 40); return 1;
}
static u64 l_FontBitmaps(Guest *g, Thr *t) {                                 /* dc, first, count, base: one list for each letter */
    Gl *c = cur(g); int f = (int)A(1), n = (int)A(2), b = (int)A(3); if (!c || n < 0 || n > 65536) return 0;
    for (int i = 0; i < n; i++) { u8 r[16]; int ch = (f + i) & 255; for (int y = 0; y < 16; y++) r[y] = FONT[ch * 16 + 15 - y]; float o[4] = {0, 4, 8, 0}; gl_newlist(c, b + i, 0x1300); if (!c->lcur) return 0; bitmap(c, 8, 16, o, r); gl_endlist(c); }
    return 1;
}
static u64 l_ShareLists(Guest *g, Thr *t) { return werr(g, t, 170); }

/* ---------------------------------------------------------------- the lists of names */
#define N3(nm, ...) {"gl" #nm, g_##nm},
#define N4(nm, ...) {"gl" #nm "f", g_##nm##f}, {"gl" #nm "i", g_##nm##i}, {"gl" #nm "fv", g_##nm##fv}, {"gl" #nm "iv", g_##nm##iv},
#define E(n) {"gl" #n, g_##n}
#define X2(n, x) {"gl" #n, g_##n}, {"gl" #n x, g_##n}
#define Z(n) {"gl" #n, g_none}
const Sym gl_syms[] = {
    ALLV(N3) ALLI(N3) ALLF(N3) ALLP(N4) E(TexGend), E(TexGendv), {"glBlendFuncSeparateEXT", g_BlendFuncSeparate}, {"glBlendEquationEXT", g_BlendEquation}, {"glBlendColorEXT", g_BlendColor},
    E(BlendFunc), E(DepthMask), E(ColorMask), E(LineStipple), E(Recti), E(AlphaFunc), E(Enable), E(Disable), E(IsEnabled), E(EnableClientState), E(DisableClientState), E(VertexPointer), E(NormalPointer), E(ColorPointer), E(TexCoordPointer), E(InterleavedArrays), E(DrawArrays), E(DrawElements), X2(DrawRangeElements, "EXT"), E(ArrayElement),
    E(LoadMatrixf), E(LoadMatrixd), E(MultMatrixf), E(MultMatrixd), E(Rotatef), E(Rotated), E(Translatef), E(Translated), E(Scalef), E(Scaled), E(Frustum), E(Ortho), E(ClipPlane),
    E(GenTextures), E(DeleteTextures), E(IsTexture), E(TexImage2D), E(TexImage1D), E(TexSubImage2D), E(TexSubImage1D), E(CopyTexImage2D), E(CopyTexSubImage2D), E(DrawPixels), E(Bitmap), E(PixelStorei), E(PixelStoref), E(ReadPixels), E(GetTexImage), E(GetTexLevelParameteriv),
    X2(GenBuffers, "ARB"), X2(DeleteBuffers, "ARB"), X2(BindBuffer, "ARB"), X2(BufferData, "ARB"), X2(BufferSubData, "ARB"), E(NewList), E(EndList), E(GenLists), E(DeleteLists), E(IsList), E(CallList), E(CallLists), E(GetError), E(GetString), E(GetBooleanv), E(GetIntegerv), E(GetFloatv), E(GetDoublev),
    Z(Flush), Z(Finish), Z(Hint), E(DrawBuffer), E(ReadBuffer), Z(EdgeFlag), Z(EdgeFlagv), Z(PolygonStipple), Z(PixelTransferf), Z(PixelTransferi), Z(PixelZoom), Z(PushClientAttrib), Z(PopClientAttrib), Z(ClearIndex), Z(ClearAccum), Z(LogicOp), Z(PrioritizeTextures), Z(RenderMode), Z(InitNames), Z(PushName), Z(PopName), Z(LoadName), Z(SelectBuffer), {"glAreTexturesResident", g_yes},
    {"gluPerspective", u_Perspective}, {"gluOrtho2D", u_Ortho2D}, {"gluLookAt", u_LookAt}, {"gluProject", u_Project}, {"gluUnProject", u_UnProject}, {"gluErrorString", u_ErrorString}, {"gluBuild2DMipmaps", u_Build2DMipmaps},
    {"gluNewQuadric", u_NewQuadric}, {"gluDeleteQuadric", u_DeleteQuadric}, {"gluQuadricDrawStyle", u_DrawStyle}, {"gluQuadricNormals", u_Normals}, {"gluQuadricTexture", u_QTexture}, {"gluQuadricOrientation", u_Orient}, {"gluQuadricCallback", g_none}, {"gluSphere", u_Sphere}, {"gluCylinder", u_Cylinder}, {"gluDisk", u_Disk}, {0, 0}
};
const Sym wgl_syms[] = {
    {"wglCreateContext", l_CreateContext}, {"wglDeleteContext", l_DeleteContext}, {"wglMakeCurrent", l_MakeCurrent}, {"wglGetCurrentContext", l_GetCurrentContext}, {"wglGetCurrentDC", l_GetCurrentDC}, {"wglGetProcAddress", l_GetProc}, {"wglShareLists", l_ShareLists}, {"wglUseFontBitmapsA", l_FontBitmaps}, {"wglUseFontBitmapsW", l_FontBitmaps}, {"wglUseFontOutlinesA", g_none}, {"wglUseFontOutlinesW", g_none},
    {"wglCreateContextAttribsARB", l_CreateAttribs}, {"wglChoosePixelFormatARB", l_ChooseARB}, {"wglGetPixelFormatAttribivARB", l_PFAttr}, {"wglSwapIntervalEXT", l_SwapInterval}, {"wglGetSwapIntervalEXT", l_GetSwapInterval}, {"wglGetExtensionsStringEXT", l_ExtString}, {"wglGetExtensionsStringARB", l_ExtString}, {"SwapBuffers", l_SwapBuffers}, {"wglSwapBuffers", l_SwapBuffers}, {"ChoosePixelFormat", l_ChoosePF}, {"wglChoosePixelFormat", l_ChoosePF}, {"SetPixelFormat", l_SetPF}, {"wglSetPixelFormat", l_SetPF}, {"GetPixelFormat", l_GetPF}, {"wglGetPixelFormat", l_GetPF}, {"DescribePixelFormat", l_DescribePF}, {"wglDescribePixelFormat", l_DescribePF}, {0, 0}
};
