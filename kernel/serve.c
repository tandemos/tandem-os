/* Tandem OS - Tandem as a server: a small web server for one folder, /health and /metrics, a quiet screen instead of the desktop, and commands at startup.
 * Settings: the serve command, /Users/clawd/server.txt, \TANDEM\SERVER.TXT on the drive, or from outside a virtual machine or container (SMBIOS strings
 * "tandem:key=value"). Only a person, or whoever starts the machine, can switch it on: it shows files to the network. */
#include "net.h"
#define NCON 24
typedef struct { int s, n, sent, hdr; u32 t0; char in[2048]; char *out; int len; } Con;
static Con con[NCON]; static int lsk = -1, port, headless, awake, booted; static char folder[128] = "/Users/clawd/Sites", trouble_[80]; static u32 lastreq; static u32 hits, bad, since; static u64 bytes;
static char runs[8][128]; static int nruns, at_, runat, site;

static const char *mime(const char *n) { static const char *const t[][2] = {{".html", "text/html; charset=utf-8"}, {".htm", "text/html; charset=utf-8"}, {".css", "text/css"}, {".js", "text/javascript"}, {".json", "application/json"}, {".txt", "text/plain; charset=utf-8"}, {".md", "text/plain; charset=utf-8"}, {".png", "image/png"}, {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"}, {".gif", "image/gif"}, {".svg", "image/svg+xml"}, {".ico", "image/x-icon"}, {".webp", "image/webp"}, {".wasm", "application/wasm"}, {".pdf", "application/pdf"}, {".xml", "text/xml"}, {".mp4", "video/mp4"}, {".woff2", "font/woff2"}}; int l = slen(n); for (int i = 0; i < 19; i++) { int k = slen(t[i][0]); if (l > k && sieq(n + l - k, t[i][0])) return t[i][1]; } return "application/octet-stream"; }
static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int lookup(const char *u, char *name, int nn) {                        /* the file or folder a page means, only ever inside the folder; -1 none */
    int d = fs_resolve(folder, 0); if (d < 0 || !fs[d].dir) return -1; name[0] = 0;
    while (*u && *u != '?' && *u != '#') { while (*u == '/') u++; char p[64]; int n = 0; while (*u && *u != '/' && *u != '?' && *u != '#') { int c = (u8)*u++; if (c == '%') { int a = hexv(u[0]), b = a < 0 ? -1 : hexv(u[1]); if (b < 0) return -1; c = a << 4 | b; u += 2; } if (c < 32 || c == '/' || c == '\\' || n >= 63) return -1; p[n++] = (char)c; } p[n] = 0; if (!n) break; if (p[0] == '.' || !fs[d].dir) return -1; if ((d = fs_child(d, p)) < 0) return -1; }
    scpy(name, fs[d].name, nn); return d;
}
static void esc(Sb *o, const char *s) { char b[2] = {0, 0}; for (; *s; s++) { if (*s == '<') sb_add(o, "&lt;"); else if (*s == '&') sb_add(o, "&amp;"); else if (*s == '"') sb_add(o, "&quot;"); else { b[0] = *s; sb_add(o, b); } } }
static void answer(Con *c, int code, const char *type, const void *d, int n, int head, const char *more) {
    static const struct { int c; const char *t; } w[] = {{200, "OK"}, {301, "Moved Permanently"}, {400, "Bad Request"}, {404, "Not Found"}, {405, "Method Not Allowed"}, {431, "Request Header Fields Too Large"}, {503, "Service Unavailable"}}; const char *t = ""; for (int i = 0; i < 7; i++) if (w[i].c == code) t = w[i].t;
    char h[420]; int l = fmt(h, sizeof h, "HTTP/1.1 %d %s\r\nServer: Tandem\r\nContent-Type: %s\r\nContent-Length: %d\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n%s\r\n", code, t, type, n, more ? more : ""); if (head) n = 0; c->out = kmalloc((u32)(l + n + 1)); if (!c->out) { c->hdr = 2; return; } memcpy(c->out, h, (size_t)l); if (n) memcpy(c->out + l, d, (size_t)n); c->len = l + n; c->sent = 0; hits++; lastreq = ticks ? ticks : 1; if (code >= 400) bad++;
}
static void says(Con *c, int code, const char *s, int head) { char b[160]; int n = fmt(b, sizeof b, "%s\n", s); answer(c, code, "text/plain; charset=utf-8", b, n, head, code == 405 ? "Allow: GET, HEAD\r\n" : 0); }
static void request(Con *c) {
    char *e = (char *)sstr(c->in, "\r\n"), *u = c->in; int head = starts(c->in, "HEAD "); *e = 0; if (!head && !starts(c->in, "GET ")) { int m = 0; for (char *q = c->in; *q >= 'A' && *q <= 'Z'; q++) m++; says(c, m > 2 && c->in[m] == ' ' ? 405 : 400, m > 2 ? "This server only gives, it doesn't take." : "What?", 0); return; }
    u += head ? 5 : 4; char *q = u; while (*q && *q != ' ') q++; if (!starts(q, " HTTP/1.") || *u != '/') { says(c, 400, "That isn't a request a web server understands.", 0); return; } *q = 0; char b[800], nm[64]; u32 up = ticks / 100;
    if (!scmp(u, "/health")) { int n = fmt(b, sizeof b, "{\"status\":\"ok\",\"os\":\"Tandem OS\",\"version\":\"" TANDEM_VERSION "\",\"uptime\":%u}\n", up); answer(c, 200, "application/json", b, n, head, "Cache-Control: no-store\r\n"); return; }
    if (!scmp(u, "/metrics")) { int n = fmt(b, sizeof b, "# TYPE tandem_uptime_seconds counter\ntandem_uptime_seconds %u\n# TYPE tandem_http_requests_total counter\ntandem_http_requests_total %u\n# TYPE tandem_http_errors_total counter\ntandem_http_errors_total %u\n# TYPE tandem_http_sent_bytes_total counter\ntandem_http_sent_bytes_total %u\n# TYPE tandem_memory_used_bytes gauge\ntandem_memory_used_bytes %u\n# TYPE tandem_processes gauge\ntandem_processes %d\n", up, hits, bad, (u32)bytes, heap_used(), proc_count()); answer(c, 200, "text/plain; version=0.0.4", b, n, head, 0); return; }
    int f = lookup(u, nm, sizeof nm); if (f < 0) { says(c, 404, "There is nothing here.", head); return; }
    if (fs[f].dir) {
        int l = slen(u); char *a = (char *)sstr(u, "?"); if (a) l = (int)(a - u); if (l && u[l - 1] != '/') { if (l > 500) { says(c, 404, "There is nothing here.", head); return; } u[l] = 0; if (u[1] == '/' || u[1] == '\\') { says(c, 404, "There is nothing here.", head); return; } fmt(b, sizeof b, "Location: %s/\r\n", u); answer(c, 301, "text/plain", "", 0, head, b); return; }
        int i = fs_child(f, "index.html"); if (i > 0 && !fs[i].dir) f = i;
        else { Sb o = {0}; sb_add(&o, "<!doctype html><meta charset=utf-8><meta name=viewport content=\"width=device-width\"><title>"); esc(&o, nm); sb_add(&o, "</title><style>body{font:16px system-ui;max-width:40em;margin:3em auto;padding:0 1em;color:#2a2522;background:#fbf9f6}a{color:#b5532f;text-decoration:none;display:block;padding:.4em 0;border-bottom:1px solid #e6e1da}</style><h1>"); esc(&o, nm); sb_add(&o, "</h1>");
            for (int k = 1; k < MAXF; k++) if (fs[k].used && fs[k].parent == f && fs[k].name[0] != '.') { sb_add(&o, "<a href=\""); for (const u8 *s = (const u8 *)fs[k].name; *s; s++) { char x[4]; if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '.' || *s == '-' || *s == '_') fmt(x, 4, "%c", *s); else fmt(x, 4, "%%%02X", *s); sb_add(&o, x); } sb_add(&o, fs[k].dir ? "/\">" : "\">"); esc(&o, fs[k].name); sb_add(&o, fs[k].dir ? "/</a>" : "</a>"); }
            if (o.b) answer(c, 200, "text/html; charset=utf-8", o.b, o.n, head, 0); else c->hdr = 2; kfree(o.b); return; }
    }
    answer(c, 200, mime(fs[f].name), fs[f].data ? fs[f].data : "", fs[f].data ? fs[f].len : 0, head, 0);
}
static void drop(Con *c) { if (c->s >= 0) so_close(c->s); kfree(c->out); memset(c, 0, sizeof *c); c->s = -1; }
static const char *start(int p) {
    if (lsk >= 0) { so_close(lsk); lsk = -1; for (int i = 0; i < NCON; i++) drop(&con[i]); } if (p < 1 || p > 65535 || p == 4777) return "That port can't be used."; int d = fs_resolve(folder, 0);
    if (d < 0 && !scmp(folder, "/Users/clawd/Sites")) { d = fs_new(fs_resolve("/Users/clawd", 0), "Sites", 1, 0); if (d > 0) fs_new(d, "index.html", 0, "<!doctype html><meta charset=utf-8><title>Tandem</title><style>body{font:18px system-ui;background:#1b1424;color:#f4efe8;display:grid;place-content:center;min-height:100vh;margin:0;text-align:center}b{color:#d97757}</style><h1>It works!</h1><p>This page comes from <b>Tandem OS</b>.<br>Change it in <b>/Users/clawd/Sites/index.html</b>.</p>\n"); }
    if (d < 0 || !fs[d].dir) return "There is no such folder."; char q[128]; fs_path(d, q, sizeof q); if (!d || starts(q, "/Accounts") || starts(q, "/System")) return "That folder isn't for showing to others."; scpy(folder, q, sizeof folder);
    if (!booted) for (int i = 0; i < NCON; i++) con[i].s = -1; booted = 1; lsk = so_new(SO_TCP); if (lsk < 0 || so_bind(lsk, 0, p) || so_listen(lsk, 16)) { if (lsk >= 0) so_close(lsk); lsk = -1; return "That port is in use."; } port = p; since = ticks; klog("serve: %s on port %d", folder, port); return 0;
}
static void line_(const char *k, const char *v) {
    if (!scmp(k, "serve") || !scmp(k, "port")) { int p = katoi(v); port = p > 1 ? p : 8080; } else if (!scmp(k, "folder")) scpy(folder, v, sizeof folder); else if (!scmp(k, "headless")) headless = v[0] == 'y' || v[0] == '1'; else if (!scmp(k, "run") && nruns < 8) scpy(runs[nruns++], v, sizeof runs[0]); else if (!scmp(k, "site")) site = v[0] == 'y' || v[0] == '1'; else if (!scmp(k, "hostname")) klog("serve: this is %s", v);
}
static void config(const char *s, int n) { char l[200]; int k = 0; for (int i = 0; i <= n; i++) { if (i == n || s[i] == '\n' || s[i] == '\r') { l[k] = 0; k = 0; if (l[0] == '#' || !l[0]) continue; char *e = (char *)sstr(l, "="); if (!e) continue; *e = 0; line_(l, e + 1); } else if (k < 199) l[k++] = s[i]; } }
static void outside(const char *s) { if (!starts(s, "tandem:")) return; config(s + 7, slen(s + 7)); }
void serve_boot(void) {
    u32 n = 0; u8 *d = drive_file("\\TANDEM\\SERVER.TXT", &n, 65536); if (d) config((char *)d, (int)n); kfree(d); int f = fs_resolve("/Users/clawd/server.txt", 0); if (f > 0 && fs[f].data) config(fs[f].data, fs[f].len); plat_oem(outside);
    if (port) { if (site) { int n_ = plat_site("/Users/clawd/Sites"); klog("serve: %d files from the drive next to Tandem", n_); } const char *e = start(port); if (e) { scpy(trouble_, e, sizeof trouble_); klog("serve: %s", e); } } if (headless || nruns) { me.done = 1; } runat = 200;
}
void serve_tick(void) {
    if (at_ < nruns && ticks > (u32)runat) { Sb o = {0}; term_capture(runs[at_], &o); klog("serve: ran \"%s\"", runs[at_]); if (o.b) klog("%s", o.b); kfree(o.b); at_++; runat = (int)ticks + 20; }
    if (lsk < 0) return;
    for (int s; (s = so_accept(lsk)) >= 0;) { int i = 0; while (i < NCON && con[i].s >= 0) i++; if (i == NCON) { so_close(s); break; } memset(&con[i], 0, sizeof con[i]); con[i].s = s; con[i].t0 = ticks; }
    for (int i = 0; i < NCON; i++) {
        Con *c = &con[i]; if (c->s < 0) continue; if (ticks - c->t0 > (c->out ? 6000u : 1000u) || c->hdr == 2) { drop(c); continue; }
        if (!c->out) { int r = so_recv(c->s, c->in + c->n, (int)sizeof c->in - 1 - c->n, 0, 0, 0); if (r == -11) continue; if (r <= 0) { drop(c); continue; } for (int k = 0; k < r; k++) if (!c->in[c->n + k]) c->in[c->n + k] = ' '; c->n += r; c->in[c->n] = 0; if (sstr(c->in, "\r\n\r\n")) request(c); else if (c->n >= (int)sizeof c->in - 1) says(c, 431, "That is a very long question.", 0); }
        if (c->out && c->sent < c->len) { int r = so_send(c->s, c->out + c->sent, c->len - c->sent); if (r > 0) { c->sent += r; bytes += (u32)r; c->t0 = ticks; } else if (r != -11) drop(c); }
        else if (c->out && c->hdr != 1) { so_shut(c->s, 1); c->hdr = 1; c->t0 = ticks - 5700; } else if (c->hdr == 1) { char t[64]; int r = so_recv(c->s, t, sizeof t, 0, 0, 0); if (r == 0 || (r < 0 && r != -11)) drop(c); }
    }
}
int serve_busy(void) { if (lsk >= 0) for (int i = 0; i < NCON; i++) if (con[i].s >= 0 && con[i].hdr != 1 && ticks - con[i].t0 < 100) return 1; return lsk >= 0 && (net_active() || (lastreq && ticks - lastreq < 50)); }
void serve_cmd(int ac, char **av, int agent, void (*out)(const char *)) {
    char b[240], ip[16]; int on = net_online(ip) == 1;
    if (ac > 1 && !scmp(av[1], "help")) { out("serve [FOLDER] [PORT]   shows a folder to your network as a website (port 8080)\nserve stop\nserve status\nAlways: put serve=8080 in /Users/clawd/server.txt. Also there: folder=, headless=yes, run=COMMAND\n"); return; }
    if (ac < 2 && lsk >= 0) { ac = 2; av[1] = (char *)"status"; }
    if (ac > 1 && !scmp(av[1], "status")) { if (lsk < 0) out(trouble_[0] ? trouble_ : "No website is being served. Start one with: serve"), out("\n"); else { fmt(b, sizeof b, "Serving %s at http://%s:%d/ for %u min. %u requests, %u of them wrong.\n", folder, on ? ip : "(not online)", port, (ticks - since) / 6000, hits, bad); out(b); } return; }
    if (agent) { out("Only a person can decide what the network gets to see.\n"); return; }
    if (ac > 1 && !scmp(av[1], "stop")) { if (lsk >= 0) { so_close(lsk); lsk = -1; for (int i = 0; i < NCON; i++) drop(&con[i]); } out("Stopped.\n"); return; }
    int p = 8080; for (int i = 1; i < ac; i++) if (av[i][0] >= '0' && av[i][0] <= '9') p = katoi(av[i]); else scpy(folder, av[i], sizeof folder); const char *e = start(p); if (e) { out(e); out("\n"); return; }
    fmt(b, sizeof b, "Serving %s at http://%s:%d/\nEverybody on your network can read it. Stop with: serve stop\n", folder, on ? ip : "(waiting for the network)", port); out(b);
}
/* the server's screen: nothing to draw over and over, so the processor rests */
int serve_screen(void) { return headless && !awake; } void serve_wake(void) { awake = 1; redraw = 1; }
void serve_draw(void) {
    char b[200], ip[16]; int on = net_online(ip) == 1, y = H / 3; rect(0, 0, W, H, 0x0B0A0E); prop = 1; night = 0; draw_clawd(W / 2 - 240, y - 4, 5, 0, 0, 0); hero(W / 2 - 150, y - 8, "Tandem server", 0xEDE8F2); y += 72;
    if (lsk >= 0) fmt(b, sizeof b, "%s  at  http://%s:%d/", folder, on ? ip : "...", port); else scpy(b, trouble_[0] ? trouble_ : "No website is being served.", sizeof b); text(W / 2 - 148, y, b, 0xB9B2C2); y += 26;
    fmt(b, sizeof b, "Up %u h %u min.  %u requests.  Memory %u of %u MB.", ticks / 360000, ticks / 6000 % 60, hits, heap_used() >> 20, heap_total() >> 20); text(W / 2 - 148, y, b, 0x77717F); y += 26; text(W / 2 - 148, y, "Press any key for the desktop.", 0x4A4550); prop = 0;
}
