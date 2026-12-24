/* Tandem OS - software OpenGL ES 2 driver. See glsw.h. */
#include "glsw.h"

/* GL enums we use */
#define GL_DEPTH_BUFFER_BIT 0x100
#define GL_STENCIL_BUFFER_BIT 0x400
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_POINTS 0
#define GL_LINES 1
#define GL_LINE_LOOP 2
#define GL_LINE_STRIP 3
#define GL_TRIANGLES 4
#define GL_TRIANGLE_STRIP 5
#define GL_TRIANGLE_FAN 6
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_BYTE 0x1400
#define GL_UNSIGNED_BYTE 0x1401
#define GL_SHORT 0x1402
#define GL_UNSIGNED_SHORT 0x1403
#define GL_INT 0x1404
#define GL_UNSIGNED_INT 0x1405
#define GL_FLOAT 0x1406
#define GL_HALF_FLOAT 0x140B
#define GL_HALF_FLOAT_OES 0x8D61
#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_CULL_FACE 0x0B44
#define GL_SCISSOR_TEST 0x0C11
#define GL_STENCIL_TEST 0x0B90
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_FRONT_AND_BACK 0x0408
#define GL_CW 0x0900
#define GL_CCW 0x0901
#define GL_NEVER 0x0200
#define GL_LESS 0x0201
#define GL_EQUAL 0x0202
#define GL_LEQUAL 0x0203
#define GL_GREATER 0x0204
#define GL_NOTEQUAL 0x0205
#define GL_GEQUAL 0x0206
#define GL_ALWAYS 0x0207
#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307
#define GL_SRC_ALPHA_SATURATE 0x0308
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800A
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_MIN 0x8007
#define GL_MAX 0x8008
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_MIRRORED_REPEAT 0x8370
#define GL_ALPHA 0x1906
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_LUMINANCE 0x1909
#define GL_LUMINANCE_ALPHA 0x190A
#define GL_RED 0x1903
#define GL_R8 0x8229
#define GL_DEPTH_COMPONENT 0x1902
#define GL_DEPTH_COMPONENT16 0x81A5
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_DEPTH_COMPONENT32 0x81A7
#define GL_DEPTH_COMPONENT32F 0x8CAC
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_DEPTH_STENCIL 0x84F9
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9

#define MAXATTR 16
#define MAXUNITS 16
#define MAXVARY 64

typedef struct { u8 *data; u32 size; } Buffer;
typedef struct { int w, h; u8 *px; float *depth; u32 fmt; int minf, magf, wraps, wrapt; } Texture;  /* px: RGBA8 */
typedef struct { int w, h; u32 fmt; u8 *px; float *depth; } Renderbuffer;
typedef struct { u32 color_tex, color_rb, depth_tex, depth_rb; } Framebuffer;
typedef struct { int on, size, norm, stride, integer; u32 type, off, buf, div; } Attr;
typedef struct { Attr a[MAXATTR]; u32 ebuf; } Vao;
typedef struct { int type; char *src; GShader *sh; } Shader;
typedef struct { char name[48]; int vs, fs; u16 comps, arr; u8 sampler; } Uniform;   /* vs/fs: slot or -1 */
typedef struct {
    u32 vs_id, fs_id;
    GShader *vs, *fs;
    int linked; char log[256];
    float *vtpl, *ftpl;                 /* uniform values, copied into every run */
    int nattr; u32 attr_slot[MAXATTR]; u8 attr_size[MAXATTR]; char attr_name[MAXATTR][48];
    int nvary; u32 vary_vs[MAXVARY], vary_fs[MAXVARY]; u8 vary_n[MAXVARY];
    int nfloats;                        /* varyings, in floats */
    Uniform uni[64]; int nuni;
    int fast_uv, fast_color;            /* where the fast fragment shader's inputs are among the varyings (-1: none) */
} Program;

typedef struct { u8 used; void *p; } Obj;
#define MAXOBJ 4096

struct GLCtx {
    Obj objs[GLO_KINDS][MAXOBJ];
    /* the window's own framebuffer */
    int w, h; u8 *px; float *depth;
    /* state */
    float clear[4], cleardepth;
    int mask[4], depthmask;
    int vx, vy, vw, vh, sx, sy, sw, sh;
    int depthtest, blend, cull, scissor;
    u32 depthfunc, frontface, cullface;
    u32 bsrgb, bdrgb, bsa, bda, beqrgb, beqa;
    u32 arraybuf, vao, fb_draw, fb_read, rb, prog;
    u32 unit, tex[MAXUNITS];
    Vao defvao;
};

static void *getobj(GLCtx *g, int k, u32 id) { return id && id < MAXOBJ && g->objs[k][id].used ? g->objs[k][id].p : 0; }

GLCtx *glsw_new(int w, int h) {
    GLCtx *g = kmalloc(sizeof(GLCtx));
    if (!g) return 0;
    memset(g, 0, sizeof *g);
    g->mask[0] = g->mask[1] = g->mask[2] = g->mask[3] = 1; g->depthmask = 1;
    g->cleardepth = 1; g->depthfunc = GL_LESS; g->frontface = GL_CCW; g->cullface = GL_BACK;
    g->bsrgb = g->bsa = GL_ONE; g->bdrgb = g->bda = GL_ZERO; g->beqrgb = g->beqa = GL_FUNC_ADD;
    glsw_resize(g, w, h);
    return g;
}
void glsw_resize(GLCtx *g, int w, int h) {
    if (w < 1) w = 1; if (h < 1) h = 1;
    if (w > GLSW_MAXDIM) w = GLSW_MAXDIM; if (h > GLSW_MAXDIM) h = GLSW_MAXDIM;
    kfree(g->px); kfree(g->depth);
    g->w = w; g->h = h;
    g->px = kmalloc(w * h * 4); g->depth = kmalloc(w * h * 4);
    if (!g->px || !g->depth) { kfree(g->px); kfree(g->depth); g->px = 0; g->depth = 0; g->w = g->h = 0; return; }
    memset(g->px, 0, w * h * 4);
    for (int i = 0; i < w * h; i++) g->depth[i] = 1;
    g->vx = g->vy = 0; g->vw = w; g->vh = h;
    g->sx = g->sy = 0; g->sw = w; g->sh = h;
}
void glsw_free(GLCtx *g) {
    if (!g) return;
    for (int k = 0; k < GLO_KINDS; k++) for (u32 i = 1; i < MAXOBJ; i++) if (g->objs[k][i].used) gl_Delete(g, k, i);
    kfree(g->px); kfree(g->depth); kfree(g);
}
int glsw_width(GLCtx *g) { return g->w; }
int glsw_height(GLCtx *g) { return g->h; }

void glsw_present(GLCtx *g, u32 *out, int w, int h) {
    for (int y = 0; y < h; y++) {
        int sy = g->h - 1 - (int)((long long)y * g->h / h);
        const u8 *row = g->px + sy * g->w * 4;
        if (w == g->w) { const u32 *in = (const u32 *)row; u32 *o = out + y * w; for (int x = 0; x < w; x++) { u32 v = in[x]; o[x] = (v & 255) << 16 | (v & 0xFF00) | (v >> 16 & 255); } continue; }
        for (int x = 0; x < w; x++) {
            const u8 *p = row + (int)((long long)x * g->w / w) * 4;
            out[y * w + x] = (u32)p[0] << 16 | (u32)p[1] << 8 | p[2];
        }
    }
}

/* ---------------- objects ---------------- */

u32 gl_Gen(GLCtx *g, int kind) {
    for (u32 i = 1; i < MAXOBJ; i++) if (!g->objs[kind][i].used) {
        u32 sz = kind == GLO_BUFFER ? sizeof(Buffer) : kind == GLO_TEXTURE ? sizeof(Texture) : kind == GLO_FRAMEBUFFER ? sizeof(Framebuffer)
            : kind == GLO_RENDERBUFFER ? sizeof(Renderbuffer) : kind == GLO_VAO ? sizeof(Vao) : kind == GLO_SHADER ? sizeof(Shader)
            : kind == GLO_PROGRAM ? sizeof(Program) : 8;
        void *p = kmalloc(sz);
        if (!p) return 0;
        memset(p, 0, sz);
        if (kind == GLO_TEXTURE) { Texture *t = p; t->minf = t->magf = GL_LINEAR; t->wraps = t->wrapt = GL_REPEAT; }
        g->objs[kind][i].used = 1; g->objs[kind][i].p = p;
        return i;
    }
    return 0;
}

void gl_Delete(GLCtx *g, int kind, u32 id) {
    void *p = getobj(g, kind, id);
    if (!p) return;
    if (kind == GLO_BUFFER) kfree(((Buffer *)p)->data);
    if (kind == GLO_TEXTURE) { kfree(((Texture *)p)->px); kfree(((Texture *)p)->depth); }
    if (kind == GLO_RENDERBUFFER) { kfree(((Renderbuffer *)p)->px); kfree(((Renderbuffer *)p)->depth); }
    if (kind == GLO_SHADER) { kfree(((Shader *)p)->src); glsl_free(((Shader *)p)->sh); }
    if (kind == GLO_PROGRAM) { Program *pr = p; glsl_free(pr->vs); glsl_free(pr->fs); kfree(pr->vtpl); kfree(pr->ftpl); }
    kfree(p);
    g->objs[kind][id].used = 0; g->objs[kind][id].p = 0;
    if (kind == GLO_PROGRAM && g->prog == id) g->prog = 0;
}

/* ---------------- state ---------------- */

void gl_ClearColor(GLCtx *g, float r, float gg, float b, float a) { g->clear[0] = r; g->clear[1] = gg; g->clear[2] = b; g->clear[3] = a; }
void gl_ClearDepthf(GLCtx *g, float d) { g->cleardepth = d; }
void gl_ClearStencil(GLCtx *g, int s) { (void)g; (void)s; }
void gl_ColorMask(GLCtx *g, int r, int gg, int b, int a) { g->mask[0] = r; g->mask[1] = gg; g->mask[2] = b; g->mask[3] = a; }
void gl_Viewport(GLCtx *g, int x, int y, int w, int h) { g->vx = x; g->vy = y; g->vw = w; g->vh = h; }
void gl_Scissor(GLCtx *g, int x, int y, int w, int h) { g->sx = x; g->sy = y; g->sw = w; g->sh = h; }
void gl_Enable(GLCtx *g, u32 cap, int on) {
    if (cap == GL_DEPTH_TEST) g->depthtest = on;
    else if (cap == GL_BLEND) g->blend = on;
    else if (cap == GL_CULL_FACE) g->cull = on;
    else if (cap == GL_SCISSOR_TEST) g->scissor = on;
}
void gl_DepthFunc(GLCtx *g, u32 f) { g->depthfunc = f; }
void gl_DepthMask(GLCtx *g, int on) { g->depthmask = on; }
void gl_FrontFace(GLCtx *g, u32 m) { g->frontface = m; }
void gl_CullFace(GLCtx *g, u32 m) { g->cullface = m; }
void gl_BlendFuncSeparate(GLCtx *g, u32 srgb, u32 drgb, u32 sa, u32 da) { g->bsrgb = srgb; g->bdrgb = drgb; g->bsa = sa; g->bda = da; }
void gl_BlendEquationSeparate(GLCtx *g, u32 rgb, u32 a) { g->beqrgb = rgb; g->beqa = a; }

/* ---------------- render targets ---------------- */

typedef struct { int w, h; u8 *px; float *depth; } Target;

static Target target(GLCtx *g, u32 fbid) {
    Target t = {g->w, g->h, g->px, g->depth};
    Framebuffer *fb = getobj(g, GLO_FRAMEBUFFER, fbid);
    if (!fb) return t;
    t.px = 0; t.depth = 0;
    Texture *ct = getobj(g, GLO_TEXTURE, fb->color_tex);
    Renderbuffer *cr = getobj(g, GLO_RENDERBUFFER, fb->color_rb);
    if (ct) { t.w = ct->w; t.h = ct->h; t.px = ct->px; }
    else if (cr) { t.w = cr->w; t.h = cr->h; t.px = cr->px; }
    Texture *dt = getobj(g, GLO_TEXTURE, fb->depth_tex);
    Renderbuffer *dr = getobj(g, GLO_RENDERBUFFER, fb->depth_rb);
    if (dt) { t.depth = dt->depth; if (!t.px) { t.w = dt->w; t.h = dt->h; } else if (dt->w != t.w || dt->h != t.h) t.depth = 0; }      /* both must have the same size */
    else if (dr) { t.depth = dr->depth; if (!t.px) { t.w = dr->w; t.h = dr->h; } else if (dr->w != t.w || dr->h != t.h) t.depth = 0; }
    if (!t.px && !t.depth) t.w = t.h = 0;
    return t;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static u8 to8(float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return (u8)(v * 255 + 0.5f); }

void gl_Clear(GLCtx *g, u32 mask) {
    Target t = target(g, g->fb_draw);
    int x0 = 0, y0 = 0, x1 = t.w, y1 = t.h;
    if (g->scissor) { x0 = clampi(g->sx, 0, t.w); y0 = clampi(g->sy, 0, t.h); x1 = clampi(g->sx + g->sw, 0, t.w); y1 = clampi(g->sy + g->sh, 0, t.h); }
    if ((mask & GL_COLOR_BUFFER_BIT) && t.px) {
        u8 c[4] = {to8(g->clear[0]), to8(g->clear[1]), to8(g->clear[2]), to8(g->clear[3])};
        u32 whole; memcpy(&whole, c, 4);
        if (g->mask[0] && g->mask[1] && g->mask[2] && g->mask[3]) for (int y = y0; y < y1; y++) { u32 *o = (u32 *)t.px + y * t.w; for (int x = x0; x < x1; x++) o[x] = whole; }
        else for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            u8 *p = t.px + (y * t.w + x) * 4;
            for (int k = 0; k < 4; k++) if (g->mask[k]) p[k] = c[k];
        }
    }
    if ((mask & GL_DEPTH_BUFFER_BIT) && t.depth && g->depthmask)
        { float far = g->cleardepth; for (int y = y0; y < y1; y++) { float *o = t.depth + y * t.w; for (int x = x0; x < x1; x++) o[x] = far; } }
}

void gl_BindFramebuffer(GLCtx *g, u32 target_, u32 id) {
    if (target_ == GL_READ_FRAMEBUFFER) g->fb_read = id;
    else if (target_ == GL_DRAW_FRAMEBUFFER) g->fb_draw = id;
    else g->fb_draw = g->fb_read = id;
}
void gl_BindRenderbuffer(GLCtx *g, u32 id) { g->rb = id; }
static float *newdepth(int w, int h) { float *d = kmalloc((w ? w : 1) * (h ? h : 1) * 4); if (d) for (int i = 0; i < w * h; i++) d[i] = 1; return d; }
static int is_depth_fmt(u32 f) { return f == GL_DEPTH_COMPONENT || f == GL_DEPTH_COMPONENT16 || f == GL_DEPTH_COMPONENT24 || f == GL_DEPTH_COMPONENT32 || f == GL_DEPTH_COMPONENT32F || f == GL_DEPTH24_STENCIL8 || f == GL_DEPTH_STENCIL; }
void gl_RenderbufferStorage(GLCtx *g, u32 fmt, int w, int h) {
    Renderbuffer *r = getobj(g, GLO_RENDERBUFFER, g->rb);
    if (!r || w < 1 || h < 1 || w > GLSW_MAXDIM || h > GLSW_MAXDIM) return;
    kfree(r->px); kfree(r->depth); r->px = 0; r->depth = 0;
    r->w = w; r->h = h; r->fmt = fmt;
    if (is_depth_fmt(fmt)) r->depth = newdepth(w, h);
    else { r->px = kmalloc(w * h * 4); if (r->px) memset(r->px, 0, w * h * 4); }
    if (!r->px && !r->depth) r->w = r->h = 0;
}
void gl_FramebufferTexture2D(GLCtx *g, u32 attach, u32 tex) {
    Framebuffer *fb = getobj(g, GLO_FRAMEBUFFER, g->fb_draw);
    if (!fb) return;
    if (attach == GL_COLOR_ATTACHMENT0) { fb->color_tex = tex; fb->color_rb = 0; }
    else if (attach == GL_DEPTH_ATTACHMENT || attach == GL_DEPTH_STENCIL_ATTACHMENT) {
        fb->depth_tex = tex; fb->depth_rb = 0;
        Texture *t = getobj(g, GLO_TEXTURE, tex);
        if (t && !t->depth && t->w > 0) t->depth = newdepth(t->w, t->h);
    }
}
void gl_FramebufferRenderbuffer(GLCtx *g, u32 attach, u32 rb) {
    Framebuffer *fb = getobj(g, GLO_FRAMEBUFFER, g->fb_draw);
    if (!fb) return;
    if (attach == GL_COLOR_ATTACHMENT0) { fb->color_rb = rb; fb->color_tex = 0; }
    else if (attach == GL_DEPTH_ATTACHMENT || attach == GL_DEPTH_STENCIL_ATTACHMENT) { fb->depth_rb = rb; fb->depth_tex = 0; }
}
u32 gl_CheckFramebufferStatus(GLCtx *g) { (void)g; return GL_FRAMEBUFFER_COMPLETE; }

void gl_ReadPixels(GLCtx *g, int x, int y, int w, int h, u32 fmt, u32 type, void *out) {
    Target t = target(g, g->fb_read);
    u8 *o = out;
    int comps = fmt == GL_RGB ? 3 : 4;
    (void)type;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int sx = x + i, sy = y + j;
        u8 px[4] = {0, 0, 0, 255};
        if (t.px && sx >= 0 && sy >= 0 && sx < t.w && sy < t.h) memcpy(px, t.px + (sy * t.w + sx) * 4, 4);
        memcpy(o + (j * w + i) * comps, px, comps);
    }
}

void gl_BlitFramebuffer(GLCtx *g, int sx0, int sy0, int sx1, int sy1, int dx0, int dy0, int dx1, int dy1, u32 mask) {
    Target s = target(g, g->fb_read), d = target(g, g->fb_draw);
    if (!(mask & GL_COLOR_BUFFER_BIT) || !s.px || !d.px) return;
    int dw = dx1 - dx0, dh = dy1 - dy0;
    if (!dw || !dh) return;
    for (int y = 0; y < (dh < 0 ? -dh : dh); y++) for (int x = 0; x < (dw < 0 ? -dw : dw); x++) {
        int dx = dx0 + (dw < 0 ? -x - 1 : x), dy = dy0 + (dh < 0 ? -y - 1 : y);
        if (dx < 0 || dy < 0 || dx >= d.w || dy >= d.h) continue;
        int sx = sx0 + (int)((long long)x * (sx1 - sx0) / (dw < 0 ? -dw : dw));
        int sy = sy0 + (int)((long long)y * (sy1 - sy0) / (dh < 0 ? -dh : dh));
        if (sx < 0 || sy < 0 || sx >= s.w || sy >= s.h) continue;
        memcpy(d.px + (dy * d.w + dx) * 4, s.px + (sy * s.w + sx) * 4, 4);
    }
}

/* ---------------- buffers and vertex arrays ---------------- */

static Vao *curvao(GLCtx *g) { Vao *v = getobj(g, GLO_VAO, g->vao); return v ? v : &g->defvao; }

void gl_BindBuffer(GLCtx *g, u32 target_, u32 id) {
    if (target_ == GL_ELEMENT_ARRAY_BUFFER) curvao(g)->ebuf = id;
    else g->arraybuf = id;
}
static Buffer *bound(GLCtx *g, u32 target_) { return getobj(g, GLO_BUFFER, target_ == GL_ELEMENT_ARRAY_BUFFER ? curvao(g)->ebuf : g->arraybuf); }
void gl_BufferData(GLCtx *g, u32 target_, u32 size, const void *data) {
    Buffer *b = bound(g, target_);
    if (!b) return;
    if (b->size != size) { kfree(b->data); b->data = kmalloc(size ? size : 1); b->size = b->data ? size : 0; }
    if (!b->data) return;
    if (data) memcpy(b->data, data, size); else memset(b->data, 0, size);
}
void gl_BufferSubData(GLCtx *g, u32 target_, u32 off, u32 size, const void *data) {
    Buffer *b = bound(g, target_);
    if (!b || !data || (u64)off + size > b->size) return;
    memcpy(b->data + off, data, size);
}
void gl_BindVertexArray(GLCtx *g, u32 id) { g->vao = id; }
void gl_EnableVertexAttribArray(GLCtx *g, u32 i, int on) { if (i < MAXATTR) curvao(g)->a[i].on = on; }
void gl_VertexAttribPointer(GLCtx *g, u32 i, int size, u32 type, int norm, int stride, u32 off, int integer) {
    if (i >= MAXATTR) return;
    if (size < 1 || size > 4 || stride < 0) return;
    Attr *a = &curvao(g)->a[i];
    a->size = size; a->type = type; a->norm = norm; a->stride = stride; a->off = off; a->buf = g->arraybuf; a->integer = integer;
}
void gl_VertexAttribDivisor(GLCtx *g, u32 i, u32 div) { if (i < MAXATTR) curvao(g)->a[i].div = div; }

/* ---------------- textures ---------------- */

static Texture *curtex(GLCtx *g) { return getobj(g, GLO_TEXTURE, g->tex[g->unit]); }
void gl_ActiveTexture(GLCtx *g, u32 unit) { u32 u = unit - GL_TEXTURE0; if (u < MAXUNITS) g->unit = u; }
void gl_BindTexture(GLCtx *g, u32 target_, u32 id) { (void)target_; g->tex[g->unit] = id; }
void gl_TexParameteri(GLCtx *g, u32 pname, int v) {
    Texture *t = curtex(g);
    if (!t) return;
    if (pname == GL_TEXTURE_MIN_FILTER) t->minf = v;
    else if (pname == GL_TEXTURE_MAG_FILTER) t->magf = v;
    else if (pname == GL_TEXTURE_WRAP_S) t->wraps = v;
    else if (pname == GL_TEXTURE_WRAP_T) t->wrapt = v;
}

static float half_to_float(u16 h) {
    u32 s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
    union { u32 u; float f; } r;
    if (e == 0) { float v = m / 1024.0f / 16384.0f; return s ? -v : v; }
    if (e == 31) r.u = (s << 31) | 0x7F800000 | (m << 13);
    else r.u = (s << 31) | ((e - 15 + 127) << 23) | (m << 13);
    return r.f;
}

/* one source pixel in format fmt/type -> RGBA8 */
static void unpack(const u8 *s, u32 fmt, u32 type, u8 *o) {
    float f[4] = {0, 0, 0, 1}; int n = fmt == GL_RGBA ? 4 : fmt == GL_RGB ? 3 : fmt == GL_LUMINANCE_ALPHA ? 2 : 1;
    for (int i = 0; i < n; i++) {
        if (type == GL_FLOAT) f[i] = ((const float *)s)[i];
        else if (type == GL_HALF_FLOAT || type == GL_HALF_FLOAT_OES) f[i] = half_to_float(((const u16 *)s)[i]);
        else if (type == GL_UNSIGNED_SHORT) f[i] = ((const u16 *)s)[i] / 65535.0f;
        else f[i] = s[i] / 255.0f;
    }
    switch (fmt) {
    case GL_ALPHA: o[0] = o[1] = o[2] = 0; o[3] = to8(f[0]); break;
    case GL_LUMINANCE: o[0] = o[1] = o[2] = to8(f[0]); o[3] = 255; break;
    case GL_LUMINANCE_ALPHA: o[0] = o[1] = o[2] = to8(f[0]); o[3] = to8(f[1]); break;
    case GL_RED: o[0] = to8(f[0]); o[1] = o[2] = 0; o[3] = 255; break;
    case GL_RGB: o[0] = to8(f[0]); o[1] = to8(f[1]); o[2] = to8(f[2]); o[3] = 255; break;
    default: o[0] = to8(f[0]); o[1] = to8(f[1]); o[2] = to8(f[2]); o[3] = to8(f[3]); break;
    }
}
static int texel_bytes(u32 fmt, u32 type) {
    int n = fmt == GL_RGBA ? 4 : fmt == GL_RGB ? 3 : fmt == GL_LUMINANCE_ALPHA ? 2 : 1;
    int b = type == GL_FLOAT ? 4 : (type == GL_HALF_FLOAT || type == GL_HALF_FLOAT_OES || type == GL_UNSIGNED_SHORT) ? 2 : 1;
    return n * b;
}

static void upload(Texture *t, int x, int y, int w, int h, u32 fmt, u32 type, const u8 *px, int align) {
    if (!px || !t->px) return;
    int tb = texel_bytes(fmt, type), row = w * tb;
    if (align > 1) row = (row + align - 1) / align * align;
    if (fmt == GL_RGBA && type == GL_UNSIGNED_BYTE) {                        /* already the way we keep it: games send whole sheets of letters again and again */
        int a = x < 0 ? -x : 0, b = x + w > t->w ? t->w - x : w;
        if (a < b) for (int j = 0; j < h; j++) if (y + j >= 0 && y + j < t->h) memcpy(t->px + ((y + j) * t->w + x + a) * 4, px + j * row + a * 4, (size_t)(b - a) * 4);
        return;
    }
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int tx = x + i, ty = y + j;
        if (tx < 0 || ty < 0 || tx >= t->w || ty >= t->h) continue;
        unpack(px + j * row + i * tb, fmt, type, t->px + (ty * t->w + tx) * 4);
    }
}

void gl_TexImage2D(GLCtx *g, int level, u32 ifmt, int w, int h, u32 fmt, u32 type, const void *px, int align) {
    Texture *t = curtex(g);
    if (!t || level != 0 || w < 0 || h < 0 || w > GLSW_MAXDIM || h > GLSW_MAXDIM) return;
    if (t->w != w || t->h != h || !t->px) {
        kfree(t->px); kfree(t->depth); t->depth = 0;
        t->w = w; t->h = h;
        t->px = kmalloc((w ? w : 1) * (h ? h : 1) * 4);
        if (!t->px) { t->w = t->h = 0; return; }
        memset(t->px, 0, (w ? w : 1) * (h ? h : 1) * 4);
    }
    t->fmt = ifmt;
    if (is_depth_fmt(fmt) || is_depth_fmt(ifmt)) {
        kfree(t->depth); t->depth = newdepth(w, h);
        return;
    }
    if (fmt == GL_RED && ifmt == GL_R8) fmt = GL_RED;
    upload(t, 0, 0, w, h, fmt, type, px, align);
}
void gl_TexSubImage2D(GLCtx *g, int level, int x, int y, int w, int h, u32 fmt, u32 type, const void *px, int align) {
    Texture *t = curtex(g);
    if (!t || level != 0 || w < 0 || h < 0 || w > GLSW_MAXDIM || h > GLSW_MAXDIM || x < 0 || y < 0 || x > GLSW_MAXDIM || y > GLSW_MAXDIM) return;
    upload(t, x, y, w, h, fmt, type, px, align);
}
void gl_CopyTexImage2D(GLCtx *g, u32 ifmt, int x, int y, int w, int h) {
    Texture *t = curtex(g);
    if (!t || w < 1 || h < 1 || w > GLSW_MAXDIM || h > GLSW_MAXDIM) return;
    if (t->w != w || t->h != h || !t->px) { kfree(t->px); kfree(t->depth); t->depth = 0; t->w = w; t->h = h; t->px = kmalloc(w * h * 4); if (!t->px) { t->w = t->h = 0; return; } }
    t->fmt = ifmt;
    gl_ReadPixels(g, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, t->px);
}

static int wrap(int i, int n, int mode) {
    if (mode == GL_CLAMP_TO_EDGE) return i < 0 ? 0 : i >= n ? n - 1 : i;
    if (mode == GL_MIRRORED_REPEAT) { int p = n * 2; i %= p; if (i < 0) i += p; return i < n ? i : p - 1 - i; }
    i %= n; return i < 0 ? i + n : i;
}
static float ffloor(float x) { float t = (float)(int)x; return t > x ? t - 1 : t; }

static void sample(void *ctx, int unit, float s, float t, float lod, float *o) {
    GLCtx *g = ctx;
    (void)lod;
    Texture *tx = unit >= 0 && unit < MAXUNITS ? getobj(g, GLO_TEXTURE, g->tex[unit]) : 0;
    if (!tx || !tx->px || tx->w < 1 || tx->h < 1) { o[0] = o[1] = o[2] = 0; o[3] = 1; return; }
    if (tx->w == 1 && tx->h == 1) { const u8 *p = tx->px; for (int k = 0; k < 4; k++) o[k] = p[k] * (1 / 255.0f); return; }
    if (s != s) s = 0;
    if (t != t) t = 0;
    float u = s * tx->w - 0.5f, v = t * tx->h - 0.5f;
    if (u > 1e7f) u = 1e7f; if (u < -1e7f) u = -1e7f;
    if (v > 1e7f) v = 1e7f; if (v < -1e7f) v = -1e7f;
    if (tx->magf == GL_NEAREST) {
        int x = wrap((int)ffloor(u + 0.5f), tx->w, tx->wraps), y = wrap((int)ffloor(v + 0.5f), tx->h, tx->wrapt);
        const u8 *p = tx->px + (y * tx->w + x) * 4;
        for (int k = 0; k < 4; k++) o[k] = p[k] * (1 / 255.0f);
        return;
    }
    float fu = ffloor(u), fv = ffloor(v), au = u - fu, av = v - fv;
    int x0 = wrap((int)fu, tx->w, tx->wraps), x1 = wrap((int)fu + 1, tx->w, tx->wraps);
    int y0 = wrap((int)fv, tx->h, tx->wrapt), y1 = wrap((int)fv + 1, tx->h, tx->wrapt);
    const u8 *a = tx->px + (y0 * tx->w + x0) * 4, *b = tx->px + (y0 * tx->w + x1) * 4;
    const u8 *c = tx->px + (y1 * tx->w + x0) * 4, *d = tx->px + (y1 * tx->w + x1) * 4;
    for (int k = 0; k < 4; k++) {
        float top = a[k] + (b[k] - a[k]) * au, bot = c[k] + (d[k] - c[k]) * au;
        o[k] = (top + (bot - top) * av) * (1 / 255.0f);
    }
}

/* ---------------- shaders and programs ---------------- */

u32 gl_CreateShader(GLCtx *g, u32 type) { u32 id = gl_Gen(g, GLO_SHADER); Shader *s = getobj(g, GLO_SHADER, id); if (s) s->type = type; return id; }
void gl_ShaderSource(GLCtx *g, u32 id, const char *src) {
    Shader *s = getobj(g, GLO_SHADER, id);
    if (!s) return;
    kfree(s->src);
    int n = slen(src);
    s->src = kmalloc(n + 1); if (s->src) memcpy(s->src, src, n + 1);
}
void gl_CompileShader(GLCtx *g, u32 id) {
    Shader *s = getobj(g, GLO_SHADER, id);
    if (!s || !s->src) return;
    glsl_free(s->sh);
    s->sh = glsl_compile(s->src, s->type == GL_FRAGMENT_SHADER);
    if (!s->sh->ok) klog("glsl: %s", s->sh->log);
}
int gl_GetShaderiv(GLCtx *g, u32 id, u32 pname) {
    Shader *s = getobj(g, GLO_SHADER, id);
    if (!s) return 0;
    if (pname == GL_COMPILE_STATUS) return s->sh && s->sh->ok;
    if (pname == GL_INFO_LOG_LENGTH) return s->sh ? slen(s->sh->log) + 1 : 1;
    return 0;
}
const char *gl_ShaderLog(GLCtx *g, u32 id) { Shader *s = getobj(g, GLO_SHADER, id); return s && s->sh ? s->sh->log : ""; }
u32 gl_CreateProgram(GLCtx *g) { return gl_Gen(g, GLO_PROGRAM); }
void gl_AttachShader(GLCtx *g, u32 prog, u32 id) {
    Program *p = getobj(g, GLO_PROGRAM, prog); Shader *s = getobj(g, GLO_SHADER, id);
    if (!p || !s) return;
    if (s->type == GL_VERTEX_SHADER) p->vs_id = id; else p->fs_id = id;
}

static void add_uniform(Program *p, GVar *v, int frag) {
    for (int i = 0; i < p->nuni; i++) if (!scmp(p->uni[i].name, v->name)) { if (frag) p->uni[i].fs = v->slot; else p->uni[i].vs = v->slot; return; }
    if (p->nuni >= 64) return;
    Uniform *u = &p->uni[p->nuni++];
    scpy(u->name, v->name, 48);
    u->vs = frag ? -1 : (int)v->slot; u->fs = frag ? (int)v->slot : -1;
    u->comps = v->ty.rows * v->ty.cols; u->arr = v->ty.arr ? v->ty.arr : 1;
    u->sampler = v->ty.base == GT_SAMPLER;
}

void gl_LinkProgram(GLCtx *g, u32 prog) {
    Program *p = getobj(g, GLO_PROGRAM, prog);
    if (!p) return;
    Shader *vs = getobj(g, GLO_SHADER, p->vs_id), *fs = getobj(g, GLO_SHADER, p->fs_id);
    p->linked = 0; p->log[0] = 0;
    if (!vs || !fs || !vs->src || !fs->src) { scpy(p->log, "a vertex and a fragment shader are needed", 256); return; }
    /* each program keeps its own compiled copy, so shaders can be deleted after linking */
    glsl_free(p->vs); glsl_free(p->fs);
    p->vs = glsl_compile(vs->src, 0); p->fs = glsl_compile(fs->src, 1);
    if (!p->vs->ok) { fmt(p->log, 256, "vertex: %s", p->vs->log); return; }
    if (!p->fs->ok) { fmt(p->log, 256, "fragment: %s", p->fs->log); return; }
    kfree(p->vtpl); kfree(p->ftpl);
    p->vtpl = kmalloc((p->vs->nslots + 16) * 4); p->ftpl = kmalloc((p->fs->nslots + 16) * 4);
    if (!p->vtpl || !p->ftpl) { kfree(p->vtpl); kfree(p->ftpl); p->vtpl = p->ftpl = 0; scpy(p->log, "out of memory", 256); return; }
    memset(p->vtpl, 0, (p->vs->nslots + 16) * 4); memset(p->ftpl, 0, (p->fs->nslots + 16) * 4);
    p->nattr = 0; p->nvary = 0; p->nfloats = 0; p->nuni = 0;
    for (int i = 0; i < p->vs->nvars; i++) {
        GVar *v = &p->vs->vars[i];
        if (v->qual == GQ_ATTRIBUTE && p->nattr < MAXATTR) {
            p->attr_slot[p->nattr] = v->slot; p->attr_size[p->nattr] = v->ty.rows * v->ty.cols;
            scpy(p->attr_name[p->nattr], v->name, 48); p->nattr++;
        } else if (v->qual == GQ_VARYING) {
            GVar *f = 0;
            for (int k = 0; k < p->fs->nvars; k++) if (p->fs->vars[k].qual == GQ_VARYING && !scmp(p->fs->vars[k].name, v->name)) f = &p->fs->vars[k];
            if (f && p->nvary < MAXVARY && glsl_size(v->ty) == glsl_size(f->ty) && glsl_size(v->ty) <= 64) {
                p->vary_vs[p->nvary] = v->slot; p->vary_fs[p->nvary] = f->slot; p->vary_n[p->nvary] = glsl_size(v->ty);
                p->nfloats += glsl_size(v->ty); p->nvary++;
            }
        } else if (v->qual == GQ_UNIFORM) add_uniform(p, v, 0);
    }
    for (int i = 0; i < p->fs->nvars; i++) if (p->fs->vars[i].qual == GQ_UNIFORM) add_uniform(p, &p->fs->vars[i], 1);
    if (p->nfloats > 128) { scpy(p->log, "too many varyings", 256); return; }
    /* a natively run fragment shader reads its inputs straight from the interpolated varyings */
    p->fast_uv = p->fast_color = -1;
    if (p->fs->fast) {
        int off = 0;
        for (int i = 0; i < p->nvary; i++) {
            if (p->vary_fs[i] == p->fs->fast_uv) p->fast_uv = off;
            if (p->vary_fs[i] == p->fs->fast_color) p->fast_color = off;
            off += p->vary_n[i];
        }
    }
    p->linked = 1;
}
int gl_GetProgramiv(GLCtx *g, u32 prog, u32 pname) {
    Program *p = getobj(g, GLO_PROGRAM, prog);
    if (!p) return 0;
    if (pname == GL_LINK_STATUS) return p->linked;
    if (pname == GL_INFO_LOG_LENGTH) return slen(p->log) + 1;
    return 0;
}
const char *gl_ProgramLog(GLCtx *g, u32 prog) { Program *p = getobj(g, GLO_PROGRAM, prog); return p ? p->log : ""; }
void gl_UseProgram(GLCtx *g, u32 prog) { g->prog = prog; }
int gl_GetAttribLocation(GLCtx *g, u32 prog, const char *name) {
    Program *p = getobj(g, GLO_PROGRAM, prog);
    if (!p) return -1;
    for (int i = 0; i < p->nattr; i++) if (!scmp(p->attr_name[i], name)) return i;
    return -1;
}
/* locations: uniform index * 256 + array element */
int gl_GetUniformLocation(GLCtx *g, u32 prog, const char *name) {
    Program *p = getobj(g, GLO_PROGRAM, prog);
    if (!p) return -1;
    char base[48]; int el = 0, i = 0;
    while (name[i] && name[i] != '[' && i < 47) { base[i] = name[i]; i++; }
    base[i] = 0;
    if (name[i] == '[') el = katoi(name + i + 1);
    for (int k = 0; k < p->nuni; k++) if (!scmp(p->uni[k].name, base)) return k * 256 + el;
    return -1;
}
static void set_uniform(GLCtx *g, int loc, int n, const float *v) {
    Program *p = getobj(g, GLO_PROGRAM, g->prog);
    if (!p || !p->linked || loc < 0) return;
    int k = loc / 256, el = loc % 256;
    if (k >= p->nuni) return;
    Uniform *u = &p->uni[k];
    int room = (u->arr - el) * u->comps;
    if (n > room) n = room;
    if (n <= 0) return;
    if (u->vs >= 0) memcpy(p->vtpl + u->vs + el * u->comps, v, n * 4);
    if (u->fs >= 0) memcpy(p->ftpl + u->fs + el * u->comps, v, n * 4);
}
void gl_Uniformf(GLCtx *g, int loc, int comps, int count, const float *v) { set_uniform(g, loc, comps * count, v); }
void gl_Uniformi(GLCtx *g, int loc, int comps, int count, const int *v) {
    float f[256]; int n = comps * count; if (n > 256) n = 256;
    for (int i = 0; i < n; i++) f[i] = (float)v[i];
    set_uniform(g, loc, n, f);
}

int gl_GetInteger(GLCtx *g, u32 pname) {
    (void)g;
    switch (pname) {
    case 0x8869: return MAXATTR;       /* GL_MAX_VERTEX_ATTRIBS */
    case 0x0D33: return 4096;          /* GL_MAX_TEXTURE_SIZE */
    case 0x8872: return MAXUNITS;      /* GL_MAX_TEXTURE_IMAGE_UNITS */
    case 0x8B4D: return MAXUNITS;      /* GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS */
    case 0x8CA6: return g->fb_draw;    /* GL_FRAMEBUFFER_BINDING */
    case 0x8CDF: return 1;             /* GL_MAX_COLOR_ATTACHMENTS */
    }
    return 0;
}

/* ---------------- drawing ---------------- */
u64 plat_ns(void);
static u64 late;                  /* when the running draw call has to end */

typedef struct { float pos[4]; float v[128]; } Vert;

typedef struct {
    GLCtx *g; Program *p; Target t;
    float *vmem, *fmem;
    int x0, y0, x1, y1;            /* clip box */
    int nf;
    int span;                      /* the fast lane applies to this draw */
    u8 *bin; int nbin, bincap, stride; long long area;        /* triangles waiting to be drawn, three corners each */
    int fastv, vuv, vcol;          /* the usual vertex shader, run natively: where uv and color go */
    float m[16]; const Attr *at[3]; const Buffer *vb[3];
} Draw;

static float fetch1(const u8 *s, u32 type, int norm, int i) {
    switch (type) {
    case GL_FLOAT: return ((const float *)s)[i];
    case GL_UNSIGNED_BYTE: return norm ? s[i] / 255.0f : s[i];
    case GL_BYTE: { float v = (signed char)s[i]; return norm ? (v < -127 ? -1 : v / 127) : v; }
    case GL_UNSIGNED_SHORT: return norm ? ((const u16 *)s)[i] / 65535.0f : ((const u16 *)s)[i];
    case GL_SHORT: { float v = ((const short *)s)[i]; return norm ? v / 32767 : v; }
    case GL_UNSIGNED_INT: return (float)((const u32 *)s)[i];
    case GL_INT: return (float)((const int *)s)[i];
    case GL_HALF_FLOAT: case GL_HALF_FLOAT_OES: return half_to_float(((const u16 *)s)[i]);
    }
    return 0;
}
static int type_size(u32 t) { return t == GL_FLOAT || t == GL_INT || t == GL_UNSIGNED_INT ? 4 : t == GL_SHORT || t == GL_UNSIGNED_SHORT || t == GL_HALF_FLOAT || t == GL_HALF_FLOAT_OES ? 2 : 1; }

/* gl_Position = Projection * Model * vec4(position, 1); color = color0 / 255.0; uv = texcoord; */
static void setup_vertex(Draw *d) {
    static const char *names[3] = {"position", "texcoord", "color0"};
    Program *p = d->p; GLCtx *g = d->g; Vao *vao = curvao(g);
    d->fastv = 0; d->vuv = d->vcol = -1;
    if (p->vs->fast != GLSL_FAST_VERTEX) return;
    GVar *pr = glsl_find(p->vs, "Projection"), *mo = glsl_find(p->vs, "Model"), *uv = glsl_find(p->vs, "uv"), *col = glsl_find(p->vs, "color");
    if (!pr || !mo || !uv || !col) return;
    for (int i = 0, o = 0; i < p->nvary; o += p->vary_n[i++]) {
        if (p->vary_vs[i] == uv->slot && p->vary_n[i] == 2) d->vuv = o; else if (p->vary_vs[i] == col->slot && p->vary_n[i] == 4) d->vcol = o; else return;
    }
    for (int k = 0; k < 3; k++) {
        int a = 0; while (a < p->nattr && scmp(p->attr_name[a], names[k])) a++;
        if (a == p->nattr) return;
        const Attr *at = &vao->a[a]; Buffer *b = at->on ? getobj(g, GLO_BUFFER, at->buf) : 0;
        if (!b || !b->data || at->div || at->size < 1 || (k < 2 && at->type != GL_FLOAT)) return;
        if (k == 2 && !(at->type == GL_UNSIGNED_BYTE && at->size == 4) && at->type != GL_FLOAT) return;
        d->at[k] = at; d->vb[k] = b;
    }
    const float *P = p->vtpl + pr->slot, *M = p->vtpl + mo->slot;
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float t = 0; for (int k = 0; k < 4; k++) t += P[k * 4 + r] * M[c * 4 + k]; d->m[c * 4 + r] = t; }
    d->fastv = 1;
}
static void run_vertex_slow(Draw *d, u32 index, u32 inst, Vert *out);
static void run_vertex(Draw *d, u32 index, u32 inst, Vert *out) {
    if (!d->fastv) { run_vertex_slow(d, index, inst, out); return; }
    float in[3][4] = {{0, 0, 0, 1}, {0, 0, 0, 1}, {0, 0, 0, 1}};
    for (int k = 0; k < 3; k++) {
        const Attr *at = d->at[k]; int ub = at->type == GL_UNSIGNED_BYTE, n = at->size > 4 ? 4 : at->size; u32 len = (u32)at->size * (ub ? 1 : 4), stride = at->stride ? (u32)at->stride : len;
        u64 off = at->off + (u64)index * stride;
        if (off + len > d->vb[k]->size) continue;
        const u8 *q = d->vb[k]->data + off;
        if (ub) for (int i = 0; i < n; i++) in[k][i] = at->norm && !at->integer ? q[i] / 255.0f : q[i]; else for (int i = 0; i < n; i++) in[k][i] = ((const float *)q)[i];
    }
    const float *m = d->m;
    for (int r = 0; r < 4; r++) out->pos[r] = m[r] * in[0][0] + m[4 + r] * in[0][1] + m[8 + r] * in[0][2] + m[12 + r];
    if (d->vuv >= 0) { out->v[d->vuv] = in[1][0]; out->v[d->vuv + 1] = in[1][1]; }
    if (d->vcol >= 0) for (int i = 0; i < 4; i++) out->v[d->vcol + i] = in[2][i] / 255.0f;
}
static void run_vertex_slow(Draw *d, u32 index, u32 inst, Vert *out) {
    Program *p = d->p; GLCtx *g = d->g;
    Vao *vao = curvao(g);
    memcpy(d->vmem, p->vtpl, p->vs->nslots * 4);
    for (int a = 0; a < p->nattr; a++) {
        float *dst = d->vmem + p->attr_slot[a];
        int n = p->attr_size[a]; if (n > 4) n = 4;
        dst[0] = dst[1] = dst[2] = 0; dst[3] = 1;
        Attr *at = &vao->a[a];
        if (!at->on) continue;
        Buffer *b = getobj(g, GLO_BUFFER, at->buf);
        if (!b) continue;
        u32 row = at->div ? inst / at->div : index;
        int ts = type_size(at->type), stride = at->stride ? at->stride : ts * at->size;
        u64 off = at->off + (u64)row * (u32)stride;
        if (!b->data || !at->size || off + (u64)(ts * at->size) > b->size) continue;
        for (int k = 0; k < at->size && k < 4; k++) dst[k] = fetch1(b->data + off, at->type, at->norm && !at->integer, k);
        /* a mat4 attribute takes four locations: fill the other columns */
        if (p->attr_size[a] == 16) for (int c = 1; c < 4; c++) {
            Attr *ac = &vao->a[a + c < MAXATTR ? a + c : a];
            Buffer *bc = getobj(g, GLO_BUFFER, ac->buf);
            if (!ac->on || !bc) continue;
            u32 rc = ac->div ? inst / ac->div : index;
            int sc = ac->stride ? ac->stride : type_size(ac->type) * ac->size;
            u64 oc = ac->off + (u64)rc * (u32)sc;
            if (!bc->data || oc + 4 * (u64)type_size(ac->type) > bc->size) continue;
            for (int k = 0; k < 4; k++) dst[c * 4 + k] = fetch1(bc->data + oc, ac->type, 0, k);
        }
    }
    glsl_run(p->vs, d->vmem, sample, g);
    memcpy(out->pos, d->vmem + p->vs->pos_slot, 16);
    float *o = out->v;
    for (int i = 0; i < p->nvary; i++) { memcpy(o, d->vmem + p->vary_vs[i], p->vary_n[i] * 4); o += p->vary_n[i]; }
}

static float blend_factor(u32 f, const float *s, const float *dd, int k) {
    switch (f) {
    case GL_ZERO: return 0;
    case GL_ONE: return 1;
    case GL_SRC_COLOR: return s[k];
    case GL_ONE_MINUS_SRC_COLOR: return 1 - s[k];
    case GL_DST_COLOR: return dd[k];
    case GL_ONE_MINUS_DST_COLOR: return 1 - dd[k];
    case GL_SRC_ALPHA: return s[3];
    case GL_ONE_MINUS_SRC_ALPHA: return 1 - s[3];
    case GL_DST_ALPHA: return dd[3];
    case GL_ONE_MINUS_DST_ALPHA: return 1 - dd[3];
    case GL_SRC_ALPHA_SATURATE: { if (k == 3) return 1; float a = s[3], b = 1 - dd[3]; return a < b ? a : b; }
    }
    return 1;
}

static int depth_pass(u32 f, float z, float d) {
    switch (f) {
    case GL_NEVER: return 0;
    case GL_LESS: return z < d;
    case GL_EQUAL: return z == d;
    case GL_LEQUAL: return z <= d;
    case GL_GREATER: return z > d;
    case GL_NOTEQUAL: return z != d;
    case GL_GEQUAL: return z >= d;
    }
    return 1;
}

#ifdef GLSW_STATS
u64 glsw_frags, glsw_clear_frags, glsw_fast_frags, glsw_tris, glsw_draws;
#define STAT(x) (x)
#else
#define STAT(x)
#endif
static void shade(Draw *d, int x, int y, float z, const float *vary, int front) {
    STAT(glsw_frags++);
    GLCtx *g = d->g; Program *p = d->p; Target *t = &d->t;
    int idx = y * t->w + x;
    if (g->depthtest && t->depth && !depth_pass(g->depthfunc, z, t->depth[idx])) return;
    float s[4], dd[4], o[4];
    int fast = p->fs->fast && p->fast_uv >= 0 && (p->fs->fast == GLSL_FAST_TEX || p->fast_color >= 0);
    if (fast) {
        const float *uv = vary + p->fast_uv;
        float tx[4];
        sample(g, (int)p->ftpl[p->fs->fast_sampler], uv[0], uv[1], 0, tx);
        if (p->fs->fast == GLSL_FAST_OPAQUE) tx[3] = 1;
        if (p->fs->fast != GLSL_FAST_TEX) { const float *c = vary + p->fast_color; for (int k = 0; k < 4; k++) tx[k] *= c[k]; }
        for (int k = 0; k < 4; k++) s[k] = tx[k] < 0 ? 0 : tx[k] > 1 ? 1 : tx[k];
        goto out;
    }
    float *m = d->fmem;
    memcpy(m, p->ftpl, p->fs->nslots * 4);
    const float *v = vary;
    for (int i = 0; i < p->nvary; i++) { memcpy(m + p->vary_fs[i], v, p->vary_n[i] * 4); v += p->vary_n[i]; }
    float *fc = m + p->fs->fragcoord_slot; fc[0] = x + 0.5f; fc[1] = y + 0.5f; fc[2] = z; fc[3] = 1;
    m[p->fs->frontfacing_slot] = front;
    if (!glsl_run(p->fs, m, sample, g)) return;
    {
        const float *c = m + p->fs->fragcolor_slot;
        for (int k = 0; k < 4; k++) s[k] = c[k] < 0 ? 0 : c[k] > 1 ? 1 : c[k];
    }
out:
    if (g->depthtest && t->depth && g->depthmask) t->depth[idx] = z;
    if (!t->px) return;
    STAT(glsw_fast_frags += fast);
    STAT(glsw_clear_frags += s[3] == 0);
    /* the usual alpha blend leaves the pixel as it was when the fragment is fully transparent */
    if (g->blend && s[3] == 0 && g->bsrgb == GL_SRC_ALPHA && g->bdrgb == GL_ONE_MINUS_SRC_ALPHA && g->beqrgb == GL_FUNC_ADD
        && (g->bda == GL_ONE || g->bda == GL_ONE_MINUS_SRC_ALPHA) && g->bsa != GL_ONE) return;
    u8 *px = t->px + idx * 4;
    if (g->blend && g->bsrgb == GL_SRC_ALPHA && g->bdrgb == GL_ONE_MINUS_SRC_ALPHA && g->beqrgb == GL_FUNC_ADD && g->beqa == GL_FUNC_ADD
        && g->mask[0] && g->mask[1] && g->mask[2] && g->mask[3]) {
        /* the usual "over" blend, straight */
        float sa = s[3], ia = 1 - sa;
        float fa = g->bsa == GL_ONE ? 1 : g->bsa == GL_SRC_ALPHA ? sa : blend_factor(g->bsa, s, s, 3);
        float da = px[3] * (1 / 255.0f);
        float fb = g->bda == GL_ONE_MINUS_SRC_ALPHA ? ia : g->bda == GL_ONE ? 1 : g->bda == GL_ZERO ? 0 : blend_factor(g->bda, s, s, 3);
        px[0] = (u8)(s[0] * 255 * sa + px[0] * ia + 0.5f);
        px[1] = (u8)(s[1] * 255 * sa + px[1] * ia + 0.5f);
        px[2] = (u8)(s[2] * 255 * sa + px[2] * ia + 0.5f);
        px[3] = to8(sa * fa + da * fb);
        return;
    }
    if (g->blend) {
        for (int k = 0; k < 4; k++) dd[k] = px[k] * (1 / 255.0f);
        for (int k = 0; k < 4; k++) {
            u32 sf = k < 3 ? g->bsrgb : g->bsa, df = k < 3 ? g->bdrgb : g->bda, eq = k < 3 ? g->beqrgb : g->beqa;
            float a = s[k] * blend_factor(sf, s, dd, k), b = dd[k] * blend_factor(df, s, dd, k);
            o[k] = eq == GL_FUNC_SUBTRACT ? a - b : eq == GL_FUNC_REVERSE_SUBTRACT ? b - a : eq == GL_MIN ? (s[k] < dd[k] ? s[k] : dd[k]) : eq == GL_MAX ? (s[k] > dd[k] ? s[k] : dd[k]) : a + b;
        }
    } else memcpy(o, s, 16);
    for (int k = 0; k < 4; k++) if (g->mask[k]) px[k] = to8(o[k]);
}

/* screen-space vertex: x, y in pixels, z in 0..1, 1/w, varyings divided by w */
typedef struct { float x, y, z, iw; float v[128]; } SVert;

static inline void vcopy(Vert *o, const Vert *v, int nf) { for (int i = 0; i < 4; i++) o->pos[i] = v->pos[i]; for (int i = 0; i < nf; i++) o->v[i] = v->v[i]; }
static void to_screen(Draw *d, const Vert *in, SVert *o) {
    GLCtx *g = d->g;
    float w = in->pos[3], iw = 1 / w;
    o->x = g->vx + (in->pos[0] * iw + 1) * 0.5f * g->vw;
    o->y = g->vy + (in->pos[1] * iw + 1) * 0.5f * g->vh;
    o->z = (in->pos[2] * iw + 1) * 0.5f;
    o->iw = iw;
    for (int i = 0; i < d->nf; i++) o->v[i] = in->v[i] * iw;
}

/* The fast lane: triangles whose fragment shader is one of the simple shapes run natively (texture x colour), drawn
 * with the usual blend or none, 2D or 3D, with or without a depth test. Four pixels go at a time: hidden ones are
 * dropped before anything else is worked out, and a triangle of one plain colour is only filled in. */
typedef float f4 __attribute__((vector_size(16)));
typedef int i4 __attribute__((vector_size(16)));
typedef u8 b4 __attribute__((vector_size(4)));
typedef u8 b16 __attribute__((vector_size(16)));
typedef u16 h8 __attribute__((vector_size(16)));
typedef u8 b8 __attribute__((vector_size(8)));
typedef u32 w8 __attribute__((vector_size(32)));
typedef b16 __attribute__((aligned(1), may_alias)) b16u;
/* 8 colour parts: v * mul / 65536 + add, worked out with 7 bits behind the point */
static inline __attribute__((always_inline)) h8 mix8(b8 v, h8 mul, h8 add) {
    h8 a = __builtin_convertvector(v, h8) << 7;
    return (__builtin_convertvector((__builtin_convertvector(a, w8) * __builtin_convertvector(mul, w8)) >> 16, h8) + add) >> 7;
}
static inline __attribute__((always_inline)) b16 mix16(b16 v, h8 mul, h8 add) {
    h8 l = mix8(__builtin_shufflevector(v, v, 0, 1, 2, 3, 4, 5, 6, 7), mul, add), h = mix8(__builtin_shufflevector(v, v, 8, 9, 10, 11, 12, 13, 14, 15), mul, add), top = {255, 255, 255, 255, 255, 255, 255, 255};
    l = (l & (h8)(l < top)) | (top & ~(h8)(l < top)); h = (h & (h8)(h < top)) | (top & ~(h8)(h < top));
    return __builtin_convertvector(__builtin_shufflevector(l, h, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15), b16);
}
#define F4(x) ((f4){(x), (x), (x), (x)})
static inline __attribute__((always_inline)) f4 pick(i4 m, f4 a, f4 b) { return (f4)((m & (i4)a) | (~m & (i4)b)); }
static inline __attribute__((always_inline)) f4 sat(f4 v) { v = pick(v > F4(0), v, F4(0)); return pick(v < F4(1), v, F4(1)); }   /* not-a-number becomes 0 */
static inline __attribute__((always_inline)) f4 texel(const u8 *p) { b4 b; __builtin_memcpy(&b, p, 4); return __builtin_convertvector(b, f4); }
static inline __attribute__((always_inline)) u32 pack(f4 v) { v = pick(v < F4(255), v, F4(255)); b4 b = __builtin_convertvector(__builtin_convertvector(v, i4), b4); u32 r; __builtin_memcpy(&r, &b, 4); return r; }

static f4 tex_at(const Texture *tx, float s, float t) {
    if (s != s) s = 0;
    if (t != t) t = 0;
    float u = s * tx->w - 0.5f, v = t * tx->h - 0.5f;
    if (u > 1e7f) u = 1e7f; if (u < -1e7f) u = -1e7f;
    if (v > 1e7f) v = 1e7f; if (v < -1e7f) v = -1e7f;
    if (tx->magf == GL_NEAREST) {
        int x = wrap((int)ffloor(u + 0.5f), tx->w, tx->wraps), y = wrap((int)ffloor(v + 0.5f), tx->h, tx->wrapt);
        return texel(tx->px + (y * tx->w + x) * 4) * F4(1 / 255.0f);
    }
    float fu = ffloor(u), fv = ffloor(v);
    int x0 = (int)fu, y0 = (int)fv, x1 = x0 + 1, y1 = y0 + 1;
    if (x0 < 0 || x1 >= tx->w) { x0 = wrap(x0, tx->w, tx->wraps); x1 = wrap(x1, tx->w, tx->wraps); }
    if (y0 < 0 || y1 >= tx->h) { y0 = wrap(y0, tx->h, tx->wrapt); y1 = wrap(y1, tx->h, tx->wrapt); }
    const u8 *r0 = tx->px + y0 * tx->w * 4, *r1 = tx->px + y1 * tx->w * 4;
    f4 a = texel(r0 + x0 * 4), b = texel(r0 + x1 * 4), c = texel(r1 + x0 * 4), e = texel(r1 + x1 * 4), au = F4(u - fu), av = F4(v - fv);
    f4 top = a + (b - a) * au, bot = c + (e - c) * au;
    return (top + (bot - top) * av) * F4(1 / 255.0f);
}

static int span_ok(Draw *d) {
    GLCtx *g = d->g; Program *p = d->p;
    if (!p->fs->fast || p->fast_uv < 0 || (p->fs->fast != GLSL_FAST_TEX && p->fast_color < 0)) return 0;
    if (!d->t.px || !g->mask[0] || !g->mask[1] || !g->mask[2] || !g->mask[3]) return 0;
    if (g->depthtest && d->t.depth && g->depthfunc != GL_LESS && g->depthfunc != GL_LEQUAL && g->depthfunc != GL_ALWAYS) return 0;
    if (g->blend && !(g->bsrgb == GL_SRC_ALPHA && g->bdrgb == GL_ONE_MINUS_SRC_ALPHA && g->beqrgb == GL_FUNC_ADD && g->beqa == GL_FUNC_ADD
        && (g->bsa == GL_ONE || g->bsa == GL_SRC_ALPHA) && (g->bda == GL_ONE_MINUS_SRC_ALPHA || g->bda == GL_ONE || g->bda == GL_ZERO))) return 0;
    return 1;
}
typedef f4 __attribute__((aligned(1), may_alias)) f4u; typedef i4 __attribute__((aligned(1), may_alias)) i4u;
#ifdef QUADBENCH
u64 glsw_cnt[8][2];
#define CNT(k, n) (glsw_cnt[k][0]++, glsw_cnt[k][1] += (n))
#else
#define CNT(k, n)
#endif
static f4 load4(const float *v, const int *ix) { return (f4){v[ix[0]], v[ix[1]], v[ix[2]], v[ix[3]]}; }

/* one pixel: the texture's colour q times the plain colour k, laid over what is there */
static inline __attribute__((always_inline)) u32 over(f4 q, f4 k, int opaque, int blend, int fa_one, int fb_isa, int fb_one, const u8 *px) {
    if (opaque) q[3] = 1;
    f4 s = sat(q * k);
    if (!blend) return pack(s * F4(255) + F4(0.5f));
    float sa = s[3], ia = 1 - sa;
    return pack(s * (f4){255 * sa, 255 * sa, 255 * sa, fa_one ? 255 : 255 * sa} + texel(px) * (f4){ia, ia, ia, fb_isa ? ia : fb_one ? 1 : 0} + F4(0.5f));
}

/* where a row runs inside one edge: weight e at pixel 0, changing by s a pixel */
static inline void edge(double e, double s, float *lo, float *hi) {
    const double eps = -1e-6;
    if (s == 0) { if (!(e >= eps)) *hi = -1; return; }
    float x = (float)((eps - e) / s);
    if (s > 0) { if (x > *lo) *lo = x; } else if (x < *hi) *hi = x;
}

static void span_tri(Draw *d, const SVert *a, const SVert *b, const SVert *c, int x0, int x1, int y0, int y1) {
    /* Set up in double precision: a floor cut off at the eye has corners 100,000 pixels away, and its depth still has to be right to one part in a million. */
    double ax = a->x, ay = a->y, bx = b->x, by = b->y, cx = c->x, cy = c->y, inv = 1 / ((bx - ax) * (cy - ay) - (cx - ax) * (by - ay));
    double w0dx = -(cy - by) * inv, w1dx = -(ay - cy) * inv, w0dy = (cx - bx) * inv, w1dy = (ax - cx) * inv, px0 = x0 + 0.5, py0 = y0 + 0.5;
    double w0r = ((bx - px0) * (cy - py0) - (cx - px0) * (by - py0)) * inv, w1r = ((cx - px0) * (ay - py0) - (ax - px0) * (cy - py0)) * inv;
    GLCtx *g = d->g; Program *p = d->p; Target *t = &d->t;
    int hascol = p->fs->fast != GLSL_FAST_TEX, opaque = p->fs->fast == GLSL_FAST_OPAQUE, ui = p->fast_uv, ci = p->fast_color;
    int persp = !(a->iw == b->iw && b->iw == c->iw);
    /* the texture: found once for the whole triangle. One pixel (or none) is a plain colour. */
    int unit = (int)p->ftpl[p->fs->fast_sampler];
    Texture *tx = unit >= 0 && unit < MAXUNITS ? getobj(g, GLO_TEXTURE, g->tex[unit]) : 0;
    int bad = !tx || !tx->px || tx->w < 1 || tx->h < 1, one = bad || (tx->w == 1 && tx->h == 1);
    f4 k1 = bad ? (f4){0, 0, 0, 1} : one ? texel(tx->px) * F4(1 / 255.0f) : F4(1);
    if (opaque) k1[3] = 1;
    /* colour and texture place, divided by w: C + w0 (A - C) + w1 (B - C) */
    static const int four[4] = {0, 1, 2, 3};
    f4 cA = F4(1), cB = cA, cC = cA; int flat = 1;
    if (hascol) {
        cA = load4(a->v + ci, four); cB = load4(b->v + ci, four); cC = load4(c->v + ci, four);
        f4 ra = cA / F4(a->iw), e1 = cB / F4(b->iw) - ra, e2 = cC / F4(c->iw) - ra;
        for (int k = 0; k < 4; k++) if (!(e1[k] < 4e-4f && e1[k] > -4e-4f && e2[k] < 4e-4f && e2[k] > -4e-4f)) flat = 0;
        if (flat) { k1 *= ra; hascol = 0; }
    }
    f4 dA = cA - cC, dB = cB - cC, cdx = F4((float)w0dx) * dA + F4((float)w1dx) * dB;
    float uA = a->v[ui] - c->v[ui], uB = b->v[ui] - c->v[ui], vA = a->v[ui + 1] - c->v[ui + 1], vB = b->v[ui + 1] - c->v[ui + 1];
    float udx = w0dx * uA + w1dx * uB, vdx = w0dx * vA + w1dx * vB;
    double zA = (double)a->z - c->z, zB = (double)b->z - c->z; float zdx = (float)(w0dx * zA + w1dx * zB);
    float iA = a->iw - c->iw, iB = b->iw - c->iw, idx_ = persp ? w0dx * iA + w1dx * iB : 0;
    int plain = one && !hascol;
    int dt = g->depthtest && t->depth, dw = dt && g->depthmask, df = g->depthfunc;
    /* near and far: only look at every pixel's depth if a corner is outside */
    int zcheck = dt || a->z < 0 || b->z < 0 || c->z < 0 || a->z > 1 || b->z > 1 || c->z > 1;
    int blend = g->blend, fa_one = g->bsa == GL_ONE, fb_isa = g->bda == GL_ONE_MINUS_SRC_ALPHA, fb_one = g->bda == GL_ONE;
    u32 fill = 0; int solid = 0, nothing = 0; h8 mul = {0}, add = {0};
    if (plain) {
        f4 s = sat(k1); float sa = s[3], ia = 1 - sa, fa = fa_one ? 1 : sa, fb = fb_isa ? ia : fb_one ? 1 : 0;
        if (!blend || sa >= 1) { solid = 1; fill = pack(s * F4(255) + F4(0.5f)); }
        else if (sa <= 0 && fb == 1) { nothing = 1; if (!dw) return; }
        else for (int k = 0; k < 8; k++) {
            float m = ((k & 3) == 3 ? fb : ia) * 65536 + 0.5f;
            mul[k] = (u16)(m > 65535 ? 65535 : m);
            add[k] = (u16)(((k & 3) == 3 ? sa * fa : s[k & 3] * sa) * 255 * 128 + 64.5f);
        }
    }
    const f4 step = {0, 1, 2, 3};
    for (int y = y0; y < y1; y++) {
        if (!(y & 7) && plat_ns() > late) return;
        double w0 = w0r + w0dy * (y - y0), w1 = w1r + w1dy * (y - y0); float lo = 0, hi = (float)(x1 - x0 - 1);
        edge(w0, w0dx, &lo, &hi); edge(w1, w1dx, &lo, &hi); edge(1 - w0 - w1, -w0dx - w1dx, &lo, &hi);
        if (!(lo <= hi)) continue;
        int i0 = (int)lo; if (i0 < lo) i0++;
        int i1 = (int)hi + 1;                               /* 0 <= i0, i1 <= x1 - x0: lo and hi only ever move inwards */
        if (i0 >= i1) continue;
        u8 *row = t->px + (y * t->w + x0) * 4; float *drow = dt ? t->depth + y * t->w + x0 : 0;
        CNT(solid && !zcheck ? 0 : nothing ? 1 : solid ? 2 : plain ? 3 : one ? 4 : hascol ? 6 : 5, i1 - i0);
        if (solid && !zcheck) { u32 *o = (u32 *)row; for (int i = i0; i < i1; i++) o[i] = fill; continue; }
        if (plain && !zcheck && !nothing) {
            u8 *q = row + i0 * 4; int left = i1 - i0;
            for (; left >= 4; left -= 4, q += 16) *(b16u *)q = mix16(*(b16u *)q, mul, add);
            if (left) { i4 v = {0}; for (int l = 0; l < left; l++) v[l] = ((int *)q)[l]; v = (i4)mix16((b16)v, mul, add); for (int l = 0; l < left; l++) ((int *)q)[l] = v[l]; }
            continue;
        }
        float zr = c->z + w0 * zA + w1 * zB, ir = c->iw + w0 * iA + w1 * iB;
        float ur = c->v[ui] + w0 * uA + w1 * uB, vr = c->v[ui + 1] + w0 * vA + w1 * vB;
        if (!one && !persp && !hascol && !zcheck && c->iw > 0) {
            float w = 1 / c->iw, u = ur * w * tx->w - 0.5f, v = vr * w * tx->h - 0.5f, us = udx * w * tx->w, vs = vdx * w * tx->h, ua = u + us * i0, ub = u + us * (i1 - 1), va = v + vs * i0, vb = v + vs * (i1 - 1);
            int u0 = (int)ffloor(ua + 0.5f), v0 = (int)ffloor(va + 0.5f), n = i1 - i0;
            #define NEAR(x, y) ((x) - (y) < 0.02f && (x) - (y) > -0.02f)
            if (ua > -1 && va > -1 && u0 >= 0 && v0 >= 0 && ub < tx->w && v0 < tx->h && u0 + n <= tx->w && NEAR(ua, u0) && NEAR(ub, u0 + n - 1) && NEAR(va, v0) && NEAR(vb, v0)) {
                const u8 *in = tx->px + (v0 * tx->w + u0) * 4; u8 *q = row + i0 * 4;
                int asis = k1[0] == 1 && k1[1] == 1 && k1[2] == 1 && k1[3] == 1;
                for (int l = 0; l < n; ) {
                    if (asis && n - l >= 4) {
                        i4 t4 = *(i4u *)(in + l * 4), a4 = t4 & (i4){(int)0xFF000000, (int)0xFF000000, (int)0xFF000000, (int)0xFF000000};
                        if (opaque || !blend || (a4[0] & a4[1] & a4[2] & a4[3]) == (int)0xFF000000) { if (opaque) t4 |= (i4){(int)0xFF000000, (int)0xFF000000, (int)0xFF000000, (int)0xFF000000}; *(i4u *)(q + l * 4) = t4; l += 4; continue; }
                        if ((fb_isa || fb_one) && !(a4[0] | a4[1] | a4[2] | a4[3])) { l += 4; continue; }
                    }
                    for (int e = l + 4 < n ? l + 4 : n; l < e; l++) *(u32 *)(q + l * 4) = over(texel(in + l * 4) * F4(1 / 255.0f), k1, opaque, blend, fa_one, fb_isa, fb_one, q + l * 4);
                }
                continue;
            }
        }
        f4 cr = cC + F4((float)w0) * dA + F4((float)w1) * dB;
        for (int i = i0; i < i1; i += 4) {
            int n = i1 - i < 4 ? i1 - i : 4;
            f4 at = F4((float)i) + step;
            i4 m = (i4){0, 1, 2, 3} < (i4){n, n, n, n};
            if (zcheck) {
                f4 z = F4(zr) + F4(zdx) * at, old = F4(0);
                m &= (z >= F4(0)) & (z <= F4(1));
                if (dt) {
                    if (n == 4) old = *(f4u *)(drow + i); else for (int l = 0; l < n; l++) old[l] = drow[i + l];
                    if (df == GL_LESS) m &= z < old; else if (df == GL_LEQUAL) m &= z <= old;
                }
                if (!(m[0] | m[1] | m[2] | m[3])) continue;
                if (dw) { old = pick(m, z, old); if (n == 4) *(f4u *)(drow + i) = old; else for (int l = 0; l < n; l++) drow[i + l] = old[l]; }
                if (nothing) continue;
            } else if (nothing) break;
            u8 *px = row + i * 4;
            if (plain) {
                i4 now = {0}, out;
                if (n == 4) now = *(i4u *)px; else for (int l = 0; l < n; l++) now[l] = ((int *)px)[l];
                if (solid) out = (i4){(int)fill, (int)fill, (int)fill, (int)fill};
                else {
                    out = (i4)mix16((b16)now, mul, add);
                }
                out = (m & out) | (~m & now);
                if (n == 4) *(i4u *)px = out; else for (int l = 0; l < n; l++) ((int *)px)[l] = out[l];
                continue;
            }
            f4 wc = F4(1) / (F4(ir) + F4(idx_) * at);
            for (int l = 0; l < n; l++, px += 4) {
                if (!m[l]) continue;
                float w = wc[l], fi = at[l];
                f4 s = k1;
                if (!one) { f4 q = tex_at(tx, (ur + udx * fi) * w, (vr + vdx * fi) * w); if (opaque) q[3] = 1; s *= q; }
                if (hascol) s *= (cr + cdx * F4(fi)) * F4(w);
                s = sat(s);
                u32 o;
                if (blend) {
                    float sa = s[3], ia = 1 - sa;
                    if (sa <= 0 && (fb_isa || fb_one)) continue;
                    o = pack(s * (f4){255 * sa, 255 * sa, 255 * sa, fa_one ? 255 : 255 * sa} + texel(px) * (f4){ia, ia, ia, fb_isa ? ia : fb_one ? 1 : 0} + F4(0.5f));
                } else o = pack(s * F4(255) + F4(0.5f));
                *(u32 *)px = o;
            }
        }
    }
}

static void raster_tri(Draw *d, const SVert *a, const SVert *b, const SVert *c) {
    CNT(7, 1);
    GLCtx *g = d->g;
    float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
    if (area == 0 || area != area) return;
    int ccw = area > 0, front = g->frontface == GL_CCW ? ccw : !ccw;
    if (g->cull && (g->cullface == GL_FRONT_AND_BACK || (g->cullface == GL_BACK && !front) || (g->cullface == GL_FRONT && front))) return;
    float minx = a->x, maxx = a->x, miny = a->y, maxy = a->y;
    if (b->x < minx) minx = b->x; if (b->x > maxx) maxx = b->x; if (c->x < minx) minx = c->x; if (c->x > maxx) maxx = c->x;
    if (b->y < miny) miny = b->y; if (b->y > maxy) maxy = b->y; if (c->y < miny) miny = c->y; if (c->y > maxy) maxy = c->y;
    int x0 = (int)ffloor(minx), x1 = (int)ffloor(maxx) + 1, y0 = (int)ffloor(miny), y1 = (int)ffloor(maxy) + 1;
    if (x0 < d->x0) x0 = d->x0; if (y0 < d->y0) y0 = d->y0; if (x1 > d->x1) x1 = d->x1; if (y1 > d->y1) y1 = d->y1;
    if (x0 >= x1 || y0 >= y1) return;
    float inv = 1 / area;
    /* barycentric weights are linear in x and y: step them instead of recomputing per pixel */
    float w0dx = -(c->y - b->y) * inv, w1dx = -(a->y - c->y) * inv;
    float w0dy = (c->x - b->x) * inv, w1dy = (a->x - c->x) * inv;
    float px0 = x0 + 0.5f, py0 = y0 + 0.5f;
    float w0r = ((b->x - px0) * (c->y - py0) - (c->x - px0) * (b->y - py0)) * inv;
    float w1r = ((c->x - px0) * (a->y - py0) - (a->x - px0) * (c->y - py0)) * inv;
    /* flat on screen (2D drawing: every w is the same): no perspective division needed */
    int affine = a->iw == b->iw && b->iw == c->iw;
    if (d->span) { span_tri(d, a, b, c, x0, x1, y0, y1); return; }
    float vary[128];
    const float eps = -1e-6f;
    int nf = d->nf, early = g->depthtest && d->t.depth;
    for (int y = y0; y < y1; y++, w0r += w0dy, w1r += w1dy) {
        if (!(y & 7) && plat_ns() > late) return;
        float w0 = w0r, w1 = w1r;
        /* skip to where the row enters the triangle */
        int x = x0;
        for (; x < x1; x++, w0 += w0dx, w1 += w1dx) if (w0 >= eps && w1 >= eps && 1 - w0 - w1 >= eps) break;
        for (; x < x1; x++, w0 += w0dx, w1 += w1dx) {
            float w2 = 1 - w0 - w1;
            if (w0 < eps || w1 < eps || w2 < eps) break;          /* triangles are convex: the row is done */
            float z = w0 * a->z + w1 * b->z + w2 * c->z;
            if (z < 0 || z > 1) continue;
            if (early && !depth_pass(g->depthfunc, z, d->t.depth[y * d->t.w + x])) continue;
            if (affine) {
                float wc = a->iw ? 1 / a->iw : 0;
                for (int i = 0; i < nf; i++) vary[i] = (w0 * a->v[i] + w1 * b->v[i] + w2 * c->v[i]) * wc;
            } else {
                float iw = w0 * a->iw + w1 * b->iw + w2 * c->iw;
                float wc = iw ? 1 / iw : 0;
                for (int i = 0; i < nf; i++) vary[i] = (w0 * a->v[i] + w1 * b->v[i] + w2 * c->v[i]) * wc;
            }
            shade(d, x, y, z, vary, front);
        }
    }
}

/* ---- several cores: the triangles of a draw call are collected, then the picture is cut into strips and every core draws all triangles in its strips,
 * in the same order. No two cores ever touch the same pixel, so the picture is the same as with one. */
int cores(void); void spread(int n, void (*fn)(void *, int), void *arg);
typedef struct { Draw *d; int y0, h, n; float *mem; u32 slots; } Strips;
static void strip(void *x, int i) {
    Strips *s = x; Draw d = *s->d; int a = s->y0 + (int)((long long)s->h * i / s->n), b = s->y0 + (int)((long long)s->h * (i + 1) / s->n);
    d.bin = 0; d.y0 = a; d.y1 = b; if (s->mem) d.fmem = s->mem + (u32)i * s->slots;
    for (int k = 0; k < s->d->nbin; k++) { const u8 *q = s->d->bin + k * 3 * s->d->stride; const SVert *A = (const SVert *)q, *B = (const SVert *)(q + s->d->stride), *C = (const SVert *)(q + 2 * s->d->stride);
        if ((A->y < a && B->y < a && C->y < a) || (A->y > b && B->y > b && C->y > b)) continue;
        raster_tri(&d, A, B, C); }
}
static void flush_bin(Draw *d) {
    if (!d->bin || !d->nbin) return;
    int n = cores(), h = d->y1 - d->y0; Strips s = {d, d->y0, h, 1, 0, 0};
    if (n > 1 && d->area > 12000 && h >= 16) { s.n = n * 3; if (s.n > h / 4) s.n = h / 4; if (s.n > 48) s.n = 48; }
    if (s.n > 1 && !d->span) { s.slots = (d->p->fs->nslots + 31) & ~15u; s.mem = kmalloc((u32)s.n * s.slots * 4); if (!s.mem) s.n = 1; }
#ifdef QUADBENCH
    extern u64 glsw_px, glsw_flush[4]; u64 t0 = plat_ns(); glsw_flush[s.n > 1]++; glsw_flush[2] += (u64)d->nbin;
#endif
    if (s.n > 1) spread(s.n, strip, &s); else strip(&s, 0);
#ifdef QUADBENCH
    glsw_px += plat_ns() - t0; if (s.n < 2) glsw_flush[3] += plat_ns() - t0;
#endif
    kfree(s.mem); d->nbin = 0; d->area = 0;
}

/* Cut the polygon in[] at one plane: 0 is the near plane (z >= -w), 1 is "in front of the eye" (w > 0). */
static float side(const Vert *v, int plane) { return plane ? v->pos[3] - 1e-6f : v->pos[2] + v->pos[3]; }
static int cut(Draw *d, const Vert *const *in, int n, int plane, Vert *out) {
    int m = 0;
    for (int i = 0; i < n; i++) {
        const Vert *p = in[i], *q = in[(i + 1) % n];
        float dp = side(p, plane), dq = side(q, plane);
        if (dp >= 0) vcopy(&out[m++], p, d->nf);
        if ((dp >= 0) != (dq >= 0)) {
            /* always from the inside out, so two triangles that share the edge are cut at the very same point */
            const Vert *a = dp >= 0 ? p : q, *b = dp >= 0 ? q : p; float da = dp >= 0 ? dp : dq, db = dp >= 0 ? dq : dp, t = da / (da - db);
            Vert *o = &out[m++];
            for (int k = 0; k < 4; k++) o->pos[k] = a->pos[k] + (b->pos[k] - a->pos[k]) * t;
            for (int k = 0; k < d->nf; k++) o->v[k] = a->v[k] + (b->v[k] - a->v[k]) * t;
        }
    }
    return m;
}
static void draw_tri(Draw *d, const Vert *a, const Vert *b, const Vert *c) {
    const Vert *in[8] = {a, b, c};
    Vert one[8], two[8]; int n = 3;
    for (int plane = 0; plane < 2; plane++) {
        int out = 0;
        for (int i = 0; i < n; i++) if (!(side(in[i], plane) >= 0)) out++;
        if (out == n) return;
        if (!out) continue;
        Vert *to = plane ? two : one;
        n = cut(d, in, n, plane, to);
        for (int i = 0; i < n; i++) in[i] = &to[i];
    }
    if (n < 3) return;
    SVert s[8];
    for (int i = 0; i < n; i++) { to_screen(d, in[i], &s[i]); if (!(s[i].iw > 0)) return; }
    for (int i = 1; i + 1 < n; i++) {
        if (!d->bin) { raster_tri(d, &s[0], &s[i], &s[i + 1]); continue; }
        /* thrown away here already if nothing of it can be seen */
        const SVert *A = &s[0], *B = &s[i], *C = &s[i + 1]; GLCtx *g = d->g; float ar = (B->x - A->x) * (C->y - A->y) - (C->x - A->x) * (B->y - A->y); if (ar == 0 || ar != ar) continue;
        int front = g->frontface == GL_CCW ? ar > 0 : ar < 0; if (g->cull && (g->cullface == GL_FRONT_AND_BACK || (g->cullface == GL_BACK) == !front)) continue;
        float x0 = A->x, x1 = x0, y0 = A->y, y1 = y0; const SVert *q[2] = {B, C}; for (int k = 0; k < 2; k++) { if (q[k]->x < x0) x0 = q[k]->x; if (q[k]->x > x1) x1 = q[k]->x; if (q[k]->y < y0) y0 = q[k]->y; if (q[k]->y > y1) y1 = q[k]->y; }
        if (x1 < d->x0 || y1 < d->y0 || x0 > d->x1 || y0 > d->y1) continue;
        if (x0 < d->x0) x0 = d->x0; if (y0 < d->y0) y0 = d->y0; if (x1 > d->x1) x1 = d->x1; if (y1 > d->y1) y1 = d->y1; float seen = (x1 - x0) * (y1 - y0) / 2, half = (ar < 0 ? -ar : ar) / 2; d->area += (long long)(half < seen ? half : seen) + 16;
        if (d->nbin == d->bincap) flush_bin(d);
        const SVert *v3[3] = {A, B, C}; for (int k = 0; k < 3; k++) { SVert *o = (SVert *)(d->bin + (d->nbin * 3 + k) * d->stride); o->x = v3[k]->x; o->y = v3[k]->y; o->z = v3[k]->z; o->iw = v3[k]->iw; for (int m = 0; m < d->nf; m++) o->v[m] = v3[k]->v[m]; }
        d->nbin++;
    }
}

static void draw_line(Draw *d, const Vert *a, const Vert *b) {
    flush_bin(d);
    if (a->pos[3] <= 1e-6f || b->pos[3] <= 1e-6f) return;
    SVert s, e; to_screen(d, a, &s); to_screen(d, b, &e);
    float dx = e.x - s.x, dy = e.y - s.y, len = dx < 0 ? -dx : dx; float ady = dy < 0 ? -dy : dy; if (ady > len) len = ady;
    int steps = (int)len + 1;
    float vary[128];
    for (int i = 0; i <= steps; i++) {
        float t = (float)i / steps;
        int x = (int)ffloor(s.x + dx * t), y = (int)ffloor(s.y + dy * t);
        if (x < d->x0 || y < d->y0 || x >= d->x1 || y >= d->y1) continue;
        float iw = s.iw + (e.iw - s.iw) * t, wc = iw ? 1 / iw : 0;
        for (int k = 0; k < d->nf; k++) vary[k] = (s.v[k] + (e.v[k] - s.v[k]) * t) * wc;
        float z = s.z + (e.z - s.z) * t;
        if (z < 0 || z > 1) continue;
        shade(d, x, y, z, vary, 1);
    }
}

static int setup(GLCtx *g, Draw *d) {
    Program *p = getobj(g, GLO_PROGRAM, g->prog);
    if (!p || !p->linked) return 0;
    d->g = g; d->p = p; d->t = target(g, g->fb_draw);
    d->nf = p->nfloats;
    d->x0 = 0; d->y0 = 0; d->x1 = d->t.w; d->y1 = d->t.h;
    int vx0 = g->vx, vy0 = g->vy, vx1 = g->vx + g->vw, vy1 = g->vy + g->vh;
    if (vx0 > d->x0) d->x0 = vx0; if (vy0 > d->y0) d->y0 = vy0; if (vx1 < d->x1) d->x1 = vx1; if (vy1 < d->y1) d->y1 = vy1;
    if (d->x1 > d->t.w) d->x1 = d->t.w; if (d->y1 > d->t.h) d->y1 = d->t.h;
    if (g->scissor) {
        if (g->sx > d->x0) d->x0 = g->sx; if (g->sy > d->y0) d->y0 = g->sy;
        if (g->sx + g->sw < d->x1) d->x1 = g->sx + g->sw; if (g->sy + g->sh < d->y1) d->y1 = g->sy + g->sh;
    }
    if (d->x0 >= d->x1 || d->y0 >= d->y1) return 0;
    d->span = span_ok(d); setup_vertex(d);
    d->vmem = kmalloc((p->vs->nslots + 16) * 4);
    d->fmem = kmalloc((p->fs->nslots + 16) * 4);
    d->stride = 16 + d->nf * 4; d->bincap = 1024; d->nbin = 0; d->area = 0; d->bin = cores() > 1 ? kmalloc((u32)(d->bincap * 3 * d->stride)) : 0;      /* without room, triangles are drawn at once */
    if (d->vmem && d->fmem) return 1;
    kfree(d->bin);
    kfree(d->vmem); kfree(d->fmem); return 0;
}

/* a small cache: the same index is shaded once per instance */
#define VC 64
static void draw_common2(GLCtx *g, u32 mode, int count, const u8 *idx, u32 itype, int first, int instances);
#ifdef QUADBENCH
u64 glsw_time, glsw_px;
static void draw_common(GLCtx *g, u32 mode, int count, const u8 *idx, u32 itype, int first, int instances) { u64 t = plat_ns(); draw_common2(g, mode, count, idx, itype, first, instances); glsw_time += plat_ns() - t; }
#else
#define draw_common draw_common2
#endif
static void draw_common2(GLCtx *g, u32 mode, int count, const u8 *idx, u32 itype, int first, int instances) {
    Draw d;
    if (count <= 0 || !setup(g, &d)) return;
    Vert *cache = kmalloc(sizeof(Vert) * VC);
    u32 ckey[VC];
    if (!cache) { kfree(d.bin); kfree(d.vmem); kfree(d.fmem); return; }
    if (instances < 1) instances = 1;
    u64 stop = plat_ns() + 3000000000ull; late = stop;      /* nothing else in Tandem runs meanwhile, so one call may take 3 seconds at most */
    for (int inst = 0; inst < instances; inst++) {
        for (int i = 0; i < VC; i++) ckey[i] = 0xFFFFFFFFu;
        Vert tri[3]; int k = 0;
        Vert first_v, prev_v; int have_first = 0;
        if (plat_ns() > stop) break;
        for (int i = 0; i < count; i++) {
            if (!(i & 15) && plat_ns() > stop) break;
            u32 ix = idx ? (itype == GL_UNSIGNED_INT ? ((const u32 *)idx)[i] : itype == GL_UNSIGNED_SHORT ? ((const u16 *)idx)[i] : idx[i]) : (u32)(first + i);
            Vert *v = &cache[ix % VC];
            if (ckey[ix % VC] != ix) { run_vertex(&d, ix, inst, v); ckey[ix % VC] = ix; }
            switch (mode) {
            case GL_TRIANGLES:
                vcopy(&tri[k++], v, d.nf);
                if (k == 3) { draw_tri(&d, &tri[0], &tri[1], &tri[2]); k = 0; }
                break;
            case GL_TRIANGLE_STRIP:
                /* every new vertex makes a triangle with the two before it, alternating the winding */
                if (i >= 2) { if (i & 1) draw_tri(&d, &tri[1], &tri[0], v); else draw_tri(&d, &tri[0], &tri[1], v); }
                if (i == 0) tri[0] = *v; else if (i == 1) tri[1] = *v; else { tri[0] = tri[1]; tri[1] = *v; }
                break;
            case GL_TRIANGLE_FAN:
                if (!have_first) { first_v = *v; have_first = 1; }
                else if (i >= 2) draw_tri(&d, &first_v, &prev_v, v);
                prev_v = *v;
                break;
            case GL_LINES:
                vcopy(&tri[k++], v, d.nf);
                if (k == 2) { draw_line(&d, &tri[0], &tri[1]); k = 0; }
                break;
            case GL_LINE_STRIP: case GL_LINE_LOOP:
                if (!have_first) { first_v = *v; have_first = 1; }
                else draw_line(&d, &prev_v, v);
                prev_v = *v;
                if (mode == GL_LINE_LOOP && i == count - 1 && count > 2) draw_line(&d, v, &first_v);
                break;
            case GL_POINTS: {
                flush_bin(&d);
                if (v->pos[3] <= 1e-6f) break;
                SVert s; to_screen(&d, v, &s);
                int x = (int)ffloor(s.x), y = (int)ffloor(s.y);
                if (x >= d.x0 && y >= d.y0 && x < d.x1 && y < d.y1) { float vary[128]; for (int q = 0; q < d.nf; q++) vary[q] = v->v[q]; shade(&d, x, y, s.z, vary, 1); }
                break;
            }
            }
        }
    }
    flush_bin(&d); kfree(d.bin);
    kfree(cache); kfree(d.vmem); kfree(d.fmem);
}

#ifdef GLSW_STATS
void (*glsw_on_draw)(GLCtx *g, int count, u64 frags, int target);
#endif
void gl_DrawElements(GLCtx *g, u32 mode, int count, u32 type, u32 off, int instances) {
#ifdef GLSW_STATS
    u64 f0 = glsw_frags;
    struct T { GLCtx *g; int count; u64 f0; } t = {g, count, f0};
#endif
    Buffer *e = getobj(g, GLO_BUFFER, curvao(g)->ebuf);
    if (!e) return;
    int isz = type == GL_UNSIGNED_INT ? 4 : type == GL_UNSIGNED_SHORT ? 2 : 1;
    if (!e->data || count <= 0 || off >= e->size) return;
    if (off + (u64)count * isz > e->size) count = (int)((e->size - off) / isz);
    if (count <= 0) return;
    draw_common(g, mode, count, e->data + off, type, 0, instances);
#ifdef GLSW_STATS
    if (glsw_on_draw) glsw_on_draw(g, t.count, glsw_frags - t.f0, (int)g->fb_draw);
#endif
}
void gl_DrawArrays(GLCtx *g, u32 mode, int first, int count, int instances) { draw_common(g, mode, count, 0, 0, first, instances); }
