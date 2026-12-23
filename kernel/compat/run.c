/* Tandem OS compat - running Linux, Windows and Mac programs as Tandem processes.
 * Each one is a normal entry in the process table; its tick runs a slice of its code. */
#include "guest.h"

typedef struct { Guest *g; int id, pid, busy, app, mute; u32 t0; void (*done)(void *, int, const char *); void *ctx; } Run;
#define MAXRUN 12
static Run runs[MAXRUN];
static int nextrun = 1, ticking = -1;
static char perr[260];

static Run *byid(int id) { for (int i = 0; i < MAXRUN; i++) if (runs[i].g && runs[i].id == id) return &runs[i]; return 0; }
const char *prog_error(void) { return perr; }
int prog_kind(int n) { return n > 0 && !fs[n].dir ? g_kind((const u8 *)fs[n].data, (u32)fs[n].len) : 0; }
const char *prog_kindname(int n) { return g_kindname((const u8 *)fs[n].data, (u32)fs[n].len); }
static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
int prog_isgui(int n) {                                              /* opens windows, so it needs no Terminal */
    const u8 *d = (const u8 *)fs[n].data;
    u32 len = (u32)fs[n].len;
    int k = prog_kind(n);
    if (k == OS_WIN) { u32 pe = rd32(d + 60); return pe + 94 < len && d[pe + 92] == 2; }
    if (k == OS_MAC) for (u32 i = 32; i + 16 < len && i < 16384; i++) if (d[i] == '/' && (!memcmp(d + i, "/AppKit.fram", 12) || !memcmp(d + i, "/Cocoa.frame", 12))) return 1;
    return 0;
}
static int bundle(int n) {                                           /* Something.app -> the program inside */
    int c, m;
    if (n <= 0 || !fs[n].dir) return n;
    if ((c = fs_child(n, "Contents")) < 0 || (m = fs_child(c, "MacOS")) < 0) return -1;
    for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == m && prog_kind(i)) return i;
    return -1;
}
int prog_find(const char *name, int cwd) {                           /* a path, or a name from /Programs */
    char b[160];
    int f = bundle(fs_resolve(name, cwd));
    if (f > 0 && prog_kind(f)) return f;
    if (sstr(name, "/")) return -1;
    static const char *const ex[3] = {"", ".exe", ".app"};
    int d = fs_resolve("/Programs", 0);
    for (int e = 0; d > 0 && e < 3; e++) { fmt(b, sizeof b, "%s%s", name, ex[e]); for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == d && sieq(fs[i].name, b) && (f = bundle(i)) > 0 && prog_kind(f)) return f; }
    return -1;
}
static void finish(Run *r, int killed) {
    Guest *g = r->g;
    int pid = r->pid;
    char e[260] = "", nm[48];
    scpy(nm, g->name, sizeof nm);
    if (g->err[0] && !killed) fmt(e, sizeof e, "%s stopped: %s.", nm, g->err);
    void (*done)(void *, int, const char *) = r->done;
    void *ctx = r->ctx;
    int code = g->code;
    klog("program %s (pid %d) ended with code %d%s%s after %u host calls, %u KiB", nm, pid, code, e[0] ? ": " : "", g->err, g->syscalls, (u32)g->sp.pages * 4);
    gw_freeall(g);
    g_free_all(g);
    r->g = 0;
    Proc *p = proc_get(pid);
    if (p) { p->win = 0; proc_exit(pid); }
    if (done && !killed) done(ctx, code, e[0] ? e : 0);
    redraw = 1;
}
static void tick(Proc *p) {
    int n = 0;
    for (int i = 0; i < MAXRUN; i++) n += runs[i].g != 0;
    for (int i = 0; i < MAXRUN; i++) {
        Run *r = &runs[i];
        if (!r->g || r->pid != p->pid) continue;
        ticking = i;
        r->busy = r->g->dead ? 0 : g_run(r->g, n > 2 ? 4000 : 8000);
        ticking = -1;
        p->state = r->busy ? 0 : 1;
        if (r->g->dead) finish(r, 0);
        return;
    }
    p->used = 0;
}
int prog_busy(void) {                                                /* also clears up after programs killed from the process list */
    int b = 0;
    for (int i = 0; i < MAXRUN; i++) if (runs[i].g) { Proc *p = proc_get(runs[i].pid); if (!p) { void (*d)(void *, int, const char *) = runs[i].done; void *c = runs[i].ctx; finish(&runs[i], 1); if (d) d(c, 137, "Killed."); } else b |= runs[i].busy && p->state != 2; }
    return b;
}
int prog_start(int n, const char *args, int cwd, void (*out)(void *, const char *, int), void *ctx, void (*done)(void *, int, const char *), int app) {
    char path[160], label[64];
    Run *r = 0;
    perr[0] = 0;
    for (int i = 0; i < MAXRUN; i++) if (!runs[i].g) { r = &runs[i]; break; }
    if (!r) { scpy(perr, "Too many programs are running.", sizeof perr); return 0; }
    if (!guard_start(n, perr, sizeof perr)) return 0;
    fs_path(n, path, sizeof path);
    Guest *g = g_new(fs[n].name, cwd);
    if (!g) { scpy(perr, "There is not enough memory.", sizeof perr); return 0; }
    g->out = out; g->outctx = ctx; g->app = app;
    g->cols = 92; g->rows = 26;
    if (g_load(g, path, (const u8 *)fs[n].data, (u32)fs[n].len, args)) {
        fmt(perr, sizeof perr, "%s can't run: %s.", fs[n].name, g->err);
        klog("%s", perr);
        gw_freeall(g);
        g_free_all(g);
        return 0;
    }
    int mac = g->os == OS_MAC;
    if (mac && !has_pers(PERS_MACH)) mac = 0;
    fmt(label, sizeof label, mac ? "com.tandem.program.%s" : "program-%s.scope", fs[n].name);
    Proc *p = proc_spawn(fs[n].name, label, mac || !has_pers(PERS_TK) ? PERS_MACH : PERS_TK, mac || !has_pers(PERS_TK) ? INIT_LAUNCHD : INIT_TINIT, tick);
    if (!p) { scpy(perr, "The process table is full.", sizeof perr); g_free_all(g); return 0; }
    *r = (Run){g, nextrun++, p->pid, 1, app, 0, ticks, done, ctx};
    klog("program %s: %s, pid %d", path, g_kindname((const u8 *)fs[n].data, (u32)fs[n].len), p->pid);
    return r->id;
}
void prog_input(int id, int k) { Run *r = byid(id); if (r) { g_input(r->g, k); r->busy = 1; } }
void prog_quiet(int id) { Run *r = byid(id); if (r) r->g->noecho = 1; }
int prog_alive(int id) { return byid(id) != 0; }
void prog_size(int id, int cols, int rows) { Run *r = byid(id); if (r) { r->g->cols = cols; r->g->rows = rows; } }
void prog_kill(int id) { Run *r = byid(id); if (!r) return; if (ticking == (int)(r - runs)) { r->g->dead = 1; r->done = 0; return; } finish(r, 1); }

/* started from the desktop: windows appear by themselves, console programs get a Terminal */
static void gdone(void *ctx, int code, const char *err) { (void)ctx; (void)code; if (err) toast("Program stopped", err); }
static void gout(void *ctx, const char *s, int n) { char b[200]; (void)ctx; if (n > 199) n = 199; memcpy(b, s, n); b[n] = 0; while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0; if (n) klog("program output: %s", b); }
Win *prog_open(int n, int app) {
    char l[200], p[160];
    int f = bundle(n);
    if (f <= 0) { toast("Can't open this", "There is no program inside"); return 0; }
    if (!prog_isgui(f)) { fs_path(f, p, sizeof p); fmt(l, sizeof l, "run \"%s\"", p); Win *w = win_open(0, l); if (w && app >= 0) w->own = app + 1; return w; }
    int id = prog_start(f, "", fs_resolve("/Users/clawd", 0), gout, 0, gdone, app);
    if (!id) { toast("Can't run this program", perr); return 0; }
    for (u64 end = plat_ns() + 1500000000ull; plat_ns() < end;) {    /* let it put its first window up */
        Run *r = byid(id);
        if (!r || r->g->dead) break;
        Win *w = win_get(gw_first(r->g));
        if (w) { Proc *q = proc_get(r->pid); if (q) scpy(q->name, fs[f].name, sizeof q->name); return w; }
        int i = (int)(r - runs);
        ticking = i; g_run(r->g, 4000); ticking = -1;
    }
    return 0;
}
/* run to the end and collect the output (for agents); programs that keep going are stopped after a few seconds */
static void sbout(void *ctx, const char *s, int n) { sb_addn(ctx, s, n); }
void prog_capture(int n, const char *args, int cwd, Sb *o) {
    if (prog_isgui(n)) { Win *w = prog_open(n, -1); if (w) sb_fmt(o, "%s opened window %d\n", fs[n].name, w->id); else sb_fmt(o, "%s\n", perr[0] ? perr : "it opened no window"); return; }
    int id = prog_start(n, args, cwd, sbout, o, 0, -1);
    Run *r = byid(id);
    if (!r) { sb_fmt(o, "%s\n", perr); return; }
    r->g->ieof = 1;
    int i = (int)(r - runs);
    ticking = i;
    for (u64 end = plat_ns() + 15000000000ull; !r->g->dead && plat_ns() < end && o->n < 60000;) g_run(r->g, 8000);
    ticking = -1;
    if (!r->g->dead) sb_add(o, "\n[stopped: still running after 15 seconds; use a Terminal window for long programs]\n");
    else if (r->g->err[0]) sb_fmt(o, "%s stopped: %s.\n", fs[n].name, r->g->err);
    else if (r->g->code) sb_fmt(o, "[exit code %d]\n", r->g->code);
    finish(r, 1);
}
void prog_dock(const char *t) {                                      /* /Programs/Dock.txt lines: file|Name|key|RRGGBB */
    while (*t && napps < APP_FOREIGN) {
        char f[4][64];
        for (int i = 0; i < 4; i++) { int k = 0; while (*t && *t != '|' && *t != '\n') { if (k < 63 && *t != '\r') f[i][k++] = *t; t++; } f[i][k] = 0; if (*t == '|') t++; }
        while (*t && *t != '\n') t++;
        if (*t) t++;
        int d = fs_resolve("/Programs", 0), n = d > 0 ? fs_child(d, f[0]) : -1;
        if (n <= 0 || !f[2][0]) continue;
        char *s = kmalloc(130);
        u32 c = 0;
        for (const char *h = f[3]; *h; h++) c = c * 16 + (u32)(*h <= '9' ? *h - '0' : (*h | 32) - 'a' + 10);
        scpy(s, f[1], 64); scpy(s + 65, f[2], 64);
        App *a = &apps[napps++];
        memset(a, 0, sizeof *a);
        a->name = s; a->key = s + 65; a->color = c; a->w = 640; a->h = 480; a->prog = n;
    }
}
