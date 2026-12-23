/* Tandem OS - app host for Tandem apps (.tap).
 *
 * A .tap package is:   "TAP1" | u32 file count | { u16 name length, name, u32 size, bytes }...
 *   manifest   text, key=value per line: id, name, version, author, color (hex), window (WxH), description
 *   app.wasm   the program, a WebAssembly module importing the "tandem" API (see sdk/tandem.h)
 *   icon       optional 48x48 pixels, u32 little-endian 0x00RRGGBB, 0xFF00FF = transparent
 *   ...        any other files are assets the app can read with t_asset()
 *
 * The app exports start() (called once) and frame(dt_ms) (called ~30 times a second while its window
 * is open). It draws into its own canvas with the API below; Tandem shows the canvas in a window,
 * launches the app through tinit or launchd like any other app, and accounts its CPU time. */
#include "os.h"
#include "wasm.h"

typedef struct {
    char id[32], name[40], ver[16], author[40], desc[96];
    u32 color;
    int w, h;
    u8 *pkg;
    u32 len;
    const u8 *wasm;
    u32 wasmlen;
    u32 *icon;
} TApp;
static TApp taps[16];
static int ntaps;
int tapp_count(void) { return ntaps; }

typedef struct {
    Vm vm;
    Win *win;
    TApp *tap;
    u32 *canvas;
    int cw, ch;
    int ev[64][4], eh, et;
    u32 keyt[0x300];
    u8 keyrep[0x300];
    u32 last;
    int crashed, quit, mx, my, mb, started;
    char err[100];
} AppInst;

/* ---------------------------------------------------------------- package parsing */
static int pkg_file(TApp *t, const char *want, const u8 **data, u32 *size) {
    const u8 *p = t->pkg + 8, *end = t->pkg + t->len;
    u32 n = *(const u32 *)(t->pkg + 4);
    for (u32 i = 0; i < n; i++) {
        if (p + 2 > end) return 0;
        u32 nl = p[0] | p[1] << 8;
        p += 2;
        if (p + nl + 4 > end) return 0;
        const u8 *nm = p;
        p += nl;
        u32 sz = p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
        p += 4;
        if (p + sz > end) return 0;
        if ((u32)slen(want) == nl && !memcmp(nm, want, nl)) { *data = p; *size = sz; return 1; }
        p += sz;
    }
    return 0;
}
static void man_val(const char *m, u32 ml, const char *key, char *out, int n) {
    int kl = slen(key);
    u32 i = 0;
    out[0] = 0;
    while (i < ml) {
        if (i + kl < ml && !sncmp(m + i, key, kl) && m[i + kl] == '=') {
            i += kl + 1;
            int o = 0;
            while (i < ml && m[i] != '\n' && m[i] != '\r' && o < n - 1) out[o++] = m[i++];
            out[o] = 0;
            return;
        }
        while (i < ml && m[i] != '\n') i++;
        i++;
    }
}
static u32 hexv(const char *s) {
    u32 v = 0;
    if (*s == '#') s++;
    for (; *s; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : lower(*s) >= 'a' && lower(*s) <= 'f' ? lower(*s) - 'a' + 10 : -1;
        if (d < 0) break;
        v = v << 4 | d;
    }
    return v;
}

static void app_open(Win *w, const char *arg);
static void app_draw(Win *w, int ox, int oy, int cw, int ch);
static void app_click(Win *w, int x, int y);
static void app_drag(Win *w, int x, int y);
static void app_key(Win *w, int k);
static void app_close(Win *w);

int tapp_install(const u8 *data, u32 len, const char *origin) {
    if (ntaps >= 16 || napps >= MAXAPPS) return -1;
    if (len < 8 || memcmp(data, "TAP1", 4)) { klog("apps: %s is not a Tandem app", origin); return -1; }
    if (!guard_app(data, len, origin)) return -1;
    TApp *t = &taps[ntaps];
    memset(t, 0, sizeof *t);
    t->pkg = kmalloc(len);
    if (!t->pkg) return -1;
    memcpy(t->pkg, data, len);
    t->len = len;
    const u8 *m;
    u32 ml;
    if (!pkg_file(t, "manifest", &m, &ml) || !pkg_file(t, "app.wasm", &t->wasm, &t->wasmlen)) {
        klog("apps: %s has no manifest or app.wasm", origin);
        kfree(t->pkg);
        return -1;
    }
    char v[48];
    man_val((const char *)m, ml, "id", t->id, sizeof t->id);
    man_val((const char *)m, ml, "name", t->name, sizeof t->name);
    man_val((const char *)m, ml, "version", t->ver, sizeof t->ver);
    man_val((const char *)m, ml, "author", t->author, sizeof t->author);
    man_val((const char *)m, ml, "description", t->desc, sizeof t->desc);
    man_val((const char *)m, ml, "color", v, sizeof v);
    t->color = v[0] ? hexv(v) : 0x5E5670;
    man_val((const char *)m, ml, "window", v, sizeof v);
    t->w = 640; t->h = 400;
    if (v[0]) { t->w = katoi(v); const char *x = v; while (*x && *x != 'x') x++; if (*x) t->h = katoi(x + 1); }
    if (t->w < 160) t->w = 160;
    if (t->h < 120) t->h = 120;
    if (!t->id[0] || !t->name[0]) { klog("apps: %s manifest needs id and name", origin); kfree(t->pkg); return -1; }
    for (int a = 0; a < napps; a++)
        if (sieq(apps[a].key, t->id)) { klog("apps: %s already installed", t->id); kfree(t->pkg); return -1; }
    const u8 *ic;
    u32 isz;
    if (pkg_file(t, "icon", &ic, &isz) && isz == 48 * 48 * 4) {
        t->icon = kmalloc(isz);
        if (t->icon) memcpy(t->icon, ic, isz);
    }
    ntaps++;
    App *ap = &apps[napps++];
    memset(ap, 0, sizeof *ap);
    ap->key = t->id;
    ap->name = t->name;
    ap->color = t->color;
    ap->w = t->w + 2;
    ap->h = t->h + 32;
    ap->open = app_open; ap->draw = app_draw; ap->click = app_click; ap->drag = app_drag;
    ap->onkey = app_key; ap->close = app_close;
    ap->ext = ntaps;
    ap->icon = t->icon;
    int d = fs_resolve("/Applications", 0);
    if (d >= 0) {
        char fn[48];
        fmt(fn, sizeof fn, "%s.tap", t->name);
        int f = fs_new(d, fn, 0, 0);
        if (f > 0) fs_set(f, (const char *)t->pkg, len);
    }
    klog("apps: installed %s %s (%s, %u KiB wasm) from %s", t->name, t->ver, t->id, t->wasmlen >> 10, origin);
    return 0;
}

/* ---------------------------------------------------------------- the Tandem API */
#define AI ((AppInst *)vm->user)
#define I(n) ((int)(u32)a[n])
#define U(n) ((u32)a[n])
static const char *vstr(Vm *vm, u32 p, char *buf, int n) {
    int i = 0;
    for (; i < n - 1; i++) {
        u8 *c = wasm_ptr(vm, p + i, 1);
        if (!c) { wasm_trap(vm, "string out of bounds"); break; }
        if (!*c) break;
        buf[i] = (char)*c;
    }
    buf[i] = 0;
    return buf;
}
#define DRAW_BEGIN GfxTarget sv_; gfx_target(&sv_, AI->canvas, AI->cw, AI->ch)
#define DRAW_END gfx_target_restore(&sv_)

static void h_window(Vm *vm, const u64 *a, u64 *r) {
    AppInst *ai = AI;
    char t[48];
    int w = I(0), h = I(1);
    if (w < 160) w = 160;
    if (h < 120) h = 120;
    if (w > W - 8) w = W - 8;
    if (h > H - top_h() - bot_h() - 40) h = H - top_h() - bot_h() - 40;
    if (U(2)) scpy(ai->win->title, vstr(vm, U(2), t, sizeof t), sizeof ai->win->title);
    if (w != ai->cw || h != ai->ch) {
        u32 *c = kmalloc(w * h * 4);
        if (!c) { wasm_trap(vm, "out of memory for the window"); return; }
        memset32(c, 0, w * h);
        kfree(ai->canvas);
        ai->canvas = c; ai->cw = w; ai->ch = h;
    }
    ai->win->w = w + 2;
    ai->win->h = h + 32;
    if (ai->win->x + ai->win->w > W) ai->win->x = W - ai->win->w;
    if (ai->win->y + ai->win->h > H - bot_h()) ai->win->y = H - bot_h() - ai->win->h;
    if (ai->win->x < 0) ai->win->x = 0;
    if (ai->win->y < top_h()) ai->win->y = top_h();
    (void)r;
}
static void h_clear(Vm *vm, const u64 *a, u64 *r) { memset32(AI->canvas, U(0) & 0xFFFFFF, AI->cw * AI->ch); (void)r; }
static void h_rect(Vm *vm, const u64 *a, u64 *r) { DRAW_BEGIN; rect(I(0), I(1), I(2), I(3), U(4) & 0xFFFFFF); DRAW_END; (void)r; }
static void h_rect_a(Vm *vm, const u64 *a, u64 *r) { DRAW_BEGIN; recta(I(0), I(1), I(2), I(3), U(4) & 0xFFFFFF, I(5)); DRAW_END; (void)r; }
static void h_rrect(Vm *vm, const u64 *a, u64 *r) { DRAW_BEGIN; rrect(I(0), I(1), I(2), I(3), I(4), U(5) & 0xFFFFFF); DRAW_END; (void)r; }
static void h_circle(Vm *vm, const u64 *a, u64 *r) { DRAW_BEGIN; circ(I(0), I(1), I(2), U(3) & 0xFFFFFF, I(4)); DRAW_END; (void)r; }
static void h_line(Vm *vm, const u64 *a, u64 *r) { DRAW_BEGIN; line(I(0), I(1), I(2), I(3), U(4) & 0xFFFFFF); DRAW_END; (void)r; }
static void h_text(Vm *vm, const u64 *a, u64 *r) {
    char b[256];
    vstr(vm, U(2), b, sizeof b);
    int sc = I(4) < 1 ? 1 : I(4) > 8 ? 8 : I(4);
    DRAW_BEGIN; texts(I(0), I(1), b, U(3) & 0xFFFFFF, sc); DRAW_END;
    (void)r;
}
static void h_text_w(Vm *vm, const u64 *a, u64 *r) { char b[256]; *r = (u32)(textw(vstr(vm, U(0), b, sizeof b)) * (I(1) < 1 ? 1 : I(1))); }
static void h_blit(Vm *vm, const u64 *a, u64 *r) {
    int x = I(0), y = I(1), w = I(2), h = I(3), sc = I(5) < 1 ? 1 : I(5);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return;
    u32 *px = (u32 *)wasm_ptr(vm, U(4), (u32)(w * h * 4));
    if (!px) { wasm_trap(vm, "blit pixels out of bounds"); return; }
    AppInst *ai = AI;
    for (int j = 0; j < h * sc; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= ai->ch) continue;
        const u32 *row = px + (j / sc) * w;
        u32 *d = ai->canvas + yy * ai->cw;
        for (int i = 0; i < w * sc; i++) {
            int xx = x + i;
            if (xx < 0 || xx >= ai->cw) continue;
            u32 c = row[i / sc] & 0xFFFFFF;
            if (c != 0xFF00FF) d[xx] = c;
        }
    }
    (void)r;
}
static void h_light(Vm *vm, const u64 *a, u64 *r) {
    AppInst *ai = AI;
    int cx = I(0), cy = I(1), rad = I(2), dark = I(3);
    if (dark <= 0) return;
    if (dark > 255) dark = 255;
    if (rad < 1) rad = 1;
    int rin = rad * 55 / 100;
    long long r2 = (long long)rad * rad, ri2 = (long long)rin * rin, span = r2 - ri2 ? r2 - ri2 : 1;
    for (int y = 0; y < ai->ch; y++) {
        long long dy = y - cy;
        u32 *row = ai->canvas + y * ai->cw;
        for (int x = 0; x < ai->cw; x++) {
            long long dx = x - cx, d2 = dx * dx + dy * dy;
            if (d2 <= ri2) continue;
            int al = d2 >= r2 ? dark : (int)(dark * (d2 - ri2) / span);
            row[x] = mix(0, row[x], al);
        }
    }
    (void)r;
}
static void h_key(Vm *vm, const u64 *a, u64 *r) {
    AppInst *ai = AI;
    u32 k = U(0);
    if (k >= 'A' && k <= 'Z') k += 32;
    if (k >= 0x300 || !ai->keyt[k]) { *r = 0; return; }
    /* UEFI keyboards report presses, not releases: a key counts as held for a moment after each
     * press, shorter once the key is auto-repeating */
    u32 hold = ai->keyrep[k] ? 9 : 32;
    *r = ticks - ai->keyt[k] <= hold;
}
static void h_event(Vm *vm, const u64 *a, u64 *r) {
    AppInst *ai = AI;
    if (ai->et == ai->eh) { *r = 0; return; }
    u8 *p = wasm_ptr(vm, U(0), 16);
    if (!p) { wasm_trap(vm, "event buffer out of bounds"); return; }
    memcpy(p, ai->ev[ai->et], 16);
    *r = (u32)ai->ev[ai->et][0];
    ai->et = (ai->et + 1) & 63;
}
static void h_mouse(Vm *vm, const u64 *a, u64 *r) {
    AppInst *ai = AI;
    int *p = (int *)wasm_ptr(vm, U(0), 12);
    if (!p) { wasm_trap(vm, "mouse buffer out of bounds"); return; }
    p[0] = ai->mx; p[1] = ai->my; p[2] = ai->mb;
    (void)r;
}
static void h_ms(Vm *vm, const u64 *a, u64 *r) { (void)vm; (void)a; *r = ticks * 10; }
static void h_rand(Vm *vm, const u64 *a, u64 *r) { (void)vm; (void)a; *r = rnd(); }
static void h_say(Vm *vm, const u64 *a, u64 *r) { char b[100]; clawd_say(vstr(vm, U(0), b, sizeof b), 4); (void)r; }
static void h_notify(Vm *vm, const u64 *a, u64 *r) { char t[40], b[96]; vstr(vm, U(0), t, sizeof t); toast(t, vstr(vm, U(1), b, sizeof b)); (void)r; }
static void h_log(Vm *vm, const u64 *a, u64 *r) { char b[200]; klog("[%s] %s", AI->tap->id, vstr(vm, U(0), b, sizeof b)); (void)r; }
static void h_asset(Vm *vm, const u64 *a, u64 *r) {
    char n[64];
    const u8 *d;
    u32 sz;
    vstr(vm, U(0), n, sizeof n);
    if (!pkg_file(AI->tap, n, &d, &sz)) { *r = (u32)-1; return; }
    u32 max = U(2), c = sz < max ? sz : max;
    u8 *dst = wasm_ptr(vm, U(1), c);
    if (c && !dst) { wasm_trap(vm, "asset buffer out of bounds"); return; }
    if (c) memcpy(dst, d, c);
    *r = sz;
}
static int save_path(Vm *vm, u32 name, int create) {
    char n[48], path[128];
    vstr(vm, name, n, sizeof n);
    for (char *c = n; *c; c++) if (*c == '/') *c = '_';
    fmt(path, sizeof path, "/Users/clawd/Documents/%s", AI->tap->name);
    int d = fs_resolve(path, 0);
    if (d < 0 && create) d = fs_new(fs_resolve("/Users/clawd/Documents", 0), AI->tap->name, 1, 0);
    if (d < 0) return -1;
    int f = fs_child(d, n);
    if (f < 0 && create) f = fs_new(d, n, 0, 0);
    return f;
}
static void h_save(Vm *vm, const u64 *a, u64 *r) {
    u32 len = U(2);
    u8 *src = wasm_ptr(vm, U(1), len);
    if (len && !src) { wasm_trap(vm, "save buffer out of bounds"); return; }
    int f = save_path(vm, U(0), 1);
    if (f < 0) { *r = (u32)-1; return; }
    fs_set(f, (const char *)src, len);
    *r = len;
}
static void h_load(Vm *vm, const u64 *a, u64 *r) {
    int f = save_path(vm, U(0), 0);
    if (f < 0 || !fs[f].data) { *r = (u32)-1; return; }
    u32 max = U(2), c = (u32)fs[f].len < max ? (u32)fs[f].len : max;
    u8 *dst = wasm_ptr(vm, U(1), c);
    if (c && !dst) { wasm_trap(vm, "load buffer out of bounds"); return; }
    if (c) memcpy(dst, fs[f].data, c);
    *r = (u32)fs[f].len;
}
static void h_quit(Vm *vm, const u64 *a, u64 *r) { AI->quit = 1; (void)a; (void)r; }
static void h_width(Vm *vm, const u64 *a, u64 *r) { (void)a; *r = (u32)AI->cw; }
static void h_height(Vm *vm, const u64 *a, u64 *r) { (void)a; *r = (u32)AI->ch; }

static const HostDef api[] = {
    {"window", h_window}, {"clear", h_clear}, {"rect", h_rect}, {"rect_a", h_rect_a}, {"rrect", h_rrect},
    {"circle", h_circle}, {"line", h_line}, {"text", h_text}, {"text_w", h_text_w}, {"blit", h_blit},
    {"light", h_light}, {"key", h_key}, {"event", h_event}, {"mouse", h_mouse}, {"ms", h_ms}, {"rand", h_rand},
    {"say", h_say}, {"notify", h_notify}, {"log", h_log}, {"asset", h_asset}, {"save", h_save}, {"load", h_load},
    {"quit", h_quit}, {"width", h_width}, {"height", h_height},
};

/* ---------------------------------------------------------------- app windows */
static void crash(AppInst *ai) {
    ai->crashed = 1;
    fmt(ai->err, sizeof ai->err, "%s", ai->vm.trap[0] ? ai->vm.trap : "unknown error");
    char b[100];
    fmt(b, sizeof b, "%s: %s", ai->tap->name, ai->err);
    toast("App stopped", b);
    klog("apps: %s crashed: %s", ai->tap->id, ai->err);
    redraw = 1;
}
static void push_ev(AppInst *ai, int t, int x, int y, int z) {
    int n = (ai->eh + 1) & 63;
    if (n == ai->et) return;
    ai->ev[ai->eh][0] = t; ai->ev[ai->eh][1] = x; ai->ev[ai->eh][2] = y; ai->ev[ai->eh][3] = z;
    ai->eh = n;
}
static void app_tick(Proc *p) {
    Win *w = win_get(p->win);
    if (!w || !w->st) return;
    AppInst *ai = w->st;
    if (ai->quit) { win_close(w); return; }
    if (ai->crashed || ticks - ai->last < 3) return;
    u64 dt = (ticks - ai->last) * 10;
    if (dt > 100) dt = 100;
    ai->last = ticks;
    if (wasm_call(&ai->vm, "frame", &dt, 1, 0) == -2) crash(ai);
    ai->mb = 0;
    redraw = 1;
}
static void app_open(Win *w, const char *arg) {
    (void)arg;
    AppInst *ai = kmalloc(sizeof(AppInst));
    if (!ai) return;
    memset(ai, 0, sizeof *ai);
    w->st = ai;
    ai->win = w;
    ai->tap = &taps[apps[w->app].ext - 1];
    ai->cw = ai->tap->w;
    ai->ch = ai->tap->h;
    ai->canvas = kmalloc(ai->cw * ai->ch * 4);
    if (ai->canvas) memset32(ai->canvas, 0, ai->cw * ai->ch);
    ai->last = ticks;
    if (wasm_load(&ai->vm, ai->tap->wasm, ai->tap->wasmlen, api, sizeof api / sizeof api[0])) { crash(ai); return; }
    ai->vm.user = ai;
    if (wasm_call(&ai->vm, "start", 0, 0, 0) == -2) { crash(ai); return; }
    Proc *p = proc_get(w->pid);
    if (p) { p->tick = app_tick; p->state = 0; }
}
static void app_draw(Win *w, int ox, int oy, int cw, int ch) {
    AppInst *ai = w->st;
    if (!ai) return;
    if (ai->canvas) {
        int wd = ai->cw < cw ? ai->cw : cw, ht = ai->ch < ch ? ai->ch : ch;
        for (int y = 0; y < ht; y++) {
            int yy = oy + y;
            if (yy < 0 || yy >= H) continue;
            int x0 = ox < 0 ? -ox : 0, x1 = ox + wd > W ? W - ox : wd;
            if (x1 > x0) memcpy32(bb + yy * W + ox + x0, ai->canvas + y * ai->cw + x0, x1 - x0);
        }
    }
    if (ai->crashed) {
        recta(ox, oy, cw, ch, 0x1A0F14, 200);
        textc(ox + cw / 2, oy + ch / 2 - 30, "This app stopped", 0xFFFFFF);
        textc(ox + cw / 2, oy + ch / 2 - 6, ai->err, 0xFFB4B4);
        textc(ox + cw / 2, oy + ch / 2 + 18, "Close the window and open it again to restart it.", 0xC9C2D2);
    }
}
static void app_click(Win *w, int x, int y) {
    AppInst *ai = w->st;
    if (!ai) return;
    ai->mx = x; ai->my = y; ai->mb = 1;
    push_ev(ai, 2, x, y, 1);
}
static void app_drag(Win *w, int x, int y) {
    AppInst *ai = w->st;
    if (!ai) return;
    ai->mx = x; ai->my = y;
    push_ev(ai, 4, x, y, 0);
}
static void app_key(Win *w, int k) {
    AppInst *ai = w->st;
    if (!ai) return;
    u32 kk = (u32)k;
    if (kk >= 'A' && kk <= 'Z') kk += 32;
    if (kk < 0x300) {
        ai->keyrep[kk] = ai->keyt[kk] && ticks - ai->keyt[kk] < 60;
        ai->keyt[kk] = ticks ? ticks : 1;
    }
    push_ev(ai, 1, k, 0, 0);
}
static void app_close(Win *w) {
    AppInst *ai = w->st;
    if (!ai) return;
    wasm_free(&ai->vm);
    kfree(ai->canvas);
}
