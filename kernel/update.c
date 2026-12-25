/* Tandem OS - updates: asks GitHub whether there is a newer release, and puts it on the drive Tandem runs from.
 * /Programs/fetch does the talking (HTTPS) and checks the download against its checksum; efi/disk.c does the writing.
 * Nothing is written before the whole download is in memory and correct. Only a person can start an update. */
#include "os.h"

enum { IDLE, CHECKING, CURRENT, FOUND, LOADING, WRITING, READY, FAILED };
#define FILE_ "/tmp/tandem-update.iso"
int upd_auto = 1;
static int st, run, pct, told;
static u32 next_, bytes;
static char ver[16], why[100], got[160];
static int ln;

static void bad(const char *m) { st = FAILED; next_ = ticks + 360000;      /* no check by itself for an hour, or it would wipe away what went wrong */ scpy(why, m, sizeof why); klog("update: %s", why); redraw = 1; }
static void word(char *d, int n, const char **s) { int k = 0; while (**s == ' ') (*s)++; while (**s && **s != ' ') { if (k < n - 1) d[k++] = **s; (*s)++; } d[k] = 0; }
static void said(const char *s) {
    char w[16], b[80];
    word(w, sizeof w, &s);
    if (!scmp(w, "none")) st = CURRENT;
    else if (!scmp(w, "new")) {
        word(ver, sizeof ver, &s); while (*s == ' ') s++; bytes = (u32)katoi(s);
        if (st == CHECKING) st = FOUND;
        if (!told && st == FOUND) { told = 1; fmt(b, sizeof b, "Tandem %s is here", ver); toast(b, "Settings > Updates to get it"); }
    } else if (!scmp(w, "part")) { while (*s == ' ') s++; pct = katoi(s); }
    else if (!scmp(w, "done")) st = WRITING;
    else if (!scmp(w, "err")) { while (*s == ' ') s++; bad(s); }
    redraw = 1;
}
static void out(void *ctx, const char *s, int n) { (void)ctx; for (; n--; s++) { if (*s == '\n') { got[ln] = 0; said(got); ln = 0; } else if (*s != '\r' && ln < (int)sizeof got - 1) got[ln++] = *s; } }
static void done(void *ctx, int code, const char *err) {
    (void)ctx; (void)code;
    run = 0;
    if (st == CHECKING || st == LOADING) { bad(err ? err : "The update helper stopped. Try again."); return; }
    if (st != WRITING) return;
    int f = fs_resolve(FILE_, 0);
    if (f <= 0 || !fs[f].data) { bad("The download is gone. Try again."); return; }
    char *d = fs[f].data; int len = fs[f].len;
    fs[f].data = 0; fs[f].len = fs[f].cap = 0; fs_del(f);                    /* the memory is disk.c's now */
    disk_update(d, (u32)len);
}
static void start(const char *args, int s) {
    int f = prog_find("fetch", 0);
    if (run) return;
    if (net_online(got) != 1) { bad("Tandem isn't online."); return; }
    if (f <= 0) { bad("/Programs/fetch is missing."); return; }
    st = s; ln = pct = 0; why[0] = 0;
    run = prog_start(f, args, fs_resolve("/tmp", 0), out, 0, done, -1);
    if (!run) bad(prog_error());
    redraw = 1;
}
void upd_check(void) { if (st != LOADING && st != WRITING && st != READY) start("-update", CHECKING); }
void upd_press(void) {                                                       /* the button in Settings */
    if (st == READY) { if (!agent_input || agent_full) reboot(); return; }
    if (st != FOUND) { upd_check(); return; }
    if (agent_input && !agent_full) { toast("Updating needs a person", "An agent tried to press Update"); return; }
    if (disk_canupdate()) start("-update -o " FILE_, LOADING);
}
const char *upd_label(void) { return st == READY ? "Restart" : st == FOUND ? disk_canupdate() ? "Update" : "Check now" : st == CHECKING || st == LOADING || st == WRITING ? "..." : "Check now"; }
int upd_ready(void) { return st == FOUND || st == READY; }
void upd_describe(char *b, int n) {
    switch (st) {
    case CHECKING: scpy(b, "Asking GitHub...", n); break;
    case CURRENT: scpy(b, "This is the newest version.", n); break;
    case FOUND: fmt(b, n, disk_canupdate() ? "Version %s is available (%u MB)." : "Version %s is at github.com/tandemos", ver, bytes / 1000000); break;
    case LOADING: fmt(b, n, "Downloading %s: %d%%", ver, pct); break;
    case WRITING: fmt(b, n, "Writing %s: %d%%. Don't turn off!", ver, disk_updating(0, 0)); break;
    case READY: fmt(b, n, "%s is ready. Restart to use it.", ver); break;
    case FAILED: scpy(b, why, n); break;
    default: scpy(b, net_online(got) == 1 ? "Not checked yet." : "Goes online to check.", n);
    }
}
void upd_tick(void) {
    static int was;
    if (st == WRITING && !run) {
        char m[100];
        int p = disk_updating(m, sizeof m);
        if (p == 101) { st = READY; klog("update: %s written", ver); toast("Tandem is updated", "Restart to use the new version"); }
        else if (p < 0) bad(m);
        redraw = 1;
    }
    char ip[16];
    int on = net_online(ip) == 1;
    if (on && !was) next_ = ticks + 6000;                                    /* a minute after getting online, then every day; after a failure, in an hour */
    was = on;
    if (!on || !upd_auto || run || (int)(ticks - next_) < 0 || st == FOUND || st >= LOADING && st != FAILED) return;
    next_ = ticks + (st == FAILED ? 360000 : 8640000);
    upd_check();
    if (st == FAILED) next_ = ticks + 360000;
}

/* ---- the screen while an update is written: every file, what it is, and what happens to it. Black, so a dark room stays dark: real black for
 * screens that can switch a pixel off (OLED), a little lighter for LCDs, whose backlight makes real black look patchy. Up and down change it. */
static int blackness = 1; static u32 readyat, lastkey; static int hidden;
int upd_screen(void) { int n; if (st == WRITING) { hidden = 0; readyat = 0; return disk_looking(&n) >= 0 || disk_busy(); } if (st == READY && !hidden && upf_n) { if (!readyat) readyat = ticks ? ticks : 1; if (ticks - readyat > 1500) hidden = 1; return !hidden; } return 0; }
void upd_key(int k) { lastkey = ticks; if (k == K_UP && blackness < 6) blackness++; else if (k == K_DOWN && blackness > 0) blackness--; else if (st == READY && k == '\n' && (!agent_input || agent_full)) reboot(); else if (st == READY) hidden = 1; redraw = 1; }
static void size_(char *b, int n, u32 v) { if (v >= 1000000) fmt(b, n, "%u.%u MB", v / 1000000, v / 100000 % 10); else fmt(b, n, "%u KB", (v + 999) / 1000); }
void upd_draw(void) {
    static const u8 lv[7] = {0, 6, 10, 14, 19, 26, 34}; u32 g = lv[blackness], bg = g << 16 | g << 8 | (g + g / 4), ink = 0xEDE8F2, dim = 0x77717F, soft = 0x4A4550; char b[160], z[24], o[24]; int of, look = disk_looking(&of), cw = W < 1100 ? W - 60 : 1000, X = (W - cw) / 2, y = H / 14, pc = st == READY ? 100 : disk_updating(0, 0); if (pc > 100) pc = 100; if (pc < 0) pc = 0;
    prop = 1; night = 0; unclip(); rect(0, 0, W, H, bg); draw_clawd(X, y + 6, 4, (int)(ticks / 25) & 1, ticks % 400 < 12, 0);
    fmt(b, sizeof b, st == READY ? "Tandem %s is ready" : "Updating to Tandem %s", ver); hero(X + 76, y - 6, b, ink); if (look >= 0) fmt(b, sizeof b, "Comparing with what you have: %d of %d files", look, of); else if (st == READY) { int s = 15 - (int)((ticks - readyat) / 100); fmt(b, sizeof b, "Enter restarts now. Any other key, or %d seconds, goes back to the desktop.", s > 0 ? s : 0); } else fmt(b, sizeof b, "From " TANDEM_VERSION ". Every part is read back and checked. Don't turn the computer off."); text(X + 78, y + 58, b, dim);
    y += 96; rrect(X, y, cw - 70, 10, 5, soft); int bw = (cw - 70) * (look >= 0 ? 0 : pc) / 100; if (bw > 8) rrect(X, y, bw, 10, 5, 0xD97757); fmt(b, sizeof b, "%d%%", look >= 0 ? 0 : pc); textb(X + cw - 54, y - 4, b, ink); y += 34;
    u64 at = st == READY ? ~0ull : look >= 0 ? 0 : disk_at(); int cur = 0, ch = 0, nw = 0, same = 0; for (int i = 0; i < upf_n; i++) { if (upf[i].at <= at) cur = i; ch += upf[i].st == UP_CHANGED; nw += upf[i].st == UP_NEW; same += upf[i].st == UP_SAME; } if (look >= 0) cur = look < upf_n ? look : upf_n - 1;
    int rows = (H - y - 78) / 24, from = cur - rows / 2; if (from > upf_n - rows) from = upf_n - rows; if (from < 0) from = 0;
    for (int i = from; i < upf_n && i < from + rows; i++, y += 24) {
        UpF *u = &upf[i]; int done = st == READY || (look < 0 && i < cur), now = look < 0 && st != READY && i == cur; u32 c = now ? ink : done ? 0x9F98A8 : soft; if (now) rrect(X - 10, y - 4, cw + 20, 24, 6, mix(0xD97757, bg, 60));
        if (done) { line(X + 2, y + 8, X + 6, y + 12, 0x7FB77E); line(X + 6, y + 12, X + 13, y + 3, 0x7FB77E); line(X + 2, y + 9, X + 6, y + 13, 0x7FB77E); line(X + 6, y + 13, X + 13, y + 4, 0x7FB77E); } else if (now) circ(X + 7, y + 8, 4, 0xD97757, 255); else circ(X + 7, y + 8, 2, soft, 255);
        text(X + 26, y, u->what, c); if (cw > 760) text(X + 250, y, u->path + 1, now ? 0xB9B2C2 : soft); size_(z, sizeof z, u->now); size_(o, sizeof o, u->was);
        if (u->st == UP_SAME) scpy(b, "the same", sizeof b); else if (u->st == UP_NEW) fmt(b, sizeof b, "new, %s", z); else if (u->st == UP_CHANGED && u->was && u->was / 100000 != u->now / 100000) fmt(b, sizeof b, "%s to %s", o, z); else if (u->st == UP_CHANGED) fmt(b, sizeof b, "changed, %s", z); else scpy(b, "...", sizeof b);
        text(X + cw - textw(b), y, b, u->st == UP_NEW ? mix(0x7FB77E, bg, now || done ? 255 : 150) : u->st == UP_CHANGED ? mix(0xE9A97F, bg, now || done ? 255 : 150) : c);
    }
    char k_[50]; fmt(k_, sizeof k_, "%d files of yours are kept.", upf_kept);
    if (look < 0) { fmt(b, sizeof b, "%d changed, %d new, %d the same. %s", ch, nw, same, upf_kept == 1 ? "1 file of yours is kept." : upf_kept ? k_ : ""); text(X, H - 52, b, dim); if (upf_lost) { fmt(b, sizeof b, "%d of your own files are too big to be kept on a stick: copy them again afterwards.", upf_lost); text(X, H - 30, b, 0xE9A97F); } } if (ticks - lastkey < 400 || W > 900) { scpy(b, "Up and down: how black", sizeof b); text(X + cw - textw(b), H - 52, b, soft); }
    prop = 0; if (st != READY) redraw = 1;
}
