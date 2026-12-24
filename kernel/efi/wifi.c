/* Tandem OS - Wi-Fi for Broadcom "FullMAC" PCIe chips (BCM4364 in T2 MacBook Pros).
 *
 * The chip has its own processor. We load a program into it (Apple's, from the owner's own Mac: it can't be shared, see
 * docs/WIFI.md), and that program does the radio work, WPA2 included. We talk to it through rings of messages in memory.
 *
 * How the chip is reset, loaded and spoken to follows Linux's brcmfmac driver:
 *   Copyright (c) 2014 Broadcom Corporation
 *   Permission to use, copy, modify, and/or distribute this software for any purpose with or without fee is hereby
 *   granted, provided that the above copyright notice and this permission notice appear in all copies.
 *   THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL
 *   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
 *   INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN
 *   AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 *   PERFORMANCE OF THIS SOFTWARE. */
#ifdef WIFI_TEST                          /* tools/wifitest.c: the same code against a pretend chip */
#include "wifitest.h"
#else
#include "../os.h"
#include "../../ccl/efi.h"
#include "../net.h"
static EFI_BOOT_SERVICES *BS;
static EFI_HANDLE bootdev;
static void **io;                         /* the firmware's PCI access for the chip */
static volatile u8 *regs, *tcm;           /* its registers (a 4 KB window we can move) and its memory */
static u32 r32(u32 a) { return *(volatile u32 *)(regs + a); }
static void w32(u32 a, u32 v) { *(volatile u32 *)(regs + a) = v; }
static u16 r16(u32 a) { return *(volatile u16 *)(regs + a); }
static u32 t32(u32 a) { return *(volatile u32 *)(tcm + a); }
static void tw32(u32 a, u32 v) { *(volatile u32 *)(tcm + a) = v; }
static u16 t16(u32 a) { return *(volatile u16 *)(tcm + a); }
static void tw16(u32 a, u16 v) { *(volatile u16 *)(tcm + a) = v; }
typedef EFI_STATUS (*Cfg)(void *, u32 width, u32 off, UINTN n, void *);
static u32 cfgr(u32 a) { u32 v = 0xFFFFFFFF; ((Cfg)io[6])(io, 2, a, 1, &v); return v; }
static void cfgw(u32 a, u32 v) { ((Cfg)io[7])(io, 2, a, 1, &v); }
static void ms(u32 n) { BS->Stall((UINTN)n * 1000); }
static void us(u32 n) { BS->Stall(n); }
#define barrier() __sync_synchronize()
static u8 *dma_alloc(u32 size, u64 *dev) {                                   /* memory the chip can reach; the firmware also opens the IOMMU for it */
    void *p = 0, *map = 0; UINTN n = size;
    if (((EFI_STATUS (*)(void *, u32, u32, UINTN, void **, u64))io[11])(io, 0, EfiBootServicesData, (size + 4095) >> 12, &p, 0) || !p) return 0;
    memset(p, 0, size);
    if (((EFI_STATUS (*)(void *, u32, void *, UINTN *, u64 *, void **))io[9])(io, 2, p, &n, dev, &map) || n < size) return 0;
    return p;
}
u8 *drive_file(const char *name, u32 *len, u32 max) {                         /* max 0: only whether it is there (then not 0) */
    EFI_GUID gs = GUID_SFS; EFI_SFS *s; EFI_FILE *root, *f; CHAR16 path[80]; u8 *b = 0; int k = 0;
    for (; *name && k < 79; name++) path[k++] = (CHAR16)*name;
    path[k] = 0;
    if (!bootdev || BS->HandleProtocol(bootdev, &gs, (void **)&s) || s->OpenVolume(s, &root)) return 0;
    if (!root->Open(root, &f, path, 1, 0)) {
        u64 n = 0; f->SetPosition(f, ~0ull); f->GetPosition(f, &n); f->SetPosition(f, 0);
        if (!max) b = n ? (u8 *)1 : 0;
        else if (n && n < max && (b = kmalloc((u32)n + 8))) {
            u64 at = 0;
            while (at < n) { UINTN got = n - at; if (f->Read(f, &got, b + at) || !got) break; at += got; }
            if (at < n) { kfree(b); b = 0; } else { memset(b + n, 0, 8); *len = (u32)n; }
        }
        f->Close(f);
    }
    root->Close(root);
    return b;
}
static u8 *file_load(const char *name, u32 *len) { char p[80]; fmt(p, sizeof p, "\\TANDEM\\WIFI\\%s", name); return drive_file(p, len, 4u << 20); }
#endif
#include "wifi.h"

/* ---------------------------------------------------------------- state */
enum { OFF, LOADED, JOINING, ONLINE, DEAD };
static int state;
static char why[160];                     /* what went wrong, or what it is doing */
static u32 chip, chiprev, ram, ramsize;
static struct { u16 id; u8 rev; u32 base, wrap; } core[24];
static int ncore;
static char mod[16], ven[16], ver[16];    /* the radio module, from the chip's write-once memory */
static u32 ccbase, pcie_rev, bell0, bell1, share, sflags, rxoff, idxsz;
static u8 mac[6], bssid[6];
static u8 *dma; static u64 ddma;          /* one block for everything the chip reads or writes */
static char fwver[80];
enum { H_CTL, H_RX, D_CTL, D_TX, D_RX, FLOW, NRING };
static const u16 depth[NRING] = {64, 512, 64, 1024, 512, 256};
static u16 isize[NRING] = {40, 32, 24, 16, 32, 48};
static struct { u8 *m; u64 dev; u16 rd, wr; u32 wi, ri; } rng[NRING];
#define NCTL 8                            /* buffers for replies, and as many for events */
#define NRXB 200
#define NTXB 64
#define CTLSZ 8192u
#define BUFSZ 2048u
static u32 o_ctl, o_rx, o_tx, o_io, o_idx, o_scr, o_upd;
static u8 txused[NTXB];
static u32 nsent, ncame;                  /* frames */
static int flow_ok;                       /* 0 no ring for sending yet, 1 asked, 2 ready */
static int rdone, rstat; static u32 rlen; static u16 rid; static u8 rbuf[CTLSZ];
static Bss net_[WIFI_MAX]; static int nnet, scandone;
static int keyed, linked, joinfail;
static struct { u8 what; u8 a, b, c; int d; } trail[24]; static int trailn;      /* the last things that happened, for wifi save: E event, Q question that failed */
static void mark(char w, u32 a, u32 b, u32 c, int d) { if (trailn == 24) { memmove(trail, trail + 1, sizeof trail - sizeof *trail); trailn--; } trail[trailn].what = (u8)w; trail[trailn].a = (u8)a; trail[trailn].b = (u8)b; trail[trailn].c = (u8)c; trail[trailn++].d = d; }
static char asked[20];
static int authfail, can3, mfp, sec;       /* WPA3: refused at the handshake; the chip's program knows it; protected frames are on; which kind we are on */
static struct { u16 off, len; u8 id; } rxq[64]; static int rxh, rxt;       /* frames for the network code, still in their buffers */

static u32 g32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u32 g16l(const u8 *p) { return p[0] | p[1] << 8; }
static u32 b32(const u8 *p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void p32(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void p16l(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void paddr(u8 *p, u64 a) { p32(p, (u32)a); p32(p + 4, (u32)(a >> 32)); }
static int fail(const char *f, ...) { va_list a; va_start(a, f); vfmt(why, sizeof why, f, a); va_end(a); klog("wifi: %s", why); return 0; }

/* ---------------------------------------------------------------- the chip's inside bus */
static u32 at_;
static u32 win(u32 a) { u32 w = a & ~4095u; if (w != at_) { cfgw(0x80, w); if (cfgr(0x80) != w) cfgw(0x80, w); at_ = w; } return a & 4095; }
static u32 br(u32 a) { a = win(a); return r32(a); }
static void bw(u32 a, u32 v) { a = win(a); w32(a, v); }
static int find(u16 id, int nth) { for (int i = 0; i < ncore; i++) if (core[i].id == id && !nth--) return i; return -1; }
enum { CC = 0x800, D11 = 0x812, CR4 = 0x83E, PCIE2 = 0x83C, IOCTL = 0x408, RESET = 0x800 };

static int chipcores(void) {                                                     /* the chip's own list of its parts */
    u32 e = br(ccbase + 0xFC), end = e + 4096;
    ncore = 0;
    while (e < end) {
        u32 v = br(e); e += 4;
        if ((v & 15) == 15) break;
        if (!(v & 1) || (v & 15) != 1) continue;
        u32 id = v >> 8 & 0xFFF; v = br(e); e += 4;
        if ((v & 15) != 1) return fail("the chip's list of parts makes no sense");
        u32 nmw = v >> 14 & 31, nsw = v >> 19 & 31, rev = v >> 24, base = 0, wrap = 0;
        if (!(nmw + nsw) && id != 0x827 && id != 0x840) continue;
        u32 want = 2, d = br(e);
        if ((d & 15) == 3) { want = 3; e += 4; } else if ((d & 7) != 5) continue;
        while (e < end && (!base || !wrap)) {
            d = br(e);
            if ((d & 15) == 15 || (d & 15) == 1) break;
            e += 4;
            if ((d & 7) != 5) continue;
            if (d & 8) e += 4;
            u32 st = d >> 4 & 3, ty = d >> 6 & 3;
            if (st == 3) { u32 z = br(e); e += 4; if (z & 8) e += 4; }
            if (st > 1) continue;
            if (!base && !ty) base = d & ~4095u;
            if (!wrap && ty == want) wrap = d & ~4095u;
        }
        if (ncore < 24) { core[ncore].id = (u16)id; core[ncore].rev = (u8)rev; core[ncore].base = base; core[ncore++].wrap = wrap; }
    }
    return ncore ? 1 : fail("the chip lists no parts");
}
static void core_off(int i, u32 pre, u32 rst) {
    u32 w = core[i].wrap;
    if (!(br(w + RESET) & 1)) {
        bw(w + IOCTL, pre | 3); br(w + IOCTL);
        bw(w + RESET, 1); us(20);
        for (int k = 0; k < 30 && br(w + RESET) != 1; k++) us(10);
    }
    bw(w + IOCTL, rst | 3); br(w + IOCTL);
}
static void core_reset(int i, u32 pre, u32 rst, u32 post) {
    u32 w = core[i].wrap;
    core_off(i, pre, rst);
    for (int k = 0; k < 50 && br(w + RESET) & 1; k++) { bw(w + RESET, 0); us(50); }
    bw(w + IOCTL, post | 1); br(w + IOCTL);
}
static void quiet(void) {                                                    /* its processor stopped, its radios off */
    int c = find(CR4, 0), d;
    core_reset(c, br(core[c].wrap + IOCTL) & 0x20, 0x20, 0x20);
    for (int n = 0; (d = find(D11, n)) >= 0; n++) core_off(d, 12, 4);
}
static void param(char *o, const char *s) { int k = 0; for (; *s && *s != ' ' && k < 15; s++) o[k++] = *s; o[k] = 0; }
static int module(void) {                                                    /* "M=HRPN V=m m=7.7": decides which settings the radio needs */
    static u8 t[0x340 + 2];
    u32 c = br(ccbase + 0x190);
    if (!(c & 0x20)) return fail("the chip has no module description");
    bw(ccbase + 0x190, c | 0x10);
    for (u32 k = 0; k < 0x340; k += 2) { u16 v = r16(win(ccbase + 0x8c0) + k); t[k] = (u8)v; t[k + 1] = (u8)(v >> 8); }
    bw(ccbase + 0x190, c);
    for (u32 p = 0; p + 1 < 0x340 && t[p]; p += 2 + t[p + 1]) {
        u32 n = t[p + 1];
        if (p + 2 + n > 0x340) break;
        if (t[p] != 0x15 || n < 6 || g32(t + p + 2) != 8) continue;
        u8 sv = t[p + 2 + n]; t[p + 2 + n] = 0;
        const char *s = (const char *)t + p + 6, *e = (const char *)t + p + 2 + n;
        while (s < e && *s) s++;                                             /* first text: the chip; second: the board */
        for (s++; s < e && *s;) {
            while (*s == ' ') s++;
            if (*s && s[1] == '=') param(*s == 'M' ? mod : *s == 'V' ? ven : *s == 'm' ? ver : (char[16]){0}, s + 2);
            while (*s && *s != ' ') s++;
        }
        t[p + 2 + n] = sv;
    }
    return mod[0] && ven[0] && ver[0] ? 1 : fail("couldn't read which radio module this is");
}
static int identify(void) {
    ccbase = 0x18000000; at_ = 1;
    u32 v = br(ccbase);
    if (v == 0xFFFFFFFF || cfgr(0x80) != ccbase) return fail("the Wi-Fi chip doesn't answer (%x)", v);
    chip = v & 0xFFFF; chiprev = v >> 16 & 15;
    if (chip != 0x4364) return fail("chip %x revision %u isn't supported yet, only 4364", chip, chiprev);
    if ((v >> 28) != 1) return fail("the chip's bus is a kind we don't know (%x)", v);
    ram = 0x160000;
    if (!chipcores()) return 0;
    if (find(CR4, 0) < 0 || find(PCIE2, 0) < 0 || find(D11, 0) < 0) return fail("the chip misses a part we need (%d found)", ncore);
    pcie_rev = core[find(PCIE2, 0)].rev;
    bell0 = pcie_rev >= 64 ? 0xA20 : 0x140; bell1 = bell0 + 4;
    return 1;
}
static void restart(void) {
    u32 p = core[find(PCIE2, 0)].base, l;
    quiet();
    l = cfgr(0xBC); cfgw(0xBC, l & ~3u);                                     /* no power saving on the link while it restarts */
    bw(ccbase + 0x80, 4); ms(100);
    at_ = 1;
    cfgw(0xBC, l);
    if (pcie_rev <= 13) {
        static const u16 r[] = {4, 0x4C, 0x58, 0x5C, 0x60, 0x64, 0xDC, 0x228, 0x248, 0x4E0, 0x4F4};
        for (int i = 0; i < 11; i++) { bw(p + 0x120, r[i]); u32 v = br(p + 0x124); bw(p + 0x124, v); }
    }
    u32 mi = pcie_rev >= 64 ? 0xC30 : 0x48, v = br(p + mi);
    if (v != 0xFFFFFFFF) bw(p + mi, v);
    quiet();
    int c = find(CR4, 0);
    u32 cap = br(core[c].base + 4), n = (cap & 15) + (cap >> 4 & 15);
    ramsize = 0;
    for (u32 i = 0; i < n; i++) { bw(core[c].base + 0x40, i); u32 b = br(core[c].base + 0x44); ramsize += ((b & 127) + 1) * (b & 0x200 ? 1024 : 8192); }
    bw(p + 0x120, 0x4E0); v = br(p + 0x124); bw(p + 0x124, v);               /* its memory window may have the wrong size after a reset */
}
static void to_chip(u32 a, const u8 *s, u32 n) {
    for (; n >= 4; n -= 4, s += 4, a += 4) tw32(a, g32(s));
    if (n) { u8 l[4] = {0}; memcpy(l, s, n); tw32(a, g32(l)); }
}
/* settings text -> what the chip wants: name=value, each ending in a zero, then their length and its complement */
u32 wifi_settings(const u8 *s, u32 n, u8 *o) {
    u32 k = 0; int rev = 0;
    for (u32 i = 0; i < n;) {
        while (i < n && (s[i] <= 32 || s[i] >= 127)) i++;
        u32 b = i, eq = 0;
        while (i < n && s[i] != '\n' && s[i] != '\r') { if (s[i] == '=' && !eq) eq = i; i++; }
        u32 e = b;
        while (e < i && s[e] >= 32 && s[e] < 127 && s[e] != '#') e++;
        if (!eq || eq >= e || !memcmp(s + b, "RAW1", 4)) continue;
        if (e - b > 8 && !memcmp(s + b, "boardrev", 8)) rev = 1;
        memcpy(o + k, s + b, e - b); k += e - b; o[k++] = 0;
    }
    if (!k) return 0;
    if (!rev) { memcpy(o + k, "boardrev=0xff", 14); k += 14; }
    do o[k++] = 0; while (k & 3);
    p32(o + k, ~(k / 4) << 16 | (k / 4 & 0xFFFF));
    return k + 4;
}
static int load(void) {
    char f[40]; u32 n = 0, sn = 0, nl = 0;
    fmt(f, sizeof f, "%s-%s-%s.TXT", mod, ven, ver);
    u8 *s = file_load(f, &sn);
    if (!s) return fail("this radio needs the settings file %s, which isn't on the stick", f);
    u8 *nv = kmalloc(sn + 64), *fw = file_load("CHIP.TRX", &n);
    if (nv) nl = wifi_settings(s, sn, nv);
    kfree(s);
    if (!fw || !nl) { kfree(nv); kfree(fw); return fail(fw ? "the settings file is empty" : "the chip's program isn't on the stick"); }
    if (n + nl + 0x108 + 4 > ramsize) { kfree(nv); kfree(fw); return fail("the chip's memory (%u KB) is too small for its program", ramsize >> 10); }
    u32 rst = g32(fw), a, bad = 0;
    to_chip(ram, fw, n);
    for (u32 i = 0; i + 4 <= n; i += 4) if (t32(ram + i) != g32(fw + i)) bad++;
    kfree(fw);
    if (bad) { kfree(nv); return fail("%u words of the program didn't arrive in the chip", bad); }
    tw32(ram + ramsize - 4, 0);
    a = ram + ramsize - nl;
    to_chip(a, nv, nl); kfree(nv);
    u8 seed[0x108];                                                          /* Apple's program wants random numbers just before the settings */
    if (!plat_entropy(seed, 0x100)) for (int i = 0; i < 0x100; i += 4) p32(seed + i, rnd());
    p32(seed + 0x100, 0x100); p32(seed + 0x104, 0xFEEDC0DE);
    to_chip(a - 0x108, seed, 0x108);
    u32 was = t32(ram + ramsize - 4), v = was;
    tw32(0, rst);
    core_reset(find(CR4, 0), 0x20, 0, 0);
    for (int i = 0; i < 100 && v == was; i++) { ms(50); v = t32(ram + ramsize - 4); }
    if (v == was) return fail("the chip's program doesn't start (%x)", v);
    if (v < ram || v >= ram + ramsize) return fail("the chip's program answers with nonsense (%x)", v);
    share = v; sflags = t32(share);
    if ((sflags & 255) < 5 || (sflags & 255) > 7) return fail("the chip's program speaks version %u, we know 5 to 7", sflags & 255);
    return 1;
}

/* ---------------------------------------------------------------- rings */
static u16 getidx(u32 a) { barrier(); return idxsz ? *(volatile u16 *)(dma + o_idx + a) : t16(a); }
static void putidx(u32 a, u16 v) { barrier(); if (idxsz) *(volatile u16 *)(dma + o_idx + a) = v; else tw16(a, v); barrier(); }
static void bell(void) { bw(core[find(PCIE2, 0)].base + bell0, 1); }
static int rings(void) {
    u32 info = t32(share + 48), sub, comp, wh, rh, wd, rd, mem = t32(info), o = 0;
    int v = sflags & 255;
    rxoff = t32(share + 36);
    if (v >= 7) { isize[D_TX] = 24; isize[D_RX] = 40; } else { isize[D_TX] = 16; isize[D_RX] = 32; }
    if (v >= 6) { sub = t16(info + 54); comp = t16(info + 56); } else { sub = t16(info + 52); comp = 3; }
    if (sub < 3 || sub > 600 || comp < 3 || comp > 600) return fail("the chip offers a strange number of rings (%u, %u)", sub, comp);
    idxsz = sflags & 0x10000 ? sflags & 0x100000 ? 2 : 4 : 0;
#define TAKE(n) (o = (o + 63) & ~63u, o += (n), o - (n))
    u32 ro[NRING];
    for (int i = 0; i < NRING; i++) { o = (o + 4095) & ~4095u; ro[i] = TAKE((u32)depth[i] * isize[i]); }
    o_idx = TAKE((sub + comp) * 8); o_scr = TAKE(64); o_upd = TAKE(1024); o_io = TAKE(CTLSZ);
    o = (o + 4095) & ~4095u;
    o_ctl = TAKE(CTLSZ * NCTL * 2); o_rx = TAKE(BUFSZ * NRXB); o_tx = TAKE(BUFSZ * NTXB);
    if (!(dma = dma_alloc(o, &ddma))) return fail("no memory the chip can reach");
    if (idxsz) {
        wh = 0; rh = sub * idxsz; wd = rh + sub * idxsz; rd = wd + comp * idxsz;
        u32 h[4] = {wh, rh, wd, rd};
        for (int i = 0; i < 4; i++) { u64 a = ddma + o_idx + h[i]; tw32(info + 20 + (u32)i * 8, (u32)a); tw32(info + 24 + (u32)i * 8, (u32)(a >> 32)); }
    } else { wh = t32(info + 4); rh = t32(info + 8); wd = t32(info + 12); rd = t32(info + 16); }
    u32 st = idxsz ? idxsz : 4;
    for (int i = 0; i < NRING; i++) {
        rng[i].m = dma + ro[i]; rng[i].dev = ddma + ro[i]; rng[i].rd = rng[i].wr = 0;
        u32 k = i < 2 ? (u32)i : i < FLOW ? (u32)i - 2 : 2, in = i < 2 || i == FLOW;
        rng[i].wi = (in ? wh : wd) + k * st; rng[i].ri = (in ? rh : rd) + k * st;
        if (i == FLOW) continue;                                             /* made later, by asking the chip */
        u32 m = mem + (u32)i * 16;
        tw32(m + 8, (u32)rng[i].dev); tw32(m + 12, (u32)(rng[i].dev >> 32)); tw16(m + 4, depth[i]); tw16(m + 6, isize[i]);
    }
    tw32(share + 56, (u32)(ddma + o_scr)); tw32(share + 60, (u32)((ddma + o_scr) >> 32)); tw32(share + 52, 8);
    tw32(share + 68, (u32)(ddma + o_upd)); tw32(share + 72, (u32)((ddma + o_upd) >> 32)); tw32(share + 64, 1024);
    if (sflags & 0x10000000) bw(core[find(PCIE2, 0)].base + bell1, 1);       /* "the computer is ready" */
    return 1;
}
static u8 *slot(int r) {                                                     /* the next free place in a ring we write; 0 when full */
    rng[r].rd = getidx(rng[r].ri);
    if ((rng[r].wr + 1) % depth[r] == rng[r].rd) return 0;
    u8 *p = rng[r].m + (u32)rng[r].wr * isize[r];
    memset(p, 0, isize[r]);
    return p;
}
static void commit(int r) { rng[r].wr = (u16)((rng[r].wr + 1) % depth[r]); putidx(rng[r].wi, rng[r].wr); }
static void post_ctl(u32 i) {                                                /* 0..7 for replies, 8..15 for events */
    u8 *p = slot(H_CTL);
    if (!p) return;
    p[0] = i < NCTL ? 0x0B : 0x0D; p32(p + 4, i + 1); p16l(p + 8, CTLSZ); paddr(p + 16, ddma + o_ctl + i * CTLSZ);
    commit(H_CTL);
}
static void post_rx(u32 i) {
    u8 *p = slot(H_RX);
    if (!p) return;
    p[0] = 0x11; p32(p + 4, 0x100 + i); p16l(p + 10, BUFSZ); paddr(p + 24, ddma + o_rx + i * BUFSZ);
    commit(H_RX);
}

/* ---------------------------------------------------------------- what the chip tells us */
static int rsn_ok(const u8 *ie, u32 n, int *wpa3, u32 *akm, u32 *caps) {                          /* 1 when WPA2 with a password is offered */
    for (u32 i = 0; i + 2 <= n && i + 2 + ie[i + 1] <= n; i += 2 + ie[i + 1]) {
        if (ie[i] != 48) continue;
        const u8 *p = ie + i + 2; u32 l = ie[i + 1], k = 6;
        if (l < 10) return 1;
        k += 2 + g16l(p + k) * 4;
        if (k + 2 > l) return 1;
        u32 c = g16l(p + k); k += 2; int psk = 0, sae = 0;
        for (; c && k + 4 <= l; c--, k += 4) if (p[k] == 0 && p[k + 1] == 0x0F && p[k + 2] == 0xAC) { psk |= p[k + 3] == 2; sae |= p[k + 3] == 8; if (p[k + 3] < 32) *akm |= 1u << p[k + 3]; }
        if (k + 2 <= l) *caps = g16l(p + k);
        *wpa3 = sae; return psk;
    }
    return 0;
}
static void found(const u8 *b, u32 n) {
    if (n < 128 || g32(b + 4) > n || b[18] > 32) return;
    Bss x; memset(&x, 0, sizeof x);
    for (int i = 0; i < b[18]; i++) x.name[i] = (char)b[19 + i];
    x.len = b[18]; memcpy(x.bssid, b + 8, 6);
    x.rssi = (short)g16l(b + 78);
    u32 cs = g16l(b + 72), io_ = g16l(b + 116), il = g32(b + 120);
    x.chan = b[88] ? b[88] : (int)(cs & 255); x.five = (cs & 0xC000) == 0xC000;
    x.locked = (b[16] & 0x10) != 0;
    int w3 = 0;
    if (io_ >= 124 && il < 4096 && io_ + il <= n) { x.wpa2 = rsn_ok(b + io_, il, &w3, &x.akm, &x.caps); x.wpa3 = w3; }
    if (!x.len) return;                                                      /* hidden */
    for (int i = 0; i < nnet; i++) if (net_[i].len == x.len && !memcmp(net_[i].name, x.name, (size_t)x.len)) { if (x.rssi > net_[i].rssi) net_[i] = x; return; }
    if (nnet < WIFI_MAX) net_[nnet++] = x;
}
static void event(const u8 *p, u32 n) {
    if (n < 72 || p[12] != 0x88 || p[13] != 0x6C) return;
    const u8 *m = p + 24, *d = p + 72;
    u32 fl = m[2] << 8 | m[3], ty = b32(m + 4), st = b32(m + 8), rs = b32(m + 12), dl = b32(m + 20);
    if (dl > n - 72) dl = n - 72;
    if (ty == 69) {                                                          /* scan results: 8 partial, 0 the end */
        if (st == 8 && dl > 12) { u32 c = g16l(d + 10), k = 12; while (c-- && k + 8 <= dl) { u32 l = g32(d + k + 4); if (l < 128 || l > dl - k) break; found(d + k, l); k += l; } }
        else if (st != 8) scandone = 1;
        return;
    }
    klog("wifi: event %u status %u reason %u flags %x", ty, st, rs, fl); mark('E', ty, st, rs, (int)fl);
    if (ty == 3) authfail = st != 0;                                         /* WPA3 checks the password here already */
    if (ty == 0 && st) joinfail = (int)st;                                   /* the join itself: not found, refused */
    if (ty == 46) { if (st == 6) keyed = 1; else if (rs) joinfail = 100 + (int)rs; }        /* the password part */
    if (ty == 16) { linked = fl & 1; if (linked) memcpy(bssid, m + 24, 6); }
    if (ty == 5 || ty == 6 || ty == 11 || ty == 12) linked = 0;
    if (!linked && state == ONLINE) { state = LOADED; flow_ok = 0; fail("the network went away"); }
}
static void drain(int r) {
    rng[r].wr = getidx(rng[r].wi);
    if (rng[r].wr >= depth[r]) { if (state != DEAD) { state = DEAD; fail("the chip stopped answering"); } return; }
    int any = rng[r].rd != rng[r].wr;
    while (rng[r].rd != rng[r].wr) {
        const u8 *p = rng[r].m + (u32)rng[r].rd * isize[r];
        u32 id = g32(p + 4);
        barrier();
        switch (p[0]) {
        case 0x0C:                                                           /* a reply */
            rstat = (short)g16l(p + 8); rlen = g16l(p + 12);
            if (id - 1 < NCTL) {
                if (g16l(p + 14) == rid) { memcpy(rbuf, dma + o_ctl + (id - 1) * CTLSZ, rlen < CTLSZ ? rlen : CTLSZ); rdone = 1; }
                post_ctl(id - 1);
            }
            break;
        case 0x0E:
            if (id - 1 >= NCTL && id - 1 < NCTL * 2) { u32 n = g16l(p + 12); if (n + rxoff <= CTLSZ) event(dma + o_ctl + (id - 1) * CTLSZ + rxoff, n); post_ctl(id - 1); }
            break;
        case 0x04: flow_ok = g16l(p + 8) ? 0 : 2; mark('F', g16l(p + 8), 0, 0, 0); if (!flow_ok) klog("wifi: no ring for sending (%u)", g16l(p + 8)); break;
        case 0x10: if (id - 0x400 < NTXB) txused[id - 0x400] = 0; break;
        case 0x12:
            if (id - 0x100 < NRXB) {
                u32 off = g16l(p + 16), n = g16l(p + 14);
                if (!off) off = rxoff;
                if (off + n <= BUFSZ && n >= 14 && (g16l(p + 18) & 7) != 2 && (rxh + 1) % 64 != rxt) { rxq[rxh].off = (u16)off; rxq[rxh].len = (u16)n; rxq[rxh].id = (u8)(id - 0x100); rxh = (rxh + 1) % 64; }
                else post_rx(id - 0x100);
            }
            break;
        }
        rng[r].rd = (u16)((rng[r].rd + 1) % depth[r]);
    }
    if (any) { putidx(rng[r].ri, rng[r].rd); bell(); }
}
void wifi_poll(void) { if (state != OFF && state != DEAD) { drain(D_CTL); drain(D_TX); drain(D_RX); } }

/* ---------------------------------------------------------------- asking the chip */
static int ask(u32 cmd, const void *in, u32 n, u32 out) {                    /* 1 when it says yes; the reply is in rbuf */
    if (state == DEAD) return 0;
    if (cmd == 262 || cmd == 263) { u32 k = 0; const char *q = in; for (; k < sizeof asked - 1 && k < n && q[k]; k++) asked[k] = q[k]; asked[k] = 0; } else asked[0] = 0;
    u8 *p = slot(H_CTL);
    if (!p || n > CTLSZ) return 0;
    u32 len = n > out ? n : out;
    if (len > 8000) len = 8000;
    memset(dma + o_io, 0, len); if (n) memcpy(dma + o_io, in, n);
    rdone = 0; rid++;
    p[0] = 9; p32(p + 4, 0xFFFE); p32(p + 8, cmd); p16l(p + 12, rid); p16l(p + 14, len < 1518 ? len : 1518); p16l(p + 16, len); paddr(p + 24, ddma + o_io);
    commit(H_CTL); bell();
    for (int i = 0; i < 4000 && !rdone && state != DEAD; i++) { us(500); wifi_poll(); }
    if (!rdone) { mark('Q', cmd >> 8, cmd, 1, state); return fail("no reply from the chip (question %u %s)", cmd, asked); }
    if (rstat) mark('Q', cmd >> 8, cmd, 0, rstat);
    return rstat == 0;
}
static int setv(const char *name, const void *v, u32 n) { static u8 b[2048]; u32 l = (u32)slen(name) + 1; if (l + n > sizeof b) return 0; memcpy(b, name, l); memcpy(b + l, v, n); return ask(263, b, l + n, 0); }
static int setn(const char *name, u32 v) { u8 b[4]; p32(b, v); int ok = setv(name, b, 4); if (!ok) klog("wifi: %s not set (%d)", name, rstat); return ok; }
static int setc(u32 cmd, u32 v) { u8 b[4]; p32(b, v); return ask(cmd, b, 4, 4); }
static int getv(const char *name, u32 out) { return ask(262, name, (u32)slen(name) + 1, out); }
static int blob(const char *name, const char *file) {                        /* which channels and how much power are allowed where */
    u32 n = 0; u8 *d = file_load(file, &n);
    static u8 b[12 + 1400];
    if (!d) return fail("%s isn't on the stick", file);
    for (u32 at = 0; at < n;) {
        u32 l = n - at < 1400 ? n - at : 1400;
        p16l(b, 0x1000u | (at ? 0 : 2) | (at + l == n ? 4 : 0)); p16l(b + 2, 2); p32(b + 4, l); p32(b + 8, 0);
        memcpy(b + 12, d + at, l);
        if (!setv(name, b, 12 + l)) { kfree(d); return fail("the chip refuses %s (%d)", file, rstat); }
        at += l;
    }
    kfree(d);
    return 1;
}
static int events(int auth) {                                                /* what the chip should tell us about */
    u8 ev[16] = {0}; static const u8 on[] = {0, 5, 6, 11, 12, 16, 46, 69, 3};
    for (int i = 0; i < (int)sizeof on - !auth; i++) ev[on[i] / 8] |= (u8)(1 << on[i] % 8);
    return setv("event_msgs", ev, 16);
}
/* Everything for WPA3 waits until somebody wants WPA3: other networks must get exactly the messages that are known to work (tools/wifitest.sh) */
static int knows3(void) {                                                    /* what the program can do is a list of words */
    if (can3 >= 0) return can3;
    can3 = 0;
    if (getv("cap", 768)) for (int i = 0; i < 764 && rbuf[i]; i++) if ((!i || rbuf[i - 1] == ' ') && !memcmp(rbuf + i, "sae", 3) && (rbuf[i + 3] == ' ' || !rbuf[i + 3])) can3 = 1;
    if (can3 && !events(1)) klog("wifi: going on without news of the handshake (%d)", rstat);
    return can3;
}
static int greet(void) {
    for (u32 i = 0; i < NCTL * 2; i++) post_ctl(i);
    for (u32 i = 0; i < NRXB; i++) post_rx(i);
    bell();
    state = LOADED;
    if (!getv("cur_etheraddr", 64)) { state = DEAD; return rdone ? fail("the chip won't tell its address (%d)", rstat) : 0; }
    memcpy(mac, rbuf, 6);
    if (!blob("clmload", "CHIP.CLM")) { state = DEAD; return 0; }
    if (!blob("txcapload", "CHIP.TXC")) klog("wifi: going on without %s", "CHIP.TXC");
    if (getv("ver", 256)) { int k = 0; for (; k < 79 && rbuf[k] >= 32 && rbuf[k] < 127; k++) fwver[k] = (char)rbuf[k]; fwver[k] = 0; }
    can3 = -1; mfp = 0; trailn = 0;
    if (!events(0)) { state = DEAD; return fail("the chip won't send events (%d)", rstat); }
    setn("mpc", 0);
    if (!setc(2, 0)) { state = DEAD; return fail("the radio doesn't switch on (%d)", rstat); }
    setc(20, 1);                                                             /* networks with an access point */
    why[0] = 0;
    return 1;
}
int wifi_scan(void) {
    u8 b[8 + 64]; memset(b, 0, sizeof b);
    if (state == OFF || state == DEAD) return 0;
    p32(b, 1); p16l(b + 4, 1); p16l(b + 6, 0x1234);
    memset(b + 44, 255, 6); b[50] = 2;                                       /* any name, any address, any kind */
    memset(b + 52, 255, 16);
    nnet = 0; scandone = 0;
    if (!setv("escan", b, sizeof b)) return rdone ? fail("the chip won't look for networks (%d)", rstat) : 0;
    for (int i = 0; i < 1000 && !scandone && state != DEAD; i++) { ms(10); wifi_poll(); }
    for (int i = 1; i < nnet; i++) for (int k = i; k > 0 && net_[k].rssi > net_[k - 1].rssi; k--) { Bss t = net_[k]; net_[k] = net_[k - 1]; net_[k - 1] = t; }
    if (!scandone) return fail("looking for networks took too long");
    why[0] = 0;
    return 1;
}
int wifi_count(void) { return nnet; }
const Bss *wifi_net(int i) { return i >= 0 && i < nnet ? &net_[i] : 0; }
int wifi_join(const char *name, int nl, const char *pass, int want3) {
    u8 b[140]; int pl = slen(pass);
    const Bss *w = 0;
    if (state == OFF || state == DEAD) return 0;
    for (int i = 0; i < nnet; i++) if (net_[i].len == nl && !memcmp(net_[i].name, name, (size_t)nl)) w = &net_[i];
    int sae = pl && ((w && w->wpa3 && (want3 || !w->wpa2)) || (!w && want3));
    if (nl < 1 || nl > 32) return fail("that isn't a network name");
    if (pl && (pl < 8 || pl > 63)) return fail("a Wi-Fi password has 8 to 63 characters");
    if (w && w->locked && !pl) return fail("this network needs a password");
    if (want3 && !sae) return fail("this network doesn't offer WPA3");
    if (sae && !knows3()) return fail("this network needs WPA3, and the chip's program can't do that");
    if (w && w->locked && !w->wpa2 && !w->wpa3) return fail("this network uses a kind of security Tandem doesn't know");
    ask(52, 0, 0, 8);                                                        /* leave the network we are on */
    for (int i = 0; i < 20; i++) { ms(10); wifi_poll(); }
    keyed = linked = joinfail = authfail = 0; sec = 0; flow_ok = 0; state = JOINING;
    int ok3 = setn("auth", sae ? 3 : 0); setn("wsec", pl ? 4 : 0); ok3 &= setn("wpa_auth", sae ? 0x40000 : pl ? 0x80 : 0);
    if (sae || mfp) { ok3 &= setn("mfp", sae ? 2 : 0); mfp = sae; }          /* protected control frames: WPA3 insists on them. After wsec, which clears it */
    if (sae && !ok3) { state = LOADED; return fail("the chip doesn't take the WPA3 settings (%d)", rstat); }
    if (pl) {
        if (!setn("sup_wpa", 1)) { state = LOADED; return fail("the chip's program can't do passwords by itself (%d)", rstat); }
        memset(b, 0, sizeof b); p16l(b, (u32)pl); p16l(b + 2, 1); memcpy(b + 4, pass, (size_t)pl);
        int ok = ask(268, b, sae ? 132 : 68, 0); memset(b, 0, sizeof b); memset(dma + o_io, 0, 140);    /* the chip does the rest: SAE for WPA3, then the keys */
        if (!ok) { state = LOADED; return fail("the chip refuses the password (%d)", rstat); }
    } else setn("sup_wpa", 0);
    Bss c; int have = w != 0; if (have) c = *w;                              /* the list may change meanwhile */
    for (int again = 0; again < 2; again++) {
        memset(b, 0, sizeof b); p32(b, (u32)nl); memcpy(b + 4, name, (size_t)nl);
        if (again) {                                                         /* some 5 GHz channels are shared with radars: there the chip may only listen, and can miss a network. Say exactly where it is */
            klog("wifi: trying again, on channel %d", c.chan); mark('R', (u32)c.chan, 0, 0, 0);
            joinfail = keyed = linked = authfail = 0; setc(258, 250);
            memcpy(b + 36, c.bssid, 6); p32(b + 44, 1); p16l(b + 48, (c.five ? 0xD000u : 0x1000u) | (u32)c.chan);
        }
        if (!ask(26, b, again ? 50 : 36, 0)) { state = LOADED; return fail("the chip won't join (%d)", rstat); }
        for (int i = 0; i < 1500 && !joinfail && !(linked && (keyed || !pl)) && state != DEAD; i++) { ms(10); wifi_poll(); }
        if (!have || !c.chan || linked || authfail || state == DEAD || (joinfail && joinfail != 3)) break;
    }
    if (state == DEAD) return 0;
    if (!linked || (pl && !keyed)) {
        int j = joinfail; state = LOADED; ask(52, 0, 0, 8);
        return fail(j >= 100 || (linked && !keyed) || (sae && authfail) ? "the password is probably wrong (%d)" : j == 3 ? "the network wasn't found (%d)" : j ? "the network said no (%d)" : "joining took too long (%d)", j);
    }
    u8 *p = slot(H_CTL);                                                     /* a ring for what we send */
    if (!p) { state = LOADED; return fail("the chip is too busy"); }
    rng[FLOW].wr = rng[FLOW].rd = 0; putidx(rng[FLOW].wi, 0); putidx(rng[FLOW].ri, 0); memset(txused, 0, sizeof txused);
    p[0] = 3; memcpy(p + 8, bssid, 6); memcpy(p + 14, mac, 6); p16l(p + 22, 2); p16l(p + 28, depth[FLOW]); p16l(p + 30, isize[FLOW]); paddr(p + 32, rng[FLOW].dev);
    flow_ok = 1; commit(H_CTL); bell();
    for (int i = 0; i < 200 && flow_ok == 1; i++) { ms(10); wifi_poll(); }
    if (flow_ok != 2) { state = LOADED; return fail("joined, but the chip gives no way to send"); }
    state = ONLINE; why[0] = 0; sec = sae ? 3 : pl ? 2 : 0;
    return 1;
}
/* ---------------------------------------------------------------- frames, for net.c */
int wifi_online(void) { return state == ONLINE; }
int wifi_send(const void *f, int n) {
    if (state != ONLINE || flow_ok != 2 || n < 14 || n > (int)BUFSZ) return -1;
    drain(D_TX);
    u8 *p = slot(FLOW); u32 i = 0;
    while (i < NTXB && txused[i]) i++;
    if (!p || i == NTXB) return -1;
    memcpy(dma + o_tx + i * BUFSZ, f, (size_t)n);
    p[0] = 0x0F; p32(p + 4, 0x400 + i); memcpy(p + 8, f, 14); p[22] = 1; p[23] = 1;
    paddr(p + 32, ddma + o_tx + i * BUFSZ + 14); p16l(p + 42, (u32)n - 14);
    txused[i] = 1; commit(FLOW); bell(); nsent++;
    return 0;
}
int wifi_recv(void *f, int max) {
    if (rxh == rxt) wifi_poll();
    if (rxh == rxt) return 0;
    int n = rxq[rxt].len, id = rxq[rxt].id;
    if (n > max) n = 0; else memcpy(f, dma + o_rx + (u32)id * BUFSZ + rxq[rxt].off, (size_t)n);
    rxt = (rxt + 1) % 64; post_rx((u32)id); bell(); ncame++;
    return n;
}
void wifi_mac(u8 m[6]) { memcpy(m, mac, 6); }

/* ---------------------------------------------------------------- starting */
#ifndef WIFI_TEST
void wifi_init(EFI_SYSTEM_TABLE *st, EFI_HANDLE dev) { BS = st->BootServices; bootdev = dev; }
static EFI_HANDLE pci;                    /* the chip */
static int find_chip(void) {
    static EFI_GUID g = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}};
    UINTN n = 0; EFI_HANDLE *h = 0;
    io = 0; pci = 0;
    if (!BS->LocateHandleBuffer(2, &g, 0, &n, &h) && h) {
        for (UINTN i = 0; i < n && !io; i++) {
            u32 id = 0, cls = 0;
            if (BS->HandleProtocol(h[i], &g, (void **)&io)) { io = 0; continue; }
            id = cfgr(0); cls = cfgr(8);
            if ((id & 0xFFFF) != 0x14E4 || cls >> 16 != 0x0280) io = 0; else pci = h[i];
        }
        BS->FreePool(h);
    }
    return pci != 0;
}
static int dplen(const u8 *p) { int n = 0; while (p[n] != 0x7F && n < 2000) { int l = p[n + 2] | p[n + 3] << 8; if (l < 4) break; n += l; } return n; }
int wifi_owns(EFI_HANDLE card) {                                             /* a network card the firmware offers that is really this chip (Macs do, for Internet Recovery): it is only on a network if the startup screen joined one */
    static EFI_GUID gd = {0x09576e91, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
    u8 *a, *b;
    if (!pci && !find_chip()) return 0;
    if (BS->HandleProtocol(pci, &gd, (void **)&a) || BS->HandleProtocol(card, &gd, (void **)&b)) return 0;
    int n = dplen(a);
    return n && dplen(b) >= n && !memcmp(a, b, (size_t)n);
}
static int attach(void) {
    find_chip();
    if (io) {
        void plat_net_drop(void); plat_net_drop();                           /* the firmware's own driver has to let go of the chip first */
        EFI_STATUS e = BS->DisconnectController(pci, 0, 0);
        klog("wifi: the firmware let go of the chip (%x)", (u32)e);
        ms(50);
    }
    if (!io) return fail("no Broadcom Wi-Fi chip here");
    if (((EFI_STATUS (*)(void *, u32, u64, u64 *))io[15])(io, 2, 0x8600, 0)) ((EFI_STATUS (*)(void *, u32, u64, u64 *))io[15])(io, 2, 0x600, 0);   /* its memory, and reaching ours */
    if ((cfgr(4) & 6) != 6) cfgw(4, (cfgr(4) & 0xFFFF) | 6);
    u32 a = cfgr(0x10), b = cfgr(0x18);
    regs = (volatile u8 *)(uptr)((u64)(a & ~15u) | ((a & 6) == 4 ? (u64)cfgr(0x14) << 32 : 0));
    tcm = (volatile u8 *)(uptr)((u64)(b & ~15u) | ((b & 6) == 4 ? (u64)cfgr(0x1C) << 32 : 0));
    if (!regs || !tcm) return fail("the chip has no addresses (%x %x)", a, b);
    klog("wifi: registers at %x, memory at %x", a, b);
    return 1;
}
#endif
static void start(void *r) {
    why[0] = 0;
    *(int *)r = attach() && identify() && module() && (restart(), 1) && load() && rings() && greet();
}
static void stopchip(void *x) { (void)x; quiet(); }
int wifi_stop(void) { if (state == OFF) return 1; int ok = guard("Wi-Fi", stopchip, 0); state = OFF; return ok; }   /* its processor stopped: it no longer touches our memory */
int wifi_start(void) {                                                       /* safe to call again */
    int ok = 0;
    if (state == LOADED || state == ONLINE) return 1;
    state = OFF; rxh = rxt = 0; rid = 0;
    if (!guard("Wi-Fi", start, &ok)) { state = DEAD; return fail("the computer's firmware or the chip crashed; restart to try again"); }
    if (!ok && state != OFF) state = DEAD;
    return ok;
}
const char *wifi_why(void) { return why; }
#ifndef WIFI_TEST
int hw_is(const char *model);
static void saywhy(void (*out)(const char *)) { char b[200]; fmt(b, sizeof b, "Wi-Fi: %s.\n", why[0] ? why : "something went wrong"); out(b); }
/* wifi: networks nearby. wifi 2 password: join the second one. wifi status, wifi save (a report for bugs) */
int wifi_built(void) { static int k = -1; if (k < 0) { u32 n = 0; u8 *f = file_load("CHIP.TRX", &n); k = f != 0; kfree(f); } return k; }
int wifi_ready(void) {                                                       /* for the setup assistant: on, or switch it on */
    if (state == LOADED || state == ONLINE) return 1;
    if (!hw_is("MacBookPro15,2")) { scpy(why, "Tandem's Wi-Fi only works on one MacBook Pro model so far. Use a cable.", sizeof why); return 0; }
    return wifi_start();
}
void wifi_joined(void) { net_newcard(); }
void wifi_cmd(int ac, char **av, const char *rest, void (*out)(const char *)) {
    char b[200];
    if (ac > 1 && (!scmp(av[1], "status") || !scmp(av[1], "save"))) {
        Sb o = {0}; wifi_describe(&o);
        if (o.b) out(o.b);
        if (!scmp(av[1], "save")) { Sb r = {0}; hw_report(&r); if (o.b) sb_add(&r, o.b); out(r.b && hw_save(r.b, r.n) ? "Saved on the drive Tandem started from, as TANDEM/HARDWARE.TXT.\n" : "Couldn't save it.\n"); kfree(r.b); }
        kfree(o.b);
        return;
    }
    if (state != LOADED && state != ONLINE) {
        if (!hw_is("MacBookPro15,2") && !(ac > 1 && !scmp(av[1], "anyway"))) { out("Tandem's Wi-Fi is made for the 13-inch MacBook Pro of 2018 and 2019 with 4 USB-C ports (MacBookPro15,2).\nThe files on this stick are for its radio only.\n"); return; }
        if (!wifi_start()) { saywhy(out); out("Type wifi save, then bring the stick back: the report says how far it got.\n"); return; }
    }
    int want3 = ac > 2 && !scmp(av[1], "wpa3"), n = ac > 1 + want3 ? katoi(av[1 + want3]) : 0;
    if (n < 1) {
        if (!wifi_scan()) { saywhy(out); return; }
        for (int i = 0; i < nnet; i++) {
            const Bss *w = &net_[i]; char nm[34]; int k = 0;
            for (; k < w->len; k++) nm[k] = w->name[k] >= 32 && w->name[k] < 127 ? w->name[k] : '?';
            nm[k] = 0;
            fmt(b, sizeof b, "%2d  %s  %s  %d dBm%s%s\n", i + 1, w->rssi > -60 ? "****" : w->rssi > -70 ? "*** " : w->rssi > -80 ? "**  " : "*   ", w->five ? "5 GHz  " : "2.4 GHz", w->rssi, nm[0] ? "  " : "", nm);
            out(b);
            if (w->wpa3) out(w->wpa2 ? "      WPA2 and WPA3\n" : "      WPA3\n"); else if (!w->locked) out("      open, no password\n");
        }
        out(nnet ? "\nTo join: wifi NUMBER PASSWORD\nWhere a network has both, wifi wpa3 NUMBER PASSWORD insists on WPA3.\n" : "No networks found.\n");
        return;
    }
    const Bss *w = wifi_net(n - 1);
    if (!w) { out("There's no such number. Type wifi for the list.\n"); return; }
    for (int k = 0; k <= want3; k++) { while (*rest == ' ') rest++; while (*rest && *rest != ' ') rest++; }
    while (*rest == ' ') rest++;
    Bss c = *w;
    if (!wifi_join(c.name, c.len, rest, want3)) { saywhy(out); return; }
    net_newcard();
    if (sec == 3) out("Protected by WPA3.\n");
    out("Joined! The network gives this computer an address in a few seconds: look at the top right, or type ifconfig.\n");
}
#endif
void wifi_describe(Sb *o) {
    static const char *const s[] = {"off", "on", "joining", "online", "stopped"};
    sb_fmt(o, "Wi-Fi: %s\n", s[state]);
    if (chip) sb_fmt(o, "chip %x revision %u, %d parts, memory %u KB\n", chip, chiprev, ncore, ramsize >> 10);
    if (mod[0]) sb_fmt(o, "module M=%s V=%s m=%s\n", mod, ven, ver);
    if (share) sb_fmt(o, "messages version %u, flags %x, indexes in %s\n", sflags & 255, sflags, idxsz ? "our memory" : "its memory");
    if (fwver[0]) sb_fmt(o, "%s\nWPA3: %s\n", fwver, can3 > 0 ? "the chip's program can do it" : can3 ? "not asked yet" : "the chip's program can't do it");
    if (trailn) sb_fmt(o, "what happened:");
    for (int i = 0; i < trailn; i++) if (trail[i].what == 'Q') sb_fmt(o, " Q%u%s%d", trail[i].a << 8 | trail[i].b, trail[i].c ? "-silent" : "=", trail[i].d); else if (trail[i].what == 'F' || trail[i].what == 'R') sb_fmt(o, " %c%u", trail[i].what, trail[i].a); else sb_fmt(o, " E%u/%u/%u/%x", trail[i].a, trail[i].b, trail[i].c, (u32)trail[i].d);
    if (trailn) sb_fmt(o, "\nsent %u, came in %u, now %s\n", nsent, ncame, flow_ok == 2 ? "it can send" : "it can't send");
    if (state == ONLINE) sb_fmt(o, "this network: %s\n", sec == 3 ? "WPA3" : sec == 2 ? "WPA2" : "open, no password");
    for (int i = 0; i < nnet && i < 12; i++) sb_fmt(o, "network %d: channel %d, %d dBm, security %x %x%s\n", i + 1, net_[i].chan, net_[i].rssi, net_[i].akm, net_[i].caps, net_[i].locked ? "" : " open");      /* no names */
    if (why[0]) sb_fmt(o, "last problem: %s\n", why);
}
