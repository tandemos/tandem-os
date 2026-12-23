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
void hw_report(Sb *o) {
    EFI_HANDLE *h;
    UINTN n;
    char v[40];
    int k = 0;
    for (const CHAR16 *s = ST->FirmwareVendor; s && *s && k < 39; s++) v[k++] = *s < 127 ? (char)*s : '?';
    v[k] = 0;
    sb_add(o, "Tandem " TANDEM_VERSION " " TANDEM_ARCH " hardware report\n"); model(o);
    sb_fmt(o, "\n%s, %u MB, firmware %s %x, UEFI %u.%u\nscreen %dx%d\n", cpu_brand, mem_total >> 20, v, ST->FirmwareRevision, ST->Hdr.Revision >> 16, (ST->Hdr.Revision & 0xFFFF) / 10, W, H);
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
        EFI_USB_IO *u; u8 dd[18] = {0}; EFI_USB_IF_DESC id = {0};
        if (BS->HandleProtocol(h[i], &gu, (void **)&u)) continue;
        ((EFI_STATUS (*)(EFI_USB_IO *, void *))u->GetDeviceDescriptor)(u, dd);
        u->GetInterfaceDescriptor(u, &id);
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
void hw_wifi(Sb *o) {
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
