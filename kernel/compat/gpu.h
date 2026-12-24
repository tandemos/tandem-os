/* Tandem OS compat - the shared 3D engine: what a graphics chip would do, done by the processor. gpu.c runs shaders and turns triangles into
 * pixels, spirv.c and slang.c turn shaders into its instructions (SPIR-V for Vulkan; GLSL for OpenGL and MSL for Metal), and glapi2.c, vulkan.c and metal.c
 * connect programs to it. The engine knows nothing about programs: every place a shader can reach is checked against its size. */
#pragma once
#include "../os.h"
typedef int i32;
typedef short i16;
typedef float v4f __attribute__((vector_size(16)));
typedef i32 v4i __attribute__((vector_size(16)));
typedef u32 v4u __attribute__((vector_size(16)));
typedef union { v4f f; v4i i; v4u u; float F[4]; i32 I[4]; u32 U[4]; } Rg;      /* one number for each of the four pixels (or corners) worked on together */

/* ---- shader instructions. n parts at a time: d, a, b, c are registers; sa, sb, sc: 0 = the same register for every part */
enum { G_END, G_BR, G_BZ, G_BNZ, G_KILL, G_MOV, G_FADD, G_FSUB, G_FMUL, G_FDIV, G_MAD, G_FNEG, G_FABS, G_FSIGN, G_FMIN, G_FMAX, G_FLOOR, G_CEIL, G_TRUNC, G_RINT, G_FRACT, G_FMOD, G_FREM, G_SQRT, G_RSQ,
       G_SIN, G_COS, G_TAN, G_ASIN, G_ACOS, G_ATAN, G_ATAN2, G_SINH, G_COSH, G_TANH, G_ASINH, G_ACOSH, G_ATANH, G_EXP2, G_LOG2, G_POW, G_IADD, G_ISUB, G_IMUL, G_SDIV, G_UDIV, G_SREM, G_SMOD, G_UREM, G_INEG, G_IABS, G_ISIGN, G_SMIN, G_SMAX, G_UMIN, G_UMAX,
       G_AND, G_OR, G_XOR, G_NOT, G_SHL, G_SHR, G_SAR, G_POPC, G_BREV, G_CTZ, G_CLZ, G_MULHU, G_MULHS, G_FEQ, G_FNE, G_FLT, G_FLE, G_IEQ, G_INE, G_SLT, G_SLE, G_ULT, G_ULE, G_ISNAN, G_ISINF, G_SEL, G_F2I, G_F2U, G_I2F, G_U2F,
       G_DOT, G_ANY, G_ALL, G_DDX, G_DDY, G_FWIDTH, G_LDX, G_STX, G_LDB, G_STB, G_ATOM, G_BLEN, G_TEX, G_TXSIZE, G_TXSTORE, G_MINV, G_MDET, G_PACK, G_UNPACK, G_F16TO32, G_F32TO16, G_NOPS };
typedef struct { u8 op, n, sa, sb, sc, x; u16 k; u32 d, a, b, c; } Gi;
/* LDX d, [a + reg b], c = how many registers are allowed. LDB d, buffer k at reg b + a bytes (x: 0 u32, 1 u8, 2 i8, 3 u16, 4 i16, 5 half). STB buffer k at reg b + a <- c.
 * ATOM d, buffer k at reg b + a, value c, compare value c + 1 (x: 0 add 1 smin 2 smax 3 umin 4 umax 5 and 6 or 7 xor 8 swap 9 compare-swap 10 sub). TEX: k = entry in the sample table */
enum { GT_SAMPLE, GT_BIAS, GT_LOD, GT_GRAD, GT_FETCH, GT_GATHER };
typedef struct { u8 kind, dim, arr, cmp, comp, proj, uintcoord; i16 tex, smp; u32 lod, ref; i32 off; u32 grad; } Gts;     /* dim 1, 2, 3, or 4 = cube; off: register with offsets or -1; tex, smp: slot */
typedef struct { u32 reg, v; } Gk;
enum { BI_NONE, BI_POS, BI_PSIZE, BI_VID, BI_IID, BI_FCOORD, BI_FRONT, BI_PCOORD, BI_FDEPTH, BI_GID, BI_LID, BI_WGID, BI_LIDX, BI_NWG, BI_BVID, BI_BIID, BI_DRAW, BI_SMASK, BI_LAYER, BI_CLIP, BI_WGSIZE, BI_GSIZE, BI_SAMPLE };
typedef struct { char name[44]; i16 loc; u8 n, bi, flat, base; u32 reg; } Gio;                          /* base: 0 decimal, 1 int, 2 uint */
enum { GR_UBO, GR_SSBO, GR_PUSH, GR_TEX, GR_SMP, GR_IMG };
typedef struct { char name[44]; u8 kind, dim, arr, shadow, base; i16 set, bind; int slot, count; u32 size; } Gres;             /* slot: number the instructions use; count: how many in a row */
typedef struct { char name[60]; u8 base, r, c, tex; u16 res; int off, count, stride, mstride; } Guni;     /* a named value inside a buffer, for glGetUniformLocation */
typedef struct { u8 min, mag, mip, ws, wt, wr, cmp, func; float lod0, lod1, bias, border[4]; } GpSmp;          /* min, mag: 1 = smooth; mip: 0 none 1 nearest 2 smooth; wrap: 0 repeat 1 mirror 2 clamp 3 border 4 mirror once */
#define GP_IO 48
#define GP_RES 48
#define GP_SLOTS 96                                              /* buffers; textures; samplers a shader can use */
typedef struct GpSh {
    Gi *code; int n, cap; u32 nreg; Gk *k; int nk, ck; Gts *ts; int nts;
    Gio in[GP_IO], out[GP_IO]; int nin, nout; Gres res[GP_RES]; int nres; Guni *uni; int nuni;
    int nbuf, ntex, nsmp, local[3], kill, fdepth, early, writes, stage, nfix;                                    /* stage: 0 vertex, 1 fragment, 2 compute; writes: stores into buffers or pictures */
    GpSmp fix[8]; char err[256];                                 /* fix: samplers written in the shader itself; they use the last 8 sampler slots */
} GpSh;
#define GP_FIX (GP_SLOTS - 8)
void gpsh_free(GpSh *s);

/* ---- pictures and samplers */
enum { GF_NONE, GF_RGBA8, GF_BGRA8, GF_RGBA8S, GF_BGRA8S, GF_R8, GF_RG8, GF_R16F, GF_RG16F, GF_RGBA16F, GF_R32F, GF_RG32F, GF_RGBA32F, GF_D32F, GF_S8, GF_RGB10A2, GF_RG11B10F, GF_R16, GF_RG16, GF_RGBA16, GF_RGBA8N,
       GF_R8UI, GF_RGBA8UI, GF_R16UI, GF_R32UI, GF_RG32UI, GF_RGBA32UI, GF_R32I, GF_RG32I, GF_RGBA32I, GF_RGB32F, GF_BC1, GF_BC2, GF_BC3, GF_BC4, GF_BC5, GF_COUNT };
int gf_size(int f);                                              /* bytes a pixel; 0 for the packed formats, which come in blocks of 4 x 4 */
int gf_block(int f);
int gf_int(int f);
typedef struct { int fmt, w, h, d, layers, levels; u8 dim, sw[4], used; u8 *px; u32 off[15], bytes; } GpTex;      /* a level holds all its layers (or depth slices) after each other; sw: 0 as is, 1 zero, 2 one, 3.. r g b a */
int gt_make(GpTex *t, int fmt, int w, int h, int d, int layers, int levels);                              /* zeroed memory of its own; 0 = no memory */
void gt_drop(GpTex *t);
static inline int gt_w(const GpTex *t, int l) { int v = t->w >> l; return v ? v : 1; }
static inline int gt_h(const GpTex *t, int l) { int v = t->h >> l; return v ? v : 1; }
static inline int gt_d(const GpTex *t, int l) { int v = t->d >> l; return v ? v : 1; }
u32 gt_pitch(const GpTex *t, int l);                             /* bytes from one row (of blocks) to the next */
u32 gt_slice(const GpTex *t, int l);
u8 *gt_at(const GpTex *t, int l, int layer);                     /* the first byte of a level's layer */
void gf_load(int f, const u8 *p, Rg *o4, int lane);              /* one pixel, as decimals (or whole numbers) */
void gf_store(int f, u8 *p, const float *c);                     /* bits of whole numbers for the integer formats */
void gt_mips(GpTex *t);                                          /* fill levels 1.. from level 0 */
enum { GC_NEVER, GC_LESS, GC_EQUAL, GC_LEQUAL, GC_GREATER, GC_NOTEQUAL, GC_GEQUAL, GC_ALWAYS };                /* compare functions, numbered like all three systems do */

/* ---- drawing */
typedef struct { u8 *p; u64 n; } GpBuf;
typedef struct { GpBuf buf[GP_SLOTS]; const GpTex *tex[GP_SLOTS]; const GpSmp *smp[GP_SLOTS]; } GpBind;         /* pictures that are written to are in tex, too */
enum { GB_ZERO, GB_ONE, GB_SC, GB_1SC, GB_DC, GB_1DC, GB_SA, GB_1SA, GB_DA, GB_1DA, GB_CC, GB_1CC, GB_CA, GB_1CA, GB_SAT };
enum { GBO_ADD, GBO_SUB, GBO_RSUB, GBO_MIN, GBO_MAX };
typedef struct { u8 on, sc, dc, oc, sa, da, oa, mask; } GpBlend;
typedef struct { u8 func, fail, zfail, pass; u32 ref, rmask, wmask; } GpSten;      /* what to do: 0 keep 1 zero 2 replace 3 up 4 down 5 invert 6 up, around 7 down, around */
enum { GP_POINTS, GP_LINES, GP_LSTRIP, GP_TRIS, GP_TSTRIP, GP_TFAN, GP_LLOOP };
typedef struct { u8 on, fmt, n, norm, isint; i16 loc; u32 off, stride; int step; u64 blen; const u8 *buf; float cur[4]; } GpAttr;      /* fmt: 0 float 1 u8 2 i8 3 u16 4 i16 5 u32 6 i32 7 half 8 double 9 2_10_10_10 unsigned 10 bgra8 11 2_10_10_10 signed; step: 0 each corner, n: every n copies; cur: used if there is no list */
typedef struct {
    GpSh *vs, *fs; GpBind *vb, *fb; GpAttr at[32]; int nat;
    int topo; const u8 *idx; int isz, restart; u64 ilen; int first, count, basev, ninst, basei;                                    /* isz: 0 no index list, else bytes of one */
    GpTex *col[8]; int ncol, layer[8], level[8]; GpTex *z, *st; int zlayer, zlevel, slayer;
    float vx, vy, vw, vh, z0, z1; int zneg;                              /* where -1..1 lands: x from vx to vx + vw, y from vy (y = -1 at vy) to vy + vh (may be negative); zneg: depth goes from -1 (OpenGL) */
    int sx0, sy0, sx1, sy1, cull, ccw, fcflip, pvlast, wire;             /* cull: 1 front 2 back; ccw: front faces go counter-clockwise as seen on the screen; fcflip: picture height, if gl_FragCoord counts from the bottom */
    int ztest, zwrite, zfunc; float bias, slope, biasclamp; int zclamp;
    int stest; GpSten sf, sb; GpBlend bl[8]; float bc[4], lw, ps;
    u64 end;                                                          /* plat_ns() at which to give up */
    u64 tris, pix;
} GpDraw;
int gp_draw(GpDraw *d, char *err);                              /* 0: not drawn, err says why (200 letters) */
int gp_compute(GpSh *s, GpBind *b, const u32 groups[3], const u32 base[3], u64 end, char *err);
void gp_clear(GpTex *t, int level, int layer, const float *c, int mask, int x0, int y0, int x1, int y1);            /* x1, y1 not included */

/* ---- for the shader compilers */
/* While compiling there are three kinds of registers, told apart by their number: passing ones from 1 (a compiler may lower s->nreg to use them again), lasting ones
 * from CG_LAST and constants from CG_CONST. cg_done puts them after each other. */
#define CG_LAST 0x20000000u
#define CG_CONST 0x40000000u
typedef struct { GpSh *s; int bad; u32 top, last; } Cg;
u32 cg_last(Cg *c, int n);
void cg_err(Cg *c, const char *f, ...);
u32 cg_reg(Cg *c, int n);
u32 cg_k(Cg *c, u32 bits);                                       /* the register that always holds this number */
u32 cg_kf(Cg *c, float f);
u32 cg_kn(Cg *c, const u32 *bits, int n);                        /* n in a row */
Gi *cg_op(Cg *c, int op, int n, u32 d, u32 a, u32 b, u32 cc);     /* every part has its own register; change sa.. afterwards for one number for all */
u32 cg_op1(Cg *c, int op, int n, u32 a);                         /* the same, into new registers */
u32 cg_op2(Cg *c, int op, int n, u32 a, u32 b);
u32 cg_op3(Cg *c, int op, int n, u32 a, u32 b, u32 cc);
int cg_ts(Cg *c, Gts t);
GpSh *cg_new(int stage);
int cg_done(Cg *c);                                              /* checks every jump and register; 1 = ok */
u32 cg_smooth(Cg *c, int n, u32 a, u32 b, u32 x);
u32 cg_dot(Cg *c, int n, u32 a, u32 b);
u32 cg_norm(Cg *c, int n, u32 a);
u32 cg_reflect(Cg *c, int n, u32 i, u32 nn);
u32 cg_refract(Cg *c, int n, u32 i, u32 nn, u32 eta);
u32 cg_cross(Cg *c, u32 a, u32 b);
u32 cg_matmul(Cg *c, u32 a, int ar, int ac, u32 b, int bc);       /* column after column; a vector is a matrix of one column (or row) */
u32 cg_transpose(Cg *c, u32 a, int r, int cc);

GpSh *spirv_compile(const u32 *w, int n, int stage, const char *entry, const u32 *spec, int nspec);     /* spec: id, bits, id, bits...; never 0: look at err */
enum { SL_GLSL, SL_MSL };
typedef struct { char name[60]; int stage; } SlFn;
GpSh *slang_compile(const char *src, int lang, int stage, const char *entry, const u32 *spec, int nspec);
int slang_list(const char *src, SlFn *f, int max, char *err);    /* the vertex, fragment and kernel functions of a Metal source */
