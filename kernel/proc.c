/* Tandem OS - tasks, the two kernel personalities, two init systems (tinit + launchd),
 * Mach-style ports with out-of-line messages, and the RAM filesystem. */
#include "os.h"

Proc procs[MAXP];
Job jobs[MAXJ];
Port ports[MAXPORT];
FNode fs[MAXF];
int boot_mode;
static int nextpid, nsnext[2];

int has_pers(int p) {
    if (p == PERS_TK) return boot_mode != 2;
    if (p == PERS_MACH) return boot_mode != 1;
    return 1;
}
const char *pers_name(int p) { return p == PERS_TK ? "TK native" : p == PERS_MACH ? "Mach/XNU" : p == PERS_LINUX ? "Linux" : p == PERS_TEMPLE ? "TempleOS" : "kernel"; }
const char *init_name(int i) { return i == INIT_TINIT ? "tinit" : i == INIT_LAUNCHD ? "launchd" : "kernel"; }

Proc *proc_get(int pid) {
    for (int i = 0; i < MAXP; i++) if (procs[i].used && procs[i].pid == pid) return &procs[i];
    return 0;
}
Proc *proc_named(const char *name) {
    for (int i = 0; i < MAXP; i++) if (procs[i].used && !scmp(procs[i].name, name)) return &procs[i];
    return 0;
}
int proc_count(void) { int n = 0; for (int i = 0; i < MAXP; i++) n += procs[i].used; return n; }

Proc *proc_spawn(const char *name, const char *label, int pers, int init, void (*tick)(Proc *)) {
    for (int i = 0; i < MAXP; i++)
        if (!procs[i].used) {
            Proc *p = &procs[i];
            memset(p, 0, sizeof *p);
            p->used = 1;
            p->pid = nextpid++;
            p->nspid = pers < 2 ? ++nsnext[pers] : 0;
            p->pers = pers;
            p->init = init;
            p->job = -1;
            p->port = -1;
            p->tick = tick;
            p->state = tick ? 0 : 1;
            p->start = ticks;
            scpy(p->name, name, sizeof p->name);
            scpy(p->label, label, sizeof p->label);
            klog("spawn pid %d '%s' (%s, via %s)", p->pid, name, pers_name(pers), init_name(init));
            return p;
        }
    return 0;
}

void proc_exit(int pid) {
    Proc *p = proc_get(pid);
    if (!p) return;
    int wid = p->win, j = p->job;
    klog("exit pid %d '%s'", pid, p->name);
    p->used = 0;
    port_free_owner(pid);
    if (j >= 0 && jobs[j].pid == pid) {
        jobs[j].pid = 0;
        if (jobs[j].keep) jobs[j].respawn = ticks + 120;
    }
    if (wid) win_close_id(wid);
}

/* ---- Mach-style ports (TK calls them channels; same mechanism) ---- */
int port_alloc(int owner, const char *name) {
    for (int i = 0; i < MAXPORT; i++)
        if (ports[i].used && !scmp(ports[i].name, name)) {
            if (proc_get(ports[i].owner)) return ports[i].owner == owner ? i : -1;
            ports[i].used = 0;
        }
    for (int i = 0; i < MAXPORT; i++)
        if (!ports[i].used) {
            memset(&ports[i], 0, sizeof ports[i]);
            ports[i].used = 1;
            ports[i].owner = owner;
            scpy(ports[i].name, name, sizeof ports[i].name);
            return i;
        }
    return -1;
}
int port_lookup(const char *name) {
    for (int i = 0; i < MAXPORT; i++)
        if (ports[i].used && !scmp(ports[i].name, name) && proc_get(ports[i].owner)) return i;
    return -1;
}
int msg_send(int p, int id, char *ool, int len, int reply) {
    if (p < 0 || p >= MAXPORT || !ports[p].used || ports[p].n >= 16) { kfree(ool); return 0; }
    Port *q = &ports[p];
    q->q[q->t].id = id; q->q[q->t].ool = ool; q->q[q->t].len = len; q->q[q->t].reply = reply;
    q->t = (q->t + 1) & 15;
    q->n++;
    q->sent++;
    return 1;
}
int msg_recv(int p, Msg *m) {
    if (p < 0 || p >= MAXPORT || !ports[p].used || !ports[p].n) return 0;
    Port *q = &ports[p];
    *m = q->q[q->h];
    q->h = (q->h + 1) & 15;
    q->n--;
    return 1;
}
void port_free_owner(int pid) {
    for (int i = 0; i < MAXPORT; i++)
        if (ports[i].used && ports[i].owner == pid) {
            Msg m;
            while (msg_recv(i, &m)) kfree(m.ool);
            ports[i].used = 0;
        }
}

/* ---- programs that jobs can run ---- */
typedef struct { const char *exec; void (*fn)(Proc *); } Prog;
static const Prog progs[] = {
    {"/usr/libexec/WindowServer", ws_tick}, {"/sbin/tk-compositor", ws_tick},
    {"/usr/libexec/agentd", agent_tick},    {"/sbin/tk-agentd", agent_tick},
    {"/usr/libexec/clawdd", clawd_tick},    {"/sbin/tk-clawdd", clawd_tick},
    {"/usr/libexec/configd", 0},            {"/usr/libexec/notifyd", 0},
    {"/usr/libexec/distnoted", 0},          {"/sbin/tk-inputd", 0},
    {"/sbin/tk-ttyd", 0},                   {"/sbin/tk-logd", 0},
};

int job_find(const char *label, int init) {
    for (int i = 0; i < MAXJ; i++)
        if (jobs[i].used && (init < 0 || jobs[i].init == init) && !scmp(jobs[i].label, label)) return i;
    return -1;
}
int job_start(int j) {
    Job *jb = &jobs[j];
    if (jb->pid) return jb->pid;
    void (*fn)(Proc *) = 0;
    int found = 0;
    for (u32 i = 0; i < sizeof progs / sizeof progs[0]; i++)
        if (!scmp(progs[i].exec, jb->exec)) { fn = progs[i].fn; found = 1; }
    if (!found) return 0;
    const char *base = jb->exec;
    for (const char *s = jb->exec; *s; s++) if (*s == '/') base = s + 1;
    int pers = jb->init == INIT_LAUNCHD ? PERS_MACH : PERS_TK;
    Proc *p = proc_spawn(jb->init == INIT_LAUNCHD ? base : jb->label, jb->label, pers, jb->init, fn);
    if (!p) return 0;
    p->job = j;
    jb->pid = p->pid;
    jb->respawn = 0;
    return p->pid;
}
int job_stop(int j, int disable) {
    Job *jb = &jobs[j];
    if (disable) jb->keep = 0;
    if (!jb->pid) return 0;
    proc_exit(jb->pid);
    return 1;
}

/* ---- config parsing: launchd plists and tinit unit files ---- */
static int plist_str(const char *doc, const char *key, char *out, int n) {
    char k[64];
    fmt(k, sizeof k, "<key>%s</key>", key);
    const char *p = sstr(doc, k);
    if (!p) return 0;
    p = sstr(p, "<string>");
    if (!p) return 0;
    p += 8;
    int i = 0;
    while (*p && *p != '<' && i < n - 1) out[i++] = *p++;
    out[i] = 0;
    return 1;
}
static int plist_bool(const char *doc, const char *key) {
    char k[64];
    fmt(k, sizeof k, "<key>%s</key>", key);
    const char *p = sstr(doc, k);
    if (!p) return 0;
    p += slen(k);
    while (*p == ' ' || *p == '\n' || *p == '\t') p++;
    return starts(p, "<true/>");
}
static int unit_val(const char *doc, const char *key, char *out, int n) {
    int kl = slen(key);
    const char *p = doc;
    while (*p) {
        if (!sncmp(p, key, kl) && p[kl] == '=') {
            p += kl + 1;
            int i = 0;
            while (*p && *p != '\n' && i < n - 1) out[i++] = *p++;
            out[i] = 0;
            return 1;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    return 0;
}
static int new_job(void) {
    for (int i = 0; i < MAXJ; i++) if (!jobs[i].used) { memset(&jobs[i], 0, sizeof jobs[i]); jobs[i].used = 1; return i; }
    return -1;
}
static void load_dir(int init, const char *path, void (*log)(const char *)) {
    int d = fs_resolve(path, 0);
    char b[160];
    if (d < 0) return;
    for (int i = 0; i < MAXF; i++) {
        FNode *f = &fs[i];
        if (!f->used || f->dir || f->parent != d || i == d || !f->data) continue;
        int j = new_job();
        if (j < 0) return;
        Job *jb = &jobs[j];
        jb->init = init;
        fs_path(i, jb->file, sizeof jb->file);
        int run;
        if (init == INIT_LAUNCHD) {
            plist_str(f->data, "Label", jb->label, sizeof jb->label);
            plist_str(f->data, "Program", jb->exec, sizeof jb->exec);
            plist_str(f->data, "ServiceDescription", jb->desc, sizeof jb->desc);
            jb->keep = plist_bool(f->data, "KeepAlive");
            jb->solo = plist_bool(f->data, "TandemSolo");
            run = plist_bool(f->data, "RunAtLoad");
        } else {
            char v[16] = "";
            unit_val(f->data, "name", jb->label, sizeof jb->label);
            unit_val(f->data, "exec", jb->exec, sizeof jb->exec);
            unit_val(f->data, "description", jb->desc, sizeof jb->desc);
            unit_val(f->data, "restart", v, sizeof v);
            jb->keep = !scmp(v, "always");
            v[0] = 0;
            unit_val(f->data, "solo", v, sizeof v);
            jb->solo = !scmp(v, "yes");
            run = 1;
        }
        jb->keep0 = jb->keep;
        if (jb->solo && has_pers(init == INIT_LAUNCHD ? PERS_TK : PERS_MACH)) {
            fmt(b, sizeof b, "  %s: %s not needed (other personality provides it)", init_name(init), jb->label);
            log(b);
            jb->keep = 0;
            continue;
        }
        if (run) {
            int pid = job_start(j);
            fmt(b, sizeof b, "\x01" "2[  OK  ]\x01" "0 %s started %s (pid %d)", init_name(init), jb->label, pid);
            log(b);
        }
    }
}

void init_boot(void (*log)(const char *)) {
    char b[160];
    proc_spawn("kernel_task", "kernel_task", PERS_KERNEL, INIT_KERNEL, 0);
    log("\x01" "2[  OK  ]\x01" "0 kernel_task (pid 0) - TK core: scheduler, ports, VM");
    if (has_pers(PERS_TK)) {
        Proc *t = proc_spawn("tinit", "tinit", PERS_TK, INIT_KERNEL, 0);
        fmt(b, sizeof b, "\x01" "2[  OK  ]\x01" "0 TK native personality up - tinit is pid %d (TK ns pid 1)", t->pid);
        log(b);
    }
    if (has_pers(PERS_MACH)) {
        Proc *l = proc_spawn("launchd", "launchd", PERS_MACH, INIT_KERNEL, 0);
        port_alloc(l->pid, "com.tandem.bootstrap");
        fmt(b, sizeof b, "\x01" "2[  OK  ]\x01" "0 Mach/XNU personality up - launchd is pid %d (Mach ns pid 1)", l->pid);
        log(b);
        log("  launchd: bootstrap port com.tandem.bootstrap registered");
        load_dir(INIT_LAUNCHD, "/System/Library/LaunchDaemons", log);
    }
    if (has_pers(PERS_TK)) load_dir(INIT_TINIT, "/etc/tinit", log);
}

static u64 win_tsc;
static u32 win_tick;
void proc_charge(const char *port, u32 cycles) {
    int p = port_lookup(port);
    if (p < 0) return;
    Proc *pr = proc_get(ports[p].owner);
    if (pr) pr->cpu += cycles;
}
void sched_run(void) {
    for (int i = 0; i < MAXP; i++) {
        Proc *p = &procs[i];
        if (!p->used || !p->tick || p->state == 2) continue;
        u64 t0 = cycles();
        p->tick(p);
        if (p->used) p->cpu += (u32)((cycles() - t0) >> 8);
    }
    for (int j = 0; j < MAXJ; j++)
        if (jobs[j].used && !jobs[j].pid && jobs[j].keep && jobs[j].respawn && (int)(ticks - jobs[j].respawn) >= 0) {
            jobs[j].restarts++;
            int pid = job_start(j);
            klog("%s respawned %s (pid %d, KeepAlive)", init_name(jobs[j].init), jobs[j].label, pid);
            char b[96];
            fmt(b, sizeof b, "%s restarted %s", init_name(jobs[j].init), jobs[j].label);
            toast("Service restarted", b);
        }
    if (ticks - win_tick >= 100) {
        u64 now = cycles();
        u32 total = (u32)((now - win_tsc) >> 8) / 1000;
        if (!total) total = 1;
        for (int i = 0; i < MAXP; i++)
            if (procs[i].used) {
                procs[i].pct = (procs[i].cpu - procs[i].cpu_prev) / total;
                procs[i].cpu_prev = procs[i].cpu;
            }
        win_tsc = now;
        win_tick = ticks;
    }
}

/* ---- RAM filesystem ---- */
int fs_child(int d, const char *name) {
    for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == d && !scmp(fs[i].name, name)) return i;
    return -1;
}
int fs_new(int parent, const char *name, int dir, const char *data) {
    int e = fs_child(parent, name);
    if (e >= 0) { if (data) fs_set(e, data, slen(data)); return e; }
    for (int i = 1; i < MAXF; i++)
        if (!fs[i].used) {
            memset(&fs[i], 0, sizeof fs[i]);
            fs[i].used = 1;
            fs[i].parent = parent;
            fs[i].dir = dir;
            scpy(fs[i].name, name, sizeof fs[i].name);
            if (data) fs_set(i, data, slen(data));
            return i;
        }
    return -1;
}
void fs_set(int n, const char *d, int len) {
    char *b = kmalloc((u32)len + 1);                                          /* d may be the file itself, and there may be no memory left */
    if (!b) { toast("Out of memory", fs[n].name); return; }
    memcpy(b, d, len);
    kfree(fs[n].data);
    fs[n].data = b;
    fs[n].data[len] = 0;
    fs[n].len = len;
    fs[n].cap = 0;
}
void fs_del(int n) {
    if (n <= 0) return;
    for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) fs_del(i);
    kfree(fs[n].data);
    fs[n].used = 0;
}
int fs_resolve(const char *path, int cwd) {
    int n = path[0] == '/' ? 0 : cwd;
    char part[40];
    while (*path) {
        while (*path == '/') path++;
        if (!*path) break;
        int i = 0;
        while (*path && *path != '/' && i < 39) part[i++] = *path++;
        part[i] = 0;
        if (!scmp(part, ".")) continue;
        if (!scmp(part, "..")) { n = fs[n].parent; continue; }
        n = fs_child(n, part);
        if (n < 0) return -1;
    }
    return n;
}
void fs_path(int n, char *out, int max) {
    int st[16], k = 0;
    while (n > 0 && k < 16) { st[k++] = n; n = fs[n].parent; }
    out[0] = 0;
    if (!k) { scpy(out, "/", max); return; }
    int o = 0;
    while (k--) {
        if (o < max - 1) out[o++] = '/';
        for (const char *s = fs[st[k]].name; *s && o < max - 1; s++) out[o++] = *s;
    }
    out[o] = 0;
}
static int mkp(const char *path) {
    int n = 0;
    char part[40];
    while (*path) {
        while (*path == '/') path++;
        if (!*path) break;
        int i = 0;
        while (*path && *path != '/' && i < 39) part[i++] = *path++;
        part[i] = 0;
        n = fs_new(n, part, 1, 0);
    }
    return n;
}

#define PL(label, prog, desc, extra) \
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">\n<dict>\n" \
    "  <key>Label</key>\n  <string>" label "</string>\n" \
    "  <key>Program</key>\n  <string>" prog "</string>\n" \
    "  <key>ServiceDescription</key>\n  <string>" desc "</string>\n" \
    "  <key>RunAtLoad</key>\n  <true/>\n  <key>KeepAlive</key>\n  <true/>\n" extra "</dict>\n</plist>\n"
#define SOLO "  <key>TandemSolo</key>\n  <true/>\n"
#define UN(name, desc, exec, extra) "[Unit]\nname=" name "\ndescription=" desc "\nexec=" exec "\nrestart=always\n" extra

void fs_init(void) {
    memset(fs, 0, sizeof fs);
    fs[0].used = 1;
    fs[0].dir = 1;
    int ld = mkp("/System/Library/LaunchDaemons");
    fs_new(ld, "com.tandem.WindowServer.plist", 0, PL("com.tandem.WindowServer", "/usr/libexec/WindowServer", "Window server and compositor", ""));
    fs_new(ld, "com.tandem.configd.plist", 0, PL("com.tandem.configd", "/usr/libexec/configd", "System configuration", ""));
    fs_new(ld, "com.tandem.notifyd.plist", 0, PL("com.tandem.notifyd", "/usr/libexec/notifyd", "Notification center", ""));
    fs_new(ld, "com.tandem.distnoted.plist", 0, PL("com.tandem.distnoted", "/usr/libexec/distnoted", "Distributed notifications", ""));
    fs_new(ld, "com.tandem.agentd.plist", 0, PL("com.tandem.agentd", "/usr/libexec/agentd", "Agent control bridge on COM1", SOLO));
    fs_new(ld, "com.tandem.clawdd.plist", 0, PL("com.tandem.clawdd", "/usr/libexec/clawdd", "Clawd desktop companion", SOLO));
    int cs = mkp("/System/Library/CoreServices");
    fs_new(cs, "SystemVersion.plist", 0,
           "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">\n<dict>\n"
           "  <key>ProductName</key>\n  <string>Tandem OS</string>\n"
           "  <key>ProductVersion</key>\n  <string>" TANDEM_VERSION "</string>\n"
           "  <key>ProductBuildVersion</key>\n  <string>Clawd</string>\n</dict>\n</plist>\n");
    int ti = mkp("/etc/tinit");
    fs_new(ti, "inputd.unit", 0, UN("inputd", "PS/2 keyboard and mouse input", "/sbin/tk-inputd", ""));
    fs_new(ti, "ttyd.unit", 0, UN("ttyd", "Serial console", "/sbin/tk-ttyd", ""));
    fs_new(ti, "logd.unit", 0, UN("logd", "Kernel log collector", "/sbin/tk-logd", ""));
    fs_new(ti, "agentd.unit", 0, UN("agentd", "Agent control bridge on COM1", "/sbin/tk-agentd", ""));
    fs_new(ti, "clawdd.unit", 0, UN("clawdd", "Clawd desktop companion", "/sbin/tk-clawdd", ""));
    fs_new(ti, "compositor.unit", 0, UN("compositor", "TK compositor (used when launchd is absent)", "/sbin/tk-compositor", "solo=yes\n"));
    int etc = mkp("/etc");
    fs_new(etc, "hostname", 0, "tandem\n");
    fs_new(etc, "motd", 0, "Welcome to Tandem OS. Two kernels, one desk.\n");
    int ap = mkp("/Applications");
    static const char *an[] = {"Terminal.app", "Files.app", "Notes.app", "Settings.app", "Activity Monitor.app", "Agent Bridge.app", "Sketch.app", "About Tandem.app"};
    for (int i = 0; i < 8; i++) fs_new(ap, an[i], 0, "Built-in Tandem app. Open it from the launcher or with 'open <name>'.\n");
    int dk = mkp("/Users/clawd/Desktop");
    fs_new(dk, "Welcome.txt", 0,
           "Welcome to Tandem OS " TANDEM_VERSION " \"Clawd\"\n\n"
           "Two kernels, one desk:\n"
           "  TK        the native Tandem kernel personality, started by tinit\n"
           "  Mach/XNU  an XNU-style Mach personality (tasks, ports, BSD layer),\n"
           "            started by launchd from real plist files\n\n"
           "Every app you open is launched by one of the two init systems.\n"
           "Pick which one in Settings > Apps run on.\n\n"
           "Desktop styles: Tandem, GNOME, KDE, Mac and Windows (Settings).\n"
           "Press the Super key or the launcher button to open apps.\n\n"
           "Agents can drive the whole OS over the COM1 serial port.\n"
           "See /Users/clawd/Documents/agents.txt\n\n"
           "UEFI versions also run Linux, Windows and Mac programs:\nopen Files > Programs, or type: run hello.exe\n\nThe Web app browses the internet; ping and fetch work in\nthe Terminal (cable only, no Wi-Fi).\n\n"
           "Started from a stick or disc, Tandem forgets everything when it\nrestarts. Install Tandem (on the desktop) puts it on a disk.\n\n"
           "Clawd lives on your desktop. Click to pet, drag to move.\n");
    int dc = mkp("/Users/clawd/Documents");
    fs_new(dc, "agents.txt", 0,
           "Agent control protocol (COM1, 115200 8N1, one command per line)\n"
           "Every reply is one JSON line: {\"ok\":true,\"result\":...}\n\n"
           "  ping | help | state | apps | windows | read <win>\n"
           "  open <app> [arg] | close <win> | focus <win>\n"
           "  move <win> <x> <y> | resize <win> <w> <h>\n"
           "  minimize <win> | maximize <win>\n"
           "  type <text> | key <enter|esc|tab|backspace|up|down|left|right|super|ctrl+x>\n"
           "  click <x> <y> | mouse <x> <y> | drag <x1> <y1> <x2> <y2>\n"
           "  exec <shell command>      run any Terminal command, get its output\n"
           "  launcher open|close | style <name> | wallpaper <n>\n"
           "  say <text> | pet | notify <text> | reboot | poweroff\n\n"
           "From the host: python3 tools/agentctl.py state\n"
           "MCP server for Claude and other agents: tools/tandem_mcp.py\n\n"
           "Over the network: Tandem broadcasts itself with Bonjour (_mcp._tcp)\n"
           "and speaks MCP at http://tandem-XXXX.local:4777/mcp. Agent Bridge\n"
           "shows the address. Someone has to press Allow on the screen first.\n");
    fs_new(dc, "ideas.txt", 0, "- teach Clawd to juggle windows\n- user-mode Mach-O and ELF loaders\n- a real network stack\n");
    mkp("/Users/clawd/Pictures");
    mkp("/var/log");
    mkp("/dev");
    mkp("/tmp");
}
