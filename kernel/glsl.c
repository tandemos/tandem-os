/* Tandem OS - GLSL ES 1.00 compiler and shader interpreter. See glsl.h. */
#include "glsl.h"

/* ================= maths (the kernel has no libm) ================= */

#define PI 3.14159265358979f
static float g_abs(float x) { return x < 0 ? -x : x; }
static float g_floor(float x) {
    if (x != x || x > 8388608.0f || x < -8388608.0f) return x;
    float t = (float)(long long)x;
    return t > x ? t - 1 : t;
}
static float g_sqrt(float x) { return x <= 0 ? 0 : __builtin_sqrtf(x); }
static float g_sin(float x) {
    x = x - 2 * PI * g_floor(x / (2 * PI) + 0.5f);            /* -pi..pi */
    float s = x < 0 ? -1 : 1; x = g_abs(x);
    if (x > PI / 2) x = PI - x;                                 /* 0..pi/2 */
    float x2 = x * x;
    return s * x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42 * (1 - x2 / 72 * (1 - x2 / 110)))));
}
static float g_cos(float x) { return g_sin(x + PI / 2); }
static float g_atan(float x) {                                  /* atan on all reals */
    float s = x < 0 ? -1 : 1; x = g_abs(x);
    int inv = x > 1; if (inv) x = 1 / x;
    int red = x > 0.2679492f;                                   /* tan(pi/12) */
    if (red) x = (x * 1.7320508f - 1) / (x + 1.7320508f);
    float x2 = x * x;
    float r = x * (1 - x2 / 3 * (1 - x2 * 3 / 5 * (1 - x2 * 5 / 7 * (1 - x2 * 7 / 9))));
    if (red) r += PI / 6;
    if (inv) r = PI / 2 - r;
    return s * r;
}
static float g_atan2(float y, float x) {
    if (x > 0) return g_atan(y / x);
    if (x < 0) return g_atan(y / x) + (y >= 0 ? PI : -PI);
    return y > 0 ? PI / 2 : y < 0 ? -PI / 2 : 0;
}
static float g_asin(float x) { if (x >= 1) return PI / 2; if (x <= -1) return -PI / 2; return g_atan(x / g_sqrt(1 - x * x)); }
static float g_acos(float x) { return PI / 2 - g_asin(x); }
static float g_exp2(float x) {
    if (x > 127) return 3.4e38f;
    if (x < -126) return 0;
    float f = g_floor(x), r = x - f;                            /* 2^f * 2^r, r in 0..1 */
    union { float f; u32 u; } b; b.u = (u32)((int)f + 127) << 23;
    float p = 1 + r * (0.6931472f + r * (0.2402265f + r * (0.0555041f + r * (0.0096181f + r * 0.0013334f))));
    return b.f * p;
}
static float g_log2(float x) {
    if (x <= 0) return -3.4e38f;
    union { float f; u32 u; } b; b.f = x;
    int e = (int)((b.u >> 23) & 255) - 127;
    b.u = (b.u & 0x007FFFFF) | 0x3F800000;                      /* mantissa in 1..2 */
    float m = b.f, t = (m - 1) / (m + 1), t2 = t * t;
    float l = 2 * t * (1 + t2 / 3 + t2 * t2 / 5 + t2 * t2 * t2 / 7 + t2 * t2 * t2 * t2 / 9);
    return e + l * 1.4426950f;
}
static float g_exp(float x) { return g_exp2(x * 1.4426950f); }
static float g_log(float x) { return g_log2(x) * 0.6931472f; }
static float g_pow(float x, float y) {
    if (y == 0) return 1;
    if (x == 0) return 0;
    if (x < 0) { float iy = g_floor(y); if (iy != y) return 0; float r = g_exp2(y * g_log2(-x)); return ((long long)iy & 1) ? -r : r; }
    return g_exp2(y * g_log2(x));
}

/* ================= arena ================= */

typedef struct Blk { struct Blk *next; u32 used, cap; } Blk;
static void *arena_alloc(void **arena, u32 n) {
    n = (n + 7) & ~7u;
    Blk *b = *arena;
    if (!b || b->used + n > b->cap) {
        u32 cap = n > 65536 ? n : 65536;
        Blk *nb = kmalloc(sizeof(Blk) + cap);
        if (!nb) return 0;
        nb->next = b; nb->used = 0; nb->cap = cap;
        *arena = b = nb;
    }
    void *p = (u8 *)(b + 1) + b->used;
    b->used += n;
    memset(p, 0, n);
    return p;
}
static void arena_free(void *arena) { Blk *b = arena; while (b) { Blk *n = b->next; kfree(b); b = n; } }

/* ================= the tree ================= */

enum {
    N_NUM, N_VAR, N_SWZ, N_INDEX, N_CALL, N_BUILTIN, N_CTOR, N_UN, N_BIN, N_ASSIGN, N_TERN, N_SEQ,
    N_PREINC, N_POSTINC, N_BLOCK, N_IF, N_FOR, N_WHILE, N_DO, N_RET, N_BREAK, N_CONT, N_DISCARD, N_EXPR, N_NOP,
    N_AND, N_OR
};

struct GNode {
    u8 kind, op;
    GType ty;
    float num;
    u32 slot;                 /* N_VAR: where the variable is */
    u8 swz[4], nswz;          /* N_SWZ */
    int bi;                   /* N_BUILTIN: which */
    GFunc *fn;                /* N_CALL */
    GNode *a, *b, *c, *d;     /* children: lhs/rhs, cond/then/else, for init/cond/step/body */
    GNode **list; int n;      /* arguments, block statements */
};

struct GFunc {
    char name[48];
    GType ret;
    int np;
    GType pt[16];
    u8 pq[16];                /* 0 in, 1 out, 2 inout */
    u32 pslot[16];
    u32 retslot;
    GNode *body;
    GFunc *next;
};

/* ================= preprocessor ================= */

typedef struct { char name[48]; char val[96]; } Macro;

static int is_id(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

/* Comments out, line continuations out, #version/#extension/#pragma dropped, #define/#ifdef/#if 0/1 handled. */
static char *preprocess(const char *src, int frag, char *log) {
    int n = slen(src);
    char *out = kmalloc(n * 2 + 8192), *o = out;
    if (!out) return 0;
    char *end = out + n * 2 + 8000;                            /* replaced names can make it longer than the source */
    Macro mac[32]; int nm = 0;
    scpy(mac[nm].name, "GL_ES", 48); scpy(mac[nm++].val, "1", 96);
    scpy(mac[nm].name, "__VERSION__", 48); scpy(mac[nm++].val, "100", 96);
    if (frag) { scpy(mac[nm].name, "GL_FRAGMENT_PRECISION_HIGH", 48); scpy(mac[nm++].val, "1", 96); }
    int skip[32], depth = 0;    /* skip[d] = 1 when this #if level is false */
    const char *p = src;
    while (*p) {
        /* one line, comments removed */
        char line[1024]; int ln = 0;
        while (*p && *p != '\n') {
            if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; break; }
            if (p[0] == '/' && p[1] == '*') { p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) { if (*p == '\n' && ln < 1000) line[ln++] = ' '; p++; } if (*p) p += 2; continue; }
            if (p[0] == '\\' && p[1] == '\n') { p += 2; continue; }
            if (ln < 1000) line[ln++] = *p;
            p++;
        }
        if (*p == '\n') p++;
        line[ln] = 0;
        char *l = line; while (*l == ' ' || *l == '\t' || *l == '\r') l++;
        int off = 0; for (int d = 0; d < depth; d++) off |= skip[d];
        if (*l == '#') {
            l++; while (*l == ' ' || *l == '\t') l++;
            char dir[16]; int k = 0; while (is_id(*l) && k < 15) dir[k++] = *l++; dir[k] = 0;
            while (*l == ' ' || *l == '\t') l++;
            char arg[48]; k = 0; while (is_id(*l) && k < 47) arg[k++] = *l++; arg[k] = 0;
            int def = 0; for (int i = 0; i < nm; i++) if (!scmp(mac[i].name, arg)) def = 1;
            if (!scmp(dir, "ifdef") || !scmp(dir, "ifndef")) {
                if (depth < 32) skip[depth++] = !scmp(dir, "ifdef") ? !def : def;
            } else if (!scmp(dir, "if")) {
                int v = arg[0] >= '0' && arg[0] <= '9' ? katoi(arg) : 0;
                if (!scmp(arg, "defined")) { while (*l == ' ' || *l == '(') l++; char a2[48]; k = 0; while (is_id(*l) && k < 47) a2[k++] = *l++; a2[k] = 0; v = 0; for (int i = 0; i < nm; i++) if (!scmp(mac[i].name, a2)) v = 1; }
                else for (int i = 0; i < nm; i++) if (!scmp(mac[i].name, arg)) v = katoi(mac[i].val);
                if (depth < 32) skip[depth++] = !v;
            } else if (!scmp(dir, "else")) { if (depth) skip[depth - 1] = !skip[depth - 1]; }
            else if (!scmp(dir, "elif")) { if (depth) skip[depth - 1] = 1; }
            else if (!scmp(dir, "endif")) { if (depth) depth--; }
            else if (!off && !scmp(dir, "define") && arg[0] && nm < 32) {
                while (*l == ' ' || *l == '\t') l++;
                scpy(mac[nm].name, arg, 48); scpy(mac[nm].val, l, 96); nm++;
            }
            if (o < end) *o++ = '\n';
            continue;
        }
        if (off) { if (o < end) *o++ = '\n'; continue; }
        /* copy, replacing macros */
        for (char *q = l; *q;) {
            if (is_id(*q) && (q == l || !is_id(q[-1]))) {
                char id[48]; int k = 0; char *s = q; while (is_id(*q) && k < 47) id[k++] = *q++; id[k] = 0;
                int hit = -1; for (int i = 0; i < nm; i++) if (!scmp(mac[i].name, id)) hit = i;
                if (hit >= 0) { for (char *v = mac[hit].val; *v; v++) if (o < end) *o++ = *v; }
                else while (s < q) { if (o < end) *o++ = *s; s++; }
            } else { if (o < end) *o++ = *q; q++; }
        }
        if (o < end) *o++ = '\n';
    }
    *o = 0;
    if (o >= end) scpy(log, "the shader is too long", 256);
    return out;
}

/* ================= tokens ================= */

enum { K_EOF, K_ID, K_NUM, K_OP };
typedef struct { u8 k; char s[48]; float v; int isint; } Tok;

typedef struct {
    const char *p;
    Tok t, peek; int haspeek;
    GShader *sh;
    char *err;
    int line;
    /* scopes */
    struct { char name[48]; u32 var; int depth; } sym[1024];
    int nsym, depth, nest;                /* nest: how deep the parser is in itself */
    GFunc *funcs;
    GFunc *cur;                /* the function being parsed */
    int loop;
} P;

static void perr(P *ps, const char *msg) {
    if (ps->err[0]) return;
    fmt(ps->err, 256, "line %d: %s (near '%s')", ps->line, msg, ps->t.s);
}

static void lex(P *ps, Tok *t) {
    const char *p = ps->p;
    for (;;) { while (*p == ' ' || *p == '\t' || *p == '\r') p++; if (*p == '\n') { ps->line++; p++; continue; } break; }
    memset(t, 0, sizeof *t);
    if (!*p) { t->k = K_EOF; ps->p = p; return; }
    if (is_id(*p) && !(*p >= '0' && *p <= '9')) {
        int k = 0; while (is_id(*p)) { if (k < 47) t->s[k++] = *p; p++; }
        t->k = K_ID;
    } else if ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] >= '0' && p[1] <= '9')) {
        double v = 0; int isint = 1, k = 0;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            p += 2;
            for (;;) { int c = *p, d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (d < 0) break; v = v * 16 + d; p++; }
        } else {
            while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
            if (*p == '.') { isint = 0; p++; double f = 0.1; while (*p >= '0' && *p <= '9') { v += (*p++ - '0') * f; f *= 0.1; } }
            if (*p == 'e' || *p == 'E') {
                isint = 0; p++; int neg = 0; if (*p == '-') { neg = 1; p++; } else if (*p == '+') p++;
                int e = 0; while (*p >= '0' && *p <= '9') e = e * 10 + (*p++ - '0');
                while (e--) v = neg ? v / 10 : v * 10;
            }
            if (*p == 'f' || *p == 'F') { isint = 0; p++; }
        }
        t->k = K_NUM; t->v = (float)v; t->isint = isint;
        fmt(t->s, 48, "%d", (int)v); (void)k;
    } else {
        static const char *ops[] = {"<<=", ">>=", "++", "--", "<=", ">=", "==", "!=", "&&", "||", "^^", "+=", "-=", "*=", "/=",
            "%=", "&=", "|=", "^=", "<<", ">>", 0};
        t->k = K_OP;
        for (int i = 0; ops[i]; i++) { int l = slen(ops[i]); if (!sncmp(p, ops[i], l)) { scpy(t->s, ops[i], 4); p += l; goto done; } }
        t->s[0] = *p++; t->s[1] = 0;
    }
done:
    ps->p = p;
}
static void next(P *ps) { if (ps->haspeek) { ps->t = ps->peek; ps->haspeek = 0; } else lex(ps, &ps->t); }
static Tok *peek(P *ps) { if (!ps->haspeek) { lex(ps, &ps->peek); ps->haspeek = 1; } return &ps->peek; }
static int is(P *ps, const char *s) { return (ps->t.k == K_OP || ps->t.k == K_ID) && !scmp(ps->t.s, s); }
static int accept(P *ps, const char *s) { if (is(ps, s)) { next(ps); return 1; } return 0; }
static void expect(P *ps, const char *s) { if (!accept(ps, s)) { char b[64]; fmt(b, 64, "expected '%s'", s); perr(ps, b); } }

/* ================= types ================= */

static const GType T_VOID = {GT_VOID, 0, 0, 0}, T_F = {GT_FLOAT, 1, 1, 0}, T_I = {GT_INT, 1, 1, 0}, T_B = {GT_BOOL, 1, 1, 0};
static GType mkty(int base, int rows, int cols) { GType t = {(u8)base, (u8)rows, (u8)cols, 0}; return t; }

static int parse_typename(const char *s, GType *t) {
    static const struct { const char *n; u8 b, r, c; } T[] = {
        {"void", GT_VOID, 0, 0}, {"float", GT_FLOAT, 1, 1}, {"int", GT_INT, 1, 1}, {"bool", GT_BOOL, 1, 1},
        {"vec2", GT_FLOAT, 2, 1}, {"vec3", GT_FLOAT, 3, 1}, {"vec4", GT_FLOAT, 4, 1},
        {"ivec2", GT_INT, 2, 1}, {"ivec3", GT_INT, 3, 1}, {"ivec4", GT_INT, 4, 1},
        {"bvec2", GT_BOOL, 2, 1}, {"bvec3", GT_BOOL, 3, 1}, {"bvec4", GT_BOOL, 4, 1},
        {"mat2", GT_FLOAT, 2, 2}, {"mat3", GT_FLOAT, 3, 3}, {"mat4", GT_FLOAT, 4, 4},
        {"sampler2D", GT_SAMPLER, 1, 1}, {"samplerCube", GT_SAMPLER, 1, 1}, {0, 0, 0, 0}};
    for (int i = 0; T[i].n; i++) if (!scmp(s, T[i].n)) { *t = mkty(T[i].b, T[i].r, T[i].c); return 1; }
    return 0;
}
static int tsize(GType t) { return t.rows * t.cols; }

/* ================= symbols ================= */

static GVar *newvar(P *ps, const char *name, GType ty, int qual) {
    GShader *sh = ps->sh;
    if (sh->nvars >= GLSL_MAXVARS) { perr(ps, "too many variables"); return &sh->vars[0]; }
    GVar *v = &sh->vars[sh->nvars];
    scpy(v->name, name, 48); v->ty = ty; v->qual = qual; v->slot = sh->nslots;
    if (glsl_size(ty) > 65536 || sh->nslots + glsl_size(ty) > 65536) { perr(ps, "too much memory for variables"); v->ty = mkty(GT_FLOAT, 1, 1); v->slot = 0; sh->nvars++; return v; }
    sh->nslots += glsl_size(ty);
    if (ps->nsym < 1024) { scpy(ps->sym[ps->nsym].name, name, 48); ps->sym[ps->nsym].var = sh->nvars; ps->sym[ps->nsym].depth = ps->depth; ps->nsym++; }
    sh->nvars++;
    return v;
}
static GVar *lookup(P *ps, const char *name) {
    for (int i = ps->nsym - 1; i >= 0; i--) if (!scmp(ps->sym[i].name, name)) return &ps->sh->vars[ps->sym[i].var];
    return 0;
}
static void scope_in(P *ps) { ps->depth++; }
static void scope_out(P *ps) { while (ps->nsym && ps->sym[ps->nsym - 1].depth >= ps->depth) ps->nsym--; ps->depth--; }

static GNode *nn(P *ps, int kind) { GNode *n = arena_alloc(&ps->sh->arena, sizeof(GNode)); if (!n) { perr(ps, "out of memory"); static GNode z; return &z; } n->kind = kind; return n; }
static GNode **nlist(P *ps, int n) { return arena_alloc(&ps->sh->arena, (n ? n : 1) * sizeof(GNode *)); }

/* ================= builtins ================= */

enum {
    B_RADIANS, B_DEGREES, B_SIN, B_COS, B_TAN, B_ASIN, B_ACOS, B_ATAN, B_POW, B_EXP, B_LOG, B_EXP2, B_LOG2, B_SQRT, B_INVSQRT,
    B_ABS, B_SIGN, B_FLOOR, B_CEIL, B_FRACT, B_MOD, B_MIN, B_MAX, B_CLAMP, B_MIX, B_STEP, B_SMOOTH, B_LENGTH, B_DISTANCE,
    B_DOT, B_CROSS, B_NORMALIZE, B_FACEFWD, B_REFLECT, B_REFRACT, B_MATCOMP, B_LESS, B_LEQ, B_GREATER, B_GEQ, B_EQ, B_NEQ,
    B_ANY, B_ALL, B_NOT, B_TEX, B_TEXPROJ, B_TEXLOD, B_TEXCUBE, B_ROUND, B_TRUNC, B_DFDX, B_DFDY, B_FWIDTH, B_COUNT
};
static const char *BNAMES[] = {"radians", "degrees", "sin", "cos", "tan", "asin", "acos", "atan", "pow", "exp", "log", "exp2",
    "log2", "sqrt", "inversesqrt", "abs", "sign", "floor", "ceil", "fract", "mod", "min", "max", "clamp", "mix", "step",
    "smoothstep", "length", "distance", "dot", "cross", "normalize", "faceforward", "reflect", "refract", "matrixCompMult",
    "lessThan", "lessThanEqual", "greaterThan", "greaterThanEqual", "equal", "notEqual", "any", "all", "not", "texture2D",
    "texture2DProj", "texture2DLod", "textureCube", "round", "trunc", "dFdx", "dFdy", "fwidth", 0};

static GType builtin_type(int b, GNode **a, int n) {
    GType t0 = n ? a[0]->ty : T_F;
    switch (b) {
    case B_LENGTH: case B_DISTANCE: case B_DOT: return T_F;
    case B_CROSS: return mkty(GT_FLOAT, 3, 1);
    case B_LESS: case B_LEQ: case B_GREATER: case B_GEQ: case B_EQ: case B_NEQ: case B_NOT: return mkty(GT_BOOL, t0.rows, 1);
    case B_ANY: case B_ALL: return T_B;
    case B_TEX: case B_TEXPROJ: case B_TEXLOD: case B_TEXCUBE: return mkty(GT_FLOAT, 4, 1);
    case B_STEP: case B_SMOOTH: { GType t = a[n - 1]->ty; t.arr = 0; return t; }
    default: {
        /* the widest argument decides (min(vec3, float) is a vec3) */
        GType t = t0;
        for (int i = 1; i < n; i++) if (tsize(a[i]->ty) > tsize(t)) t = a[i]->ty;
        t.arr = 0;
        if (t.base == GT_INT && b != B_ABS && b != B_SIGN && b != B_MIN && b != B_MAX && b != B_CLAMP) t.base = GT_FLOAT;
        return t;
    }
    }
}

/* ================= expressions ================= */

static GNode *expr(P *ps);
static GNode *assign_expr(P *ps);

static int swz_index(char c) {
    switch (c) {
    case 'x': case 'r': case 's': return 0;
    case 'y': case 'g': case 't': return 1;
    case 'z': case 'b': case 'p': return 2;
    case 'w': case 'a': case 'q': return 3;
    }
    return -1;
}

static GFunc *find_func(P *ps, const char *name, GNode **a, int n) {
    GFunc *best = 0;
    for (GFunc *f = ps->funcs; f; f = f->next) {
        if (scmp(f->name, name) || f->np != n) continue;
        int ok = 1;
        for (int i = 0; i < n; i++) if (f->pt[i].rows != a[i]->ty.rows || f->pt[i].cols != a[i]->ty.cols) ok = 0;
        if (ok) return f;
        if (!best) best = f;
    }
    return best;
}

static GNode *call_or_ctor(P *ps, const char *name) {
    GNode *args[16]; int n = 0;
    expect(ps, "(");
    if (is(ps, "void")) next(ps);
    if (!is(ps, ")")) {
        do { if (n < 16) args[n++] = assign_expr(ps); else assign_expr(ps); } while (accept(ps, ","));
    }
    expect(ps, ")");
    GType ct;
    if (parse_typename(name, &ct)) {
        GNode *c = nn(ps, N_CTOR); c->ty = ct; c->n = n; c->list = nlist(ps, n);
        for (int i = 0; i < n; i++) c->list[i] = args[i];
        return c;
    }
    for (int b = 0; BNAMES[b]; b++) if (!scmp(BNAMES[b], name)) {
        if (!find_func(ps, name, args, n)) {
            GNode *c = nn(ps, N_BUILTIN); c->bi = b; c->n = n; c->list = nlist(ps, n);
            for (int i = 0; i < n; i++) c->list[i] = args[i];
            c->ty = builtin_type(b, args, n);
            return c;
        }
    }
    GFunc *f = find_func(ps, name, args, n);
    if (!f) { char b[80]; fmt(b, 80, "no function '%s'", name); perr(ps, b); return nn(ps, N_NOP); }
    GNode *c = nn(ps, N_CALL); c->fn = f; c->ty = f->ret; c->n = n; c->list = nlist(ps, n);
    for (int i = 0; i < n; i++) c->list[i] = args[i];
    return c;
}

static GNode *primary(P *ps) {
    if (ps->t.k == K_NUM) {
        GNode *n = nn(ps, N_NUM); n->num = ps->t.v; n->ty = ps->t.isint ? T_I : T_F; next(ps); return n;
    }
    if (accept(ps, "(")) { GNode *e = expr(ps); expect(ps, ")"); return e; }
    if (ps->t.k == K_ID) {
        char name[48]; scpy(name, ps->t.s, 48);
        if (!scmp(name, "true") || !scmp(name, "false")) { GNode *n = nn(ps, N_NUM); n->num = name[0] == 't'; n->ty = T_B; next(ps); return n; }
        next(ps);
        if (is(ps, "(")) return call_or_ctor(ps, name);
        GVar *v = lookup(ps, name);
        if (!v) { char b[80]; fmt(b, 80, "unknown name '%s'", name); perr(ps, b); return nn(ps, N_NOP); }
        GNode *n = nn(ps, N_VAR); n->slot = v->slot; n->ty = v->ty;
        return n;
    }
    perr(ps, "expected an expression");
    next(ps);
    return nn(ps, N_NOP);
}

static GNode *postfix(P *ps) {
    GNode *e = primary(ps);
    for (;;) {
        if (accept(ps, ".")) {
            const char *s = ps->t.s; int n = slen(s);
            GNode *w = nn(ps, N_SWZ); w->a = e; w->nswz = n > 4 ? 4 : n;
            for (int i = 0; i < w->nswz; i++) { int k = swz_index(s[i]); if (k < 0 || k >= e->ty.rows) perr(ps, "bad swizzle"); w->swz[i] = k < 0 ? 0 : k; }
            w->ty = mkty(e->ty.base, w->nswz, 1);
            next(ps);
            e = w;
        } else if (accept(ps, "[")) {
            GNode *ix = nn(ps, N_INDEX); ix->a = e; ix->b = expr(ps); expect(ps, "]");
            GType t = e->ty;
            if (t.arr) t.arr = 0;                          /* an array element */
            else if (t.cols > 1) { t.cols = 1; }           /* a matrix column */
            else t.rows = 1;                               /* a vector component */
            ix->ty = t;
            e = ix;
        } else if (is(ps, "++") || is(ps, "--")) {
            GNode *p = nn(ps, N_POSTINC); p->a = e; p->op = ps->t.s[0]; p->ty = e->ty; next(ps); e = p;
        } else break;
    }
    return e;
}

static GNode *unary2(P *ps);
static int deep(P *ps) { if (ps->nest < 200) return 0; perr(ps, "nested too deeply"); next(ps); return 1; }
static GNode *unary(P *ps) { if (deep(ps)) return nn(ps, N_NOP); ps->nest++; GNode *n = unary2(ps); ps->nest--; return n; }
static GNode *unary2(P *ps) {
    if (is(ps, "++") || is(ps, "--")) { GNode *p = nn(ps, N_PREINC); p->op = ps->t.s[0]; next(ps); p->a = unary(ps); p->ty = p->a->ty; return p; }
    if (is(ps, "-") || is(ps, "!") || is(ps, "+") || is(ps, "~")) {
        char op = ps->t.s[0]; next(ps);
        GNode *a = unary(ps);
        if (op == '+') return a;
        GNode *u = nn(ps, N_UN); u->op = op; u->a = a; u->ty = a->ty; return u;
    }
    return postfix(ps);
}

static int prec(const char *s) {
    if (!scmp(s, "*") || !scmp(s, "/") || !scmp(s, "%")) return 10;
    if (!scmp(s, "+") || !scmp(s, "-")) return 9;
    if (!scmp(s, "<<") || !scmp(s, ">>")) return 8;
    if (!scmp(s, "<") || !scmp(s, ">") || !scmp(s, "<=") || !scmp(s, ">=")) return 7;
    if (!scmp(s, "==") || !scmp(s, "!=")) return 6;
    if (!scmp(s, "&")) return 5;
    if (!scmp(s, "^")) return 4;
    if (!scmp(s, "|")) return 3;
    if (!scmp(s, "&&")) return 2;
    if (!scmp(s, "^^")) return 1;
    if (!scmp(s, "||")) return 0;
    return -1;
}
static u8 opcode(const char *s) {
    if (!scmp(s, "<=")) return 'l'; if (!scmp(s, ">=")) return 'g';
    if (!scmp(s, "==")) return 'e'; if (!scmp(s, "!=")) return 'n';
    if (!scmp(s, "&&")) return 'A'; if (!scmp(s, "||")) return 'O'; if (!scmp(s, "^^")) return 'X';
    return (u8)s[0];
}

static GType bin_type(GNode *a, GNode *b, u8 op) {
    if (op == '<' || op == '>' || op == 'l' || op == 'g' || op == 'e' || op == 'n' || op == 'A' || op == 'O' || op == 'X') return T_B;
    GType x = a->ty, y = b->ty;
    if (op == '*') {
        if (x.cols > 1 && y.cols > 1) return mkty(GT_FLOAT, x.rows, y.cols);      /* mat * mat */
        if (x.cols > 1 && y.cols == 1 && y.rows > 1) return mkty(GT_FLOAT, x.rows, 1);   /* mat * vec */
        if (y.cols > 1 && x.cols == 1 && x.rows > 1) return mkty(GT_FLOAT, y.cols, 1);   /* vec * mat */
    }
    GType t = tsize(x) >= tsize(y) ? x : y;
    t.arr = 0;
    return t;
}

static GNode *binary(P *ps, int minp) {
    GNode *a = unary(ps);
    for (;;) {
        if (ps->t.k != K_OP) break;
        int p = prec(ps->t.s);
        if (p < 0 || p < minp) break;
        u8 op = opcode(ps->t.s);
        next(ps);
        GNode *b = binary(ps, p + 1);
        GNode *n = nn(ps, op == 'A' ? N_AND : op == 'O' ? N_OR : N_BIN);
        n->op = op; n->a = a; n->b = b; n->ty = bin_type(a, b, op);
        a = n;
    }
    return a;
}

static GNode *cond_expr(P *ps) {
    GNode *c = binary(ps, 0);
    if (accept(ps, "?")) {
        GNode *t = nn(ps, N_TERN); t->a = c; t->b = assign_expr(ps); expect(ps, ":"); t->c = assign_expr(ps); t->ty = t->b->ty;
        return t;
    }
    return c;
}

static GNode *assign2(P *ps);
static GNode *assign_expr(P *ps) { if (deep(ps)) return nn(ps, N_NOP); ps->nest++; GNode *n = assign2(ps); ps->nest--; return n; }
static GNode *assign2(P *ps) {
    GNode *l = cond_expr(ps);
    static const char *aops[] = {"=", "+=", "-=", "*=", "/=", 0};
    for (int i = 0; aops[i]; i++) if (is(ps, aops[i])) {
        next(ps);
        GNode *a = nn(ps, N_ASSIGN); a->op = aops[i][0]; a->a = l; a->b = assign_expr(ps); a->ty = l->ty;
        return a;
    }
    return l;
}

static GNode *expr(P *ps) {
    GNode *e = assign_expr(ps);
    while (accept(ps, ",")) { GNode *s = nn(ps, N_SEQ); s->a = e; s->b = assign_expr(ps); s->ty = s->b->ty; e = s; }
    return e;
}

/* ================= statements and declarations ================= */

static GNode *statement(P *ps);

static int is_type_start(P *ps) {
    GType t;
    return ps->t.k == K_ID && (parse_typename(ps->t.s, &t) || !scmp(ps->t.s, "const") || !scmp(ps->t.s, "highp") ||
        !scmp(ps->t.s, "mediump") || !scmp(ps->t.s, "lowp") || !scmp(ps->t.s, "invariant"));
}
static void skip_precision(P *ps) { while (is(ps, "highp") || is(ps, "mediump") || is(ps, "lowp") || is(ps, "invariant")) next(ps); }

/* "float a = 1.0, b[3];" -> assignments for the initialisers (a block of N_EXPR). */
static GNode *declaration(P *ps, int qual, GType ty) {
    GNode *blk = nn(ps, N_BLOCK); GNode *items[32]; int n = 0;
    do {
        if (ps->t.k != K_ID) { perr(ps, "expected a name"); break; }
        char name[48]; scpy(name, ps->t.s, 48); next(ps);
        GType t = ty;
        if (accept(ps, "[")) {
            GNode *sz = cond_expr(ps); expect(ps, "]");
            t.arr = sz->kind == N_NUM ? (u16)sz->num : 1;
            if (sz->kind != N_NUM) {
                /* a constant like N: look for its value */
                t.arr = 8;
            }
        }
        GVar *v = newvar(ps, name, t, qual);
        if (accept(ps, "=")) {
            GNode *a = nn(ps, N_ASSIGN); a->op = '='; a->a = nn(ps, N_VAR); a->a->slot = v->slot; a->a->ty = t;
            a->b = assign_expr(ps); a->ty = t;
            GNode *e = nn(ps, N_EXPR); e->a = a;
            if (n < 32) items[n++] = e;
        }
    } while (accept(ps, ","));
    expect(ps, ";");
    blk->n = n; blk->list = nlist(ps, n);
    for (int i = 0; i < n; i++) blk->list[i] = items[i];
    return blk;
}

static GNode *block(P *ps) {
    GNode *items[512]; int n = 0;
    expect(ps, "{");
    scope_in(ps);
    while (!is(ps, "}") && ps->t.k != K_EOF && !ps->err[0]) { GNode *s = statement(ps); if (n < 512) items[n++] = s; }
    scope_out(ps);
    expect(ps, "}");
    GNode *b = nn(ps, N_BLOCK); b->n = n; b->list = nlist(ps, n);
    for (int i = 0; i < n; i++) b->list[i] = items[i];
    return b;
}

static GNode *statement2(P *ps);
static GNode *statement(P *ps) { if (deep(ps)) return nn(ps, N_NOP); ps->nest += 4; GNode *n = statement2(ps); ps->nest -= 4; return n; }
static GNode *statement2(P *ps) {
    if (is(ps, "{")) return block(ps);
    if (accept(ps, ";")) return nn(ps, N_NOP);
    if (accept(ps, "if")) {
        GNode *n = nn(ps, N_IF); expect(ps, "("); n->a = expr(ps); expect(ps, ")");
        n->b = statement(ps);
        if (accept(ps, "else")) n->c = statement(ps);
        return n;
    }
    if (accept(ps, "for")) {
        GNode *n = nn(ps, N_FOR); expect(ps, "(");
        scope_in(ps);
        if (is_type_start(ps)) { int q = accept(ps, "const") ? GQ_CONST : 0; skip_precision(ps); GType t; parse_typename(ps->t.s, &t); next(ps); n->a = declaration(ps, q, t); }
        else { if (!is(ps, ";")) { GNode *e = nn(ps, N_EXPR); e->a = expr(ps); n->a = e; } expect(ps, ";"); }
        if (!is(ps, ";")) n->b = expr(ps);
        expect(ps, ";");
        if (!is(ps, ")")) n->c = expr(ps);
        expect(ps, ")");
        ps->loop++; n->d = statement(ps); ps->loop--;
        scope_out(ps);
        return n;
    }
    if (accept(ps, "while")) {
        GNode *n = nn(ps, N_WHILE); expect(ps, "("); n->b = expr(ps); expect(ps, ")");
        ps->loop++; n->d = statement(ps); ps->loop--;
        return n;
    }
    if (accept(ps, "do")) {
        GNode *n = nn(ps, N_DO);
        ps->loop++; n->d = statement(ps); ps->loop--;
        expect(ps, "while"); expect(ps, "("); n->b = expr(ps); expect(ps, ")"); expect(ps, ";");
        return n;
    }
    if (accept(ps, "return")) {
        GNode *n = nn(ps, N_RET);
        if (!is(ps, ";")) { n->a = expr(ps); n->slot = ps->cur ? ps->cur->retslot : 0; n->ty = ps->cur ? ps->cur->ret : T_VOID; }
        expect(ps, ";");
        return n;
    }
    if (accept(ps, "break")) { expect(ps, ";"); return nn(ps, N_BREAK); }
    if (accept(ps, "continue")) { expect(ps, ";"); return nn(ps, N_CONT); }
    if (accept(ps, "discard")) { expect(ps, ";"); ps->sh->uses_discard = 1; return nn(ps, N_DISCARD); }
    if (is_type_start(ps)) {
        int q = accept(ps, "const") ? GQ_CONST : 0;
        skip_precision(ps);
        GType t; if (!parse_typename(ps->t.s, &t)) { perr(ps, "expected a type"); next(ps); return nn(ps, N_NOP); }
        next(ps);
        /* "vec3(1.0);" as a statement is an expression, not a declaration */
        if (is(ps, "(")) {
            char tn[48]; scpy(tn, "", 48);
            perr(ps, "unexpected constructor statement");
            return nn(ps, N_NOP);
        }
        return declaration(ps, q, t);
    }
    GNode *e = nn(ps, N_EXPR); e->a = expr(ps); expect(ps, ";");
    return e;
}

static void builtin_vars(P *ps) {
    GShader *sh = ps->sh;
    if (!sh->frag) {
        sh->pos_slot = newvar(ps, "gl_Position", mkty(GT_FLOAT, 4, 1), GQ_NONE)->slot;
        newvar(ps, "gl_PointSize", T_F, GQ_NONE);
    } else {
        sh->fragcoord_slot = newvar(ps, "gl_FragCoord", mkty(GT_FLOAT, 4, 1), GQ_NONE)->slot;
        sh->fragcolor_slot = newvar(ps, "gl_FragColor", mkty(GT_FLOAT, 4, 1), GQ_NONE)->slot;
        GType fd = mkty(GT_FLOAT, 4, 1); fd.arr = 1;
        GVar *d = newvar(ps, "gl_FragData", fd, GQ_NONE);
        d->slot = sh->fragcolor_slot;    /* gl_FragData[0] is gl_FragColor */
        sh->nslots -= 4;
        sh->frontfacing_slot = newvar(ps, "gl_FrontFacing", T_B, GQ_NONE)->slot;
        sh->pointcoord_slot = newvar(ps, "gl_PointCoord", mkty(GT_FLOAT, 2, 1), GQ_NONE)->slot;
    }
}

static GNode *translation_unit(P *ps) {
    GNode *items[512]; int n = 0;
    builtin_vars(ps);
    next(ps);
    while (ps->t.k != K_EOF && !ps->err[0]) {
        if (accept(ps, ";")) continue;
        if (accept(ps, "precision")) { while (!is(ps, ";") && ps->t.k != K_EOF) next(ps); expect(ps, ";"); continue; }
        int q = GQ_NONE;
        if (accept(ps, "const")) q = GQ_CONST;
        else if (accept(ps, "attribute")) q = GQ_ATTRIBUTE;
        else if (accept(ps, "uniform")) q = GQ_UNIFORM;
        else if (accept(ps, "varying")) q = GQ_VARYING;
        else if (accept(ps, "invariant")) { if (accept(ps, "varying")) q = GQ_VARYING; else { while (!is(ps, ";") && ps->t.k != K_EOF) next(ps); next(ps); continue; } }
        skip_precision(ps);
        if (is(ps, "struct")) { perr(ps, "structs are not supported yet"); break; }
        GType t;
        if (!parse_typename(ps->t.s, &t)) { perr(ps, "expected a declaration"); break; }
        next(ps);
        skip_precision(ps);
        if (ps->t.k == K_ID && peek(ps)->k == K_OP && !scmp(peek(ps)->s, "(")) {
            /* a function */
            GFunc *f = arena_alloc(&ps->sh->arena, sizeof(GFunc));
            scpy(f->name, ps->t.s, 48); f->ret = t;
            next(ps); expect(ps, "(");
            scope_in(ps);
            char pnames[16][48];
            if (is(ps, "void") && peek(ps)->k == K_OP && !scmp(peek(ps)->s, ")")) next(ps);
            while (!is(ps, ")") && ps->t.k != K_EOF && !ps->err[0]) {
                int pq = 0;
                if (accept(ps, "const")) {}
                if (accept(ps, "in")) pq = 0; else if (accept(ps, "out")) pq = 1; else if (accept(ps, "inout")) pq = 2;
                skip_precision(ps);
                GType pt; if (!parse_typename(ps->t.s, &pt)) { perr(ps, "expected a parameter type"); break; }
                next(ps);
                char pn[48] = "";
                if (ps->t.k == K_ID) { scpy(pn, ps->t.s, 48); next(ps); }
                if (accept(ps, "[")) { GNode *sz = cond_expr(ps); expect(ps, "]"); pt.arr = sz->kind == N_NUM ? (u16)sz->num : 1; }
                if (f->np < 16) { f->pt[f->np] = pt; f->pq[f->np] = pq; scpy(pnames[f->np], pn, 48); f->np++; }
                if (!accept(ps, ",")) break;
            }
            expect(ps, ")");
            if (accept(ps, ";")) { scope_out(ps); /* a prototype */ GFunc *ex = 0; for (GFunc *g = ps->funcs; g; g = g->next) if (!scmp(g->name, f->name) && g->np == f->np) ex = g; if (!ex) { f->next = ps->funcs; ps->funcs = f; } continue; }
            /* parameters and the return value get their own slots */
            for (int i = 0; i < f->np; i++) f->pslot[i] = newvar(ps, pnames[i][0] ? pnames[i] : "_", f->pt[i], GQ_NONE)->slot;
            if (t.base != GT_VOID) f->retslot = newvar(ps, "_ret", t, GQ_NONE)->slot;
            /* a prototype declared before: fill it in */
            GFunc *proto = 0;
            for (GFunc *g = ps->funcs; g; g = g->next) if (!scmp(g->name, f->name) && g->np == f->np && !g->body) {
                int same = 1; for (int i = 0; i < f->np; i++) if (g->pt[i].rows != f->pt[i].rows || g->pt[i].cols != f->pt[i].cols) same = 0;
                if (same) proto = g;
            }
            if (proto) { GFunc *nx = proto->next; *proto = *f; proto->next = nx; f = proto; }
            else { f->next = ps->funcs; ps->funcs = f; }
            ps->cur = f;
            f->body = block(ps);
            ps->cur = 0;
            scope_out(ps);
            continue;
        }
        GNode *d = declaration(ps, q, t);
        if (n < 512) items[n++] = d;
    }
    GFunc *mainf = 0;
    for (GFunc *f = ps->funcs; f; f = f->next) if (!scmp(f->name, "main") && f->np == 0) mainf = f;
    if (!mainf && !ps->err[0]) perr(ps, "no main()");
    GNode *b = nn(ps, N_BLOCK); b->list = nlist(ps, n + 1);
    for (int i = 0; i < n; i++) b->list[i] = items[i];
    if (mainf) { GNode *c = nn(ps, N_CALL); c->fn = mainf; c->ty = T_VOID; GNode *e = nn(ps, N_EXPR); e->a = c; b->list[n++] = e; }
    b->n = n;
    return b;
}

/* Is this fragment shader one of the common shapes the driver runs natively? */
static int is_var(GNode *n, int rows) { return n && n->kind == N_VAR && n->ty.rows == rows && n->ty.cols == 1 && !n->ty.arr; }
static int is_tex(GNode *n) { return n && n->kind == N_BUILTIN && n->bi == B_TEX && n->n == 2 && n->list[0]->kind == N_VAR && n->list[0]->ty.base == GT_SAMPLER && is_var(n->list[1], 2); }
static void detect_fast(GShader *sh, P *ps) {
    if (!sh->frag || !sh->ok) return;
    GNode *b = sh->body;
    /* the globals may only be declarations without initialisers, then main() */
    for (int i = 0; i + 1 < b->n; i++) if (b->list[i]->kind != N_BLOCK || b->list[i]->n) return;
    GFunc *m = 0;
    for (GFunc *f = ps->funcs; f; f = f->next) if (!scmp(f->name, "main") && f->np == 0) m = f;
    if (!m || !m->body || m->body->n != 1 || m->body->list[0]->kind != N_EXPR) return;
    GNode *a = m->body->list[0]->a;
    if (a->kind != N_ASSIGN || a->op != '=' || a->a->kind != N_VAR || a->a->slot != sh->fragcolor_slot) return;
    GNode *r = a->b;
    if (is_tex(r)) { sh->fast = GLSL_FAST_TEX; sh->fast_sampler = r->list[0]->slot; sh->fast_uv = r->list[1]->slot; return; }
    if (r->kind == N_BIN && r->op == '*') {
        GNode *x = r->a, *y = r->b;
        if ((is_tex(x) || x->kind == N_CTOR) && is_var(y, 4)) { GNode *t = x; x = y; y = t; }
        if (is_var(x, 4) && is_tex(y)) { sh->fast = GLSL_FAST_COLORTEX; sh->fast_color = x->slot; sh->fast_sampler = y->list[0]->slot; sh->fast_uv = y->list[1]->slot; }
#ifndef NO_OPAQUE
        /* vec4(texture2D(s, uv).rgb, 1.0) * c */
        if (is_var(x, 4) && y->kind == N_CTOR && y->n == 2 && y->list[0]->kind == N_SWZ && y->list[0]->nswz == 3
            && y->list[0]->swz[0] == 0 && y->list[0]->swz[1] == 1 && y->list[0]->swz[2] == 2 && is_tex(y->list[0]->a)
            && y->list[1]->kind == N_NUM && y->list[1]->num == 1.0f) {
            GNode *t = y->list[0]->a;
            sh->fast = GLSL_FAST_OPAQUE; sh->fast_color = x->slot; sh->fast_sampler = t->list[0]->slot; sh->fast_uv = t->list[1]->slot;
        }
#endif
    }
}

/* Is this the vertex shader nearly every 2D and simple 3D program uses? Then the driver works it out by itself. */
static int usual_vertex(GShader *sh, const char *src) {
    static const char *part[3] = {"gl_Position=Projection*Model*vec4(position,1);", "color=color0/255.0;", "uv=texcoord;"};
    static const struct { const char *n; u8 qual, rows, cols; } want[] = {{"position", GQ_ATTRIBUTE, 3, 1}, {"texcoord", GQ_ATTRIBUTE, 2, 1}, {"color0", GQ_ATTRIBUTE, 4, 1},
        {"Model", GQ_UNIFORM, 4, 4}, {"Projection", GQ_UNIFORM, 4, 4}, {"uv", GQ_VARYING, 2, 1}, {"color", GQ_VARYING, 4, 1}};
    for (u32 i = 0; i < sizeof want / sizeof *want; i++) {
        GVar *v = glsl_find(sh, want[i].n);
        if (!v || v->qual != want[i].qual || v->ty.base != GT_FLOAT || v->ty.rows != want[i].rows || v->ty.cols != want[i].cols || v->ty.arr) return 0;
    }
    char t[160]; int n = 0, seen = 0; const char *p = src, *b = 0;
    for (; *p; p++) if (*p == '{') { if (b) return 0; b = p + 1; }      /* only main() has a body */
    if (!b) return 0;
    for (p = b; *p && *p != '}'; p++) if (*p != ' ' && *p != '\n' && *p != '\t' && *p != '\r') { if (n > 150) return 0; t[n++] = *p; }
    t[n] = 0;
    for (p = t; *p; ) {
        int k = 0;
        for (; k < 3; k++) { int l = slen(part[k]); if (!(seen & 1 << k) && !memcmp(p, part[k], l)) { seen |= 1 << k; p += l; break; } }
        if (k == 3) return 0;
    }
    return seen == 7;
}

GShader *glsl_compile(const char *src, int frag) {
    static GShader none = {.log = "out of memory"};
    GShader *sh = kmalloc(sizeof(GShader));
    if (!sh) return &none;
    memset(sh, 0, sizeof *sh);
    sh->frag = frag;
    char *pre = preprocess(src, frag, sh->log);
    P *ps = kmalloc(sizeof(P));
    if (!ps || !pre) { kfree(ps); kfree(pre); scpy(sh->log, "out of memory", sizeof sh->log); return sh; }
    memset(ps, 0, sizeof *ps);
    ps->p = pre; ps->sh = sh; ps->err = sh->log; ps->line = 1;
    sh->body = translation_unit(ps);
    sh->ok = !sh->log[0];
    detect_fast(sh, ps);
    if (sh->ok && !frag && usual_vertex(sh, pre)) sh->fast = GLSL_FAST_VERTEX;
    kfree(ps);
    kfree(pre);
    return sh;
}

void glsl_free(GShader *sh) { if (!sh || (!sh->arena && !scmp(sh->log, "out of memory"))) return; arena_free(sh->arena); kfree(sh); }

GVar *glsl_find(GShader *sh, const char *name) {
    for (int i = 0; i < sh->nvars; i++) if (!scmp(sh->vars[i].name, name) && sh->vars[i].qual != GQ_NONE) return &sh->vars[i];
    for (int i = 0; i < sh->nvars; i++) if (!scmp(sh->vars[i].name, name)) return &sh->vars[i];
    return 0;
}

/* ================= running ================= */

typedef struct { float *mem; GSampleFn sample; void *ctx; int steps, deep; } Run;
#define STEPS 400000                /* one run of a shader may do this much, */
#define DEEP 300                    /* and be this deep in expressions and calls */
enum { X_NORMAL, X_BREAK, X_CONT, X_RET, X_DISCARD };

static void eval(Run *r, GNode *n, float *out);     /* out has room for 16, always */
static float *array_base(Run *r, GNode *n, int *len);

/* Where an lvalue lives: up to 16 addresses (a swizzle or a matrix column picks some). */
static int lval(Run *r, GNode *n, float **addr) {
    switch (n->kind) {
    case N_VAR: { int k = glsl_size(n->ty); if (k > 16) k = 16; for (int i = 0; i < k; i++) addr[i] = &r->mem[n->slot + i]; return k; }
    case N_SWZ: {
        float *base[16]; int k = lval(r, n->a, base);
        for (int i = 0; i < n->nswz; i++) addr[i] = base[n->swz[i] < k ? n->swz[i] : 0];
        return n->nswz;
    }
    case N_INDEX: {
        float iv[16]; eval(r, n->b, iv);
        int i = iv[0] > 0 && iv[0] < 1e6f ? (int)iv[0] : 0, w = glsl_size(n->ty), len;
        float *arr = array_base(r, n->a, &len);                     /* arrays can be longer than base[] */
        if (w > 16 || w < 1) break;
        if (arr) { if ((i + 1) * w > len) i = len / w - 1; if (i < 0) i = 0; for (int j = 0; j < w; j++) addr[j] = arr + i * w + j; return w; }
        float *base[16]; int k = lval(r, n->a, base);
        if (k > 16) k = 16;
        if (i < 0) i = 0;
        if ((i + 1) * w > k) i = k / (w ? w : 1) - 1;
        if (i < 0) i = 0;
        for (int j = 0; j < w; j++) addr[j] = base[i * w + j < k ? i * w + j : 0];
        return w;
    }
    }
    static float junk[16];
    for (int i = 0; i < 16; i++) addr[i] = &junk[i];
    return 1;
}

/* index of an array-typed variable: arrays can be bigger than 16 floats, so they are read directly */
static float *array_base(Run *r, GNode *n, int *len) {
    if (n->kind == N_VAR) { *len = glsl_size(n->ty); return &r->mem[n->slot]; }
    return 0;
}

static void splat(float *v, int from, int to) { if (from == 1) for (int i = 1; i < to; i++) v[i] = v[0]; }

static void matmul(const float *a, int ar, int ac, const float *b, int bc, float *o) {
    /* a: ar x ac (column-major), b: ac x bc -> o: ar x bc */
    for (int c = 0; c < bc; c++)
        for (int rr = 0; rr < ar; rr++) {
            float s = 0;
            for (int k = 0; k < ac; k++) s += a[k * ar + rr] * b[c * ac + k];
            o[c * ar + rr] = s;
        }
}

static void ctor(Run *r, GNode *n, float *out) {
    GType t = n->ty; int size = tsize(t);
    float vals[64]; int k = 0;
    if (n->n == 1) {
        float a[16]; eval(r, n->list[0], a);
        GType at = n->list[0]->ty;
        if (tsize(at) == 1) {
            if (t.cols > 1) { for (int i = 0; i < size; i++) out[i] = 0; for (int i = 0; i < t.cols; i++) out[i * t.rows + i] = a[0]; }
            else for (int i = 0; i < size; i++) out[i] = a[0];
            goto conv;
        }
        if (t.cols > 1 && at.cols > 1) {          /* matrix from a matrix */
            for (int c = 0; c < t.cols; c++) for (int rr = 0; rr < t.rows; rr++)
                out[c * t.rows + rr] = c < at.cols && rr < at.rows ? a[c * at.rows + rr] : (c == rr ? 1.0f : 0.0f);
            goto conv;
        }
    }
    for (int i = 0; i < n->n && k < size; i++) {
        float a[16]; eval(r, n->list[i], a);
        int s = tsize(n->list[i]->ty);
        for (int j = 0; j < s && k < 64; j++) vals[k++] = a[j];
    }
    for (int i = 0; i < size; i++) out[i] = i < k ? vals[i] : 0;
conv:
    if (t.base == GT_INT) for (int i = 0; i < size; i++) { float v = out[i]; out[i] = (float)(int)v; }
    else if (t.base == GT_BOOL) for (int i = 0; i < size; i++) out[i] = out[i] != 0;
}

static void builtin(Run *r, GNode *n, float *out) {
    float a[16] = {0}, b[16] = {0}, c[16] = {0};
    int w = tsize(n->ty);
    if (n->n > 0) eval(r, n->list[0], a);
    if (n->n > 1) eval(r, n->list[1], b);
    if (n->n > 2) eval(r, n->list[2], c);
    int sa = n->n > 0 ? tsize(n->list[0]->ty) : 1, sb = n->n > 1 ? tsize(n->list[1]->ty) : 1, sc = n->n > 2 ? tsize(n->list[2]->ty) : 1;
    switch (n->bi) {
    case B_TEX: case B_TEXPROJ: case B_TEXLOD: case B_TEXCUBE: {
        float s = b[0], t = b[1];
        if (n->bi == B_TEXPROJ) { float q = sb == 4 ? b[3] : b[2]; if (q) { s /= q; t /= q; } }
        float lod = n->n > 2 ? c[0] : 0;
        if (r->sample) r->sample(r->ctx, (int)a[0], s, t, lod, out);
        else out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    case B_LENGTH: { float s = 0; for (int i = 0; i < sa; i++) s += a[i] * a[i]; out[0] = g_sqrt(s); return; }
    case B_DISTANCE: { float s = 0; for (int i = 0; i < sa; i++) s += (a[i] - b[i]) * (a[i] - b[i]); out[0] = g_sqrt(s); return; }
    case B_DOT: { float s = 0; for (int i = 0; i < sa; i++) s += a[i] * b[i]; out[0] = s; return; }
    case B_CROSS: out[0] = a[1] * b[2] - a[2] * b[1]; out[1] = a[2] * b[0] - a[0] * b[2]; out[2] = a[0] * b[1] - a[1] * b[0]; return;
    case B_NORMALIZE: { float s = 0; for (int i = 0; i < sa; i++) s += a[i] * a[i]; s = s > 0 ? 1 / g_sqrt(s) : 0; for (int i = 0; i < sa; i++) out[i] = a[i] * s; return; }
    case B_REFLECT: { float d = 0; for (int i = 0; i < sa; i++) d += a[i] * b[i]; for (int i = 0; i < sa; i++) out[i] = a[i] - 2 * d * b[i]; return; }
    case B_REFRACT: {
        float d = 0; for (int i = 0; i < sa; i++) d += a[i] * b[i];
        float k = 1 - c[0] * c[0] * (1 - d * d);
        for (int i = 0; i < sa; i++) out[i] = k < 0 ? 0 : c[0] * a[i] - (c[0] * d + g_sqrt(k)) * b[i];
        return;
    }
    case B_FACEFWD: { float d = 0; for (int i = 0; i < sa; i++) d += c[i] * b[i]; for (int i = 0; i < sa; i++) out[i] = d < 0 ? a[i] : -a[i]; return; }
    case B_ANY: { float v = 0; for (int i = 0; i < sa; i++) if (a[i]) v = 1; out[0] = v; return; }
    case B_ALL: { float v = 1; for (int i = 0; i < sa; i++) if (!a[i]) v = 0; out[0] = v; return; }
    case B_MATCOMP: for (int i = 0; i < w; i++) out[i] = a[i] * b[i]; return;
    }
    splat(a, sa, w); splat(b, sb, w); splat(c, sc, w);
    for (int i = 0; i < w; i++) {
        float x = a[i], y = b[i], z = c[i], v = 0;
        switch (n->bi) {
        case B_RADIANS: v = x * (PI / 180); break;
        case B_DEGREES: v = x * (180 / PI); break;
        case B_SIN: v = g_sin(x); break;
        case B_COS: v = g_cos(x); break;
        case B_TAN: { float cc = g_cos(x); v = cc ? g_sin(x) / cc : 3.4e38f; break; }
        case B_ASIN: v = g_asin(x); break;
        case B_ACOS: v = g_acos(x); break;
        case B_ATAN: v = n->n == 2 ? g_atan2(x, y) : g_atan(x); break;
        case B_POW: v = g_pow(x, y); break;
        case B_EXP: v = g_exp(x); break;
        case B_LOG: v = g_log(x); break;
        case B_EXP2: v = g_exp2(x); break;
        case B_LOG2: v = g_log2(x); break;
        case B_SQRT: v = g_sqrt(x); break;
        case B_INVSQRT: v = x > 0 ? 1 / g_sqrt(x) : 0; break;
        case B_ABS: v = g_abs(x); break;
        case B_SIGN: v = x > 0 ? 1 : x < 0 ? -1 : 0; break;
        case B_FLOOR: v = g_floor(x); break;
        case B_CEIL: v = -g_floor(-x); break;
        case B_ROUND: v = g_floor(x + 0.5f); break;
        case B_TRUNC: v = x < 0 ? -g_floor(-x) : g_floor(x); break;
        case B_FRACT: v = x - g_floor(x); break;
        case B_MOD: v = y ? x - y * g_floor(x / y) : 0; break;
        case B_MIN: v = x < y ? x : y; break;
        case B_MAX: v = x > y ? x : y; break;
        case B_CLAMP: v = x < y ? y : x > z ? z : x; break;
        case B_MIX: v = x + (y - x) * z; break;
        case B_STEP: v = y < x ? 0 : 1; break;
        case B_SMOOTH: { float t = z - x; t = t ? (z - x) : 1; float u = (z - x) == 0 ? (z < x ? 0 : 1) : 0; (void)u; float tt = (c[i] - a[i]) / ((b[i] - a[i]) ? (b[i] - a[i]) : 1e-20f); tt = tt < 0 ? 0 : tt > 1 ? 1 : tt; v = tt * tt * (3 - 2 * tt); break; }
        case B_LESS: v = x < y; break;
        case B_LEQ: v = x <= y; break;
        case B_GREATER: v = x > y; break;
        case B_GEQ: v = x >= y; break;
        case B_EQ: v = x == y; break;
        case B_NEQ: v = x != y; break;
        case B_NOT: v = !x; break;
        case B_DFDX: case B_DFDY: v = 0; break;
        case B_FWIDTH: v = 0; break;
        }
        out[i] = v;
    }
}

static void binop(u8 op, const float *a, GType ta, const float *b, GType tb, GType to, float *out) {
    int sa = tsize(ta), sb = tsize(tb), w = tsize(to);
    if (op == '*' && ta.cols > 1 && (tb.cols > 1 || tb.rows > 1) && sb > 1) { matmul(a, ta.rows, ta.cols, b, tb.cols, out); return; }
    if (op == '*' && tb.cols > 1 && sa > 1) {            /* vec * mat: row vector */
        for (int c = 0; c < tb.cols; c++) { float s = 0; for (int k = 0; k < tb.rows; k++) s += a[k] * b[c * tb.rows + k]; out[c] = s; }
        return;
    }
    if (op == 'e' || op == 'n') {
        int eq = 1; int k = sa > sb ? sa : sb;
        for (int i = 0; i < k; i++) if (a[sa == 1 ? 0 : i] != b[sb == 1 ? 0 : i]) eq = 0;
        out[0] = op == 'e' ? eq : !eq;
        return;
    }
    int isint = to.base == GT_INT;
    for (int i = 0; i < w; i++) {
        float x = a[sa == 1 ? 0 : i], y = b[sb == 1 ? 0 : i], v = 0;
        switch (op) {
        case '+': v = x + y; break;
        case '-': v = x - y; break;
        case '*': v = x * y; break;
        case '/': v = y ? x / y : (x > 0 ? 3.4e38f : x < 0 ? -3.4e38f : 0); if (isint) v = (float)(int)v; break;
        case '%': { int yi = (int)y; v = yi ? (float)((int)x % yi) : 0; break; }
        case '<': v = x < y; break;
        case '>': v = x > y; break;
        case 'l': v = x <= y; break;
        case 'g': v = x >= y; break;
        case 'X': v = (x != 0) != (y != 0); break;
        case '&': v = (float)((int)x & (int)y); break;
        case '|': v = (float)((int)x | (int)y); break;
        case '^': v = (float)((int)x ^ (int)y); break;
        case '<' + 128: v = (float)((int)x << (int)y); break;
        }
        out[i] = v;
    }
}

static int exec(Run *r, GNode *n);

static void call(Run *r, GNode *n, float *out) {
    GFunc *f = n->fn;
    if (!f || !f->body) { for (int i = 0; i < 16; i++) out[i] = 0; return; }
    /* arguments in (evaluated before any is written, since a function may be called inside its own argument list) */
    float args[16][16];
    for (int i = 0; i < n->n && i < f->np; i++) {
        int s = glsl_size(f->pt[i]);
        if (f->pq[i] != 1) {
            if (s > 16) { int len; float *src = array_base(r, n->list[i], &len); if (src) memcpy(&r->mem[f->pslot[i]], src, (len < s ? len : s) * 4); }
            else { eval(r, n->list[i], args[i]); splat(args[i], tsize(n->list[i]->ty), s); }
        }
    }
    for (int i = 0; i < n->n && i < f->np; i++) {
        int s = glsl_size(f->pt[i]);
        if (f->pq[i] != 1 && s <= 16) memcpy(&r->mem[f->pslot[i]], args[i], s * 4);
    }
    exec(r, f->body);
    for (int i = 0; i < n->n && i < f->np; i++) if (f->pq[i]) {
        float *addr[16]; int k = lval(r, n->list[i], addr);
        for (int j = 0; j < k && j < 16; j++) *addr[j] = r->mem[f->pslot[i] + j];
    }
    if (f->ret.base != GT_VOID) { int s = glsl_size(f->ret); memcpy(out, &r->mem[f->retslot], (s > 16 ? 16 : s) * 4); }
}

static void eval2(Run *r, GNode *n, float *out);
static void eval(Run *r, GNode *n, float *out) {
    if (r->deep >= DEEP || ++r->steps > STEPS) { r->steps = STEPS; for (int i = 0; i < 16; i++) out[i] = 0; return; }
    r->deep++; eval2(r, n, out); r->deep--;
}
static void eval2(Run *r, GNode *n, float *out) {
    switch (n->kind) {
    case N_NUM: out[0] = n->num; return;
    case N_VAR: { int k = glsl_size(n->ty); if (k > 16) k = 16; memcpy(out, &r->mem[n->slot], k * 4); return; }
    case N_SWZ: { float v[16]; eval(r, n->a, v); for (int i = 0; i < n->nswz; i++) out[i] = v[n->swz[i]]; return; }
    case N_INDEX: {
        float iv[16]; eval(r, n->b, iv);
        int i = iv[0] > 0 && iv[0] < 1e6f ? (int)iv[0] : 0, w = glsl_size(n->ty);
        int len; if (w > 16 || w < 1) break;
        float *base = array_base(r, n->a, &len);
        if (base) { if (i < 0) i = 0; if ((i + 1) * w > len) i = len / w - 1; if (i < 0) i = 0; memcpy(out, base + i * w, w * 4); return; }
        float v[16]; eval(r, n->a, v);
        int k = tsize(n->a->ty); if (i < 0) i = 0; if ((i + 1) * w > k) i = k / w - 1; if (i < 0) i = 0;
        if ((i + 1) * w > 16) i = 0;
        memcpy(out, v + i * w, w * 4);
        return;
    }
    case N_CTOR: ctor(r, n, out); return;
    case N_BUILTIN: builtin(r, n, out); return;
    case N_CALL: call(r, n, out); return;
    case N_UN: {
        float v[16]; eval(r, n->a, v); int w = tsize(n->ty);
        for (int i = 0; i < w; i++) out[i] = n->op == '-' ? -v[i] : n->op == '!' ? !v[i] : (float)~(int)v[i];
        return;
    }
    case N_AND: { float v[16]; eval(r, n->a, v); if (!v[0]) { out[0] = 0; return; } eval(r, n->b, v); out[0] = v[0] != 0; return; }
    case N_OR: { float v[16]; eval(r, n->a, v); if (v[0]) { out[0] = 1; return; } eval(r, n->b, v); out[0] = v[0] != 0; return; }
    case N_BIN: { float a[16], b[16]; eval(r, n->a, a); eval(r, n->b, b); binop(n->op, a, n->a->ty, b, n->b->ty, n->ty, out); return; }
    case N_TERN: { float c[16]; eval(r, n->a, c); eval(r, c[0] ? n->b : n->c, out); return; }
    case N_SEQ: { float t[16]; eval(r, n->a, t); eval(r, n->b, out); return; }
    case N_ASSIGN: {
        float v[16]; eval(r, n->b, v);
        int w = glsl_size(n->a->ty);
        if (w > 16) {                                   /* whole arrays */
            int la, lb; float *d = array_base(r, n->a, &la), *s = array_base(r, n->b, &lb);
            if (d && s) memcpy(d, s, (la < lb ? la : lb) * 4);
            return;
        }
        if (n->op != '=') {
            float cur[16]; eval(r, n->a, cur);
            float res[16]; binop((u8)n->op, cur, n->a->ty, v, n->b->ty, n->a->ty, res);
            memcpy(v, res, w * 4);
        } else splat(v, tsize(n->b->ty), w);
        if (n->a->ty.base == GT_INT) for (int i = 0; i < w; i++) v[i] = (float)(int)v[i];
        float *addr[16]; int k = lval(r, n->a, addr);
        for (int i = 0; i < k && i < 16; i++) *addr[i] = v[i];
        memcpy(out, v, w * 4);
        return;
    }
    case N_PREINC: case N_POSTINC: {
        float *addr[16]; int k = lval(r, n->a, addr);
        for (int i = 0; i < k && i < 16; i++) {
            float old = *addr[i];
            *addr[i] = n->op == '+' ? old + 1 : old - 1;
            out[i] = n->kind == N_PREINC ? *addr[i] : old;
        }
        return;
    }
    }
    for (int i = 0; i < 4; i++) out[i] = 0;
}

static int exec2(Run *r, GNode *n);
static int exec(Run *r, GNode *n) {
    if (!n) return X_NORMAL;
    if (r->deep >= DEEP || ++r->steps > STEPS) return X_DISCARD;
    r->deep++; int x = exec2(r, n); r->deep--; return x;
}
static int exec2(Run *r, GNode *n) {
    switch (n->kind) {
    case N_BLOCK:
        for (int i = 0; i < n->n; i++) { int x = exec(r, n->list[i]); if (x != X_NORMAL) return x; }
        return X_NORMAL;
    case N_EXPR: { float t[16]; eval(r, n->a, t); return X_NORMAL; }
    case N_IF: { float c[16]; eval(r, n->a, c); return exec(r, c[0] ? n->b : n->c); }
    case N_FOR: case N_WHILE: case N_DO: {
        if (n->a) exec(r, n->a);
        int first = n->kind == N_DO;
        for (int guard = 0; guard < 100000; guard++) {
            if (++r->steps > STEPS) return X_DISCARD;
            if (!first && n->b) { float c[16]; eval(r, n->b, c); if (!c[0]) break; }
            first = 0;
            int x = exec(r, n->d);
            if (x == X_BREAK) break;
            if (x == X_RET || x == X_DISCARD) return x;
            if (n->c) { float t[16]; eval(r, n->c, t); }
        }
        return X_NORMAL;
    }
    case N_RET:
        if (n->a) { float v[16]; eval(r, n->a, v); int w = glsl_size(n->ty); splat(v, tsize(n->a->ty), w); memcpy(&r->mem[n->slot], v, (w > 16 ? 16 : w) * 4); }
        return X_RET;
    case N_BREAK: return X_BREAK;
    case N_CONT: return X_CONT;
    case N_DISCARD: return X_DISCARD;
    }
    return X_NORMAL;
}

int glsl_run(GShader *sh, float *mem, GSampleFn sample, void *ctx) {
    Run r = {mem, sample, ctx, 0};
    /* main() returning is normal; a discard anywhere ends the fragment */
    return exec(&r, sh->body) != X_DISCARD;
}
