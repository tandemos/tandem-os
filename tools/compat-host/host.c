/* Runs Tandem's compat layer as an ordinary Mac command, for fast testing:
 *   build/compat-host [-t] [-i 'input text'] [-k keys] [-s shot.ppm] [-ms N] program [args]
 * The same x64.c/guest.c/linux.c/win.c/mac.c as the kernel, on small stand-ins for the rest of it. */
#include "../../kernel/compat/guest.h"
#undef NULL
typedef struct __sFILE HFILE;
extern HFILE *__stderrp;
int printf(const char *, ...), fprintf(HFILE *, const char *, ...), open(const char *, int, ...), usleep(unsigned);
long read(int, void *, size_t), write(int, const void *, size_t), lseek(int, long, int);
void *mmap(void *, size_t, int, int, int, long);
void exit(int) __attribute__((noreturn));
u64 clock_gettime_nsec_np(int);
int vsnprintf(char *, size_t, const char *, va_list);
void dispatch_apply_f(size_t, void *, void *, void (*)(void *, size_t));      /* the 3D engine's other cores */
static struct { void (*fn)(void *, int); void *a; } spr; static void spr1(void *x, size_t i) { spr.fn(spr.a, (int)i); }
int cores(void) { return 6; } void spread(int n, void (*fn)(void *, int), void *a) { spr.fn = fn; spr.a = a; dispatch_apply_f((size_t)n, 0, 0, spr1); }
volatile u32 ticks;
char cpu_vendor[13], cpu_brand[49];
u32 mem_total, mem_top;
int panicking, agent_input;
void addhit(Win *w, int x, int y, int ww, int hh, int id) {}
int hitat(Win *w, int x, int y) { return -1; }
int style, wallp, app_runtime, launcher_open, clawd_on, redraw, mx, my, napps, boot_mode;
App apps[MAXAPPS];
Win wins[MAXW];
#include "../../kernel/efi/font.inc"
const u8 *font8x16p = font8x16;
u64 cycles(void) { return clock_gettime_nsec_np(8); }
static int zoom = 1;                     /* -z N: the clock runs N times too fast, like a computer N times slower */
static u64 real_ns(void) { ticks = (u32)(cycles() / 10000000); return cycles(); }
u64 plat_ns(void) { static u64 b; if (!b) b = real_ns(); return b + (real_ns() - b) * (u64)zoom; }
void plat_idle(void) { usleep(1000); }
void plat_present_span(const u32 *r, int y, int a, int b) {}
void plat_present_end(void) {}
void ser_puts(const char *s) { write(2, s, slen(s)); }
void klog(const char *f, ...) { char b[400]; va_list a; va_start(a, f); vfmt(b, sizeof b, f, a); va_end(a); fprintf(__stderrp, "%s\n", b); }
void rtc_time(int *h, int *m, int *s) { *h = 12; *m = 34; *s = 56; }
void rtc_date(int *y, int *m, int *d) { *y = 2026; *m = 12; *d = 22; }
void toast(const char *a, const char *b) { fprintf(__stderrp, "[toast] %s: %s\n", a, b); }
Win *win_get(int id) { for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].id == id) return &wins[i]; return 0; }
void win_close_id(int i) {}
u32 accent(void) { return 0xD97757; }
int top_h(void) { return 28; }
int bot_h(void) { return 80; }
void ws_tick(Proc *p) {} void agent_tick(Proc *p) {} void clawd_tick(Proc *p) {}
static int nid = 1;
Win *win_open(int a, const char *arg) { for (int i = 0; i < MAXW; i++) if (!wins[i].used) { Win *w = &wins[i]; memset(w, 0, sizeof *w); w->used = 1; w->id = nid++; w->app = a; w->w = apps[a].w; w->h = apps[a].h; if (apps[a].open) apps[a].open(w, arg); return w; } return 0; }
void win_close(Win *w) { if (!w->used) return; w->used = 0; if (apps[w->app].close) apps[w->app].close(w); }
void win_focus(Win *w) {}
Win *win_focused(void) { for (int i = MAXW - 1; i >= 0; i--) if (wins[i].used) return &wins[i]; return 0; }
static void outfn(void *c, const char *s, int n) { write(1, s, n); }
static u8 *slurp(const char *p, u32 *n) { int f = open(p, 0); if (f < 0) return 0; long l = lseek(f, 0, 2); lseek(f, 0, 0); u8 *b = kmalloc((u32)l + 1); long r = 0, k; while (r < l && (k = read(f, b + r, l - r)) > 0) r += k; *n = (u32)l; return b; }
static void shot(const char *p) {
    for (int i = MAXW - 1; i >= 0; i--) if (wins[i].used) {
        Win *w = &wins[i];
        int cw = w->w - 2, ch = w->h - 32;
        gfx_init(cw, ch);
        unclip();
        rect(0, 0, cw, ch, 0xFFFFFF);
        apps[w->app].draw(w, 0, 0, cw, ch);
        int f = open(p, 0x601, 0644);
        char h[40]; int n = fmt(h, 40, "P6\n%d %d\n255\n", cw, ch);
        write(f, h, n);
        u8 *o = kmalloc(cw * ch * 3);
        for (int k = 0; k < cw * ch; k++) { o[k * 3] = bb[k] >> 16; o[k * 3 + 1] = bb[k] >> 8; o[k * 3 + 2] = bb[k]; }
        write(f, o, cw * ch * 3);
        fprintf(__stderrp, "[shot] \"%s\" %dx%d -> %s\n", w->title, cw, ch, p);
        return;
    }
    fprintf(__stderrp, "[shot] no window\n");
}

int plat_net_open(int i, u8 *m) { return 0; }
int plat_net_link(void) { return 0; }
int plat_net_send(const void *f, int n) { return -1; }
int plat_net_recv(void *f, int m) { return 0; }
int plat_entropy(void *b, u32 n) { for (u32 i = 0; i < n; i++) ((u8 *)b)[i] = (u8)(cycles() * 31 >> 3); return 1; }
int main(int ac, char **av) {
    u64 heap = 1536ull << 20;
    void *h = mmap(0, heap, 3, 0x1002, -1, 0);
    heap_init((uptr)h, (uptr)h + heap);
    W = 1280; H = 800;
    fs_init();
    if (gui_register) gui_register();
    int i = 1, trace = 0, ms = 20000;
    const char *in = 0, *sh = 0, *script = 0;
    for (; i < ac && av[i][0] == '-'; i++) {
        if (av[i][1] == 'l') { extern int net_loss; net_loss = katoi(av[++i]); }
        else if (av[i][1] == 'z') zoom = katoi(av[++i]);
        else if (av[i][1] == 't') trace = 1;
        else if (av[i][1] == 'i') in = av[++i];
        else if (av[i][1] == 's') sh = av[++i];
        else if (av[i][1] == 'm') ms = katoi(av[++i]);
        else if (av[i][1] == 'k') script = av[++i];                  /* c<x>,<y> click; k<char> key; w<ms> wait */
        else if (av[i][1] == 'f') { u32 n; char *e = av[++i], *q = (char *)sstr(e, "="); *q = 0; u8 *d = slurp(q + 1, &n); char dir[128]; int l = 0, last = 0; for (; e[l]; l++) if (e[l] == '/') last = l; scpy(dir, e, last + 1); int at = 0; char part[64]; const char *s = dir; while (*s) { while (*s == '/') s++; int k = 0; while (*s && *s != '/') part[k++] = *s++; part[k] = 0; if (k) at = fs_new(at, part, 1, 0); } int f = fs_new(at, e + last + 1, 0, ""); fs_set(f, (char *)d, (int)n); }
    }
    u32 n;
    u8 *d = slurp(av[i], &n);
    if (!d) { printf("cannot open %s\n", av[i]); return 2; }
    const char *b = av[i];
    for (const char *s = b; *s; s++) if (*s == '/') b = s + 1;
    int pd = fs_new(0, "Programs", 1, 0), f = fs_new(pd, b, 0, "");
    fs_set(f, (char *)d, (int)n);
    char path[160], args[256] = "";
    fmt(path, 160, "/Programs/%s", b);
    for (int k = i + 1, o = 0; k < ac; k++) o += fmt(args + o, 256 - o, "%s%s", o ? " " : "", av[k]);
    Guest *g = g_new(b, fs_resolve("/tmp", 0));
    g->trace = trace;
    g->out = outfn;
    if (g_load(g, path, d, n, args)) { fflush_: fprintf(__stderrp, "%s can't run here: %s.\n", b, g->err); return 126; }
    if (in) { g->noecho = 1; for (; *in; in++) g_input(g, *in == '\\' && in[1] == 'n' ? (in++, '\n') : *in); g->noecho = 0; g->ieof = !script; }
    u64 t0 = g_ms(), next = t0 + 300;
    while (!g->dead && g_ms() - t0 < (u64)ms) {
        if (!g_run(g, 8000)) usleep(500);
        if (script && *script && g_ms() >= next) {
            next = g_ms() + 60;
            Win *w = win_focused();
            char c = *script++;
            if (c == 'c' || c == 'd' || c == 'u' || c == 'm') { int x = katoi(script); while (*script && *script != ',') script++; script++; int y = katoi(script); while (*script && *script != ' ') script++; if (w) { mx = w->x + 1 + x; my = w->y + 31 + y; if (c == 'c' || c == 'd') apps[w->app].click(w, x, y); else apps[w->app].drag(w, x, y); } extern void gui_release(void) __attribute__((weak)); if ((c == 'c' || c == 'u') && gui_release) gui_release(); }
            else if (c == 'k') { int k = *script++; if (k == '^') k = *script == 'U' ? K_UP : *script == 'D' ? K_DOWN : *script == 'L' ? K_LEFT : *script == 'R' ? K_RIGHT : *script == 'E' ? 27 : '\n', script++; if (w && g->gui) apps[w->app].onkey(w, k); else g_input(g, k); }
            else if (c == 'w') { next = g_ms() + katoi(script); while (*script && *script != ' ') script++; }
            else if (c == 'x') { if (w) win_close(w); }
            while (*script == ' ') script++;
        }
    }
    if (sh) shot(sh);
    u64 ins = 0;
    for (int k = 0; k < GTHR; k++) if (g->th[k]) ins += g->th[k]->c.n;
    u64 el = g_ms() - t0;
    if (g->err[0]) fprintf(__stderrp, "%s stopped: %s.\n", b, g->err);
    fprintf(__stderrp, "[%s, exit %d, %u ms, %u M instructions, %u host calls, %u KiB]\n", g->dead ? "ended" : "still running", g->code, (u32)el, (u32)(ins / 1000000), g->syscalls, g->sp.pages * 4);
    int code = g->dead ? g->code : 124;
    g_free_all(g);
    return code;
}
