/* Tandem OS - Ethernet, ARP, IPv4, ICMP, UDP, TCP, DHCP and DNS, written from the RFCs. */
#include "net.h"
u64 plat_ns(void);
NetInfo net;
u64 net_ms(void) { return plat_ns() / 1000000; }

/* ---------------------------------------------------------------- random numbers: ChaCha20 keyed from hardware, timing jitter and the clock */
static u32 rk[8];
static int rseeded; static u64 rctr;
#define ROL(v, n) ((v) << (n) | (v) >> (32 - (n)))
#define QR(a, b, c, d) a += b; d = ROL(d ^ a, 16); c += d; b = ROL(b ^ c, 12); a += b; d = ROL(d ^ a, 8); c += d; b = ROL(b ^ c, 7);
static void chacha(const u32 *k, u64 ctr, u32 *o) {
    u32 s[16] = {0x61707865, 0x3320646e, 0x79622d32, 0x6b206574, k[0], k[1], k[2], k[3], k[4], k[5], k[6], k[7], (u32)ctr, (u32)(ctr >> 32), 0, 0}, x[16];
    memcpy(x, s, 64);
    for (int i = 0; i < 10; i++) { QR(x[0], x[4], x[8], x[12]) QR(x[1], x[5], x[9], x[13]) QR(x[2], x[6], x[10], x[14]) QR(x[3], x[7], x[11], x[15]) QR(x[0], x[5], x[10], x[15]) QR(x[1], x[6], x[11], x[12]) QR(x[2], x[7], x[8], x[13]) QR(x[3], x[4], x[9], x[14]) }
    for (int i = 0; i < 16; i++) o[i] = x[i] + s[i];
}
static void rmix(const void *d, u32 n) { const u8 *p = d; u32 o[16]; while (n) { u32 k = n > 32 ? 32 : n; for (u32 i = 0; i < k; i++) ((u8 *)rk)[i] ^= p[i]; chacha(rk, rctr++, o); memcpy(rk, o, 32); p += k; n -= k; } }
void rand_bytes(void *b, u32 n) {
    u32 o[16];
    if (!rseeded) {
        u8 e[64]; u64 j[64]; int h, m, s, y, mo, d;
        rseeded = 1;
        int hw = plat_entropy(e, 64);
        if (hw) rmix(e, 64);
        volatile u32 sink = 0;
        for (int r = 0; r < 32; r++) { for (int i = 0; i < 64; i++) { u64 a = cycles(); for (int k = 0; k < 40 + (int)(a & 31); k++) sink += (u32)a * (u32)k; j[i] = cycles() ^ a << 32; } rmix(j, sizeof j); }
        rtc_time(&h, &m, &s); rtc_date(&y, &mo, &d);
        j[0] = (u64)y << 40 | (u64)mo << 32 | (u64)d << 24 | (u64)h << 16 | (u64)m << 8 | (u64)s; j[1] = plat_ns();
        rmix(j, 16);
        klog("random: seeded from %s", hw ? "hardware and timing" : "timing jitter only (no hardware generator)");
    }
    u64 c = cycles();
    rmix(&c, 8);
    for (u8 *p = b; n;) { u32 k = n > 64 ? 64 : n; chacha(rk, rctr++, o); memcpy(p, o, k); p += k; n -= k; }
    chacha(rk, rctr++, o); memcpy(rk, o, 32);                        /* forget the old key */
}
static u32 rand32(void) { u32 v; rand_bytes(&v, 4); return v; }

/* ---------------------------------------------------------------- helpers */
static u32 g16(const u8 *p) { return (u32)(p[0] << 8 | p[1]); }
static u32 g32(const u8 *p) { return g16(p) << 16 | g16(p + 2); }
static void p16(u8 *p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void p32(u8 *p, u32 v) { p16(p, v >> 16); p16(p + 2, v & 65535); }
static u32 sum(const u8 *p, int n, u32 s) { for (; n > 1; p += 2, n -= 2) s += g16(p); if (n) s += (u32)p[0] << 8; return s; }
static u32 fold(u32 s) { while (s >> 16) s = (s & 65535) + (s >> 16); return ~s & 65535; }
int ip_parse(const char *s, u32 *ip) {
    u32 v = 0;
    for (int i = 0; i < 4; i++) { u32 n = 0; int d = 0; for (; *s >= '0' && *s <= '9' && d < 4; s++, d++) n = n * 10 + (u32)(*s - '0'); if (!d || n > 255) return 0; v = v << 8 | n; if (i < 3 && *s++ != '.') return 0; }
    if (*s) return 0;
    *ip = v;
    return 1;
}
char *ip_str(u32 i, char *b) { fmt(b, 16, "%u.%u.%u.%u", i >> 24, i >> 16 & 255, i >> 8 & 255, i & 255); return b; }

/* ---------------------------------------------------------------- ethernet, ARP, IP */
#define MTU 1500
typedef struct { u32 ip; u8 mac[6]; int state; u64 at; int tries; u8 *q[4]; int qn[4], nq; } Arp;    /* state 1 asking, 2 known */
static Arp arp[32];
static struct { u8 *b; int n; } loop[64];
static int lh, lt;
static u64 now, lastrx;
int net_active(void) { return lastrx && net_ms() - lastrx < 25; }
static const u8 bcast[6] = {255, 255, 255, 255, 255, 255};
static int txfull;                                                           /* the card took no more just now */
static void eth(u8 *f, const u8 *dst, int type, int n) { memcpy(f, dst, 6); memcpy(f + 6, net.mac, 6); p16(f + 12, (u32)type); if (n < 60) { memset(f + n, 0, (size_t)(60 - n)); n = 60; } net.tx += (u64)n; txfull = plat_net_send(f, n) != 0; }
static void arp_send(int op, u32 ip, const u8 *mac) { u8 f[64]; const u8 z[6] = {0}; p16(f + 14, 1); p16(f + 16, 0x800); f[18] = 6; f[19] = 4; p16(f + 20, (u32)op); memcpy(f + 22, net.mac, 6); p32(f + 28, net.ip); memcpy(f + 32, op == 1 ? z : mac, 6); p32(f + 38, ip); eth(f, op == 1 ? bcast : mac, 0x806, 42); }
static void arp_drop(Arp *a) { for (int i = 0; i < a->nq; i++) kfree(a->q[i]); a->nq = 0; }
static Arp *arp_get(u32 ip, int make) {
    Arp *o = &arp[0];
    for (int i = 0; i < 32; i++) { if (arp[i].state && arp[i].ip == ip) return &arp[i]; if (!arp[i].state) { if (o->state) o = &arp[i]; } else if (o->state && arp[i].at < o->at) o = &arp[i]; }
    if (!make) return 0;
    arp_drop(o);
    memset(o, 0, sizeof *o);
    o->ip = ip; o->state = 1;
    return o;
}
static void arp_in(const u8 *p, int n) {
    if (n < 28 || g16(p + 2) != 0x800) return;
    u32 sip = g32(p + 14), tip = g32(p + 24);
    if (!sip) return;
    Arp *a = arp_get(sip, net.ip && tip == net.ip);
    if (a) { memcpy(a->mac, p + 8, 6); a->state = 2; a->at = now; for (int i = 0; i < a->nq; i++) eth(a->q[i], a->mac, 0x800, a->qn[i]); arp_drop(a); }
    if (g16(p + 6) == 1 && net.ip && tip == net.ip) arp_send(2, sip, p + 8);
}
#ifdef NET_LOSS
int net_loss;                            /* tests: drop this many of every 1000 looped-back packets */
#endif
static int local(u32 ip) { return ip >> 24 == 127 || (net.ip && ip == net.ip); }
static int route(u32 ip) { return local(ip) || (net.up && net.ip && (net.gw || (ip & net.mask) == (net.ip & net.mask))); }
static u32 srcfor(u32 ip) { return ip >> 24 == 127 ? 0x7F000001 : net.ip; }
/* f has 14 bytes of room for ethernet, 20 for IP, then n bytes of payload */
static int ip_out(u8 *f, int proto, u32 src, u32 dst, int n) {
    static u16 id;
    u8 *h = f + 14;
    int tot = 20 + n;
    h[0] = 0x45; h[1] = 0; p16(h + 2, (u32)tot); p16(h + 4, ++id); p16(h + 6, 0x4000); h[8] = dst == 0xE00000FB ? 255 : 64; h[9] = (u8)proto; p16(h + 10, 0); p32(h + 12, src); p32(h + 16, dst);
    p16(h + 10, fold(sum(h, 20, 0)));
    if (local(dst)) {
#ifdef NET_LOSS
        if ((int)(rand32() % 1000) < net_loss) return 0;
#endif
        int nx = (lh + 1) & 63;
        if (nx == lt) return -105;
        if (!(loop[lh].b = kmalloc((u32)tot))) return -105;
        memcpy(loop[lh].b, h, (size_t)tot); loop[lh].n = tot; lh = nx;
        return 0;
    }
    if (!net.up) return -101;
    if (dst == 0xFFFFFFFF || (net.ip && dst == (net.ip | ~net.mask))) { eth(f, bcast, 0x800, tot + 14); return 0; }
    if (dst >> 28 == 14) { u8 m[6] = {1, 0, 0x5E, (u8)(dst >> 16 & 127), (u8)(dst >> 8), (u8)dst}; eth(f, m, 0x800, tot + 14); return 0; }
    if (!route(dst)) return -101;
    u32 hop = (dst & net.mask) == (net.ip & net.mask) ? dst : net.gw;
    Arp *a = arp_get(hop, 1);
    if (a->state == 2) { if (now - a->at > 60000) { a->at = now - 50000; arp_send(1, hop, 0); } eth(f, a->mac, 0x800, tot + 14); return 0; }
    if (a->nq < 4) { u8 *c = kmalloc(MTU + 64); if (c) { memcpy(c, f, (size_t)(tot + 14)); a->q[a->nq] = c; a->qn[a->nq++] = tot + 14; } }
    if (!a->tries) { a->at = now; a->tries = 1; arp_send(1, hop, 0); }
    return 0;
}

/* ---------------------------------------------------------------- sockets */
typedef struct Dg { struct Dg *next; u32 ip; int port, n; u8 d[]; } Dg;
typedef struct { u32 seq; int n; u8 *d; } Ooo;
enum { T_CLOSED, T_LISTEN, T_SYNSENT, T_SYNRCVD, T_EST, T_FIN1, T_FIN2, T_CLOSING, T_CLOSEW, T_LASTACK, T_TIMEW };
#define RB (256 << 10)
#define SB (128 << 10)
typedef struct {
    int used, type, st, refs, err, orphan, parent, q[32], nq, back;
    u32 lip, rip; int lp, rp;
    u32 rev, wev;
    Dg *dh, *dt; int nd;
    u8 *rb, *sb; u32 rh, rn, sh, sn;                                 /* rings: start and fill; sb starts at una */
    u32 iss, una, nxt, high, swnd, rcv, adv, cwnd, ssth, rttseq;
    int sws, wsok, mss, finq, finsent, finrx, shutr, dups, tries, rtt_on, ackn;
    u32 srtt, rvar, rto, wcap, good;
    u64 rttat, trtx, tack, tdead, tprobe;
    Ooo oo[32]; int noo;
int again; } Sock;
#define NS 128
static Sock sk[NS];
static u8 fr[MTU + 64];
static int eport;
static Sock *S(int s) { return s >= 0 && s < NS && sk[s].used ? &sk[s] : 0; }
static int synced_(Sock *s) { return s->st >= T_EST; }
static void ev(Sock *s) { s->rev++; s->wev++; }
int so_new(int type) {
    for (int i = 0; i < NS; i++) if (!sk[i].used) { Sock *s = &sk[i]; memset(s, 0, sizeof *s); s->used = 1; s->type = type; s->refs = 1; s->parent = -1; s->mss = 536; s->rto = 1000; s->wcap = 65536; return i; }
    return -24;
}
static void sfree(Sock *s) { while (s->dh) { Dg *d = s->dh; s->dh = d->next; kfree(d); } for (int i = 0; i < s->noo; i++) kfree(s->oo[i].d); kfree(s->rb); kfree(s->sb); memset(s, 0, sizeof *s); }
static int bufs(Sock *s) { if (!s->rb) s->rb = kmalloc(RB); if (!s->sb) s->sb = kmalloc(SB); return s->rb && s->sb; }
void so_ref(int s) { Sock *x = S(s); if (x) x->refs++; }
int so_type(int s) { Sock *x = S(s); return x ? x->type : 0; }
static int inuse(int type, int port, u32 ip) { for (int i = 0; i < NS; i++) if (sk[i].used && sk[i].type == type && sk[i].lp == port && (sk[i].st == T_LISTEN || type != SO_TCP || !sk[i].rp) && (!ip || !sk[i].lip || sk[i].lip == ip)) return 1; return 0; }
static int freeport(int type) { if (!eport) eport = 49152 + (int)(rand32() % 16000); for (int k = 0; k < 16000; k++) { if (++eport > 65500) eport = 49152; int busy = 0; for (int i = 0; i < NS; i++) busy |= sk[i].used && sk[i].type == type && sk[i].lp == eport; if (!busy) return eport; } return 0; }
int so_bind(int s, u32 ip, int port) {
    Sock *x = S(s);
    if (!x) return -9;
    if (x->lp) return -22;
    if (ip && !local(ip) && ip != 0xFFFFFFFF && ip >> 28 != 14) return -99;
    if (port && x->type != SO_ICMP && inuse(x->type, port, ip)) return -98;
    x->lip = ip; x->lp = port ? port : freeport(x->type);
    return x->lp ? 0 : -98;
}
static u32 window(Sock *s) {                                         /* what we let the other side send: less after losses, more when all goes well */
    u32 w = s->rn < s->wcap ? s->wcap - s->rn : 0;
    if (synced_(s) && (int)(s->adv - s->rcv) > (int)w) w = s->adv - s->rcv;      /* never take back what was already offered */
    return w > RB - s->rn ? RB - s->rn : w;
}
static void tcp_raw(u32 sip, int sp, u32 dip, int dp, u32 seq, u32 ack, int fl, u32 win, const u8 *opt, int no, int n) {   /* payload already at fr + 54 + no */
    u8 *h = fr + 34;
    int l = 20 + no + n;
    p16(h, (u32)sp); p16(h + 2, (u32)dp); p32(h + 4, seq); p32(h + 8, ack); h[12] = (u8)((20 + no) / 4 << 4); h[13] = (u8)fl; p16(h + 14, win > 65535 ? 65535 : win); p32(h + 16, 0);
    if (no) memcpy(h + 20, opt, (size_t)no);
    u8 ph[12]; p32(ph, sip); p32(ph + 4, dip); p16(ph + 8, 6); p16(ph + 10, (u32)l);
    p16(h + 16, fold(sum(h, l, sum(ph, 12, 0))));
    ip_out(fr, 6, sip, dip, l);
}
#define F_FIN 1
#define F_SYN 2
#define F_RST 4
#define F_PSH 8
#define F_ACK 16
static void seg(Sock *s, u32 seq, int n, int fl) {                   /* send n bytes of the send buffer from sequence number seq */
    u8 o[8]; int no = 0;
    if (fl & F_SYN) { o[0] = 2; o[1] = 4; p16(o + 2, 1460); no = 4; if (s->st == T_SYNSENT || s->wsok) { o[4] = 1; o[5] = 3; o[6] = 3; o[7] = 3; no = 8; } }
    if (n) { u32 at = (s->sh + (seq - s->una)) % SB, a = SB - at; if (a > (u32)n) a = (u32)n; memcpy(fr + 54, s->sb + at, a); memcpy(fr + 54 + a, s->sb, (size_t)n - a); }
    u32 w = window(s);
    if (!(fl & F_SYN) && s->wsok) w >>= 3;
    if (w > 65535) w = 65535;
    if (fl & F_ACK) { s->adv = s->rcv + (!(fl & F_SYN) && s->wsok ? w << 3 : w); s->tack = 0; s->ackn = 0; }
    tcp_raw(s->lip, s->lp, s->rip, s->rp, seq, fl & F_ACK ? s->rcv : 0, fl, w, o, no, n);
}
static int synced(Sock *s) { return s->st >= T_EST && s->st != T_TIMEW; }
static void push(Sock *s) {                                          /* send whatever the windows allow */
    if (!synced(s) || s->st == T_FIN2) return;
    u32 wnd = s->swnd < s->cwnd ? s->swnd : s->cwnd;
    for (int k = 0; k < 64; k++) {
        u32 off = s->nxt - s->una, left = s->sn > off ? s->sn - off : 0, room = wnd > off ? wnd - off : 0;
        u32 n = left < room ? left : room;
        if (n > (u32)s->mss) n = (u32)s->mss;
        int fin = s->finq && n == left && off <= s->sn;
        if (!n && !(fin && off == s->sn)) break;
        if (n && n < (u32)s->mss && n < left && off) break;          /* wait for a full segment's worth of window */
        if (!s->rtt_on && s->nxt == s->high) { s->rtt_on = 1; s->rttseq = s->nxt + n; s->rttat = now; }
        txfull = 0; seg(s, s->nxt, (int)n, F_ACK | (n == left ? F_PSH : 0) | (fin ? F_FIN : 0));
        if (txfull && n) { s->again = 1; if (!s->trtx) s->trtx = now + s->rto; break; }      /* go on from here in a moment */
        s->nxt += n;
        if (fin) { s->nxt++; if (!s->finsent) { s->finsent = 1; s->st = s->st == T_CLOSEW ? T_LASTACK : T_FIN1; } }
        if ((int)(s->nxt - s->high) > 0) s->high = s->nxt;
        if (!s->trtx) s->trtx = now + s->rto;
        if (fin) break;
    }
    if (s->sn && !s->swnd && s->nxt == s->una && !s->trtx) s->trtx = now + s->rto;    /* window closed: probe it */
}
static void dead(Sock *s, int err) {
    s->st = T_CLOSED; if (!s->err) s->err = err; s->trtx = s->tack = 0; ev(s); if (s->parent >= 0 || s->orphan) sfree(s); }
int so_connect(int f, u32 ip, int port) {
    Sock *s = S(f);
    if (!s) return -9;
    if (s->type == SO_TCP) {
        if (s->st == T_SYNSENT) return -114;
        if (s->st != T_CLOSED) return -106;
        if (!ip) ip = 0x7F000001;
        if (!port) return -99;
        if (!route(ip)) return -101;
        if (!bufs(s)) return -105;
    } else if (!ip && !port) { s->rip = 0; s->rp = 0; return 0; }
    if (!ip) ip = 0x7F000001;
    if (!s->lp && !(s->lp = freeport(s->type))) return -99;
    if (!s->lip) s->lip = srcfor(ip);
    s->rip = ip; s->rp = port;
    if (s->type != SO_TCP) { s->wev++; return 0; }
    s->iss = rand32(); s->una = s->iss; s->nxt = s->high = s->iss + 1; s->st = T_SYNSENT; s->err = 0; s->tries = 0; s->rto = 1000;
    seg(s, s->iss, 0, F_SYN);
    s->trtx = now + s->rto;
    return 0;
}
int so_state(int f) { Sock *s = S(f); if (!s) return -9; if (s->err) return -s->err; return s->st == T_CLOSED ? 0 : s->st == T_LISTEN ? 3 : s->st == T_SYNSENT || s->st == T_SYNRCVD ? 1 : 2; }
int so_listen(int f, int b) { Sock *s = S(f); if (!s) return -9; if (s->type != SO_TCP) return -95; if (s->st != T_CLOSED && s->st != T_LISTEN) return -22; if (!s->lp) s->lp = freeport(SO_TCP); s->st = T_LISTEN; s->back = b < 1 ? 1 : b > 32 ? 32 : b; return 0; }
int so_accept(int f) { Sock *s = S(f); if (!s) return -9; if (s->st != T_LISTEN) return -22; if (!s->nq) return -11; int c = s->q[0]; memmove(s->q, s->q + 1, (size_t)--s->nq * sizeof(int)); sk[c].parent = -1; return c; }
int so_send(int f, const void *b, int n) {
    Sock *s = S(f);
    if (!s) return -9;
    if (s->type != SO_TCP) return s->rip ? so_sendto(f, b, n, s->rip, s->rp) : -89;
    if (s->err) return -so_take_err(f);
    if (s->st == T_SYNSENT || s->st == T_SYNRCVD) return -11;
    if (s->st == T_CLOSED || s->st == T_LISTEN) return -107;
    if (s->finq || (s->st != T_EST && s->st != T_CLOSEW)) return -32;
    u32 k = SB - s->sn;
    if (!k) return -11;
    if (k > (u32)n) k = (u32)n;
    u32 at = (s->sh + s->sn) % SB, a = SB - at;
    if (a > k) a = k;
    memcpy(s->sb + at, b, a); memcpy(s->sb, (const u8 *)b + a, k - a);
    s->sn += k;
    push(s);
    return (int)k;
}
int so_sendto(int f, const void *b, int n, u32 ip, int port) {
    Sock *s = S(f);
    if (!s) return -9;
    if (s->type == SO_TCP) return so_send(f, b, n);
    if (n > MTU - 28) return -90;
    if (!ip) ip = 0x7F000001;
    if (!s->lp && !(s->lp = freeport(s->type))) return -11;
    u32 src = s->lip && local(s->lip) ? s->lip : srcfor(ip);
    u8 *h = fr + 34;
    if (s->type == SO_ICMP) { if (n < 8) return -22; memcpy(h, b, (size_t)n); p16(h + 4, (u32)s->lp); p16(h + 2, 0); p16(h + 2, fold(sum(h, n, 0))); int r = ip_out(fr, 1, src, ip, n); return r < 0 ? r : n; }
    p16(h, (u32)s->lp); p16(h + 2, (u32)port); p16(h + 4, (u32)n + 8); p16(h + 6, 0);
    memcpy(h + 8, b, (size_t)n);
    u8 ph[12]; p32(ph, src); p32(ph + 4, ip); p16(ph + 8, 17); p16(ph + 10, (u32)n + 8);
    u32 c = fold(sum(h, n + 8, sum(ph, 12, 0)));
    p16(h + 6, c ? c : 65535);
    int r = ip_out(fr, 17, src, ip, n + 8);
    return r < 0 ? r : n;
}
int so_recv(int f, void *b, int n, int peek, u32 *ip, int *port) {
    Sock *s = S(f);
    if (!s) return -9;
    if (ip) *ip = s->rip;
    if (port) *port = s->rp;
    if (s->type != SO_TCP) {
        Dg *d = s->dh;
        if (s->err) return -so_take_err(f);
        if (!d) return s->shutr ? 0 : -11;
        if (ip) *ip = d->ip;
        if (port) *port = d->port;
        int k = d->n < n ? d->n : n;
        memcpy(b, d->d, (size_t)k);
        if (!peek) { s->dh = d->next; if (!s->dh) s->dt = 0; s->nd--; kfree(d); }
        return k;
    }
    if (!s->rn) { if (s->err) return -so_take_err(f); if (s->finrx || s->shutr) return 0; if (s->st == T_SYNSENT || s->st == T_SYNRCVD) return -11; return s->st == T_CLOSED || s->st == T_LISTEN ? -107 : -11; }
    u32 k = s->rn < (u32)n ? s->rn : (u32)n, a = RB - s->rh;
    if (a > k) a = k;
    memcpy(b, s->rb + s->rh, a); memcpy((u8 *)b + a, s->rb, k - a);
    if (peek) return (int)k;
    s->rh = (s->rh + k) % RB; s->rn -= k;
    if (synced(s) && s->rcv + window(s) - s->adv >= s->wcap / 4) seg(s, s->nxt, 0, F_ACK);           /* tell the sender there's room again */
    return (int)k;
}
int so_shut(int f, int how) {
    Sock *s = S(f);
    if (!s) return -9;
    if (s->type == SO_TCP && !synced(s) && s->st != T_TIMEW) return -107;
    if (how != 1) { s->shutr = 1; s->rev++; }
    if (how != 0 && s->type == SO_TCP && !s->finq) { s->finq = 1; push(s); s->wev++; }
    return 0;
}
void so_close(int f) {
    Sock *s = S(f);
    if (!s || --s->refs > 0) return;
    if (s->type == SO_TCP) {
        if (s->st == T_LISTEN) { for (int i = 0; i < NS; i++) if (sk[i].used && sk[i].parent == f) { seg(&sk[i], sk[i].nxt, 0, F_RST | F_ACK); sfree(&sk[i]); } }
        else if (synced(s)) {
            s->orphan = 1; s->tdead = now + 60000;
            if (s->rn) { seg(s, s->nxt, 0, F_RST | F_ACK); sfree(s); return; }
            if (s->st == T_FIN2) s->tdead = now + 10000;
            if (!s->finq) { s->finq = 1; push(s); }
            return;
        } else if (s->st == T_TIMEW) { s->orphan = 1; return; }
    }
    sfree(s);
}
int so_ready(int f, int wr) {
    Sock *s = S(f);
    if (!s) return 1;
    if (s->err) return 1;
    if (s->type != SO_TCP) return wr ? 1 : s->dh != 0 || s->shutr;
    if (s->st == T_LISTEN) return !wr && s->nq > 0;
    if (s->st == T_SYNSENT || s->st == T_SYNRCVD) return 0;
    if (s->st == T_CLOSED) return 1;
    return wr ? s->finq || SB - s->sn >= 2048 : s->rn > 0 || s->finrx || s->shutr;
}
int so_avail(int f) { Sock *s = S(f); return !s ? 0 : s->type == SO_TCP ? (int)s->rn : s->dh ? s->dh->n : 0; }
u32 so_seq(int f, int wr) { Sock *s = S(f); return s ? wr ? s->wev : s->rev : 0; }
int so_take_err(int f) { Sock *s = S(f); int e = s ? s->err : 0; if (s) s->err = 0; return e; }
void so_name(int f, int peer, u32 *ip, int *port) { Sock *s = S(f); *ip = s ? peer ? s->rip : s->lip : 0; *port = s ? peer ? s->rp : s->lp : 0; }

/* ---------------------------------------------------------------- TCP input */
static void rput(Sock *s, const u8 *d, int n) { u32 at = (s->rh + s->rn) % RB, a = RB - at; if (a > (u32)n) a = (u32)n; memcpy(s->rb + at, d, a); memcpy(s->rb, d + a, (size_t)n - a); s->rn += (u32)n; s->rcv += (u32)n; }
static void opts(Sock *s, const u8 *h, int hl) { s->mss = 536; s->wsok = 0; s->sws = 0; for (int i = 20; i < hl;) { int k = h[i]; if (!k) break; if (k == 1) { i++; continue; } if (i + 1 >= hl || h[i + 1] < 2 || i + h[i + 1] > hl) break; if (k == 2 && h[i + 1] == 4) s->mss = (int)g16(h + i + 2); if (k == 3 && h[i + 1] == 3) { s->wsok = 1; s->sws = h[i + 2] > 14 ? 14 : h[i + 2]; } i += h[i + 1]; } if (s->mss > 1460) s->mss = 1460; if (s->mss < 64) s->mss = 64; s->cwnd = (u32)s->mss * 10; s->ssth = 1 << 20; }
static void rtt(Sock *s, u32 m) { if (!s->srtt) { s->srtt = m * 8 + 1; s->rvar = m * 2; } else { int d = (int)m - (int)(s->srtt >> 3); s->srtt = (u32)((int)s->srtt + d); if (d < 0) d = -d; s->rvar = (u32)((int)s->rvar + d - (int)(s->rvar >> 2)); } s->rto = (s->srtt >> 3) + s->rvar; if (s->rto < 200) s->rto = 200; if (s->rto > 30000) s->rto = 30000; }
static void timew(Sock *s) { s->st = T_TIMEW; s->tdead = now + 2000; s->trtx = 0; }
static void tcp_in(u32 src, u32 dst, const u8 *h, int len) {
    if (len < 20) return;
    u8 ph[12]; p32(ph, src); p32(ph + 4, dst); p16(ph + 8, 6); p16(ph + 10, (u32)len);
    if (fold(sum(h, len, sum(ph, 12, 0)))) return;
    int sp = (int)g16(h), dp = (int)g16(h + 2), hl = h[12] >> 4 << 2, fl = h[13], n = len - hl;
    if (hl < 20 || n < 0) return;
    u32 seq = g32(h + 4), ack = g32(h + 8), win = g16(h + 14);
    const u8 *d = h + hl;
    Sock *s = 0, *l = 0;
    for (int i = 0; i < NS; i++) { Sock *x = &sk[i]; if (!x->used || x->type != SO_TCP || x->lp != dp || (x->lip && x->lip != dst)) continue; if (x->st == T_LISTEN) { if (!l || x->lip) l = x; } else if (x->st != T_CLOSED && x->rip == src && x->rp == sp) { s = x; break; } }
    if (s && s->st == T_TIMEW && (fl & F_SYN) && l) { if (s->orphan) sfree(s); else s->rp = 0; s = 0; }
    if (!s && l && (fl & (F_SYN | F_ACK | F_RST)) == F_SYN) {
        int li = (int)(l - sk), half = 0;
        for (int i = 0; i < NS; i++) half += sk[i].used && sk[i].parent == li;
        if (half >= l->back) return;
        int c = so_new(SO_TCP);
        if (c < 0) return;
        s = &sk[c];
        if (!bufs(s)) { sfree(s); return; }
        s->parent = li; s->lip = dst; s->lp = dp; s->rip = src; s->rp = sp; s->st = T_SYNRCVD;
        opts(s, h, hl);
        s->rcv = seq + 1; s->swnd = win;
        s->iss = rand32(); s->una = s->iss; s->nxt = s->high = s->iss + 1;
        seg(s, s->iss, 0, F_SYN | F_ACK);
        s->trtx = now + s->rto;
        return;
    }
    if (!s) { if (!(fl & F_RST)) tcp_raw(dst, dp, src, sp, fl & F_ACK ? ack : 0, seq + (u32)n + (fl & F_SYN ? 1 : 0) + (fl & F_FIN ? 1 : 0), fl & F_ACK ? F_RST : F_RST | F_ACK, 0, 0, 0, 0); return; }
    if (s->st == T_SYNSENT) {
        if ((fl & F_ACK) && ack != s->nxt) { if (!(fl & F_RST)) tcp_raw(dst, dp, src, sp, ack, 0, F_RST, 0, 0, 0, 0); return; }
        if (fl & F_RST) { if (fl & F_ACK) dead(s, 111); return; }
        if ((fl & (F_SYN | F_ACK)) != (F_SYN | F_ACK)) return;
        opts(s, h, hl);
        s->rcv = seq + 1; s->una = ack; s->swnd = win; s->st = T_EST; s->trtx = 0; s->tries = 0; s->rto = 1000;
        seg(s, s->nxt, 0, F_ACK);
        ev(s);
        push(s);
        return;
    }
    u32 rw = window(s);
    if (fl & F_RST) { if (seq - s->rcv < (rw ? rw : 1)) { if (s->st == T_TIMEW) { s->tdead = now; return; } dead(s, s->st == T_SYNRCVD ? 111 : 104); } return; }
    if (fl & F_SYN) { if (s->st == T_SYNRCVD && seq + 1 == s->rcv) seg(s, s->iss, 0, F_SYN | F_ACK); else seg(s, s->nxt, 0, F_ACK); return; }
    if (!(fl & F_ACK)) return;
    if (s->wsok) win <<= s->sws;
    if (s->st == T_SYNRCVD) {
        if (ack != s->nxt) return;
        s->una = ack; s->swnd = win; s->st = T_EST; s->trtx = 0; s->tries = 0;
        Sock *p = S(s->parent);
        if (!p || p->nq >= 32) { dead(s, 104); return; }
        p->q[p->nq++] = (int)(s - sk); p->rev++;
        ev(s);
    }
    u32 acked = ack - s->una, flight = s->high - s->una;
    if (acked && acked <= flight) {
        u32 k = acked > s->sn ? s->sn : acked;
        int full = s->sn == SB || SB - s->sn < 2048;
        s->sh = (s->sh + k) % SB; s->sn -= k; s->una = ack;
        if ((int)(s->nxt - s->una) < 0) s->nxt = s->una;
        if (s->rtt_on && (int)(ack - s->rttseq) >= 0) { rtt(s, (u32)(now - s->rttat)); s->rtt_on = 0; }
        s->cwnd += s->cwnd < s->ssth ? (acked < (u32)s->mss * 2 ? acked : (u32)s->mss * 2) : (u32)(s->mss * s->mss) / s->cwnd + 1;
        if (s->cwnd > 1 << 20) s->cwnd = 1 << 20;
        s->dups = 0; s->tries = 0; s->swnd = win;
        s->trtx = s->una == s->high ? 0 : now + s->rto;
        if (full && SB - s->sn >= 2048) s->wev++;
        if (s->finsent && s->una == s->high && !s->sn) { if (s->st == T_FIN1) { s->st = T_FIN2; if (s->orphan) s->tdead = now + 10000; } else if (s->st == T_CLOSING) timew(s); else if (s->st == T_LASTACK) { s->st = T_CLOSED; ev(s); if (s->orphan) sfree(s); return; } }
    } else if (!acked) {
        if (flight && !n && win == s->swnd && !(fl & F_FIN) && ++s->dups == 3) {                 /* three duplicate ACKs: resend now */
            s->ssth = flight / 2 > (u32)s->mss * 2 ? flight / 2 : (u32)s->mss * 2; s->cwnd = s->ssth; s->rtt_on = 0;
            u32 k = s->sn < (u32)s->mss ? s->sn : (u32)s->mss;
            if (k > flight) k = flight;                              /* only what was really sent before */
            if (k) seg(s, s->una, (int)k, F_ACK | (s->finsent && k == s->sn ? F_FIN : 0));
            s->trtx = now + s->rto;
        }
        s->swnd = win;
    }
    int fin = fl & F_FIN;
    if (n || fin) {
        u32 off = s->rcv - seq;
        if (off && off <= (u32)n + (fin ? 1 : 0) && (int)off > 0) { if (off > (u32)n) { fin = 0; n = 0; } else { d += off; n -= (int)off; } seq += off; }
        if (seq == s->rcv && (n || fin)) {
            if (s->st == T_EST || s->st == T_FIN1 || s->st == T_FIN2) {
                if (n > (int)rw) { n = (int)rw; fin = 0; }
                if (s->orphan && n) { seg(s, s->nxt, 0, F_RST | F_ACK); sfree(s); return; }
                if (s->shutr) s->rcv += (u32)n; else rput(s, d, n);
                s->good += (u32)n;
                if (s->good > s->wcap * 2 && s->wcap < RB) { s->good = 0; s->wcap += 16384; if (s->wcap > RB) s->wcap = RB; }
                for (int i = 0; i < s->noo; i++) {                   /* anything that arrived early and fits now */
                    Ooo *o = &s->oo[i];
                    u32 k = s->rcv - o->seq;
                    if ((int)k < 0) continue;
                    if (k < (u32)o->n && (u32)o->n - k <= window(s)) rput(s, o->d + k, o->n - (int)k);
                    kfree(o->d); s->oo[i] = s->oo[--s->noo]; i = -1;
                }
                if (fin && !s->noo) {
                    s->rcv++; s->finrx = 1;
                    if (s->st == T_EST) s->st = T_CLOSEW; else if (s->st == T_FIN1) s->st = T_CLOSING; else timew(s);
                }
                s->rev++;
                if (fin || s->noo || ++s->ackn >= 2) seg(s, s->nxt, 0, F_ACK); else s->tack = now + 40;
            } else seg(s, s->nxt, 0, F_ACK);
        } else {
            if (n && (int)(seq - s->rcv) > 0 && seq - s->rcv + (u32)n <= rw && s->noo < 32 && s->st >= T_EST) {
                int dup = 0;
                for (int i = 0; i < s->noo; i++) dup |= s->oo[i].seq == seq && s->oo[i].n >= n;
                u8 *c = dup ? 0 : kmalloc((u32)n);
                if (c) { memcpy(c, d, (size_t)n); if (!s->noo && s->good) { s->wcap = s->wcap / 2 < 16384 ? 16384 : s->wcap / 2; s->good = 0; } s->oo[s->noo++] = (Ooo){seq, n, c}; }
            }
            seg(s, s->nxt, 0, F_ACK);
        }
    }
    if (s->st != T_TIMEW) push(s);
}
static void tcp_timers(void) {
    for (int i = 0; i < NS; i++) {
        Sock *s = &sk[i];
        if (!s->used || s->type != SO_TCP) continue;
        if (s->tdead && now >= s->tdead && (s->st == T_TIMEW || s->orphan)) { if (s->orphan) sfree(s); else { s->st = T_CLOSED; s->tdead = 0; } continue; }
        if (s->tack && now >= s->tack) seg(s, s->nxt, 0, F_ACK);
        if (s->again) { s->again = 0; push(s); }
        if (!s->trtx || now < s->trtx) continue;
        if (++s->tries > (s->st == T_SYNSENT || s->st == T_SYNRCVD ? 6 : 10)) { dead(s, 110); continue; }
        s->rto = s->rto * 2 > 30000 ? 30000 : s->rto * 2;
        s->rtt_on = 0;
        if (s->st == T_SYNSENT) seg(s, s->iss, 0, F_SYN);
        else if (s->st == T_SYNRCVD) seg(s, s->iss, 0, F_SYN | F_ACK);
        else if (!s->swnd && s->sn) { seg(s, s->una, 1, F_ACK); if (s->nxt == s->una) s->nxt++; if ((int)(s->nxt - s->high) > 0) s->high = s->nxt; if (s->tries > 5) s->tries = 5; }
        else { u32 fl = s->high - s->una; s->ssth = fl / 2 > (u32)s->mss * 2 ? fl / 2 : (u32)s->mss * 2; s->cwnd = (u32)s->mss; s->nxt = s->una; s->trtx = 0; if (s->finsent && !s->sn) { seg(s, s->una, 0, F_FIN | F_ACK); s->nxt = s->high; } else push(s); }
        s->trtx = now + s->rto;
    }
}

/* ---------------------------------------------------------------- UDP, ICMP, IP input */
static void deliver(Sock *s, u32 ip, int port, const u8 *d, int n) { if (s->nd >= 128 || s->shutr) return; Dg *g = kmalloc((u32)(sizeof *g + (size_t)n)); if (!g) return; g->next = 0; g->ip = ip; g->port = port; g->n = n; memcpy(g->d, d, (size_t)n); if (s->dt) s->dt->next = g; else s->dh = g; s->dt = g; s->nd++; s->rev++; }
static void udp_in(u32 src, u32 dst, const u8 *h, int len) {
    if (len < 8) return;
    int sp = (int)g16(h), dp = (int)g16(h + 2), l = (int)g16(h + 4);
    if (l < 8 || l > len) return;
    if (g16(h + 6)) { u8 ph[12]; p32(ph, src); p32(ph + 4, dst); p16(ph + 8, 17); p16(ph + 10, (u32)l); if (fold(sum(h, l, sum(ph, 12, 0)))) return; }
    for (int i = 0; i < NS; i++) { Sock *s = &sk[i]; if (s->used && s->type == SO_UDP && s->lp == dp && (!s->lip || s->lip == dst || s->lip == 0xFFFFFFFF) && (!s->rip || (s->rip == src && s->rp == sp))) { deliver(s, src, sp, h + 8, l - 8); return; } }
}
static void icmp_in(u32 src, u32 dst, const u8 *h, int n) {
    if (n < 8 || fold(sum(h, n, 0))) return;
    if (h[0] == 8 && local(dst) && n <= MTU - 20) { u8 f[MTU + 64]; memcpy(f + 34, h, (size_t)n); f[34] = 0; p16(f + 36, 0); p16(f + 36, fold(sum(f + 34, n, 0))); ip_out(f, 1, dst, src, n); return; }
    if (h[0] == 0) { for (int i = 0; i < NS; i++) if (sk[i].used && sk[i].type == SO_ICMP && sk[i].lp == (int)g16(h + 4)) deliver(&sk[i], src, 0, h, n); return; }
    if (h[0] == 3 && n >= 36) {                                      /* our packet couldn't be delivered */
        const u8 *o = h + 8; int ol = (o[0] & 15) * 4;
        if (8 + ol + 8 > n) return;
        u32 to = g32(o + 16); int sp = (int)g16(o + ol), dp = (int)g16(o + ol + 2), e = h[1] == 3 ? 111 : h[1] == 1 ? 113 : 101;
        for (int i = 0; i < NS; i++) { Sock *s = &sk[i]; if (!s->used || s->rip != to) continue; if (o[9] == 17 && s->type == SO_UDP && s->lp == sp && s->rp == dp) { s->err = e; ev(s); } if (o[9] == 6 && s->type == SO_TCP && s->lp == sp && s->rp == dp && s->st == T_SYNSENT) { dead(s, e); break; } }
    }
}
static int gon; static int guest_took(int pr, u32 src, const u8 *q, int l);
static void ip_in(const u8 *p, int n) {
    if (n < 20 || p[0] >> 4 != 4) return;
    int hl = (p[0] & 15) * 4, tot = (int)g16(p + 2);
    if (hl < 20 || tot < hl || tot > n || fold(sum(p, hl, 0)) || (g16(p + 6) & 0x3FFF)) return;   /* fragments aren't supported */
    u32 src = g32(p + 12), dst = g32(p + 16);
    if (net.ip && !local(dst) && dst != 0xFFFFFFFF && dst != 0xE00000FB && dst != (net.ip | ~net.mask)) return;
    if (gon && dst == net.ip && guest_took(p[9], src, p + hl, tot - hl)) return;
    if (p[9] == 6) tcp_in(src, dst, p + hl, tot - hl); else if (p[9] == 17) udp_in(src, dst, p + hl, tot - hl); else if (p[9] == 1) icmp_in(src, dst, p + hl, tot - hl);
}

/* ---------------------------------------------------------------- the guest: the Linux of Firefox (efi/fox.c) is 10.77.0.2, and goes out under our address with
 * ports of its own, like computers behind a home router. It can't talk to Tandem itself. */
int fox_in(const u8 *f, int n); int fox_out(u8 *f, int max);
typedef struct { u32 rip; u16 gp, rp, xp; u8 proto, dns, fin; u64 at; } Nat; static Nat *nat; static u8 gmac[6]; static const u8 rmac[6] = {0x52, 0x54, 0, 0x77, 0, 1};
#define NNAT 2048
#define GIP 0x0A4D0002u
#define RIP_ 0x0A4D0001u
void net_guest(int on, const u8 *mac) { gon = 0; if (on) { if (!nat) nat = kmalloc(NNAT * sizeof *nat); if (!nat) return; memset(nat, 0, NNAT * sizeof *nat); memcpy(gmac, mac, 6); gon = 1; } }
static void gsum(u8 *l4, int proto, u32 src, u32 dst, int n) { u8 ph[12]; if (proto == 1) { p16(l4 + 2, 0); p16(l4 + 2, fold(sum(l4, n, 0))); return; } int at = proto == 6 ? 16 : 6; p16(l4 + at, 0); p32(ph, src); p32(ph + 4, dst); p16(ph + 8, (u32)proto); p16(ph + 10, (u32)n); u32 c = fold(sum(l4, n, sum(ph, 12, 0))); if (proto == 17 && !c) c = 0xFFFF; p16(l4 + at, c); }
static void to_guest(u8 *f, int proto, u32 src, int n) { static u16 id; u8 *h = f + 14; memcpy(f, gmac, 6); memcpy(f + 6, rmac, 6); p16(f + 12, 0x800); h[0] = 0x45; h[1] = 0; p16(h + 2, (u32)(20 + n)); p16(h + 4, ++id); p16(h + 6, 0x4000); h[8] = 64; h[9] = (u8)proto; p16(h + 10, 0); p32(h + 12, src); p32(h + 16, GIP); p16(h + 10, fold(sum(h, 20, 0))); fox_in(f, 34 + n); }
static u64 natlife(const Nat *t) { return t->proto == 6 ? t->fin ? 20000 : 7200000 : t->dns ? 15000 : 120000; }
static Nat *nat_find(int proto, u32 rip, int gp, int rp, int dns) {
    static int at; Nat *o = 0; for (int i = 0; i < NNAT; i++) { Nat *t = &nat[i]; if (t->proto == proto && t->rip == rip && t->gp == gp && t->rp == rp && t->dns == dns && now - t->at < natlife(t)) return t; if (!o && (!t->proto || now - t->at >= natlife(t))) o = t; }
    if (!o) { o = &nat[0]; for (int i = 1; i < NNAT; i++) if (nat[i].at < o->at) o = &nat[i]; } at++; o->proto = (u8)proto; o->rip = rip; o->gp = (u16)gp; o->rp = (u16)rp; o->dns = (u8)dns; o->fin = 0; o->xp = (u16)(20000 + (int)(o - nat) + (at & 7) * NNAT); return o;      /* the port tells the place in the table */
}
static void guest_out(void) {                                                 /* what the guest sent */
    static u8 f[1600], g[1700]; int n; for (int k = 0; k < 256 && (n = fox_out(f, 1536)) > 0; k++) {
        if (n < 42) continue; int ty = (int)g16(f + 12); if (ty == 0x806) { if (g16(f + 20) == 1 && g32(f + 38) == RIP_) { memcpy(g, f + 6, 6); memcpy(g + 6, rmac, 6); memcpy(g + 12, f + 12, 8); p16(g + 20, 2); memcpy(g + 22, rmac, 6); p32(g + 28, RIP_); memcpy(g + 32, f + 22, 6); p32(g + 38, g32(f + 28)); memset(g + 42, 0, 18); fox_in(g, 60); } continue; } if (ty != 0x800) continue;
        const u8 *h = f + 14; int hl = (h[0] & 15) * 4, tot = (int)g16(h + 2), pr = h[9], l = tot - hl; u32 dst = g32(h + 16); if (h[0] >> 4 != 4 || hl < 20 || tot > n - 14 || l < 8 || (g16(h + 6) & 0x3FFF) || g32(h + 12) != GIP) continue; const u8 *q = h + hl; int dns = 0; if (l > MTU - 20) continue;
        if (dst == RIP_) { if (pr == 1 && q[0] == 8) { memcpy(g + 34, q, (size_t)l); g[34] = 0; gsum(g + 34, 1, 0, 0, l); to_guest(g, 1, RIP_, l); continue; } if (pr == 17 && g16(q + 2) == 53 && net.dns[0]) { dst = net.dns[0]; dns = 1; } else continue; }
        if (local(dst) || dst >> 28 >= 14 || dst == 0xFFFFFFFF || (net.ip && dst == (net.ip | ~net.mask)) || !route(dst)) continue; if (pr == 6 ? l < 20 : pr == 1 ? q[0] != 8 : pr != 17) continue;
        int gp = (int)g16(q + (pr == 1 ? 4 : 0)), rp = pr == 1 ? 0 : (int)g16(q + 2); Nat *t = nat_find(pr, dst, gp, rp, dns); t->at = now; if (pr == 6 && (q[13] & 5)) t->fin = 1; memcpy(g + 34, q, (size_t)l); p16(g + 34 + (pr == 1 ? 4 : 0), t->xp); gsum(g + 34, pr, net.ip, dst, l); ip_out(g, pr, net.ip, dst, l); lastrx = now;
    }
}
static int guest_took(int pr, u32 src, const u8 *q, int l) {                    /* 1: this packet was for the guest */
    static u8 g[1700]; if (!gon || l < 8 || l > MTU || (pr == 1 && q[0] != 0)) return 0; int xp = (int)g16(q + (pr == 1 ? 4 : 2)); if (xp < 20000 || xp >= 20000 + 8 * NNAT) return 0; Nat *t = &nat[(xp - 20000) % NNAT]; if (t->proto != pr || t->xp != xp || t->rip != src || (pr != 1 && g16(q) != t->rp) || now - t->at >= natlife(t)) return 0;
    t->at = now; if (pr == 6 && (q[13] & 5)) t->fin = 1; u32 from = t->dns ? RIP_ : src; memcpy(g + 34, q, (size_t)l); p16(g + 34 + (pr == 1 ? 4 : 2), t->gp); gsum(g + 34, pr, from, GIP, l); to_guest(g, pr, from, l); return 1;
}

/* ---------------------------------------------------------------- DHCP */
static struct { int sk, st, tries, card; u32 xid, server, offer; u64 at, t1, end; } dh = {.sk = -1};
static void etcfile(const char *n, const char *s) { int d = fs_resolve("/etc", 0); if (d < 0) d = fs_new(0, "etc", 1, 0); int f = fs_child(d, n); if (f < 0) f = fs_new(d, n, 0, ""); if (f > 0) fs_set(f, s, slen(s)); }
static void online(void) {
    char a[16], b[16], t[120];
    net.up = net.leased = 1;
    fmt(t, sizeof t, net.dns[1] ? "nameserver %s\nnameserver %s\n" : "nameserver %s\n", ip_str(net.dns[0], a), ip_str(net.dns[1], b));
    etcfile("resolv.conf", t);
    etcfile("hosts", "127.0.0.1 localhost tandem\n");
    arp_send(1, net.ip, 0);
    klog("net: online as %s, router %s, dns %s", ip_str(net.ip, t), ip_str(net.gw, a), ip_str(net.dns[0], b));
}
static void dhcp_send(int type) {
    u8 m[300]; int o = 240;
    memset(m, 0, sizeof m);
    m[0] = 1; m[1] = 1; m[2] = 6; p32(m + 4, dh.xid); p16(m + 10, 0x8000); memcpy(m + 28, net.mac, 6); p32(m + 236, 0x63825363);
    m[o++] = 53; m[o++] = 1; m[o++] = (u8)type;
    if (type == 3 && !net.leased) { m[o++] = 50; m[o++] = 4; p32(m + o, dh.offer); o += 4; m[o++] = 54; m[o++] = 4; p32(m + o, dh.server); o += 4; }
    if (net.leased) p32(m + 12, net.ip);
    m[o++] = 12; m[o++] = 6; memcpy(m + o, "tandem", 6); o += 6;
    m[o++] = 55; m[o++] = 3; m[o++] = 1; m[o++] = 3; m[o++] = 6; m[o] = 255;
    int up = net.up; net.up = 1;
    so_sendto(dh.sk, m, 300, 0xFFFFFFFF, 67);
    net.up = up;
}
static void dhcp_in(const u8 *m, int n) {
    if (n < 244 || m[0] != 2 || g32(m + 4) != dh.xid || memcmp(m + 28, net.mac, 6) || g32(m + 236) != 0x63825363) return;
    int type = 0; u32 mask = 0xFFFFFF00, gw = 0, d0 = 0, d1 = 0, lease = 86400, srv = 0;
    for (int i = 240; i < n && m[i] != 255;) { if (!m[i]) { i++; continue; } if (i + 1 >= n) break; int k = m[i], l = m[i + 1]; const u8 *v = m + i + 2; if (i + 2 + l > n) break; if (k == 53 && l) type = v[0]; if (l >= 4) { if (k == 1) mask = g32(v); if (k == 3) gw = g32(v); if (k == 6) { d0 = g32(v); if (l >= 8) d1 = g32(v + 4); } if (k == 51) lease = g32(v); if (k == 54) srv = g32(v); } i += 2 + l; }
    if (type == 2 && dh.st == 1) { dh.offer = g32(m + 16); dh.server = srv; dh.st = 2; dh.tries = 0; dh.at = 0; }
    else if (type == 5 && (dh.st == 2 || dh.st == 4)) {
        int first = !net.leased;
        net.ip = g32(m + 16); net.mask = mask; net.gw = gw; net.dns[0] = d0 ? d0 : gw; net.dns[1] = d1; net.why[0] = 0;
        dh.st = 3; dh.end = now + lease * 1000ull; dh.t1 = now + lease * 500ull;
        if (first) online();
    } else if (type == 6 && dh.st >= 2) { net.up = net.leased = 0; net.ip = 0; dh.st = 1; dh.tries = 0; dh.at = 0; }
}
static void dhcp_tick(void) {
    static u8 b[1500];
    if (!net.dhcp || !net.link) return;
    if (dh.sk < 0) { dh.sk = so_new(SO_UDP); if (dh.sk < 0) return; so_bind(dh.sk, 0, 68); }
    int n;
    while ((n = so_recv(dh.sk, b, sizeof b, 0, 0, 0)) > 0) dhcp_in(b, n);
    if (dh.st == 3) { if (now > dh.t1) { dh.st = 4; dh.tries = 0; dh.at = 0; } return; }
    if (now < dh.at) return;
    if (dh.st == 4) { if (now > dh.end) { net.up = net.leased = 0; net.ip = 0; dh.st = 0; } else { dhcp_send(3); dh.at = now + 60000; return; } }
    if (!dh.st || (dh.st == 2 && dh.tries >= 4)) { dh.st = 1; dh.tries = 0; dh.xid = rand32(); }
    if (dh.st == 1 && dh.tries == 5) {
        scpy(net.why, "no answer from a router (DHCP)", sizeof net.why); klog("net: %s", net.why);
        u8 mac[6];                                                   /* maybe the cable is in another card */
        if (plat_net_open(dh.card + 1, mac) == 1) { dh.card++; memcpy(net.mac, mac, 6); dh.tries = 0; } else if (dh.card && plat_net_open(0, mac) == 1) { dh.card = 0; memcpy(net.mac, mac, 6); dh.tries = 0; }
    }
    dhcp_send(dh.st == 1 ? 1 : 3);
    dh.at = now + (dh.tries < 4 ? 1000u << dh.tries : 15000u);
    dh.tries++;
}
void net_dhcp(void) { net.dhcp = 1; net.up = net.leased = 0; net.ip = net.gw = 0; dh.st = 0; dh.tries = 0; dh.at = 0; }
void net_static(u32 ip, u32 mask, u32 gw, u32 dns) { net.dhcp = 0; net.ip = ip; net.mask = mask; net.gw = gw; net.dns[0] = dns ? dns : gw; net.dns[1] = 0; net.why[0] = 0; online(); }

/* ---------------------------------------------------------------- DNS */
typedef struct { char n[128]; int st, tries, sk, id; u32 ip; u64 at, exp; } Dns;     /* st: 0 free, 1 asking, 2 found, -1 no such name, -2 no answer */
static Dns dns[24];
static void dns_ask(Dns *d) {
    u8 m[300]; int o = 12;
    memset(m, 0, 12);
    p16(m, (u32)d->id); m[2] = 1; m[5] = 1;
    for (const char *s = d->n; *s;) { int l = 0; while (s[l] && s[l] != '.') l++; m[o++] = (u8)l; memcpy(m + o, s, (size_t)l); o += l; s += l; if (*s == '.') s++; }
    m[o++] = 0; p16(m + o, 1); p16(m + o + 2, 1); o += 4;
    u32 sv = net.dns[d->tries & 1] ? net.dns[d->tries & 1] : net.dns[0];
    so_sendto(d->sk, m, o, sv, 53);
}
static int skipname(const u8 *m, int n, int i) { while (i < n) { if (!m[i]) return i + 1; if (m[i] >= 0xC0) return i + 2; i += m[i] + 1; } return n; }
static void dns_done(Dns *d, int st, u64 keep) { d->st = st; d->exp = now + keep; if (d->sk >= 0) so_close(d->sk); d->sk = -1; }
static void dns_tick(void) {
    static u8 m[1500];
    for (int k = 0; k < 24; k++) {
        Dns *d = &dns[k];
        if (d->st != 1) continue;
        int n, port; u32 from;
        while (d->st == 1 && (n = so_recv(d->sk, m, sizeof m, 0, &from, &port)) > 0) {
            if (n < 12 || (int)g16(m) != d->id || !(m[2] & 128) || port != 53 || (from != net.dns[0] && from != net.dns[1])) continue;
            int rc = m[3] & 15, i = 12, qd = (int)g16(m + 4), an = (int)g16(m + 6);
            if (rc && rc != 3) continue;
            while (qd-- > 0 && i < n) i = skipname(m, n, i) + 4;
            u32 ip = 0, ttl = 60;
            for (; an > 0 && i < n; an--) { i = skipname(m, n, i); if (i + 10 > n) break; int ty = (int)g16(m + i), l = (int)g16(m + i + 8); if (i + 10 + l > n) break; if (ty == 1 && l == 4 && !ip) { ip = g32(m + i + 10); ttl = g32(m + i + 4); } i += 10 + l; }
            d->ip = ip;
            dns_done(d, ip ? 2 : -1, ip ? (ttl < 10 ? 10 : ttl > 3600 ? 3600 : ttl) * 1000ull : 15000);
        }
        if (d->st != 1 || now < d->at) continue;
        if (++d->tries >= 6) { dns_done(d, -2, 3000); continue; }
        dns_ask(d);
        d->at = now + 1500;
    }
}
int dns_find(const char *name, u32 *ip) {
    char n[128]; int l = 0;
    if (ip_parse(name, ip)) return 1;
    for (; name[l] && l < 127; l++) n[l] = (char)(name[l] >= 'A' && name[l] <= 'Z' ? name[l] + 32 : name[l]);
    if (l && n[l - 1] == '.') l--;
    n[l] = 0;
    for (int i = 0, k = 0; i <= l; i++) { if (n[i] == '.' || !n[i]) { if (!k || k > 63) return -1; k = 0; } else k++; }
    if (!scmp(n, "localhost") || !scmp(n, "tandem")) { *ip = 0x7F000001; return 1; }
    Dns *o = 0;
    for (int i = 0; i < 24; i++) {
        Dns *d = &dns[i];
        if (d->st && d->st != 1 && now > d->exp) d->st = 0;
        if (d->st && !scmp(d->n, n)) { if (d->st == 2) *ip = d->ip; return d->st == 2 ? 1 : d->st == 1 ? 0 : d->st; }
        if (d->st != 1 && (!o || !d->st || (o->st && d->exp < o->exp))) o = d;
    }
    if (!net.up || !net.dns[0] || !o) return -2;
    memset(o, 0, sizeof *o);
    scpy(o->n, n, sizeof o->n);
    if ((o->sk = so_new(SO_UDP)) < 0) { o->st = 0; return -2; }
    o->id = (int)(rand32() & 65535); o->st = 1;
    dns_ask(o);
    o->at = now + 1500;
    return 0;
}

/* ---------------------------------------------------------------- the pump */
#define NRQ 256
static u8 (*rq)[1536];                                               /* frames taken off the card, waiting for net_poll */
static u16 rql[NRQ];
static u32 rqh, rqt;
void net_pump(void) {                                                /* only empties the card's small buffer; safe to call while drawing */
    static u64 last;
    if (!net.card || !rq || (now && plat_ns() - last < 200000)) return;
    for (int n; rqh - rqt < NRQ && (n = plat_net_recv(rq[rqh % NRQ], 1536)) > 0; rqh++) rql[rqh % NRQ] = (u16)n;
    last = plat_ns();
}
static int opened;
void net_newcard(void) {                                             /* Wi-Fi came up: use it from now on, whatever there was before */
    opened = 1; net.why[0] = 0; net.up = 0;
    if (plat_net_open(0, net.mac) != 1) return;
    if (!rq) rq = kmalloc(NRQ * 1536);
    net.card = 1; net.link = 1; net.dhcp = 1; rqh = rqt = 0;
    net_dhcp();
}
/* ---------------------------------------------------------------- the time (SNTP, RFC 4330), only when the computer's own clock is wrong */
static void time_tick(void) {
    static const char *const sv[] = {"time.cloudflare.com", "pool.ntp.org", "time.apple.com"};
    static int sk = -1, tries, sure; static u64 at, look; static u32 ip; static u8 mark[8];
    if (sure || !net.up || now < look) return;
    look = now + 200;
    if (sk < 0 && clock_state() != 2) { sure = 1; return; }
    if (sk >= 0) {
        u8 m[256]; int n, port; u32 from;
        while ((n = so_recv(sk, m, sizeof m, 0, &from, &port)) > 0) {
            if (n < 48 || from != ip || port != 123 || (m[0] & 7) != 4 || m[0] >> 6 == 3 || !m[1] || m[1] > 15 || memcmp(m + 24, mark, 8)) continue;   /* not an answer to our question */
            clock_set((u64)(u32)(g32(m + 40) - 2208988800u));
            if (clock_state() == 1) { int y, mo, d, h, mi, s; rtc_date(&y, &mo, &d); rtc_time(&h, &mi, &s); klog("clock: internet time, %04d-%02d-%02d %02d:%02d:%02d UTC", y, mo, d, h, mi, s); sure = 1; so_close(sk); sk = -1; return; }
        }
        if (now < at) return;
        so_close(sk); sk = -1; tries++; look = now + (tries < 6 ? 500 : 60000); return;
    }
    int r = dns_find(sv[tries % 3], &ip);
    if (!r) return;
    if (r < 0) { tries++; look = now + (tries < 6 ? 1000 : 60000); return; }
    if ((sk = so_new(SO_UDP)) < 0) return;
    u8 q[48]; memset(q, 0, sizeof q); q[0] = 0x23; rand_bytes(mark, 8); memcpy(q + 40, mark, 8);
    so_sendto(sk, q, 48, ip, 123); at = now + 3000;
}
void net_poll(void) {
    static int busy;
    static u64 tl;
    if (busy) return;
    busy = 1;
    now = net_ms();
    if (!opened) {
        opened = 1; net.dhcp = 1;
        int r = plat_net_open(0, net.mac);
        net.card = r == 1;
        if (r != 1) scpy(net.why, r ? "the network card doesn't work with this firmware" : "no network card the firmware can use", sizeof net.why); extern const char *vnet_why; klog("net: %s (%s)", net.why, vnet_why); if (!r && vnet_why[0]) scpy(net.why, vnet_why, sizeof net.why);
        else klog("net: card %02x:%02x:%02x:%02x:%02x:%02x", net.mac[0], net.mac[1], net.mac[2], net.mac[3], net.mac[4], net.mac[5]);
        etcfile("hosts", "127.0.0.1 localhost tandem\n");
        if (net.card) { net.link = plat_net_link(); rq = kmalloc(NRQ * 1536); }
    }
    for (int k = 0; k < 64 && lt != lh; k++) { u8 *p = loop[lt].b; int n = loop[lt].n; lt = (lt + 1) & 63; ip_in(p, n); kfree(p); }
    if (net.card) {
        net_pump();
        while (rqt != rqh) {
            const u8 *f = rq[rqt % NRQ]; int n = rql[rqt % NRQ];
            net.rx += (u64)n;
            if (n < 14) { rqt++; continue; }
            int ty = (int)g16(f + 12);
            if (ty == 0x800 && f[23] != 17) lastrx = now;
            if (ty == 0x806) arp_in(f + 14, n - 14); else if (ty == 0x800) ip_in(f + 14, n - 14);
            rqt++;
        }
        if (now - tl > 1000) {
            tl = now;
            int l = plat_net_link();
            if (l != net.link) { net.link = l; klog("net: cable %s", l ? "connected" : "unplugged"); if (!l) net.up = 0; else if (net.dhcp) net_dhcp(); else net.up = net.ip != 0; }
            for (int i = 0; i < 32; i++) if (arp[i].state == 1 && now - arp[i].at > 900) { if (arp[i].tries++ >= 4) { arp_drop(&arp[i]); arp[i].state = 0; } else { arp[i].at = now; arp_send(1, arp[i].ip, 0); } }
        }
        dhcp_tick();
    }
    if (gon) guest_out();
    dns_tick();
    time_tick();
    tcp_timers();
    busy = 0;
}

void net_stat(Sb *o) {                                               /* netstat: open sockets */
    static const char *const sn[] = {"closed", "listening", "connecting", "accepting", "connected", "closing", "closing", "closing", "half closed", "closing", "finished"};
    int n = 0;
    sb_add(o, "kind  local                  remote                 state        unread  unsent\n");
    for (int i = 0; i < NS; i++) {
        Sock *s = &sk[i]; char a[16], b[16], l[28], r[28];
        if (!s->used || i == dh.sk) continue;
        fmt(l, 28, "%s:%d", s->lip ? ip_str(s->lip, a) : "*", s->lp); fmt(r, 28, s->rp ? "%s:%d" : "-", ip_str(s->rip, b), s->rp);
        sb_fmt(o, "%-5s %-22s %-22s %-12s %6u  %6u\n", s->type == SO_TCP ? "tcp" : s->type == SO_UDP ? "udp" : "icmp", l, r, s->type == SO_TCP ? sn[s->st] : "open", s->type == SO_TCP ? s->rn : (u32)s->nd, s->sn);
        n++;
    }
    if (!n) sb_add(o, "(no open sockets)\n");
}
