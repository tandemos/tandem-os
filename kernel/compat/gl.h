/* Tandem OS compat - OpenGL 1.1 (the fixed pipeline) and some extensions, drawn by the processor. gl.c is the engine and knows nothing about
 * programs or windows; glapi.c connects it to them. Written from the OpenGL specification. */
#pragma once
#include "../os.h"
#define GL_MAXTEX 1024
#define GL_LISTS 4096
#define GL_BUFS 1024
#define GL_MAXDIM 2048
#define VN 20                                            /* a vertex is 20 floats: clip position, eye position, colour, back colour, texture coordinates */
enum { V_CLIP = 0, V_EYE = 4, V_COL = 8, V_BACK = 12, V_TEX = 16 };
typedef struct { float amb[4], dif[4], spe[4], pos[4], dir[3], spot, cut, coscut, att[3]; } Light;
typedef struct { float amb[4], dif[4], spe[4], emi[4], shi; } Mat;
typedef struct { int w, h; u32 *p; } Lvl;
typedef struct { int used, base, minf, magf, ws, wt, gen; float border[4]; Lvl l[12]; u32 ver; } Tex;      /* ver: goes up with every change of the picture */
typedef struct { u8 *d; u32 n; } Buf;
typedef struct { int on, size, type, stride; u64 p; int buf; } Arr;
typedef struct { u32 *d; u32 n, cap; int used; } List;
enum { E_LIGHT0 = 0, E_LIGHTING = 8, E_DEPTH, E_BLEND, E_TEX1, E_TEX2, E_CULL, E_ALPHA, E_SCISSOR, E_STENCIL, E_FOG, E_NORMALIZE, E_COLMAT, E_OFFFILL, E_OFFLINE, E_OFFPOINT, E_GENS, E_GENT, E_GENR, E_GENQ, E_CLIP0, E_STIPPLE = E_CLIP0 + 6, E_RESCALE, E_OTHER, E_COUNT };
typedef struct {                                         /* everything glPushAttrib can keep */
    u64 en;
    float col[4], nrm[3], tex[4], rpos[4], rcol[4]; int rok;
    int vp[4], sc[4]; float dn, df;
    Light li[8]; Mat m[2]; float lma[4]; int two, local, cmface, cmmode, smooth;
    int dfunc, dmask, cmask[4]; float cclr[4], zclr; int sclr;
    int bsrc, bdst, bsrca, bdsta, beq; float bcol[4];
    int afunc; float aref;
    int cullf, frontf, pmode[2]; float offf, offu, lw, ps; int stip, stipf;
    int sfunc, sref, sfail, zfail, zpass; u32 smask, swmask;
    int fogm; float fogc[4], fogd, fogs, foge;
    int tex2d, tex1d, envm; float envc[4]; int genm[4]; float geno[4][4], gene[4][4];
    float clipp[6][4];
    int mmode;
    struct { int minf, magf, ws, wt, gen; float border[4]; } tp[2];      /* only filled in by glPushAttrib: settings of the two textures in use */
    u32 pushed;
} St;
typedef struct Gl {
    int w, h, err; u32 *col; float *z; u8 *st;
    St s; St *stk[16]; int nstk;
    float mv[32][16], pr[8][16], tm[8][16]; int nmv, npr, ntm;
    float mvp[16], nm[9]; int dirty;                     /* 1: matrices changed */
    int prim, nv, cnt; float v[72][VN], first[VN];
    Tex tex[GL_MAXTEX]; Buf buf[GL_BUFS]; List ls[GL_LISTS];
    int lbase, lcur, lmode, depth, abuf, ebuf;
    Arr av, an, ac, at;
    int ualign, urow, uskipr, uskipp, palign, prow;
    int (*rd)(void *u, u64 a, void *b, u32 n); void *u;  /* read the program's memory; 1 = ok */
    u64 tris, pix; u32 stipc; void *x; int (*hook)(struct Gl *, int op, const int *i, int n);      /* the newer parts (glapi2.c): may take over a command; 1 = done */
    int refused, left;         /* left: commands one call may still run, so lists that call each other can't go on for ever */
} Gl;
enum { OP_END, OP_BEGIN, OP_FINISH, OP_VERTEX, OP_COLOR, OP_NORMAL, OP_TEXC, OP_ENABLE, OP_DISABLE, OP_MMODE, OP_LOADID, OP_LOADM, OP_MULTM, OP_PUSHM, OP_POPM, OP_CLEAR, OP_CLEARC, OP_CLEARZ, OP_CLEARS,
       OP_VIEWPORT, OP_SCISSOR, OP_DRANGE, OP_DFUNC, OP_DMASK, OP_CMASK, OP_BFUNC, OP_BEQ, OP_BCOL, OP_AFUNC, OP_CULLF, OP_FRONTF, OP_PMODE, OP_OFFSET, OP_LWIDTH, OP_PSIZE, OP_STIPPLE, OP_SHADE, OP_SFUNC, OP_SOP, OP_SMASK,
       OP_LIGHT, OP_LMODEL, OP_MATERIAL, OP_COLMAT, OP_FOG, OP_BINDTEX, OP_TEXPAR, OP_TEXENV, OP_TEXGEN, OP_TEXIMG, OP_TEXSUB, OP_CALL, OP_LBASE, OP_PUSHA, OP_POPA, OP_RPOS, OP_BITMAP, OP_DRAWPIX, OP_CLIPP, OP_COPYTEX, OP_COPYSUB, OP_RECT };
Gl *gl_cur(void *guest);                                 /* glapi.c: the context in use, or 0 */
void gl2_new(Gl *c); void gl2_free(Gl *c);               /* glapi2.c: shaders and everything after OpenGL 1.5. The int ones say 1 if they took over */
int *gl2_buf(Gl *c, int target); void gl2_deltex(Gl *c, int i); void gl2_delbuf(Gl *c, int i); void gl2_drawbuf(Gl *c, int v); void gl2_readbuf(Gl *c, int v);
int gl2_teximage(Gl *c, int target, int lv, int ifmt, int w, int h, int fmt, int ty, u64 p); int gl2_texsub(Gl *c, int target, int lv, int x, int y, int w, int h, int fmt, int ty, u64 p);
int gl2_draw(Gl *c, int mode, int first, int count, int type, u64 idx, int elements, int inst, int basev, int basei);
int gl2_cap(Gl *c, int e, int on); int gl2_get(Gl *c, int pn, double *o); const char *gl2_ext(void);
Gl *gl_new(int (*rd)(void *, u64, void *, u32), void *u);
void gl_free(Gl *c);
int gl_size(Gl *c, int w, int h);                        /* the picture's size; 0 if there's no memory */
void gl_err(Gl *c, int e);
void gl_do(Gl *c, int op, const void *a, int n);         /* run a command now, or put it in the open display list; n is in 4-byte units */
void gl_draw(Gl *c, int mode, int first, int count, int type, u64 idx, int elements);
int gl_gen(Gl *c, int what, int n);                      /* what: 0 textures, 1 buffers, 2 lists; the first of n free names in a row, or 0 */
void gl_del(Gl *c, int what, int name);
void gl_newlist(Gl *c, int n, int mode);
void gl_endlist(Gl *c);
int gl_base(int ifmt);
u32 *gl_unpack(Gl *c, int w, int h, int fmt, int type, u64 p, int room);   /* the program's picture as 0xAARRGGBB with `room` words in front; kfree it */
int gl_pack(Gl *c, int fmt, int type, const u32 *s, int w, u8 *d);         /* one row the other way; bytes written, or 0 */
int gl_typesz(int type);
void gl_ident(float *m); void gl_mul(float *a, const float *b);            /* a = a * b */
int gl_invert(const float *m, float *o);
float *gl_top(Gl *c);
void gl_rotm(float *m, float a, float x, float y, float z);
