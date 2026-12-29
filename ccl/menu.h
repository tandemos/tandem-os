/* CCL's menu: what can be started on this computer, Tandem or not, and how the menu looks. Part of ccl.c.
 * Everything a person changes is kept as lines of text in \TANDEM\CCL.TXT, which can also be edited by hand (docs/CCL.md). */
typedef struct { u8 up, h, sub; const u16 *adv; const u8 *w; const u32 *off; const u8 *ink; } Face;
#include "../kernel/uifont.h"
enum { K_TANDEM, K_OLD, K_XNU, K_LINUX, K_MAC, K_WIN, K_PENG, K_OTHER, K_SETUP, K_REBOOT };
typedef struct { char name[40], id[40], sub[90]; int kind, hide; void (*boot)(void); EFI_HANDLE dev; CHAR16 path[128], opt[200]; } Ent;
static Ent en[28]; static int ne, vis[28], nv, sel;
static struct { int wait, list, clawd, acc, bg; char def[40], title[40]; } cf = {3, 0, 1, 0, 0, "", "CCL"};
static const u32 accs[8] = {0xD97757, 0x3F7CF0, 0x139A8C, 0x3E9B50, 0xC58A12, 0xD6527C, 0x8460E0, 0x6A7180}, bgs[6][3] = {{0x0E1024, 0x4B2F62, 0xC0675C}, {0x0B0910, 0x15111D, 0x231A2E}, {0x061224, 0x0B3D6B, 0x2E86A8}, {0x07140E, 0x12402C, 0x3F8A55}, {0x1A0710, 0x5A1230, 0xC2355A}, {0xE9E4EF, 0xF4F1F7, 0xDDD6E6}};
static const char *const accn[8] = {"Clay", "Blue", "Teal", "Green", "Gold", "Rose", "Violet", "Graphite"}, *const bgn[6] = {"Dusk", "Night", "Ocean", "Forest", "Cherry", "Snow"};
#define ACC accs[cf.acc]
#define INK (cf.bg == 5 ? 0x241F2B : 0xFFFFFF)
#define SOFT (cf.bg == 5 ? 0x6A6372 : 0xBDB5CB)
#define CARD (cf.bg == 5 ? 0xFFFFFF : 0x221C30)

/* ---- small things */
static int ieq(const char *a, const char *b) { for (; *a && *b; a++, b++) { char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b; if (x != y) return 0; } return *a == *b; }
static void wide(CHAR16 *d, const char *s, int n) { int i = 0; for (; s[i] && i < n - 1; i++) d[i] = (CHAR16)(s[i] == '/' ? '\\' : s[i]); d[i] = 0; }
static void cat(char *d, const char *s, int n) { int l = slen(d); if (l < n - 1) scpy(d + l, s, n - l); }
static int isqt(int v) { int r = 0, b = 1 << 30; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return r; }
static void pix(int x, int y, u32 c, int a) { if (x < 0 || y < 0 || x >= (int)W || y >= (int)H || a <= 0) return; u32 *p = fb + (u32)y * PITCH + x; *p = a >= 255 ? C(c) : mix(C(c), *p, a); }
static void soft(int x, int y, int w, int h, int r, u32 c, int a) {           /* rounded, with smooth edges */
    if (r * 2 > h) r = h / 2;
    for (int j = 0; j < h; j++) { int k = j < r ? j : j >= h - r ? h - 1 - j : -1, in = 0; if (k >= 0) { int d = 2 * (r - k) - 1; in = r * 16 - isqt((4 * r * r - d * d) * 64); } int i0 = in >> 4, f = in & 15; for (int i = i0; i < w - i0; i++) pix(x + i, y + j, c, f && (i == i0 || i == w - i0 - 1) ? a * (16 - f) / 16 : a); }
}
static void disc(int cx, int cy, int r, u32 c) { int R = r * 16 + 7; for (int dy = -r - 1; dy <= r + 1; dy++) { int q = R * R - dy * dy * 256; if (q < 0) continue; int hw = isqt(q); for (int dx = -r - 1; dx <= r + 1; dx++) { int d = (dx < 0 ? -dx : dx) * 16; pix(cx + dx, cy + dy, c, d <= hw - 8 ? 255 : d >= hw + 8 ? 0 : (hw + 8 - d) * 16); } } }
static int fw(const Face *f, const char *s) { int n = 0; for (; *s; s++) n += (u8)*s >= 32 && (u8)*s < 127 ? f->adv[(u8)*s - 32] : 512; return (n + 32) >> 6; }
static void ft(const Face *f, int x, int base, const char *s, u32 c) { int p = x * 64; for (; *s; s++) { u8 k = (u8)*s; if (k < 32 || k > 126) k = '?'; k -= 32; int q = (p & 63) * f->sub >> 6, x0 = (p >> 6) - 1; const u8 *g = f->ink + f->off[k * f->sub + q]; for (int j = 0; j < f->h; j++) for (int i = 0; i < f->w[k]; i++) pix(x0 + i, base - f->up + j, c, g[j * f->w[k] + i]); p += f->adv[k]; } }
static void ftc(const Face *f, int cx, int base, const char *s, u32 c) { ft(f, cx - fw(f, s) / 2, base, s, c); }

/* ---------------------------------------------------------------- finding systems */
static Ent *add(int kind, const char *name, const char *sub) { if (ne >= 27) return 0; Ent *e = &en[ne++]; memset(e, 0, sizeof *e); e->kind = kind; scpy(e->name, name, 40); int n = 1; for (;;) { scpy(e->id, name, 34); if (n > 1) { char d[8]; dec(d, (u64)n); cat(e->id, " ", 40); cat(e->id, d, 40); } int dup = 0; for (int i = 0; i < ne - 1; i++) dup |= ieq(en[i].id, e->id); if (!dup) break; n++; } if (n > 1) scpy(e->name, e->id, 40); scpy(e->sub, sub, 90); return e; }
static int isfile(EFI_FILE *r, const CHAR16 *p) { EFI_FILE *f; if (r->Open(r, &f, p, 1, 0)) return 0; f->Close(f); return 1; }
#if defined(__x86_64__)
#define ARCH L"x64.efi"
#define FALL L"\\EFI\\BOOT\\BOOTX64.EFI"
#else
#define ARCH L"aa64.efi"
#define FALL L"\\EFI\\BOOT\\BOOTAA64.EFI"
#endif
static void wcat(CHAR16 *d, const CHAR16 *s, int n) { int l = 0; while (d[l]) l++; while (*s && l < n - 1) d[l++] = *s++; d[l] = 0; }
static void put(EFI_HANDLE dev, const CHAR16 *path, int kind, const char *name, const char *sub) { Ent *e = add(kind, name, sub); if (!e) return; e->dev = dev; e->path[0] = 0; wcat(e->path, path, 128); }
/* the folders inside one: fn gets every name */
static int subdirs(EFI_FILE *r, const CHAR16 *path, CHAR16 out[][64], int max) {
    EFI_FILE *d; static u8 b[1200]; int n = 0; if (r->Open(r, &d, path, 1, 0)) return 0;
    for (int k = 0; k < 400 && n < max; k++) { UINTN sz = sizeof b - 2; if (d->Read(d, &sz, b) || !sz) break; if (!(*(u64 *)(b + 72) & 16)) continue; const CHAR16 *nm = (const CHAR16 *)(b + 80); if (nm[0] == '.') continue; int i = 0; for (; nm[i] && i < 63; i++) out[n][i] = nm[i]; out[n][i] = 0; n++; }
    d->Close(d); return n;
}
static int weq(const CHAR16 *a, const char *b) { for (; *a && *b; a++, b++) { char x = *a < 128 ? (char)*a : 1, y = *b; if (x >= 'A' && x <= 'Z') x += 32; if (x != y) return 0; } return !*a && !*b; }
static void find_systems(void) {
    EFI_GUID gs = GUID_SFS, gl = GUID_LOADED_IMAGE; EFI_HANDLE *h = 0; UINTN n = 0; EFI_LOADED_IMAGE *me = 0; int mac = 0; static CHAR16 d[40][64];
    BS->HandleProtocol(IMG, &gl, (void **)&me); if (BS->LocateHandleBuffer(2, &gs, 0, &n, &h)) return;
    for (UINTN i = 0; i < n && i < 40; i++) {
        EFI_SFS *s; EFI_FILE *r; int own = me && h[i] == me->DeviceHandle, any = 0; if (BS->HandleProtocol(h[i], &gs, (void **)&s) || s->OpenVolume(s, &r)) continue;
        if (!mac && isfile(r, L"\\System\\Library\\CoreServices\\boot.efi")) { put(h[i], L"\\System\\Library\\CoreServices\\boot.efi", K_MAC, "macOS", "Apple's system on this Mac"); mac = any = 1; }
        if (!mac) { int k = subdirs(r, L"\\", d, 40); for (int j = 0; j < k && !mac; j++) if (d[j][8] == '-' && d[j][13] == '-' && d[j][23] == '-' && d[j][35] && !d[j][36]) { CHAR16 p[128] = {'\\', 0}; wcat(p, d[j], 128); wcat(p, L"\\System\\Library\\CoreServices\\boot.efi", 128); if (isfile(r, p)) { put(h[i], p, K_MAC, "macOS", "Apple's system on this Mac"); mac = any = 1; } } }      /* newer Macs keep it in a volume of its own */
        if (isfile(r, L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi")) { put(h[i], L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi", K_WIN, "Windows", "Microsoft's boot manager"); any = 1; }
        int k = subdirs(r, L"\\EFI", d, 40);
        for (int j = 0; j < k; j++) {
            static const CHAR16 *const ld[] = {L"\\shim", L"\\grub", L"\\systemd-boot", L"\\refind_", L"\\vmlinuz-", L"\\elilo"}; static const struct { const char *d, *n; } nm[] = {{"ubuntu", "Ubuntu"}, {"debian", "Debian"}, {"fedora", "Fedora"}, {"arch", "Arch Linux"}, {"opensuse", "openSUSE"}, {"pop", "Pop!_OS"}, {"mint", "Linux Mint"}, {"kali", "Kali Linux"}, {"nixos", "NixOS"}, {"manjaro", "Manjaro"}, {"endeavouros", "EndeavourOS"}, {"systemd", "systemd-boot"}, {"refind", "rEFInd"}, {"almalinux", "AlmaLinux"}, {"rocky", "Rocky Linux"}, {"centos", "CentOS"}, {"redhat", "Red Hat"}, {"freebsd", "FreeBSD"}};
            if (weq(d[j], "boot") || weq(d[j], "microsoft") || weq(d[j], "apple") || weq(d[j], "tools")) continue;
            for (int q = 0; q < 6; q++) {
                CHAR16 p[128] = {0}; wcat(p, L"\\EFI\\", 128); wcat(p, d[j], 128); wcat(p, ld[q], 128); wcat(p, ARCH, 128); if (!isfile(r, p)) continue;
                char t[40]; int a = 0; for (; d[j][a] && a < 39; a++) t[a] = d[j][a] < 127 ? (char)d[j][a] : '?'; t[a] = 0; for (u32 z = 0; z < sizeof nm / sizeof *nm; z++) if (weq(d[j], nm[z].d)) scpy(t, nm[z].n, 40);
                put(h[i], p, K_PENG, t, "Found on this computer"); any = 1; break;
            }
        }
        if (!own && !any && isfile(r, FALL)) put(h[i], FALL, isfile(r, TANDEM_EFI) ? K_TANDEM : K_OTHER, isfile(r, TANDEM_EFI) ? "Tandem on another drive" : "Another drive", isfile(r, TANDEM_EFI) ? "Another Tandem on this computer" : "Something on it can be started");
        r->Close(r);
    }
    if (h) BS->FreePool(h);
}
static Ent *now_;
static void boot_other(void) {
    Ent *e = now_; EFI_GUID gd = {0x09576e91, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}}, gl = GUID_LOADED_IMAGE, gs = GUID_SFS; u8 *dp, *np = 0; EFI_HANDLE img = 0; EFI_STATUS st = 1;
    if (!BS->HandleProtocol(e->dev, &gd, (void **)&dp)) {                     /* the drive's address, and the file on it */
        u32 l = 0, pl = 0; while (dp[l] != 0x7F && l < 4000) l += dp[l + 2] | dp[l + 3] << 8; while (e->path[pl]) pl++; pl = (pl + 1) * 2;
        BS->AllocatePool(EfiLoaderData, l + pl + 8, (void **)&np); memcpy(np, dp, l); u8 *q = np + l; q[0] = 4; q[1] = 4; q[2] = (u8)(pl + 4); q[3] = (u8)((pl + 4) >> 8); memcpy(q + 4, e->path, pl); q += pl + 4; q[0] = 0x7F; q[1] = 0xFF; q[2] = 4; q[3] = 0;
        st = BS->LoadImage(0, IMG, np, 0, 0, &img);
    }
    if (st) {                                                                  /* some firmware only takes it from memory */
        EFI_SFS *s; EFI_FILE *r, *f; void *b; EFI_LOADED_IMAGE *li; u64 n = 0;
        if (!BS->HandleProtocol(e->dev, &gs, (void **)&s) && !s->OpenVolume(s, &r) && !r->Open(r, &f, e->path, 1, 0)) { f->SetPosition(f, ~0ull); f->GetPosition(f, &n); f->SetPosition(f, 0); UINTN g = n; if (!BS->AllocatePool(EfiLoaderData, n + 16, &b) && !f->Read(f, &g, b)) st = BS->LoadImage(0, IMG, np, b, g, &img); f->Close(f); }
        if (st) { fail("This system doesn't start from here. With Secure Boot on, it may not be trusted"); return; }
        if (!BS->HandleProtocol(img, &gl, (void **)&li)) li->DeviceHandle = e->dev;
    }
    if (e->opt[0]) { EFI_LOADED_IMAGE *li; if (!BS->HandleProtocol(img, &gl, (void **)&li)) { u32 k = 0; while (e->opt[k]) k++; li->LoadOptions = e->opt; li->LoadOptionsSize = (k + 1) * 2; } }
    ser("[ccl] starting "); ser(e->name); ser("\n"); BS->StartImage(img, 0, 0); fail("That system came back to the menu");
}
/* the computer's own setup ("BIOS"), if the firmware can be asked for it */
static EFI_GUID gvar = {0x8be4df61, 0x93ca, 0x11d2, {0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c}};
static int can_setup(void) { u64 v = 0; UINTN n = 8; u32 at; return !((EFI_STATUS (*)(const CHAR16 *, EFI_GUID *, u32 *, UINTN *, void *))ST->RuntimeServices->GetVariable)(L"OsIndicationsSupported", &gvar, &at, &n, &v) && (v & 1); }
static void boot_setup(void) { u64 v = 0; UINTN n = 8; u32 at; ((EFI_STATUS (*)(const CHAR16 *, EFI_GUID *, u32 *, UINTN *, void *))ST->RuntimeServices->GetVariable)(L"OsIndications", &gvar, &at, &n, &v); v |= 1; if (((EFI_STATUS (*)(const CHAR16 *, EFI_GUID *, u32, UINTN, void *))ST->RuntimeServices->SetVariable)(L"OsIndications", &gvar, 7, 8, &v)) { fail("This computer doesn't let programs open its setup"); return; } do_reboot(); }

/* ---------------------------------------------------------------- CCL.TXT */
static int num_(const char *s) { int v = 0; while (*s >= '0' && *s <= '9' && v < 100000) v = v * 10 + *s++ - '0'; return v; }
static Ent *byid(const char *id) { for (int i = 0; i < ne; i++) if (ieq(en[i].id, id)) return &en[i]; return 0; }
static void cut(char *s, char *a, int an, char *b, int bn) { char *m = s; while (*m && *m != '|' && *m != '=') m++; char c = *m; *m = 0; char *e = m; while (e > s && e[-1] == ' ') *--e = 0; scpy(a, s, an); b[0] = 0; if (c) { for (m++; *m == ' '; m++) ; scpy(b, m, bn); } }
static char order[28][40]; static int norder;
static void read_config(int second) {                                          /* first what adds systems, then what is said about them */
    UINTN n; char *b = load_file(L"\\TANDEM\\CCL.TXT", &n); if (!b) return; b[n] = 0;
    for (char *p = b; *p;) {
        char l[300]; int k = 0; while (*p && *p != '\n') { if (*p != '\r' && k < 299) l[k++] = *p; p++; } if (*p) p++; while (k && l[k - 1] == ' ') k--; l[k] = 0;
        char *v = l; while (*v && *v != ' ') v++; if (*v) *v++ = 0; while (*v == ' ') v++;
        if (!second) {
            if (ieq(l, "entry")) { char nm[40], rest[260], path[130], opt[200]; cut(v, nm, 40, rest, 260); cut(rest, path, 130, opt, 200); if (nm[0] && path[0]) { EFI_GUID gs = GUID_SFS, gl = GUID_LOADED_IMAGE; EFI_LOADED_IMAGE *me; EFI_HANDLE *h; UINTN c = 0; CHAR16 w[128]; wide(w, path, 128); BS->HandleProtocol(IMG, &gl, (void **)&me);
                if (!BS->LocateHandleBuffer(2, &gs, 0, &c, &h)) { for (UINTN i = 0; i < c; i++) { EFI_SFS *s; EFI_FILE *r; if (BS->HandleProtocol(h[i], &gs, (void **)&s) || s->OpenVolume(s, &r)) continue; int ok = isfile(r, w); r->Close(r); if (ok) { put(h[i], w, K_OTHER, nm, "Added in CCL.TXT"); wide(en[ne - 1].opt, opt, 200); for (int z = 0; en[ne - 1].opt[z]; z++) if (opt[z] == '/') en[ne - 1].opt[z] = '/'; break; } } BS->FreePool(h); } } }
            continue;
        }
        if (ieq(l, "wait")) cf.wait = ieq(v, "forever") ? -1 : num_(v) > 60 ? 60 : num_(v); else if (ieq(l, "start")) scpy(cf.def, v, 40); else if (ieq(l, "title")) scpy(cf.title, v, 40); else if (ieq(l, "look")) cf.list = ieq(v, "list"); else if (ieq(l, "clawd")) cf.clawd = !ieq(v, "off");
        else if (ieq(l, "colour") || ieq(l, "color")) { for (int i = 0; i < 8; i++) if (ieq(v, accn[i])) cf.acc = i; } else if (ieq(l, "background")) { for (int i = 0; i < 6; i++) if (ieq(v, bgn[i])) cf.bg = i; }
        else if (ieq(l, "hide")) { Ent *e = byid(v); if (e) e->hide = 1; } else if (ieq(l, "name")) { char a[40], c[40]; cut(v, a, 40, c, 40); Ent *e = byid(a); if (e && c[0]) scpy(e->name, c, 40); } else if (ieq(l, "order") && norder < 28) scpy(order[norder++], v, 40);
    }
    BS->FreePool(b);
    if (second) for (int k = norder - 1; k >= 0; k--) for (int i = 0; i < ne; i++) if (ieq(en[i].id, order[k])) { Ent t = en[i]; for (int j = i; j > 0; j--) en[j] = en[j - 1]; en[0] = t; break; }
}
static int write_config(void) {
    static char b[8000]; char t[12]; UINTN n; char *old = load_file(L"\\TANDEM\\CCL.TXT", &n); EFI_FILE *f; b[0] = 0;
    cat(b, "# CCL, the boot menu. Press C in the menu to change it there, or edit this file. All the words: docs/CCL.md\r\nwait ", 8000); if (cf.wait < 0) cat(b, "forever", 8000); else { dec(t, (u64)cf.wait); cat(b, t, 8000); }
    if (cf.def[0]) { cat(b, "\r\nstart ", 8000); cat(b, cf.def, 8000); } cat(b, "\r\ntitle ", 8000); cat(b, cf.title, 8000); cat(b, cf.list ? "\r\nlook list" : "\r\nlook tiles", 8000); cat(b, "\r\ncolour ", 8000); cat(b, accn[cf.acc], 8000); cat(b, "\r\nbackground ", 8000); cat(b, bgn[cf.bg], 8000); cat(b, cf.clawd ? "\r\nclawd on\r\n" : "\r\nclawd off\r\n", 8000);
    for (int i = 0; i < ne; i++) { cat(b, "order ", 8000); cat(b, en[i].id, 8000); cat(b, "\r\n", 8000); if (!ieq(en[i].id, en[i].name)) { cat(b, "name ", 8000); cat(b, en[i].id, 8000); cat(b, " = ", 8000); cat(b, en[i].name, 8000); cat(b, "\r\n", 8000); } if (en[i].hide) { cat(b, "hide ", 8000); cat(b, en[i].id, 8000); cat(b, "\r\n", 8000); } }
    if (old) { old[n] = 0; for (char *p = old; *p;) { char *l = p; while (*p && *p != '\n') p++; char c = *p; *p = 0; char w[7]; scpy(w, l, 7); if (ieq(w, "entry ")) { cat(b, l, 8000); cat(b, "\n", 8000); } if (c) p++; } BS->FreePool(old); }      /* systems added by hand stay */
    if (!root) return 0;
    if (!root->Open(root, &f, L"\\TANDEM\\CCL.TXT", 3, 0)) ((EFI_STATUS (*)(EFI_FILE *))f->Delete)(f);
    if (root->Open(root, &f, L"\\TANDEM\\CCL.TXT", 3 | 1ull << 63, 0)) return 0;
    UINTN w = (UINTN)slen(b); int ok = !((EFI_STATUS (*)(EFI_FILE *, UINTN *, void *))f->Write)(f, &w, b) && w == (UINTN)slen(b); f->Close(f); return ok;
}

/* ---------------------------------------------------------------- drawing */
static void backdrop(void) { for (u32 y = 0; y < H; y++) { int k = (int)(y * 510 / H); u32 c = k < 255 ? mix(bgs[cf.bg][1], bgs[cf.bg][0], k) : mix(bgs[cf.bg][2], bgs[cf.bg][1], k - 255); u32 *p = fb + y * PITCH; for (u32 x = 0; x < W; x++) p[x] = C(c); } if (cf.bg != 5) for (u32 i = 0; i < 70; i++) { u32 s = i * 2654435761u; pix((int)(s % W), (int)((s >> 9) % (H * 6 / 10)), 0xFFFFFF, 60 + (int)(s >> 24) / 2); } }
static void icon(const Ent *e, int x, int y, int s) {
    int u = s / 16, cx = x + s / 2, cy = y + s / 2; static const u32 col[10] = {0x2A2140, 0x4A4458, 0x34435E, 0x1F232B, 0x8E93A0, 0x1C7AD6, 0x1F232B, 0x5B5470, 0x6A7180, 0x3E9B50}; if (u < 1) u = 1;
    { int r = s / 4; for (int j = 0; j < s; j++) { int k = j < r ? j : j >= s - r ? s - 1 - j : -1, in = 0, t = j * 100 / s; if (k >= 0) { int d = 2 * (r - k) - 1; in = r * 16 - isqt((4 * r * r - d * d) * 64); } u32 cc = t < 60 ? mix(0xFFFFFF, col[e->kind], (60 - t) * 46 / 60) : mix(0, col[e->kind], (t - 60) * 34 / 40); for (int i = in >> 4; i < s - (in >> 4); i++) pix(x + i, y + j, cc, (in & 15) && (i == in >> 4 || i == s - (in >> 4) - 1) ? 255 * (16 - (in & 15)) / 16 : 255); } }      /* light from above */
    switch (e->kind) {
    case K_TANDEM: case K_OLD: soft(cx - 5 * u, cy - 5 * u, 7 * u, 7 * u, 2 * u, 0xD97757, 255); soft(cx - 2 * u, cy - 2 * u, 7 * u, 7 * u, 2 * u, 0xF6C8B4, 225); break;
    case K_XNU: ftc(s > 60 ? &f22 : &f15b, cx, cy + (s > 60 ? 8 : 5), "XNU", 0xFFFFFF); break;
    case K_LINUX: case K_PENG: disc(cx, cy + u, 5 * u + u / 2, 0x0C0E12); disc(cx, cy - 3 * u, 3 * u + u / 2, 0x0C0E12); disc(cx, cy + 2 * u, 4 * u, 0xF4F4F6); disc(cx - u - u / 2, cy - 4 * u, u, 0xFFFFFF); disc(cx + u + u / 2, cy - 4 * u, u, 0xFFFFFF); disc(cx - u, cy - 4 * u, u / 2, 0x111318); disc(cx + u, cy - 4 * u, u / 2, 0x111318); soft(cx - u - u / 2, cy - 3 * u, 3 * u, u + u / 2, u / 2, 0xF2A33A, 255); soft(cx - 5 * u, cy + 6 * u - u / 2, 4 * u, u + u / 2, u / 2, 0xF2A33A, 255); soft(cx + u, cy + 6 * u - u / 2, 4 * u, u + u / 2, u / 2, 0xF2A33A, 255); break;
    case K_MAC: soft(cx - 5 * u, cy - 4 * u, 10 * u, 7 * u, u, 0xFFFFFF, 255); soft(cx - 4 * u, cy - 3 * u, 8 * u, 5 * u, u / 2, 0x3A3F4B, 255); soft(cx - 6 * u, cy + 3 * u + u / 2, 12 * u, u + u / 2, u / 2, 0xFFFFFF, 255); break;
    case K_WIN: for (int k = 0; k < 4; k++) soft(cx + (k & 1 ? u / 2 : -4 * u - u / 2), cy + (k & 2 ? u / 2 : -4 * u - u / 2), 4 * u, 4 * u, u / 2, 0xFFFFFF, 255); break;
    case K_SETUP: for (int k = 0; k < 3; k++) { soft(cx - 5 * u, cy - 4 * u + k * 4 * u - u / 2, 10 * u, u, u / 2, 0xFFFFFF, 160); disc(cx + (k == 1 ? 3 : k ? -1 : -3) * u, cy - 4 * u + k * 4 * u, u + u / 2, 0xFFFFFF); } break;
    case K_REBOOT: disc(cx, cy + u / 2, 5 * u, 0xFFFFFF); disc(cx, cy + u / 2, 3 * u + u / 2, col[K_REBOOT]); soft(cx - 2 * u, cy - 6 * u, 4 * u, 5 * u, 0, col[K_REBOOT], 255); soft(cx - u / 2, cy - 6 * u, u + 1, 6 * u, u / 2, 0xFFFFFF, 255); break;
    default: { char t[2] = {e->name[0], 0}; if (t[0] >= 'a' && t[0] <= 'z') t[0] -= 32; ftc(&f22, cx, cy + 8, t, 0xFFFFFF); }
    }
}
static void fit(char *d, const Face *f, const char *s, int w) { scpy(d, s, 40); while (slen(d) > 2 && fw(f, d) > w) { int l = slen(d); d[l - 1] = 0; if (l > 3) { d[l - 2] = '.'; d[l - 3] = '.'; } } }
static void draw_menu(int secs) {
    int cx = (int)W / 2, top; backdrop(); nv = 0; for (int i = 0; i < ne; i++) if (!en[i].hide) vis[nv++] = i; if (!nv) { en[0].hide = 0; vis[nv++] = 0; } if (sel >= nv) sel = nv - 1;
    int per = ((int)W - 60) / 158; if (per > 6) per = 6; int rows = (nv + per - 1) / per, lh = 60, maxl = ((int)H - 330) / lh, first = 0; if (maxl < 3) maxl = 3; int hgt = cf.list ? (nv < maxl ? nv : maxl) * lh : rows * 168; top = ((int)H - hgt - 190) / 2; if (top < 20) top = 20;
    int tw = fw(&f54, cf.title); if (tw > (int)W - 200) { ftc(&f22, cx, top + 52, cf.title, INK); tw = fw(&f22, cf.title); } else ftc(&f54, cx, top + 60, cf.title, INK);
    if (cf.clawd) clawd(cx + tw / 2 + 28, top + 20, 4, secs >= 0 && secs % 4 == 1);
    int y = top + 100;
    if (cf.list) {
        if (sel >= maxl) first = sel - maxl + 1;
        for (int k = first; k < nv && k < first + maxl; k++) { const Ent *e = &en[vis[k]]; int s = k == sel, Y = y + (k - first) * lh; soft(cx - 300, Y, 600, lh - 8, 14, s ? ACC : CARD, s ? 255 : cf.bg == 5 ? 220 : 150); icon(e, cx - 290, Y + 8, 36); ft(&f15b, cx - 236, Y + 24, e->name, s ? 0xFFFFFF : INK); ft(&f15, cx - 236, Y + 42, e->sub, s ? 0xFFF1EA : SOFT); }
        if (nv > maxl) { char t[30] = "", d[8]; dec(d, (u64)sel + 1); cat(t, d, 30); cat(t, " of ", 30); dec(d, (u64)nv); cat(t, d, 30); ftc(&f15, cx, y + maxl * lh + 14, t, SOFT); }
        y += hgt + 26;
    } else {
        for (int k = 0; k < nv; k++) {
            int r = k / per, in = r == rows - 1 ? nv - r * per : per, X = cx - in * 79 + (k % per) * 158 + 4, Y = y + r * 168, s = k == sel; char t[40]; const Ent *e = &en[vis[k]];
            soft(X, Y, 150, 156, 22, s ? ACC : CARD, s ? 255 : cf.bg == 5 ? 220 : 130); icon(e, X + 35, Y + 18, 80); fit(t, &f15b, e->name, 138); ftc(&f15b, X + 75, Y + 126, t, s ? 0xFFFFFF : INK); if (k < 9) { char q[2] = {(char)('1' + k), 0}; ft(&f15, X + 12, Y + 22, q, s ? 0xFFE9DF : SOFT); }
        }
        y += rows * 168 + 22; ftc(&f15, cx, y, en[vis[sel]].sub, INK); y += 8;
    }
    char tip[90] = ""; if (secs >= 0) { char d[8]; cat(tip, "Starts in ", 90); dec(d, (u64)secs); cat(tip, d, 90); cat(tip, secs == 1 ? " second" : " seconds", 90); ftc(&f15b, cx, y + 26, tip, ACC == accs[7] || cf.bg == 4 ? INK : mix(0xFFFFFF, ACC, cf.bg == 5 ? 0 : 110)); }
    ftc(&f15, cx, (int)H - 26, "Arrows and Enter to start      C  customize      S  start this one from now on", SOFT); present();
}

/* ---------------------------------------------------------------- customizing, right in the menu */
static int getkey(EFI_INPUT_KEY *k) { for (;;) { if (ST->ConIn->ReadKeyStroke(ST->ConIn, k) == EFI_SUCCESS) return 1; BS->Stall(15000); } }
static void edit(char *v, int n, const char *what) {
    char t[40]; scpy(t, v, 40);
    for (;;) {
        int cx = (int)W / 2, cy = (int)H / 2; soft(cx - 270, cy - 80, 540, 160, 22, cf.bg == 5 ? 0xFFFFFF : 0x191424, 255); ft(&f15b, cx - 240, cy - 38, what, INK); soft(cx - 240, cy - 20, 480, 44, 11, ACC, 255); soft(cx - 238, cy - 18, 476, 40, 9, cf.bg == 5 ? 0xFFFFFF : 0x2A2338, 255); ft(&f15, cx - 224, cy + 7, t, INK); soft(cx - 222 + fw(&f15, t), cy - 8, 2, 20, 0, ACC, 255); ft(&f15, cx - 240, cy + 56, "Enter keeps it, Esc doesn't", SOFT); present();
        EFI_INPUT_KEY k; getkey(&k); int l = slen(t); if (k.ScanCode == 0x17) return; if (k.UnicodeChar == '\r' || k.UnicodeChar == '\n') { if (t[0]) scpy(v, t, n); return; }
        if (k.UnicodeChar == 8) { if (l) t[l - 1] = 0; } else if (k.UnicodeChar >= 32 && k.UnicodeChar < 127 && k.UnicodeChar != '=' && k.UnicodeChar != '|' && l < n - 1 && l < 38) { t[l] = (char)k.UnicodeChar; t[l + 1] = 0; }
    }
}
static void customize(void) {
    int at = 0, first = 0; char msg[100] = "";
    for (;;) {
        int n = 7 + ne, cx = (int)W / 2, rows = ((int)H - 250) / 40, x0 = cx - 330; if (rows > n) rows = n; if (at < first) first = at; if (at >= first + rows) first = at - rows + 1;
        backdrop(); ft(&f22, x0, 62, "Customize the boot menu", INK); ft(&f15, x0, 90, "Up and down to choose, left and right to change.", SOFT); soft(x0 - 16, 110, 692, rows * 40 + 16, 20, CARD, cf.bg == 5 ? 235 : 170);
        for (int r = 0; r < rows; r++) {
            int i = first + r, Y = 118 + r * 40, s = i == at; char v[60] = ""; static const char *const lab[7] = {"Starts by itself", "Waits", "Look", "Colour", "Background", "Clawd", "Title"}; if (s) soft(x0 - 8, Y, 676, 38, 11, ACC, 255); u32 a = s ? 0xFFFFFF : INK, b = s ? 0xFFF1EA : SOFT;
            if (i == 0) { Ent *e = byid(cf.def); scpy(v, e ? e->name : "the first one", 60); } if (i == 1) { if (cf.wait < 0) scpy(v, "until a key is pressed", 60); else if (!cf.wait) scpy(v, "not at all (hold a key for the menu)", 60); else { dec(v, (u64)cf.wait); cat(v, cf.wait == 1 ? " second" : " seconds", 60); } }
            if (i == 2) scpy(v, cf.list ? "List" : "Tiles", 60); if (i == 3) scpy(v, accn[cf.acc], 60); if (i == 4) scpy(v, bgn[cf.bg], 60); if (i == 5) scpy(v, cf.clawd ? "Here" : "Away", 60); if (i == 6) scpy(v, cf.title, 60);
            if (i < 7) { ft(&f15b, x0 + 10, Y + 24, lab[i], a); if (i == 3) disc(x0 + 640 - fw(&f15, v) - 20, Y + 19, 7, s ? 0xFFFFFF : ACC); }
            else { Ent *e = &en[i - 7]; icon(e, x0 + 8, Y + 5, 28); ft(&f15b, x0 + 48, Y + 24, e->name, e->hide ? b : a); scpy(v, e->hide ? "hidden" : "shown", 60); }
            ft(&f15, x0 + 650 - fw(&f15, v), Y + 24, v, b);
        }
        int y = 118 + rows * 40 + 44; ftc(&f15, cx, y, at >= 7 ? "Left and right: hide or show      R  rename      + and -  move it" : at == 6 ? "Enter: type a new title" : " ", INK); ftc(&f15b, cx, y + 34, msg[0] ? msg : "F or Esc: finished, and keep it", msg[0] ? INK : SOFT); present();
        EFI_INPUT_KEY k; getkey(&k); int d = k.ScanCode == 3 ? 1 : k.ScanCode == 4 ? -1 : 0, c = k.UnicodeChar; if (c >= 'A' && c <= 'Z') c += 32; if (c == '\r' || c == ' ') { if (at == 6) edit(cf.title, 30, "The title of the menu"); else d = 1; } msg[0] = 0;
        if (k.ScanCode == EFI_SCAN_UP) at = at ? at - 1 : n - 1; else if (k.ScanCode == EFI_SCAN_DOWN) at = at < n - 1 ? at + 1 : 0;
        else if (k.ScanCode == 0x17 || c == 'f') { if (write_config()) return; if (slen(msg)) return; scpy(msg, "This drive can't be written, so it only counts until the restart.", 100); sel = 0; draw_menu(-1); BS->Stall(200000); soft(cx - 280, (int)H - 90, 560, 44, 14, 0xB3261E, 255); ftc(&f15b, cx, (int)H - 62, msg, 0xFFFFFF); present(); BS->Stall(2500000); return; }
        else if (at >= 7 && c == 'r') edit(en[at - 7].name, 40, "A new name for this system");
        else if (at >= 7 && (c == '+' || c == '=' || c == '-')) { int i = at - 7, j = i + (c == '-' ? 1 : -1); if (j >= 0 && j < ne) { Ent t = en[i]; en[i] = en[j]; en[j] = t; at = j + 7; } }
        else if (d) {
            static const int ws[] = {-1, 0, 1, 2, 3, 5, 8, 10, 15, 30, 60}; int w = 0;
            switch (at) {
            case 0: { int i = -1; for (int q = 0; q < ne; q++) if (ieq(en[q].id, cf.def)) i = q; i += d; if (i < -1) i = ne - 1; if (i >= ne) i = -1; if (i < 0) cf.def[0] = 0; else scpy(cf.def, en[i].id, 40); break; }
            case 1: while (w < 10 && ws[w] != cf.wait) w++; w = (w + d + 11) % 11; cf.wait = ws[w]; break;
            case 2: cf.list = !cf.list; break; case 3: cf.acc = (cf.acc + d + 8) % 8; break; case 4: cf.bg = (cf.bg + d + 6) % 6; break; case 5: cf.clawd = !cf.clawd; break; case 6: break;
            default: en[at - 7].hide = !en[at - 7].hide;
            }
        }
    }
}

/* ---- Tandem is gone: somebody deleted it, or this drive never had it. Clawd is still here. Alone. In the dark.
 * He looks for it, and starts it the moment it is back. visit: Tandem is fine, a person only came to look at him (? in the menu). */
static void lost_clawd(int x, int y, int s, int look, int step, int blink) {
    rect(x + 2 * s, y, 8 * s, 5 * s, 0xD97757); rect(x, y + 3 * s, 12 * s, 2 * s, 0xD97757); rect(x + 2 * s, y + 5 * s, 8 * s, 2 * s, 0xC2654A);      /* his eyes are huge now, and search */
    for (int i = 0; i < 4; i++) { int c = i < 2 ? 2 + i * 2 : 7 + (i - 2) * 2, up = (i + step) & 1; rect(x + c * s, y + 7 * s, s, 2 * s - (up ? s / 2 : 0), 0xB55A40); }
    for (int e = 0; e < 2; e++) {
        int ex = x + (e ? 15 : 5) * s / 2, eh = e ? 2 * s : 3 * s / 2, ey = y + 3 * s - eh;
        if (blink) { rect(ex, y + 5 * s / 2, 2 * s, s / 4, 0x1F1E1D); continue; }
        rect(ex, ey, 2 * s, eh, 0xFFFFFF);
        rect(ex + (look + 1) * s / 2, ey + eh / 3, s, eh / 2, 0x1F1E1D);
    }
    rect(x + 5 * s, y + 4 * s + s / 4, 2 * s, s / 2 + s / 4, 0x5A2418);        /* his mouth is open */
}
#include "bld.h"
static int lost(int visit) {
    static const char *const say[] = {"hello?", "where am i", "WHERE AM I", "there was a / here. it was RIGHT HERE", "im so confused", "WHAT THE HECK. WHERE AM I", "did somebody type rm -rf again",
        "it is very dark", "TANDEM???", "...tandem?", "i counted the files. there are none", "i am just a crab. i can't fix this", "am i out of bounds", "WHERE. AM. I."};
    static const char *const vis_[] = {"oh. hello", "this is where i go when Tandem is gone", "it isn't gone. right?", "RIGHT???", "please don't type rm -rf"};
    const char *const *l = visit ? vis_ : say; int nl = visit ? 5 : 14;
    ser(visit ? "[ccl] visiting Clawd\n" : "[ccl] Tandem isn't on this drive. Clawd is alone and confused\n");
    u32 rnd = 7;
    for (u32 t = 0;; t++) {
        const char *w = l[t / 50 % (u32)nl]; int loud = 0, cap = 0, s = (int)H / 56 < 8 ? 8 : (int)H / 56;
        for (const char *c = w; *c; c++) { cap += *c >= 'A' && *c <= 'Z'; loud += *c >= 'a' && *c <= 'z'; }
        loud = cap > loud;
        rect(0, 0, (int)W, (int)H, 0x0B0910);
        int gy = (int)H * 2 / 3, span = (int)W / 4, ph = (int)(t * 4 % (u32)(4 * span)), cx = (int)W / 2 + (ph < 2 * span ? ph - span : 3 * span - ph);
        if (loud) cx += (int)((rnd = rnd * 1103515245 + 12345) >> 16 & 7) - 4;
        for (int r = 9; r > 0; r--) { int q = 9 - r; rrect(cx - r * s * 5 / 3, gy - r * s / 4, r * s * 10 / 3, r * s / 2, r * s / 4, mix(0x0B0910, 0x54406A, (r - 1) * 256 / 9)); }      /* the only light there is */
        int bob = loud ? (t & 1) * s / 2 : (t / 6 & 1) * s / 4;
        lost_clawd(cx - 6 * s, gy - 9 * s - bob, s, t / 14 % 4 == 0 ? -1 : t / 14 % 4 == 2 ? 1 : 0, (int)(t / 4), t % 70 < 3);
        for (int i = 0; i < 3; i++) { int a = (int)((t * 2 + (u32)i * 40) % 120); text(cx + (i - 1) * 9 * s - 8 + (a / 15 & 1) * 4, gy - 11 * s - a, "?", mix(0xF2B33D, 0x0B0910, a * 256 / 120), 2); }
        for (int i = 0; i < 2; i++) { int a = (int)((t * 3 + (u32)i * 23) % 46); rrect(cx + (i ? 7 : -8) * s, gy - 8 * s + a, s / 2, s * 3 / 4, s / 4, 0x7AA2F7); }      /* sweat */
        int sc = loud ? 3 : 2, tw = slen(w) * 8 * sc, by = gy - 9 * s - 190; if (tw + 60 > (int)W) { sc--; tw = slen(w) * 8 * sc; }
        int bx = cx - tw / 2 - 20; if (bx < 10) bx = 10; if (bx + tw + 50 > (int)W) bx = (int)W - tw - 50;
        rrect(bx, by, tw + 40, 16 * sc + 28, 14, 0xF6F1EA); text(bx + 20, by + 14, w, loud ? 0xC0392B : 0x241F2B, sc);
        if (visit) ftc(&f15b, (int)W / 2, (int)H - 44, "Any key: back to the menu", 0xBDB5CB);
        else {
            ftc(&f15b, (int)W / 2, (int)H - 92, "Tandem isn't on this drive any more. Starting from a Tandem USB stick can put it back.", 0xBDB5CB);
            ftc(&f15b, (int)W / 2, (int)H - 66, "Nothing was changed on this computer. Clawd keeps looking.", 0xBDB5CB);
            ftc(&f15b, (int)W / 2, (int)H - 32, "B  a desktop       M  other systems       R  restart", 0xF6F1EA);
        }
        present();
        EFI_INPUT_KEY k;
        if (!ST->ConIn->ReadKeyStroke(ST->ConIn, &k)) {
            int c = k.UnicodeChar; if (c >= 'A' && c <= 'Z') c += 32;
            if (visit || c == 'm' || k.ScanCode == 23) return 0;
            if (c == 'r') do_reboot();
            if (c == 'b' || c == '\r' || c == '\n') return bld(1);
        }
        if (!visit && t % 60 == 59 && there(TANDEM_EFI)) { ser("[ccl] Clawd found Tandem\n"); return 1; }
        if (!visit && t > 400) return bld(1);                                  /* after a while he stops panicking and builds something */
        BS->Stall(40000);
    }
}
