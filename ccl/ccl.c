/* CCL - the Tandem OS UEFI bootloader.
 * Boots either the Tandem TK kernel (32-bit, Tandem BootInfo protocol) or Apple's
 * open-source XNU kernel (x86_64 Mach-O, boot_args v2 + flattened device tree).
 * Graphical menu on the GOP framebuffer; keys come from UEFI ConIn, which OVMF also
 * feeds from the serial console, so agents can pick an entry by sending "1", "2"... */
#include "efi.h"
#include "font.h"
#if defined(__x86_64__)
#include "tramp.h"
#endif

static EFI_SYSTEM_TABLE *ST;
static EFI_BOOT_SERVICES *BS;
static EFI_HANDLE IMG;
static EFI_GOP *gop;
static u32 *fb, *vfb;          /* fb: CCL's back buffer; vfb: the real framebuffer (or 0 = Blt only) */
static u32 W, H, PITCH, BGR = 1, VSTRIDE, SWAP;
static EFI_SERIAL_IO *sio;
static int ebs_done;

/* ---------------------------------------------------------------- basics */
void *memset(void *d, int c, UINTN n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, UINTN n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memmove(void *d, const void *s, UINTN n) {
    u8 *a = d; const u8 *b = s;
    if (a < b) while (n--) *a++ = *b++;
    else { a += n; b += n; while (n--) *--a = *--b; }
    return d;
}
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, const char *s, int n) { int i = 0; for (; i < n - 1 && s[i]; i++) d[i] = s[i]; d[i] = 0; }
#if defined(__x86_64__)
static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0,%1" ::"a"(v), "Nd"(p)); }
static inline u8 inb(u16 p) { u8 v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline u64 rdtsc(void) { u32 lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((u64)hi << 32) | lo; }
#endif

static void ser(const char *s) {
    if (!ebs_done && sio) {
        char b[200];
        UINTN n = 0;
        for (; *s; s++) { if (*s == '\n') b[n++] = '\r'; b[n++] = *s; if (n > 190) { sio->Write(sio, &n, b); n = 0; } }
        if (n) sio->Write(sio, &n, b);
        return;
    }
#if defined(__x86_64__)
    for (; *s; s++) {
        if (*s == '\n') { int t = 100000; while (t-- && !(inb(0x3FD) & 0x20)) {} outb(0x3F8, '\r'); }
        int t = 100000;
        while (t-- && !(inb(0x3FD) & 0x20)) {}
        outb(0x3F8, *s);
    }
#endif
}
static void hex(char *b, u64 v, int digits) {
    for (int i = digits - 1; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; }
    b[digits] = 0;
}
static void dec(char *b, u64 v) {
    char t[24]; int n = 0;
    do { t[n++] = '0' + v % 10; v /= 10; } while (v);
    for (int i = 0; i < n; i++) b[i] = t[n - 1 - i];
    b[n] = 0;
}
static void logkv(const char *k, u64 v) {
    char b[24];
    ser("[ccl] "); ser(k); ser(" 0x"); hex(b, v, 8); ser(b); ser("\n");
}

/* ---------------------------------------------------------------- graphics */
static inline u32 C(u32 rgb) { return BGR ? rgb : ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF); }
static void rect(int x, int y, int w, int h, u32 c) {
    c = C(c);
    for (int j = y < 0 ? 0 : y; j < y + h && j < (int)H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < (int)W; i++) fb[j * PITCH + i] = c;
}
static u32 mix(u32 a, u32 b, int t) {
    u32 rb = (((a & 0xFF00FF) * t + (b & 0xFF00FF) * (255 - t)) >> 8) & 0xFF00FF;
    u32 g = (((a & 0xFF00) * t + (b & 0xFF00) * (255 - t)) >> 8) & 0xFF00;
    return rb | g;
}
static void grad(u32 top, u32 bot) {
    for (u32 y = 0; y < H; y++) rect(0, y, W, 1, mix(bot, top, (int)(y * 255 / H)));
}
static int isq(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
static void rrect(int x, int y, int w, int h, int r, u32 c) {
    for (int j = 0; j < h; j++) {
        int in = 0;
        int d = j < r ? r - j : (j >= h - r ? j - (h - r - 1) : 0);
        if (d) in = r - isq(r * r - (d - 1) * (d - 1));
        rect(x + in, y + j, w - 2 * in, 1, c);
    }
}
static void text(int x, int y, const char *s, u32 c, int sc) {
    u32 cc = C(c);
    for (; *s; s++, x += 8 * sc) {
        const u8 *g = font8x16 + (u8)*s * 16;
        for (int r = 0; r < 16; r++)
            for (int b = 0; b < 8; b++)
                if (g[r] & (0x80 >> b))
                    for (int a = 0; a < sc; a++)
                        for (int d = 0; d < sc; d++) {
                            int px = x + b * sc + d, py = y + r * sc + a;
                            if (px >= 0 && px < (int)W && py >= 0 && py < (int)H) fb[py * PITCH + px] = cc;
                        }
    }
}
static void textc(int cx, int y, const char *s, u32 c, int sc) { text(cx - slen(s) * 4 * sc, y, s, c, sc); }
static void clawd(int x, int y, int s, int blink) {
    static const char *b[9] = {"..########..", "..########..", "..#E####E#..", "###E####E###", "############",
                               "..########..", "..########..", "..#.#..#.#..", "..#.#..#.#.."};
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 12; c++) {
            char ch = b[r][c];
            if (ch == '.') continue;
            u32 col = r >= 7 ? 0xB55A40 : r >= 5 ? 0xC2654A : 0xD97757;
            if (ch == 'E' && !(blink && r == 2)) col = 0x1F1E1D;
            rect(x + c * s, y + r * s, s, s, col);
        }
}
/* CCL mark: two overlapping chevrons forming a "C" pair */
static void logo(int x, int y, int s) {
    rrect(x, y, 6 * s, 6 * s, s, 0xD97757);
    rrect(x + s, y + s, 4 * s, 4 * s, s / 2 + 1, 0x14111A);
    rect(x + 3 * s, y + 2 * s, 3 * s, 2 * s, 0x14111A);
    rrect(x + 3 * s, y + 3 * s / 2, 5 * s, 5 * s, s, 0x7AA2F7);
    rrect(x + 4 * s, y + 5 * s / 2, 3 * s, 3 * s, s / 2 + 1, 0x14111A);
}

static void gop_init(void) {
    EFI_GUID g = GUID_GOP;
    if (BS->LocateProtocol(&g, 0, (void **)&gop) || !gop) return;
    u32 best = gop->Mode->Mode, bw = 0;
    for (u32 m = 0; m < gop->Mode->MaxMode; m++) {
        UINTN sz; EFI_GOP_MODE_INFO *inf;
        if (gop->QueryMode(gop, m, &sz, &inf)) continue;
        if (inf->HorizontalResolution == 1024 && inf->VerticalResolution == 768) { best = m; break; }
        if (inf->HorizontalResolution <= 1280 && inf->HorizontalResolution > bw) { bw = inf->HorizontalResolution; best = m; }
    }
    if (best != gop->Mode->Mode) gop->SetMode(gop, best);
    W = gop->Mode->Info->HorizontalResolution;
    H = gop->Mode->Info->VerticalResolution;
    PITCH = W;
    vfb = gop->Mode->Info->PixelFormat <= 1 ? (u32 *)gop->Mode->FrameBufferBase : 0;
    VSTRIDE = gop->Mode->Info->PixelsPerScanLine;
    SWAP = gop->Mode->Info->PixelFormat == 0;
    BS->AllocatePool(EfiLoaderData, (UINTN)W * H * 4, (void **)&fb);
}
static void present(void) {
    if (!vfb) { gop->Blt(gop, fb, EfiBltBufferToVideo, 0, 0, 0, 0, W, H, (UINTN)W * 4); return; }
    for (u32 y = 0; y < H; y++) {
        u32 *d = vfb + (u64)y * VSTRIDE, *s2 = fb + (u64)y * W;
        if (!SWAP) memcpy(d, s2, W * 4);
        else for (u32 x = 0; x < W; x++) { u32 c = s2[x]; d[x] = ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF); }
    }
}

/* ---------------------------------------------------------------- files */
static EFI_FILE *root;
static void *load_file(const CHAR16 *path, UINTN *size) {
    if (!root) {
        EFI_GUID gl = GUID_LOADED_IMAGE, gs = GUID_SFS;
        EFI_LOADED_IMAGE *li;
        EFI_SFS *sfs;
        if (BS->HandleProtocol(IMG, &gl, (void **)&li)) return 0;
        if (BS->HandleProtocol(li->DeviceHandle, &gs, (void **)&sfs)) return 0;
        if (sfs->OpenVolume(sfs, &root)) return 0;
    }
    EFI_FILE *f;
    if (root->Open(root, &f, path, 1, 0)) return 0;
    u64 sz = 0;
    f->SetPosition(f, ~0ull);
    f->GetPosition(f, &sz);
    f->SetPosition(f, 0);
    void *buf = 0;
    if (BS->AllocatePool(EfiLoaderData, sz + 16, &buf)) { f->Close(f); return 0; }
    UINTN got = sz;
    f->Read(f, &got, buf);
    f->Close(f);
    *size = got;
    return buf;
}

static void fail(const char *msg) {
    ser("[ccl] error: "); ser(msg); ser("\n");
    rrect(W / 2 - 330, H - 120, 660, 40, 12, 0xE5484D);
    textc(W / 2, H - 108, msg, 0xFFFFFF, 1);
    present();
    BS->Stall(3000000);
}

#if defined(__x86_64__)
/* ---------------------------------------------------------------- exit + jump (x86 only) */
static EFI_MEMORY_DESCRIPTOR *mmap;
static UINTN mmap_size, mmap_cap, mmap_dsz;
static u32 mmap_ver;
static int exit_boot(void) {
    for (int tries = 0; tries < 8; tries++) {
        UINTN key;
        mmap_size = mmap_cap;
        if (BS->GetMemoryMap(&mmap_size, mmap, &key, &mmap_dsz, &mmap_ver)) continue;
        if (BS->ExitBootServices(IMG, key) == EFI_SUCCESS) return 1;
    }
    return 0;
}
static void prepare_mmap_buffer(void) {
    UINTN key, sz = 0;
    BS->GetMemoryMap(&sz, 0, &key, &mmap_dsz, &mmap_ver);
    mmap_cap = sz + 64 * 1024;
    BS->AllocatePool(EfiLoaderData, mmap_cap, (void **)&mmap);
}
#define MD(i) ((EFI_MEMORY_DESCRIPTOR *)((u8 *)mmap + (i) * mmap_dsz))
static __attribute__((noreturn)) void jump32(u32 entry, u32 eax) {
    u8 *t = (u8 *)0x8000;
    memcpy(t, tramp_bin, tramp_bin_len);
    *(u32 *)(t + 4) = entry;
    *(u32 *)(t + 8) = eax;
    *(u32 *)(t + 12) = 0x7000;
    ((void (*)(void))(UINTN)0x8000)();
    for (;;) __asm__ volatile("hlt");
}

/* ---------------------------------------------------------------- Tandem TK */
typedef struct { u32 magic, fb; u16 w, h, pitch; u8 bpp, drive; u32 e820n, ksize; } __attribute__((packed)) TBootInfo;
static void boot_tk(void) {
    UINTN ksz;
    u8 *k = load_file(L"\\TANDEM\\TK.BIN", &ksz);
    if (!k) { fail("TK.BIN not found on the boot volume"); return; }
    if (ksz > 0x8F000) { fail("TK kernel too large"); return; }
    if (gop->Mode->FrameBufferBase >> 32) { fail("framebuffer above 4 GiB, TK is 32-bit"); return; }
    ser("[ccl] booting Tandem TK kernel\n");
    prepare_mmap_buffer();
    if (!exit_boot()) { fail("ExitBootServices failed"); return; }
    ebs_done = 1;
    __asm__ volatile("cli");
    /* E820 map at 0x6000 from the UEFI map */
    u8 *e = (u8 *)0x6000;
    u32 n = 0;
    for (UINTN i = 0; i < mmap_size / mmap_dsz && n < 60; i++) {
        EFI_MEMORY_DESCRIPTOR *d = MD(i);
        u32 t = 2;
        switch (d->Type) {
        case EfiLoaderCode: case EfiLoaderData: case EfiBootServicesCode: case EfiBootServicesData:
        case EfiConventionalMemory: t = 1; break;
        case EfiACPIReclaimMemory: t = 3; break;
        case EfiACPIMemoryNVS: t = 4; break;
        }
        u64 base = d->PhysicalStart, len = d->NumberOfPages << 12;
        if (n && t == *(u32 *)(e + (n - 1) * 24 + 16) &&
            *(u64 *)(e + (n - 1) * 24) + *(u64 *)(e + (n - 1) * 24 + 8) == base) {
            *(u64 *)(e + (n - 1) * 24 + 8) += len;
            continue;
        }
        *(u64 *)(e + n * 24) = base;
        *(u64 *)(e + n * 24 + 8) = len;
        *(u32 *)(e + n * 24 + 16) = t;
        *(u32 *)(e + n * 24 + 20) = 1;
        n++;
    }
    memcpy((void *)0x5000, font8x16, 4096);
    TBootInfo *bi = (TBootInfo *)0x500;
    bi->magic = 0x314D4454;
    bi->fb = (u32)gop->Mode->FrameBufferBase;
    bi->w = W; bi->h = H; bi->pitch = PITCH * 4; bi->bpp = 32; bi->drive = 0xEF;
    bi->e820n = n;
    bi->ksize = ksz;
    memmove((void *)0x10000, k, ksz);
    jump32(0x10000, 0);
}

/* ---------------------------------------------------------------- XNU */
typedef struct { u32 v_baseAddr, v_display, v_rowBytes, v_width, v_height, v_depth; } VideoV1;
typedef struct { u32 v_display, v_rowBytes, v_width, v_height, v_depth; u8 v_rotate, v_resv_byte[3]; u32 v_resv[6]; u64 v_baseAddr; } VideoV2;
typedef struct __attribute__((packed, aligned(4))) {
    u16 Revision, Version;
    u8 efiMode, debugMode;
    u16 flags;
    char CommandLine[1024];
    u32 MemoryMap, MemoryMapSize, MemoryMapDescriptorSize, MemoryMapDescriptorVersion;
    VideoV1 VideoV1;
    u32 deviceTreeP, deviceTreeLength, kaddr, ksize;
    u32 efiRuntimeServicesPageStart, efiRuntimeServicesPageCount;
    u64 efiRuntimeServicesVirtualPageStart;
    u32 efiSystemTable, kslide, performanceDataStart, performanceDataSize, keyStoreDataStart, keyStoreDataSize;
    u64 bootMemStart, bootMemSize, PhysicalMemorySize, FSBFrequency, pciConfigSpaceBaseAddress;
    u32 pciConfigSpaceStartBusNumber, pciConfigSpaceEndBusNumber, csrActiveConfig, csrCapabilities, boot_SMC_plimit;
    u16 bootProgressMeterStart, bootProgressMeterEnd;
    VideoV2 Video;
    u32 apfsDataStart, apfsDataSize;
    u64 KC_hdrs_vaddr, arvRootHashStart, arvRootHashSize, arvManifestStart, arvManifestSize;
    u64 bsARVRootHashStart, bsARVRootHashSize, bsARVManifestStart, bsARVManifestSize;
    u32 reserved4[692];
} BootArgs;

/* Apple flattened device tree: node {u32 nprops, nchildren; props...; children...},
 * prop {char name[32]; u32 len; value padded to 4}. */
static u8 *dtp;
static void dt_node(u32 np, u32 nc) { *(u32 *)dtp = np; *(u32 *)(dtp + 4) = nc; dtp += 8; }
static void dt_prop(const char *name, const void *v, u32 len) {
    memset(dtp, 0, 32);
    scpy((char *)dtp, name, 32);
    *(u32 *)(dtp + 32) = len;
    memcpy(dtp + 36, v, len);
    u32 pl = (len + 3) & ~3u;
    memset(dtp + 36 + len, 0, pl - len);
    dtp += 36 + pl;
}
static void dt_str(const char *name, const char *s) { dt_prop(name, s, slen(s) + 1); }
/* 64-byte boot entropy for /chosen/random-seed: RDRAND when present, mixed with TSC jitter */
static int has_rdrand(void) { u32 a = 1, b, c, d; __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d)); return (c >> 30) & 1; }
static void make_seed(u8 *out) {
    int rd = has_rdrand();
    u64 x = rdtsc() ^ 0x9E3779B97F4A7C15ull;
    for (int i = 0; i < 64; i += 8) {
        u64 r = 0;
        if (rd) { unsigned char ok = 0; for (int t = 0; t < 10 && !ok; t++) __asm__ volatile("rdrand %0; setc %1" : "=r"(r), "=qm"(ok)); }
        for (int j = 0; j < 16; j++) { BS->Stall(1 + (x & 7)); x ^= rdtsc(); x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 31; }
        r ^= x;
        memcpy(out + i, &r, 8);
    }
}
static u32 build_dt(u8 *buf, u64 tsc_hz, u64 tsc0) {
    u8 seed[64];
    make_seed(seed);
    dtp = buf;
    dt_node(3, 3);
    dt_str("name", "device-tree");
    dt_str("compatible", "Tandem1,1");
    dt_str("model", "Tandem1,1");
    dt_node(3, 1);                      /* /chosen */
    dt_str("name", "chosen");
    dt_str("booter-name", "CCL");
    dt_prop("random-seed", seed, 64);
    dt_node(1, 0);                      /* /chosen/memory-map */
    dt_str("name", "memory-map");
    dt_node(3, 1);                      /* /efi */
    dt_str("name", "efi");
    dt_str("firmware-abi", "EFI64");
    dt_str("firmware-vendor", "CCL");
    dt_node(4, 0);                      /* /efi/platform */
    dt_str("name", "platform");
    dt_prop("FSBFrequency", &tsc_hz, 8);
    dt_prop("TSCFrequency", &tsc_hz, 8);
    dt_prop("InitialTSC", &tsc0, 8);
    dt_node(1, 0);                      /* /options */
    dt_str("name", "options");
    return (u32)(dtp - buf);
}

#define KBASE 0xffffff8000000000ull
static void boot_xnu(void) {
    UINTN ksz;
    u8 *k = load_file(L"\\TANDEM\\KERNEL", &ksz);
    if (!k) { fail("\\TANDEM\\KERNEL not found on the boot volume"); return; }
    if (*(u32 *)k != 0xfeedfacf) { fail("KERNEL is not a 64-bit Mach-O"); return; }
    u32 ncmds = *(u32 *)(k + 16);
    u8 *lc = k + 32;
    u64 pmin = ~0ull, pmax = 0, entry = 0;
    struct { u64 phys, vmsize, fileoff, filesize; } seg[32];
    int nseg = 0;
    for (u32 i = 0; i < ncmds; i++) {
        u32 cmd = *(u32 *)lc, cs = *(u32 *)(lc + 4);
        if (cmd == 0x19) {                                   /* LC_SEGMENT_64 */
            u64 vm = *(u64 *)(lc + 24), vs = *(u64 *)(lc + 32), fo = *(u64 *)(lc + 40), fs = *(u64 *)(lc + 48);
            if (vm >= KBASE && vs && nseg < 32) {
                u64 p = vm - KBASE;
                seg[nseg].phys = p; seg[nseg].vmsize = vs; seg[nseg].fileoff = fo; seg[nseg].filesize = fs; nseg++;
                if (p < pmin) pmin = p;
                if (p + vs > pmax) pmax = p + vs;
            }
        } else if (cmd == 0x5 && *(u32 *)(lc + 8) == 4) {     /* LC_UNIXTHREAD, x86_THREAD_STATE64 */
            entry = *(u64 *)(lc + 16 + 16 * 8);
        }
        lc += cs;
    }
    if (!nseg || !entry) { fail("no kernel segments or entry point"); return; }
    u64 entry_p = entry - KBASE;
    pmax = (pmax + 0xFFF) & ~0xFFFull;
    /* booter data right after the kernel: boot_args | device tree | fake EFI system table | memory map */
    u64 ba_p = pmax, dt_p = ba_p + 0x2000, st_p = dt_p + 0x1000, mm_p = st_p + 0x1000, end_p = mm_p + 0x10000;
    logkv("kernel phys start", pmin);
    logkv("kernel phys end", pmax);
    logkv("entry (pstart)", entry_p);
    logkv("boot_args", ba_p);
    if ((u64)(UINTN)k < end_p && (u64)(UINTN)k + ksz > pmin) { fail("kernel buffer overlaps its load address"); return; }

    /* measure the TSC against the firmware's Stall() */
    u64 t0 = rdtsc();
    BS->Stall(100000);
    u64 tsc_hz = (rdtsc() - t0) * 10;
    char b[32];
    dec(b, tsc_hz / 1000000); ser("[ccl] TSC "); ser(b); ser(" MHz\n");

    static u8 dtbuf[4096];
    u32 dtlen = build_dt(dtbuf, tsc_hz, t0);

    static BootArgs ba;
    memset(&ba, 0, sizeof ba);
    ba.Revision = 0;
    ba.Version = 2;
    ba.efiMode = 64;
    ba.flags = 1 << 3;                                       /* CSR active config present */
    /* with a serial port XNU talks there; without one (a Mac) it writes on the screen */
    scpy(ba.CommandLine, sio ? "-v serial=3 keepsyms=1 debug=0x14e msgbuf=1048576 -no_compat_check"
                             : "-v keepsyms=1 debug=0x146 msgbuf=1048576 -no_compat_check", 1024);
    ba.VideoV1.v_baseAddr = (u32)gop->Mode->FrameBufferBase;
    ba.VideoV1.v_display = 2;                                /* text: in graphics mode (1) XNU shows nothing, and the menu seems to hang */
    ba.VideoV1.v_rowBytes = PITCH * 4;
    ba.VideoV1.v_width = W;
    ba.VideoV1.v_height = H;
    ba.VideoV1.v_depth = 32;
    ba.Video.v_display = 2;
    ba.Video.v_rowBytes = PITCH * 4;
    ba.Video.v_width = W;
    ba.Video.v_height = H;
    ba.Video.v_depth = 32;
    ba.Video.v_baseAddr = gop->Mode->FrameBufferBase;
    ba.deviceTreeP = (u32)dt_p;
    ba.deviceTreeLength = dtlen;
    ba.kaddr = (u32)pmin;
    ba.ksize = (u32)(end_p - pmin);
    ba.efiSystemTable = (u32)st_p;
    ba.FSBFrequency = tsc_hz;
    ba.csrActiveConfig = 0x7F;
    ba.bootMemStart = ba_p;
    ba.bootMemSize = end_p - ba_p;

    /* copy of the firmware system table without runtime services, re-checksummed */
    static u8 stcopy[256];
    u32 hs = ST->Hdr.HeaderSize > sizeof stcopy ? sizeof stcopy : ST->Hdr.HeaderSize;
    memcpy(stcopy, ST, hs);
    ((EFI_SYSTEM_TABLE *)stcopy)->RuntimeServices = 0;
    ((EFI_SYSTEM_TABLE *)stcopy)->BootServices = 0;
    ((EFI_SYSTEM_TABLE *)stcopy)->ConIn = 0;
    ((EFI_SYSTEM_TABLE *)stcopy)->ConOut = 0;
    ((EFI_SYSTEM_TABLE *)stcopy)->StdErr = 0;
    ((EFI_SYSTEM_TABLE *)stcopy)->Hdr.CRC32 = 0;
    u32 crc = 0;
    BS->CalculateCrc32(stcopy, hs, &crc);
    ((EFI_SYSTEM_TABLE *)stcopy)->Hdr.CRC32 = crc;

    ser("[ccl] booting XNU: -v serial=3, handing off at pstart\n");
    rect(0, 0, W, H, 0x000000);
    textc(W / 2, H / 2 - 30, "Starting XNU...", 0xFFFFFF, 2);
    textc(W / 2, H / 2 + 20, "If this stays, XNU stopped before it could show anything.", 0x8E86A0, 1);
    textc(W / 2, H / 2 + 44, "Hold the power button to turn the computer off.", 0x8E86A0, 1);
    present();
    prepare_mmap_buffer();
    if (!exit_boot()) { fail("ExitBootServices failed"); return; }
    ebs_done = 1;
    __asm__ volatile("cli");

    /* final memory map: usable types collapse to conventional, runtime attribute cleared,
     * and the kernel + booter range is carved out as loader data */
    EFI_MEMORY_DESCRIPTOR *out = (EFI_MEMORY_DESCRIPTOR *)(UINTN)mm_p;
    UINTN on = 0, total = 0;
    for (UINTN i = 0; i < mmap_size / mmap_dsz; i++) {
        EFI_MEMORY_DESCRIPTOR d = *MD(i);
        d.Attribute &= ~EFI_MEMORY_RUNTIME;
        d.VirtualStart = 0;
        if (d.Type == EfiLoaderCode || d.Type == EfiLoaderData || d.Type == EfiBootServicesCode || d.Type == EfiBootServicesData)
            d.Type = EfiConventionalMemory;
        if (d.Type == EfiConventionalMemory) total += d.NumberOfPages << 12;
        u64 s = d.PhysicalStart, e2 = s + (d.NumberOfPages << 12);
        u64 cs2 = s > pmin ? s : pmin, ce = e2 < end_p ? e2 : end_p;
        if (d.Type == EfiConventionalMemory && cs2 < ce) {
            EFI_MEMORY_DESCRIPTOR p = d;
            if (s < cs2) { p.PhysicalStart = s; p.NumberOfPages = (cs2 - s) >> 12; *(EFI_MEMORY_DESCRIPTOR *)((u8 *)out + on++ * mmap_dsz) = p; }
            p.Type = EfiLoaderData; p.PhysicalStart = cs2; p.NumberOfPages = (ce - cs2) >> 12;
            *(EFI_MEMORY_DESCRIPTOR *)((u8 *)out + on++ * mmap_dsz) = p;
            if (ce < e2) { p.Type = EfiConventionalMemory; p.PhysicalStart = ce; p.NumberOfPages = (e2 - ce) >> 12; *(EFI_MEMORY_DESCRIPTOR *)((u8 *)out + on++ * mmap_dsz) = p; }
        } else *(EFI_MEMORY_DESCRIPTOR *)((u8 *)out + on++ * mmap_dsz) = d;
        if ((on + 3) * mmap_dsz > 0x10000) break;
    }
    ba.MemoryMap = (u32)mm_p;
    ba.MemoryMapSize = (u32)(on * mmap_dsz);
    ba.MemoryMapDescriptorSize = (u32)mmap_dsz;
    ba.MemoryMapDescriptorVersion = mmap_ver;
    ba.PhysicalMemorySize = total;

    for (int i = 0; i < nseg; i++) {
        u8 *dst = (u8 *)(UINTN)seg[i].phys;
        u64 fsz = seg[i].filesize < seg[i].vmsize ? seg[i].filesize : seg[i].vmsize;
        if (fsz) memmove(dst, k + seg[i].fileoff, fsz);
        if (seg[i].vmsize > fsz) memset(dst + fsz, 0, seg[i].vmsize - fsz);
    }
    memcpy((void *)(UINTN)ba_p, &ba, sizeof ba);
    memcpy((void *)(UINTN)dt_p, dtbuf, dtlen);
    memcpy((void *)(UINTN)st_p, stcopy, hs);
    ser("[ccl] jumping to XNU\n");
    jump32((u32)entry_p, (u32)ba_p);
}

#endif /* __x86_64__ */

/* ---------------------------------------------------------------- Tandem OS, UEFI-hosted (all architectures) */
static void cat(char *d, const char *s, int n);
/* Hand a program to the firmware: from memory, and if it doesn't like that, as a file on our own drive (Apple's virtual machines only take files). */
static EFI_STATUS load_image(const CHAR16 *path, void *buf, UINTN sz, EFI_HANDLE *h) {
    EFI_STATUS e = BS->LoadImage(0, IMG, 0, buf, sz, h); if (!e) return 0;
    EFI_GUID gl = GUID_LOADED_IMAGE, gd = {0x09576e91, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}}; EFI_LOADED_IMAGE *li; u8 *dp; static u8 b[1024]; UINTN n = 0, l = 0;
    if (BS->HandleProtocol(IMG, &gl, (void **)&li) || BS->HandleProtocol(li->DeviceHandle, &gd, (void **)&dp)) return e;
    while (dp[n] != 0x7F) { UINTN k = dp[n + 2] | dp[n + 3] << 8; if (k < 4 || n + k > 700) return e; for (UINTN i = 0; i < k; i++) b[n + i] = dp[n + i]; n += k; }
    while (path[l]) l++; l = (l + 1) * 2; b[n] = 4; b[n + 1] = 4; b[n + 2] = (u8)(l + 4); b[n + 3] = (u8)((l + 4) >> 8); for (UINTN i = 0; i < l; i++) b[n + 4 + i] = ((const u8 *)path)[i]; n += 4 + l; b[n] = 0x7F; b[n + 1] = 0xFF; b[n + 2] = 4; b[n + 3] = 0;
    return BS->LoadImage(0, IMG, b, 0, 0, h) ? e : 0;
}
#if defined(__x86_64__)
#define TANDEM_EFI L"\\TANDEM\\TKX64.EFI"
#else
#define TANDEM_EFI L"\\TANDEM\\TKAA64.EFI"
#endif
static int lost(int visit);                                                   /* menu.h */
static void boot_tandem(void) {
    UINTN sz;
    void *buf = load_file(TANDEM_EFI, &sz);
    if (!buf && (!lost(0) || !(buf = load_file(TANDEM_EFI, &sz)))) return;
    EFI_HANDLE h;
    ser("[ccl] starting Tandem OS (UEFI-hosted)\n");
    { EFI_STATUS e = load_image(TANDEM_EFI, buf, sz, &h); if (e) { static char m[90]; char d[8]; m[0] = 0; cat(m, "firmware refused to load the Tandem kernel (Secure Boot on?), error ", 90); dec(d, (u64)(e & 255)); cat(m, d, 90); fail(m); return; } }
    BS->StartImage(h, 0, 0);
    fail("Tandem OS returned to the bootloader");
}
/* ---------------------------------------------------------------- Linux. A Linux kernel is an EFI program too, and fetches its own first disk (initrd)
 * from the volume it is told it came from. Tandem doesn't use it: it is a system of its own, like XNU. */
#if defined(__x86_64__)
#define LINUX_EFI L"\\TANDEM\\LINUX\\LINX64.EFI"
#define LINUX_CMD L"initrd=\\TANDEM\\LINUX\\INITX64.GZ console=ttyS0,115200 console=tty0 loglevel=6"
#else
#define LINUX_EFI L"\\TANDEM\\LINUX\\LINAA64.EFI"
#define LINUX_CMD L"initrd=\\TANDEM\\LINUX\\INITAA64.GZ console=ttyAMA0,115200 console=tty0 loglevel=6"
#endif
static int there(const CHAR16 *path) {
    EFI_GUID gli = GUID_LOADED_IMAGE, gfs = GUID_SFS; EFI_LOADED_IMAGE *li; EFI_SFS *fs; EFI_FILE *root, *f;
    if (BS->HandleProtocol(IMG, &gli, (void **)&li) || BS->HandleProtocol(li->DeviceHandle, &gfs, (void **)&fs) || fs->OpenVolume(fs, &root)) return 0;
    int ok = !root->Open(root, &f, path, 1, 0); if (ok) f->Close(f); root->Close(root); return ok;
}
static void boot_linux(void) {
    static CHAR16 cmd[] = LINUX_CMD; UINTN sz; EFI_HANDLE h; EFI_GUID gli = GUID_LOADED_IMAGE; EFI_LOADED_IMAGE *me, *li;
    void *buf = load_file(LINUX_EFI, &sz);
    if (!buf) { fail("The Linux kernel isn't on this drive"); return; }
    ser("[ccl] starting Linux\n");
    { EFI_STATUS e = load_image(LINUX_EFI, buf, sz, &h); if (e) { static char m[90]; char d[8]; m[0] = 0; cat(m, "firmware refused to load the Linux kernel (Secure Boot on?), error ", 90); dec(d, (u64)(e & 255)); cat(m, d, 90); fail(m); return; } }
    if (!BS->HandleProtocol(h, &gli, (void **)&li) && !BS->HandleProtocol(IMG, &gli, (void **)&me)) { li->DeviceHandle = me->DeviceHandle; li->LoadOptions = cmd; li->LoadOptionsSize = sizeof cmd; }
    BS->StartImage(h, 0, 0);
    fail("Linux returned to the bootloader");
}
static void do_reboot(void) { ST->RuntimeServices->ResetSystem(0, 0, 0, 0); }

/* shim asks for this before it starts anything: which generation of the program this is, so that a version with a hole can be shut out later */
__attribute__((section(".sbat"), used)) static const char sbat[] = "sbat,1,SBAT Version,sbat,1,https://github.com/rhboot/shim/blob/main/SBAT.md\nccl,1,Tandem OS,ccl,2,https://github.com/tandemos/tandem-os\n";
/* Secure Boot on? Then only kernels that shim or the firmware can check may start: the ones that get jumped into directly are left out */
static int secure(void) {
    EFI_GUID g = {0x8be4df61, 0x93ca, 0x11d2, {0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c}}; u8 v = 0; UINTN n = 1; u32 at;
    return !((EFI_STATUS (*)(const CHAR16 *, EFI_GUID *, u32 *, UINTN *, void *))ST->RuntimeServices->GetVariable)(L"SecureBoot", &g, &at, &n, &v) && v == 1;
}
/* ---------------------------------------------------------------- menu */
#include "menu.h"

EFI_STATUS efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE *st) {
    IMG = image; ST = st; BS = st->BootServices;
    BS->SetWatchdogTimer(0, 0, 0, 0);
    EFI_GUID gsio = GUID_SERIAL_IO;
    BS->LocateProtocol(&gsio, 0, (void **)&sio);
    ser("\n[ccl] CCL bootloader 2.0 - Tandem OS\n");
    gop_init();
    if (!gop) { st->ConOut->OutputString(st->ConOut, L"CCL: no graphics output\r\n"); return 1; }
    logkv("framebuffer", gop->Mode->FrameBufferBase);
    int sec = secure(); if (sec) ser("[ccl] Secure Boot is on\n");
    add(K_TANDEM, "Tandem OS", "The Tandem desktop")->boot = boot_tandem;
#if defined(__x86_64__)
    if (!sec) { add(K_OLD, "Tandem (bare metal)", "The old 32-bit Tandem, which drives the hardware itself")->boot = boot_tk; if (there(L"\\TANDEM\\KERNEL")) add(K_XNU, "XNU", "Apple's open source kernel, version 25")->boot = boot_xnu; }
#endif
    if (there(LINUX_EFI)) add(K_LINUX, "Linux", "A Linux kernel with a command line")->boot = boot_linux;
    find_systems(); read_config(0);
    if (can_setup()) add(K_SETUP, "Computer setup", "The settings of the computer itself, often called BIOS")->boot = boot_setup;
    add(K_REBOOT, "Restart", "Start the computer again")->boot = do_reboot;
    read_config(1);
    nv = 0; for (int i = 0; i < ne; i++) if (!en[i].hide) { if (cf.def[0] && ieq(en[i].id, cf.def)) sel = nv; vis[nv++] = i; }
    if (!nv) { en[0].hide = 0; vis[nv++] = 0; }
    ser("[ccl] menu:");
    for (int i = 0; i < nv; i++) { char n[8] = " "; dec(n + 1, (u64)i + 1); ser(n); ser(" "); ser(en[vis[i]].name); ser(","); }
    { char n[8]; ser(" default "); dec(n, (u64)sel + 1); ser(n); ser(" in "); dec(n, cf.wait < 0 ? 0 : (u64)cf.wait); ser(n); ser(" s\n"); }
    int autob = cf.wait >= 0, last = -2; u64 ticks = 0;
    for (;;) {
        int secs = autob ? cf.wait - (int)(ticks / 20) : -1, go = 0;
        if (autob && (cf.wait ? secs <= 0 : ticks > 6)) go = 1;
        if (!go && secs != last && (cf.wait || !autob)) { draw_menu(secs); last = secs; }
        EFI_INPUT_KEY k;
        if (!go && st->ConIn->ReadKeyStroke(st->ConIn, &k) == EFI_SUCCESS) {
            int c = k.UnicodeChar, per = ((int)W - 60) / 158; if (per > 6) per = 6; if (cf.list) per = 1; if (c >= 'A' && c <= 'Z') c += 32; autob = 0; last = -2;
            if (k.ScanCode == 4 || (cf.list && k.ScanCode == EFI_SCAN_UP)) sel = sel ? sel - 1 : nv - 1; else if (k.ScanCode == 3 || (cf.list && k.ScanCode == EFI_SCAN_DOWN)) sel = sel < nv - 1 ? sel + 1 : 0;
            else if (k.ScanCode == EFI_SCAN_UP) { if (sel >= per) sel -= per; else if (nv <= per && sel) sel--; } else if (k.ScanCode == EFI_SCAN_DOWN) { if (sel + per < nv) sel += per; else if (nv <= per && sel < nv - 1) sel++; else if (nv > per) sel = nv - 1; }
            else if (c == '\r' || c == '\n') go = 1; else if (c >= '1' && c <= '9' && c - '1' < nv) { sel = c - '1'; draw_menu(-1); go = 1; }
            else if (c == '?') lost(1); else if (c == 'd') { if (bld(!there(TANDEM_EFI))) { now_ = &en[0]; boot_tandem(); } } else if (c == 'c') { customize(); sel = 0; } else if (c == 's') { scpy(cf.def, en[vis[sel]].id, 40); int ok = write_config(); draw_menu(-1); ftc(&f15b, (int)W / 2, (int)H - 52, ok ? "This one starts by itself from now on." : "This drive can't be written, so that can't be kept.", INK); present(); BS->Stall(1500000); }
        }
        if (go) { now_ = &en[vis[sel]]; if (now_->dev) boot_other(); else now_->boot(); autob = 0; last = -2; ticks = 0; continue; }
        BS->Stall(50000); ticks++;
    }
}
