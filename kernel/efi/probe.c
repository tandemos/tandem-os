/* Tandem OS - the "hardware" command: what is in this computer and what the firmware lets us reach. It only looks: nothing
 * on any device is changed, except that "hardware wifi" points the chip's register window at the part it reads. Meant for writing drivers from a report, so it leaves out serial numbers and full network
 * addresses. "hardware save" also puts it on the drive Tandem started from, as \TANDEM\HARDWARE.TXT. */
#include "../os.h"
#include "../../ccl/efi.h"

static EFI_SYSTEM_TABLE *ST;
static EFI_BOOT_SERVICES *BS;
static EFI_HANDLE bootdev;
static EFI_GUID gpci = {0x4cf5b200, 0x68b8, 0x4ca5, {0x9e, 0xec, 0xb2, 0x3e, 0x3f, 0x50, 0x02, 0x9a}};
static EFI_GUID gdp = {0x09576e91, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}};
static EFI_GUID gsmb = {0xeb9d2d31, 0x2d88, 0x11d3, {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};

void probe_init(EFI_SYSTEM_TABLE *st, EFI_HANDLE dev) { ST = st; BS = st->BootServices; bootdev = dev; }

static UINTN handles(EFI_GUID *g, EFI_HANDLE **h) { UINTN n = 0; *h = 0; return BS->LocateHandleBuffer(2, g, 0, &n, h) || !*h ? 0 : n; }
static void path(Sb *o, EFI_HANDLE h) {                                      /* where a device sits, as type.subtype and the few numbers that matter */
    u8 *p;
    if (BS->HandleProtocol(h, &gdp, (void **)&p) || !p) return;
    for (int k = 0, i = 0; k < 16 && p[i] != 0x7F; k++) {
        int l = p[i + 2] | p[i + 3] << 8;
        if (l < 4) return;
        if (p[i] == 1 && p[i + 1] == 1) sb_fmt(o, "/pci%x.%x", p[i + 5], p[i + 4]);
        else if (p[i] == 3 && p[i + 1] == 5) sb_fmt(o, "/usb%d.%d", p[i + 4], p[i + 5]);
        else sb_fmt(o, "/%d.%d", p[i], p[i + 1]);
        i += l;
    }
}
static void model(Sb *o) {                                                   /* maker and model from SMBIOS, not the serial number next to them */
    for (UINTN i = 0; i < ST->NumberOfTableEntries; i++) {
        if (memcmp(&ST->ConfigurationTable[i].VendorGuid, &gsmb, 16)) continue;
        const u8 *e = ST->ConfigurationTable[i].VendorTable;
        if (memcmp(e, "_SM_", 4)) return;
        const u8 *p = (const u8 *)(uptr)(e[24] | e[25] << 8 | e[26] << 16 | (u32)e[27] << 24), *end = p + (e[22] | e[23] << 8);
        while (p + 4 < end && p[1] >= 4) {
            const char *s = (const char *)p + p[1];
            for (int k = 1; *s && s < (const char *)end; k++) { if (p[0] == 1 && (k == p[4] || k == p[5])) sb_fmt(o, "%s ", s); s += slen(s) + 1; }
            if (p[0] == 1) return;
            p = (const u8 *)s + (s == (const char *)p + p[1] ? 2 : 1);
        }
        return;
    }
}
static const char *known(u32 id, u32 cls) {
    static const struct { u32 id; const char *n; } K[] = {{0x106b1801, "Apple T2 bridge (keyboard, trackpad, Touch Bar, sound)"}, {0x106b1802, "Apple T2 secure enclave"}, {0x106b1803, "Apple T2 sound"}, {0x106b2005, "Apple SSD"}, {0x14e44464, "Broadcom Wi-Fi BCM4364"}, {0x14e44488, "Broadcom Wi-Fi BCM4377"}, {0x14e44425, "Broadcom Wi-Fi BCM4378"}, {0x14e45fa0, "Broadcom Bluetooth BCM4377"}, {0x14e443ba, "Broadcom Wi-Fi BCM43602"}, {0x14e443dc, "Broadcom Wi-Fi BCM4355"}};
    for (int i = 0; i < (int)(sizeof K / sizeof K[0]); i++) if (K[i].id == id) return K[i].n;
    switch (cls >> 8) {
    case 0x0100: case 0x0106: case 0x0108: return "disk"; case 0x0200: return "network"; case 0x0280: return "Wi-Fi or other network"; case 0x0300: case 0x0302: case 0x0380: return "graphics";
    case 0x0401: case 0x0403: return "sound"; case 0x0604: return "bridge"; case 0x0C03: return "USB controller"; case 0x0880: return "system device"; case 0x0C80: return "serial bus";
    }
    return "";
}
/* can this processor run a virtual machine at full speed, and did the firmware leave that on? Only reads. */
#if defined(__x86_64__)
static u64 msr_(u32 r) { u32 a, d; __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(r)); return (u64)d << 32 | a; }
static void virt(void *x) {
    Sb *o = x; u32 a = 0, b, c = 0, d; __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d)); int intel = b == 0x756E6547; a = 1; c = 0; __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d)); (void)d;
    if (!intel || !(c >> 5 & 1)) { sb_add(o, "virtual machines: not with VT-x\n"); return; }
    u64 f = msr_(0x3A), v = msr_(0x480), p = msr_(0x482), q = p >> 63 ? msr_(0x48B) : 0, e = q >> 33 & 1 || q >> 37 & 1 ? msr_(0x48C) : 0;
    sb_fmt(o, "virtual machines: VT-x is %s (%x)\n    basic %08x%08x primary %08x%08x second %08x%08x ept %08x%08x\n", !(f & 1) ? "not locked, Tandem can switch it on" : f & 4 ? "on" : "locked off by the firmware", (u32)f, (u32)(v >> 32), (u32)v, (u32)(p >> 32), (u32)p, (u32)(q >> 32), (u32)q, (u32)(e >> 32), (u32)e);
}
#else
static void virt(void *x) { sb_add(x, "virtual machines: VT-x is for Intel\n"); }
#endif
static void report(void *x) {
    Sb *o = x;
    EFI_HANDLE *h;
    UINTN n;
    char v[40];
    int k = 0;
    for (const CHAR16 *s = ST->FirmwareVendor; s && *s && k < 39; s++) v[k++] = *s < 127 ? (char)*s : '?';
    v[k] = 0;
    sb_add(o, "Tandem " TANDEM_VERSION " " TANDEM_ARCH " hardware report\n"); model(o);
    sb_fmt(o, "\n%s, %u MB, firmware %s %x, UEFI %u.%u\nscreen %dx%d\n", cpu_brand, mem_total >> 20, v, ST->FirmwareRevision, ST->Hdr.Revision >> 16, (ST->Hdr.Revision & 0xFFFF) / 10, W, H);
    if (!guard("the virtual machine check", virt, o)) sb_add(o, "virtual machines: the check failed\n");
    n = handles(&gpci, &h);
    sb_fmt(o, "\nPCI (%u)\n", (u32)n);
    for (UINTN i = 0; i < n; i++) {
        void **io; u32 c[16]; UINTN sg = 0, b = 0, d = 0, f = 0;
        if (BS->HandleProtocol(h[i], &gpci, (void **)&io)) continue;
        if (((EFI_STATUS (*)(void *, u32, u32, UINTN, void *))io[6])(io, 2, 0, 16, c)) continue;
        ((EFI_STATUS (*)(void *, UINTN *, UINTN *, UINTN *, UINTN *))io[14])(io, &sg, &b, &d, &f);
        u32 id = c[0] << 16 | c[0] >> 16, cls = c[2] >> 8;
        sb_fmt(o, "%02x:%02x.%u %04x:%04x class %06x cmd %x %s\n", (u32)b, (u32)d, (u32)f, id >> 16, id & 0xFFFF, cls, c[1] & 0xFFFF, known(id, cls));
        if (id >> 16 == 0x106b || id >> 16 == 0x14e4 || cls >> 16 == 4) sb_fmt(o, "    bars %x %x %x %x %x %x sub %x\n", c[4], c[5], c[6], c[7], c[8], c[9], c[11]);
    }
    if (h) BS->FreePool(h);
    EFI_GUID gu = GUID_USB_IO, gsp = GUID_SIMPLE_POINTER, gap = GUID_ABSOLUTE_POINTER, gsn = GUID_SNP;
    n = handles(&gu, &h);
    sb_fmt(o, "\nUSB interfaces the firmware shows (%u)\n", (u32)n);
    for (UINTN i = 0; i < n; i++) {
        EFI_USB_IO *u; static u8 dd[256]; static union { EFI_USB_IF_DESC d; u8 room[256]; } ud; memset(dd, 0, 18); memset(&ud, 0, sizeof ud);
        if (BS->HandleProtocol(h[i], &gu, (void **)&u)) continue;
        ((EFI_STATUS (*)(EFI_USB_IO *, void *))u->GetDeviceDescriptor)(u, dd);
        u->GetInterfaceDescriptor(u, &ud.d); EFI_USB_IF_DESC id = ud.d;
        sb_fmt(o, "%04x:%04x if %d class %d.%d.%d eps %d ", dd[8] | dd[9] << 8, dd[10] | dd[11] << 8, id.InterfaceNumber, id.InterfaceClass, id.InterfaceSubClass, id.InterfaceProtocol, id.NumEndpoints);
        path(o, h[i]); sb_add(o, "\n");
    }
    if (h) BS->FreePool(h);
    for (int q = 0; q < 3; q++) {
        n = handles(q == 0 ? &gsp : q == 1 ? &gap : &gsn, &h);
        sb_fmt(o, "\n%s (%u)\n", q == 0 ? "Firmware mice" : q == 1 ? "Firmware touch or tablets" : "Network cards the firmware drives", (u32)n);
        for (UINTN i = 0; i < n; i++) {
            EFI_SNP *s;
            if (q == 2 && !BS->HandleProtocol(h[i], &gsn, (void **)&s)) sb_fmt(o, "maker %02x:%02x:%02x cable %d ", s->Mode->CurrentAddress[0], s->Mode->CurrentAddress[1], s->Mode->CurrentAddress[2], s->Mode->MediaPresentSupported ? s->Mode->MediaPresent : -1);
            if (h[i] == ST->ConsoleInHandle) sb_add(o, "(console)"); else path(o, h[i]);
            sb_add(o, "\n");
        }
        if (h) BS->FreePool(h);
    }
}
/* First contact with a Broadcom Wi-Fi chip: which one it is, and which module, which decides the settings file it needs.
 * Its registers are behind a 4 KB window at the start of BAR 0; config register 0x80 says what the window shows. */
static void wifi(void *x) {
    Sb *o = x;
    typedef EFI_STATUS (*Mm)(void *, u32, u8, u64, UINTN, void *);
    typedef EFI_STATUS (*Cf)(void *, u32, u32, UINTN, void *);
    EFI_HANDLE *h;
    UINTN n = handles(&gpci, &h);
    int found = 0;
    for (UINTN i = 0; i < n && !found; i++) {
        void **io; u32 id = 0, cls = 0, cmd = 0, was = 0, win = 0x18000000, back = 0, v = 0;
        if (BS->HandleProtocol(h[i], &gpci, (void **)&io)) continue;
        Mm rd = (Mm)io[2]; Cf cr = (Cf)io[6], cw = (Cf)io[7];
        if (cr(io, 2, 0, 1, &id) || (id & 0xFFFF) != 0x14e4 || cr(io, 2, 8, 1, &cls) || cls >> 16 != 0x0280) continue;
        found = 1;
        cr(io, 2, 4, 1, &cmd);
        sb_fmt(o, "Broadcom %04x, cmd %x\n", id >> 16, cmd & 0xFFFF);
        if (!(cmd & 2)) { u32 c = (cmd & 0xFFFF) | 2; ((Cf)io[7])(io, 1, 4, 1, &c); sb_add(o, "It was asleep; memory access switched on.\n"); }
        cr(io, 2, 0x80, 1, &was); cw(io, 2, 0x80, 1, &win); cr(io, 2, 0x80, 1, &back);
        if (back != win) { sb_fmt(o, "The window doesn't move (%x).\n", back); break; }
        if (rd(io, 2, 0, 0, 1, &v) || v == 0xFFFFFFFF) sb_fmt(o, "No answer from its registers (%x).\n", v);
        else {
            sb_fmt(o, "It answers: chip %x revision %u package %u\n", v & 0xFFFF, v >> 16 & 15, v >> 20 & 15);
            u8 t[0x164 + 1];                                                 /* its write-once memory. Only the module description is shown: the rest has addresses and serial numbers */
            int ok = 1, said = 0;
            for (int k = 0; k < 0x164 && ok; k += 2) { u16 w = 0; ok = !rd(io, 1, 0, 0x8c0 + (u32)k, 1, &w); t[k] = (u8)w; t[k + 1] = (u8)(w >> 8); }
            t[0x164] = 0;
            for (int k = 0; ok && k + 2 < 0x164 && !said; k++) {
                if (t[k] != 'M' || t[k + 1] != '=') continue;
                char m[40]; int l = 0, e = k;
                while (e < 0x164 && l < 39 && t[e] >= 32 && t[e] < 127) m[l++] = (char)t[e++];
                m[l] = 0;
                sb_fmt(o, "Module: %s\n", m); said = 1;
            }
            if (!said) sb_add(o, "Module: not found where it was expected\n");
        }
        cw(io, 2, 0x80, 1, &was);                                            /* back as it was */
    }
    if (h) BS->FreePool(h);
    if (!found) sb_add(o, "No Broadcom Wi-Fi chip here.\n");
}
int hw_save(const char *s, int n) {                                          /* 1 if it is on the drive, read back and equal */
    typedef EFI_STATUS (*Wr)(EFI_FILE *, UINTN *, const void *);
    typedef EFI_STATUS (*Fl)(EFI_FILE *);
    static const CHAR16 name[] = L"\\TANDEM\\HARDWARE.TXT";
    EFI_GUID gs = GUID_SFS;
    EFI_SFS *fs_;
    EFI_FILE *root, *f;
    UINTN len = (UINTN)n;
    if (!bootdev || BS->HandleProtocol(bootdev, &gs, (void **)&fs_) || fs_->OpenVolume(fs_, &root)) return 0;
    if (!root->Open(root, &f, name, 3, 0)) ((Fl)f->Delete)(f);               /* an older report */
    if (root->Open(root, &f, name, 0x8000000000000003ull, 0)) { root->Close(root); return 0; }
    int ok = !((Wr)f->Write)(f, &len, s) && len == (UINTN)n && !((Fl)f->Flush)(f);
    f->Close(f);
    char *b = kmalloc((u32)n + 1);
    UINTN got = (UINTN)n;
    ok = ok && b && !root->Open(root, &f, name, 1, 0);
    if (ok) { ok = !f->Read(f, &got, b) && got == (UINTN)n && !memcmp(b, s, (size_t)n); f->Close(f); }
    kfree(b);
    root->Close(root);
    return ok;
}

static void skips(Sb *o) { if (step_skips()) sb_add(o, "\nSkipped because the firmware crashed\n"); for (int i = 0; i < step_skips() && i < 8; i++) sb_fmt(o, "%s\n", step_skip(i)); }
void hw_report(Sb *o) { if (!guard("hardware report", report, o)) sb_add(o, "\n(the firmware crashed here)\n"); skips(o); }
void hw_wifi(Sb *o) { if (!guard("Wi-Fi chip", wifi, o)) sb_add(o, "\n(the firmware crashed here)\n"); skips(o); }
int hw_is(const char *m) { Sb o = {0}; model(&o); int ok = o.b && sstr(o.b, m) != 0; kfree(o.b); return ok; }

/* ---------------------------------------------------------------- the Touch Bar
 * On T2 Macs it is two USB devices inside the T2: 05ac:8302 (the screen and its touches) and 05ac:8102 (its light). The T2 is
 * reached through PCI function 106b:1801, for which Apple's firmware has a driver: the keyboard works that way. */
typedef struct Hc2 {
    EFI_STATUS (*Capability)(struct Hc2 *, u8 *speed, u8 *ports, u8 *is64);
    void *f[9];
    EFI_STATUS (*PortStatus)(struct Hc2 *, u8 port, u16 st[2]);
} Hc2;
static int usb_ids(Sb *o, int all) {                                         /* devices the firmware shows; the count of Touch Bar ones */
    EFI_GUID gu = GUID_USB_IO; EFI_HANDLE *h; UINTN n = handles(&gu, &h); int hits = 0;
    for (UINTN i = 0; i < n; i++) {
        EFI_USB_IO *u; static u8 dd[256];
        if (BS->HandleProtocol(h[i], &gu, (void **)&u)) continue;
        memset(dd, 0, 18); ((EFI_STATUS (*)(EFI_USB_IO *, void *))u->GetDeviceDescriptor)(u, dd);
        u32 v = dd[8] | dd[9] << 8, p = dd[10] | dd[11] << 8;
        int bar = v == 0x05ac && (p == 0x8302 || p == 0x8102); hits += bar;
        if (all || bar) { sb_fmt(o, "  %04x:%04x %d config(s) %s", v, p, dd[17], bar ? "TOUCH BAR " : ""); path(o, h[i]); sb_add(o, "\n"); }
    }
    if (h) BS->FreePool(h);
    return hits;
}
static void hex(Sb *o, const u8 *p, int n) { for (int i = 0; i < n; i++) sb_fmt(o, "%02x%s", p[i], i % 32 == 31 ? "\n" : ""); sb_add(o, "\n"); }
static int tb_keys;
static void tb_talk(Sb *o) {                                                 /* its descriptors, and the switch to F-keys */
    EFI_GUID gu = GUID_USB_IO; EFI_HANDLE *h; UINTN n = handles(&gu, &h);
    for (UINTN i = 0; i < n; i++) {
        EFI_USB_IO *u; static u8 b[2304]; static union { EFI_USB_IF_DESC d; u8 room[256]; } id; u32 st;
        if (BS->HandleProtocol(h[i], &gu, (void **)&u)) continue;
        memset(b, 0, 18); ((EFI_STATUS (*)(EFI_USB_IO *, void *))u->GetDeviceDescriptor)(u, b);
        u32 p = b[10] | b[11] << 8; int nc = b[17];
        if ((b[8] | b[9] << 8) != 0x05ac || (p != 0x8302 && p != 0x8102) || u->GetInterfaceDescriptor(u, &id.d)) continue;
        sb_fmt(o, "%04x interface %d class %d.%d.%d\n", p, id.d.InterfaceNumber, id.d.InterfaceClass, id.d.InterfaceSubClass, id.d.InterfaceProtocol);
        for (int c = 0; c < nc && c < 3 && !id.d.InterfaceNumber; c++) {
            EFI_USB_REQ r = {0x80, 6, (u16)(0x200 + c), 0, 512};
            memset(b, 0, 512); EFI_STATUS e = u->Control(u, &r, EfiUsbDataIn, 1000, b, 512, &st); int l = b[2] | b[3] << 8;
            sb_fmt(o, " config %d (%x): ", c, (u32)e); hex(o, b, l > 512 ? 512 : l);
        }
        if (id.d.InterfaceClass != 3) continue;
        EFI_USB_REQ r = {0x81, 6, 0x2200, id.d.InterfaceNumber, 1024};
        memset(b, 0, 1024); EFI_STATUS e = u->Control(u, &r, EfiUsbDataIn, 1000, b, 1024, &st);
        int l = 1024; while (l && !b[l - 1]) l--;
        sb_fmt(o, " report (%x): ", (u32)e); hex(o, b, l);
        if (!tb_keys || p != 0x8302) continue;
        u32 page = 0, rid = 0; int hit = 0;                                  /* the field with usage 00ff:0004 chooses what the bar shows: 0 esc, 1 F-keys, 2 special keys, 3 off */
        for (int k = 0; k < l && !hit;) {
            u8 t = b[k++]; int s = (t & 3) == 3 ? 4 : t & 3; u32 v = 0;
            for (int q = 0; q < s; q++) v |= (u32)b[k + q] << (q * 8);
            k += s;
            if ((t & 0xFC) == 4) page = v; else if ((t & 0xFC) == 0x84) rid = v;
            else if ((t & 0xFC) == 8 && (s == 4 ? v : page << 16 | v) == 0x00FF0004) {
                for (; k < l; k += ((b[k] & 3) == 3 ? 4 : b[k] & 3) + 1) { u8 m = b[k] & 0xFC; if (m == 0x84) rid = b[k + 1]; if (m == 0x90 || m == 0xB0) { hit = m == 0x90 ? 2 : 3; break; } if (m == 0x80) break; }
            }
        }
        if (!hit) { sb_add(o, " no mode field here\n"); continue; }
        u8 m[2] = {(u8)rid, 1}; EFI_USB_REQ w = {0x21, 9, (u16)(hit << 8 | rid), id.d.InterfaceNumber, (u16)(rid ? 2 : 1)};
        e = u->Control(u, &w, EfiUsbDataOut, 1000, rid ? m : m + 1, rid ? 2 : 1, &st);
        sb_fmt(o, " asked for F-keys: report %u type %d, answer %x\n", rid, hit, (u32)e);
    }
    if (h) BS->FreePool(h);
}
static void tbfind(void *x) {
    Sb *o = x; EFI_HANDLE *h, t2 = 0; UINTN n = handles(&gpci, &h);
    static EFI_GUID g2 = {0x3e745226, 0x9818, 0x45b6, {0xa2, 0xac, 0xd7, 0xcd, 0x0e, 0x8b, 0xa2, 0xbc}};
    for (UINTN i = 0; i < n; i++) { void **io; u32 id = 0; if (!BS->HandleProtocol(h[i], &gpci, (void **)&io) && !((EFI_STATUS (*)(void *, u32, u32, UINTN, void *))io[6])(io, 2, 0, 1, &id) && id == 0x1801106b) t2 = h[i]; }
    if (h) BS->FreePool(h);
    sb_fmt(o, "Tandem " TANDEM_VERSION " Touch Bar search\nT2 bridge: %s\n", t2 ? "found" : "not found");
    n = handles(&g2, &h);
    sb_fmt(o, "USB controllers the firmware drives: %u\n", (u32)n);
    for (UINTN i = 0; i < n; i++) {
        Hc2 *c; u8 sp = 0, ports = 0, w = 0; u16 st[2];
        if (BS->HandleProtocol(h[i], &g2, (void **)&c)) continue;
        path(o, h[i]); EFI_STATUS e = c->Capability(c, &sp, &ports, &w);
        sb_fmt(o, " speed %d ports %d 64-bit %d (%x):", sp, ports, w, (u32)e);
        for (int p = 0; p < ports && p < 32; p++) { st[0] = st[1] = 0; e = c->PortStatus(c, (u8)p, st); if (e || st[0]) sb_fmt(o, " %d=%x/%x%s", p, st[0], st[1], e ? "!" : ""); }
        sb_add(o, "\n");
    }
    if (h) BS->FreePool(h);
    sb_add(o, "Devices now:\n");
    int hits = usb_ids(o, 1);
    if (t2 && !hits) {
        EFI_STATUS e = BS->ConnectController(t2, 0, 0, 1);
        for (int i = 0; i < 20; i++) BS->Stall(50000);
        sb_fmt(o, "Asked the firmware to look at the T2 again (%x):\n", (u32)e);
        hits = usb_ids(o, 1);
    }
    sb_add(o, hits ? "THE TOUCH BAR IS THERE\n" : "The firmware doesn't show the Touch Bar.\n");
    if (hits) tb_talk(o);
}
void tb_find(Sb *o, int keys) { tb_keys = keys; if (!guard("Touch Bar", tbfind, o)) sb_add(o, "\n(the firmware crashed here)\n"); skips(o); }

/* ---------------------------------------------------------------- the battery
 * On Macs a chip called the SMC looks after it, and Apple's firmware has a protocol that asks it by four-letter keys. Reading
 * only: nothing is ever written to it. Other laptops keep theirs behind ACPI, which Tandem can't read yet. */
typedef struct Smc {
    u64 rev;
    EFI_STATUS (*Read)(struct Smc *, u32 key, u8 size, u8 *v);
    void *f[4];
    EFI_STATUS (*Info)(struct Smc *, u32 key, u8 *size, u32 *type, u8 *attr);
} Smc;
#ifdef BAT_TEST                                                              /* a pretend SMC: 23% and falling, then charging */
static EFI_STATUS fk_info(Smc *s, u32 k, u8 *size, u32 *t, u8 *a) { *t = *a = 0; *size = (k & 0xFF) == 'n' || (k & 0xFF) == 'P' ? 1 : 2; return k == ('B' << 24 | '0' << 16 | 'A' << 8 | 'C') ? 14 : 0; }
static EFI_STATUS fk_read(Smc *s, u32 k, u8 n, u8 *v) {
    int up = ticks / 100, chg = up > 60, pc = chg ? 80 : 23 - up / 10;
    if (n == 1) { v[0] = (k & 0xFF) == 'n' ? (chg ? 0x43 : 0x40) : !chg; return 0; }
    int x = (k & 0xFF) == 'M' ? pc * 50 : (k & 0xFFFF) == ('F' << 8 | 'C') ? 5000 : BAT_TEST == 2 ? 0 : pc;    /* 2: no direct percentage, so it has to be worked out */
    v[0] = (u8)(x >> 8); v[1] = (u8)x; return 0;
}
static Smc fake = {0x33, fk_read, {0}, fk_info};
#endif
static Smc *smc;
static u32 plugt;                                                            /* when the charger went in */
static int bat_pc = -1, bat_st, bat_dead;                                    /* bat_st: 0 on battery, 1 plugged in, 2 charging */
static int key(const char *k, u8 v[2]) {                                     /* how many bytes it has: 1 or 2, or 0 if there is no such key */
    u32 id = (u32)k[0] << 24 | (u32)k[1] << 16 | (u32)k[2] << 8 | (u32)k[3], t = 0; u8 n = 0, a = 0, b[32] = {0};
    if (smc->Info(smc, id, &n, &t, &a) || n < 1 || n > 2 || smc->Read(smc, id, n, b)) return 0;
    v[0] = b[0]; v[1] = b[1];
    return n;
}
static void bat_read(void *x) {
    Sb *o = x; u8 v[2]; int pc = -1, full = 0, left = 0, st = 0;
    if (!smc) {
#ifdef BAT_TEST
        smc = &fake;
#else
        static EFI_GUID gsmc = {0x17407e5a, 0xaf6c, 0x4ee8, {0x98, 0xa8, 0x00, 0x21, 0x04, 0x53, 0xcd, 0xd9}};
        EFI_HANDLE *h; UINTN n = handles(&gsmc, &h);
        for (UINTN i = 0; i < n && !smc; i++) if (BS->HandleProtocol(h[i], &gsmc, (void **)&smc)) smc = 0;
        if (h) BS->FreePool(h);
#endif
    }
    if (!smc) { bat_dead = 1; bat_pc = -1; return; }
    if (key("B0FC", v) == 2) full = v[0] << 8 | v[1];
    if (key("B0RM", v) == 2) left = v[0] << 8 | v[1];
    int n = key("BRSC", v);
    if (n == 1) pc = v[0]; else if (n == 2) pc = v[0] && v[1] ? -1 : v[0] + v[1];      /* the percentage is one of the two bytes; notes disagree on which */
    if (o) sb_fmt(o, "SMC protocol %x: BRSC %d bytes %02x %02x, left %d of %d mAh", (u32)smc->rev, n, n ? v[0] : 0, n > 1 ? v[1] : 0, left, full);
    if ((pc < 1 || pc > 100) && full > 0 && left >= 0 && left <= full + full / 10) { pc = (left * 100 + full / 2) / full; if (pc > 100) pc = 100; }
    if (pc < 0 || pc > 100 || (!pc && !full)) pc = -1;
    if (key("BSIn", v)) { st = v[0] & 1 ? 2 : v[0] & 2 ? 1 : 0; if (o) sb_fmt(o, ", BSIn %02x", v[0]); }
    else if (key("BATP", v)) { st = !v[0]; if (o) sb_fmt(o, ", BATP %02x", v[0]); }
    if (o) sb_add(o, "\n");
    static int known;                                                        /* the charger went in or out: show it. There is no sound driver to chime with */
    if (known && pc >= 0 && !st != !bat_st) {
        static const char *const in[] = {"Mmm, electricity!", "Power! I feel tingly.", "Snack time for the battery!"}; static int k;
        if (st) { plugt = ticks | 1; clawd_say(in[k++ % 3], 4); } else { plugt = 0; clawd_say(pc <= 20 ? "Hey! We still needed that!" : "Running on battery now.", 4); }
    }
    if (pc >= 0) known = 1;
    if (pc != bat_pc || st != bat_st) redraw = 1;
    bat_pc = pc; bat_st = st;
}
int battery(int *st) { *st = bat_st; return bat_pc; }                        /* percent, or -1 if there is none we can read */
void bat_tick(void) {
    static u32 last; static int first = 1;
    if (bat_dead || (!first && ticks - last < 200)) return;                  /* every 2 seconds, so plugging in shows at once */
    first = 0; last = ticks;
    if (!guard("battery", bat_read, 0)) { bat_dead = 1; bat_pc = -1; redraw = 1; }
}
void bat_osd(void) {                                                         /* a battery that fills up, for two and a half seconds */
    u32 t = ticks - plugt;
    if (!plugt || t > 250 || bat_pc < 0) return;
    int a = t < 20 ? (int)t * 12 : t > 220 ? (int)(250 - t) * 8 : 240, x = W / 2 - 110, y = H / 2 - 80, f = t < 90 ? bat_pc * (int)t / 90 : bat_pc; char b[24];
    rrecta(x, y, 220, 160, 22, 0x1E1A22, a * 230 / 240);
    if (a > 120) {
        rrect(x + 46, y + 34, 118, 58, 12, 0xFFFFFF); rrect(x + 50, y + 38, 110, 50, 9, 0x1E1A22); rrect(x + 167, y + 52, 8, 22, 3, 0xFFFFFF);
        if (f > 3) rrect(x + 54, y + 42, 102 * f / 100, 42, f > 12 ? 6 : 1, 0x4CB944);
        for (int i = 0; i < 26; i++) { int l = i < 13 ? 10 - i * 10 / 13 : 0, w = i < 13 ? 4 + i * 10 / 13 : 14 - (i - 13); hline(x + 98 + (i < 13 ? l : 0), y + 50 + i, w, 0xFFFFFF); }
        fmt(b, sizeof b, "Charging, %d%%", bat_pc); textc(W / 2, y + 116, b, 0xFFFFFF);
    }
    redraw = 1;
}
void bat_report(Sb *o) {
    Sb raw = {0};
    if (!guard("battery", bat_read, &raw)) { bat_dead = 1; bat_pc = -1; redraw = 1; sb_add(o, "(the firmware crashed here)\n"); }
    if (bat_pc >= 0) sb_fmt(o, "Battery: %d percent, %s\n", bat_pc, bat_st == 2 ? "charging" : bat_st ? "plugged in" : "on battery");
    else sb_add(o, smc ? "This Mac didn't tell its battery's charge.\n" : "No battery Tandem can read. It works on MacBooks; other laptops aren't supported yet.\n");
    if (raw.b) sb_add(o, raw.b);
    kfree(raw.b);
}

/* ---------------------------------------------------------------- graphics cards. Tandem draws with the processor into the screen the card's own firmware
 * set up, which works with every maker. There are no 3D drivers; this says honestly what is there. Names: /etc/gpus.txt (tools/gpulist.py) */
static int gpu_name(u32 id, char *o, int on) {
    static const struct { u32 id; const char *n; } K[] = {{0x80863ea5, "Iris Plus 655"}, {0x80863ea6, "Iris Plus 645"}, {0x80863e9b, "UHD 630"}, {0x80868a53, "Iris Plus"}, {0x80869a49, "Iris Xe"}, {0x12341111, "virtual screen (QEMU)"}, {0x1af41050, "virtual screen (virtio)"}};
    for (u32 q = 0; q < sizeof K / sizeof *K; q++) if (K[q].id == id) { scpy(o, K[q].n, on); return 1; }
    char key[10]; fmt(key, sizeof key, "%08x", id); int f = fs_resolve("/etc/gpus.txt", 0);
    for (const char *p = f > 0 ? fs[f].data : 0; p && *p;) { if (!sncmp(p, key, 8) && p[8] == ' ') { int k = 0; for (p += 9; *p && *p != '\n' && k < on - 1; p++) o[k++] = *p; o[k] = 0; return 1; } while (*p && *p != '\n') p++; if (*p) p++; }
    o[0] = 0; return 0;
}
void gpu_describe(Sb *o) {
    EFI_HANDLE *h; UINTN n = handles(&gpci, &h); int k = 0, big3 = 0;
    for (UINTN i = 0; i < n; i++) {
        void **io; u32 c[4]; char nm[80];
        if (BS->HandleProtocol(h[i], &gpci, (void **)&io) || ((EFI_STATUS (*)(void *, u32, u32, UINTN, void *))io[6])(io, 2, 0, 4, c) || c[2] >> 24 != 3) continue;
        u32 id = c[0] << 16 | c[0] >> 16, v = id >> 16; gpu_name(id, nm, sizeof nm); big3 |= v == 0x10de || v == 0x1002;
        sb_fmt(o, "%s%s%s (%04x:%04x)\n", v == 0x10de ? "NVIDIA" : v == 0x1002 ? "AMD" : v == 0x8086 ? "Intel" : "Graphics card", nm[0] ? " " : "", nm[0] ? nm : ", a model Tandem doesn't know", v, id & 0xFFFF); k++;
    }
    if (n) BS->FreePool(h);
    if (!k) sb_add(o, "The firmware shows no graphics card.\n");
    sb_fmt(o, "Screen %dx%d, through the card's own firmware. 3D is drawn by %d processor core%s.\n", W, H, cores(), cores() > 1 ? "s" : ""); if (big3) sb_add(o, "Tandem has no 3D driver for this card, so its own 3D power isn't used.\n");
}

/* the OEM strings of the machine (SMBIOS type 11): how a virtual machine or a container tells the system inside something */
void plat_oem(void (*fn)(const char *)) {
    static const EFI_GUID g3 = {0xf2fd1544, 0x9794, 0x4a2c, {0x99, 0x2e, 0xe5, 0xbb, 0xcf, 0x20, 0xe3, 0x94}}, g2 = {0xeb9d2d31, 0x2d88, 0x11d3, {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};
    for (int want = 0; want < 2; want++) for (UINTN i = 0; i < ST->NumberOfTableEntries; i++) {
        const u8 *e = ST->ConfigurationTable[i].VendorTable, *p, *end; if (memcmp(&ST->ConfigurationTable[i].VendorGuid, want ? &g2 : &g3, 16)) continue; u32 len;
        if (!want && !memcmp(e, "_SM3_", 5)) { p = (const u8 *)(uptr)*(const u64 *)(e + 16); len = *(const u32 *)(e + 12); } else if (want && !memcmp(e, "_SM_", 4)) { p = (const u8 *)(uptr)*(const u32 *)(e + 24); len = *(const u16 *)(e + 22); } else continue; if (!p || len > 1 << 20) continue; end = p + len;
        while (p + 4 < end && p[1] >= 4) { const u8 *s = p + p[1]; int ty = p[0]; if (ty == 127) return; if (s >= end) return; while (s < end && *s) { const u8 *b = s; while (s < end && *s) s++; if (s >= end) return; if (ty == 11) fn((const char *)b); s++; } p = s + (s == p + p[1] ? 2 : 1); }
        return;
    }
}
