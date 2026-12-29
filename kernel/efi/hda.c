/* Tandem OS - sound: Intel High Definition Audio, the sound chip in nearly every PC since 2005. Written from Intel's specification 1.0a.
 * The controller reads one ring of samples from memory; the codec behind it is a small graph of parts (converters, mixers, pins), and we look for a way through it to every speaker and jack. */
#include "../os.h"
#include "../../ccl/efi.h"
#define RING 65536                                                             /* 341 ms of 48000 Hz, 16 bits, two channels */
#define LEAD 19200                                                             /* how far ahead we write: 100 ms */
typedef EFI_STATUS (*Mem)(void *, u32 width, u8 bar, u64 off, UINTN n, void *); typedef EFI_STATUS (*Cfg)(void *, u32 width, u32 off, UINTN n, void *);
static EFI_BOOT_SERVICES *BS; static void **io; static u32 *corb; static u64 *rirb; static u8 *rbuf; static u64 dcorb, drirb, dring, dbdl; static u32 sd, wp, crp, rrp, cn, rn; static int on, cad; static EFI_EVENT ev; static char what[100] = "No sound card that Tandem knows";
static u32 r(int w, u32 o) { u32 v = 0; ((Mem)io[2])(io, (u32)w, 0, o, 1, &v); return v; }
static void w(int wd, u32 o, u32 v) { ((Mem)io[3])(io, (u32)wd, 0, o, 1, &v); }
static u8 *dma(u32 size, u64 *dev) { void *p = 0, *map = 0; UINTN n = size; if (((EFI_STATUS (*)(void *, u32, u32, UINTN, void **, u64))io[11])(io, 0, EfiBootServicesData, (size + 4095) >> 12, &p, 0) || !p) return 0; memset(p, 0, size); if (((EFI_STATUS (*)(void *, u32, void *, UINTN *, u64 *, void **))io[9])(io, 2, p, &n, dev, &map) || n < size) return 0; return p; }
static int until(int wd, u32 o, u32 mask, u32 want) { for (int i = 0; i < 1000; i++) { if ((r(wd, o) & mask) == want) return 1; BS->Stall(20); } return 0; }
/* ask the codec something and wait for the answer; ~0 when there is none */
static u32 ask(u32 nid, u32 verb) {
    corb[crp = (crp + 1) % cn] = (u32)cad << 28 | nid << 20 | verb; __sync_synchronize(); w(1, 0x48, crp);
    for (int i = 0; i < 2000; i++) { if ((r(1, 0x58) & 255) != rrp) { rrp = (rrp + 1) % rn; __sync_synchronize(); u64 a = *(volatile u64 *)&rirb[rrp]; w(0, 0x5D, 5); if (a >> 36 & 1) continue; return (u32)a; } BS->Stall(10); }
    return ~0u;
}
static u32 par(u32 nid, u32 p) { return ask(nid, 0xF0000 | p); }
static u32 afg; static int npath, npins; static u32 pins[8], hp; static u8 seen[256], isdac[256];
static int conns(u32 nid, u8 *o, int max) {
    u32 l = par(nid, 14); int n = (int)(l & 127), k = 0; if (l == ~0u || l & 128) return 0;
    for (int i = 0; i < n; i += 4) { u32 v = ask(nid, 0xF0200 | (u32)i); if (v == ~0u) return k; for (int j = 0; j < 4 && i + j < n; j++) { u32 e = v >> j * 8 & 255; if (e & 128 && k) { for (u32 q = o[k - 1] + 1u; q <= (e & 127) && k < max; q++) o[k++] = (u8)q; } else if (k < max) o[k++] = (u8)(e & 127); } }
    return k;
}
static void amp(u32 nid, u32 cap, int out, int idx) {                          /* not muted, and exactly as loud as it comes in */
    if (!(cap >> (out ? 2 : 1) & 1)) return; u32 c = par(cap & 8 ? nid : afg, out ? 18 : 13); ask(nid, 0x30000 | (out ? 0xB000 : 0x7000) | (u32)(out ? 0 : idx) << 8 | (c & 127));
}
static int path(u32 nid, int depth) {                                          /* from a pin back to a converter */
    if (depth > 6 || nid > 127 || !nid || seen[nid]) return 0; seen[nid] = 1; u32 cap = par(nid, 9), type = cap >> 20 & 15; if (cap == ~0u) return 0;
    if (type == 0) { if (cap & 512) return 0; ask(nid, 0x70500); amp(nid, cap, 1, 0); ask(nid, 0x20011); ask(nid, 0x70610); if (!isdac[nid]) npath++; isdac[nid] = 1; return 1; }
    if (type != 2 && type != 3 && type != 4) return 0; u8 c[32]; int n = conns(nid, c, 32);
    for (int i = 0; i < n; i++) if (path(c[i], depth + 1)) { ask(nid, 0x70500); if (type != 2 && n > 1) ask(nid, 0x70100 | (u32)i); amp(nid, cap, 1, 0); if (type != 4) amp(nid, cap, 0, i); return 1; }
    return 0;
}
static void jack(void) { if (!hp || npins < 2) return; int in = 0; for (int i = 0; i < npins; i++) if (hp >> i & 1 && ask(pins[i], 0xF0900) >> 31 == 1) in = 1; for (int i = 0; i < npins; i++) if (!(hp >> i & 1)) ask(pins[i], 0x70700 | (in ? 0 : 0x40)); }      /* headphones in: the speakers are quiet */
static int codec(void) {
    u32 v = par(0, 4); if (v == ~0u) return 0; npath = npins = 0; hp = 0; memset(isdac, 0, sizeof isdac);
    for (u32 g = v >> 16 & 255, ge = g + (v & 255); g < ge; g++) {
        if ((par(g, 5) & 127) != 1) continue; afg = g; ask(g, 0x70500); BS->Stall(1000); u32 k = par(g, 4), a = k >> 16 & 255, b = a + (k & 255); if (k == ~0u) continue;
        for (u32 i = a; i < b && i < 128; i++) {
            u32 cap = par(i, 9), cf, pc; if (cap == ~0u || (cap >> 20 & 15) != 4) continue; cf = ask(i, 0xF1C00); pc = par(i, 12); u32 dev = cf >> 20 & 15; if (cf >> 30 == 1 || dev > 2 || !(pc & 16) || cap & 512 || npins == 8) continue;
            memset(seen, 0, sizeof seen); if (!path(i, 0)) continue; ask(i, 0x70700 | (dev == 2 ? 0xC0 : 0x40)); if (pc >> 16 & 1) ask(i, 0x70C02); if (dev == 2 && pc & 4) hp |= 1u << npins; pins[npins++] = i;
        }
    }
    return npath > 0;
}
static void fill(void) {
    u32 at = r(2, sd + 4) % RING, ahead = (wp - at + RING) % RING; if (ahead > RING / 2) { wp = (at + 1024) & (RING - 1) & ~3u; ahead = 1024; }      /* too late: start again just in front of it */
    while (ahead + 1024 <= LEAD) { u32 n = 1024; if (wp + n > RING) n = RING - wp; snd_mix((short *)(rbuf + wp), (int)n / 4); wp = (wp + n) % RING; ahead += n; }
    __sync_synchronize();
}
static void beat(EFI_EVENT e, void *x) { (void)e; (void)x; if (on) fill(); }
int snd_on(void) { return on; }
const char *snd_what(void) { return what; }
void snd_stop(void) { if (!on) return; on = 0; BS->SetTimer(ev, 0, 0); w(0, sd, 0); until(0, sd, 2, 0); w(2, 8, 0); }
void snd_tick(void) { static u32 last; if (on && ticks - last > 100) { last = ticks; jack(); } }
int snd_open(EFI_BOOT_SERVICES *bs) {
    static EFI_GUID gp = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}}; UINTN n = 0; EFI_HANDLE *h = 0; BS = bs; if (BS->LocateHandleBuffer(2, &gp, 0, &n, &h) || !h) return 0;
    for (UINTN i = 0; i < n && !on; i++) {
        void **p; u32 id = 0, cl = 0; if (BS->HandleProtocol(h[i], &gp, (void **)&p)) continue; Cfg cr = (Cfg)p[6], cw = (Cfg)p[7]; if (cr(p, 2, 0, 1, &id) || id == ~0u || cr(p, 2, 8, 1, &cl) || cl >> 16 != 0x0403) continue; io = p;
        u16 cmd = 0; cr(p, 1, 4, 1, &cmd); cmd |= 6; cw(p, 1, 4, 1, &cmd); if ((id & 0xFFFF) == 0x8086) { u8 t = 0; cr(p, 0, 0x44, 1, &t); t &= 0xF8; cw(p, 0, 0x44, 1, &t); }
        w(2, 8, 0); if (!until(2, 8, 1, 0)) continue; BS->Stall(200); w(2, 8, 1); if (!until(2, 8, 1, 1)) continue; BS->Stall(2000); u32 st = r(1, 14), cap = r(1, 0), iss = cap >> 8 & 15, oss = cap >> 12 & 15; if (!st || !oss) { fmt(what, sizeof what, "A sound card (%08x) that doesn't answer", id); continue; } w(1, 12, 0); w(2, 32, 0);
        if (!corb && (!(corb = (u32 *)dma(4096, &dcorb)) || !(rirb = (u64 *)dma(4096, &drirb)) || !(rbuf = dma(RING, &dring)))) break; u8 *bdl = dma(4096, &dbdl); if (!bdl) break;
        w(0, 0x4C, 0); w(0, 0x5C, 0); until(0, 0x4C, 2, 0); until(0, 0x5C, 2, 0); u32 cs = r(0, 0x4E) >> 4, rs = r(0, 0x5E) >> 4; cn = cs & 4 ? 256 : cs & 2 ? 16 : 2; rn = rs & 4 ? 256 : rs & 2 ? 16 : 2; w(0, 0x4E, cn == 256 ? 2 : cn == 16); w(0, 0x5E, rn == 256 ? 2 : rn == 16);
        w(2, 0x40, (u32)dcorb); w(2, 0x44, (u32)(dcorb >> 32)); w(2, 0x50, (u32)drirb); w(2, 0x54, (u32)(drirb >> 32)); w(1, 0x48, 0); w(1, 0x4A, 0x8000); until(1, 0x4A, 0x8000, 0x8000); w(1, 0x4A, 0); until(1, 0x4A, 0x8000, 0); w(1, 0x58, 0x8000); w(1, 0x5A, 1); crp = rrp = 0; w(0, 0x5D, 5); w(0, 0x5C, 3); w(0, 0x4C, 2); BS->Stall(100);
        int ok = 0; for (cad = 0; cad < 15 && !ok; cad++) if (st >> cad & 1 && codec()) { ok = 1; break; } if (!ok) { fmt(what, sizeof what, "A sound card (%08x) without a speaker that Tandem can reach", id); continue; }
        sd = 0x80 + iss * 0x20; w(0, sd, 0); until(0, sd, 2, 0); w(0, sd, 1); until(0, sd, 1, 1); w(0, sd, 0); until(0, sd, 1, 0);
        for (u32 k = 0; k < 4; k++) { u64 a = dring + k * (RING / 4); u32 e[4] = {(u32)a, (u32)(a >> 32), RING / 4, 0}; memcpy(bdl + k * 16, e, 16); } __sync_synchronize();
        w(2, sd + 0x18, (u32)dbdl); w(2, sd + 0x1C, (u32)(dbdl >> 32)); w(2, sd + 8, RING); w(1, sd + 12, 3); w(1, sd + 18, 0x0011); w(0, sd + 2, 0x10); w(0, sd + 3, 0x1C); wp = 1024; w(0, sd, 2);
        if (BS->CreateEvent(EVT_TIMER | 0x200, 8, (void *)beat, 0, &ev) || BS->SetTimer(ev, TimerPeriodic, 150000)) { w(0, sd, 0); break; }
        on = 1; fmt(what, sizeof what, "Intel HD Audio, codec %08x, %d way%s out", par(0, 0), npins, npins == 1 ? "" : "s"); klog("sound: %s", what);
    }
    BS->FreePool(h); return on;
}
