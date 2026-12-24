/* Tandem OS - Web: a small text browser. Pages come from /Programs/fetch (HTTP and HTTPS, running as a
 * helper program that stays open); this file turns the HTML into text, headings and links. */
#include "net.h"
#define HISTN 24
typedef struct { int x, y, off, len, link; u32 col; u8 sc, bold; } Bx;
typedef struct {
    char url[600], edit[600], title[80], status[160], hist[HISTN][600];
    int el, focus, sel, nh, hp, run, loading, need, scroll, doch, lw, find, js;      /* js: the answer to a click that a script handles */
    u32 t0;
    Sb in, txt, links;                                               /* links: NUL-separated addresses */
    int nlink;
    Bx *bx; int nbx, cbx;
} Web;
enum { C_BR = 1, C_P, C_H1, C_H2, C_H0, C_B, C_B0, C_A, C_A0, C_LI, C_HR, C_PRE, C_PRE0, C_DIM, C_DIM0 };   /* control bytes in txt; C_A is followed by a 2-byte link number */

/* ---------------------------------------------------------------- addresses */
static void urlenc(const char *s, char *o, int n) { int k = 0; for (; *s && k < n - 4; s++) { u8 c = (u8)*s; if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_') o[k++] = (char)c; else if (c == ' ') o[k++] = '+'; else k += fmt(o + k, 4, "%%%02x", c); } o[k] = 0; }
static int hexd(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static void typed(const char *s, char *o, int n) {                   /* what someone typed -> an address, or a search */
    while (*s == ' ') s++;
    if (starts(s, "http://") || starts(s, "https://")) { scpy(o, s, n); return; }
    int dot = 0, sp = 0; u32 ip;
    char h[100]; int k = 0;
    for (const char *p = s; *p; p++) { dot |= *p == '.' && p[1] && p[1] != ' '; sp |= *p == ' '; }
    for (; s[k] && s[k] != '/' && s[k] != ':' && k < 99; k++) h[k] = s[k];
    h[k] = 0;
    if (sp || (!dot && scmp(h, "localhost"))) { char e[500]; urlenc(s, e, sizeof e); fmt(o, n, "https://html.duckduckgo.com/html/?q=%s", e); }
    else fmt(o, n, "%s%s", ip_parse(h, &ip) || !scmp(h, "localhost") ? "http://" : "https://", s);
}
static void resolve(const char *base, const char *h, char *o, int n) {
    const char *u = sstr(h, "uddg=");
    if (u && sstr(h, "duckduckgo.com/l/")) { int k = 0; for (u += 5; *u && *u != '&' && k < n - 1; u++) { if (*u == '%' && hexd(u[1]) >= 0 && hexd(u[2]) >= 0) { o[k++] = (char)(hexd(u[1]) * 16 + hexd(u[2])); u += 2; } else o[k++] = *u; } o[k] = 0; return; }
    int i = 0;
    while ((h[i] >= 'a' && h[i] <= 'z') || (h[i] >= 'A' && h[i] <= 'Z')) i++;
    if (h[i] == ':') { scpy(o, h, n); return; }
    char b[600]; scpy(b, base, sizeof b);
    char *p = (char *)sstr(b, "://");
    p = p ? p + 3 : b;
    if (h[0] == '/' && h[1] == '/') { p[-2] = 0; fmt(o, n, "%s%s", b, h); return; }
    char *e = p;
    while (*e && *e != '/' && *e != '?' && *e != '#') e++;
    if (h[0] == '/') { *e = 0; fmt(o, n, "%s%s", b, h); return; }
    char *q = e;
    while (*q && *q != '?' && *q != '#') q++;
    if (h[0] == '?') { *q = 0; fmt(o, n, "%s%s", b, h); return; }
    if (h[0] == '#' || !h[0]) { scpy(o, base, n); return; }
    *q = 0;
    char *l = e;
    for (char *s = e; *s; s++) if (*s == '/') l = s;
    if (!*e) fmt(o, n, "%s/%s", b, h);
    else { l[1] = 0; while (starts(h, "./")) h += 2; while (starts(h, "../")) { h += 3; if (l > e) { *l = 0; while (l > e && *l != '/') l--; l[1] = 0; } } fmt(o, n, "%s%s", b, h); }
}

/* ---------------------------------------------------------------- HTML -> txt */
static int entity(const char *s, int *len) {
    static const struct { const char *n; int c; } en[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", 39}, {"nbsp", ' '}, {"copy", 0xA9}, {"reg", 0xAE}, {"mdash", 0x2014}, {"ndash", 0x2013}, {"hellip", 0x2026}, {"bull", 0x2022}, {"middot", 0x2022}, {"rsquo", 39}, {"lsquo", 39}, {"rdquo", '"'}, {"ldquo", '"'}, {"rarr", 0x2192}, {"larr", 0x2190}, {"laquo", 0xAB}, {"raquo", 0xBB}, {"eacute", 0xE9}, {"times", 'x'}, {"trade", ' '}, {"euro", 0x20AC}, {"deg", 0xB0}, {"shy", 0}, {"zwnj", 0}};
    int i = 1, c = 0;
    if (s[1] == '#') { int hex = (s[2] | 32) == 'x'; i = hex ? 3 : 2; for (; i < 12; i++) { int d = hexd(s[i]); if (d < 0 || (!hex && d > 9)) break; c = c * (hex ? 16 : 10) + d; } if (s[i] == ';') i++; *len = i; return c; }
    char n[12]; int k = 0;
    while (k < 11 && ((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z')) n[k++] = s[i++];
    n[k] = 0;
    for (u32 j = 0; j < sizeof en / sizeof *en; j++) if (!scmp(en[j].n, n)) { *len = s[i] == ';' ? i + 1 : i; return en[j].c; }
    *len = 1;
    return '&';
}
static int attr(const char *s, const char *e, const char *n, char *o, int max) {
    int l = slen(n), k = 0;
    for (const char *p = s; p + l < e; p++) {
        if (*p == '"' || *p == '\'') { char q = *p++; while (p < e && *p != q) p++; continue; }
        if ((p[-1] != ' ' && p[-1] != '\n' && p[-1] != '\t' && p[-1] != '"') || sncmp(p, n, l)) continue;
        const char *v = p + l;
        while (v < e && *v == ' ') v++;
        if (*v != '=') continue;
        v++;
        while (v < e && *v == ' ') v++;
        char q = *v == '"' || *v == '\'' ? *v++ : 0;
        while (v < e && (q ? *v != q : *v != ' ') && k < max - 1) { if (*v == '&') { int m, c = entity(v, &m); if (c > 0 && c < 128) o[k++] = (char)c; v += m; } else if ((u8)*v >= 32) o[k++] = *v++; else v++; }
        o[k] = 0;
        return 1;
    }
    o[0] = 0;
    return 0;
}
static void ctl(Web *w, int c) { char b = (char)c; sb_addn(&w->txt, &b, 1); }
static void parse(Web *w, char *s, int n, int plain) {
    int from = -1, one = 0, sp = 1, pre = plain, skip = 0, bold = 0, link = 0, intitle = 0, tl = 0, u8n = 0, uc = 0;
    char *e = s + n, st[16];
    w->txt.n = w->links.n = 0; w->nlink = 0; w->title[0] = 0;
    if (w->txt.b) w->txt.b[0] = 0;
    if (plain) ctl(w, C_PRE);
    else { const char *a = sistr(s, "<article"); one = a && !sistr(a + 8, "<article"); }       /* a page about one thing, not a list of them */
    while (s < e) {
        int c = (u8)*s;
        if (c == '<' && !plain && s + 1 < e && ((s[1] | 32) >= 'a' && (s[1] | 32) <= 'z' || s[1] == '/' || s[1] == '!' || s[1] == '?')) {
            if (starts(s, "<!--")) { const char *z = sstr(s + 4, "-->"); s = z ? (char *)z + 3 : e; continue; }
            char *g = s + 1, q = 0; int cl = *g == '/', k = 0;
            while (g < e && (q || *g != '>')) { if (q) { if (*g == q) q = 0; } else if ((*g == '"' || *g == '\'') && g[-1] == '=') q = *g; g++; }
            char *t = s + 1 + cl;
            while (k < 15 && t + k < g && ((t[k] | 32) >= 'a' && (t[k] | 32) <= 'z' || (t[k] >= '0' && t[k] <= '9'))) { st[k] = (char)(t[k] >= 'A' && t[k] <= 'Z' ? t[k] + 32 : t[k]); k++; }
            st[k] = 0;
            s = g + 1;
#define T(x) !scmp(st, x)
            if (T("script") || T("style") || T("svg") || T("noscript") || T("template") || T("iframe") || T("select")) {
                if (!cl && g[-1] != '/') { char z[20]; fmt(z, 20, "</%s", st); const char *x = sistr(s, z); s = x ? (char *)x : e; while (s < e && *s != '>') s++; s++; }
                continue;
            }
            if (T("title")) { intitle = !cl; continue; }
            if (T("head")) { skip = 0; continue; }
            if (!cl && ((T("main") && from < 0) || (one && T("article")) || (T("div") && starts(t, "div id=\"mw-content-text\"")))) { if (bold) { bold = 0; ctl(w, C_B0); } if (link) { link = 0; ctl(w, C_A0); } from = w->txt.n; if (!T("main")) one = 0; }
            if (T("br")) { ctl(w, C_BR); sp = 1; }
            else if (T("p") || T("ul") || T("ol") || T("table") || T("blockquote") || T("section") || T("article") || T("form") || T("dl") || T("figure")) { ctl(w, C_P); sp = 1; }
            else if (T("div") || T("tr") || T("dt") || T("dd") || T("header") || T("footer") || T("nav") || T("main") || T("center") || T("fieldset") || T("summary") || T("details") || T("option") || T("aside")) { ctl(w, C_BR); sp = 1; }
            else if (T("li")) { ctl(w, cl ? C_BR : C_LI); sp = 1; }
            else if (T("hr")) { ctl(w, C_HR); sp = 1; }
            else if (st[0] == 'h' && st[1] >= '1' && st[1] <= '6' && !st[2]) { ctl(w, C_P); ctl(w, cl ? C_H0 : st[1] <= '2' ? C_H1 : C_H2); sp = 1; }
            else if (T("b") || T("strong") || T("th")) { if (T("th") && !cl && !sp) { ctl(w, ' '); sp = 1; } bold += cl ? -1 : 1; if (bold < 0) bold = 0; ctl(w, bold ? C_B : C_B0); }
            else if (T("td")) { if (!cl && !sp) { sb_addn(&w->txt, "  ", 2); sp = 1; } }
            else if (T("pre") || T("textarea")) { pre = !cl; ctl(w, C_P); ctl(w, cl ? C_PRE0 : C_PRE); sp = 1; }
            else if (T("small") || T("time")) ctl(w, cl ? C_DIM0 : C_DIM);
            else if (T("a")) {
                char h[600];
                if (link) { ctl(w, C_A0); link = 0; }
                if (!cl && !sp && w->txt.n && w->txt.b[w->txt.n - 1] == C_A0) { ctl(w, ' '); sp = 1; }       /* links next to each other, apart only by styling */
                if (!cl && attr(t + k, g, "href", h, sizeof h) && h[0] && !starts(h, "javascript:") && w->nlink < 4000) { int i = ++w->nlink; char a[4] = {C_A, (char)(1 + i % 127), (char)(1 + i / 127), 0}; sb_addn(&w->txt, a, 3); sb_addn(&w->links, h, slen(h) + 1); link = 1; }
            } else if (T("img") && !cl) { char h[120]; if (attr(t + k, g, "alt", h, sizeof h) && h[0]) { ctl(w, C_DIM); sb_addn(&w->txt, "[", 1); for (char *x = h; *x; x++) if (*x >= 32 && *x < 127) sb_addn(&w->txt, x, 1); sb_addn(&w->txt, "]", 1); ctl(w, C_DIM0); sp = 0; } }
            else if (T("input") && !cl) { char h[120]; if (attr(t + k, g, "value", h, sizeof h) && h[0] && !attr(t + k, g, "hidden", st, 16)) { char ty[16]; attr(t + k, g, "type", ty, 16); if (scmp(ty, "hidden")) { ctl(w, C_DIM); sb_addn(&w->txt, "[", 1); for (char *x = h; *x; x++) if (*x >= 32 && *x < 127) sb_addn(&w->txt, x, 1); sb_addn(&w->txt, "] ", 2); ctl(w, C_DIM0); } } }
            continue;
        }
        if (c == '&' && !plain) { int m; c = entity(s, &m); s += m; if (!c) continue; if (c >= 128) c = cp437(c); }
        else {
            s++;
            if (c >= 0xC0) { u8n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; uc = c & (0x3F >> u8n); continue; }
            if (c >= 0x80) { uc = uc << 6 | (c & 63); if (!u8n || --u8n) continue; if (uc == 0x200B || uc == 0xAD || uc == 0xFE0F || uc == 0x200C || uc == 0x200E) continue; c = cp437(uc); }
        }
        if (intitle) { if (tl < 78 && (c > 32 || (tl && w->title[tl - 1] != ' '))) { w->title[tl++] = (char)(c < 32 ? ' ' : c); w->title[tl] = 0; } continue; }
        if (skip) continue;
        if (pre) { if (c == '\n') ctl(w, C_BR); else if (c == '\t') sb_addn(&w->txt, "    ", 4); else if (c >= 32) ctl(w, c); sp = 0; continue; }
        if (c <= 32) { if (!sp) { ctl(w, ' '); sp = 1; } continue; }
        ctl(w, c); sp = 0;
    }
    if (from > 400 && w->txt.n - from > 300) {                               /* the page says where its real content starts: show that first, and the menus before it at the end */
        static const char t[] = {C_P, C_HR, C_H2, 'M', 'e', 'n', 'u', 's', C_H0, 0};
        Sb o = {0};
        sb_addn(&o, w->txt.b + from, w->txt.n - from); sb_addn(&o, t, (int)sizeof t - 1); sb_addn(&o, w->txt.b, from);
        if (o.b && o.n == w->txt.n + (int)sizeof t - 1) { kfree(w->txt.b); w->txt = o; } else kfree(o.b);
    }
}
static const char *linkurl(Web *w, int i) { const char *p = w->links.b; while (p && --i > 0) p += slen(p) + 1; return p ? p : ""; }

/* ---------------------------------------------------------------- layout */
static void box(Web *w, int x, int y, int off, int len, int sc, int bold, u32 col, int link) {
    if (w->nbx == w->cbx) { int c = w->cbx ? w->cbx * 2 : 1024; Bx *b = kmalloc((u32)c * sizeof(Bx)); if (!b) return; if (w->bx) memcpy(b, w->bx, (size_t)w->nbx * sizeof(Bx)); kfree(w->bx); w->bx = b; w->cbx = c; }
    w->bx[w->nbx++] = (Bx){x, y, off, len, link, col, (u8)sc, (u8)bold};
}
static void layout(Web *w, int wd) {
    int x = 16, y = 14, lh = 18, sc = 1, bold = 0, link = 0, pre = 0, dim = 0, gap = 1, ind = 0, head = 0, n = w->txt.n;
    const char *t = w->txt.b ? w->txt.b : "";
    w->nbx = 0; w->lw = wd;
#define NL do { if (x > 16 + ind || !gap) { y += lh; } x = 16 + ind; lh = 18 * sc; } while (0)
    for (int i = 0; i < n && w->nbx < 60000;) {
        int c = (u8)t[i];
        if (c < 32) {
            i++;
            if (c == C_A) { link = (u8)t[i] - 1 + ((u8)t[i + 1] - 1) * 127; i += 2; }
            else if (c == C_A0) link = 0;
            else if (c == C_BR) { if (pre && x == 16 + ind) y += lh; else if (x > 16 + ind) { y += lh; gap = 0; } ind = 0; x = 16; lh = 18 * sc; }
            else if (c == C_P || c == C_H0 || c == C_H1 || c == C_H2) {
                if (x > 16 + ind) { y += lh; gap = 0; }
                ind = 0; x = 16;
                if (!gap) { y += 9; gap = 1; }
                if (c == C_H1) { sc = 2; head = 1; } else if (c == C_H2) head = 1; else if (c == C_H0) { sc = 1; head = 0; }
                lh = 18 * sc;
            } else if (c == C_LI) { if (x > 16 + ind) y += lh; ind = 16; x = 16; lh = 18; box(w, x, y, -1, 1, 1, 0, 0x8A8178, 0); x = 32; gap = 0; }
            else if (c == C_HR) { if (x > 16) y += lh; box(w, 16, y + 6, -2, wd - 32, 1, 0, 0xDDD6CC, 0); y += 14; x = 16; gap = 1; }
            else if (c == C_B) bold = 1; else if (c == C_B0) bold = 0; else if (c == C_PRE) pre = 1; else if (c == C_PRE0) pre = 0; else if (c == C_DIM) dim = 1; else if (c == C_DIM0) dim = 0;
            continue;
        }
        int k = 0, cw = 8 * sc, max = (wd - 28 - ind) / cw;
        if (c == ' ' && !pre) { if (x > 16 + ind) x += cw; i++; continue; }
        while (i + k < n && (u8)t[i + k] >= 32 && (pre || t[i + k] != ' ')) k++;
        if (max < 8) max = 8;
        if (k > max) k = max;
        if (x + k * cw > wd - 12 && x > 16 + ind) { y += lh; x = 16 + ind; lh = 18 * sc; }
        box(w, x, y, i, k, sc, bold || head, link ? 0x2563C9 : dim ? 0x8A8178 : head ? 0x1D1A18 : 0x35302B, link);
        x += k * cw; i += k; gap = 0;
    }
    w->doch = y + lh + 20;
}

/* ---------------------------------------------------------------- loading */
static void show(Web *w, const char *html) { parse(w, (char *)html, slen(html), 0); w->lw = 0; w->scroll = 0; }
static const char *home =
    "<title>Web</title><h1>Tandem Web</h1><p>Type an address or a search above and press Enter.</p><h3>Places to start</h3><ul>"
    "<li><a href='https://en.wikipedia.org/wiki/Operating_system'>Wikipedia: Operating system</a>"
    "<li><a href='https://news.ycombinator.com/'>Hacker News</a><li><a href='https://lite.cnn.com/'>CNN Lite</a>"
    "<li><a href='https://wiki.osdev.org/'>OSDev wiki</a><li><a href='https://example.com/'>example.com</a>"
    "<li><a href='http://info.cern.ch/hypertext/WWW/TheProject.html'>The first website ever (CERN)</a></ul>"
    "<p><small>This is a text browser: scripts run, but there are no pictures or logins. Backspace goes back.</small></p>";
static void out(void *ctx, const char *s, int n) { Web *w = ctx; if (w->loading && w->in.n < (4 << 20)) sb_addn(&w->in, s, n); }
static void gone(void *ctx, int code, const char *err) { Web *w = ctx; (void)code; w->run = 0; if (w->loading) { w->loading = 0; fmt(w->status, sizeof w->status, "%s", err ? err : "the page helper stopped"); redraw = 1; } }
static void load(Win *win, Web *w, const char *u, int hist) {
    char x[600]; int k = 0;
    if (!scmp(u, "about:home")) { scpy(w->url, u, sizeof w->url); w->edit[0] = 0; w->el = 0; w->status[0] = 0; show(w, home); }
    else if (starts(u, "js:")) {                                             /* the helper keeps the page and tells its scripts; nothing new is loaded */
        if (!w->run || w->loading) return;
        w->in.n = 0; w->need = -1; w->loading = w->js = 1; w->t0 = ticks; for (const char *c = u; *c; c++) prog_input(w->run, *c);
        prog_input(w->run, '\n'); redraw = 1; return;
    } else if (!starts(u, "http://") && !starts(u, "https://")) { fmt(w->status, sizeof w->status, "Web can only open http and https addresses"); return; }
    else {
        for (; *u && *u != '#' && k < 598; u++) if ((u8)*u > 32 && (u8)*u < 127) x[k++] = *u; else if (*u == ' ') { x[k++] = '+'; }
        x[k] = 0;
        if (w->loading && w->run) { int r = w->run; w->run = 0; prog_kill(r); }        /* stop the old page */
        w->loading = 0;
        if (!w->run) { int f = prog_find("fetch", 0); if (f <= 0) { fmt(w->status, sizeof w->status, "/Programs/fetch is missing, so pages can't be loaded"); return; } w->run = prog_start(f, "-browse", fs_resolve("/tmp", 0), out, w, gone, -1); if (!w->run) { scpy(w->status, prog_error(), sizeof w->status); return; } prog_quiet(w->run); }
        scpy(w->url, x, sizeof w->url); scpy(w->edit, x, sizeof w->edit); w->el = k;
        w->in.n = 0; w->need = -1; w->loading = 1; w->js = 0; w->t0 = ticks;
        for (char *c = x; *c; c++) prog_input(w->run, *c);
        prog_input(w->run, '\n');
        fmt(w->status, sizeof w->status, "Loading...");
    }
    w->focus = 0;
    if (hist) { if (w->hp == HISTN) { memmove(w->hist[0], w->hist[1], sizeof w->hist[0] * (HISTN - 1)); w->hp--; } scpy(w->hist[w->hp++], w->url, 600); w->nh = w->hp; }
    fmt(win->title, sizeof win->title, "%s", w->title[0] ? w->title : "Web");
    redraw = 1;
}
/* the helper answers: "status length type final-address\n" and then the page */
static void arrived(Win *win, Web *w) {
    if (!w->loading) return;
    char *b = w->in.b; int i = 0;
    if (w->need < 0) {
        while (i < w->in.n && b[i] != '\n') i++;
        if (i == w->in.n) return;
        w->need = i + 1 + katoi(b + 4);
    }
    if (w->in.n < w->need) { fmt(w->status, sizeof w->status, "Loading... %d of %d KB", w->in.n >> 10, w->need >> 10); return; }
    int code = katoi(b), len = katoi(b + 4), at = w->need - len, html;
    char *s = b + 4;
    while (*s != ' ') s++;
    html = !sncmp(s + 1, "html", 4);
    s += 6;
    int same = 0;
    if (code) { char old[600]; scpy(old, w->url, 600); int k = 0; while (s[k] && s[k] != '\n' && k < 599) { w->url[k] = s[k]; k++; } w->url[k] = 0; same = w->js && !scmp(old, w->url);
        if (w->js && !same) { if (w->hp == HISTN) { memmove(w->hist[0], w->hist[1], sizeof w->hist[0] * (HISTN - 1)); w->hp--; } w->hp++; w->nh = w->hp; }      /* a script went to another page */ if (!w->focus) { scpy(w->edit, w->url, 600); w->el = k; } if (w->hp) scpy(w->hist[w->hp - 1], w->url, 600); }
    b[w->need] = 0;
    w->loading = 0;
    parse(w, b + at, len, !html);
    w->lw = 0; if (!same) w->scroll = 0;
    w->js = 0;
    u32 d = ticks - w->t0;
    fmt(w->status, sizeof w->status, code == 200 ? "%s  %d KB in %u.%u s" : !code ? "Couldn't load the page" : "%s  %d KB in %u.%u s  (the site answered %d)", starts(w->url, "https") ? "Secure (HTTPS, certificate checked)" : "Not encrypted (HTTP)", len >> 10, d / 100, d / 10 % 10, code);
    fmt(win->title, sizeof win->title, "%s", w->title[0] ? w->title : "Web");
    redraw = 1;
}
static void web_open(Win *win, const char *a) {
    Web *w = kmalloc(sizeof *w);
    win->st = w;
    if (!w) return;
    memset(w, 0, sizeof *w);
    char u[600];
    if (a && a[0]) { typed(a, u, sizeof u); show(w, ""); load(win, w, u, 1); } else { load(win, w, "about:home", 1); w->focus = 1; }
}
static void web_close(Win *win) { Web *w = win->st; if (!w) return; if (w->run) { int r = w->run; w->run = 0; prog_kill(r); } kfree(w->in.b); kfree(w->txt.b); kfree(w->links.b); kfree(w->bx); }
static void back(Win *win, Web *w, int d) { int p = w->hp + d; if (p < 1 || p > w->nh) return; int nh = w->nh; w->hp = p; load(win, w, w->hist[p - 1], 0); w->nh = nh; }
static int viewh;
static void scroll(Web *w, int d) { w->scroll += d; if (w->scroll > w->doch - viewh) w->scroll = w->doch - viewh; if (w->scroll < 0) w->scroll = 0; redraw = 1; }
#define TOP 44
#define BOT 24
static void web_draw(Win *win, int ox, int oy, int cw, int ch) {
    Web *w = win->st;
    if (!w) return;
    arrived(win, w);
    rect(ox, oy, cw, TOP, 0xF6F2EC);
    hline(ox, oy + TOP - 1, cw, 0xE2DACF);
    button(win, ox, oy, 8, 8, 28, "<", 1, 0); button(win, ox, oy, 40, 8, 28, ">", 2, 0); button(win, ox, oy, 72, 8, 56, w->loading ? "Stop" : "Reload", 3, 0);
    int ex = ox + 136, ew = cw - 144, vis = (ew - 20) / 8;
    rrect(ex, oy + 8, ew, 28, 8, w->focus ? accent() : 0xD8D0C5); rrect(ex + 1, oy + 9, ew - 2, 26, 7, 0xFFFFFF);
    int st = w->el > vis - 1 && w->focus ? w->el - vis + 1 : 0;
    if (w->sel && w->focus && w->el) rect(ex + 9, oy + 13, (w->el - st > vis ? vis : w->el - st) * 8 + 2, 18, 0xF3CDBF);
    if (w->el) textn(ex + 10, oy + 14, w->edit + st, vis, 0x2A2522); else text(ex + 10, oy + 14, "Search or type an address", 0xA39A8F);
    if (w->focus && (ticks / 50) % 2 && !w->sel) rect(ex + 10 + (w->el - st) * 8, oy + 13, 2, 18, accent());
    if (w->loading) { int p = (int)(ticks - w->t0) * 4 % (cw + 160) - 160; rect(p < 0 ? ox : ox + p, oy + TOP - 3, p < 0 ? 160 + p : p + 160 > cw ? cw - p : 160, 3, accent()); redraw = 1; }
    int c[4], vh = ch - TOP - BOT;
    viewh = vh;
    if (w->lw != cw - 12) layout(w, cw - 12);
    if (w->scroll > w->doch - vh) w->scroll = w->doch > vh ? w->doch - vh : 0;
    clip_save(c);
    clip(ox, oy + TOP, cw, vh < 0 ? 0 : vh);
    rect(ox, oy + TOP, cw, vh, 0xFFFFFF);
    int hot = 0, lx = mx - ox, ly = my - oy - TOP + w->scroll;
    if (my >= oy + TOP && my < oy + ch - BOT && win == win_focused()) for (int i = 0; i < w->nbx && !hot; i++) { Bx *b = &w->bx[i]; if (b->link && lx >= b->x && lx < b->x + b->len * 8 * b->sc && ly >= b->y && ly < b->y + 18 * b->sc) hot = b->link; }
    for (int i = 0; i < w->nbx; i++) {
        Bx *b = &w->bx[i];
        int y = oy + TOP + b->y - w->scroll, x = ox + b->x;
        if (y > oy + ch || y + 40 < oy + TOP) continue;
        if (b->off == -1) { circ(x + 5, y + 8, 2, b->col, 255); continue; }
        if (b->off == -2) { hline(x, y, b->len, b->col); continue; }
        char s[256]; int k = b->len > 255 ? 255 : b->len;
        memcpy(s, w->txt.b + b->off, (size_t)k); s[k] = 0;
        if (b->sc > 1) texts(x, y, s, b->col, b->sc); else if (b->bold) textb(x, y, s, b->col); else text(x, y, s, b->col);
        if (b->link) hline(x, y + 16 * b->sc, k * 8 * b->sc, b->link == hot ? b->col : 0xB9CDF0);
    }
    if (w->doch > vh && vh > 40) { int h = vh * vh / w->doch; if (h < 24) h = 24; int y = (vh - h) * w->scroll / (w->doch - vh); rrect(ox + cw - 9, oy + TOP + y, 6, h, 3, 0xC9BFB2); }
    clip_load(c);
    rect(ox, oy + ch - BOT, cw, BOT, 0xF6F2EC);
    char s[200];
    if (hot) { char u[600]; resolve(w->url, linkurl(w, hot), u, sizeof u); scpy(s, u, sizeof s); } else if (!w->status[0]) { char a[16]; if (net.up) fmt(s, sizeof s, "Online as %s", ip_str(net.ip, a)); else fmt(s, sizeof s, "Offline: %s", net.why[0] ? net.why : "connecting..."); } else scpy(s, w->status, sizeof s);
    textn(ox + 10, oy + ch - BOT + 4, s, (cw - 20) / 8, 0x6B6258);
}
static void go(Win *win, Web *w) { char u[600]; if (!w->el) return; typed(w->edit, u, sizeof u); load(win, w, u, 1); }
static void web_click(Win *win, int x, int y) {
    Web *w = win->st;
    if (!w) return;
    int id = hitat(win, x, y);
    if (id == 1) back(win, w, -1);
    else if (id == 2) back(win, w, 1);
    else if (id == 3) { if (w->loading) { int r = w->run; w->run = 0; w->loading = 0; if (r) prog_kill(r); fmt(w->status, sizeof w->status, "Stopped"); } else { char u[600]; scpy(u, w->url, 600); load(win, w, u, 0); } }
    else if (y < TOP) { if (x > 136) { w->sel = !w->focus; w->focus = 1; } }
    else {
        w->focus = 0;
        if (x > win->w - 16) { int vh = win->h - 32 - TOP - BOT; w->scroll = (y - TOP) * w->doch / (vh > 0 ? vh : 1) - vh / 2; scroll(w, 0); return; }
        for (int i = 0; i < w->nbx; i++) { Bx *b = &w->bx[i]; int ly = y - TOP + w->scroll; if (b->link && x >= b->x && x < b->x + b->len * 8 * b->sc && ly >= b->y && ly < b->y + 18 * b->sc) { char u[600]; resolve(w->url, linkurl(w, b->link), u, sizeof u); load(win, w, u, 1); break; } }
    }
    redraw = 1;
}
static void web_drag(Win *win, int x, int y) { Web *w = win->st; if (w && x > win->w - 40 && y > TOP) { int vh = win->h - 32 - TOP - BOT; w->scroll = (y - TOP) * w->doch / (vh > 0 ? vh : 1) - vh / 2; scroll(w, 0); } }
static void web_key(Win *win, int k) {
    Web *w = win->st;
    if (!w) return;
    if (k == (K_CTRL | 'l')) { w->focus = w->sel = 1; }
    else if (k == (K_CTRL | 'r')) { char u[600]; scpy(u, w->url, 600); load(win, w, u, 0); }
    else if (k == K_UP) scroll(w, -54); else if (k == K_DOWN) scroll(w, 54);
    else if (w->focus) {
        if (k == '\n') { w->sel = 0; go(win, w); }
        else if (k == 27) { w->focus = w->sel = 0; }
        else if (k == 8) { if (w->sel) w->el = 0; else if (w->el) w->el--; w->edit[w->el] = 0; w->sel = 0; }
        else if (k == K_LEFT || k == K_RIGHT) w->sel = 0;
        else if (k >= 32 && k < 127) { if (w->sel) w->el = 0; w->sel = 0; if (w->el < 590) { w->edit[w->el++] = (char)k; w->edit[w->el] = 0; } }
    } else if (k == ' ') scroll(w, viewh - 40); else if (k == 8 || k == K_LEFT) back(win, w, -1); else if (k == K_RIGHT) back(win, w, 1);
    else if (k > 32 && k < 127) { w->focus = 1; w->el = 1; w->edit[0] = (char)k; w->edit[1] = 0; w->sel = 0; }
    redraw = 1;
}
void web_text(Win *win, Sb *o) {                                     /* for agents: the page as text, links as [n] address */
    Web *w = win->st; int y = -1;
    if (!w) return;
    arrived(win, w);
    sb_fmt(o, "%s\n%s\n%s\n\n", w->title, w->url, w->status);
    if (w->loading) return;
    if (!w->lw) layout(w, win->w - 14);
    for (int i = 0; i < w->nbx && o->n < 60000; i++) { Bx *b = &w->bx[i]; if (b->y != y) { sb_add(o, "\n"); y = b->y; } else sb_add(o, " "); if (b->off >= 0) { sb_addn(o, w->txt.b + b->off, b->len); if (b->link && (i + 1 == w->nbx || b[1].link != b->link)) sb_fmt(o, " [%d]", b->link); } else sb_add(o, b->off == -1 ? "*" : "----"); }
    sb_add(o, "\n\nLinks:\n");
    for (int i = 1; i <= w->nlink && i <= 300 && o->n < 100000; i++) { char u[600]; resolve(w->url, linkurl(w, i), u, sizeof u); sb_fmt(o, "[%d] ", i); sb_add(o, u); sb_add(o, "\n"); }
}
void web_register(void) {
    static const App a = {"web", "Web", 0x2F8FA8, 860, 560, web_open, web_draw, web_click, web_drag, web_key, web_close, 0, 0};
    if (napps < APP_FOREIGN) apps[napps++] = a;
}
