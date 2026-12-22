/* Tandem OS compat - sockets for Linux, Windows and Mac programs, on top of net.c.
 * The core works in Linux errno numbers; each system's names, numbers and structures are translated at the edge. */
#include "win.h"
#include "../net.h"

typedef struct { u64 a, n; } Iov;
static u8 tmp[65536];

/* ---------------------------------------------------------------- error numbers and addresses */
int g_macerr(int e) {
    static const u8 m[][2] = {{11, 35}, {35, 11}, {36, 63}, {38, 78}, {39, 66}, {40, 62}, {114, 37}, {115, 36}, {88, 38}, {89, 39}, {90, 40}, {91, 41}, {92, 42}, {93, 43}, {95, 102}, {97, 47}, {98, 48}, {99, 49}, {100, 50}, {101, 51}, {103, 53}, {104, 54}, {105, 55}, {106, 56}, {107, 57}, {108, 58}, {110, 60}, {111, 61}, {113, 65}};
    for (u32 i = 0; i < sizeof m / 2; i++) if (m[i][0] == e) return m[i][1];
    return e;
}
static int oserr(Guest *g, int e) { if (!e || g->os == OS_LINUX) return e; if (g->os == OS_WIN && e == 125) return 995; e = g_macerr(e); return g->os == OS_MAC ? e : e == 9 ? 10038 : e == 32 ? 10058 : e == 102 ? 10045 : 10000 + e; }
static u64 ret(Guest *g, Thr *t, i64 r) {                            /* for the C-level calls */
    if (r >= 0) return (u64)r;
    if (g->os == OS_WIN) { werr(g, t, (u32)oserr(g, (int)-r)); return 0xFFFFFFFF; }          /* a 32-bit -1: these return int there */
    STO(libc_errno(g, t), oserr(g, (int)-r), 4);
    return ~0ull;
}
static int rdaddr(Guest *g, u64 a, u64 n, u32 *ip, int *port) {
    u8 b[8];
    if (n < 8 || !sp_get(&g->sp, a, b, 8)) return -22;
    int fam = g->os == OS_MAC ? b[1] : b[0] | b[1] << 8;
    if (!fam && g->os != OS_WIN) { *ip = 0; *port = 0; return 0; }
    if (fam != 2) return -97;
    *port = b[2] << 8 | b[3];
    *ip = (u32)b[4] << 24 | b[5] << 16 | b[6] << 8 | b[7];
    return 0;
}
static void mkaddr(Guest *g, u8 *b, u32 ip, int port) { memset(b, 0, 16); if (g->os == OS_MAC) { b[0] = 16; b[1] = 2; } else b[0] = 2; b[2] = (u8)(port >> 8); b[3] = (u8)port; b[4] = (u8)(ip >> 24); b[5] = (u8)(ip >> 16); b[6] = (u8)(ip >> 8); b[7] = (u8)ip; }
static void wraddr(Guest *g, u64 a, u64 lenp, u32 ip, int port) {
    u8 b[16]; u32 l = 16;
    if (!a || !lenp || !sp_get(&g->sp, lenp, &l, 4)) return;
    mkaddr(g, b, ip, port);
    sp_put(&g->sp, a, b, l < 16 ? l : 16);
    l = 16;
    sp_put(&g->sp, lenp, &l, 4);
}

/* ---------------------------------------------------------------- core */
static Fd *sf(Guest *g, int fd) { return fd >= 0 && fd < GFDS && g->fd[fd].kind == FD_SOCK ? &g->fd[fd] : 0; }
#define SOCK(fd) Fd *f = sf(g, fd); if (!f) return (u64)(i64)(fd >= 0 && fd < GFDS && g->fd[fd].kind ? -88 : -9)
i64 gs_socket(Guest *g, int dom, int type, int proto, int nb) {
    if (dom != 2) return -97;
    int k = type == 1 ? SO_TCP : type == 2 && proto == 1 ? SO_ICMP : type == 2 ? SO_UDP : 0;
    if (!k) return type == 3 ? -1 : -94;
    int s = so_new(k);
    if (s < 0) return s;
    int fd = g_newfd(g, FD_SOCK);
    if (fd < 0) { so_close(s); return fd; }
    g->fd[fd].sk = s; g->fd[fd].flags = 2 | (nb ? 04000 : 0);
    return fd;
}
i64 gs_connect(Guest *g, Thr *t, int fd, u64 a, u64 n) {
    SOCK(fd);
    u32 ip; int port, r;
    if (!t->b0) {
        if ((r = rdaddr(g, a, n, &ip, &port))) return r;
        if (so_type(f->sk) == SO_TCP && so_state(f->sk) < 0) return -(i64)so_take_err(f->sk);
        if ((r = so_connect(f->sk, ip, port)) || so_type(f->sk) != SO_TCP) return r;
        if (f->flags & 04000) return -115;
        return (i64)block(t);
    }
    r = so_state(f->sk);
    if (r == 1) return (i64)block(t);
    if (r < 0) return -(i64)so_take_err(f->sk);
    return 0;
}
i64 gs_accept(Guest *g, Thr *t, int fd, u64 a, u64 lp, int nb) {
    SOCK(fd);
    int c = so_accept(f->sk);
    if (c == -11 && !(f->flags & 04000)) { if (f->rto && waited(t, f->rto)) { t->act = ACT_RET; return -11; } return (i64)block(t); }
    if (c < 0) return c;
    int n = g_newfd(g, FD_SOCK);
    if (n < 0) { so_close(c); return n; }
    g->fd[n].sk = c; g->fd[n].flags = 2 | (nb ? 04000 : 0);
    u32 ip; int port;
    so_name(c, 1, &ip, &port);
    wraddr(g, a, lp, ip, port);
    return n;
}
/* never blocks: bytes, or -errno (-11 = would block) */
static i64 sendnow(Guest *g, int sk, const Iov *v, int nv, u64 skip, u32 ip, int port, int to) {
    i64 tot = 0;
    if (so_type(sk) != SO_TCP) {
        u32 n = 0;
        for (int i = 0; i < nv; i++) { if (n + v[i].n > sizeof tmp) return -90; if (v[i].n && !sp_get(&g->sp, v[i].a, tmp + n, v[i].n)) return -14; n += (u32)v[i].n; }
        return to ? so_sendto(sk, tmp, (int)n, ip, port) : so_send(sk, tmp, (int)n);
    }
    for (int i = 0; i < nv; i++) {
        u64 o = 0;
        if (skip >= v[i].n) { skip -= v[i].n; continue; }
        o = skip; skip = 0;
        while (o < v[i].n) {
            u64 k = v[i].n - o < sizeof tmp ? v[i].n - o : sizeof tmp;
            if (!sp_get(&g->sp, v[i].a + o, tmp, k)) return tot ? tot : -14;
            int r = so_send(sk, tmp, (int)k);
            if (r < 0) return tot ? tot : r;
            tot += r; o += (u64)r;
            if ((u64)r < k) return tot;
        }
    }
    return tot;
}
static i64 recvnow(Guest *g, int sk, const Iov *v, int nv, int peek, u32 *ip, int *port) {
    i64 tot = 0;
    if (so_type(sk) != SO_TCP) {
        int r = so_recv(sk, tmp, sizeof tmp, peek, ip, port);
        if (r <= 0) return r;
        for (int i = 0; i < nv && tot < r; i++) { u64 k = v[i].n < (u64)(r - tot) ? v[i].n : (u64)(r - tot); if (k && !sp_put(&g->sp, v[i].a, tmp + tot, k)) return -14; tot += (i64)k; }
        return tot;
    }
    for (int i = 0; i < nv; i++) for (u64 o = 0; o < v[i].n;) {
        u64 k = v[i].n - o < sizeof tmp ? v[i].n - o : sizeof tmp;
        int r = so_recv(sk, tmp, (int)k, peek, ip, port);
        if (r <= 0) return tot ? tot : r;
        if (!sp_put(&g->sp, v[i].a + o, tmp, (u64)r)) return -14;
        tot += r; o += (u64)r;
        if ((u64)r < k || peek) return tot;
    }
    return tot;
}
static i64 sendv(Guest *g, Thr *t, Fd *f, const Iov *v, int nv, int nb, u64 a, u64 al) {
    u32 ip = 0; int port = 0, r;
    if (a && al && (r = rdaddr(g, a, al, &ip, &port))) return r;
    u64 want = 0, did = t->b0 ? t->bl_arg : 0;
    for (int i = 0; i < nv; i++) want += v[i].n;
    i64 n = sendnow(g, f->sk, v, nv, did, ip, port, a && al);
    if (n == -11 || (n >= 0 && did + (u64)n < want)) {
        if (nb || f->flags & 04000) return n;
        if (n > 0) did += (u64)n;
        block(t);
        t->bl_arg = did;
        return 0;
    }
    return n < 0 ? did ? (i64)did : n : (i64)did + n;
}
static i64 recvv(Guest *g, Thr *t, Fd *f, const Iov *v, int nv, int nb, int peek, u64 a, u64 lp) {
    u32 ip = 0; int port = 0;
    i64 n = recvnow(g, f->sk, v, nv, peek, &ip, &port);
    if (n == -11 && !nb && !(f->flags & 04000)) { if (f->rto && waited(t, f->rto)) { t->act = ACT_RET; return -11; } return (i64)block(t); }
    if (n >= 0) wraddr(g, a, lp, ip, port);
    return n;
}
i64 gs_read(Guest *g, Thr *t, int fd, u64 b, u64 n) { SOCK(fd); Iov v = {b, n}; return recvv(g, t, f, &v, 1, 0, 0, 0, 0); }
i64 gs_write(Guest *g, Thr *t, int fd, u64 b, u64 n) { SOCK(fd); Iov v = {b, n}; return sendv(g, t, f, &v, 1, 0, 0, 0); }
static int dontwait(Guest *g, int fl) { return g->os == OS_LINUX ? fl & 0x40 : g->os == OS_MAC ? fl & 0x80 : 0; }
i64 gs_send(Guest *g, Thr *t, int fd, u64 b, u64 n, int fl, u64 a, u64 al) { SOCK(fd); Iov v = {b, n}; return sendv(g, t, f, &v, 1, dontwait(g, fl), a, al); }
i64 gs_recv(Guest *g, Thr *t, int fd, u64 b, u64 n, int fl, u64 a, u64 lp) { SOCK(fd); Iov v = {b, n}; return recvv(g, t, f, &v, 1, dontwait(g, fl), fl & 2, a, lp); }
i64 gs_msg(Guest *g, Thr *t, int fd, u64 m, int fl, int send) {      /* sendmsg, recvmsg */
    SOCK(fd);
    Iov v[32]; int lin = g->os == OS_LINUX, n = (int)LD(m + 24, 4);
    u64 iv = LD(m + 16, 8), na = LD(m, 8);
    if (n > 32) n = 32;
    for (int i = 0; i < n; i++) v[i] = (Iov){LD(iv + i * 16, 8), LD(iv + i * 16 + 8, 8)};
    if (send) return sendv(g, t, f, v, n, dontwait(g, fl), na, LD(m + 8, 4));
    i64 r = recvv(g, t, f, v, n, dontwait(g, fl), fl & 2, na, na ? m + 8 : 0);
    if (t->act != ACT_BLOCK && r >= 0) { STO(m + 40, 0, lin ? 8 : 4); STO(m + (lin ? 48 : 44), 0, 4); }
    return r;
}
i64 gs_bind(Guest *g, int fd, u64 a, u64 n) { SOCK(fd); u32 ip; int port, r = rdaddr(g, a, n, &ip, &port); return r ? r : so_bind(f->sk, ip, port); }
i64 gs_listen(Guest *g, int fd, int n) { SOCK(fd); return so_listen(f->sk, n); }
i64 gs_shutdown(Guest *g, int fd, int how) { SOCK(fd); return so_shut(f->sk, how); }
i64 gs_name(Guest *g, int fd, u64 a, u64 lp, int peer) {
    SOCK(fd);
    u32 ip; int port;
    so_name(f->sk, peer, &ip, &port);
    if (peer && (so_type(f->sk) == SO_TCP ? so_state(f->sk) != 2 : !ip)) return -107;
    wraddr(g, a, lp, ip, port);
    return 0;
}
i64 gs_setopt(Guest *g, int fd, int lv, int o, u64 p, u64 n) {
    SOCK(fd);
    u32 v[4] = {0};
    if (n) sp_get(&g->sp, p, v, n < 16 ? n : 16);
    int sol = g->os == OS_LINUX ? 1 : 0xFFFF;
    if (lv == sol && o == (g->os == OS_LINUX ? 20 : 0x1006)) f->rto = g->os == OS_WIN ? v[0] : v[0] * 1000 + v[2] / 1000;
    return 0;
}
i64 gs_getopt(Guest *g, int fd, int lv, int o, u64 p, u64 lp) {
    SOCK(fd);
    int sol = g->os == OS_LINUX ? 1 : 0xFFFF; u32 v = 0, l = 4;
    if (lv == sol && o == (g->os == OS_LINUX ? 4 : 0x1007)) v = (u32)oserr(g, so_take_err(f->sk));
    else if (lv == sol && o == (g->os == OS_LINUX ? 3 : 0x1008)) v = so_type(f->sk) == SO_TCP ? 1 : 2;
    else if (lv == sol && (o == (g->os == OS_LINUX ? 7 : 0x1001) || o == (g->os == OS_LINUX ? 8 : 0x1002))) v = 131072;
    sp_put(&g->sp, p, &v, 4);
    if (lp) sp_put(&g->sp, lp, &l, 4);
    return 0;
}
int gs_eof(Guest *g, int fd) { Fd *f = sf(g, fd); return f && so_type(f->sk) == SO_TCP && so_state(f->sk) != 3 && so_state(f->sk) != 1 && so_ready(f->sk, 0) && !so_avail(f->sk); }
int gs_err(Guest *g, int fd) { Fd *f = sf(g, fd); return f && so_state(f->sk) < 0; }
int gs_edge(Guest *g, int fd, int wr, u32 *last) { Fd *f = sf(g, fd); if (!f) return 1; u32 s = so_seq(f->sk, wr) + 1; if (s == *last) return 0; *last = s; return 1; }

/* ---------------------------------------------------------------- C-level calls for Windows and Mac programs */
#define N(n) static u64 n_##n(Guest *g, Thr *t)
static int FDA(Guest *g, u64 h) { if (g->os != OS_WIN) return (int)h; u64 i = (h - HBASE) / 4; return h >= HBASE && i < NHN && WS->h[i].kind == H_SOCK ? WS->h[i].fd : -1; }
static Hn *HN(Guest *g, u64 h) { return FDA(g, h) >= 0 ? &WS->h[(h - HBASE) / 4] : 0; }
static u64 newh(Guest *g, Thr *t, i64 fd) {                          /* descriptor -> what this system calls a socket */
    if (fd < 0 && g->os == OS_WIN) { ret(g, t, fd); return ~0ull; }
    if (fd < 0 || g->os != OS_WIN || t->act == ACT_BLOCK) return ret(g, t, fd);
    for (int i = 0; i < NHN; i++) if (!WS->h[i].kind) { memset(&WS->h[i], 0, sizeof(Hn)); WS->h[i].kind = H_SOCK; WS->h[i].fd = (int)fd; return HBASE + (u64)i * 4; }
    g_close(g, (int)fd);
    ret(g, t, -24);
    return ~0ull;
}
N(socket) { int dom = (int)A(0); if (g->os == OS_WIN && !dom) dom = 2; int ty = (int)A(1), pr = (int)A(2); if (g->os == OS_WIN && !ty) ty = pr == 17 ? 2 : 1; return newh(g, t, gs_socket(g, dom, ty, pr, 0)); }
N(connect) { return ret(g, t, gs_connect(g, t, FDA(g, A(0)), A(1), (u32)A(2))); }
N(bind) { return ret(g, t, gs_bind(g, FDA(g, A(0)), A(1), (u32)A(2))); }
N(listen) { return ret(g, t, gs_listen(g, FDA(g, A(0)), (int)A(1))); }
N(accept) { return newh(g, t, gs_accept(g, t, FDA(g, A(0)), A(1), A(2), 0)); }
#define LEN(i) (g->os == OS_WIN ? (u64)(u32)A(i) : A(i))
N(send) { return ret(g, t, gs_send(g, t, FDA(g, A(0)), A(1), LEN(2), (int)A(3), 0, 0)); }
N(sendto) { return ret(g, t, gs_send(g, t, FDA(g, A(0)), A(1), LEN(2), (int)A(3), A(4), (u32)A(5))); }
N(recv) { return ret(g, t, gs_recv(g, t, FDA(g, A(0)), A(1), LEN(2), (int)A(3), 0, 0)); }
N(recvfrom) { return ret(g, t, gs_recv(g, t, FDA(g, A(0)), A(1), LEN(2), (int)A(3), A(4), A(5))); }
N(sendmsg) { return ret(g, t, gs_msg(g, t, FDA(g, A(0)), A(1), (int)A(2), 1)); }
N(recvmsg) { return ret(g, t, gs_msg(g, t, FDA(g, A(0)), A(1), (int)A(2), 0)); }
N(shutdown) { return ret(g, t, gs_shutdown(g, FDA(g, A(0)), (int)A(1))); }
N(getsockname) { return ret(g, t, gs_name(g, FDA(g, A(0)), A(1), A(2), 0)); }
N(getpeername) { return ret(g, t, gs_name(g, FDA(g, A(0)), A(1), A(2), 1)); }
N(setsockopt) { return ret(g, t, gs_setopt(g, FDA(g, A(0)), (int)A(1), (int)A(2), A(3), (u32)A(4))); }
N(getsockopt) { return ret(g, t, gs_getopt(g, FDA(g, A(0)), (int)A(1), (int)A(2), A(3), A(4))); }
static u64 rwv(Guest *g, Thr *t, int wr) { i64 tot = 0; for (int i = 0; i < (int)A(2); i++) { u64 e = A(1) + (u64)i * 16, l = LD(e + 8, 8); if (!l) continue; i64 r = wr ? g_write(g, t, (int)A(0), LD(e, 8), l) : g_read(g, t, (int)A(0), LD(e, 8), l); if (t->act == ACT_BLOCK) { if (!tot) return 0; t->act = ACT_RET; t->b0 = 0; break; } if (r < 0) return tot ? (u64)tot : ret(g, t, r); tot += r; if ((u64)r < l) break; } return (u64)tot; }
N(readv) { return rwv(g, t, 0); }
N(writev) { return rwv(g, t, 1); }
N(sockpair) { return ret(g, t, -95); }
N(htons) { (void)t; u32 v = (u32)A(0); return (v >> 8 & 255) | (v & 255) << 8; }
N(htonl) { (void)t; return __builtin_bswap32((u32)A(0)); }
static u32 num(const char **s) { u32 v = 0, b = 10; if (**s == '0') { b = 8; if ((s[0][1] | 32) == 'x') { b = 16; *s += 2; } } for (;; (*s)++) { int c = **s, d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : 99; if ((u32)d >= b) return v; v = v * b + (u32)d; } }
static int aton(const char *s, u32 *ip) { u32 p[4]; int n = 0; if (*s < '0' || *s > '9') return 0; for (;;) { p[n++] = num(&s); if (*s != '.' || n == 4) break; s++; } if (*s && *s != ' ') return 0; u32 v = p[n - 1]; for (int i = 0; i < n - 1; i++) { if (p[i] > 255) return 0; v |= p[i] << (24 - 8 * i); } *ip = v; return 1; }
N(inet_addr) { char b[64]; u32 ip; g_s(g, t, A(0), b, 64); return aton(b, &ip) ? __builtin_bswap32(ip) : 0xFFFFFFFF; }
N(inet_aton) { char b[64]; u32 ip; g_s(g, t, A(0), b, 64); if (!aton(b, &ip)) return 0; STO(A(1), __builtin_bswap32(ip), 4); return 1; }
static u64 statbuf(Guest *g, int k) { if (!g->netbuf) g->netbuf = g_alloc(g, 512); return g->netbuf + (u64)k; }
N(inet_ntoa) { char b[16]; ip_str(__builtin_bswap32((u32)A(0)), b); g_puts(t, statbuf(g, 0), b); return statbuf(g, 0); }
N(inet_pton) { char b[64]; u32 ip; if ((int)A(0) != 2) return ret(g, t, -97); g_s(g, t, A(1), b, 64); if (!ip_parse(b, &ip)) return 0; STO(A(2), __builtin_bswap32(ip), 4); return 1; }
N(inet_ntop) { char b[16]; if ((int)A(0) != 2) { ret(g, t, -97); return 0; } ip_str(__builtin_bswap32((u32)LD(A(1), 4)), b); if ((u32)slen(b) >= (u32)A(3)) { ret(g, t, -28); return 0; } g_puts(t, A(2), b); return A(2); }
/* names */
static int service(const char *s) { static const struct { const char *n; int p; } sv[] = {{"http", 80}, {"https", 443}, {"domain", 53}, {"ssh", 22}, {"ftp", 21}, {"telnet", 23}, {"smtp", 25}, {"ntp", 123}, {"imap", 143}, {"echo", 7}, {"daytime", 13}, {"discard", 9}}; if (*s >= '0' && *s <= '9') return katoi(s); for (u32 i = 0; i < sizeof sv / sizeof *sv; i++) if (sieq(sv[i].n, s)) return sv[i].p; return -1; }
static u64 gai(Guest *g, Thr *t, int wide) {
    char n[160] = "", s[40] = "";
    int nx = g->os == OS_WIN ? 11001 : g->os == OS_MAC ? 8 : -2, again = g->os == OS_WIN ? 11002 : g->os == OS_MAC ? 2 : -3;
    u64 h = A(2);
    int fl = h ? (int)LD(h, 4) : 0, fam = h ? (int)LD(h + 4, 4) : 0, ty = h ? (int)LD(h + 8, 4) : 0, pr = h ? (int)LD(h + 12, 4) : 0, port = 0;
    u32 ip = fl & 1 ? 0 : 0x7F000001;
    if (A(0)) { if (wide) g_ws(g, t, A(0), n, 160); else g_s(g, t, A(0), n, 160); }
    if (A(1)) { if (wide) g_ws(g, t, A(1), s, 40); else g_s(g, t, A(1), s, 40); if ((port = service(s)) < 0) return g->os == OS_WIN ? 10109 : 8; }
    if (fam && fam != 2) return (u64)(i64)nx;
    if (A(0)) { if (fl & 4) { if (!ip_parse(n, &ip)) return (u64)(i64)nx; } else { int r = dns_find(n, &ip); if (!r) return block(t); if (r < 0) return (u64)(i64)(r == -1 ? nx : again); } }
    u64 first = 0, last = 0;
    for (int k = 0; k < 2; k++) {
        int st = k ? 2 : 1;
        if (ty && ty != st) continue;
        u64 a = g_alloc(g, 96 + 352);
        u8 sa[16];
        STO(a, 0, 4); STO(a + 4, 2, 4); STO(a + 8, (u64)st, 4); STO(a + 12, (u64)(pr ? pr : st == 1 ? 6 : 17), 4); STO(a + 16, 16, 8); STO(a + 24, 0, 8); STO(a + 32, a + 48, 8); STO(a + 40, 0, 8);
        mkaddr(g, sa, ip, port);
        sp_put(&g->sp, a + 48, sa, 16);
        if (!first && (fl & 2)) { if (wide) g_putw(t, a + 96, n, 160); else g_puts(t, a + 96, n); STO(a + 24, a + 96, 8); }
        if (last) STO(last + 40, a, 8); else first = a;
        last = a;
    }
    if (!first) return g->os == OS_WIN ? 10044 : 10;
    STO(A(3), first, 8);
    return 0;
}
N(getaddrinfo) { return gai(g, t, 0); }
N(GetAddrInfoW) { return gai(g, t, 1); }
N(freeaddrinfo) { for (u64 a = A(0), n; a; a = n) { n = LD(a + 40, 8); g_mfree(g, a); } return 0; }
N(gai_strerror) { int e = (int)A(0); g_puts(t, statbuf(g, 32), e == 8 || e == 11001 ? "nodename nor servname provided, or not known" : e == 2 || e == 11002 ? "temporary failure in name resolution" : "name lookup failed"); return statbuf(g, 32); }
N(getnameinfo) {
    u32 ip; int port; char b[20];
    if (rdaddr(g, A(0), (u32)A(1), &ip, &port)) return g->os == OS_WIN ? 10047 : 5;
    if (A(2) && (u32)A(3)) { ip_str(ip, b); if ((u32)A(3) <= (u32)slen(b)) return 12; g_puts(t, A(2), b); }
    if (A(4) && (u32)A(5)) { fmt(b, 20, "%d", port); if ((u32)A(5) <= (u32)slen(b)) return 12; g_puts(t, A(4), b); }
    return 0;
}
N(gethostbyname) {
    char n[160]; u32 ip = 0;
    g_s(g, t, A(0), n, 160);
    int r = dns_find(n, &ip);
    if (!r) return block(t);
    if (r < 0) { if (g->os == OS_WIN) werr(g, t, 11001); return 0; }
    u64 a = statbuf(g, 100), v = g->os == OS_WIN;                    /* hostent, address list, address, name */
    STO(a, a + 72, 8); STO(a + 8, a + 40, 8); if (v) { STO(a + 16, 2, 2); STO(a + 18, 4, 2); } else { STO(a + 16, 2, 4); STO(a + 20, 4, 4); } STO(a + 24, a + 32, 8);
    STO(a + 32, a + 48, 8); STO(a + 40, 0, 8); STO(a + 48, __builtin_bswap32(ip), 4);
    g_puts(t, a + 72, n);
    return a;
}
/* ---- Windows only ---- */
void gs_drop(Guest *g, u64 h);
N(closesocket) { Hn *x = HN(g, A(0)); if (!x) return ret(g, t, -9); gs_drop(g, A(0)); g_close(g, x->fd); x->kind = 0; return 0; }
N(ioctlsocket) { Hn *x = HN(g, A(0)); if (!x) return ret(g, t, -9); Fd *f = &g->fd[x->fd]; u32 c = (u32)A(1); if (c == 0x8004667E) f->flags = (f->flags & ~04000) | (LD(A(2), 4) ? 04000 : 0); if (c == 0x4004667F) STO(A(2), (u32)so_avail(f->sk), 4); return 0; }
static u64 done(Thr *t, u64 v) { t->act = ACT_RET; return v; }
N(wselect) {
    int n = 0; u64 tv = A(4);
    static u64 r[2][64]; int c[2] = {0, 0};
    for (int w = 0; w < 2; w++) { u64 s = A(1 + w); if (!s) continue; for (u32 i = 0, k = (u32)LD(s, 4); i < k && i < 64; i++) { u64 h = LD(s + 8 + i * 8, 8); int fd = FDA(g, h); if (fd < 0) return ret(g, t, -9); if (g_ready(g, fd, w) && !(w && gs_err(g, fd))) { r[w][c[w]++] = h; n++; } } }
    int bad = 0; u64 es = A(3);
    if (es) for (u32 i = 0, k = (u32)LD(es, 4); i < k && i < 64; i++) { u64 h = LD(es + 8 + i * 8, 8); if (gs_err(g, FDA(g, h))) { STO(es + 8 + (u64)bad++ * 8, h, 8); n++; } }
    if (!n && (!tv || !waited(t, LD(tv, 4) * 1000 + LD(tv + 4, 4) / 1000))) return block(t);
    for (int w = 0; w < 2; w++) if (A(1 + w)) { STO(A(1 + w), (u32)c[w], 4); for (int i = 0; i < c[w]; i++) STO(A(1 + w) + 8 + i * 8, r[w][i], 8); }
    if (es) STO(es, (u32)bad, 4);
    return done(t, (u64)n);
}
N(FDIsSet) { u64 s = A(1); for (u32 i = 0, k = (u32)LD(s, 4); i < k && i < 64; i++) if (LD(s + 8 + i * 8, 8) == A(0)) return 1; return 0; }
N(WSAPoll) {
    int n = 0, ms = (int)A(2);
    for (u32 i = 0; i < (u32)A(1); i++) { u64 p = A(0) + i * 16; int fd = FDA(g, LD(p, 8)); u32 e = (u32)LD(p + 8, 2), r = 0; if (fd < 0) r = 4; else { if ((e & 0x300) && g_ready(g, fd, 0)) r |= 0x100; if ((e & 0x10) && g_ready(g, fd, 1)) r |= 0x10; if (gs_err(g, fd)) r |= 1; if (gs_eof(g, fd)) r |= 2; } STO(p + 10, r, 2); n += r != 0; }
    if (n || !ms) return (u64)n;
    if (ms > 0 && waited(t, (u64)ms)) return done(t, 0);
    return block(t);
}
N(WSASocket) { int dom = (int)A(0), ty = (int)A(1); if (!ty) ty = 1; return newh(g, t, gs_socket(g, dom ? dom : 2, ty, (int)A(2), 0)); }
/* overlapped operations wait here until they can finish; sock_tick completes them */
typedef struct { int used, op, nv, port, to; u64 h, ov, from, flen, aux; u32 ip; Iov v[16]; } Pd;     /* op: 1 send 2 recv 3 connect 4 accept */
#define NPD 64
#define PD ((Pd *)WS->pd)
static void gput(Guest *g, u64 a, u64 v, int z) { sp_put(&g->sp, a, &v, (u64)z); }
static int complete(Guest *g, Pd *p, i64 n) {
    if (g->trace) klog("  io done: op %d sock %x ov %x -> %d", p->op, (u32)p->h, (u32)p->ov, (int)n);
    Hn *x = HN(g, p->h), *q = 0; u64 ev = 0;
    if (x && x->iocp) { q = &WS->h[(x->iocp - HBASE) / 4]; if (q->kind != H_IOCP) q = 0; }
    sp_get(&g->sp, p->ov + 24, &ev, 8);
    if (q && !(ev & 1)) { if (q->qn >= 64) return 0; q->q[q->qn++] = (Pkt){x->key, p->ov, n < 0 ? 0 : (u32)n}; }
    gput(g, p->ov, n < 0 ? (u64)oserr(g, (int)-n) : 0, 8); gput(g, p->ov + 8, n < 0 ? 0 : (u64)n, 8);
    u64 i = ((ev & ~1ull) - HBASE) / 4;
    if (ev & ~1ull && i < NHN && WS->h[i].kind == H_EVENT) WS->h[i].set = 1;
    p->used = 0;
    return 1;
}
static void trypd(Guest *g, Pd *p) {
    Fd *f = sf(g, FDA(g, p->h)); i64 n;
    if (!f) { complete(g, p, -125); return; }
    { Hn *x = HN(g, p->h); if (x && x->iocp) { Hn *q = &WS->h[(x->iocp - HBASE) / 4]; if (q->kind == H_IOCP && q->qn >= 64) return; } }
    if (p->op == 1) {
        n = sendnow(g, f->sk, p->v, p->nv, p->aux, p->ip, p->port, p->to);
        u64 want = 0;
        for (int i = 0; i < p->nv; i++) want += p->v[i].n;
        if (n > 0) p->aux += (u64)n;
        if (n == -11 || (n >= 0 && p->aux < want)) return;
        if (n >= 0) n = (i64)p->aux;
    } else if (p->op == 2) {
        u32 ip = 0; int port = 0;
        n = recvnow(g, f->sk, p->v, p->nv, 0, &ip, &port);
        if (n == -11) return;
        if (n >= 0) wraddr(g, p->from, p->flen, ip, port);
    } else if (p->op == 3) {
        int s = so_state(f->sk);
        if (s == 1) return;
        n = s < 0 ? -(i64)so_take_err(f->sk) : 0;
        if (!n && p->nv) n = sendnow(g, f->sk, p->v, p->nv, 0, 0, 0, 0);
    } else {
        int c = so_accept(f->sk);
        if (c == -11) return;
        n = c < 0 ? c : 0;
        Fd *a = sf(g, FDA(g, p->aux));
        if (c >= 0 && !a) { so_close(c); n = -125; }
        else if (c >= 0) { u8 b[16]; u32 ip; int port; so_close(a->sk); a->sk = c; so_name(c, 0, &ip, &port); mkaddr(g, b, ip, port); sp_put(&g->sp, p->from, b, 16); so_name(c, 1, &ip, &port); mkaddr(g, b, ip, port); sp_put(&g->sp, p->from + p->flen, b, 16); }
    }
    complete(g, p, n);
}
void gs_tick(Guest *g) { if (WS->npd && PD) { int n = 0; for (int i = 0; i < NPD; i++) if (PD[i].used) { trypd(g, &PD[i]); n += PD[i].used; } WS->npd = n; } }
void gs_free(Guest *g) { kfree(WS->pd); WS->pd = 0; }
static int cancel(Guest *g, u64 h, u64 ov) { int n = 0; for (int i = 0; PD && i < NPD; i++) if (PD[i].used && PD[i].h == h && (!ov || PD[i].ov == ov)) { complete(g, &PD[i], -125); PD[i].used = 0; n++; } return n; }
void gs_drop(Guest *g, u64 h) { cancel(g, h, 0); }
static Pd *newpd(Guest *g, Thr *t, u64 h, u64 ov, int op) {
    if (!PD) { WS->pd = kmalloc(sizeof(Pd) * NPD); if (!PD) return 0; memset(PD, 0, sizeof(Pd) * NPD); }
    for (int i = 0; i < NPD; i++) if (!PD[i].used) { Pd *p = &PD[i]; memset(p, 0, sizeof *p); p->used = 1; p->h = h; p->ov = ov; p->op = op; STO(ov, 0x103, 8); STO(ov + 8, 0, 8); WS->npd++; return p; }
    return 0;
}
static u64 pending(Guest *g, Thr *t, u64 bad) { werr(g, t, 997); return bad; }
static int wbufs(Guest *g, Thr *t, u64 b, int n, Iov *v) { if (n > 16) n = 16; for (int i = 0; i < n; i++) v[i] = (Iov){LD(b + i * 16 + 8, 8), LD(b + i * 16, 4)}; return n; }
static u64 wsend(Guest *g, Thr *t, u64 a, u64 al, u64 ov) {
    int fd = FDA(g, A(0)); Fd *f = sf(g, fd); u32 ip = 0; int port = 0, r;
    if (!f) return ret(g, t, -9);
    if (a && (r = rdaddr(g, a, al, &ip, &port))) return ret(g, t, r);
    if (!ov) { Iov v[16]; i64 n = sendv(g, t, f, v, wbufs(g, t, A(1), (int)A(2), v), 0, a, al); if (t->act == ACT_BLOCK) return 0; if (n < 0) return ret(g, t, n); if (A(3)) STO(A(3), (u64)n, 4); return 0; }
    Pd *p = newpd(g, t, A(0), ov, 1);
    if (!p) return ret(g, t, -105);
    p->nv = wbufs(g, t, A(1), (int)A(2), p->v); p->ip = ip; p->port = port; p->to = a != 0;
    return pending(g, t, 0xFFFFFFFF);
}
N(WSASend) { return wsend(g, t, 0, 0, A(5)); }
N(WSASendTo) { return wsend(g, t, A(5), (u32)A(6), A(7)); }
static u64 wrecv(Guest *g, Thr *t, u64 a, u64 lp, u64 ov) {
    Fd *f = sf(g, FDA(g, A(0)));
    if (!f) return ret(g, t, -9);
    if (!ov) { Iov v[16]; i64 n = recvv(g, t, f, v, wbufs(g, t, A(1), (int)A(2), v), 0, 0, a, lp); if (t->act == ACT_BLOCK) return 0; if (n < 0) return ret(g, t, n); if (A(3)) STO(A(3), (u64)n, 4); return 0; }
    Pd *p = newpd(g, t, A(0), ov, 2);
    if (!p) return ret(g, t, -105);
    p->nv = wbufs(g, t, A(1), (int)A(2), p->v); p->from = a; p->flen = lp;
    return pending(g, t, 0xFFFFFFFF);
}
N(WSARecv) { return wrecv(g, t, 0, 0, A(5)); }
N(WSARecvFrom) { return wrecv(g, t, A(5), A(6), A(7)); }
N(ConnectEx) {
    Fd *f = sf(g, FDA(g, A(0))); u32 ip; int port, r;
    if (!f) { ret(g, t, -9); return 0; }
    if ((r = rdaddr(g, A(1), (u32)A(2), &ip, &port)) || (r = so_connect(f->sk, ip, port))) { ret(g, t, r); return 0; }
    Pd *p = newpd(g, t, A(0), A(6), 3);
    if (!p) { ret(g, t, -105); return 0; }
    if (A(3) && (u32)A(4)) { p->v[0] = (Iov){A(3), (u32)A(4)}; p->nv = 1; }
    return pending(g, t, 0);
}
N(AcceptEx) { if (!sf(g, FDA(g, A(0)))) { ret(g, t, -9); return 0; } Pd *p = newpd(g, t, A(0), A(7), 4); if (!p) { ret(g, t, -105); return 0; } p->aux = A(1); p->from = A(2) + (u32)A(3); p->flen = (u32)A(4); return pending(g, t, 0); }
N(GetAcceptExSockaddrs) { u64 b = A(0) + (u32)A(1); if (A(4)) STO(A(4), b, 8); if (A(5)) STO(A(5), 16, 4); if (A(6)) STO(A(6), b + (u32)A(2), 8); if (A(7)) STO(A(7), 16, 4); return 0; }
N(WSAIoctl) {
    u32 c = (u32)A(1);
    if (c == 0xC8000006) {
        u64 id = LD(A(2), 4);
        const char *n = id == 0x25A207B9 ? "ConnectEx" : id == 0xB5367DF1 ? "AcceptEx" : id == 0xB5367DF2 ? "GetAcceptExSockaddrs" : 0;
        if (!n) return ret(g, t, -95);
        STO(A(4), win_fn(g, n), 8); if (A(6)) STO(A(6), 8, 4);
        return 0;
    }
    if (c == 0x8004667E) { Fd *f = sf(g, FDA(g, A(0))); if (f) f->flags = (f->flags & ~04000) | (LD(A(2), 4) ? 04000 : 0); return 0; }
    if (A(6)) STO(A(6), 0, 4);
    return 0;
}
N(WSAGetOverlapped) { u64 o = A(1), s = LD(o, 8); if (s == 0x103) { if ((int)A(3)) return block(t); werr(g, t, 996); return 0; } if (A(2)) STO(A(2), LD(o + 8, 4), 4); if (A(4)) STO(A(4), 0, 4); if (s) { werr(g, t, (u32)s); return 0; } return 1; }
N(CancelIoEx) { if (!HN(g, A(0))) return 0; int n = cancel(g, A(0), A(1)); if (!n) werr(g, t, 1168); return n > 0; }
N(zero) { UN; return 0; }
N(WSAStartup) { u64 d = A(1); STO(d, 0x202, 2); STO(d + 2, 0x202, 2); STO(d + 4, 0, 4); STO(d + 8, 0, 8); return 0; (void)g; }
N(gethostname) { g_puts(t, A(0), "tandem"); return 0; (void)g; }

const Sym sock_syms[] = {
#define B(n) {#n, n_##n}
    B(socket), B(connect), B(bind), B(listen), B(accept), B(send), B(sendto), B(recv), B(recvfrom), B(shutdown), B(getsockname), B(getpeername), B(setsockopt), B(getsockopt), B(htons), B(htonl), {"ntohs", n_htons}, {"ntohl", n_htonl}, B(inet_addr), B(inet_ntoa), B(inet_pton), B(inet_ntop), {"InetPtonA", n_inet_pton}, {"InetNtopA", n_inet_ntop}, B(getaddrinfo), B(freeaddrinfo), B(getnameinfo), B(gethostbyname), B(gethostname), {0, 0}
};
const Sym msock_syms[] = {B(sendmsg), B(recvmsg), B(readv), B(writev), {"socketpair", n_sockpair}, B(inet_aton), B(gai_strerror), {0, 0}};
const Sym wsock_syms[] = {
    B(closesocket), B(ioctlsocket), {"select", n_wselect}, {"__WSAFDIsSet", n_FDIsSet}, B(WSAPoll), {"WSASocketW", n_WSASocket}, {"WSASocketA", n_WSASocket}, B(WSASend), B(WSASendTo), B(WSARecv), B(WSARecvFrom), {"WSAConnect", n_connect}, {"WSAAccept", n_accept}, B(ConnectEx), B(AcceptEx), B(GetAcceptExSockaddrs), B(WSAIoctl), {"WSAGetOverlappedResult", n_WSAGetOverlapped}, B(CancelIoEx), B(GetAddrInfoW), {"FreeAddrInfoW", n_freeaddrinfo}, B(WSAStartup), {"WSACleanup", n_zero}, {"gai_strerrorA", n_gai_strerror}, {0, 0}
};
