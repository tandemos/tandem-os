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
#include "quadhost.h"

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
#define MAXTAP 24
static TApp taps[MAXTAP];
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
    /* a WASI + OpenGL program (miniquad / macroquad): drawn by the software OpenGL ES driver */
    int quad;
    QuadApp qa;
    GLCtx *gl;
    int keyup[8], nkeyup, mouseup;
    int frames;                    /* the first ones load everything, which can take long */
    u32 fdur;                      /* how long its last frame took, in ticks */
    u64 fps_t, fps_busy; int fps_n, fps10, fps_ms10;     /* pictures a second and milliseconds for one, both times 10 */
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

static int replacing; static char inst[100];      /* the install command: may take the place of an app with the same id; what to tell the person */
int tapp_install(const u8 *data, u32 len, const char *origin) {
    int slot = 0; while (slot < ntaps && taps[slot].pkg) slot++;            /* a removed app leaves its place */
    if (slot >= MAXTAP || napps >= APP_FOREIGN) { scpy(inst, "There is no room for more apps.", sizeof inst); return -1; }
    if (len < 8 || memcmp(data, "TAP1", 4)) { klog("apps: %s is not a Tandem app", origin); return -1; }
    if (!guard_app(data, len, origin)) return -1;
    TApp *t = &taps[slot];
    memset(t, 0, sizeof *t);
    t->pkg = kmalloc(len);
    if (!t->pkg) return -1;
    memcpy(t->pkg, data, len);
    t->len = len;
    const u8 *m;
    u32 ml; int old = -1;
    if (!pkg_file(t, "manifest", &m, &ml) || !pkg_file(t, "app.wasm", &t->wasm, &t->wasmlen)) {
        klog("apps: %s has no manifest or app.wasm", origin);
        kfree(t->pkg); t->pkg = 0;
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
    if (!t->id[0] || !t->name[0]) { klog("apps: %s manifest needs id and name", origin); kfree(t->pkg); t->pkg = 0; return -1; }
    for (int a = 0; a < napps; a++)
        if (sieq(apps[a].key, t->id)) {
            if (!replacing || !apps[a].ext) { klog("apps: %s already installed", t->id); scpy(inst, "Tandem already has an app with that id.", sizeof inst); kfree(t->pkg); t->pkg = 0; return -1; }
            for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].app == a) { fmt(inst, sizeof inst, "Close %s first.", apps[a].name); kfree(t->pkg); t->pkg = 0; return -1; }
            old = a;
        }
    if (old >= 0) { TApp *o = &taps[apps[old].ext - 1]; kfree(o->pkg); kfree(o->icon); *o = *t; memset(t, 0, sizeof *t); t = o; }
    const u8 *ic;
    u32 isz;
    if (pkg_file(t, "icon", &ic, &isz) && isz == 48 * 48 * 4) {
        t->icon = kmalloc(isz);
        if (t->icon) memcpy(t->icon, ic, isz);
    }
    int ext = old >= 0 ? apps[old].ext : slot + 1; if (ext > ntaps) ntaps = ext;
    App *ap = old >= 0 ? &apps[old] : &apps[napps++];
    memset(ap, 0, sizeof *ap);
    ap->key = t->id;
    ap->name = t->name;
    ap->color = t->color;
    ap->w = t->w + 2;
    ap->h = t->h + 32;
    ap->open = app_open; ap->draw = app_draw; ap->click = app_click; ap->drag = app_drag;
    ap->onkey = app_key; ap->close = app_close;
    ap->ext = ext;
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
/* The connection of an app: t_asset("@net:...") goes to /Programs/fetch -line, and only to the one address in the manifest (network=...).
 * "ok", "post" and "ws" (PATH, KEY and BODY on lines of their own in the buffer), "send", "recv", "close". On an older Tandem all of them are -1. */
typedef struct { AppInst *ai; int run; Sb in; char to[80]; } Line;
static Line lines_[4];
static void line_out(void *c, const char *s, int n) { Line *l = c; if (l->ai && l->in.n < 400000) sb_addn(&l->in, s, n); }
static void line_done(void *c, int code, const char *err) { Line *l = c; (void)code; (void)err; if (l->ai && l->run) { l->run = 0; sb_addn(&l->in, "C \n", 3); } }
static void line_end(AppInst *ai) { for (int i = 0; i < 4; i++) if (lines_[i].ai == ai) { Line *l = &lines_[i]; int r = l->run; l->run = 0; l->ai = 0; if (r) prog_kill(r); l->in.n = 0; } }
static int net_op(Vm *vm, const char *op, u32 p, u32 n) {
    AppInst *ai = AI; char to[80]; const u8 *m; u32 ml; to[0] = 0; if (pkg_file(ai->tap, "manifest", &m, &ml)) man_val((const char *)m, ml, "network", to, sizeof to); if (!to[0] || !scmp(to, "lan")) return -1;
    for (const char *c = to; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-' || *c == ':')) return -1;
    Line *l = 0; for (int i = 0; i < 4; i++) if (lines_[i].ai == ai) l = &lines_[i]; if (!scmp(op, "ok")) return prog_find("fetch", 0) > 0 && sizeof(void *) == 8 ? 1 : -1;
    if (!scmp(op, "recv")) {
        if (!l || !l->in.n) return 0; int e = 0; while (e < l->in.n && l->in.b[e] != '\n') e++; if (e == l->in.n) return 0; u32 k = (u32)e < n ? (u32)e : n; u8 *d = wasm_ptr(vm, p, k); if (k && !d) { wasm_trap(vm, "net buffer out of bounds"); return 0; }
        memcpy(d, l->in.b, k); memmove(l->in.b, l->in.b + e + 1, (size_t)(l->in.n - e - 1)); l->in.n -= e + 1; return (int)k;
    }
    int post = !scmp(op, "post"), ws = !scmp(op, "ws"), send = !scmp(op, "send"), shut = !scmp(op, "close"); if (!post && !ws && !send && !shut) return -1; if (n > 6000) return -1; if (shut) n = 0; const u8 *d = wasm_ptr(vm, p, n); if (n && !d) { wasm_trap(vm, "net buffer out of bounds"); return 0; }
    if (!l || !l->run) {
        if (!post && !ws) return -1; if (!l) for (int i = 0; i < 4 && !l; i++) if (!lines_[i].ai) l = &lines_[i]; if (!l) return -1; int f = prog_find("fetch", 0); if (f <= 0) return -1;
        char a[100]; fmt(a, sizeof a, "-line %s", to); l->ai = ai; l->in.n = 0; l->run = prog_start(f, a, fs_resolve("/tmp", 0), line_out, l, line_done, -1); if (!l->run) { l->ai = 0; return -1; } prog_quiet(l->run);
    }
    for (const char *c = op; *c; c++) prog_input(l->run, *c); prog_input(l->run, ' '); for (u32 i = 0; i < n; i++) { u8 c = d[i]; prog_input(l->run, c == '\n' ? send ? ' ' : '~' : c < 32 ? ' ' : c); } prog_input(l->run, '\n'); return (int)n;
}
static void h_asset(Vm *vm, const u64 *a, u64 *r) {
    char n[64];
    const u8 *d;
    u32 sz;
    vstr(vm, U(0), n, sizeof n);
    if (!sncmp(n, "@net:", 5)) { *r = (u32)net_op(vm, n + 5, U(1), U(2)); return; }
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
void tapp_cmd(int f, void (*out)(const char *)) {                             /* install FILE.tap while Tandem is running */
    char b[160]; scpy(inst, "It isn't a Tandem app, or Guard stopped it.", sizeof inst); replacing = 1; int n = napps, r = f > 0 && !fs[f].dir && fs[f].data ? tapp_install((const u8 *)fs[f].data, (u32)fs[f].len, fs[f].name) : -1; replacing = 0;
    if (r) { out(inst); out("\n"); return; }
    fmt(b, sizeof b, napps > n ? "%s is in the dock now, until Tandem restarts.\n" : "Done: the new version took the place of the old one, until Tandem restarts.\n", apps[napps - 1].name); out(b); redraw = 1;
}
int tapp_add(const u8 *d, u32 n, const char *from, char *why, int wn) {       /* for poj: install, or replace an older one. 1 if it worked */
    scpy(inst, "It isn't a Tandem app, or Guard stopped it.", sizeof inst); replacing = 1; int r = tapp_install(d, n, from); replacing = 0; redraw = 1;
    if (r) scpy(why, inst, wn);
    return !r;
}
int tapp_remove(const char *id, char *why, int wn) {                          /* out of the dock and out of memory. 1 if it worked */
    int a = 0; while (a < napps && !(apps[a].ext && !scmp(apps[a].key, id))) a++;
    if (a == napps) return 1;
    for (int i = 0; i < MAXW; i++) if (wins[i].used && (wins[i].app == a || wins[i].own == a + 1)) { fmt(why, wn, "Close %s first.", apps[a].name); return 0; }
    TApp *t = &taps[apps[a].ext - 1];
    char fn[80]; fmt(fn, sizeof fn, "/Applications/%s.tap", t->name); int f = fs_resolve(fn, 0); if (f > 0) fs_del(f);
    kfree(t->pkg); kfree(t->icon); memset(t, 0, sizeof *t);
    for (int i = a; i + 1 < napps; i++) apps[i] = apps[i + 1];
    napps--; memset(&apps[napps], 0, sizeof apps[0]);
    for (int i = 0; i < MAXW; i++) if (wins[i].used) { if (wins[i].app > a && wins[i].app < APP_FOREIGN) wins[i].app--; if (wins[i].own > a + 1) wins[i].own--; }
    redraw = 1; return 1;
}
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
/* ---------------------------------------------------------------- WASI + OpenGL programs */
static double q_now(void *c) { (void)c; return (double)plat_ns() / 1e9; }      /* finer than a tick, so movement is smooth */
static u64 q_wall(void *c) {
    (void)c;
    int y, mo, d, h, mi, se;
    rtc_date(&y, &mo, &d); rtc_time(&h, &mi, &se);
    /* days since 1970 (civil from days, Howard Hinnant) */
    int yy = y - (mo <= 2), era = (yy >= 0 ? yy : yy - 399) / 400, yoe = yy - era * 400;
    int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = (long long)era * 146097 + doe - 719468;
    return (u64)(days * 86400 + h * 3600 + mi * 60 + se) * 1000000000ull;
}
static u32 q_rand(void *c) { (void)c; return rnd(); }
static void q_log(void *c, const char *s) { AppInst *ai = c; klog("[%s] %s", ai->tap->id, s); }
static void q_out(void *c, const char *s, int n) {
    AppInst *ai = c;
    char b[200]; int k = n < 199 ? n : 199;
    memcpy(b, s, k); b[k] = 0;
    while (k && (b[k - 1] == '\n' || b[k - 1] == '\r')) b[--k] = 0;
    if (k) klog("[%s] %s", ai->tap->id, b);
}
/* does this program use WASI or WebGL (rather than the small Tandem API)? */
static int wants_quad(const u8 *w, u32 n) {
    for (u32 i = 0; i + 22 < n; i++)
        if (w[i] == 'w' && !memcmp(w + i, "wasi_snapshot_preview1", 22)) return 1;
    return 0;
}
static int q_call(AppInst *ai, const char *name, u64 a, u64 b, u64 c, int n) {
    u64 args[3] = {a, b, c};
    if (ai->crashed) return -1;
    int r = wasm_call(&ai->vm, name, args, n, 0);
    if (r == -2 && !ai->qa.exited) crash(ai);
    return r;
}
/* Tandem's key codes -> miniquad's (GLFW-style) ones */
static u32 q_key(int k) {
    if (k >= 'a' && k <= 'z') return (u32)(k - 32);
    if ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9') || k == ' ' || k == '\'' || k == ',' || k == '-' || k == '.' || k == '/'
        || k == ';' || k == '=' || k == '[' || k == '\\' || k == ']' || k == '`') return (u32)k;
    switch (k) {
    case '\n': return 257; case 27: return 256; case 8: return 259; case 9: return 258;
    case 0x101: return 265; case 0x102: return 264; case 0x103: return 263; case 0x104: return 262; case 0x110: return 290;
    }
    return 0;
}
/* Clawd watches Hollow Hours with you. He only sees the picture: sudden changes scare him, and he doesn't like the dark. */
static struct { u8 g[96]; int have, dark; u32 scare, dim, talk; u8 last; } eye;
static void clawd_line(const char *const *l, int n) { int k = (int)(rnd() % (u32)n); if (k == eye.last) k = (k + 1) % n; eye.last = (u8)k; clawd_say(l[k], 5); eye.talk = ticks; }
static void clawd_look(AppInst *ai) {
    static const char *const boo[] = {"WHAT THE HECK WAS THAT?!", "NOPE NOPE NOPE!", "AAAH! ...did you see that?!", "WHO TURNED THAT ON?!"};
    static const char *const dim[] = {"Did YOU turn that off?", "...why is it so dark in there?", "I don't like this part."};
    static const char *const hum[] = {"I'm fine. I have a shell. I'm fine.", "Is it just me, or is it cold in here?", "You go first. I'll guard the dock.", "Hey, that one looks like me!", "...did you hear that too?", "We could also play Notes. Just saying."};
    int diff = 0, sum = 0; u8 now[96]; const u32 *c = ai->canvas;
    if (!c) return;
    clawd_watching();
    for (int i = 0; i < 96; i++) { u32 p = c[(ai->ch * (i / 12 * 2 + 1) / 16) * ai->cw + ai->cw * (i % 12 * 2 + 1) / 24]; int v = (int)((p >> 16 & 255) * 2 + (p >> 8 & 255) * 5 + (p & 255)) / 8; now[i] = (u8)v; sum += v; diff += v > eye.g[i] ? v - eye.g[i] : eye.g[i] - v; }
    memcpy(eye.g, now, 96);
    if (!eye.have) { eye.have = 1; eye.talk = eye.dim = ticks; eye.scare = ticks; return; }
    eye.dark = sum / 96 < 9 ? eye.dark + 1 : 0;
    if (diff / 96 > 55 && ticks - eye.scare > 2500) { int k = (int)(rnd() % 4); if (k == eye.last) k = (k + 1) % 4; eye.last = (u8)k; clawd_scare(boo[k]); eye.scare = eye.talk = ticks; }
    else if (eye.dark == 6 && ticks - eye.dim > 6000) { clawd_line(dim, 3); eye.dim = ticks; }
    else if (ticks - eye.talk > 7000) clawd_line(hum, 6);
}
static void quad_tick(AppInst *ai) {
    if (ai->frames < 3) { ai->frames++; redraw = 1; if (ai->frames < 3) return; }      /* first let the screen say that it is loading */
    else ai->frames = 4;
    /* keys and buttons Tandem reported as presses come back up a moment later */
    for (int i = 0; i < ai->nkeyup; i++) q_call(ai, "key_up", (u32)ai->keyup[i], 0, 0, 2);
    ai->nkeyup = 0;
    if (ai->mouseup) { ai->mouseup = 0; q_call(ai, "mouse_up", (u32)ai->mx, (u32)ai->my, 0, 3); }
    if (ai->crashed) return;
    u32 t0 = ticks; u64 n0 = plat_ns();
    if (wasm_call(&ai->vm, "frame", 0, 0, 0) == -2) { if (!ai->qa.exited) crash(ai); }
    u64 n1 = plat_ns();
    ai->fdur = ticks - t0;
    ai->fps_n++; ai->fps_busy += n1 - n0;
    if (n1 - ai->fps_t > 1000000000ull) { ai->fps10 = (int)(ai->fps_n * 10000000000ull / (n1 - ai->fps_t)); ai->fps_ms10 = (int)(ai->fps_busy / (u64)ai->fps_n / 100000); ai->fps_t = n1; ai->fps_busy = 0; ai->fps_n = 0; }
    ai->last = ticks;
    if (ai->qa.exited) { ai->quit = 1; return; }
    if (ai->canvas && ai->gl) glsw_present(ai->gl, ai->canvas, ai->cw, ai->ch);
    if (!scmp(ai->tap->id, "hollow")) clawd_look(ai);
    redraw = 1;
}
void fps_cmd(void (*out)(const char *)) {                                      /* how fast the running games are */
    int any = 0; char b[160];
    for (int i = 0; i < MAXW; i++) {
        Win *w = &wins[i]; if (!w->used || apps[w->app].ext < 1 || !w->st) continue;
        AppInst *ai = w->st; if (!ai->quad) continue;
        any = 1; fmt(b, sizeof b, "%s: %d.%d pictures a second, %d.%d ms to make one, %dx%d\n", ai->tap->name, ai->fps10 / 10, ai->fps10 % 10, ai->fps_ms10 / 10, ai->fps_ms10 % 10, ai->cw, ai->ch); out(b);
    }
    if (!any) out("No 3D game is running.\n");
}
static void quad_open(AppInst *ai) {
    ai->quad = 1;
    ai->gl = glsw_new(ai->cw, ai->ch);
    if (!ai->gl) { scpy(ai->vm.trap, "out of memory for its graphics", sizeof ai->vm.trap); crash(ai); return; }
    if (!scmp(ai->tap->id, "hollow")) clawd_say("Ooh, a cozy house game!", 5);
    quad_init(&ai->qa, ai->gl, ai->tap->id, 0);
    { const u8 *m; u32 ml; char v[8]; if (pkg_file(ai->tap, "manifest", &m, &ml)) { man_val((const char *)m, ml, "network", v, sizeof v); ai->qa.lan = !scmp(v, "lan"); } }
    ai->qa.ctx = ai; ai->qa.now = q_now; ai->qa.wall = q_wall; ai->qa.rand = q_rand; ai->qa.log = q_log; ai->qa.out = q_out;
    ai->qa.env[ai->qa.nenv++] = "HOME=/Users/clawd";
    ai->qa.env[ai->qa.nenv++] = "USER=clawd";
    ai->qa.env[ai->qa.nenv++] = "TANDEM=1";
    int nh; const HostDef *h = quad_hosts(&nh);
    ai->vm.user = &ai->qa;
    if (wasm_load(&ai->vm, ai->tap->wasm, ai->tap->wasmlen, h, nh)) { crash(ai); return; }
    ai->vm.budget = 4000000000u;           /* a game's first frame loads everything */
    klog("apps: %s runs as a WASI + OpenGL program (%dx%d)", ai->tap->id, ai->cw, ai->ch);
    if (wasm_call(&ai->vm, "_start", 0, 0, 0) == -2 && !ai->qa.exited) { crash(ai); return; }
}

static void app_tick(Proc *p) {
    Win *w = win_get(p->win);
    if (!w || !w->st) return;
    AppInst *ai = w->st;
    if (ai->quit) { win_close(w); return; }
    /* About 33 pictures a second are enough: the processor rests in between, which keeps a laptop cool. A program that needs longer than that leaves Tandem a fifth of the time. */
    u32 gap = 3;
    static u64 lastns; if (ai->quad && power_now == 2 && w == win_focused() && !ai->crashed) {                /* playing: 60 pictures a second, and all the time there is */
        if (w->min) { ai->last = ticks; return; }
        u64 n = plat_ns(); if (n - lastns < 16300000) return; lastns = n; ai->last = ticks; quad_tick(ai); return;
    }
    if (ai->quad) { gap = ai->fdur < 2 ? 3 - ai->fdur : 1; if (ai->fdur / 4 > gap) gap = ai->fdur / 4; if (w->min) { ai->last = ticks; return; } }
    if (ai->crashed || ticks - ai->last < gap) return;
    u64 dt = (ticks - ai->last) * 10;
    if (dt > 100) dt = 100;
    ai->last = ticks;
    if (ai->quad) { quad_tick(ai); return; }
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
    if (wants_quad(ai->tap->wasm, ai->tap->wasmlen)) quad_open(ai);
    else {
        if (wasm_load(&ai->vm, ai->tap->wasm, ai->tap->wasmlen, api, sizeof api / sizeof api[0])) { crash(ai); return; }
        ai->vm.user = ai;
        if (wasm_call(&ai->vm, "start", 0, 0, 0) == -2) { crash(ai); return; }
    }
    if (ai->crashed) return;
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
    if (ai && ai->quad && !ai->crashed && ai->frames < 4) {
        rect(ox, oy, cw, ch, 0x101018); textb(ox + cw / 2 - 40, oy + ch / 2 - 18, "Loading...", 0xFFFFFF);
        textc(ox + cw / 2, oy + ch / 2 + 8, "This can take a while. Tandem stands still until it is done.", 0x9A94A6);
    }
}
static void app_click(Win *w, int x, int y) {
    AppInst *ai = w->st;
    if (!ai) return;
    ai->mx = x; ai->my = y; ai->mb = 1;
    if (ai->quad) {
        q_call(ai, "mouse_move", (u32)x, (u32)y, 0, 2);
        q_call(ai, "mouse_down", (u32)x, (u32)y, 0, 3);
        ai->mouseup = 1;
        return;
    }
    push_ev(ai, 2, x, y, 1);
}
static void app_drag(Win *w, int x, int y) {
    AppInst *ai = w->st;
    if (!ai) return;
    ai->mx = x; ai->my = y;
    if (ai->quad) { q_call(ai, "mouse_move", (u32)x, (u32)y, 0, 2); return; }
    push_ev(ai, 4, x, y, 0);
}
static void app_key(Win *w, int k) {
    AppInst *ai = w->st;
    if (!ai) return;
    if (ai->quad) {
        u32 code = q_key(k);
        if (code) {
            q_call(ai, "key_down", code, 0, 0, 3);
            if (ai->nkeyup < 8) ai->keyup[ai->nkeyup++] = (int)code;
        }
        if (k >= 32 && k < 127) q_call(ai, "key_press", (u32)k, 0, 0, 1);
        else if (k == '\n') q_call(ai, "key_press", 13, 0, 0, 1);
        return;
    }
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
    quad_close(&ai->qa);
    if (ai->gl) glsw_free(ai->gl);
    if (ai->quad && !scmp(ai->tap->id, "hollow")) { clawd_say(ai->frames > 3 ? "...I still think about that house." : "Phew. Can we play Notes next time?", 5); eye.have = eye.dark = 0; }
    line_end(ai);
    kfree(ai->canvas);
}
int app_gaming(void) { if (fox_gaming() || emu_gaming() || dos_gaming() || craft_gaming() || vr_on()) return 1; Win *w = win_focused(); if (!w || !w->st || apps[w->app].ext < 1) return 0; AppInst *ai = w->st; return ai->quad && !ai->crashed && !ai->quit; }
