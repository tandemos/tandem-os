/* Tandem OS - the real Touch Bar of T2 Macs. It is two USB devices inside the T2 chip: 05ac:8302, a small screen that also reports
 * touches, and 05ac:8102, its light. Apple's firmware has a driver for the T2's pretend USB controller but only gives power to the
 * keyboard's port, so we switch the others on and talk to the devices through that driver.
 * What the screen expects (message layout, numbers) was learned from how Linux talks to it; the code is our own. */
#ifdef TB_TEST                            /* tools/touchbarsim.c: the same code against a pretend T2 */
#include "tbtest.h"
#else
#include "../os.h"
#include "../../ccl/efi.h"
static EFI_BOOT_SERVICES *BS;
static void ms(u32 n) { BS->Stall((UINTN)n * 1000); }
void tbhw_init(EFI_SYSTEM_TABLE *st) { BS = st->BootServices; }
struct Hc;
static struct Hc *find_t2(void) {                                            /* the USB controller the firmware made for PCI 106b:1801 */
    static EFI_GUID g2 = {0x3e745226, 0x9818, 0x45b6, {0xa2, 0xac, 0xd7, 0xcd, 0x0e, 0x8b, 0xa2, 0xbc}}, gp = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}};
    UINTN n = 0; EFI_HANDLE *h = 0; struct Hc *r = 0;
    if (BS->LocateHandleBuffer(2, &g2, 0, &n, &h) || !h) return 0;
    for (UINTN i = 0; i < n && !r; i++) {
        void **io_; u32 id = 0;
        if (!BS->HandleProtocol(h[i], &gp, (void **)&io_) && !((EFI_STATUS (*)(void *, u32, u32, UINTN, void *))io_[6])(io_, 2, 0, 1, &id) && id == 0x1801106b) BS->HandleProtocol(h[i], &g2, (void **)&r);
    }
    BS->FreePool(h);
    return r;
}
static void us(u32 n) { BS->Stall(n); }
static u64 nanos(void) { return plat_ns() + 1; }
#define fence() __sync_synchronize()
static volatile u8 *rmb, *rdm;            /* the T2's mailbox and doorbell registers */
static void **tio; static EFI_HANDLE t2h;
static u32 mbr(u32 a) { return *(volatile u32 *)(rmb + a); }
static void mbw(u32 a, u32 v) { *(volatile u32 *)(rmb + a) = v; }
static void dmw(u32 a, u32 v) { *(volatile u32 *)(rdm + a) = v; }
static int regs_ok(void) { return rmb != 0; }
static u32 t2cfg(u32 a) { u32 v = 0; ((EFI_STATUS (*)(void *, u32, u32, UINTN, void *))tio[6])(tio, 2, a, 1, &v); return v; }
static int t2take(Sb *o) {                                                   /* Apple's driver has to let go; then find the registers */
    static EFI_GUID gp = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}};
    UINTN n = 0; EFI_HANDLE *h = 0; t2h = 0;
    if (BS->LocateHandleBuffer(2, &gp, 0, &n, &h) || !h) return 0;
    for (UINTN i = 0; i < n && !t2h; i++) { if (BS->HandleProtocol(h[i], &gp, (void **)&tio)) continue; if (t2cfg(0) == 0x1801106b) t2h = h[i]; }
    BS->FreePool(h);
    if (!t2h) { sb_add(o, "There's no T2 chip here.\n"); return 0; }
    EFI_STATUS e = BS->DisconnectController(t2h, 0, 0);
    ms(300);
    sb_fmt(o, "  Apple's driver let go (%x)\n", (u32)e);
    if (((EFI_STATUS (*)(void *, u32, u64, u64 *))tio[15])(tio, 2, 0x600, 0)) sb_add(o, "  (bus master not granted)\n");
    u32 c = t2cfg(4) | 6; ((EFI_STATUS (*)(void *, u32, u32, UINTN, void *))tio[7])(tio, 2, 4, 1, &c);
    rdm = (volatile u8 *)(uptr)((t2cfg(0x18) & ~15u) | (u64)t2cfg(0x1C) << 32); rmb = (volatile u8 *)(uptr)((t2cfg(0x20) & ~15u) | (u64)t2cfg(0x24) << 32);
    sb_fmt(o, "  registers %x %x, first word %x\n", (u32)(uptr)rdm, (u32)(uptr)rmb, rmb ? mbr(0x108) : 0);
    return rdm && rmb;
}
static void t2give(void) { if (t2h) BS->ConnectController(t2h, 0, 0, 1); }
static u8 *t2mem(u32 size, u64 *dev) {                                       /* memory the T2 may reach, also through the IOMMU */
    void *p = 0, *map = 0; UINTN n = size;
    if (((EFI_STATUS (*)(void *, u32, u32, UINTN, void **, u64))tio[11])(tio, 0, EfiBootServicesData, size >> 12, &p, 0) || !p) return 0;
    if (((EFI_STATUS (*)(void *, u32, void *, UINTN *, u64 *, void **))tio[9])(tio, 2, p, &n, dev, &map) || n < size) return 0;
    return p;
}
static u8 *tb_mem(u32 n) { u64 a = 0xFFFFFFFF; return BS->AllocatePages(AllocateMaxAddress, EfiBootServicesData, n >> 12, &a) ? 0 : (u8 *)(uptr)a; }
#endif
typedef struct Hc {
    EFI_STATUS (*Capability)(struct Hc *, u8 *speed, u8 *ports, u8 *is64);
    void *Reset, *GetState, *SetState;
    EFI_STATUS (*Control)(struct Hc *, u8 addr, u8 speed, UINTN max, EFI_USB_REQ *, u32 dir, void *data, UINTN *len, UINTN ms, void *tt, u32 *res);
    EFI_STATUS (*Bulk)(struct Hc *, u8 addr, u8 ep, u8 speed, UINTN max, u8 nbuf, void **data, UINTN *len, u8 *toggle, UINTN ms, void *tt, u32 *res);
    EFI_STATUS (*AsyncInt)(struct Hc *, u8 addr, u8 ep, u8 speed, UINTN max, u8 on, u8 *toggle, UINTN every, UINTN len, void *tt, EFI_USB_ASYNC_CB, void *ctx);
    void *SyncInt, *Iso, *AsyncIso;
    EFI_STATUS (*PortStatus)(struct Hc *, u8 port, u16 st[2]);
    EFI_STATUS (*PortSet)(struct Hc *, u8 port, u32 feature);
    EFI_STATUS (*PortClear)(struct Hc *, u8 port, u32 feature);
} Hc;
enum { P_RESET = 4, P_POWER = 8, C_CONN = 16, C_RESET = 20 };
typedef struct { u8 addr, in, out, tin, tout, hid, hidif; u16 pid, inmax, outmax, hidmax; } Dev;
static Hc *hc;
static Dev bar, light;
static int live, tw, th;                  /* the screen works; its size, lying down: 2008 x 60 */
static u8 *io;                            /* a buffer the T2 can reach */
#define IOSZ (256u << 10)
static u32 msgid;
static struct { int type, rid, bit, size, max, len; } fx, ft;      /* where X and "finger down" are in a touch report */
static volatile int txv, tdown, tnew; static u8 raw[64]; static volatile int rawn;
static u32 seen[TBW / 125 + 1];

static u32 le(const u8 *p, int n) { u32 v = 0; while (n--) v = v << 8 | p[n]; return v; }
static void pu(u8 *p, u64 v, int n) { for (; n--; v >>= 8) *p++ = (u8)v; }
static EFI_STATUS ctl(int addr, int type, int req, int val, int idx, void *b, u32 n) {
    EFI_USB_REQ r = {(u8)type, (u8)req, (u16)val, (u16)idx, (u16)n};
    UINTN l = n; u32 res = 0;
    return hc->Control(hc, (u8)addr, 2, 64, &r, !n ? EfiUsbNoData : type & 0x80 ? EfiUsbDataIn : EfiUsbDataOut, n ? b : 0, &l, 1000, 0, &res);
}
/* a field in a HID report descriptor: its place in the report. usage = page << 16 | id */
static int field(const u8 *d, int n, u32 usage, void *out) {
    struct { int type, rid, bit, size, max, len; } *f = out;
    u32 page = 0, size = 0, count = 0, id = 0, us[24], umin = 0, umax = 0; int nus = 0, max = 0, hit = 0; static u16 pos[3][256];
    memset(pos, 0, sizeof pos);
    for (int i = 0; i < n;) {
        u8 t = d[i++]; int l = (t & 3) == 3 ? 4 : t & 3;
        if (i + l > n) break;
        u32 v = le(d + i, l); i += l;
        switch (t & 0xFC) {
        case 0x04: page = v; break;
        case 0x24: max = (int)v; break;
        case 0x74: size = v; break;
        case 0x94: count = v; break;
        case 0x84: id = v & 255; break;
        case 0x08: if (nus < 24) us[nus++] = l == 4 ? v : page << 16 | v; break;
        case 0x18: umin = l == 4 ? v : page << 16 | v; break;
        case 0x28: umax = l == 4 ? v : page << 16 | v; break;
        case 0x80: case 0x90: case 0xB0: {
            int ty = (t & 0xFC) == 0x80 ? 0 : (t & 0xFC) == 0x90 ? 1 : 2;
            if (size > 32 || count > 4096) return 0;
            for (u32 k = 0; k < count && !hit; k++) {
                u32 u = nus ? us[(int)k < nus ? (int)k : nus - 1] : umin + k <= umax ? umin + k : 0;
                if (u == usage && !(v & 1)) { hit = 1; f->type = ty + 1; f->rid = (int)id; f->bit = pos[ty][id] + (int)(k * size); f->size = (int)size; f->max = max; }
            }
            pos[ty][id] = (u16)(pos[ty][id] + count * size);
        }   /* fall through: the usages are used up */
        case 0xA0: case 0xC0: nus = 0; umin = umax = 0; break;
        }
    }
    if (hit) f->len = (pos[f->type - 1][f->rid] + 7) / 8;
    return hit;
}
static void setbits(u8 *b, int bit, int size, u32 v) { for (int i = 0; i < size; i++) if (v >> i & 1) b[(bit + i) / 8] |= (u8)(1 << (bit + i) % 8); }
static int getbits(const u8 *b, int n, int bit, int size) { u32 v = 0; for (int i = 0; i < size && (bit + i) / 8 < n; i++) v |= (u32)(b[(bit + i) / 8] >> (bit + i) % 8 & 1) << i; return (int)v; }

#include "bce.c"

/* ---------------------------------------------------------------- waking */
static int who(int addr, u16 *vid, u16 *pid, int *nconf) {
    memset(io, 0, 18);
    if (ctl(addr, 0x80, 6, 0x100, 0, io, 18) || io[1] != 1) return 0;
    *vid = (u16)le(io + 8, 2); *pid = (u16)le(io + 10, 2); *nconf = io[17];
    return 1;
}
static int config(Sb *o, Dev *d, int cls) {                                  /* choose the configuration that has an interface of this class; note its endpoints */
    int best = 0;
    for (int c = 0; c < 4 && !best; c++) {
        memset(io, 0, 1024);
        if (ctl(d->addr, 0x80, 6, 0x200 + c, 0, io, 9) || io[1] != 2) break;
        int n = (int)le(io + 2, 2), cur = 0, curif = 0; if (n > 1024) n = 1024;
        if (ctl(d->addr, 0x80, 6, 0x200 + c, 0, io, (u32)n)) break;
        sb_fmt(o, "  %04x config %d:", d->pid, io[5]); d->in = d->out = d->hid = 0;
        for (int i = 0; i + 1 < n && io[i] >= 2; i += io[i]) {
            const u8 *p = io + i;
            if (p[1] == 4) { cur = p[5]; curif = p[2]; sb_fmt(o, " [if %d class %x.%x.%x]", curif, cur, p[6], p[7]); if (cur == cls) best = io[5]; }
            if (p[1] != 5) continue;
            sb_fmt(o, " ep %x/%d", p[2], p[3] & 3);
            u16 mx = (u16)(le(p + 4, 2) & 0x7FF);
            if ((p[3] & 3) == 2 && cur == cls) { if (p[2] & 0x80) { d->in = p[2]; d->inmax = mx; } else { d->out = p[2]; d->outmax = mx; } }
            if ((p[3] & 3) == 3 && cur == 3 && p[2] & 0x80 && !d->hid) { d->hid = p[2]; d->hidmax = mx; d->hidif = (u8)curif; }
        }
        sb_add(o, "\n");
    }
    if (!best) return 0;
    ctl(d->addr, 0, 9, 0, 0, 0, 0); ms(20);
    EFI_STATUS e = ctl(d->addr, 0, 9, best, 0, 0, 0); ms(50);
    d->tin = d->tout = 0;
    sb_fmt(o, "  %04x uses config %d (%x)\n", d->pid, best, (u32)e);
    return !e;
}
static int report(Dev *d, int inf) {                                         /* the report descriptor, at io; its length */
    memset(io, 0, 2048);
    if (ctl(d->addr, 0x81, 6, 0x2200, inf, io, 2048) && !io[0]) return 0;
    int n = 2048; while (n && !io[n - 1]) n--;
    return n;
}
static void glow(Sb *o, int level) {                                         /* 1 full, 3 dim, 4 off */
    struct { int type, rid, bit, size, max, len; } a, b; u8 r[64] = {0};
    if (!light.addr) return;
    int n = report(&light, 0);
    if (!field(io, n, 0xFF120020, &a) || !field(io, n, 0xFF120021, &b) || a.type != b.type || a.rid != b.rid || a.len > 60) { sb_fmt(o, "  light: no brightness field in %d bytes\n", n); return; }
    int w = a.rid != 0; r[0] = (u8)a.rid;
    setbits(r + w, a.bit, a.size, 1); setbits(r + w, b.bit, b.size, (u32)level);
    memcpy(io, r, 64);
    EFI_STATUS e = ctl(light.addr, 0x21, 9, a.type << 8 | a.rid, 0, io, (u32)(a.len + w));
    sb_fmt(o, "  light: set to %d (%x)\n", level, (u32)e);
}

/* ---------------------------------------------------------------- the screen */
static EFI_STATUS bulk(int in, u32 *n, u32 wait) {
    void *b[10] = {io}; UINTN l = *n; u32 res = 0;
    EFI_STATUS e = hc->Bulk(hc, bar.addr, in ? bar.in : bar.out, 2, in ? bar.inmax : bar.outmax, 1, b, &l, in ? &bar.tin : &bar.tout, wait, 0, &res);
    *n = (u32)l;
    return e;
}
#define TAG(a, b, c, d) ((u32)(a) << 24 | (b) << 16 | (c) << 8 | (d))
static EFI_STATUS say(u32 tag) {
    memset(io, 0, 32); pu(io, 2, 2); pu(io + 2, 0x1512, 2); pu(io + 12, 16, 4); pu(io + 16, tag, 4); pu(io + 28, 16, 4);
    u32 n = 32; return bulk(0, &n, 1000);
}
static int hear(u32 tag) {                                                   /* its answer, at io; "ready" may come first */
    for (int i = 0; i < 3; i++) { u32 n = 512; memset(io, 0, 80); if (bulk(1, &n, 1000) || n < 20) return 0; if (le(io + 16, 4) == tag) return (int)n; if (le(io + 16, 4) != TAG('R', 'E', 'D', 'Y')) return 0; }
    return 0;
}
/* part of the bar, x and w in half pixels, from a 1004x30 picture */
static int push(const u32 *pic, int x, int w) {
    u32 px = (u32)w * 2 * (u32)th * 3, tot = (48 + 12 + px + 80 + 15) & ~15u;
    if (tot > IOSZ) return 0;
    memset(io, 0, 60);
    msgid++;
    pu(io, 2, 2); pu(io + 2, 0x12, 2); pu(io + 4, 9, 4); pu(io + 12, tot - 16, 4); pu(io + 16, 1, 2); io[18] = (u8)msgid;
    u8 *f = io + 48;
    pu(f, 0, 2); pu(f + 2, (u32)(tw - (x + w) * 2), 2); pu(f + 4, (u32)th, 2); pu(f + 6, (u32)w * 2, 2); pu(f + 8, px, 4);
    u8 *d = f + 12;
    for (int r = 0; r < th; r++) { const u32 *s = pic + (r * TBH / th) * TBW + x; for (int c = 0; c < w * 2; c++) { u32 v = s[c / 2]; *d++ = (u8)(v >> 16); *d++ = (u8)(v >> 8); *d++ = (u8)v; } }
    memset(d, 0, tot - 60 - px);
    pu(d + 12, 0xFFFE, 4); pu(d + 28, 0x80001, 4); pu(d + 32, msgid, 8); pu(d + 52, 0x80002, 4); pu(d + 76, 0xFFFF, 4);
    u32 n = tot;
    return !bulk(0, &n, 1000) && n == tot && hear(TAG('U', 'D', 'C', 'L')) >= 40 && le(io + 32, 4) == msgid;
}
static EFI_STATUS touched(void *data, UINTN len, void *ctx, u32 status) {    /* runs at interrupt time: only takes notes */
    (void)ctx;
    const u8 *d = data; int n = (int)len;
    if (status || !d || !n) return 0;
    if (!rawn) { int k = n > 64 ? 64 : n; memcpy(raw, d, (size_t)k); rawn = k; }
    int w = ft.rid != 0;
    if (w && d[0] != ft.rid) return 0;
    int on = getbits(d + w, n - w, ft.bit, ft.size);
    if (on) txv = getbits(d + w, n - w, fx.bit, fx.size);
    if (on && !tdown) tnew = 1;
    tdown = on;
    return 0;
}
static void refresh(int all) {                                               /* draw what changed, in 8 pieces */
    static u32 pic[TBW * TBH]; GfxTarget sv; int pc = (TBW + 7) / 8;
    gfx_target(&sv, pic, TBW, TBH); tb_draw(0, 0); gfx_target_restore(&sv);
    for (int i = 0; i < 8 && live; i++) {
        int x = i * pc, w = x + pc > TBW ? TBW - x : pc; u32 h = 2166136261u;
        if ((x + w) * 2 > tw) w = tw / 2 - x;
        if (w <= 0) break;
        for (int y = 0; y < TBH; y++) for (int c = 0; c < w; c++) h = (h ^ pic[y * TBW + x + c]) * 16777619u;
        if (!all && h == seen[i]) continue;
        if (!push(pic, x, w)) { live = 0; klog("touch bar: it stopped answering"); return; }
        seen[i] = h;
    }
}
static int display(Sb *o) {
    if (!config(o, &bar, 0x10) || !bar.in || !bar.out) { sb_add(o, "  no screen configuration\n"); return 0; }
    EFI_STATUS e = say(TAG('R', 'E', 'D', 'Y')), f = say(TAG('G', 'I', 'N', 'F'));
    int n = hear(TAG('G', 'I', 'N', 'F'));
    sb_fmt(o, "  hello (%x) (%x), answer %d bytes\n", (u32)e, (u32)f, n);
    if (n < 45) return 0;
    tw = (int)le(io + 36, 4); th = (int)le(io + 32, 4);
    sb_fmt(o, "  screen %d x %d, %d bits\n", tw, th, io[40]);
    if (io[40] != 24 || tw < 1000 || tw > 3000 || th < 20 || th > 120) return 0;
    say(TAG('C', 'L', 'R', 'D'));
    live = 1; refresh(1);
    sb_add(o, live ? "  THE PICTURE IS ON THE TOUCH BAR\n" : "  it refused the picture\n");
    if (live && bar.hid) {
        int l = report(&bar, bar.hidif);
        if (field(io, l, 0x00010030, &fx) && field(io, l, 0x000D0042, &ft) && fx.rid == ft.rid) {
            static u8 tog; tog = 0;
            e = hc->AsyncInt(hc, bar.addr, bar.hid, 2, bar.hidmax, 1, &tog, 10, bar.hidmax, 0, touched, 0);
            sb_fmt(o, "  touches: X up to %d (%x)\n", fx.max, (u32)e);
        } else sb_fmt(o, "  touches: not understood (%d bytes)\n", l);
    }
    return live;
}
static int kbd;
static void wake(void *x) {
    Sb *o = x; static const u8 order[] = {5, 4, 6, 7, 8, 3, 9, 10, 1, 2, 0};  /* the keyboard first; the camera is on one of the last */
    if (live) { sb_add(o, "It's already on.\n"); return; }
    if (!io && !(io = tb_mem(IOSZ))) { sb_add(o, "No memory.\n"); return; }
    if (!t2on) {
        kbd = 0; bar.addr = light.addr = 0;
        fresh_ = 0; int ok = t2start(o);
        if (!ok && nq > 1) { sb_add(o, "  T2: once more, after it has forgotten the old queues\n"); fresh_ = 1; ok = t2start(o); fresh_ = 0; }
        if (!ok) return;
        plat_ptr_reset();                                                    /* Apple's trackpad driver is gone */
        hc = &t2hc;
        for (int i = 0; i < (int)sizeof order && !(kbd && bar.addr && light.addr); i++) {
            int p = order[i], a, n; u16 v, q;
            if (!(t2ports >> p & 1) || !(a = t2device(o, p))) continue;
            if (!who(a, &v, &q, &n)) { sb_fmt(o, "  port %d: SOMETHING IS THERE, but it doesn't say what\n", p); continue; }
            sb_fmt(o, "  port %d: %04x:%04x%s\n", p, v, q, q == 0x8302 ? "  <- THE TOUCH BAR!" : q == 0x8102 ? "  <- its light" : "");
            if (v != 0x05ac) continue;
            if (q == 0x8302) { bar.addr = (u8)a; bar.pid = q; } else if (q == 0x8102) { light.addr = (u8)a; light.pid = q; } else if (!kbd) kbd = t2input(o, a);
        }
    }
    if (!bar.addr) { sb_add(o, "No Touch Bar on any port.\n"); return; }
    if (light.addr) { config(o, &light, 3); glow(o, 1); } else sb_add(o, "  (its light wasn't found)\n");
    display(o);
}
static void giveback(void *x) { (void)x; t2stop(); }
static u32 backat;                         /* when it was given back: if nobody can type or point then, the computer starts again by itself */
#define LOCKED 3000                        /* 30 seconds */
static u32 tookat;                         /* when we took the T2; 0 once keyboard and trackpad have both proved themselves */
#define PROVE 2000                         /* 20 seconds */
void tb_wake(Sb *o) { plat_watchdog(90); int was = t2on; heard = was ? heard : 0; if (!guard("Touch Bar", wake, o)) { live = 0; sb_add(o, "(something crashed here)\n"); }
    if (!live && regs_ok() && !(t2on && kbd)) { int ok = guard("Touch Bar", giveback, 0); t2on = 0; backat = ticks | 1; sb_fmt(o, "The T2 is back with Apple's driver%s, so the keyboard and trackpad should work again.\nPress a key now! If nothing answers in 30 seconds, this computer starts again by itself.\n", ok ? "" : " (not cleanly)"); }
    if (t2on && !was) { tookat = ticks | 1; sb_add(o, "NOW PRESS A KEY AND MOVE ON THE TRACKPAD. If either doesn't answer in 20 seconds, Apple's driver comes back.\n"); }
    if (rawn) { sb_add(o, "first touch:"); for (int i = 0; i < rawn; i++) sb_fmt(o, " %02x", raw[i]); sb_add(o, "\n"); }     if (!backat && !tookat) plat_watchdog(0); }
static void tick(void *x) { (void)x; if (live) refresh(0); }
static void poll(void *x) { (void)x; t2poll(); }
void tb_tick(void) {                                                         /* from the main loop */
    static u32 last;
    static u32 fed; if (backat || tookat) { if (!fed || ticks - fed > 100) { fed = ticks | 1; plat_watchdog(60); } } else if (fed) { fed = 0; plat_watchdog(0); }       /* should Tandem itself hang on the T2, the firmware starts the computer again */
    if (backat) {
        static int said; u32 gone = ticks - backat;
        if (person_since(gone)) { backat = 0; said = 0; toast("You're back", "The keyboard and trackpad answer"); }
        else if (gone > LOCKED) { backat = 0; klog("t2: nobody can type or point: starting again"); reboot(); }
        else if (gone / 1000 != (u32)said) { said = (int)(gone / 1000); char b[70]; fmt(b, sizeof b, "Starting again in %u seconds, unless you press a key", (LOCKED - gone) / 100); toast("Are you there?", b); }
    }
    if (t2on) { if (!guard("T2", poll, 0)) { live = 0; guard("T2", giveback, 0); t2on = 0; backat = ticks | 1; return; } t2repeat(); }
    if (t2on && tookat) {
        if (heard == 3) { tookat = 0; toast("Keyboard and trackpad work", "Tandem's own T2 driver keeps them"); }
        else if (ticks - tookat > PROVE) { live = 0; tookat = 0; klog("t2: %s, giving it back", heard == 1 ? "no trackpad" : heard ? "no keyboard" : "no keyboard and no trackpad"); guard("T2", giveback, 0); t2on = 0; backat = ticks | 1; toast("Apple's keyboard driver is back", heard == 1 ? "The trackpad didn't answer ours" : heard ? "The keyboard didn't answer ours" : "Nothing answered ours"); return; }
    }
    if (!live) return;
    if (tnew) { tnew = 0; if (fx.max > 0) tb_press((int)((long long)txv * TBW / (fx.max + 1))); }
    if (ticks - last < 8) return;
    last = ticks;
    if (!guard("Touch Bar", tick, 0)) live = 0;
}
void tb_sleep(void) {                                                        /* before another kernel takes over, or the computer turns off */
    live = 0;
    if (t2on) { guard("T2", giveback, 0); t2on = 0; } else plat_ptr_reset();
}
