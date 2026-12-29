/* Tandem OS - the network card of virtual machines (virtio 1.x, "modern"), for firmware that has no driver for it, like Apple's on Macs with Apple silicon.
 * Two rings in memory: one with empty frames for the card to fill, one with frames to send. Written from the OASIS virtio specification. */
#include "../os.h"
#include "../../ccl/efi.h"
#define N 64
#define FB 2048
typedef struct { u64 a; u32 len; u16 flags, next; } Desc;
typedef struct { u16 flags, idx, ring[N], ev; } Avail;
typedef struct { u16 flags, idx; struct { u32 id, len; } ring[N]; u16 ev; } Used;
typedef struct { Desc d[N]; Avail a; u8 pad[4096 - sizeof(Desc) * N - sizeof(Avail)]; Used u; } Ring;
_Static_assert(sizeof(Desc) == 16 && __builtin_offsetof(Ring, u) == 4096, "ring layout");
static void **io; static Ring *q[2]; static u64 qd[2], fd; static u8 *fr; static u16 seen[2], tail[2]; static u32 noff[2], busy[2]; static struct { int bar; u32 off; } cc, nc, dc; static int on; const char *vnet_why = "";
typedef EFI_STATUS (*Mem)(void *, u32 width, u8 bar, u64 off, UINTN n, void *); typedef EFI_STATUS (*Cfg)(void *, u32 width, u32 off, UINTN n, void *);
static u32 rd(int w, u32 o) { u32 v = 0; ((Mem)io[2])(io, (u32)w, (u8)cc.bar, cc.off + o, 1, &v); return v; }
static void wr(int w, u32 o, u32 v) { ((Mem)io[3])(io, (u32)w, (u8)cc.bar, cc.off + o, 1, &v); }
static u8 *dma(u32 size, u64 *dev) { void *p = 0, *map = 0; UINTN n = size; if (((EFI_STATUS (*)(void *, u32, u32, UINTN, void **, u64))io[11])(io, 0, EfiBootServicesData, (size + 4095) >> 12, &p, 0) || !p) return 0; memset(p, 0, size); if (((EFI_STATUS (*)(void *, u32, void *, UINTN *, u64 *, void **))io[9])(io, 2, p, &n, dev, &map) || n < size) return 0; return p; }
static void ring_bell(int i) { __sync_synchronize(); u16 v = (u16)i; ((Mem)io[3])(io, 1, (u8)nc.bar, nc.off + noff[i], 1, &v); }
static void give(int i, int k) { q[i]->a.ring[tail[i] % N] = (u16)k; __sync_synchronize(); q[i]->a.idx = ++tail[i]; }

int vnet_open(EFI_BOOT_SERVICES *BS, u8 mac[6]) {                              /* 1: there is one, and it works */
    static EFI_GUID gp = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}}; UINTN n = 0; EFI_HANDLE *h = 0; if (on) { for (int i = 0; i < 6; i++) ((Mem)io[2])(io, 0, (u8)dc.bar, dc.off + (u32)i, 1, mac + i); return 1; }
    static char w[120]; vnet_why = w; if (BS->LocateHandleBuffer(2, &gp, 0, &n, &h) || !h) { scpy(w, "no PCI access", sizeof w); return 0; } fmt(w, sizeof w, "%u PCI:", (u32)n);
    for (UINTN i = 0; i < n; i++) {
        void **p; u32 id = 0; if (BS->HandleProtocol(h[i], &gp, (void **)&p)) continue; Cfg cr = (Cfg)p[6], cw = (Cfg)p[7]; EFI_STATUS e = cr(p, 2, 0, 1, &id); { char t[14]; fmt(t, sizeof t, " %08x", id); if (slen(w) < 105) scpy(w + slen(w), t, 14); } if (e || (id != 0x10411AF4 && id != 0x10001AF4)) continue; io = p;
        u16 cmd = 0; cr(p, 1, 4, 1, &cmd); cmd |= 6; cw(p, 1, 4, 1, &cmd); u8 at = 0; cr(p, 0, 0x34, 1, &at); u32 mul = 0; cc.bar = nc.bar = dc.bar = -1;
        for (int g = 0; at && g < 40; g++) { u8 c[20]; for (int k = 0; k < 20; k++) cr(p, 0, at + (u32)k, 1, c + k); if (c[0] == 9 && c[4] < 6) { u32 o = c[8] | c[9] << 8 | c[10] << 16 | (u32)c[11] << 24; if (c[3] == 1 && cc.bar < 0) { cc.bar = c[4]; cc.off = o; } if (c[3] == 2 && nc.bar < 0) { nc.bar = c[4]; nc.off = o; mul = c[16] | c[17] << 8 | c[18] << 16 | (u32)c[19] << 24; } if (c[3] == 4 && dc.bar < 0) { dc.bar = c[4]; dc.off = o; } } at = c[1]; }
        if (cc.bar < 0 || nc.bar < 0 || dc.bar < 0) { fmt(w, sizeof w, "the card has no virtio 1 parts (%d %d %d, list at %x)", cc.bar, nc.bar, dc.bar, at); continue; }
        /* say what we can do, until the card agrees: Apple's wants to hear about more than we need */
        static const u32 want[] = {1u << 5 | 1u << 16, 1u << 5 | 1u << 16 | 1u << 3, 1u << 5 | 1u << 16 | 1u << 28, 1u << 5 | 1u << 16 | 1u << 3 | 1u << 28, 1u << 5 | 1u << 16 | 1u << 3 | 1u << 28 | 1, 1u << 5 | 1u << 16 | 1u << 3 | 1u << 28 | 3, 1u << 5 | 1u << 16 | 1u << 3 | 1u << 28 | 3 | 1u << 11 | 1u << 12, 0}; int ok = 0; u32 o0 = 0, o1 = 0, st = 0;
        for (int t = 0; t < 16 && !ok; t++) {
            wr(0, 20, 0); for (int k = 0; k < 100 && rd(0, 20); k++) BS->Stall(1000); wr(0, 20, 1); wr(0, 20, 3); wr(2, 0, 0); o0 = rd(2, 4); wr(2, 0, 1); o1 = rd(2, 4); if (!(o1 & 1)) break;
            wr(2, 8, 0); wr(2, 12, o0 & want[t & 7]); wr(2, 8, 1); wr(2, 12, t < 8 ? 1 | (o1 & 2) : o1 & 3); wr(0, 20, 11); for (int k = 0; k < 20 && !((st = rd(0, 20)) & 8); k++) BS->Stall(500); if (st & 8) ok = t + 1;
        }
        if (!ok) { fmt(w, sizeof w, "the card doesn't agree: it offers %x %x, status %x", o0, o1, st); wr(0, 20, 128); continue; } klog("net: the card offers %x %x and took choice %d", o0, o1, ok);
        if (!(fr = dma(2 * N * FB, &fd))) return -1; int bad = 0;
        for (int k = 0; k < 2; k++) {
            wr(1, 22, (u32)k); u32 sz = rd(1, 24); if (sz < N || !(q[k] = (Ring *)dma(sizeof(Ring), &qd[k]))) { bad = 1; fmt(w, sizeof w, "ring %d has only %u places", k, sz); break; } wr(1, 24, N); wr(1, 26, 0xFFFF);
            u64 a[3] = {qd[k], qd[k] + __builtin_offsetof(Ring, a), qd[k] + __builtin_offsetof(Ring, u)}; for (u32 j = 0; j < 3; j++) { wr(2, 32 + 8 * j, (u32)a[j]); wr(2, 36 + 8 * j, (u32)(a[j] >> 32)); } noff[k] = rd(1, 30) * mul; q[k]->a.flags = 1; seen[k] = tail[k] = 0;
            for (int j = 0; j < N; j++) { q[k]->d[j].a = fd + (u64)(k * N + j) * FB; q[k]->d[j].len = FB; q[k]->d[j].flags = k ? 0 : 2; if (!k) give(0, j); } wr(1, 28, 1);
        }
        if (bad) { wr(0, 20, 128); return -1; } wr(0, 20, 15); ring_bell(0); on = 1; busy[0] = busy[1] = 0;
        for (int k = 0; k < 6; k++) ((Mem)io[2])(io, 0, (u8)dc.bar, dc.off + (u32)k, 1, mac + k); klog("net: a virtual machine's card, with Tandem's own driver"); BS->FreePool(h); return 1;
    }
    BS->FreePool(h); return 0;
}
int vnet_on(void) { return on; }
int vnet_send(const void *f, int n) {                                          /* 0, or -1: no room just now */
    while (seen[1] != *(volatile u16 *)&q[1]->u.idx) { __sync_synchronize(); u32 id = q[1]->u.ring[seen[1]++ % N].id; if (id < N) busy[id / 32] &= ~(1u << id % 32); }
    if (n > FB - 12) return -1; int k = 0; while (k < N && busy[k / 32] >> (k % 32) & 1) k++; if (k == N) return -1; u8 *b = fr + (N + k) * FB; memset(b, 0, 12); memcpy(b + 12, f, (size_t)n); q[1]->d[k].len = (u32)n + 12; busy[k / 32] |= 1u << k % 32; give(1, k); ring_bell(1); return 0;
}
int vnet_recv(void *f, int max) {
    if (seen[0] == *(volatile u16 *)&q[0]->u.idx) return 0; __sync_synchronize(); u32 id = q[0]->u.ring[seen[0] % N].id, l = q[0]->u.ring[seen[0] % N].len; seen[0]++; if (id >= N) return 0;
    int n = l > 12 && l <= FB ? (int)l - 12 : 0; if (n > max) n = 0; if (n) memcpy(f, fr + id * FB + 12, (size_t)n); q[0]->d[id].len = FB; give(0, (int)id); if (!(seen[0] & 15)) ring_bell(0); return n;
}
