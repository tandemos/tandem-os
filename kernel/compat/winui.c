/* Tandem OS compat - user32 and gdi32: windows, messages, controls, dialogs and drawing. */
#include "win.h"

typedef struct { char name[48]; u64 proc, bg, cursor, icon, menu; u32 style; int cextra, wextra, wide; } Cls;
enum { C_USER, C_BUTTON, C_EDIT, C_STATIC, C_LIST, C_COMBO, C_DIALOG };
typedef struct {
    int used, cls, ctl, gw, par, own, x, y, w, h, vis, inval, off, wide, erase;
    u64 proc, id, ud, inst, extra[8], dlgp, dlgres, font;
    u32 style, ex;
    char *text;
    int chk, sel, top, down, ended, nit, dlgfocus;
    char *item[128];
    u64 itemd[128];
} Wn;
typedef struct { int type; u32 col; int w, h, sty, sc, bold, bpp, td, stride; u32 *px; u64 bits; } Gdi;    /* 1 pen 2 brush 3 font 4 bitmap 5 region */
typedef struct { int used, wn, bmp, x, y, mode, align; u64 pen, brush, font, bmph; u32 tc, bc; int c[4], clipped; } Dc;
typedef struct { u64 h, wp, lp; u32 m; int x, y; } Mg;
typedef struct { u64 h, id, fn, next, per; } Tm;
#define NW 128
#define NG 512
#define ND 48
typedef struct {
    Cls cls[32]; Wn w[NW]; Gdi g[NG]; Dc d[ND]; Mg q[128]; Tm tm[32];
    int ncls, qn, quit, qcode, mx, my, focus, cap, ndst;
    Mg pend[96]; int npend;
    u64 vkd[256]; int vkk[256];
    struct { u64 rsp; int w; } dst[8];
    u32 ldown; int lx, ly;
} Ui;
#define U ((Ui *)WS->ui)
#define HW(i) (0x10000ull + (u64)(i) * 4)
#define HG(i) (0x20000ull + (u64)(i) * 4)
#define HD(i) (0x40000ull + (u64)(i) * 4)
#define STOCK 0x30000ull

static Ui *ui(Guest *g) { if (!WS->ui) { WS->ui = kmalloc(sizeof(Ui)); memset(WS->ui, 0, sizeof(Ui)); U->focus = U->cap = -1; } return U; }
static int wi(Guest *g, u64 h) { u64 i = (h - 0x10000) / 4; return WS->ui && h >= 0x10000 && i < NW && U->w[i].used ? (int)i : -1; }
static Wn *wp(Guest *g, u64 h) { int i = wi(g, h); return i < 0 ? 0 : &U->w[i]; }
static Gdi *gp(Guest *g, u64 h) { u64 i = (h - 0x20000) / 4; return WS->ui && h >= 0x20000 && i < NG && U->g[i].type ? &U->g[i] : 0; }
static Dc *dp(Guest *g, u64 h) { u64 i = (h - 0x40000) / 4; return WS->ui && h >= 0x40000 && i < ND && U->d[i].used ? &U->d[i] : 0; }
static int isW(Guest *g, Thr *t) { const char *n = g->fnname[(t->c.rip - THUNK_BASE) / 16]; int l = slen(n); return l && n[l - 1] == 'W'; }
static void gs_(Guest *g, Thr *t, u64 a, char *b, int n, int w) { b[0] = 0; if (a) { if (w) g_ws(g, t, a, b, n); else g_s(g, t, a, b, n); } }
static u32 rgb(u64 c) { return (u32)((c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255)); }
static u32 syscol(int i) { static const u32 c[] = {0xC8C8C8, 0x336699, 0x99B4D1, 0xBFCDDB, 0xF0F0F0, 0xFFFFFF, 0x646464, 0, 0, 0, 0xB4B4B4, 0xF4F7FC, 0xABABAB, 0xD97757, 0xFFFFFF, 0xF0F0F0, 0xA0A0A0, 0x6D6D6D, 0, 0, 0xFFFFFF}; return i >= 0 && i < 21 ? c[i] : 0xF0F0F0; }
static void settext(Wn *w, const char *s) { int n = slen(s); char *b = kmalloc((u32)n + 1); if (!b) return; memcpy(b, s, n + 1); kfree(w->text); w->text = b; if (w->sel > n) w->sel = n; }
static const char *txt(Wn *w) { return w->text ? w->text : ""; }
static void org(Guest *g, int i, int *x, int *y, int *top) { *x = *y = 0; while (U->w[i].par >= 0) { *x += U->w[i].x; *y += U->w[i].y; i = U->w[i].par; } *top = i; }
static void inval(Guest *g, int i) { U->w[i].inval = 1; for (int k = 0; k < NW; k++) if (U->w[k].used && U->w[k].par == i) inval(g, k); }
static int shown(Guest *g, int i) { for (; i >= 0; i = U->w[i].par) if (!U->w[i].vis) return 0; return 1; }
static void post(Guest *g, u64 h, u32 m, u64 wpar, u64 lp) { if (U->qn < 128) U->q[U->qn++] = (Mg){h, wpar, lp, m, U->mx, U->my}; }

/* ---------------------------------------------------------------- drawing surfaces */
static u64 brushcol(Guest *g, u64 h, int *none) {
    *none = 0;
    if (h > 0 && h < 32) return syscol((int)h - 1);
    if (h >= STOCK && h < STOCK + 32) { static const u32 c[] = {0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0, 0}; int i = (int)(h - STOCK); if (i >= 5) *none = 1; return c[i < 5 ? i : 5]; }
    Gdi *o = gp(g, h);
    if (!o || o->sty == 1) *none = 1;
    return o ? o->col : 0;
}
static u32 pencol(Guest *g, u64 h, int *wd) {
    *wd = 1;
    if (h == STOCK + 6) return 0xFFFFFF;
    if (h == STOCK + 7 || !h) return 0;
    if (h == STOCK + 8) { *wd = 0; return 0; }
    Gdi *o = gp(g, h);
    if (o) { *wd = o->sty == 5 ? 0 : o->w < 1 ? 1 : o->w; return o->col; }
    return 0;
}
static void sync_in(Guest *g, Gdi *b) {
    if (!b->bits) return;
    u8 row[4096 * 4];
    for (int y = 0; y < b->h; y++) {
        int n = b->stride > (int)sizeof row ? (int)sizeof row : b->stride;
        if (!sp_get(&g->sp, b->bits + (u64)(b->td ? y : b->h - 1 - y) * b->stride, row, n)) return;
        u32 *d = b->px + y * b->w;
        for (int x = 0; x < b->w; x++) d[x] = b->bpp == 32 ? row[x * 4] | row[x * 4 + 1] << 8 | (u32)row[x * 4 + 2] << 16 : b->bpp == 24 ? row[x * 3] | row[x * 3 + 1] << 8 | (u32)row[x * 3 + 2] << 16 : row[x] * 0x10101u;
    }
}
static void sync_out(Guest *g, Gdi *b) {
    if (!b->bits || b->bpp < 24) return;
    u8 row[4096 * 4];
    for (int y = 0; y < b->h && b->stride <= (int)sizeof row; y++) {
        u32 *d = b->px + y * b->w;
        for (int x = 0, z = b->bpp / 8; x < b->w; x++) { row[x * z] = (u8)d[x]; row[x * z + 1] = (u8)(d[x] >> 8); row[x * z + 2] = (u8)(d[x] >> 16); if (z == 4) row[x * z + 3] = 0; }
        sp_put(&g->sp, b->bits + (u64)(b->td ? y : b->h - 1 - y) * b->stride, row, b->w * b->bpp / 8);
    }
}
static u32 *surf(Guest *g, Dc *d, int *w, int *h, int *ox, int *oy) {
    *ox = *oy = 0;
    if (d->bmp >= 0) { Gdi *b = &U->g[d->bmp]; *w = b->w; *h = b->h; return b->px; }
    if (d->wn < 0 || !U->w[d->wn].used) return 0;
    int top;
    org(g, d->wn, ox, oy, &top);
    return gw_canvas(g, U->w[top].gw, w, h);
}
static int begin(Guest *g, Dc *d, GfxTarget *sv, int *ox, int *oy) {
    int w, h;
    u32 *p = surf(g, d, &w, &h, ox, oy);
    if (!p) return 0;
    if (d->bmp >= 0) sync_in(g, &U->g[d->bmp]);
    gfx_target(sv, p, w, h);
    if (d->bmp < 0) { Wn *x = &U->w[d->wn]; clip(*ox, *oy, x->w, x->h); }
    if (d->clipped) { int a = d->c[0] + *ox, b = d->c[1] + *oy, c = d->c[2] + *ox, e = d->c[3] + *oy, k[4]; clip_save(k); if (k[0] < a) k[0] = a; if (k[1] < b) k[1] = b; if (k[2] > c) k[2] = c; if (k[3] > e) k[3] = e; clip_load(k); }
    return 1;
}
static void end(Guest *g, Dc *d, GfxTarget *sv) { gfx_target_restore(sv); if (d->bmp >= 0) sync_out(g, &U->g[d->bmp]); else { int x, y, top; org(g, d->wn, &x, &y, &top); gw_mark(g, U->w[top].gw); } }
#define DRAW(d) GfxTarget sv; int ox, oy; if (!(d) || !begin(g, d, &sv, &ox, &oy)) return 0
#define DONE(d) end(g, d, &sv)
static u64 newdc(Guest *g, int w, int b) { for (int i = 0; i < ND; i++) if (!U->d[i].used) { U->d[i] = (Dc){.used = 1, .wn = w, .bmp = b, .mode = 2, .pen = STOCK + 7, .brush = STOCK, .bc = 0xFFFFFF}; return HD(i); } return 0; }
static u64 newg(Guest *g, Gdi o) { ui(g); for (int i = 0; i < NG; i++) if (!U->g[i].type) { U->g[i] = o; return HG(i); } return 0; }
static void tline(int x0, int y0, int x1, int y1, u32 c, int w) { if (w <= 1) { line(x0, y0, x1, y1, c); return; } for (int i = -(w / 2); i < w - w / 2; i++) { int dx = x1 - x0, dy = y1 - y0; if ((dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy)) line(x0, y0 + i, x1, y1 + i, c); else line(x0 + i, y0, x1 + i, y1, c); } }
static int fsc(Guest *g, u64 f, int *bold) { Gdi *o = gp(g, f); *bold = o ? o->bold : 0; return o && o->sc ? o->sc : 1; }
static void dtext(int x, int y, const char *s, u32 c, int sc, int bold) { if (sc > 1) { texts(x, y, s, c, sc); if (bold) texts(x + 1, y, s, c, sc); } else if (bold) textb(x, y, s, c); else text(x, y, s, c); }

/* ---------------------------------------------------------------- sending messages */
static u64 ctl_proc(Guest *g, Thr *t, int i, u32 m, u64 w, u64 l);
static u64 defproc(Guest *g, Thr *t, u64 h, u32 m, u64 w, u64 l);
static u64 send(Guest *g, Thr *t, u64 h, u32 m, u64 w, u64 l) {
    int i = wi(g, h);
    if (i < 0) return 0;
    if (U->w[i].ctl && !U->w[i].proc) return ctl_proc(g, t, i, m, w, l);
    u64 a[4] = {h, m, w, l};
    return g_call(g, t, U->w[i].proc, a, 4, 0, 0);
}
#define M_FREE 0xFFFF0001u
#define AGAIN 0x7A9A1Full                                         /* ctx[3]: when all this is done, re-run the host function (modal loops) */
static void back(Thr *t) { if (t->act == ACT_JUMP) { Cont *c = &t->ct[t->nct - 1]; if (!c->fn) c->fn = g_again; else c->ctx[3] = AGAIN; } else t->act = ACT_RETRY; }
static void wfree_(Guest *g, int i) {
    Wn *w = &U->w[i];
    for (int k = 0; k < NW; k++) if (U->w[k].used && k != i && (U->w[k].par == i || U->w[k].own == i)) wfree_(g, k);
    if (w->gw) gw_close(g, w->gw);
    for (int k = 0; k < w->nit; k++) kfree(w->item[k]);
    for (int k = 0; k < 32; k++) if (U->tm[k].h == HW(i)) U->tm[k].h = 0, U->tm[k].per = 0;
    for (int k = 0; k < ND; k++) if (U->d[k].used && U->d[k].bmp < 0 && U->d[k].wn == i) U->d[k].used = 0;
    kfree(w->text);
    w->used = 0;
    if (U->focus == i) U->focus = -1;
    if (U->cap == i) U->cap = -1;
}
/* send pend[start..end) one after another, then return `fin` */
static u64 seq_k(Guest *g, Thr *t, u64 r, u64 *cx) {
    (void)r;
    while (cx[1] < cx[2]) {
        Mg *m = &U->pend[cx[1]++];
        int i = wi(g, m->h);
        if (i < 0) continue;
        if (m->m == M_FREE) { wfree_(g, i); continue; }
        if (U->w[i].ctl && !U->w[i].proc) { ctl_proc(g, t, i, m->m, m->wp, m->lp); if (t->act == ACT_JUMP) { t->ct[t->nct - 1].fn = seq_k; for (int k = 0; k < 4; k++) t->ct[t->nct - 1].ctx[k] = cx[k]; return 0; } continue; }
        u64 a[4] = {m->h, m->m, m->wp, m->lp};
        return g_call(g, t, U->w[i].proc, a, 4, seq_k, cx);
    }
    U->npend = (int)cx[0];
    if (cx[3] == AGAIN) t->act = ACT_RETRY;
    return cx[3];
}
static void add(Guest *g, u64 h, u32 m, u64 w, u64 l) { if (U->npend < 96) U->pend[U->npend++] = (Mg){h, w, l, m, 0, 0}; }
static u64 seq(Guest *g, Thr *t, int from, u64 fin) { u64 cx[4] = {(u64)from, (u64)from, (u64)U->npend, fin}; return seq_k(g, t, 0, cx); }

/* ---------------------------------------------------------------- classes and windows */
static const char *const cn[] = {"", "BUTTON", "EDIT", "STATIC", "LISTBOX", "COMBOBOX", "#32770"};
static int clsfind(Guest *g, const char *n) { for (int i = 0; i < U->ncls; i++) if (sieq(U->cls[i].name, n)) return i; return -1; }
static u64 regcls(Guest *g, Thr *t, u64 a, int ex) {
    ui(g);
    int w = isW(g, t), i = U->ncls;
    if (i >= 32) return 0;
    Cls *c = &U->cls[i];
    u64 p = ex ? a + 4 : a;
    c->style = (u32)LD(p, 4); c->proc = LD(a + 8, 8); c->cextra = (int)LD(a + 16, 4); c->wextra = (int)LD(a + 20, 4); c->icon = LD(a + 32, 8); c->cursor = LD(a + 40, 8); c->bg = LD(a + 48, 8); c->menu = LD(a + 56, 8);
    c->wide = w;
    gs_(g, t, LD(a + 64, 8), c->name, 48, w);
    if (clsfind(g, c->name) >= 0) { werr(g, t, 1410); return 0; }
    U->ncls++;
    return 0xC000 + (u64)i;
}
F(RegisterClass) { return regcls(g, t, A(0), 0); }
F(RegisterClassEx) { return regcls(g, t, A(0), 1); }
F(GetClassInfoEx) { char n[48]; ui(g); gs_(g, t, A(1), n, 48, isW(g, t)); int i = clsfind(g, n); if (i < 0) { for (int k = 1; k < 7; k++) if (sieq(n, cn[k])) { STO(A(2) + 8, g_thunk(g, "DefWindowProcW", g_sym(user_syms, "DefWindowProcW")), 8); return 1; } werr(g, t, 1411); return 0; } Cls *c = &U->cls[i]; STO(A(2) + 4, c->style, 4); STO(A(2) + 8, c->proc, 8); STO(A(2) + 48, c->bg, 8); return 1; }
static int mkwin(Guest *g, Thr *t, u64 cls, const char *title, u32 style, u32 ex, int x, int y, int w, int h, u64 par, u64 id, u64 inst, int wide) {
    ui(g);
    char n[48];
    int c = -1, ct = 0, i = 0;
    if (cls < 65536) { c = (int)cls - 0xC000; if (cls >= 0x80 && cls <= 0x85) { static const u8 m[] = {C_BUTTON, C_EDIT, C_STATIC, C_LIST, 0, C_COMBO}; ct = m[cls - 0x80]; c = -1; } }
    else { gs_(g, t, cls, n, 48, wide); c = clsfind(g, n); if (c < 0) for (int k = 1; k < 7; k++) if (sieq(n, cn[k])) ct = k; if (c < 0 && !ct && (sistr(n, "RichEdit") || sistr(n, "RICHEDIT"))) ct = C_EDIT; if (c < 0 && !ct && (sieq(n, "SysLink") || sistr(n, "msctls_") || sistr(n, "SysTab"))) ct = C_STATIC; }
    if (c >= U->ncls || (c < 0 && !ct)) { werr(g, t, 1407); return -1; }
    while (i < NW && U->w[i].used) i++;
    if (i == NW) return -1;
    Wn *v = &U->w[i];
    memset(v, 0, sizeof *v);
    v->used = 1; v->cls = c; v->ctl = ct; v->par = v->own = -1; v->wide = wide; v->proc = c >= 0 ? U->cls[c].proc : 0;
    v->style = style; v->ex = ex; v->id = id; v->inst = inst; v->vis = (style & 0x10000000) != 0; v->off = (style & 0x08000000) != 0; v->inval = 1; v->sel = ct == C_LIST || ct == C_COMBO ? -1 : 0;
    settext(v, title);
    int p = wi(g, par);
    if (style & 0x40000000 && p >= 0) { v->par = p; v->x = x == (int)0x80000000 ? 0 : x; v->y = y == (int)0x80000000 ? 0 : y; v->w = w == (int)0x80000000 ? 0 : w; v->h = h == (int)0x80000000 ? 0 : h; }
    else {
        v->own = p;
        if (w == (int)0x80000000 || w <= 0) w = 640;
        if (h == (int)0x80000000 || h <= 0) h = 440;
        if (ct != C_DIALOG && (style & 0x00C00000)) { w -= 16; h -= 39; }      /* outer size -> client size */
        v->w = w < 60 ? 60 : w; v->h = h < 30 ? 30 : h;
    }
    return i;
}
static void present(Guest *g, int i) {                               /* make sure a visible top-level window has its desktop window */
    Wn *w = &U->w[i];
    if (w->par >= 0 || w->gw || !w->vis) return;
    w->gw = gw_open(g, txt(w), w->w, w->h);
    int cw, ch;
    if (gw_canvas(g, w->gw, &cw, &ch)) { if (cw != w->w || ch != w->h) { w->w = cw; w->h = ch; post(g, HW(i), 5, 0, (u64)cw | (u64)ch << 16); } }
    inval(g, i);
    if (U->focus < 0) U->focus = i;
}
static u64 create(Guest *g, Thr *t, int i, u64 param, u64 title, u64 cls) {
    Wn *w = &U->w[i];
    u64 cs = g_alloc(g, 80), h = HW(i);
    int f = U->npend;
    STO(cs, param, 8); STO(cs + 8, w->inst, 8); STO(cs + 16, w->id, 8); STO(cs + 24, w->par >= 0 ? HW(w->par) : 0, 8); STO(cs + 32, w->h, 4); STO(cs + 36, w->w, 4); STO(cs + 40, w->y, 4); STO(cs + 44, w->x, 4); STO(cs + 48, w->style, 8); STO(cs + 56, title, 8); STO(cs + 64, cls, 8); STO(cs + 72, w->ex, 8);
    present(g, i);
    add(g, h, 0x81, 0, cs); add(g, h, 1, 0, cs);
    if (w->par < 0 || !w->ctl) { add(g, h, 5, 0, (u64)(w->w & 0xFFFF) | (u64)(w->h & 0xFFFF) << 16); if (w->vis) add(g, h, 0x18, 1, 0); }
    return seq(g, t, f, h);
}
F(CreateWindowEx) {
    char ti[256];
    int wide = isW(g, t);
    ui(g);
    gs_(g, t, A(2), ti, 256, wide);
    int i = mkwin(g, t, A(1), ti, (u32)A(3), (u32)A(0), (int)A(4), (int)A(5), (int)A(6), (int)A(7), A(8), A(9), A(10), wide);
    return i < 0 ? 0 : create(g, t, i, A(11), A(2), A(1));
}
static void kids(Guest *g, int i, u32 m) { for (int k = 0; k < NW; k++) if (U->w[k].used && k != i && (U->w[k].par == i || U->w[k].own == i)) { if (!U->w[k].ctl || U->w[k].proc) add(g, HW(k), m, 0, 0); kids(g, k, m); } }
F(DestroyWindow) { int i = wi(g, A(0)), f; if (i < 0) return 0; f = U->npend; add(g, HW(i), 2, 0, 0); kids(g, i, 2); add(g, HW(i), 0x82, 0, 0); add(g, HW(i), M_FREE, 0, 0); return seq(g, t, f, 1); }
F(ShowWindow) { Wn *w = wp(g, A(0)); if (!w) return 0; int o = w->vis, c = (int)A(1); w->vis = c != 0; int i = wi(g, A(0)); if (w->par < 0) { if (!w->vis && w->gw) { gw_close(g, w->gw); w->gw = 0; } else present(g, i); } if (w->vis) inval(g, i); else if (w->par >= 0) inval(g, w->par); if (o != w->vis) { int f = U->npend; add(g, HW(i), 0x18, (u64)w->vis, 0); return seq(g, t, f, (u64)o); } return (u64)o; }
F(UpdateWindow) { int i = wi(g, A(0)); if (i < 0) return 0; if (U->w[i].inval && shown(g, i)) { int f = U->npend; add(g, HW(i), 15, 0, 0); return seq(g, t, f, 1); } return 1; }
F(InvalidateRect) { int i = wi(g, A(0)); (void)t; if (i < 0) { if (WS->ui) for (int k = 0; k < NW; k++) if (U->w[k].used) inval(g, k); return 1; } inval(g, i); if (A(2)) U->w[i].erase = 1; return 1; }
F(ValidateRect) { Wn *w = wp(g, A(0)); (void)t; if (w) w->inval = 0; return 1; }
F(RedrawWindow) { int i = wi(g, A(0)); (void)t; if (i >= 0) { inval(g, i); U->w[i].erase = 1; } return 1; }
static u64 rct(Thr *t, u64 a, int x, int y, int r, int b) { STO(a, (u32)x, 4); STO(a + 4, (u32)y, 4); STO(a + 8, (u32)r, 4); STO(a + 12, (u32)b, 4); return 1; }
F(GetClientRect) { Wn *w = wp(g, A(0)); return w ? rct(t, A(1), 0, 0, w->w, w->h) : rct(t, A(1), 0, 0, W, H); }
F(GetWindowRect) { int i = wi(g, A(0)), x, y, top; if (i < 0) return rct(t, A(1), 0, 0, W, H); org(g, i, &x, &y, &top); return U->w[i].par < 0 ? rct(t, A(1), 0, 0, U->w[i].w + 16, U->w[i].h + 39) : rct(t, A(1), x + 8, y + 31, x + 8 + U->w[i].w, y + 31 + U->w[i].h); }
static u64 place(Guest *g, Thr *t, int i, int x, int y, int w, int h, int mv, int sz) {
    Wn *v = &U->w[i];
    if (v->par >= 0) { if (mv) { v->x = x; v->y = y; } if (sz) { v->w = w; v->h = h; } inval(g, v->par); }
    else sz = 0;                                                      /* desktop windows are sized by the user */
    if (!sz) return 1;
    int f = U->npend;
    add(g, HW(i), 5, 0, (u64)(w & 0xFFFF) | (u64)(h & 0xFFFF) << 16);
    return seq(g, t, f, 1);
}
F(MoveWindow) { int i = wi(g, A(0)); return i < 0 ? 0 : place(g, t, i, (int)A(1), (int)A(2), (int)A(3), (int)A(4), 1, 1); }
F(SetWindowPos) { int i = wi(g, A(0)); u32 f = (u32)A(6); if (i < 0) return 0; if (f & 0x40) { U->w[i].vis = 1; present(g, i); inval(g, i); } if (f & 0x80) { U->w[i].vis = 0; if (U->w[i].par >= 0) inval(g, U->w[i].par); } return place(g, t, i, (int)A(2), (int)A(3), (int)A(4), (int)A(5), !(f & 2), !(f & 1)); }
F(AdjustRect) { u64 r = A(0); (void)g; STO(r, LD(r, 4) - 8, 4); STO(r + 4, LD(r + 4, 4) - 31, 4); STO(r + 8, LD(r + 8, 4) + 8, 4); STO(r + 12, LD(r + 12, 4) + 8, 4); return 1; }
F(SetWindowText) { char b[2048]; int i = wi(g, A(0)); if (i < 0) return 0; gs_(g, t, A(1), b, 2048, isW(g, t)); settext(&U->w[i], b); if (U->w[i].gw) gw_title(g, U->w[i].gw, b); if (U->w[i].ctl == C_STATIC && U->w[i].par >= 0) inval(g, U->w[i].par); inval(g, i); return 1; }
static u64 gettext(Guest *g, Thr *t, Wn *w, u64 b, int n, int wide) { const char *s = txt(w); int l = slen(s); (void)g; if (w->ctl == C_COMBO) s = w->sel >= 0 && w->sel < w->nit ? w->item[w->sel] : "", l = slen(s); if (n <= 0) return 0; if (l > n - 1) l = n - 1; for (int i = 0; i < l; i++) STO(b + i * (wide ? 2 : 1), (u8)s[i], wide ? 2 : 1); STO(b + l * (wide ? 2 : 1), 0, wide ? 2 : 1); return (u64)l; }
F(GetWindowText) { Wn *w = wp(g, A(0)); return w ? gettext(g, t, w, A(1), (int)A(2), isW(g, t)) : 0; }
F(GetWindowTextLen) { Wn *w = wp(g, A(0)); (void)t; return w ? (u64)slen(txt(w)) : 0; }
static int dlgitem(Guest *g, u64 d, int id) { int p = wi(g, d); if (p >= 0) for (int i = 0; i < NW; i++) if (U->w[i].used && U->w[i].par == p && (int)U->w[i].id == id) return i; return -1; }
F(GetDlgItem) { int i = dlgitem(g, A(0), (int)A(1)); (void)t; return i < 0 ? 0 : HW(i); }
F(SetDlgItemText) { char b[2048]; int i = dlgitem(g, A(0), (int)A(1)); if (i < 0) return 0; gs_(g, t, A(2), b, 2048, isW(g, t)); settext(&U->w[i], b); if (U->w[i].ctl == C_STATIC) inval(g, U->w[i].par); inval(g, i); return 1; }
F(GetDlgItemText) { int i = dlgitem(g, A(0), (int)A(1)); return i < 0 ? 0 : gettext(g, t, &U->w[i], A(2), (int)A(3), isW(g, t)); }
F(SetDlgItemInt) { char b[24]; int i = dlgitem(g, A(0), (int)A(1)); (void)t; if (i < 0) return 0; if (A(3)) fmt(b, 24, "%d", (int)A(2)); else fmt(b, 24, "%u", (u32)A(2)); settext(&U->w[i], b); if (U->w[i].ctl == C_STATIC) inval(g, U->w[i].par); inval(g, i); return 1; }
F(GetDlgItemInt) { int i = dlgitem(g, A(0), (int)A(1)); const char *s = i < 0 ? "" : txt(&U->w[i]); int ok = *s == '-' ? s[1] >= '0' && s[1] <= '9' : *s >= '0' && *s <= '9'; if (A(2)) STO(A(2), ok, 4); return ok ? (u32)katoi(s) : 0; }
F(CheckDlgButton) { int i = dlgitem(g, A(0), (int)A(1)); (void)t; if (i < 0) return 0; U->w[i].chk = (int)A(2); inval(g, i); return 1; }
F(IsDlgButtonChecked) { int i = dlgitem(g, A(0), (int)A(1)); (void)t; return i < 0 ? 0 : (u64)U->w[i].chk; }
F(CheckRadio) { int p = wi(g, A(0)); (void)t; if (p < 0) return 0; for (int i = 0; i < NW; i++) if (U->w[i].used && U->w[i].par == p && (int)U->w[i].id >= (int)A(1) && (int)U->w[i].id <= (int)A(2)) { U->w[i].chk = (int)U->w[i].id == (int)A(3); inval(g, i); } return 1; }
F(GetWLP) { Wn *w = wp(g, A(0)); int i = (int)A(1); (void)t; if (!w) return 0; switch (i) { case -4: return w->proc; case -6: return w->inst; case -8: return w->par >= 0 ? HW(w->par) : w->own >= 0 ? HW(w->own) : 0; case -12: return w->id; case -16: return w->style | (w->vis ? 0x10000000u : 0); case -20: return w->ex; case -21: return w->ud; } if (w->ctl == C_DIALOG && i == 0) return w->dlgres; return i >= 0 && i < 64 ? w->extra[i / 8] : 0; }
F(SetWLP) { Wn *w = wp(g, A(0)); int i = (int)A(1); u64 v = A(2), o = w_GetWLP(g, t); if (!w) return 0; switch (i) { case -4: w->proc = v; if (!o) o = g_thunk(g, "<control>", g_sym(user_syms, "DefWindowProcA")); break; case -12: w->id = v; break; case -16: w->style = (u32)v; break; case -20: w->ex = (u32)v; break; case -21: w->ud = v; break; default: if (w->ctl == C_DIALOG && i == 0) w->dlgres = v; else if (i >= 0 && i < 64) w->extra[i / 8] = v; } return o; }
F(GetClassLP) { Wn *w = wp(g, A(0)); int i = (int)A(1); (void)t; if (!w || w->cls < 0) return 0; Cls *c = &U->cls[w->cls]; return i == -10 ? c->bg : i == -24 ? c->proc : i == -26 ? c->style : 0; }
F(SetClassLP) { Wn *w = wp(g, A(0)); u64 o = w_GetClassLP(g, t); if (w && w->cls >= 0 && (int)A(1) == -10) U->cls[w->cls].bg = A(2); return o; }
F(CallWindowProc) { u64 a[4] = {A(1), A(2), A(3), A(4)}; HFn d = g_sym(user_syms, "DefWindowProcA"); u64 i = (A(0) - THUNK_BASE) / 16; if (!A(0) || (i < (u64)g->nfn && g->fn[i] == d)) { int k = wi(g, a[0]); return k >= 0 && U->w[k].ctl ? ctl_proc(g, t, k, (u32)a[1], a[2], a[3]) : defproc(g, t, a[0], (u32)a[1], a[2], a[3]); } return g_call(g, t, A(0), a, 4, 0, 0); }
F(GetParent) { Wn *w = wp(g, A(0)); (void)t; return !w ? 0 : w->par >= 0 ? HW(w->par) : w->own >= 0 ? HW(w->own) : 0; }
F(IsWindow) { (void)t; return wi(g, A(0)) >= 0; }
F(IsVisible) { int i = wi(g, A(0)); (void)t; return i >= 0 && shown(g, i); }
F(EnableWindow) { Wn *w = wp(g, A(0)); (void)t; if (!w) return 0; int o = w->off; w->off = !(u32)A(1); inval(g, wi(g, A(0))); return (u64)o; }
F(IsEnabled) { Wn *w = wp(g, A(0)); (void)t; return w && !w->off; }
F(SetFocus) { int i = wi(g, A(0)); ui(g); int o = U->focus, f = U->npend; if (i == o) return o < 0 ? 0 : HW(o); U->focus = i; if (o >= 0) { add(g, HW(o), 8, A(0), 0); inval(g, o); } if (i >= 0) { add(g, HW(i), 7, o < 0 ? 0 : HW(o), 0); inval(g, i); } return seq(g, t, f, o < 0 ? 0 : HW(o)); }
F(GetFocus) { ui(g); (void)t; return U->focus < 0 ? 0 : HW(U->focus); }
F(GetActive) { ui(g); (void)t; int i = U->focus; while (i >= 0 && U->w[i].par >= 0) i = U->w[i].par; return i < 0 ? 0 : HW(i); }
F(SetCapture) { ui(g); (void)t; U->cap = wi(g, A(0)); return 0; }
F(ReleaseCapture) { ui(g); (void)t; U->cap = -1; return 1; }
F(GetCapture) { ui(g); (void)t; return U->cap < 0 ? 0 : HW(U->cap); }
F(FindWindow) { char c[48], n[64]; ui(g); gs_(g, t, A(0) > 65535 ? A(0) : 0, c, 48, isW(g, t)); gs_(g, t, A(1), n, 64, isW(g, t)); for (int i = 0; i < NW; i++) if (U->w[i].used && U->w[i].par < 0 && (!c[0] || (U->w[i].cls >= 0 && sieq(U->cls[U->w[i].cls].name, c))) && (!n[0] || !scmp(txt(&U->w[i]), n))) return HW(i); return 0; }
F(GetClassName) { Wn *w = wp(g, A(0)); if (!w) return 0; const char *s = w->cls >= 0 ? U->cls[w->cls].name : cn[w->ctl]; if (isW(g, t)) g_putw(t, A(1), s, (int)A(2)); else g_puts(t, A(1), s); return (u64)slen(s); }
F(MapPoints) { int a = wi(g, A(0)), b = wi(g, A(1)), x = 0, y = 0, p = 0, q = 0, z; if (a >= 0) org(g, a, &x, &y, &z); if (b >= 0) org(g, b, &p, &q, &z); if (a < 0 && b >= 0) { p += 8; q += 31; } if (b < 0 && a >= 0) { x += 8; y += 31; } for (u64 i = 0; i < (u32)A(3); i++) { STO(A(2) + i * 8, LD(A(2) + i * 8, 4) + (u32)(x - p), 4); STO(A(2) + i * 8 + 4, LD(A(2) + i * 8 + 4, 4) + (u32)(y - q), 4); } return 1; }
static u64 c2s(Guest *g, Thr *t, int s) { int i = wi(g, A(0)), x, y, z; if (i < 0) return 0; org(g, i, &x, &y, &z); x += 8; y += 31; STO(A(1), LD(A(1), 4) + (u32)(s * x), 4); STO(A(1) + 4, LD(A(1) + 4, 4) + (u32)(s * y), 4); return 1; }
F(ClientToScreen) { return c2s(g, t, 1); }
F(ScreenToClient) { return c2s(g, t, -1); }
F(GetCursorPos) { ui(g); STO(A(0), U->mx + 8, 4); STO(A(0) + 4, U->my + 31, 4); return 1; }

/* ---------------------------------------------------------------- the message loop */
static int vk2k(int v) { return v == 0x25 ? K_LEFT : v == 0x26 ? K_UP : v == 0x27 ? K_RIGHT : v == 0x28 ? K_DOWN : v == 13 ? '\n' : v == 0x2E ? K_DEL : v >= 'A' && v <= 'Z' ? v + 32 : v; }
static int k2vk(int k, int *ch) {
    *ch = 0;
    if (k >= K_CTRL && k < K_CTRL + 128) { *ch = k & 31; k -= K_CTRL; return k >= 'a' && k <= 'z' ? k - 32 : k; }
    switch (k) { case K_LEFT: return 0x25; case K_UP: return 0x26; case K_RIGHT: return 0x27; case K_DOWN: return 0x28; case K_DEL: return 0x2E; case '\n': *ch = 13; return 13; case 127: case 8: *ch = 8; return 8; case 9: *ch = 9; return 9; case 27: *ch = 27; return 27; }
    if (k > 0xFF) return 0;
    *ch = k;
    if (k >= 'a' && k <= 'z') return k - 32;
    if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9') || k == ' ') return k;
    static const char s[] = ";=,-./`[\\]'", u[] = ":+<_>?~{|}\"";
    static const u8 v[] = {0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xC0, 0xDB, 0xDC, 0xDD, 0xDE};
    for (int i = 0; s[i]; i++) if (s[i] == k || u[i] == k) return v[i];
    static const char d[] = ")!@#$%^&*(";
    for (int i = 0; d[i]; i++) if (d[i] == k) return '0' + i;
    return 0;
}
static int hitw(Guest *g, int i, int *x, int *y) {
    for (;;) {
        int f = -1;
        for (int k = NW - 1; k >= 0; k--) { Wn *c = &U->w[k]; if (c->used && c->par == i && c->vis && !(c->ctl == C_STATIC && !(c->style & 0x100)) && !(c->ctl == C_BUTTON && (c->style & 15) == 7) && *x >= c->x && *y >= c->y && *x < c->x + c->w && *y < c->y + c->h) { f = k; break; } }
        if (f < 0) return i;
        *x -= U->w[f].x; *y -= U->w[f].y;
        i = f;
    }
}
static int modal(Guest *g) { return U->ndst ? U->dst[U->ndst - 1].w : -1; }
static void pump(Guest *g) {
    GEv e;
    for (int i = 0; i < NW; i++) {
        Wn *w = &U->w[i];
        if (!w->used || !w->gw) continue;
        while (U->qn < 100 && gw_event(g, w->gw, &e)) {
            if (e.type == 6) { w->w = e.x; w->h = e.y; w->erase = 1; inval(g, i); post(g, HW(i), 5, 0, (u64)e.x | (u64)e.y << 16); continue; }
            if (modal(g) >= 0 && modal(g) != i) continue;
            if (e.type == 5) { post(g, HW(i), 0x10, 0, 0); continue; }
            if (e.type == 1) {
                int ch, vk = k2vk(e.k, &ch), f = U->focus >= 0 && U->w[U->focus].used ? U->focus : i;
                if (!vk && !ch) continue;
                post(g, HW(f), 0x100, (u64)vk, 1 | (u64)ch << 16 | (U->vkd[vk & 255] ? 1u << 30 : 0));
                U->vkd[vk & 255] = HW(f); U->vkk[vk & 255] = e.k;
                continue;
            }
            int x = e.x, y = e.y, top = i, t2 = hitw(g, i, &x, &y);
            U->mx = e.x; U->my = e.y;
            if (U->cap >= 0) { int ox, oy; org(g, U->cap, &ox, &oy, &top); t2 = U->cap; x = e.x - ox; y = e.y - oy; }
            if (U->w[t2].off) continue;
            u64 lp = (u64)(x & 0xFFFF) | (u64)(y & 0xFFFF) << 16;
            u32 m = e.type == 2 ? 0x201 : e.type == 3 ? 0x202 : 0x200;
            if (m == 0x201) { u32 n = ticks; if (n - U->ldown < 45 && U->lx - x < 5 && x - U->lx < 5 && U->ly - y < 5 && y - U->ly < 5 && (U->w[t2].ctl || (U->w[t2].cls >= 0 && U->cls[U->w[t2].cls].style & 8))) { m = 0x203; U->ldown = 0; } else U->ldown = n; U->lx = x; U->ly = y; }
            post(g, HW(t2), m, m == 0x202 || (m == 0x200 && !e.k) ? 0 : 1, lp);
        }
    }
    for (int v = 0; v < 256; v++) if (U->vkd[v] && !gw_key(U->vkk[v])) { post(g, U->vkd[v], 0x101, (u64)v, 0xC0000001); U->vkd[v] = 0; }
}
static int next(Guest *g, Mg *m, int rm) {
    ui(g);
    pump(g);
    if (U->qn) { *m = U->q[0]; if (rm) memmove(U->q, U->q + 1, --U->qn * sizeof(Mg)); return 1; }
    if (U->quit) { *m = (Mg){0, (u64)U->qcode, 0, 0x12, 0, 0}; if (rm) U->quit = 0; return 1; }
    for (int i = 0; i < NW; i++) {
        Wn *w = &U->w[i];
        if (!w->used || !w->inval || !shown(g, i)) continue;
        if (w->ctl && !w->proc) continue;                             /* controls paint after their parents, below */
        *m = (Mg){HW(i), 0, 0, 15, 0, 0};
        return 1;
    }
    for (int i = 0; i < NW; i++) if (U->w[i].used && U->w[i].inval && shown(g, i)) { *m = (Mg){HW(i), 0, 0, 15, 0, 0}; return 1; }
    u64 n = g_ms();
    for (int i = 0; i < 32; i++) if (U->tm[i].per && n >= U->tm[i].next) { if (rm) U->tm[i].next = n + U->tm[i].per; *m = (Mg){U->tm[i].h, U->tm[i].id, U->tm[i].fn, 0x113, 0, 0}; return 1; }
    return 0;
}
static void putmsg(Thr *t, u64 a, Mg *m) { STO(a, m->h, 8); STO(a + 8, m->m, 8); STO(a + 16, m->wp, 8); STO(a + 24, m->lp, 8); STO(a + 32, (u32)g_ms(), 4); STO(a + 36, m->x, 4); STO(a + 40, m->y, 4); }
F(GetMessage) { Mg m; if (!next(g, &m, 1)) { gw_flush(g); return block(t); } putmsg(t, A(0), &m); return m.m != 0x12; }
F(PeekMessage) { Mg m; if (!next(g, &m, A(4) & 1)) { gw_flush(g); if (!t->b0) return block(t); return 0; } putmsg(t, A(0), &m); return 1; }
F(TranslateMessage) { u64 a = A(0), lp = LD(a + 24, 8); (void)g; if (LD(a + 8, 4) != 0x100) return 0; u32 c = (u32)(lp >> 16 & 255); if (!c || U->qn >= 128) return 0; memmove(U->q + 1, U->q, U->qn++ * sizeof(Mg)); U->q[0] = (Mg){LD(a, 8), c, lp, 0x102, U->mx, U->my}; return 1; }
static u64 deliver(Guest *g, Thr *t, Mg *m) {
    if (m->m == 0x113 && m->lp) { u64 a[4] = {m->h, 0x113, m->wp, g_ms()}; return g_call(g, t, m->lp, a, 4, 0, 0); }
    int i = wi(g, m->h);
    if (i < 0) return 0;
    if ((m->m == 0x201) && U->w[i].ctl && U->focus != i && (U->w[i].ctl != C_STATIC)) { int o = U->focus; U->focus = i; if (o >= 0) inval(g, o); inval(g, i); }
    return send(g, t, m->h, m->m, m->wp, m->lp);
}
F(DispatchMessage) { u64 a = A(0); Mg m = {LD(a, 8), LD(a + 16, 8), LD(a + 24, 8), (u32)LD(a + 8, 4), 0, 0}; ui(g); return deliver(g, t, &m); }
F(PostMessage) { ui(g); (void)t; post(g, A(0), (u32)A(1), A(2), A(3)); return 1; }
F(PostQuit) { ui(g); (void)t; U->quit = 1; U->qcode = (int)A(0); return 0; }
static u64 sendw(Guest *g, Thr *t, u64 h, u32 m, u64 w, u64 l, int wide) { Wn *x = wp(g, h); if (!x) return 0; if (x->ctl && !x->proc) x->wide = wide; if (!x->ctl || x->proc) { if (m == 0xD) return gettext(g, t, x, l, (int)w, wide); if (m == 0xE) return (u64)slen(txt(x)); } return send(g, t, h, m, w, l); }
F(SendMessage) { return sendw(g, t, A(0), (u32)A(1), A(2), A(3), isW(g, t)); }
F(SendDlgItem) { int i = dlgitem(g, A(0), (int)A(1)); return i < 0 ? 0 : sendw(g, t, HW(i), (u32)A(2), A(3), A(4), isW(g, t)); }
F(SetTimer) { ui(g); (void)t; u64 id = A(1), h = A(0); int f = -1; for (int i = 0; i < 32; i++) { if (U->tm[i].per && U->tm[i].h == h && U->tm[i].id == id && (h || id)) { f = i; break; } if (!U->tm[i].per && f < 0) f = i; } if (f < 0) return 0; if (!h) id = (u64)f + 1; u32 p = (u32)A(2); if (p < 10) p = 10; U->tm[f] = (Tm){h, id, A(3), g_ms() + p, p}; return id ? id : 1; }
F(KillTimer) { ui(g); (void)t; for (int i = 0; i < 32; i++) if (U->tm[i].per && U->tm[i].h == A(0) && U->tm[i].id == A(1)) { U->tm[i].per = 0; return 1; } return 0; }
F(WaitMessage) { Mg m; if (!next(g, &m, 0)) return block(t); return 1; }
F(MsgWait) { Mg m; if (next(g, &m, 0)) return (u32)A(0); if ((u32)A(3) != 0xFFFFFFFF && waited(t, (u32)A(3))) { t->act = ACT_RET; return 258; } return block(t); }
F(KeyState) { int v = (int)A(0); UN; if (v == 1) return 0; return gw_key(vk2k(v)) || (v >= 'A' && v <= 'Z' && gw_key(v)) ? 0xFFFF8000u : 0; }
F(MsgBox) {
    static const char *const l[6][3] = {{"OK"}, {"OK", "Cancel"}, {"Abort", "Retry", "Ignore"}, {"Yes", "No", "Cancel"}, {"Yes", "No"}, {"Retry", "Cancel"}};
    static const u8 id[6][3] = {{1}, {1, 2}, {3, 4, 5}, {6, 7, 2}, {6, 7}, {4, 2}}, nb[6] = {1, 2, 3, 3, 2, 2};
    char m[400], c[64];
    int k = (int)A(3) & 15, w = isW(g, t);
    if (k > 5) k = 0;
    gs_(g, t, A(1), m, 400, w); gs_(g, t, A(2), c, 64, w);
    int r = gw_msgbox(g, t, c[0] ? c : "Error", m, l[k], nb[k]);
    return r < 0 ? block(t) : id[k][r];
}

/* ---------------------------------------------------------------- built-in behaviour */
static void erase(Guest *g, int i) {
    Wn *w = &U->w[i];
    int none = 0;
    u32 c = w->ctl == C_DIALOG ? 0xF0F0F0 : w->cls >= 0 ? (u32)brushcol(g, U->cls[w->cls].bg, &none) : 0xF0F0F0;
    if (none) return;
    Dc d = {.used = 1, .wn = i, .bmp = -1};
    GfxTarget sv; int ox, oy;
    if (!begin(g, &d, &sv, &ox, &oy)) return;
    rect(ox, oy, w->w, w->h, c);
    end(g, &d, &sv);
}
static u64 notify(Guest *g, Thr *t, int i, int code) { Wn *w = &U->w[i]; return w->par < 0 ? 0 : send(g, t, HW(w->par), 0x111, (w->id & 0xFFFF) | (u64)code << 16, HW(i)); }
static u32 parbg(Guest *g, int i) { int n, p = U->w[i].par; if (p < 0) return 0xF0F0F0; if (U->w[p].ctl == C_DIALOG || U->w[p].cls < 0) return 0xF0F0F0; u32 c = (u32)brushcol(g, U->cls[U->w[p].cls].bg, &n); return n ? 0xF0F0F0 : c; }
static void amp(const char *s, char *o, int n) { int k = 0; for (; *s && k < n - 1; s++) { if (*s == '&' && s[1] && s[1] != '&') continue; if (*s == '&' && s[1] == '&') s++; o[k++] = *s; } o[k] = 0; }
static void ctl_paint(Guest *g, int i) {
    Wn *w = &U->w[i];
    Dc d = {.used = 1, .wn = i, .bmp = -1};
    GfxTarget sv; int ox, oy, bold, sc = fsc(g, w->font, &bold), th = 16 * sc, cw = 8 * sc;
    char b[256];
    w->inval = 0;
    if (!begin(g, &d, &sv, &ox, &oy)) return;
    u32 bg = parbg(g, i), fg = w->off ? 0x909090 : 0x111111;
    int x = ox, y = oy, foc = U->focus == i;
    if (w->ctl == C_BUTTON) {
        int ty = (int)w->style & 15;
        amp(txt(w), b, 256);
        if (ty <= 1 || ty == 11) {
            rect(x, y, w->w, w->h, bg);
            rrect(x, y, w->w, w->h, 5, foc || ty == 1 ? accent() : 0xADADAD);
            rrect(x + 1, y + 1, w->w - 2, w->h - 2, 4, w->down ? 0xD5CCC4 : 0xFDFBF9);
            dtext(x + (w->w - slen(b) * cw) / 2, y + (w->h - th) / 2, b, fg, sc, bold);
        } else if (ty == 7) {
            frame(x, y + 8, w->w, w->h - 8, 0xC8C8C8);
            rect(x + 8, y, slen(b) * cw + 6, th, bg);
            dtext(x + 11, y, b, fg, sc, bold);
        } else {
            int cy = y + w->h / 2;
            rect(x, y, w->w, w->h, bg);
            if (ty == 4 || ty == 9) { circ(x + 8, cy, 7, 0x777777, 255); circ(x + 8, cy, 6, 0xFFFFFF, 255); if (w->chk) circ(x + 8, cy, 4, accent(), 255); }
            else { rect(x + 1, cy - 7, 14, 14, w->chk ? accent() : 0x777777); if (!w->chk) rect(x + 2, cy - 6, 12, 12, 0xFFFFFF); else { line(x + 4, cy, x + 7, cy + 3, 0xFFFFFF); line(x + 4, cy + 1, x + 7, cy + 4, 0xFFFFFF); line(x + 7, cy + 3, x + 12, cy - 3, 0xFFFFFF); line(x + 7, cy + 4, x + 12, cy - 2, 0xFFFFFF); } }
            dtext(x + 21, cy - th / 2, b, fg, sc, bold);
        }
    } else if (w->ctl == C_STATIC) {
        rect(x, y, w->w, w->h, bg);
        if ((w->style & 31) == 0x10) rect(x, y + 1, w->w, 1, 0xB0B0B0);
        else {
            char s[1024];
            amp(txt(w), s, 1024);
            int al = (int)w->style & 3, cols = w->w / cw, ty = y;
            if (w->style & 0x200) ty = y + (w->h - th) / 2;
            for (char *p = s; *p && ty < y + w->h; ty += th) {
                int n = 0, sp = 0;
                while (p[n] && p[n] != '\n' && (n < cols || (w->style & 31) == 0xC)) { if (p[n] == ' ') sp = n; n++; }
                if (p[n] && p[n] != '\n' && sp) n = sp;
                if (!n && *p != '\n') n = 1;
                char k = p[n];
                p[n] = 0;
                if (n && p[n - 1] == '\r') p[n - 1] = 0;
                dtext(al == 1 ? x + (w->w - slen(p) * cw) / 2 : al == 2 ? x + w->w - slen(p) * cw : x, ty, p, fg, sc, bold);
                p[n] = k; p += n;
                if (*p == ' ' || *p == '\n') p++;
            }
        }
    } else if (w->ctl == C_EDIT) {
        const char *s = txt(w);
        int ml = w->style & 4, pad = w->ex & 0x200 || w->style & 0x800000 ? 4 : 2, cols = (w->w - pad * 2) / cw, rows = (w->h - pad * 2) / th, ln = 0, cl = 0, cc = 0;
        rect(x, y, w->w, w->h, w->style & 0x800 || w->off ? 0xF4F4F4 : 0xFFFFFF);
        if (pad == 4) frame(x, y, w->w, w->h, foc ? accent() : 0xABADB3);
        if (cols < 1) cols = 1;
        if (!ml) {
            int n = slen(s), st = w->sel > cols - 1 ? w->sel - cols + 1 : 0, tx = x + pad;
            if ((w->style & 3) == 2 && n < cols) tx = x + w->w - pad - n * cw; else if ((w->style & 3) == 1 && n < cols) tx = x + (w->w - n * cw) / 2;
            for (int k = 0; k < cols && s[st + k]; k++) { b[k] = w->style & 0x20 ? '*' : s[st + k]; b[k + 1] = 0; if (k > 250) break; }
            if (!s[st]) b[0] = 0;
            dtext(tx, y + (w->h - th) / 2, b, fg, sc, bold);
            if (foc) rect(tx + (w->sel - st) * cw, y + (w->h - th) / 2, 1 + sc, th, accent());
        } else {
            for (int k = 0, c = 0;; k++) { if (k == w->sel) { cl = ln; cc = c; } if (!s[k]) break; if (s[k] == '\n') { ln++; c = 0; } else if (s[k] != '\r' && ++c >= cols) { ln++; c = 0; } }
            if (cl < w->top) w->top = cl;
            if (rows > 0 && cl >= w->top + rows) w->top = cl - rows + 1;
            ln = 0;
            for (int k = 0, c = 0; s[k]; k++) { if (s[k] == '\n') { ln++; c = 0; continue; } if (s[k] == '\r') continue; if (ln >= w->top && ln < w->top + rows) { b[0] = s[k]; b[1] = 0; dtext(x + pad + c * cw, y + pad + (ln - w->top) * th, b, fg, sc, bold); } if (++c >= cols) { ln++; c = 0; } }
            if (foc) rect(x + pad + cc * cw, y + pad + (cl - w->top) * th, 1 + sc, th, accent());
        }
    } else if (w->ctl == C_LIST) {
        int rows = (w->h - 4) / 18;
        rect(x, y, w->w, w->h, 0xFFFFFF); frame(x, y, w->w, w->h, 0xABADB3);
        for (int k = 0; k < rows && w->top + k < w->nit; k++) { int on = w->top + k == w->sel; if (on) rect(x + 1, y + 2 + k * 18, w->w - 2, 18, accent()); textn(x + 5, y + 3 + k * 18, w->item[w->top + k], (w->w - 10) / 8, on ? 0xFFFFFF : fg); }
        if (w->nit > rows && rows > 0) { int bh = (w->h - 4) * rows / w->nit; rrect(x + w->w - 6, y + 2 + (w->h - 4) * w->top / w->nit, 4, bh < 8 ? 8 : bh, 2, 0xB8B0A8); }
    } else if (w->ctl == C_COMBO) {
        rect(x, y, w->w, 24, 0xFFFFFF); frame(x, y, w->w, 24, foc ? accent() : 0xABADB3);
        if (w->sel >= 0 && w->sel < w->nit) textn(x + 6, y + 4, w->item[w->sel], (w->w - 26) / 8, fg);
        text(x + w->w - 15, y + 4, "v", 0x666666);
    }
    end(g, &d, &sv);
}
static void ins(Wn *w, char c) { const char *s = txt(w); int n = slen(s); if (n > 30000) return; char *b = kmalloc((u32)n + 2); if (!b) return; memcpy(b, s, w->sel); b[w->sel] = c; memcpy(b + w->sel + 1, s + w->sel, n - w->sel + 1); kfree(w->text); w->text = b; w->sel++; }
static void del_(Wn *w) { if (w->text && w->text[w->sel]) memmove(w->text + w->sel, w->text + w->sel + 1, slen(w->text + w->sel)); }
static u64 ctl_proc(Guest *g, Thr *t, int i, u32 m, u64 w, u64 l) {
    Wn *c = &U->w[i];
    int x = (i16)l, y = (i16)(l >> 16);
    char b[2048];
    if (c->ctl == C_DIALOG) return defproc(g, t, HW(i), m, w, l);
    switch (m) {
    case 15: ctl_paint(g, i); return 0;
    case 0xC: gs_(g, t, l, b, 2048, c->wide); settext(c, b); inval(g, i); return 1;
    case 0xD: return gettext(g, t, c, l, (int)w, c->wide);
    case 0xE: return (u64)slen(txt(c));
    case 0x30: c->font = w; inval(g, i); return 0;
    case 0x31: return c->font;
    case 7: case 8: inval(g, i); return 0;
    }
    if (c->ctl == C_BUTTON) {
        int ty = (int)c->style & 15, click = 0;
        if (m == 0x201 || m == 0x203) { c->down = 1; U->cap = i; inval(g, i); }
        else if (m == 0x202 && c->down) { c->down = 0; U->cap = -1; inval(g, i); click = x >= 0 && y >= 0 && x < c->w && y < c->h; }
        else if (m == 0x100 && (w == 13 || w == ' ')) click = 1;
        else if (m == 0xF5) click = 1;                                /* BM_CLICK */
        else if (m == 0xF0) return (u64)c->chk;
        else if (m == 0xF1) { c->chk = (int)w; inval(g, i); }
        if (click) {
            if (ty == 3) c->chk = !c->chk;
            if (ty == 6) c->chk = (c->chk + 1) % 3;
            if (ty == 9) { int a = i, z = i; while (a > 0 && !(U->w[a].style & 0x20000)) { a--; if (!U->w[a].used || U->w[a].par != c->par) { a++; break; } } while (z + 1 < NW && U->w[z + 1].used && U->w[z + 1].par == c->par && !(U->w[z + 1].style & 0x20000)) z++; for (int k = a; k <= z; k++) if (U->w[k].ctl == C_BUTTON && (U->w[k].style & 15) == 9) { U->w[k].chk = k == i; inval(g, k); } }
            inval(g, i);
            return notify(g, t, i, 0);
        }
    } else if (c->ctl == C_EDIT) {
        int ro = c->style & 0x800, n = slen(txt(c));
        switch (m) {
        case 0x201: { int bd, cw = 8 * fsc(g, c->font, &bd), th = cw * 2, cols = (c->w - 8) / cw, ln = 0, co = 0, wl = c->top + (y - 4) / th, wc = (x - 4 + cw / 2) / cw, k = 0; const char *s = txt(c); if (!(c->style & 4)) { int st = c->sel > cols - 1 ? c->sel - cols + 1 : 0; k = st + wc; if (k > n) k = n; } else for (; s[k]; k++) { if (ln == wl && co >= wc) break; if (s[k] == '\n') { if (ln == wl) break; ln++; co = 0; } else if (s[k] != '\r' && ++co >= cols) { ln++; co = 0; } } c->sel = k < 0 ? 0 : k; inval(g, i); return 0; }
        case 0x102:
            if (ro) return 0;
            if (w == 8) { if (!c->sel) return 0; c->sel--; del_(c); if (c->sel && c->text[c->sel - 1] == '\r') { c->sel--; del_(c); } }
            else if (w == 13) { if (!(c->style & 4)) return 0; ins(c, '\r'); ins(c, '\n'); }
            else if (w < 32) return 0;
            else if (c->style & 0x2000 && (w < '0' || w > '9')) return 0;
            else ins(c, (char)w);
            inval(g, i);
            return notify(g, t, i, 0x300);
        case 0x100: {
            const char *s = txt(c);
            if (w == 0x25 && c->sel) c->sel--; else if (w == 0x27 && c->sel < n) c->sel++; else if (w == 0x24) c->sel = 0; else if (w == 0x23) c->sel = n;
            else if (w == 0x2E && !ro) { del_(c); inval(g, i); return notify(g, t, i, 0x300); }
            else if ((w == 0x26 || w == 0x28) && c->style & 4) { int a = c->sel, co; while (a && s[a - 1] != '\n') a--; co = c->sel - a; if (w == 0x26) { if (!a) return 0; int p = a - 1; while (p && s[p - 1] != '\n') p--; c->sel = p + co < a - 1 ? p + co : a - 1; } else { int e = c->sel; while (s[e] && s[e] != '\n') e++; if (!s[e]) return 0; e++; int k = 0; while (k < co && s[e + k] && s[e + k] != '\n' && s[e + k] != '\r') k++; c->sel = e + k; } }
            inval(g, i);
            return 0;
        }
        case 0xB1: c->sel = (i32)l < 0 || (i32)l > n ? n : (int)l; inval(g, i); return 0;
        case 0xB0: if (w) STO(w, c->sel, 4); if (l) STO(l, c->sel, 4); return (u64)c->sel | (u64)c->sel << 16;
        case 0xBA: { int k = 1; for (const char *s = txt(c); *s; s++) k += *s == '\n'; return (u64)k; }
        case 0xC2: gs_(g, t, l, b, 2048, c->wide); for (char *s = b; *s; s++) ins(c, *s); inval(g, i); return 0;
        case 0xCF: if (w) c->style |= 0x800; else c->style &= ~0x800u; inval(g, i); return 1;
        case 0xC5: return 0;
        case 0x87: return 0x89;
        }
    } else if (c->ctl == C_LIST || c->ctl == C_COMBO) {
        int cb = c->ctl == C_COMBO;
        if (cb) { static const u16 cm[][2] = {{0x143, 0x180}, {0x14B, 0x184}, {0x14E, 0x186}, {0x147, 0x188}, {0x146, 0x18B}, {0x148, 0x189}, {0x149, 0x18A}, {0x150, 0x199}, {0x151, 0x19A}, {0x144, 0x182}}; for (int k = 0; k < 10; k++) if (cm[k][0] == m) { m = cm[k][1]; break; } }
        switch (m) {
        case 0x180: case 0x181: if (c->nit >= 128) return ~0ull; gs_(g, t, l, b, 2048, c->wide); { char *s = kmalloc((u32)slen(b) + 1); if (!s) return ~0ull; memcpy(s, b, slen(b) + 1); int at = m == 0x181 && (i32)w >= 0 && (int)w < c->nit ? (int)w : c->nit; for (int k = c->nit; k > at; k--) { c->item[k] = c->item[k - 1]; c->itemd[k] = c->itemd[k - 1]; } c->item[at] = s; c->itemd[at] = 0; c->nit++; inval(g, i); return (u64)at; }
        case 0x182: if ((int)w < 0 || (int)w >= c->nit) return ~0ull; kfree(c->item[w]); for (int k = (int)w; k < c->nit - 1; k++) { c->item[k] = c->item[k + 1]; c->itemd[k] = c->itemd[k + 1]; } c->nit--; if (c->sel >= c->nit) c->sel = -1; inval(g, i); return (u64)c->nit;
        case 0x184: for (int k = 0; k < c->nit; k++) kfree(c->item[k]); c->nit = 0; c->sel = -1; c->top = 0; inval(g, i); return 0;
        case 0x186: c->sel = (int)w < c->nit ? (int)w : -1; inval(g, i); return (u64)(i64)c->sel;
        case 0x188: return (u64)(i64)c->sel;
        case 0x18B: return (u64)c->nit;
        case 0x18A: return (int)w >= 0 && (int)w < c->nit ? (u64)slen(c->item[w]) : ~0ull;
        case 0x189: if ((int)w < 0 || (int)w >= c->nit) return ~0ull; if (c->wide) g_putw(t, l, c->item[w], 2048); else g_puts(t, l, c->item[w]); return (u64)slen(c->item[w]);
        case 0x199: return (int)w >= 0 && (int)w < c->nit ? c->itemd[w] : ~0ull;
        case 0x19A: if ((int)w >= 0 && (int)w < c->nit) c->itemd[w] = l; return 1;
        case 0x201: if (cb) { if (c->nit) c->sel = (c->sel + 1) % c->nit; } else { int k = c->top + (y - 2) / 18; if (k < 0 || k >= c->nit) return 0; c->sel = k; } inval(g, i); return notify(g, t, i, 1);
        case 0x203: return cb ? 0 : notify(g, t, i, 2);
        case 0x100: { int o = c->sel; if (w == 0x26 && c->sel > 0) c->sel--; if (w == 0x28 && c->sel < c->nit - 1) c->sel++; int r = (c->h - 4) / 18; if (!cb && r > 0) { if (c->sel < c->top) c->top = c->sel < 0 ? 0 : c->sel; if (c->sel >= c->top + r) c->top = c->sel - r + 1; } inval(g, i); return o != c->sel ? notify(g, t, i, 1) : 0; }
        }
    } else if (c->ctl == C_STATIC && m == 0x201 && c->style & 0x100) return notify(g, t, i, 0);
    return 0;
}
static u64 dlg_r(Guest *g, Thr *t, u64 r, u64 *cx) {
    int i = wi(g, cx[0]);
    u32 m = (u32)cx[1];
    if (i < 0) return 0;
    if (m == 0x110) return 1;
    if ((u32)r) return U->w[i].dlgres;
    if (m == 0x10) return send(g, t, cx[0], 0x111, 2, 0);
    if (m == 15) { if (U->w[i].inval) erase(g, i); U->w[i].inval = 0; }
    return 0;
}
static u64 dlg_k(Guest *g, Thr *t, u64 r, u64 *cx) { u64 v = dlg_r(g, t, r, cx); if (cx[3] == AGAIN) back(t); return v; }
static u64 defproc(Guest *g, Thr *t, u64 h, u32 m, u64 w, u64 l) {
    int i = wi(g, h);
    if (i < 0) return 0;
    Wn *v = &U->w[i];
    if (v->ctl && v->ctl != C_DIALOG) return ctl_proc(g, t, i, m, w, l);
    if (v->ctl == C_DIALOG && v->dlgp && t->cs[7] != h) { u64 a[4] = {h, m, w, l}, cx[4] = {h, m, 0, 0}; if (m == 15 && v->inval) { erase(g, i); v->erase = 0; } v->dlgres = 0; return g_call(g, t, v->dlgp, a, 4, dlg_k, cx); }
    switch (m) {
    case 0x81: return 1;
    case 0x10: { int f = U->npend; add(g, h, 2, 0, 0); kids(g, i, 2); add(g, h, 0x82, 0, 0); add(g, h, M_FREE, 0, 0); return seq(g, t, f, 0); }
    case 15: if (v->inval) erase(g, i); v->inval = 0; return 0;
    case 0x14: erase(g, i); return 1;
    case 0xC: { char b[512]; gs_(g, t, l, b, 512, v->wide); settext(v, b); if (v->gw) gw_title(g, v->gw, b); return 1; }
    case 0xD: return gettext(g, t, v, l, (int)w, v->wide);
    case 0xE: return (u64)slen(txt(v));
    case 0x20: return 0;
    case 0x135: case 0x136: case 0x138: return 16;
    case 0x133: case 0x134: return 6;
    }
    return 0;
}
F(DefWindowProc) { ui(g); return defproc(g, t, A(0), (u32)A(1), A(2), A(3)); }

/* ---------------------------------------------------------------- dialogs from resource templates */
static u64 al(u64 p, int n) { return (p + n - 1) & ~(u64)(n - 1); }
static u64 skipsz(Thr *t, u64 p, char *o, int n) { int k = 0; if (LD(p, 2) == 0xFFFF) { if (o) fmt(o, n, "#%d", (int)LD(p + 2, 2)); return p + 4; } for (; LD(p, 2); p += 2) if (o && k < n - 1) o[k++] = (char)LD(p, 2); if (o) o[k] = 0; return p + 2; }
static int mkdlg(Guest *g, Thr *t, u64 p, u64 par, u64 fn, u64 inst) {
    int ex = LD(p, 2) == 1 && LD(p + 2, 2) == 0xFFFF, n;
    u32 st, xs = 0;
    char ti[128], cl[48];
    ui(g);
    if (ex) { st = (u32)LD(p + 12, 4); n = (int)LD(p + 16, 2); p += 18; } else { st = (u32)LD(p, 4); n = (int)LD(p + 8, 2); p += 10; }
    int w = (i16)LD(p + 4, 2) * 2, h = (i16)LD(p + 6, 2) * 2;
    p = skipsz(t, p + 8, 0, 0); p = skipsz(t, p, 0, 0); p = skipsz(t, p, ti, 128);
    if (st & 0x40) { p += ex ? 6 : 2; p = skipsz(t, p, 0, 0); }
    u64 dc = g_dup(g, t, "#32770");
    int d = mkwin(g, t, dc, ti, (st & ~0x40000000u) | 0x10000000, 0, 0, 0, w, h, par, 0, inst, 0);
    if (d < 0) return -1;
    U->w[d].dlgp = fn;
    for (int i = 0; i < n && i < 100; i++) {
        p = al(p, 4);
        u32 s, id;
        int x, y, cw, ch, c = 0;
        if (ex) { xs = (u32)LD(p + 4, 4); s = (u32)LD(p + 8, 4); p += 12; } else { s = (u32)LD(p, 4); xs = (u32)LD(p + 4, 4); p += 8; }
        x = (i16)LD(p, 2) * 2; y = (i16)LD(p + 2, 2) * 2; cw = (i16)LD(p + 4, 2) * 2; ch = (i16)LD(p + 6, 2) * 2;
        if (ex) { id = (u32)LD(p + 8, 4); p += 12; } else { id = (u32)LD(p + 8, 2); p += 10; }
        if (LD(p, 2) == 0xFFFF) c = (int)LD(p + 2, 2);
        p = skipsz(t, p, cl, 48);
        p = skipsz(t, p, ti, 128);
        u32 xb = (u32)LD(p, 2);
        p += 2 + (ex ? xb : xb > 2 ? xb - 2 : 0);
        u64 cn_ = c ? (u64)c : g_dup(g, t, cl);
        int k = mkwin(g, t, cn_, ti, s | 0x40000000, xs, x, y, cw, ch, HW(d), id, inst, 0);
        if (k >= 0 && (U->w[k].ctl == C_EDIT || U->w[k].ctl == C_LIST) && !U->w[d].dlgfocus) U->w[d].dlgfocus = k;
    }
    present(g, d);
    if (U->w[d].dlgfocus) U->focus = U->w[d].dlgfocus;
    return d;
}
static u64 dlgres(Guest *g, Thr *t, u64 n) { if (n > 65535) return 0; u64 p = win_res(g, 5, n, 0); if (!p) werr(g, t, 1813); return p; }
static u64 modeless(Guest *g, Thr *t, u64 tp, u64 par, u64 fn, u64 lp) { if (!tp) return 0; int d = mkdlg(g, t, tp, par, fn, WS->base), f = U ? U->npend : 0; if (d < 0) return 0; add(g, HW(d), 0x110, U->w[d].dlgfocus ? HW(U->w[d].dlgfocus) : 0, lp); return seq(g, t, f, HW(d)); }
F(CreateDialogParam) { return modeless(g, t, dlgres(g, t, A(1)), A(2), A(3), A(4)); }
F(CreateDialogInd) { return modeless(g, t, A(1), A(2), A(3), A(4)); }
static u64 modal_(Guest *g, Thr *t, u64 tp, u64 par, u64 fn, u64 lp) {
    ui(g);
    u64 rsp = t->c.r[RSP];
    int k = U->ndst - 1;
    if (k < 0 || U->dst[k].rsp != rsp) {
        if (!tp || U->ndst >= 8) return ~0ull;
        int d = mkdlg(g, t, tp, par, fn, WS->base);
        if (d < 0) return ~0ull;
        U->dst[U->ndst].rsp = rsp; U->dst[U->ndst++].w = d;
        u64 a[4] = {HW(d), 0x110, U->w[d].dlgfocus ? HW(U->w[d].dlgfocus) : 0, lp};
        return g_call(g, t, fn, a, 4, g_again, 0);
    }
    int d = U->dst[k].w;
    if (!U->w[d].used) { U->ndst--; return 0; }
    if (U->w[d].ended) { u64 r = U->w[d].itemd[0]; U->ndst--; wfree_(g, d); if (U->focus < 0) U->focus = wi(g, par); return r; }
    Mg m;
    if (!next(g, &m, 1)) { gw_flush(g); return block(t); }
    if (m.m == 0x100 && (m.wp == 13 || m.wp == 27 || m.wp == 9)) {
        if (m.wp == 9) { int f = U->focus; for (int j = 1; j <= NW; j++) { int q = (f + j + NW) % NW; Wn *c = &U->w[q]; if (c->used && c->par == d && c->style & 0x10000 && c->vis && !c->off) { U->focus = q; break; } } if (f >= 0) inval(g, f); if (U->focus >= 0) inval(g, U->focus); t->act = ACT_RETRY; return 0; }
        if (!(m.wp == 13 && U->focus >= 0 && U->w[U->focus].ctl == C_EDIT && U->w[U->focus].style & 0x1000)) { int id = m.wp == 27 ? 2 : 1; if (m.wp == 13) for (int j = 0; j < NW; j++) if (U->w[j].used && U->w[j].par == d && U->w[j].ctl == C_BUTTON && (U->w[j].style & 15) == 1) id = (int)U->w[j].id; m = (Mg){HW(d), (u64)id, 0, 0x111, 0, 0}; }
    } else if (m.m == 0x100 && (m.lp >> 16 & 255)) { memmove(U->q + 1, U->q, U->qn++ * sizeof(Mg)); U->q[0] = (Mg){m.h, m.lp >> 16 & 255, m.lp, 0x102, 0, 0}; }
    if (m.m == 0x12) { post(g, 0, 0x12, m.wp, 0); U->ndst--; return ~0ull; }
    deliver(g, t, &m);
    back(t);
    return 0;
}
F(DialogBoxParam) { u64 k = WS->ui && U->ndst && U->dst[U->ndst - 1].rsp == t->c.r[RSP] ? 1 : dlgres(g, t, A(1)); return modal_(g, t, k, A(2), A(3), A(4)); }
F(DialogBoxInd) { return modal_(g, t, A(1), A(2), A(3), A(4)); }
F(EndDialog) { Wn *w = wp(g, A(0)); (void)t; if (!w) return 0; w->ended = 1; w->itemd[0] = A(1); w->nit = 0; return 1; }
F(IsDialogMessage) { UN; return 0; }

/* ---------------------------------------------------------------- gdi32 */
F(BeginPaint) { int i = wi(g, A(0)); if (i < 0) return 0; u64 h = newdc(g, i, -1), p = A(1); erase(g, i); U->w[i].inval = 0; STO(p, h, 8); STO(p + 8, 0, 4); rct(t, p + 12, 0, 0, U->w[i].w, U->w[i].h); return h; }
F(EndPaint) { Dc *d = dp(g, LD(A(1), 8)); if (d) d->used = 0; gw_flush(g); return 1; }
F(GetDC) { ui(g); (void)t; int i = wi(g, A(0)); return newdc(g, i, -1); }
F(ReleaseDC) { Dc *d = dp(g, A(1)); (void)t; if (d) d->used = 0; gw_flush(g); return 1; }
F(DeleteDC) { Dc *d = dp(g, A(0)); (void)t; if (d) d->used = 0; return 1; }
F(CreateCompatDC) { ui(g); (void)t; Gdi o = {.type = 4, .w = 1, .h = 1}; o.px = kmalloc(4); if (!o.px) return 0; u64 b = newg(g, o), h = newdc(g, -1, (int)((b - 0x20000) / 4)); if (dp(g, h)) dp(g, h)->bmph = b; return h; }
F(CreateCompatBmp) { (void)t; Gdi o = {.type = 4, .w = (int)A(1), .h = (int)A(2)}; if (o.w < 1 || o.h < 1 || o.w > 4096 || o.h > 4096) return 0; o.px = kmalloc((u32)(o.w * o.h * 4)); if (!o.px) return 0; memset32(o.px, 0, o.w * o.h); return newg(g, o); }
F(CreateDIBSection) {
    u64 b = A(1);
    int h = (i32)LD(b + 8, 4);
    Gdi o = {.type = 4, .w = (int)LD(b + 4, 4), .h = h < 0 ? -h : h, .bpp = (int)LD(b + 14, 2), .td = h < 0};
    if (o.w < 1 || o.h < 1 || o.w > 4096 || o.h > 4096 || o.bpp < 8) return 0;
    o.stride = (o.w * o.bpp + 31) / 32 * 4;
    o.px = kmalloc((u32)(o.w * o.h * 4));
    u64 n = (u64)o.stride * o.h, a = sp_find(&g->sp, 0x660000000000ull, n);
    if (!o.px || !sp_map(&g->sp, a, n, P_R | P_W)) return 0;
    memset32(o.px, 0, o.w * o.h);
    o.bits = a;
    if (A(3)) STO(A(3), a, 8);
    return newg(g, o);
}
F(DeleteObject) { Gdi *o = gp(g, A(0)); (void)t; if (o) { kfree(o->px); if (o->bits) sp_unmap(&g->sp, o->bits, (u64)o->stride * o->h); memset(o, 0, sizeof *o); } return 1; }
F(SelectObject) {
    Dc *d = dp(g, A(0));
    u64 h = A(1), old = 0;
    Gdi *o = gp(g, h);
    (void)t;
    if (!d) return 0;
    int ty = o ? o->type : h >= STOCK && h < STOCK + 6 ? 2 : h < STOCK + 9 ? 1 : 3;
    if (ty == 1) { old = d->pen; d->pen = h; } else if (ty == 2) { old = d->brush; d->brush = h; } else if (ty == 3) { old = d->font ? d->font : STOCK + 13; d->font = h; }
    else if (ty == 4) { old = d->bmph; d->bmph = h; d->bmp = (int)((h - 0x20000) / 4); }
    return old;
}
F(GetStockObject) { UN; u64 i = A(0); return STOCK + (i == 18 ? 0 : i == 19 ? 7 : i); }
F(SolidBrush) { (void)t; return newg(g, (Gdi){.type = 2, .col = rgb(A(0))}); }
F(BrushInd) { u64 b = A(0); return newg(g, (Gdi){.type = 2, .col = rgb(LD(b + 4, 4)), .sty = (int)LD(b, 4) == 1}); }
F(CreatePen) { (void)t; return newg(g, (Gdi){.type = 1, .col = rgb(A(2)), .w = (int)A(1), .sty = (int)A(0) & 15}); }
F(ExtCreatePen) { return newg(g, (Gdi){.type = 1, .col = rgb(LD(A(2) + 4, 4)), .w = (int)A(1), .sty = (int)A(0) & 15}); }
static u64 mkfont(Guest *g, int h, int wt) { if (h < 0) h = -h * 4 / 3; return newg(g, (Gdi){.type = 3, .sc = h < 28 ? 1 : (h + 6) / 16, .bold = wt >= 600}); }
F(CreateFont) { (void)t; return mkfont(g, (int)A(0), (int)A(4)); }
F(CreateFontInd) { return mkfont(g, (i32)LD(A(0), 4), (int)LD(A(0) + 16, 4)); }
F(SetTextColor) { Dc *d = dp(g, A(0)); (void)t; if (!d) return 0; u32 o = d->tc; d->tc = rgb(A(1)); return rgb(o); }
F(SetBkColor) { Dc *d = dp(g, A(0)); (void)t; if (!d) return 0; u32 o = d->bc; d->bc = rgb(A(1)); return rgb(o); }
F(SetBkMode) { Dc *d = dp(g, A(0)); (void)t; if (!d) return 0; int o = d->mode; d->mode = (int)A(1); return (u64)o; }
F(SetTextAlign) { Dc *d = dp(g, A(0)); (void)t; if (!d) return 0; int o = d->align; d->align = (int)A(1); return (u64)o; }
F(SetPixel) { Dc *d = dp(g, A(0)); DRAW(d); px((int)A(1) + ox, (int)A(2) + oy, rgb(A(3))); DONE(d); (void)t; return A(3); }
F(GetPixel) { Dc *d = dp(g, A(0)); int w, h, ox, oy; (void)t; u32 *p = d ? surf(g, d, &w, &h, &ox, &oy) : 0; int x = (int)A(1), y = (int)A(2); if (!p) return 0xFFFFFFFF; if (d->bmp >= 0) sync_in(g, &U->g[d->bmp]); x += ox; y += oy; return x < 0 || y < 0 || x >= w || y >= h ? 0xFFFFFFFF : rgb(p[y * w + x]); }
F(MoveTo) { Dc *d = dp(g, A(0)); if (!d) return 0; if (A(3)) { STO(A(3), (u32)d->x, 4); STO(A(3) + 4, (u32)d->y, 4); } d->x = (int)A(1); d->y = (int)A(2); return 1; }
F(LineTo) { Dc *d = dp(g, A(0)); DRAW(d); int wd; u32 c = pencol(g, d->pen, &wd), x = (u32)A(1), y = (u32)A(2); if (wd) tline(d->x + ox, d->y + oy, (int)x + ox, (int)y + oy, c, wd); d->x = (int)x; d->y = (int)y; DONE(d); (void)t; return 1; }
static u64 poly(Guest *g, Thr *t, int close) {
    Dc *d = dp(g, A(0));
    int n = (int)A(2), wd, none, p[256][2], lo = 1 << 30, hi = -(1 << 30);
    if (n > 256) n = 256;
    for (int i = 0; i < n; i++) { p[i][0] = (i32)LD(A(1) + i * 8, 4); p[i][1] = (i32)LD(A(1) + i * 8 + 4, 4); if (p[i][1] < lo) lo = p[i][1]; if (p[i][1] > hi) hi = p[i][1]; }
    DRAW(d);
    u32 b = (u32)brushcol(g, d->brush, &none), c = pencol(g, d->pen, &wd);
    if (close && !none) for (int y = lo; y <= hi && hi - lo < 8192; y++) {
        int xs[64], k = 0;
        for (int i = 0, j = n - 1; i < n; j = i++) { int y0 = p[i][1], y1 = p[j][1]; if ((y0 <= y) != (y1 <= y) && k < 64) xs[k++] = p[i][0] + (y - y0) * (p[j][0] - p[i][0]) / (y1 - y0); }
        for (int i = 1; i < k; i++) for (int j = i; j && xs[j] < xs[j - 1]; j--) { int q = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = q; }
        for (int i = 0; i + 1 < k; i += 2) hline(xs[i] + ox, y + oy, xs[i + 1] - xs[i] + 1, b);
    }
    if (wd) for (int i = 0; i < n - !close; i++) { int j = (i + 1) % n; tline(p[i][0] + ox, p[i][1] + oy, p[j][0] + ox, p[j][1] + oy, c, wd); }
    DONE(d);
    return 1;
}
F(Polygon) { return poly(g, t, 1); }
F(Polyline) { return poly(g, t, 0); }
F(Rectangle) { Dc *d = dp(g, A(0)); DRAW(d); int none, wd, x = (int)A(1) + ox, y = (int)A(2) + oy, r = (int)A(3) + ox, b = (int)A(4) + oy; u32 f = (u32)brushcol(g, d->brush, &none), c = pencol(g, d->pen, &wd); (void)t; if (!none) rect(x, y, r - x, b - y, f); for (int i = 0; i < wd; i++) frame(x + i, y + i, r - x - 2 * i, b - y - 2 * i, c); DONE(d); return 1; }
F(RoundRect) { Dc *d = dp(g, A(0)); DRAW(d); int none, wd, x = (int)A(1) + ox, y = (int)A(2) + oy, r = (int)A(3) + ox, b = (int)A(4) + oy, q = (int)A(5) / 2; u32 f = (u32)brushcol(g, d->brush, &none), c = pencol(g, d->pen, &wd); (void)t; if (q > (r - x) / 2) q = (r - x) / 2; if (q > (b - y) / 2) q = (b - y) / 2; if (wd) rrect(x, y, r - x, b - y, q, c); if (!none) rrect(x + wd, y + wd, r - x - 2 * wd, b - y - 2 * wd, q > wd ? q - wd : 0, f); DONE(d); return 1; }
F(Ellipse) {
    Dc *d = dp(g, A(0));
    DRAW(d);
    int none, wd, x = (int)A(1) + ox, y = (int)A(2) + oy, w = (int)A(3) + ox - x, h = (int)A(4) + oy - y;
    u32 f = (u32)brushcol(g, d->brush, &none), c = pencol(g, d->pen, &wd);
    (void)t;
    for (int k = 0; k < h && w > 0; k++) {
        int v = 2 * k + 1 - h, s = isqrt((int)(16384.0 - 16384.0 * v * v / ((double)h * h))), hw = w * s / 256;
        int ih = h - 2 * wd, iw = w - 2 * wd, vi = v, in = 0;
        if (ih > 0 && iw > 0 && vi > -ih && vi < ih) in = iw * isqrt((int)(16384.0 - 16384.0 * vi * vi / ((double)ih * ih))) / 256;
        int l = x + w / 2 - hw, li = x + w / 2 - in;
        if (wd) { hline(l, y + k, in ? li - l : 2 * hw, c); if (in) hline(li + 2 * in, y + k, hw - in + (w & 1), c); }
        if (!none) hline(wd ? li : l, y + k, 2 * (wd ? in : hw), f);
    }
    DONE(d);
    return 1;
}
F(FillRect) { Dc *d = dp(g, A(0)); u64 r = A(1); int none; DRAW(d); u32 c = (u32)brushcol(g, A(2), &none); int x = (i32)LD(r, 4), y = (i32)LD(r + 4, 4); if (!none) rect(x + ox, y + oy, (i32)LD(r + 8, 4) - x, (i32)LD(r + 12, 4) - y, c); DONE(d); return 1; }
F(FrameRect) { Dc *d = dp(g, A(0)); u64 r = A(1); int none; DRAW(d); u32 c = (u32)brushcol(g, A(2), &none); int x = (i32)LD(r, 4), y = (i32)LD(r + 4, 4); frame(x + ox, y + oy, (i32)LD(r + 8, 4) - x, (i32)LD(r + 12, 4) - y, c); DONE(d); return 1; }
F(PatBlt) { Dc *d = dp(g, A(0)); int none; u32 rop = (u32)A(5); DRAW(d); u32 c = rop == 0x42 ? 0 : rop == 0xFF0062 ? 0xFFFFFF : (u32)brushcol(g, d->brush, &none); rect((int)A(1) + ox, (int)A(2) + oy, (int)A(3), (int)A(4), c); DONE(d); (void)t; return 1; }
static void rdtext(Guest *g, Thr *t, u64 a, int n, char *b, int max, int wide) { int k = 0; (void)g; for (int i = 0; (n < 0 || i < n) && k < max - 1; i++) { u32 c = (u32)LD(a + i * (wide ? 2 : 1), wide ? 2 : 1); if (!c && n < 0) break; b[k++] = c < 256 ? (char)c : '?'; } b[k] = 0; }
static u64 tout(Guest *g, Thr *t, Dc *d, int x, int y, const char *s) { int bold; DRAW(d); int sc = fsc(g, d->font, &bold), n = slen(s) * 8 * sc; (void)t; if ((d->align & 6) == 6) x -= n / 2; else if (d->align & 2) x -= n; if ((d->align & 24) == 24) y -= 13 * sc; else if (d->align & 8) y -= 16 * sc; if (d->mode == 2) rect(x + ox, y + oy, n, 16 * sc, d->bc); dtext(x + ox, y + oy, s, d->tc, sc, bold); DONE(d); return 1; }
F(TextOut) { char b[512]; rdtext(g, t, A(3), (int)A(4), b, 512, isW(g, t)); return tout(g, t, dp(g, A(0)), (int)A(1), (int)A(2), b); }
F(ExtTextOut) { char b[512]; Dc *d = dp(g, A(0)); if (A(4) && (A(3) & 2) && d) { DRAW(d); u64 r = A(4); int x = (i32)LD(r, 4), y = (i32)LD(r + 4, 4); rect(x + ox, y + oy, (i32)LD(r + 8, 4) - x, (i32)LD(r + 12, 4) - y, d->bc); DONE(d); } if (!A(5)) return 1; rdtext(g, t, A(5), (int)A(6), b, 512, isW(g, t)); return tout(g, t, d, (int)A(1), (int)A(2), b); }
F(DrawText) {
    static char b[2048];
    Dc *d = dp(g, A(0));
    u64 r = A(3);
    u32 f = (u32)A(4);
    if (!d) return 0;
    rdtext(g, t, A(1), (i32)A(2), b, 2048, isW(g, t));
    int bold, sc = fsc(g, d->font, &bold), cw = 8 * sc, th = 16 * sc, x = (i32)LD(r, 4), y = (i32)LD(r + 4, 4), w = (i32)LD(r + 8, 4) - x, h = (i32)LD(r + 12, 4) - y, nl = 0, mw = 0;
    if (!(f & 0x800)) { char o[2048]; amp(b, o, 2048); scpy(b, o, 2048); }
    if (f & 0x20) for (char *p = b; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
    char *ln[64];
    for (char *p = b; *p && nl < 64;) {
        int n = 0, s = 0;
        ln[nl++] = p;
        while (p[n] && p[n] != '\n' && !((f & 0x10) && n >= w / cw && n)) { if (p[n] == ' ') s = n; n++; }
        if (p[n] && p[n] != '\n' && s) n = s;
        if (n > mw) mw = n;
        p += n;
        if (*p == '\n' || *p == ' ') { if (p > b && p[-1] == '\r') p[-1] = 0; *p++ = 0; } else if (*p) { memmove(p + 1, p, slen(p) + 1); *p++ = 0; }
    }
    if (f & 0x400) { STO(r + 8, (u32)(x + mw * cw), 4); STO(r + 12, (u32)(y + nl * th), 4); return (u64)(nl * th); }
    if (f & 0x20) { if (f & 4) y += (h - th) / 2; else if (f & 8) y += h - th; }
    int al_ = d->align;
    d->align = 0;
    for (int i = 0; i < nl; i++) { int n = slen(ln[i]) * cw; tout(g, t, d, f & 1 ? x + (w - n) / 2 : f & 2 ? x + w - n : x, y + i * th, ln[i]); }
    d->align = al_;
    return (u64)(nl * th);
}
F(TextExtent) { Dc *d = dp(g, A(0)); int bold, sc = d ? fsc(g, d->font, &bold) : 1; STO(A(3), (u64)((int)A(2) * 8 * sc), 4); STO(A(3) + 4, (u64)(16 * sc), 4); return 1; }
F(TextMetrics) { Dc *d = dp(g, A(0)); int bold, sc = d ? fsc(g, d->font, &bold) : 1; u64 a = A(1); for (int i = 0; i < 56; i += 4) STO(a + i, 0, 4); STO(a, 16 * sc, 4); STO(a + 4, 13 * sc, 4); STO(a + 8, 3 * sc, 4); STO(a + 20, 8 * sc, 4); STO(a + 24, 8 * sc, 4); STO(a + 28, 400, 4); return 1; }
F(DevCaps) { int i = (int)A(1); UN; return i == 8 ? (u64)W : i == 10 ? (u64)H : i == 12 ? 32 : i == 14 ? 1 : i == 88 || i == 90 ? 96 : i == 24 ? 0xFFFFFFFF : 0; }
static u64 blit(Guest *g, Thr *t, Dc *d, int x, int y, int w, int h, const u32 *s, int sw, int shh, int sx, int sy, int cw, int ch, u32 rop, i64 key) {
    int cl[4];
    DRAW(d);
    (void)t;
    clip_save(cl);
    for (int j = 0; j < h; j++) {
        int dy = y + oy + j, yy = sy + (int)((i64)j * ch / h);
        if (dy < cl[1] || dy >= cl[3] || yy < 0 || yy >= shh) continue;
        for (int i = 0; i < w; i++) {
            int dx = x + ox + i, xx = sx + (cw == w ? i : (int)((i64)i * cw / w));
            if (dx < cl[0] || dx >= cl[2] || xx < 0 || xx >= sw) continue;
            u32 v = s[yy * sw + xx], *o = &bb[dy * W + dx];
            if (key >= 0 && v == (u32)key) continue;
            *o = rop == 0xCC0020 ? v : rop == 0xEE0086 ? *o | v : rop == 0x8800C6 ? *o & v : rop == 0x660046 ? *o ^ v : rop == 0x330008 ? ~v & 0xFFFFFF : rop == 0x440328 ? v & ~*o & 0xFFFFFF : v;
        }
    }
    DONE(d);
    return 1;
}
static u64 bltdc(Guest *g, Thr *t, int x, int y, int w, int h, u64 sdc, int sx, int sy, int cw, int ch, u32 rop, i64 key) {
    Dc *d = dp(g, A(0)), *s = dp(g, sdc);
    int sw, shh, ox, oy;
    if (rop == 0x42 || rop == 0xFF0062 || rop == 0xF00021) { DRAW(d); int none; rect(x + ox, y + oy, w, h, rop == 0x42 ? 0 : rop == 0xFF0062 ? 0xFFFFFF : (u32)brushcol(g, d->brush, &none)); DONE(d); return 1; }
    u32 *p = s ? surf(g, s, &sw, &shh, &ox, &oy) : 0;
    if (!p) return 0;
    if (s->bmp >= 0) sync_in(g, &U->g[s->bmp]);
    return blit(g, t, d, x, y, w, h, p, sw, shh, sx + ox, sy + oy, cw, ch, rop, key);
}
F(BitBlt) { return bltdc(g, t, (int)A(1), (int)A(2), (int)A(3), (int)A(4), A(5), (int)A(6), (int)A(7), (int)A(3), (int)A(4), (u32)A(8), -1); }
F(StretchBlt) { return bltdc(g, t, (int)A(1), (int)A(2), (int)A(3), (int)A(4), A(5), (int)A(6), (int)A(7), (int)A(8), (int)A(9), (u32)A(10), -1); }
F(TransparentBlt) { return bltdc(g, t, (int)A(1), (int)A(2), (int)A(3), (int)A(4), A(5), (int)A(6), (int)A(7), (int)A(8), (int)A(9), 0xCC0020, rgb(A(10))); }
static u32 *dib(Guest *g, u64 bmi, u64 bits, int *w, int *h) {       /* convert a DIB in guest memory to our pixels */
    u8 hd[40], pal[1024], *row;
    if (!sp_get(&g->sp, bmi, hd, 40)) return 0;
    int hh = *(i32 *)(hd + 8), bpp = hd[14] | hd[15] << 8, st;
    *w = *(i32 *)(hd + 4); *h = hh < 0 ? -hh : hh;
    if (*w < 1 || *h < 1 || *w > 4096 || *h > 4096) return 0;
    st = (*w * bpp + 31) / 32 * 4;
    if (bpp <= 8) sp_get(&g->sp, bmi + *(u32 *)hd, pal, 4u << bpp);
    u32 *o = kmalloc((u32)(*w * *h * 4));
    row = kmalloc((u32)st + 4);
    if (!o || !row) { kfree(o); kfree(row); return 0; }
    for (int y = 0; y < *h; y++) {
        u32 *d = o + (hh < 0 ? y : *h - 1 - y) * *w;
        if (!sp_get(&g->sp, bits + (u64)y * st, row, st)) memset(row, 0, st);
        for (int x = 0; x < *w; x++) {
            if (bpp == 32) d[x] = *(u32 *)(row + x * 4) & 0xFFFFFF;
            else if (bpp == 24) d[x] = row[x * 3] | row[x * 3 + 1] << 8 | (u32)row[x * 3 + 2] << 16;
            else if (bpp == 16) { u32 v = row[x * 2] | row[x * 2 + 1] << 8; d[x] = (v >> 10 & 31) << 19 | (v >> 5 & 31) << 11 | (v & 31) << 3; }
            else { int i = bpp == 8 ? row[x] : bpp == 4 ? row[x / 2] >> (x & 1 ? 0 : 4) & 15 : row[x / 8] >> (7 - (x & 7)) & 1; d[x] = pal[i * 4] | pal[i * 4 + 1] << 8 | (u32)pal[i * 4 + 2] << 16; }
        }
    }
    kfree(row);
    return o;
}
F(StretchDIBits) { int w, h; u32 *p = dib(g, A(10), A(9), &w, &h); if (!p) return 0; int sy = (int)A(6), ch = (int)A(8); blit(g, t, dp(g, A(0)), (int)A(1), (int)A(2), (int)A(3), (int)A(4), p, w, h, (int)A(5), sy, (int)A(7), ch, (u32)A(12), -1); kfree(p); return (u64)h; }
F(SetDIBitsToDev) { int w, h; u32 *p = dib(g, A(10), A(9), &w, &h); if (!p) return 0; blit(g, t, dp(g, A(0)), (int)A(1), (int)A(2), (int)A(3), (int)A(4), p, w, h, (int)A(5), 0, (int)A(3), (int)A(4), 0xCC0020, -1); kfree(p); return (u64)h; }
F(SetDIBits) { Gdi *b = gp(g, A(1)); int w, h; u32 *p = dib(g, A(5), A(4), &w, &h); (void)t; if (!p) return 0; if (b && b->type == 4) { for (int y = 0; y < h && y < b->h; y++) memcpy32(b->px + y * b->w, p + y * w, w < b->w ? w : b->w); sync_out(g, b); } kfree(p); return (u64)h; }
F(GetObject) { Gdi *b = gp(g, A(0)); u64 a = A(2); if (!b || b->type != 4) return 0; if (!a) return 32; STO(a, 0, 4); STO(a + 4, b->w, 4); STO(a + 8, b->h, 4); STO(a + 12, b->w * 4, 4); STO(a + 16, 1, 2); STO(a + 18, 32, 2); STO(a + 24, b->bits, 8); return 32; }
F(LoadBitmap) { int w, h; u32 z; if (A(1) > 65535) return 0; u64 r = win_res(g, 2, A(1), &z); (void)t; if (!r) return 0; u32 hs = (u32)LD(r, 4), bpp = (u32)LD(r + 14, 2), nc = (u32)LD(r + 32, 4); if (!nc && bpp <= 8) nc = 1u << bpp; u32 *p = dib(g, r, r + hs + nc * 4, &w, &h); return p ? newg(g, (Gdi){.type = 4, .w = w, .h = h, .px = p}) : 0; }
F(IntersectClip) { Dc *d = dp(g, A(0)); (void)t; if (!d) return 0; int c[4] = {(int)A(1), (int)A(2), (int)A(3), (int)A(4)}; if (d->clipped) { if (c[0] < d->c[0]) c[0] = d->c[0]; if (c[1] < d->c[1]) c[1] = d->c[1]; if (c[2] > d->c[2]) c[2] = d->c[2]; if (c[3] > d->c[3]) c[3] = d->c[3]; } for (int i = 0; i < 4; i++) d->c[i] = c[i]; d->clipped = 1; return 2; }
F(SelectClipRgn) { Dc *d = dp(g, A(0)); (void)t; if (d && !A(1)) d->clipped = 0; return 1; }
F(SysMetrics) { UN; int i = (int)A(0); return i == 0 || i == 16 || i == 78 ? (u64)W : i == 1 || i == 17 || i == 79 ? (u64)H : i == 4 ? 31 : i == 11 || i == 12 || i == 13 || i == 14 ? 32 : i == 49 || i == 50 ? 16 : i == 5 || i == 6 ? 1 : i == 2 || i == 3 ? 17 : i == 32 || i == 33 ? 8 : i == 80 || i == 43 ? (i == 80 ? 1 : 3) : 0; }
F(SysColor) { UN; return rgb(syscol((int)A(0))); }
F(SysColorBrush) { UN; return A(0) + 1; }
F(SPI) { if ((u32)A(0) == 0x30) rct(t, A(2), 0, top_h(), W, H - bot_h()); (void)g; return (u32)A(0) == 0x30; }
F(MonInfo) { u64 a = A(1); (void)g; rct(t, a + 4, 0, 0, W, H); rct(t, a + 20, 0, top_h(), W, H - bot_h()); STO(a + 36, 1, 4); return 1; }
F(Fake) { UN; return 0x50001; }                                       /* icons, cursors, menus: accepted, not drawn */
F(z) { UN; return 0; }
F(o) { UN; return 1; }
F(Dpi) { UN; return 96; }
F(SetRect) { (void)g; return rct(t, A(0), (int)A(1), (int)A(2), (int)A(3), (int)A(4)); }
F(OffsetRect) { u64 r = A(0); (void)g; for (int i = 0; i < 4; i++) STO(r + i * 4, LD(r + i * 4, 4) + (i & 1 ? A(2) : A(1)), 4); return 1; }
F(InflateRect) { u64 r = A(0); (void)g; STO(r, LD(r, 4) - A(1), 4); STO(r + 4, LD(r + 4, 4) - A(2), 4); STO(r + 8, LD(r + 8, 4) + A(1), 4); STO(r + 12, LD(r + 12, 4) + A(2), 4); return 1; }
F(CopyRect) { (void)g; STO(A(0), LD(A(1), 8), 8); STO(A(0) + 8, LD(A(1) + 8, 8), 8); return 1; }
F(PtInRect) { u64 r = A(0); i32 x = (i32)A(1), y = (i32)(A(1) >> 32); (void)g; return x >= (i32)LD(r, 4) && y >= (i32)LD(r + 4, 4) && x < (i32)LD(r + 8, 4) && y < (i32)LD(r + 12, 4); }
F(IntersectRect) { u64 a = A(1), b = A(2); int v[4]; (void)g; for (int i = 0; i < 4; i++) { i32 p = (i32)LD(a + i * 4, 4), q = (i32)LD(b + i * 4, 4); v[i] = i < 2 ? (p > q ? p : q) : (p < q ? p : q); } if (v[2] <= v[0] || v[3] <= v[1]) { rct(t, A(0), 0, 0, 0, 0); return 0; } return rct(t, A(0), v[0], v[1], v[2], v[3]); }
F(IsRectEmpty) { u64 r = A(0); (void)g; return (i32)LD(r + 8, 4) <= (i32)LD(r, 4) || (i32)LD(r + 12, 4) <= (i32)LD(r + 4, 4); }
F(EnumChild) { int p = wi(g, A(0)); u64 fn = A(1), l = A(2); if (p >= 0) for (int i = 0; i < NW; i++) if (U->w[i].used && U->w[i].par == p) { u64 a[2] = {HW(i), l}; if (!(u32)g_call_sync(g, t, fn, a, 2)) break; } return 1; }
F(wsprintf) { int w = isW(g, t); Sb s = {0}; Va v = va_args(g, t, 2, 0); g_fmt(&v, A(1), w, &s); if (w) g_putw(t, A(0), s.b ? s.b : "", 1024); else g_puts(t, A(0), s.b ? s.b : ""); int n = s.n; kfree(s.b); return (u64)n; }
F(CharUpper) { u64 a = A(0); int w = isW(g, t) ? 2 : 1; if (a < 65536) return a >= 'a' && a <= 'z' ? a - 32 : a; for (u64 c; (c = LD(a, w)) != 0; a += w) if (c >= 'a' && c <= 'z') STO(a, c - 32, w); return A(0); }
F(CharNext) { u64 a = A(0); int w = isW(g, t) ? 2 : 1; return LD(a, w) ? a + w : a; }

#define P(n, f) {n "A", w_##f}, {n "W", w_##f}
#define S(n, f) {n, w_##f}
const Sym user_syms[] = {
    P("RegisterClass", RegisterClass), P("RegisterClassEx", RegisterClassEx), P("UnregisterClass", o), P("GetClassInfoEx", GetClassInfoEx), P("GetClassInfo", z), P("CreateWindowEx", CreateWindowEx), S("DestroyWindow", DestroyWindow), S("ShowWindow", ShowWindow), S("ShowWindowAsync", ShowWindow), S("UpdateWindow", UpdateWindow), S("InvalidateRect", InvalidateRect), S("InvalidateRgn", InvalidateRect), S("ValidateRect", ValidateRect), S("RedrawWindow", RedrawWindow), S("GetClientRect", GetClientRect), S("GetWindowRect", GetWindowRect), S("MoveWindow", MoveWindow), S("SetWindowPos", SetWindowPos), S("AdjustWindowRect", AdjustRect), S("AdjustWindowRectEx", AdjustRect), S("AdjustWindowRectExForDpi", AdjustRect),
    P("SetWindowText", SetWindowText), P("GetWindowText", GetWindowText), P("GetWindowTextLength", GetWindowTextLen), S("GetDlgItem", GetDlgItem), P("SetDlgItemText", SetDlgItemText), P("GetDlgItemText", GetDlgItemText), S("SetDlgItemInt", SetDlgItemInt), S("GetDlgItemInt", GetDlgItemInt), S("CheckDlgButton", CheckDlgButton), S("IsDlgButtonChecked", IsDlgButtonChecked), S("CheckRadioButton", CheckRadio), P("SendDlgItemMessage", SendDlgItem), P("GetWindowLongPtr", GetWLP), P("SetWindowLongPtr", SetWLP), P("GetWindowLong", GetWLP), P("SetWindowLong", SetWLP), P("GetClassLongPtr", GetClassLP), P("SetClassLongPtr", SetClassLP), P("CallWindowProc", CallWindowProc),
    S("GetParent", GetParent), S("GetAncestor", GetActive), S("SetParent", z), S("IsWindow", IsWindow), S("IsWindowVisible", IsVisible), S("IsWindowEnabled", IsEnabled), S("EnableWindow", EnableWindow), S("SetFocus", SetFocus), S("GetFocus", GetFocus), S("SetActiveWindow", o), S("GetActiveWindow", GetActive), S("GetForegroundWindow", GetActive), S("SetForegroundWindow", o), S("BringWindowToTop", o), S("GetDesktopWindow", z), S("SetCapture", SetCapture), S("ReleaseCapture", ReleaseCapture), S("GetCapture", GetCapture), P("FindWindow", FindWindow), P("GetClassName", GetClassName), S("MapWindowPoints", MapPoints), S("ClientToScreen", ClientToScreen), S("ScreenToClient", ScreenToClient), S("GetCursorPos", GetCursorPos), S("SetCursorPos", o), S("EnumChildWindows", EnumChild), S("IsIconic", z), S("IsZoomed", z), S("GetWindowThreadProcessId", o), S("GetWindowPlacement", z), S("SetWindowPlacement", o), S("FlashWindow", z), S("SetLayeredWindowAttributes", o),
    P("GetMessage", GetMessage), P("PeekMessage", PeekMessage), S("TranslateMessage", TranslateMessage), P("DispatchMessage", DispatchMessage), P("PostMessage", PostMessage), P("PostThreadMessage", o), P("SendMessage", SendMessage), P("SendNotifyMessage", SendMessage), S("PostQuitMessage", PostQuit), P("DefWindowProc", DefWindowProc), P("DefDlgProc", DefWindowProc), S("SetTimer", SetTimer), S("KillTimer", KillTimer), S("WaitMessage", WaitMessage), S("MsgWaitForMultipleObjects", MsgWait), S("GetMessageTime", z), S("GetMessagePos", z), S("GetQueueStatus", z), S("InSendMessage", z), P("RegisterWindowMessage", Fake), S("GetKeyState", KeyState), S("GetAsyncKeyState", KeyState), S("GetKeyboardState", z), P("MapVirtualKey", z), P("TranslateAccelerator", z), P("LoadAccelerators", z), P("MessageBox", MsgBox), P("MessageBoxEx", MsgBox), S("MessageBeep", o),
    P("DialogBoxParam", DialogBoxParam), P("DialogBoxIndirectParam", DialogBoxInd), P("CreateDialogParam", CreateDialogParam), P("CreateDialogIndirectParam", CreateDialogInd), S("EndDialog", EndDialog), P("IsDialogMessage", IsDialogMessage), S("GetDialogBaseUnits", z), S("GetNextDlgTabItem", z),
    P("LoadIcon", Fake), P("LoadCursor", Fake), P("LoadImage", Fake), S("LoadIconMetric", Fake), S("DestroyIcon", o), S("DestroyCursor", o), S("SetCursor", Fake), S("ShowCursor", o), S("DrawIcon", o), S("DrawIconEx", o), S("ClipCursor", o), P("SetWindowsHookEx", z), S("UnhookWindowsHookEx", o), S("CallNextHookEx", z), S("CreateMenu", Fake), S("CreatePopupMenu", Fake), P("LoadMenu", z), P("AppendMenu", o), P("InsertMenu", o), P("InsertMenuItem", o), S("SetMenu", o), S("GetMenu", z), S("DrawMenuBar", o), S("DestroyMenu", o), S("EnableMenuItem", o), S("CheckMenuItem", o), S("CheckMenuRadioItem", o), S("GetSystemMenu", Fake), S("GetSubMenu", z), S("TrackPopupMenu", z), P("ModifyMenu", o), S("DeleteMenu", o), S("CreateCaret", o), S("ShowCaret", o), S("HideCaret", o), S("SetCaretPos", o), S("DestroyCaret", o), S("OpenClipboard", z), S("CloseClipboard", o), S("EmptyClipboard", o), S("SetClipboardData", z), S("GetClipboardData", z), S("IsClipboardFormatAvailable", z), S("SetScrollInfo", z), S("GetScrollInfo", z), S("SetScrollRange", o), S("SetScrollPos", z), S("ShowScrollBar", o), S("ScrollWindow", o), S("TrackMouseEvent", o), S("DragAcceptFiles", o), S("RegisterTouchWindow", o), S("SetProcessDPIAware", o), S("SetProcessDpiAwarenessContext", o), S("SetProcessDpiAwareness", z), S("GetDpiForWindow", Dpi), S("GetDpiForSystem", Dpi), S("DwmSetWindowAttribute", z), S("DwmExtendFrameIntoClientArea", z), S("SetWindowTheme", z), S("MonitorFromWindow", Fake), S("MonitorFromPoint", Fake), P("GetMonitorInfo", MonInfo), S("GetSystemMetrics", SysMetrics), S("GetSysColor", SysColor), S("GetSysColorBrush", SysColorBrush), P("SystemParametersInfo", SPI), S("GetDoubleClickTime", Dpi), S("InitCommonControls", o), S("InitCommonControlsEx", o),
    S("SetRect", SetRect), S("SetRectEmpty", SetRect), S("OffsetRect", OffsetRect), S("InflateRect", InflateRect), S("CopyRect", CopyRect), S("PtInRect", PtInRect), S("IntersectRect", IntersectRect), S("IsRectEmpty", IsRectEmpty), P("wsprintf", wsprintf), P("CharUpper", CharUpper), P("CharNext", CharNext),
    S("BeginPaint", BeginPaint), S("EndPaint", EndPaint), S("GetDC", GetDC), S("GetWindowDC", GetDC), S("ReleaseDC", ReleaseDC), S("DeleteDC", DeleteDC), S("CreateCompatibleDC", CreateCompatDC), S("CreateCompatibleBitmap", CreateCompatBmp), S("CreateDIBSection", CreateDIBSection), S("DeleteObject", DeleteObject), S("SelectObject", SelectObject), S("GetStockObject", GetStockObject), S("CreateSolidBrush", SolidBrush), S("CreateBrushIndirect", BrushInd), S("CreatePen", CreatePen), S("ExtCreatePen", ExtCreatePen), P("CreateFont", CreateFont), P("CreateFontIndirect", CreateFontInd), S("SetTextColor", SetTextColor), S("SetBkColor", SetBkColor), S("SetBkMode", SetBkMode), S("SetTextAlign", SetTextAlign), S("SetPixel", SetPixel), S("SetPixelV", SetPixel), S("GetPixel", GetPixel), S("MoveToEx", MoveTo), S("LineTo", LineTo), S("Polygon", Polygon), S("Polyline", Polyline), S("Rectangle", Rectangle), S("RoundRect", RoundRect), S("Ellipse", Ellipse), S("FillRect", FillRect), S("FrameRect", FrameRect), S("PatBlt", PatBlt), P("TextOut", TextOut), P("ExtTextOut", ExtTextOut), P("DrawText", DrawText), P("GetTextExtentPoint32", TextExtent), P("GetTextExtentPoint", TextExtent), P("GetTextMetrics", TextMetrics), S("GetDeviceCaps", DevCaps), S("BitBlt", BitBlt), S("StretchBlt", StretchBlt), S("TransparentBlt", TransparentBlt), S("GdiTransparentBlt", TransparentBlt), S("StretchDIBits", StretchDIBits), S("SetDIBitsToDevice", SetDIBitsToDev), S("SetDIBits", SetDIBits), P("GetObject", GetObject), P("LoadBitmap", LoadBitmap), S("IntersectClipRect", IntersectClip), S("SelectClipRgn", SelectClipRgn), S("CreateRectRgn", Fake), S("SaveDC", o), S("RestoreDC", o), S("SetStretchBltMode", o), S("SetROP2", o), S("SetMapMode", o), S("GdiFlush", o), S("DrawFocusRect", o), S("DrawEdge", o), S("SetBrushOrgEx", o),
    {0, 0}
};
int wu_dc(Guest *g, u64 h) { Dc *d = dp(g, h); return d && d->bmp < 0 && d->wn >= 0 && U->w[d->wn].used ? d->wn : -1; }
u32 *wu_area(Guest *g, int i, int *cw, int *ch, int *x, int *y, int *w, int *h, int *gwn) {
    if (!WS->ui || i < 0 || i >= NW || !U->w[i].used) return 0;
    int top; org(g, i, x, y, &top); *w = U->w[i].w; *h = U->w[i].h; *gwn = U->w[top].gw;
    return gw_canvas(g, *gwn, cw, ch);
}
void winui_free(Guest *g) {
    if (!WS->ui) return;
    for (int i = 0; i < NG; i++) kfree(U->g[i].px);
    for (int i = 0; i < NW; i++) if (U->w[i].used) { kfree(U->w[i].text); for (int k = 0; k < U->w[i].nit; k++) kfree(U->w[i].item[k]); }
    kfree(WS->ui);
    WS->ui = 0;
}
