/* BLD, the Bootloader Desktop. When Tandem is gone, this is what is left: a small desktop inside CCL that Clawd put together.
 * It reads every drive, and writes only in one case: when a person says "Put Tandem back" and another drive has one (docs/CCL.md). Part of ccl.c. */
#define klog(...) (void)0
#define test_fault(n) (void)0
#define guard(n, f, x) (f(x), 1)
typedef signed char i8_;
#define i8 i8_
static u32 ticks;
typedef struct { int abs, x, y, b; } PEv;
static PEv pq[256]; static volatile int pqh, pqt;
#include "../kernel/efi/hid.h"
static EFI_SIMPLE_POINTER *bsp; static EFI_ABSOLUTE_POINTER *bap; static int bapple, mx, my, mb, mseen;
static void ptr_start(void) {
    EFI_GUID a = GUID_SIMPLE_POINTER, b = GUID_ABSOLUTE_POINTER; const CHAR16 *v = ST->FirmwareVendor;
    bapple = v && v[0] == 'A' && v[1] == 'p' && v[2] == 'p' && v[3] == 'l' && v[4] == 'e'; bsp = 0; bap = 0; pqh = pqt = 0; mx = (int)W / 2; my = (int)H / 2; mb = 0;
    if (!bapple) hid_scan();                                                   /* Apple's firmware crashes when its USB devices are taken over */
    if (BS->LocateProtocol(&a, 0, (void **)&bsp)) bsp = 0;
    if (BS->LocateProtocol(&b, 0, (void **)&bap)) bap = 0;
}
static void ptr_stop(void) { for (int i = 0; i < 24; i++) if (hp[i].state == 1) hp[i].io->AsyncInterrupt(hp[i].io, hp[i].ep, 0, 0, 0, 0, 0); memset(hp, 0, sizeof hp); usbptrs = 0; }      /* whatever starts next wants them */
static int ptr_get(int *b) {                                                  /* one movement or button at a time */
    if (pqt != pqh) { PEv e = pq[pqt]; pqt = (pqt + 1) & 255; if (e.abs) { mx = e.x * (int)W / 65536; my = e.y * (int)H / 65536; } else { mx += e.x; my += e.y; } *b = e.b & 1; }
    else {
        EFI_SP_STATE s; EFI_AP_STATE p; int got = 0;
        if (bsp && bsp->Mode && !bsp->GetState(bsp, &s)) { int rx = bsp->Mode->ResolutionX ? (int)bsp->Mode->ResolutionX : 1, ry = bsp->Mode->ResolutionY ? (int)bsp->Mode->ResolutionY : 1; rx = rx > 8 ? rx / 8 : 1; ry = ry > 8 ? ry / 8 : 1; mx += s.RelativeMovementX / rx; my += s.RelativeMovementY / ry; *b = s.LeftButton != 0; got = 1; }
        else if (bap && bap->Mode && bap->Mode->AbsoluteMaxX > bap->Mode->AbsoluteMinX && bap->Mode->AbsoluteMaxY > bap->Mode->AbsoluteMinY && !bap->GetState(bap, &p)) { mx = (int)((p.CurrentX - bap->Mode->AbsoluteMinX) * W / (bap->Mode->AbsoluteMaxX - bap->Mode->AbsoluteMinX)); my = (int)((p.CurrentY - bap->Mode->AbsoluteMinY) * H / (bap->Mode->AbsoluteMaxY - bap->Mode->AbsoluteMinY)); *b = p.ActiveButtons & 1; got = 1; }
        if (!got) return 0;
    }
    mx = mx < 0 ? 0 : mx >= (int)W ? (int)W - 1 : mx; my = my < 0 ? 0 : my >= (int)H ? (int)H - 1 : my; mseen = 1; return 1;
}

/* ---- drives and files, only for reading */
typedef struct { EFI_HANDLE h; EFI_FILE *r; int own, tandem; } Vol;
static Vol vo[12]; static int nvo;
typedef struct { char n[44]; int dir; u64 sz; } Fil;
static void vols(void) {
    EFI_GUID gs = GUID_SFS, gl = GUID_LOADED_IMAGE; EFI_HANDLE *h = 0; UINTN n = 0; EFI_LOADED_IMAGE *me = 0; EFI_SFS *s;
    for (int i = 0; i < nvo; i++) vo[i].r->Close(vo[i].r);
    nvo = 0; BS->HandleProtocol(IMG, &gl, (void **)&me); if (BS->LocateHandleBuffer(2, &gs, 0, &n, &h) || !h) return;
    for (int own = 1; own >= 0; own--) for (UINTN i = 0; i < n && nvo < 12; i++) {
        if ((me && h[i] == me->DeviceHandle) != own) continue; Vol *v = &vo[nvo];
        if (BS->HandleProtocol(h[i], &gs, (void **)&s) || s->OpenVolume(s, &v->r)) continue; v->h = h[i]; v->own = own; v->tandem = isfile(v->r, TANDEM_EFI); nvo++;
    }
    BS->FreePool(h);
}
static int ls(EFI_FILE *r, const char *path, Fil *o, int max) {
    static u8 b[1200]; CHAR16 p[128]; EFI_FILE *d; int n = 0; wide(p, path, 128); if (r->Open(r, &d, p, 1, 0)) return -1;
    for (int k = 0; k < 2000 && n < max; k++) {
        UINTN sz = sizeof b - 2; if (d->Read(d, &sz, b) || !sz) break; if (sz < 82) { n = -1; break; } const CHAR16 *nm = (const CHAR16 *)(b + 80); if (nm[0] == '.' && (!nm[1] || nm[1] == '.')) continue;
        int i = 0; for (; nm[i] && i < 43; i++) o[n].n[i] = nm[i] > 31 && nm[i] < 127 ? (char)nm[i] : '?'; o[n].n[i] = 0; o[n].dir = (*(u64 *)(b + 72) & 16) != 0; o[n].sz = *(u64 *)(b + 8); n++;
    }
    d->Close(d); return n;
}
static int peek(EFI_FILE *r, const char *path, char *o, int max) {             /* the start of a file, as text; how much, -1 not there, -2 not text */
    CHAR16 p[128]; EFI_FILE *f; UINTN n = (UINTN)max - 1; wide(p, path, 128); if (r->Open(r, &f, p, 1, 0)) return -1;
    if (f->Read(f, &n, o)) n = 0; f->Close(f); int odd = 0; for (UINTN i = 0; i < n; i++) if ((u8)o[i] < 9 || o[i] == 127) odd++; o[n] = 0; return odd ? -2 : (int)n;
}
static void join(char *o, const char *cwd, const char *a, int n) {             /* a path from here: /, .. and all */
    char t[160] = ""; if (*a != '/') scpy(t, cwd, 160); cat(t, "/", 160); cat(t, a, 160); o[0] = 0;
    for (char *p = t; *p;) { while (*p == '/') p++; char *q = p; while (*q && *q != '/') q++; char c = *q; *q = 0; if (*p && !ieq(p, ".")) { if (ieq(p, "..")) { int l = slen(o); while (l && o[l - 1] != '/') l--; o[l ? l - 1 : 0] = 0; } else { cat(o, "/", n); cat(o, p, n); } } if (!c) break; p = q + 1; }
    if (!o[0]) scpy(o, "/", n);
}
static void size_(char *o, u64 v) { if (v >= 10u << 20) { dec(o, v >> 20); cat(o, " MB", 24); } else if (v >= 10u << 10) { dec(o, v >> 10); cat(o, " KB", 24); } else { dec(o, v); cat(o, " B", 24); } }

/* ---- the desktop */
enum { A_FIX, A_FILES, A_TERM, A_SNAKE, A_NOTE, A_MENU, A_OFF, NA };
static const char *const an[NA] = {"Put Tandem back", "Files", "Terminal", "Snake", "Clawd's diary", "Other systems", "Restart"};
static const u32 ac[NA] = {0x3E9B50, 0x3F7CF0, 0x23212B, 0x7BB13C, 0xC58A12, 0x8460E0, 0x6A7180};
static struct { int open, x, y, w, h; } bw[5]; static int zo[5], nzo, dragw, dragx, dragy, bquit, bgone; static u32 *bgb;
static struct { int x, y, w, h, id; } ht[64]; static int nht;
static void hit(int x, int y, int w, int h, int id) { if (nht < 64) { ht[nht].x = x; ht[nht].y = y; ht[nht].w = w; ht[nht].h = h; ht[nht++].id = id; } }
static void btn(int x, int y, int w, const char *t, int id, int on) { soft(x, y, w, 32, 9, on ? 0xD97757 : 0xE8E3EC, 255); ftc(&f15b, x + w / 2, y + 21, t, on ? 0xFFFFFF : 0x241F2B); hit(x, y, w, 32, id); }
static int top(void) { return nzo ? zo[nzo - 1] : -1; }
static void raise_(int a) { int k = 0; for (int i = 0; i < nzo; i++) if (zo[i] != a) zo[k++] = zo[i]; zo[k++] = a; nzo = k; }
static void closew(int a) { int k = 0; bw[a].open = 0; for (int i = 0; i < nzo; i++) if (zo[i] != a) zo[k++] = zo[i]; nzo = k; }

/* put Tandem back */
static int fst; static char fmsg[100], fname[44]; static void paint(void);                /* 0 nothing found yet, 1 another drive has one, 2 done, 3 it didn't work, 4 nothing is missing */
static int fvol(void) { for (int i = 0; i < nvo; i++) if (!vo[i].own && vo[i].tandem) return i; return -1; }
/* Many computers only wake up the drive they start from. This wakes up the rest; the mice are given back first, and taken again after. */
static void wake_all(void) {
    EFI_HANDLE *h = 0; UINTN n = 0; ptr_stop(); if (!BS->LocateHandleBuffer(0, 0, 0, &n, &h) && h) { for (UINTN i = 0; i < n; i++) BS->ConnectController(h[i], 0, 0, 1); BS->FreePool(h); } if (!bapple) hid_scan();
}
static void fix_look(void) { if (fst != 3) wake_all(); vols(); if (nvo && vo[0].own && vo[0].tandem) { fst = bgone ? 2 : 4; return; } fst = fvol() >= 0; }
static int copy1(EFI_FILE *from, EFI_FILE *to, const CHAR16 *p) {              /* 1 fine, 0 not. Never over a file that is there; what doesn't read back the same is deleted again */
    EFI_FILE *a, *b; u64 n = 0; u8 *m = 0, *c = 0; int ok = 0; if (isfile(to, p) || !isfile(from, p)) return 1; if (from->Open(from, &a, p, 1, 0)) return 0;
    a->SetPosition(a, ~0ull); a->GetPosition(a, &n); a->SetPosition(a, 0);
    if (n && n < 256u << 20 && !BS->AllocatePool(EfiLoaderData, n, (void **)&m) && !BS->AllocatePool(EfiLoaderData, 1 << 20, (void **)&c)) {
        UINTN g = n; ok = !a->Read(a, &g, m) && g == n;
        if (ok && !(ok = !to->Open(to, &b, p, 3 | 1ull << 63, 0))) ; else if (ok) {
            for (u64 at = 0; ok && at < n; at += 1 << 20) { UINTN k = n - at < 1 << 20 ? n - at : 1 << 20, w = k; ok = !((EFI_STATUS (*)(EFI_FILE *, UINTN *, void *))b->Write)(b, &w, m + at) && w == k; scpy(fmsg, "Copying ", 100); cat(fmsg, fname, 100); cat(fmsg, "  ", 100); { char d[12]; dec(d, at * 100 / n); cat(fmsg, d, 100); cat(fmsg, "%", 100); } if (!at || at % (8 << 20) == 0) paint(); }
            b->Close(b);
            if (ok && !(ok = !to->Open(to, &b, p, 1, 0))) ; else if (ok) { for (u64 at = 0; ok && at < n; at += 1 << 20) { UINTN k = n - at < 1 << 20 ? n - at : 1 << 20, w = k; ok = !b->Read(b, &w, c) && w == k; for (UINTN i = 0; ok && i < k; i++) ok = c[i] == m[at + i]; } b->Close(b); }
            if (!ok && !to->Open(to, &b, p, 3, 0)) ((EFI_STATUS (*)(EFI_FILE *))b->Delete)(b);
        }
    }
    if (m) BS->FreePool(m); if (c) BS->FreePool(c); a->Close(a); return ok;
}
static int ends(const CHAR16 *p, const CHAR16 *e) { int a = 0, b = 0; while (p[a]) a++; while (e[b]) b++; if (a < b) return 0; for (int i = 0; i < b; i++) if (p[a - b + i] != e[i]) return 0; return 1; }
static int copyall(EFI_FILE *from, EFI_FILE *to, const CHAR16 *path, int depth) {      /* every file that is missing. The kernel that starts isn't copied here */
    static u8 b[8][1200]; EFI_FILE *d, *x; int ok = 1; if (depth > 7) return 1; if (from->Open(from, &d, path, 1, 0)) return 0;
    if (to->Open(to, &x, path, 3 | 1ull << 63, 16)) { d->Close(d); return 0; } x->Close(x);
    while (ok) {
        UINTN sz = 1200 - 2; if (d->Read(d, &sz, b[depth])) { ok = 0; break; } if (!sz) break; const CHAR16 *nm = (const CHAR16 *)(b[depth] + 80); if (nm[0] == '.') continue;
        CHAR16 p[200] = {0}; wcat(p, path, 200); wcat(p, L"\\", 200); wcat(p, nm, 200); int k = 0; for (; nm[k] && k < 40; k++) fname[k] = nm[k] > 31 && nm[k] < 127 ? (char)nm[k] : '?'; fname[k] = 0;
        if (*(u64 *)(b[depth] + 72) & 16) ok = copyall(from, to, p, depth + 1); else if (!ends(p, TANDEM_EFI) && !ends(p, L"\\CCL.TXT")) ok = copy1(from, to, p);
    }
    d->Close(d); return ok;
}
static void fix_do(void) {
    int v = fvol(), ok = v >= 0 && nvo && vo[0].own; if (!ok) { fix_look(); return; }
    ser("[ccl] putting Tandem back\n");
    if (ok) ok = copyall(vo[v].r, vo[0].r, L"\\TANDEM", 0); if (ok) { scpy(fname, "the kernel", 44); ok = copy1(vo[v].r, vo[0].r, TANDEM_EFI); }      /* the one that starts comes last: before that, nothing pretends to be whole */
    if (ok) { EFI_FILE *n; UINTN w = 20; if (!vo[0].r->Open(vo[0].r, &n, L"\\TANDEM\\DEJAVU.TXT", 3 | 1ull << 63, 0)) { ((EFI_STATUS (*)(EFI_FILE *, UINTN *, const void *))n->Write)(n, &w, "something happened\r\n"); n->Close(n); } }      /* Clawd won't remember what, only that */
    fmsg[0] = 0; if (ok) fix_look(); if (!ok || fst != 2) fst = 3; ser(fst == 2 ? "[ccl] Tandem is back\n" : "[ccl] Tandem could not be put back\n");
}
static void d_fix(int x, int y, int w, int h) {
    static const char *const a[5] = {"Tandem's kernel is missing from this drive.", "Another drive here has a Tandem.", "Tandem is back!", "That didn't work.", "Nothing is missing. Tandem is on this drive."};
    static const char *const b[5] = {"Plug in a USB stick with Tandem on it, and look again.", "BLD can copy the missing files from it. Nothing else is changed.", "It can start now.", "The drive may be full or locked. No other file was changed.", "This button is for the day it isn't."}; (void)h;
    ft(&f22, x + 24, y + 40, a[fst], 0x241F2B); ft(&f15, x + 24, y + 70, fmsg[0] ? fmsg : b[fst], 0x6A6372);
    if (fst == 1) { btn(x + 24, y + 96, 170, "Put Tandem back", 100, 1); btn(x + 206, y + 96, 190, "Start the other one", 101, 0); } else if (fst == 2) btn(x + 24, y + 96, 150, "Start Tandem", 102, 1); else btn(x + 24, y + 96, 130, "Look again", 103, 1);
    ft(&f15, x + 24, y + 158, "Enter does what the orange button says.", 0x8A8294); (void)w;
}
/* files */
static int fv = -1, fn, fs_, fview, fscr; static char fp[128] = "/", ftxt[6000]; static Fil fl[400];
static void f_list(void) { fs_ = 0; fview = 0; if (fv < 0) { vols(); fn = nvo; return; } fn = ls(vo[fv].r, fp, fl, 400); if (fn < 0) fn = 0; }
static void f_up(void) { if (fview) { fview = 0; return; } if (fv < 0) return; if (!fp[1]) fv = -1; else { char t[128]; join(t, fp, "..", 128); scpy(fp, t, 128); } f_list(); }
static void f_open(void) {
    if (fview || fs_ >= fn) return; if (fv < 0) { fv = fs_; scpy(fp, "/", 128); f_list(); return; }
    char t[128]; join(t, fp, fl[fs_].n, 128); if (fl[fs_].dir) { scpy(fp, t, 128); f_list(); return; }
    int n = peek(vo[fv].r, t, ftxt, sizeof ftxt); if (n < 0) scpy(ftxt, "This isn't text, so there is nothing to read here.", sizeof ftxt); else if (!n) scpy(ftxt, "This file is empty.", sizeof ftxt); fview = 1; fscr = 0;
}
static void d_files(int x, int y, int w, int h) {
    char t[160]; if (fv < 0) scpy(t, "Drives", 160); else { scpy(t, "Drive ", 160); { char d[8]; dec(d, (u64)fv + 1); cat(t, d, 160); } cat(t, ": ", 160); cat(t, fp, 160); if (fview) { cat(t, fp[1] ? "/" : "", 160); cat(t, fl[fs_].n, 160); } }
    btn(x + 14, y + 10, 60, "Up", 110, 0); ft(&f15b, x + 88, y + 31, t, 0x241F2B); int rows = (h - 62) / 24;
    if (fview) { char l[100]; int k = 0, r = 0, cols = (w - 36) / 8; if (cols > 99) cols = 99; for (char *p = ftxt;; p++) { if (!*p || *p == '\n' || k >= cols) { l[k] = 0; if (r >= fscr && r - fscr < (h - 62) / 18) text(x + 18, y + 54 + (r - fscr) * 18, l, 0x241F2B, 1); r++; k = 0; if (!*p) break; if (*p == '\n') continue; } if (*p >= 32) l[k++] = *p; else if (*p == '\t') l[k++] = ' '; } return; }
    int f0 = fs_ >= rows ? fs_ - rows + 1 : 0;
    for (int i = f0; i < fn && i - f0 < rows; i++) {
        int Y = y + 52 + (i - f0) * 24, on = i == fs_; if (on) soft(x + 10, Y, w - 20, 24, 6, 0xD97757, 255); u32 c = on ? 0xFFFFFF : 0x241F2B; char n[64];
        if (fv < 0) { scpy(n, "Drive ", 64); char d[8]; dec(d, (u64)i + 1); cat(n, d, 64); cat(n, vo[i].own ? ", where the bootloader is" : vo[i].tandem ? ", has a Tandem" : "", 64); } else scpy(n, fl[i].n, 64);
        soft(x + 20, Y + 5, 16, 13, 3, fv < 0 ? 0x8E93A0 : fl[i].dir ? 0x3F7CF0 : 0xCFC8D6, 255); ft(&f15, x + 46, Y + 17, n, c); if (fv >= 0 && !fl[i].dir) { char s[24]; size_(s, fl[i].sz); ft(&f15, x + w - 24 - fw(&f15, s), Y + 17, s, on ? 0xFFFFFF : 0x8A8294); }
        hit(x + 10, Y, w - 20, 24, 200 + i - f0); 
    }
    if (!fn) ft(&f15, x + 24, y + 78, "Nothing in here.", 0x6A6372);
}
/* terminal */
static char tl[60][100], ti[96], tcwd[128] = "/"; static int tn, tv;
static void tout(const char *s) { for (;;) { if (tn == 60) { memmove(tl[0], tl[1], sizeof tl - sizeof tl[0]); tn--; } int k = 0; while (*s && *s != '\n' && k < 98) { tl[tn][k] = *s >= 32 && *s < 127 ? *s : ' '; k++; s++; } tl[tn++][k] = 0; if (!*s || (*s == '\n' && !s[1])) return; if (*s == '\n') s++; } }
static void openw(int a);
static void t_run(void) {
    char l[200], c[96], a[96], p[128]; int k = 0; scpy(l, "bld:", 200); cat(l, tcwd, 200); cat(l, " $ ", 200); cat(l, ti, 200); tout(l); { char *s = ti; while (*s == ' ') s++; while (*s && *s != ' ') c[k++] = *s++; c[k] = 0; while (*s == ' ') s++; scpy(a, s, 96); } ti[0] = 0; if (!c[0]) return;
    if (!nvo) vols(); EFI_FILE *r = tv < nvo ? vo[tv].r : 0;
    if (ieq(c, "help")) tout("ls, cd, cat, pwd   look around. cd 2: goes to drive 2\ndrives   repair   boot   menu   restart\nsnake   diary   files   clear   uname   whereami   rm");
    else if (ieq(c, "clear")) tn = 0; else if (ieq(c, "uname")) tout("BLD, the Bootloader Desktop, on CCL 2.0. An OS on UEFI, if you squint");
    else if (ieq(c, "whereami")) tout(bgone ? "out of bounds" : "in the bootloader. Tandem is fine, it is right there");
    else if (ieq(c, "pwd")) tout(tcwd); else if (ieq(c, "rm")) tout(bgone ? "rm: there is nothing left. are you happy now" : "rm: not in here. BLD only deletes nothing");
    else if (ieq(c, "drives")) { vols(); for (int i = 0; i < nvo; i++) { scpy(l, "", 200); dec(l, (u64)i + 1); cat(l, vo[i].own ? ":  where the bootloader is" : ":  another drive", 200); if (vo[i].tandem) cat(l, ", has a Tandem", 200); tout(l); } }
    else if (ieq(c, "repair")) openw(A_FIX); else if (ieq(c, "snake")) openw(A_SNAKE); else if (ieq(c, "diary")) openw(A_NOTE); else if (ieq(c, "files")) openw(A_FILES);
    else if (ieq(c, "boot")) { if (there(TANDEM_EFI)) bquit = 2; else tout("boot: Tandem isn't on this drive. repair puts it back"); } else if (ieq(c, "menu")) bquit = 1; else if (ieq(c, "restart") || ieq(c, "reboot")) do_reboot();
    else if (ieq(c, "cd")) { if (a[0] >= '1' && a[0] <= '9' && a[1] == ':') { if (a[0] - '1' < nvo) { tv = a[0] - '1'; scpy(tcwd, "/", 128); } else tout("cd: no such drive"); } else { static Fil q[1]; join(p, tcwd, a[0] ? a : "/", 128); if (r && ls(r, p, q, 1) >= 0) scpy(tcwd, p, 128); else tout("cd: no such folder"); } }
    else if (ieq(c, "ls")) { static Fil q[120]; join(p, tcwd, a, 128); int n = r ? ls(r, p, q, 120) : -1; if (n < 0) tout("ls: no such folder"); else if (!n) tout("(nothing)"); l[0] = 0; for (int i = 0; i < n; i++) { if (slen(l) + slen(q[i].n) > 74) { tout(l); l[0] = 0; } cat(l, q[i].n, 200); cat(l, q[i].dir ? "/  " : "  ", 200); } if (l[0]) tout(l); }
    else if (ieq(c, "cat")) { static char b[3000]; join(p, tcwd, a, 128); int n = r && a[0] ? peek(r, p, b, sizeof b) : -1; tout(n == -1 ? "cat: no such file" : n == -2 ? "cat: that isn't text" : b); }
    else { scpy(l, c, 200); cat(l, ": there is no such thing here. There is hardly anything here. Try help", 200); tout(l); }
}
static void d_term(int x, int y, int w, int h) {
    rect(x, y, w, h - 8, 0x14111A); soft(x, y + h - 20, w, 20, 10, 0x14111A, 255); int rows = (h - 40) / 18, f = tn > rows ? tn - rows : 0, cols = (w - 24) / 8; char l[240];
    for (int i = f; i < tn; i++) { scpy(l, tl[i], cols + 1 < 240 ? cols + 1 : 240); text(x + 12, y + 10 + (i - f) * 18, l, l[0] == 'b' && l[3] == ':' ? 0x9FD67A : 0xE8E3EC, 1); }
    scpy(l, "bld:", 240); cat(l, tcwd, 240); cat(l, " $ ", 240); cat(l, ti, 240); if (ticks / 12 & 1) cat(l, "_", 240); text(x + 12, y + 10 + (tn - f) * 18, l, 0xF6F1EA, 1);
}
/* snake */
#define SW_ 24
#define SH_ 14
static u8 sx[SW_ * SH_], sy[SW_ * SH_]; static int sl, sdx, sdy, sfx, sfy, sdead, sbest; static u32 srnd = 99;
static int rnd_(int n) { srnd = srnd * 1103515245 + 12345 + ticks; return (int)((srnd >> 16) % (u32)n); }
static void s_food(void) { for (int t = 0; t < 500; t++) { sfx = rnd_(SW_); sfy = rnd_(SH_); int in = 0; for (int i = 0; i < sl; i++) in |= sx[i] == sfx && sy[i] == sfy; if (!in) return; } }
static void s_new(void) { sl = 3; sdx = 1; sdy = 0; sdead = 0; for (int i = 0; i < 3; i++) { sx[i] = (u8)(6 - i); sy[i] = 7; } s_food(); }
static void s_step(void) {
    if (sdead) return; int x = sx[0] + sdx, y = sy[0] + sdy; if (x < 0 || y < 0 || x >= SW_ || y >= SH_) { sdead = 1; return; } for (int i = 0; i < sl - 1; i++) if (sx[i] == x && sy[i] == y) { sdead = 1; return; }
    int eat = x == sfx && y == sfy; if (eat && sl < SW_ * SH_ - 1) sl++; for (int i = sl - 1; i; i--) { sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; } sx[0] = (u8)x; sy[0] = (u8)y; if (sl - 3 > sbest) sbest = sl - 3; if (eat) s_food();
}
static void d_snake(int x, int y, int w, int h) {
    int c = (w - 28) / SW_, X = x + (w - c * SW_) / 2, Y = y + 34; char t[60] = "Eaten: ", d[12]; (void)h; dec(d, (u64)sl - 3); cat(t, d, 60); cat(t, "    Best: ", 60); dec(d, (u64)sbest); cat(t, d, 60); ft(&f15b, X, y + 23, t, 0x241F2B);
    rect(X, Y, c * SW_, c * SH_, 0x1E2A18); disc(X + sfx * c + c / 2, Y + sfy * c + c / 2, c / 2 - 2, 0xE5484D); for (int i = 0; i < sl; i++) rect(X + sx[i] * c + 1, Y + sy[i] * c + 1, c - 2, c - 2, i ? 0x7BB13C : 0xD97757);
    if (sdead) { soft(X + c * SW_ / 2 - 150, Y + c * SH_ / 2 - 26, 300, 52, 12, 0xF6F1EA, 255); ftc(&f15b, X + c * SW_ / 2, Y + c * SH_ / 2 + 6, "Ouch. Enter starts again", 0x241F2B); hit(X, Y, c * SW_, c * SH_, 120); }
}
static void d_note(int x, int y, int w, int h) {
    static const char *const l[] = {"Day 1. Somebody deleted the slash. I was standing on it.", "Day 1, later. It is dark. I found a box of windows.", "Day 1, still. I made a dock. It holds seven things.", "Day 1. Is it still day 1? There is no sun in the bootloader.", "I put up a terminal. I typed rm. It said there is nothing left.", "If you have a USB stick with Tandem: the green button.", "I would like to go home now.", "                                                - Clawd"}; (void)w; (void)h;
    for (int i = 0; i < 8; i++) ft(&f15, x + 24, y + 36 + i * 27, i == 5 && !bgone ? "Oh. Tandem isn't gone. Then this is a story. A sad one." : l[i], 0x3A3142);
}
static void openw(int a) {
    static const int s[5][2] = {{560, 210}, {600, 400}, {660, 380}, {540, 370}, {520, 280}};
    if (a == A_MENU) { bquit = 1; return; } if (a == A_OFF) { do_reboot(); return; }
    if (!bw[a].open) { bw[a].open = 1; bw[a].w = s[a][0]; bw[a].h = s[a][1]; bw[a].x = ((int)W - s[a][0]) / 2 - 70 + a * 34; bw[a].y = 56 + a * 24; if (a == A_FIX) fix_look(); if (a == A_FILES) { fv = -1; f_list(); } if (a == A_SNAKE) s_new(); if (a == A_TERM && !tn) tout("BLD terminal. help shows what is left"); }
    raise_(a); ser("[ccl] BLD opened "); ser(an[a]); ser("\n");
}
static int csay = -1; static u32 csayt, cwalk; static int ccx;
static void paint(void) {
    memcpy(fb, bgb, (UINTN)W * H * 4); nht = 0; char t[40];
    /* Clawd, on the ground above the dock */
    static const char *const sy_[] = {"welcome to BLD", "i built this myself", "it has a dock and everything", "we don't talk about the slash", "in this OS, we boot on UEFI", "do you have a USB stick", "i miss Tandem", "try snake. it's all i have"};
    static const char *const sv_[] = {"oh. a visitor", "this is my emergency desktop", "Tandem is fine. right?", "in this OS, we boot on UEFI", "try snake", "RIGHT???"};
    { int s = 6, gy = (int)H - 104, sp = (int)W - 160, ph = (int)(cwalk * 2 % (u32)(2 * sp)); ccx = 80 + (ph < sp ? ph : 2 * sp - ph); int rest = csay >= 0; lost_clawd(ccx - 6 * s, gy - 9 * s - (rest ? 0 : (int)(ticks / 6 & 1)), s, mx < ccx - 40 ? -1 : mx > ccx + 40 ? 1 : 0, rest ? 0 : (int)(ticks / 4), ticks % 80 < 3); hit(ccx - 6 * s, gy - 9 * s, 12 * s, 9 * s, 90);
      if (rest) { const char *w = bgone ? sy_[csay % 8] : sv_[csay % 6]; int tw = fw(&f15b, w), bx = ccx - tw / 2 - 14; if (bx < 8) bx = 8; if (bx + tw + 36 > (int)W) bx = (int)W - tw - 36; soft(bx, gy - 9 * s - 44, tw + 28, 32, 12, 0xF6F1EA, 255); ft(&f15b, bx + 14, gy - 9 * s - 23, w, 0x241F2B); } }
    /* the bar on top */
    rect(0, 0, (int)W, 28, 0x0E0B14); ft(&f15b, 14, 20, "BLD", 0xF2A98C); ft(&f15, 54, 20, top() >= 0 ? an[top()] : "Bootloader Desktop", 0xE8E3EC);
    { EFI_TIME e; if (!ST->RuntimeServices->GetTime(&e, 0) && e.Hour < 24 && e.Minute < 60) { t[0] = (char)('0' + e.Hour / 10); t[1] = (char)('0' + e.Hour % 10); t[2] = ':'; t[3] = (char)('0' + e.Minute / 10); t[4] = (char)('0' + e.Minute % 10); t[5] = 0; ft(&f15b, (int)W - 60, 20, t, 0xE8E3EC); } }
    /* the dock */
    int dw = NA * 66 + 14, dx = ((int)W - dw) / 2, dy = (int)H - 84, lab = -1; soft(dx, dy, dw, 72, 18, 0x1B1622, 215);
    for (int i = 0; i < NA; i++) {
        int x = dx + 12 + i * 66, y = dy + 9, in = mseen && mx >= x && mx < x + 54 && my >= y && my < y + 54, cx = x + 27, cy = y + 27; soft(x, y, 54, 54, 14, ac[i], 255); if (in) { soft(x, y, 54, 54, 14, 0xFFFFFF, 40); lab = i; } hit(x, y, 54, 54, 10 + i);
        if (i == A_FIX) { soft(cx - 14, cy - 5, 28, 10, 5, 0xFFFFFF, 255); soft(cx - 5, cy - 14, 10, 28, 5, 0xFFFFFF, 255); } else if (i == A_FILES) { soft(cx - 15, cy - 11, 13, 8, 3, 0xFFFFFF, 255); soft(cx - 15, cy - 8, 30, 20, 4, 0xFFFFFF, 255); } else if (i == A_TERM) text(cx - 14, cy - 14, ">_", 0x9FD67A, 2);
        else if (i == A_SNAKE) { soft(cx - 15, cy + 4, 30, 9, 4, 0xFFFFFF, 255); soft(cx + 6, cy - 12, 9, 25, 4, 0xFFFFFF, 255); disc(cx - 9, cy - 8, 4, 0xE5484D); } else if (i == A_NOTE) { soft(cx - 12, cy - 15, 24, 30, 4, 0xFFFFFF, 255); for (int k = 0; k < 4; k++) rect(cx - 7, cy - 8 + k * 5, 14, 2, 0xC58A12); }
        else if (i == A_MENU) for (int k = 0; k < 4; k++) soft(cx + (k & 1 ? 2 : -14), cy + (k & 2 ? 2 : -14), 12, 12, 4, 0xFFFFFF, 255); else { disc(cx, cy, 14, 0xFFFFFF); disc(cx, cy, 9, ac[i]); rect(cx - 3, cy - 17, 6, 15, ac[i]); soft(cx - 1, cy - 16, 3, 13, 1, 0xFFFFFF, 255); }
        if (i < 5 && bw[i].open) disc(cx, dy + 67, 2, 0xF6F1EA);
    }
    /* windows */
    for (int k = 0; k < nzo; k++) {
        int a = zo[k], x = bw[a].x, y = bw[a].y, w = bw[a].w, h = bw[a].h, on = k == nzo - 1; int keep = nht;
        soft(x - 3, y + 5, w + 6, h + 4, 14, 0, 90); soft(x, y, w, h, 12, a == A_TERM ? 0x14111A : 0xFBF9F6, 255); soft(x, y, w, 34, 12, on ? 0xF3ECE4 : 0xE2DCE6, 255); rect(x, y + 20, w, 14, on ? 0xF3ECE4 : 0xE2DCE6); disc(x + 19, y + 17, 7, 0xFF5F57); ftc(&f15b, x + w / 2, y + 22, an[a], 0x241F2B);
        for (int q = 0; q < keep; q++) if (ht[q].x + ht[q].w > x && ht[q].x < x + w && ht[q].y + ht[q].h > y && ht[q].y < y + h) { if (ht[q].x >= x && ht[q].x + ht[q].w <= x + w && ht[q].y >= y && ht[q].y + ht[q].h <= y + h) ht[q].w = 0; }
        hit(x, y, w, h, 20 + a); hit(x, y, w, 34, 30 + a); hit(x + 6, y + 4, 26, 26, 40 + a);
        if (a == A_FIX) d_fix(x, y + 34, w, h - 34); if (a == A_FILES) d_files(x, y + 34, w, h - 34); if (a == A_TERM) d_term(x, y + 34, w, h - 34); if (a == A_SNAKE) d_snake(x, y + 34, w, h - 34); if (a == A_NOTE) d_note(x, y + 34, w, h - 34);
    }
    if (lab >= 0) { int tw = fw(&f15b, an[lab]), x = dx + 39 + lab * 66; soft(x - tw / 2 - 12, dy - 36, tw + 24, 28, 9, 0x0E0B14, 240); ftc(&f15b, x, dy - 17, an[lab], 0xFFFFFF); }
    if (!nzo) ftc(&f15, (int)W / 2, dy - 150, "1 to 7 open things. Tab switches windows, Esc closes them. A mouse works too.", 0x9A8FAA);
    if (mseen) for (int j = 0; j < 19; j++) { int n = j < 13 ? j * 2 / 3 + 1 : j < 16 ? 4 : 0; for (int i = 0; i < n; i++) pix(mx + i, my + j, i == 0 || i == n - 1 || j == 15 ? 0x111111 : 0xFFFFFF, 255); }
    present();
}
static void act(int id, int down2) {
    if (id >= 10 && id < 10 + NA) openw(id - 10); else if (id >= 20 && id < 25) raise_(id - 20); else if (id >= 30 && id < 35) { raise_(id - 30); dragw = id - 29; dragx = mx - bw[id - 30].x; dragy = my - bw[id - 30].y; } else if (id >= 40 && id < 45) closew(id - 40);
    else if (id == 90) { csay++; csayt = ticks; } else if (id == 100) fix_do(); else if (id == 101) { int v = fvol(); static Ent e; if (v >= 0) { memset(&e, 0, sizeof e); scpy(e.name, "the other Tandem", 40); e.dev = vo[v].h; wcat(e.path, FALL, 128); now_ = &e; ptr_stop(); boot_other(); ptr_start(); } } else if (id == 102) bquit = 2; else if (id == 103) fix_look();
    else if (id == 110) f_up(); else if (id == 120) s_new(); else if (id >= 200 && id < 300) { int rows = (bw[A_FILES].h - 96) / 24, f0 = fs_ >= rows ? fs_ - rows + 1 : 0, i = f0 + id - 200; if (i == fs_ && down2) f_open(); else if (i < fn) fs_ = i; }
}
static int bld(int gone) {                                                     /* 1: start Tandem, 0: back to the menu */
    if (!bgb && BS->AllocatePool(EfiLoaderData, (UINTN)W * H * 4, (void **)&bgb)) return 0;
    ser(gone ? "[ccl] BLD, the bootloader desktop. Tandem is gone\n" : "[ccl] BLD, the bootloader desktop. Tandem is fine\n");
    bgone = gone; bquit = 0; nzo = 0; for (int i = 0; i < 5; i++) bw[i].open = 0; csay = 0; csayt = ticks; tv = 0; scpy(tcwd, "/", 128);
    for (u32 y = 0; y < H; y++) { u32 c = mix(0x5A3550, 0x0D0A18, (int)(y * 256 / H)); for (u32 x = 0; x < W; x++) fb[y * PITCH + x] = C(c); }
    for (u32 i = 0; i < 90; i++) { u32 s = i * 2654435761u; pix((int)(s % W), (int)((s >> 9) % (H * 2 / 3)), 0xFFFFFF, 60 + (int)(s >> 24) / 2); }
    ftc(&f54, (int)W / 2, (int)H / 2 - 70, "BLD", 0x6E5570); ftc(&f15b, (int)W / 2, (int)H / 2 - 40, "Bootloader Desktop", 0x8D7391); rect(0, (int)H - 104, (int)W, 104, 0x1A1222); memcpy(bgb, fb, (UINTN)W * H * 4);
    ptr_start(); wake_all(); vols(); fst = 0; fmsg[0] = 0; u32 lastc = 0; int lastid = -1;
    while (!bquit) {
        int b = mb; EFI_INPUT_KEY k; ticks++; if (csay < 0) cwalk++; else if (ticks - csayt > 90) csay = -1 - csay; if (csay < 0 && ticks - csayt > 420) { csay = -csay; csayt = ticks; }
        if (csay < -100) csay = -1;
        for (int n = 0; n < 64 && ptr_get(&b); n++) {
            if (b && !mb) { int id = -1; for (int i = 0; i < nht; i++) if (ht[i].w && mx >= ht[i].x && mx < ht[i].x + ht[i].w && my >= ht[i].y && my < ht[i].y + ht[i].h) id = ht[i].id; if (id == 90 && csay < 0) csay = -csay - 1; int two = id == lastid && ticks - lastc < 16; lastid = id; lastc = ticks; mb = b; act(id, two); break; }
            if (b && dragw) { bw[dragw - 1].x = mx - dragx; bw[dragw - 1].y = my - dragy < 28 ? 28 : my - dragy; } if (!b) dragw = 0; mb = b;
        }
        while (!bquit && ST->ConIn->ReadKeyStroke(ST->ConIn, &k) == EFI_SUCCESS) {
            int c = k.UnicodeChar, s = k.ScanCode, a = top(); if (c == 27) s = 23;
            if (s == 23) { if (a >= 0) closew(a); continue; } if (c == '\t') { if (nzo > 1) raise_(zo[0]); continue; } if (s >= 11 && s < 11 + NA) { openw(s - 11); continue; }
            if (a == A_TERM) { int l = slen(ti); if (c == '\r' || c == '\n') t_run(); else if (c == 8 || c == 127) { if (l) ti[l - 1] = 0; } else if (c >= 32 && c < 127 && l < 90) { ti[l] = (char)c; ti[l + 1] = 0; } continue; }
            if (c >= '1' && c < '1' + NA) { openw(c - '1'); continue; } int ent = c == '\r' || c == '\n';
            if (a == A_FIX && ent) act(fst == 1 ? 100 : fst == 2 ? 102 : 103, 0);
            if (a == A_FILES) { if (ent || s == 3) f_open(); else if (c == 8 || c == 127 || s == 4) f_up(); else if (fview) { if (s == 1 && fscr) fscr--; if (s == 2) fscr++; } else if (s == 1 && fs_) fs_--; else if (s == 2 && fs_ < fn - 1) fs_++; }
            if (a == A_SNAKE) { if (ent && sdead) s_new(); if (s == 1 && !sdy) { sdx = 0; sdy = -1; } else if (s == 2 && !sdy) { sdx = 0; sdy = 1; } else if (s == 3 && !sdx) { sdx = 1; sdy = 0; } else if (s == 4 && !sdx) { sdx = -1; sdy = 0; } }
        }
        if (top() == A_SNAKE && ticks % 5 == 0) s_step(); if (!bapple && ticks % 100 == 0) hid_scan();
        if (!bquit) paint(); BS->Stall(25000);
    }
    ptr_stop(); for (int i = 0; i < nvo; i++) vo[i].r->Close(vo[i].r); nvo = 0; ser(bquit == 2 ? "[ccl] BLD starts Tandem\n" : "[ccl] BLD closed\n"); return bquit == 2;
}
