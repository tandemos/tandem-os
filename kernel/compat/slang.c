/* Tandem OS compat - shaders written as text: GLSL (OpenGL) and the Metal Shading Language, read by one compiler and turned into the instructions of gpu.c.
 * There is no tree: the program is a list of words, and reading an expression writes its instructions. A function is read again at every place that calls it, so no
 * calls are left. Written from the GLSL and MSL specifications. */
#include "gpu.h"
double km_sin(double);
enum { K_EOF, K_ID, K_NUM, K_FLT, K_OP };
typedef struct { const char *s; u16 n; u8 k, bol, uns; u32 line; union { u32 u; float f; } v; } Tok;
enum { TV, TF, TI, TU, TB, TS, TX, TM, TA, TP };                 /* nothing, decimal, int, uint, bool, struct, texture, sampler, array, pointer */
enum { SP_THREAD, SP_CONST, SP_DEV };
typedef struct { u8 k, r, c, z, pk, dim, arr, sh, acc, sp; i16 sid; int el, n; } Ty;       /* r parts in a column, c columns; z: bytes of a part in a buffer (4, 2, 1); pk: packed; el, n: array and pointer; acc: 1 written to */
typedef struct { char name[48]; int ty; i16 at, idx; u8 flat; } Fld;                       /* at: attribute, below */
typedef struct { char name[48]; int f0, nf; } St;
enum { AT_NONE, AT_BUF, AT_TEX, AT_SMP, AT_ATTR, AT_POS, AT_PSIZE, AT_COLOR, AT_DEPTH, AT_STAGE, AT_VID, AT_IID, AT_FRONT, AT_PCOORD, AT_GID, AT_LID, AT_WGID, AT_LIDX, AT_NWG, AT_FC, AT_USER, AT_BVID, AT_BIID, AT_WGSIZE, AT_GSIZE, AT_LAYER };
enum { L_TIGHT, L_140, L_430, L_MSL };
enum { M_VOID, M_REG, M_VAR, M_BUF, M_TEX, M_SMP };
typedef struct { int ty; u8 m, nsw, sw[4], lay, ro; u32 reg, size, off; int dyn, slot; } Val;       /* VAR: registers reg.. (size of them), part at off + [dyn]; BUF: buffer slot at off + [dyn] bytes; TEX: slot, reg = sampler slot */
typedef struct { char name[48]; Val v; int depth; } Sym;
typedef struct { char name[48]; int ret, p0, body, end, np, stage, line, reta, retx; } Fn;     /* p0: word after the "(" */
typedef struct { char name[48]; int fn, np, at, n; u8 par[12][32]; } Mac_;
typedef struct { int pc[256], n; } Pat;
#define NTY 600
typedef struct {
    Cg c; GpSh *s; int msl, stage, ver, es; Tok *t; int nt, ct, p; Ty ty[NTY]; int nty; Fld *f; int nf; St st[128]; int nst; Sym *sy; int nsy, depth, base; Fn *fn; int nfn;
    Mac_ *mc; int nmc; Tok *mt; int nmt; Pat *brk, *con, *ret; Val rv; int rety, calls, nest; const u32 *spec; int nspec; int active[64]; u32 globals; int gsize; int defs, curret;
} C;
static int geti(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
#define T (c->t[c->p])
static void bad(C *c, const char *f, ...) { char b[180]; va_list a; if (c->s->err[0]) { c->c.bad = 1; return; } va_start(a, f); vfmt(b, sizeof b, f, a); va_end(a); cg_err(&c->c, "%d: %s", c->p < c->nt ? (int)T.line : 0, b); }
#define BAD (c->c.bad)
static int teq(const Tok *t, const char *s) { int i = 0; for (; i < t->n; i++) if (s[i] != t->s[i]) return 0; return !s[i] && t->k; }
static void tstr(const Tok *t, char *b, int n) { int i = 0; for (; i < t->n && i < n - 1; i++) b[i] = t->s[i]; b[i] = 0; }
static int is(C *c, const char *s) { return teq(&T, s); }
static void nx(C *c) { if (c->p < c->nt - 1) c->p++; }
static int ac(C *c, const char *s) { if (is(c, s)) { nx(c); return 1; } return 0; }
static void ex(C *c, const char *s) { if (!ac(c, s)) { char b[40]; tstr(&T, b, 40); bad(c, "'%s' expected, not '%s'", s, b[0] ? b : "the end"); } }
static int isat(C *c, int o, const char *s) { return c->p + o < c->nt && teq(&c->t[c->p + o], s); }

/* ---------------------------------------------------------------- words */
static void addt(C *c, Tok t) { if (c->nt >= c->ct) { int m = c->ct ? c->ct * 2 : 4096; Tok *q = m <= 1 << 19 ? kmalloc((u32)m * sizeof *q) : 0; if (!q) { bad(c, "the shader is too long"); return; } if (c->t) memcpy(q, c->t, (u32)c->nt * sizeof *q); kfree(c->t); c->t = q; c->ct = m; } c->t[c->nt++] = t; }
static const char *word(const char *p, Tok *t, u32 *line) {      /* one word; a line that ends with \ goes on */
    memset(t, 0, sizeof *t);
    for (;;) {
        if (*p == '\n') { t->bol = 1; ++*line; p++; continue; } if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\f') { p++; continue; }
        if (*p == '\\' && (p[1] == '\n' || (p[1] == '\r' && p[2] == '\n'))) { p += p[1] == '\n' ? 2 : 3; ++*line; continue; }
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; } if (p[0] == '/' && p[1] == '*') { p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) { if (*p == '\n') ++*line; p++; } if (*p) p += 2; continue; }
        break;
    }
    t->line = *line; t->s = p; if (!*p) return p;
    if (geti(*p) && !(*p >= '0' && *p <= '9')) { while (geti(*p)) p++; t->k = K_ID; }
    else if ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] >= '0' && p[1] <= '9')) {
        double v = 0; u64 u = 0; int f = 0;
        if (*p == '0' && (p[1] | 32) == 'x') { p += 2; for (;; p++) { int d = *p >= '0' && *p <= '9' ? *p - '0' : (*p | 32) >= 'a' && (*p | 32) <= 'f' ? (*p | 32) - 'a' + 10 : -1; if (d < 0) break; u = u * 16 + (u32)d; } }
        else { const char *q = p; while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); u = u * 10 + (u32)(*p++ - '0'); } if (*p == '.') { double s = .1; f = 1; p++; while (*p >= '0' && *p <= '9') { v += (*p++ - '0') * s; s /= 10; } }
            if ((*p | 32) == 'e') { int e = 0, g = 1; f = 1; p++; if (*p == '-') { g = -1; p++; } else if (*p == '+') p++; while (*p >= '0' && *p <= '9') { if (e < 1000) e = e * 10 + (*p - '0'); p++; } double m = 1; while (e-- && m < 1e60) m *= 10; v = g > 0 ? v * m : v / m; }
            if (!f && *q == '0' && p - q > 1 && (*p | 32) != 'f') { u = 0; for (; q < p; q++) u = u * 8 + (u32)(*q - '0'); } }
        if ((*p | 32) == 'f' || (*p | 32) == 'h') { f = 1; p++; } while ((*p | 32) == 'u' || (*p | 32) == 'l') { if ((*p | 32) == 'l' && (p[1] | 32) == 'f') { f = 1; p++; } else if ((*p | 32) == 'u') t->uns = 1; p++; }
        t->k = f ? K_FLT : K_NUM; if (f) t->v.f = (float)v; else t->v.u = (u32)u;
    } else if (*p == '"') { p++; while (*p && *p != '"' && *p != '\n') p++; if (*p == '"') p++; t->k = K_OP; }
    else { static const char *const o[] = {"<<=", ">>=", "...", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "^^", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "++", "--", "->", "::", "##", 0}; int i = 0, n = 1; for (; o[i]; i++) { int l = slen(o[i]); if (!sncmp(p, o[i], l)) { n = l; break; } } t->k = K_OP; p += n; }
    t->n = (u16)(p - t->s > 65535 ? 65535 : p - t->s); return p;
}
static Mac_ *macro(C *c, const Tok *t) { if (t->k != K_ID) return 0; for (int i = c->nmc - 1; i >= 0; i--) if (teq(t, c->mc[i].name)) return c->mc[i].np == -2 ? 0 : &c->mc[i]; return 0; }
static void expand(C *c, const Tok *in, int n, Tok **out, int *no, int *co, int deep);
static void outt(C *c, Tok t, Tok **o, int *n, int *cap) { if (*n >= *cap) { int m = *cap ? *cap * 2 : 64; Tok *q = m <= 1 << 18 ? kmalloc((u32)m * sizeof *q) : 0; if (!q) { bad(c, "the shader is too long"); return; } if (*o) memcpy(q, *o, (u32)*n * sizeof *q); kfree(*o); *o = q; *cap = m; } (*o)[(*n)++] = t; }
static void expand(C *c, const Tok *in, int n, Tok **out, int *no, int *co, int deep) {
    for (int i = 0; i < n && !BAD; i++) {
        Mac_ *m = deep < 24 ? macro(c, &in[i]) : 0; if (!m) { outt(c, in[i], out, no, co); continue; }
        if (m->np < 0) { Tok *a = 0; int na = 0, ca = 0; char nm[48]; scpy(nm, m->name, 48); int save = m->np; m->np = -2; for (int k = 0; k < m->n; k++) { Tok t = c->mt[m->at + k]; t.line = in[i].line; outt(c, t, &a, &na, &ca); } expand(c, a, na, out, no, co, deep + 1); m->np = save; kfree(a); continue; }
        if (i + 1 >= n || !teq(&in[i + 1], "(")) { outt(c, in[i], out, no, co); continue; }
        int j = i + 2, d = 1, s[13], e[13], k = 0; s[0] = j; for (; j < n; j++) { if (teq(&in[j], "(") || teq(&in[j], "[") || teq(&in[j], "{")) d++; else if (teq(&in[j], ")") || teq(&in[j], "]") || teq(&in[j], "}")) { if (!--d) break; } else if (d == 1 && teq(&in[j], ",") && k < 11) { e[k++] = j; s[k] = j + 1; } } e[k++] = j; if (j >= n) { bad(c, "macro %s: ) missing", m->name); return; }
        Tok *a = 0; int na = 0, ca = 0; for (int q = 0; q < m->n; q++) { Tok t = c->mt[m->at + q]; int w = -1; for (int z = 0; z < m->np && t.k == K_ID; z++) if (teq(&t, (char *)m->par[z])) w = z; t.line = in[i].line; if (w >= 0 && w < k) expand(c, in + s[w], e[w] - s[w], &a, &na, &ca, deep + 1); else if (w < 0) outt(c, t, &a, &na, &ca); }
        int save = m->np; m->np = -2; expand(c, a, na, out, no, co, deep + 1); m->np = save; kfree(a); i = j;
    }
}
static long long ppx(C *c, const Tok *t, int n, int *p, int pr) {   /* the arithmetic of #if */
    long long v = 0; if (*p >= n) return 0;
    if (teq(&t[*p], "!")) { ++*p; v = !ppx(c, t, n, p, 20); } else if (teq(&t[*p], "-")) { ++*p; v = -ppx(c, t, n, p, 20); } else if (teq(&t[*p], "(")) { ++*p; v = ppx(c, t, n, p, 0); if (*p < n) ++*p; } else { v = t[*p].k == K_NUM ? t[*p].v.u : 0; ++*p; }
    static const struct { const char *o; int p; } O[] = {{"||", 1}, {"&&", 2}, {"==", 3}, {"!=", 3}, {"<", 4}, {">", 4}, {"<=", 4}, {">=", 4}, {"+", 5}, {"-", 5}, {"*", 6}, {"/", 6}, {"%", 6}};
    while (*p < n) { int k = 0; for (; k < 13; k++) if (teq(&t[*p], O[k].o)) break; if (k == 13 || O[k].p <= pr) break; ++*p; long long b = ppx(c, t, n, p, O[k].p); switch (k) { case 0: v = v || b; break; case 1: v = v && b; break; case 2: v = v == b; break; case 3: v = v != b; break; case 4: v = v < b; break; case 5: v = v > b; break; case 6: v = v <= b; break; case 7: v = v >= b; break; case 8: v += b; break; case 9: v -= b; break; case 10: v *= b; break; case 11: v = b ? v / b : 0; break; default: v = b ? v % b : 0; } }
    return v;
}
static void defm(C *c, const char *n, u32 v) { if (c->nmc >= 512 || c->nmt >= 16000) return; Mac_ *m = &c->mc[c->nmc++]; memset(m, 0, sizeof *m); scpy(m->name, n, 48); m->np = -1; m->at = c->nmt; m->n = 1; static const char one[] = "1"; Tok t = {one, 1, K_NUM, 0, 0, 0, {v}}; c->mt[c->nmt++] = t; }
static void words(C *c, const char *src) {
    Tok *raw = 0, *ln = 0; int nr = 0, cr = 0, nl = 0, cl = 0; u32 line = 1; u8 on[64], had[64]; int d = 0; Tok t; on[0] = 1; const char *p = src; t.bol = 1;
    for (;;) { p = word(p, &t, &line); outt(c, t, &raw, &nr, &cr); if (!t.k || BAD) break; } if (nr) raw[0].bol = 1; if (BAD) { kfree(raw); return; }
    for (int i = 0; i < nr - 1 && !BAD;) {
        int e = i + 1; while (e < nr - 1 && !raw[e].bol) e++;
        if (!teq(&raw[i], "#")) { /* everything up to the next # at the start of a line together: a macro may go over several lines */ while (e < nr - 1 && !(raw[e].bol && teq(&raw[e], "#"))) e++; if (on[d]) { int s0 = 0; (void)s0; Tok *o = 0; int no = 0, co = 0; expand(c, raw + i, e - i, &o, &no, &co, 0); for (int k = 0; k < no; k++) addt(c, o[k]); kfree(o); } i = e; continue; }
        Tok *q = &raw[i + 1]; int n = e - i - 1; i = e; if (n < 1) continue; int all = on[d];
        if (teq(q, "ifdef") || teq(q, "ifndef") || teq(q, "if")) { int v = 0; if (d >= 62) { bad(c, "too many #if"); break; } if (all && n > 1) { if (q->n > 2) v = (macro(c, q + 1) != 0) == teq(q, "ifdef"); else goto cond; } on[d + 1] = (u8)(all && v); had[++d] = (u8)(!all || v); continue;
        cond: { nl = 0; for (int k = 1; k < n; k++) if (teq(&q[k], "defined")) { int b = k + 1 < n && teq(&q[k + 1], "("); k += b ? 2 : 1; Tok z = q[k < n ? k : n - 1]; z.v.u = macro(c, &z) != 0; z.k = K_NUM; outt(c, z, &ln, &nl, &cl); if (b) k++; } else outt(c, q[k], &ln, &nl, &cl); Tok *o = 0; int no = 0, co = 0, at = 0; expand(c, ln, nl, &o, &no, &co, 0); v = ppx(c, o, no, &at, 0) != 0; kfree(o); if (teq(q, "elif")) { on[d] = (u8)v; had[d] |= (u8)v; } else { on[d + 1] = (u8)v; had[++d] = (u8)v; } continue; } }
        if (teq(q, "elif")) { if (!d) continue; if (had[d] || !on[d - 1]) { on[d] = 0; continue; } int v = 0; goto cond; (void)v; }
        if (teq(q, "else")) { if (d) { on[d] = (u8)(on[d - 1] && !had[d]); had[d] = 1; } continue; } if (teq(q, "endif")) { if (d) d--; continue; } if (!all) continue;
        if (teq(q, "define") && n > 1) { if (c->nmc >= 512) { bad(c, "too many macros"); break; } Mac_ *m = &c->mc[c->nmc]; memset(m, 0, sizeof *m); tstr(&q[1], m->name, 48); m->np = -1; m->at = c->nmt; int k = 2; if (k < n && teq(&q[2], "(") && q[2].s == q[1].s + q[1].n) { m->np = 0; for (k = 3; k < n && !teq(&q[k], ")"); k++) if (q[k].k == K_ID && m->np < 12) tstr(&q[k], (char *)m->par[m->np++], 32); k++; } for (; k < n && c->nmt < 16000; k++) c->mt[c->nmt++] = q[k]; m->n = c->nmt - m->at; c->nmc++; continue; }
        if (teq(q, "undef") && n > 1) { for (int k = 0; k < c->nmc; k++) if (teq(&q[1], c->mc[k].name)) c->mc[k].name[0] = 0; continue; }
        if (teq(q, "version") && n > 1) { c->ver = (int)q[1].v.u; c->es = (n > 2 && teq(&q[2], "es")) || c->ver == 100; for (int k = 0; k < c->nmc; k++) if (!scmp(c->mc[k].name, "__VERSION__")) c->mt[c->mc[k].at].v.u = (u32)c->ver; if (c->es) defm(c, "GL_ES", 1); if (c->ver >= 150 && !c->es) defm(c, "GL_core_profile", 1); continue; }
        if (teq(q, "error")) { c->nt = 0; addt(c, q[0]); c->p = 0; bad(c, "the shader says #error"); break; }
    }
    memset(&t, 0, sizeof t); t.s = ""; t.line = line; addt(c, t); c->p = 0; kfree(raw); kfree(ln);
}

/* ---------------------------------------------------------------- types */
static int mcmp_n(const void *a, const void *b, u32 n) { const u8 *x = a, *y = b; while (n--) if (*x++ != *y++) return 1; return 0; }
#define mcmp_(a, b) mcmp_n(a, b, sizeof(Ty))
static int mkty(C *c, Ty q) { for (int i = 0; i < c->nty; i++) if (!mcmp_(&c->ty[i], &q)) return i; if (c->nty >= NTY) { bad(c, "too many types"); return 0; } c->ty[c->nty] = q; return c->nty++; }
static int vty(C *c, int k, int r, int cc) { Ty q; memset(&q, 0, sizeof q); q.k = (u8)k; q.r = (u8)r; q.c = (u8)cc; q.z = 4; return mkty(c, q); }
static int arrty(C *c, int el, int n) { Ty q; memset(&q, 0, sizeof q); q.k = TA; q.el = el; q.n = n; return mkty(c, q); }
static int ptrty(C *c, int el, int sp) { Ty q; memset(&q, 0, sizeof q); q.k = TP; q.el = el; q.sp = (u8)sp; return mkty(c, q); }
#define TY(i) (&c->ty[i])
#define SCAL(t) ((t)->k >= TF && (t)->k <= TB)
static int regs(C *c, int t) { Ty *y = TY(t); switch (y->k) { case TA: { long long n = (long long)regs(c, y->el) * (y->n > 0 ? y->n : 0); if (n > 65536) { bad(c, "the array is too big"); return 1; } return (int)n; } case TS: { int n = 0; for (int i = 0; i < c->st[y->sid].nf; i++) n += regs(c, c->f[c->st[y->sid].f0 + i].ty); return n; } case TV: case TX: case TM: case TP: return 0; } return y->r * y->c; }
static void lay(C *c, int t, int L, u32 *size, u32 *al) {
    Ty *y = TY(t); u32 s, a; int depth = 0; (void)depth;
    switch (y->k) {
    case TA: lay(c, y->el, L, &s, &a); s = (s + a - 1) / a * a; if (L == L_140) { a = (a + 15) & ~15u; s = (s + 15) & ~15u; } *size = s * (u32)(y->n > 0 ? y->n : 0); *al = a; return;
    case TS: { u32 o = 0, m = 1; for (int i = 0; i < c->st[y->sid].nf; i++) { lay(c, c->f[c->st[y->sid].f0 + i].ty, L, &s, &a); o = (o + a - 1) / a * a + s; if (a > m) m = a; } if (L == L_140) m = (m + 15) & ~15u; *al = m; *size = (o + m - 1) / m * m; return; }
    case TP: *size = *al = 8; return; case TX: case TM: case TV: *size = 0; *al = 1; return; }
    u32 z = L == L_MSL ? y->k == TB ? 1 : y->z : 4; if (L == L_TIGHT || y->pk) { *size = z * y->r * y->c; *al = z; return; }
    u32 cs = z * (y->r == 3 ? 4 : y->r); if (L == L_140 && y->c > 1) cs = 16; *al = cs; *size = y->c > 1 || L == L_MSL ? cs * y->c : z * y->r;
}
static u32 fldoff(C *c, int sid, int f, int L, int *rg) { u32 o = 0, s, a; int r = 0; for (int i = 0; i <= f; i++) { int t = c->f[c->st[sid].f0 + i].ty; lay(c, t, L, &s, &a); o = (o + a - 1) / a * a; if (i == f) break; o += s; r += regs(c, t); } if (rg) *rg = r; return o; }
static u32 stride(C *c, int el, int L) { u32 s, a; lay(c, el, L, &s, &a); s = (s + a - 1) / a * a; return L == L_140 ? (s + 15) & ~15u : s; }
static u32 colst(C *c, int t, int L) { Ty *y = TY(t); u32 z = L == L_MSL ? y->k == TB ? 1 : y->z : 4; return y->pk || L == L_TIGHT ? z * y->r : L == L_140 && y->c > 1 ? 16 : z * (y->r == 3 ? 4 : y->r); }
static int tname(C *c, const char *s, Ty *o) {                   /* vec3, float3, packed_float3, mat4x3, float4x4, ivec2, uint2, half4, texture2d... */
    memset(o, 0, sizeof *o); o->r = o->c = 1; o->z = 4; int k = 0, n = slen(s); if (starts(s, "packed_") && c->msl) { s += 7; n -= 7; k = 1; }
    static const struct { const char *n; u8 k, z; } B[] = {{"float", TF, 4}, {"half", TF, 2}, {"int", TI, 4}, {"uint", TU, 4}, {"bool", TB, 4}, {"short", TI, 2}, {"ushort", TU, 2}, {"char", TI, 1}, {"uchar", TU, 1}, {"int32_t", TI, 4}, {"uint32_t", TU, 4}, {"uint16_t", TU, 2}, {"int16_t", TI, 2}, {"uint8_t", TU, 1}, {"int8_t", TI, 1}, {"size_t", TU, 4}, {"void", TV, 0}, {"double", TF, 4}, {"atomic_uint", TU, 4}, {"atomic_int", TI, 4}, {"min16float", TF, 4}};
    for (u32 i = 0; i < sizeof B / sizeof *B; i++) { int l = slen(B[i].n); if (sncmp(s, B[i].n, l)) continue; const char *e = s + l; if (B[i].k == TV) { if (*e) continue; o->k = TV; o->r = o->c = 0; o->z = 0; return 1; } if (!c->msl && (i > 4 && i != 17)) continue; o->k = B[i].k; o->z = B[i].z; if (!*e) return 1; if (!c->msl) { o->k = 0; continue; }
        if (e[0] >= '2' && e[0] <= '4' && !e[1]) { o->r = (u8)(e[0] - '0'); o->pk = (u8)k; return 1; } if (o->k == TF && e[0] >= '2' && e[0] <= '4' && e[1] == 'x' && e[2] >= '2' && e[2] <= '4' && !e[3]) { o->c = (u8)(e[0] - '0'); o->r = (u8)(e[2] - '0'); return 1; } o->k = 0; }
    if (c->msl) return 0;
    static const char *const P[] = {"vec", "ivec", "uvec", "bvec", "dvec"}; static const u8 PK[] = {TF, TI, TU, TB, TF};
    for (int i = 0; i < 5; i++) { int l = slen(P[i]); if (n == l + 1 && !sncmp(s, P[i], l) && s[l] >= '2' && s[l] <= '4') { o->k = PK[i]; o->r = (u8)(s[l] - '0'); return 1; } }
    if (!sncmp(s, "mat", 3) && s[3] >= '2' && s[3] <= '4') { if (n == 4) { o->k = TF; o->r = o->c = (u8)(s[3] - '0'); return 1; } if (n == 6 && s[4] == 'x' && s[5] >= '2' && s[5] <= '4') { o->k = TF; o->c = (u8)(s[3] - '0'); o->r = (u8)(s[5] - '0'); return 1; } }
    const char *q = s; int b = TF, im = 0; if (*q == 'i' && (q[1] == 's' || q[1] == 'i')) { b = TI; q++; } else if (*q == 'u' && (q[1] == 's' || q[1] == 'i')) { b = TU; q++; }
    if (!sncmp(q, "sampler", 7)) q += 7; else if (!sncmp(q, "image", 5)) { q += 5; im = 1; } else return 0;
    static const struct { const char *n; u8 d, a, s; } D[] = {{"1D", 1, 0, 0}, {"2D", 2, 0, 0}, {"3D", 3, 0, 0}, {"Cube", 4, 0, 0}, {"1DArray", 1, 1, 0}, {"2DArray", 2, 1, 0}, {"CubeArray", 4, 1, 0}, {"1DShadow", 1, 0, 1}, {"2DShadow", 2, 0, 1}, {"CubeShadow", 4, 0, 1}, {"2DArrayShadow", 2, 1, 1}, {"2DRect", 2, 0, 0}};
    for (u32 i = 0; i < 12; i++) if (!scmp(q, D[i].n)) { o->k = TX; o->r = (u8)b; o->c = 0; o->dim = D[i].d; o->arr = D[i].a; o->sh = D[i].s; o->acc = (u8)im; o->z = 0; return 1; }
    return 0;
}
static int structnamed(C *c, const Tok *t) { for (int i = c->nst - 1; i >= 0; i--) if (teq(t, c->st[i].name)) return i; return -1; }
static Sym *look(C *c, const Tok *t);
static int typestart(C *c) {
    if (T.k != K_ID) return 0; Ty q; char b[48]; tstr(&T, b, 48); if (is(c, "metal") && isat(c, 1, "::")) { c->p += 2; int r = typestart(c); c->p -= 2; return r; }
    static const char *const Q[] = {"const", "constexpr", "constant", "device", "thread", "threadgroup", "highp", "mediump", "lowp", "in", "out", "inout", "precise", "struct", "volatile", "uniform", "flat", "smooth", "static", "sampler", "texture2d", "texture1d", "texture3d", "texturecube", "depth2d", "depthcube", "texture2d_array", "depth2d_array", "texture_buffer", "vec", "array", "unsigned", "matrix", "inline", 0};
    for (int i = 0; Q[i]; i++) if (!scmp(b, Q[i])) { if (c->msl ? (i >= 6 && i <= 12) || i == 15 || i == 16 || i == 17 : i >= 19 || (i >= 2 && i <= 5) || i == 1) break; return 1; } if (look(c, &T)) return 0; return tname(c, b, &q) || structnamed(c, &T) >= 0;
}
typedef struct { int ty, sp, cons, ref, ptr, inout, stat; } Dq;
static int parsestruct(C *c);
static int ptype(C *c, Dq *d) {                                   /* a type with its qualifiers, without names or array sizes */
    memset(d, 0, sizeof *d); d->ty = -1; Ty q; char b[48];
    for (;;) {
        if (ac(c, "const") || ac(c, "constexpr")) { d->cons = 1; continue; } if (c->msl && ac(c, "constant")) { d->sp = SP_CONST; d->cons = 1; continue; } if (c->msl && ac(c, "device")) { d->sp = SP_DEV; continue; }
        if (!c->msl && ac(c, "in")) { d->inout |= 1; continue; } if (!c->msl && ac(c, "out")) { d->inout |= 2; continue; } if (!c->msl && ac(c, "inout")) { d->inout = 3; continue; } if (ac(c, "static")) { d->stat = 1; continue; } if (c->msl && ac(c, "threadgroup")) { bad(c, "threadgroup memory isn't there yet"); return 0; }
        if (ac(c, "volatile") || ac(c, "restrict") || (c->msl ? ac(c, "inline") || ac(c, "thread") : ac(c, "highp") || ac(c, "mediump") || ac(c, "lowp") || ac(c, "precise") || ac(c, "coherent") || ac(c, "flat") || ac(c, "smooth"))) continue; if (is(c, "metal") && isat(c, 1, "::")) { nx(c); nx(c); continue; }
        if (d->ty >= 0) break;
        if (is(c, "struct")) { if (c->t[c->p + 1].k == K_ID && !isat(c, 2, "{")) { nx(c); continue; } nx(c); int s = parsestruct(c); memset(&q, 0, sizeof q); q.k = TS; q.sid = (i16)s; d->ty = mkty(c, q); continue; }
        if (T.k != K_ID) break; tstr(&T, b, 48);
        if (c->msl && !scmp(b, "unsigned")) { nx(c); if (!ac(c, "int")) { if (ac(c, "char")) { tname(c, "uchar", &q); d->ty = mkty(c, q); continue; } if (ac(c, "short")) { tname(c, "ushort", &q); d->ty = mkty(c, q); continue; } } d->ty = vty(c, TU, 1, 1); continue; }
        if (c->msl && !scmp(b, "sampler")) { nx(c); memset(&q, 0, sizeof q); q.k = TM; d->ty = mkty(c, q); continue; }
        if (c->msl && (!sncmp(b, "texture", 7) || !sncmp(b, "depth", 5)) && isat(c, 1, "<")) { static const struct { const char *n; u8 d, a; } D[] = {{"1d", 1, 0}, {"2d", 2, 0}, {"3d", 3, 0}, {"cube", 4, 0}, {"2d_array", 2, 1}, {"cube_array", 4, 1}, {"1d_array", 1, 1}}; memset(&q, 0, sizeof q); q.k = TX; q.sh = b[0] == 'd'; const char *e = b + (q.sh ? 5 : 7); int k = 0; for (; k < 7; k++) if (!scmp(e, D[k].n)) break; if (k == 7) { bad(c, "%s isn't there yet", b); return 0; } q.dim = D[k].d; q.arr = D[k].a; nx(c); nx(c); Dq e2; ptype(c, &e2); q.r = e2.ty >= 0 ? TY(e2.ty)->k : TF; if (ac(c, ",")) { ac(c, "metal"); ac(c, "::"); ex(c, "access"); ex(c, "::"); if (is(c, "write") || is(c, "read_write")) q.acc = 1; nx(c); } ex(c, ">"); d->ty = mkty(c, q); continue; }
        if (c->msl && (!scmp(b, "vec") || !scmp(b, "array") || !scmp(b, "matrix")) && isat(c, 1, "<")) { nx(c); nx(c); Dq e; ptype(c, &e); ex(c, ","); int n = (int)T.v.u, m = 1; nx(c); if (b[0] == 'm') { ex(c, ","); m = (int)T.v.u; nx(c); } ex(c, ">"); if (e.ty < 0 || n < 1) { bad(c, "a type expected"); return 0; } if (b[0] == 'a') d->ty = arrty(c, e.ty, n); else { q = *TY(e.ty); if (n > 4 || m > 4) { bad(c, "not a vector"); return 0; } if (b[0] == 'v') q.r = (u8)n; else { q.c = (u8)n; q.r = (u8)m; } d->ty = mkty(c, q); } continue; }
        if (tname(c, b, &q)) { nx(c); d->ty = mkty(c, q); continue; }
        int s = structnamed(c, &T); if (s >= 0) { nx(c); memset(&q, 0, sizeof q); q.k = TS; q.sid = (i16)s; d->ty = mkty(c, q); continue; }
        break;
    }
    if (d->ty < 0) { tstr(&T, b, 48); bad(c, "'%s' isn't a type I know", b); d->ty = 0; return 0; }
    if (c->msl) for (;;) { if (ac(c, "*")) { d->ptr++; continue; } if (ac(c, "&")) { d->ref = 1; continue; } if (ac(c, "const") || ac(c, "restrict")) continue; break; } if (d->ptr > 1) bad(c, "a pointer to a pointer isn't there yet"); return 1;
}
static int constint(C *c);
static int dims(C *c, int t) {                                    /* [4][3] after a name; the last one is the innermost */
    int n[8], k = 0; while (is(c, "[") && !(c->msl && isat(c, 1, "[")) && k < 8) { nx(c); if (ac(c, "]")) { n[k++] = -1; continue; } n[k++] = constint(c); ex(c, "]"); if (n[k - 1] < 1) bad(c, "an array needs a size"); } while (k--) t = arrty(c, t, n[k]); return t;
}
static int attribs(C *c, int *ix, int *flat) {                    /* [[ ... ]] */
    int at = 0; static const struct { const char *n; int a; } A[] = {{"buffer", AT_BUF}, {"texture", AT_TEX}, {"sampler", AT_SMP}, {"attribute", AT_ATTR}, {"position", AT_POS}, {"point_size", AT_PSIZE}, {"color", AT_COLOR}, {"depth", AT_DEPTH}, {"stage_in", AT_STAGE}, {"vertex_id", AT_VID}, {"instance_id", AT_IID}, {"front_facing", AT_FRONT}, {"point_coord", AT_PCOORD}, {"thread_position_in_grid", AT_GID}, {"thread_position_in_threadgroup", AT_LID}, {"threadgroup_position_in_grid", AT_WGID}, {"thread_index_in_threadgroup", AT_LIDX}, {"threadgroups_per_grid", AT_NWG}, {"function_constant", AT_FC}, {"user", AT_USER}, {"base_vertex", AT_BVID}, {"base_instance", AT_BIID}, {"threads_per_threadgroup", AT_WGSIZE}, {"threads_per_grid", AT_GSIZE}, {"render_target_array_index", AT_LAYER}};
    while (is(c, "[") && isat(c, 1, "[")) { nx(c); nx(c);
        while (!is(c, "]") && T.k) { int k = 0; for (; k < 25; k++) if (is(c, A[k].n)) break; if (k < 25) { at = A[k].a; nx(c); *ix = 0; if (ac(c, "(")) { if (at == AT_USER) { u32 h = 7; for (int i = 0; i < T.n; i++) h = h * 31 + (u8)T.s[i]; *ix = (int)(h % 30000); nx(c); } else if (at == AT_DEPTH) nx(c); else *ix = constint(c); while (!is(c, ")") && T.k && !BAD) nx(c); ex(c, ")"); } }
            else if (ac(c, "flat")) *flat = 1; else if (ac(c, "early_fragment_tests")) c->s->early = 1; else { nx(c); if (ac(c, "(")) { while (!is(c, ")") && T.k) nx(c); nx(c); } } ac(c, ","); }
        ex(c, "]"); ex(c, "]"); }
    return at;
}
static int fields(C *c) {                                        /* after the { up to the } */
    int cap = 0; Fld *q = kmalloc(128 * sizeof *q); if (!q) { bad(c, "out of memory"); return 0; } int flat, at, ix;
    while (!is(c, "}") && T.k && !BAD) {
        flat = 0; at = 0; ix = 0; while (is(c, "layout")) { nx(c); ex(c, "("); while (!ac(c, ")") && T.k) { if (ac(c, "location")) { ex(c, "="); at = AT_USER; ix = constint(c); } else nx(c); } } if (is(c, "flat")) flat = 1; ac(c, "centroid"); ac(c, "noperspective"); ac(c, "invariant");
        Dq d; if (!ptype(c, &d)) break; do { if (cap >= 128) { bad(c, "too many parts in a struct"); break; } Fld *f = &q[cap++]; memset(f, 0, sizeof *f); if (T.k != K_ID) { bad(c, "a name expected"); break; } tstr(&T, f->name, 48); nx(c); if (d.ptr || d.ref) { bad(c, "a pointer in a struct isn't there yet"); break; } int t = d.ty; if (c->msl) { int a2 = attribs(c, &ix, &flat); if (a2) at = a2; } t = dims(c, t); if (c->msl) { int a2 = attribs(c, &ix, &flat); if (a2) at = a2; } f->ty = t; f->at = (i16)at; f->idx = (i16)ix; f->flat = (u8)(flat || (SCAL(TY(t)) && TY(t)->k != TF)); } while (ac(c, ",")); ex(c, ";"); }
    ex(c, "}"); int f0 = c->nf; if (c->nf + cap > 2000) { bad(c, "too many struct parts"); cap = 0; } memcpy(c->f + c->nf, q, (u32)cap * sizeof *q); c->nf += cap; kfree(q); return f0;
}
static int parsestruct(C *c) { char nm[48] = ""; if (T.k == K_ID) { tstr(&T, nm, 48); nx(c); } ex(c, "{"); int f0 = fields(c); if (c->nst >= 128) { bad(c, "too many structs"); return 0; } St *s = &c->st[c->nst]; scpy(s->name, nm, 48); s->f0 = f0; s->nf = c->nf - f0; return c->nst++; }

/* ---------------------------------------------------------------- values */
#define R2(op, n, a, b) cg_op2(&c->c, op, n, a, b)
#define R1(op, n, a) cg_op1(&c->c, op, n, a)
#define ISK(r) ((r) >= CG_CONST && (int)((r) - CG_CONST) < c->s->nk)
#define KV(r) (c->s->k[(r) - CG_CONST].v)
static Val rv(int ty, u32 r) { Val v; memset(&v, 0, sizeof v); v.ty = ty; v.m = M_REG; v.reg = r; v.dyn = -1; return v; }
static Val var(C *c, int ty, u32 r) { Val v = rv(ty, r); v.m = M_VAR; v.size = (u32)regs(c, ty); return v; }
static u32 mov(C *c, u32 d, u32 a, int n) { while (n > 0) { int k = n > 200 ? 200 : n; cg_op(&c->c, G_MOV, k, d, a, 0, 0); d += (u32)k; a += (u32)k; n -= k; } return d; }
static u32 dynreg(C *c, const Val *v) { u32 b = (u32)v->dyn; return v->off ? R2(G_IADD, 1, b, cg_k(&c->c, v->off)) : b; }
static int bx(C *c, const Ty *y, int L) { if (L != L_MSL) return 0; int z = y->k == TB ? 1 : y->z; (void)c; if (z == 4) return 0; if (y->k == TF) return 5; return z == 1 ? y->k == TI ? 2 : 1 : y->k == TI ? 4 : 3; }
static void bufio(C *c, int t, const Val *v, u32 off, u32 r, int st) {      /* registers r.. <-> memory, part by part */
    Ty *y = TY(t); if (BAD) return;
    if (y->k == TA) { u32 s = stride(c, y->el, v->lay); int n = regs(c, y->el); for (int i = 0; i < y->n; i++) bufio(c, y->el, v, off + (u32)i * s, r + (u32)(i * n), st); return; }
    if (y->k == TS) { for (int i = 0; i < c->st[y->sid].nf; i++) { int rg; u32 o = fldoff(c, y->sid, i, v->lay, &rg); bufio(c, c->f[c->st[y->sid].f0 + i].ty, v, off + o, r + (u32)rg, st); } return; }
    if (!SCAL(y)) { bad(c, "this can't be read from a buffer"); return; }
    u32 cs = colst(c, t, v->lay), b = v->dyn >= 0 ? (u32)v->dyn : cg_k(&c->c, 0); int x = bx(c, y, v->lay);
    for (int k = 0; k < y->c; k++) { u32 q = r + (u32)(k * y->r); if (st) { if (y->k == TB) { u32 o = cg_reg(&c->c, y->r); cg_op(&c->c, G_AND, y->r, o, q, cg_k(&c->c, 1), 0)->sb = 0; q = o; } Gi *i = cg_op(&c->c, G_STB, y->r, 0, off + (u32)k * cs, b, q); i->k = (u16)v->slot; i->x = (u8)x; } else { Gi *i = cg_op(&c->c, G_LDB, y->r, q, off + (u32)k * cs, b, 0); i->k = (u16)v->slot; i->x = (u8)x; if (y->k == TB) cg_op(&c->c, G_INE, y->r, q, q, cg_k(&c->c, 0), 0)->sb = 0; } }
}
static u32 ld(C *c, Val v) {                                      /* the value, in registers one after the other */
    int n = regs(c, v.ty); Ty *y = TY(v.ty); if (BAD) return 1; if (y->k == TP || y->k == TX || y->k == TM || v.m == M_VOID) { bad(c, "a value expected"); return 1; }
    if (v.nsw) { u32 base; Val w = v; w.nsw = 0; Ty q = *y; q.r = 1; for (int k = 0; k < v.nsw; k++) if (v.sw[k] >= q.r) q.r = (u8)(v.sw[k] + 1); q.pk = 0; if (v.m == M_BUF) q.pk = y->pk; w.ty = mkty(c, q); base = ld(c, w); int run_ = 1; for (int k = 1; k < v.nsw; k++) if (v.sw[k] != v.sw[0] + k) run_ = 0; if (run_) return base + v.sw[0]; if (ISK(base)) { u32 kv[4]; for (int k = 0; k < v.nsw; k++) kv[k] = KV(base + v.sw[k]); return cg_kn(&c->c, kv, v.nsw); } u32 d = cg_reg(&c->c, v.nsw); for (int k = 0; k < v.nsw; k++) mov(c, d + (u32)k, base + v.sw[k], 1); return d; }
    if (v.m == M_REG) return v.reg; if (v.m == M_VAR && v.dyn < 0) { if (v.off + (u32)n > v.size) { bad(c, "outside of the array"); return 1; } return v.reg + v.off; }
    u32 d = cg_reg(&c->c, n); if (v.m == M_VAR) { u32 b = dynreg(c, &v); for (int k = 0; k < n; k += 200) cg_op(&c->c, G_LDX, n - k > 200 ? 200 : n - k, d + (u32)k, v.reg, k ? R2(G_IADD, 1, b, cg_k(&c->c, (u32)k)) : b, v.size); } else bufio(c, v.ty, &v, v.off, d, 0); return d;
}
static void st_(C *c, Val v, u32 r) {
    int n = regs(c, v.ty); if (BAD) return; if (v.m == M_REG || v.m == M_VOID || v.ro) { bad(c, "this can't be changed"); return; } if (v.reg >= CG_CONST && v.m == M_VAR) { bad(c, "a constant can't be changed"); return; }
    if (v.nsw) { Ty q = *TY(v.ty); q.r = 1; int one = mkty(c, q); if (r + 4 > v.reg && r < v.reg + v.size && v.m == M_VAR) { u32 t = cg_reg(&c->c, v.nsw); mov(c, t, r, v.nsw); r = t; } for (int k = 0; k < v.nsw; k++) { Val w = v; w.nsw = 0; w.ty = one; w.off += v.sw[k] * (v.m == M_BUF ? colst(c, one, v.lay) : 1); st_(c, w, r + (u32)k); } return; }
    if (v.m == M_VAR && v.dyn < 0) { if (v.off + (u32)n > v.size) { bad(c, "outside of the array"); return; } if (r != v.reg + v.off) mov(c, v.reg + v.off, r, n); return; }
    if (v.m == M_VAR) { u32 b = dynreg(c, &v); for (int k = 0; k < n; k++) cg_op(&c->c, G_STX, 1, v.reg, 0, k ? R2(G_IADD, 1, b, cg_k(&c->c, (u32)k)) : b, r + (u32)k)->k = (u16)v.size; if (v.size > 65535) bad(c, "the array is too big"); return; }
    if (v.m == M_BUF) { c->s->writes = 1; bufio(c, v.ty, &v, v.off, r, 1); return; } bad(c, "this can't be changed");
}
static u32 conv(C *c, u32 r, int from, int to, int n) {           /* between number kinds */
    if (from == to || BAD) return r; int op; u32 d;
    if (ISK(r)) { u32 k[16]; int all = n <= 16; for (int i = 0; i < n && all; i++) { if (!ISK(r + (u32)i)) { all = 0; break; } union { u32 u; i32 i; float f; } v; v.u = KV(r + (u32)i); switch (to) { case TF: v.f = from == TI ? (float)v.i : from == TU ? (float)v.u : v.u ? 1.f : 0.f; break; case TI: case TU: if (from == TF) { if (to == TI) v.i = v.f > -2147483648.f && v.f < 2147483520.f ? (i32)v.f : 0; else v.u = v.f > 0 && v.f < 4294967040.f ? (u32)v.f : 0; } else if (from == TB) v.u &= 1; break; case TB: v.u = (from == TF ? v.f != 0 : v.u != 0) ? ~0u : 0; } k[i] = v.u; } if (all) return cg_kn(&c->c, k, n); }
    if (to == TB) { d = cg_reg(&c->c, n); cg_op(&c->c, from == TF ? G_FNE : G_INE, n, d, r, cg_k(&c->c, 0), 0)->sb = 0; return d; } if (from == TB) { d = cg_reg(&c->c, n); cg_op(&c->c, G_AND, n, d, r, to == TF ? cg_kf(&c->c, 1) : cg_k(&c->c, 1), 0)->sb = 0; return d; }
    op = to == TF ? from == TI ? G_I2F : G_U2F : from == TF ? to == TI ? G_F2I : G_F2U : 0; return op ? R1(op, n, r) : r;
}
static u32 narrow(C *c, u32 r, const Ty *y, int n) {              /* a char or short keeps its lowest bits only */
    if (y->z == 4 || y->k == TF || y->k == TB || y->k < TF) return r; u32 b = y->z == 1 ? 24 : 16; if (n <= 16) { u32 k[16]; int i = 0; for (; i < n && ISK(r + (u32)i); i++) k[i] = y->k == TU ? KV(r + (u32)i) << b >> b : (u32)((i32)(KV(r + (u32)i) << b) >> b); if (i == n) return cg_kn(&c->c, k, n); }
    u32 s = cg_k(&c->c, b), t = cg_reg(&c->c, n); cg_op(&c->c, G_SHL, n, t, r, s, 0)->sb = 0; cg_op(&c->c, y->k == TU ? G_SHR : G_SAR, n, t, t, s, 0)->sb = 0; return t;
}
static u32 spreadr(C *c, u32 r, int n) { if (n == 1) return r; if (ISK(r)) { u32 k[16]; for (int i = 0; i < n && i < 16; i++) k[i] = KV(r); return cg_kn(&c->c, k, n > 16 ? 16 : n); } u32 d = cg_reg(&c->c, n); cg_op(&c->c, G_MOV, n, d, r, 0, 0)->sa = 0; return d; }
static u32 as(C *c, Val v, int to) {                              /* turned into another type, as an assignment does */
    Ty *a = TY(v.ty), *b = TY(to); if (v.ty == to) return ld(c, v); u32 r = ld(c, v); if (BAD) return 1; if (a->k == TA && b->k == TA && regs(c, v.ty) == regs(c, to)) return r; if (a->k == TS && b->k == TS && a->sid == b->sid) return r;
    if (!SCAL(a) || !SCAL(b)) { bad(c, "the types don't fit"); return 1; } int n = a->r * a->c, m = b->r * b->c; if (n != m && n != 1) { bad(c, "the sizes don't fit: %d and %d parts", n, m); return 1; } r = conv(c, r, a->k, b->k, n); if (a->z != b->z || a->k != b->k) r = narrow(c, r, b, n); if (n == 1 && m > 1 && b->c > 1) { bad(c, "a matrix expected"); return 1; } return n == m ? r : spreadr(c, r, m);
}
static Val expr(C *c); static Val assign(C *c); static Val unary(C *c);
static u32 cond(C *c, Val v) { u32 r = ld(c, v); Ty *y = TY(v.ty); if (BAD) return 1; if (!SCAL(y) || y->r * y->c != 1) { bad(c, "a condition expected"); return 1; } return conv(c, r, y->k, TB, 1); }
static int constint(C *c) { Val v = assign(c); if (BAD) return 0; u32 r = conv(c, ld(c, v), TY(v.ty)->k, TI, 1); if (!ISK(r)) { bad(c, "this has to be a constant"); return 0; } return (int)KV(r); }
static Val index_(C *c, Val v, Val ix) {
    Ty *y = TY(v.ty); u32 r = conv(c, ld(c, ix), TY(ix.ty)->k, TI, 1); if (BAD) return v; int k = ISK(r), n = k ? (int)KV(r) : 0;
    if (v.m == M_TEX && y->k == TA) { if (!k || n < 0 || n >= y->n) { bad(c, "a list of textures needs a constant number here"); return v; } v.slot += n; if (v.reg < GP_SLOTS) v.reg += (u32)n; v.ty = y->el; return v; }
    if (v.nsw || v.m == M_REG) { u32 q = ld(c, v); int m = regs(c, v.ty); u32 t = q; if (v.nsw) m = v.nsw; int ro = 1; (void)ro; v.m = M_VAR; v.reg = t; v.size = (u32)m; v.off = 0; v.dyn = -1; v.nsw = 0; v.ro = 1; }
    int el; u32 s, lim = 0; if (y->k == TA) { el = y->el; s = v.m == M_BUF ? stride(c, el, v.lay) : (u32)regs(c, el); lim = (u32)y->n; } else if (y->k == TP) { el = y->el; s = v.m == M_BUF ? stride(c, el, v.lay) : (u32)regs(c, el); } else if (SCAL(y)) { Ty q = *y; lim = q.c > 1 ? q.c : q.r; if (q.c > 1) { q.c = 1; s = v.m == M_BUF ? colst(c, v.ty, v.lay) : q.r; } else { q.r = 1; s = 1; } el = mkty(c, q); if (TY(v.ty)->c == 1 && v.m == M_BUF) s = colst(c, el, v.lay); if (lim == 1) { bad(c, "this has no parts"); return v; } } else { bad(c, "this isn't a list"); return v; }
    if (k) { if (lim && lim != ~0u && (u32)n >= lim) { bad(c, "number %d is outside of the list", n); return v; } if (n < 0 && v.m != M_BUF) { bad(c, "outside of the list"); return v; } v.off += (u32)n * s; }
    else { u32 q = s == 1 ? r : R2(G_IMUL, 1, r, cg_k(&c->c, s)); if (v.dyn >= 0) q = R2(G_IADD, 1, (u32)v.dyn, q); v.dyn = (int)q; }
    v.ty = el; return v;
}
static Val member(C *c, Val v, const Tok *t) {
    Ty *y = TY(v.ty); char nm[48]; tstr(t, nm, 48); if (BAD) return v;
    if (y->k == TS) { St *s = &c->st[y->sid]; for (int i = 0; i < s->nf; i++) if (!scmp(c->f[s->f0 + i].name, nm)) { int rg; u32 o = fldoff(c, y->sid, i, v.lay, &rg); v.ty = c->f[s->f0 + i].ty; if (v.m == M_REG) v.reg += (u32)rg; else v.off += v.m == M_BUF ? o : (u32)rg; return v; } bad(c, "%s has no '%s'", s->name, nm); return v; }
    if (SCAL(y) && y->c == 1) { static const char *const S[3] = {"xyzw", "rgba", "stpq"}; int n = t->n, set = -1; u8 sw[4]; if (n > 4) goto no; for (int i = 0; i < n; i++) { int f = -1; for (int k = 0; k < 3; k++) for (int j = 0; j < 4; j++) if (S[k][j] == nm[i] && (set < 0 || set == k)) { f = j; set = k; goto got; } got: if (f < 0 || f >= y->r) goto no; sw[i] = v.nsw ? v.sw[f] : (u8)f; }
        Ty q = *y; q.r = (u8)n; if (v.m != M_BUF) q.pk = 0; v.ty = mkty(c, q); v.nsw = (u8)n; memcpy(v.sw, sw, 4); if (v.m == M_REG && n == 1) { v.reg += sw[0]; v.nsw = 0; } return v; }
no: bad(c, "there is no '%s' here", nm); return v;
}
/* a value from parts: vec4(v, 1), float3x3(a, b, c), Light{...} */
static Val build(C *c, int ty, Val *a, int n) {
    Ty *y = TY(ty); int m = regs(c, ty); u32 r[64]; if (BAD) return rv(ty, 1);
    if (y->k == TA || y->k == TS) { int want = y->k == TA ? y->n : c->st[y->sid].nf; if (n > want) { bad(c, "too many values"); return rv(ty, 1); } u32 d = cg_reg(&c->c, m), q = 0; int allk = m > 0; u32 *kv = kmalloc((u32)m * 4 + 4); if (!kv) return rv(ty, d); int code0 = c->s->n;
        for (int i = 0; i < want; i++) { int et = y->k == TA ? y->el : c->f[c->st[y->sid].f0 + i].ty, e = regs(c, et); if (i < n) { u32 s = as(c, a[i], et); for (int k = 0; k < e; k++) if (ISK(s + (u32)k)) kv[q + (u32)k] = KV(s + (u32)k); else allk = 0; mov(c, d + q, s, e); } else { memset(kv + q, 0, (u32)e * 4); for (int k = 0; k < e; k++) mov(c, d + q + (u32)k, cg_k(&c->c, 0), 1); } q += (u32)e; }
        if (allk && !BAD) { c->s->n = code0; d = cg_kn(&c->c, kv, m); } kfree(kv); return rv(ty, d); }
    if (!SCAL(y)) { bad(c, "this can't be made"); return rv(ty, 1); }
    if (n == 1) { Ty *s = TY(a[0].ty); if (!SCAL(s)) { bad(c, "a number expected"); return rv(ty, 1); } u32 q = ld(c, a[0]); int k = s->r * s->c; q = conv(c, q, s->k, y->k, k); if (s->z != y->z || s->k != y->k) q = narrow(c, q, y, k);
        if (y->c > 1 && k == 1) { u32 z = cg_k(&c->c, 0); for (int i = 0; i < m; i++) r[i] = i / y->r == i % y->r ? q : z; goto pack; } if (y->c > 1 && s->c > 1) { for (int i = 0; i < m; i++) { int C_ = i / y->r, R_ = i % y->r; r[i] = C_ < s->c && R_ < s->r ? q + (u32)(C_ * s->r + R_) : cg_kf(&c->c, C_ == R_ ? 1 : 0); } goto pack; }
        if (k == 1) return rv(ty, spreadr(c, q, m)); if (k < m) { bad(c, "%d values are too few", k); return rv(ty, 1); } return rv(ty, q); }
    { int k = 0; for (int i = 0; i < n; i++) { Ty *s = TY(a[i].ty); if (!SCAL(s)) { bad(c, "a number expected"); return rv(ty, 1); } u32 q = conv(c, ld(c, a[i]), s->k, y->k, s->r * s->c); if (s->z != y->z || s->k != y->k) q = narrow(c, q, y, s->r * s->c); for (int j = 0; j < s->r * s->c && k < m; j++) r[k++] = q + (u32)j; } if (k < m) { if (!n) { while (k < m) r[k++] = cg_k(&c->c, 0); } else { bad(c, "%d values are too few", k); return rv(ty, 1); } } }
pack:; int allk = 1; for (int i = 0; i < m; i++) if (!ISK(r[i])) allk = 0; if (allk) { u32 k[16]; for (int i = 0; i < m; i++) k[i] = KV(r[i]); return rv(ty, cg_kn(&c->c, k, m)); }
    u32 d = cg_reg(&c->c, m); for (int i = 0; i < m;) { int j = 1; while (i + j < m && r[i + j] == r[i] + (u32)j) j++; mov(c, d + (u32)i, r[i], j); i += j; } return rv(ty, d);
}
static void initlist(C *c, int ty, Val *o) {                      /* { a, b, { c } } */
    Ty *y = TY(ty); Val a[1]; int n = 0, cap = 0; Val *q = 0; ex(c, "{"); int want = y->k == TA ? y->n : y->k == TS ? c->st[y->sid].nf : 16; int el;
    while (!is(c, "}") && T.k && !BAD) { el = y->k == TA ? y->el : y->k == TS && n < want ? c->f[c->st[y->sid].f0 + n].ty : ty; if (is(c, ".") && y->k == TS) { bad(c, ".name = in a list isn't there yet"); break; } if (is(c, "{")) initlist(c, el, a); else a[0] = assign(c); if (n >= cap) { int m = cap ? cap * 2 : 16; Val *z = m <= 65536 ? kmalloc((u32)m * sizeof *z) : 0; if (!z) { bad(c, "the list is too long"); break; } if (q) memcpy(z, q, (u32)n * sizeof *z); kfree(q); q = z; cap = m; } q[n++] = a[0]; if (!ac(c, ",")) break; }
    ex(c, "}"); if (y->k == TA && y->n < 0) { ty = arrty(c, y->el, n); } *o = build(c, ty, q, n); kfree(q);
}
static Val arith(C *c, int op, Val a, Val b) {                    /* op: + - * / % and so on, as the character; 1 << 2 >> 3 < 4 > 5 <= 6 >= 7 == 8 != */
    Ty x = *TY(a.ty), y = *TY(b.ty); if (BAD) return a;
    if (x.k == TP && (op == '+' || op == '-')) { if (op == '-') b = arith(c, '-', rv(vty(c, TI, 1, 1), cg_k(&c->c, 0)), b); int pt = a.ty; Val v = index_(c, a, b); v.ty = pt; return v; }
    if ((op == 7 || op == 8) && (x.k == TA || x.k == TS) && a.ty == b.ty) { u32 p = ld(c, a), q = ld(c, b); int n = regs(c, a.ty); if (n > 250) { bad(c, "too big to compare"); return a; } u32 t = R2(G_IEQ, n, p, q), d = cg_reg(&c->c, 1); cg_op(&c->c, G_ALL, n, d, t, 0, 0); if (op == 8) d = R1(G_NOT, 1, d); return rv(vty(c, TB, 1, 1), d); }
    if (!SCAL(&x) || !SCAL(&y)) { bad(c, "numbers expected"); return a; }
    u32 p = ld(c, a), q = ld(c, b); int n = x.r * x.c, m = y.r * y.c, k = x.k == TF || y.k == TF ? TF : op == '&' || op == '|' || op == '^' || op == 7 || op == 8 ? (x.k == TB && y.k == TB ? TB : x.k == TU || y.k == TU ? TU : TI) : x.k == TU || y.k == TU ? TU : TI; if (op == 1 || op == 2) k = x.k == TB ? TI : x.k;
    if (BAD) return a; p = conv(c, p, x.k, k, n); q = conv(c, q, y.k, op == 1 || op == 2 ? TI : k, m);
    if (op == '*' && (x.c > 1 || y.c > 1) && n > 1 && m > 1) {     /* matrices */
        if (x.c > 1) { if (x.c != y.r) { bad(c, "the matrix doesn't fit"); return a; } return rv(vty(c, TF, x.r, y.c), cg_matmul(&c->c, p, x.r, x.c, q, y.c)); }
        if (x.r != y.r) { bad(c, "the matrix doesn't fit"); return a; } u32 d = cg_reg(&c->c, y.c); for (int i = 0; i < y.c; i++) cg_op(&c->c, G_DOT, x.r, d + (u32)i, p, q + (u32)(i * y.r), 0); return rv(vty(c, TF, y.c, 1), d); }
    if (n != m && n != 1 && m != 1) { bad(c, "%d and %d parts don't go together", n, m); return a; }
    int w = n > m ? n : m, f = k == TF, u = k == TU, o = 0, sw = 0, cmp = 0; Ty z = n >= m ? x : y;
    switch (op) { case '+': o = f ? G_FADD : G_IADD; break; case '-': o = f ? G_FSUB : G_ISUB; break; case '*': o = f ? G_FMUL : G_IMUL; break; case '/': o = f ? G_FDIV : u ? G_UDIV : G_SDIV; break; case '%': o = f ? G_FREM : u ? G_UREM : G_SREM; break; case '&': o = G_AND; break; case '|': o = G_OR; break; case '^': o = G_XOR; break; case 1: o = G_SHL; break; case 2: o = u ? G_SHR : G_SAR; break;
        case 3: o = f ? G_FLT : u ? G_ULT : G_SLT; cmp = 1; break; case 4: o = f ? G_FLT : u ? G_ULT : G_SLT; sw = cmp = 1; break; case 5: o = f ? G_FLE : u ? G_ULE : G_SLE; cmp = 1; break; case 6: o = f ? G_FLE : u ? G_ULE : G_SLE; sw = cmp = 1; break; case 7: o = f ? G_FEQ : G_IEQ; cmp = 1; break; case 8: o = f ? G_FNE : G_INE; cmp = 1; break; }
    if (!f && k != TB && x.z < 4 && y.z < 4) z.z = x.z > y.z ? x.z : y.z; else if (f && x.z == 2 && y.z == 2) z.z = 2; else z.z = 4; z.k = (u8)(cmp ? TB : k); z.pk = 0; if (cmp) z.z = 4; int rt = mkty(c, z);
    if (w == 1 && ISK(p) && ISK(q)) { union { u32 u; i32 i; float f; } A = {KV(p)}, B = {KV(q)}, V = {0}; int ok = 1; if (f) switch (op) { case '+': V.f = A.f + B.f; break; case '-': V.f = A.f - B.f; break; case '*': V.f = A.f * B.f; break; case '/': if (B.f != 0) V.f = A.f / B.f; else ok = 0; break; default: ok = 0; } else switch (op) { case '+': V.u = A.u + B.u; break; case '-': V.u = A.u - B.u; break; case '*': V.u = A.u * B.u; break; case '/': if (!B.u || B.u == ~0u) ok = 0; else if (u) V.u = A.u / B.u; else V.i = A.i / B.i; break; case 1: V.u = A.u << (B.u & 31); break; case 2: if (u) V.u = A.u >> (B.u & 31); else V.i = A.i >> (B.u & 31); break; case '&': V.u = A.u & B.u; break; case '|': V.u = A.u | B.u; break; default: ok = 0; } if (ok) return rv(rt, cg_k(&c->c, V.u)); }
    u32 d = cg_reg(&c->c, w); Gi *i = sw ? cg_op(&c->c, o, w, d, q, p, 0) : cg_op(&c->c, o, w, d, p, q, 0); i->sa = (sw ? m : n) > 1 || w == 1; i->sb = (sw ? n : m) > 1 || w == 1;
    if ((op == 7 || op == 8) && !c->msl && w > 1) { u32 e = cg_reg(&c->c, 1); cg_op(&c->c, op == 7 ? G_ALL : G_ANY, w, e, d, 0, 0); return rv(vty(c, TB, 1, 1), e); }
    if (!f && !cmp && z.z < 4) { u32 sh = cg_k(&c->c, z.z == 1 ? 24 : 16), t = cg_reg(&c->c, w); cg_op(&c->c, G_SHL, w, t, d, sh, 0)->sb = 0; cg_op(&c->c, u ? G_SHR : G_SAR, w, t, t, sh, 0)->sb = 0; d = t; }
    return rv(rt, d);
}

/* ---------------------------------------------------------------- functions that are built in */
enum { F_1, F_2, F_3, F_X };
enum { X_DOT = 1000, X_LENGTH, X_DIST, X_NORM, X_CROSS, X_REFLECT, X_REFRACT, X_FACEF, X_MIX, X_CLAMP, X_SAT, X_STEP, X_SMOOTH, X_ANY, X_ALL, X_NOT, X_LT, X_LE, X_GT, X_GE, X_EQ, X_NE, X_TRANSP, X_INV, X_DET, X_OUTER, X_MCOMP, X_SELECT, X_RAD, X_DEG, X_EXP, X_LOG, X_LOG10, X_ATAN, X_ABS, X_SIGN, X_MIN, X_MAX, X_F2I, X_F2U, X_I2F, X_U2F, X_FMA, X_MODF, X_ISNAN, X_ISINF, X_LEN2, X_DIST2, X_EXP10, X_SINCOS, X_POPC, X_BREV, X_FINDL, X_FINDM, X_CLZ, X_CTZ, X_BFEX, X_BFIN, X_PACK, X_UNPACK, X_ATOM, X_DISCARD, X_COPYS, X_RECIP, X_LDEXP, X_ISFIN, X_FMOD, X_FDIM, X_PH, X_UPH, X_MED3, X_NOP };
static const struct { const char *n; int op; u8 f, lang; u16 x; } BF[] = {     /* lang: 1 GLSL 2 Metal 3 both */
    {"sin", G_SIN, F_1, 3, 0}, {"cos", G_COS, F_1, 3, 0}, {"tan", G_TAN, F_1, 3, 0}, {"asin", G_ASIN, F_1, 3, 0}, {"acos", G_ACOS, F_1, 3, 0}, {"sinh", G_SINH, F_1, 3, 0}, {"cosh", G_COSH, F_1, 3, 0}, {"tanh", G_TANH, F_1, 3, 0}, {"asinh", G_ASINH, F_1, 3, 0}, {"acosh", G_ACOSH, F_1, 3, 0}, {"atanh", G_ATANH, F_1, 3, 0}, {"exp2", G_EXP2, F_1, 3, 0}, {"log2", G_LOG2, F_1, 3, 0}, {"sqrt", G_SQRT, F_1, 3, 0}, {"inversesqrt", G_RSQ, F_1, 1, 0}, {"rsqrt", G_RSQ, F_1, 2, 0}, {"fabs", G_FABS, F_1, 2, 0},
    {"floor", G_FLOOR, F_1, 3, 0}, {"ceil", G_CEIL, F_1, 3, 0}, {"trunc", G_TRUNC, F_1, 3, 0}, {"round", G_RINT, F_1, 3, 1}, {"roundEven", G_RINT, F_1, 1, 0}, {"rint", G_RINT, F_1, 2, 0}, {"fract", G_FRACT, F_1, 3, 0}, {"dFdx", G_DDX, F_1, 1, 0}, {"dFdy", G_DDY, F_1, 1, 0}, {"dfdx", G_DDX, F_1, 2, 0}, {"dfdy", G_DDY, F_1, 2, 0}, {"fwidth", G_FWIDTH, F_1, 3, 0}, {"dFdxFine", G_DDX, F_1, 1, 0}, {"dFdyFine", G_DDY, F_1, 1, 0}, {"dFdxCoarse", G_DDX, F_1, 1, 0}, {"dFdyCoarse", G_DDY, F_1, 1, 0}, {"fwidthFine", G_FWIDTH, F_1, 1, 0},
    {"pow", G_POW, F_2, 3, 0}, {"powr", G_POW, F_2, 2, 0}, {"atan2", G_ATAN2, F_2, 2, 0}, {"mod", G_FMOD, F_2, 1, 0}, {"fmod", G_FREM, F_2, 2, 0}, {"fmin", G_FMIN, F_2, 2, 0}, {"fmax", G_FMAX, F_2, 2, 0},
    {"atan", X_ATAN, F_X, 3, 0}, {"abs", X_ABS, F_X, 3, 0}, {"sign", X_SIGN, F_X, 3, 0}, {"min", X_MIN, F_X, 3, 0}, {"max", X_MAX, F_X, 3, 0}, {"clamp", X_CLAMP, F_X, 3, 0}, {"saturate", X_SAT, F_X, 2, 0}, {"mix", X_MIX, F_X, 3, 0}, {"step", X_STEP, F_X, 3, 0}, {"smoothstep", X_SMOOTH, F_X, 3, 0}, {"dot", X_DOT, F_X, 3, 0}, {"length", X_LENGTH, F_X, 3, 0}, {"distance", X_DIST, F_X, 3, 0}, {"length_squared", X_LEN2, F_X, 2, 0}, {"distance_squared", X_DIST2, F_X, 2, 0}, {"normalize", X_NORM, F_X, 3, 0}, {"cross", X_CROSS, F_X, 3, 0}, {"reflect", X_REFLECT, F_X, 3, 0}, {"refract", X_REFRACT, F_X, 3, 0}, {"faceforward", X_FACEF, F_X, 3, 0},
    {"any", X_ANY, F_X, 3, 0}, {"all", X_ALL, F_X, 3, 0}, {"not", X_NOT, F_X, 1, 0}, {"lessThan", X_LT, F_X, 1, 3}, {"greaterThan", X_LT, F_X, 1, 4}, {"lessThanEqual", X_LT, F_X, 1, 5}, {"greaterThanEqual", X_LT, F_X, 1, 6}, {"equal", X_LT, F_X, 1, 7}, {"notEqual", X_LT, F_X, 1, 8}, {"transpose", X_TRANSP, F_X, 3, 0}, {"inverse", X_INV, F_X, 1, 0}, {"determinant", X_DET, F_X, 3, 0}, {"outerProduct", X_OUTER, F_X, 1, 0}, {"matrixCompMult", X_MCOMP, F_X, 1, 0}, {"select", X_SELECT, F_X, 2, 0},
    {"radians", X_RAD, F_X, 1, 0}, {"degrees", X_DEG, F_X, 1, 0}, {"exp", X_EXP, F_X, 3, 0}, {"exp10", X_EXP10, F_X, 2, 0}, {"log", X_LOG, F_X, 3, 0}, {"log10", X_LOG10, F_X, 2, 0}, {"floatBitsToInt", X_F2I, F_X, 1, TI}, {"floatBitsToUint", X_F2I, F_X, 1, TU}, {"intBitsToFloat", X_F2I, F_X, 1, TF}, {"uintBitsToFloat", X_F2I, F_X, 1, TF}, {"fma", X_FMA, F_X, 3, 0}, {"modf", X_MODF, F_X, 3, 0}, {"isnan", X_ISNAN, F_X, 3, G_ISNAN}, {"isinf", X_ISNAN, F_X, 3, G_ISINF}, {"isfinite", X_ISFIN, F_X, 2, 0}, {"sincos", X_SINCOS, F_X, 2, 0}, {"copysign", X_COPYS, F_X, 2, 0}, {"ldexp", X_LDEXP, F_X, 3, 0}, {"fdim", X_FDIM, F_X, 2, 0},
    {"bitCount", X_POPC, F_X, 1, G_POPC}, {"popcount", X_POPC, F_X, 2, G_POPC}, {"bitfieldReverse", X_POPC, F_X, 1, G_BREV}, {"reverse_bits", X_POPC, F_X, 2, G_BREV}, {"findLSB", X_POPC, F_X, 1, G_CTZ}, {"findMSB", X_FINDM, F_X, 1, 0}, {"clz", X_CLZ, F_X, 2, 0}, {"ctz", X_CTZ, F_X, 2, 0}, {"bitfieldExtract", X_BFEX, F_X, 1, 0}, {"extract_bits", X_BFEX, F_X, 2, 0}, {"bitfieldInsert", X_BFIN, F_X, 1, 0}, {"insert_bits", X_BFIN, F_X, 2, 0},
    {"packUnorm4x8", X_PACK, F_X, 1, 4}, {"packUnorm2x16", X_PACK, F_X, 1, 2}, {"packSnorm4x8", X_PACK, F_X, 1, 12}, {"packSnorm2x16", X_PACK, F_X, 1, 10}, {"unpackUnorm4x8", X_UNPACK, F_X, 1, 4}, {"unpackUnorm2x16", X_UNPACK, F_X, 1, 2}, {"unpackSnorm4x8", X_UNPACK, F_X, 1, 12}, {"unpackSnorm2x16", X_UNPACK, F_X, 1, 10}, {"packHalf2x16", X_PH, F_X, 1, 0}, {"unpackHalf2x16", X_UPH, F_X, 1, 0}, {"pack_float_to_unorm4x8", X_PACK, F_X, 2, 4}, {"unpack_unorm4x8_to_float", X_UNPACK, F_X, 2, 4},
    {"atomicAdd", X_ATOM, F_X, 1, 0}, {"atomicMin", X_ATOM, F_X, 1, 1}, {"atomicMax", X_ATOM, F_X, 1, 2}, {"atomicAnd", X_ATOM, F_X, 1, 5}, {"atomicOr", X_ATOM, F_X, 1, 6}, {"atomicXor", X_ATOM, F_X, 1, 7}, {"atomicExchange", X_ATOM, F_X, 1, 8}, {"atomicCompSwap", X_ATOM, F_X, 1, 9}, {"atomic_fetch_add_explicit", X_ATOM, F_X, 2, 0}, {"atomic_fetch_sub_explicit", X_ATOM, F_X, 2, 10}, {"atomic_fetch_min_explicit", X_ATOM, F_X, 2, 1}, {"atomic_fetch_max_explicit", X_ATOM, F_X, 2, 2}, {"atomic_fetch_and_explicit", X_ATOM, F_X, 2, 5}, {"atomic_fetch_or_explicit", X_ATOM, F_X, 2, 6}, {"atomic_fetch_xor_explicit", X_ATOM, F_X, 2, 7}, {"atomic_exchange_explicit", X_ATOM, F_X, 2, 8}, {"atomic_store_explicit", X_ATOM, F_X, 2, 8}, {"atomic_load_explicit", X_ATOM, F_X, 2, 100}, {"discard_fragment", X_DISCARD, F_X, 2, 0}, {"median3", X_MED3, F_X, 2, 0}, {"max3", X_MAX, F_X, 2, 0}, {"min3", X_MIN, F_X, 2, 0}, {0, 0, 0, 0, 0}};
static int same(C *c, Val *a, int n, u32 *r, int fl, int *k) {     /* all values with the same number of parts and of the same kind; returns the type */
    int w = 1, kk = TB, z = 0; Ty big = {0}; for (int i = 0; i < n; i++) { Ty *y = TY(a[i].ty); if (!SCAL(y)) { bad(c, "a number expected"); return a[0].ty; } int m = y->r * y->c; if (m >= w) { w = m; big = *y; } if (y->k == TF) kk = TF; else if (y->k == TU && kk != TF) kk = TU; else if (y->k == TI && kk != TF && kk != TU) kk = TI; if (y->z > z) z = y->z; }
    if (fl) kk = TF; else if (kk == TB) kk = TI; for (int i = 0; i < n; i++) { Ty *y = TY(a[i].ty); int m = y->r * y->c; u32 q = conv(c, ld(c, a[i]), y->k, kk, m); if (m != w) { if (m != 1) { bad(c, "the sizes don't fit"); return a[0].ty; } q = spreadr(c, q, w); } r[i] = q; }
    big.k = (u8)kk; big.pk = 0; big.z = (u8)(z ? z : 4); if (k) *k = kk; return mkty(c, big);
}
static int partsof(C *c, int t) { Ty *y = TY(t); return y->r * y->c; }
static Val builtin(C *c, int bi, Val *a, int n) {
    u32 r[6]; int t, k, w; int op = BF[bi].op, x = BF[bi].x; Cg *g = &c->c; if (BAD) return rv(0, 1); if (n > 5 || (n < 1 && op != X_DISCARD)) { bad(c, "%s: the number of values doesn't fit", BF[bi].n); return rv(0, 1); }
    static const u8 need[4] = {1, 2, 3, 0}; if (BF[bi].f != F_X && n < need[BF[bi].f]) { bad(c, "%s needs more values", BF[bi].n); return rv(0, 1); }
#define NEED(q) if (n < (q)) { bad(c, "%s needs more values", BF[bi].n); return rv(0, 1); }
    if (BF[bi].f == F_1) { t = same(c, a, 1, r, 1, 0); if (x == 1) { w = partsof(c, t); u32 s = R1(G_FSIGN, w, r[0]), h = cg_reg(g, w); cg_op(g, G_MAD, w, h, s, cg_kf(g, .5f), r[0])->sb = 0; return rv(t, R1(G_TRUNC, w, h)); } return rv(t, R1(op, partsof(c, t), r[0])); }
    if (BF[bi].f == F_2) { t = same(c, a, 2, r, 1, 0); return rv(t, R2(op, partsof(c, t), r[0], r[1])); }
    int f1 = vty(c, TF, 1, 1);
    switch (op) {
    case X_ATAN: t = same(c, a, n > 1 ? 2 : 1, r, 1, 0); w = partsof(c, t); return rv(t, n > 1 ? R2(G_ATAN2, w, r[0], r[1]) : R1(G_ATAN, w, r[0]));
    case X_ABS: t = same(c, a, 1, r, 0, &k); return rv(t, k == TU ? r[0] : R1(k == TF ? G_FABS : G_IABS, partsof(c, t), r[0])); case X_SIGN: t = same(c, a, 1, r, 0, &k); return rv(t, R1(k == TF ? G_FSIGN : G_ISIGN, partsof(c, t), r[0]));
    case X_MIN: case X_MAX: NEED(2) t = same(c, a, n, r, 0, &k); w = partsof(c, t); op = op == X_MIN ? k == TF ? G_FMIN : k == TU ? G_UMIN : G_SMIN : k == TF ? G_FMAX : k == TU ? G_UMAX : G_SMAX; { u32 q = R2(op, w, r[0], r[1]); if (n > 2) q = R2(op, w, q, r[2]); return rv(t, q); }
    case X_MED3: NEED(3) t = same(c, a, 3, r, 1, 0); w = partsof(c, t); return rv(t, R2(G_FMAX, w, R2(G_FMIN, w, r[0], r[1]), R2(G_FMIN, w, R2(G_FMAX, w, r[0], r[1]), r[2])));
    case X_CLAMP: NEED(3) t = same(c, a, 3, r, 0, &k); w = partsof(c, t); return rv(t, R2(k == TF ? G_FMIN : k == TU ? G_UMIN : G_SMIN, w, R2(k == TF ? G_FMAX : k == TU ? G_UMAX : G_SMAX, w, r[0], r[1]), r[2]));
    case X_SAT: { t = same(c, a, 1, r, 1, 0); w = partsof(c, t); u32 d = cg_reg(g, w); cg_op(g, G_FMAX, w, d, r[0], cg_kf(g, 0), 0)->sb = 0; u32 e = cg_reg(g, w); cg_op(g, G_FMIN, w, e, d, cg_kf(g, 1), 0)->sb = 0; return rv(t, e); }
    case X_MIX: { NEED(3) if (TY(a[2].ty)->k == TB) { u32 s = ld(c, a[2]); Val q[2] = {a[0], a[1]}; t = same(c, q, 2, r, 0, 0); w = partsof(c, t); u32 d = cg_reg(g, w); cg_op(g, G_SEL, w, d, s, r[1], r[0])->sa = partsof(c, a[2].ty) > 1 || w == 1; return rv(t, d); } t = same(c, a, 3, r, 1, 0); w = partsof(c, t); return rv(t, cg_op3(g, G_MAD, w, R2(G_FSUB, w, r[1], r[0]), r[2], r[0])); }
    case X_SELECT: { NEED(3) u32 s = conv(c, ld(c, a[2]), TY(a[2].ty)->k, TB, partsof(c, a[2].ty)); t = same(c, a, 2, r, 0, 0); w = partsof(c, t); u32 d = cg_reg(g, w); cg_op(g, G_SEL, w, d, s, r[1], r[0])->sa = partsof(c, a[2].ty) > 1 || w == 1; return rv(t, d); }
    case X_STEP: { NEED(2) t = same(c, a, 2, r, 1, 0); w = partsof(c, t); u32 q = R2(G_FLE, w, r[0], r[1]), d = cg_reg(g, w); cg_op(g, G_AND, w, d, q, cg_kf(g, 1), 0)->sb = 0; return rv(t, d); }
    case X_SMOOTH: NEED(3) t = same(c, a, 3, r, 1, 0); return rv(t, cg_smooth(g, partsof(c, t), r[0], r[1], r[2])); case X_FMA: NEED(3) t = same(c, a, 3, r, 1, 0); return rv(t, cg_op3(g, G_MAD, partsof(c, t), r[0], r[1], r[2]));
    case X_DOT: NEED(2) t = same(c, a, 2, r, 0, &k); w = partsof(c, t); if (k != TF) { u32 s = R2(G_IMUL, w, r[0], r[1]), q = s; for (int i = 1; i < w; i++) q = R2(G_IADD, 1, q, s + (u32)i); return rv(vty(c, k, 1, 1), q); } return rv(f1, cg_dot(g, w, r[0], r[1]));
    case X_LENGTH: case X_LEN2: t = same(c, a, 1, r, 1, 0); { u32 q = cg_dot(g, partsof(c, t), r[0], r[0]); return rv(f1, op == X_LEN2 ? q : R1(G_SQRT, 1, q)); } case X_DIST: case X_DIST2: NEED(2) t = same(c, a, 2, r, 1, 0); { u32 q = R2(G_FSUB, partsof(c, t), r[0], r[1]); q = cg_dot(g, partsof(c, t), q, q); return rv(f1, op == X_DIST2 ? q : R1(G_SQRT, 1, q)); }
    case X_NORM: t = same(c, a, 1, r, 1, 0); return rv(t, cg_norm(g, partsof(c, t), r[0])); case X_CROSS: NEED(2) t = same(c, a, 2, r, 1, 0); if (partsof(c, t) != 3) { bad(c, "cross needs 3 parts"); return a[0]; } return rv(t, cg_cross(g, r[0], r[1])); case X_REFLECT: NEED(2) t = same(c, a, 2, r, 1, 0); return rv(t, cg_reflect(g, partsof(c, t), r[0], r[1]));
    case X_REFRACT: NEED(3) t = same(c, a, 2, r, 1, 0); return rv(t, cg_refract(g, partsof(c, t), r[0], r[1], conv(c, ld(c, a[2]), TY(a[2].ty)->k, TF, 1))); case X_FACEF: { NEED(3) t = same(c, a, 3, r, 1, 0); w = partsof(c, t); u32 q = R2(G_FLT, 1, cg_dot(g, w, r[2], r[1]), cg_kf(g, 0)), d = cg_reg(g, w); cg_op(g, G_SEL, w, d, q, r[0], R1(G_FNEG, w, r[0]))->sa = 0; return rv(t, d); }
    case X_ANY: case X_ALL: { u32 q = conv(c, ld(c, a[0]), TY(a[0].ty)->k, TB, partsof(c, a[0].ty)), d = cg_reg(g, 1); cg_op(g, op == X_ANY ? G_ANY : G_ALL, partsof(c, a[0].ty), d, q, 0, 0); return rv(vty(c, TB, 1, 1), d); } case X_NOT: return rv(a[0].ty, R1(G_NOT, partsof(c, a[0].ty), ld(c, a[0])));
    case X_LT: { NEED(2) t = TY(a[0].ty)->k == TB ? (r[0] = ld(c, a[0]), r[1] = ld(c, a[1]), k = TI, a[0].ty) : same(c, a, 2, r, 0, &k); w = partsof(c, t); int o; int s = x == 4 || x == 6; switch (x) { case 3: case 4: o = k == TF ? G_FLT : k == TU ? G_ULT : G_SLT; break; case 5: case 6: o = k == TF ? G_FLE : k == TU ? G_ULE : G_SLE; break; case 7: o = k == TF ? G_FEQ : G_IEQ; break; default: o = k == TF ? G_FNE : G_INE; } return rv(vty(c, TB, w, 1), R2(o, w, r[s], r[!s])); }
    case X_TRANSP: { Ty *y = TY(a[0].ty); int R_ = y->r, C_ = y->c; return rv(vty(c, TF, C_, R_), cg_transpose(g, ld(c, a[0]), R_, C_)); } case X_INV: case X_DET: { Ty *y = TY(a[0].ty); if (y->r != y->c || y->r < 2) { bad(c, "a square matrix expected"); return a[0]; } w = y->r; u32 q = ld(c, a[0]), d = cg_reg(g, op == X_INV ? w * w : 1); cg_op(g, op == X_INV ? G_MINV : G_MDET, 1, d, q, 0, 0)->x = (u8)w; return rv(op == X_INV ? a[0].ty : f1, d); }
    case X_OUTER: { NEED(2) int R_ = partsof(c, a[0].ty), C_ = partsof(c, a[1].ty); u32 p = ld(c, a[0]), q = ld(c, a[1]), d = cg_reg(g, R_ * C_); for (int i = 0; i < C_; i++) cg_op(g, G_FMUL, R_, d + (u32)(i * R_), p, q + (u32)i, 0)->sb = 0; return rv(vty(c, TF, R_, C_), d); } case X_MCOMP: NEED(2) return rv(a[0].ty, R2(G_FMUL, partsof(c, a[0].ty), ld(c, a[0]), ld(c, a[1])));
#define SCALE(o1, kf, o2) { t = same(c, a, 1, r, 1, 0); w = partsof(c, t); u32 d = r[0]; if (o1) d = R1(o1, w, d); u32 e = cg_reg(g, w); cg_op(g, G_FMUL, w, e, d, cg_kf(g, kf), 0)->sb = 0; if (o2) e = R1(o2, w, e); return rv(t, e); }
    case X_RAD: SCALE(0, .0174532925f, 0) case X_DEG: SCALE(0, 57.2957795f, 0) case X_EXP: SCALE(0, 1.44269504f, G_EXP2) case X_EXP10: SCALE(0, 3.32192809f, G_EXP2) case X_LOG: SCALE(G_LOG2, .693147181f, 0) case X_LOG10: SCALE(G_LOG2, .301029996f, 0)
    case X_F2I: return rv(vty(c, x, partsof(c, a[0].ty), 1), ld(c, a[0])); case X_ISNAN: return rv(vty(c, TB, partsof(c, a[0].ty), 1), R1(x, partsof(c, a[0].ty), ld(c, a[0]))); case X_ISFIN: { w = partsof(c, a[0].ty); u32 q = ld(c, a[0]); return rv(vty(c, TB, w, 1), R1(G_NOT, w, R2(G_OR, w, R1(G_ISNAN, w, q), R1(G_ISINF, w, q)))); }
    case X_MODF: { NEED(2) t = same(c, a, 1, r, 1, 0); w = partsof(c, t); u32 q = R1(G_TRUNC, w, r[0]), d = R2(G_FSUB, w, r[0], q); st_(c, a[1], q); return rv(t, d); } case X_SINCOS: { NEED(2) t = same(c, a, 1, r, 1, 0); w = partsof(c, t); u32 q = R1(G_COS, w, r[0]), d = R1(G_SIN, w, r[0]); st_(c, a[1], q); return rv(t, d); }
    case X_COPYS: NEED(2) t = same(c, a, 2, r, 1, 0); w = partsof(c, t); { u32 s = spreadr(c, cg_k(g, 0x80000000u), w); return rv(t, R2(G_OR, w, R1(G_FABS, w, r[0]), R2(G_AND, w, r[1], s))); } case X_LDEXP: NEED(2) t = same(c, a, 2, r, 1, 0); w = partsof(c, t); return rv(t, R2(G_FMUL, w, r[0], R1(G_EXP2, w, r[1]))); case X_FDIM: NEED(2) t = same(c, a, 2, r, 1, 0); w = partsof(c, t); return rv(t, R2(G_FMAX, w, R2(G_FSUB, w, r[0], r[1]), spreadr(c, cg_k(g, 0), w)));
    case X_POPC: w = partsof(c, a[0].ty); return rv(x == G_BREV || c->msl ? a[0].ty : vty(c, TI, w, 1), R1(x, w, ld(c, a[0]))); case X_FINDM: { w = partsof(c, a[0].ty); u32 q = ld(c, a[0]), d = cg_reg(g, w); cg_op(g, G_CLZ, w, d, q, 0, 0)->x = TY(a[0].ty)->k == TI ? 2 : 0; return rv(vty(c, TI, w, 1), d); } case X_CLZ: case X_CTZ: { w = partsof(c, a[0].ty); u32 q = ld(c, a[0]), d = cg_reg(g, w); cg_op(g, op == X_CLZ ? G_CLZ : G_CTZ, w, d, q, 0, 0)->x = 1; return rv(a[0].ty, d); }
    case X_BFEX: { NEED(3) w = partsof(c, a[0].ty); int u = TY(a[0].ty)->k == TU; u32 q = ld(c, a[0]), o = ld(c, a[1]), b = ld(c, a[2]), z = cg_k(g, 32), l = R2(G_ISUB, 1, R2(G_ISUB, 1, z, o), b), rr = R2(G_ISUB, 1, z, b), d = cg_reg(g, w); cg_op(g, G_SHL, w, d, q, l, 0)->sb = 0; cg_op(g, u ? G_SHR : G_SAR, w, d, d, rr, 0)->sb = 0; u32 e = cg_reg(g, w); Gi *i = cg_op(g, G_SEL, w, e, R2(G_IEQ, 1, b, cg_k(g, 0)), cg_k(g, 0), d); i->sa = i->sb = 0; return rv(a[0].ty, e); }
    case X_BFIN: { NEED(4) w = partsof(c, a[0].ty); u32 q = ld(c, a[0]), v = ld(c, a[1]), o = ld(c, a[2]), b = ld(c, a[3]), one = cg_k(g, 1), all = cg_k(g, ~0u), m = R2(G_ISUB, 1, R2(G_SHL, 1, one, b), one), mm = cg_reg(g, 1); Gi *i = cg_op(g, G_SEL, 1, mm, R2(G_IEQ, 1, b, cg_k(g, 32)), all, m); (void)i; m = spreadr(c, R2(G_SHL, 1, mm, o), w); u32 s = cg_reg(g, w); cg_op(g, G_SHL, w, s, v, o, 0)->sb = 0; return rv(a[0].ty, R2(G_OR, w, R2(G_AND, w, q, R1(G_NOT, w, m)), R2(G_AND, w, s, m))); }
    case X_PACK: { u32 q = conv(c, ld(c, a[0]), TY(a[0].ty)->k, TF, partsof(c, a[0].ty)), z = cg_reg(g, 4), d = cg_reg(g, 1); mov(c, z, q, partsof(c, a[0].ty)); cg_op(g, G_PACK, 1, d, z, 0, 0)->x = (u8)x; return rv(vty(c, TU, 1, 1), d); } case X_UNPACK: { u32 q = ld(c, a[0]), d = cg_reg(g, 4); cg_op(g, G_UNPACK, 1, d, q, 0, 0)->x = (u8)x; return rv(vty(c, TF, x & 7, 1), d); }
    case X_PH: { u32 d = cg_reg(g, 1); cg_op(g, G_F32TO16, 1, d, ld(c, a[0]), 0, 0)->x = 1; return rv(vty(c, TU, 1, 1), d); } case X_UPH: { u32 d = cg_reg(g, 2); cg_op(g, G_F16TO32, 2, d, ld(c, a[0]), 0, 0); return rv(vty(c, TF, 2, 1), d); }
    case X_ATOM: { Val p = a[0]; if (TY(p.ty)->k == TP) p.ty = TY(p.ty)->el; if (p.m != M_BUF || p.nsw) { bad(c, "atomic numbers work in buffers only"); return a[0]; } if (x == 100) return rv(p.ty, ld(c, p)); NEED(2) int uns = TY(p.ty)->k == TU; k = x == 1 ? uns ? 3 : 1 : x == 2 ? uns ? 4 : 2 : x; u32 v = cg_reg(g, 2), d = cg_reg(g, 1); if (x == 9) { NEED(3) mov(c, v, as(c, a[2], p.ty), 1); mov(c, v + 1, as(c, a[1], p.ty), 1); } else mov(c, v, as(c, a[1], p.ty), 1); c->s->writes = 1; Gi *i = cg_op(g, G_ATOM, 1, d, p.off, p.dyn >= 0 ? (u32)p.dyn : cg_k(g, 0), v); i->k = (u16)p.slot; i->x = (u8)k; return rv(p.ty, d); }
    case X_DISCARD: cg_op(g, G_KILL, 0, 0, 0, 0, 0); c->s->kill = 1; return rv(vty(c, TV, 0, 0), 0);
    }
    bad(c, "%s isn't there yet", BF[bi].n); return rv(0, 1);
}
static Val texfin(C *c, Gts q, const Val *tx, u32 co, int cmp) { Ty *y = TY(tx->ty); q.tex = (i16)tx->slot; u32 d = cg_reg(&c->c, 4); cg_op(&c->c, G_TEX, 4, d, co, 0, 0)->k = (u16)cg_ts(&c->c, q); return cmp ? rv(vty(c, TF, 1, 1), d) : rv(vty(c, y->r ? y->r : TF, 4, 1), d); }
static u32 four(C *c, u32 r, int n) { u32 d = cg_reg(&c->c, 6); mov(c, d, r, n); return d; }   /* room behind the coordinates */
static int gltex(C *c, const char *s, Val *a, int n, Val *o) {   /* texture(), texture2DLod() and the rest of the family */
    if (sncmp(s, "tex", 3) && sncmp(s, "shadow", 6) && sncmp(s, "image", 5)) return 0; if (n < 1 || a[0].m != M_TEX) return 0; Ty *y = TY(a[0].ty); Gts q; memset(&q, 0, sizeof q); q.dim = y->dim; q.arr = y->arr; q.cmp = y->sh; q.off = -1; q.smp = (i16)a[0].reg; int nc = (y->dim == 4 ? 3 : y->dim) + y->arr, f1 = TF; (void)f1;
    if (!sncmp(s, "image", 5)) { if (!scmp(s, "imageSize")) goto size; if (n < 2) return 0; u32 co = four(c, ld(c, a[1]), partsof(c, a[1].ty)); if (!scmp(s, "imageLoad")) { q.kind = GT_FETCH; q.smp = -1; q.cmp = 0; *o = texfin(c, q, &a[0], co, 0); return 1; } if (scmp(s, "imageStore") || n < 3) return 0; u32 v = as(c, a[2], vty(c, y->r, 4, 1)); cg_op(&c->c, G_TXSTORE, 1, 0, co, 0, v); Gi *i = &c->s->code[c->s->n - 1]; i->k = (u16)a[0].slot; i->x = (u8)nc; c->s->writes = 1; *o = rv(vty(c, TV, 0, 0), 0); return 1; }
    int lod = sstr(s, "Lod") != 0, pj = sstr(s, "Proj") != 0, off = sstr(s, "Offset") != 0, gr = sstr(s, "Grad") != 0;
    if (!scmp(s, "textureSize")) { size:; int d = (y->dim == 4 ? 2 : y->dim) + y->arr; u32 r = cg_reg(&c->c, d), l = n > 1 ? ld(c, a[1]) : cg_k(&c->c, 0); Gi *i = cg_op(&c->c, G_TXSIZE, d, r, l, 0, 0); i->k = (u16)a[0].slot; i->x = (u8)(1 | y->dim << 1 | (y->arr ? 16 : 0)); *o = rv(vty(c, TI, d, 1), r); return 1; }
    if (n < 2) return 0;
    if (!scmp(s, "textureQueryLevels")) return 0;
    if (starts(s, "texelFetch")) { q.kind = GT_FETCH; q.smp = -1; u32 co = four(c, conv(c, ld(c, a[1]), TY(a[1].ty)->k, TI, partsof(c, a[1].ty)), partsof(c, a[1].ty)); if (n > 2) q.lod = conv(c, ld(c, a[2]), TY(a[2].ty)->k, TI, 1); if (off && n > 3) q.off = (i32)four(c, ld(c, a[3]), partsof(c, a[3].ty)); *o = texfin(c, q, &a[0], co, 0); return 1; }
    int cn = partsof(c, a[1].ty); u32 co = four(c, conv(c, ld(c, a[1]), TY(a[1].ty)->k, TF, cn), cn); int at = 2;
    if (pj) q.proj = (u8)(cn - 1); if (y->sh) { if (cn > nc) q.ref = co + (u32)(y->dim == 1 && !y->arr ? 2 : nc); else if (n > at) q.ref = ld(c, a[at++]); if (y->sh && y->dim == 2 && !y->arr && pj) q.ref = co + 2; }
    if (cn < nc) { bad(c, "%s: %d coordinates are too few", s, cn); return 1; }
    if (starts(s, "textureGather")) { q.kind = GT_GATHER; if (y->sh) { } if (off && n > at) { q.off = (i32)four(c, ld(c, a[at]), partsof(c, a[at].ty)); at++; } if (n > at && !y->sh) { u32 k = ld(c, a[at]); q.comp = ISK(k) ? (u8)KV(k) : 0; } *o = texfin(c, q, &a[0], co, 0); return 1; }
    if (gr) { if (n < at + 2) return 0; q.kind = GT_GRAD; int d = y->dim == 4 ? 3 : y->dim; q.grad = cg_reg(&c->c, 6); mov(c, q.grad, ld(c, a[at]), d); mov(c, q.grad + (u32)d, ld(c, a[at + 1]), d); at += 2; } else if (lod) { if (n <= at) return 0; q.kind = GT_LOD; q.lod = conv(c, ld(c, a[at]), TY(a[at].ty)->k, TF, 1); at++; }
    if (off) { if (n <= at) return 0; int k = partsof(c, a[at].ty); q.off = (i32)four(c, ld(c, a[at]), k); at++; } if (n > at && !lod && !gr) { q.kind = GT_BIAS; q.lod = conv(c, ld(c, a[at]), TY(a[at].ty)->k, TF, 1); }
    *o = texfin(c, q, &a[0], co, y->sh); if (y->sh && starts(s, "shadow")) *o = rv(vty(c, TF, 4, 1), spreadr(c, o->reg, 4)); return 1;
}
static Val msltex(C *c, Val t, const char *s) {                   /* tex.sample(...) */
    Ty y = *TY(t.ty); Gts q; memset(&q, 0, sizeof q); q.dim = y.dim; q.arr = y.arr; q.off = -1; q.smp = -1; int nc = y.dim == 4 ? 3 : y.dim, n = 0; Val a[6], o = rv(vty(c, TF, 1, 1), 1); ex(c, "(");
    if (starts(s, "get_")) { int w = !scmp(s, "get_width") ? 0 : !scmp(s, "get_height") ? 1 : !scmp(s, "get_depth") ? 2 : !scmp(s, "get_array_size") ? 3 : !scmp(s, "get_num_mip_levels") ? 4 : -1; u32 l = cg_k(&c->c, 0); if (!is(c, ")")) { Val v = assign(c); l = ld(c, v); } ex(c, ")"); if (w < 0) { bad(c, "%s isn't there yet", s); return o; } int d = y.dim == 1 ? 1 : y.dim == 3 ? 3 : 2; u32 r = cg_reg(&c->c, 4); Gi *i = cg_op(&c->c, G_TXSIZE, w == 4 ? 1 : d + (y.arr ? 1 : 0), r, l, 0, 0); i->k = (u16)t.slot; i->x = (u8)(1 | y.dim << 1 | (y.arr ? 16 : 0) | (w == 4 ? 32 : 0)); return rv(vty(c, TU, 1, 1), r + (u32)(w == 4 ? 0 : w == 3 ? d : w)); }
    int sam = !sncmp(s, "sample", 6) || !sncmp(s, "gather", 6), cmp = sstr(s, "compare") != 0;
    while (!is(c, ")") && T.k && !BAD) {
        char b[24]; tstr(&T, b, 24); ac(c, "metal") && ac(c, "::"); tstr(&T, b, 24);
        if (sam && isat(c, 1, "(") && (!scmp(b, "bias") || !scmp(b, "level"))) { nx(c); nx(c); Val v = expr(c); ex(c, ")"); q.kind = b[0] == 'b' ? GT_BIAS : GT_LOD; q.lod = conv(c, ld(c, v), TY(v.ty)->k, TF, 1); }
        else if (sam && isat(c, 1, "(") && starts(b, "gradient")) { nx(c); nx(c); Val v = assign(c); ex(c, ","); Val w = assign(c); ex(c, ")"); q.kind = GT_GRAD; q.grad = cg_reg(&c->c, 6); mov(c, q.grad, ld(c, v), nc); mov(c, q.grad + (u32)nc, ld(c, w), nc); }
        else if (sam && is(c, "component")) { nx(c); ex(c, "::"); q.comp = (u8)(is(c, "y") ? 1 : is(c, "z") ? 2 : is(c, "w") ? 3 : 0); nx(c); }
        else { Val v = assign(c); if (n < 6) a[n++] = v; } if (!ac(c, ",")) break; }
    ex(c, ")"); if (BAD) return o;
    if (sam) { if (n < 2 || a[0].m != M_SMP) { bad(c, "%s needs a sampler and a place", s); return o; } q.smp = (i16)a[0].slot; int cn = partsof(c, a[1].ty), at = 2; u32 co = four(c, conv(c, ld(c, a[1]), TY(a[1].ty)->k, TF, cn), cn); if (cn != nc) { bad(c, "%s needs %d coordinates", s, nc); return o; } if (y.arr) { if (n <= at) { bad(c, "which picture of the list?"); return o; } mov(c, co + (u32)nc, conv(c, ld(c, a[at]), TY(a[at].ty)->k, TF, 1), 1); at++; } if (cmp) { if (n <= at) { bad(c, "compare with what?"); return o; } q.cmp = 1; q.ref = conv(c, ld(c, a[at]), TY(a[at].ty)->k, TF, 1); at++; } if (n > at) q.off = (i32)four(c, ld(c, a[at]), partsof(c, a[at].ty)); if (s[0] == 'g') q.kind = GT_GATHER; return texfin(c, q, &t, co, s[0] != 'g' && (cmp || y.sh)); }
    if (!scmp(s, "read") && n > 0) { int cn = partsof(c, a[0].ty), at = 1; u32 co = four(c, ld(c, a[0]), cn); if (y.dim == 4 || y.arr) { if (n > at) mov(c, co + (u32)cn, ld(c, a[at++]), 1); } q.kind = GT_FETCH; if (n > at) q.lod = ld(c, a[at]); return texfin(c, q, &t, co, y.sh); }
    if (!scmp(s, "write") && n > 1) { int cn = partsof(c, a[1].ty); u32 v = as(c, a[0], vty(c, y.r, 4, 1)), co = four(c, ld(c, a[1]), cn); if (n > 2 && y.arr) mov(c, co + (u32)cn++, ld(c, a[2]), 1); Gi *i = cg_op(&c->c, G_TXSTORE, 1, 0, co, 0, v); i->k = (u16)t.slot; i->x = (u8)cn; c->s->writes = 1; return rv(vty(c, TV, 0, 0), 0); }
    bad(c, "%s isn't there yet", s); return o;
}

/* ---------------------------------------------------------------- expressions */
static Sym *look(C *c, const Tok *t) { for (int i = c->nsy - 1; i >= 0; i--) { if (i < c->base && c->sy[i].depth > 0) { i = c->base > 0 && i >= c->defs ? c->defs : i; if (c->sy[i].depth > 0) continue; } if (teq(t, c->sy[i].name)) return &c->sy[i]; } return 0; }
static Sym *newsym(C *c, const char *n, Val v) { if (c->nsy >= 4000) { bad(c, "too many names"); return &c->sy[0]; } Sym *s = &c->sy[c->nsy++]; scpy(s->name, n, 48); s->v = v; s->depth = c->depth; return s; }
static Gio *io(C *c, int out, const char *nm, int bi, int loc, int n, u32 r, int flat, int base) { GpSh *s = c->s; int *k = out ? &s->nout : &s->nin; if (*k >= GP_IO) { bad(c, "too many inputs or outputs"); return &s->in[0]; } Gio *q = &(out ? s->out : s->in)[(*k)++]; memset(q, 0, sizeof *q); scpy(q->name, nm, 44); q->bi = (u8)bi; q->loc = (i16)loc; q->n = (u8)n; q->reg = r; q->flat = (u8)flat; q->base = (u8)base; return q; }
static int hashloc(const char *s) { u32 h = 5381; for (; *s; s++) h = h * 33 + (u8)*s; return 1000 + (int)(h % 31000); }
static void varying(C *c, int out, const char *nm, int ty, u32 r, int loc, int flat) { int n = regs(c, ty), b = 0; Ty *y = TY(ty); while (y->k == TA) y = TY(y->el); if (SCAL(y) && y->k != TF) b = y->k == TU ? 2 : 1; if (loc < 0) loc = hashloc(nm); for (int i = 0; i < n; i += 16) io(c, out, nm, 0, loc + i / 16, n - i > 16 ? 16 : n - i, r + (u32)i, flat || b, b); }
static void addlist(C *c, const char *nm, int ty, int L, u32 off, int res);
static Sym *glname(C *c, const Tok *t) {                          /* gl_ names come into being when they are used */
    char n[48]; tstr(t, n, 48); if (c->msl || sncmp(n, "gl_", 3)) return 0; int d = c->depth, f4 = vty(c, TF, 4, 1), out = 0, bi = 0, ty = 0, vs = c->stage == 0, fs = c->stage == 1;
    static const struct { const char *n; u8 st, out, bi, k, r; } B[] = {{"gl_Position", 0, 1, BI_POS, TF, 4}, {"gl_PointSize", 0, 1, BI_PSIZE, TF, 1}, {"gl_VertexID", 0, 0, BI_VID, TI, 1}, {"gl_InstanceID", 0, 0, BI_IID, TI, 1}, {"gl_FragCoord", 1, 0, BI_FCOORD, TF, 4}, {"gl_FrontFacing", 1, 0, BI_FRONT, TB, 1}, {"gl_PointCoord", 1, 0, BI_PCOORD, TF, 2}, {"gl_FragDepth", 1, 1, BI_FDEPTH, TF, 1}, {"gl_GlobalInvocationID", 2, 0, BI_GID, TU, 3}, {"gl_LocalInvocationID", 2, 0, BI_LID, TU, 3}, {"gl_WorkGroupID", 2, 0, BI_WGID, TU, 3}, {"gl_LocalInvocationIndex", 2, 0, BI_LIDX, TU, 1}, {"gl_NumWorkGroups", 2, 0, BI_NWG, TU, 3}};
    for (u32 i = 0; i < 13; i++) if (!scmp(n, B[i].n) && B[i].st == c->stage) { out = B[i].out; bi = B[i].bi; ty = vty(c, B[i].k, B[i].r, 1); if (bi == BI_FDEPTH) c->s->fdepth = 1; u32 r = cg_last(&c->c, regs(c, ty)); io(c, out, n, bi, -1, B[i].r, r, 0, 0); goto mk; mk:; Val v = var(c, ty, r); if (!out) v.ro = 1; c->depth = 0; goto put; put:; Sym s; memset(&s, 0, sizeof s); scpy(s.name, n, 48); s.v = v; if (c->nsy >= 4000) { bad(c, "too many names"); return 0; } if (c->nsy >= 4000) return 0; memmove(c->sy + c->defs + 1, c->sy + c->defs, (u32)(c->nsy - c->defs) * sizeof(Sym)); c->sy[c->defs++] = s; c->nsy++; c->base++; c->depth = d; return &c->sy[c->defs - 1]; }
    Val v; memset(&v, 0, sizeof v); v.dyn = -1;
#define PUT(vv) do { v = vv; Sym s; memset(&s, 0, sizeof s); scpy(s.name, n, 48); s.v = v; if (c->nsy >= 4000) { bad(c, "too many names"); return 0; } memmove(c->sy + c->defs + 1, c->sy + c->defs, (u32)(c->nsy - c->defs) * sizeof(Sym)); c->sy[c->defs++] = s; c->nsy++; c->base++; return &c->sy[c->defs - 1]; } while (0)
    if (fs && !scmp(n, "gl_FragColor")) { u32 r = cg_last(&c->c, 4); io(c, 1, n, 0, 0, 4, r, 0, 0); PUT(var(c, f4, r)); } if (fs && !scmp(n, "gl_FragData")) { u32 r = cg_last(&c->c, 32); for (int i = 0; i < 8; i++) io(c, 1, n, 0, i, 4, r + (u32)i * 4, 0, 0); PUT(var(c, arrty(c, f4, 8), r)); }
    if (vs && (!scmp(n, "gl_Vertex") || !scmp(n, "gl_Normal") || !scmp(n, "gl_Color") || !scmp(n, "gl_SecondaryColor") || !scmp(n, "gl_FogCoord") || starts(n, "gl_MultiTexCoord"))) { ty = !scmp(n, "gl_Normal") ? vty(c, TF, 3, 1) : !scmp(n, "gl_FogCoord") ? vty(c, TF, 1, 1) : f4; u32 r = cg_last(&c->c, regs(c, ty)); io(c, 0, n, 0, -1, regs(c, ty), r, 0, 0); v = var(c, ty, r); v.ro = 1; PUT(v); }
    if (!scmp(n, "gl_FrontColor") || !scmp(n, "gl_BackColor") || !scmp(n, "gl_FrontSecondaryColor") || !scmp(n, "gl_TexCoord") || !scmp(n, "gl_FogFragCoord") || (fs && !scmp(n, "gl_Color")) || (fs && !scmp(n, "gl_SecondaryColor"))) { ty = !scmp(n, "gl_TexCoord") ? arrty(c, f4, 8) : !scmp(n, "gl_FogFragCoord") ? vty(c, TF, 1, 1) : f4; u32 r = cg_last(&c->c, regs(c, ty)); varying(c, vs, !scmp(n, "gl_Color") ? "gl_FrontColor" : !scmp(n, "gl_SecondaryColor") ? "gl_FrontSecondaryColor" : n, ty, r, -1, 0); PUT(var(c, ty, r)); }
    if (!scmp(n, "gl_ModelViewProjectionMatrix") || !scmp(n, "gl_ModelViewMatrix") || !scmp(n, "gl_ProjectionMatrix") || !scmp(n, "gl_NormalMatrix") || !scmp(n, "gl_ModelViewMatrixInverse") || !scmp(n, "gl_TextureMatrix")) { ty = !scmp(n, "gl_NormalMatrix") ? vty(c, TF, 3, 3) : !scmp(n, "gl_TextureMatrix") ? arrty(c, vty(c, TF, 4, 4), 8) : vty(c, TF, 4, 4); v = rv(ty, 0); v.m = M_BUF; v.lay = L_TIGHT; v.slot = 0; v.off = (u32)c->gsize; v.ro = 1; addlist(c, n, ty, L_TIGHT, v.off, 0); c->gsize += regs(c, ty) * 4; PUT(v); }
    if (!scmp(n, "gl_MaxDrawBuffers")) PUT(rv(vty(c, TI, 1, 1), cg_k(&c->c, 8))); if (!scmp(n, "gl_WorkGroupSize")) { u32 k[3] = {(u32)c->s->local[0], (u32)c->s->local[1], (u32)c->s->local[2]}; PUT(rv(vty(c, TU, 3, 1), cg_kn(&c->c, k, 3))); }
    return 0;
}
static Val callfn(C *c, Fn *f, Val *a, int n);
static Val prim(C *c) {
    Val v = rv(vty(c, TF, 1, 1), 1); if (BAD) return v;
    if (T.k == K_NUM) { v = rv(vty(c, T.uns ? TU : TI, 1, 1), cg_k(&c->c, T.v.u)); nx(c); return v; } if (T.k == K_FLT) { v = rv(vty(c, TF, 1, 1), cg_kf(&c->c, T.v.f)); nx(c); return v; }
    if (is(c, "(")) { if (c->msl) { nx(c); int p0 = c->p; if (typestart(c)) { Dq d; ptype(c, &d); if (!is(c, ")")) { c->p = p0 - 1; goto notcast; } ex(c, ")"); if (is(c, "{")) { initlist(c, d.ty, &v); return v; } Val q = unary(c); return d.ptr || d.ref ? q : build(c, d.ty, &q, 1); } c->p--; } notcast: nx(c); v = expr(c); ex(c, ")"); if (v.m == M_VAR && v.dyn < 0 && 0) v.ro = 1; return v; }
    if (T.k != K_ID) { char b[24]; tstr(&T, b, 24); bad(c, "'%s' doesn't belong here", b); return v; }
    if (is(c, "true") || is(c, "false")) { v = rv(vty(c, TB, 1, 1), cg_k(&c->c, is(c, "true") ? ~0u : 0)); nx(c); return v; }
    while (is(c, "metal") && isat(c, 1, "::")) { nx(c); nx(c); }
    if (c->msl && (is(c, "fast") || is(c, "precise")) && isat(c, 1, "::")) { nx(c); nx(c); }
    if (c->msl && (is(c, "as_type") || is(c, "static_cast") || is(c, "bool_cast"))) { int bits = is(c, "as_type"); nx(c); ex(c, "<"); Dq d; ptype(c, &d); ex(c, ">"); ex(c, "("); Val q = expr(c); ex(c, ")"); if (!bits) return build(c, d.ty, &q, 1); u32 r = ld(c, q); if (regs(c, q.ty) != regs(c, d.ty)) { bad(c, "as_type: another size"); return v; } return rv(d.ty, r); }
    if (c->msl) { static const struct { const char *n; float f; } K[] = {{"M_PI_F", 3.14159265f}, {"M_PI_2_F", 1.57079633f}, {"M_PI_4_F", .785398163f}, {"M_1_PI_F", .318309886f}, {"M_2_PI_F", .636619772f}, {"M_E_F", 2.71828183f}, {"M_SQRT2_F", 1.41421356f}, {"FLT_MAX", 3.40282347e38f}, {"FLT_EPSILON", 1.1920929e-7f}, {"FLT_MIN", 1.17549435e-38f}, {"M_PI_H", 3.14159265f}, {"MAXFLOAT", 3.40282347e38f}}; for (int i = 0; i < 12; i++) if (is(c, K[i].n)) { nx(c); return rv(vty(c, TF, 1, 1), cg_kf(&c->c, K[i].f)); } if (is(c, "INFINITY")) { nx(c); return rv(vty(c, TF, 1, 1), cg_k(&c->c, 0x7F800000)); } if (is(c, "NAN")) { nx(c); return rv(vty(c, TF, 1, 1), cg_k(&c->c, 0x7FC00000)); } if (starts(T.s, "memory_order_") && T.n < 30) { nx(c); return rv(vty(c, TI, 1, 1), cg_k(&c->c, 0)); } }
    Tok nm = T; if (typestart(c)) { Dq d; int p = c->p; ptype(c, &d); (void)p; int t = dims(c, d.ty); if (c->msl && is(c, "{")) { initlist(c, t, &v); return v; } ex(c, "("); Val a[16], *q = a; int n = 0, cap = 16; Val *big = 0; while (!is(c, ")") && T.k && !BAD) { Val e = assign(c); if (n >= cap) { int m = cap * 2; Val *z = m <= 65536 ? kmalloc((u32)m * sizeof *z) : 0; if (!z) { bad(c, "too many values"); break; } memcpy(z, q, (u32)n * sizeof *z); kfree(big); q = big = z; cap = m; } if (e.m == M_VAR && n < cap) { } q[n++] = e; if (!ac(c, ",")) break; } ex(c, ")"); if (TY(t)->k == TA && TY(t)->n < 0) t = arrty(c, TY(t)->el, n); v = build(c, t, q, n); kfree(big); return v; }
    if (isat(c, 1, "(")) { char s[48]; tstr(&nm, s, 48); nx(c); nx(c); Val a[16]; int n = 0; while (!is(c, ")") && T.k && !BAD) { if (n >= 16) { bad(c, "too many values"); break; } a[n++] = assign(c); if (!ac(c, ",")) break; } ex(c, ")"); if (BAD) return v;
        /* the program's own function with parameters that fit best, or a built-in one */
        int best = -1, bs = -1; for (int i = 0; i < c->nfn; i++) { Fn *f = &c->fn[i]; if (f->np != n || f->body < 0 || scmp(f->name, s)) continue; int sc = 0, p = c->p; c->p = f->p0; for (int k = 0; k < n && sc >= 0; k++) { Dq d; int ix = 0, fl = 0; ptype(c, &d); if (T.k == K_ID) nx(c); int t = dims(c, d.ty); attribs(c, &ix, &fl); ac(c, ","); Ty *x = TY(a[k].ty), *y = TY(t); if (x->k == TP) x = TY(x->el); if (a[k].ty == t) sc += 4; else if (SCAL(x) && SCAL(y) && x->r * x->c == y->r * y->c) sc += x->k == y->k ? 3 : y->k == TF ? 2 : 1; else if (x->k == TA && y->k == TA) sc += 1; else if (x->k != y->k || SCAL(x)) sc = SCAL(x) && SCAL(y) && x->r * x->c == 1 && c->msl ? sc : -1; } c->p = p; if (sc > bs) { bs = sc; best = i; } }
        if (best >= 0) return callfn(c, &c->fn[best], a, n);
        if (!c->msl) { if (!scmp(s, "ftransform")) { static const Tok A = {"gl_ModelViewProjectionMatrix", 28, K_ID, 0, 0, 0, {0}}, B = {"gl_Vertex", 9, K_ID, 0, 0, 0, {0}}; Sym *m = look(c, &A); if (!m) m = glname(c, &A); Val mv = m->v; Sym *x = look(c, &B); if (!x) x = glname(c, &B); return arith(c, '*', mv, x->v); } if (gltex(c, s, a, n, &v)) return v; if (sstr(s, "arrier")) { if (starts(s, "barrier")) bad(c, "barrier() isn't there yet"); return rv(vty(c, TV, 0, 0), 0); } }
        else if (sstr(s, "_barrier")) { bad(c, "%s isn't there yet", s); return v; }
        for (int i = 0; BF[i].n; i++) if (BF[i].lang & (c->msl ? 2 : 1) && !scmp(BF[i].n, s)) return builtin(c, i, a, n);
        bad(c, "there is no function '%s' for these values", s); return v; }
    Sym *y = look(c, &T); if (!y) y = glname(c, &T); if (!y) { char b[48]; tstr(&T, b, 48); bad(c, "I don't know '%s'", b); return v; } nx(c); return y->v;
}
static Val postfix(C *c) {
    Val v = prim(c);
    for (; !BAD;) {
        if (ac(c, "[")) { Val i = expr(c); ex(c, "]"); v = index_(c, v, i); continue; }
        if (is(c, ".") || is(c, "->")) { nx(c); Tok t = T; nx(c); if (TY(v.ty)->k == TP) v.ty = TY(v.ty)->el; if (v.m == M_TEX && c->msl) { char s[48]; tstr(&t, s, 48); v = msltex(c, v, s); continue; } if (teq(&t, "length") && is(c, "(") && TY(v.ty)->k == TA) { nx(c); ex(c, ")"); Ty *y = TY(v.ty); if (y->n > 0) v = rv(vty(c, TI, 1, 1), cg_k(&c->c, (u32)y->n)); else { u32 d = cg_reg(&c->c, 1); cg_op(&c->c, G_BLEN, 1, d, v.off, stride(c, y->el, v.lay), 0)->k = (u16)v.slot; v = rv(vty(c, TI, 1, 1), d); } continue; } v = member(c, v, &t); continue; }
        if (is(c, "++") || is(c, "--")) { int o = is(c, "++") ? '+' : '-'; nx(c); int n = regs(c, v.ty); u32 old = ld(c, v), k = cg_reg(&c->c, n ? n : 1); mov(c, k, old, n); Val w = arith(c, o, rv(v.ty, k), rv(vty(c, TY(v.ty)->k, 1, 1), TY(v.ty)->k == TF ? cg_kf(&c->c, 1) : cg_k(&c->c, 1))); st_(c, v, ld(c, w)); v = rv(v.ty, k); continue; }
        return v;
    }
    return v;
}
static Val unary(C *c) {
    if (c->nest > 200) { bad(c, "too deep"); return rv(0, 1); } c->nest++; Val v;
    if (ac(c, "-")) { v = unary(c); if (!BAD) { Ty *y = TY(v.ty); if (!SCAL(y)) bad(c, "a number expected"); else { u32 r = ld(c, v); int n = y->r * y->c, k = y->k == TB ? TI : y->k; if (n <= 16 && ISK(r) && ISK(r + (u32)n - 1)) { u32 q[16]; for (int i = 0; i < n; i++) q[i] = k == TF ? KV(r + (u32)i) ^ 0x80000000u : -KV(r + (u32)i); v = rv(v.ty, cg_kn(&c->c, q, n)); } else { Ty z = *y; z.pk = 0; v = rv(mkty(c, z), R1(k == TF ? G_FNEG : G_INEG, n, r)); } } } }
    else if (ac(c, "+")) v = unary(c); else if (ac(c, "!")) { v = unary(c); if (!BAD) { int n = regs(c, v.ty); v = rv(vty(c, TB, n, 1), R1(G_NOT, n, conv(c, ld(c, v), TY(v.ty)->k, TB, n))); } } else if (ac(c, "~")) { v = unary(c); if (!BAD) v = rv(v.ty, R1(G_NOT, regs(c, v.ty), ld(c, v))); }
    else if (is(c, "++") || is(c, "--")) { int o = is(c, "++") ? '+' : '-'; nx(c); v = unary(c); if (!BAD) st_(c, v, ld(c, arith(c, o, v, rv(vty(c, TY(v.ty)->k, 1, 1), TY(v.ty)->k == TF ? cg_kf(&c->c, 1) : cg_k(&c->c, 1))))); }
    else if (c->msl && ac(c, "*")) { v = unary(c); if (TY(v.ty)->k == TP) v.ty = TY(v.ty)->el; else if (!BAD) bad(c, "this isn't a pointer"); } else if (c->msl && ac(c, "&")) { v = unary(c); if (!BAD) { if (v.nsw || (v.m != M_BUF && v.m != M_VAR)) bad(c, "this has no address"); else v.ty = ptrty(c, v.ty, SP_THREAD); } }
    else v = postfix(c);
    c->nest--; return v;
}
static const struct { const char *s; u8 p; int op; } OPS[] = {{"||", 1, 100}, {"^^", 2, 101}, {"&&", 3, 102}, {"|", 4, '|'}, {"^", 5, '^'}, {"&", 6, '&'}, {"==", 7, 7}, {"!=", 7, 8}, {"<", 8, 3}, {">", 8, 4}, {"<=", 8, 5}, {">=", 8, 6}, {"<<", 9, 1}, {">>", 9, 2}, {"+", 10, '+'}, {"-", 10, '-'}, {"*", 11, '*'}, {"/", 11, '/'}, {"%", 11, '%'}};
static Val keep(C *c, Val v) { if (v.m == M_VAR && SCAL(TY(v.ty)) && !BAD) { int n = regs(c, v.ty); u32 r = ld(c, v); if (ISK(r)) return rv(v.ty, r); for (int p = c->p, k = 0; k < 40 && p + k < c->nt; k++) { Tok *t = &c->t[p + k]; if (teq(t, ";") || teq(t, "{")) break; if (teq(t, "++") || teq(t, "--") || teq(t, "=") || (t->k == K_ID && teq(t + 1, "(")) || (t->n == 2 && t->k == K_OP && t->s[1] == '=')) { u32 d = cg_reg(&c->c, n); mov(c, d, r, n); return rv(v.ty, d); } } } return v; }     /* a++ + a: the left value is read first */
static Val binary(C *c, int pr) {
    Val a = unary(c);
    while (!BAD && T.k == K_OP) { u32 k = 0; for (; k < 19; k++) if (is(c, OPS[k].s)) break; if (k == 19 || OPS[k].p <= pr) break; a = keep(c, a); nx(c); Val b = binary(c, OPS[k].p); if (BAD) break; int op = OPS[k].op;
        if (op >= 100) { u32 x = cond(c, a), y = cond(c, b); a = rv(vty(c, TB, 1, 1), R2(op == 100 ? G_OR : op == 101 ? G_XOR : G_AND, 1, x, y)); } else a = arith(c, op, a, b); }
    return a;
}
static Val tern(C *c) {
    Val a = binary(c, 0); if (!is(c, "?") || BAD) return a; nx(c); u32 q; int vec = c->msl && SCAL(TY(a.ty)) && regs(c, a.ty) > 1; q = vec ? ld(c, a) : cond(c, a); u32 z = cg_reg(&c->c, 1); if (!vec) { mov(c, z, q, 1); q = z; } Val x = assign(c); ex(c, ":"); Val y = assign(c); if (BAD) return x; Ty *p = TY(x.ty), *s = TY(y.ty); int t = x.ty; u32 r[2];
    if (SCAL(p) && SCAL(s)) { if (p->k == TB && s->k == TB && regs(c, x.ty) == regs(c, y.ty)) { r[0] = ld(c, x); r[1] = ld(c, y); } else { Val v[2] = {x, y}; t = same(c, v, 2, r, 0, 0); } } else { r[0] = ld(c, x); r[1] = as(c, y, x.ty); }
    int n = regs(c, t); u32 d = cg_reg(&c->c, n); for (int i = 0; i < n && !BAD; i += 200) { Gi *g = cg_op(&c->c, G_SEL, n - i > 200 ? 200 : n - i, d + (u32)i, vec ? q + (u32)i : q, r[0] + (u32)i, r[1] + (u32)i); g->sa = (u8)(vec || n == 1); } return rv(t, d);
}
static Val assign(C *c) {
    Val a = tern(c); if (BAD || T.k != K_OP) return a; if (ac(c, "=")) { Val b; if (is(c, "{") && c->msl) initlist(c, a.ty, &b); else b = assign(c); if (BAD) return a; if (TY(a.ty)->k == TP) { bad(c, "a pointer can't be changed yet"); return a; } st_(c, a, as(c, b, a.ty)); return a; }
    static const struct { const char *s; int op; } A[] = {{"+=", '+'}, {"-=", '-'}, {"*=", '*'}, {"/=", '/'}, {"%=", '%'}, {"&=", '&'}, {"|=", '|'}, {"^=", '^'}, {"<<=", 1}, {">>=", 2}}; for (int i = 0; i < 10; i++) if (is(c, A[i].s)) { nx(c); Val b = assign(c); if (BAD) return a; Val d = arith(c, A[i].op, a, b); st_(c, a, as(c, d, a.ty)); return a; }
    return a;
}
static Val expr(C *c) { Val v = assign(c); while (ac(c, ",") && !BAD) v = assign(c); return v; }

/* ---------------------------------------------------------------- statements */
static void stmt(C *c);
static int jump(C *c, int op, u32 r) { cg_op(&c->c, op, 1, 0, r, 0, 0); return c->s->n - 1; }
static void land(C *c, int at) { if (at >= 0 && at < c->s->n) c->s->code[at].d = (u32)c->s->n; }
static void padd(C *c, Pat *p, int at) { if (!p) { bad(c, "break or continue outside of a loop"); return; } if (p->n >= 256) { bad(c, "too many jumps"); return; } p->pc[p->n++] = at; }
static void plan_(C *c, Pat *p) { for (int i = 0; i < p->n; i++) land(c, p->pc[i]); p->n = 0; }
static Pat *mkpat(C *c) { Pat *p = kmalloc(sizeof *p); if (!p) { bad(c, "out of memory"); return 0; } p->n = 0; return p; }
static void decl(C *c) {
    if (c->msl && (is(c, "constexpr") || is(c, "const") || is(c, "sampler") || is(c, "constant"))) { int p = c->p; while (is(c, "constexpr") || is(c, "const") || is(c, "constant") || is(c, "static")) nx(c); while (is(c, "metal") && isat(c, 1, "::")) { nx(c); nx(c); }
        if (ac(c, "sampler")) { char nm[48]; tstr(&T, nm, 48); nx(c); GpSmp s = {0, 0, 0, 2, 2, 2, 0, GC_NEVER, 0, 1000, 0, {0, 0, 0, 0}}; int br = is(c, "{"); if (ac(c, "(") || ac(c, "{")) { while (!is(c, br ? "}" : ")") && T.k && !BAD) { char k[32], v[32]; if (ac(c, "metal")) ac(c, "::"); tstr(&T, k, 32); nx(c); if (is(c, "(")) { while (!is(c, ")") && T.k) nx(c); nx(c); ac(c, ","); continue; } ex(c, "::"); tstr(&T, v, 32); nx(c);
                int ad = !scmp(v, "repeat") ? 0 : !scmp(v, "mirrored_repeat") ? 1 : !scmp(v, "clamp_to_zero") || !scmp(v, "clamp_to_border") ? 3 : 2, ln = !scmp(v, "linear"); if (!scmp(k, "filter")) s.min = s.mag = (u8)ln; else if (!scmp(k, "min_filter")) s.min = (u8)ln; else if (!scmp(k, "mag_filter")) s.mag = (u8)ln; else if (!scmp(k, "mip_filter")) s.mip = !scmp(v, "none") ? 0 : ln ? 2 : 1; else if (!scmp(k, "address")) s.ws = s.wt = s.wr = (u8)ad; else if (!scmp(k, "s_address")) s.ws = (u8)ad; else if (!scmp(k, "t_address")) s.wt = (u8)ad; else if (!scmp(k, "r_address")) s.wr = (u8)ad;
                else if (!scmp(k, "compare_func")) { static const char *const F_[] = {"never", "less", "equal", "less_equal", "greater", "not_equal", "greater_equal", "always"}; for (int i = 0; i < 8; i++) if (!scmp(v, F_[i])) s.func = (u8)i; s.cmp = 1; } else if (!scmp(k, "coord") && !scmp(v, "pixel")) bad(c, "a sampler with coord::pixel isn't there yet"); ac(c, ","); } nx(c); }
            ex(c, ";"); int i = 0; for (; i < c->s->nfix; i++) if (!mcmp_n(&c->s->fix[i], &s, sizeof s)) break; if (i == 8) { bad(c, "too many samplers"); return; } if (i == c->s->nfix) c->s->fix[c->s->nfix++] = s; Ty q; memset(&q, 0, sizeof q); q.k = TM; Val v = rv(mkty(c, q), 0); v.m = M_SMP; v.slot = GP_FIX + i; newsym(c, nm, v); return; } c->p = p; }
    Dq d; if (!ptype(c, &d)) return; if (ac(c, ";")) return;
    do {
        while (c->msl && (ac(c, "*") || ac(c, "&"))) d.ptr = 1; if (T.k != K_ID) { bad(c, "a name expected"); return; } char nm[48]; tstr(&T, nm, 48); nx(c); int t = dims(c, d.ty); Val v; int has = 0;
        if (d.ptr || d.ref) { ex(c, "="); v = assign(c); if (BAD) return; if (d.ptr) { if (TY(v.ty)->k == TA) { v.ty = ptrty(c, TY(v.ty)->el, d.sp); } if (TY(v.ty)->k != TP) { bad(c, "a pointer expected"); return; } } if (v.dyn >= 0) { u32 r = cg_reg(&c->c, 1); mov(c, r, (u32)v.dyn, 1); v.dyn = (int)r; } newsym(c, nm, v); continue; }
        if (TY(t)->k == TX || TY(t)->k == TM) { ex(c, "="); v = assign(c); newsym(c, nm, v); continue; } u32 mark = c->s->nreg; int unsized_ = TY(t)->k == TA && TY(t)->n < 0; u32 r = unsized_ ? 0 : cg_reg(&c->c, regs(c, t)); u32 temps = c->s->nreg;
        if (is(c, "=") || (c->msl && is(c, "{"))) { int br = is(c, "{"); if (!br) nx(c); has = 1; if (is(c, "{")) initlist(c, t, &v); else v = assign(c); } else if (c->msl && is(c, "(") ) { nx(c); Val a[16]; int n = 0; while (!is(c, ")") && n < 16 && !BAD) { a[n++] = assign(c); if (!ac(c, ",")) break; } ex(c, ")"); v = build(c, t, a, n); has = 1; }
        if (BAD) return; if (has) { if (unsized_) { t = v.ty; r = cg_reg(&c->c, regs(c, t)); temps = c->s->nreg; } u32 q = as(c, v, t); int allk = d.cons; for (int i = 0; i < regs(c, t) && allk; i++) if (!ISK(q + (u32)i)) allk = 0; if (allk && !BAD) { c->s->nreg = mark; Val w = var(c, t, q); w.ro = 1; newsym(c, nm, w); continue; } mov(c, r, q, regs(c, t)); } else if (unsized_) { bad(c, "an array needs a size"); return; }
        c->s->nreg = temps; Val w = var(c, t, r); newsym(c, nm, w);
    } while (ac(c, ",") && !BAD); ex(c, ";");
}
static void body(C *c) { int s = c->nsy; u32 m = c->s->nreg; c->depth++; int d0 = c->defs; stmt(c); c->nsy = s + (c->defs - d0); c->depth--; c->s->nreg = m; }
static u32 condx(C *c) { if (typestart(c)) { bad(c, "a variable in a condition isn't there yet"); return 1; } Val v = expr(c); return BAD ? 1 : cond(c, v); }
static void loop(C *c, int kind) {                                /* 0 for, 1 while, 2 do */
    Pat *ob = c->brk, *oc_ = c->con, *b = mkpat(c), *k = mkpat(c); int s = c->nsy, d0 = c->defs; u32 m = c->s->nreg; if (!b || !k) { kfree(b); kfree(k); return; } c->depth++; c->brk = b; c->con = k; int top, ex_ = -1;
    if (kind == 2) { top = c->s->n; stmt(c); plan_(c, k); ex(c, "while"); ex(c, "("); u32 q = condx(c); ex(c, ")"); ex(c, ";"); c->s->code[jump(c, G_BNZ, q)].d = (u32)top; }
    else { ex(c, "("); int step = -1, end; if (!kind) { if (!ac(c, ";")) { if (typestart(c)) decl(c); else { expr(c); ex(c, ";"); } } } top = c->s->n; u32 keep_ = c->s->nreg; if (kind || !is(c, ";")) ex_ = jump(c, G_BZ, condx(c)); if (!kind) { ex(c, ";"); step = c->p; int d = 0; while (T.k && !(d == 0 && is(c, ")"))) { if (is(c, "(")) d++; if (is(c, ")")) d--; nx(c); } } ex(c, ")"); c->s->nreg = keep_; body(c); end = c->p; plan_(c, k); if (step >= 0 && !BAD) { c->p = step; if (!is(c, ")")) expr(c); c->p = end; } if (!BAD) c->s->code[jump(c, G_BR, 1)].d = (u32)top; if (ex_ >= 0) land(c, ex_); }
    plan_(c, b); kfree(b); kfree(k); c->brk = ob; c->con = oc_; c->depth--; c->nsy = s + (c->defs - d0); c->s->nreg = m;
}
static void stmt(C *c) {
    if (BAD) return; if (c->nest > 150) { bad(c, "too deep"); return; } c->nest++; u32 mark = c->s->nreg;
    if (ac(c, "{")) { int s = c->nsy, d0 = c->defs; c->depth++; while (!is(c, "}") && T.k && !BAD) stmt(c); ex(c, "}"); c->depth--; c->nsy = s + (c->defs - d0); c->s->nreg = mark; }
    else if (ac(c, ";")) { } else if (ac(c, "if")) { ac(c, "constexpr"); ex(c, "("); u32 q = condx(c); ex(c, ")"); int j = jump(c, G_BZ, q); c->s->nreg = mark; body(c); if (ac(c, "else")) { int e = jump(c, G_BR, 1); land(c, j); body(c); land(c, e); } else land(c, j); }
    else if (ac(c, "for")) loop(c, 0); else if (ac(c, "while")) loop(c, 1); else if (ac(c, "do")) loop(c, 2);
    else if (ac(c, "break")) { padd(c, c->brk, jump(c, G_BR, 1)); ex(c, ";"); } else if (ac(c, "continue")) { padd(c, c->con, jump(c, G_BR, 1)); ex(c, ";"); } else if (ac(c, "discard")) { ex(c, ";"); cg_op(&c->c, G_KILL, 0, 0, 0, 0, 0); c->s->kill = 1; }
    else if (ac(c, "return")) { if (!is(c, ";")) { Val v; if (is(c, "{") && c->msl) initlist(c, c->curret, &v); else v = expr(c); if (!BAD) st_(c, c->rv, as(c, v, c->curret)); } ex(c, ";"); padd(c, c->ret, jump(c, G_BR, 1)); }
    else if (ac(c, "switch")) { ex(c, "("); Val v = expr(c); ex(c, ")"); u32 q = BAD ? 1 : ld(c, v), sel = cg_reg(&c->c, 1); mov(c, sel, q, 1); ex(c, "{"); Pat *ob = c->brk, *b = mkpat(c); if (!b) { c->nest--; return; } c->brk = b; int *lab = kmalloc(512 * 4), nl = 0, df = -1, disp = jump(c, G_BR, 1), s = c->nsy, d0 = c->defs; if (!lab) { bad(c, "out of memory"); kfree(b); c->nest--; return; } c->depth++;
        while (!is(c, "}") && T.k && !BAD) { if (ac(c, "case")) { int k = constint(c); ex(c, ":"); if (nl < 254) { lab[nl * 2] = k; lab[nl++ * 2 + 1] = c->s->n; } else bad(c, "too many cases"); } else if (ac(c, "default")) { ex(c, ":"); df = c->s->n; } else stmt(c); } ex(c, "}"); padd(c, b, jump(c, G_BR, 1)); land(c, disp); for (int i = 0; i < nl && !BAD; i++) { u32 e = R2(G_IEQ, 1, sel, cg_k(&c->c, (u32)lab[i * 2])); c->s->code[jump(c, G_BNZ, e)].d = (u32)lab[i * 2 + 1]; } if (df >= 0) c->s->code[jump(c, G_BR, 1)].d = (u32)df; plan_(c, b); kfree(b); kfree(lab); c->brk = ob; c->depth--; c->nsy = s + (c->defs - d0); c->s->nreg = mark; }
    else if (is(c, "precision")) { while (!is(c, ";") && T.k) nx(c); nx(c); } else if (typestart(c) && !(isat(c, 1, "(")) && !(c->msl && isat(c, 1, "{") ) && !isat(c, 1, ".")) { c->nest--; decl(c); return; }
    else { expr(c); ex(c, ";"); c->s->nreg = mark; }
    c->nest--;
}
static int terminates(C *c, int n0) { return c->s->n > n0 && c->s->code[c->s->n - 1].op == G_BR && c->ret->n && c->ret->pc[c->ret->n - 1] == c->s->n - 1; }
static void runbody(C *c, Fn *f, int rt, Val rv_) {               /* the parameters have names already */
    int p = c->p; Pat *orr = c->ret, *ob = c->brk, *oc_ = c->con, *r = mkpat(c); Val orv = c->rv; int ort = c->curret, n0 = c->s->n; if (!r) return; c->ret = r; c->brk = c->con = 0; c->rv = rv_; c->curret = rt; c->p = f->body; ex(c, "{"); while (!is(c, "}") && T.k && !BAD) stmt(c);
    if (terminates(c, n0)) { int j = 1; for (int i = 0; i < r->n - 1; i++) if (r->pc[i] == c->s->n) j = 0; (void)j; for (int i = n0; i < c->s->n - 1; i++) { int op = c->s->code[i].op; if ((op == G_BR || op == G_BZ || op == G_BNZ) && c->s->code[i].d == (u32)c->s->n) { j = 0; break; } } if (j) { c->s->n--; r->n--; } }
    plan_(c, r); kfree(r); c->ret = orr; c->brk = ob; c->con = oc_; c->rv = orv; c->curret = ort; c->p = p;
}
static Val callfn(C *c, Fn *f, Val *a, int n) {
    int id = (int)(f - c->fn); if (c->calls >= 60) { bad(c, "too many functions inside each other"); return a[0]; } for (int i = 0; i < c->calls; i++) if (c->active[i] == id) { bad(c, "%s calls itself", f->name); return rv(0, 1); }
    int p = c->p, s = c->nsy, d0 = c->defs, base = c->base, dep = c->depth; int rt = f->ret; Val out[16], loc[16]; int no[16] = {0}; Val r = TY(rt)->k == TV ? rv(rt, 0) : var(c, rt, cg_reg(&c->c, regs(c, rt))); if (TY(rt)->k == TV) r.m = M_VOID; c->active[c->calls++] = id; Sym *add = kmalloc(16 * sizeof(Sym)); if (!add) { bad(c, "out of memory"); return r; }
    c->p = f->p0; for (int k = 0; k < n && !BAD; k++) { Dq d; int ix = 0, fl = 0; ptype(c, &d); char nm[48] = ""; if (T.k == K_ID) { tstr(&T, nm, 48); nx(c); } int t = dims(c, d.ty); attribs(c, &ix, &fl); ac(c, ","); Val v;
        if (d.ptr) { v = a[k]; if (TY(v.ty)->k == TA) v.ty = ptrty(c, TY(v.ty)->el, 0); if (TY(v.ty)->k != TP) { bad(c, "%s: a pointer expected", f->name); break; } } else if (d.ref || TY(t)->k == TX || TY(t)->k == TM || (TY(t)->k == TA && TY(TY(t)->el)->k == TX)) { v = a[k]; if (d.ref && v.m == M_REG) { v.m = M_VAR; v.size = (u32)regs(c, v.ty); v.ro = 1; } }
        else { int nr = regs(c, t); u32 q = cg_reg(&c->c, nr); if (d.inout != 2) mov(c, q, as(c, a[k], t), nr); v = var(c, t, q); if (d.inout & 2) { no[k] = 1; out[k] = a[k]; loc[k] = v; } } scpy(add[k].name, nm, 48); add[k].v = v; }
    c->base = c->nsy; c->depth = dep + 1; for (int k = 0; k < n && !BAD; k++) newsym(c, add[k].name, add[k].v); kfree(add); c->depth++; if (!BAD) runbody(c, f, rt, r); c->p = p; c->base = base + (c->defs - d0); c->depth = dep; c->nsy = s + (c->defs - d0); c->calls--;
    for (int k = 0; k < n && !BAD; k++) if (no[k]) st_(c, out[k], as(c, rv(loc[k].ty, loc[k].reg), out[k].ty)); if (r.m == M_VAR) r = rv(rt, r.reg); return r;
}

/* ---------------------------------------------------------------- the outside of a shader: inputs, outputs, buffers */
static Gres *res(C *c, const char *nm, int kind, int slot, int count) { if (c->s->nres >= GP_RES) { bad(c, "too many buffers and textures"); return &c->s->res[0]; } Gres *r = &c->s->res[c->s->nres++]; memset(r, 0, sizeof *r); scpy(r->name, nm, 44); r->kind = (u8)kind; r->slot = slot; r->count = count; r->set = r->bind = -1; if (slot < 0 || count < 0 || slot + count > GP_FIX) bad(c, "too many buffers or textures"); return r; }
static void addlist(C *c, const char *nm, int ty, int L, u32 off, int rs) {      /* names for glGetUniformLocation: a.b[2].c */
    Ty *y = TY(ty); char b[60]; if (y->k == TS) { for (int i = 0; i < c->st[y->sid].nf && !BAD; i++) { Fld *f = &c->f[c->st[y->sid].f0 + i]; fmt(b, 60, "%s%s%s", nm, nm[0] ? "." : "", f->name); addlist(c, b, f->ty, L, off + fldoff(c, y->sid, i, L, 0), rs); } return; }
    if (y->k == TA && !SCAL(TY(y->el))) { for (int i = 0; i < y->n && i < 256 && !BAD; i++) { fmt(b, 60, "%s[%d]", nm, i); addlist(c, b, y->el, L, off + (u32)i * stride(c, y->el, L), rs); } return; }
    int n = y->k == TA ? y->n : 0; Ty *e = n ? TY(y->el) : y; if (!SCAL(e)) return; GpSh *s = c->s; if (s->nuni % 32 == 0) { Guni *q = s->nuni < 2048 ? kmalloc((u32)(s->nuni + 32) * sizeof *q) : 0; if (!q) { bad(c, "too many uniforms"); return; } if (s->uni) memcpy(q, s->uni, (u32)s->nuni * sizeof *q); kfree(s->uni); s->uni = q; }
    Guni *u = &s->uni[s->nuni++]; memset(u, 0, sizeof *u); scpy(u->name, nm, 60); u->base = (u8)e->k; u->r = e->r; u->c = e->c; u->res = (u16)rs; u->off = (int)off; u->count = n > 0 ? n : 1; u->stride = n ? (int)stride(c, y->el, L) : 0; u->mstride = (int)colst(c, n ? y->el : ty, L);
}
static void addtex(C *c, const char *nm, int t, int bind) { Ty *y = TY(t); int n = 1; if (y->k == TA) { n = y->n; y = TY(y->el); } Gres *r = res(c, nm, y->acc ? GR_IMG : GR_TEX, c->s->ntex, n); r->dim = y->dim; r->arr = y->arr; r->shadow = y->sh; r->base = (u8)(y->r == TU ? 2 : y->r == TI ? 1 : 0); r->bind = (i16)bind; Val v = rv(t, (u32)c->s->ntex); v.m = M_TEX; v.slot = c->s->ntex; c->s->ntex += n; newsym(c, nm, v); }
static void glglobal(C *c, int *init) {                          /* one declaration of a GLSL file; a function is only noted */
    int loc = -1, bind = -1, L = L_140, q_in = 0, q_out = 0, q_uni = 0, q_buf = 0, flat = 0, con = 0, ro = 0; int early = 0;
    for (;;) { if (ac(c, "layout")) { ex(c, "("); while (!is(c, ")") && T.k && !BAD) { char k[32]; tstr(&T, k, 32); nx(c); int v = 0, has = 0; if (ac(c, "=")) { v = constint(c); has = 1; } if (!scmp(k, "location")) loc = v; else if (!scmp(k, "binding")) bind = v; else if (!scmp(k, "std430")) L = L_430; else if (!scmp(k, "local_size_x") && has) c->s->local[0] = v; else if (!scmp(k, "local_size_y") && has) c->s->local[1] = v; else if (!scmp(k, "local_size_z") && has) c->s->local[2] = v; else if (!scmp(k, "early_fragment_tests")) early = 1; else if (!scmp(k, "row_major")) bad(c, "row_major isn't there yet"); if (!ac(c, ",")) break; } ex(c, ")"); continue; }
        if (ac(c, "uniform")) { q_uni = 1; continue; } if (ac(c, "buffer")) { q_buf = 1; continue; } if (ac(c, "in") || ac(c, "attribute")) { q_in = 1; continue; } if (ac(c, "out")) { q_out = 1; continue; } if (ac(c, "varying")) { if (c->stage) q_in = 1; else q_out = 1; continue; } if (ac(c, "flat")) { flat = 1; continue; } if (ac(c, "const")) { con = 1; continue; } if (ac(c, "readonly")) { ro = 1; continue; }
        if (ac(c, "smooth") || ac(c, "centroid") || ac(c, "invariant") || ac(c, "noperspective") || ac(c, "highp") || ac(c, "mediump") || ac(c, "lowp") || ac(c, "coherent") || ac(c, "volatile") || ac(c, "restrict") || ac(c, "writeonly") || ac(c, "precise")) continue; if (is(c, "shared")) { bad(c, "shared memory isn't there yet"); return; } break; }
    if (BAD) return; if (ac(c, ";")) { if (early) c->s->early = 1; return; } if (ac(c, "precision")) { while (!is(c, ";") && T.k) nx(c); nx(c); return; }
    if (T.k == K_ID && isat(c, 1, ";") && look(c, &T)) { nx(c); nx(c); return; }        /* invariant gl_Position; */
    if ((q_uni || q_buf || q_in || q_out) && T.k == K_ID && isat(c, 1, "{")) {            /* a block */
        char bn[48], in[48] = ""; tstr(&T, bn, 48); int sid = parsestruct(c); Ty z; memset(&z, 0, sizeof z); z.k = TS; z.sid = (i16)sid; int t = mkty(c, z); if (T.k == K_ID) { tstr(&T, in, 48); nx(c); t = dims(c, t); } ex(c, ";"); if (BAD || !scmp(bn, "gl_PerVertex")) return; St *s = &c->st[sid];
        if (q_uni || q_buf) { int n = TY(t)->k == TA ? TY(t)->n : 1; if (n != 1) { bad(c, "a list of blocks isn't there yet"); return; } if (!q_buf) L = L_140; int slot = ++c->s->nbuf; Gres *r = res(c, bn, q_buf ? GR_SSBO : GR_UBO, slot, 1); r->bind = (i16)bind; u32 sz, al; int st = TY(t)->k == TA ? TY(t)->el : t; lay(c, st, L, &sz, &al); r->size = sz; addlist(c, in[0] ? bn : "", st, L, 0, c->s->nres); Val v = rv(st, 0); v.m = M_BUF; v.lay = (u8)L; v.slot = slot; v.ro = !q_buf || ro; if (in[0]) newsym(c, in, v); else for (int i = 0; i < s->nf; i++) { Val w = v; w.ty = c->f[s->f0 + i].ty; w.off = fldoff(c, sid, i, L, 0); newsym(c, c->f[s->f0 + i].name, w); } return; }
        int nr = regs(c, t), at = 0; u32 r = cg_last(&c->c, nr); if (TY(t)->k == TA) { bad(c, "a list of blocks isn't there yet"); return; } for (int i = 0; i < s->nf; i++) { Fld *f = &c->f[s->f0 + i]; char b[60]; fmt(b, 60, "%s.%s", bn, f->name); int l = f->at == AT_USER ? f->idx : loc >= 0 ? loc + i : -1; varying(c, q_out, b, f->ty, r + (u32)at, l, f->flat || flat); if (!in[0]) newsym(c, f->name, var(c, f->ty, r + (u32)at)); at += regs(c, f->ty); } if (in[0]) newsym(c, in, var(c, t, r)); return; }
    int start = c->p; Dq d; if (!ptype(c, &d)) return; if (d.cons) con = 1; if (ac(c, ";")) return;
    if (T.k == K_ID && isat(c, 1, "(")) {                        /* a function */
        if (c->nfn >= 512) { bad(c, "too many functions"); return; } Fn *f = &c->fn[c->nfn++]; memset(f, 0, sizeof *f); tstr(&T, f->name, 48); f->line = start; f->ret = d.ty; nx(c); nx(c); f->p0 = c->p; if (is(c, "void") && isat(c, 1, ")")) nx(c); int dp = 0; while (T.k && !(dp == 0 && is(c, ")"))) { if (!f->np) f->np = 1; if (is(c, "(") || is(c, "[")) dp++; if (is(c, ")") || is(c, "]")) dp--; if (!dp && is(c, ",")) f->np++; nx(c); } nx(c); if (ac(c, ";")) { f->body = -1; return; } f->body = c->p; ex(c, "{"); dp = 1; while (T.k && dp) { if (is(c, "{")) dp++; if (is(c, "}")) dp--; nx(c); } f->end = c->p; return; }
    do {
        char nm[48]; if (T.k != K_ID) { bad(c, "a name expected"); return; } tstr(&T, nm, 48); nx(c); int t = dims(c, d.ty); if (BAD) return; Ty *y = TY(t), *e = y; while (e->k == TA) e = TY(e->el);
        if (q_uni) { if (e->k == TX) { addtex(c, nm, t, bind); } else { Val v = rv(t, 0); v.m = M_BUF; v.lay = L_TIGHT; v.slot = 0; v.ro = 1; v.off = (u32)c->gsize; addlist(c, nm, t, L_TIGHT, v.off, 0); int u0 = c->s->nuni; (void)u0; c->gsize += regs(c, t) * 4; newsym(c, nm, v); } if (ac(c, "=")) { bad(c, "a uniform with a value of its own isn't there yet"); return; } if (loc >= 0) { for (int i = 0; i < c->s->nuni; i++) if (!scmp(c->s->uni[i].name, nm)) c->s->uni[i].mstride |= (loc + 1) << 16; } }
        else if (q_in || q_out) { int n = regs(c, t); u32 r = cg_last(&c->c, n); Val v = var(c, t, r); if (q_in && !c->stage) { int R_ = e->r, cols = n / (R_ ? R_ : 1); for (int i = 0; i < cols; i++) io(c, 0, nm, 0, loc < 0 ? -1 - i : loc + i, R_, r + (u32)(i * R_), 0, e->k == TF ? 0 : e->k == TI ? 1 : 2); } else if (q_out && c->stage == 1) { int R_ = e->r, cols = n / (R_ ? R_ : 1); u32 r4 = r; if (R_ < 4) { r4 = cg_last(&c->c, cols * 4); } for (int i = 0; i < cols; i++) io(c, 1, nm, 0, loc < 0 ? (cols > 1 ? i : -1) : loc + i, 4, r4 + (u32)i * (R_ < 4 ? 4u : (u32)R_), 0, e->k == TF ? 0 : e->k == TI ? 1 : 2); if (R_ < 4) { v = var(c, t, r); for (int i = 0; i < cols; i++) mov(c, r4 + (u32)i * 4 + 3, cg_kf(&c->c, 1), 1); c->s->out[c->s->nout - cols].flat = (u8)R_; v.reg = r4; v.size = (u32)R_; if (cols > 1) bad(c, "a list of small outputs isn't there yet"); } } else varying(c, q_out, nm, t, r, loc, flat); if (q_in) v.ro = 1; newsym(c, nm, v); }
        else if (is(c, "=")) { int p = c->p; nx(c); if (con) { Val v; if (is(c, "{")) initlist(c, t, &v); else v = assign(c); if (BAD) return; if (y->k == TA && y->n < 0) t = v.ty; u32 r = as(c, v, t); int k = 1; for (int i = 0; i < regs(c, t); i++) if (!ISK(r + (u32)i)) k = 0; if (k) { v = var(c, t, r); v.ro = 1; } else { u32 q = cg_last(&c->c, regs(c, t)); mov(c, q, r, regs(c, t)); v = var(c, t, q); } newsym(c, nm, v); } else { (void)p; Val v; if (is(c, "{")) initlist(c, t, &v); else v = assign(c); if (BAD) return; u32 q = cg_last(&c->c, regs(c, t)); mov(c, q, as(c, v, t), regs(c, t)); newsym(c, nm, var(c, t, q)); } *init = 1; }
        else newsym(c, nm, var(c, t, cg_last(&c->c, regs(c, t))));
    } while (ac(c, ",") && !BAD); ex(c, ";");
}
static void mslglobal(C *c) {
    if (ac(c, "using")) { while (!is(c, ";") && T.k) nx(c); nx(c); return; } if (ac(c, ";")) return; if (ac(c, "typedef")) { int p = c->p; Dq d; ptype(c, &d); (void)p; if (T.k != K_ID || TY(d.ty)->k != TS) { bad(c, "typedef works for structs only"); return; } if (c->nst < 128) { c->st[c->nst] = c->st[TY(d.ty)->sid]; tstr(&T, c->st[c->nst++].name, 48); } nx(c); ex(c, ";"); return; }
    if (is(c, "struct") && isat(c, 2, "{")) { nx(c); parsestruct(c); ex(c, ";"); return; } if (is(c, "enum")) { nx(c); ac(c, "class"); if (T.k == K_ID) { if (c->nst < 128) { } nx(c); } if (ac(c, ":")) nx(c); ex(c, "{"); int k = 0; while (!is(c, "}") && T.k && !BAD) { char n[48]; tstr(&T, n, 48); nx(c); if (ac(c, "=")) k = constint(c); newsym(c, n, rv(vty(c, TI, 1, 1), cg_k(&c->c, (u32)k++))); if (!ac(c, ",")) break; } ex(c, "}"); ex(c, ";"); return; }
    if (is(c, "template")) { bad(c, "templates aren't there yet"); return; }
    int st = -1, ix = 0, fl = 0, l3[3] = {0, 0, 0}; (void)l3; attribs(c, &ix, &fl); if (is(c, "vertex") || is(c, "fragment") || is(c, "kernel")) { st = is(c, "vertex") ? 0 : is(c, "fragment") ? 1 : 2; nx(c); } attribs(c, &ix, &fl); if (st < 0 && (is(c, "constexpr") || is(c, "constant") || is(c, "const") || is(c, "static"))) { int p = c->p; while (is(c, "constexpr") || is(c, "constant") || is(c, "const") || is(c, "static")) nx(c); int smp = is(c, "sampler"); c->p = p; if (smp) { decl(c); return; } }
    Dq d; if (!ptype(c, &d)) return; if (ac(c, ";")) return; if (T.k != K_ID) { bad(c, "a name expected"); return; } char nm[48]; tstr(&T, nm, 48);
    if (isat(c, 1, "(")) { if (c->nfn >= 512) { bad(c, "too many functions"); return; } Fn *f = &c->fn[c->nfn++]; memset(f, 0, sizeof *f); scpy(f->name, nm, 48); f->ret = d.ty; f->stage = st + 1; nx(c); nx(c); f->p0 = c->p; if (is(c, "void") && isat(c, 1, ")")) nx(c); int dp = 0; while (T.k && !(dp == 0 && is(c, ")"))) { if (!f->np) f->np = 1; if (is(c, "(") || is(c, "[") || is(c, "<")) dp++; if (is(c, ")") || is(c, "]") || is(c, ">")) dp--; if (!dp && is(c, ",")) f->np++; nx(c); } nx(c); f->reta = attribs(c, &f->retx, &fl); if (ac(c, ";")) { f->body = -1; return; } f->body = c->p; ex(c, "{"); dp = 1; while (T.k && dp) { if (is(c, "{")) dp++; if (is(c, "}")) dp--; nx(c); } f->end = c->p; return; }
    nx(c); int t = dims(c, d.ty), at = attribs(c, &ix, &fl); Val v; if (at == AT_FC) { u32 b = 0; int have = 0; for (int i = 0; i + 1 < c->nspec; i += 2) if ((int)c->spec[i] == ix) { b = c->spec[i + 1]; have = 1; } if (!have && 0) bad(c, "function constant %d has no value", ix); if (TY(t)->k == TB) b = b ? ~0u : 0; newsym(c, nm, rv(t, cg_k(&c->c, b))); ex(c, ";"); return; }
    if (!is(c, "=") && !is(c, "{")) { bad(c, "a value expected"); return; } ac(c, "="); if (is(c, "{")) initlist(c, t, &v); else v = assign(c); if (BAD) return; if (TY(t)->k == TA && TY(t)->n < 0) t = v.ty; u32 r = as(c, v, t); int k = 1; for (int i = 0; i < regs(c, t) && k; i++) if (!ISK(r + (u32)i)) k = 0; if (k) { v = var(c, t, r); v.ro = 1; } else { u32 q = cg_last(&c->c, regs(c, t)); mov(c, q, r, regs(c, t)); v = var(c, t, q); v.ro = 1; } newsym(c, nm, v); ex(c, ";");
}
static void mslentry(C *c, Fn *f) {
    int n = f->np, sbuf = 0, stex = 0, ssmp = 0; c->p = f->p0; Val rt; Sym *add = kmalloc(32 * sizeof(Sym)); if (!add) { bad(c, "out of memory"); return; } if (n > 32) { bad(c, "too many parameters"); n = 0; }
    for (int k = 0; k < n && !BAD; k++) { Dq d; int ix = 0, fl = 0; ptype(c, &d); char nm[48]; tstr(&T, nm, 48); nx(c); int t = dims(c, d.ty), at = attribs(c, &ix, &fl); ac(c, ","); Ty *y = TY(t); Val v = rv(t, 0);
        if (d.ptr || d.ref) { if (!at) ix = sbuf; else if (at != AT_BUF) { bad(c, "%s: a buffer expected", nm); break; } sbuf = ix + 1; if (d.sp == SP_THREAD) { bad(c, "%s has to be in constant or device memory", nm); break; } v.m = M_BUF; v.lay = L_MSL; v.slot = ix; v.ro = d.cons; if (d.ptr) v.ty = ptrty(c, t, d.sp); Gres *r = res(c, nm, d.cons ? GR_UBO : GR_SSBO, ix, 1); r->bind = (i16)ix; u32 al; lay(c, t, L_MSL, &r->size, &al); if (ix >= c->s->nbuf) c->s->nbuf = ix + 1; }
        else if (y->k == TX || (y->k == TA && TY(y->el)->k == TX)) { Ty *e = y->k == TA ? TY(y->el) : y; if (!at) ix = stex; stex = ix + 1; v.m = M_TEX; v.slot = ix; v.reg = GP_SLOTS; Gres *r = res(c, nm, e->acc ? GR_IMG : GR_TEX, ix, y->k == TA ? y->n : 1); r->bind = (i16)ix; r->dim = e->dim; if (ix >= c->s->ntex) c->s->ntex = ix + r->count; }
        else if (y->k == TM) { if (!at) ix = ssmp; ssmp = ix + 1; v.m = M_SMP; v.slot = ix; Gres *r = res(c, nm, GR_SMP, ix, 1); r->bind = (i16)ix; if (ix >= c->s->nsmp) c->s->nsmp = ix + 1; }
        else if (at == AT_STAGE) { if (y->k != TS) { bad(c, "stage_in has to be a struct"); break; } St *s = &c->st[y->sid]; int q = 0; u32 r = cg_last(&c->c, regs(c, t)); for (int i = 0; i < s->nf && !BAD; i++) { Fld *e = &c->f[s->f0 + i]; int z = regs(c, e->ty); Ty *w = TY(e->ty); if (!c->stage) { if (e->at != AT_ATTR) bad(c, "%s needs [[attribute(n)]]", e->name); io(c, 0, e->name, 0, e->idx, z, r + (u32)q, 0, w->k == TF ? 0 : w->k == TI ? 1 : 2); } else if (e->at == AT_POS) io(c, 0, e->name, BI_FCOORD, -1, 4, r + (u32)q, 0, 0); else if (e->at == AT_FRONT) io(c, 0, e->name, BI_FRONT, -1, 1, r + (u32)q, 0, 0); else if (e->at == AT_PCOORD) io(c, 0, e->name, BI_PCOORD, -1, 2, r + (u32)q, 0, 0); else if (e->at != AT_PSIZE) varying(c, 0, e->name, e->ty, r + (u32)q, e->at == AT_USER ? e->idx : -1, e->flat); q += z; } v = var(c, t, r); }
        else { static const u8 M[][2] = {{AT_VID, BI_VID}, {AT_IID, BI_IID}, {AT_FRONT, BI_FRONT}, {AT_PCOORD, BI_PCOORD}, {AT_GID, BI_GID}, {AT_LID, BI_LID}, {AT_WGID, BI_WGID}, {AT_LIDX, BI_LIDX}, {AT_NWG, BI_NWG}, {AT_POS, BI_FCOORD}, {AT_BVID, BI_BVID}, {AT_BIID, BI_BIID}, {AT_WGSIZE, BI_WGSIZE}, {AT_GSIZE, BI_GSIZE}}; int b = 0; for (int i = 0; i < 14; i++) if (M[i][0] == at) b = M[i][1]; if (!b || !SCAL(y)) { bad(c, "%s: I don't know where this comes from", nm); break; } int z = regs(c, t); u32 r = cg_last(&c->c, z); io(c, 0, nm, b, -1, z, r, 0, 0); v = var(c, t, r); }
        scpy(add[k].name, nm, 48); add[k].v = v; }
    c->depth = 1; for (int k = 0; k < n && !BAD; k++) newsym(c, add[k].name, add[k].v); kfree(add); c->depth = 2; if (BAD) return; int t = f->ret; Ty *y = TY(t);
    if (y->k == TV) { rt = rv(t, 0); rt.m = M_VOID; } else { u32 r = cg_last(&c->c, regs(c, t) + 4); rt = var(c, t, r); if (y->k == TS) { St *s = &c->st[y->sid]; int q = 0; for (int i = 0; i < s->nf && !BAD; i++) { Fld *e = &c->f[s->f0 + i]; int z = regs(c, e->ty); u32 a = r + (u32)q; if (!c->stage) { if (e->at == AT_POS) io(c, 1, e->name, BI_POS, -1, 4, a, 0, 0); else if (e->at == AT_PSIZE) io(c, 1, e->name, BI_PSIZE, -1, 1, a, 0, 0); else varying(c, 1, e->name, e->ty, a, e->at == AT_USER ? e->idx : -1, e->flat); } else if (e->at == AT_COLOR) { if (z < 4) { bad(c, "%s has to have 4 parts", e->name); return; } io(c, 1, e->name, 0, e->idx, 4, a, 0, TY(e->ty)->k == TF ? 0 : 2); } else if (e->at == AT_DEPTH) { io(c, 1, e->name, BI_FDEPTH, -1, 1, a, 0, 0); c->s->fdepth = 1; } else bad(c, "%s needs [[color(n)]]", e->name); q += z; } } else if (!c->stage) io(c, 1, "position", BI_POS, -1, 4, r, 0, 0); else if (f->reta == AT_DEPTH) { io(c, 1, "depth", BI_FDEPTH, -1, 1, r, 0, 0); c->s->fdepth = 1; } else io(c, 1, "color", 0, f->reta == AT_COLOR ? f->retx : 0, 4, r, 0, y->k == TF ? 0 : 2); }
    runbody(c, f, t, rt);
}
static C *mkc(int lang, int stage) {
    C *c = kmalloc(sizeof *c); if (!c) return 0; memset(c, 0, sizeof *c); c->s = c->c.s = cg_new(stage); c->c.top = 1; c->msl = lang == SL_MSL; c->stage = stage; c->ver = 110; c->f = kmalloc(2000 * sizeof(Fld)); c->sy = kmalloc(4000 * sizeof(Sym)); c->fn = kmalloc(512 * sizeof(Fn)); c->mc = kmalloc(512 * sizeof(Mac_)); c->mt = kmalloc(16000 * sizeof(Tok));
    if (!c->s || !c->f || !c->sy || !c->fn || !c->mc || !c->mt) { gpsh_free(c->s); kfree(c->f); kfree(c->sy); kfree(c->fn); kfree(c->mc); kfree(c->mt); kfree(c); return 0; } Ty v; memset(&v, 0, sizeof v); v.k = TV; mkty(c, v); return c;
}
static GpSh *freec(C *c, int keep_) { GpSh *s = c->s; kfree(c->f); kfree(c->sy); kfree(c->fn); kfree(c->mc); kfree(c->mt); kfree(c->t); kfree(c); if (!keep_) { gpsh_free(s); return 0; } return s; }
GpSh *slang_compile(const char *src, int lang, int stage, const char *entry, const u32 *spec, int nspec) {
    C *c = mkc(lang, stage); if (!c) return 0; c->spec = spec; c->nspec = nspec; int init = 0; if (lang == SL_MSL) { defm(c, "__METAL_VERSION__", 240); defm(c, "__METAL_MACOS__", 1); } else { defm(c, "__VERSION__", 110); defm(c, "GL_FRAGMENT_PRECISION_HIGH", 1); }
    words(c, src); if (lang == SL_GLSL) c->s->nbuf = 0; while (T.k && !BAD) { int p = c->p; if (c->msl) mslglobal(c); else glglobal(c, &init); if (c->p == p && !BAD) { bad(c, "I don't understand this"); } }
    if (!BAD) { Fn *f = 0; for (int i = 0; i < c->nfn; i++) if (c->fn[i].body >= 0 && !scmp(c->fn[i].name, entry) && (!c->msl || c->fn[i].stage == stage + 1)) f = &c->fn[i]; if (!f) bad(c, "there is no function '%s'", entry); else if (c->msl) { c->defs = c->nsy; mslentry(c, f); } else { c->defs = c->base = c->nsy; c->depth = 2; Val v = rv(0, 0); v.m = M_VOID; runbody(c, f, f->ret, v); } }
    if (!BAD) { int k = 0; for (int i = 0; i < c->s->nout; i++) if (c->s->out[i].bi == BI_POS) k = 1; if (!stage && !k && !c->msl) { } if (lang == SL_GLSL) { if (c->gsize) c->s->nbuf++; Gres *r = c->gsize && c->s->nres < GP_RES ? &c->s->res[c->s->nres++] : 0; if (r) { memset(r, 0, sizeof *r); r->kind = GR_UBO; r->slot = 0; r->count = 1; r->size = (u32)c->gsize; r->bind = r->set = -1; } } if (c->s->local[0] < 1 || c->s->local[1] < 1 || c->s->local[2] < 1 || c->s->local[0] > 1024 || c->s->local[1] > 1024 || c->s->local[2] > 1024 || c->s->local[0] * c->s->local[1] * c->s->local[2] > 4096) bad(c, "the group is too big"); }
    cg_done(&c->c); return freec(c, 1);
}
int slang_list(const char *src, SlFn *f, int max, char *err) {
    C *c = mkc(SL_MSL, 0); if (!c) { scpy(err, "out of memory", 256); return -1; } defm(c, "__METAL_VERSION__", 240); defm(c, "__METAL_MACOS__", 1); words(c, src); while (T.k && !BAD) { int p = c->p; mslglobal(c); if (c->p == p && !BAD) bad(c, "I don't understand this"); } int n = 0; scpy(err, c->s->err, 256); if (BAD) { freec(c, 0); return -1; }
    for (int i = 0; i < c->nfn && n < max; i++) if (c->fn[i].stage && c->fn[i].body >= 0) { scpy(f[n].name, c->fn[i].name, 60); f[n++].stage = c->fn[i].stage - 1; } freec(c, 0); return n;
}
