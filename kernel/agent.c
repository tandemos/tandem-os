/* Tandem OS - agent control. agentd reads inl commands from COM1 and sends them as
 * Mach-style messages to the WindowServer port; WindowServer runs them and replies with
 * one JSON inl. Any agent that can write to a serial port (or a TCP socket QEMU maps
 * to it) can drive the whole OS. */
#include "os.h"

u32 agent_cmds, agent_last;
ALog alog[16];
int alog_n;
static char inl[512];
static int ll;

static void log_add(char dir, const char *s) {
    ALog *l = &alog[alog_n % 16];
    l->dir = dir;
    scpy(l->s, s, sizeof l->s);
    alog_n++;
    redraw = 1;
}
int agent_input;
int agent_full;                          /* this command comes from an agent that was handed the whole machine (agentnet.c) */
void agent_note(char dir, const char *what, const char *who) { char b[120]; fmt(b, sizeof b, "%s  (%s)", what, who); for (char *p = b; *p; p++) if ((u8)*p < 32) *p = ' '; log_add(dir, b); }
void agent_event(const char *json) { ser_puts(json); ser_puts("\n"); }

void agent_tick(Proc *p) {
    if (p->port < 0 || !ports[p->port].used || ports[p->port].owner != p->pid) p->port = port_alloc(p->pid, "com.tandem.agentd.reply");
    int c, budget = 512;
    while (budget-- && (c = ser_getc()) >= 0) {
        if (c == '\r' || c == 0x1D) continue;   /* 0x1D: agent-channel prefix (UEFI-hosted builds) */
        if (c != '\n') { if (ll < 511) inl[ll++] = (char)c; continue; }
        inl[ll] = 0;
        if (!ll) continue;
        agent_cmds++;
        agent_last = ticks;
        log_add('>', inl);
        int ws = port_lookup("com.tandem.WindowServer");
        if (ws < 0) {
            const char *e = "{\"ok\":false,\"error\":\"WindowServer is restarting, retry in a second\"}";
            ser_puts(e); ser_puts("\n");
            log_add('<', e);
        } else {
            char *m = kmalloc(ll + 1);
            memcpy(m, inl, ll + 1);
            msg_send(ws, 1, m, ll, p->port);
        }
        ll = 0;
    }
    Msg m;
    while (msg_recv(p->port, &m)) {
        ser_puts(m.ool ? m.ool : "{}");
        ser_puts("\n");
        log_add('<', m.ool ? m.ool : "{}");
        kfree(m.ool);
    }
}

void ws_tick(Proc *p) {
    if (p->port < 0 || !ports[p->port].used || ports[p->port].owner != p->pid) p->port = port_alloc(p->pid, "com.tandem.WindowServer");
    Msg m;
    while (msg_recv(p->port, &m)) {
        Sb sb = {0};
        agent_exec(m.ool, &sb);
        kfree(m.ool);
        if (m.reply >= 0) msg_send(m.reply, 2, sb.b, sb.n, -1);
        else kfree(sb.b);
    }
}

/* ---- command implementation ---- */
static const char *arg(const char *s, int n) {
    while (*s == ' ') s++;
    while (n-- > 0) {
        while (*s && *s != ' ') s++;
        while (*s == ' ') s++;
    }
    return s;
}
static int argi(const char *s, int n) { return katoi(arg(s, n)); }
static void ok_str(Sb *o, const char *s) { sb_add(o, "{\"ok\":true,\"result\":"); sb_json(o, s); sb_add(o, "}"); }
static void err(Sb *o, const char *s) { sb_add(o, "{\"ok\":false,\"error\":"); sb_json(o, s); sb_add(o, "}"); }
static void win_json(Sb *o, Win *w) {
    sb_fmt(o, "{\"id\":%d,\"app\":", w->id);
    sb_json(o, apps[w->app].key);
    sb_add(o, ",\"title\":");
    sb_json(o, w->title);
    sb_fmt(o, ",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"minimized\":%s,\"maximized\":%s,\"focused\":%s,\"pid\":%d}",
           w->x, w->y, w->w, w->h, w->min ? "true" : "false", w->max ? "true" : "false", w == win_focused() ? "true" : "false", w->pid);
}
static void windows_json(Sb *o) {
    sb_add(o, "[");
    int first = 1;
    for (int i = 0; i < MAXW; i++)
        if (wins[i].used) { if (!first) sb_add(o, ","); first = 0; win_json(o, &wins[i]); }
    sb_add(o, "]");
}
static Win *pick(const char *a0) {
    char a[40];
    int k = 0;
    while (a0[k] && a0[k] != ' ' && k < 39) { a[k] = a0[k]; k++; }
    a[k] = 0;
    if (!*a || !scmp(a, "focused")) return win_focused();
    Win *w = win_get(katoi(a));
    if (w) return w;
    int ap = app_find(a);
    for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].app == ap) return &wins[i];
    return 0;
}
static int keyname(const char *k) {
    if (sieq(k, "space")) return ' ';
    if (sieq(k, "enter") || sieq(k, "return")) return '\n';
    if (sieq(k, "esc") || sieq(k, "escape")) return 27;
    if (sieq(k, "tab")) return 9;
    if (sieq(k, "backspace")) return 8;
    if (sieq(k, "up")) return K_UP;
    if (sieq(k, "down")) return K_DOWN;
    if (sieq(k, "left")) return K_LEFT;
    if (sieq(k, "right")) return K_RIGHT;
    if (sieq(k, "super") || sieq(k, "win") || sieq(k, "cmd")) return K_SUPER;
    if (sieq(k, "delete")) return K_DEL;
    if (starts(k, "ctrl+") && k[5]) return K_CTRL | lower(k[5]);
    if (k[0] && !k[1]) return (u8)k[0];
    return -1;
}
static void click_at(int x, int y) { agent_input = 1; ui_move(x, y); ui_button(1); ui_button(0); agent_input = 0; }

void agent_exec(const char *ln, Sb *o) {
    char cmd[24];
    int i = 0;
    while (*ln == ' ') ln++;
    while (ln[i] && ln[i] != ' ' && i < 23) { cmd[i] = (char)lower(ln[i]); i++; }
    cmd[i] = 0;
    const char *a = arg(ln, 1);
    clawd_agent_ping();
    redraw = 1;

    if (!scmp(cmd, "ping")) { ok_str(o, "pong"); return; }
    if (!scmp(cmd, "help")) {
        ok_str(o, "ping help state apps windows read open close focus move resize minimize maximize type key click mouse drag "
                  "exec launcher style wallpaper say pet notify reboot poweroff");
        return;
    }
    if (!scmp(cmd, "state")) {
        sb_add(o, "{\"ok\":true,\"result\":{\"os\":\"Tandem OS " TANDEM_VERSION "\",\"boot\":");
        sb_json(o, boot_mode == 0 ? "dual" : boot_mode == 1 ? "tk" : "mach");
        sb_fmt(o, ",\"personalities\":{\"tk\":%s,\"mach_xnu\":%s},\"style\":", has_pers(PERS_TK) ? "true" : "false", has_pers(PERS_MACH) ? "true" : "false");
        sb_json(o, style_names[style]);
        sb_fmt(o, ",\"wallpaper\":%d,\"screen\":[%d,%d],\"mouse\":[%d,%d],\"launcher_open\":%s,\"apps_run_on\":", wallp, W, H, mx, my, launcher_open ? "true" : "false");
        sb_json(o, boot_mode == 1 ? "tinit" : boot_mode == 2 ? "launchd" : app_runtime ? "launchd" : "tinit");
        sb_add(o, ",\"windows\":");
        windows_json(o);
        sb_add(o, ",\"clawd\":{\"mood\":");
        sb_json(o, clawd_mood());
        sb_fmt(o, ",\"x\":%d,\"y\":%d},\"processes\":%d,\"uptime_s\":%u}}", clawd_x(), clawd_y(), proc_count(), ticks / 100);
        return;
    }
    if (!scmp(cmd, "apps")) {
        sb_add(o, "{\"ok\":true,\"result\":[");
        for (int k = 0; k < napps; k++) {
            if (k) sb_add(o, ",");
            sb_add(o, "{\"key\":"); sb_json(o, apps[k].key);
            sb_add(o, ",\"name\":"); sb_json(o, apps[k].name); sb_add(o, "}");
        }
        sb_add(o, "]}");
        return;
    }
    if (!scmp(cmd, "windows")) { sb_add(o, "{\"ok\":true,\"result\":"); windows_json(o); sb_add(o, "}"); return; }
    if (!scmp(cmd, "open")) {
        char key[40];
        int k = 0;
        while (a[k] && a[k] != ' ' && k < 39) { key[k] = a[k]; k++; }
        key[k] = 0;
        const char *rest = arg(a, 1);
        int ap = app_find(key);
        if (ap < 0) { err(o, "unknown app; see 'apps'"); return; }
        Win *w = win_open(ap, *rest ? rest : 0);
        if (!w) { err(o, "could not open window"); return; }
        sb_add(o, "{\"ok\":true,\"result\":");
        win_json(o, w);
        sb_add(o, "}");
        return;
    }
    if (!scmp(cmd, "read")) {
        Win *w = pick(a);
        if (!w) { err(o, "no such window"); return; }
        Sb t = {0};
        app_text(w, &t);
        ok_str(o, t.b ? t.b : "");
        kfree(t.b);
        return;
    }
    if (!scmp(cmd, "close") || !scmp(cmd, "focus") || !scmp(cmd, "minimize") || !scmp(cmd, "maximize") || !scmp(cmd, "move") || !scmp(cmd, "resize")) {
        Win *w = pick(a);
        if (!w) { err(o, "no such window"); return; }
        if (cmd[0] == 'c') win_close(w);
        else if (cmd[0] == 'f') win_focus(w);
        else if (!scmp(cmd, "minimize")) { w->min = 1; }
        else if (!scmp(cmd, "maximize")) { win_focus(w); if (!w->max) { w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h; w->x = 0; w->y = top_h(); w->w = W; w->h = H - top_h() - bot_h(); w->max = 1; } }
        else if (!scmp(cmd, "move")) { w->x = argi(a, 1); w->y = argi(a, 2); if (w->y < top_h()) w->y = top_h(); }
        else { w->w = argi(a, 1); w->h = argi(a, 2); if (w->w < 280) w->w = 280; if (w->h < 180) w->h = 180; }
        ok_str(o, "done");
        return;
    }
    if (!scmp(cmd, "type")) {
        agent_input = 1;
        for (const char *s = a; *s; s++) {
            if (s[0] == '\\' && s[1] == 'n') { ui_key('\n'); s++; continue; }
            ui_key((u8)*s);
        }
        agent_input = 0;
        ok_str(o, "typed");
        return;
    }
    if (!scmp(cmd, "key")) {
        int k = keyname(a);
        if (k < 0) { err(o, "unknown key"); return; }
        agent_input = 1;
        ui_key(k);
        agent_input = 0;
        ok_str(o, "pressed");
        return;
    }
    if (!scmp(cmd, "click")) { click_at(argi(a, 0), argi(a, 1)); ok_str(o, "clicked"); return; }
    if (!scmp(cmd, "mouse")) { agent_input = 1; ui_move(argi(a, 0), argi(a, 1)); agent_input = 0; ok_str(o, "moved"); return; }
    if (!scmp(cmd, "drag")) {
        int x1 = argi(a, 0), y1 = argi(a, 1), x2 = argi(a, 2), y2 = argi(a, 3);
        agent_input = 1;
        ui_move(x1, y1);
        ui_button(1);
        for (int s = 1; s <= 12; s++) ui_move(x1 + (x2 - x1) * s / 12, y1 + (y2 - y1) * s / 12);
        ui_button(0);
        agent_input = 0;
        ok_str(o, "dragged");
        return;
    }
    if (!scmp(cmd, "exec")) {
        Sb t = {0};
        term_capture(a, &t);
        ok_str(o, t.b ? t.b : "");
        kfree(t.b);
        return;
    }
    if (!scmp(cmd, "launcher")) {
        launcher_set(!scmp(a, "close") ? 0 : !scmp(a, "open") ? 1 : !launcher_open);
        ok_str(o, launcher_open ? "open" : "closed");
        return;
    }
    if (!scmp(cmd, "setup")) {                                                /* setup skip: for tests and machines nobody sits at. It chooses nothing */
        if (!scmp(a, "skip")) { if (setup_on) setup_end(0); ok_str(o, "done"); } else if (!scmp(a, "start")) { setup_start(); ok_str(o, "started"); } else err(o, "setup skip|start");
        return;
    }
    if (!scmp(cmd, "style")) {
        for (int s = 0; s < style_count(); s++) if (sieq(a, style_names[s])) { set_style(s); ok_str(o, style_names[s]); return; }
        err(o, "styles: Tandem GNOME KDE Mac Windows");
        return;
    }
    if (!scmp(cmd, "wallpaper")) { set_wall(argi(a, 0)); ok_str(o, "set"); return; }
    if (!scmp(cmd, "say")) { clawd_say(a, 6); ok_str(o, "Clawd says it"); return; }
    if (!scmp(cmd, "pet")) { clawd_pet(); ok_str(o, "\x03"); return; }
    if (!scmp(cmd, "notify")) { toast("Agent", a); ok_str(o, "shown"); return; }
    if (disk_busy() && (!scmp(cmd, "reboot") || !scmp(cmd, "poweroff") || !scmp(cmd, "shutdown"))) { err(o, "Tandem is being installed; wait until it is finished"); return; }
    if (!scmp(cmd, "reboot")) { ok_str(o, "rebooting"); ser_puts(o->b); ser_puts("\n"); reboot(); }
    if (!scmp(cmd, "poweroff") || !scmp(cmd, "shutdown")) { ok_str(o, "powering off"); ser_puts(o->b); ser_puts("\n"); poweroff(); }
    err(o, "unknown command; send 'help'");
}
