/* Tandem OS - agents over the network. Tandem announces itself with multicast DNS (what Bonjour uses) as an
 * _mcp._tcp service, and answers the Model Context Protocol over plain HTTP, so MCP agents can find it and
 * connect with nothing installed. A new agent can do nothing until someone presses Allow with the real mouse.
 * Everything that arrives here comes from strangers: lengths are checked, text is cleaned, sizes are limited. */
#include "net.h"
#define PORT_MCP 4777
#define MGROUP 0xE00000FBu
#define NSES 8
#define NCON 8
#define MAXREQ 65536
u8 *png_encode(const u32 *px, int w, int h, u32 *len);

enum { S_NEW = 1, S_ASK, S_OK, S_NO };
typedef struct { int st; u32 ip; char id[33], name[40]; u64 used, asked; } Ses;
typedef struct { int used, sk, wait, head, need; u64 t0; Ses *s; char sid[33]; char *in; int n; char *out; int on, op; char rid[72]; int cmdat, cmdn, tool; } Con;
static Ses ses[NSES];
static Con con[NCON];
static int on = 1, lsk = -1, msk = -1, ask = -1, announce;
static u32 upip;
static u64 nexta, replyat, askt;
static struct { u32 ip; u64 until; } bad[8];                         /* addresses someone said no to */
static char host[24], inst[32];

/* ---------------------------------------------------------------- JSON, just enough. Values are slices of the request. */
typedef struct { const char *p; int n; } Jv;
static const char *ws(const char *p, const char *e) { while (p < e && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; return p; }
static const char *jstr(const char *p, const char *e) { for (p++; p < e && *p != '"'; p++) if (*p == '\\') p++; return p < e ? p + 1 : 0; }
static const char *jskip(const char *p, const char *e) {             /* past one value, or 0 */
    int d = 0;
    if (p >= e) return 0;
    if (*p == '"') return jstr(p, e);
    if (*p != '{' && *p != '[') { const char *s = p; while (p < e && *p != ',' && *p != '}' && *p != ']' && (u8)*p > 32) p++; return p > s ? p : 0; }
    while (p < e) {
        if (*p == '"') { if (!(p = jstr(p, e))) return 0; continue; }
        if (*p == '{' || *p == '[') d++;
        if ((*p == '}' || *p == ']') && !--d) return p + 1;
        p++;
    }
    return 0;
}
static Jv jget(Jv o, const char *key) {
    const char *p = o.p, *e = o.p + o.n; int kl = slen(key);
    Jv z = {0, 0};
    if (!p || o.n < 2 || *p != '{') return z;
    p = ws(p + 1, e);
    while (p < e && *p == '"') {
        const char *k = p + 1, *q = jstr(p, e);
        if (!q) return z;
        int m = q - 1 - k == kl && !sncmp(k, key, kl);
        p = ws(q, e);
        if (p >= e || *p != ':') return z;
        p = ws(p + 1, e);
        q = jskip(p, e);
        if (!q) return z;
        if (m) return (Jv){p, (int)(q - p)};
        p = ws(q, e);
        if (p < e && *p == ',') p = ws(p + 1, e);
    }
    return z;
}
static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static int jtext(Jv v, char *o, int max) {                           /* string value -> Tandem text (CP437); -1 if it isn't a string */
    int n = 0;
    o[0] = 0;
    if (!v.p || v.n < 2 || *v.p != '"') return -1;
    const char *p = v.p + 1, *e = v.p + v.n - 1;
    while (p < e && n < max - 1) {
        int c = (u8)*p++;
        if (c == '\\' && p < e) {
            c = *p++;
            if (c == 'n') c = '\n'; else if (c == 't') c = '\t'; else if (c == 'r' || c == 'b' || c == 'f') continue;
            else if (c == 'u') { if (e - p < 4) break; c = 0; for (int i = 0; i < 4; i++) { int h = hex(*p++); if (h < 0) return -1; c = c * 16 + h; } if (c >= 128) c = cp437(c); }
        } else if (c >= 0x80) { int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; c &= 0x3F >> k; while (k-- && p < e) c = c << 6 | (*p++ & 63); c = cp437(c); }
        if (c) o[n++] = (char)c;
    }
    o[n] = 0;
    return n;
}
static int jis(Jv v, const char *s) { int l = slen(s); return v.p && v.n == l + 2 && *v.p == '"' && !sncmp(v.p + 1, s, l); }

/* ---------------------------------------------------------------- who is allowed */
static int near_(u32 ip) { return ip >> 24 == 127 || (net.ip && (ip & net.mask) == (net.ip & net.mask)); }
static int isbad(u32 ip) { for (int i = 0; i < 8; i++) if (bad[i].ip == ip && bad[i].until > net_ms()) return 1; return 0; }
static Ses *sfind(const char *id, u32 ip) { if (slen(id) != 32) return 0; for (int i = 0; i < NSES; i++) { int d = 0; if (!ses[i].st || ses[i].ip != ip) continue; for (int k = 0; k < 32; k++) d |= ses[i].id[k] ^ id[k]; if (!d) return &ses[i]; } return 0; }
static Ses *snew(u32 ip) {
    Ses *b = 0; u64 now = net_ms();
    for (int i = 0; i < NSES; i++) {
        Ses *s = &ses[i];
        if (i == ask) continue;
        if (!s->st) { b = s; break; }
        if (s->st == S_OK && now - s->used < 8ull * 3600 * 1000) continue;
        if (!b || s->used < b->used) b = s;
    }
    if (!b) return 0;
    for (int i = 0; i < NCON; i++) if (con[i].s == b) con[i].s = 0;
    memset(b, 0, sizeof *b);
    u8 r[16];
    rand_bytes(r, 16);
    for (int i = 0; i < 16; i++) { b->id[i * 2] = "0123456789abcdef"[r[i] >> 4]; b->id[i * 2 + 1] = "0123456789abcdef"[r[i] & 15]; }
    b->st = S_NEW; b->ip = ip; b->used = now;
    return b;
}
static void question(Ses *s) { if (ask >= 0 || s->st != S_NEW) return; s->st = S_ASK; ask = (int)(s - ses); askt = net_ms(); redraw = 1; klog("agents: '%s' asks to connect", s->name); }
static void answer(int yes) {
    Ses *s = &ses[ask];
    char ip[16], b[80];
    s->st = yes ? S_OK : S_NO; s->used = net_ms();
    ask = -1; redraw = 1;
    if (!yes) { int k = 0; for (int i = 1; i < 8; i++) if (bad[i].until < bad[k].until) k = i; bad[k].ip = s->ip; bad[k].until = net_ms() + 600000; }
    fmt(b, sizeof b, "%s at %s", s->name, ip_str(s->ip, ip));
    toast(yes ? "Agent connected" : "Agent refused", b);
    klog("agents: %s %s", yes ? "allowed" : "refused", b);
}
/* the question itself, drawn over everything */
#define DW 440
#define DH 190
static void place(int *x, int *y) { *x = W / 2 - DW / 2; *y = H / 2 - DH / 2; }
void anet_draw(void) {
    int x, y; char ip[16], b[90];
    if (ask < 0) return;
    Ses *s = &ses[ask];
    place(&x, &y);
    int ready = net_ms() - askt > 1000;
    recta(0, 0, W, H, 0, 90);
    shadow(x, y, DW, DH, 14, 60);
    rrect(x, y, DW, DH, 14, 0xFFFFFF);
    draw_icon(app_find("agent"), x + 20, y + 20, 44);
    textb(x + 80, y + 22, "Let this agent control Tandem?", 0x2A2522);
    fmt(b, sizeof b, "\"%s\"", s->name);
    text(x + 80, y + 46, b, 0x3E63DD);
    fmt(b, sizeof b, "from %s on your network", ip_str(s->ip, ip));
    text(x + 80, y + 64, b, 0x6B6258);
    text(x + 20, y + 94, "It could see the screen, click, type and read", 0x5C544C);
    text(x + 20, y + 112, "everything here. Only allow an agent you started.", 0x5C544C);
    rrect(x + 20, y + 142, 195, 32, 8, 0xEDE7DF); textc(x + 117, y + 150, "Don't allow", ready ? 0x2A2522 : 0xA39A8F);
    rrect(x + 225, y + 142, 195, 32, 8, ready ? 0x3E63DD : 0xB9C4EA); textc(x + 322, y + 150, "Allow", 0xFFFFFF);
    if (!ready) redraw = 1;
}
int anet_click(int cx, int cy, int real) {                           /* 1: the click was for the question. Clicks made by agents never count. */
    int x, y;
    if (ask < 0) return 0;
    place(&x, &y);
    if (!real || net_ms() - askt <= 1000 || cy < y + 142 || cy >= y + 174) return 1;       /* the pause stops a click meant for something else */
    if (cx >= x + 20 && cx < x + 215) answer(0); else if (cx >= x + 225 && cx < x + 420) answer(1);
    return 1;
}

/* ---------------------------------------------------------------- answers */
static void reply(Con *c, const char *status, const char *extra, const char *type, const char *body, int n) {
    char h[400];
    int k = fmt(h, sizeof h, "HTTP/1.1 %s\r\nServer: Tandem\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n%sContent-Type: %s\r\nContent-Length: %d\r\n\r\n", status, extra, type, n);
    kfree(c->out);
    c->out = kmalloc((u32)(k + n + 1));
    c->on = c->op = 0;
    if (!c->out) { c->t0 = 0; return; }
    memcpy(c->out, h, (size_t)k);
    if (n) memcpy(c->out + k, body, (size_t)n);
    c->on = k + n; c->wait = 0; c->t0 = net_ms();
}
static void rpc(Con *c, const char *what, const char *body, const char *extra) { Sb o = {0}; sb_add(&o, "{\"jsonrpc\":\"2.0\",\"id\":"); sb_add(&o, c->rid); sb_add(&o, ",\""); sb_add(&o, what); sb_add(&o, "\":"); sb_add(&o, body); sb_add(&o, "}"); reply(c, "200 OK", extra, "application/json", o.b ? o.b : "", o.n); kfree(o.b); }
static void rpcerr(Con *c, int code, const char *m) { char b[200]; fmt(b, sizeof b, "{\"code\":%d,\"message\":\"%s\"}", code, m); rpc(c, "error", b, ""); }
static void tooltext(Con *c, const char *json, int bad_) { Sb o = {0}; sb_add(&o, "{\"content\":[{\"type\":\"text\",\"text\":"); sb_add(&o, json); sb_add(&o, bad_ ? "}],\"isError\":true}" : "}]}"); if (o.b) rpc(c, "result", o.b, ""); kfree(o.b); }
static const char *const TOOLS =
    "{\"tools\":["
    "{\"name\":\"tandem_state\",\"description\":\"The desktop now: open windows with ids and positions, style, screen size, mouse, Clawd's mood.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}},\"annotations\":{\"readOnlyHint\":true}},"
    "{\"name\":\"tandem_screenshot\",\"description\":\"A PNG picture of the screen. Coordinates in it are the ones click, mouse and drag use.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}},\"annotations\":{\"readOnlyHint\":true}},"
    "{\"name\":\"tandem_shell\",\"description\":\"Run a Tandem shell command and get its output, for up to 15 seconds. Try: help, ps, ls /Programs, cat, ping -c 2 example.com, fetch https://example.com, run hello.exe.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\"}},\"required\":[\"command\"]}},"
    "{\"name\":\"tandem_command\",\"description\":\"Drive the desktop with one command: apps, windows, open <app> [file or address], read <window id|focused|app> (its text), close|focus|minimize|maximize <window>, move <window> <x> <y>, resize <window> <w> <h>, type <text>, key <enter|esc|tab|up|ctrl+c...>, click <x> <y>, mouse <x> <y>, drag <x1> <y1> <x2> <y2>, launcher open|close, style <Tandem|GNOME|KDE|Mac|Windows>, wallpaper <0-4>, say <text> (Clawd says it), pet, notify <text>.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\"}},\"required\":[\"command\"]}}"
    "]}";
static void shot(Con *c) {
    static const char B[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    u32 n; u8 *p = png_encode(bb, W, H, &n);
    if (!p) { tooltext(c, "\"not enough memory for a picture\"", 1); return; }
    char *s = kmalloc(n / 3 * 4 + 160);
    if (!s) { kfree(p); tooltext(c, "\"not enough memory for a picture\"", 1); return; }
    int k = fmt(s, 80, "{\"content\":[{\"type\":\"image\",\"mimeType\":\"image/png\",\"data\":\"");
    for (u32 i = 0; i < n; i += 3) {
        u32 v = (u32)p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        s[k++] = B[v >> 18]; s[k++] = B[v >> 12 & 63]; s[k++] = i + 1 < n ? B[v >> 6 & 63] : '='; s[k++] = i + 2 < n ? B[v & 63] : '=';
    }
    s[k] = 0;
    kfree(p);
    Sb o = {0};
    sb_addn(&o, s, k); sb_add(&o, "\"}]}");
    kfree(s);
    if (o.b) rpc(c, "result", o.b, "");
    kfree(o.b);
}
static void run(Con *c) {                                            /* an allowed agent's tool call */
    static char cmd[4096];
    int k = 0;
    c->s->used = net_ms();
    agent_cmds++; agent_last = ticks;
    if (c->tool == 2) { agent_note('>', "screenshot", c->s->name); shot(c); return; }
    if (port_lookup("com.tandem.WindowServer") < 0) { tooltext(c, "\"WindowServer is restarting, try again in a second\"", 1); return; }
    if (c->tool == 1) scpy(cmd, "state", sizeof cmd);
    else {
        if (c->tool == 3) { scpy(cmd, "exec ", sizeof cmd); k = 5; }
        if (jtext((Jv){c->in + c->cmdat, c->cmdn}, cmd + k, (int)sizeof cmd - k) < 1) { tooltext(c, "\"this tool needs a command\"", 1); return; }
    }
    agent_note('>', cmd, c->s->name);
    Sb o = {0};
    agent_exec(cmd, &o);
    Jv all = {o.b, o.n}, r = jget(all, "result"), ok = jget(all, "ok");
    int fine = ok.p && *ok.p == 't';
    if (!fine) r = jget(all, "error");
    Sb t = {0};
    if (!r.p) sb_add(&t, "\"\""); else if (*r.p == '"') sb_addn(&t, r.p, r.n); else { Sb z = {0}; sb_addn(&z, r.p, r.n); sb_json(&t, z.b ? z.b : ""); kfree(z.b); }
    tooltext(c, t.b ? t.b : "\"\"", !fine);
    kfree(t.b); kfree(o.b);
}

/* ---------------------------------------------------------------- requests */
static int header(Con *c, const char *name, char *o, int max) {      /* value of an HTTP header, or 0 */
    int l = slen(name);
    for (int i = 0; i + 2 < c->head; i++) {
        if (c->in[i] != '\n') continue;
        int k = 0, n = 0;
        while (k < l && i + 1 + k < c->head && lower(c->in[i + 1 + k]) == name[k]) k++;
        if (k < l || c->in[i + 1 + k] != ':') continue;
        i += k + 2;
        while (c->in[i] == ' ') i++;
        while (i < c->head && c->in[i] != '\r' && c->in[i] != '\n' && n < max - 1) o[n++] = c->in[i++];
        o[n] = 0;
        return 1;
    }
    o[0] = 0;
    return 0;
}
static void about(Con *c) { char b[600]; int n = fmt(b, sizeof b, "This is Tandem OS (%s).\n\nAgents can control it over the Model Context Protocol at /mcp. For Claude Code:\n\n  claude mcp add --transport http tandem http://%s.local:%d/mcp\n\nThe first time an agent does something, Tandem's screen asks whether to allow it.\n", inst, host, PORT_MCP); reply(c, "200 OK", "", "text/plain; charset=utf-8", b, n); }
static void request(Con *c) {
    char v[80], x[80]; u32 ip; int port;
    so_name(c->sk, 1, &ip, &port);
    if (header(c, "origin", v, sizeof v)) { reply(c, "403 Forbidden", "", "text/plain", "Web pages can't control Tandem.\n", 32); return; }
    int post = starts(c->in, "POST "), get = starts(c->in, "GET ");
    if (get && starts(c->in + 4, "/ ")) { about(c); return; }
    const char *path = c->in; while (*path && *path != ' ') path++;
    if (!starts(path, " /mcp ")) { reply(c, "404 Not Found", "", "text/plain", "Try /mcp\n", 9); return; }
    header(c, "mcp-session-id", c->sid, sizeof c->sid);
    c->s = sfind(c->sid, ip);
    if (starts(c->in, "DELETE ")) { if (c->s) { if (ask == (int)(c->s - ses)) ask = -1; c->s->st = 0; redraw = 1; } reply(c, "204 No Content", "", "text/plain", "", 0); return; }
    if (!post) { reply(c, "405 Method Not Allowed", "Allow: POST, DELETE\r\n", "text/plain", "", 0); return; }
    Jv m = {ws(c->in + c->head, c->in + c->n), 0};
    m.n = (int)(c->in + c->n - m.p);
    Jv id = jget(m, "id"), me = jget(m, "method"), pa = jget(m, "params");
    if (!me.p) { if (jget(m, "result").p || jget(m, "error").p) reply(c, "202 Accepted", "", "text/plain", "", 0); else reply(c, "400 Bad Request", "", "text/plain", "Expected one JSON-RPC message\n", 30); return; }
    if (!id.p) { reply(c, "202 Accepted", "", "text/plain", "", 0); return; }                  /* a notification */
    if (id.n >= (int)sizeof c->rid || !(*id.p == '"' || *id.p == '-' || (*id.p >= '0' && *id.p <= '9'))) { reply(c, "400 Bad Request", "", "text/plain", "Bad id\n", 7); return; }
    memcpy(c->rid, id.p, (size_t)id.n); c->rid[id.n] = 0;
    if (jis(me, "initialize")) {
        Jv ci = jget(pa, "clientInfo"); char pv[24], b[500];
        Ses *s = snew(ip);
        if (!s) { reply(c, "503 Service Unavailable", "", "text/plain", "Too many agents are connected\n", 30); return; }
        if (jtext(jget(ci, "title"), s->name, sizeof s->name) < 1 && jtext(jget(ci, "name"), s->name, sizeof s->name) < 1) scpy(s->name, "unnamed agent", sizeof s->name);
        for (char *q = s->name; *q; q++) if ((u8)*q < 32 || (u8)*q > 126 || *q == '"') *q = ' ';
        jtext(jget(pa, "protocolVersion"), pv, sizeof pv);
        if (scmp(pv, "2025-11-25") && scmp(pv, "2025-06-18") && scmp(pv, "2025-03-26")) scpy(pv, "2025-06-18", sizeof pv);
        fmt(x, sizeof x, "Mcp-Session-Id: %s\r\n", s->id);
        fmt(b, sizeof b, "{\"protocolVersion\":\"%s\",\"capabilities\":{\"tools\":{}},\"serverInfo\":{\"name\":\"tandem-os\",\"title\":\"%s\",\"version\":\"" TANDEM_VERSION "\"},\"instructions\":\"This controls a computer running Tandem OS. The first tool call waits until the person at that computer presses Allow. Take a screenshot to see the desktop.\"}", pv, inst);
        rpc(c, "result", b, x);
        return;
    }
    if (jis(me, "ping")) { rpc(c, "result", "{}", ""); return; }
    if (!c->s) { reply(c, "404 Not Found", "", "text/plain", "Unknown session; send initialize\n", 33); return; }
    c->s->used = net_ms();
    if (jis(me, "tools/list")) { rpc(c, "result", TOOLS, ""); return; }
    if (!jis(me, "tools/call")) { rpcerr(c, -32601, "method not found"); return; }
    Jv nm = jget(pa, "name"), cmd = jget(jget(pa, "arguments"), "command");
    c->tool = jis(nm, "tandem_state") ? 1 : jis(nm, "tandem_screenshot") ? 2 : jis(nm, "tandem_shell") ? 3 : jis(nm, "tandem_command") ? 4 : 0;
    if (!c->tool) { rpcerr(c, -32602, "no such tool"); return; }
    c->cmdat = cmd.p ? (int)(cmd.p - c->in) : 0; c->cmdn = cmd.n;
    c->wait = 1; c->t0 = net_ms();
}
static void waiting(Con *c) {                                        /* a tool call that may need the person's answer first */
    if (!c->s || !c->s->st) { tooltext(c, "\"This connection was ended on Tandem's side.\"", 1); return; }
    if (c->s->st == S_OK) { run(c); return; }
    if (c->s->st == S_NO || isbad(c->s->ip)) { tooltext(c, "\"The person at Tandem didn't allow this agent.\"", 1); return; }
    question(c->s);
    if (net_ms() - c->t0 > 45000) tooltext(c, "\"Waiting for permission. Ask the person at the Tandem computer to press Allow on its screen, then try again.\"", 1);
}
static void drop(Con *c) { so_close(c->sk); kfree(c->in); kfree(c->out); memset(c, 0, sizeof *c); }
static void serve(Con *c) {
    if (c->out) {
        while (c->op < c->on) { int k = so_send(c->sk, c->out + c->op, c->on - c->op); if (k == -11) break; if (k <= 0) { drop(c); return; } c->op += k; c->t0 = net_ms(); }
        if (c->op == c->on || net_ms() - c->t0 > 20000) drop(c);
        return;
    }
    if (c->wait) { if (so_state(c->sk) < 0) { drop(c); return; } waiting(c); return; }
    while (c->n < MAXREQ) {
        int k = so_recv(c->sk, c->in + c->n, MAXREQ - c->n, 0, 0, 0);
        if (k == -11) break;
        if (k <= 0) { drop(c); return; }
        c->n += k; c->in[c->n] = 0;
    }
    if (!c->head) for (int i = 3; i < c->n; i++) if (c->in[i] == '\n' && c->in[i - 1] == '\r' && c->in[i - 2] == '\n') {
        char v[24];
        c->head = i + 1;
        if (header(c, "transfer-encoding", v, sizeof v)) { reply(c, "411 Length Required", "", "text/plain", "", 0); return; }
        header(c, "content-length", v, sizeof v);
        c->need = slen(v) > 6 ? MAXREQ : katoi(v);
        if (c->need < 0 || c->head + c->need > MAXREQ - 1) { reply(c, "413 Content Too Large", "", "text/plain", "", 0); return; }
        break;
    }
    if (c->head && c->n >= c->head + c->need) { c->n = c->head + c->need; c->in[c->n] = 0; request(c); return; }
    if (c->n >= MAXREQ || net_ms() - c->t0 > 10000) drop(c);
}

/* ---------------------------------------------------------------- the broadcast: multicast DNS */
static void w16(u8 *b, int *n, u32 v) { b[(*n)++] = (u8)(v >> 8); b[(*n)++] = (u8)v; }
static void wname(u8 *b, int *n, const char *first, const char *rest) {      /* first: one label that may hold spaces */
    if (first) { int l = slen(first); b[(*n)++] = (u8)l; memcpy(b + *n, first, (size_t)l); *n += l; }
    while (*rest) { int l = 0; while (rest[l] && rest[l] != '.') l++; b[(*n)++] = (u8)l; memcpy(b + *n, rest, (size_t)l); *n += l; rest += l; if (*rest) rest++; }
    b[(*n)++] = 0;
}
static int rr(u8 *b, int *n, int type, u32 cls, u32 ttl) { w16(b, n, (u32)type); w16(b, n, cls); w16(b, n, ttl >> 16); w16(b, n, ttl & 65535); *n += 2; return *n; }
static void fin(u8 *b, int n, int at) { b[at - 2] = (u8)((n - at) >> 8); b[at - 1] = (u8)(n - at); }
static int records(u8 *b, int n, u32 ttl, u32 own) {
    int at; char h[32];
    fmt(h, sizeof h, "%s.local", host);
    wname(b, &n, 0, "_services._dns-sd._udp.local"); at = rr(b, &n, 12, 1, ttl); wname(b, &n, 0, "_mcp._tcp.local"); fin(b, n, at);
    wname(b, &n, 0, "_mcp._tcp.local"); at = rr(b, &n, 12, 1, ttl); wname(b, &n, inst, "_mcp._tcp.local"); fin(b, n, at);
    wname(b, &n, inst, "_mcp._tcp.local"); at = rr(b, &n, 33, own, ttl); w16(b, &n, 0); w16(b, &n, 0); w16(b, &n, PORT_MCP); wname(b, &n, 0, h); fin(b, n, at);
    wname(b, &n, inst, "_mcp._tcp.local"); at = rr(b, &n, 16, own, ttl);
    static const char *const kv[] = {"path=/mcp", "os=Tandem", "transport=http", "auth=ask-on-screen"};
    for (int i = 0; i < 4; i++) { int l = slen(kv[i]); b[n++] = (u8)l; memcpy(b + n, kv[i], (size_t)l); n += l; }
    fin(b, n, at);
    wname(b, &n, 0, h); at = rr(b, &n, 1, own, ttl); w16(b, &n, net.ip >> 16); w16(b, &n, net.ip & 65535); fin(b, n, at);
    return n;
}
static int hidden(void) { return net.ip == 0x0A00020F && net.gw == 0x0A000202; }      /* QEMU's private network: nobody outside can reach this address, so don't advertise it */
static void shout(u32 ttl) { u8 b[700]; if (hidden()) return; memset(b, 0, 12); b[2] = 0x84; b[7] = 5; so_sendto(msk, b, records(b, 12, ttl, 0x8001), MGROUP, 5353); }
static int rname(const u8 *m, int n, int i, char *o, int max) {      /* read a name; returns the offset after it, or -1 */
    int end = -1, k = 0, hops = 0;
    while (i < n && m[i]) {
        int l = m[i];
        if (l >= 0xC0) { if (i + 1 >= n || ++hops > 8) return -1; if (end < 0) end = i + 2; i = (l & 63) << 8 | m[i + 1]; continue; }
        if (l > 63 || i + 1 + l > n || k + l + 2 > max) return -1;
        if (k) o[k++] = '.';
        for (int j = 0; j < l; j++) o[k++] = (char)m[i + 1 + j];
        i += 1 + l;
    }
    if (i >= n) return -1;
    o[k] = 0;
    return end < 0 ? i + 1 : end;
}
static void asked(const u8 *m, int n, u32 ip, int port) {
    char q[260], full[80], h[32];
    if (n < 12 || (m[2] & 0x80) || !near_(ip)) return;
    int i = 12, hit = 0, first = 0;
    fmt(full, sizeof full, "%s._mcp._tcp.local", inst); fmt(h, sizeof h, "%s.local", host);
    for (int k = m[4] << 8 | m[5]; k > 0 && i > 0 && i < n; k--) {
        i = rname(m, n, i, q, sizeof q);
        if (i < 0 || i + 4 > n) return;
        i += 4;
        if (!first) first = i;
        hit |= sieq(q, "_mcp._tcp.local") || sieq(q, "_services._dns-sd._udp.local") || sieq(q, full) || sieq(q, h);
    }
    if (!hit) return;
    if (port == 5353) { if (!replyat) replyat = net_ms() + 30; return; }
    if (first > 300) return;                                         /* a simple asker: answer just them, repeating their question */
    u8 b[1000];
    memcpy(b, m, (size_t)first);
    b[2] = 0x84; b[3] = 0; b[4] = 0; b[5] = 1; b[6] = 0; b[7] = 5; b[8] = b[9] = b[10] = b[11] = 0;
    so_sendto(msk, b, records(b, first, 10, 1), ip, port);
}

/* ---------------------------------------------------------------- the pump, and what the rest of Tandem sees */
static void stop(void) {
    if (msk >= 0) { if (net.up) shout(0); so_close(msk); msk = -1; }     /* time to live 0 means goodbye */
    if (lsk >= 0) { so_close(lsk); lsk = -1; }
    for (int i = 0; i < NCON; i++) if (con[i].used) drop(&con[i]);
    memset(ses, 0, sizeof ses); memset(bad, 0, sizeof bad);
    ask = -1; upip = 0; redraw = 1;
}
void anet_tick(void) {
    static u8 m[1500];
    if (!on || !net.up) { if (lsk >= 0 || msk >= 0) stop(); return; }
    if (upip != net.ip) {
        stop();
        fmt(host, sizeof host, "tandem-%02x%02x", net.mac[4], net.mac[5]);
        fmt(inst, sizeof inst, "Tandem OS %02x%02x", net.mac[4], net.mac[5]);
        lsk = so_new(SO_TCP); msk = so_new(SO_UDP); upip = net.ip;
        if (lsk < 0 || msk < 0 || so_bind(lsk, 0, PORT_MCP) || so_listen(lsk, 8) || so_bind(msk, 0, 5353)) { klog("agents: could not open the network port"); on = 0; stop(); return; }
        announce = 3; nexta = net_ms();
        klog("agents: broadcasting as '%s', http://%s.local:%d/mcp", inst, host, PORT_MCP);
    }
    u64 t = net_ms();
    if (announce && t >= nexta) { shout(120); announce--; nexta = t + 1000; replyat = 0; }
    if (replyat && t >= replyat) { shout(120); replyat = 0; }
    int n, port; u32 ip;
    for (int k = 0; k < 16 && (n = so_recv(msk, m, sizeof m, 0, &ip, &port)) != -11; k++) if (n > 0) asked(m, n, ip, port);
    for (int s; (s = so_accept(lsk)) >= 0;) {
        int k = 0;
        so_name(s, 1, &ip, &port);
        while (k < NCON && con[k].used) k++;
        if (k == NCON || !near_(ip) || !(con[k].in = kmalloc(MAXREQ + 1))) { so_close(s); continue; }
        con[k].used = 1; con[k].sk = s; con[k].t0 = t;
    }
    for (int i = 0; i < NCON; i++) if (con[i].used) serve(&con[i]);
    if (ask >= 0 && t - askt > 120000) { ses[ask].st = S_NEW; ask = -1; redraw = 1; }
}
int anet_state(char *url, int n) { if (n) url[0] = 0; if (!net.card) return -1; if (!on) return 0; if (!upip) return 2; if (hidden()) { fmt(url, n, "http://127.0.0.1:%d/mcp", PORT_MCP); return 3; } fmt(url, n, "http://%s.local:%d/mcp", host, PORT_MCP); return 1; }
void anet_set(int v) { if (on && !v) stop(); on = v; redraw = 1; }
int anet_peer(int i, char *b, int n) { char ip[16]; if (i < 0 || i >= NSES || ses[i].st != S_OK) return 0; fmt(b, n, "%s  (%s)", ses[i].name, ip_str(ses[i].ip, ip)); return 1; }
void anet_drop(int i) { if (i >= 0 && i < NSES) { for (int k = 0; k < NCON; k++) if (con[k].s == &ses[i]) con[k].s = 0; ses[i].st = 0; redraw = 1; } }
