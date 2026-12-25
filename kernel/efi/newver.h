/* Tandem OS - before an update is written (part of disk.c): looks through the new version's files, compares each with the one on the drive,
 * and puts what is yours into it (Wi-Fi files, CCL's settings, agents, your own apps and programs), so an update doesn't lose them. */
#define MAXUP 400
UpF upf[MAXUP]; int upf_n, upf_kept, upf_lost; static int prep, upi; static u64 volat;      /* volat: where the volume begins in what is written */
static struct { u8 *b; u32 clb, fat, fatn, root, rootn, data, ncl; } F;
static u32 r16(const u8 *p) { return p[0] | (u32)p[1] << 8; } static void w16(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static int fopen_(u8 *b, u64 size) {
    memset(&F, 0, sizeof F); F.b = b; u32 ss = r16(b + 11), tot = r16(b + 19) ? r16(b + 19) : rd32(b + 32); if (ss != 512 || !b[13] || b[16] != 2 || (u64)tot * 512 > size) return 0;
    F.clb = b[13] * 512u; F.fat = r16(b + 14) * 512; F.fatn = r16(b + 22) * 512; F.root = F.fat + 2 * F.fatn; F.rootn = r16(b + 17); F.data = F.root + F.rootn * 32; if (F.data >= size) return 0; F.ncl = (u32)((tot * 512ull - F.data) / F.clb); if ((F.ncl + 2) * 2 > F.fatn) F.ncl = F.fatn / 2 - 2; return 1;
}
static u32 fnext(u32 c) { return c < 2 || c >= F.ncl + 2 ? 0xFFFF : r16(F.b + F.fat + c * 2); }
static void fset(u32 c, u32 v) { w16(F.b + F.fat + c * 2, v); w16(F.b + F.fat + F.fatn + c * 2, v); }
static u8 *fslot(u32 dir, u32 i) { if (!dir) return i < F.rootn ? F.b + F.root + i * 32 : 0; u32 per = F.clb / 32, hop = 0; while (i >= per) { dir = fnext(dir); i -= per; if (dir >= 0xFFF0 || dir < 2 || ++hop > F.ncl) return 0; } return dir >= 2 && dir < F.ncl + 2 ? F.b + F.data + (dir - 2) * F.clb + i * 32 : 0; }
/* the next file or folder after slot *i; its long name */
static u8 *fread1(u32 dir, u32 *i, char *nm) {
    char l[260]; int have = 0; memset(l, 0, sizeof l); u8 *e;
    while ((e = fslot(dir, (*i)++)) && e[0]) {
        if (e[0] == 0xE5) { have = 0; continue; }
        if (e[11] == 0x0F) { int s = (e[0] & 31) - 1; if (e[0] & 64) { memset(l, 0, sizeof l); have = 1; } if (s >= 0 && s < 19) { static const u8 at_[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30}; for (int k = 0; k < 13; k++) { u32 c = r16(e + at_[k]); l[s * 13 + k] = c == 0xFFFF ? 0 : c < 256 ? (char)c : '?'; } } continue; }
        if (e[11] & 8 || e[0] == '.') { have = 0; continue; }
        if (have && l[0]) scpy(nm, l, 72); else { int k = 0; for (int q = 0; q < 8 && e[q] != ' '; q++) nm[k++] = (char)e[q]; if (e[8] != ' ') { nm[k++] = '.'; for (int q = 8; q < 11 && e[q] != ' '; q++) nm[k++] = (char)e[q]; } nm[k] = 0; }
        return e;
    }
    return 0;
}
static u8 *ffind(u32 dir, const char *want) { u32 i = 0; char n[72]; u8 *e; while ((e = fread1(dir, &i, n))) if (sieq(n, want)) return e; return 0; }
static u32 falloc(u32 n) { u32 first = 0, last = 0, got = 0; for (u32 c = 2; c < F.ncl + 2 && got < n; c++) if (!fnext(c)) { if (last) fset(last, c); else first = c; fset(c, 0xFFFF); last = c; got++; } if (got == n) return first; while (first && first < 0xFFF0) { u32 q = fnext(first); fset(first, 0); first = q; } return 0; }
static u8 *fadd(u32 dir, const char *nm, int attr, const u8 *d, u32 len) {    /* a new file or folder in the volume; 0: no room */
    char s[12]; memset(s, ' ', 11); int L = slen(nm), dot = -1, plain = 1, b = 0, x = 0; for (int i = 0; i < L; i++) if (nm[i] == '.') dot = i;
    for (int i = 0; i < L; i++) { int c = nm[i], up = c >= 'a' && c <= 'z' ? c - 32 : c, good = (up >= 'A' && up <= 'Z') || (up >= '0' && up <= '9') || up == '_' || up == '-'; if (i == dot) continue; if (up != c || !good) plain = 0; if (!good) up = '_'; if (dot < 0 || i < dot) { if (b < 8) s[b++] = (char)up; else plain = 0; } else if (x < 3) s[8 + x++] = (char)up; else plain = 0; }
    if (!plain) for (int k = 1;; k++) { char t[8]; int tl = fmt(t, sizeof t, "~%d", k), q = b < 8 - tl ? b : 8 - tl, hit = 0; char c[12]; memcpy(c, s, 11); for (int i = 0; i < 8; i++) c[i] = i < q ? s[i] : i - q < tl ? t[i - q] : ' '; u8 *e; for (u32 i = 0; (e = fslot(dir, i)) && e[0]; i++) if (e[0] != 0xE5 && e[11] != 0x0F && !memcmp(e, c, 11)) hit = 1; if (!hit) { memcpy(s, c, 11); break; } if (k > 999) return 0; }
    u32 need = plain ? 1 : 1 + (u32)(L + 12) / 13, run = 0, i = 0; u8 *e;
    for (;; i++) { if (!(e = fslot(dir, i))) { if (!dir) return 0; u32 c = falloc(1), t = dir; if (!c) return 0; memset(F.b + F.data + (c - 2) * F.clb, 0, F.clb); while (fnext(t) < 0xFFF0) t = fnext(t); fset(t, c); e = fslot(dir, i); if (!e) return 0; } if (!e[0] || e[0] == 0xE5) { if (++run == need) break; } else run = 0; }
    u32 cl = (len + F.clb - 1) / F.clb, c = 0; if (attr & 16) cl = 1; if (cl && !(c = falloc(cl))) return 0; if (attr & 16) memset(F.b + F.data + (c - 2) * F.clb, 0, F.clb); else { u32 q = c, o = 0; while (o < len) { u32 k = len - o < F.clb ? len - o : F.clb; memcpy(F.b + F.data + (q - 2) * F.clb, d + o, k); o += k; q = fnext(q); } }
    u8 sum = 0; for (int k = 0; k < 11; k++) sum = (u8)((sum >> 1 | sum << 7) + (u8)s[k]);
    for (u32 k = 1; k < need; k++) { u8 *f = fslot(dir, i - k); static const u8 at_[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30}; memset(f, 0, 32); f[0] = (u8)(k | (k == need - 1 ? 64 : 0)); f[11] = 0x0F; f[13] = sum; for (int q = 0; q < 13; q++) { int p = ((int)k - 1) * 13 + q; w16(f + at_[q], p < L ? (u8)nm[p] : p == L ? 0 : 0xFFFF); } }
    memset(e, 0, 32); memcpy(e, s, 11); e[11] = (u8)attr; w16(e + 24, (2026 - 1980) << 9 | 12 << 5 | 25); w16(e + 26, c); wr32(e + 28, attr & 16 ? 0 : len);
    if (attr & 16) { u8 *g = F.b + F.data + (c - 2) * F.clb; memset(g, ' ', 11); g[0] = '.'; g[11] = 16; w16(g + 26, c); memset(g + 32, ' ', 11); g[32] = g[33] = '.'; g[43] = 16; w16(g + 58, dir); }
    return e;
}
static u32 fdir(u32 dir, const char *n, int make) { u8 *e = ffind(dir, n); if (!e && make) e = fadd(dir, n, 16, 0, 0); return e && e[11] & 16 ? r16(e + 26) : 0; }

static void what(const char *p, char *o, int n) {                             /* a file's name, for people */
    const char *f = p; for (const char *q = p; *q; q++) if (*q == '\\') f = q + 1; char b[64]; scpy(b, f, sizeof b); int l = slen(b);
    const char *app = sstr(p, ".app\\Contents"); if (app) { const char *q = app; while (q > p && q[-1] != '\\') q--; scpy(b, q, (int)(app - q) + 5 < 64 ? (int)(app - q) + 5 : 64); fmt(o, n, "%s", b); return; }
    if (starts(p, "\\EFI\\BOOT")) fmt(o, n, "CCL, the boot loader"); else if (sieq(f, "TKX64.EFI")) fmt(o, n, "TK kernel, Intel"); else if (sieq(f, "TKAA64.EFI")) fmt(o, n, "TK kernel, ARM"); else if (sieq(f, "TK.BIN")) fmt(o, n, "TK kernel, older PCs"); else if (sieq(p, "\\TANDEM\\KERNEL")) fmt(o, n, "XNU kernel");
    else if (sieq(f, "RVLINUX.GZ")) fmt(o, n, "Linux kernel"); else if (sieq(f, "RVINIT.GZ")) fmt(o, n, "Linux files"); else if (sieq(f, "JAVA.GZ")) fmt(o, n, "OpenJDK 21"); else if (starts(p, "\\TANDEM\\LINUX")) fmt(o, n, "Linux for CCL");
    else if (starts(p, "\\TANDEM\\APPS")) { if (l > 4) b[l - 4] = 0; for (int i = 1; b[i]; i++) b[i] = (char)lower(b[i]); fmt(o, n, "App %s", b); } else if (starts(p, "\\TANDEM\\WIFI")) fmt(o, n, "Wi-Fi files"); else if (sieq(f, "CCL.TXT")) fmt(o, n, "CCL's settings"); else if (sieq(f, "AGENTS.TXT")) fmt(o, n, "Agents you trust"); else if (starts(p, "\\TANDEM\\ETC")) fmt(o, n, "Settings %s", b); else fmt(o, n, "%s", b);
}
static void list(u32 dir, const char *path, int depth) {
    u32 i = 0; char n[72]; u8 *e; while ((e = fread1(dir, &i, n)) && upf_n < MAXUP) { char p[100]; fmt(p, sizeof p, "%s\\%s", path, n); u32 c = r16(e + 26); if (e[11] & 16) { if (depth < 6 && c >= 2) list(c, p, depth + 1); continue; } UpF *u = &upf[upf_n++]; memset(u, 0, sizeof *u); scpy(u->path, p, sizeof u->path); what(p, u->what, sizeof u->what); u->now = rd32(e + 28); u->at = c >= 2 ? volat + F.data + (u64)(c - 2) * F.clb : 0; }
}
static void keepdir(const char *path, u32 to) {                               /* files on the drive the new version doesn't have */
    EFI_GUID gs = GUID_SFS; EFI_SFS *s; EFI_FILE *root, *d; CHAR16 w[64]; int k = 0; for (; path[k] && k < 63; k++) w[k] = (CHAR16)path[k]; w[k] = 0; if (!bootdev || BS->HandleProtocol(bootdev, &gs, (void **)&s) || s->OpenVolume(s, &root)) return;
    if (!root->Open(root, &d, w, 1, 0)) { static u8 info[1024]; for (int g = 0; g < 500; g++) { UINTN z = sizeof info; if (d->Read(d, &z, info) || !z) break; if (*(u64 *)(info + 72) & 0x10) continue; CHAR16 *q = (CHAR16 *)(info + 80); char nm[72]; int l = 0; for (; q[l] && l < 71; l++) nm[l] = q[l] < 128 ? (char)q[l] : '_'; nm[l] = 0; if (nm[0] == '.' || ffind(to, nm)) continue;
            char p[150]; fmt(p, sizeof p, "%s\\%s", path, nm); u32 n = 0; u8 *b = drive_file(p, &n, 64u << 20); if (!b) { upf_lost++; continue; } if (fadd(to, nm, 32, b, n)) { upf_kept++; klog("update: keeps %s", p); } else { upf_lost++; klog("update: no room for %s", p); } kfree(b); } d->Close(d); }
    root->Close(root);
}
static void keepone(const char *path, const char *nm, u32 to) { u32 n = 0; if (ffind(to, nm)) return; u8 *b = drive_file(path, &n, 1 << 20); if (!b) return; if (fadd(to, nm, 32, b, n)) upf_kept++; else upf_lost++; kfree(b); }
static void prepare(void) {                                                   /* a bit at a time, from disk_tick */
    if (prep == 1) {
        upf_n = upf_kept = upf_lost = upi = 0; if (!fopen_((u8 *)mem + (how == 3 ? memoff : volat), fatn - (how == 3 ? 0 : volat))) { prep = 0; st = 1; return; } u32 t = fdir(0, "TANDEM", 0);
        if (t) { u32 q; if (drive_file("\\TANDEM\\WIFI\\CHIP.TRX", 0, 0) && (q = fdir(t, "WIFI", 1))) keepdir("\\TANDEM\\WIFI", q); keepone("\\TANDEM\\CCL.TXT", "CCL.TXT", t); keepone("\\TANDEM\\AGENTS.TXT", "AGENTS.TXT", t); if ((q = fdir(t, "APPS", 1))) keepdir("\\TANDEM\\APPS", q); if ((q = fdir(t, "PROGRAMS", 1))) keepdir("\\TANDEM\\PROGRAMS", q); }
        list(0, "", 0); for (int i = 1; i < upf_n; i++) for (int k = i; k && upf[k].at < upf[k - 1].at; k--) { UpF x = upf[k]; upf[k] = upf[k - 1]; upf[k - 1] = x; }      /* in the order they are written */
        prep = 2; redraw = 1; return;
    }
    for (u64 t0 = plat_ns(); upi < upf_n && plat_ns() - t0 < 40000000ull; upi++) {
        UpF *u = &upf[upi]; u32 n = 0; u8 *old = u->now ? drive_file(u->path, &n, 100u << 20) : 0; const u8 *nw = u->at ? (u8 *)mem + (how == 3 ? memoff : 0) + u->at : 0;
        u->was = n; u->st = !old ? drive_file(u->path, 0, 0) ? UP_CHANGED : UP_NEW : n == u->now && nw && !memcmp(old, nw, n) ? UP_SAME : UP_CHANGED; kfree(old);
    }
    redraw = 1; if (upi >= upf_n) { int c = 0; for (int i = 0; i < upf_n; i++) c += upf[i].st != UP_SAME; klog("update: %d files, %d new or changed, %d of yours kept, %d didn't fit", upf_n, c, upf_kept, upf_lost); prep = 0; st = 1; }
}
