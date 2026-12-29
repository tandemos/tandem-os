/* USB mice, tablets and touch screens from any vendor, read by their report descriptors. Used by Tandem (plat_efi.c) and by the bootloader's desktop (ccl/bld.h). */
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
