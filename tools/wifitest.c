/* Runs Tandem's Wi-Fi driver against a pretend BCM4364, written from the chip's side of the protocol.
 *   cc -fsanitize=address,undefined -g -DWIFI_TEST -DTANDEM_VERSION='"x"' -Ikernel/efi -o build/wifitest tools/wifitest.c && build/wifitest wifi
 * It can't say whether the real chip behaves like this; it does find mistakes in rings, sizes, offsets and lifetimes. */
#include "wifi.c"
#include <assert.h>
#define RAM 0x160000u
#define RSIZE 0x140000u
static u8 mem[0x400000], pc[4096], srom[0x340];
static u32 window, hostidx, vers = 6, badpass, silent, corrupt, cr4io = 0, cr4rst = 0, running, erom[64], nerom, status124;
static u8 host[8 << 20]; static u32 hused;
static const u64 HB = 0x1C0000000ull;                 /* where the chip sees our memory: above 4 GB, to catch lost upper halves */
static u32 SH, RI, RM, IX; static u32 rx_[2], wx_[3]; static u32 waits; static u16 cbuf[64], ebuf[64]; static int nc, ne; static u32 cid[64], eid[64];
static u64 rxa[1024]; static u32 rxi[1024]; static int nrx; static u64 fr; static u32 frd; static int up, clm, joined, haskey, oks; static u32 pend;
static char gotpass[64]; static int gotpl;
static const char *dir;
static u8 *hp(u64 a, u32 n) { if (a < HB || a + n > HB + hused) { printf("FAIL the chip was sent to memory that isn't ours: %llx+%u\n", (unsigned long long)a, n); exit(1); } return host + (a - HB); }
u32 cfgr(u32 a) { return a == 0x80 ? window : 0; }
void cfgw(u32 a, u32 v) { if (a == 0x80) window = v; }
void ms(u32 n) { (void)n; } void us(u32 n) { (void)n; }
u8 *dma_alloc(u32 n, u64 *d) { assert(n <= sizeof host); memset(host, 0, n); hused = n; *d = HB; return host; }
u8 *file_load(const char *n, u32 *l) { char p[300]; snprintf(p, sizeof p, "%s/%s", dir, n); FILE *f = fopen(p, "rb"); if (!f) return 0; u8 *b = calloc(1, 4 << 20); *l = (u32)fread(b, 1, 4 << 20, f); fclose(f); return b; }
static void m32(u32 a, u32 v) { memcpy(mem + a, &v, 4); } static u32 g(u32 a) { u32 v; memcpy(&v, mem + a, 4); return v; }
static void m16(u32 a, u32 v) { mem[a] = (u8)v; mem[a + 1] = (u8)(v >> 8); }
static u64 g64(u32 a) { return g(a) | (u64)g(a + 4) << 32; }
static u16 ixg(int which, u32 n) { u16 v; if (hostidx) memcpy(&v, hp(g64(RI + 20 + (u32)which * 8) + n * 2, 2), 2); else memcpy(&v, mem + g(RI + 4 + (u32)which * 4) + n * 4, 2); return v; }
static void ixs(int which, u32 n, u32 v) { u16 x = (u16)v; if (hostidx) memcpy(hp(g64(RI + 20 + (u32)which * 8) + n * 2, 2), &x, 2); else memcpy(mem + g(RI + 4 + (u32)which * 4) + n * 4, &x, 2); }
static void boot(void) {
    u32 tail = g(RAM + RSIZE - 4), w = tail & 0xFFFF;
    if ((~tail >> 16) != w || !w) { puts("FAIL the settings' length word is wrong"); exit(1); }
    u32 st = RAM + RSIZE - 4 - w * 4;
    printf("   . chip: settings start with \"%s\"\n", mem + st);
    if (g(st - 4) != 0xFEEDC0DE || g(st - 8) != 256) { puts("FAIL no random numbers in front of the settings"); exit(1); }
    if (g(0) != g(RAM)) { puts("FAIL wrong start address"); exit(1); }
    if (silent) return;
    SH = RAM + 0x1000; RI = SH + 0x100; RM = RI + 0x100; IX = RM + 0x400;
    memset(mem + SH, 0, 0x3000);
    m32(SH, vers | (hostidx ? 0x110000 : 0) | 0x10000000); m32(SH + 36, 0); m32(SH + 48, RI); m32(RI, RM);
    for (u32 i = 0; i < 4; i++) m32(RI + 4 + i * 4, IX + i * 0x200);
    if (vers >= 6) { m16(RI + 52, 40); m16(RI + 54, 42); m16(RI + 56, 3); } else m16(RI + 52, 42);
    m32(RAM + RSIZE - 4, SH); running = 1;
}
static const u8 *ringp(int r, u32 *n, u32 *sz) { static u8 *p; u32 m = RM + (u32)r * 16; *n = mem[m + 4] | mem[m + 5] << 8; *sz = mem[m + 6] | mem[m + 7] << 8; p = hp(g64(m + 8), *n * *sz); return p; }
static void put(int d, const u8 *msg) {                /* onto a device-to-host ring: 0 control, 1 sent, 2 received */
    u32 n, sz; u8 *p = (u8 *)ringp(2 + d, &n, &sz);
    if ((wx_[d] + 1) % n == ixg(3, (u32)d)) { puts("FAIL a ring to the computer overflowed"); exit(1); }
    memcpy(p + wx_[d] * sz, msg, sz); wx_[d] = (wx_[d] + 1) % n; ixs(2, (u32)d, wx_[d]);
}
static void sendev(u32 type, u32 st, u32 rs, u32 fl, const u8 *d, u32 dl) {
    if (!ne) { puts("FAIL no buffer for an event"); exit(1); }
    u32 id = eid[0]; u64 a; memcpy(&a, &rxa[1000], 0); a = HB + o_ctl + (id - 1) * CTLSZ; memmove(eid, eid + 1, (size_t)--ne * 4);
    u8 *p = hp(a, 72 + dl); memset(p, 0, 72); p[12] = 0x88; p[13] = 0x6C; p[24 + 1] = 2; p[27] = (u8)fl; p[31] = (u8)type; p[35] = (u8)st; p[39] = (u8)rs; p[46] = (u8)(dl >> 8); p[47] = (u8)dl; memcpy(p + 48, "\2AP\0\0\1", 6);
    memcpy(p + 72, d, dl);
    u8 m[24] = {0x0E}; memcpy(m + 4, &id, 4); m[12] = (u8)(72 + dl); m[13] = (u8)((72 + dl) >> 8); put(0, m);
}
static u32 s_auth, s_wsec, s_wpa, s_mfp, pmkin; static int nosae, radar;
static void bssev(const char *n, int rssi, int prot, int akm, int five) {
    u8 d[12 + 128 + 28]; memset(d, 0, sizeof d); u32 il = akm == 10 ? 26 : 22, l = 128 + (prot ? il : 0);         /* akm 10: both 2 and 8 */ u8 *b = d + 12;
    d[10] = 1; b[0] = 109; b[4] = (u8)l; memcpy(b + 8, "\2AP\0\0\1", 6); b[16] = prot ? 0x11 : 1; b[18] = (u8)strlen(n); memcpy(b + 19, n, strlen(n));
    b[72] = five ? 42 : 6; b[73] = five ? 0xC0 : 0x10; b[78] = (u8)rssi; b[79] = 0xFF; b[88] = five ? 36 : 6;
    if (prot) { b[116] = 128; b[120] = (u8)il; u8 ie[26] = {48, (u8)(il - 2), 1, 0, 0, 15, 172, 4, 1, 0, 0, 15, 172, 4, akm == 10 ? 2 : 1, 0, 0, 15, 172, akm == 10 ? 2 : (u8)akm, 0, 0}; if (akm == 10) { static const u8 e[] = {0, 15, 172, 8, 0x80, 0}; memcpy(ie + 20, e, 6); } memcpy(b + 128, ie, il); }
    sendev(69, 8, 0, 0, d, 12 + l);
}
static void ctl(const u8 *m) {
    u32 id; memcpy(&id, m + 4, 4);
    if (m[0] == 0x0B) { cid[nc++] = id; assert(nc < 64); if (g16l(m + 8) != CTLSZ) { puts("FAIL reply buffer size"); exit(1); } return; }
    if (m[0] == 0x0D) { eid[ne++] = id; assert(ne < 64); return; }
    if (m[0] == 3) {
        memcpy(&fr, m + 32, 8); frd = 0; if (g16l(m + 28) != depth[FLOW] || g16l(m + 30) != 48 || g16l(m + 22) != 2) { puts("FAIL send ring"); exit(1); }
        hp(fr, 48u * depth[FLOW]); u8 r[24] = {4}; r[10] = 2; put(0, r); return;
    }
    if (m[0] != 9) { printf("FAIL unknown message %x\n", m[0]); exit(1); }
    u32 cmd = g32(m + 8), in = g16l(m + 14), outl = g16l(m + 16); u64 a; memcpy(&a, m + 24, 8); u8 *q = hp(a, in); int st = 0; u8 out[8192] = {0}; u32 ol = outl; const char *n = (const char *)q;
    pend = 0; if (getenv("WIFI_LOG")) { printf("SENT %u in %u out %u:", cmd, in, outl); u32 k = in; while (k && !q[k - 1]) k--; for (u32 i = 0; i < k && i < 160; i++) printf(" %02x", q[i]); puts(""); }
    if (cmd == 262) { if (!strcmp(n, "cur_etheraddr")) memcpy(out, "\2\3\4\5\6\7", 6); else if (!strcmp(n, "ver")) strcpy((char *)out, "wl0: pretend chip 9.30\n"); else if (!strcmp(n, "cap")) strcpy((char *)out, nosae ? "sta wme sae-ap mfp " : "sta wme sae-ap sae mfp "); else st = -23; }
    else if (cmd == 263) {
        const u8 *v = q + strlen(n) + 1;
        if (!strcmp(n, "clmload")) { u32 f = g16l(v), l = g32(v + 4); static u32 sum; if (f & 2) sum = 0; sum += l; if (12 + l + 8 > in) st = -2; if (f & 4) { clm = 1; u32 want = 0; free(file_load("CHIP.CLM", &want)); if (sum != want) { puts("FAIL the channel rules arrived cut off"); exit(1); } } }
        else if (!strcmp(n, "escan")) { if (!up || !clm) st = -4; else if (g32(v) != 1 || g16l(v + 4) != 1 || g32(v + 68)) { puts("FAIL scan question"); exit(1); } else pend = 1; }
        else if (!strcmp(n, "sup_wpa")) haskey = 0;
        else if (!strcmp(n, "auth")) s_auth = g32(v); else if (!strcmp(n, "wsec")) { s_wsec = g32(v); s_mfp = 0; } else if (!strcmp(n, "wpa_auth")) s_wpa = g32(v); else if (!strcmp(n, "mfp")) s_mfp = g32(v);
    } else if (cmd == 2) up = 1;
    else if (cmd == 268) { gotpl = (int)g16l(q); pmkin = in; memcpy(gotpass, q + 4, 64); if (g16l(q + 2) != 1) st = -2; }
    else if (cmd == 26) { if (g32(q) == 4 && !memcmp(q + 4, "Home", 4)) pend = badpass || gotpl != 8 || memcmp(gotpass, "sekretpw", 8) ? 3 : s_auth || s_wpa != 0x80 || s_mfp || s_wsec != 4 || pmkin != 68 ? 4 : 2;
        else if (g32(q) == 5 && !memcmp(q + 4, "Radar", 5)) pend = in != 50 ? 4 : memcmp(q + 36, "\2AP\0\0\1", 6) || g32(q + 44) != 1 || g16l(q + 48) != (0xD000 | 36) ? 6 : 2;
        else if ((g32(q) == 8 && !memcmp(q + 4, "New WPA3", 8)) || (g32(q) == 4 && !memcmp(q + 4, "Both", 4))) pend = s_auth != 3 || s_wpa != 0x40000 || s_mfp != 2 || s_wsec != 4 || pmkin != 132 ? 4 : gotpl != 9 || memcmp(gotpass, "whatever1", 9) ? 5 : 2;
        else pend = 4; }
    if (!nc) { puts("FAIL no buffer for a reply"); exit(1); }
    u32 bi = cid[0]; memmove(cid, cid + 1, (size_t)--nc * 4); memcpy(hp(HB + o_ctl + (bi - 1) * CTLSZ, ol), out, ol);
    u8 ack[24] = {0x0A}; put(0, ack);
    u8 r[24] = {0x0C}; memcpy(r + 4, &bi, 4); r[8] = (u8)st; r[9] = (u8)(st >> 8); r[12] = (u8)ol; r[13] = (u8)(ol >> 8); r[14] = m[12]; r[15] = m[13]; memcpy(r + 16, m + 8, 4); put(0, r);
    if (pend == 1) { bssev("Home", -71, 1, 2, 0); bssev("Home", -50, 1, 2, 1); bssev("Cafe Guest", -80, 0, 0, 0); bssev("New WPA3", -60, 1, 8, 1); bssev("Both", -65, 1, 10, 1); if (radar) bssev("Radar", -85, 1, 2, 1); sendev(69, 0, 0, 0, 0, 0); }
    if (pend == 2) { sendev(0, 0, 0, 0, 0, 0); sendev(16, 0, 0, 1, 0, 0); sendev(46, 5, 0, 0, 0, 0); sendev(46, 6, 0, 0, 0, 0); joined = 1; }
    if (pend == 3) { sendev(16, 0, 0, 1, 0, 0); sendev(46, 5, 15, 0, 0, 0); sendev(6, 0, 15, 0, 0, 0); }
    if (pend == 5) { sendev(3, 1, 15, 0, 0, 0); sendev(0, 1, 0, 0, 0, 0); }    /* WPA3 refuses a wrong password before joining */
    if (pend == 4) sendev(0, 3, 0, 0, 0, 0);
}
static void work(void) {
    static int in; if (!running || in) return; in = 1;
    for (int r = 0; r < 2; r++) {
        u32 n, sz; const u8 *p = ringp(r, &n, &sz);
        while (rx_[r] != ixg(0, (u32)r)) {
            const u8 *m = p + rx_[r] * sz;
            if (!r) { u8 c[40]; memcpy(c, m, 40); rx_[0] = (rx_[0] + 1) % n; ixs(1, 0, rx_[0]); ctl(c); }
            else { u64 a; memcpy(&a, m + 24, 8); hp(a, BUFSZ); if (m[0] != 0x11 || g16l(m + 10) != BUFSZ || nrx >= 1000) { puts("FAIL receive buffer"); exit(1); } rxa[nrx] = a; rxi[nrx++] = g32(m + 4); rx_[1] = (rx_[1] + 1) % n; ixs(1, 1, rx_[1]); }
        }
    }
    while (fr && frd != ixg(0, 2)) {                   /* what was sent comes straight back, as if the network echoed it */
        const u8 *m = hp(fr + frd * 48, 48); u64 a; memcpy(&a, m + 32, 8); u32 l = g16l(m + 42), id = g32(m + 4);
        if (m[0] != 0x0F || m[22] != 1 || m[23] != 1) { puts("FAIL send message"); exit(1); }
        if (!nrx) { puts("FAIL no receive buffers left"); exit(1); }
        u8 *d = hp(rxa[0], BUFSZ); u32 off = 10; memcpy(d + off, m + 8, 14); memcpy(d + off + 14, hp(a, l), l);
        u8 r[40] = {0x12}; memcpy(r + 4, &rxi[0], 4); r[14] = (u8)(l + 14); r[15] = (u8)((l + 14) >> 8); r[16] = (u8)off; r[18] = 1; nrx--; memmove(rxa, rxa + 1, (size_t)nrx * 8); memmove(rxi, rxi + 1, (size_t)nrx * 4); put(2, r);
        u8 t[24] = {0x10}; memcpy(t + 4, &id, 4); t[10] = 2; put(1, t);
        frd = (frd + 1) % depth[FLOW]; ixs(1, 2, frd);
    }
    in = 0;
}
/* registers. Parts: chipcommon 18000000, processor 18002000, PCIe 18003000, two radios 18001000 and 18008000; wrappers at +100000 */
u32 r32(u32 o) {
    u32 a = window + o;
    if (a == 0x18000000) return 0x10034364;
    if (a == 0x180000FC) return 0x18109000;
    if (a == 0x18000190) return 0x20;
    if (a >= 0x18109000 && a < 0x18109000 + 256) { u32 i = (a - 0x18109000) / 4; return i < nerom ? erom[i] : 15; }
    if (a == 0x18102408) return cr4io; if (a == 0x18102800) return cr4rst;
    if (a == 0x18101800 || a == 0x18108800) return 1;
    if (a == 0x18002004) return 0x23; if (a == 0x18002044) return 31;
    if (a == 0x18003124) return status124;
    if (a == 0x18003048) return 0;
    if (a >= 0x18100000 && a < 0x18109000) return 1;
    printf("FAIL read of an unknown register %x\n", a); exit(1);
}
void w32(u32 o, u32 v) {
    u32 a = window + o;
    if (a == 0x18102800) cr4rst = v;
    else if (a == 0x18102408) { cr4io = v; if (v == 1 && !cr4rst && !running) boot(); }
    else if (a == 0x18003140) work();
    else if (a == 0x18003144) ;
    else if (a == 0x18000080) { running = 0; memset(mem, 0xEE, sizeof mem); window = 0; }        /* restart */
}
u16 r16(u32 o) { u32 a = window + o - 0x180008C0; assert(a < sizeof srom); return (u16)(srom[a] | srom[a + 1] << 8); }
u32 t32(u32 a) { assert(a + 4 <= sizeof mem); u32 v = g(a); return corrupt && a == RAM + 400 ? v ^ 1 : v; } void tw32(u32 a, u32 v) { assert(a + 4 <= sizeof mem && !(a & 3)); m32(a, v); }
u16 t16(u32 a) { return (u16)(mem[a] | mem[a + 1] << 8); } void tw16(u32 a, u16 v) { m16(a, v); }
static void part(u32 id, u32 base, u32 wrap, u32 rev) { erom[nerom++] = 0x4BF00001 | id << 8; erom[nerom++] = rev << 24 | 1 << 19 | 1 << 14 | 1; erom[nerom++] = 3; erom[nerom++] = base | 5; erom[nerom++] = wrap | 0xC5; }
static int bad; static void check(const char *n, int ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", n); bad += !ok; }
static void reset_all(const char *m) {
    state = OFF; chip = share = 0; running = 0; nc = ne = nrx = 0; fr = 0; up = clm = joined = 0; nerom = 0; memset(rx_, 0, sizeof rx_); memset(wx_, 0, sizeof wx_); mod[0] = ven[0] = ver[0] = 0;
    part(0x800, 0x18000000, 0x18100000, 58); part(0x812, 0x18001000, 0x18101000, 1); part(0x83E, 0x18002000, 0x18102000, 9); part(0x83C, 0x18003000, 0x18103000, 21); part(0x812, 0x18008000, 0x18108000, 1);
    memset(srom, 0, sizeof srom); u8 *o = srom; *o++ = 0x80; *o++ = 2; o += 2; int l = 4 + 5 + (int)strlen(m) + 1; *o++ = 0x15; *o++ = (u8)l; *o = 8; memcpy(o + 4, "s=B2", 5); strcpy((char *)o + 9, m);
}
static int echo(int n, int i) { u8 f[1514], b[1600]; for (int k = 0; k < n; k++) f[k] = (u8)(k * 7 + i); f[12] = 8; f[13] = 0; if (wifi_send(f, n)) return 0; int r = wifi_recv(b, 1600); return r == n && !memcmp(b, f, (size_t)n); }
int main(int ac, char **av) {
    dir = ac > 1 ? av[1] : "wifi"; const char *hr = "M=HRPN V=m m=7.7";
    setvbuf(stdout, 0, _IONBF, 0);
    for (vers = 5; vers <= 7; vers++) for (hostidx = 0; hostidx < 2; hostidx++) {
        printf("== messages version %u, indexes in %s\n", vers, hostidx ? "our memory" : "the chip"); reset_all(hr); badpass = 0;
        check("starts", wifi_start()); if (state != LOADED) { puts(why); return 1; }
        check("reads the module", !strcmp(mod, "HRPN") && !strcmp(ven, "m") && !strcmp(ver, "7.7"));
        check("knows its address", !memcmp(mac, "\2\3\4\5\6\7", 6));
        int ok = 1; for (int i = 0; i < 30; i++) ok &= wifi_scan(); check("looks around 30 times", ok && wifi_count() == 4);
        check("strongest first, no doubles", !strcmp(net_[0].name, "Home") && net_[0].rssi == -50 && net_[0].five && net_[0].wpa2 && !strcmp(net_[3].name, "Cafe Guest") && !net_[3].locked);
        check("tells WPA2, WPA3 and both apart", !net_[0].wpa3 && net_[1].wpa3 && !net_[1].wpa2 && net_[2].wpa2 && net_[2].wpa3);
        check("joins WPA3", wifi_join("New WPA3", 8, "whatever1", 0) && sec == 3 && echo(500, 3)); if (state != ONLINE) puts(why);
        check("WPA3 with a wrong password", !wifi_join("New WPA3", 8, "whatever2", 0) && strstr(why, "password"));
        check("asks for WPA3 where there's both", wifi_join("Both", 4, "whatever1", 1) && sec == 3 && echo(60, 4));
        check("no WPA3 where there is none", !wifi_join("Home", 4, "sekretpw", 1) && strstr(why, "doesn't offer"));
        int l3 = 0; for (u32 i = 0; i + 8 < hused; i++) l3 |= !memcmp(host + i, "whatever", 8); check("the WPA3 password isn't left in shared memory", !l3);
        check("notices a missing network", !wifi_join("Gone", 4, "sekretpw", 0) && strstr(why, "wasn't found"));
        check("notices a wrong password", !wifi_join("Home", 4, "wrongpass", 0) && strstr(why, "password"));
        check("short password", !wifi_join("Home", 4, "abc", 0));
        check("joins", wifi_join("Home", 4, "sekretpw", 0) && wifi_online());
        if (!wifi_online()) puts(why);
        ok = 1; for (int i = 0; i < 5000; i++) ok &= echo(i % 3 ? 60 + i % 1454 : 1514, i); check("5000 frames there and back, unharmed", ok);
        check("scans while online", wifi_scan() && wifi_online());
        sendev(16, 0, 0, 0, 0, 0); wifi_poll(); check("notices when the network goes away", !wifi_online());
        check("joins again", wifi_join("Home", 4, "sekretpw", 0) && echo(100, 1));
        /* no password kept around */
        int left = 0; for (u32 i = 0; i + 8 < hused; i++) left |= !memcmp(host + i, "sekretpw", 8); check("the password isn't left in shared memory", !left);
    }
    vers = 6; hostidx = 0;
    puts("== trouble");
    reset_all(hr); radar = 1; wifi_start(); wifi_scan(); check("joins on a radar channel at the second try", wifi_join("Radar", 5, "sekretpw", 0) && wifi_online()); { Sb o = {0}; wifi_describe(&o); } radar = 0;
    reset_all(hr); nosae = 1; wifi_start(); wifi_scan(); check("a chip that can't do WPA3 says so", !wifi_join("New WPA3", 8, "whatever1", 0) && strstr(why, "can't do that")); check("and still does WPA2", wifi_join("Home", 4, "sekretpw", 0)); nosae = 0;
    reset_all("M=HRPN V=q m=9.9"); check("settings missing: says which", !wifi_start() && strstr(why, "HRPN-q-9.9.TXT")); puts(why);
    reset_all(hr); silent = 1; check("program doesn't start", !wifi_start() && strstr(why, "doesn't start")); silent = 0;
    reset_all(hr); corrupt = 1; check("program damaged on the way", !wifi_start() && strstr(why, "didn't arrive")); corrupt = 0;
    reset_all(hr); wifi_start(); running = 0; check("chip goes silent: gives up", !wifi_scan() && strstr(why, "no reply")); puts(why);
    printf("%d failed\n", bad); return bad > 0;
}
