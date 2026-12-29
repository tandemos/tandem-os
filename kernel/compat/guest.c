/* Tandem OS compat - process core: threads, host calls, heap, files, terminal. */
#include "guest.h"
#include "../net.h"

u64 g_ms(void) { return plat_ns() / 1000000; }
u64 g_epoch(void) {
    static u64 base, at; static u32 rev;
    if (!base || rev != clock_rev) {
        rev = clock_rev;
        int y, mo, d, h, m, s;
        rtc_date(&y, &mo, &d); rtc_time(&h, &m, &s);
        int yy = y - (mo <= 2), era = yy / 400, yoe = yy - era * 400, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        i64 days = (i64)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
        base = (u64)(days * 86400 + h * 3600 + m * 60 + s);
        at = plat_ns() / 1000000000;
    }
    return base + plat_ns() / 1000000000 - at;
}

/* ---------------------------------------------------------------- lifecycle */
Guest *g_new(const char *name, int cwd) {
    Guest *g = kmalloc(sizeof *g);
    if (!g) return 0;
    memset(g, 0, sizeof *g);
    if (!sp_init(&g->sp)) { kfree(g); return 0; }
    g->used = 1;
    scpy(g->name, name, sizeof g->name);
    g->cwd = cwd < 0 ? 0 : cwd;
    g->cols = 80; g->rows = 25;
    g->nexttid = 1000;
    g->mmap_at = 0x7F0000000000ull;
    g->t0 = g_ms();
    g->rseed = 1;
    for (int i = 0; i < 3; i++) { g->fd[i].kind = FD_TTY; g->fd[i].flags = i ? 1 : 0; }
    g_thunk(g, "<return>", 0);                            /* slot 0: where guest callbacks return to */
    return g;
}
void g_free_all(Guest *g) {
    if (!g) return;
    if (g->ui) gw_freeall(g);
    glapi_free(g); vk_free(g);
    if (g->os_free) g->os_free(g);
    kfree(g->os_data);
    g_closeall(g);
    for (int i = 0; i < GTHR; i++) kfree(g->th[i]);
    sp_free(&g->sp);
    for (void **p = g->names; p;) { void **n = *p; kfree(p); p = n; }
    kfree(g);
}
const char *g_name(Guest *g, const char *s) {
    void **p = kmalloc((u32)(sizeof(void *) + slen(s) + 1));
    if (!p) return "?";
    *p = g->names;
    g->names = p;
    scpy((char *)(p + 1), s, slen(s) + 1);
    return (char *)(p + 1);
}
/* condition-style waits: the thread re-runs its host function until someone wakes the key */
int g_bind(Guest *g, Thr *t, u64 key, u64 ms) {
    (void)g;
    if (t->cs[4] != key) { t->cs[4] = key; t->cs[5] = 0; t->b0 = g_ms() + 1; }
    else if (t->cs[5]) { t->cs[4] = 0; return 1; }
    else if (ms != ~0ull && g_ms() + 1 - t->b0 >= ms) { t->cs[4] = 0; return 2; }
    block(t);
    return 0;
}
int g_wakekey(Guest *g, u64 key, int n) {
    int w = 0;
    for (int i = 0; i < GTHR && w < n; i++) { Thr *x = g->th[i]; if (x && !x->dead && x->cs[4] == key && !x->cs[5]) { x->cs[5] = 1; w++; } }
    return w;
}
void g_exit(Guest *g, int code) { if (!g->dead) { g->dead = 1; g->code = code; } }
void g_die(Guest *g, const char *f, ...) {
    va_list a;
    va_start(a, f);
    if (!g->err[0]) vfmt(g->err, sizeof g->err, f, a);
    va_end(a);
    g_exit(g, 139);
}
Thr *g_thread(Guest *g, u64 rip, u64 rsp) {
    for (int i = 0; i < GTHR; i++) {
        if (g->th[i] && g->th[i]->dead && i != g->cur) { kfree(g->th[i]); g->th[i] = 0; }
        if (g->th[i]) continue;
        Thr *t = kmalloc(sizeof *t);
        if (!t) return 0;
        memset(t, 0, sizeof *t);
        x64_init(&t->c, &g->sp);
        t->c.rip = rip;
        t->c.r[RSP] = rsp;
        t->id = g->nexttid++;
        g->th[i] = t;
        g->nthr++;
        return t;
    }
    return 0;
}
u64 g_thunk(Guest *g, const char *name, HFn fn) {
    if (fn) for (int i = 1; i < g->nfn; i++) if (g->fn[i] == fn && g->fnname[i] == name) return THUNK_BASE + (u64)i * 16;
    if (g->nfn >= THUNK_MAX) return 0;
    g->fn[g->nfn] = fn;
    g->fnname[g->nfn] = name;
    return THUNK_BASE + (u64)g->nfn++ * 16;
}
HFn g_sym(const Sym *t, const char *name) { for (; t->name; t++) if (!scmp(t->name, name)) return t->fn; return 0; }
u64 g_missing(Guest *g, Thr *t) {
    u32 i = (u32)((t->c.rip - THUNK_BASE) / 16);
    g_die(g, "it needs \"%s\", which Tandem doesn't have yet", i < (u32)g->nfn ? g->fnname[i] : "?");
    return 0;
}
u64 block(Thr *t) { t->act = ACT_BLOCK; if (!t->b0) t->b0 = g_ms() + 1; return 0; }
int waited(Thr *t, u64 ms) { if (!t->b0) { block(t); return ms == 0; } return g_ms() + 1 - t->b0 >= ms; }

/* ---------------------------------------------------------------- calls in and out */
u64 ga(Guest *g, Thr *t, int i) {
    static const u8 sv[6] = {RDI, RSI, RDX, RCX, R8, R9}, wn[4] = {RCX, RDX, R8, R9};
    if (g->os == OS_WIN) return i < 4 ? t->c.r[wn[i]] : x64_ld(&t->c, t->c.r[RSP] + 8 + 8 * i, 8);
    return i < 6 ? t->c.r[sv[i]] : x64_ld(&t->c, t->c.r[RSP] + 8 + 8 * (i - 6), 8);
}
double gd(Guest *g, Thr *t, int i, int fpi) { return t->c.x[g->os == OS_WIN ? i : fpi].D[0]; }
void gretd(Thr *t, double v) { t->c.x[0].D[0] = v; t->c.x[0].q[1] = 0; }
void gretf(Thr *t, float v) { t->c.x[0].q[0] = t->c.x[0].q[1] = 0; t->c.x[0].f[0] = v; }

static const u8 argr[6] = {RDI, RSI, RDX, RCX, R8, R9};
static void setargs(Guest *g, Thr *t, const u64 *a, int n) {
    static const u8 sv[6] = {RDI, RSI, RDX, RCX, R8, R9}, wn[4] = {RCX, RDX, R8, R9};
    for (int i = 0; i < n && i < (g->os == OS_WIN ? 4 : 6); i++) t->c.r[g->os == OS_WIN ? wn[i] : sv[i]] = a[i];
    if (g->os != OS_WIN) t->c.r[RAX] = 0;
}
u64 g_call(Guest *g, Thr *t, u64 fn, const u64 *a, int n, ContFn k, const u64 *ctx) {
    if (t->nct >= 24) { g_die(g, "too many nested callbacks"); return 0; }
    Cont *c = &t->ct[t->nct++];
    c->fn = k;
    c->rsp = t->c.r[RSP];
    c->rip = t->c.rip;
    for (int i = 0; i < 6; i++) c->arg[i] = t->c.r[argr[i]];
    for (int i = 0; i < 4; i++) c->ctx[i] = ctx ? ctx[i] : 0;
    u64 sp = (t->c.r[RSP] - 64) & ~15ull;
    if (g->os == OS_WIN) sp -= 64;
    for (int i = 4; g->os == OS_WIN && i < n && i < 8; i++) x64_st(&t->c, sp + i * 8, a[i], 8);
    sp -= 8;
    x64_st(&t->c, sp, THUNK_BASE, 8);
    setargs(g, t, a, n);
    t->c.r[RSP] = sp;
    t->c.rip = fn;
    t->act = ACT_JUMP;
    return 0;
}
static void finish(Guest *g, Thr *t, u64 v) {
    if (t->act == ACT_BLOCK) { t->blocked = 1; return; }
    t->blocked = 0;
    t->b0 = 0;
    if (t->act == ACT_JUMP || t->act == ACT_RETRY || g->dead || t->dead) return;
    t->c.r[RAX] = v;
    t->c.rip = x64_ld(&t->c, t->c.r[RSP], 8);
    t->c.r[RSP] += 8;
}
static void dispatch(Guest *g, Thr *t) {
    u32 i = (u32)((t->c.rip - THUNK_BASE) / 16);
    t->act = ACT_RET;
    if (i == 0) {
        if (!t->nct) { t->dead = 1; return; }
        Cont c = t->ct[--t->nct];
        t->c.r[RSP] = c.rsp;
        t->c.rip = c.rip;
        for (int k = 0; k < 6; k++) t->c.r[argr[k]] = c.arg[k];        /* so a re-run host function sees its arguments again */
        t->b0 = 0;
        u64 v = c.fn ? c.fn(g, t, t->c.r[RAX], c.ctx) : t->c.r[RAX];
        if (t->act == ACT_RETRY) { t->blocked = 0; return; }        /* rip is the host function again */
        finish(g, t, v);
        return;
    }
    if (i >= (u32)g->nfn || !g->fn[i]) { g_missing(g, t); return; }
    if (g->trace && !t->blocked) klog("[%s:%d] %s(%x, %x, %x, %x)", g->name, t->id, g->fnname[i], (u32)ga(g, t, 0), (u32)ga(g, t, 1), (u32)ga(g, t, 2), (u32)ga(g, t, 3));
    g->syscalls++;
    finish(g, t, g->fn[i](g, t));
}
static void crash(Guest *g, Thr *t) {
    Cpu *c = &t->c;
    if (g->fault && !g->sp.oom && g->fault(g, t)) return;
    static const char *nm[] = {"", "bad memory access", "an instruction Tandem's CPU doesn't know", "division by zero", "", "", "a breakpoint", "an unexpected interrupt", "a jump to nowhere"};
    u8 b[8] = {0};
    sp_get(&g->sp, c->rip, b, 8);
    if (g->sp.oom) g_die(g, "it ran out of memory (%u MiB used)", g->sp.pages / 256);
    else if (c->exc == X_ILL) g_die(g, "%s at %x%08x (%02x %02x %02x %02x %02x %02x)", nm[c->exc], (u32)(c->rip >> 32), (u32)c->rip, b[0], b[1], b[2], b[3], b[4], b[5]);
    else g_die(g, "%s at %x%08x (address %x%08x)", nm[c->exc], (u32)(c->rip >> 32), (u32)c->rip, (u32)(c->fa >> 32), (u32)c->fa);
}
/* one thread, one slice; 1 if it can run again straight away */
static int step(Guest *g, Thr *t, u32 n) {
    if (t->blocked) {
        t->act = ACT_RET;
        if (t->insys) {
            u64 v = g->os == OS_MAC ? mac_syscall(g, t) : linux_syscall(g, t);
            if (t->act == ACT_BLOCK) return 0;
            t->blocked = t->insys = 0; t->b0 = 0;
            if (t->act == ACT_RET) t->c.r[RAX] = v;
        } else { dispatch(g, t); if (t->blocked) return 0; }
        if (t->c.exc && t->c.exc != X_THUNK && t->c.exc != X_SYSCALL) { crash(g, t); return 0; }
    }
    if (g->dead || t->dead) return 0;
    switch (x64_run(&t->c, n)) {
    case X_NONE: return 1;
    case X_THUNK:
        t->c.exc = 0;
        dispatch(g, t);
#ifdef FUZZ_GO_ON                                        /* tools/gputest/apifuzz.sh: bad pointers don't end the test */
        t->c.exc = 0;
#endif
        if (t->c.exc && !g->dead) { crash(g, t); return 0; }
        return !t->blocked;
    case X_SYSCALL: {
        t->c.exc = 0;
        t->act = ACT_RET;
        g->syscalls++;
        u64 v = g->os == OS_LINUX ? linux_syscall(g, t) : g->os == OS_MAC ? mac_syscall(g, t) : (g_die(g, "it makes raw Windows system calls"), 0);
        if (t->act == ACT_BLOCK) { t->blocked = t->insys = 1; return 0; }
        t->b0 = 0;
        if (t->act == ACT_RET) t->c.r[RAX] = v;
        return 1;
    }
    default: crash(g, t); return 0;
    }
}
int g_run(Guest *g, u32 us) {
    u64 end = plat_ns() + us * 1000ull;
    for (;;) {
        net_poll();
        int busy = 0, alive = 0;
        for (int i = 0; i < GTHR && !g->dead; i++) {
            Thr *t = g->th[i];
            if (!t || t->dead) continue;
            alive = 1;
            g->cur = i;
            if (g->tick) g->tick(g);
            for (int k = 0; k < 400; k++) {
                if (!step(g, t, 20000) || g->dead || t->dead) break;
                if (!(k & 3)) net_pump();
                if (t->c.n > 20000 && k > 30 && plat_ns() > end) { busy = 1; break; }
                if (k == 399) busy = 1;
            }
            if (!t->blocked && !t->dead) busy = 1;
        }
        if (g->dead) return 0;
        if (!alive) { g_exit(g, 0); return 0; }
        if (!busy) return 0;
        if (plat_ns() > end) return 1;
    }
}
u64 g_again(Guest *g, Thr *t, u64 r, u64 *cx) { (void)g; (void)r; (void)cx; t->act = ACT_RETRY; return 0; }
u64 g_call_sync(Guest *g, Thr *t, u64 fn, const u64 *a, int n) {
    int depth = t->nct;
    Cpu sv = t->c;
    g_call(g, t, fn, a, n, 0, 0);
    t->act = ACT_RET;
    u64 r = 0;
    for (int k = 0; k < 200000 && !g->dead; k++) {
        int x = x64_run(&t->c, 100000);
        if (x == X_NONE) continue;
        t->c.exc = 0;
        if (x == X_THUNK) {
            if (t->c.rip == THUNK_BASE && t->nct == depth + 1) { r = t->c.r[RAX]; break; }
            dispatch(g, t);
            if (t->blocked) { t->blocked = 0; g_die(g, "a callback tried to wait"); }
        } else if (x == X_SYSCALL) { t->c.exc = 0; u64 v = g->os == OS_MAC ? mac_syscall(g, t) : linux_syscall(g, t); t->c.r[RAX] = v; }
        else { t->c.exc = x; crash(g, t); }
    }
    t->nct = depth;
    sv.n = t->c.n;
    t->c = sv;
    t->act = ACT_RET;
    return r;
}

/* ---------------------------------------------------------------- strings */
void g_s(Guest *g, Thr *t, u64 a, char *b, int n) { (void)g; int i = 0; for (; a && i < n - 1; i++) { b[i] = (char)LD(a + i, 1); if (!b[i] || t->c.exc) break; } b[i] = 0; }
void g_ws(Guest *g, Thr *t, u64 a, char *b, int n) {
    (void)g;
    int i = 0;
    for (; a && i < n - 1; a += 2) {
        u32 c = (u32)LD(a, 2);
        if (!c || t->c.exc) break;
        if (c < 0x80) b[i++] = (char)c;
        else if (c < 0x800) { if (i > n - 3) break; b[i++] = (char)(0xC0 | c >> 6); b[i++] = (char)(0x80 | (c & 63)); }
        else {
            if (i > n - 5) break;
            if (c >= 0xD800 && c < 0xDC00) { u32 d = (u32)LD(a + 2, 2); a += 2; c = 0x10000 + ((c & 0x3FF) << 10) + (d & 0x3FF); b[i++] = (char)(0xF0 | c >> 18); b[i++] = (char)(0x80 | (c >> 12 & 63)); }
            else b[i++] = (char)(0xE0 | c >> 12);
            b[i++] = (char)(0x80 | (c >> 6 & 63)); b[i++] = (char)(0x80 | (c & 63));
        }
    }
    b[i] = 0;
}
u64 g_len(Thr *t, u64 a) { u64 n = 0; while (LD(a + n, 1) && !t->c.exc) n++; return n; }
u64 g_wlen(Thr *t, u64 a) { u64 n = 0; while (LD(a + n * 2, 2) && !t->c.exc) n++; return n; }
void g_puts(Thr *t, u64 a, const char *s) { int i = 0; do STO(a + i, (u8)s[i], 1); while (s[i++]); }
void g_putw(Thr *t, u64 a, const char *s, int max) {             /* UTF-8 in, UTF-16 out, max counts the terminator */
    int o = 0;
    while (*s && o < max - 1) {
        u32 c = (u8)*s++;
        int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (k) c &= 0x3F >> k;
        while (k-- && (*s & 0xC0) == 0x80) c = c << 6 | (*s++ & 63);
        if (c >= 0x10000) { if (o >= max - 2) break; c -= 0x10000; STO(a + o++ * 2, 0xD800 + (c >> 10), 2); c = 0xDC00 + (c & 0x3FF); }
        STO(a + o++ * 2, c, 2);
    }
    if (max > 0) STO(a + o * 2, 0, 2);
}
u64 g_dup(Guest *g, Thr *t, const char *s) { u64 a = g_alloc(g, slen(s) + 1); if (a) g_puts(t, a, s); return a; }

/* ---------------------------------------------------------------- malloc in guest memory */
#define HMAGIC 0x7A4D414C4C4F43ull
static int hclass(u64 n) { int c = 0; while ((32ull << c) < n) c++; return c; }           /* 32, 64, ... */
static u64 gq(Guest *g, u64 a) { u64 v = 0; sp_get(&g->sp, a, &v, 8); return v; }
static void sq(Guest *g, u64 a, u64 v) { sp_poke(&g->sp, a, &v, 8); }
u64 g_alloc(Guest *g, u64 n) {
    if (n > 1ull << 31) return 0;
    u64 need = n + 16;
    if (need > 65536) {
        u64 a = sp_find(&g->sp, 0x610000000000ull, need);
        if (!a || !sp_map(&g->sp, a, need, P_R | P_W)) return 0;
        sq(g, a, n); sq(g, a + 8, HMAGIC ^ 0xFFFF);
        return a + 16;
    }
    int c = hclass(need);
    u64 b = g->hfree[c];
    if (b) { g->hfree[c] = gq(g, b + 16); }
    else {
        u64 sz = 32ull << c;
        if (g->hcur + sz > g->hend) {
            u64 a = sp_find(&g->sp, 0x600000000000ull, 1 << 20);
            if (!a || !sp_map(&g->sp, a, 1 << 20, P_R | P_W)) return 0;
            g->hcur = a; g->hend = a + (1 << 20);
        }
        b = g->hcur;
        g->hcur += sz;
    }
    sq(g, b, n); sq(g, b + 8, HMAGIC);
    return b + 16;
}
u64 g_msize(Guest *g, u64 a) { return a ? gq(g, a - 16) : 0; }
void g_mfree(Guest *g, u64 a) {
    if (!a) return;
    u64 n = gq(g, a - 16), m = gq(g, a - 8);
    if (m == (HMAGIC ^ 0xFFFF)) { sp_unmap(&g->sp, a - 16, n + 16); return; }
    if (m != HMAGIC) return;                                       /* not ours, or already freed */
    int c = hclass(n + 16);
    sq(g, a - 8, 0);
    sq(g, a, g->hfree[c]);
    g->hfree[c] = a - 16;
}
u64 g_realloc(Guest *g, u64 a, u64 n) {
    if (!a) return g_alloc(g, n);
    u64 o = g_msize(g, a);
    if (n + 16 <= 65536 && o + 16 <= 65536 && hclass(n + 16) == hclass(o + 16)) { sq(g, a - 16, n); return a; }
    u64 b = g_alloc(g, n);
    if (!b) return 0;
    u8 buf[512];
    for (u64 i = 0, k = o < n ? o : n; i < k;) { u64 c = k - i > 512 ? 512 : k - i; sp_get(&g->sp, a + i, buf, c); sp_poke(&g->sp, b + i, buf, c); i += c; }
    g_mfree(g, a);
    return b;
}

/* ---------------------------------------------------------------- terminal */
void g_out(Guest *g, const char *s, int n) { if (g->out && n > 0) g->out(g->outctx, s, n); }
static void inpush(Guest *g, char c) { int n = (g->ih + 1) % (int)sizeof g->in; if (n != g->it) { g->in[g->ih] = c; g->ih = n; } }
static int lines(Guest *g) { for (int i = g->it; i != g->ih; i = (i + 1) % (int)sizeof g->in) if (g->in[i] == '\n') return 1; return 0; }
void g_input(Guest *g, int k) {
    if (k == (K_CTRL | 'c')) { if (!g->raw) { g_out(g, "^C\n", 3); g_exit(g, 130); return; } k = 3; }
    if (g->raw) {
        const char *e = k == K_UP ? "\033[A" : k == K_DOWN ? "\033[B" : k == K_RIGHT ? "\033[C" : k == K_LEFT ? "\033[D" : k == K_DEL ? "\033[3~" : 0;
        if (e) { while (*e) inpush(g, *e++); return; }
        if (k & K_CTRL) k = (k & 0xFF) - 96;
        if (k == 8) k = 127;
        if (k == '\n' && g->os != OS_WIN) k = '\r';
        if (k > 0 && k < 256) inpush(g, (char)k);
        return;
    }
    if (k == (K_CTRL | 'd') || (g->os == OS_WIN && k == (K_CTRL | 'z'))) { g->ieof = 1; return; }
    if (k == 8) {
        int p = (g->ih + (int)sizeof g->in - 1) % (int)sizeof g->in;
        if (g->ih != g->it && g->in[p] != '\n') { g->ih = p; if (!g->noecho) g_out(g, "\b \b", 3); }
        return;
    }
    if (k == '\n' || (k >= 32 && k < 127) || k == 9) { inpush(g, (char)k); char c = (char)k; if (!g->noecho) g_out(g, &c, 1); }
}
int g_tty_ready(Guest *g) { return g->ieof || (g->raw ? g->ih != g->it : lines(g)); }

/* ---------------------------------------------------------------- files */
#define E_NOENT 2
#define E_BADF 9
#define E_AGAIN 11
#define E_NOMEM 12
#define E_FAULT 14
#define E_EXIST 17
#define E_NOTDIR 20
#define E_ISDIR 21
#define E_INVAL 22
#define E_MFILE 24
#define E_PIPE 32
void fs_trunc(int n, u32 len) {                                              /* these two are for programs only: the locked folders stay as they are */
    if (guard_locked(n)) return;
    if ((int)len > fs[n].len) { (void)fs_write(n, len, "", 0); return; }
    fs[n].len = (int)len;
    if (fs[n].data) fs[n].data[len] = 0;
}
#define FILEMAX (512ull << 20)
int fs_write(int n, u64 off, const void *d, u32 len) {                        /* 0: it didn't fit, or isn't allowed */
    FNode *f = &fs[n];
    if (off > FILEMAX || len > FILEMAX - off || guard_locked(n)) return 0;
    u64 end = off + len;
    if (!f->data || end + 1 > (u64)f->cap || f->cap == 0) {
        u32 nc = f->cap ? (u32)f->cap * 2 : 512;
        while (nc < end + 1) nc = nc < 32u << 20 ? nc * 2 : nc + nc / 4;
        char *b = kmalloc(nc);
        if (!b) return 0;
        if (f->data) { memcpy(b, f->data, f->len); kfree(f->data); }
        f->data = b;
        f->cap = (int)nc;
    }
    if (off > (u64)f->len) memset(f->data + f->len, 0, off - f->len);
    memcpy(f->data + off, d, len);
    if (end > (u64)f->len) f->len = (int)end;
    f->data[f->len] = 0;
    return 1;
}
static int find_ci(int dir, const char *name) {
    int e = fs_child(dir, name);
    if (e >= 0) return e;
    for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == dir && sieq(fs[i].name, name)) return i;
    return -1;
}
int g_path(Guest *g, const char *p, char *out, int n) {
    char b[256];
    int o = 0;
    if (g->os == OS_WIN) {
        if (starts(p, "\\\\?\\") || starts(p, "\\\\.\\")) p += 4;
        if (p[0] && p[1] == ':') { p += 2; if (*p != '\\' && *p != '/') b[o++] = '/'; }
    }
    for (; *p && o < 255; p++) b[o++] = g->os == OS_WIN && *p == '\\' ? '/' : *p;
    b[o] = 0;
    if (out) scpy(out, b, n);
    if (g->os != OS_WIN) return b[0] ? fs_resolve(b, g->cwd) : -1;
    int cur = b[0] == '/' ? 0 : g->cwd;
    for (char *s = b; *s;) {
        while (*s == '/') s++;
        if (!*s) break;
        char part[48];
        int i = 0;
        while (*s && *s != '/' ) { if (i < 47) part[i++] = *s; s++; }
        part[i] = 0;
        if (!scmp(part, ".")) continue;
        if (!scmp(part, "..")) { cur = fs[cur].parent; continue; }
        if (sieq(part, "C:")) continue;
        cur = find_ci(cur, part);
        if (cur < 0) return -1;
    }
    return cur;
}
int g_mk(Guest *g, const char *p, int dir) {
    char b[256];
    if (g_path(g, p, b, sizeof b) >= 0) return -E_EXIST;
    int l = slen(b);
    while (l > 1 && b[l - 1] == '/') b[--l] = 0;
    int s = l;
    while (s > 0 && b[s - 1] != '/') s--;
    char nm[40];
    scpy(nm, b + s, sizeof nm);
    int par = g->cwd;
    if (s) { b[s] = 0; Guest *gg = g; int os = gg->os; par = g_path(gg, b, 0, 0); (void)os; }
    if (par < 0 || !nm[0]) return -E_NOENT;
    if (!fs[par].dir) return -E_NOTDIR;
    if (guard_new(g->name, par, nm)) return -13;
    int f = fs_new(par, nm, dir, dir ? 0 : "");
    return f < 0 ? -28 : f;
}
int g_newfd(Guest *g, int kind) {
    for (int i = 0; i < GFDS; i++) if (!g->fd[i].kind) { memset(&g->fd[i], 0, sizeof g->fd[i]); g->fd[i].kind = kind; return i; }
    return -E_MFILE;
}
int g_open(Guest *g, const char *p, int fl) {
    int kind = 0;
    if (!scmp(p, "/dev/null") || (g->os == OS_WIN && sieq(p, "NUL"))) kind = FD_NULL;
    else if (!scmp(p, "/dev/zero")) kind = FD_ZERO;
    else if (!scmp(p, "/dev/urandom") || !scmp(p, "/dev/random")) kind = FD_RANDOM;
    else if (!scmp(p, "/dev/tty") || (g->os == OS_WIN && (sieq(p, "CONOUT$") || sieq(p, "CONIN$") || sieq(p, "CON")))) kind = FD_TTY;
    if (kind) { int f = g_newfd(g, kind); if (f >= 0) g->fd[f].flags = fl; return f; }
    if (!scmp(p, "/proc/self/exe")) p = g->exe;
    int n = g_path(g, p, 0, 0);
    if (n < 0) { if (!(fl & 0100)) return -E_NOENT; n = g_mk(g, p, 0); if (n < 0) return n; }
    else if ((fl & 0300) == 0300) return -E_EXIST;
    if (fs[n].dir && (fl & 3)) return -E_ISDIR;
    if ((fl & 0200000) && !fs[n].dir) return -E_NOTDIR;
    if ((fl & 01003) && guard_deny(g->name, n)) return -13;
    int f = g_newfd(g, fs[n].dir ? FD_DIR : FD_FILE);
    if (f < 0) return f;
    g->fd[f].node = n;
    g->fd[f].flags = fl;
    if ((fl & 01000) && (fl & 3)) fs_trunc(n, 0);
    return f;
}
void g_random(Thr *t, u64 a, u64 n) { u8 b[256]; for (u64 i = 0; i < n;) { u64 k = n - i < 256 ? n - i : 256; rand_bytes(b, (u32)k); for (u64 j = 0; j < k; j++) STO(a + i + j, b[j], 1); i += k; } }
void g_dupref(Fd *f) { if (f->kind == FD_SOCK) so_ref(f->sk); if (f->p) { f->p->refs++; if (f->wr) f->p->writers++; else f->p->readers++; } }
static Fd *fdp(Guest *g, int fd) { return fd >= 0 && fd < GFDS && g->fd[fd].kind ? &g->fd[fd] : 0; }
int g_close(Guest *g, int fd) {
    Fd *f = fdp(g, fd);
    if (!f) return -E_BADF;
    for (int i = 0; i < GFDS; i++) if (g->fd[i].kind == FD_EPOLL) for (int k = 0; k < NEP; k++) if (g->fd[i].ep[k].mask && !(g->fd[i].ep[k].mask & 16 && g->os == OS_MAC) && g->fd[i].ep[k].fd == fd) g->fd[i].ep[k].mask = 0;   /* closing takes it out of every epoll or kqueue (mask 16: a Mac user event, whose id isn't a descriptor) */
    if (f->kind == FD_SOCK) so_close(f->sk);
    if (f->p) { if (f->wr) f->p->writers--; else f->p->readers--; if (!--f->p->refs) kfree(f->p); }
    memset(f, 0, sizeof *f);
    return 0;
}
void g_closeall(Guest *g) { for (int i = 0; i < GFDS; i++) g_close(g, i); }
int g_ready(Guest *g, int fd, int wr) {
    Fd *f = fdp(g, fd);
    if (!f) return 1;
    if (f->kind == FD_SOCK) return so_ready(f->sk, wr);
    if (wr) return f->kind != FD_PIPE || f->p->n < 4096;
    switch (f->kind) {
    case FD_TTY: return g_tty_ready(g);
    case FD_PIPE: return f->p->n || !f->p->writers;
    case FD_EVENT: return f->ev != 0;
    case FD_TIMER: return f->ev && g_ms() >= f->ev;
    case FD_EPOLL: return 0;
    }
    return 1;
}
i64 g_read(Guest *g, Thr *t, int fd, u64 buf, u64 n) {
    Fd *f = fdp(g, fd);
    if (!f) return -E_BADF;
    if (!n) return 0;
    if (n > 1 << 24) n = 1 << 24;
    switch (f->kind) {
    case FD_SOCK: return gs_read(g, t, fd, buf, n);
    case FD_TTY: {
        if (!g_tty_ready(g)) { if (f->flags & 04000) return -E_AGAIN; block(t); return 0; }
        u64 k = 0;
        while (k < n && g->it != g->ih) {
            char c = g->in[g->it];
            g->it = (g->it + 1) % (int)sizeof g->in;
            STO(buf + k++, (u8)c, 1);
            if (c == '\n' && !g->raw) break;
        }
        return (i64)k;
    }
    case FD_FILE: {
        FNode *x = &fs[f->node];
        if (f->pos >= (u64)x->len || !x->data) return 0;
        u64 k = x->len - f->pos < n ? x->len - f->pos : n;
        if (!sp_put(&g->sp, buf, x->data + f->pos, k)) return -E_FAULT;
        f->pos += k;
        return (i64)k;
    }
    case FD_DIR: return -E_ISDIR;
    case FD_PIPE: {
        Pipe *p = f->p;
        if (!p->n) { if (!p->writers) return 0; if (f->flags & 04000) return -E_AGAIN; block(t); return 0; }
        u64 k = (u64)p->n < n ? (u64)p->n : n;
        if (!sp_put(&g->sp, buf, p->b, k)) return -E_FAULT;
        memmove(p->b, p->b + k, p->n - k);
        p->n -= (int)k;
        return (i64)k;
    }
    case FD_EVENT: if (!f->ev) { if (f->flags & 04000) return -E_AGAIN; block(t); return 0; } STO(buf, f->ev, 8); f->ev = 0; return 8;
    case FD_TIMER: if (!g_ready(g, fd, 0)) { if (f->flags & 04000) return -E_AGAIN; block(t); return 0; } STO(buf, 1, 8); f->ev = 0; return 8;
    case FD_ZERO: for (u64 i = 0; i < n; i++) STO(buf + i, 0, 1); return (i64)n;
    case FD_RANDOM: g_random(t, buf, n); return (i64)n;
    }
    return 0;
}
i64 g_write(Guest *g, Thr *t, int fd, u64 buf, u64 n) {
    Fd *f = fdp(g, fd);
    if (!f) return -E_BADF;
    if (n > 1 << 24) n = 1 << 24;
    char b[1024];
    if (f->kind == FD_SOCK) return gs_write(g, t, fd, buf, n);
    if (f->kind == FD_PIPE) {
        Pipe *p = f->p;
        if (!p->readers) return -E_PIPE;
        u64 k = sizeof p->b - p->n < n ? sizeof p->b - p->n : n;
        if (!k && n) { if (f->flags & 04000) return -E_AGAIN; block(t); return 0; }
        if (!sp_get(&g->sp, buf, p->b + p->n, k)) return -E_FAULT;
        p->n += (int)k;
        return (i64)k;
    }
    if (f->kind == FD_EVENT) { f->ev += LD(buf, 8); return 8; }
    if (f->kind == FD_DIR) return -E_BADF;
    if (f->kind == FD_FILE) { if (!(f->flags & 3)) return -E_BADF; if (f->flags & 02000) f->pos = fs[f->node].len; }
    for (u64 i = 0; i < n;) {
        u64 k = n - i < sizeof b ? n - i : sizeof b;
        if (!sp_get(&g->sp, buf + i, b, k)) return i ? (i64)i : -E_FAULT;
        if (f->kind == FD_TTY) g_out(g, b, (int)k);
        else if (f->kind == FD_FILE) { if (!fs_write(f->node, f->pos, b, (u32)k)) return i ? (i64)i : -28; f->pos += k; }
        i += k;
    }
    return (i64)n;
}
i64 g_seek(Guest *g, int fd, i64 off, int wh) {
    Fd *f = fdp(g, fd);
    if (!f) return -E_BADF;
    if (f->kind == FD_DIR && !off && !wh) { f->pos = 0; return 0; }
    if (f->kind != FD_FILE) return -29;
    i64 p = wh == 1 ? (i64)f->pos + off : wh == 2 ? fs[f->node].len + off : off;
    if (p < 0) return -E_INVAL;
    f->pos = (u64)p;
    return p;
}

int g_split(const char *s, char av[][160], int max) {
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ') s++;
        if (!*s) break;
        int o = 0, q = 0;
        for (; *s && (q || *s != ' '); s++) {
            if (*s == '"' || (*s == '\'' && q != '"')) { if (!q) { q = *s; continue; } if (q == *s) { q = 0; continue; } }
            if (o < 159) av[n][o++] = *s;
        }
        av[n++][o] = 0;
    }
    return n;
}

/* ---------------------------------------------------------------- what is this file? */
static u32 r32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static const char *kname;
int g_kind(const u8 *d, u32 n) {
    kname = "not a program";
    if (!d || n < 64) return 0;
    if (r32(d) == 0x464C457F) {
        int mach = d[18] | d[19] << 8;
        if (d[4] == 2 && mach == 62) { kname = "Linux program (x86-64)"; return OS_LINUX; }
        kname = mach == 183 ? "Linux program for ARM64" : mach == 3 ? "32-bit Linux program" : "Linux program for another CPU";
        return -1;
    }
    if (d[0] == 'M' && d[1] == 'Z') {
        u32 pe = r32(d + 60);
        if (pe < n - 26 && r32(d + pe) == 0x4550) {
            int mach = d[pe + 4] | d[pe + 5] << 8;
            if (mach == 0x8664) { kname = "Windows program (x86-64)"; return OS_WIN; }
            kname = mach == 0x14C ? "32-bit Windows program" : mach == 0xAA64 ? "Windows program for ARM64" : "Windows program for another CPU";
        } else kname = "DOS program";
        return -1;
    }
    u32 mg = r32(d);
    if (mg == 0xFEEDFACF) {
        if (r32(d + 4) == 0x01000007) { kname = "Mac program (Intel)"; return OS_MAC; }
        kname = "Mac program for Apple silicon only";
        return -1;
    }
    if (mg == 0xBEBAFECA && d[7] < 20) {
        for (int i = 0; i < d[7] && 8 + i * 20 + 20 <= (int)n; i++) if (d[8 + i * 20] == 1 && d[11 + i * 20] == 7) { kname = "Mac program (universal)"; return OS_MAC; }
        kname = "Mac program without an Intel version";
        return -1;
    }
    return 0;
}
const char *g_kindname(const u8 *d, u32 n) { g_kind(d, n); return kname; }
int g_load(Guest *g, const char *path, const u8 *d, u32 n, const char *args) {
    int k = g_kind(d, n);
    if (k <= 0) { fmt(g->err, sizeof g->err, k ? "it is a %s, and Tandem runs 64-bit Intel/AMD programs" : "it is not a Linux, Windows or Mac program", kname); return -1; }
    g->os = k;
    scpy(g->exe, path, sizeof g->exe);
    scpy(g->args, args ? args : "", sizeof g->args);
    int r = k == OS_LINUX ? linux_load(g, d, n) : k == OS_WIN ? win_load(g, d, n) : mac_load(g, d, n);
    if (r && !g->err[0]) scpy(g->err, g->sp.oom ? "there is not enough memory" : "the file is damaged", sizeof g->err);
    return r;
}
