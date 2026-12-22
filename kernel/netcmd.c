/* Tandem OS - ping, nslookup and ifconfig for the Terminal, run in small steps so the desktop never waits. */
#include "net.h"
typedef struct { int used, id, kind, sk, seq, got, count; u32 ip; u64 next, sent, t0, min, max, sum; char name[128]; void (*out)(void *, const char *, int); void (*done)(void *, int, const char *); void *ctx; } Nc;
static Nc nc[8];
static int nid = 1;
static void say(Nc *c, const char *f, ...) { char b[300]; va_list a; va_start(a, f); int n = vfmt(b, sizeof b, f, a); va_end(a); (void)n; c->out(c->ctx, b, slen(b)); }
static void end(Nc *c, int code, const char *e) { Nc x = *c; if (c->sk >= 0) so_close(c->sk); c->used = 0; if (x.done) x.done(x.ctx, code, e); }
int netcmd(int kind, const char *name, int count, void (*out)(void *, const char *, int), void *ctx, void (*done)(void *, int, const char *)) {
    for (int i = 0; i < 8; i++) if (!nc[i].used) { Nc *c = &nc[i]; memset(c, 0, sizeof *c); c->used = 1; c->id = nid++; c->kind = kind; c->sk = -1; c->count = count; c->out = out; c->ctx = ctx; c->done = done; c->min = ~0ull; scpy(c->name, name, sizeof c->name); return c->id; }
    return 0;
}
int netcmd_alive(int id) { for (int i = 0; i < 8; i++) if (nc[i].used && nc[i].id == id) return 1; return 0; }
static void stats(Nc *c) { if (c->seq) say(c, "\n%d sent, %d received, %d%% lost\n", c->seq, c->got, (c->seq - c->got) * 100 / c->seq); if (c->got) say(c, "round trip min/avg/max = %u.%u/%u.%u/%u.%u ms\n", (u32)(c->min / 1000), (u32)(c->min / 100 % 10), (u32)(c->sum / (u32)c->got / 1000), (u32)(c->sum / (u32)c->got / 100 % 10), (u32)(c->max / 1000), (u32)(c->max / 100 % 10)); }
void netcmd_stop(int id, int quiet) { for (int i = 0; i < 8; i++) if (nc[i].used && nc[i].id == id) { if (quiet) nc[i].done = 0; else if (nc[i].kind == 1) stats(&nc[i]); end(&nc[i], quiet ? 0 : nc[i].got ? 0 : 1, 0); } }
u64 plat_ns(void);
void netcmd_tick(void) {
    for (int i = 0; i < 8; i++) {
        Nc *c = &nc[i];
        if (!c->used) continue;
        char b[16];
        u64 us = plat_ns() / 1000;
        if (!c->ip) {
            int r = dns_find(c->name, &c->ip);
            if (!r) continue;
            if (r < 0) { char e[200]; fmt(e, sizeof e, r == -1 ? "%s: no such name" : net.up ? "%s: the DNS server didn't answer" : "%s: Tandem isn't connected to a network", c->name); end(c, 1, e); continue; }
            if (c->kind == 2) { say(c, "Name:    %s\nAddress: %s\n", c->name, ip_str(c->ip, b)); end(c, 0, 0); continue; }
            c->sk = so_new(SO_ICMP);
            if (c->sk < 0) { end(c, 1, "ping: too many open sockets"); continue; }
            say(c, "PING %s (%s): 56 data bytes\n", c->name, ip_str(c->ip, b));
        }
        u8 p[1500]; u32 from; int n;
        while ((n = so_recv(c->sk, p, sizeof p, 0, &from, 0)) > 0) {
            u64 at; int sq = p[6] << 8 | p[7];
            if (n < 16) continue;
            memcpy(&at, p + 8, 8);
            u64 d = us - at;
            c->got++; c->sum += d; if (d < c->min) c->min = d; if (d > c->max) c->max = d;
            say(c, "%d bytes from %s: icmp_seq=%d time=%u.%03u ms\n", n, ip_str(from, b), sq, (u32)(d / 1000), (u32)(d % 1000));
            if (sq == c->seq && c->next == ~0ull) c->next = 0;
        }
        if (c->count && c->seq >= c->count && (c->got >= c->count || us > c->sent + 2000000)) { stats(c); end(c, c->got ? 0 : 1, 0); continue; }
        if ((c->count && c->seq >= c->count) || us < c->next) continue;
        if (c->seq && c->got < c->seq && us > c->sent + 990000) say(c, "no reply for icmp_seq=%d\n", c->seq);
        memset(p, 0, 64);
        p[0] = 8; c->seq++; p[6] = (u8)(c->seq >> 8); p[7] = (u8)c->seq;
        memcpy(p + 8, &us, 8);
        n = so_sendto(c->sk, p, 64, c->ip, 0);
        if (n < 0) { end(c, 1, "ping: there is no route to that address"); continue; }
        c->sent = us; c->next = us + 1000000;
    }
}
void net_describe(Sb *o) {
    char a[16], b[16], c[16], d[16];
    if (!net.card) { sb_fmt(o, "No network: %s.\n", net.why[0] ? net.why : "this version of Tandem has no network driver"); return; }
    sb_fmt(o, "ethernet  %02x:%02x:%02x:%02x:%02x:%02x  cable %s\n", net.mac[0], net.mac[1], net.mac[2], net.mac[3], net.mac[4], net.mac[5], net.link ? "connected" : "unplugged");
    if (net.up) sb_fmt(o, "address   %s  mask %s  (%s)\nrouter    %s\nDNS       %s\n", ip_str(net.ip, a), ip_str(net.mask, b), net.dhcp ? "automatic" : "set by hand", ip_str(net.gw, c), ip_str(net.dns[0], d));
    else sb_fmt(o, "address   none yet%s%s\n", net.why[0] ? ": " : ", asking the router", net.why);
    sb_fmt(o, "received  %u KiB, sent %u KiB\n", (u32)(net.rx >> 10), (u32)(net.tx >> 10));
}
int net_online(char *ip) { ip[0] = 0; if (net.up) ip_str(net.ip, ip); return net.up ? 1 : net.card && net.link ? 0 : -1; }
int net_config(const char *a, char *e, int n) {
    char w[3][24]; u32 v[3]; int bits = 24;
    if (!net.card) { fmt(e, n, "There is no network card to set up."); return 0; }
    if (!scmp(a, "dhcp")) { net_dhcp(); return 1; }
    for (int i = 0; i < 3; i++) { int k = 0; while (*a == ' ') a++; while (*a && *a != ' ') { if (k < 23) w[i][k++] = *a; a++; } w[i][k] = 0; }
    for (char *s = w[0]; *s; s++) if (*s == '/') { *s = 0; bits = katoi(s + 1); break; }
    if (!w[2][0]) scpy(w[2], w[1], 24);
    if (bits < 1 || bits > 31 || !ip_parse(w[0], &v[0]) || !ip_parse(w[1], &v[1]) || !ip_parse(w[2], &v[2])) { fmt(e, n, "usage: ifconfig dhcp, or ifconfig 192.168.1.50/24 192.168.1.1 [dns]"); return 0; }
    net_static(v[0], ~0u << (32 - bits), v[1], v[2]);
    return 1;
}
