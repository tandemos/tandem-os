/* Tandem OS - Tandem Guard. Three jobs, all without the network:
 *   1. a program or app whose contents are on the list of known malware doesn't start, and goes to /Quarantine
 *   2. a program that asks for functions mostly used by malware starts with a warning
 *   3. programs can't change Tandem's own folders, so nothing can hide there and come back at the next start
 * The list is what is built in plus /etc/guard.txt: lines of "sha256 name". A list only knows what somebody put on it. */
#include "os.h"
#include "net.h"
static const u32 K[64] = {0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
static u32 ror(u32 v, int n) { return v >> n | v << (32 - n); }
static void blk(u32 *h, const u8 *p) {
    u32 w[64], s[8];
    for (int i = 0; i < 16; i++) w[i] = (u32)p[i * 4] << 24 | (u32)p[i * 4 + 1] << 16 | (u32)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) w[i] = w[i - 16] + w[i - 7] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    for (int i = 0; i < 8; i++) s[i] = h[i];
    for (int i = 0; i < 64; i++) {
        u32 a = s[7] + (ror(s[4], 6) ^ ror(s[4], 11) ^ ror(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + K[i] + w[i], b = (ror(s[0], 2) ^ ror(s[0], 13) ^ ror(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        for (int k = 7; k; k--) s[k] = s[k - 1];
        s[4] += a; s[0] = a + b;
    }
    for (int i = 0; i < 8; i++) h[i] += s[i];
}
static void hash(const u8 *d, u32 n, char *hex) {
    u32 h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}, i = 0; u8 t[128];
    for (; n - i >= 64; i += 64) blk(h, d + i);
    u32 r = n - i, l = r < 56 ? 64 : 128; memset(t, 0, sizeof t); if (r) memcpy(t, d + i, r); t[r] = 0x80;
    for (int k = 0; k < 8; k++) t[l - 1 - k] = (u8)((u64)n * 8 >> (k * 8));
    blk(h, t); if (l == 128) blk(h, t + 64);
    for (int k = 0; k < 64; k++) hex[k] = "0123456789abcdef"[h[k / 8] >> (28 - k % 8 * 4) & 15]; hex[64] = 0;
}
void guard_hash(const u8 *d, u32 n, char *hex) { hash(d, n, hex); }
static int has(const u8 *d, u32 n, const char *s) { u32 l = (u32)slen(s); for (u32 i = 0; i + l <= n; i++) if (d[i] == (u8)s[0] && !memcmp(d + i, s, l)) return 1; return 0; }
/* The antivirus test file every scanner agrees to report (eicar.org). It is harmless. Kept scrambled here, or scanners would report Tandem. */
static int eicar(const u8 *d, u32 n) {
    static const u8 x[68] = {'X'^7,'5'^7,'O'^7,'!'^7,'P'^7,'%'^7,'@'^7,'A'^7,'P'^7,'['^7,'4'^7,'\\'^7,'P'^7,'Z'^7,'X'^7,'5'^7,'4'^7,'('^7,'P'^7,'^'^7,')'^7,'7'^7,'C'^7,'C'^7,')'^7,'7'^7,'}'^7,'$'^7,'E'^7,'I'^7,'C'^7,'A'^7,'R'^7,'-'^7,'S'^7,'T'^7,'A'^7,'N'^7,'D'^7,'A'^7,'R'^7,'D'^7,'-'^7,'A'^7,'N'^7,'T'^7,'I'^7,'V'^7,'I'^7,'R'^7,'U'^7,'S'^7,'-'^7,'T'^7,'E'^7,'S'^7,'T'^7,'-'^7,'F'^7,'I'^7,'L'^7,'E'^7,'!'^7,'$'^7,'H'^7,'+'^7,'H'^7,'*'^7};
    if (n < 68 || n > 128) return 0;
    for (int i = 0; i < 68; i++) if (d[i] != (x[i] ^ 7)) return 0;
    return 1;
}
int guard_look(const u8 *d, u32 n, char *why, int wn) {                      /* 0 nothing found, 1 suspicious, 2 known malware */
    why[0] = 0;
    if (!d || !n) return 0;
    if (eicar(d, n)) { scpy(why, "the harmless antivirus test file (EICAR)", wn); return 2; }
    char h[65]; hash(d, n, h);
    int f = fs_resolve("/etc/guard.txt", 0);
    for (const char *p = f > 0 ? fs[f].data : 0; p && *p;) {
        int k = 0; while (k < 64 && lower(p[k]) == h[k]) k++;
        if (k == 64) { p += 64; while (*p == ' ' || *p == '\t') p++; int o = 0; while (*p && *p != '\n' && *p != '\r' && o < wn - 1) { why[o++] = *p >= 32 ? *p : '?'; p++; } why[o] = 0; if (!o) scpy(why, "known malware", wn); return 2; }
        while (*p && *p != '\n') p++; if (*p) p++;
    }
    if (n > 256 && d[0] == 'M' && d[1] == 'Z') {
        if (has(d, n, "WriteProcessMemory") && (has(d, n, "CreateRemoteThread") || has(d, n, "QueueUserAPC") || has(d, n, "SetThreadContext"))) { scpy(why, "it can put its own code into other programs", wn); return 1; }
        if (has(d, n, "SetWindowsHookEx") && has(d, n, "GetAsyncKeyState") && (has(d, n, "InternetOpen") || has(d, n, "WinHttpOpen"))) { scpy(why, "it can record keys and send them away", wn); return 1; }
        if (has(d, n, "vssadmin") && has(d, n, "delete shadows")) { scpy(why, "it deletes backups, as ransomware does", wn); return 1; }
    }
    return 0;
}

/* ---------------------------------------------------------------- folders programs may read but not change */
static u32 nblock, saidat; static int inq(int n) { int q = fs_child(0, "Quarantine"); for (int i = 0; n > 0 && i < 64; i++, n = fs[n].parent) if (n == q) return 1; return 0; }
int guard_locked(int n) {
    static const char *const L[] = {"System", "etc", "Programs", "Applications", "Quarantine", "Packages", "Accounts", 0};
    for (int i = 0; n > 0 && i < 64; i++, n = fs[n].parent) if (!fs[n].parent) { for (int k = 0; L[k]; k++) if (!scmp(fs[n].name, L[k])) return 1; return 0; }
    return 0;
}
int guard_deny(const char *prog, int n) {                                    /* a program wants to change this: 1 means no */
    if (!guard_locked(n)) return 0;
    char p[160]; fs_path(n, p, sizeof p); nblock++; klog("guard: %s may not change %s", prog, p);
    if (!saidat || ticks - saidat > 1000) { char b[120]; fmt(b, sizeof b, "%s tried to change %s", prog, p); toast("Guard blocked a change", b); saidat = ticks | 1; }
    redraw = 1; return 1;
}

int guard_new(const char *prog, int parent, const char *name) {              /* something new in a folder, or a new folder with a name of ours at the top */
    static const char *const L[] = {"System", "etc", "Programs", "Applications", "Quarantine", "Packages", "Accounts", 0};
    if (!parent) for (int k = 0; L[k]; k++) if (sieq(name, L[k])) return 1;
    return guard_deny(prog, parent);
}

/* ---------------------------------------------------------------- quarantine and scanning */
#define NR 24
static struct { char path[120], why[80]; int bad; } res[NR]; static int nres, scanned = -1, nmal; static char lastd[40];
static int qdir(void) { int d = fs_child(0, "Quarantine"); return d < 0 ? fs_new(0, "Quarantine", 1, 0) : d; }
static int isolate(int n) {                                                  /* the old place is kept in a note beside it */
    int q = qdir(); char p[160], nm[64]; if (q < 0 || n <= 0 || inq(n)) return 0;
    fs_path(n, p, sizeof p); scpy(nm, fs[n].name, 50);
    for (int i = 2; fs_child(q, nm) >= 0 && i < 100; i++) { char b[50]; scpy(b, fs[n].name, 44); fmt(nm, sizeof nm, "%s-%d", b, i); }
    scpy(fs[n].name, nm, sizeof fs[n].name); fs[n].parent = q; char t[80]; fmt(t, sizeof t, "%s.from", nm); if (slen(t) > 63) t[63] = 0; fs_new(q, t, 0, p); return 1;
}
int guard_start(int n, char *why, int wn) {                                  /* before a program starts: 1 may run */
    char w[80];
    if (inq(n)) { fmt(why, wn, "%s is in quarantine, so it can't start.", fs[n].name); return 0; }
    int r = guard_look((const u8 *)fs[n].data, (u32)fs[n].len, w, sizeof w);
    if (r == 2) { fmt(why, wn, "Guard stopped %s: %s. It is in quarantine now.", fs[n].name, w); klog("guard: %s", why); toast("Guard stopped a program", w); isolate(n); nmal++; redraw = 1; return 0; }
    if (r == 1) { char b[120]; fmt(b, sizeof b, "%s: %s", fs[n].name, w); klog("guard: warning, %s", b); toast("Guard: be careful with this one", b); }
    return 1;
}
int guard_app(const u8 *d, u32 n, const char *name) { char w[80]; if (guard_look(d, n, w, sizeof w) != 2) return 1; klog("guard: app %s not installed: %s", name, w); toast("Guard stopped an app", w); nmal++; return 0; }
static void scan(void) {
    int h, mi, s; nres = scanned = 0;
    for (int i = 1; i < MAXF; i++) {
        if (!fs[i].used || fs[i].dir || inq(i) || !fs[i].data) continue;
        char w[80]; int r = guard_look((const u8 *)fs[i].data, (u32)fs[i].len, w, sizeof w); scanned++;
        char nm[64]; fs_path(i, nm, sizeof nm); if (r && !scmp(nm, "/etc/guard.txt")) r = 0;
        if (!r) continue;
        if (nres < NR) { fs_path(i, res[nres].path, sizeof res[0].path); scpy(res[nres].why, w, sizeof res[0].why); res[nres++].bad = r; }
        if (r == 2) { isolate(i); nmal++; }
    }
    rtc_time(&h, &mi, &s); fmt(lastd, sizeof lastd, "%02d:%02d", h, mi); klog("guard: %d files checked, %d found", scanned, nres); redraw = 1;
}
static int qitem(int i) { int q = fs_child(0, "Quarantine"); for (int k = 1; q > 0 && k < MAXF; k++) if (fs[k].used && fs[k].parent == q) { int l = slen(fs[k].name); if (l > 5 && !scmp(fs[k].name + l - 5, ".from")) continue; if (!i--) return k; } return 0; }
static int note(int n) { char t[80]; fmt(t, sizeof t, "%s.from", fs[n].name); if (slen(t) > 63) t[63] = 0; return fs_child(fs[n].parent, t); }
static void drop(int n) { int f = note(n); if (f > 0) fs_del(f); fs_del(n); redraw = 1; }
static int restore(int n) {                                                  /* back where it was; Guard will still not start it if it is on the list */
    int f = note(n); if (f <= 0 || !fs[f].data) return 0;
    char p[160]; scpy(p, fs[f].data, sizeof p); int e = slen(p); while (e > 0 && p[e - 1] != '/') e--; char nm[64]; scpy(nm, p + e, sizeof nm); if (e > 1) p[e - 1] = 0; else p[1] = 0;
    int d = fs_resolve(p, 0); if (d < 0 || !fs[d].dir || fs_child(d, nm) >= 0) return 0;
    fs_del(f); scpy(fs[n].name, nm, sizeof fs[n].name); fs[n].parent = d; redraw = 1; return 1;
}
void guard_cmd(int ac, char **av, int agent, void (*out)(const char *)) {
    char b[260]; const char *c = ac > 1 ? av[1] : "";
    if (!scmp(c, "scan")) {
        scan(); for (int i = 0; i < nres; i++) { fmt(b, sizeof b, "%s  %s: %s\n", res[i].bad == 2 ? "MALWARE  " : "careful  ", res[i].path, res[i].why); out(b); }
        fmt(b, sizeof b, "%d files checked. %s\n", scanned, nres ? "Malware is in quarantine now; the others are only warnings." : "Nothing found."); out(b);
    } else if (!scmp(c, "list")) { int n; for (int i = 0; (n = qitem(i)) != 0; i++) { int f = note(n); fmt(b, sizeof b, "%d  %s  from %s\n", i + 1, fs[n].name, f > 0 && fs[f].data ? fs[f].data : "?"); out(b); } if (!qitem(0)) out("The quarantine is empty.\n"); }
    else if (!scmp(c, "restore") || !scmp(c, "delete")) {
        int n = ac > 2 ? qitem(katoi(av[2]) - 1) : 0;
        if (agent) out("Only a person can do that.\n"); else if (!n || katoi(av[2]) < 1) out("Which one? See guard list.\n"); else if (c[0] == 'd') { drop(n); out("Deleted.\n"); } else out(restore(n) ? "It is back where it was.\n" : "Its old place is gone or taken.\n");
    } else if (!scmp(c, "test")) { char e[70]; int h = fs_resolve("/tmp", 0); static const char p[] = "X5O!P%@AP[4\\PZX54(P^)7CC)7}$"; int k = 0; for (; p[k]; k++) e[k] = p[k]; const char *q = "EICAR-STAN" "DARD-ANTIVIRUS-TEST-FILE!$H+H*"; for (; *q; q++) e[k++] = *q; e[k] = 0; if (h < 0) h = fs_new(0, "tmp", 1, 0); fs_new(h, "virus-test.txt", 0, e); out("Made /tmp/virus-test.txt, a harmless file that every scanner reports. Now try: guard scan\n"); }
    else if (!scmp(c, "hash") && ac > 2) { int f = fs_resolve(av[2], 0); char h[65]; if (f <= 0 || fs[f].dir) out("There's no such file. Give the whole path.\n"); else { hash((const u8 *)fs[f].data, (u32)fs[f].len, h); out(h); out("\n"); } }
    else out("guard scan          checks every file\nguard list          what is in quarantine\nguard restore N     puts it back\nguard delete N      deletes it for good\nguard hash FILE     its SHA-256\nguard test          makes a harmless test file\n\nKnown malware is on the list in /etc/guard.txt, one \"sha256 name\" a line.\n");
}

/* ---------------------------------------------------------------- the app */
void guard_icon(int x, int y, int s, u32 c) { for (int j = 0; j < s; j++) { int h; if (j < s / 2) h = s * 7 / 16; else { int k = j - s / 2, m = s - s / 2; h = s * 7 / 16 * (m * m - k * k) / (m * m); } rect(x + s / 2 - h, y + j, h * 2, 1, c); } }
static void draw(Win *w, int ox, int oy, int cw, int ch) {
    char b[160]; int q = 0; while (qitem(q)) q++; int y = oy + 20;
    rect(ox, oy, cw, ch, 0xFFFDF8); rrect(ox + 16, y, cw - 32, 92, 12, q ? 0xFDF0D8 : 0xE4F2E8); guard_icon(ox + 34, y + 20, 52, q ? 0xC98A1B : 0x2E8B57);
    textb(ox + 106, y + 18, q ? "Something is in quarantine" : "Guard is watching", 0x2A2522);
    if (scanned < 0) scpy(b, "Programs are checked each time they start.", sizeof b); else fmt(b, sizeof b, "Scanned %d files at %s, %d found.", scanned, lastd, nres);
    text(ox + 106, y + 38, b, 0x5C544C); fmt(b, sizeof b, "Changes to system folders blocked: %u", nblock); text(ox + 106, y + 56, b, 0x5C544C);
    addhit(w, cw - 136, 50, 104, 32, 1); rrect(ox + cw - 136, oy + 50, 104, 32, 8, accent()); textc(ox + cw - 84, oy + 58, "Scan now", 0xFFFFFF);
    y += 110; textb(ox + 20, y, "Quarantine", 0x2A2522); y += 24;
    if (!q) { text(ox + 20, y, "Empty. Files that Guard stops are kept here, and can't start.", 0x7A7168); y += 26; }
    for (int i = 0; i < q && i < 4; i++, y += 44) {
        int n = qitem(i), f = note(n); rrect(ox + 16, y, cw - 32, 38, 8, 0xF5EFE6); textn(ox + 28, y + 4, fs[n].name, 34, 0x2A2522); fmt(b, sizeof b, "from %s", f > 0 && fs[f].data ? fs[f].data : "?"); textn(ox + 28, y + 20, b, 42, 0x7A7168);
        addhit(w, cw - 200, y - oy + 5, 84, 28, 10 + i); rrect(ox + cw - 200, y + 5, 84, 28, 7, 0xE6DED2); textc(ox + cw - 158, y + 11, "Put back", 0x2A2522); addhit(w, cw - 108, y - oy + 5, 78, 28, 20 + i); rrect(ox + cw - 108, y + 5, 78, 28, 7, 0xC0392B); textc(ox + cw - 69, y + 11, "Delete", 0xFFFFFF);
    }
    int any = 0; for (int i = 0; i < nres; i++) any += res[i].bad == 1;
    if (any && y < oy + ch - 90) { y += 6; textb(ox + 20, y, "Be careful with", 0x2A2522); y += 22; for (int i = 0; i < nres && y < oy + ch - 60; i++) if (res[i].bad == 1) { fmt(b, sizeof b, "%s: %s", res[i].path, res[i].why); textn(ox + 20, y, b, (cw - 40) / 8, 0x9A5B00); y += 18; } }
    text(ox + 20, oy + ch - 44, "Guard only knows malware that is on its list. Be careful with", 0x7A7168); text(ox + 20, oy + ch - 26, "programs from people you don't know.", 0x7A7168);
}
static void click(Win *w, int x, int y) { int id = hitat(w, x, y), n; if (id == 1) scan(); if (agent_input) { if (id >= 10) toast("Guard", "Only a person can do that"); return; } if (id >= 20 && (n = qitem(id - 20)) != 0) drop(n); else if (id >= 10 && id < 20 && (n = qitem(id - 10)) != 0 && !restore(n)) toast("Guard", "Its old place is gone or taken"); }
void guard_register(void) { static const App a = {"guard", "Guard", 0x2E8B57, 560, 440, 0, draw, click, 0, 0, 0, 0, 0, 0}; if (napps < APP_FOREIGN) apps[napps++] = a; }
