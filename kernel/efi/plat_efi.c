/* Tandem OS - UEFI-hosted platform (x86_64 and ARM64).
 * Runs the TK kernel as a UEFI application that keeps boot services: the firmware's own
 * drivers give us the display (GOP), USB keyboard and pointer, timer, clock and serial port.
 * That makes Tandem boot on ordinary PCs, Intel Macs, ARM UEFI machines and Apple silicon
 * Macs under m1n1 + U-Boot, none of which have PS/2 or a legacy PIT/PIC to drive directly.
 *
 * Agent channel: the firmware feeds the serial port into the keyboard (ConIn), so agent
 * command lines are framed as 0x1D (Ctrl-]) ... CR and routed to agentd instead of the UI;
 * replies go out through the Serial I/O protocol. */
#include "../os.h"
#include "../../ccl/efi.h"
#include "../net.h"
#include "font.h"
#include "wifi.h"
void wifi_init(EFI_SYSTEM_TABLE *st, EFI_HANDLE dev);
int wifi_owns(EFI_HANDLE card);
#ifdef TEST_AIR                           /* for tests: treat every card as the Wi-Fi of a Mac's firmware */
#define OWNS(h) 1
#else
#define OWNS(h) wifi_owns(h)
#endif

volatile u32 ticks;
int _fltused = 0;                 /* the PE/COFF toolchain wants this whenever floating point is used */
char cpu_vendor[13], cpu_brand[49];
u32 mem_total, mem_top;
const u8 *font8x16p = font8x16;

static EFI_SNP *nic;
int vnet_open(EFI_BOOT_SERVICES *BS, u8 mac[6]); int vnet_on(void); int vnet_send(const void *f, int n); int vnet_recv(void *f, int max);                     /* vnet.c */
void plat_net_drop(void) { nic = 0; }     /* the Wi-Fi driver takes the chip over: forget the firmware's card */
static EFI_HANDLE self, bootdev;
void *disk_init(void *image, void *systab);
static EFI_SYSTEM_TABLE *ST;
/* shim asks for this before it starts anything: which generation of the program this is, so that a version with a hole can be shut out later */
__attribute__((section(".sbat"), used)) static const char sbat[] = "sbat,1,SBAT Version,sbat,1,https://github.com/rhboot/shim/blob/main/SBAT.md\ntandem,1,Tandem OS,tandem,2,https://github.com/tandemos/tandem-os\n";
static EFI_BOOT_SERVICES *BS;
static EFI_GOP *gop;
static u32 *fbd;
static u32 fbstride;
static int bltmode, swaprb;
static int big;                   /* a very dense screen (Retina, 4K): every pixel is drawn as 2x2, or everything would be tiny */
static u32 *bigbuf;
static int bx0, by0, bx1 = -1, by1 = -1;
static EFI_SERIAL_IO *sio;
static EFI_EVENT tick_ev;
static u64 cfreq, c0;
static int apple;                 /* the firmware is Apple's */
static int nokeys;                /* the firmware crashed reading the keyboard */

/* ---------------------------------------------------------------- time */
u64 cycles(void) {
#if defined(__x86_64__)
    u32 lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((u64)hi << 32) | lo;
#elif defined(__aarch64__)
    u64 v;
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(v));
    return v;
#endif
}
#ifdef TEST_FAULT                         /* for tests: act like firmware that crashes in this step */
static void test_fault(const char *n) {       /* TEST_FAULT: which steps, one bit each; every one crashes once */
    static const char *const l[] = {"startup drive", "firmware mice", "USB device", "apps and programs", "looking for USB devices", "network card", "waiting", "keyboard", "MSR", "far"};
    static int done;
    for (int i = 0; i < 10; i++) if ((TEST_FAULT & ~done) >> i & 1 && slen(n) == slen(l[i]) && !memcmp(n, l[i], (size_t)slen(l[i]))) { done |= 1 << i; ((UINTN (*)(UINTN))BS->RaiseTPL)(16); *(volatile u64 *)0xAFAFAFAFAFAFAFAFull = 1; }
}
#else
#define test_fault(n) (void)0
#endif
static void update_ticks(void) { ticks = (u32)((cycles() - c0) * 100 / cfreq); }
static void idle(void *x) {
    (void)x;
    test_fault("waiting");
    EFI_EVENT ev[4];
    UINTN n = 0, idx;
    ev[n++] = tick_ev;
    if (!nokeys) ev[n++] = ST->ConIn->WaitForKey;
    if (net_active()) { update_ticks(); return; }        /* data is moving: don't sleep. (The card's own wake-up event hangs some firmware, iPXE for one.) */
    BS->WaitForEvent(n, ev, &idx);
    update_ticks();
}
void plat_idle(void) {
    static int bad;
    if (bad < 3 && !guard("waiting", idle, 0)) bad++;
    update_ticks();
}
u64 plat_ns(void) {                       /* monotonic nanoseconds */
    u64 c = cycles() - c0;
    return c / cfreq * 1000000000ull + c % cfreq * 1000000000ull / cfreq;
}
void plat_poll(void) { update_ticks(); }
void plat_watchdog(int s) { BS->SetWatchdogTimer((UINTN)s, 0x10000, 0, 0); }
int plat_guard(const char *what, void (*fn)(void *)) { return guard(what, fn, 0); }
void plat_rate(int ms) { static int now = 10; if (ms == now || !tick_ev) return; now = ms; BS->SetTimer(tick_ev, TimerPeriodic, (u64)ms * 10000); }       /* how often idle() comes back when nothing happens */
void sleep_ticks(u32 n) {
    u32 t = ticks + n;
    while ((int)(t - ticks) > 0) plat_idle();
}
const char *plat_name(void) {
#if defined(__x86_64__)
    return "UEFI x86_64";
#else
    return "UEFI ARM64";
#endif
}

/* ---------------------------------------------------------------- display */
/* To the screen's own memory. Some firmware (U-Boot, so Macs with Apple silicon too) maps it as a device, and then ARM processors only allow writes that
 * start on a multiple of their size: the compiler must not make this into something cleverer. */
static void fbcopy(u32 *d, const u32 *s, size_t n) {
#if defined(__aarch64__)
    volatile u32 *v = d; while (n && (uptr)v & 7) { *v++ = *s++; n--; }
    volatile u64 *q = (volatile u64 *)v; for (; n >= 2; n -= 2, s += 2) *q++ = s[0] | (u64)s[1] << 32;
    if (n) *(volatile u32 *)q = *s;
#else
    memcpy32(d, s, n);
#endif
}
void plat_present_span(const u32 *row, int y, int x0, int x1) {
    if (bltmode) {
        if (bx1 < 0) { bx0 = x0; bx1 = x1; by0 = by1 = y; return; }
        if (x0 < bx0) bx0 = x0;
        if (x1 > bx1) bx1 = x1;
        if (y < by0) by0 = y;
        if (y > by1) by1 = y;
        return;
    }
    if (big) {
        u32 *a = bigbuf, *d = fbd + (u64)y * 2 * fbstride + x0 * 2;           /* built in memory first: reading back from the screen is slow */
        for (int x = x0; x <= x1; x++) { u32 c = row[x]; if (swaprb) c = (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF); *a++ = c; *a++ = c; }
        fbcopy(d, bigbuf, (size_t)(x1 - x0 + 1) * 2); fbcopy(d + fbstride, bigbuf, (size_t)(x1 - x0 + 1) * 2);
        return;
    }
    u32 *d = fbd + (u64)y * fbstride;
    if (!swaprb) { fbcopy(d + x0, row + x0, (size_t)(x1 - x0 + 1)); return; }
    for (int x = x0; x <= x1; x++) {
        u32 c = row[x];
        *(volatile u32 *)(d + x) = ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF);
    }
}
void plat_present_end(void) {
    if (!bltmode || bx1 < 0) return;
    if (big) {
        int w = bx1 - bx0 + 1;
        for (int y = by0; y <= by1; y += 32) {
            int n = by1 - y + 1 < 32 ? by1 - y + 1 : 32;
            for (int j = 0; j < n; j++) {
                const u32 *s = bb + (y + j) * W + bx0;
                u32 *a = bigbuf + j * 4 * w;
                for (int x = 0; x < w; x++) a[x * 2] = a[x * 2 + 1] = s[x];
                memcpy32(a + w * 2, a, (size_t)w * 2);
            }
            gop->Blt(gop, bigbuf, EfiBltBufferToVideo, 0, 0, (UINTN)bx0 * 2, (UINTN)y * 2, (UINTN)w * 2, (UINTN)n * 2, (UINTN)w * 8);
        }
        bx1 = by1 = -1;
        return;
    }
    gop->Blt(gop, bb, EfiBltBufferToVideo, bx0, by0, bx0, by0, bx1 - bx0 + 1, by1 - by0 + 1, (UINTN)W * 4);
    bx1 = by1 = -1;
}

/* ---------------------------------------------------------------- serial + log */
void ser_putc(char c) {
    if (!sio) return;
    UINTN n = 1;
    sio->Write(sio, &n, &c);
}
void ser_puts(const char *s) {
    char buf[256];
    int n = 0;
    for (; *s; s++) {
        if (*s == 1) { if (s[1]) s++; continue; }
        if (*s == '\n') buf[n++] = '\r';
        buf[n++] = *s;
        if (n >= 250) { UINTN l = n; if (sio) sio->Write(sio, &l, buf); n = 0; }
    }
    if (n && sio) { UINTN l = n; sio->Write(sio, &l, buf); }
}
void klog(const char *f, ...) {
    char b[300], pre[24];
    va_list a;
    va_start(a, f);
    vfmt(b, sizeof b, f, a);
    va_end(a);
    fmt(pre, sizeof pre, "[%5u.%02u] ", ticks / 100, ticks % 100);
    ser_puts(pre);
    ser_puts(b);
    ser_puts("\n");
}

/* ---------------------------------------------------------------- input */
static char aq[1024];
static int ah, at, amode, skiplf;
static void apush(char c) { int n = (ah + 1) & 1023; if (n != at) { aq[ah] = c; ah = n; } }
int ser_getc(void) {
    if (at == ah) return -1;
    int c = (u8)aq[at];
    at = (at + 1) & 1023;
    return c;
}
static void readkey(void *k) { test_fault("keyboard"); if (ST->ConIn->ReadKeyStroke(ST->ConIn, k) != EFI_SUCCESS) ((EFI_INPUT_KEY *)k)->ScanCode = 0xFFFF; }
typedef struct { int abs, x, y, b; } PEv;
static PEv pq[256];
static volatile int pqh, pqt;
static int kq[32]; static int kqh, kqt;                                      /* keys and movement from the T2 driver */
void plat_key(int k) { int n = (kqh + 1) & 31; if (n != kqt) { kq[kqh] = k; kqh = n; } }
void plat_rel(int dx, int dy, int b) { int n = (pqh + 1) & 255; if (n != pqt) { pq[pqh] = (PEv){0, dx, dy, b}; pqh = n; } }
int kb_get(void) {
    if (kqt != kqh) { int k = kq[kqt]; kqt = (kqt + 1) & 31; return k; }
    EFI_INPUT_KEY k;
    while (!nokeys) {
        if (!guard("keyboard", readkey, &k)) { nokeys = 1; break; }
        if (k.ScanCode == 0xFFFF) break;
        u16 ch = k.UnicodeChar, sc = k.ScanCode;
        if (skiplf) { skiplf = 0; if (ch == '\n') continue; }
        if (amode) {
            if (ch == '\r' || ch == '\n') { apush('\n'); amode = 0; skiplf = ch == '\r'; }
            else if (ch >= 32 && ch < 127) apush((char)ch);
            continue;
        }
        if (ch == 0x1D) { amode = 1; continue; }
        switch (sc) {
        case 1: return K_UP;
        case 2: return K_DOWN;
        case 0x0C: case 0x0D: case 0x0E: case 0x0F: case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: return K_F1 + sc - 0x0B;
        case 3: return K_RIGHT;
        case 4: return K_LEFT;
        case 8: return K_DEL;
        case 0x0B: return K_SUPER;          /* F1 opens the launcher (no Super key in UEFI text input) */
        case 0x17: return 27;
        }
        if (ch == '\r' || ch == '\n') return '\n';
        if (ch == 8 || ch == 9) return ch;
        if (ch == 27) return 27;
        if (ch >= 1 && ch <= 26) return K_CTRL | ('a' + ch - 1);
        if (ch >= 32 && ch < 127) return ch;
    }
    return -1;
}

/* Pointers. Many firmwares (QEMU's and UTM's ARM build among them) publish console pointer
 * protocols with no mouse driver behind them, so Tandem drives USB HID pointers itself: it reads
 * each interface's report descriptor and takes mice, tablets and touch screens from any vendor.
 * Non-USB pointers (laptop touchpads the firmware knows about) are still read through UEFI. */
typedef struct { u8 id, size, rel, used; u16 bit; int min, max; } HField;
typedef struct {
    EFI_HANDLE h;
    EFI_USB_IO *io;
    HField x, y, btn, wheel;
    int nbtn, ids, state;           /* state: 0 free, 1 running, 2 transfer error, 3 not a pointer */
    u8 ep, interval, buttons;
    u16 plen;
} HPtr;
static HPtr hp[24];
static int usbptrs;
static u32 last_scan;
static EFI_SIMPLE_POINTER *fsp[4];
static EFI_ABSOLUTE_POINTER *fap[4];
static int nfsp, nfap;

static int hbits(const u8 *d, int n, int bit, int size, int sgn) {
    u64 v = 0;
    if (size > 32 || bit + size > n * 8) return 0;
    for (int i = 0; i < 8; i++) if ((bit >> 3) + i < n) v |= (u64)d[(bit >> 3) + i] << (i * 8);
    v = (v >> (bit & 7)) & ((1ull << size) - 1);
    if (sgn && size && (v >> (size - 1) & 1)) v |= ~0ull << size;
    return (int)v;
}
static int merged_buttons(void) {
    int b = 0;
    for (int i = 0; i < 24; i++) if (hp[i].state == 1) b |= hp[i].buttons;
    return b;
}
static EFI_STATUS hid_report(void *data, UINTN len, void *ctx, u32 status) {
    HPtr *p = ctx;
    if (status) { p->state = 2; return 0; }
    const u8 *d = data;
    int n = (int)len, id = 0;
    if (!d || !n) return 0;
    if (p->ids) { id = *d++; n--; }
    if (p->x.id != id && p->btn.id != id) return 0;
    if (p->btn.used && p->btn.id == id) p->buttons = (u8)hbits(d, n, p->btn.bit, p->nbtn > 8 ? 8 : p->nbtn, 0);
    PEv e = {0, 0, 0, merged_buttons()};
    if (p->x.id == id) {
        int x = hbits(d, n, p->x.bit, p->x.size, p->x.min < 0), y = hbits(d, n, p->y.bit, p->y.size, p->y.min < 0);
        if (p->x.rel) { e.x = x; e.y = y; }
        else {
            long long rx = (long long)p->x.max - p->x.min, ry = (long long)p->y.max - p->y.min;
            e.abs = 1;
            e.x = (int)(((long long)x - p->x.min) * 65535 / (rx > 0 ? rx : 1));   /* 0..65535: this runs at interrupt time, when W and H may be a program's canvas */
            e.y = (int)(((long long)y - p->y.min) * 65535 / (ry > 0 ? ry : 1));
        }
    }
    int nx = (pqh + 1) & 255;
    if (nx != pqt) { pq[pqh] = e; pqh = nx; }
    return 0;
}
/* the subset of HID report descriptors a pointer needs: where X, Y, buttons and wheel sit */
static int hid_parse(HPtr *p, const u8 *d, int n) {
    u32 page = 0, size = 0, count = 0, id = 0, us[16], umin = 0, umax = 0;
    int nus = 0, lmin = 0, lmax = 0;
    static u16 pos[256];
    memset(pos, 0, sizeof pos);
    for (int i = 0; i < n;) {
        u8 t = d[i++];
        if (t == 0xFE) { if (i < n) i += d[i] + 2; continue; }
        int l = (t & 3) == 3 ? 4 : t & 3;
        if (i + l > n) break;
        u32 v = 0;
        for (int k = 0; k < l; k++) v |= (u32)d[i + k] << (k * 8);
        int sv = l == 1 ? (i8)v : l == 2 ? (short)v : (int)v;
        i += l;
        switch (t & 0xFC) {
        case 0x04: page = v; break;
        case 0x14: lmin = sv; break;
        case 0x24: lmax = lmin >= 0 ? (int)v : sv; break;
        case 0x74: size = v; break;
        case 0x94: count = v; break;
        case 0x84: id = v & 255; p->ids = 1; break;
        case 0x08: if (nus < 16) us[nus++] = l == 4 ? v : page << 16 | v; break;
        case 0x18: umin = l == 4 ? v : page << 16 | v; break;
        case 0x28: umax = l == 4 ? v : page << 16 | v; break;
        case 0x80:                                           /* Input */
            if (count > 4096 || size > 64) return 0;
            if (!(v & 1))
                for (u32 k = 0; k < count; k++) {
                    u32 u = nus ? us[(int)k < nus ? (int)k : nus - 1] : umin + k <= umax ? umin + k : 0;
                    HField f = {(u8)id, (u8)size, (v & 4) != 0, 1, (u16)(pos[id] + k * size), lmin, lmax};
                    if (u == 0x10030 && !p->x.used) p->x = f;
                    else if (u == 0x10031 && !p->y.used) p->y = f;
                    else if (u == 0x10038 && !p->wheel.used) p->wheel = f;
                    else if ((u == 0x90001 || u == 0xD0042) && !p->btn.used) { p->btn = f; p->nbtn = u == 0xD0042 ? 1 : (int)(count - k); }
                }
            pos[id] += (u16)(count * size);
            nus = 0; umin = umax = 0;
            break;
        case 0x90: case 0xB0: case 0xA0: case 0xC0: nus = 0; umin = umax = 0; break;
        }
    }
    return p->x.used && p->y.used && p->x.id == p->y.id && p->btn.used;
}
static int hid_start(HPtr *p) {
    p->state = 1;
    if (p->io->AsyncInterrupt(p->io, p->ep, 1, p->interval, p->plen, hid_report, p)) { p->state = 2; return 0; }
    return 1;
}
static void hid_attach(void *x) {
    HPtr *p = x;
    test_fault("USB device");
    static u8 rd[2048];
    static union { EFI_USB_IF_DESC d; u8 room[256]; } ui; static union { EFI_USB_EP_DESC d; u8 room[256]; } ue;   /* room: some firmware may copy more than the 9 and 7 bytes it should */
#define ifd ui.d
#define epd ue.d
    u32 st;
    p->state = 3;
    if (p->io->GetInterfaceDescriptor(p->io, &ifd) || ifd.InterfaceClass != 3 || ifd.InterfaceProtocol == 1) return;
    for (int i = 0; i < ifd.NumEndpoints && !p->ep; i++)
        if (!p->io->GetEndpointDescriptor(p->io, (u8)i, &epd) && (epd.EndpointAddress & 0x80) && (epd.Attributes & 3) == 3) {
            p->ep = epd.EndpointAddress;
            p->plen = (u16)((epd.MaxPacketLo | epd.MaxPacketHi << 8) & 0x7FF);
        }
    if (!p->ep || !p->plen) return;
    /* the report descriptor's length is in the HID descriptor, which follows our interface in the
     * configuration descriptor (asking for it directly stalls some devices) */
    int len = 0, tot = 9;
    for (int pass = 0; pass < 2; pass++) {
        EFI_USB_REQ rq = {0x80, 6, 0x0200, 0, (u16)tot};
        if (p->io->Control(p->io, &rq, EfiUsbDataIn, 1000, rd, tot, &st)) { tot = 0; break; }
        if (!pass) { tot = rd[2] | rd[3] << 8; if (tot > (int)sizeof rd) tot = sizeof rd; }
    }
    for (int i = 0, cur = -1; i + 1 < tot && rd[i] >= 2; i += rd[i]) {
        if (rd[i + 1] == 4) cur = rd[i + 2];
        else if (rd[i + 1] == 0x21 && cur == ifd.InterfaceNumber && i + 8 < tot && !len) len = rd[i + 7] | rd[i + 8] << 8;
    }
    if (!len) klog("input: USB HID %d: no HID descriptor (config %d bytes)", ifd.InterfaceNumber, tot);
    if (len < 1 || len > (int)sizeof rd) return;
    EFI_USB_REQ rr = {0x81, 6, 0x2200, ifd.InterfaceNumber, (u16)len};
    memset(rd, 0, sizeof rd);
    if (p->io->Control(p->io, &rr, EfiUsbDataIn, 1000, rd, len, &st)) { klog("input: USB HID %d: no report descriptor", ifd.InterfaceNumber); return; }
    if (!hid_parse(p, rd, len)) return;
    /* take the interface from any firmware mouse driver: those only understand boot-protocol mice */
    BS->DisconnectController(p->h, 0, 0);
    if (ifd.InterfaceSubClass == 1) {
        EFI_USB_REQ sp1 = {0x21, 0x0B, 1, ifd.InterfaceNumber, 0};
        p->io->Control(p->io, &sp1, EfiUsbNoData, 500, 0, 0, &st);
    }
    EFI_USB_REQ idle = {0x21, 0x0A, 0, ifd.InterfaceNumber, 0};
    p->io->Control(p->io, &idle, EfiUsbNoData, 500, 0, 0, &st);
    p->interval = 8;
    if (!hid_start(p)) { klog("input: USB pointer would not start"); BS->ConnectController(p->h, 0, 0, 1); p->state = 3; return; }
    usbptrs++;
    klog("input: USB %s, %d button(s), %d-bit", p->x.rel ? "mouse" : "tablet/touch", p->nbtn, p->x.size);
}
#undef ifd
#undef epd
static void hid_scan(void) {
    EFI_GUID gu = GUID_USB_IO;
    UINTN n = 0;
    EFI_HANDLE *hs = 0;
    last_scan = ticks;
    if (BS->LocateHandleBuffer(2, &gu, 0, &n, &hs) || !hs) n = 0;
    for (int i = 0; i < 24; i++) {                          /* unplugged */
        if (!hp[i].state) continue;
        UINTN k = 0;
        while (k < n && hs[k] != hp[i].h) k++;
        if (k == n) { if (hp[i].state != 3) { usbptrs--; klog("input: USB pointer removed"); } memset(&hp[i], 0, sizeof hp[i]); }
        else if (hp[i].state == 2) {                        /* endpoint halted: clear it and go again */
            u32 st;
            EFI_USB_REQ clr = {0x02, 1, 0, hp[i].ep, 0};
            hp[i].io->AsyncInterrupt(hp[i].io, hp[i].ep, 0, 0, 0, 0, 0);
            hp[i].io->Control(hp[i].io, &clr, EfiUsbNoData, 500, 0, 0, &st);
            hid_start(&hp[i]);
        }
    }
    for (UINTN k = 0; k < n; k++) {
        int f = -1, seen = 0;
        for (int i = 0; i < 24; i++) { if (hp[i].state && hp[i].h == hs[k]) seen = 1; else if (!hp[i].state && f < 0) f = i; }
        if (seen || f < 0) continue;
        hp[f].h = hs[k];
        if (BS->HandleProtocol(hs[k], &gu, (void **)&hp[f].io)) { hp[f].state = 3; continue; }
        if (!guard("USB device", hid_attach, &hp[f])) { if (hp[f].state == 1) usbptrs -= usbptrs > 0; hp[f].state = 3; }
    }
    if (hs) BS->FreePool(hs);
}
#ifdef TEST_APPLE                         /* for tests: a mouse with a firmware driver, going right and down for a while, on its own handle */
static EFI_STATUS fake_state(EFI_SIMPLE_POINTER *p, EFI_SP_STATE *s) {
    static u32 n; static EFI_SP_STATE z;
    (void)p; n++; *s = z;
    if (n > 60) return 0x8000000000000006ull;                                /* nothing new */
    s->RelativeMovementX = 8; s->RelativeMovementY = 5; return n & 1 ? 0 : 0x8000000000000006ull;
}
static EFI_SP_MODE fmode = {8, 8, 0, 1, 1}; static EFI_SIMPLE_POINTER fmouse = {0, fake_state, 0, &fmode}; static EFI_HANDLE fhan;
static void fake_mouse(void) { EFI_GUID g = GUID_SIMPLE_POINTER; ((EFI_STATUS (*)(EFI_HANDLE *, EFI_GUID *, u32, void *))BS->InstallProtocolInterface)(&fhan, &g, 0, &fmouse); }
static EFI_STATUS fake_back(EFI_SIMPLE_POINTER *p, EFI_SP_STATE *s) { static u32 n; static EFI_SP_STATE z; (void)p; *s = z; if (++n > 60) return 0x8000000000000006ull; s->RelativeMovementX = -8; return 0; }
static void fake_swap(void) {                                                /* the driver restarts: the same number of mice, but another one, going left */
    static EFI_SIMPLE_POINTER f2 = {0, fake_back, 0, &fmode}; EFI_GUID g = GUID_SIMPLE_POINTER;
    EFI_STATUS e = ((EFI_STATUS (*)(EFI_HANDLE, EFI_GUID *, void *, void *))BS->ReinstallProtocolInterface)(fhan, &g, &fmouse, &f2); klog("test: mouse swapped (%x)", (u32)e);
}
#endif
static void wake_mice(void *x) {                                             /* have the firmware start its driver for every USB mouse; takes nothing away from it */
    static union { EFI_USB_IF_DESC d; u8 room[256]; } i;
    EFI_GUID gu = GUID_USB_IO; UINTN n = 0; EFI_HANDLE *h = 0; EFI_USB_IO *u;
    (void)x;
    if (BS->LocateHandleBuffer(2, &gu, 0, &n, &h) || !h) return;
    for (UINTN k = 0; k < n; k++)
        if (!BS->HandleProtocol(h[k], &gu, (void **)&u) && !u->GetInterfaceDescriptor(u, &i.d) && i.d.InterfaceClass == 3 && i.d.InterfaceProtocol != 1) BS->ConnectController(h[k], 0, 0, 1);
    BS->FreePool(h);
}
/* Pointers the firmware drives. On PCs, only those that aren't USB (hid_attach has the USB ones). On Macs all of them:
 * Apple's firmware crashes when its USB devices are taken over, and it has good mouse and trackpad drivers of its own. */
static int nptr = -1, woke;
static void fw_pointers(void) {
    test_fault("firmware mice");
    EFI_GUID gsp = GUID_SIMPLE_POINTER, gap = GUID_ABSOLUTE_POINTER, gu = GUID_USB_IO;
    EFI_HANDLE *hs[2] = {0, 0};
    UINTN n[2] = {0, 0};
    void *x;
    last_scan = ticks;
    for (int p = 0; p < 2; p++) if (BS->LocateHandleBuffer(2, p ? &gap : &gsp, 0, &n[p], &hs[p]) || !hs[p]) n[p] = 0;
    if (nptr != (int)(n[0] + n[1] * 100)) {                                  /* the first time, or something was plugged in or out */
        nptr = (int)(n[0] + n[1] * 100); nfsp = nfap = 0;
        int conly = 0;
        for (int con = 0; con < 2 && !(nfsp + nfap); con++, conly = con > 1)                  /* the console's pointer is all others together: only when there's nothing else */
            for (int p = 0; p < 2; p++) for (UINTN i = 0; i < n[p]; i++) {
                if ((hs[p][i] == ST->ConsoleInHandle) != con || con > apple || (!apple && !BS->HandleProtocol(hs[p][i], &gu, &x))) continue;
                if (!p && nfsp < 4 && !BS->HandleProtocol(hs[p][i], &gsp, (void **)&fsp[nfsp])) { if (!apple && fsp[nfsp]->Reset) fsp[nfsp]->Reset(fsp[nfsp], 0); if (fsp[nfsp]->Mode) nfsp++; }
                if (p && nfap < 4 && !BS->HandleProtocol(hs[p][i], &gap, (void **)&fap[nfap])) { if (!apple && fap[nfap]->Reset) fap[nfap]->Reset(fap[nfap], 0); if (fap[nfap]->Mode) nfap++; }
            }
        if (apple && (conly || nfsp + nfap == 0)) { if (!woke++) { guard("waking the mouse", wake_mice, 0); nptr = -1; } }
        klog("input: the firmware has %d pointer(s) for us", nfsp + nfap);
    }
    for (int p = 0; p < 2; p++) if (hs[p]) BS->FreePool(hs[p]);
}
/* The firmware's drivers were stopped or started again: what we hold may be gone even when the count is the same, so forget all and look again. */
void plat_ptr_reset(void) {
    if (!apple) return;
#ifdef TEST_APPLE
    fake_swap();
#ifdef TEST_NOFIX
    return;
#endif
#endif
    nfsp = nfap = 0; nptr = -1; woke = 0; last_scan = ticks - 1000;
}
static void rescan(void *x) { (void)x; test_fault("looking for USB devices"); if (apple) fw_pointers(); else hid_scan(); }
typedef struct { void *p, *s; EFI_STATUS e; } Rd;
static void rd_abs(void *x) { Rd *r = x; EFI_ABSOLUTE_POINTER *p = r->p; r->e = p->GetState(p, r->s); }
static void rd_rel(void *x) { Rd *r = x; EFI_SIMPLE_POINTER *p = r->p; r->e = p->GetState(p, r->s); }
int ms_get(int *dx, int *dy, int *b) {
    static int noscan;
    if (ticks - last_scan > 150 && !noscan && !guard("looking for USB devices", rescan, 0)) noscan = 1;
    if (pqt != pqh) {
        PEv e = pq[pqt];
        pqt = (pqt + 1) & 255;
        if (!e.abs) ptr_pace(&e.x, &e.y, 1);
        *dx = e.abs ? (int)(((long long)e.x * (W - 1) + 32767) / 65535) - mx : e.x;
        *dy = e.abs ? (int)(((long long)e.y * (H - 1) + 32767) / 65535) - my : e.y;
        *b = e.b & 3;
        return 1;
    }
    for (int i = 0; i < nfap; i++) {
        EFI_AP_STATE s;
        Rd r = {fap[i], &s, 0};
        if (!guard("firmware touch", rd_abs, &r)) { fap[i] = fap[--nfap]; break; }
        if (r.e) continue;
        EFI_AP_MODE *m = fap[i]->Mode;
        u64 rx = m->AbsoluteMaxX > m->AbsoluteMinX ? m->AbsoluteMaxX - m->AbsoluteMinX : 1;
        u64 ry = m->AbsoluteMaxY > m->AbsoluteMinY ? m->AbsoluteMaxY - m->AbsoluteMinY : 1;
        *dx = (int)((s.CurrentX - m->AbsoluteMinX) * (u64)(W - 1) / rx) - mx;
        *dy = (int)((s.CurrentY - m->AbsoluteMinY) * (u64)(H - 1) / ry) - my;
        *b = (int)(s.ActiveButtons & 3);
        return 1;
    }
    for (int i = 0; i < nfsp; i++) {
        static int fx[4], fy[4];
        EFI_SP_STATE s;
        Rd r = {fsp[i], &s, 0};
        if (!guard("firmware mouse", rd_rel, &r)) { fsp[i] = fsp[--nfsp]; break; }
        if (r.e) continue;
        /* resolution is counts per mm: about 2.5 px per mm, keeping the fraction for slow moves */
        int rx = fsp[i]->Mode->ResolutionX ? (int)fsp[i]->Mode->ResolutionX * 2 : 2, ry = fsp[i]->Mode->ResolutionY ? (int)fsp[i]->Mode->ResolutionY * 2 : 2;
        fx[i] += s.RelativeMovementX * 5; fy[i] += s.RelativeMovementY * 5;
        *dx = fx[i] / rx; *dy = fy[i] / ry;
        fx[i] %= rx; fy[i] %= ry; ptr_pace(dx, dy, 0);
        *b = (s.LeftButton != 0) | (s.RightButton != 0) << 1;
        return 1;
    }
    return 0;
}

void ptr_describe(Sb *o) {
    for (int i = 0; i < nfsp; i++) sb_fmt(o, "firmware pointer %d: %u x %u counts a mm\n", i + 1, (u32)fsp[i]->Mode->ResolutionX, (u32)fsp[i]->Mode->ResolutionY);
    for (int i = 0; i < nfap; i++) sb_fmt(o, "firmware touch surface %d\n", i + 1);
    sb_fmt(o, "USB pointers of our own: %d\n", usbptrs);
}

/* ---------------------------------------------------------------- clock, power */
/* Some computers lose the time (a Mac said 1970), and then every website's certificate looks wrong. If the firmware's year can't be right, count from the day this
 * Tandem was built, until net.c has asked a time server. The computer's own clock is never changed. */
#ifndef TANDEM_BUILT
#define TANDEM_BUILT 1798502400ull                           /* 29 December 2026 */
#endif
static u64 clk_base = TANDEM_BUILT; static int clk_net, clk_said;
u32 clock_rev;
static int fw_clock(EFI_TIME *t) {
    int by = 1970 + (int)(TANDEM_BUILT / 31556952);          /* the year this Tandem was built; PCs keep two digits, so there 1970 comes back as 2070 */
    int ok = !ST->RuntimeServices->GetTime(t, 0) && t->Year >= by && t->Year <= by + 20 && t->Month >= 1 && t->Month <= 12 && t->Day >= 1 && t->Day <= 31;
    if (!ok && !clk_said) { clk_said = 1; klog("clock: the computer's own clock is wrong (year %d); asking the internet when online", t->Year); }
    return ok;
}
int clock_state(void) { EFI_TIME t; memset(&t, 0, sizeof t); return fw_clock(&t) ? 0 : clk_net ? 1 : 2; }
void clock_set(u64 epoch) {
    if (epoch < TANDEM_BUILT - 86400 || epoch > 4102444800ull) return;                        /* before this Tandem existed, or after 2099: no */
    clk_base = epoch - plat_ns() / 1000000000; clk_net = 1; clock_rev++;
}
static u64 clk_now(void) { return clk_base + plat_ns() / 1000000000; }
void rtc_time(int *h, int *m, int *s) {
    EFI_TIME t; memset(&t, 0, sizeof t);
    if (!fw_clock(&t)) { u32 r = (u32)(clk_now() % 86400); *h = (int)(r / 3600); *m = (int)(r / 60 % 60); *s = (int)(r % 60); return; }
    *h = t.Hour; *m = t.Minute; *s = t.Second;
}
void rtc_date(int *y, int *mo, int *d) {
    EFI_TIME t; memset(&t, 0, sizeof t);
    if (!fw_clock(&t)) {                                     /* civil from days, Howard Hinnant */
        u32 z = (u32)(clk_now() / 86400) + 719468, era = z / 146097, doe = z % 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        u32 doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
        *d = (int)(doy - (153 * mp + 2) / 5 + 1); *mo = (int)(mp < 10 ? mp + 3 : mp - 9); *y = (int)(yoe + era * 400 + (*mo <= 2)); return;
    }
    *y = t.Year; *mo = t.Month; *d = t.Day;
}
static int halt(const char *w) {                             /* save files first; not in the middle of an install */
    if (disk_busy()) { toast("Tandem is being installed", "Wait until it's finished"); return 0; }
    klog("%s requested", w);
    tb_sleep();
    disk_sync();
    return 1;
}
void reboot(void) { if (!halt("reboot")) return; ST->RuntimeServices->ResetSystem(0, 0, 0, 0); for (;;) plat_idle(); }
void poweroff(void) { if (!halt("power off")) return; ST->RuntimeServices->ResetSystem(2, 0, 0, 0); for (;;) plat_idle(); }
void trap_init(EFI_HANDLE img, EFI_SYSTEM_TABLE *st);
void probe_init(EFI_SYSTEM_TABLE *st, EFI_HANDLE dev);

/* ---------------------------------------------------------------- CPU */
static void cpu_detect(void) {
#if defined(__x86_64__)
    u32 r[12], a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
    memcpy(cpu_vendor, &b, 4); memcpy(cpu_vendor + 4, &d, 4); memcpy(cpu_vendor + 8, &c, 4);
    cpu_vendor[12] = 0;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0x80000000), "c"(0));
    if (a >= 0x80000004) {
        for (int i = 0; i < 3; i++)
            __asm__ volatile("cpuid" : "=a"(r[i * 4]), "=b"(r[i * 4 + 1]), "=c"(r[i * 4 + 2]), "=d"(r[i * 4 + 3]) : "a"(0x80000002 + i), "c"(0));
        char *s = (char *)r;
        s[47] = 0;
        while (*s == ' ') s++;
        scpy(cpu_brand, s, 49);
    } else scpy(cpu_brand, cpu_vendor, 49);
#elif defined(__aarch64__)
    u64 midr;
    __asm__ volatile("mrs %0, midr_el1" : "=r"(midr));
    u32 impl = (midr >> 24) & 0xFF, part = (midr >> 4) & 0xFFF;
    const char *v = impl == 0x41 ? "ARM" : impl == 0x61 ? "Apple" : impl == 0x51 ? "Qualcomm" : impl == 0x48 ? "HiSilicon" : "ARM64";
    scpy(cpu_vendor, v, 13);
    const char *n = 0;
    if (impl == 0x41) {
        switch (part) {
        case 0xd03: n = "Cortex-A53"; break;  case 0xd07: n = "Cortex-A57"; break;
        case 0xd08: n = "Cortex-A72"; break;  case 0xd0b: n = "Cortex-A76"; break;
        case 0xd0c: n = "Neoverse N1"; break; case 0xd40: n = "Neoverse V1"; break;
        case 0xd41: n = "Cortex-A78"; break;  case 0xd4f: n = "Neoverse V2"; break;
        }
    } else if (impl == 0x61) {
        n = part <= 0x029 ? "Apple silicon" : part <= 0x039 ? "Apple M2" : part <= 0x049 ? "Apple M3" : "Apple silicon";
    }
    if (n) fmt(cpu_brand, 49, "%s %s", impl == 0x61 ? "" : v, n);
    else fmt(cpu_brand, 49, "%s CPU part 0x%x", v, part);
    if (cpu_brand[0] == ' ') memmove(cpu_brand, cpu_brand + 1, slen(cpu_brand));
#endif
}

static int guid_eq(EFI_GUID *a, EFI_GUID *b) { return !memcmp(a, b, sizeof *a); }

/* Tandem apps: every \TANDEM\APPS\*.TAP on any FAT volume the firmware can see */
/* ---------------------------------------------------------------- network card and randomness, through the firmware */
static u8 *txb;
static u32 txbusy;
static int net_open(int want, u8 mac[6]) {
    test_fault("network card");
    EFI_GUID gn = GUID_SNP;
    static EFI_HANDLE hs[8];
    static int nh = -1;
    for (int pass = 0; nh < 1 && pass < 2; pass++) {
        UINTN n = 0;
        EFI_HANDLE *l = 0;
        if (pass) {                                              /* no card yet: have the firmware start every driver it has */
            BS->LocateHandleBuffer(0, 0, 0, &n, &l);
            for (UINTN i = 0; l && i < n; i++) BS->ConnectController(l[i], 0, 0, 1);
            if (l) BS->FreePool(l);
            n = 0; l = 0;
        }
        nh = 0;
        if (BS->LocateHandleBuffer(2, &gn, 0, &n, &l) || !l) continue;
        for (UINTN i = 0; i < n && nh < 8; i++) {                /* the same card can show up twice (its own handle and a child's) */
            EFI_SNP *s; int dup = 0;
            if (BS->HandleProtocol(l[i], &gn, (void **)&s) || s->Mode->HwAddressSize != 6) continue;
            for (int k = 0; k < nh; k++) { EFI_SNP *o; if (!BS->HandleProtocol(hs[k], &gn, (void **)&o) && !memcmp(o->Mode->CurrentAddress, s->Mode->CurrentAddress, 6)) dup = 1; }
            if (!dup) hs[nh++] = l[i];
        }
        BS->FreePool(l);
    }
    if (want >= nh) return 0;
    if (!want) for (int i = 1; i < nh; i++) {                    /* start with a card that has a cable in it */
        EFI_SNP *a, *b;
        if (BS->HandleProtocol(hs[0], &gn, (void **)&a) || BS->HandleProtocol(hs[i], &gn, (void **)&b)) continue;
        if (a->Mode->MediaPresentSupported && !a->Mode->MediaPresent && b->Mode->MediaPresent) { EFI_HANDLE t = hs[0]; hs[0] = hs[i]; hs[i] = t; }
    }
    if (nic) { nic->Shutdown(nic); nic->Stop(nic); nic = 0; }
    EFI_SNP *s = 0;
    int air = OWNS(hs[want]);
    if (air) {                                                   /* a Mac's Wi-Fi, run by its firmware: joined in the startup screen's Wi-Fi menu, if at all. Resetting it would leave that network, so change as little as possible */
        if (BS->HandleProtocol(hs[want], &gn, (void **)&s)) return -1;
        klog("net: the firmware's Wi-Fi, state %u, connected %d", s->Mode->State, s->Mode->MediaPresent);
        if (s->Mode->State == 0) s->Start(s);
        EFI_STATUS e = s->Mode->State == 2 ? 0 : s->Initialize(s, 0, 0);
        if (e) { klog("net: the firmware's Wi-Fi did not start (%x)", (u32)e); return -1; }
        s->ReceiveFilters(s, 0x05 & s->Mode->ReceiveFilterMask, 0, 0, 0, 0);
        goto open;
    }
    if (BS->OpenProtocol(hs[want], &gn, (void **)&s, self, 0, 0x20) && BS->HandleProtocol(hs[want], &gn, (void **)&s)) return -1;   /* 0x20: exclusive, so the firmware's own network code lets go */
    if (s->Mode->State == 2) { s->Shutdown(s); }
    if (s->Mode->State == 0) s->Start(s);
    EFI_STATUS e = s->Initialize(s, 0, 0);
    if (e) { klog("net: the card did not start (%x)", (u32)e); s->Stop(s); return -1; }
    u32 can = s->Mode->ReceiveFilterMask, basic = 0x05 & can;
    u8 mdns[32] = {0x01, 0x00, 0x5E, 0x00, 0x00, 0xFB};          /* also hear multicast DNS: one group if possible, else all groups, else everything */
    if (!(can & 2) || !s->Mode->MaxMCastFilterCount || s->ReceiveFilters(s, basic | 2, 0, 0, 1, mdns))
        if (!(can & 0x10) || s->ReceiveFilters(s, basic | 0x10, 0, 1, 0, 0))
            if (!(can & 8) || s->ReceiveFilters(s, basic | 8, 0, 1, 0, 0)) s->ReceiveFilters(s, basic, 0, 1, 0, 0);
open:
    if (!txb && BS->AllocatePool(EfiBootServicesData, 32 * 2048, (void **)&txb)) return -1;
    txbusy = 0;
    memcpy(mac, s->Mode->CurrentAddress, 6);
    nic = s;
    return 1;
}
typedef struct { int want, r; u8 *mac; } NetArg;
static void net_step(void *x) { NetArg *a = x; a->r = vnet_on() ? 0 : net_open(a->want, a->mac); if (!a->r && !a->want) a->r = vnet_open(BS, a->mac); }
int plat_net_open(int want, u8 mac[6]) {
    static int bad;
    NetArg a = {want, 0, mac};
    if (wifi_online()) { if (want) return 0; wifi_mac(mac); return 1; }
    if (bad) return 0;
    if (!guard("network card", net_step, &a)) { bad = 1; nic = 0; return 0; }
    return a.r;
}
static u64 txlast;                                                            /* when the card last said it was done with a frame */
static void txdone(void) { void *b; u32 in; for (int k = 0; k < 32; k++) { b = 0; if (nic->GetStatus(nic, &in, &b) || !b) return; u64 i = (u64)((u8 *)b - txb) / 2048; if (i < 32) txbusy &= ~(1u << i); txlast = plat_ns(); } }
int plat_net_link(void) {
    if (wifi_online()) return 1;
    if (!nic) return vnet_on();
    void *b = 0; u32 in = 0;
    nic->GetStatus(nic, &in, &b);
    if (b) { u64 i = (u64)((u8 *)b - txb) / 2048; if (i < 32) txbusy &= ~(1u << i); }
    return !nic->Mode->MediaPresentSupported || nic->Mode->MediaPresent;
}
int plat_net_send(const void *f, int n) {
    if (wifi_online()) return wifi_send(f, n);
    if (!nic && vnet_on()) return vnet_send(f, n);
    if (!nic || n > 2048) return -1;
    txdone();
    for (u64 t0 = plat_ns(); txbusy == ~0u && plat_ns() - t0 < 2000000;) txdone();      /* all 32 are on their way: wait for one, never write over them */
    for (int i = 0; i < 32; i++) if (!(txbusy >> i & 1)) {
        memcpy(txb + i * 2048, f, n);
        txbusy |= 1u << i;
        for (int k = 0; k < 3; k++) { EFI_STATUS e = nic->Transmit(nic, 0, (UINTN)n, txb + i * 2048, 0, 0, 0); if (!e) return 0; txdone(); }
        txbusy &= ~(1u << i);
        return -1;
    }
    if (plat_ns() - txlast > 1000000000ull) { txbusy = 0; txlast = plat_ns(); }      /* a driver that never reports finished frames */
    return -1;
}
int plat_net_recv(void *f, int max) {
    if (wifi_online()) return wifi_recv(f, max);
    UINTN n = (UINTN)max;
    if (!nic && vnet_on()) return vnet_recv(f, max);
    if (!nic || nic->Receive(nic, 0, &n, f, 0, 0, 0)) return 0;
    return (int)n;
}
int plat_entropy(void *b, u32 n) {
    EFI_GUID gr = GUID_RNG;
    EFI_RNG *r;
    if (!BS->LocateProtocol(&gr, 0, (void **)&r) && !r->GetRNG(r, 0, n, b)) return 1;
#if defined(__x86_64__)
    u32 a = 1, bx, c = 0, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(bx), "+c"(c), "=d"(d));
    if (c >> 30 & 1) {
        for (u32 i = 0; i + 8 <= n; i += 8) { u64 v = 0; u8 ok = 0; for (int k = 0; k < 10 && !ok; k++) __asm__ volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok) :: "cc"); if (!ok) return 0; memcpy((u8 *)b + i, &v, 8); }
        return 1;
    }
#endif
    return 0;
}

/* copy \TANDEM\PROGRAMS (Linux, Windows and Mac programs) into /Programs */
static int nprog;
static void load_dir(EFI_FILE *dir, int node, int depth) {
    u8 *info;
    if (depth > 6 || BS->AllocatePool(EfiLoaderData, 1024, (void **)&info)) return;
    for (;;) {
        UINTN sz = 1024;
        if (dir->Read(dir, &sz, info) || !sz) break;
        u64 attr = *(u64 *)(info + 72), fsz = *(u64 *)(info + 8);
        CHAR16 *nm = (CHAR16 *)(info + 80);
        char name[64];
        int l = 0;
        for (; nm[l] && l < 63; l++) name[l] = nm[l] < 128 ? (char)nm[l] : '_';
        name[l] = 0;
        if (name[0] == '.') continue;
        EFI_FILE *f;
        if (dir->Open(dir, &f, nm, 1, 0)) continue;
        int n = fs_new(node, name, (attr & 0x10) != 0, 0);
        if (n > 0 && (attr & 0x10)) load_dir(f, n, depth + 1);
        else if (n > 0 && fsz < (128u << 20)) {
            char *b = kmalloc((u32)fsz + 1);
            UINTN at = 0;
            while (b && at < fsz) { UINTN got = fsz - at > (1u << 20) ? 1u << 20 : fsz - at; if (f->Read(f, &got, b + at) || !got) break; at += got; }
            if (b && at == fsz) { b[fsz] = 0; fs[n].data = b; fs[n].len = (int)fsz; nprog++; } else { kfree(b); fs_del(n); klog("programs: could not load %s", name); }
        }
        f->Close(f);
    }
    BS->FreePool(info);
}
void plat_load_apps(void) {
    test_fault("apps and programs");
    EFI_GUID gs = GUID_SFS;
    UINTN n = 0;
    EFI_HANDLE *hs = 0;
    if (BS->LocateHandleBuffer(2, &gs, 0, &n, &hs) || !hs) return;
    int found = 0;
    for (UINTN v = 1; v < n; v++) if (hs[v] == bootdev) { hs[v] = hs[0]; hs[0] = bootdev; }   /* the volume we started from first */
    for (UINTN v = 0; v < n && !found; v++) {
        EFI_SFS *sfs;
        EFI_FILE *root, *dir;
        if (BS->HandleProtocol(hs[v], &gs, (void **)&sfs) || sfs->OpenVolume(sfs, &root)) continue;
        if (root->Open(root, &dir, L"\\TANDEM\\APPS", 1, 0)) { root->Close(root); continue; }
        found = 1;
        static u8 info[1024];
        for (;;) {
            UINTN sz = sizeof info;
            if (dir->Read(dir, &sz, info) || !sz) break;
            u64 attr = *(u64 *)(info + 72);
            CHAR16 *nm = (CHAR16 *)(info + 80);
            char name[64];
            int l = 0;
            for (; nm[l] && l < 63; l++) name[l] = (char)nm[l];
            name[l] = 0;
            if ((attr & 0x10) || l < 5 || !sieq(name + l - 4, ".tap")) continue;
            EFI_FILE *f;
            if (dir->Open(dir, &f, nm, 1, 0)) continue;
            u64 fsz = 0;
            f->SetPosition(f, ~0ull);
            f->GetPosition(f, &fsz);
            f->SetPosition(f, 0);
            void *buf = 0;
            if (fsz && fsz < (64u << 20) && !BS->AllocatePool(EfiLoaderData, fsz, &buf)) {
                UINTN got = fsz;
                if (!f->Read(f, &got, buf)) tapp_install(buf, (u32)got, name);
                BS->FreePool(buf);
            }
            f->Close(f);
        }
        dir->Close(dir);
        if (!root->Open(root, &dir, L"\\TANDEM\\PROGRAMS", 1, 0)) {
            int d = fs_new(0, "Programs", 1, 0);
            load_dir(dir, d, 0);
            dir->Close(dir);
            d = fs_child(d, "Dock.txt");
            if (d > 0 && fs[d].data) prog_dock(fs[d].data);
        }
        if (!root->Open(root, &dir, L"\\TANDEM\\ETC", 1, 0)) { int d = fs_resolve("/etc", 0), k = nprog; load_dir(dir, d < 0 ? fs_new(0, "etc", 1, 0) : d, 0); nprog = k; dir->Close(dir); }
        root->Close(root);
    }
    BS->FreePool(hs);
    klog("apps: %d Tandem app(s) installed, %d program file(s) in /Programs", tapp_count(), nprog);
}

static EFI_HANDLE s_img;
static void s_log(void) { klog("Tandem OS UEFI-hosted: %s, screen %dx%d%s%s, serial:%s", plat_name(), W, H, big ? " at 2x" : "", bltmode ? " blt" : " linear fb", sio ? "yes" : "no"); }
static void s_disk(void) { test_fault("startup drive"); bootdev = disk_init(s_img, ST); }
void trap_off(void);
int wifi_stop(void);
int kernel_start(const u8 *p, u32 n) {                                       /* load another Tandem from memory and hand the computer over */
    EFI_HANDLE h = 0;
    if (BS->LoadImage(0, self, 0, (void *)p, n, &h) || !h) return 0;
    klog("starting another kernel");
    disk_sync(); tb_sleep(); wifi_stop();
    for (int i = 0; i < 24; i++) if (hp[i].state == 1) hp[i].io->AsyncInterrupt(hp[i].io, hp[i].ep, 0, 0, 0, 0, 0);
    if (nic) { nic->Shutdown(nic); nic->Stop(nic); nic = 0; }
    BS->SetTimer(tick_ev, 0, 0);
#if defined(__x86_64__)
    trap_off();
#endif
    BS->StartImage(h, 0, 0);
    for (;;) ;
}
EFI_STATUS efi_main(EFI_HANDLE img, EFI_SYSTEM_TABLE *st) {
    self = img;
    ST = st;
    BS = st->BootServices;
    { void cores_firmware(EFI_SYSTEM_TABLE *); cores_firmware(st); }
    BS->SetWatchdogTimer(0, 0, 0, 0);
    EFI_GUID gs = GUID_SERIAL_IO, gg = GUID_GOP;
    BS->LocateProtocol(&gs, 0, (void **)&sio);
    (void)guid_eq;

    /* counter frequency */
#if defined(__aarch64__)
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(cfreq));
#else
    u64 a = cycles();
    BS->Stall(50000);
    cfreq = (cycles() - a) * 20;
#endif
    if (!cfreq) cfreq = 1000000;
    c0 = cycles();
    BS->CreateEvent(EVT_TIMER, 0, 0, 0, &tick_ev);
    BS->SetTimer(tick_ev, TimerPeriodic, 100000);

    /* display: prefer 1280x800 / 1024x768-ish modes, keep the firmware's if it is already sensible */
    if (BS->LocateProtocol(&gg, 0, (void **)&gop) || !gop) {
        st->ConOut->OutputString(st->ConOut, L"Tandem OS: no graphics output protocol on this machine.\r\n");
        return 1;
    }
    u32 best = gop->Mode->Mode;
    int bscore = -1;
    for (u32 m = 0; m < gop->Mode->MaxMode; m++) {
        UINTN sz;
        EFI_GOP_MODE_INFO *inf;
        if (gop->QueryMode(gop, m, &sz, &inf)) continue;
        int w = inf->HorizontalResolution, h = inf->VerticalResolution, sc;
        if (w < 800 || h < 600) continue;
        sc = w == 1280 && h == 800 ? 1000 : w == 1024 && h == 768 ? 900 : w <= 1920 ? 500 + w / 8 : 100;
#ifdef TEST_MODE                  /* for tests: a screen of exactly this width */
        if (w == TEST_MODE) sc = 9999;
#endif
        if (sc > bscore) { bscore = sc; best = m; }
    }
    if (best != gop->Mode->Mode) gop->SetMode(gop, best);
    EFI_GOP_MODE_INFO *inf = gop->Mode->Info;
    fbd = (u32 *)gop->Mode->FrameBufferBase;
    fbstride = inf->PixelsPerScanLine;
    bltmode = !fbd || inf->PixelFormat > 1;
#ifdef TEST_BLT
    bltmode = 1;
#endif
    big = inf->HorizontalResolution >= 2400 && inf->VerticalResolution >= 1300;
    int sw = (int)inf->HorizontalResolution >> big, sh = (int)inf->VerticalResolution >> big;
    swaprb = inf->PixelFormat == 0;

    /* memory: total from the memory map, heap from AllocatePages */
    UINTN msz = 0, key, dsz;
    u32 dver;
    BS->GetMemoryMap(&msz, 0, &key, &dsz, &dver);
    msz += 8192;
    void *map;
    BS->AllocatePool(EfiLoaderData, msz, &map);
    if (BS->GetMemoryMap(&msz, map, &key, &dsz, &dver) == EFI_SUCCESS) {
        u64 tot = 0;
        for (UINTN i = 0; i < msz / dsz; i++) {
            EFI_MEMORY_DESCRIPTOR *d = (EFI_MEMORY_DESCRIPTOR *)((u8 *)map + i * dsz);
            if (d->Type >= EfiLoaderCode && d->Type <= EfiConventionalMemory && d->Type != EfiRuntimeServicesCode && d->Type != EfiRuntimeServicesData)
                tot += d->NumberOfPages << 12;
        }
        mem_total = tot > 0xFFFFFFFFull ? 0xFFF00000u : (u32)tot;
    }
    u64 want = inf->HorizontalResolution * (u64)inf->VerticalResolution * 4 * 3 + (96ull << 20);
    if (want < mem_total / 2) want = mem_total / 2;
    if (want > (1536ull << 20)) want = 1536ull << 20;                       /* Java alone takes 700 MB */
    u64 heap = 0;
    while (want >= (48ull << 20) && BS->AllocatePages(AllocateAnyPages, EfiLoaderData, want >> 12, &heap)) want /= 2;
    if (!heap) { st->ConOut->OutputString(st->ConOut, L"Tandem OS: not enough memory.\r\n"); return 1; }
    heap_init((uptr)heap, (uptr)(heap + want));
    mem_top = (u32)(heap + want);

    cpu_detect();
    if (big) bigbuf = kmalloc((u32)sw * 2 * 64 * 4);
    gfx_init(sw, sh);
    update_ticks();
    trap_init(img, st);
    s_img = img;
    { const CHAR16 *v = st->FirmwareVendor; apple = v && v[0] == 'A' && v[1] == 'p' && v[2] == 'p' && v[3] == 'l' && v[4] == 'e'; }
#ifdef TEST_APPLE
    apple = 1;
#endif
    if (!boot_step("serial port", s_log)) sio = 0;
    boot_step("startup drive", s_disk);
#ifdef TEST_FAULT
    if (TEST_FAULT & 256) {                                                   /* like firmware asking for a register that isn't there, from outside the kernel */
        static const u8 code[] = {0x48, 0xBA, 1, 2, 3, 4, 5, 6, 7, 8, 0xB9, 2, 8, 0, 0, 0x0F, 0x32, 0x48, 0x09, 0xD0, 0xC3};
        void *m = 0; BS->AllocatePool(EfiLoaderCode, 64, &m); memcpy(m, code, sizeof code);
        klog("msr test: %x", (u32)((u64 (*)(void))m)());
    }
#if defined(__x86_64__)
    if (TEST_FAULT & 1024) {                                                  /* sandboxed code tripping 5000 times, answered by the firmware each time */
        extern u64 test_ring3, test_gps;
        static const u8 code[] = {0xB9, 0x88, 0x13, 0, 0, 0x48, 0xA1, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xFF, 0xC9, 0x75, 0xF2, 0xC3};
        void *m = 0; BS->AllocatePool(EfiLoaderCode, 64, &m); memcpy(m, code, sizeof code); test_ring3 = (u64)(uptr)m; ((void (*)(void))m)();
        klog("sandbox test: %u trips answered, %d noted", (u32)test_gps, step_skips());
    }
#endif
    if (TEST_FAULT & 512) {                                                   /* a real crash outside the kernel and outside every step */
        static const u8 code[] = {0x48, 0xA1, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xAF, 0xC3};
        void *m = 0; BS->AllocatePool(EfiLoaderCode, 64, &m); memcpy(m, code, sizeof code); ((u64 (*)(void))m)();
    }
#endif
    probe_init(st, bootdev); { void usbser_init(void *); usbser_init(st); }
    wifi_init(st, bootdev);
    { void tbhw_init(EFI_SYSTEM_TABLE *); tbhw_init(st); }
#ifdef TEST_APPLE
    fake_mouse();
#endif
    if (!boot_step("firmware mice", fw_pointers)) nfsp = nfap = 0;
    if (!apple) boot_step("USB devices", hid_scan);
    klog("input: %d USB pointer(s), %d firmware pointer(s)", usbptrs, nfsp + nfap);
    tandem_main();
    return 0;
}

/* a drive next to Tandem's own (a folder given to a container, for example): all its files into a folder here */
static int site_dir(EFI_FILE *dir, int to, int depth, u32 *left) {
    int n = 0; u8 *info = kmalloc(1024); if (!info) return 0;
    for (int g = 0; g < 2000; g++) {
        UINTN sz = 1024; if (dir->Read(dir, &sz, info) || !sz) break; u64 attr = *(u64 *)(info + 72); CHAR16 *q = (CHAR16 *)(info + 80); char nm[64]; int l = 0; for (; q[l] && l < 63; l++) nm[l] = q[l] < 128 ? (char)q[l] : '_'; nm[l] = 0; if (nm[0] == '.' || !l || attr & 8) continue; EFI_FILE *f; if (dir->Open(dir, &f, q, 1, 0)) continue;
        if (attr & 0x10) { int d = depth < 8 ? fs_new(to, nm, 1, 0) : -1; if (d > 0) n += site_dir(f, d, depth + 1, left); f->Close(f); continue; }
        u64 len = *(u64 *)(info + 8); if (len <= *left && len < 256u << 20) { char *b = kmalloc((u32)len + 1); u64 at = 0; if (b) { while (at < len) { UINTN got = len - at; if (f->Read(f, &got, b + at) || !got) break; at += got; } int k = at == len ? fs_new(to, nm, 0, "") : -1; if (k > 0) { b[len] = 0; kfree(fs[k].data); fs[k].data = b; fs[k].len = (int)len; fs[k].cap = 0; *left -= (u32)len; n++; } else kfree(b); } } f->Close(f);
    }
    kfree(info); return n;
}
int plat_site(const char *folder) {
    EFI_GUID gs = GUID_SFS; UINTN n = 0; EFI_HANDLE *hs = 0; int got = 0, to = fs_resolve(folder, 0); u32 left = heap_total() / 3; if (to < 0) to = fs_new(fs_resolve("/Users/clawd", 0), "Sites", 1, 0); if (to <= 0) return 0; if (!BS->LocateHandleBuffer(0, 0, 0, &n, &hs) && hs) { for (UINTN i = 0; i < n; i++) BS->ConnectController(hs[i], 0, 0, 1); BS->FreePool(hs); }      /* fast-booting firmware leaves drives asleep it didn't start from */
    n = 0; hs = 0; if (BS->LocateHandleBuffer(2, &gs, 0, &n, &hs) || !hs) return 0;
    for (UINTN i = 0; i < n && !got; i++) { EFI_SFS *s; EFI_FILE *root, *t; if (hs[i] == bootdev || BS->HandleProtocol(hs[i], &gs, (void **)&s) || s->OpenVolume(s, &root)) continue; if (!root->Open(root, &t, L"\\TANDEM", 1, 0)) t->Close(t); else if (!root->Open(root, &t, L"\\EFI", 1, 0)) t->Close(t); else got = site_dir(root, to, 0, &left); root->Close(root); }
    BS->FreePool(hs); return got;
}
