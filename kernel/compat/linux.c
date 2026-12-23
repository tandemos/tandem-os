/* Tandem OS compat - Linux x86-64 programs: ELF loader and system calls. */
#include "guest.h"
#include "../net.h"

static u32 R32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u64 R64(const u8 *p) { return R32(p) | (u64)R32(p + 4) << 32; }
static u16 R16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }

static int elf_map(Guest *g, const u8 *d, u32 n, u64 bias, u64 *entry, u64 *phdr, int *phn, char *interp) {
    u64 pho = R64(d + 32);
    int pn = R16(d + 56), ps = R16(d + 54);
    if (ps < 56 || pho + (u64)pn * ps > n) return -1;
    u64 top = 0, base = ~0ull;
    for (int i = 0; i < pn; i++) {
        const u8 *p = d + pho + i * ps;
        u32 ty = R32(p), fl = R32(p + 4);
        u64 off = R64(p + 8), va = R64(p + 16), fsz = R64(p + 32), msz = R64(p + 40);
        if (ty == 3 && interp && fsz < 120 && off + fsz <= n) { memcpy(interp, d + off, fsz); interp[fsz] = 0; }
        if (ty != 1 || !msz) continue;
        if (off + fsz > n || fsz > msz || msz > (1ull << 31)) return -1;
        u64 a = bias + va, s = a & ~4095ull, e = (a + msz + 4095) & ~4095ull;
        u32 pr = (fl & 4 ? P_R : 0) | (fl & 2 ? P_W : 0) | (fl & 1 ? P_X | P_R : 0);
        for (u64 x = s; x < e; x += 4096) if (!sp_vma(&g->sp, x) && !sp_map(&g->sp, x, 4096, pr)) return -1;
        sp_protect(&g->sp, s, e - s, pr);
        if (!sp_poke(&g->sp, a, d + off, fsz)) return -1;
        if (off <= pho && pho < off + fsz) *phdr = bias + va + pho - off;
        if (e > top) top = e;
        if (s < base) base = s;
    }
    *entry = bias + R64(d + 24);
    *phn = pn;
    if (interp) { g->brk0 = g->brk = top; g->img = base; g->imgend = top; }
    return top ? 0 : -1;
}
static u64 push(Guest *g, u64 *sp, const void *b, u64 n) { *sp -= n; sp_poke(&g->sp, *sp, b, n); return *sp; }
static int fault(Guest *g, Thr *t);
int linux_load(Guest *g, const u8 *d, u32 n) {
    g->os_data = kmalloc(65 * 32);
    if (!g->os_data) return -1;
    memset(g->os_data, 0, 65 * 32);
    g->fault = fault;
    u64 entry = 0, phdr = 0, ie = 0, x = 0, ibase = 0;
    int pn = 0, k = 0;
    char ip[128] = "";
    u64 bias = R16(d + 16) == 3 ? 0x555555554000ull : 0;
    if (elf_map(g, d, n, bias, &entry, &phdr, &pn, ip)) return -1;
    if (ip[0]) {
        int f = fs_resolve(ip, 0);
        if (f < 0 || !fs[f].data) { fmt(g->err, sizeof g->err, "it is dynamically linked and needs %s. Use a static build, or copy that Linux library folder into Tandem", ip); return -1; }
        ibase = 0x7F8000000000ull;
        if (elf_map(g, (const u8 *)fs[f].data, (u32)fs[f].len, ibase, &ie, &x, &k, 0)) return -1;
    }
    u64 top = 0x7FFFFFFFE000ull, sp = top - 64;
    if (!sp_map(&g->sp, top - (8 << 20), 8 << 20, P_R | P_W)) return -1;
    static char av[24][160];
    scpy(av[0], g->exe, 160);
    int ac = 1 + g_split(g->args, av + 1, 23);
    u64 avp[24], ev[8], rnds[2];
    rand_bytes(rnds, 16);
    static const char *env[] = {"PATH=/bin:/usr/bin", "HOME=/Users/clawd", "TERM=xterm-256color", "USER=clawd", "LANG=C.UTF-8", "GODEBUG=asyncpreemptoff=1", "PWD=/"};
    for (int i = 0; i < ac; i++) avp[i] = push(g, &sp, av[i], slen(av[i]) + 1);
    for (int i = 0; i < 7; i++) ev[i] = push(g, &sp, env[i], slen(env[i]) + 1);
    u64 rn = push(g, &sp, rnds, 16), plat = push(g, &sp, "x86_64", 7);
    sp &= ~15ull;
    u64 aux[] = {3, phdr, 4, 56, 5, (u64)pn, 6, 4096, 7, ibase, 8, 0, 9, entry, 11, 1000, 12, 1000, 13, 1000, 14, 1000, 15, plat, 16, 0x078BFBFF, 17, 100, 23, 0, 25, rn, 31, avp[0], 0, 0};
    u64 words = 1 + ac + 1 + 7 + 1 + sizeof aux / 8, z = 0, w = (u64)ac;
    if (words & 1) sp -= 8;
    sp -= words * 8;
    u64 p = sp;
#define PW(v) do { w = (v); sp_poke(&g->sp, p, &w, 8); p += 8; } while (0)
    PW((u64)ac);
    for (int i = 0; i < ac; i++) PW(avp[i]);
    PW(z);
    for (int i = 0; i < 7; i++) PW(ev[i]);
    PW(z);
    for (u32 i = 0; i < sizeof aux / 8; i++) PW(aux[i]);
    Thr *t = g_thread(g, ie ? ie : entry, sp);
    return t ? 0 : -1;
}

/* ---------------------------------------------------------------- system calls */
#define a0 t->c.r[RDI]
#define a1 t->c.r[RSI]
#define a2 t->c.r[RDX]
#define a3 t->c.r[R10]
#define a4 t->c.r[R8]
#define a5 t->c.r[R9]
#define ERR(e) return (u64)-(i64)(e)
static Fd *FDP(Guest *g, u64 fd) { return fd < GFDS && g->fd[fd].kind ? &g->fd[fd] : 0; }
static int atpath(Guest *g, Thr *t, u64 dfd, u64 p, char *b) {       /* resolve openat-style paths to text */
    char r[256];
    g_s(g, t, p, r, 256);
    if (r[0] == '/' || (i32)dfd == -100) { scpy(b, r, 256); return 0; }
    Fd *f = FDP(g, (u32)dfd);
    if (!f || f->kind != FD_DIR) return -9;
    fs_path(f->node, b, 200);
    int l = slen(b);
    fmt(b + l, 256 - l, "/%s", r);
    return 0;
}
static void putstat(Thr *t, u64 b, Fd *f, int node) {
    for (int i = 0; i < 144; i += 8) STO(b + i, 0, 8);
    u32 mode; u64 size = 0, ino = 1;
    if (node >= 0) { mode = fs[node].dir ? 0040755 : 0100755; size = fs[node].dir ? 4096 : (u64)fs[node].len; ino = (u64)node + 2; }
    else mode = f && f->kind == FD_PIPE ? 0010600 : 0020620;
    STO(b, 1, 8); STO(b + 8, ino, 8); STO(b + 16, 1, 8); STO(b + 24, mode, 4); STO(b + 28, 1000, 4); STO(b + 32, 1000, 4);
    if (node < 0) STO(b + 40, f && f->kind == FD_NULL ? 0x103 : 0x8800, 8);
    STO(b + 48, size, 8); STO(b + 56, 4096, 8); STO(b + 64, (size + 511) / 512, 8);
    u64 s = g_epoch();
    for (int i = 72; i <= 104; i += 16) STO(b + i, s, 8);
}
static int wake(Guest *g, u64 addr, int n) {
    int w = 0;
    for (int i = 0; i < GTHR && w < n; i++) { Thr *x = g->th[i]; if (x && !x->dead && x->blocked && x->cs[0] == addr && !x->cs[1]) { x->cs[1] = 1; w++; } }
    return w;
}
static u64 futex(Guest *g, Thr *t) {
    int op = (int)a1 & 127;
    if (op == 1 || op == 10) return (u64)wake(g, a0, (i32)a2);
    if (op == 3 || op == 4) {                                         /* requeue: wake a few, move the rest */
        if (op == 4 && LD(a0, 4) != (u32)a5) ERR(11);
        int w = wake(g, a0, (i32)a2), m = 0;
        for (int i = 0; i < GTHR && m < (i32)a3; i++) { Thr *x = g->th[i]; if (x && x->blocked && x->cs[0] == a0 && !x->cs[1]) { x->cs[0] = a4; m++; } }
        return (u64)(w + m);
    }
    if (op != 0 && op != 9) ERR(38);
    if (!t->b0) { if (LD(a0, 4) != (u32)a2) ERR(11); t->cs[0] = a0; t->cs[1] = 0; if (a3) { u64 ms = LD(a3, 8) * 1000 + (LD(a3 + 8, 8) + 999999) / 1000000; if (op == 9) { u64 now = a1 & 256 ? g_epoch() * 1000 : g_ms(); ms = ms > now ? ms - now : 0; } t->bl_arg = ms; } return block(t); }
    if (t->cs[1]) { t->cs[0] = 0; return 0; }
    if (a3 && waited(t, t->bl_arg)) { t->cs[0] = 0; ERR(110); }
    return block(t);
}
static u64 dents(Guest *g, Thr *t) {
    Fd *f = FDP(g, a0);
    if (!f || f->kind != FD_DIR) ERR(20);
    u64 o = 0;
    while (f->pos < MAXF + 2) {
        int i = (int)f->pos - 2, ty = 4;
        char nm[44];
        u64 ino = 1;
        if (i == -2) scpy(nm, ".", 44); else if (i == -1) scpy(nm, "..", 44);
        else { if (!i || !fs[i].used || fs[i].parent != f->node) { f->pos++; continue; } scpy(nm, fs[i].name, 44); ty = fs[i].dir ? 4 : 8; ino = (u64)i + 2; }
        u64 l = (19 + slen(nm) + 1 + 7) & ~7ull;
        if (o + l > a2) break;
        f->pos++;
        STO(a1 + o, ino, 8); STO(a1 + o + 8, f->pos, 8); STO(a1 + o + 16, l, 2); STO(a1 + o + 18, ty, 1);
        g_puts(t, a1 + o + 19, nm);
        o += l;
    }
    return o;
}
static u64 dopoll(Guest *g, Thr *t, i64 ms) {
    int n = 0;
    for (u64 i = 0; i < a1 && i < 256; i++) {
        u64 p = a0 + i * 8;
        i32 fd = (i32)LD(p, 4);
        u32 ev = (u32)LD(p + 4, 2), r = 0;
        if (fd >= 0) { if (!FDP(g, (u64)fd)) r = 32; else { if ((ev & 1) && g_ready(g, fd, 0)) r |= 1; if ((ev & 4) && g_ready(g, fd, 1)) r |= 4; if (gs_err(g, fd)) r |= 24; else if (gs_eof(g, fd)) r |= ev & 0x2000; } }
        STO(p + 6, r, 2);
        if (r) n++;
    }
    if (n || !ms) return (u64)n;
    if (ms > 0 && waited(t, (u64)ms)) return 0;
    return block(t);
}
static u64 doselect(Guest *g, Thr *t, i64 ms) {
    u64 r[2][16];
    int n = 0, nf = (int)a0 > 1024 ? 1024 : (int)a0;
    memset(r, 0, sizeof r);
    for (int i = 0; i < nf; i++) for (int w = 0; w < 2; w++) { u64 s = w ? a2 : a1; if (s && LD(s + i / 64 * 8, 8) >> (i & 63) & 1 && g_ready(g, i, w)) { r[w][i / 64] |= 1ull << (i & 63); n++; } }
    if (!n && ms) { if (ms < 0 || !waited(t, (u64)ms)) return block(t); }
    for (int w = 0; w < 2; w++) { u64 s = w ? a2 : a1; if (s) for (int i = 0; i * 64 < nf; i++) STO(s + i * 8, r[w][i], 8); }
    if (a3) for (int i = 0; i * 64 < nf; i++) STO(a3 + i * 8, 0, 8);
    return (u64)n;
}
static u64 epwait(Guest *g, Thr *t) {
    Fd *e = FDP(g, a0);
    if (!e || e->kind != FD_EPOLL) ERR(9);
    int n = 0;
    for (int i = 0; i < NEP && n < (i32)a2; i++) {
        if (!e->ep[i].mask || !FDP(g, (u64)e->ep[i].fd)) continue;
        u32 r = 0, m = e->ep[i].mask;
        int fd = e->ep[i].fd;
        if ((m & 1) && g_ready(g, fd, 0)) r |= 1;
        if ((m & 4) && !(m >> 31) && g_ready(g, fd, 1)) r |= 4;
        if (g->fd[fd].kind == FD_SOCK) {
            r = 0;
            if ((m & 0x2001) && g_ready(g, fd, 0) && (!(m >> 31) || gs_edge(g, fd, 0, &e->ep[i].rs))) r |= (m & 1) | (gs_eof(g, fd) ? m & 0x2000 : 0);
            if ((m & 4) && g_ready(g, fd, 1) && (!(m >> 31) || gs_edge(g, fd, 1, &e->ep[i].ws))) r |= 4;
            if (r && gs_err(g, fd)) r |= 24;
        }
        else if ((m >> 31) && r && g->fd[fd].kind != FD_EVENT && g->fd[fd].kind != FD_TTY && g->fd[fd].kind != FD_PIPE) r = 0;
        if (!r) continue;
        STO(a1 + n * 12, r, 4); STO(a1 + n * 12 + 4, e->ep[i].data, 8);
        n++;
    }
    i32 ms = (i32)a3;
    if (n || !ms) return (u64)n;
    if (ms > 0 && waited(t, (u64)ms)) return 0;
    return block(t);
}
static u64 mapmem(Guest *g, Thr *t) {
    u64 a = a0, len = a1;
    u32 pr = (u32)a2 & 7, fl = (u32)a3;
    pr = (pr & 1 ? P_R : 0) | (pr & 2 ? P_R | P_W : 0) | (pr & 4 ? P_X | P_R : 0);
    if (!len) ERR(22);
    if (!(fl & 0x10) && !(fl & 0x100000)) {
        if (!a || a >> 47 || sp_find(&g->sp, a, len) != (a & ~4095ull)) a = sp_find(&g->sp, g->mmap_at, len);
        if (!a) ERR(12);
    }
    if ((fl & 0x100000) && sp_find(&g->sp, a, len) != a) ERR(17);
    if (!sp_map(&g->sp, a, len, pr)) ERR(12);
    if (!(fl & 0x20)) {
        Fd *f = FDP(g, (u32)a4);
        if (!f) ERR(9);
        if (f->kind == FD_FILE && fs[f->node].data && a5 < (u64)fs[f->node].len) { u64 k = fs[f->node].len - a5; if (k > len) k = len; if (!sp_poke(&g->sp, a, fs[f->node].data + a5, k)) ERR(12); }
    }
    return a;
}
typedef struct { u64 act[65][4]; } Lin;                               /* handler, flags, restorer, mask */
#define LS ((Lin *)g->os_data)
static const u8 gr[16] = {R8, R9, R10, R11, R12, R13, R14, R15, RDI, RSI, RBP, RBX, RDX, RAX, RCX, RSP};   /* order in the signal frame */
static int fault(Guest *g, Thr *t) {                                 /* a crash becomes SIGSEGV, SIGILL or SIGFPE if the program handles it */
    int e = t->c.exc, sig = e == X_DIV ? 8 : e == X_ILL ? 4 : e == X_INT3 ? 5 : 11;
    u64 *ac = LS->act[sig], sp = t->c.r[RSP], u, si, fp;
    if (ac[0] < 2) return 0;
    if (ac[1] & 0x08000000 && t->altstack && !(sp > t->altstack && sp <= t->altstack + 65536)) sp = t->altstack + 32768;
    else sp -= 128;
    fp = (sp - 512) & ~63ull; si = fp - 128; u = si - 304; sp = ((u - 8) & ~15ull) - 8;
    u = sp + 8;
    t->c.exc = 0;
    for (u64 a = sp; a < fp + 512; a += 8) STO(a, 0, 8);
    if (t->c.exc) return 0;
    u64 m = u + 40;
    for (int i = 0; i < 16; i++) STO(m + i * 8, t->c.r[gr[i]], 8);
    STO(m + 128, t->c.rip, 8); STO(m + 136, x64_flags(&t->c), 8); STO(m + 144, 0x33, 8); STO(m + 176, t->c.fa, 8); STO(m + 184, fp, 8); STO(u + 296, t->sigmask, 8);
    for (int i = 0; i < 16; i++) { STO(fp + 160 + i * 16, t->c.x[i].q[0], 8); STO(fp + 168 + i * 16, t->c.x[i].q[1], 8); }
    STO(si, sig, 4); STO(si + 8, sig == 11 ? 1 : 1, 4); STO(si + 16, sig == 11 ? t->c.fa : t->c.rip, 8);
    STO(sp, ac[2], 8);
    t->c.r[RSP] = sp; t->c.r[RDI] = (u64)sig; t->c.r[RSI] = si; t->c.r[RDX] = u; t->c.r[RAX] = 0;
    t->c.rip = ac[0];
    return 1;
}
static void putts(Thr *t, u64 a, u64 s, u64 ns) { STO(a, s, 8); STO(a + 8, ns, 8); }
u64 linux_syscall(Guest *g, Thr *t) {
    u64 nr = t->c.r[RAX];
    char p[256], q[256];
    int r;
    if (g->trace && !t->b0) klog("[%s:%d] syscall %u(%x, %x, %x)", g->name, t->id, (u32)nr, (u32)a0, (u32)a1, (u32)a2);
    switch (nr) {
    case 0: return (u64)g_read(g, t, (int)a0, a1, a2);
    case 1: return (u64)g_write(g, t, (int)a0, a1, a2);
    case 2: g_s(g, t, a0, p, 256); return (u64)(i64)g_open(g, p, (int)a1);
    case 257: if ((r = atpath(g, t, a0, a1, p))) return (u64)(i64)r; return (u64)(i64)g_open(g, p, (int)a2);
    case 85: g_s(g, t, a0, p, 256); return (u64)(i64)g_open(g, p, 01101);
    case 3: return (u64)(i64)g_close(g, (int)a0);
    case 5: { Fd *f = FDP(g, a0); if (!f) ERR(9); putstat(t, a1, f, f->kind == FD_FILE || f->kind == FD_DIR ? f->node : -1); return 0; }
    case 4: case 6: { g_s(g, t, a0, p, 256); if (starts(p, "/dev/") && g_path(g, p, 0, 0) < 0) { Fd f = {.kind = FD_NULL}; putstat(t, a1, &f, -1); return 0; } int n = g_path(g, p, 0, 0); if (n < 0) ERR(2); putstat(t, a1, 0, n); return 0; }
    case 262: {
        if ((a3 & 0x1000) && !LD(a1, 1)) { Fd *f = FDP(g, (u32)a0); if (!f) ERR(9); putstat(t, a2, f, f->kind == FD_FILE || f->kind == FD_DIR ? f->node : -1); return 0; }
        if ((r = atpath(g, t, a0, a1, p))) return (u64)(i64)r;
        int n = g_path(g, p, 0, 0);
        if (n < 0) ERR(2);
        putstat(t, a2, 0, n);
        return 0;
    }
    case 7: return dopoll(g, t, (i32)a2);
    case 271: return dopoll(g, t, a2 ? (i64)(LD(a2, 8) * 1000 + LD(a2 + 8, 8) / 1000000) : -1);
    case 23: return doselect(g, t, a4 ? (i64)(LD(a4, 8) * 1000 + LD(a4 + 8, 8) / 1000) : -1);
    case 270: return doselect(g, t, a4 ? (i64)(LD(a4, 8) * 1000 + LD(a4 + 8, 8) / 1000000) : -1);
    case 8: return (u64)g_seek(g, (int)a0, (i64)a1, (int)a2);
    case 9: return mapmem(g, t);
    case 10: { u32 pr = (a2 & 1 ? P_R : 0) | (a2 & 2 ? P_R | P_W : 0) | (a2 & 4 ? P_X | P_R : 0); return sp_protect(&g->sp, a0, a1, pr) ? 0 : (u64)-12ll; }
    case 11: sp_unmap(&g->sp, a0, a1); return 0;
    case 25: {                                                        /* mremap */
        u64 o = a0, ol = (a1 + 4095) & ~4095ull, nl = (a2 + 4095) & ~4095ull;
        if (nl <= ol) { if (nl < ol) sp_unmap(&g->sp, o + nl, ol - nl); return o; }
        Vma *v = sp_vma(&g->sp, o);
        if (!v) ERR(14);
        u32 pr = v->prot;
        if (sp_find(&g->sp, o + ol, nl - ol) == o + ol) return sp_map(&g->sp, o + ol, nl - ol, pr) ? o : (u64)-12ll;
        if (!(a3 & 1)) ERR(12);
        u64 na = sp_find(&g->sp, g->mmap_at, nl);
        if (!na || !sp_map(&g->sp, na, nl, pr)) ERR(12);
        for (u64 i = 0; i < ol; i += 4096) { u8 *h = sp_page(&g->sp, o + i, P_R); if (h) sp_poke(&g->sp, na + i, h, 4096); }
        sp_unmap(&g->sp, o, ol);
        return na;
    }
    case 12: {
        if (a0 < g->brk0 || a0 > g->brk0 + (1ull << 30)) return g->brk;
        u64 o = (g->brk + 4095) & ~4095ull, e = (a0 + 4095) & ~4095ull;
        if (e > o && !sp_map(&g->sp, o, e - o, P_R | P_W)) return g->brk;
        if (e < o) sp_unmap(&g->sp, e, o - e);
        g->brk = a0;
        return g->brk;
    }
    case 13: if (a0 >= 65) ERR(22); if (a2) for (u64 i = 0; i < 32; i += 8) STO(a2 + i, LS->act[a0][i / 8], 8); if (a1) for (u64 i = 0; i < 32; i += 8) LS->act[a0][i / 8] = LD(a1 + i, 8); return 0;
    case 15: {                                                        /* rt_sigreturn: rsp is at the ucontext */
        u64 u = t->c.r[RSP], m = u + 40, f = LD(m + 184, 8);
        for (int i = 0; i < 16; i++) t->c.r[gr[i]] = LD(m + i * 8, 8);
        t->c.rip = LD(m + 128, 8);
        x64_setflags(&t->c, LD(m + 136, 8));
        if (f) for (int i = 0; i < 16; i++) { t->c.x[i].q[0] = LD(f + 160 + i * 16, 8); t->c.x[i].q[1] = LD(f + 168 + i * 16, 8); }
        t->sigmask = LD(u + 296, 8);
        return t->c.r[RAX];
    }
    case 1013: if (a2) for (u64 i = 0; i < 32; i += 8) STO(a2 + i, 0, 8); return 0;
    case 14: if (a2) STO(a2, t->sigmask, 8); if (a1) { u64 s = LD(a1, 8); t->sigmask = a0 == 0 ? t->sigmask | s : a0 == 1 ? t->sigmask & ~s : s; } return 0;
    case 131: if (a1) { STO(a1, t->altstack, 8); STO(a1 + 8, t->altstack ? 0 : 2, 8); STO(a1 + 16, 0, 8); } if (a0) t->altstack = LD(a0, 8); return 0;
    case 16: {
        Fd *f = FDP(g, a0);
        if (!f) ERR(9);
        if (f->kind == FD_SOCK) { if ((u32)a1 == 0x5421) { f->flags = (f->flags & ~04000) | (LD(a2, 4) ? 04000 : 0); return 0; } if ((u32)a1 == 0x541B) { STO(a2, (u32)so_avail(f->sk), 4); return 0; } ERR(25); }
        if (f->kind != FD_TTY) ERR(25);
        switch ((u32)a1) {
        case 0x5401: STO(a2, 0x500, 4); STO(a2 + 4, 5, 4); STO(a2 + 8, 0xBF, 4); STO(a2 + 12, 0x8A31 & ~((g->raw ? 3 : 0) | (g->noecho ? 8 : 0)), 4); for (int i = 16; i < 36; i++) STO(a2 + i, 0, 1); STO(a2 + 17, 3, 1); STO(a2 + 19, 127, 1); STO(a2 + 21, 4, 1); STO(a2 + 23, 1, 1); return 0;
        case 0x5402: case 0x5403: case 0x5404: { u32 l = (u32)LD(a2 + 12, 4); g->raw = !(l & 2); g->noecho = !(l & 8); return 0; }
        case 0x5413: STO(a2, g->rows, 2); STO(a2 + 2, g->cols, 2); STO(a2 + 4, 0, 4); return 0;
        case 0x541B: STO(a2, (u64)((g->ih - g->it + (int)sizeof g->in) % (int)sizeof g->in), 4); return 0;
        case 0x540F: STO(a2, 1000, 4); return 0;
        case 0x5410: return 0;
        }
        ERR(25);
    }
    case 17: case 18: { i64 o = g_seek(g, (int)a0, 0, 1); if (o < 0) return (u64)o; g_seek(g, (int)a0, (i64)a3, 0); i64 v = nr == 17 ? g_read(g, t, (int)a0, a1, a2) : g_write(g, t, (int)a0, a1, a2); g_seek(g, (int)a0, o, 0); return (u64)v; }
    case 40: case 275: case 276: ERR(22);                              /* sendfile, splice, tee: programs fall back to read and write */
    case 41: return (u64)gs_socket(g, (int)a0, (int)a1 & 15, (int)a2, (int)a1 & 04000);
    case 42: return (u64)gs_connect(g, t, (int)a0, a1, a2);
    case 43: case 288: return (u64)gs_accept(g, t, (int)a0, a1, a2, nr == 288 && (a3 & 04000));
    case 44: return (u64)gs_send(g, t, (int)a0, a1, a2, (int)a3, a4, a5);
    case 45: return (u64)gs_recv(g, t, (int)a0, a1, a2, (int)a3, a4, a5);
    case 46: case 47: return (u64)gs_msg(g, t, (int)a0, a1, (int)a2, nr == 46);
    case 48: return (u64)gs_shutdown(g, (int)a0, (int)a1);
    case 49: return (u64)gs_bind(g, (int)a0, a1, a2);
    case 50: return (u64)gs_listen(g, (int)a0, (int)a1);
    case 51: case 52: return (u64)gs_name(g, (int)a0, a1, a2, nr == 52);
    case 54: return (u64)gs_setopt(g, (int)a0, (int)a1, (int)a2, a3, a4);
    case 55: return (u64)gs_getopt(g, (int)a0, (int)a1, (int)a2, a3, a4);
    case 307: { i64 r = 0; for (u32 i = 0; i < (u32)a2; i++) { r = gs_msg(g, t, (int)a0, a1 + i * 64, (int)a3, 1); if (t->act == ACT_BLOCK) { if (!i) return 0; t->act = ACT_RET; t->b0 = 0; return i; } if (r < 0) return i ? i : (u64)r; STO(a1 + i * 64 + 56, (u64)r, 4); } return a2; }
    case 299: { i64 r = gs_msg(g, t, (int)a0, a1, (int)a3, 0); if (t->act == ACT_BLOCK) return 0; if (r < 0) return (u64)r; STO(a1 + 56, (u64)r, 4); return 1; }
    case 19: case 20: {
        i64 tot = 0;
        for (u64 i = 0; i < a2 && i < 1024; i++) {
            u64 b = LD(a1 + i * 16, 8), l = LD(a1 + i * 16 + 8, 8);
            if (!l) continue;
            i64 v = nr == 19 ? g_read(g, t, (int)a0, b, l) : g_write(g, t, (int)a0, b, l);
            if (t->act == ACT_BLOCK) { if (!tot) return 0; t->act = ACT_RET; t->b0 = 0; break; }
            if (v < 0) return tot ? (u64)tot : (u64)v;
            tot += v;
            if ((u64)v < l) break;
        }
        return (u64)tot;
    }
    case 21: g_s(g, t, a0, p, 256); return g_path(g, p, 0, 0) < 0 ? (u64)-2ll : 0;
    case 269: case 439: if ((r = atpath(g, t, a0, a1, p))) return (u64)(i64)r; return g_path(g, p, 0, 0) < 0 ? (u64)-2ll : 0;
    case 22: case 293: {
        Pipe *pp = kmalloc(sizeof *pp);
        if (!pp) ERR(12);
        memset(pp, 0, sizeof *pp);
        int fr = g_newfd(g, FD_PIPE), fw = fr < 0 ? fr : g_newfd(g, FD_PIPE);
        if (fw < 0) { if (fr >= 0) memset(&g->fd[fr], 0, sizeof(Fd)); kfree(pp); ERR(24); }
        g->fd[fr].p = g->fd[fw].p = pp;
        g->fd[fw].wr = 1;
        pp->refs = 2; pp->readers = pp->writers = 1;
        if (nr == 293) g->fd[fr].flags = g->fd[fw].flags = (int)a1 & 04000;
        STO(a0, (u64)fr, 4); STO(a0 + 4, (u64)fw, 4);
        return 0;
    }
    case 24: return 0;
    case 28: if (a2 == 4) for (u64 x = a0 & ~4095ull; x < a0 + a1; x += 4096) { u8 *h = 0; Vma *v = sp_vma(&g->sp, x); if (!v) break; if (v->prot & P_W && !sp_page(&g->sp, x, 0)) break; h = sp_page(&g->sp, x, P_W); if (h) memset(h, 0, 4096); } return 0;
    case 32: case 33: case 292: {
        Fd *f = FDP(g, a0);
        if (!f) ERR(9);
        int n = nr == 32 ? g_newfd(g, f->kind) : (int)a1;
        if (n < 0 || n >= GFDS) ERR(9);
        if (n == (int)a0) return (u64)n;
        if (nr != 32) g_close(g, n);
        g->fd[n] = *f;
        g_dupref(f);
        return (u64)n;
    }
    case 35: case 230: { u64 rq = nr == 35 ? a0 : a2, ms = LD(rq, 8) * 1000 + (LD(rq + 8, 8) + 999999) / 1000000; if (nr == 230 && (a1 & 1)) { u64 now = a0 ? g_ms() : g_epoch() * 1000; if (!t->b0) t->bl_arg = ms > now ? ms - now : 0; ms = t->bl_arg; } return waited(t, ms) ? (t->act = ACT_RET, 0) : block(t); }
    case 39: case 110: case 111: case 121: case 124: return nr == 110 ? 1 : 1000;
    case 186: return (u64)t->id;
    case 102: case 104: case 107: case 108: return 1000;
    case 56: case 435: {
        u64 fl = nr == 56 ? a0 : LD(a0, 8), stk = nr == 56 ? a1 : LD(a0 + 40, 8) + LD(a0 + 48, 8), ptid = nr == 56 ? a2 : LD(a0 + 24, 8), ctid = nr == 56 ? a3 : LD(a0 + 16, 8), tls = nr == 56 ? a4 : LD(a0 + 56, 8);
        if (!(fl & 0x100) || !(fl & 0x10000)) ERR(38);
        Thr *n = g_thread(g, t->c.rip, stk);
        if (!n) ERR(11);
        int id = n->id;
        n->c = t->c;
        n->c.n = 0;
        n->c.r[RSP] = stk;
        n->c.r[RAX] = 0;
        if (fl & 0x80000) n->c.fsb = tls;
        if (fl & 0x100000) STO(ptid, (u64)id, 4);
        if (fl & 0x1000000) STO(ctid, (u64)id, 4);
        if (fl & 0x200000) n->clear_tid = ctid;
        n->sigmask = t->sigmask;
        return (u64)id;
    }
    case 57: case 58: case 59: case 322: ERR(38);
    case 60: t->dead = 1; if (t->clear_tid) { STO(t->clear_tid, 0, 4); wake(g, t->clear_tid, 1); } { int alive = 0; for (int i = 0; i < GTHR; i++) if (g->th[i] && !g->th[i]->dead) alive = 1; if (!alive) g_exit(g, (int)a0 & 255); } return 0;
    case 231: g_exit(g, (int)a0 & 255); return 0;
    case 61: ERR(10);
    case 62: case 200: case 234: { int s = (int)(nr == 234 ? a2 : a1); if (s && s != 23 && s != 17 && s != 28) { if (s == 6) g_die(g, "it called abort()"); else g_exit(g, 128 + s); } return 0; }
    case 63: { static const char *u[6] = {"Linux", "tandem", "6.1.0-tandem", "#1 Tandem OS compat", "x86_64", ""}; for (int i = 0; i < 6; i++) g_puts(t, a0 + i * 65, u[i]); return 0; }
    case 72: {
        Fd *f = FDP(g, a0);
        if (!f) ERR(9);
        if (a1 == 0 || a1 == 1030) { int n = g_newfd(g, f->kind); if (n < 0) return (u64)(i64)n; g->fd[n] = *f; g_dupref(f); return (u64)n; }
        if (a1 == 3) return (u64)f->flags;
        if (a1 == 4) f->flags = (f->flags & 3) | ((int)a2 & ~3);
        return 0;
    }
    case 73: case 74: case 75: case 90: case 91: case 92: case 93: case 94: case 95: case 132: case 280: return nr == 95 ? 022 : 0;
    case 76: g_s(g, t, a0, p, 256); r = g_path(g, p, 0, 0); if (r < 0) ERR(2); if (guard_deny(g->name, r)) ERR(13); fs_trunc(r, (u32)a1); return 0;
    case 77: { Fd *f = FDP(g, a0); if (!f || f->kind != FD_FILE) ERR(22); fs_trunc(f->node, (u32)a1); return 0; }
    case 78: case 217: return nr == 217 ? dents(g, t) : (u64)-38ll;
    case 79: fs_path(g->cwd, p, 200); g_puts(t, a0, p); return (u64)slen(p) + 1;
    case 80: g_s(g, t, a0, p, 256); r = g_path(g, p, 0, 0); if (r < 0) ERR(2); if (!fs[r].dir) ERR(20); g->cwd = r; return 0;
    case 81: { Fd *f = FDP(g, a0); if (!f || f->kind != FD_DIR) ERR(20); g->cwd = f->node; return 0; }
    case 82: case 264: case 316: {
        if (nr == 82) { g_s(g, t, a0, p, 256); g_s(g, t, a1, q, 256); } else { if ((r = atpath(g, t, a0, a1, p)) || (r = atpath(g, t, a2, a3, q))) return (u64)(i64)r; }
        int n = g_path(g, p, 0, 0), m = g_path(g, q, 0, 0);
        if (n <= 0) ERR(2);
        if (n == m) return 0;
        if (guard_deny(g->name, n) || (m > 0 && guard_deny(g->name, m))) ERR(13);
        if (m > 0) fs_del(m);
        if ((m = g_mk(g, q, 0)) < 0) return (u64)(i64)m;
        int par = fs[m].parent;
        scpy(fs[n].name, fs[m].name, sizeof fs[n].name);
        fs_del(m);
        fs[n].parent = par;
        return 0;
    }
    case 83: g_s(g, t, a0, p, 256); r = g_mk(g, p, 1); return r < 0 ? (u64)(i64)r : 0;
    case 258: if ((r = atpath(g, t, a0, a1, p))) return (u64)(i64)r; r = g_mk(g, p, 1); return r < 0 ? (u64)(i64)r : 0;
    case 84: case 87: case 263: {
        if (nr == 263) { if ((r = atpath(g, t, a0, a1, p))) return (u64)(i64)r; } else g_s(g, t, a0, p, 256);
        int n = g_path(g, p, 0, 0), dir = nr == 84 || (nr == 263 && (a2 & 0x200));
        if (n <= 0) ERR(2);
        if (dir && !fs[n].dir) ERR(20);
        if (!dir && fs[n].dir) ERR(21);
        if (dir) for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) ERR(39);
        if (guard_deny(g->name, n)) ERR(13);
        fs_del(n);
        return 0;
    }
    case 89: case 267: {
        u64 b = nr == 89 ? a1 : a2, m = nr == 89 ? a2 : a3;
        g_s(g, t, nr == 89 ? a0 : a1, p, 256);
        if (scmp(p, "/proc/self/exe")) return g_path(g, p, 0, 0) < 0 ? (u64)-2ll : (u64)-22ll;
        u64 l = (u64)slen(g->exe);
        if (l > m) l = m;
        sp_put(&g->sp, b, g->exe, l);
        return l;
    }
    case 96: putts(t, a0, g_epoch(), plat_ns() / 1000 % 1000000); return 0;
    case 97: case 98: case 99: case 100: { int n = nr == 97 ? 16 : nr == 98 ? 144 : nr == 99 ? 112 : 32; u64 b = nr == 99 || nr == 100 ? a0 : a1; for (int i = 0; i < n; i += 8) STO(b + i, nr == 97 ? (a0 == 3 ? 8 << 20 : a0 == 7 ? GFDS : ~0ull) : 0, 8); if (nr == 99) { STO(b, (g_ms() - g->t0) / 1000, 8); STO(b + 32, 256 << 20, 8); STO(b + 40, 200 << 20, 8); STO(b + 104, 1, 4); } return nr == 100 ? g_ms() / 10 : 0; }
    case 302: if (a3) { u64 v = a1 == 3 ? 8 << 20 : a1 == 7 ? GFDS : ~0ull; STO(a3, v, 8); STO(a3 + 8, v, 8); } return 0;
    case 157: return 0;
    case 158: if (a0 == 0x1002) { t->c.fsb = a1; return 0; } if (a0 == 0x1001) { t->c.gsb = a1; return 0; } if (a0 == 0x1003) { STO(a1, t->c.fsb, 8); return 0; } ERR(22);
    case 201: { u64 s = g_epoch(); if (a0) STO(a0, s, 8); return s; }
    case 202: return futex(g, t);
    case 203: return 0;
    case 204: { for (u64 i = 0; i < 8 && i < a1; i++) STO(a2 + i, i ? 0 : 1, 1); return 8; }
    case 218: t->clear_tid = a0; return (u64)t->id;
    case 228: { u64 ns = plat_ns(); if (a0 == 0 || a0 == 5) putts(t, a1, g_epoch(), ns % 1000000000); else putts(t, a1, ns / 1000000000, ns % 1000000000); return 0; }
    case 229: if (a1) putts(t, a1, 0, 1000000); return 0;
    case 213: case 291: { int n = g_newfd(g, FD_EPOLL); return (u64)(i64)n; }
    case 233: {
        Fd *e = FDP(g, a0);
        if (!e || e->kind != FD_EPOLL || !FDP(g, a2)) ERR(9);
        if (g->fd[a2].kind == FD_FILE || g->fd[a2].kind == FD_DIR) ERR(1);
        int s = -1, fr = -1;
        for (int i = 0; i < NEP; i++) { if (e->ep[i].mask && e->ep[i].fd == (int)a2) s = i; else if (!e->ep[i].mask && fr < 0) fr = i; }
        if (a1 == 2) { if (s < 0) ERR(2); e->ep[s].mask = 0; return 0; }
        if (a1 == 1) { if (s >= 0) ERR(17); s = fr; }
        if (s < 0) ERR(a1 == 1 ? 28 : 2);
        e->ep[s].fd = (int)a2; e->ep[s].rs = e->ep[s].ws = 0; e->ep[s].mask = (u32)LD(a3, 4) | 8; e->ep[s].data = LD(a3 + 4, 8);
        return 0;
    }
    case 232: case 281: return epwait(g, t);
    case 284: case 290: { int n = g_newfd(g, FD_EVENT); if (n >= 0) { g->fd[n].ev = a0; g->fd[n].flags = nr == 290 ? (int)a1 & 04000 : 0; } return (u64)(i64)n; }
    case 318: g_random(t, a0, a1); return a1;
    case 273: case 27: case 26: case 137: case 138: case 162: case 74 + 1000: return 0;
    case 324: case 334: case 332: case 425: case 436: case 53: case 128: case 222: case 240: case 283: case 319: ERR(38);
    }
    if (g->trace) klog("[%s] unknown syscall %u", g->name, (u32)nr);
    ERR(38);
}
