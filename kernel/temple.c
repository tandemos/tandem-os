/* Tandem OS - TempleOS, Terry A. Davis's 64-bit system (public domain), as one of Tandem's kernels. It runs on a PC of its own (rust/pc),
 * wakes up from a frozen picture of itself, and sleeps again when nobody looks at it or talks to it.
 * A small program inside it, started before it was frozen (tools/temple.sh), runs the HolyC that Tandem sends and gives back what it printed. */
#include "pc.h"
#define RAM (512u << 20)
#define MSX 2                                                                  /* it moves half as far as the mouse says */
#define DIR "\\TANDEM\\TEMPLE\\"
u8 *gunzip(const u8 *s, u32 n, u32 max, u32 *len);
static Pc *pc; static u8 *ram, *cd; static void *box; static int asking, bad; static u64 last; static Proc *pr; static u32 *scr; static int sw, sh, wid;
static char err[120]; static int keys[256], kh, kt; static int px_, py_, pb, lost;

int temple_have(void) { static int k = -1; if (k < 0) k = drive_file(DIR "TEMPLE.GZ", 0, 0) != 0 && drive_file(DIR "TEMPLE.ISO", 0, 0) != 0; return k; }
int temple_on(void) { return pc != 0; }
void temple_stop(void) { if (!pc) return; pc = 0; kfree(box); kfree(ram); kfree(cd); box = ram = cd = 0; asking = 0; if (pr) { Proc *p = pr; pr = 0; proc_exit(p->pid); } klog("temple: switched off"); redraw = 1; }
const char *temple_start(void) {
    if (pc) return 0; if (!temple_have()) return "TempleOS isn't on this drive. Your Tandem was built without it.";
    u32 zn = 0, cn = 0, fn = 0; u8 *z = drive_file(DIR "TEMPLE.GZ", &zn, 60u << 20), *f = z ? gunzip(z, zn, 120u << 20, &fn) : 0; kfree(z); cd = f ? drive_file(DIR "TEMPLE.ISO", &cn, 40u << 20) : 0;
    const char *e = 0; if (!f || !cd) e = "TempleOS couldn't be read from the drive. Is the stick still in?";
    else if (!(ram = kmalloc(RAM)) || !(box = kmalloc(pc_size() + 16))) e = "There isn't enough free memory for TempleOS (it takes 512 MB).";
    else {
        memset(ram, 0, RAM); Pc *p = (Pc *)(((uptr)box + 15) & ~(uptr)15); pc_make(p, ram, RAM, cd, cn, 0, 0, FONT);
        if (!pc_wake(p, f, fn)) e = "TempleOS on the drive is damaged."; else { int y, mo, d, h, m, s; rtc_date(&y, &mo, &d); rtc_time(&h, &m, &s); pc_clock(p, (u32)y, (u32)mo, (u32)d, (u32)h, (u32)m, (u32)s); pc = p; }
    }
    kfree(f); if (e) { kfree(ram); kfree(box); kfree(cd); ram = cd = 0; box = 0; return e; }
    bad = 0; kh = kt = 0; lost = 1; last = plat_ns(); pr = proc_spawn("TempleOS", "temple.adam", PERS_TEMPLE, INIT_KERNEL, 0); if (pr) pr->state = 0; klog("temple: awake"); return 0;
}

/* ---- keyboard and mouse */
static void feed(void) {
    static const struct { short k, s; } m[] = {{K_UP, 0x148}, {K_DOWN, 0x150}, {K_LEFT, 0x14B}, {K_RIGHT, 0x14D}, {K_DEL, 0x153}, {27, 1}}; static const char row[] = "qwertyuiop\0\0\0\0asdfghjkl\0\0\0\0\0zxcvbnm";
    if (kt == kh) return; int k = keys[kt], code = 0;
    if (k >= K_F1 && k < K_F1 + 12) code = k - K_F1 < 10 ? 0x3B + k - K_F1 : 0x57 + k - K_F1 - 10; for (int i = 0; i < 6; i++) if (m[i].k == k) code = m[i].s;
    if (k & K_CTRL) { for (int i = 0; i < (int)sizeof row - 1; i++) if (row[i] == (k & 255) && row[i]) code = 0x10 + i; if (code) { pc_key(pc, 0x1D, 1); pc_key(pc, (u32)code, 1); pc_key(pc, (u32)code, 0); pc_key(pc, 0x1D, 0); } kt = (kt + 1) & 255; return; }
    if (code) { pc_key(pc, (u32)(code & 255) | (code & 0x100 ? 0xE000 : 0), 1); pc_key(pc, (u32)(code & 255) | (code & 0x100 ? 0xE000 : 0), 0); kt = (kt + 1) & 255; }
    else if ((k != '\n' && k != '\t' && k != 8 && (k < 32 || k > 126)) || pc_type(pc, (u32)k)) kt = (kt + 1) & 255;
}
static void place(Win *w, int *x, int *y, int *s) { int cw = w->w - 2, ch = w->h - 32; *s = 1; while ((*s + 1) * 640 <= cw && (*s + 1) * 480 <= ch) (*s)++; *x = (cw - 640 * *s) / 2; *y = (ch - 480 * *s) / 2; if (*x < 0) *x = 0; if (*y < 0) *y = 0; }
static void point(Win *w) {                                                   /* its pointer goes where ours is: once into the corner, then by steps */
    int X, Y, s; place(w, &X, &Y, &s); int x = (mx - w->x - 1 - X) / s, y = (my - w->y - 31 - Y) / s; u32 b = ui_held() ? 1 : 0;
    if (x < 0 || y < 0 || x >= 640 || y >= 480) { if (pb) { pb = 0; pc_mouse(pc, 0, 0, 0, 0); } return; }
    if (lost > 0) { pc_mouse(pc, -255, -255, 0, 0); if (++lost > 8) lost = px_ = py_ = 0; return; }
    int dx = x - px_, dy = y - py_; if (dx > 100) dx = 100; if (dx < -100) dx = -100; if (dy > 100) dy = 100; if (dy < -100) dy = -100;
    if (!dx && !dy && (int)b == pb) return; pc_mouse(pc, dx * MSX, dy * MSX, 0, dx || dy ? (u32)pb : b); if (!dx && !dy) pb = (int)b; px_ += dx; py_ += dy;
}

/* ---- running it */
static void run_(void *x) { bad = !pc_run(pc, *(u64 *)x, ~0ull); }
static Win *seen(void) { Win *w = wid ? win_get(wid) : 0; return w && w->used && !w->min ? w : 0; }
int temple_tick(void) {                                                       /* from the main loop. 1: it has work, don't sleep */
    if (!pc) return 0; if (pr && !proc_get(pr->pid)) { pr = 0; temple_stop(); return 0; }
    u64 now = plat_ns(); Win *w = seen(); if (!w && !asking) { last = now; if (pr) pr->state = 1; return 0; } if (pr) pr->state = 0;
    u64 due = now - last; last = now; if (due > 60000000) due = 60000000; u64 c0 = cycles(), lim = asking ? 25000000 : 12000000;
    if (w && w == win_focused()) { static u64 at; if (now - at > 9000000) { at = now; feed(); if (!launcher_open) point(w); } }
    for (u64 did = 0; (asking || did < due) && plat_ns() - now < lim; did += 1000000) { u64 ms = 1000000; if (!guard("TempleOS", run_, &ms)) { scpy(err, "TempleOS crashed. Nothing else in Tandem noticed.", sizeof err); temple_stop(); return 0; } if (bad) { scpy(err, pc_why(pc), sizeof err); temple_stop(); return 0; } }
    if (pr) pr->cpu += (u32)((cycles() - c0) >> 8); static u64 shown; if (w && now - shown > 33000000) { shown = now; redraw = 1; } return 1;
}
/* Run a line of HolyC. What it printed goes to o. 0, or what is wrong. */
const char *temple_ask(const char *code, Sb *o) {
    const char *e = temple_start(); if (e) return e; if (asking) return "TempleOS is still busy with something else."; while (pc_hear(pc) >= 0) {} int n = slen(code); if (n > 4000) return "That is too long. TempleOS takes 4000 letters at once.";
    pc_tell(pc, (const u8 *)code, (u32)n); pc_tell(pc, (const u8 *)"\n\1", 2); asking = 1; u64 end = plat_ns() + 30000000000ull; int c = 0, skip = 0, was = 0;
    while (pc && plat_ns() < end) {
        temple_tick(); plat_poll(); if (!pc) break;
        while ((c = pc_hear(pc)) >= 0) {                                      /* its text has $commands$ in it: colours, links, sizes */
            if (c == 4) { asking = 0; return 0; } if (c == '$') { if (skip && was == '$') sb_add(o, "$"); skip = !skip; was = '$'; continue; } was = c; if (!skip && (c == '\n' || c == '\t' || (c >= 32 && c < 127))) { char b[2] = {(char)c, 0}; sb_add(o, b); }
        }
    }
    if (!pc) return err; asking = 0; return "TempleOS didn't answer in 30 seconds. Look at its window, or type: temple stop";
}
void temple_cmd(int ac, char **av, const char *rest, void (*out)(const char *)) {
    if (!scmp(av[0], "temple")) {
        if (ac > 1 && !scmp(av[1], "stop")) { out(pc ? "TempleOS is switched off.\n" : "TempleOS isn't running.\n"); temple_stop(); return; }
        if (ac > 1 && !scmp(av[1], "status")) { out(!pc ? "TempleOS is asleep on the drive. holyc wakes it up.\n" : seen() ? "TempleOS is awake.\n" : "TempleOS is awake, and dozing until somebody needs it.\n"); return; }
        if (ac > 1) { out("temple           opens TempleOS\ntemple status\ntemple stop\nholyc CODE       runs HolyC in TempleOS, for example: holyc \"%d\\n\",6*7;\n"); return; }
        const char *e = temple_start(); if (e) { out(e); out("\n"); } else win_open(app_find("temple"), 0); return;
    }
    while (*rest == ' ') rest++; if (!*rest) { out("holyc CODE   runs HolyC in TempleOS and shows what it prints.\n\n  holyc \"%d\\n\",6*7;\n  holyc Dir;\n  holyc I64 i;for(i=0;i<5;i++)\"God says %d\\n\",i;\n"); return; }
    Sb s = {0}; const char *e = temple_ask(rest, &s); if (s.b) { out(s.b); if (s.n && s.b[s.n - 1] != '\n') out("\n"); } if (e) { out(e); out("\n"); } kfree(s.b);
}

/* ---- the window */
static void tm_open(Win *w, const char *a) { (void)a; wid = w->id; err[0] = 0; const char *e = temple_start(); if (e) scpy(err, e, sizeof err); lost = 1; if (!scr) scr = kmalloc(640 * 480 * 4); }
static void tm_draw(Win *w, int ox, int oy, int cw, int ch) {
    rect(ox, oy, cw, ch, 0x101018); if (!pc || !scr) { textc(ox + cw / 2, oy + ch / 2 - 20, err[0] ? err : "TempleOS is off.", 0xFFFFFF); button(w, ox, oy, cw / 2 - 60, ch / 2 + 10, 120, "Wake it up", 1, 1); return; }
    u32 z = pc_screen(pc); sw = (int)(z & 0xFFFF); sh = (int)(z >> 16); if (sw > 640 || sh > 480) return; pc_draw(pc, scr, 640, ticks / 30 & 1); int X, Y, s; place(w, &X, &Y, &s);
    for (int r = 0; r < sh * s && Y + r < ch; r++) { int yy = oy + Y + r; if (yy < 0 || yy >= H) continue; const u32 *src = scr + r / s * 640; u32 *d = bb + yy * W; int x0 = ox + X; for (int i = 0; i < sw * s && X + i < cw; i++) if (x0 + i >= 0 && x0 + i < W) d[x0 + i] = src[i / s]; }
}
static void tm_click(Win *w, int x, int y) { if (!pc && hitat(w, x, y) == 1) { err[0] = 0; const char *e = temple_start(); if (e) scpy(err, e, sizeof err); redraw = 1; } }
static void tm_drag(Win *w, int x, int y) { (void)w; (void)x; (void)y; }
static void tm_key(Win *w, int k) { (void)w; int n = (kh + 1) & 255; if (n != kt) { keys[kh] = k; kh = n; } }
static void tm_close(Win *w) { (void)w; wid = 0; }
void temple_register(void) { static const App a = {"temple", "TempleOS", 0x0000A8, 642, 512, tm_open, tm_draw, tm_click, tm_drag, tm_key, tm_close, 0, 0}; if (temple_have() && napps < APP_FOREIGN) apps[napps++] = a; }

_Noreturn void rust_panic(const u8 *m, u32 n) { char b[80]; if (n > 79) n = 79; memcpy(b, m, n); b[n] = 0; klog("rust: something impossible happened in %s", b); __builtin_trap(); }
