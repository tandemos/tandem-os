/* Tandem OS - the Arcade: old consoles and an old Macintosh in a window. consoles.c is the machine, this is the cable, the screen and the controller. */
#include "../os.h"
#include "consoles.h"
#define STRIP 104
typedef struct { int age, home, node, kind, paused, crashed, saves, id; char name[64], path[128], err[140]; u8 *disk; u32 dlen, dhash; u64 due; u32 keyt[0x300]; u8 rep[0x300]; u8 *state; int slen; } Emu;
static Emu *live;                                                             /* one machine at a time */
static u32 *scr; static int bad; static const char *why; static u32 pad;

/* ---- memory for the cores: a list, so nothing is left behind when a game closes, or breaks */
typedef struct Blk { struct Blk *n, *p; size_t len, pad_; } Blk; static Blk *blks; static size_t taken;
void *emu_alloc(size_t n, int zero) { if (n > 64u << 20 || taken + n > 160u << 20) return 0; Blk *b = kmalloc((u32)(n + sizeof *b)); if (!b) return 0; b->len = n; b->p = 0; b->n = blks; if (blks) blks->p = b; blks = b; taken += n; if (zero) memset(b + 1, 0, n); return b + 1; }
void emu_free(void *q) { if (!q) return; Blk *b = (Blk *)q - 1; if (b->p) b->p->n = b->n; else blks = b->n; if (b->n) b->n->p = b->p; taken -= b->len; kfree(b); }
void *emu_realloc(void *q, size_t n) { void *r = emu_alloc(n, 0); if (r && q) { size_t o = ((Blk *)q - 1)->len; memcpy(r, q, o < n ? o : n); emu_free(q); } return r; }

static u32 hash_(const u8 *d, u32 n) { u32 h = 2166136261u; const u32 *p = (const u32 *)d; for (u32 i = 0; i < n / 4; i++) h = (h ^ p[i]) * 16777619u; return h; }
static int macrom(void) { for (int i = 1; i < MAXF; i++) if (fs[i].used && !fs[i].dir && fs[i].len == 131072 && fs[i].data) { const u8 *d = (const u8 *)fs[i].data; if (d[0] == 0x4D && d[1] == 0x1F && d[2] == 0x81 && d[3] == 0x72) return i; } return -1; }
static int folder(const char *name, int make) { int d = fs_resolve("/Users/clawd/Documents", 0); if (d < 0) return -1; int f = fs_child(d, name); return f < 0 && make ? fs_new(d, name, 1, 0) : f; }
static void battery_file(Emu *e, char *b, int n) { fmt(b, n, "%s.sav", e->name); }
static void keep(Emu *e) {                                                    /* saved games, and what the Mac wrote on its disk */
    if (e->kind == C_MAC && e->disk && !e->crashed) {
        if (hash_(e->disk, e->dlen) != e->dhash) { int f = fs_resolve(e->path, 0); if (f > 0 && !fs[f].dir && fs[f].len == (int)e->dlen) { memcpy(fs[f].data, e->disk, e->dlen); e->dhash = hash_(e->disk, e->dlen); } }
        return;
    }
    int n = con_battery(0); if (n <= 0 || n > 1 << 20) return;
    u8 *b = kmalloc((u32)n); if (!b) return; con_battery(b); int any = 0; for (int i = 0; i < n; i++) any |= b[i];
    if (any) { char f[80]; battery_file(e, f, sizeof f); int d = folder("Saved Games", 1), g = d < 0 ? -1 : fs_child(d, f); if (d >= 0 && g < 0) g = fs_new(d, f, 0, ""); if (g > 0 && (fs[g].len != n || memcmp(fs[g].data, b, (size_t)n))) fs_set(g, (char *)b, n); }
    kfree(b);
}
static void eject(Emu *e) { if (e->home) return; if (live == e) { keep(e); con_stop(); while (blks) emu_free(blks + 1); live = 0; } kfree(e->disk); kfree(e->state); e->disk = e->state = 0; e->home = 1; e->err[0] = 0; e->crashed = e->paused = 0; }
static void start_(void *x) { Emu *e = x; int f = fs_resolve(e->path, 0), r = macrom(); why = e->kind == C_MAC ? con_start(C_MAC, e->disk, e->dlen, r > 0 ? (const u8 *)fs[r].data : 0, r > 0 ? 131072 : 0) : con_start(e->kind, (u8 *)fs[f].data, (u32)fs[f].len, 0, 0); }
static void insert(Win *w, Emu *e, const char *path) {
    int f = fs_resolve(path, 0); eject(e); if (f <= 0 || fs[f].dir || !fs[f].data) return;
    if (live) eject(live);
    e->home = 0; scpy(e->path, path, sizeof e->path); scpy(e->name, fs[f].name, sizeof e->name); e->kind = con_kind(e->name, (u8 *)fs[f].data, (u32)fs[f].len); fmt(w->title, sizeof w->title, "%s", e->name);
    if (e->kind == C_XBOX || e->kind == C_X360) {
        char d[110]; con_describe(e->kind, (u8 *)fs[f].data, (u32)fs[f].len, d, sizeof d); scpy(e->err, d, sizeof e->err); e->crashed = 2; return;
    }
    if (!e->kind) { scpy(e->err, "Tandem doesn't know what kind of game this is.", sizeof e->err); e->crashed = 1; return; }
    if (e->kind == C_MAC) { e->dlen = (u32)fs[f].len; if (!(e->disk = kmalloc(e->dlen + 16))) { scpy(e->err, "There isn't enough memory for this disk.", sizeof e->err); e->crashed = 1; return; } memcpy(e->disk, fs[f].data, e->dlen); e->dhash = hash_(e->disk, e->dlen); }
    live = e; why = 0; int ok = guard("starting a game", start_, e);
    if (!ok || why) { scpy(e->err, why ? why : "This game crashed while it was starting.", sizeof e->err); e->crashed = 1; con_stop(); live = 0; return; }
    if (e->kind == C_SNES) { char b[80]; battery_file(e, b, sizeof b); int d = folder("Saved Games", 0), g = d < 0 ? -1 : fs_child(d, b); if (g > 0 && fs[g].data) con_setbattery((u8 *)fs[g].data, (u32)fs[g].len); }
    e->due = plat_ns(); e->age = 0; clawd_watching(); if (e->kind == C_MAC && !w->max && !w->tiled) w->h = 342 + 34 + 32;
}

/* ---- the controller: keys, and the one drawn under the picture */
static const struct { int k; u32 b; } keys_[] = {{K_UP, B_UP}, {K_DOWN, B_DOWN}, {K_LEFT, B_LEFT}, {K_RIGHT, B_RIGHT}, {'x', B_A}, {'z', B_B}, {'s', B_X}, {'a', B_Y}, {'q', B_L}, {'w', B_R}, {'\n', B_START}, {'\t', B_SELECT}};
static const struct { short x, y, r; u32 b; const char *n; } pads[] = {{70, 24, 17, B_UP, "^"}, {70, 80, 17, B_DOWN, "v"}, {42, 52, 17, B_LEFT, "<"}, {98, 52, 17, B_RIGHT, ">"}, {464, 62, 19, B_A, "A"}, {420, 74, 19, B_B, "B"}, {204, 78, 15, B_SELECT, ""}, {268, 78, 15, B_START, ""}, {442, 26, 15, B_X, "X"}, {398, 36, 15, B_Y, "Y"}};
#define NPAD(e) ((e)->kind == C_SNES ? 10 : 8)
static void place(Win *w, Emu *e, int *x, int *y, int *s, int *sx, int *sy) {  /* of the picture and of the controller, inside the window */
    int cw = w->w - 2, ch = w->h - 32, sw = EMU_W, sh = e->kind == C_MAC ? 342 : 480, strip = e->kind == C_MAC ? 34 : STRIP;
    *s = 1; while ((*s + 1) * sw <= cw && (*s + 1) * sh + strip <= ch) (*s)++;
    *x = (cw - sw * *s) / 2; *y = (ch - strip - sh * *s) / 2; if (*x < 0) *x = 0; if (*y < 0) *y = 0; *sx = (cw - 512) / 2; if (*sx < 0) *sx = 0; *sy = *y + sh * *s;
}
static u32 buttons(Win *w, Emu *e) {
    u32 b = 0; if (w != win_focused() || launcher_open) return 0;
    for (int i = 0; i < (int)(sizeof keys_ / sizeof *keys_); i++) { u32 t = e->keyt[keys_[i].k]; if (t && ticks - t <= (e->rep[keys_[i].k] ? 9u : 32u)) b |= keys_[i].b; }
    if (ui_held()) { int x, y, s, sx, sy; place(w, e, &x, &y, &s, &sx, &sy); int px_ = mx - w->x - 1 - sx, py = my - w->y - 31 - sy; for (int i = 0; i < NPAD(e); i++) { int dx = px_ - pads[i].x, dy = py - pads[i].y, r = pads[i].r + 4; if (dx * dx + dy * dy <= r * r) b |= pads[i].b; } }
    return b;
}
static void frame_(void *x) { (void)x; why = con_frame(pad); }
static void tick(Proc *p) {
    Win *w = win_get(p->win); if (!w || !w->st) return; Emu *e = w->st;
    if (e != live || e->paused || e->crashed || w->min) { e->due = plat_ns(); return; }
    u64 now = plat_ns(), step = 100000000000ull / (u32)con_rate(); if (now < e->due) return;
    if (now - e->due > step * 4) e->due = now - step;                          /* too slow for real time: go on from here, don't chase it */
    pad = buttons(w, e);
    if (e->kind == C_MAC) { int X, Y, s, sx, sy; place(w, e, &X, &Y, &s, &sx, &sy); int x = (mx - w->x - 1 - X) / s, y = (my - w->y - 31 - Y) / s; if (w == win_focused() && !launcher_open && x >= 0 && y >= 0 && x < 512 && y < 342) con_point(x, y, ui_held()); }
    int early = e->kind == C_MAC && e->age < 2700;                              /* a real one tests its memory for half a minute; this one hurries */
    for (int n = 0; early ? n < 90 && plat_ns() - now < 12000000 : n < 3 && e->due <= now; n++, e->age++, e->due += early ? 0 : step) {
        why = 0; bad = !guard("a game", frame_, 0); if (bad || why) { scpy(e->err, bad ? "This game crashed. Nothing else in Tandem noticed." : why, sizeof e->err); if (!bad) keep(e); e->crashed = 1; con_stop(); while (blks) emu_free(blks + 1); live = 0; break; }
    }
    if (early) e->due = now; if (!e->crashed && scr) con_draw(scr);
    redraw = 1;
}
int emu_gaming(void) { Win *w = win_focused(); return w && live && w->st == live && !live->paused && !live->crashed; }

/* ---- the window */
static void emu_open(Win *w, const char *arg) {
    Emu *e = kmalloc(sizeof *e); if (!e) return; memset(e, 0, sizeof *e); e->home = 1; w->st = e; if (!scr && (scr = kmalloc(EMU_W * EMU_H * 4))) memset32(scr, 0, EMU_W * EMU_H);
    if (arg && *arg) insert(w, e, arg);
    Proc *p = proc_get(w->pid); if (p) { p->tick = tick; p->state = 0; }
}
static int listed(int i) { if (!fs[i].used || fs[i].dir || fs[i].len < 512 || !fs[i].data) return 0; return con_kind(fs[i].name, (u8 *)fs[i].data, (u32)fs[i].len); }
static const char *const kn[] = {"", "NES", "Super NES", "Macintosh", "Xbox", "Xbox 360", ""}; static const u32 kc[] = {0, 0xC8443A, 0x6C5BB5, 0x4F8F6A, 0x4C9A3B, 0x7FB23A, 0};
static void emu_draw(Win *w, int ox, int oy, int cw, int ch) {
    Emu *e = w->st; if (!e) return;
    if (e->home) {
        head(ox + 24, oy + 18, "Arcade", 0x241F2B); text(ox + 24, oy + 48, "Old games, and one old computer.", 0x6A6372); int y = oy + 82, n = 0;
        for (int i = 1; i < MAXF && y + 44 < oy + ch - 130; i++) { int k = listed(i); if (!k) continue; int hov = mx >= ox + 20 && mx < ox + cw - 20 && my >= y && my < y + 38; rrect(ox + 20, y, cw - 40, 38, 8, hov ? 0xEFE9E2 : 0xF7F3EE); rrect(ox + 28, y + 8, 92, 22, 6, kc[k]); textc(ox + 74, y + 11, kn[k], 0xFFFFFF); text(ox + 134, y + 11, fs[i].name, 0x241F2B); addhit(w, 20, y - oy, cw - 40, 38, 1000 + i); y += 44; n++; }
        if (!n) text(ox + 24, y, "No games here yet.", 0x8A8494);
        y = oy + ch - 118; hline(ox + 20, y - 10, cw - 40, 0xE2DCD4);
        text(ox + 24, y, "NES .nes   Super Nintendo .sfc .smc   Macintosh .dsk .img", 0x4A4452);
        text(ox + 24, y + 22, macrom() > 0 ? "The Macintosh Plus has its ROM and is ready." : "The Macintosh also needs the ROM file of a Macintosh Plus.", 0x4A4452);
        text(ox + 24, y + 44, "Xbox programs: Tandem can look inside, but not play them.", 0x4A4452); text(ox + 24, y + 72, "Arrows, X = A, Z = B, Enter = Start, Tab = Select. No sound.", 0x8A8494); return;
    }
    int x, y, s, sx, sy; place(w, e, &x, &y, &s, &sx, &sy); int iw = EMU_W, ih = e->kind == C_MAC ? 342 : 480; rect(ox, oy, cw, ch, 0x16141C);
    if (scr && e == live && !e->crashed) for (int r = 0; r < ih * s && y + r < ch; r++) {
        int Y = oy + y + r; if (Y < 0 || Y >= H) continue; const u32 *src = scr + r / s * EMU_W; u32 *d = bb + Y * W; int X = ox + x;
        if (s == 1) { int a = X < 0 ? -X : 0, b = iw < cw ? iw : cw; if (X + b > W) b = W - X; if (b > a) memcpy32(d + X + a, src + a, (size_t)(b - a)); } else for (int i = 0; i < iw * s; i++) if (X + i >= 0 && X + i < W) d[X + i] = src[i / s];
    }
    if (e->crashed) {
        int c = ox + cw / 2, m = oy + ch / 2 - 60; textc(c, m, e->crashed == 2 ? kn[e->kind] : "This one won't run", 0xFFFFFF); textc(c, m + 26, e->err, 0xD9D2E2);
        if (e->crashed == 2) { textc(c, m + 56, "Tandem can read this, but not play it. An Xbox needs its whole", 0x9A94A6); textc(c, m + 74, "graphics chip rebuilt in software, which took others many years.", 0x9A94A6); }
        button(w, ox, oy, cw / 2 - 60, m - oy + 104, 120, "Back", 1, 1); return;
    }
    static const char *const bn[] = {"Games", "Pause", "Save", "Load"}; int by = oy + sy, bx = ox + sx;
    if (e->kind == C_MAC) { button(w, ox, oy, sx + 8, sy + 3, 74, bn[0], 1, 0); button(w, ox, oy, sx + 90, sy + 3, 74, e->paused ? "Go on" : bn[1], 2, 0); text(bx + 180, by + 9, "Ctrl is the command key.", 0x8A8494); return; }
    u32 b = pad; for (int i = 0; i < NPAD(e); i++) { int on = (b & pads[i].b) != 0, st = pads[i].b == B_SELECT || pads[i].b == B_START; u32 c = st ? 0x4A4658 : pads[i].b & (B_A | B_B) ? 0xC8443A : pads[i].b & (B_X | B_Y) ? 0x6C5BB5 : 0x3A3646; if (st) { rrect(bx + pads[i].x - 24, by + pads[i].y - 8, 48, 16, 8, on ? 0xFFFFFF : c); textc(bx + pads[i].x, by + pads[i].y - 28, pads[i].b == B_START ? "Start" : "Select", 0x8A8494); } else { circ(bx + pads[i].x, by + pads[i].y, pads[i].r, on ? 0xFFFFFF : c, 255); textc(bx + pads[i].x, by + pads[i].y - 8, pads[i].n, on ? 0x16141C : 0xFFFFFF); } }
    for (int i = 0; i < 4; i++) button(w, ox, oy, sx + 142 + i * 58, sy + 6, 54, i == 1 && e->paused ? "Go on" : bn[i], i + 1, 0);
}
static void emu_click(Win *w, int x, int y) {
    Emu *e = w->st; if (!e) return; int id = hitat(w, x, y);
    if (e->home) { if (id >= 1000 && id < 1000 + MAXF) { char p[128]; fs_path(id - 1000, p, sizeof p); insert(w, e, p); } }
    else if (id == 1) { eject(e); if (!w->max && !w->tiled) w->h = 624; scpy(w->title, "Arcade", sizeof w->title); }
    else if (id == 2) e->paused = !e->paused;
    else if (id == 3 && e == live) { u8 *q = 0; int n = con_dump(&q); if (n) { kfree(e->state); e->state = kmalloc((u32)n); if (e->state) { memcpy(e->state, q, (size_t)n); e->slen = n; toast("Saved this moment", "Load brings you back, until you close the game"); } } emu_free(q); }
    else if (id == 4 && e == live) { if (!e->state) toast("Nothing saved yet", "Press Save first"); else con_undump(e->state, (u32)e->slen); }
    redraw = 1;
}
static void emu_drag(Win *w, int x, int y) { (void)w; (void)x; (void)y; }
static void emu_key(Win *w, int k) {
    Emu *e = w->st; if (!e || e->home) return; if (k == 27 && e->kind != C_MAC) { e->paused = !e->paused; redraw = 1; return; }
    if (e->kind == C_MAC) { con_key(k); return; }
    if (k >= 'A' && k <= 'Z') k += 32;
    if (k > 0 && k < 0x300) { e->rep[k] = e->keyt[k] && ticks - e->keyt[k] < 60; e->keyt[k] = ticks ? ticks : 1; }
}
static void emu_close(Win *w) { Emu *e = w->st; if (e) eject(e); }
int emu_can(int n) { return listed(n) != 0 || (n > 0 && fs[n].len == 131072 && macrom() == n); }
void emu_register(void) {
    static const App a = {"arcade", "Arcade", 0xC8443A, 536, 624, emu_open, emu_draw, emu_click, emu_drag, emu_key, emu_close, 0, 0};
    if (napps < APP_FOREIGN) apps[napps++] = a;
}
