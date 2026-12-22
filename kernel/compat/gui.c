/* Tandem OS compat - desktop windows for foreign programs. Each one is a real Tandem window whose
 * contents are a pixel buffer the Win32 and AppKit layers draw into. */
#include "guest.h"

typedef struct { int used, win, cw, ch, eh, et, dirty; Guest *g; u32 *cv, *fr; int fw, fh; GEv ev[64]; char title[48];
                 int box, nb, res, hov; char msg[400]; char btn[3][20]; } GW;
static GW gws[MAXW];
static int opening = -1, grab = -1;
static u32 keyt[0x300];

static GW *gw(int w) { return w > 0 && w <= MAXW && gws[w - 1].used ? &gws[w - 1] : 0; }
static void ev(GW *w, int ty, int x, int y, int k) {
    if (ty == 4 && w->eh != w->et) { GEv *l = &w->ev[(w->eh + 63) % 64]; if (l->type == 4) { l->x = x; l->y = y; return; } }
    int n = (w->eh + 1) % 64;
    if (n == w->et) return;
    w->ev[w->eh] = (GEv){ty, x, y, k};
    w->eh = n;
}
static void go(Win *w, const char *arg) {
    (void)arg;
    GW *x = &gws[opening];
    w->st = x;
    x->win = w->id;
    w->w = x->cw + 2; w->h = x->ch + 32;
    int off = (w->id % 6) * 26;
    w->x = (W - w->w) / 2 + off - 60; w->y = top_h() + 20 + off;
    if (w->x < 0) w->x = 0;
    if (w->y + w->h > H - bot_h()) w->y = H - bot_h() - w->h;
    if (w->y < top_h()) w->y = top_h();
    scpy(w->title, x->title, sizeof w->title);
}
static void boxdraw(GW *x, int ox, int oy, int cw, int ch) {
    rect(ox, oy, cw, ch, 0xFBF9F6);
    int y = oy + 18, c = (cw - 32) / 8;
    for (const char *s = x->msg; *s && y < oy + ch - 60; y += 18) {
        int n = 0, sp = 0;
        while (s[n] && s[n] != '\n' && n < c) { if (s[n] == ' ') sp = n; n++; }
        if (s[n] && s[n] != '\n' && sp) n = sp;
        textn(ox + 16, y, s, n, 0x222222);
        s += n;
        while (*s == ' ') s++;
        if (*s == '\n') s++;
    }
    for (int i = 0, bx = ox + cw - 12 - x->nb * 96; i < x->nb; i++, bx += 96) {
        rrect(bx, oy + ch - 40, 88, 28, 7, i ? 0xE6E1DA : accent());
        textc(bx + 44, oy + ch - 34, x->btn[i], i ? 0x222222 : 0xFFFFFF);
    }
}
static void gd_(Win *w, int ox, int oy, int cw, int ch) {
    GW *x = w->st;
    if (!x) return;
    if (x->box) { boxdraw(x, ox, oy, cw, ch); return; }
    if ((cw != x->cw || ch != x->ch) && cw > 0 && ch > 0) {
        u32 *n = kmalloc((u32)(cw * ch * 4));
        if (n) {
            memset32(n, 0xFFFFFF, cw * ch);
            for (int y = 0; y < ch && y < x->ch; y++) memcpy32(n + y * cw, x->cv + y * x->cw, cw < x->cw ? cw : x->cw);
            kfree(x->cv);
            x->cv = n; x->cw = cw; x->ch = ch;
            ev(x, 6, cw, ch, 0);
        }
    }
    int c[4];
    clip_save(c);
    const u32 *src = x->fr ? x->fr : x->cv;
    int sw = x->fr ? x->fw : x->cw, sh = x->fr ? x->fh : x->ch;
    for (int y = 0; y < ch && y < sh; y++) {
        int yy = oy + y, a = ox, b = ox + (cw < sw ? cw : sw);
        if (yy < c[1] || yy >= c[3]) continue;
        if (a < c[0]) a = c[0];
        if (b > c[2]) b = c[2];
        if (b > a) memcpy32(bb + yy * W + a, src + y * sw + a - ox, b - a);
    }
}
static void gclick(Win *w, int x, int y) {
    GW *g = w->st;
    if (g->box) { int bx = g->cw - 12 - g->nb * 96; if (y >= g->ch - 40 && y < g->ch - 12) for (int i = 0; i < g->nb; i++) if (x >= bx + i * 96 && x < bx + i * 96 + 88) g->res = i; return; }
    grab = (int)(g - gws);
    ev(g, 2, x, y, 0);
}
static void gdrag(Win *w, int x, int y) { GW *g = w->st; if (!g->box) ev(g, 4, x, y, 1); }
static void gkey(Win *w, int k) {
    GW *g = w->st;
    if (g->box) { if (k == '\n') g->res = 0; else if (k == 27) g->res = g->nb - 1; return; }
    if (k < 0x300) keyt[k] = ticks | 1;
    ev(g, 1, 0, 0, k);
}
static void gclose(Win *w) {
    GW *g = w->st;
    if (!g || !g->used) return;
    if (g->box) { g->res = g->nb - 1; g->win = 0; return; }
    g->win = 0;
    ev(g, 5, 0, 0, 0);
}
int gui_askclose(Win *w) { GW *g = w->st; if (!g || !g->used || g->box || !g->win) return 0; ev(g, 5, 0, 0, 0); return 1; }
static const App foreign = {"program", "Program", 0x6C7A89, 640, 480, go, gd_, gclick, gdrag, gkey, gclose, 0, 0};
void gui_register(void) { apps[APP_FOREIGN] = foreign; }
void gui_release(void) { if (grab >= 0 && gws[grab].used) { Win *w = win_get(gws[grab].win); if (w) ev(&gws[grab], 3, mx - w->x - 1, my - w->y - 31, 0); } grab = -1; }
void gui_hover(void) {                                               /* pointer moved with no button down */
    if (grab >= 0) return;
    Win *w = win_focused();
    if (!w || w->app != APP_FOREIGN) return;
    GW *g = w->st;
    int x = mx - w->x - 1, y = my - w->y - 31;
    if (g && !g->box && x >= 0 && y >= 0 && x < g->cw && y < g->ch) ev(g, 4, x, y, 0);
}

static int slot(Guest *g, const char *title, int w, int h) {
    for (int i = 0; i < MAXW; i++) if (!gws[i].used) {
        GW *x = &gws[i];
        memset(x, 0, sizeof *x);
        if (w < 60) w = 60;
        if (h < 30) h = 30;
        if (w > W - 20) w = W - 20;
        if (h > H - top_h() - 60) h = H - top_h() - 60;
        x->g = g; x->cw = w; x->ch = h;
        scpy(x->title, title, sizeof x->title);
        return i;
    }
    return -1;
}
int gw_open(Guest *g, const char *title, int w, int h) {
    int i = slot(g, title, w, h);
    if (i < 0) return 0;
    GW *x = &gws[i];
    x->cv = kmalloc((u32)(x->cw * x->ch * 4));
    if (!x->cv) return 0;
    memset32(x->cv, 0xFFFFFF, x->cw * x->ch);
    x->used = 1;
    opening = i;
    Win *v = win_open(APP_FOREIGN, 0);
    if (!v) { x->used = 0; kfree(x->cv); return 0; }
    v->own = g->app + 1;
    g->gui = 1;
    redraw = 1;
    return i + 1;
}
void gw_close(Guest *g, int n) {
    GW *x = gw(n);
    (void)g;
    if (!x) return;
    Win *w = win_get(x->win);
    x->used = 0;
    if (w) { w->st = 0; win_close(w); }
    kfree(x->cv); kfree(x->fr);
    x->cv = x->fr = 0;
    redraw = 1;
}
void gw_title(Guest *g, int n, const char *t) { GW *x = gw(n); (void)g; if (!x) return; Win *w = win_get(x->win); if (w) scpy(w->title, t, sizeof w->title); redraw = 1; }
u32 *gw_canvas(Guest *g, int n, int *cw, int *ch) { GW *x = gw(n); (void)g; if (!x) { *cw = *ch = 0; return 0; } *cw = x->cw; *ch = x->ch; return x->cv; }
void gw_present(Guest *g, int n) {                                    /* show the finished picture; from then on half-drawn ones stay hidden */
    GW *x = gw(n);
    (void)g;
    if (!x || !x->cv) return;
    if (x->fw != x->cw || x->fh != x->ch || !x->fr) { kfree(x->fr); x->fr = kmalloc((u32)(x->cw * x->ch * 4)); x->fw = x->cw; x->fh = x->ch; }
    if (x->fr) memcpy32(x->fr, x->cv, x->cw * x->ch);
    redraw = 1;
}
void gw_mark(Guest *g, int n) { GW *x = gw(n); (void)g; if (x) x->dirty = 1; }
void gw_flush(Guest *g) { for (int i = 0; i < MAXW; i++) if (gws[i].used && gws[i].g == g && gws[i].dirty) { gws[i].dirty = 0; gw_present(g, i + 1); } }
void gw_dirty(Guest *g, int n) { (void)g; (void)n; redraw = 1; }
int gw_event(Guest *g, int n, GEv *e) { GW *x = gw(n); (void)g; if (!x || x->eh == x->et) return 0; *e = x->ev[x->et]; x->et = (x->et + 1) % 64; return 1; }
int gw_count(Guest *g) { int n = 0; for (int i = 0; i < MAXW; i++) n += gws[i].used && gws[i].g == g; return n; }
int gw_msgbox(Guest *g, Thr *t, const char *title, const char *msg, const char *const *btn, int nb) {
    GW *x = 0;
    for (int i = 0; i < MAXW; i++) if (gws[i].used && gws[i].g == g && gws[i].box == t->id) x = &gws[i];
    if (!x) {
        int l = 0, m = 0, ln = 1;
        for (const char *s = msg; *s; s++) { if (*s == '\n') { l = 0; ln++; } else if (++l > m) m = l; if (l > 58) { ln++; l = 0; } }
        int w = (m > 58 ? 58 : m) * 8 + 40;
        if (w < nb * 96 + 40) w = nb * 96 + 40;
        if (w < 260) w = 260;
        int i = slot(g, title, w, ln * 18 + 84);
        if (i < 0) return 0;
        x = &gws[i];
        x->used = 1; x->box = t->id; x->nb = nb; x->res = -1;
        scpy(x->msg, msg, sizeof x->msg);
        for (int k = 0; k < nb && k < 3; k++) scpy(x->btn[k], btn[k], 20);
        opening = i;
        if (!win_open(APP_FOREIGN, 0)) { x->used = 0; return 0; }
        redraw = 1;
        return -1;
    }
    if (x->res < 0) return -1;
    int r = x->res;
    gw_close(g, (int)(x - gws) + 1);
    return r;
}
void gw_freeall(Guest *g) { for (int i = 0; i < MAXW; i++) if (gws[i].used && gws[i].g == g) gw_close(g, i + 1); }
int gw_first(Guest *g) { for (int i = 0; i < MAXW; i++) if (gws[i].used && gws[i].g == g && gws[i].win) return gws[i].win; return 0; }
int gw_key(int k) { return k >= 0 && k < 0x300 && keyt[k] && ticks - keyt[k] < 14; }
