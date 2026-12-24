/* Tandem OS compat - Mac programs (Intel, or the Intel half of a universal file): Mach-O loader,
 * dynamic linking, and the parts of libSystem that are not plain C library. */
#include "guest.h"
#include "../net.h"

typedef struct { u64 act[33][3]; u64 data, tsd_next, tlv, tlvsz, tlvinit, argv0; u64 inits[64]; int ninit, iinit; } Mac;
#define MC ((Mac *)g->os_data)
#define F(n) static u64 m_##n(Guest *g, Thr *t)
#define UN (void)g; (void)t
static u32 R32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u64 R64(const u8 *p) { return R32(p) | (u64)R32(p + 4) << 32; }
static u32 B32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void pq_(Guest *g, u64 a, u64 v) { sp_poke(&g->sp, a, &v, 8); }
static u64 gq_(Guest *g, u64 a) { u64 v = 0; sp_get(&g->sp, a, &v, 8); return v; }
static u64 err_(Guest *g, Thr *t, i64 r) {                           /* -errno in Linux numbers -> -1 and errno in Mac ones */
    if (r >= 0) return (u64)r;
    int e = (int)-r;
    STO(libc_errno(g, t), (u64)g_macerr(e), 4);
    return ~0ull;
}

/* ---------------------------------------------------------------- threads */
static void tsd(Guest *g, Thr *t) {                                  /* thread-specific data page: keys live at gs:(key * 8) */
    u64 a = sp_find(&g->sp, 0x630000000000ull, 8192);
    sp_map(&g->sp, a, 8192, P_R | P_W);
    t->teb = a;
    t->c.gsb = a;
    pq_(g, a, a);
}
F(pthread_self) { UN; return t->teb; }
F(threadid) { u64 th = A(0), o = A(1); for (int i = 0; i < GTHR; i++) if (g->th[i] && (g->th[i]->teb == th || (!th && g->th[i] == t))) { STO(o, (u64)g->th[i]->id, 8); return 0; } return 3; }
static u64 done(Guest *g, Thr *t, u64 r) { t->h = r; t->dead = 1; g_wakekey(g, t->teb, 99); return 0; }
F(thread_ret) { return done(g, t, t->c.r[RAX]); }
F(pthread_exit) { return done(g, t, A(0)); }
F(pthread_create) {
    u64 sz = A(1) ? LD(A(1) + 8, 8) : 0;
    int det = A(1) ? (int)LD(A(1) + 16, 4) == 2 : 0;
    if (sz < 65536) sz = 512 << 10;
    u64 s = sp_find(&g->sp, 0x700000000000ull, sz + 8192);
    if (!s || !sp_map(&g->sp, s + 4096, sz, P_R | P_W)) return 35;
    Thr *n = g_thread(g, A(2), ((s + 4096 + sz) & ~15ull) - 64);
    if (!n) return 35;
    tsd(g, n);
    n->start = s + 4096; n->param = sz;
    n->c.r[RDI] = A(3);
    n->c.r[RSP] -= 8;
    STO(n->c.r[RSP], g_thunk(g, "<thread end>", m_thread_ret), 8);
    n->altstack = (u64)det;
    STO(A(0), n->teb, 8);
    return 0;
}
F(pthread_join) {
    u64 th = A(0);
    for (int i = 0; i < GTHR; i++) if (g->th[i] && g->th[i]->teb == th) { if (!g->th[i]->dead) return block(t); if (A(1)) STO(A(1), g->th[i]->h, 8); return 0; }
    return 0;
}
F(attr_init) { STO(A(0), 0x54485441, 8); STO(A(0) + 8, 0, 8); STO(A(0) + 16, 1, 4); return 0; }
F(attr_setdetach) { STO(A(0) + 16, A(1), 4); return 0; }
F(attr_setstack) { STO(A(0) + 8, A(1), 8); return 0; }
F(attr_getstack) { u64 v = LD(A(0) + 8, 8); STO(A(1), v ? v : 512 << 10, 8); return 0; }
F(stackaddr) { for (int i = 0; i < GTHR; i++) if (g->th[i] && g->th[i]->teb == A(0)) return g->th[i]->start + g->th[i]->param; return 0; }
F(stacksize) { for (int i = 0; i < GTHR; i++) if (g->th[i] && g->th[i]->teb == A(0)) return g->th[i]->param; return 0; }
/* mutex: +8 owner thread, +12 depth, +16 type */
F(mutexattr_init) { STO(A(0), 0, 8); STO(A(0) + 8, 0, 8); return 0; }
F(mutexattr_settype) { STO(A(0) + 8, A(1), 4); return 0; }
F(mutex_init) { u64 m = A(0); STO(m, 0x4D555458, 8); STO(m + 8, 0, 8); STO(m + 16, A(1) ? LD(A(1) + 8, 4) : 0, 8); return 0; }
static int lock(Thr *t, u64 m) {
    u32 o = (u32)LD(m + 8, 4), ty = (u32)LD(m + 16, 4);
    if (LD(m, 8) == 0x32AAABA2 || LD(m, 8) == 0x32AAABA3) ty = 2;
    if (o && !(o == (u32)t->id && ty == 2)) return 0;
    STO(m + 8, (u64)t->id, 4); STO(m + 12, LD(m + 12, 4) + 1, 4);
    return 1;
}
static void unlock(Thr *t, u64 m) { u32 n = (u32)LD(m + 12, 4); if (n > 1) STO(m + 12, n - 1, 4); else STO(m + 8, 0, 8); }
F(mutex_lock) { return lock(t, A(0)) ? 0 : block(t); }
F(mutex_trylock) { return lock(t, A(0)) ? 0 : 16; }
F(mutex_unlock) { unlock(t, A(0)); return 0; }
F(cond_init) { STO(A(0), 0x434F4E44, 8); return 0; }
static u64 cwait(Guest *g, Thr *t, u64 ms) {                         /* bl_arg: 0 not started, 1 waiting, 2 woken, 3 timed out */
    if (!t->b0) t->bl_arg = 0;
    if (!t->bl_arg) { unlock(t, A(1)); t->bl_arg = 1; }
    if (t->bl_arg == 1) { int r = g_bind(g, t, A(0), ms); if (!r) return 0; t->bl_arg = (u64)r + 1; }
    if (!lock(t, A(1))) return block(t);
    u64 r = t->bl_arg == 3 ? 60 : 0;
    t->bl_arg = 0;
    return r;
}
F(cond_wait) { return cwait(g, t, ~0ull); }
F(cond_timedrel) { return cwait(g, t, LD(A(2), 8) * 1000 + LD(A(2) + 8, 8) / 1000000 + 1); }
F(cond_timed) { u64 at = LD(A(2), 8), now = g_epoch(); return cwait(g, t, t->b0 ? (at > now ? (at - now) * 1000 : 1) + (g_ms() + 1 - t->b0) : at > now ? (at - now) * 1000 : 1); }
F(cond_signal) { g_wakekey(g, A(0), 1); return 0; }
F(cond_broadcast) { g_wakekey(g, A(0), GTHR); return 0; }
F(once) { u64 o = A(0); if (LD(o, 8) == 0x4F4E4345) return 0; STO(o, 0x4F4E4345, 8); u64 fn = A(1); g_call(g, t, fn, 0, 0, 0, 0); return 0; }
F(dispatch_once) { u64 o = A(0), b = A(1); if (LD(o, 8) == ~0ull) return 0; STO(o, ~0ull, 8); g_call(g, t, LD(b + 16, 8), &b, 1, 0, 0); return 0; }
F(key_create) { u64 k = 256 + MC->tsd_next++; if (k > 700) return 35; STO(A(0), k, 8); return 0; }
F(getspecific) { u64 k = A(0); return k < 1024 ? LD(t->teb + k * 8, 8) : 0; }
F(setspecific) { u64 k = A(0); if (k < 1024) STO(t->teb + k * 8, A(1), 8); return 0; }
F(tlv_get) {                                                         /* thread-local variable: must keep every register but rax */
    if (!t->start) t->start = 1;
    u64 b = LD(t->teb + 1023 * 8, 8);
    if (!b) {
        b = g_alloc(g, MC->tlvsz + 64);
        for (u64 i = 0; i < MC->tlvsz; i += 8) STO(b + i, i < MC->tlvinit ? LD(MC->tlv + i, 8) : 0, 8);
        STO(t->teb + 1023 * 8, b, 8);
    }
    return b + LD(t->c.r[RDI] + 16, 8);
}

/* ---------------------------------------------------------------- kernel services */
F(mmap) {
    u64 a = A(0), len = A(1), pr = A(2), fl = A(3);
    u32 p = (pr & 1 ? P_R : 0) | (pr & 2 ? P_R | P_W : 0) | (pr & 4 ? P_X | P_R : 0);
    if (!len) return err_(g, t, -22);
    if (!(fl & 0x10) && (!a || a >> 47 || sp_find(&g->sp, a, len) != a)) a = sp_find(&g->sp, g->mmap_at, len);
    if (!a || !sp_map(&g->sp, a, len, p)) return err_(g, t, -12);
    if (!(fl & 0x1000)) {
        int fd = (int)A(4);
        u64 off = A(5);
        if (fd < 0 || fd >= GFDS || g->fd[fd].kind != FD_FILE) return err_(g, t, -9);
        FNode *f = &fs[g->fd[fd].node];
        if (f->data && off < (u64)f->len) sp_poke(&g->sp, a, f->data + off, f->len - off < len ? f->len - off : len);
    }
    return a;
}
F(munmap) { sp_unmap(&g->sp, A(0), A(1)); return 0; }
F(mprotect) { u64 pr = A(2); return sp_protect(&g->sp, A(0), A(1), (pr & 1 ? P_R : 0) | (pr & 2 ? P_R | P_W : 0) | (pr & 4 ? P_X | P_R : 0)) ? 0 : err_(g, t, -12); }
static void st_(Thr *t, u64 b, int kind, int n) {
    for (int i = 0; i < 144; i += 8) STO(b + i, 0, 8);
    u64 sz = n >= 0 && !fs[n].dir ? (u64)fs[n].len : 0, s = g_epoch();
    STO(b, 1, 4); STO(b + 4, n < 0 ? (kind == FD_PIPE ? 0010600 : 0020620) : fs[n].dir ? 0040755 : 0100755, 2); STO(b + 6, 1, 2); STO(b + 8, (u64)(n + 3), 8);
    STO(b + 16, 501, 4); STO(b + 20, 20, 4);
    for (int i = 32; i <= 80; i += 16) STO(b + i, s, 8);
    STO(b + 96, sz, 8); STO(b + 104, (sz + 511) / 512, 8); STO(b + 112, 4096, 4);
}
F(stat) { char p[256]; g_s(g, t, A(0), p, 256); int n = g_path(g, p, 0, 0); if (n < 0) { if (starts(p, "/dev/")) { st_(t, A(1), FD_NULL, -1); return 0; } return err_(g, t, -2); } st_(t, A(1), 0, n); return 0; }
F(fstat) { u32 fd = (u32)A(0); if (fd >= GFDS || !g->fd[fd].kind) return err_(g, t, -9); Fd *f = &g->fd[fd]; st_(t, A(1), f->kind, f->kind == FD_FILE || f->kind == FD_DIR ? f->node : -1); return 0; }
F(fstatat) { char p[256]; g_s(g, t, A(1), p, 256); int d = (int)A(0), n, sv = g->cwd; if (d >= 0 && d < GFDS && g->fd[d].kind == FD_DIR) g->cwd = g->fd[d].node; n = g_path(g, p, 0, 0); g->cwd = sv; if (n < 0) return err_(g, t, -2); st_(t, A(2), 0, n); return 0; }
F(opendir) { char p[256]; g_s(g, t, A(0), p, 256); int fd = g_open(g, p, 0200000); if (fd < 0) { err_(g, t, fd); return 0; } u64 d = g_alloc(g, 1100); STO(d, (u64)fd, 8); return d; }
F(fdopendir) { u64 d = g_alloc(g, 1100); STO(d, (u32)A(0), 8); return d; }
F(closedir) { g_close(g, (int)LD(A(0), 8)); g_mfree(g, A(0)); return 0; }
static u64 rdir(Guest *g, Thr *t, u64 d, u64 o) {
    int fd = (int)LD(d, 8);
    if (fd < 0 || fd >= GFDS || g->fd[fd].kind != FD_DIR) return 0;
    Fd *f = &g->fd[fd];
    for (; f->pos < MAXF + 2; f->pos++) {
        int i = (int)f->pos - 2;
        if (i >= 0 && (!i || !fs[i].used || fs[i].parent != f->node)) continue;
        const char *nm = i == -2 ? "." : i == -1 ? ".." : fs[i].name;
        STO(o, (u64)(i + 3), 8); STO(o + 8, 0, 8); STO(o + 16, 1048, 2); STO(o + 18, (u64)slen(nm), 2); STO(o + 20, i < 0 || fs[i].dir ? 4 : 8, 1);
        g_puts(t, o + 21, nm);
        f->pos++;
        return o;
    }
    return 0;
}
F(readdir) { return rdir(g, t, A(0), A(0) + 16); }
F(readdir_r) { u64 r = rdir(g, t, A(0), A(1)); STO(A(2), r, 8); return 0; }
F(fcntl) {
    u32 fd = (u32)A(0), c = (u32)A(1);
    if (fd >= GFDS || !g->fd[fd].kind) return err_(g, t, -9);
    Fd *f = &g->fd[fd];
    if (c == 0 || c == 67) { int n = g_newfd(g, f->kind); if (n < 0) return err_(g, t, n); g->fd[n] = *f; g_dupref(f); return (u64)n; }
    if (c == 3) return (u64)((f->flags & 3) | (f->flags & 04000 ? 4 : 0));
    if (c == 4) f->flags = (f->flags & ~04000) | (A(2) & 4 ? 04000 : 0);
    if (c == 50 && (f->kind == FD_FILE || f->kind == FD_DIR)) { char p[200]; fs_path(f->node, p, 200); g_puts(t, A(2), p); }
    return 0;
}
F(dup) { t->c.r[RSI] = 0; return m_fcntl(g, t); }
F(dup2) { u32 a = (u32)A(0), b = (u32)A(1); if (a >= GFDS || b >= GFDS || !g->fd[a].kind) return err_(g, t, -9); if (a != b) { g_close(g, (int)b); g->fd[b] = g->fd[a]; g_dupref(&g->fd[a]); } return b; }
F(pipe) {
    Pipe *p = kmalloc(sizeof *p);
    if (!p) return err_(g, t, -12);
    memset(p, 0, sizeof *p);
    int r = g_newfd(g, FD_PIPE), w = g_newfd(g, FD_PIPE);
    if (r < 0 || w < 0) return err_(g, t, -24);
    g->fd[r].p = g->fd[w].p = p; g->fd[w].wr = 1; p->refs = 2; p->readers = p->writers = 1;
    STO(A(0), (u64)r, 4); STO(A(0) + 4, (u64)w, 4);
    return 0;
}
F(isatty) { u32 fd = (u32)A(0); return fd < GFDS && g->fd[fd].kind == FD_TTY; }
F(ioctl) { u32 c = (u32)A(1); u32 sd = (u32)A(0); if (sd < GFDS && g->fd[sd].kind == FD_SOCK) { Fd *f = &g->fd[sd]; if (c == 0x8004667E) { f->flags = (f->flags & ~04000) | (LD(A(2), 4) ? 04000 : 0); return 0; } if (c == 0x4004667F) { STO(A(2), (u32)so_avail(f->sk), 4); return 0; } return err_(g, t, -25); } if (c == 0x40087468) { STO(A(2), (u64)g->rows, 2); STO(A(2) + 2, (u64)g->cols, 2); STO(A(2) + 4, 0, 4); return 0; } return err_(g, t, -25); }
F(tcgetattr) { u64 a = A(1); u32 fd = (u32)A(0); if (fd >= GFDS || g->fd[fd].kind != FD_TTY) return err_(g, t, -25); for (int i = 0; i < 72; i += 8) STO(a + i, 0, 8); STO(a, 0x2B02, 8); STO(a + 8, 3, 8); STO(a + 16, 0x4B00, 8); STO(a + 24, 0x5CB & ~((g->raw ? 0x180 : 0) | (g->noecho ? 8 : 0)), 8); STO(a + 32 + 16, 1, 1); return 0; }
F(tcsetattr) { u64 l = LD(A(2) + 24, 8); g->raw = !(l & 0x100); g->noecho = !(l & 8); return 0; }
F(cfmakeraw) { u64 a = A(0); STO(a + 24, LD(a + 24, 8) & ~0x58Bull, 8); return 0; }
F(kqueue) { return err_(g, t, g_newfd(g, FD_EPOLL)); }
F(kevent) {
    u32 kq = (u32)A(0);
    if (kq >= GFDS || g->fd[kq].kind != FD_EPOLL) return err_(g, t, -9);
    Fd *k = &g->fd[kq];
    u64 ch = A(1), ev = A(3), ts = A(5);
    int nc = (int)A(2), ne = (int)A(4), n = 0;
    if (!t->b0) for (int i = 0; i < nc; i++) {
        u64 e = ch + i * 32;
        int id = (int)LD(e, 8), fl = (i16)LD(e + 8, 2), s = -1, fr = -1;
        u32 op = (u32)LD(e + 10, 2), ff = (u32)LD(e + 12, 4), m = fl == -1 ? 1 : fl == -2 ? 4 : 16;
        for (int j = 0; j < NEP; j++) { if (k->ep[j].mask && k->ep[j].fd == id && (k->ep[j].mask & 31) == m) s = j; else if (!k->ep[j].mask && fr < 0) fr = j; }
        if (op & 2) { if (s >= 0) k->ep[s].mask = 0; continue; }
        if (op & 1) { if (s < 0) s = fr; if (s < 0) return err_(g, t, -12); k->ep[s].fd = id; k->ep[s].rs = 0; k->ep[s].mask = m | (op & 0x20 ? 64 : 0); k->ep[s].data = LD(e + 24, 8); }
        if (s >= 0 && m == 16 && (ff & 0x01000000)) k->ep[s].mask |= 32;
    }
    for (int j = 0; j < NEP && n < ne; j++) {
        u32 m = k->ep[j].mask;
        if (!m || (m & 16 ? !(m & 32) : !g_ready(g, k->ep[j].fd, m & 4 ? 1 : 0))) continue;
        int sock = !(m & 16) && g->fd[k->ep[j].fd].kind == FD_SOCK;
        if (sock && (m & 64) && !gs_edge(g, k->ep[j].fd, m & 4 ? 1 : 0, &k->ep[j].rs)) continue;
        u64 e = ev + n++ * 32;
        STO(e, (u64)k->ep[j].fd, 8); STO(e + 8, (u64)(m & 1 ? -1 : m & 4 ? -2 : -10), 2); STO(e + 10, sock && (gs_err(g, k->ep[j].fd) || (!(m & 4) && gs_eof(g, k->ep[j].fd))) ? 0x8000 : 0, 2); STO(e + 12, 0, 4); STO(e + 16, 1, 8); STO(e + 24, k->ep[j].data, 8);
        if (m & 16) k->ep[j].mask &= ~32u;
    }
    if (n || !ne) return (u64)n;
    if (ts) { u64 ms = LD(ts, 8) * 1000 + (LD(ts + 8, 8) + 999999) / 1000000; if (!ms || waited(t, ms)) { t->act = ACT_RET; return 0; } }
    return block(t);
}
F(poll) {
    int n = 0, ms = (int)A(2);
    for (u64 i = 0; i < A(1) && i < GFDS; i++) { u64 p = A(0) + i * 8; i32 fd = (i32)LD(p, 4); u32 e = (u32)LD(p + 4, 2), r = 0; if (fd >= 0) { if ((e & 1) && g_ready(g, fd, 0)) r |= 1; if ((e & 4) && g_ready(g, fd, 1)) r |= 4; } STO(p + 6, r, 2); n += r != 0; }
    if (n || !ms) return (u64)n;
    if (ms > 0 && waited(t, (u64)ms)) { t->act = ACT_RET; return 0; }
    return block(t);
}
F(select) {
    u32 r = 0, w = 0, rs = A(1) ? (u32)LD(A(1), 4) : 0, ws = A(2) ? (u32)LD(A(2), 4) : 0;
    int n = 0;
    for (int i = 0; i < 32 && i < (int)A(0); i++) { if ((rs >> i & 1) && g_ready(g, i, 0)) { r |= 1u << i; n++; } if ((ws >> i & 1) && g_ready(g, i, 1)) { w |= 1u << i; n++; } }
    u64 tv = A(4);
    if (!n && (!tv || !waited(t, LD(tv, 8) * 1000 + LD(tv + 8, 4) / 1000))) return block(t);
    t->act = ACT_RET;
    if (A(1)) STO(A(1), r, 4);
    if (A(2)) STO(A(2), w, 4);
    return (u64)n;
}
F(clock_gettime) { u64 ns = plat_ns(), c = A(0); STO(A(1), c ? ns / 1000000000 : g_epoch(), 8); STO(A(1) + 8, ns % 1000000000, 8); return 0; }
F(clock_ns) { UN; return plat_ns(); }
F(gettimeofday) { STO(A(0), g_epoch(), 8); STO(A(0) + 8, plat_ns() / 1000 % 1000000, 4); return 0; }
F(timebase) { STO(A(0), 1, 4); STO(A(0) + 4, 1, 4); return 0; }
F(usleep) { if (!waited(t, ((u32)A(0) + 999) / 1000)) return block(t); t->act = ACT_RET; return 0; (void)g; }
F(sleep) { if (!waited(t, (u32)A(0) * 1000ull)) return block(t); t->act = ACT_RET; return 0; (void)g; }
F(nanosleep) { if (!waited(t, LD(A(0), 8) * 1000 + (LD(A(0) + 8, 8) + 999999) / 1000000)) return block(t); t->act = ACT_RET; return 0; (void)g; }
F(sched_yield) { if (!t->b0) return block(t); return 0; (void)g; }
static u64 sysval(Guest *g, Thr *t, const char *s, u64 v, int sz) {
    u64 o = A(1), n = A(2);
    if (s) { u64 l = (u64)slen(s) + 1; if (o) g_puts(t, o, s); if (n) STO(n, l, 8); return 0; }
    if (o) STO(o, v, sz);
    if (n) STO(n, (u64)sz, 8);
    return 0;
}
F(sysctlbyname) {
    char n[80];
    g_s(g, t, A(0), n, 80);
    if (!scmp(n, "hw.ncpu") || sstr(n, "cpu_max") || !scmp(n, "hw.activecpu") || !scmp(n, "hw.logicalcpu") || !scmp(n, "hw.physicalcpu")) return sysval(g, t, 0, 1, 4);
    if (!scmp(n, "hw.memsize")) return sysval(g, t, 0, 256 << 20, 8);
    if (!scmp(n, "hw.pagesize")) return sysval(g, t, 0, 4096, 8);
    if (!scmp(n, "kern.osproductversion")) return sysval(g, t, "14.0", 0, 0);
    if (!scmp(n, "kern.osrelease")) return sysval(g, t, "23.0.0", 0, 0);
    if (!scmp(n, "kern.ostype")) return sysval(g, t, "Darwin", 0, 0);
    if (!scmp(n, "hw.machine")) return sysval(g, t, "x86_64", 0, 0);
    if (!scmp(n, "machdep.cpu.brand_string")) return sysval(g, t, "Tandem x86-64 software CPU", 0, 0);
    return err_(g, t, -2);
}
F(sysctl) {
    u32 a = (u32)LD(A(0), 4), b = (u32)LD(A(0) + 4, 4);
    u64 o = A(2), n = A(3);
    t->c.r[RSI] = o; t->c.r[RDX] = n;
    if (a == 6 && (b == 3 || b == 25)) return sysval(g, t, 0, 1, 4);
    if (a == 6 && b == 7) return sysval(g, t, 0, 4096, 4);
    if (a == 1 && b == 2) return sysval(g, t, "23.0.0", 0, 0);
    if (a == 1 && b == 1) return sysval(g, t, "Darwin", 0, 0);
    if (a == 1 && b == 10) return sysval(g, t, "tandem", 0, 0);
    if (a == 1 && b == 4) return sysval(g, t, "Darwin Kernel Version 23.0.0: Tandem OS", 0, 0);
    if (a == 6 && b == 1) return sysval(g, t, "x86_64", 0, 0);
    return err_(g, t, -2);
}
F(uname) { static const char *u[5] = {"Darwin", "tandem", "23.0.0", "Tandem OS compat", "x86_64"}; for (int i = 0; i < 5; i++) g_puts(t, A(0) + i * 256, u[i]); return 0; }
F(sysconf) { int n = (int)A(0); UN; return n == 29 ? 4096 : n == 57 || n == 58 ? 1 : n == 5 ? GFDS : n == 3 ? 100 : ~0ull; }
F(getpagesize) { UN; return 4096; }
F(getrlimit) { u64 v = (A(0) & 63) == 8 ? GFDS : 8 << 20; STO(A(1), v, 8); STO(A(1) + 8, v, 8); return 0; }
F(getpid) { UN; return 1000; }
F(getuid) { UN; return 501; }
F(ret0) { UN; return 0; }
F(ret1) { UN; return 1; }
F(enosys) { return err_(g, t, -38); }
F(getprogname) { (void)t; return MC->argv0; }
F(gethostname) { g_puts(t, A(0), "tandem"); return 0; }
F(getentropy) { g_random(t, A(0), A(1)); return 0; (void)g; }
F(setenv) {
    char n[100], v[300], b[410];
    g_s(g, t, A(0), n, 100); g_s(g, t, A(1), v, 300);
    fmt(b, 410, "%s=%s", n, v);
    int l = slen(n), k = 0;
    u64 s;
    for (; (s = LD(g->envp + k * 8, 8)) != 0; k++) { char e[101]; g_s(g, t, s, e, 101); if (!sncmp(e, n, l) && e[l] == '=') { if (A(2)) STO(g->envp + k * 8, g_dup(g, t, b), 8); return 0; } }
    if (k < 60) { STO(g->envp + k * 8, g_dup(g, t, b), 8); STO(g->envp + k * 8 + 8, 0, 8); }
    return 0;
}
F(realpath) { char p[256], q[200]; g_s(g, t, A(0), p, 256); int n = g_path(g, p, 0, 0); if (n < 0) { err_(g, t, -2); return 0; } fs_path(n, q, 200); u64 o = A(1); if (!o) o = g_alloc(g, 1024); g_puts(t, o, q); return o; }
F(basename) { char p[256]; g_s(g, t, A(0), p, 256); int l = slen(p); while (l > 1 && p[l - 1] == '/') p[--l] = 0; int s = l; while (s > 0 && p[s - 1] != '/') s--; return g_dup(g, t, p[0] ? p + (l > 1 ? s : 0) : "."); }
F(dirname) { char p[256]; g_s(g, t, A(0), p, 256); int s = slen(p); while (s > 1 && p[s - 1] == '/') s--; while (s > 0 && p[s - 1] != '/') s--; while (s > 1 && p[s - 1] == '/') s--; p[s] = 0; return g_dup(g, t, s ? p : "."); }
F(execpath) { u64 l = (u64)slen(g->exe) + 1; if (LD(A(1), 4) < l) { STO(A(1), l, 4); return ~0ull; } g_puts(t, A(0), g->exe); return 0; }
F(NSGetX) { (void)t; u32 i = (u32)((t->c.rip - THUNK_BASE) / 16); const char *n = g->fnname[i]; return MC->data + (sstr(n, "Argc") ? 0x80 : sstr(n, "Argv") ? 0x88 : 0x90); }
F(dlopen) { UN; return 0; }

F(sigaction) { u64 s = A(0); if (!s || s > 32) return err_(g, t, -22); u64 *a = MC->act[s]; if (A(2)) { STO(A(2), a[0], 8); STO(A(2) + 8, a[1], 8); } if (A(1)) { a[0] = LD(A(1), 8); a[1] = LD(A(1) + 8, 8); } return 0; }
F(signal) { u64 s = A(0); if (!s || s > 32) return ~0ull; u64 o = MC->act[s][0]; MC->act[s][0] = A(1); MC->act[s][1] = 0; return o; }
F(sigaltstack) { if (A(1)) { STO(A(1), t->sigmask, 8); STO(A(1) + 8, 32768, 8); STO(A(1) + 16, t->sigmask ? 0 : 4, 4); } if (A(0)) t->sigmask = LD(A(0) + 16, 4) & 4 ? 0 : LD(A(0), 8); (void)g; return 0; }
static const u8 mgr[16] = {RAX, RBX, RCX, RDX, RDI, RSI, RBP, RSP, R8, R9, R10, R11, R12, R13, R14, R15};
static u64 sigret(Guest *g, Thr *t, u64 r, u64 *cx) {
    u64 m = cx[0];
    (void)g; (void)r;
    for (int i = 0; i < 16; i++) t->c.r[mgr[i]] = LD(m + 16 + i * 8, 8);
    t->c.rip = LD(m + 144, 8);
    x64_setflags(&t->c, LD(m + 152, 8));
    for (int i = 0; i < 16; i++) { t->c.x[i].q[0] = LD(m + 184 + 168 + i * 16, 8); t->c.x[i].q[1] = LD(m + 192 + 168 + i * 16, 8); }
    t->act = ACT_JUMP;
    return 0;
}
static int fault(Guest *g, Thr *t) {                                 /* a crash becomes a signal if the program handles it */
    int e = t->c.exc, sig = e == X_DIV ? 8 : e == X_ILL ? 4 : e == X_INT3 ? 5 : 11;
    u64 *ac = MC->act[sig], sp = t->c.r[RSP] - 128, si, uc, m;
    if (ac[0] < 2) return 0;
    if (ac[1] >> 32 & 1 && t->sigmask) sp = t->sigmask + 32768;
    m = (sp - 1024) & ~63ull; uc = m - 64; si = uc - 128;
    t->c.exc = 0;
    for (u64 a = si; a < m + 1024; a += 8) STO(a, 0, 8);
    if (t->c.exc) return 0;
    STO(m, e == X_DIV ? 0 : 14, 2); STO(m + 4, 4, 4); STO(m + 8, t->c.fa, 8);
    for (int i = 0; i < 16; i++) { STO(m + 16 + i * 8, t->c.r[mgr[i]], 8); STO(m + 184 + 168 + i * 16, t->c.x[i].q[0], 8); STO(m + 192 + 168 + i * 16, t->c.x[i].q[1], 8); }
    STO(m + 144, t->c.rip, 8); STO(m + 152, x64_flags(&t->c), 8); STO(m + 160, 0x2B, 8);
    STO(uc + 40, 712, 8); STO(uc + 48, m, 8);
    STO(si, sig, 4); STO(si + 8, sig == 11 ? 1 : 1, 4); STO(si + 24, sig == 11 ? t->c.fa : t->c.rip, 8);
    t->c.r[RSP] = si;
    u64 a[3] = {(u64)sig, si, uc}, cx[4] = {m, 0, 0, 0};
    t->act = ACT_RET;
    g_call(g, t, ac[0], a, 3, sigret, cx);
    return 1;
}

/* err(3), getopt(3) and other BSD bits */
static u64 warnf(Guest *g, Thr *t, int fix, int use_errno, int quit) {
    char b[160];
    Sb s = {0};
    g_s(g, t, MC->argv0, b, 160);
    sb_fmt(&s, "%s: ", b);
    u64 f = A(fix - 1);
    if (f) { Va v = va_args(g, t, fix, 0); g_fmt(&v, f, 0, &s); }
    if (use_errno) { sb_add(&s, f ? ": " : ""); int e = (int)LD(libc_errno(g, t), 4); sb_add(&s, e == 2 ? "No such file or directory" : e == 21 ? "Is a directory" : e == 13 ? "Permission denied" : e == 20 ? "Not a directory" : e == 17 ? "File exists" : "error"); }
    sb_add(&s, "\n");
    g_out(g, s.b, s.n);
    kfree(s.b);
    return quit ? g_runexit(g, t, (int)A(0)) : 0;
}
F(err) { return warnf(g, t, 2, 1, 1); }
F(errx) { return warnf(g, t, 2, 0, 1); }
F(warn) { return warnf(g, t, 1, 1, 0); }
F(warnx) { return warnf(g, t, 1, 0, 0); }
#define OPTARG (MC->data + 0x100)
#define OPTIND (MC->data + 0x108)
#define OPTERR (MC->data + 0x110)
#define OPTOPT (MC->data + 0x118)
#define OPTRST (MC->data + 0x120)
#define OPTPOS (MC->data + 0x128)
static u64 optfail(Guest *g, Thr *t, const char *m, int c) { char b[200], n[120]; g_s(g, t, MC->argv0, n, 120); if (LD(OPTERR, 4)) { int l = fmt(b, 200, "%s: %s -- %c\n", n, m, c); g_out(g, b, l); } STO(OPTOPT, c, 4); return '?'; }
F(getopt) {
    int ac = (int)A(0), i = (int)LD(OPTIND, 4);
    u64 av = A(1), pos = LD(OPTPOS, 8);
    char o[256];
    g_s(g, t, A(2), o, 256);
    if (LD(OPTRST, 4) || i == 0) { if (!i) i = 1; pos = 0; STO(OPTRST, 0, 4); }
    if (!pos) {
        u64 a = i < ac ? LD(av + i * 8, 8) : 0;
        if (!a || LD(a, 1) != '-' || !LD(a + 1, 1)) { STO(OPTIND, i, 4); STO(OPTPOS, 0, 8); return ~0ull; }
        if (LD(a + 1, 1) == '-' && !LD(a + 2, 1)) { STO(OPTIND, i + 1, 4); STO(OPTPOS, 0, 8); return ~0ull; }
        pos = a + 1;
    }
    int c = (int)LD(pos++, 1);
    const char *f = c == ':' ? 0 : o;
    while (f && *f && *f != c) f++;
    if (!f || !*f) { if (!LD(pos, 1)) { i++; pos = 0; } STO(OPTIND, i, 4); STO(OPTPOS, pos, 8); return optfail(g, t, "illegal option", c); }
    if (f[1] == ':') {
        if (LD(pos, 1)) { STO(OPTARG, pos, 8); i++; }
        else if (f[2] == ':') { STO(OPTARG, 0, 8); i++; }
        else { i++; if (i >= ac) { STO(OPTIND, i, 4); STO(OPTPOS, 0, 8); if (o[0] == ':') return ':'; return optfail(g, t, "option requires an argument", c); } STO(OPTARG, LD(av + i * 8, 8), 8); i++; }
        pos = 0;
    } else { STO(OPTARG, 0, 8); if (!LD(pos, 1)) { i++; pos = 0; } }
    STO(OPTIND, i, 4); STO(OPTPOS, pos, 8);
    return (u64)c;
}
F(getopt_long) {
    int ac = (int)A(0), i = (int)LD(OPTIND, 4);
    u64 av = A(1), a = i < ac && i > 0 ? LD(av + i * 8, 8) : 0;
    if (LD(OPTPOS, 8) || !a || LD(a, 1) != '-' || LD(a + 1, 1) != '-' || !LD(a + 2, 1)) return m_getopt(g, t);
    char w[128];
    g_s(g, t, a + 2, w, 128);
    char *eq = (char *)sstr(w, "=");
    int nl = eq ? (int)(eq - w) : slen(w);
    for (u64 o = A(3), nm; (nm = LD(o, 8)) != 0; o += 32) {
        char n[80];
        g_s(g, t, nm, n, 80);
        if (sncmp(n, w, nl) || slen(n) != nl) continue;
        i++;
        STO(OPTARG, 0, 8);
        if (LD(o + 8, 4)) { if (eq) STO(OPTARG, a + 2 + nl + 1, 8); else if (LD(o + 8, 4) == 1) { if (i >= ac) { STO(OPTIND, i, 4); return '?'; } STO(OPTARG, LD(av + i * 8, 8), 8); i++; } }
        STO(OPTIND, i, 4);
        if (A(4)) STO(A(4), (o - A(3)) / 32, 4);
        if (LD(o + 16, 8)) { STO(LD(o + 16, 8), LD(o + 24, 4), 4); return 0; }
        return LD(o + 24, 4);
    }
    STO(OPTIND, i + 1, 4);
    char b[200];
    int l = fmt(b, 200, "unrecognized option `--%s'\n", w);
    g_out(g, b, l);
    return '?';
}
F(mbrtowc) {
    u64 s = A(1), n = A(2);
    if (!s) return 0;
    if (!n) return (u64)-2ll;
    u32 c = (u32)LD(s, 1);
    int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if ((u64)k >= n) return (u64)-2ll;
    if (k) c &= 0x3F >> k;
    for (int i = 1; i <= k; i++) c = c << 6 | (LD(s + i, 1) & 63);
    if (A(0)) STO(A(0), c, 4);
    return c ? (u64)k + 1 : 0;
}
F(wcrtomb) { u32 c = (u32)A(1); u64 s = A(0); if (c < 0x80) { STO(s, c, 1); return 1; } if (c < 0x800) { STO(s, 0xC0 | c >> 6, 1); STO(s + 1, 0x80 | (c & 63), 1); return 2; } if (c < 0x10000) { STO(s, 0xE0 | c >> 12, 1); STO(s + 1, 0x80 | (c >> 6 & 63), 1); STO(s + 2, 0x80 | (c & 63), 1); return 3; } STO(s, 0xF0 | c >> 18, 1); STO(s + 1, 0x80 | (c >> 12 & 63), 1); STO(s + 2, 0x80 | (c >> 6 & 63), 1); STO(s + 3, 0x80 | (c & 63), 1); return 4; }
F(wcwidth) { u32 c = (u32)A(0); UN; return !c ? 0 : c < 32 || (c >= 0x7F && c < 0xA0) ? ~0ull : c >= 0x1100 && (c <= 0x115F || (c >= 0x2E80 && c <= 0xFF60)) ? 2 : 1; }
F(strtonum) {
    char b[64];
    g_s(g, t, A(0), b, 64);
    i64 v = 0; int neg = 0; char *p = b;
    if (*p == '-') { neg = 1; p++; }
    int ok = *p != 0;
    for (; *p; p++) { if (*p < '0' || *p > '9') ok = 0; v = v * 10 + (*p - '0'); }
    if (neg) v = -v;
    const char *e = !ok ? "invalid" : v < (i64)A(1) ? "too small" : v > (i64)A(2) ? "too large" : 0;
    if (A(3)) STO(A(3), e ? g_dup(g, t, e) : 0, 8);
    return e ? 0 : (u64)v;
}
F(nl_langinfo) { int n = (int)A(0); return g_dup(g, t, n == 0 ? "UTF-8" : n == 1 ? "%a %b %e %X %Y" : n == 57 ? "md" : ""); }
F(localeconv) { u64 a = MC->data + 0x400; u64 e = MC->data + 0x3F0; if (!LD(a, 8)) { STO(e, 0, 1); STO(e + 2, '.', 1); STO(e + 3, 0, 1); for (int i = 0; i < 80; i += 8) STO(a + i, e, 8); STO(a, e + 2, 8); STO(a + 80, ~0ull, 8); STO(a + 88, ~0ull, 8); } return a; }
F(abort) { UN; g_die(g, "it called abort()"); return 0; }
F(raise) { int s = (int)A(g->fnname[(t->c.rip - THUNK_BASE) / 16][0] == 'r' ? 0 : 1); if (s == 0 || s == 16 || s == 23) return 0; g_exit(g, 128 + s); return 0; }
F(chkstk) { UN; return t->c.r[RAX]; }
F(crash) { UN; g_die(g, "it crashed on purpose (a failed check)"); return 0; }

static u64 m_sincosf(Guest *g, Thr *t) { float v = t->c.x[0].f[0]; (void)g; t->c.x[0].f[0] = (float)km_sin(v); t->c.x[0].f[1] = (float)km_cos(v); return 0; }      /* two decimals in one register */
static u64 m_sincos(Guest *g, Thr *t) { double v = t->c.x[0].D[0]; (void)g; t->c.x[0].D[0] = km_sin(v); t->c.x[1].D[0] = km_cos(v); return 0; }
static const Sym mac_syms[] = {
    {"pthread_self", m_pthread_self}, {"pthread_threadid_np", m_threadid}, {"pthread_create", m_pthread_create}, {"pthread_join", m_pthread_join}, {"pthread_exit", m_pthread_exit}, {"pthread_detach", m_ret0}, {"pthread_kill", m_ret0}, {"pthread_equal", m_ret0}, {"pthread_main_np", m_ret1}, {"pthread_setname_np", m_ret0}, {"pthread_sigmask", m_ret0}, {"pthread_set_qos_class_self_np", m_ret0},
    {"pthread_attr_init", m_attr_init}, {"pthread_attr_destroy", m_ret0}, {"pthread_attr_setdetachstate", m_attr_setdetach}, {"pthread_attr_setstacksize", m_attr_setstack}, {"pthread_attr_getstacksize", m_attr_getstack}, {"pthread_get_stackaddr_np", m_stackaddr}, {"pthread_get_stacksize_np", m_stacksize},
    {"pthread_mutexattr_init", m_mutexattr_init}, {"pthread_mutexattr_settype", m_mutexattr_settype}, {"pthread_mutexattr_destroy", m_ret0}, {"pthread_mutex_init", m_mutex_init}, {"pthread_mutex_destroy", m_ret0}, {"pthread_mutex_lock", m_mutex_lock}, {"pthread_mutex_trylock", m_mutex_trylock}, {"pthread_mutex_unlock", m_mutex_unlock},
    {"pthread_cond_init", m_cond_init}, {"pthread_cond_destroy", m_ret0}, {"pthread_condattr_init", m_ret0}, {"pthread_cond_wait", m_cond_wait}, {"pthread_cond_timedwait_relative_np", m_cond_timedrel}, {"pthread_cond_timedwait", m_cond_timed}, {"pthread_cond_signal", m_cond_signal}, {"pthread_cond_broadcast", m_cond_broadcast}, {"pthread_once", m_once}, {"dispatch_once", m_dispatch_once}, {"pthread_key_create", m_key_create}, {"pthread_key_delete", m_ret0}, {"pthread_getspecific", m_getspecific}, {"pthread_setspecific", m_setspecific}, {"_tlv_bootstrap", m_tlv_get},
    {"mmap", m_mmap}, {"munmap", m_munmap}, {"mprotect", m_mprotect}, {"madvise", m_ret0}, {"stat", m_stat}, {"lstat", m_stat}, {"stat64", m_stat}, {"lstat64", m_stat}, {"fstat", m_fstat}, {"fstat64", m_fstat}, {"fstatat64", m_fstatat}, {"fstatat", m_fstatat},
    {"opendir", m_opendir}, {"fdopendir", m_fdopendir}, {"closedir", m_closedir}, {"readdir", m_readdir}, {"readdir_r", m_readdir_r}, {"fcntl", m_fcntl}, {"dup", m_dup}, {"dup2", m_dup2}, {"pipe", m_pipe}, {"isatty", m_isatty}, {"ioctl", m_ioctl}, {"tcgetattr", m_tcgetattr}, {"tcsetattr", m_tcsetattr}, {"cfmakeraw", m_cfmakeraw}, {"kqueue", m_kqueue}, {"kevent", m_kevent}, {"poll", m_poll}, {"select", m_select},
    {"clock_gettime", m_clock_gettime}, {"clock_gettime_nsec_np", m_clock_ns}, {"mach_absolute_time", m_clock_ns}, {"mach_continuous_time", m_clock_ns}, {"gettimeofday", m_gettimeofday}, {"mach_timebase_info", m_timebase}, {"usleep", m_usleep}, {"sleep", m_sleep}, {"nanosleep", m_nanosleep}, {"sched_yield", m_sched_yield}, {"pthread_yield_np", m_sched_yield},
    {"sysctl", m_sysctl}, {"sysctlbyname", m_sysctlbyname}, {"uname", m_uname}, {"sysconf", m_sysconf}, {"getpagesize", m_getpagesize}, {"getrlimit", m_getrlimit}, {"setrlimit", m_ret0}, {"getpid", m_getpid}, {"getppid", m_ret1}, {"getuid", m_getuid}, {"geteuid", m_getuid}, {"getgid", m_getuid}, {"getegid", m_getuid}, {"issetugid", m_ret0}, {"chmod", m_ret0}, {"fchmod", m_ret0}, {"chown", m_ret0}, {"fsync", m_ret0}, {"umask", m_ret0}, {"sigaltstack", m_sigaltstack}, {"sigaction", m_sigaction}, {"signal", m_signal}, {"setpriority", m_ret0}, {"notify_is_valid_token", m_ret0}, {"xpc_date_create_from_current", m_ret0},
    {"kill", m_raise}, {"raise", m_raise}, {"execve", m_enosys}, {"execv", m_enosys}, {"execvp", m_enosys}, {"fork", m_enosys}, {"vfork", m_enosys}, {"posix_spawn", m_enosys}, {"posix_spawnp", m_enosys}, {"wait4", m_enosys}, {"waitpid", m_enosys}, {"readlink", m_enosys}, {"ptrace", m_enosys}, {"sendfile", m_enosys}, {"chroot", m_enosys}, {"flock", m_ret0}, {"setpgid", m_ret0}, {"setsid", m_ret0}, {"setuid", m_ret0}, {"setgid", m_ret0}, {"setgroups", m_ret0}, {"statfs64", m_enosys},
    {"__sincosf_stret", m_sincosf}, {"__sincos_stret", m_sincos}, {"getprogname", m_getprogname}, {"setprogname", m_ret0}, {"gethostname", m_gethostname}, {"getentropy", m_getentropy}, {"setenv", m_setenv}, {"realpath", m_realpath}, {"basename", m_basename}, {"dirname", m_dirname}, {"_NSGetExecutablePath", m_execpath}, {"_NSGetArgc", m_NSGetX}, {"_NSGetArgv", m_NSGetX}, {"_NSGetEnviron", m_NSGetX}, {"dlopen", m_dlopen}, {"dlsym", m_dlopen}, {"dlerror", m_dlopen}, {"dladdr", m_ret0},
    {"err", m_err}, {"errx", m_errx}, {"warn", m_warn}, {"warnx", m_warnx}, {"getopt", m_getopt}, {"getopt_long", m_getopt_long}, {"mbrtowc", m_mbrtowc}, {"mbtowc", m_mbrtowc}, {"wcrtomb", m_wcrtomb}, {"wcwidth", m_wcwidth}, {"strtonum", m_strtonum}, {"nl_langinfo", m_nl_langinfo}, {"localeconv", m_localeconv}, {"__mb_cur_max", m_ret1}, {"___mb_cur_max", m_ret1}, {"compat_mode", m_ret1}, {"setlinebuf", m_ret0}, {"__chkstk_darwin", m_chkstk}, {"___chkstk_darwin", m_chkstk}, {"dyld_stub_binder", m_crash}, {"terminate", m_abort}, {"_ZSt9terminatev", m_abort}, {"objc_autorelease_dummy", m_ret0}, {"atexit_b", m_ret0}, {"os_log_type_enabled", m_ret0}, {"_os_log_impl", m_ret0}, {"_os_log_default", m_ret0},
    {0, 0}
};

/* ---------------------------------------------------------------- linking */
static u32 rtype(u32 c) {                                            /* same bits as libc.c's __maskrune */
    static const char *pun = "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
    u32 r = 0, a = (c | 32) >= 'a' && (c | 32) <= 'z', d = c >= '0' && c <= '9';
    if (a) r |= 0x100 | (c & 32 ? 0x1000 : 0x8000);
    if (d) r |= 0x400 | (c - '0');
    if (d || ((c | 32) >= 'a' && (c | 32) <= 'f')) r |= 0x10000;
    if (c < 32 || c == 127) r |= 0x200; else r |= 0x40000;
    if (c > 32 && c < 127) r |= 0x800;
    if (c == ' ' || (c >= 9 && c <= 13)) r |= 0x4000;
    if (c == ' ' || c == 9) r |= 0x20000;
    for (const char *p = pun; c && *p; p++) if ((u32)*p == c) r |= 0x2000;
    return r;
}
static void mkdata(Guest *g) {                                       /* variables programs import by name */
    u64 d = sp_find(&g->sp, 0x640000000000ull, 16384);
    sp_map(&g->sp, d, 16384, P_R | P_W);
    MC->data = d;
    for (int i = 0; i < 3; i++) pq_(g, d + i * 8, g_fileptr(g, i));   /* stdin, stdout, stderr */
    pq_(g, d + 0x20, 0x5AFEC0DE00114455ull);                          /* stack guard */
    pq_(g, d + 0x28, 0x203);                                          /* mach_task_self_ */
    pq_(g, d + 0x108, 1); pq_(g, d + 0x110, 1);                       /* optind, opterr */
    u64 r = d + 0x1000;                                               /* _DefaultRuneLocale */
    sp_poke(&g->sp, r, "RuneMagA", 8); sp_poke(&g->sp, r + 8, "UTF-8", 6);
    for (u32 i = 0; i < 128; i++) {
        u32 v = rtype(i), lo = (u32)lower((int)i), up = i >= 'a' && i <= 'z' ? i - 32 : i;
        sp_poke(&g->sp, r + 60 + i * 4, &v, 4); sp_poke(&g->sp, r + 1084 + i * 4, &lo, 4); sp_poke(&g->sp, r + 2108 + i * 4, &up, 4);
    }
    for (u32 i = 128; i < 256; i++) { sp_poke(&g->sp, r + 1084 + i * 4, &i, 4); sp_poke(&g->sp, r + 2108 + i * 4, &i, 4); }
}
static u64 resolve(Guest *g, const char *s) {
    char b[200];
    u64 d = MC->data;
    if (*s == '_') s++;
    static const struct { const char *n; int o; } dt[] = {{"__stdinp", 0}, {"__stdoutp", 8}, {"__stderrp", 16}, {"__stack_chk_guard", 0x20}, {"mach_task_self_", 0x28}, {"environ", 0x90}, {"__progname", 0x98}, {"optarg", 0x100}, {"optind", 0x108}, {"opterr", 0x110}, {"optopt", 0x118}, {"optreset", 0x120}, {"_DefaultRuneLocale", 0x1000}, {"__mb_cur_max", 0x130}, {"vm_page_size", 0x138}, {"signgam", 0x140}, {"__dso_handle", 0x148}};
    for (u32 i = 0; i < sizeof dt / sizeof *dt; i++) if (!scmp(s, dt[i].n)) return d + dt[i].o;
    u64 o = mac_objc(g, s);
    if (o) return o;
    scpy(b, s, sizeof b);
    char *dl = (char *)sstr(b, "$");
    if (dl && !starts(b, "OBJC_")) *dl = 0;
    HFn f = g_sym(sock_syms, b);
    if (!f) f = g_sym(msock_syms, b);
    if (!f) f = g_sym(mac_syms, b);
    if (!f) f = g_sym(libc_syms, b);
    if (f) { for (int i = 1; i < g->nfn; i++) if (g->fn[i] == f && !scmp(g->fnname[i], b)) return THUNK_BASE + (u64)i * 16; }
    return g_thunk(g, g_name(g, b), f ? f : g_missing);
}
static u64 uleb(const u8 **p, const u8 *e) { u64 v = 0; int s = 0; while (*p < e) { u8 b = *(*p)++; if (s < 64) v |= (u64)(b & 127) << s; s += 7; if (!(b & 128)) break; } return v; }
static i64 sleb(const u8 **p, const u8 *e) { u64 v = 0; int s = 0; u8 b = 0; while (*p < e) { b = *(*p)++; if (s < 64) v |= (u64)(b & 127) << s; s += 7; if (!(b & 128)) break; } if ((b & 64) && s < 64) v |= ~0ull << s; return (i64)v; }
typedef struct { u64 va, off, vs, fs; } Seg;
static void binds(Guest *g, const u8 *p, const u8 *e, const Seg *sg, int ns, int lazy) {
    const char *sym = "";
    u64 seg = 0, off = 0;
    i64 add = 0;
#define BIND() do { if (seg < (u64)ns && off + 8 <= sg[seg].vs) { u64 v = resolve(g, sym); pq_(g, sg[seg].va + off, v ? v + (u64)add : 0); } } while (0)
    while (p < e) {
        int op = *p & 0xF0, im = *p++ & 15;
        switch (op) {
        case 0x00: if (!lazy) return; break;
        case 0x10: case 0x30: break;
        case 0x20: uleb(&p, e); break;
        case 0x40: sym = (const char *)p; while (p < e && *p) p++; p++; break;
        case 0x50: break;
        case 0x60: add = sleb(&p, e); break;
        case 0x70: seg = (u64)im; off = uleb(&p, e); break;
        case 0x80: off += uleb(&p, e); break;
        case 0x90: BIND(); off += 8; break;
        case 0xA0: BIND(); off += 8 + uleb(&p, e); break;
        case 0xB0: BIND(); off += 8 + (u64)im * 8; break;
        case 0xC0: { u64 n = uleb(&p, e), sk = uleb(&p, e); while (n-- && !g->dead) { BIND(); off += 8 + sk; } break; }
        default: return;
        }
    }
}
static int fixups(Guest *g, const u8 *d, u32 n, u64 base, const Seg *sg, int ns) {   /* LC_DYLD_CHAINED_FIXUPS */
    if (n < 28) return -1;
    u32 so = R32(d + 4), io = R32(d + 8), yo = R32(d + 12), ni = R32(d + 16), fm = R32(d + 20);
    if (so + 4 > n || yo > n || ni > 20000) return -1;
    u64 *im = kmalloc(ni * 8 + 8);
    if (!im) return -1;
    for (u32 i = 0; i < ni; i++) {
        u32 z = fm == 1 ? 4 : fm == 2 ? 8 : 16, w = io + i * z, nm;
        i64 ad = 0;
        if (w + z > n) { kfree(im); return -1; }
        if (fm == 3) { nm = (u32)(R64(d + w) >> 32); ad = (i64)R64(d + w + 8); } else { nm = R32(d + w) >> 9; if (fm == 2) ad = (i32)R32(d + w + 4); }
        if (yo + nm >= n) { kfree(im); return -1; }
        u64 v = resolve(g, (const char *)d + yo + nm);
        im[i] = v ? v + (u64)ad : 0;
    }
    u32 cs = R32(d + so);
    for (u32 s = 0; s < cs && s < (u32)ns; s++) {
        u32 o = R32(d + so + 4 + s * 4);
        if (!o) continue;
        const u8 *q = d + so + o;
        u32 psz = q[4] | q[5] << 8, pf = q[6] | q[7] << 8, pc = q[20] | q[21] << 8;
        u64 va = sg[s].va;
        if (pf != 2 && pf != 6) { fmt(g->err, sizeof g->err, "it uses a linking format (%u) Tandem doesn't know", pf); kfree(im); return -1; }
        for (u32 pg = 0; pg < pc; pg++) {
            u32 st = q[22 + pg * 2] | q[23 + pg * 2] << 8;
            if (st == 0xFFFF) continue;
            for (u64 a = va + (u64)pg * psz + st;;) {
                u64 v = gq_(g, a), nx = v >> 51 & 0xFFF;
                if (v >> 63) { u32 or_ = (u32)(v & 0xFFFFFF); pq_(g, a, or_ < ni ? im[or_] + (v >> 24 & 255) : 0); }
                else pq_(g, a, (v & 0xFFFFFFFFFull) + (pf == 6 ? base : 0) + ((v >> 36 & 255) << 56));
                if (!nx) break;
                a += nx * 4;
            }
        }
    }
    kfree(im);
    return 0;
}

static u64 main_k(Guest *g, Thr *t, u64 r, u64 *cx) { (void)cx; return g_runexit(g, t, (int)r); }
F(start) {
    u64 a[4] = {(u64)g->argc, g->argv, g->envp, 0};
    if (MC->iinit < MC->ninit) return g_call(g, t, MC->inits[MC->iinit++], a, 4, g_again, 0);
    return g_call(g, t, g->entry, a, 4, main_k, 0);
}
int mac_load(Guest *g, const u8 *d, u32 n) {
    if (B32(d) == 0xCAFEBABE) {                                       /* universal: use the Intel slice */
        u32 k = B32(d + 4), i = 0;
        for (; i < k; i++) if (B32(d + 8 + i * 20) == 0x01000007) break;
        u32 o = B32(d + 16 + i * 20), l = B32(d + 20 + i * 20);
        if (i == k || o > n || l > n - o) return -1;
        d += o; n = l;
    }
    g->os_data = kmalloc(sizeof(Mac));
    if (!g->os_data) return -1;
    memset(g->os_data, 0, sizeof(Mac));
    g->fault = fault;
    g->os_free = mac_objc_free;
    libc_init(g);
    mkdata(g);
    u32 nc = R32(d + 16);
    Seg sg[32];
    int ns = 0;
    u64 base = 0, eoff = ~0ull, uentry = 0;
    const u8 *p = d + 32, *info = 0, *chain = 0, *symt = 0, *dyst = 0;
    u32 chsz = 0;
    for (u32 i = 0; i < nc && p + 8 <= d + n; i++, p += R32(p + 4)) {
        u32 c = R32(p) & 0x7FFFFFFF;
        if (R32(p + 4) < 8) return -1;
        if (c == 0x19 && ns < 32) {
            Seg *s = &sg[ns++];
            s->va = R64(p + 24); s->vs = R64(p + 32); s->off = R64(p + 40); s->fs = R64(p + 48);
            u32 pr = R32(p + 60);
            if (!s->off && s->fs) base = s->va;
            if (!s->vs || !pr) continue;
            if (s->off + s->fs > n || s->vs > 1ull << 31) return -1;
            if (!sp_map(&g->sp, s->va, s->vs, (pr & 1 ? P_R : 0) | (pr & 2 ? P_R | P_W : 0) | (pr & 4 ? P_X | P_R : 0)) || !sp_poke(&g->sp, s->va, d + s->off, s->fs)) return -1;
            if (s->va + s->vs > g->imgend) g->imgend = s->va + s->vs;
            u32 nsec = R32(p + 64);
            for (u32 k = 0; k < nsec; k++) {
                const u8 *q = p + 72 + k * 80;
                u32 ty = R32(q + 64) & 255;
                u64 a = R64(q + 32), z = R64(q + 40);
                if (ty == 9 || ty == 0x16) for (u64 x = 0; x < z && MC->ninit < 64; x += ty == 9 ? 8 : 4) MC->inits[MC->ninit++] = a + x | (ty == 9 ? 0 : 1ull << 63);
                if (ty == 0x11 || ty == 0x12) { if (!MC->tlv) MC->tlv = a; if (ty == 0x11) MC->tlvinit = a + z - MC->tlv; MC->tlvsz = a + z - MC->tlv; }
            }
        } else if (c == 0x22) info = p;
        else if (c == 0x34) { chain = d + R32(p + 8); chsz = R32(p + 12); if (R32(p + 8) + chsz > n) return -1; }
        else if (c == 2) symt = p;
        else if (c == 11) dyst = p;
        else if (c == 0x28) eoff = R64(p + 8);
        else if (c == 5) uentry = R64(p + 16 + 16 * 8);
    }
    if (!base) return -1;
    g->img = base;
    if (info) {
        for (int k = 0; k < 3; k++) { u32 o = R32(info + 16 + k * 8), z = R32(info + 20 + k * 8); if (o && o + z <= n) binds(g, d + o, d + o + z, sg, ns, k == 2); }
    }
    if (chain && fixups(g, chain, chsz, base, sg, ns)) return -1;
    if (!info && !chain && symt && dyst) {                            /* before 10.6: symbol pointers by index, plus relocations */
        u32 so = R32(symt + 8), nsy = R32(symt + 12), st = R32(symt + 16), sz = R32(symt + 20), io = R32(dyst + 56), ni = R32(dyst + 60), ro = R32(dyst + 64), nr = R32(dyst + 68);
        u64 w = 0;
        if (so > n || nsy > (n - so) / 16 || st > n || sz > n - st || io > n || ni > (n - io) / 4 || ro > n || nr > (n - ro) / 8) return -1;
#define SNAME(k) ((k) < nsy && R32(d + so + (k) * 16) < sz ? (const char *)d + st + R32(d + so + (k) * 16) : "?")
        const u8 *q = d + 32;
        for (u32 i = 0; i < nc && q + 8 <= d + n; i++, q += R32(q + 4)) {
            if (R32(q) != 0x19) continue;
            if (!w && (R32(q + 60) & 2)) w = R64(q + 24);
            for (u32 k = 0; k < R32(q + 64); k++) {
                const u8 *x = q + 72 + k * 80;
                u32 ty = R32(x + 64) & 255, ix = R32(x + 68);
                if (ty == 6 || ty == 7) for (u64 j = 0; j < R64(x + 40) / 8 && ix + j < ni; j++) { u32 y = R32(d + io + (ix + j) * 4); if (y < nsy) pq_(g, R64(x + 32) + j * 8, resolve(g, SNAME(y))); }
            }
        }
        for (u32 i = 0; i < nr; i++) { const u8 *r = d + ro + i * 8; u32 inf = R32(r + 4); u64 a = w + (u64)(i64)(i32)R32(r); if (inf >> 27 & 1 && (inf >> 25 & 3) == 3) pq_(g, a, gq_(g, a) + resolve(g, SNAME(inf & 0xFFFFFF))); }
    }
    mac_objc_image(g, d, n);
    for (int i = 0; i < MC->ninit; i++) { u64 a = MC->inits[i] & ~(1ull << 63); if (MC->inits[i] >> 63) { u32 o = 0; sp_get(&g->sp, a, &o, 4); MC->inits[i] = base + o; } else MC->inits[i] = gq_(g, a); }
    /* argv, environment */
    static char av[24][160];
    scpy(av[0], g->exe, 160);
    g->argc = 1 + g_split(g->args, av + 1, 23);
    static const char *env[] = {"PATH=/bin:/usr/bin", "HOME=/Users/clawd", "TERM=xterm-256color", "USER=clawd", "LANG=en_US.UTF-8", "GODEBUG=asyncpreemptoff=1", "TMPDIR=/tmp/"};
    g->argv = g_alloc(g, 26 * 8);
    g->envp = g_alloc(g, 64 * 8);
    for (int i = 0; i < g->argc; i++) { u64 s = g_alloc(g, slen(av[i]) + 1); sp_poke(&g->sp, s, av[i], slen(av[i]) + 1); pq_(g, g->argv + i * 8, s); }
    pq_(g, g->argv + g->argc * 8, 0);
    for (int i = 0; i < 7; i++) { u64 s = g_alloc(g, slen(env[i]) + 1); sp_poke(&g->sp, s, env[i], slen(env[i]) + 1); pq_(g, g->envp + i * 8, s); }
    pq_(g, g->envp + 56, 0);
    const char *nm = g->exe;
    for (const char *s = nm; *s; s++) if (*s == '/') nm = s + 1;
    MC->argv0 = g_alloc(g, slen(nm) + 1);
    sp_poke(&g->sp, MC->argv0, nm, slen(nm) + 1);
    pq_(g, MC->data + 0x80, (u64)g->argc); pq_(g, MC->data + 0x88, g->argv); pq_(g, MC->data + 0x90, g->envp); pq_(g, MC->data + 0x98, MC->argv0);
    pq_(g, MC->data + 0x130, 1); pq_(g, MC->data + 0x138, 4096);
    u64 top = 0x7FFF5FC00000ull;
    if (!sp_map(&g->sp, top - (8 << 20), 8 << 20, P_R | P_W)) return -1;
    g->entry = eoff != ~0ull ? base + eoff : uentry;
    u64 sp = top - 256;
    if (eoff == ~0ull) {                                              /* LC_UNIXTHREAD: arguments on the stack, as the kernel leaves them */
        sp = top - 2048;
        u64 q = sp;
        pq_(g, q, (u64)g->argc); q += 8;
        for (int i = 0; i <= g->argc; i++, q += 8) pq_(g, q, gq_(g, g->argv + i * 8));
        for (int i = 0; i < 8; i++, q += 8) pq_(g, q, gq_(g, g->envp + i * 8));
        pq_(g, q, gq_(g, g->argv)); pq_(g, q + 8, 0);
    }
    Thr *t = g_thread(g, eoff == ~0ull ? uentry : g_thunk(g, "<start>", m_start), sp);
    if (!t) return -1;
    tsd(g, t);
    t->start = top - (8 << 20); t->param = 8 << 20;
    return 0;
}
u64 mac_syscall(Guest *g, Thr *t) {
    u32 nr = (u32)t->c.r[RAX];
    u64 a = t->c.r[RDI], b = t->c.r[RSI], c = t->c.r[RDX];
    i64 r;
    switch (nr) {
    case 0x2000001: g_exit(g, (int)a); return 0;
    case 0x2000003: r = g_read(g, t, (int)a, b, c); break;
    case 0x2000004: r = g_write(g, t, (int)a, b, c); break;
    case 0x2000006: r = g_close(g, (int)a); break;
    case 0x2000014: r = 1000; break;
    default: g_die(g, "it makes raw Mac system call %x, which real Macs don't promise to keep either", nr); return 0;
    }
    if (t->act == ACT_BLOCK) return 0;
    t->c.cf = r < 0;
    return r < 0 ? (u64)-r : (u64)r;
}
