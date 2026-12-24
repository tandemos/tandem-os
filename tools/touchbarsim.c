/* Runs Tandem's T2 and Touch Bar driver against a pretend T2 chip, written from the chip's side: mailbox, doorbells, queues and a USB
 * controller with a keyboard on port 5, the Touch Bar on 6 and its light on 7.
 *   cc -fsanitize=address,undefined -g -DTB_TEST -Ikernel/efi -o build/tbsim tools/touchbarsim.c && build/tbsim
 * It finds mistakes in queues, sizes and order. Whether the real chip agrees, only a MacBook can say. */
#include "tbhw.c"
#include <assert.h>
static void die(const char *s) { printf("FAIL %s\n", s); exit(1); }
static int bad; static void check(const char *n, int ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", n); bad += !ok; }
/* ---- the USB devices */
static int cf[8], ready, drawn, bright, stalls; static u8 ans[80]; static int ansn; static u32 scr[60][2008];
static const u8 dk[] = {18, 1, 0, 2, 0, 0, 0, 64, 0xAC, 5, 0x7B, 2, 0, 0, 0, 0, 0, 1}, db[] = {18, 1, 0, 2, 0, 0, 0, 64, 0xAC, 5, 2, 0x83, 0, 0, 0, 0, 0, 2}, dl[] = {18, 1, 0, 2, 0, 0, 0, 64, 0xAC, 5, 2, 0x81, 0, 0, 0, 0, 0, 1};
static const u8 ck[] = {9, 2, 75, 0, 3, 1, 0, 0x80, 0, 9, 4, 0, 0, 1, 3, 0, 0, 0, 7, 5, 0x81, 3, 64, 0, 4, 9, 4, 1, 0, 1, 3, 1, 1, 0, 9, 0x21, 0x11, 1, 0, 1, 0x22, 60, 0, 7, 5, 0x82, 3, 16, 0, 8, 9, 4, 2, 0, 1, 3, 1, 2, 0, 9, 0x21, 0x11, 1, 0, 1, 0x22, 60, 0, 7, 5, 0x83, 3, 64, 0, 2};
static const u8 c1[] = {9, 2, 25, 0, 1, 1, 0, 0x80, 0, 9, 4, 0, 0, 1, 3, 1, 1, 0, 7, 5, 0x81, 3, 16, 0, 4};
static const u8 c2[] = {9, 2, 48, 0, 2, 2, 0, 0x80, 0, 9, 4, 0, 0, 2, 0x10, 0, 0, 0, 7, 5, 2, 2, 0, 2, 0, 7, 5, 0x82, 2, 0, 2, 0, 9, 4, 1, 0, 1, 3, 0, 0, 0, 7, 5, 0x83, 3, 64, 0, 4};
static const u8 rt[] = {5, 0x0D, 9, 4, 0xA1, 1, 0x85, 1, 9, 0x22, 0xA1, 2, 9, 0x42, 0x15, 0, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2, 0x95, 7, 0x81, 3, 5, 1, 9, 0x30, 0x26, 0xFF, 0x7F, 0x75, 16, 0x95, 1, 0x81, 2, 0xC0, 0xC0};
static const u8 rl[] = {6, 0x12, 0xFF, 9, 1, 0xA1, 1, 0x85, 1, 9, 0x20, 0x75, 8, 0x95, 1, 0xB1, 2, 9, 0x21, 0xB1, 2, 0xC0};
static int devctl(int p, const u8 *r, u8 *d, u32 *n) {                       /* 1 fine, 3 stall */
    int ty = r[0], rq = r[1], v = (int)le(r + 2, 2), inf = (int)le(r + 4, 2); const u8 *s = 0; u32 l = 0;
    if (ty == 0x80 && rq == 6 && v >> 8 == 1) { s = p == 5 ? dk : p == 6 ? db : dl; l = 18; }
    else if (ty == 0x80 && rq == 6 && v >> 8 == 2) { int ix = v & 255; if (p == 5 && !ix) { s = ck; l = sizeof ck; } else if (p == 6 && ix < 2) { s = ix ? c2 : c1; l = ix ? sizeof c2 : sizeof c1; } else if (p == 7 && !ix) { s = c1; l = sizeof c1; } else return 3; }
    else if (ty == 0x81 && rq == 6 && v == 0x2200) { if (!cf[p]) die("report before config"); s = p == 7 ? rl : rt; l = p == 7 ? sizeof rl : sizeof rt; }
    else if (!ty && rq == 9) { cf[p] = v; if (p == 6 && v == 2) ready = 1; return 1; }
    else if (ty == 0x21 && rq == 0x0B) { if (p != 5 || inf < 1 || inf > 2) die("boot protocol"); return 1; } else if (ty == 0x21 && rq == 0x0A) return inf == 1 ? 3 : 1;   /* one refusal, to test recovery */
    else if (ty == 0x21 && rq == 9) { if (p != 7 || v != 0x301 || *n != 3 || d[0] != 1 || d[1] != 1) die("light report"); bright = d[2]; return 1; } else return 3;
    if (l < *n) *n = l; memcpy(d, s, *n); return 1;
}
static void picture(const u8 *b, u32 L) {
    if (le(b, 2) != 2 || le(b + 12, 4) + 16 != L) die("message head"); memset(ans, 0, 80);
    if (le(b + 2, 2) == 0x1512) { u32 g = le(b + 16, 4); if (L != 32 || le(b + 28, 4) != 16) die("short message"); if (g == TAG('G', 'I', 'N', 'F')) { pu(ans + 16, g, 4); pu(ans + 32, 60, 4); pu(ans + 36, 2008, 4); ans[40] = 24; ansn = 65; } return; }
    const u8 *f = b + 48; u32 bx = le(f, 2), by = le(f + 2, 2), w = le(f + 4, 2), hh = le(f + 6, 2), n = le(f + 8, 4); const u8 *z = f + 12 + n;
    if (le(b + 2, 2) != 0x12 || le(b + 4, 4) != 9 || L % 16 || bx || w != 60 || by + hh > 2008 || n != w * hh * 3 || 60 + n + 80 > L || le(z + 12, 4) != 0xFFFE || le(z + 28, 4) != 0x80001 || le(z + 52, 4) != 0x80002 || le(z + 76, 4) != 0xFFFF || b[18] != z[32]) die("picture");
    u32 x0 = 2008 - by - hh; const u8 *q = f + 12; for (u32 y = 0; y < 60; y++) for (u32 x = 0; x < hh; x++, q += 3) scr[y][x0 + x] = (u32)q[0] << 16 | q[1] << 8 | q[2];
    drawn++; pu(ans + 16, TAG('U', 'D', 'C', 'L'), 4); memcpy(ans + 32, z + 32, 8); ansn = 40;
}
/* ---- the chip */
#define HB 0x40000000ull
static u8 *hmem; static u32 hsize; static u64 box[4]; static int nbox; static u32 out[4]; static int apple = 1, stamps, alive_;
static struct { int on, cq, count, head, tail, cqi, dirout, compl; u64 addr; u32 el; char name[33]; } sq[256];
static int pw[16], en[16], ad[16], started; static int slowports = 1;
static struct { int on, dev, ep, type, state, ask, stage; u8 setup[8]; u32 want, got, hostreq; u8 data[400000]; } ue[32]; static int nue;
static u8 *hp(u64 a, u32 n) { if (a < HB || a + n > HB + hsize) { printf("FAIL the T2 was sent to memory that isn't ours: %llx+%u\n", (unsigned long long)a, n); exit(1); } return hmem + (a - HB); }
static int find(const char *n) { for (int i = 0; i < 256; i++) if (sq[i].on && !strcmp(sq[i].name, n)) return i; return -1; }
static void complete_(int q, int st, u32 size) { int c = sq[q].cq; u8 *e = hp(sq[c].addr + (u64)sq[c].cqi * 24, 24); if (e[23] & 0x80) die("a completion queue overflowed"); memset(e, 0, 24); pu(e + 8, size, 8); pu(e + 16, (u32)q, 2); pu(e + 18, (u32)sq[q].head, 2); pu(e + 20, (u32)st, 2); e[23] = 0x80; sq[c].cqi = (sq[c].cqi + 1) % sq[c].count; sq[q].head = (sq[q].head + 1) % sq[q].count; }
static u8 *peek(int q, u32 *n) { if (q < 0 || sq[q].head == sq[q].tail) return 0; u8 *s = hp(sq[q].addr + (u64)sq[q].head * 32, 32); *n = le(s, 4); return hp(le(s + 8, 4) | (u64)le(s + 12, 4) << 32, *n); }
static void tell(const char *q, int cmd, int st, u32 p1, u64 p2) { int i = find(q); u32 n; u8 *b = peek(i, &n); if (!b || n != 16) die("no room for an event"); pu(b, (u32)cmd, 2); pu(b + 2, (u32)st, 2); pu(b + 4, p1, 4); pu(b + 8, p2, 8); complete_(i, 0, 16); }
static int epi(int d, int e) { for (int i = 0; i < nue; i++) if (ue[i].on && ue[i].dev == d && ue[i].ep == e) return i; return -1; }
static int portof(int d) { for (int p = 0; p < 16; p++) if (ad[p] == d && d) return p; die("unknown device"); return 0; }
static int xq(int i, int in) { char n[20]; snprintf(n, 20, "VHC1-%d-%02x", ue[i].dev, (in ? 0x80 : 0) | (ue[i].ep & 15)); return find(n); }
static void ask(int i, u32 n) { ue[i].ask = 1; tell("VHC1FirmwareAsynchronousEvents", 0x1000, 0, (u32)(ue[i].dev | ue[i].ep << 8), n); }
static void status_(int i, int s) { ue[i].stage = 0; if (s != 1) { ue[i].state = 2; stalls++; tell("VHC1FirmwareCommands", 0x42, 0, (u32)(ue[i].dev | ue[i].ep << 8), 2); } tell("VHC1FirmwareAsynchronousEvents", 0x1005, s, (u32)(ue[i].dev | ue[i].ep << 8), 0); if (s == 1) ask(i, 8); }
static void usb(void) {
    for (int i = 0; i < nue; i++) {
        if (!ue[i].on || ue[i].state) continue;
        int p = portof(ue[i].dev), oq = ue[i].ep & 0x80 ? -1 : xq(i, 0), iq = ue[i].ep & 0x80 || !ue[i].ep ? xq(i, 1) : -1; u32 n; u8 *b;
        if (!ue[i].ep) {
            if (ue[i].stage == 0 && (b = peek(oq, &n))) { if (!ue[i].ask || n != 8) die("setup"); ue[i].ask = 0; memcpy(ue[i].setup, b, 8); complete_(oq, 0, 8); n = le(b + 6, 2); ue[i].want = n; ue[i].got = 0; if (!n) { u32 z = 0; status_(i, devctl(p, ue[i].setup, ue[i].data, &z)); } else if (b[0] & 0x80) ue[i].stage = 1; else { ue[i].stage = 2; ask(i, 2); } }
            if (ue[i].stage == 1) { u32 l = ue[i].want; int s = devctl(p, ue[i].setup, ue[i].data, &l); if (s != 1) { status_(i, s); continue; } if (ue[i].hostreq && (b = peek(iq, &n))) { if (l > n) l = n; memcpy(b, ue[i].data, l); ue[i].hostreq = 0; status_(i, 1); complete_(iq, 0, l); } }
            if (ue[i].stage == 2 && (b = peek(oq, &n))) { if (!ue[i].ask || n > 2) die("control data"); ue[i].ask = 0; memcpy(ue[i].data + ue[i].got, b, n); ue[i].got += n; complete_(oq, 0, n); if (ue[i].got >= ue[i].want) { u32 l = ue[i].want; status_(i, devctl(p, ue[i].setup, ue[i].data, &l)); } else ask(i, 2); }
        } else if (ue[i].type == 2 && oq >= 0) {
            while ((b = peek(oq, &n))) { if (!ue[i].ask || n > 16384) die("bulk out"); ue[i].ask = 0; memcpy(ue[i].data + ue[i].got, b, n); ue[i].got += n; complete_(oq, 0, n); u32 tot = le(ue[i].data + 12, 4) + 16; if (ue[i].got >= tot) { if (ue[i].got > tot) die("bulk length"); picture(ue[i].data, tot); ue[i].got = 0; } ask(i, 16384); }
        } else if (ue[i].type == 2 && (ready || ansn) && ue[i].hostreq && (b = peek(iq, &n))) { u32 l; if (ready) { ready = 0; memset(b, 0, 20); pu(b + 16, TAG('R', 'E', 'D', 'Y'), 4); l = 20; } else { l = (u32)ansn; memcpy(b, ans, l); ansn = 0; } ue[i].hostreq = 0; complete_(iq, 0, l); }
    }
}
static void vhost(const u8 *m) {
    int cmd = (int)le(m, 2), st = 1; u32 p1 = le(m + 4, 4); u64 p2 = le(m + 8, 4) | (u64)le(m + 12, 4) << 32, r = 0; int p = (int)p1 & 15, i;
    if (cmd & 0x4000) die("a command timed out");
    switch (cmd) {
    case 1: if (p1 != 0x7101) die("enable"); r = 0xFE; break;                  /* ports 1 to 7 */
    case 3: started = 1; break; case 4: started = 0; break; case 2: break;
    case 0x10: if (!started) die("power before start"); if (p == 2) die("woke the camera"); pw[p] = 1 + slowports * 3; break;
    case 0x16: if (pw[p] > 1) pw[p]--; r = (pw[p] == 1 && p >= 5 ? 4u : 0) | (en[p] ? 16u : 0); break;
    case 0x14: if (pw[p] != 1) die("reset too early"); en[p] = 1; break;
    case 0x30: if (!en[p]) die("create without reset"); ad[p] = 10 + p; r = (u64)ad[p]; break;
    case 0x40: { int d = p1 & 255, e = (int)(p1 >> 8); portof(d); i = nue++; memset(&ue[i], 0, sizeof ue[i]); ue[i].on = 1; ue[i].dev = d; ue[i].ep = e; ue[i].type = p2 & 3; if ((p2 >> 16 & 0xFFFF) != (p2 >> 32) || !(p2 >> 32)) die("packet size"); if (e & 0x80 ? xq(i, 1) < 0 : xq(i, 0) < 0) die("endpoint without a queue"); tell("VHC1FirmwareSystemEvents", cmd | 0x8000, 1, p1, 0); if (!(e & 0x80)) ask(i, e ? 16384 : 8); return; }
    case 0x42: i = epi(p1 & 255, (int)(p1 >> 8)); if (i < 0) st = 5; else { ue[i].state = (int)p2; r = p2; if (!p2 && !(ue[i].ep & 0x80)) { tell("VHC1FirmwareSystemEvents", cmd | 0x8000, 1, p1, 0); ask(i, ue[i].ep ? 16384 : 8); return; } } break;
    case 0x44: i = epi(p1 & 255, (int)(p1 >> 8)); if (i < 0) die("reset of nothing"); ue[i].stage = 0; ue[i].hostreq = 0; ue[i].state = 1; break;
    default: printf("FAIL unknown command %x\n", cmd); exit(1);
    }
    tell("VHC1FirmwareSystemEvents", cmd | 0x8000, st, p1, r);
}
static u32 mbr(u32 a) {
    if (a == 0x108) return (u32)nbox << 20; if (a == 0x810) return nbox ? (u32)box[0] : 0; if (a == 0x814) return nbox ? (u32)(box[0] >> 32) : 0;
    if (a == 0x81C) { if (nbox) { nbox--; box[0] = box[1]; } return 0; }
    return 0;
}
static int forgot, leaves; static u8 held[256];                               /* queues of whoever was here before, under numbers we don't know */
static int holds(void) { for (int i = 0; i < 256; i++) if (held[i]) return 1; return 0; }
static void mbw(u32 a, u32 v) {
    if (a == 0xC000) { stamps++; return; } if (a == 0xC008) return;
    if (a < 0x820 || a > 0x82C) die("mailbox register"); out[(a - 0x820) / 4] = v; if (a != 0x82C) return;
    if (apple) die("talked to the T2 while Apple's driver has it");
    u64 m = out[0] | (u64)out[1] << 32, val = m & 0x3FFFFFFFFFFFFFFull; int t = (int)(m >> 58);
    if (t == 0xC) box[nbox++] = m;
    else if (t == 8 || t == 7) { u8 *c = hp(val, 24); int q = (int)le(c, 2); if (q != 8 - t || le(c + 2, 2) != 32) die("first queues"); memset(&sq[q], 0, sizeof sq[q]); sq[q].on = 1; sq[q].count = 32; sq[q].cq = 0; sq[q].addr = le(c + 8, 4) | (u64)le(c + 12, 4) << 32; sq[q].el = t == 7 ? 64 : 24; if (le(c + 16, 4) != 32 * sq[q].el) die("queue size"); box[nbox++] = 0xBull << 58; alive_ = 1; }
    else if (t == 0x14) forgot++;                                              /* as the real one: no answer, and nothing is forgotten */
    else if (t == 0x15) box[nbox++] = m;
    else die("mail type");
}
static void dmw(u32 a, u32 v) {
    static int deep; int q = (int)(a - 0x44000) / 4; if (a < 0x44000 || q > 255 || !sq[q].on || (int)v >= sq[q].count) die("doorbell"); if (sq[q].el == 24) return; sq[q].tail = (int)v;
    if (q == 1) while (sq[1].head != sq[1].tail) {
        u8 *c = hp(sq[1].addr + (u64)sq[1].head * 64, 64); int op = (int)le(c, 2), id = (int)le(c + 4, 2);
        if (op == 0x20 && le(c + 2, 2) & 2 && holds()) { complete_(1, 1, 0); continue; }
        if (op == 0x20 && !(le(c + 2, 2) & 2) && le(c + 56, 4) / le(c + 8, 2) == 32) { complete_(1, 1, 0); continue; }      /* a sending queue without a name */
        if (op == 0x30 && id > 1 && !sq[id].on) { complete_(1, held[id] && leaves < 2 ? 0 : 1, 0); if (leaves < 2) held[id] = 0; continue; }
        if (op == 0x20) { if (sq[id].on) die("queue made twice"); memset(&sq[id], 0, sizeof sq[id]); sq[id].on = 1; sq[id].count = (int)le(c + 8, 2); sq[id].cq = (int)le(c + 10, 2); sq[id].addr = le(c + 48, 4) | (u64)le(c + 52, 4) << 32; sq[id].el = le(c + 56, 4) / (u32)sq[id].count; int nm = le(c + 2, 2) & 2; if (nm) memcpy(sq[id].name, c + 16, le(c + 14, 2)); if (sq[id].el != (nm ? 32u : 24u) || (nm && (!sq[sq[id].cq].on || sq[sq[id].cq].el != 24))) die("queue shape"); if (nm && !!(le(c + 2, 2) & 1) != (strstr(sq[id].name, "Host") || (!strstr(sq[id].name, "Firm") && !strstr(sq[id].name, "-8")))) die("queue direction"); }
        else if (op == 0x40) while (sq[id].head != sq[id].tail) complete_(id, 2, 0); else if (op == 0x30) { if (id < 2 || !sq[id].on) die("removed nothing"); sq[id].on = 0; } else die("engine command");
        complete_(1, 0, 0);
    }
    if (!strncmp(sq[q].name, "VHC1Host", 8)) while (sq[q].head != sq[q].tail) { u32 n; u8 *b = peek(q, &n), m[16]; if (n != 16) die("message size"); memcpy(m, b, 16); complete_(q, 0, 16);
        if (!strcmp(sq[q].name, "VHC1HostCommands")) vhost(m); else if (!strcmp(sq[q].name, "VHC1HostAsynchronousEvents")) { int i = epi((int)le(m + 4, 1), (int)m[5]); if (le(m, 2) != 0x1000 || i < 0) die("transfer request"); ue[i].hostreq = le(m + 8, 4); } }
    if (!deep) { deep = 1; usb(); deep = 0; }
}
static int t2take(Sb *o) { (void)o; apple = 0; if (leaves) for (int i = 40; i < 51; i++) held[i] = 1; return 1; }
static void t2give(void) { apple = 1;  for (int i = 2; i < 256; i++) if (sq[i].on) die("a queue was left behind"); memset(sq, 0, sizeof sq); memset(pw, 0, sizeof pw); memset(en, 0, sizeof en); memset(ad, 0, sizeof ad); memset(cf, 0, sizeof cf); nue = 0; nbox = 0; ready = ansn = 0; }
static u8 *t2mem(u32 n, u64 *d) { hmem = calloc(1, n); hsize = n; *d = HB; return hmem; }
static struct Hc *find_t2(void) { return 0; }
/* ---- the test */
static int right(void) { for (int y = 0; y < 60; y++) for (int x = 0; x < 2008; x++) if (scr[y][x] != ((u32)(x / 2) << 8 | (u32)(y / 2) | (x / 2 < 100 ? tint << 16 : 0))) return 0; return 1; }
static void inter(int port, int ep, const u8 *d, u32 l) { int i = epi(ad[port], ep); u32 n; u8 *b; if (i < 0 || ue[i].state || !ue[i].hostreq || !(b = peek(xq(i, 1), &n))) { printf("   . nobody listens on port %d ep %x\n", port, ep); return; } ue[i].hostreq = 0; memcpy(b, d, l); complete_(xq(i, 1), 0, l); }
static void turn(void) { ms(100); tb_tick(); }
static void finger(int x, int on) { u8 r[4] = {1, (u8)on, (u8)x, (u8)(x >> 8)}; inter(6, 0x83, r, 4); turn(); turn(); }
static void key(int mod, int k) { u8 r[8] = {(u8)mod, 0, (u8)k}; inter(5, 0x82, r, 8); tb_tick(); u8 z[8] = {0}; inter(5, 0x82, z, 8); tb_tick(); }
int main(void) {
    setvbuf(stdout, 0, _IONBF, 0); Sb o = {0};
    for (int round = 0; round < 2; round++) {
        printf("== round %d\n", round + 1); drawn = bright = 0; memset(scr, 0, sizeof scr); tint = 0;
        leaves = round; forgot = 0; tb_wake(&o); if (round) check("the T2 still had Apple's queues: they were closed", !holds() && !forgot); check("wakes up", live && t2on); if (!live) return 1; check("lights up", bright == 1); check("every pixel is right", right()); check("in 8 pieces", drawn == 8); check("the camera stays off", !pw[2]); check("a refusal was survived", stalls > 0);
        turn(); check("draws nothing when nothing changed", drawn == 8); tint = 9; turn(); check("only the changed piece", drawn == 9 && right());
        pressed_at = -1; finger(0x4000, 1); check("a touch in the middle", pressed_at > 498 && pressed_at < 506); pressed_at = -1; finger(0x4100, 1); check("holding isn't pressing again", pressed_at == -1); finger(0, 0); finger(0x7FFF, 1); check("the right end", pressed_at == 1003); finger(0, 0);
        key(0, 4); check("a", lastkey == 'a'); key(2, 4); check("shift a", lastkey == 'A'); key(0, 0x28); check("enter", lastkey == '\n'); key(0, 0x2C); check("space", lastkey == ' '); key(0, 0x2A); check("backspace", lastkey == 8); key(0, 0x38); check("slash", lastkey == '/'); key(0, 0x2D); check("minus", lastkey == '-'); key(0, 0x33); check("semicolon", lastkey == ';'); key(0, 0x34); check("quote", lastkey == '\''); key(2, 0x37); check("greater", lastkey == '>'); key(1, 6); check("ctrl c", lastkey == (K_CTRL | 'c')); key(0, 0x52); check("up", lastkey == K_UP); key(0, 0x27); check("0", lastkey == '0'); key(2, 0x1E); check("!", lastkey == '!');
        nkeys = 0; { u8 r[8] = {0, 0, 5}; inter(5, 0x82, r, 8); } for (int i = 0; i < 100; i++) { ms(10); tb_tick(); } check("holding a key repeats it", nkeys > 8 && nkeys < 20 && lastkey == 'b'); { u8 z[8] = {0}; inter(5, 0x82, z, 8); } tb_tick(); int k = nkeys; for (int i = 0; i < 50; i++) { ms(10); tb_tick(); } check("until it is let go", nkeys == k);
        mdx = mdy = 0; for (int i = 0; i < 600; i++) { u8 r[4] = {1, 3, 0xFE, 0}; inter(5, 0x83, r, 4); tb_tick(); } check("600 trackpad moves, none lost", mdx == 1800 && mdy == -1200 && mbt == 1);
        tell("VHC1FirmwareCommands", 0x43, 0, (u32)(ad[6] | 0x83 << 8), 1); turn(); tell("VHC1FirmwareCommands", 0x43, 0, (u32)(ad[6] | 0x83 << 8), 0); turn(); pressed_at = -1; finger(0x2000, 1); check("touches go on after the T2 paused them", pressed_at > 245 && pressed_at < 256); finger(0, 0);
        for (int i = 0; i < 400; i++) { tint = (u32)i & 255; turn(); } check("400 more pictures", live && right()); int s = stamps; ms(1000); tb_tick(); check("tells the time", stamps > s);
        tb_sleep(); check("gives everything back to Apple", apple && !t2on && !live);
    }
    for (int c = 0; c < 3; c++) {                                            /* the safety timer: 0 nothing answers, 1 only the keyboard, 2 only the trackpad */
        memset(scr, 0, sizeof scr); tint = 0; tb_wake(&o); check("wakes up again", live && t2on);
        for (int i = 0; i < 190; i++) { turn(); if (i == 50 && c == 1) key(0, 4); if (i == 50 && c == 2) { u8 r[4] = {0, 3, 1, 0}; inter(5, 0x83, r, 4); tb_tick(); } }
        check("waits 19 seconds", t2on); for (int i = 0; i < 30; i++) turn();
        check(!c ? "nothing answers: Apple's driver comes back" : c == 1 ? "only the keyboard: Apple's driver comes back" : "only the trackpad: Apple's driver comes back", apple && !t2on && !live);
    }
    puts("== a T2 that refuses names whatever we do"); leaves = 2; tb_wake(&o); check("gives up and hands it back", apple && !t2on && !live); leaves = 0; memset(held, 0, sizeof held); person = 1; turn(); person = 0;
    puts("== locked out?"); backat = ticks | 1; person = 0; boots = 0; for (int i = 0; i < 280; i++) turn(); check("gives you 28 seconds", !boots); check("the firmware watches too, in case Tandem hangs", dog == 60); for (int i = 0; i < 40; i++) turn(); check("nobody can type: starts again by itself", boots == 1); for (int i = 0; i < 400; i++) turn(); check("only once", boots == 1);
    memset(scr, 0, sizeof scr); tint = 0; tb_wake(&o); for (int i = 0; i < 260; i++) turn(); check("given back again", !t2on); person = 1; turn(); person = 0; for (int i = 0; i < 400; i++) turn(); check("a key was pressed: no restart", boots == 1); check("and the firmware stops watching", !dog);
    printf("%d failed\n", bad); return bad > 0;
}
