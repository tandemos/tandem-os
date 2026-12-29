/* Tandem OS - built-in apps: Terminal, Files, Notes, Settings, Activity Monitor,
 * Agent Bridge, Sketch, About */
#include "os.h"
#include "net.h"

enum { A_TERM, A_FILES, A_NOTES, A_SET, A_ACT, A_AGENT, A_SKETCH, A_ABOUT };
static const u32 tcol[8] = {0xE6E1D8, 0xD97757, 0x8BD17C, 0x7AA2F7, 0xE5C07B, 0xF07178, 0x8A8F98, 0xFFFFFF};

/* ================================================================ Terminal */
#define TL 220
#define TC 100
#define TWRAP 92
typedef struct {
    char l[TL][TC];
    u8 c[TL][TC];
    int n, x, col, cwd, pers;
    char in[TC];
    int il;
    char hist[8][TC];
    int nh, hp;
    int net;                                     /* running ping or nslookup */
    int ask, agent; char want[TC], pw[TC];       /* asking for the root password: 1 new, 2 again, 3 enter it; an agent typed in this line; what to run then */
    int lin;                                     /* this window shows the Linux beside Tandem */
    int run, up, esc, ep[8], nep, u8c, u8n;      /* running program; cursor lines above the last; escape and UTF-8 state */
} Term;

static Term *ot;
static Sb *osb;
static int cap_cwd = -1;

static void tnl(Term *t) {
    if (t->n == TL) {
        memmove(t->l[0], t->l[1], sizeof t->l[0] * (TL - 1));
        memmove(t->c[0], t->c[1], sizeof t->c[0] * (TL - 1));
        t->n--;
    }
    memset(t->l[t->n], 0, TC);
    t->n++;
    t->x = 0;
}
static void tput(Term *t, const char *s) {
    for (; *s; s++) {
        if (*s == 1 && s[1]) { s++; t->col = (*s - '0') & 7; continue; }
        if (*s == '\n') { tnl(t); continue; }
        if (*s == '\t') { do { if (t->x >= TWRAP) break; t->l[t->n - 1][t->x] = ' '; t->x++; } while (t->x % 8); continue; }
        if (t->x >= TWRAP) tnl(t);
        t->l[t->n - 1][t->x] = *s;
        t->c[t->n - 1][t->x] = (u8)t->col;
        t->x++;
    }
}
/* output of Linux, Windows and Mac programs: UTF-8 text with ANSI escapes */
int cp437(int c) {
    static const u16 m[][2] = {{0x2588, 219}, {0x2584, 220}, {0x2580, 223}, {0x2591, 176}, {0x2592, 177}, {0x2593, 178}, {0x2500, 196}, {0x2502, 179}, {0x250C, 218}, {0x2510, 191}, {0x2514, 192}, {0x2518, 217}, {0x251C, 195}, {0x2524, 180}, {0x252C, 194}, {0x2534, 193}, {0x253C, 197}, {0x2550, 205}, {0x2551, 186}, {0x2554, 201}, {0x2557, 187}, {0x255A, 200}, {0x255D, 188}, {0x2022, 249}, {0x25CF, 219}, {0x2013, '-'}, {0x2014, '-'}, {0x2018, 39}, {0x2019, 39}, {0x201C, '"'}, {0x201D, '"'}, {0x2026, '.'}, {0x2713, 251}, {0x2192, 26}, {0x2190, 27}, {0xB0, 248}, {0xE9, 130}, {0xE8, 138}, {0xE1, 160}, {0xF3, 162}, {0xFC, 129}, {0xF6, 148}, {0xE4, 132}, {0xA0, ' '}};
    for (u32 i = 0; i < sizeof m / sizeof *m; i++) if (m[i][0] == c) return m[i][1];
    static const u8 lat[] = {                                                /* U+00A0 to U+017F: the font's own letter, or else the plain one: \u010d as c */
        32, 173, 155, 156, 42, 157, 124, 63, 34, 99, 166, 174, 170, 32, 114, 45, 248, 241, 253, 51, 39, 230, 63, 250, 44, 49, 167, 175,
        172, 171, 51, 168, 65, 65, 65, 65, 142, 143, 146, 128, 69, 144, 69, 69, 73, 73, 73, 73, 68, 165, 79, 79, 79, 79, 153, 120,
        79, 85, 85, 85, 154, 89, 84, 225, 133, 160, 131, 97, 132, 134, 145, 135, 138, 130, 136, 137, 141, 161, 140, 139, 100, 164, 149, 162,
        147, 111, 148, 246, 111, 151, 163, 150, 129, 121, 116, 152, 65, 97, 65, 97, 65, 97, 67, 99, 67, 99, 67, 99, 67, 99, 68, 100,
        68, 100, 69, 101, 69, 101, 69, 101, 69, 101, 69, 101, 71, 103, 71, 103, 71, 103, 71, 103, 72, 104, 72, 104, 73, 105, 73, 105,
        73, 105, 73, 105, 73, 105, 73, 105, 74, 106, 75, 107, 107, 76, 108, 76, 108, 76, 108, 76, 108, 76, 108, 78, 110, 78, 110, 78,
        110, 63, 78, 110, 79, 111, 79, 111, 79, 111, 79, 111, 82, 114, 82, 114, 82, 114, 83, 115, 83, 115, 83, 115, 83, 115, 84, 116,
        84, 116, 84, 116, 85, 117, 85, 117, 85, 117, 85, 117, 85, 117, 85, 117, 87, 119, 89, 121, 89, 90, 122, 90, 122, 90, 122, 115};
    if (c >= 0xA0 && c < 0x180) return lat[c - 0xA0];
    return c >= 0x2010 && c <= 0x2015 ? '-' : c >= 0x2000 && c <= 0x200A ? ' ' : c == 0x2212 ? '-' : c == 0x2032 ? 39 : '?';
}
static void gcell(Term *t, int c) {
    if (t->x >= TC - 1) { if (t->up) { t->up--; t->x = 0; } else tnl(t); }
    char *l = t->l[t->n - 1 - t->up];
    for (int i = slen(l); i < t->x; i++) { l[i] = ' '; l[i + 1] = 0; }
    int e = !l[t->x];
    l[t->x] = (char)c;
    if (e) l[t->x + 1] = 0;
    t->c[t->n - 1 - t->up][t->x++] = (u8)t->col;
}
static int trows = 27;
static void gesc(Term *t, int c) {
    static const u8 ac[8] = {6, 5, 2, 4, 3, 1, 3, 0};
    int a = t->ep[0], n = a ? a : 1, top = t->n > trows ? t->n - trows : 0, cur = t->n - 1 - t->up;
    if (c == 'm') for (int i = 0; i <= t->nep; i++) { int v = t->ep[i]; if (v == 0 || v == 39) t->col = 0; else if (v == 1 && !t->nep) t->col = 7; else if (v >= 30 && v < 38) t->col = ac[v - 30]; else if (v >= 90 && v < 98) t->col = v == 97 ? 7 : ac[v - 90]; else if (v == 38 || v == 48) break; }
    else if (c == 'A') cur -= n; else if (c == 'B') cur += n;
    else if (c == 'C') t->x += n; else if (c == 'D') t->x -= n; else if (c == 'G') t->x = n - 1;
    else if (c == 'H' || c == 'f') { cur = top + n - 1; t->x = t->nep && t->ep[1] ? t->ep[1] - 1 : 0; while (cur > t->n - 1 && t->n < top + trows && t->n < TL) { int x = t->x; tnl(t); t->x = x; t->up = 0; } }
    else if (c == 'K') { char *l = t->l[cur]; if (a == 2) l[0] = 0; else if (!a && t->x < slen(l)) l[t->x] = 0; }
    else if (c == 'J') { if (a >= 2) { for (int i = top; i < t->n; i++) t->l[i][0] = 0; } else { if (t->x < slen(t->l[cur])) t->l[cur][t->x] = 0; for (int i = cur + 1; i < t->n; i++) t->l[i][0] = 0; } }
    if (cur < top) cur = top;
    if (cur > t->n - 1) cur = t->n - 1;
    t->up = t->n - 1 - cur;
    if (t->x < 0) t->x = 0;
    if (t->x > TC - 2) t->x = TC - 2;
}
static void prog_out(void *ctx, const char *s, int n) {
    Term *t = ctx;
    for (int i = 0; i < n; i++) {
        u8 c = (u8)s[i];
        if (t->esc == 1) { t->esc = c == '[' ? 2 : c == ']' ? 3 : 0; t->nep = 0; memset(t->ep, 0, sizeof t->ep); continue; }
        if (t->esc == 3) { if (c == 7 || c == '\\') t->esc = 0; continue; }
        if (t->esc == 2) {
            if (c >= '0' && c <= '9') { if (t->ep[t->nep] < 9999) t->ep[t->nep] = t->ep[t->nep] * 10 + c - '0'; }
            else if (c == ';') { if (t->nep < 7) t->nep++; }
            else if (c >= 0x40) { t->esc = 0; gesc(t, c); }
            continue;
        }
        if (c == 27) t->esc = 1;
        else if (c == '\n') { if (t->up) { t->up--; t->x = 0; } else tnl(t); }
        else if (c == '\r') t->x = 0;
        else if (c == 8) { if (t->x) t->x--; }
        else if (c == 9) do gcell(t, ' '); while (t->x % 8 && t->x < TC - 1);
        else if (c >= 0xC0) { t->u8n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; t->u8c = c & (0x3F >> t->u8n); }
        else if (c >= 0x80) { t->u8c = t->u8c << 6 | (c & 63); if (t->u8n && !--t->u8n) gcell(t, cp437(t->u8c)); }
        else if (c >= 32 && c < 127) gcell(t, c);
    }
    redraw = 1;
}
static void prompt(Term *t);
static void prog_done(void *ctx, int code, const char *err) {
    Term *t = ctx;
    t->run = t->net = t->lin = 0; t->esc = 0; t->up = 0; t->col = 0;
    if (t->x) tnl(t);
    if (err) { t->col = 5; tput(t, err); t->col = 0; tnl(t); }
    else if (code) { char b[40]; fmt(b, sizeof b, "\x01" "6[exit code %d]\x01" "0\n", code); tput(t, b); }
    prompt(t);
    redraw = 1;
}
static void out(const char *s) {
    if (osb) sb_add(osb, s);
    else if (ot) tput(ot, s);
}
static void outf(const char *f, ...) {
    char b[700];
    va_list a; va_start(a, f);
    vfmt(b, sizeof b, f, a);
    va_end(a);
    out(b);
}
static int cur_pers(void) {
    if (ot) return ot->pers;
    return boot_mode == 1 ? PERS_TK : PERS_MACH;
}
static int *cur_cwd(void) {
    if (ot) return &ot->cwd;
    if (cap_cwd < 0) cap_cwd = fs_resolve("/Users/clawd", 0);
    return &cap_cwd;
}

static void cmd_uname(int all) {
    int p = cur_pers();
    if (!all) { out(p == PERS_TK ? "TK\n" : "Tandem-Mach\n"); return; }
    if (p == PERS_TK) out("TK tandem " TANDEM_VERSION " TK native kernel (tinit) " TANDEM_ARCH "\n");
    else out("Tandem-Mach tandem " TANDEM_VERSION " Mach/XNU personality: Mach IPC + BSD layer (launchd) " TANDEM_ARCH "\n");
    if (has_pers(!p)) outf("  sibling personality also running: %s\n", pers_name(!p));
}
static void cmd_ps(void) {
    out("\x01" "6  PID  NS-PID  PERSONALITY  INIT      STATE     CPU  NAME\x01" "0\n");
    for (int i = 0; i < MAXP; i++) {
        Proc *p = &procs[i];
        if (!p->used) continue;
        outf("%5d  %6d  %-11s  %-8s  %-8s %2u.%u%%  %s\n", p->pid, p->nspid, pers_name(p->pers), init_name(p->init),
             p->state == 0 ? "running" : p->state == 1 ? "sleeping" : "stopped", p->pct / 10, p->pct % 10, p->name);
    }
}
static void cmd_launchctl(char **av, int ac) {
    if (!has_pers(PERS_MACH)) { out("launchctl: launchd isn't running (this boot is TK-only)\n"); return; }
    if (ac < 2 || !scmp(av[1], "list")) {
        out("PID\tStatus\tLabel\n");
        for (int j = 0; j < MAXJ; j++)
            if (jobs[j].used && jobs[j].init == INIT_LAUNCHD && !(jobs[j].solo && has_pers(PERS_TK))) {
                if (jobs[j].pid) outf("%d\t0\t%s\n", jobs[j].pid, jobs[j].label);
                else outf("-\t0\t%s\n", jobs[j].label);
            }
        for (int i = 0; i < MAXP; i++)
            if (procs[i].used && procs[i].init == INIT_LAUNCHD && procs[i].job < 0) outf("%d\t0\t%s\n", procs[i].pid, procs[i].label);
        return;
    }
    if (ac < 3) { out("usage: launchctl list | start|stop|print|unload|load <label>\n"); return; }
    int j = job_find(av[2], INIT_LAUNCHD);
    if (j < 0) { outf("launchctl: no such service '%s'\n", av[2]); return; }
    Job *jb = &jobs[j];
    if (!scmp(av[1], "start")) outf("started %s (pid %d)\n", jb->label, job_start(j));
    else if (!scmp(av[1], "stop")) { job_stop(j, 0); outf("stopped %s%s\n", jb->label, jb->keep ? " - KeepAlive: launchd will restart it" : ""); }
    else if (!scmp(av[1], "unload")) { job_stop(j, 1); outf("unloaded %s\n", jb->label); }
    else if (!scmp(av[1], "load")) { jb->keep = jb->keep0; outf("loaded %s (pid %d)\n", jb->label, job_start(j)); }
    else if (!scmp(av[1], "print"))
        outf("%s = {\n\tpath = %s\n\tprogram = %s\n\tdescription = %s\n\tstate = %s\n\tpid = %d\n\tkeepalive = %s\n\trestarts = %u\n}\n",
             jb->label, jb->file, jb->exec, jb->desc, jb->pid ? "running" : "not running", jb->pid, jb->keep ? "true" : "false", jb->restarts);
    else out("launchctl: unknown subcommand\n");
}
static void cmd_tinit(char **av, int ac) {
    if (!has_pers(PERS_TK)) { out("tinit: not running (this boot is Mach/XNU-only)\n"); return; }
    if (ac < 2 || !scmp(av[1], "list")) {
        out("\x01" "6UNIT          STATE     PID  RESTART  DESCRIPTION\x01" "0\n");
        for (int j = 0; j < MAXJ; j++)
            if (jobs[j].used && jobs[j].init == INIT_TINIT)
                outf("%-13s %s%-8s\x01" "0 %4d  %-7s  %s\n", jobs[j].label, jobs[j].pid ? "\x01" "2" : "\x01" "6",
                     jobs[j].pid ? "active" : jobs[j].solo && !jobs[j].keep ? "skipped" : "inactive", jobs[j].pid, jobs[j].keep ? "always" : "no", jobs[j].desc);
        return;
    }
    if (ac < 3) { out("usage: tinit list | start|stop|status|disable|enable <unit>\n"); return; }
    int j = job_find(av[2], INIT_TINIT);
    if (j < 0) { outf("tinit: unit '%s' not found\n", av[2]); return; }
    Job *jb = &jobs[j];
    if (!scmp(av[1], "start")) outf("started %s (pid %d)\n", jb->label, job_start(j));
    else if (!scmp(av[1], "stop")) { job_stop(j, 0); outf("stopped %s%s\n", jb->label, jb->keep ? " - restart=always: tinit will start it again" : ""); }
    else if (!scmp(av[1], "disable")) { job_stop(j, 1); outf("disabled %s\n", jb->label); }
    else if (!scmp(av[1], "enable")) { jb->keep = jb->keep0; outf("enabled %s (pid %d)\n", jb->label, job_start(j)); }
    else if (!scmp(av[1], "status"))
        outf("%s.unit - %s\n  Loaded: %s\n  Active: %s (pid %d)\n  Restart: %s, %u restarts\n", jb->label, jb->desc, jb->file,
             jb->pid ? "active (running)" : "inactive", jb->pid, jb->keep ? "always" : "no", jb->restarts);
    else out("tinit: unknown subcommand\n");
}
static void cmd_kernels(void) {
    int ls = linux_state(), n = has_pers(PERS_TK) + has_pers(PERS_MACH) + (ls != 0) + temple_on(); static const char *const st[] = {"\x01" "6asleep \x01" "0", "\x01" "2running\x01" "0"};
    outf("One Tandem, %d kernel%s awake:\n\n", n, n == 1 ? "" : "s");
    outf("  \x01" "1TK native\x01" "0   %s  Tandem's own: windows, disks, network. Everything else runs inside it.\n", st[has_pers(PERS_TK)]);
    outf("  \x01" "1Mach/XNU\x01" "0    %s  launchd, Mach ports and Mac programs\n", st[has_pers(PERS_MACH)]);
    outf("  \x01" "1Linux\x01" "0       %s  %s\n", st[ls != 0], linux_have() ? ls == 2 ? linux_ver() : "a real Linux, and Java. Wake it up with: linux" : "not on this drive");
    outf("  \x01" "1TempleOS\x01" "0    %s  %s\n", st[temple_on()], temple_have() ? "64-bit HolyC. Try: holyc \"%d\\n\",6*7;" : "not on this drive");
}
static void cmd_neofetch(void) {
    static const char *art[] = {
        "  \xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB  ", "  \xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB  ", "  \xDB \xDB\xDB\xDB\xDB \xDB  ",
        "\xDB\xDB\xDB \xDB\xDB\xDB\xDB \xDB\xDB\xDB", "\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB", "  \xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB  ",
        "  \xDB\xDB\xDB\xDB\xDB\xDB\xDB\xDB  ", "  \xDB \xDB  \xDB \xDB  ", "              ", "              "};
    char info[10][90];
    int h, m, s;
    rtc_time(&h, &m, &s);
    u32 up = ticks / 100;
    fmt(info[0], 90, "\x01" "1clawd\x01" "0@\x01" "1tandem");
    fmt(info[1], 90, "\x01" "6--------------");
    fmt(info[2], 90, "\x01" "1OS\x01" "0: Tandem OS " TANDEM_VERSION " \"Clawd\" " TANDEM_ARCH);
    fmt(info[3], 90, "\x01" "1Kernels\x01" "0: %s%s%s", has_pers(PERS_TK) ? "TK native" : "", boot_mode == 0 ? " + " : "", has_pers(PERS_MACH) ? "Mach/XNU" : ""); if (linux_state()) scpy(info[3] + slen(info[3]), " + Linux", 90 - slen(info[3])); if (temple_on()) scpy(info[3] + slen(info[3]), " + TempleOS", 90 - slen(info[3]));
    fmt(info[4], 90, "\x01" "1Init\x01" "0: %s%s%s", has_pers(PERS_TK) ? "tinit" : "", boot_mode == 0 ? " + " : "", has_pers(PERS_MACH) ? "launchd" : "");
    fmt(info[5], 90, "\x01" "1Uptime\x01" "0: %u min %u s", up / 60, up % 60);
    fmt(info[6], 90, "\x01" "1Desktop\x01" "0: %s style, %dx%d", style_names[style], W, H);
    fmt(info[7], 90, "\x01" "1CPU\x01" "0: %s", cpu_brand);
    fmt(info[8], 90, "\x01" "1Memory\x01" "0: %u MiB used / %u MiB", (heap_used() >> 20) + 16, mem_total >> 20);
    fmt(info[9], 90, "\x01" "1Processes\x01" "0: %d   \x01" "1Agent port\x01" "0: COM1", proc_count());
    for (int i = 0; i < 10; i++) { outf("\x01" "1%s\x01" "0  %s\n", art[i], info[i]); }
}
static void cmd_ls(const char *path) {
    int *cwd = cur_cwd();
    int d = path ? fs_resolve(path, *cwd) : *cwd;
    if (d < 0) { outf("ls: %s: No such file or directory\n", path); return; }
    if (!fs[d].dir) { outf("%s\n", fs[d].name); return; }
    int col = 0;
    for (int i = 1; i < MAXF; i++)
        if (fs[i].used && fs[i].parent == d) {
            outf(fs[i].dir ? "\x01" "3%-22s\x01" "0" : "%-22s", fs[i].name);
            if (++col == 4) { out("\n"); col = 0; }
        }
    if (col) out("\n");
}
static void cmd_run(const char *name, const char *args, int cwd) {
    int f = prog_find(name, cwd);
    if (f <= 0) {
        int n = fs_resolve(name, cwd);
        if (n > 0 && prog_kind(n) < 0) outf("%s is a %s. Tandem runs 64-bit Intel/AMD programs.\n", name, prog_kindname(n));
        else outf("run: no program called '%s'. Try 'ls /Programs'.\n", name);
        return;
    }
    if (!ot) { if (osb) prog_capture(f, args, cwd, osb); return; }
    int id = prog_start(f, args, cwd, prog_out, ot, prog_done, -1);
    if (id) ot->run = id; else outf("\x01" "5%s\x01" "0\n", prog_error());
}
static void capnet(void *o, const char *s, int n) { sb_addn(o, s, n); }
static void capend(void *o, int code, const char *e) { (void)code; if (e) { sb_add(o, e); sb_add(o, "\n"); } }
static void cmd_net(int kind, const char *name, int count) {
    if (ot) { ot->net = netcmd(kind, name, count, prog_out, ot, prog_done); if (!ot->net) out("Networking isn't available.\n"); return; }
    if (!osb) return;
    int id = netcmd(kind, name, count ? count : 4, capnet, osb, capend);
    if (!id) { out("Networking isn't available.\n"); return; }
    for (u32 end = ticks + 1200; netcmd_alive(id) && (int)(end - ticks) > 0;) { net_poll(); netcmd_tick(); plat_idle(); }
    netcmd_stop(id, 1);
}
static void run_line(char *line);
static void prompt(Term *t);

/* ---------------------------------------------------------------- root
 * Tandem's own folders can only be changed as root. Root is for the person at the keyboard: it needs the password, lasts ten minutes, and
 * counts for nothing an agent typed. The password is kept as a salted fingerprint of many rounds in /Accounts, where programs can't write. */
#define PWFILE "/Accounts/root"
#define ROUNDS 60000
static u32 root_end; static int rootrun, badpw;                              /* rootrun: this line may use it */
extern int agent_input;
static int root_live(void) { return root_end && (int)(root_end - ticks) > 0; }
int root_may(int node) { return agent_full || !guard_locked(node) || (root_live() && !agent_input && !osb && (!ot || rootrun)); }
static void pw_hash(const char *salt, const char *pw, char *hex) {
    char b[240]; fmt(b, sizeof b, "%s|%s", salt, pw); guard_hash((u8 *)b, (u32)slen(b), hex);
    for (int i = 0; i < ROUNDS; i++) { char c[240]; int n = 0; for (; n < 64; n++) c[n] = hex[n]; for (const char *q = b; *q && n < 239; q++) c[n++] = *q; guard_hash((u8 *)c, (u32)n, hex); }
}
int root_has(void) { int f = fs_resolve(PWFILE, 0); return f > 0 && fs[f].len >= 97; }
static int pw_set(void) { int f = fs_resolve(PWFILE, 0); return f > 0 && fs[f].len >= 97; }
static void pw_save(const char *pw) {
    char salt[33], hex[65], line[120]; u8 r[16]; rand_bytes(r, 16);
    for (int i = 0; i < 16; i++) fmt(salt + i * 2, 3, "%02x", r[i]);
    pw_hash(salt, pw, hex); fmt(line, sizeof line, "%s %s\n", salt, hex);
    int d = fs_resolve("/Accounts", 0); if (d < 0) d = fs_new(0, "Accounts", 1, 0);
    int f = fs_resolve(PWFILE, 0); if (f < 0) f = fs_new(d, "root", 0, 0);
    if (f > 0) fs_set(f, line, slen(line));
}
void root_set(const char *pw) { if (!agent_input && !pw_set()) { pw_save(pw); klog("root: a password was set"); } }
static int pw_ok(const char *pw) {
    int f = fs_resolve(PWFILE, 0); char salt[33], hex[65]; int bad = 0;
    if (!pw_set()) return 0;
    for (int i = 0; i < 32; i++) salt[i] = fs[f].data[i];
    salt[32] = 0; pw_hash(salt, pw, hex);
    for (int i = 0; i < 64; i++) bad |= hex[i] ^ fs[f].data[33 + i];
    return !bad;
}
static void cmd_root(const char *cmd, int change) {
    if (sizeof(void *) != 8) { out("Needs the UEFI version of Tandem.\n"); return; }
    if (agent_full && ot) { if (*cmd && !change) { char l[TC]; scpy(l, cmd, TC); rootrun = 1; run_line(l); rootrun = 0; } return; }
    if (!ot || agent_input || ot->agent) { out("Only the person at this computer can become root.\n"); return; }
    if (!scmp(cmd, "off")) { root_end = 0; out("You are clawd again.\n"); return; }
    scpy(ot->want, cmd, TC);
    if (root_live() && !change) { if (*cmd) { char l[TC]; scpy(l, cmd, TC); rootrun = 1; run_line(l); rootrun = 0; } else out("You are root already. root off ends it.\n"); return; }
    if (!pw_set()) { ot->ask = 1; out("Root has no password yet. Choose one, 4 letters or more. You won't see it while typing.\nNew password: "); }
    else { ot->ask = 3; if (change) scpy(ot->want, "\x02", TC); out("Root password: "); }
}
static void pw_line(Term *t, const char *in) {                               /* a password was typed */
    int a = t->ask; t->ask = 0;
    if (a == 1) {
        if (slen(in) < 4) { out("Too short. Nothing was changed.\n"); return; }
        scpy(t->pw, in, TC); t->ask = 2; out("The same again: "); return;
    }
    if (a == 2) { int same = !scmp(t->pw, in); memset(t->pw, 0, TC); if (!same) { out("They aren't the same. Nothing was changed.\n"); return; } pw_save(in); klog("root: a password was set"); }
    else if (!pw_ok(in)) { badpw++; klog("root: wrong password (%d)", badpw); sleep_ticks(badpw > 3 ? 300 : 80); out("\x01" "5That's not the password.\x01" "0\n"); return; }
    badpw = 0;
    if (t->want[0] == 2) { t->want[0] = 0; t->ask = 1; out("New password: "); return; }
    root_end = (ticks + 60000) | 1; klog("root: unlocked for ten minutes");
    if (t->want[0]) { char l[TC]; scpy(l, t->want, TC); t->want[0] = 0; rootrun = 1; run_line(l); rootrun = 0; }
    else out("\x01" "5You are root\x01" "0 for ten minutes: Tandem's own folders can be changed now. \x01" "4root off\x01" "0 ends it.\n");
}
static int denied(int node, const char *what) {
    if (root_may(node)) return 0;
    outf("%s: this belongs to Tandem. Put \x01" "4sudo\x01" "0 in front to do it as root.\n", what); return 1;
}

/* ---------------------------------------------------------------- poj, the package installer. programs/go/fetch/poj.go gets the package and
 * checks the signed list; here its fingerprint is compared once more, and it is installed and kept in /Packages. */
static struct { int run, n, hid; char l[120], id[24], hash[65]; Term *t; } pj;
static void poj_take(void) {                                                 /* the line meant for us: id sha256 */
    int i = 0, k = 0; pj.l[pj.n] = 0;
    while (pj.l[i] && pj.l[i] != ' ' && k < 23) pj.id[k++] = pj.l[i++];
    pj.id[k] = 0; if (pj.l[i] == ' ') scpy(pj.hash, pj.l + i + 1, 65);
}
static void poj_finish(void) {
    int f = fs_resolve("/tmp/poj.tap", 0); char hex[65], why[100] = "", p[60];
    if (!pj.hash[0]) return;
    if (f <= 0 || !fs[f].data) { out("The download is gone. Try again.\n"); return; }
    guard_hash((const u8 *)fs[f].data, (u32)fs[f].len, hex);
    if (scmp(hex, pj.hash)) { fs_del(f); out("\x01" "5The package was changed after it was downloaded. Nothing was installed.\x01" "0\n"); return; }
    if (tapp_add((const u8 *)fs[f].data, (u32)fs[f].len, pj.id, why, sizeof why)) {
        int d = fs_resolve("/Packages", 0); if (d < 0) d = fs_new(0, "Packages", 1, 0);
        fmt(p, sizeof p, "%s.tap", pj.id); int g = fs_child(d, p); if (g < 0) g = fs_new(d, p, 0, 0);
        if (g > 0) fs_set(g, fs[f].data, fs[f].len);
        outf("\x01" "2Installed.\x01" "0 It's in the dock, or type: open %s\n", pj.id);
        if (disk_live()) out("Tandem runs from a stick, so it's gone after a restart.\n");
    } else outf("%s\n", why);
    fs_del(f);
}
static void poj_out(void *ctx, const char *s, int n) {
    for (int i = 0; i < n; i++) {
        if (s[i] == 2) { pj.hid = 1; pj.n = 0; }
        else if (pj.hid) { if (s[i] == '\n') { pj.hid = 0; poj_take(); } else if (pj.n < 119) pj.l[pj.n++] = s[i]; }
        else prog_out(ctx, s + i, 1);
    }
}
static void poj_done(void *ctx, int code, const char *err) { Term *so = ot; ot = ctx; pj.run = 0; if (!code && !err) poj_finish(); ot = so; prog_done(ctx, 0, err); }
void poj_boot(void) {
    int d = fs_resolve("/Packages", 0); char why[100];
    for (int i = 1; d > 0 && i < MAXF; i++) if (fs[i].used && fs[i].parent == d && !fs[i].dir && fs[i].data && !tapp_add((const u8 *)fs[i].data, (u32)fs[i].len, fs[i].name, why, sizeof why)) klog("poj: %s: %s", fs[i].name, why);
}
static void cmd_poj(int ac, char **av, const char *rest) {
    char p[80], why[100] = ""; const char *c = ac > 1 ? av[1] : "help";
    if (!scmp(c, "installed")) {
        int d = fs_resolve("/Packages", 0), n = 0;
        for (int i = 1; d > 0 && i < MAXF; i++) if (fs[i].used && fs[i].parent == d) { scpy(p, fs[i].name, sizeof p); int l = slen(p); if (l > 4) p[l - 4] = 0; outf("  %-14s %u KB\n", p, (u32)fs[i].len / 1000); n++; }
        if (!n) out("Nothing yet. See what there is: poj list\n");
    } else if (!scmp(c, "remove") && ac > 2) {
        fmt(p, sizeof p, "/Packages/%s.tap", av[2]); int f = sstr(av[2], "/") ? -1 : fs_resolve(p, 0);
        if (f <= 0) { outf("%s wasn't installed with poj.\n", av[2]); return; }
        if (!tapp_remove(av[2], why, sizeof why)) { outf("%s\n", why); return; }
        fs_del(f); outf("%s is removed.\n", av[2]);
    } else if (!scmp(c, "list") || (!scmp(c, "search") && ac > 2) || ((!scmp(c, "install") || !scmp(c, "update")) && ac > 2)) {
        char a[TC + 20], ip[16]; int f = prog_find("fetch", 0);
        if (pj.run) { out("poj is busy in another Terminal.\n"); return; }
        if (f <= 0) { out("/Programs/fetch is missing.\n"); return; }
        if (net_online(ip) != 1) { out("Tandem isn't online. Join Wi-Fi with: wifi\n"); return; }
        if (!scmp(c, "install") || !scmp(c, "update")) fmt(a, sizeof a, "-poj get %s", av[2]); else fmt(a, sizeof a, "-poj %s", rest);
        pj.hash[0] = 0; pj.hid = pj.n = 0;
        if (!ot) {                                                           /* for an agent: wait for it, and take our line out of the answer */
            Sb s = {0}; prog_capture(f, a, 0, &s);
            for (char *q = s.b; q && *q; q++) { if (*q == 2) { char *e = q; pj.n = 0; while (*++e && *e != '\n') if (pj.n < 119) pj.l[pj.n++] = *e; poj_take(); *q = 0; } }
            if (s.b) out(s.b);
            kfree(s.b); poj_finish(); return;
        }
        pj.run = prog_start(f, a, 0, poj_out, ot, poj_done, -1);
        if (pj.run) ot->run = pj.run; else outf("\x01" "5%s\x01" "0\n", prog_error());
    } else out("\x01" "1poj\x01" "0 - packages for Tandem\n  poj list            what there is\n  poj search WORD\n  poj install NAME    get it, or its newest version\n  poj installed       what you have\n  poj remove NAME\n");
}
/* Linux beside Tandem: this window becomes its console. Closing the window or Ctrl+] leaves it running */
static Term *linterm;
static void lin_out(void *ctx, const char *s, int n) { prog_out(ctx, s, n); }
static void cmd_linux(int ac, char **av) {
    if (ac > 1 && !scmp(av[1], "stop")) { out(linux_state() ? "Linux is switched off.\n" : "Linux isn't running.\n"); linux_stop(); return; }
    if (ac > 1 && !scmp(av[1], "status")) { if (linux_state() == 2) outf("Linux %s runs beside Tandem.\n", linux_ver()); else out(linux_state() ? "Linux is starting.\n" : "Linux isn't running. Start it with: linux\n"); return; }
    if (ac > 1) { out("linux            the Linux that runs beside Tandem; Ctrl+] comes back here\nlinux status\nlinux stop\n"); return; }
    const char *e = linux_start(); if (e) { outf("%s\n", e); return; }
    if (!ot) { out("Linux is starting beside Tandem. Look at it with: open linux\n"); return; }
    if (linterm) for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].st == linterm && linterm != ot && linterm->lin) { linterm->lin = 0; prog_done(linterm, 0, 0); }
    linterm = ot; ot->lin = 1; linux_attach(lin_out, ot);
}
/* java: a .jar in this window, or for an agent, all it says at once */
static int jcap; static void jcap_end(void *c, int code, const char *e) { if (e) sb_fmt(c, "%s\n", e); else if (code) sb_fmt(c, "[it ended with code %d]\n", code); jcap = 0; }
static void jend(void *ctx, int code, const char *e) { Term *t = ctx; if (!t || !t->lin) return; t->lin = 0; linterm = 0; prog_done(t, code, e); }
static void cmd_java(int f, const char *args) {
    const char *e; if (f <= 0) { out("java: no such file. usage: java -jar FILE.jar [words for it]\n"); return; } char why[100]; if (!guard_start(f, why, sizeof why)) { outf("%s\n", why); return; }
    if (!ot) { if (!osb) return; if ((e = jar_start(f, args, 100, 30, capnet, osb, jcap_end))) { outf("%s\n", e); return; } jcap = 1; for (u32 end = ticks + 24000; jcap && (int)(end - ticks) > 0;) { linux_tick(); plat_poll(); } if (jcap) linux_stop(); return; }
    out("\x01" "6Starting Java...\x01" "0\n"); if ((e = jar_start(f, args, TC - 1, trows > 5 ? trows : 24, lin_out, ot, jend))) { outf("\x01" "5%s\x01" "0\n", e); return; } ot->lin = 1; linterm = ot;
}
static void cmd_help(void) {
    out("\x01" "1Tandem shell\x01" "0 - commands:\n"
        "  \x01" "4system\x01" "0   uname [-a]  ps  kill <pid>  kernel  ports  mem  uptime  date\n"
        "  \x01" "4init\x01" "0     launchctl list|start|stop|print|unload|load <label>\n"
        "           tinit list|start|stop|status|disable|enable <unit>\n"
        "  \x01" "4programs\x01" "0 run <file> [args], ./<file>, or a name from /Programs (Linux, Windows, Mac)\n"
        "  \x01" "4network\x01" "0  wifi  ifconfig  netstat  ping [-c n] <host>  nslookup <name>  fetch <address>  web <address>\n"
        "           serve <port> [folder]  broadcast on|off\n"
        "  \x01" "4dos\x01" "0      dos PROGRAM.EXE   dos list   dos play doom\n"
        "  \x01" "4kernels\x01" "0  kernels   linux   temple   holyc CODE\n"
        "  \x01" "4java\x01" "0     java -jar FILE.jar [words]   Java programs, with the real OpenJDK 21\n"
        "  \x01" "4serve\x01" "0    serve [FOLDER] [PORT] | stop | status   a website for your network\n"
        "  \x01" "4disks\x01" "0    diskutil list   df   disks and their free space\n"
        "  \x01" "4dmg\x01" "0      open FILE.dmg   eject NAME   Mac disk images, in /Volumes\n"
        "  \x01" "4linux\x01" "0    linux [status | stop]   a real Linux kernel, running beside Tandem\n"
        "  \x01" "4packages\x01" "0 poj list | search | install | installed | remove\n"
        "  \x01" "4root\x01" "0     root  sudo <command>  passwd   (to change Tandem's own folders)\n"
        "  \x01" "4files\x01" "0    ls  cd  pwd  cat  echo [text > file]  mkdir  touch  rm [-rf]  rmdir  disks  sync\n"
        "  \x01" "4desktop\x01" "0  open <app> [file]  apps  style <name>  palette <name>  desk <1-4>  wallpaper <0-14>  notify <text>\n"
        "  \x01" "4clawd\x01" "0    clawd say <text> | clawd pet | clawd hide | clawd show\n"
        "  \x01" "4other\x01" "0    neofetch  agent  whoami  hostname  clear  exit  update  crash  hardware [save|wifi]  gpu  fps  power  pointer  battery  reboot  shutdown\n");
}
static int newpath(const char *path, int cwd, int dir, const char *data) {     /* a new file or folder; the folder it goes in must exist */
    char p[128];
    scpy(p, path, sizeof p);
    int n = slen(p), d = cwd;
    while (n > 1 && p[n - 1] == '/') p[--n] = 0;
    char *b = p;
    for (char *q = p; *q; q++) if (*q == '/') b = q + 1;
    if (b > p) { char k = *b; *b = 0; d = fs_resolve(p, cwd); *b = k; }
    if (d >= 0 && (!root_may(d) || (!d && guard_new("The Terminal", 0, b)))) return -2;
    return d < 0 || !fs[d].dir || !*b ? -1 : fs_new(d, b, dir, data);
}
static void newpath_say(const char *c, const char *p, int r) { if (r == -2) outf("%s: %s: that folder belongs to Tandem. Put \x01" "4sudo\x01" "0 in front to do it as root.\n", c, p); else if (r < 0) outf("%s: %s: no such folder\n", c, p); }
/* rm: -r for folders, -f doesn't complain, * and ? in the last part of a name. The root of everything can't be deleted, however nicely somebody asks. */
static int rm_like(const char *p, const char *n) { for (; *p; p++, n++) { if (*p == '*') { while (*p == '*') p++; if (!*p) return 1; for (; *n; n++) if (rm_like(p, n)) return 1; return 0; } if (!*n || (*p != '?' && *p != *n)) return 0; } return !*n; }
static int rm_count(int f) { int n = 1; if (fs[f].dir) for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == f) n += rm_count(i); return n; }
static int rm_in(int f, int d) { while (f > 0) { if (f == d) return 1; f = fs[f].parent; } return 0; }
static int rm_keep(int f, const char *n) { if (!rm_in(fs_resolve("/Users/clawd", 0), f)) return 0; outf("rm: %s: that is where you live. To empty it: rm -rf ~/*\n", n); return 1; }
static void rm_root(int sure) {
#ifdef TANDEM_CHAOS                                                          /* tools/chaos.sh, a machine made to be destroyed. No released Tandem has this */
    if (!chaos_left) { (void)sure; int n = chaos_wipe(); outf("\x01" "5rm: %d files of the system are gone, and the rest follows.\x01" "0\nClawd let go of the slash.\n", n); clawd_scare("NOOOOOOOO"); chaos_left = 6; }
    return;
#endif
    if (!sure) { out("rm: / is everything there is, so no.\nClawd is standing in front of it with his arms wide open.\n"); clawd_scare("NOT THE SLASH!"); return; }
    static const char *const l[] = {"/System", "/Users", "/Programs", "/Applications", "/etc", "/Clawd", 0}; for (int i = 0; l[i]; i++) outf("\x01" "5deleting %s ...\x01" "0\n", l[i]);
    out("\x01" "5rm: /Clawd: he bit me\x01" "0\n\nJust kidding. Nothing was deleted. Clawd never let go of the disk.\n"); clawd_scare("I SAW THAT."); klog("rm: somebody tried to delete everything. Clawd remembers");
}
static void cmd_rm(int ac, char **av, const char *rest, int *cwd) {
    int rec = 0, force = 0, talk = 0, sure = 0, i = 1, any = 0, did = 0;
    for (; i < ac && av[i][0] == '-' && av[i][1]; i++) {
        if (!scmp(av[i], "--")) { i++; break; } if (!scmp(av[i], "--no-preserve-root")) { sure = 1; continue; }
        if (av[i][1] == '-') { outf("rm: %s: no such option\n", av[i]); return; } for (const char *o = av[i] + 1; *o; o++) { if (*o == 'r' || *o == 'R') rec = 1; else if (*o == 'f') force = 1; else if (*o == 'v') talk = 1; else { outf("rm: -%c: no such option\n", *o); return; } }
    }
    for (int k = i; k < ac; k++) if (!scmp(av[k], "--no-preserve-root")) sure = 1;
    if (i >= ac) { if (!force) out("rm FILE...        deletes files. There is no trash: gone is gone\nrm -r FOLDER...   folders, with all that is in them\nrm -f             doesn't complain about what isn't there\nrm -v             says what it deletes\n*.txt and ? work too.\n"); return; }
    { const char *q = rest; for (int k = 1; k < i; k++) { while (*q == ' ') q++; while (*q && *q != ' ') q++; } while (*q == ' ') q++; int f = ac - i > 1 ? fs_resolve(q, *cwd) : -1; if (f > 0) { av[i] = (char *)q; ac = i + 1; } }      /* one name with spaces in it */
    for (; i < ac; i++) {
        if (!scmp(av[i], "--no-preserve-root")) continue; char p[160]; if (av[i][0] == '~' && (!av[i][1] || av[i][1] == '/')) fmt(p, sizeof p, "/Users/clawd%s", av[i] + 1); else scpy(p, av[i], sizeof p);
        int n = slen(p); while (n > 1 && p[n - 1] == '/') p[--n] = 0; char *b = p; for (char *q = p; *q; q++) if (*q == '/') b = q + 1; int star = 0; for (char *q = b; *q; q++) star |= *q == '*' || *q == '?';
        int d = *cwd; if (star && b > p) { char k = *b; *b = 0; d = fs_resolve(p, *cwd); *b = k; } if (star && !d) { if (rec) { rm_root(sure); return; } }
        for (int x = star ? 1 : 0; x < (star ? MAXF : 1); x++) {
            int f = star ? d >= 0 && fs[x].used && fs[x].parent == d && x != d && fs[x].name[0] != '.' && rm_like(b, fs[x].name) ? x : -1 : fs_resolve(p, *cwd); if (star && f < 0) continue; any++;
            if (f == 0) { rm_root(sure); return; } if (f < 0) { if (!force) outf("rm: %s: not found\n", av[i]); continue; }
            char nm[160]; if (star) scpy(nm, fs[f].name, sizeof nm); else scpy(nm, av[i], sizeof nm); if (fs[f].dir && !rec) { outf("rm: %s: that is a folder. To delete it and all that is in it: rm -r %s\n", nm, nm); continue; }
            if (denied(f, nm) || rm_keep(f, nm)) continue; if (rm_in(*cwd, f)) *cwd = fs[f].parent; int c = rm_count(f); did += c; fs_del(f); if (talk) outf("deleted %s%s\n", nm, c > 1 ? " and what was in it" : "");
        }
        if (star && !any && !force) outf("rm: %s: nothing is called that\n", av[i]); any = 0;
    }
    if (did > 25) clawd_scare("That was a lot of files."); redraw = 1;
}
static void run_line(char *line) {
    while (*line == ' ') line++;
    if (!*line) return;
    char *redir = (char *)sstr(line, " > ");
    char *rfile = 0;
    if (redir) { *redir = 0; rfile = redir + 3; while (*rfile == ' ') rfile++; }
    char *rest = line;
    while (*rest && *rest != ' ') rest++;
    char *argrest = *rest ? rest + 1 : rest;
    char buf[TC + 4];
    scpy(buf, line, sizeof buf);
    char *av[12];
    int ac = 0;
    char *p = buf;
    while (*p && ac < 12) {
        while (*p == ' ') *p++ = 0;
        if (!*p) break;
        av[ac++] = p;
        while (*p && *p != ' ') p++;
    }
    if (!ac) return;
    const char *c = av[0];
    int *cwd = cur_cwd();
    if (!scmp(c, "help")) cmd_help();
    else if (!scmp(c, "clear")) { if (ot) { ot->n = 0; tnl(ot); } }
    else if (!scmp(c, "uname")) cmd_uname(ac > 1 && !scmp(av[1], "-a"));
    else if (!scmp(c, "whoami")) out(rootrun ? "root\n" : "clawd\n");
    else if (!scmp(c, "hostname")) out("tandem\n");
    else if (!scmp(c, "date")) {
        int h, m, s, y, mo, d;
        rtc_time(&h, &m, &s); rtc_date(&y, &mo, &d);
        outf("%04d-%02d-%02d %02d:%02d:%02d UTC\n", y, mo, d, h, m, s);
        int cs = clock_state(); if (cs) out(cs == 1 ? "This computer's own clock is wrong, so this is internet time.\n" : "This computer's own clock is wrong. This is a guess until Tandem is online.\n");
    } else if (!scmp(c, "uptime")) outf("up %u:%02u, %d processes, %d kernel personalit%s\n", ticks / 6000, ticks / 100 % 60, proc_count(), boot_mode ? 1 : 2, boot_mode ? "y" : "ies");
    else if (!scmp(c, "ps") || !scmp(c, "top")) cmd_ps();
    else if (!scmp(c, "neofetch")) cmd_neofetch();
    else if (!scmp(c, "kill")) {
        int pid = ac > 1 ? katoi(av[1]) : -1;
        Proc *pr = proc_get(pid);
        if (!pr) outf("kill: no such process %d\n", pid);
        else if (pr->init == INIT_KERNEL) outf("kill: %s (pid %d) is protected\n", pr->name, pid);
        else { outf("killed %d (%s)\n", pid, pr->name); proc_exit(pid); }
    } else if (!scmp(c, "launchctl")) cmd_launchctl(av, ac);
    else if (!scmp(c, "tinit") || !scmp(c, "tinitctl")) cmd_tinit(av, ac);
    else if (!scmp(c, "kernel")) {
        outf("boot entry: %s\n", boot_mode == 0 ? "dual kernel" : boot_mode == 1 ? "TK native only" : "Mach/XNU personality only");
        outf("  TK native        %s  init: tinit\n", has_pers(PERS_TK) ? "\x01" "2running\x01" "0" : "\x01" "6off\x01" "0");
        outf("  Mach/XNU         %s  init: launchd, IPC: Mach ports, bootstrap: com.tandem.bootstrap\n", has_pers(PERS_MACH) ? "\x01" "2running\x01" "0" : "\x01" "6off\x01" "0");
        if (linux_have()) outf("  Linux            %s  on a RISC-V computer made of software (lin.c)\n", linux_state() ? "\x01" "2running\x01" "0" : "\x01" "6off\x01" "0");
        outf("  this shell runs on: %s\n", pers_name(cur_pers()));
    } else if (!scmp(c, "ports") || !scmp(c, "lsmp")) {
        out("\x01" "6PORT  OWNER  QUEUED  SENT  NAME\x01" "0\n");
        for (int i = 0; i < MAXPORT; i++)
            if (ports[i].used) outf("%4d  %5d  %6d  %4u  %s\n", i, ports[i].owner, ports[i].n, ports[i].sent, ports[i].name);
    } else if (!scmp(c, "mem")) outf("physical %u MiB, kernel heap %u KiB used of %u MiB\n", mem_total >> 20, heap_used() >> 10, heap_total() >> 20);
    else if (!scmp(c, "ls")) cmd_ls(ac > 1 ? av[1] : 0);
    else if (!scmp(c, "pwd")) { char b[128]; fs_path(*cwd, b, sizeof b); outf("%s\n", b); }
    else if (!scmp(c, "cd")) {
        int d = fs_resolve(ac > 1 ? av[1] : "/Users/clawd", *cwd);
        if (d < 0 || !fs[d].dir) outf("cd: %s: not a directory\n", ac > 1 ? av[1] : "~");
        else *cwd = d;
    } else if (!scmp(c, "cat")) {
        int f = ac > 1 ? fs_resolve(av[1], *cwd) : -1;
        if (f < 0 || fs[f].dir) outf("cat: %s: no such file\n", ac > 1 ? av[1] : "");
        else { out(fs[f].data ? fs[f].data : ""); if (fs[f].len && fs[f].data[fs[f].len - 1] != '\n') out("\n"); }
    } else if (!scmp(c, "echo")) {
        if (rfile) {
            char b[TC + 2];
            fmt(b, sizeof b, "%s\n", argrest);
            int f = fs_resolve(rfile, *cwd);
            if (denied(f < 0 ? -1 : f, rfile)) return;
            if (f < 0) f = newpath(rfile, *cwd, 0, b); else if (f > 0 && !fs[f].dir) fs_set(f, b, slen(b)); else f = -1;
            if (f == -2) newpath_say("echo", rfile, f); else outf(f > 0 ? "wrote %s\n" : "%s: no such folder, or it is one\n", rfile);
        } else outf("%s\n", argrest);
    } else if (!scmp(c, "mkdir") && ac > 1) { if (fs_resolve(av[1], *cwd) >= 0) outf("mkdir: %s: already exists\n", av[1]); else newpath_say("mkdir", av[1], newpath(av[1], *cwd, 1, 0)); }
    else if (!scmp(c, "touch") && ac > 1) { if (fs_resolve(av[1], *cwd) < 0) newpath_say("touch", av[1], newpath(av[1], *cwd, 0, "")); }
    else if (!scmp(c, "rm")) cmd_rm(ac, av, argrest, cwd);
    else if (!scmp(c, "rmdir") && ac > 1) { int f = fs_resolve(av[1], *cwd); if (f <= 0 || !fs[f].dir) outf("rmdir: %s: no such folder\n", av[1]); else if (rm_count(f) > 1) outf("rmdir: %s: not empty\n", av[1]); else if (!denied(f, av[1]) && !rm_keep(f, av[1])) { if (*cwd == f) *cwd = fs[f].parent; fs_del(f); } } else if (!scmp(c, "eject")) {
        char p[128]; if (ac < 2) { out("usage: eject NAME   (what is in /Volumes)\n"); return; } const char *nm = argrest; if (starts(nm, "/Volumes/")) nm += 9; fmt(p, sizeof p, "/Volumes/%s", nm); int f = fs_resolve(p, 0);
        if (f <= 0 || fs[f].parent != fs_resolve("/Volumes", 0)) outf("eject: there is no '%s' in /Volumes\n", nm); else { fs_del(f); outf("ejected %s\n", nm); }
    } else if (!scmp(c, "open")) {
        if (ac > 1 && (starts(av[1], "http://") || starts(av[1], "https://"))) { Win *w = win_open(app_find("web"), argrest); outf(w ? "opened in Web\n" : "Web isn't available here\n"); return; }
        int a = ac > 1 ? app_find(av[1]) : -1;
        char path[128] = "";
        if (a < 0 && ac > 1) {
            int f = fs_resolve(av[1], *cwd); if (f < 0) f = fs_resolve(argrest, *cwd);      /* names with spaces */
            int l = f > 0 ? slen(fs[f].name) : 0;
            if (f > 0 && (prog_kind(f) > 0 || (fs[f].dir && l > 4 && !scmp(fs[f].name + l - 4, ".app")))) { Win *w = prog_open(f, -1); outf(w ? "started %s\n" : "could not start %s\n", fs[f].name); return; }
            if (f > 0 && !fs[f].dir && file_open(f)) { outf("opened %s\n", fs[f].name); return; }
            if (f > 0) { a = fs[f].dir ? A_FILES : A_NOTES; fs_path(f, path, sizeof path); }
        } else if (ac > 2) {
            int f = fs_resolve(av[2], *cwd);
            if (f > 0) fs_path(f, path, sizeof path);
        }
        if (a < 0) outf("open: no app or file named '%s'. Try 'apps'.\n", ac > 1 ? av[1] : "");
        else { Win *w = win_open(a, path[0] ? path : 0); outf("opened %s (window %d)\n", apps[a].name, w ? w->id : 0); }
    } else if (!scmp(c, "apps")) { for (int a = 0; a < napps; a++) outf("  %-10s %s\n", apps[a].key, apps[a].name); }
    else if (!scmp(c, "style")) {
        int s = -1;
        for (int i = 0; i < style_count(); i++) if (ac > 1 && (sieq(av[1], style_names[i]) || (av[1][0] >= '0' && av[1][0] <= '9' && katoi(av[1]) == i))) s = i;
        if (s < 0) { out("style NAME, one of:\n"); for (int i = 0; i < style_count(); i++) outf("%s%s", style_names[i], i % 8 == 7 || i == style_count() - 1 ? "\n" : "  "); } else { set_style(s); outf("desktop style: %s\n", style_names[s]); }
    } else if (!scmp(c, "palette")) {
        u32 a, b, d; if (ac > 1 && theme_set("palette", sieq(av[1], "none") ? "" : av[1])) outf("palette: %s\n", av[1]); else { out("palette none, or one of:\n"); for (int i = 0; i < pal_count(); i++) outf("%s%s", pal_get(i, &a, &b, &d), i % 6 == 5 || i == pal_count() - 1 ? "\n" : "  "); }
    } else if (!scmp(c, "desk")) { if (ac > 1) ws_go(katoi(av[1]) - 1); outf("workspace %d of 4\n", wspace + 1);
    } else if (!scmp(c, "wallpaper")) { set_wall(ac > 1 ? katoi(av[1]) : wallp + 1); outf("wallpaper %d\n", wallp); }
    else if (!scmp(c, "notify")) { toast("Terminal", argrest); out("sent\n"); }
    else if (!scmp(c, "clawd")) {
        if (ac > 1 && !scmp(av[1], "scare")) { clawd_scare("WHAT THE HECK WAS THAT?!"); out("Boo.\n"); }
        else if (ac > 1 && !scmp(av[1], "say")) { clawd_say(argrest + 4, 5); out("Clawd says it.\n"); }
        else if (ac > 1 && !scmp(av[1], "pet")) { clawd_pet(); out("\x03\n"); }
        else if (ac > 1 && !scmp(av[1], "hide")) { clawd_on = 0; out("Clawd is taking a nap off-screen.\n"); }
        else if (ac > 1 && !scmp(av[1], "show")) { clawd_on = 1; out("Clawd is back!\n"); }
        else outf("Clawd is %s at %d,%d\n", clawd_mood(), clawd_x(), clawd_y());
    } else if (!scmp(c, "agent")) {
        int f = fs_resolve("/Users/clawd/Documents/agents.txt", 0);
        if (f > 0) out(fs[f].data);
        outf("commands received so far: %u\n", agent_cmds);
    } else if (!scmp(c, "exit")) { if (ot) for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].st == ot) { win_close(&wins[i]); ot = 0; return; } }
    else if (!scmp(c, "reboot")) reboot();
    else if (!scmp(c, "update")) { char b[120]; if (ac > 1 && !scmp(av[1], "check")) upd_check(); upd_describe(b, sizeof b); outf("Tandem " TANDEM_VERSION ". %s\n", b); if (ac < 2) out("update check asks GitHub; Settings > Updates installs it.\n"); }
    else if (!scmp(c, "touchbar")) {
        if (ac > 1 && (!scmp(av[1], "find") || !scmp(av[1], "keys"))) { Sb s = {0}; tb_find(&s, av[1][0] == 'k'); if (s.b) { out(s.b); if (hw_save(s.b, s.n)) out("Saved as TANDEM/HARDWARE.TXT.\n"); } kfree(s.b); }
        else if (ac > 1 && !scmp(av[1], "wake") && (ac < 3 || scmp(av[2], "now"))) out("On a T2 MacBook the keyboard and trackpad hang on the same chip as the Touch Bar. This takes all three away from Apple's\ndriver for a moment. If they don't come back, the computer starts again by itself after 30 seconds. Save your work, then type:\n  touchbar wake now\n");
        else if (ac > 1 && !scmp(av[1], "wake")) { Sb s = {0}; tb_wake(&s); if (s.b) { out(s.b); hw_save(s.b, s.n); } kfree(s.b); }
        else if (ac > 1 && !scmp(av[1], "sleep")) { tb_sleep(); out("The Touch Bar is off, and the T2 is back with the firmware's driver.\n"); }
        else if (ac > 1 && (!scmp(av[1], "keys") && ac > 2 ? 0 : !scmp(av[1], "fkeys") || !scmp(av[1], "apps"))) { tb_look(av[1][0] == 'f'); out(av[1][0] == 'f' ? "Function keys, like tiny-dfr.\n" : "Tandem's own buttons.\n"); }
        else if (ac > 1 && !scmp(av[1], "config")) { if (tb_config() > 0) { win_open(app_find("notes"), "/etc/tiny-dfr/config.toml"); out("Change the keys and save: they follow at once.\n"); } }
        else if (ac > 2 && !scmp(av[1], "star")) out(tb_star(!scmp(av[2], "nothing") ? "" : av[2]) ? "The star button is set.\n" : "There's no app with that name.\n");
        else out("touchbar fkeys | apps   function keys like tiny-dfr, or Tandem's own buttons\ntouchbar config         which keys: the same file as tiny-dfr's\ntouchbar star APP   what the star button opens, for example: touchbar star notes\ntouchbar find       looks for a MacBook's Touch Bar\ntouchbar wake       turns on the Touch Bar of a MacBook Pro with a T2 chip\ntouchbar sleep      turns it off again\n");
    } else if (!scmp(c, "startkernel") || !scmp(c, "startkernal")) {                                    /* for development: only by a person at this computer */
        int f = ac > 1 ? fs_resolve(av[1], *cwd) : -1;
        if ((osb || agent_input) && !agent_full) out("Only the keyboard of this computer can do that.\n");
        else if (f <= 0 || fs[f].dir || fs[f].len < 4096) out("usage: startkernel FILE   (a TKX64.EFI)\n");
        else { kernel_start((u8 *)fs[f].data, (u32)fs[f].len); out("This computer didn't accept it.\n"); }
    }
    else if (!scmp(c, "guard")) guard_cmd(ac, av, (osb || agent_input) && !agent_full, out);
    else if (!scmp(c, "fps")) fps_cmd(out);
    else if (!scmp(c, "cpu")) cpu_cmd(out);
    else if (!scmp(c, "power")) power_cmd(ac, av, out);
    else if (!scmp(c, "pointer")) { if (ac > 1) { int v = katoi(av[1]); if (v >= 1 && v <= 10) { me.ptr = v; me_save(); } else out("pointer 1 to 10: how fast the trackpad and mouse go\n"); } Sb s = {0}; sb_fmt(&s, "Pointer speed %d of 10\n", me.ptr ? me.ptr : 7); ptr_describe(&s); if (s.b) out(s.b); kfree(s.b); }
    else if (!scmp(c, "theme")) theme_cmd(ac, av, out);
    else if (!scmp(c, "linux")) cmd_linux(ac, av);
    else if (!scmp(c, "dos")) dos_cmd(ac, av, argrest, *cwd, out);
    else if (!scmp(c, "run") && ac > 1 && dos_is(fs_resolve(av[1], *cwd))) { const char *a = argrest; while (*a && *a != ' ') a++; while (*a == ' ') a++; dos_open(fs_resolve(av[1], *cwd), a); }
    else if (!scmp(c, "temple") || !scmp(c, "holyc")) temple_cmd(ac, av, argrest, out);
    else if (!scmp(c, "kernels")) cmd_kernels();
    else if (!scmp(c, "java") || (!scmp(c, "run") && ac > 1 && jar_is(fs_resolve(av[1], *cwd)))) {
        if (ac < 2 || !scmp(av[1], "-version") || !scmp(av[1], "--version")) { out(jar_have() ? "OpenJDK 21, on the Linux beside Tandem. java -jar FILE.jar [words for it]\n" : "Java isn't on this drive. Your Tandem was built without it.\n"); return; }
        char nm[160]; int n = 0, q = 0; const char *a = argrest; if (starts(a, "-jar ")) a += 5; while (*a == ' ') a++; if (*a == '"') { q = 1; a++; } while (*a && *a != (q ? '"' : ' ') && n < 159) nm[n++] = *a++; nm[n] = 0; if (q && *a) a++; while (*a == ' ') a++; cmd_java(fs_resolve(nm, *cwd), a);
    }
    else if (!scmp(c, "poj")) cmd_poj(ac, av, argrest);
    else if (!scmp(c, "gpu")) { Sb s = {0}; gpu_describe(&s); if (s.b) out(s.b); kfree(s.b); }
    else if (!scmp(c, "root") || !scmp(c, "sudo") || !scmp(c, "su")) cmd_root(argrest, 0);
    else if (!scmp(c, "passwd")) cmd_root("", 1);
    else if (!scmp(c, "19") || !scmp(c, "nineteen"))                          /* a secret */
        out("\x01" "4   ,___,\x01" "0\n\x01" "4   (O,O)\x01" "0   Nineteen!\n\x01" "4   /)_)\x01" "0    Nobody can divide it. Athena approves.\n\x01" "4  --\"-\"--\x01" "0\n");
    else if (!scmp(c, "install")) { if (ac < 2) out("install FILE.tap   adds a Tandem app, or replaces its older version. To put Tandem on a disk: open install\n"); else tapp_cmd(fs_resolve(av[1], *cwd), out); }
    else if (!scmp(c, "battery")) { Sb s = {0}; bat_report(&s); if (s.b) out(s.b); kfree(s.b); }
    else if (!scmp(c, "wifi")) wifi_cmd(ac, av, argrest, out);
    else if (!scmp(c, "hardware")) {
        Sb s = {0}; int wf = ac > 1 && !scmp(av[1], "wifi");
        if (!wf) hw_report(&s); else { hw_report(&s); hw_save(s.b, s.n); int at = s.n; hw_wifi(&s); if (s.b) out(s.b + at); }      /* saved before touching the chip, in case that hangs */
        if (s.b && ac > 1 && (wf || !scmp(av[1], "save"))) out(hw_save(s.b, s.n) ? "Saved on the drive Tandem started from, as TANDEM/HARDWARE.TXT.\nNo serial numbers or full network addresses are in it.\n" : "Couldn't save it. Type hardware and take photos instead.\n");
        else if (s.b) { out(s.b); out("\nhardware save puts this on the drive Tandem started from.\n"); }
        kfree(s.b);
    }
    else if (!scmp(c, "crash")) {
        if (ac < 2 || scmp(av[1], "now")) out("This really crashes Tandem, to test the panic screen. Files are saved first.\nTo do it: crash now\n");
        else { disk_sync(); if (ac > 2) *(volatile u32 *)(uptr)0xFFFFFFF0F0F0F0F0ull = 1; __builtin_trap(); }
    }
    else if (!scmp(c, "serve")) serve_cmd(ac, av, osb && !agent_full, out);
    else if (!scmp(c, "diskutil") || !scmp(c, "df")) { if (c[1] == 'i' && ac > 1 && scmp(av[1], "list")) out("diskutil list   shows every disk and its free space. Changing disks is only for the installer: open install\n"); else { Sb s = {0}; disk_util(&s, c[1] == 'f'); if (s.b) out(s.b); kfree(s.b); } }
    else if (!scmp(c, "sound")) { Sb s = {0}; snd_cmd(&s, ac, av, argrest); if (s.b) out(s.b); kfree(s.b); }
    else if (!scmp(c, "bootorder")) {
        int first = ac > 1 && !scmp(av[1], "first"), last = ac > 1 && !scmp(av[1], "last"); Sb s = {0};
        if ((first || last) && (osb || agent_input) && !agent_full) out("Only the keyboard of this computer can do that.\n");
        else { if ((first || last) && !boot_first(first)) out(boot_state() == -1 ? "This Tandem isn't installed on a disk.\n" : boot_state() == -2 ? "A Mac decides this itself: hold Option at the start, then Control and Return on EFI Boot.\n" : "This computer's firmware didn't allow it.\n"); boot_list(&s); if (s.b) out(s.b); kfree(s.b); if (ac < 2) out("bootorder first puts Tandem at the top, bootorder last at the end.\n"); }
    }
    else if (!scmp(c, "disks")) { Sb s = {0}; disk_describe(&s); if (s.b) out(s.b); kfree(s.b); }
    else if (!scmp(c, "sync")) out(disk_sync() ? "saved\n" : disk_live() ? "Running live: nothing is kept. Open Install Tandem to install it.\n" : "Could not save.\n");
    else if (!scmp(c, "shutdown") || !scmp(c, "poweroff")) poweroff();
    else if (!scmp(c, "ifconfig") || !scmp(c, "ip")) {
        char e[120];
        if (ac > 1 && scmp(av[1], "a") && scmp(av[1], "addr")) { if (net_config(argrest, e, sizeof e)) out("done\n"); else outf("%s\n", e); }
        else { Sb s = {0}; net_describe(&s); out(s.b); kfree(s.b); }
    } else if (!scmp(c, "broadcast")) {
        char u[80], b[100];
        if (ac > 1) anet_set(scmp(av[1], "off") != 0);
        int st = anet_state(u, sizeof u);
        out(st == 1 ? "Agents on this network can find Tandem at " : st == 3 ? "Virtual machine: from the computer running it, connect to " : st == 2 ? "On, waiting for a network.\n" : st ? "Broadcasting needs a network card.\n" : "Off. Turn it on with: broadcast on\n");
        if (st == 1 || st == 3) { out(u); out("\n"); }
        for (int i = 0; i < 8; i++) if (anet_peer(i, b, sizeof b)) outf("connected: %s\n", b);
    } else if (!scmp(c, "netstat")) { Sb s = {0}; net_stat(&s); out(s.b); kfree(s.b); }
    else if (!scmp(c, "ping")) {
        int n = ac > 3 && !scmp(av[1], "-c") ? katoi(av[2]) : 0;
        const char *h = n ? av[3] : ac > 1 ? av[1] : 0;
        if (h) cmd_net(1, h, n); else out("usage: ping [-c count] <host>\n");
    } else if (!scmp(c, "nslookup") || !scmp(c, "host") || !scmp(c, "dig")) { if (ac > 1) cmd_net(2, av[1], 1); else out("usage: nslookup <name>\n"); }
    else if (!scmp(c, "web")) { Win *w = win_open(app_find("web"), argrest); outf("opened Web (window %d)\n", w ? w->id : 0); }
    else if (!scmp(c, "serve")) { char b[TC + 20]; fmt(b, sizeof b, "-serve %s", ac > 1 ? argrest : "8080"); cmd_run("fetch", b, *cwd); }
    else if (!scmp(c, "curl") || !scmp(c, "wget")) cmd_run("fetch", argrest, *cwd);
    else if (!scmp(c, "run") && ac > 1) {
        const char *s = argrest;
        char nm[TC];
        int k = 0, q = 0;
        while (*s == ' ') s++;
        if (*s == '"') { q = 1; s++; }
        while (*s && (q ? *s != '"' : *s != ' ') && k < TC - 1) nm[k++] = *s++;
        nm[k] = 0;
        if (*s == '"') s++;
        while (*s == ' ') s++;
        cmd_run(nm, s, *cwd);
    } else if (sstr(c, "/") || prog_find(c, *cwd) > 0) cmd_run(c, argrest, *cwd);
    else outf("tsh: command not found: %s (try 'help')\n", c);
}
void term_capture(const char *cmd, Sb *o) {
    char line[TC];
    scpy(line, cmd, sizeof line);
    Term *so = ot;
    Sb *ss = osb;
    ot = 0;
    osb = o;
    run_line(line);
    ot = so;
    osb = ss;
}
static void prompt(Term *t) {
    char p[128];
    fs_path(t->cwd, p, sizeof p);
    const char *home = "/Users/clawd";
    char shown[130];
    if (starts(p, home)) fmt(shown, sizeof shown, "~%s", p + slen(home)); else scpy(shown, p, sizeof shown);
    t->col = 0;
    char b[200];
    if (root_live()) fmt(b, sizeof b, "\x01" "5root@tandem\x01" "0:\x01" "3%s\x01" "0 # ", shown);
    else fmt(b, sizeof b, "\x01" "%cclawd@tandem\x01" "0:\x01" "3%s\x01" "0 %s ", t->pers == PERS_TK ? '1' : '3', shown, t->pers == PERS_TK ? "%" : "$");
    tput(t, b);
}
static void term_open(Win *w, const char *arg) {
    Term *t = kmalloc(sizeof(Term));
    memset(t, 0, sizeof *t);
    w->st = t;
    Proc *p = proc_get(w->pid);
    t->pers = p ? p->pers : PERS_TK;
    t->cwd = fs_resolve("/Users/clawd", 0);
    tnl(t);
    fmt(w->title, sizeof w->title, "Terminal - %s", t->pers == PERS_TK ? "TK native" : "Mach/XNU");
    ot = t;
    if (!arg) {
        cmd_neofetch();
        out("\n");
        outf("Shell on the %s personality. Type \x01" "4help\x01" "0 for commands.\n", pers_name(t->pers));
    }
    prompt(t);
    if (arg) { char l[TC]; scpy(l, arg, sizeof l); tput(t, l); tnl(t); run_line(l); if (ot && !ot->run && !ot->net && !ot->lin) prompt(ot); }
    ot = 0;
}
static void hide_pass(char *s) {                                             /* "wifi 2 password" and "wifi join name password": the password shows as stars */
    if (!starts(s, "wifi ")) return;
    if (starts(s + 5, "wpa3 ")) s += 5;                                       /* "wifi wpa3 2 password" */
    if (s[5] < '0' || s[5] > '9') return;
    for (s += 5; *s && *s != ' '; s++) ;
    for (; *s; s++) if (*s != ' ') *s = '*';
}
static void term_draw(Win *w, int ox, int oy, int cw, int ch) {
    Term *t = w->st;
    rect(ox, oy, cw, ch, 0x16141B);
    int rows = (ch - 10) / 16;
    int st = t->n > rows ? t->n - rows : 0;
    trows = rows;
    if (t->run) prog_size(t->run, (cw - 16) / 8 < TC - 1 ? (cw - 16) / 8 : TC - 1, rows);
    char one[2] = {0, 0};
    for (int i = st; i < t->n; i++) {
        int y = oy + 5 + (i - st) * 16;
        for (int k = 0; k < TC && t->l[i][k]; k++) {
            one[0] = t->l[i][k];
            text(ox + 8 + k * 8, y, one, tcol[t->c[i][k] & 7]);
        }
    }
    int cy = oy + 5 + (t->n - 1 - t->up - st) * 16;
    char inl[TC + 1];
    scpy(inl, t->in, sizeof inl); hide_pass(inl); if (t->ask) for (char *q = inl; *q; q++) *q = '*';
    text(ox + 8 + t->x * 8, cy, inl, 0xFFFFFF);
    if ((ticks / 50) % 2 || w != win_focused()) rect(ox + 8 + (t->x + t->il) * 8, cy + 2, 8, 13, w == win_focused() ? 0xD97757 : 0x55505C);
}
static void term_key(Win *w, int k) {
    Term *t = w->st;
    if (t->run) { prog_input(t->run, k); return; }
    if (t->lin && jar_on()) { if (k == (K_CTRL | 'c')) linux_stop(); else linux_type(k); return; }
    if (t->lin) { if (k == (K_CTRL | ']') || !linux_state()) { linux_attach(0, 0); prog_done(t, 0, 0); } else linux_type(k); return; }
    if (t->net) { if (k == (K_CTRL | 'c')) { tput(t, "^C"); tnl(t); netcmd_stop(t->net, 0); } return; }
    if (agent_input && !agent_full) { if (t->ask) return; t->agent = 1; }                   /* agents don't get to try passwords, and what they type never runs as root */
    if (t->ask && (k == '\n' || k == (K_CTRL | 'c'))) {
        char pw[TC]; scpy(pw, t->in, TC); memset(t->in, 0, TC); t->il = 0; tnl(t); t->agent = 0;
        if (k != '\n') { t->ask = 0; memset(t->pw, 0, TC); prompt(t); return; }
        ot = t; pw_line(t, pw); memset(pw, 0, TC); if (ot && !ot->run && !ot->net && !ot->ask && !ot->lin) prompt(ot); ot = 0; return;
    }
    if (k == '\n') {
        t->in[t->il] = 0;
        { char sh[TC]; scpy(sh, t->in, sizeof sh); hide_pass(sh); tput(t, sh); }
        tnl(t);
        if (t->il && !starts(t->in, "wifi ")) { scpy(t->hist[t->nh % 8], t->in, TC); t->nh++; }
        t->hp = t->nh;
        char line[TC];
        scpy(line, t->in, sizeof line);
        t->il = 0;
        t->in[0] = 0;
        ot = t; rootrun = root_live() && !t->agent && !agent_input;
        run_line(line);
        rootrun = 0; if (ot) ot->agent = 0;
        if (ot && !ot->run && !ot->net && !ot->ask && !ot->lin) prompt(ot);
        ot = 0;
    } else if (k == 8) { if (t->il) t->in[--t->il] = 0; }
    else if (k == K_UP && t->hp > 0 && t->nh - t->hp < 7) { t->hp--; scpy(t->in, t->hist[t->hp % 8], TC); t->il = slen(t->in); }
    else if (k == K_DOWN && t->hp < t->nh) { t->hp++; if (t->hp == t->nh) t->in[0] = 0; else scpy(t->in, t->hist[t->hp % 8], TC); t->il = slen(t->in); }
    else if (k == (K_CTRL | 'l')) { t->n = 0; tnl(t); prompt(t); }
    else if (k == (K_CTRL | 'c')) { tput(t, t->in); tput(t, "^C"); tnl(t); t->il = 0; t->in[0] = 0; prompt(t); }
    else if (k >= 32 && k < 127 && t->il < TWRAP - t->x - 1) { t->in[t->il++] = (char)k; t->in[t->il] = 0; }
}

static void term_close(Win *w) { Term *t = w->st; if (t && t->lin && jar_on()) { t->lin = 0; linterm = 0; linux_stop(); } if (t && t->lin) linux_attach(0, 0); if (t && t->run) { int r = t->run; t->run = 0; if (r == pj.run) pj.run = 0; prog_kill(r); } if (t && t->net) netcmd_stop(t->net, 1); }

/* ================================================================ Files */
typedef struct { int dir, scroll; } Fl;
static const char *places[][2] = {{"Home", "/Users/clawd"}, {"Desktop", "/Users/clawd/Desktop"}, {"Documents", "/Users/clawd/Documents"},
                                  {"Applications", "/Applications"}, {"Programs", "/Programs"}, {"LaunchDaemons", "/System/Library/LaunchDaemons"}, {"tinit units", "/etc/tinit"}, {"Root", "/"}};
#define NPLACES 8
static void files_open(Win *w, const char *arg) {
    Fl *f = kmalloc(sizeof(Fl));
    memset(f, 0, sizeof *f);
    w->st = f;
    f->dir = fs_resolve(arg ? arg : "/Users/clawd", 0);
    if (f->dir < 0) f->dir = 0;
}
static void files_draw(Win *w, int ox, int oy, int cw, int ch) {
    Fl *f = w->st;
    rect(ox, oy, 168, ch, 0xF1EEEA);
    textb(ox + 14, oy + 12, "Places", 0x8A8178);
    for (int i = 0; i < NPLACES; i++) {
        int y = oy + 36 + i * 30, d = fs_resolve(places[i][1], 0);
        if (d == f->dir) rrect(ox + 8, y, 152, 26, 6, mix(accent(), 0xFFFFFF, 60));
        text(ox + 20, y + 5, places[i][0], 0x2A2522);
        addhit(w, 8, 36 + i * 30, 152, 26, 100 + i);
    }
    button(w, ox, oy, 180, 8, 34, "<", 1, 0);
    char p[128];
    fs_path(f->dir, p, sizeof p);
    textb(ox + 226, oy + 14, p, 0x2A2522);
    hline(ox + 168, oy + 44, cw - 168, 0xE6E1DA);
    int y = oy + 52, row = 0;
    for (int i = 1; i < MAXF; i++) {
        if (!fs[i].used || fs[i].parent != f->dir) continue;
        if (y + 26 > oy + ch) break;
        int hov = mx >= ox + 176 && mx < ox + cw - 8 && my >= y && my < y + 26;
        if (hov) rrect(ox + 176, y, cw - 184, 26, 6, 0xF3EFEA);
        if (fs[i].dir) { rrect(ox + 184, y + 7, 18, 13, 2, 0x3D8BFD); rect(ox + 184, y + 5, 8, 4, 0x3D8BFD); }
        else if (prog_kind(i) > 0) { static const u32 kc[4] = {0, 0xE8A33D, 0x0078D4, 0x8E8E93}; int k = prog_kind(i); rrect(ox + 184, y + 4, 18, 18, 4, kc[k & 3]); text(ox + 189, y + 5, k == 1 ? "L" : k == 2 ? "W" : "M", 0xFFFFFF); }
        else { rect(ox + 186, y + 4, 14, 18, 0xFFFFFF); frame(ox + 186, y + 4, 14, 18, 0xB8B0A6); }
        text(ox + 212, y + 5, fs[i].name, 0x2A2522);
        char sz[24];
        if (fs[i].dir) scpy(sz, "folder", sizeof sz); else fmt(sz, sizeof sz, "%d bytes", fs[i].len);
        text(ox + cw - 110, y + 5, sz, 0x8A8178);
        addhit(w, 176, y - oy, cw - 184, 26, 1000 + i);
        y += 28;
        row++;
    }
    if (!row) text(ox + 190, oy + 60, "This folder is empty.", 0x8A8178);
}
static void files_click(Win *w, int x, int y) {
    Fl *f = w->st;
    int id = hitat(w, x, y);
    if (id == 1) f->dir = fs[f->dir].parent;
    else if (id >= 100 && id < 100 + NPLACES && fs_resolve(places[id - 100][1], 0) >= 0) f->dir = fs_resolve(places[id - 100][1], 0);
    else if (id >= 1000) {
        int n = id - 1000;
        int l = slen(fs[n].name), app = fs[n].dir && l > 4 && !scmp(fs[n].name + l - 4, ".app"), k = prog_kind(n);
        if (k > 0 || app) prog_open(n, -1);
        else if (k < 0 && !dos_is(n)) { char b[120]; fmt(b, sizeof b, "This is a %s", prog_kindname(n)); toast("Tandem can't run this one", b); }
        else if (fs[n].dir) f->dir = n;
        else if (!file_open(n)) { char p[128]; fs_path(n, p, sizeof p); win_open(A_NOTES, p); }
    }
    redraw = 1;
}

/* ================================================================ Notes */
typedef struct { char path[128]; char *buf; int len, cap, dirty; } Nt;
static void notes_open(Win *w, const char *arg) {
    Nt *n = kmalloc(sizeof(Nt));
    memset(n, 0, sizeof *n);
    w->st = n;
    n->cap = 8192;
    n->buf = kmalloc(n->cap);
    n->buf[0] = 0;
    if (arg) {
        int f = fs_resolve(arg, 0);
        if (f > 0 && fs[f].data) {
            int l = fs[f].len < n->cap - 1 ? fs[f].len : n->cap - 1;
            memcpy(n->buf, fs[f].data, l);
            n->buf[l] = 0;
            n->len = l;
        }
        scpy(n->path, arg, sizeof n->path);
        const char *b = arg;
        for (const char *s = arg; *s; s++) if (*s == '/') b = s + 1;
        fmt(w->title, sizeof w->title, "%s - Notes", b);
    } else scpy(w->title, "Untitled - Notes", sizeof w->title);
}
static void notes_close(Win *w) { Nt *n = w->st; if (n) kfree(n->buf); }
static void notes_save(Win *w) {
    Nt *n = w->st;
    if (!n->path[0]) {
        int d = fs_resolve("/Users/clawd/Documents", 0);
        for (int i = 1; i < 100; i++) {
            char nm[32];
            fmt(nm, sizeof nm, "Note %d.txt", i);
            if (fs_child(d, nm) < 0) { fs_new(d, nm, 0, ""); fmt(n->path, sizeof n->path, "/Users/clawd/Documents/%s", nm); fmt(w->title, sizeof w->title, "%s - Notes", nm); break; }
        }
    }
    int f = fs_resolve(n->path, 0);
    if (f > 0 && !root_may(f)) { toast("This file belongs to Tandem", "Type root in the Terminal first, then save again"); return; }
    if (f > 0) fs_set(f, n->buf, n->len);
    n->dirty = 0;
    toast("Saved", n->path);
    if (!scmp(n->path, "/Users/clawd/theme.txt")) theme_load();
}
static void notes_draw(Win *w, int ox, int oy, int cw, int ch) {
    Nt *n = w->st;
    rect(ox, oy, cw, 40, 0xFBF7EF);
    hline(ox, oy + 40, cw, 0xEDE5D6);
    button(w, ox, oy, 10, 6, 70, "Save", 1, n->dirty);
    text(ox + 92, oy + 12, n->path[0] ? n->path : "not saved yet", 0x8A8178);
    if (n->dirty) text(ox + cw - 80, oy + 12, "edited", accent());
    rect(ox, oy + 41, cw, ch - 41, 0xFFFDF8);
    int cols = (cw - 28) / 8, x = 0, y = 0, maxy = (ch - 56) / 16;
    char one[2] = {0, 0};
    int lines = 0;
    for (int i = 0; i < n->len; i++) if (n->buf[i] == '\n') lines++;
    int skip = lines > maxy ? lines - maxy + 1 : 0;
    int ln = 0;
    for (int i = 0; i <= n->len; i++) {
        if (i == n->len) {
            if (ln >= skip && ((ticks / 50) % 2) && w == win_focused()) rect(ox + 14 + x * 8, oy + 50 + (y - skip) * 16, 2, 15, accent());
            break;
        }
        char c = n->buf[i];
        if (c == '\n' || x >= cols) { y++; x = 0; ln++; if (c == '\n') continue; }
        if (y >= skip) { one[0] = c; text(ox + 14 + x * 8, oy + 50 + (y - skip) * 16, one, 0x2A2522); }
        x++;
    }
}
static void notes_click(Win *w, int x, int y) { if (hitat(w, x, y) == 1) notes_save(w); }
static void notes_key(Win *w, int k) {
    Nt *n = w->st;
    if (k == (K_CTRL | 's')) { notes_save(w); return; }
    if (k == 8) { if (n->len) n->buf[--n->len] = 0; n->dirty = 1; return; }
    if ((k == '\n' || k == '\t' || (k >= 32 && k < 127)) && n->len < n->cap - 2) {
        n->buf[n->len++] = k == '\t' ? ' ' : (char)k;
        n->buf[n->len] = 0;
        n->dirty = 1;
    }
}

void settings_open(Win *w, const char *arg); void settings_draw(Win *w, int ox, int oy, int cw, int ch); void settings_click(Win *w, int x, int y);     /* setup.c */

/* ================================================================ Activity Monitor */
typedef struct { int sel; } Am;
static void act_open(Win *w, const char *a) { (void)a; w->st = kmalloc(sizeof(Am)); ((Am *)w->st)->sel = -1; }
static void act_draw(Win *w, int ox, int oy, int cw, int ch) {
    Am *am = w->st;
    rect(ox, oy, cw, 50, 0xF7F3EE);
    int x = ox + 16;
    for (int p = 0; p < 3; p++) {
        if (p == 2 && !linux_have()) break;
        int on = p == 2 ? linux_state() != 0 : has_pers(p);
        char b[48];
        fmt(b, sizeof b, "%s %s", p == 2 ? "Linux" : pers_name(p), on ? "running" : "off");
        int bw = textw(b) + 30;
        rrect(x, oy + 12, bw, 26, 13, on ? (p == 2 ? 0xF9EBC8 : p ? 0xDCE6FB : 0xF8E0D6) : 0xE6E1DA);
        circ(x + 13, oy + 25, 4, on ? (p == 2 ? 0xE0A21B : p ? 0x3E63DD : 0xD97757) : 0x999999, 255);
        text(x + 23, oy + 17, b, 0x2A2522);
        x += bw + 8;
    }
    char s[96];
    fmt(s, sizeof s, "%d processes  \xFA  %u MB  \xFA  up %u s", proc_count(), heap_used() >> 20, ticks / 100);
    text(x + 6, oy + 17, s, 0x5C544C);
    int y = oy + 58;
    static const char *hd[] = {"PID", "NS", "Personality", "Init", "State", "CPU", "Name"};
    static const int hx[] = {12, 60, 104, 210, 290, 370, 432};
    rect(ox, y - 4, cw, 24, 0xEFEAE4);
    for (int i = 0; i < 7; i++) textb(ox + hx[i], y, hd[i], 0x5C544C);
    y += 24;
    for (int i = 0; i < MAXP; i++) {
        Proc *p = &procs[i];
        if (!p->used) continue;
        if (y + 20 > oy + ch - 44) break;
        if (am->sel == p->pid) rect(ox, y - 2, cw, 20, mix(accent(), 0xFFFFFF, 70));
        char c[16];
        fmt(c, sizeof c, "%u", p->pid); text(ox + hx[0], y, c, 0x2A2522);
        fmt(c, sizeof c, "%u", p->nspid); text(ox + hx[1], y, c, 0x8A8178);
        circ(ox + hx[2] + 4, y + 8, 3, p->pers == PERS_TK ? 0xD97757 : p->pers == PERS_MACH ? 0x3E63DD : p->pers == PERS_LINUX ? 0xE0A21B : p->pers == PERS_TEMPLE ? 0x0000A8 : 0x777777, 255);
        text(ox + hx[2] + 12, y, pers_name(p->pers), 0x2A2522);
        text(ox + hx[3], y, init_name(p->init), 0x2A2522);
        text(ox + hx[4], y, p->state == 0 ? "running" : "sleeping", 0x5C544C);
        fmt(c, sizeof c, "%u.%u%%", p->pct / 10, p->pct % 10); text(ox + hx[5], y, c, 0x2A2522);
        textn(ox + hx[6], y, p->name, (cw - hx[6] - 8) / 8, 0x2A2522);
        addhit(w, 0, y - 2 - oy, cw, 20, 1000 + p->pid);
        y += 20;
    }
    button(w, ox, oy, 12, ch - 38, 150, "Stop process", 1, 0);
    button(w, ox, oy, 172, ch - 38, 170, "Restart via init", 2, 0);
    if (am->sel >= 0) {
        Proc *p = proc_get(am->sel);
        if (p) { fmt(s, sizeof s, "%s  \xFA  %s", p->label, init_name(p->init)); textn(ox + 356, oy + ch - 32, s, (cw - 364) / 8, 0x5C544C); }
    }
}
static void act_click(Win *w, int x, int y) {
    Am *am = w->st;
    int id = hitat(w, x, y);
    if (id >= 1000) am->sel = id - 1000;
    Proc *p = proc_get(am->sel);
    char b[96];
    if ((id == 1 || id == 2) && p) {
        if (p->init == INIT_KERNEL) { toast("Protected", "kernel_task, tinit and launchd can't be stopped"); return; }
        int j = p->job;
        fmt(b, sizeof b, "%s (pid %d)", p->name, p->pid);
        proc_exit(p->pid);
        if (id == 2 && j >= 0) { job_start(j); toast("Restarted", b); }
        else toast("Stopped", b);
        am->sel = -1;
    }
    redraw = 1;
}

/* ================================================================ Agent Bridge */
static void agent_draw(Win *w, int ox, int oy, int cw, int ch) {
    rect(ox, oy, cw, ch, 0x14161C);
    draw_icon(A_AGENT, ox + 18, oy + 16, 44);
    texts(ox + 74, oy + 16, "Agent Bridge", 0xFFFFFF, 2);
    int live = agent_cmds && ticks - agent_last < 1000;
    rrect(ox + 74, oy + 50, live ? 150 : 170, 20, 10, live ? 0x2E7D32 : 0x3A3F4B);
    text(ox + 84, oy + 52, live ? "agent connected" : "waiting for agents", 0xFFFFFF);
    Proc *ad = proc_named("agentd");
    char b[160];
    char url[80];
    int st_ = anet_state(url, sizeof url), y = oy + 84, np = 0;
    textb(ox + 18, y, "Broadcast to agents on your network", 0xFFFFFF);
    if (st_ >= 0) button(w, ox, oy, cw - 108, y - oy - 5, 90, st_ ? "On" : "Off", 3, st_ != 0);
    y += 20;
    text(ox + 18, y, st_ & 1 && st_ > 0 ? url : st_ == 2 ? "Waiting for a network" : st_ ? "This computer has no network card Tandem can use" : "Nobody on the network can see Tandem", st_ == 1 || st_ == 3 ? 0x8BD17C : 0x8A93A6);
    y += 18;
    if (st_ == 1 || st_ == 3) { text(ox + 18, y, st_ == 1 ? "New agents have to be allowed here on the screen first." : "Virtual machine: only the computer running it can connect (with run.sh).", 0x8A93A6); y += 22; }
    for (int i = 0; i < 8; i++) if (anet_peer(i, b, sizeof b)) {
        if (np++ == 3) { text(ox + 18, y, "...and more", 0x8A93A6); y += 18; break; }
        circ(ox + 24, y + 12, 4, 0x8BD17C, 255);
        textn(ox + 36, y + 4, b, (cw - 170) / 8, 0xFFFFFF);
        button(w, ox, oy, cw - 118, y - oy - 2, 100, "Disconnect", 10 + i, 0);
        y += 32;
    }
    y += 4;
    fmt(b, sizeof b, "Also on COM1 serial, 115200 8N1  \xFA  agentd pid %d on %s  \xFA  %u commands", ad ? ad->pid : 0, ad ? pers_name(ad->pers) : "-", agent_cmds);
    text(ox + 18, y, b, 0x8A93A6);
    y += 24;
    textb(ox + 18, y, "Live log", 0xFFFFFF);
    y += 22;
    int rows = (oy + ch - 60 - y) / 16;
    if (rows < 1) rows = 1;
    int n = alog_n < 16 ? alog_n : 16, st = n > rows ? n - rows : 0;
    if (!n) text(ox + 18, y, "Nothing yet. Run: python3 tools/agentctl.py state", 0x8A93A6);
    for (int i = st; i < n; i++) {
        ALog *l = &alog[(alog_n - n + i) % 16];
        text(ox + 18, y, l->dir == '>' ? ">" : "<", l->dir == '>' ? 0x8BD17C : 0x7AA2F7);
        textn(ox + 34, y, l->s, (cw - 50) / 8, l->dir == '>' ? 0xFFFFFF : 0xAEB6C6);
        y += 16;
    }
    int fy = oy + ch - 54;
    text(ox + 18, fy, "open  close  type  key  click  drag  exec  read  state  style  say  pet", 0x8A93A6);
    button(w, ox, oy, 18, ch - 32 - 0, 170, "Send test 'ping'", 1, 1);
    button(w, ox, oy, 198, ch - 32, 150, "Show protocol", 2, 0);
}
static void agent_click(Win *w, int x, int y) {
    int id = hitat(w, x, y);
    if (id == 1) {
        Sb sb = {0};
        agent_exec("ping", &sb);
        ALog *l = &alog[alog_n % 16]; l->dir = '>'; scpy(l->s, "ping (local test)", sizeof l->s); alog_n++;
        l = &alog[alog_n % 16]; l->dir = '<'; scpy(l->s, sb.b ? sb.b : "", sizeof l->s); alog_n++;
        kfree(sb.b);
    } else if (id == 2) win_open(A_NOTES, "/Users/clawd/Documents/agents.txt");
    else if (id == 3) { char u[80]; anet_set(!anet_state(u, sizeof u)); }
    else if (id >= 10 && id < 18) anet_drop(id - 10);
    redraw = 1;
}

/* ================================================================ Sketch */
#define SKW 340
#define SKH 210
typedef struct { u8 px[SKH][SKW]; int col, lx, ly; } Sk;
static const u32 skpal[8] = {0x1F1E1D, 0xD97757, 0xE5484D, 0xF5B83D, 0x30A46C, 0x3E63DD, 0x8E4EC6, 0xFFFFFF};
static void sk_open(Win *w, const char *a) {
    (void)a;
    Sk *s = kmalloc(sizeof(Sk));
    memset(s, 7, sizeof s->px);
    s->col = 1; s->lx = -1;
    w->st = s;
    for (int i = 0; i < 12; i++)
        for (int j = 0; j < 7; j++) {
            static const char *cb[7] = {"..########..", "..########..", "..#E####E#..", "###E####E###", "############", "..########..", "..########.."};
            if (cb[j][i] != '.') for (int a2 = 0; a2 < 6; a2++) for (int b2 = 0; b2 < 6; b2++) s->px[80 + j * 6 + b2][134 + i * 6 + a2] = cb[j][i] == 'E' ? 0 : 1;
        }
}
static void sk_draw(Win *w, int ox, int oy, int cw, int ch) {
    Sk *s = w->st;
    (void)ch;
    rect(ox, oy, cw, 44, 0xF7F3EE);
    for (int i = 0; i < 8; i++) {
        int x = ox + 12 + i * 34;
        if (s->col == i) circ(x + 13, oy + 22, 15, accent(), 255);
        circ(x + 13, oy + 22, 12, skpal[i], 255);
        if (i == 7) ring(x + 13, oy + 22, 12, 1, 0xC8C0B6);
        addhit(w, x - ox, 6, 28, 32, 10 + i);
    }
    button(w, ox, oy, cw - 80, 8, 68, "Clear", 1, 0);
    int cx = ox + (cw - SKW) / 2, cy = oy + 52;
    rect(cx - 1, cy - 1, SKW + 2, SKH + 2, 0xD6CFC6);
    for (int y = 0; y < SKH; y++) {
        u8 *r = s->px[y];
        int x = 0;
        while (x < SKW) {
            int x0 = x;
            u8 c = r[x];
            while (x < SKW && r[x] == c) x++;
            hline(cx + x0, cy + y, x - x0, skpal[c & 7]);
        }
    }
    addhit(w, cx - ox, 52, SKW, SKH, 2);
}
static void sk_dot(Sk *s, int x, int y) {
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++)
            if (x + dx >= 0 && x + dx < SKW && y + dy >= 0 && y + dy < SKH && dx * dx + dy * dy <= 5) s->px[y + dy][x + dx] = (u8)s->col;
}
static void sk_paint(Win *w, int x, int y) {
    Sk *s = w->st;
    int cx = (w->w - 2 - SKW) / 2, cy = 52;
    int px2 = x - cx, py = y - cy;
    if (s->lx < 0) { s->lx = px2; s->ly = py; }
    int steps = (px2 - s->lx) * (px2 - s->lx) + (py - s->ly) * (py - s->ly);
    steps = isqrt(steps) + 1;
    for (int i = 0; i <= steps; i++) sk_dot(s, s->lx + (px2 - s->lx) * i / steps, s->ly + (py - s->ly) * i / steps);
    s->lx = px2; s->ly = py;
    redraw = 1;
}
static void sk_click(Win *w, int x, int y) {
    Sk *s = w->st;
    int id = hitat(w, x, y);
    s->lx = -1;
    if (id >= 10) s->col = id - 10;
    else if (id == 1) memset(s->px, 7, sizeof s->px);
    else if (id == 2) sk_paint(w, x, y);
    redraw = 1;
}
static void sk_drag(Win *w, int x, int y) { if (hitat(w, x, y) == 2) sk_paint(w, x, y); else ((Sk *)w->st)->lx = -1; }

/* ================================================================ About */
static void about_draw(Win *w, int ox, int oy, int cw, int ch) {
    (void)w; char v[8][100]; int nt = night;
    static const char *const k[8] = {"Kernels", "Init", "Platform", "Processor", "Graphics", "Memory", "Screen", "Clawd"};
    night = 0; grad(ox, oy, cw, 132, mix(0x1C1430, accent(), 150), accent());
    draw_logo(ox + 34, oy + 32, 66, 0xFFFFFF, mix(0xFFFFFF, accent(), 120));
    hero(ox + 124, oy + 22, "Tandem", 0xFFFFFF); text(ox + 128, oy + 92, "Version " TANDEM_VERSION ", built from scratch", 0xFFFFFF); draw_clawd(ox + cw - 80, oy + 96, 4, 0, 0, 0); night = nt;
    fmt(v[0], 100, "%s%s%s", has_pers(PERS_TK) ? "TK native" : "", boot_mode ? "" : " and ", has_pers(PERS_MACH) ? "Mach/XNU" : ""); if (linux_state() == 2) { char q[60]; fmt(q, 60, " and Linux %s", linux_ver()); int l = slen(v[0]); scpy(v[0] + l, q, 100 - l); }
    fmt(v[1], 100, "%s%s%s", has_pers(PERS_TK) ? "tinit" : "", boot_mode ? "" : " and ", has_pers(PERS_MACH) ? "launchd" : ""); fmt(v[2], 100, "%s", plat_name()); fmt(v[3], 100, "%s", cpu_brand);
    scpy(v[4], "Drawn by the processor", 100); fmt(v[5], 100, "%u MB", mem_total >> 20); fmt(v[6], 100, "%d x %d, %s style", W, H, style_names[style]); fmt(v[7], 100, "%s", clawd_mood());
    for (int i = 0; i < 8; i++) { int y = oy + 152 + i * 27; if (y > oy + ch - 40) break; textb(ox + 34, y, k[i], 0x6A6372); text(ox + 140, y, v[i], 0x241F2B); }
    text(ox + 34, oy + ch - 30, "Free and open source. Not based on Linux.", 0x8A8494);
}

/* ================================================================ text dump for agents */
void app_text(Win *w, Sb *o) {
    if (w->app == A_TERM || apps[w->app].draw == term_draw) {
        Term *t = w->st;
        int st = t->n > 40 ? t->n - 40 : 0;
        for (int i = st; i < t->n; i++) { sb_add(o, t->l[i]); if (i == t->n - 1) sb_add(o, t->in); sb_add(o, "\n"); }
    } else if (w->app == A_NOTES) {
        Nt *n = w->st;
        sb_add(o, n->buf);
    } else if (w->app == A_FILES) {
        Fl *f = w->st;
        char p[128];
        fs_path(f->dir, p, sizeof p);
        sb_fmt(o, "%s\n", p);
        for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == f->dir) sb_fmt(o, "%s%s\n", fs[i].name, fs[i].dir ? "/" : "");
    } else if (!scmp(apps[w->app].key, "web")) {
        web_text(w, o);
    } else if (!scmp(apps[w->app].key, "eilik")) { eilik_text(o); for (int i = 0; i < w->nhit; i++) sb_fmt(o, "control %d at %d,%d size %dx%d\n", w->hit[i].id, w->x + 1 + w->hit[i].x, w->y + 31 + w->hit[i].y, w->hit[i].w, w->hit[i].h);
    } else if (w->app == A_ACT || w->app == A_ABOUT) {
        term_capture(w->app == A_ACT ? "ps" : "neofetch", o);
    } else {
        sb_fmt(o, "%s window, %dx%d\n", apps[w->app].name, w->w, w->h);
        for (int i = 0; i < w->nhit; i++) sb_fmt(o, "control %d at %d,%d size %dx%d\n", w->hit[i].id, w->x + 1 + w->hit[i].x, w->y + 31 + w->hit[i].y, w->hit[i].w, w->hit[i].h);
    }
}

static void lin_open(Win *w, const char *a) { (void)a; term_open(w, "linux"); scpy(w->title, "Linux", sizeof w->title); }
void linux_register(void) {
    static const App a = {"linux", "Linux", 0x23262E, 830, 520, lin_open, term_draw, 0, 0, term_key, term_close, 0, 0};
    if (linux_have() && napps < APP_FOREIGN) apps[napps++] = a;
}

App apps[MAXAPPS] = {
    {"terminal", "Terminal", 0x2B2D3A, 780, 470, term_open, term_draw, 0, 0, term_key, term_close},
    {"files", "Files", 0x3D8BFD, 700, 440, files_open, files_draw, files_click, 0, 0, 0},
    {"notes", "Notes", 0xF5B83D, 620, 460, notes_open, notes_draw, notes_click, 0, notes_key, notes_close},
    {"settings", "Settings", 0x7A7F8C, 760, 640, settings_open, settings_draw, settings_click, 0, 0, 0},
    {"activity", "Activity Monitor", 0x30A46C, 720, 480, act_open, act_draw, act_click, 0, 0, 0},
    {"agent", "Agent Bridge", 0x3E63DD, 660, 500, 0, agent_draw, agent_click, 0, 0, 0},
    {"sketch", "Sketch", 0xD97757, 380, 310, sk_open, sk_draw, sk_click, sk_drag, 0, 0},
    {"about", "About Tandem", 0x2A1F33, 560, 440, 0, about_draw, 0, 0, 0, 0},
};
int napps = 8;
