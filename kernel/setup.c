/* Tandem OS - the first start: a setup assistant that asks for a name, a look, a network and a root password. Also what it finds out:
 * the profile (name, dark mode, colour), kept in /Accounts/profile, and the quick settings behind the top right corner. */
#include "os.h"
#include "efi/wifi.h"

Profile me = {.name = ""};
const u32 accents[8] = {0xD97757, 0x3F7CF0, 0x139A8C, 0x3E9B50, 0xC58A12, 0xD6527C, 0x8460E0, 0x6A7180};
static const char *const acnames[8] = {"Clay", "Blue", "Teal", "Green", "Gold", "Rose", "Violet", "Graphite"};
const char *accent_name(int i) { return acnames[i & 7]; }
extern int agent_input;

void me_save(void) {
    char b[200]; fmt(b, sizeof b, "name %s\ndark %d\naccent %d\nsetup %d\npointer %d\npower %d\nvolume %d\n", me.name, me.dark, me.acc, me.done, me.ptr, me.power, snd_volume(-1));
    int d = fs_resolve("/Accounts", 0); if (d < 0) d = fs_new(0, "Accounts", 1, 0);
    int f = fs_child(d, "profile"); if (f < 0) f = fs_new(d, "profile", 0, 0);
    if (f > 0) fs_set(f, b, slen(b));
    redraw = 1;
}
void me_load(void) {
    int f = fs_resolve("/Accounts/profile", 0);
    for (const char *p = f > 0 ? fs[f].data : 0; p && *p;) {
        if (starts(p, "name ")) { int k = 0; for (p += 5; *p && *p != '\n'; p++) if (k < 23 && *p >= 32 && *p < 127) me.name[k++] = *p; me.name[k] = 0; }
        else if (starts(p, "volume ")) snd_volume(katoi(p + 7));
        else if (starts(p, "dark ")) me.dark = p[5] == '1';
        else if (starts(p, "accent ")) me.acc = (p[7] - '0') & 15;
        else if (starts(p, "pointer ")) me.ptr = katoi(p + 8);
        else if (starts(p, "power ")) me.power = (p[6] - '0') & 3;
        else if (starts(p, "setup ")) me.done = p[6] == '1';
        while (*p && *p != '\n') p++;
        if (*p) p++;
    }
    if (me.acc > 8) me.acc = 0; if (me.power > 2) me.power = 0; if (me.ptr < 0 || me.ptr > 10) me.ptr = 0;
}

/* ---------------------------------------------------------------- the assistant */
enum { P_HELLO, P_NAME, P_LOOK, P_NET, P_ROOT, P_AGENT, P_DONE, PAGES };
int setup_on;
static int page, from, dir, field, sel = -1, nethow, busy; static u32 moved, began, doneat;
static char nm[24], pw1[40], pw2[40], wpass[70], note[120];
static struct { int x, y, w, h, id; } hz[48]; static int nhz;
static struct { int x, y, vx, vy; u32 c; } conf[90];
static int CX, CY, CW, CH;
#define INK (me.dark ? 0xF1EEF5 : 0x241F2B)
#define SOFT (me.dark ? 0xAAA4B5 : 0x6A6372)
#define LINE (me.dark ? 0x4A4555 : 0xD9D4DD)
#define FIELD (me.dark ? 0x2A2632 : 0xFFFFFF)
static int hot(int x, int y, int w, int h) { return mx >= x && mx < x + w && my >= y && my < y + h; }
static void zone(int x, int y, int w, int h, int id) { if (nhz < 48) { hz[nhz].x = x; hz[nhz].y = y; hz[nhz].w = w; hz[nhz].h = h; hz[nhz++].id = id; } }
static void btn(int x, int y, int w, const char *t, int id, int strong) {
    int h = 40, o = hot(x, y, w, h);
    if (strong) rrect(x, y, w, h, 10, o ? mix(0xFFFFFF, accent(), 34) : accent());
    else { rrect(x, y, w, h, 10, LINE); rrect(x + 1, y + 1, w - 2, h - 2, 9, o ? mix(accent(), FIELD, 26) : FIELD); }
    textb(x + (w - textbw(t)) / 2, y + 12, t, strong ? 0xFFFFFF : INK); zone(x, y, w, h, id);
}
static void input(int x, int y, int w, const char *label, char *v, int id, int secret) {
    char s[80]; int on = field == id;
    textb(x, y, label, SOFT); y += 22;
    rrect(x, y, w, 42, 10, on ? accent() : LINE); rrect(x + (on ? 2 : 1), y + (on ? 2 : 1), w - (on ? 4 : 2), 42 - (on ? 4 : 2), 9, FIELD);
    scpy(s, v, sizeof s); if (secret) for (char *q = s; *q; q++) *q = '*';
    text(x + 14, y + 13, s, INK); if (on && ticks / 50 % 2) rect(x + 15 + textw(s), y + 11, 2, 20, accent());
    zone(x, y, w, 42, 100 + id);
}
static void toggle(int x, int y, int on, int id) { rrect(x, y, 46, 26, 13, on ? accent() : me.dark ? 0x55505F : 0xC9C4CE); circ(x + (on ? 33 : 13), y + 13, 9, 0xFFFFFF, 255); zone(x - 6, y - 6, 58, 38, id); }

static const char *const hello[] = {"Hello", "Ahoj", "Hallo", "Bonjour", "Hola", "Ciao", "Hej", "Merhaba"};
static const char *const says[PAGES] = {"Psst. Down here. I'm Clawd!", "I'm Clawd. And you are...?", "Ooh, makeover time!", "I'd love some internet. For memes.", "I won't look. Promise.", "Robots knock first. House rule.", "You did it! I'm so proud."};
/* after the bootloader put Tandem back (clawd_dejavu): the same crab, but he has seen things */
static const char *const tired[PAGES] = {"", "I'm Clawd. I think. And you are...?", "Have we done this before?", "I'd love some internet. And a nap.", "I won't look. My eyes are closed anyway.", "House rule: nobody touches the slash.", "You did it! Can I sleep now?"};
static const char *line_(int p) {
    static const char *const d[] = {"...mmh?", "why do i remember like something happened", "and why am i so tired....???", "it was dark. there was a snake.", "...anyway. hi. I'm Clawd."};
    if (!clawd_dejavu) return says[p]; if (p) return tired[p]; u32 k = (ticks - began) / 400; return d[k > 4 ? 4 : k];
}
static void go(int p, int d) { from = page; page = p; dir = d; moved = ticks; note[0] = 0; field = p == P_NAME ? 1 : p == P_ROOT && !root_has() ? 2 : 0; if (p == P_DONE) { doneat = ticks; for (int i = 0; i < 90; i++) { conf[i].x = W / 2 * 16; conf[i].y = (CY + 60) * 16; conf[i].vx = (int)(rnd() % 260) - 130; conf[i].vy = -(int)(rnd() % 210) - 60; conf[i].c = accents[rnd() % 7]; } } redraw = 1; }
void setup_start(void) { setup_on = 1; page = P_HELLO; field = 0; began = ticks; moved = ticks - 100; scpy(nm, me.name, sizeof nm); redraw = 1; }
void setup_end(int done) {
    setup_on = 0; memset(pw1, 0, sizeof pw1); memset(pw2, 0, sizeof pw2); memset(wpass, 0, sizeof wpass);
    if (done) { me.done = 1; me_save(); char b[80]; fmt(b, sizeof b, me.name[0] ? "Welcome home, %s!" : "Welcome home!", me.name); clawd_say(b, 6); }
    redraw = 1;
}
static void netname(const Bss *b, char *o) { int k = 0; for (; k < b->len && k < 32; k++) o[k] = b->name[k] >= 32 && b->name[k] < 127 ? b->name[k] : '?'; o[k] = 0; }

static void draw_page(int p, int x, int y, int w) {
    char b[120], ip[16]; int in = x + 48, iw = w - 96;
    if (p == P_NAME) {
        head(in, y + 40, "What should Tandem call you?", INK); text(in, y + 78, "Only this computer knows it. You can change it later in Settings.", SOFT);
        input(in, y + 122, iw, "Your name", nm, 1, 0);
    } else if (p == P_LOOK) {
        head(in, y + 40, "Make it yours", INK); text(in, y + 78, "Look behind this window: it changes right away.", SOFT);
        int cw = (iw - 4 * 12) / 5;
        for (int i = 0; i < 5; i++) {
            int X = in + i * (cw + 12), Y = y + 116, s = style == i; static const u32 wc[5][2] = {{0x4B2F62, 0xE98A62}, {0x0B3D91, 0x62A0EA}, {0x12141A, 0x3DAEE9}, {0x23262E, 0x8A94A6}, {0x1E5FC8, 0x9CCBF5}};
            if (s) rrect(X - 3, Y - 3, cw + 6, 76, 12, accent());
            rrect(X, Y, cw, 70, 9, wc[i][0]); int sv[4]; clip_save(sv); clip(X + 4, Y + 1, cw - 8, 68); grad(X, Y + 5, cw, 60, wc[i][0], wc[i][1]); clip_load(sv);
            if (i < 2) rect(X + 4, Y + 1, cw - 8, 6, 0x17141C); if (i == 3) rect(X + 4, Y + 1, cw - 8, 6, 0xF5F5F5); if (i == 2 || i == 4) rect(X + 4, Y + 61, cw - 8, 8, i == 2 ? 0x1F2329 : 0xEEEEEE); if (i == 0 || i == 3) rrect(X + cw / 2 - 22, Y + 58, 44, 8, 3, i ? 0xE6E6E6 : 0x2A2433);
            rrect(X + cw / 2 - 26, Y + 18, 52, 32, 4, me.dark ? 0x2A2632 : 0xFFFFFF); rect(X + cw / 2 - 26, Y + 25, 52, 1, LINE);
            text(X + (cw - textw(style_names[i])) / 2, Y + 80, style_names[i], INK); zone(X, Y, cw, 98, 10 + i);
        }
        textb(in, y + 238, "Mode", SOFT);
        for (int i = 0; i < 2; i++) { int X = in + i * 132, s = me.dark == i; if (s) rrect(X - 2, y + 260, 124, 44, 12, accent()); rrect(X, y + 262, 120, 40, 10, i ? 0x241F2B : 0xFAF8FB); circ(X + 22, y + 282, 7, i ? 0xF2E6C8 : 0xF0A33A, 255); if (i) circ(X + 26, y + 279, 6, 0x241F2B, 255); textb(X + 42, y + 274, i ? "Dark" : "Light", i ? 0xFFFFFF : 0x241F2B); zone(X, y + 262, 120, 40, 20 + i); }
        textb(in + 300, y + 238, "Colour", SOFT);
        for (int i = 0; i < 8; i++) { int X = in + 316 + i * 40, s = me.acc == i + 1 || (!me.acc && accent() == accents[i]); if (s) circ(X, y + 282, 17, INK, 255); if (s) circ(X, y + 282, 15, me.dark ? 0x211D29 : 0xF7F5F9, 255); circ(X, y + 282, 12, accents[i], 255); zone(X - 18, y + 264, 36, 36, 30 + i); }
    } else if (p == P_NET) {
        int on = net_online(ip) == 1;
        head(in, y + 40, on ? "You're online" : "Get online", INK);
        if (on) { fmt(b, sizeof b, "This computer's address is %s. Nothing to do here!", ip); text(in, y + 78, b, SOFT); circ(in + 26, y + 150, 26, 0x3E9B50, 255); for (int i = 0; i < 4; i++) { line(in + 15, y + 149 + i, in + 23, y + 157 + i, 0xFFFFFF); line(in + 23, y + 157 + i, in + 38, y + 140 + i, 0xFFFFFF); } }
        else {
            text(in, y + 78, "Plug in a network cable, or look for Wi-Fi.", SOFT);
            if (busy) { static const char *const dots[4] = {"", ".", "..", "..."}; fmt(b, sizeof b, "%s%s", busy < 4 ? "Looking for networks" : "Joining", dots[ticks / 30 % 4]); textb(in, y + 126, b, INK); }
            else if (nethow == 2) {
                int n = wifi_count(); if (n > 5) n = 5;
                for (int i = 0; i < n; i++) {
                    const Bss *q = wifi_net(i); int Y = y + 112 + i * 40, s = sel == i; char nn[34]; netname(q, nn);
                    if (s || hot(in, Y, iw, 36)) rrect(in, Y, iw, 36, 9, s ? mix(accent(), FIELD, 60) : mix(INK, FIELD, 14));
                    for (int k = 0; k < 4; k++) rect(in + 14 + k * 6, Y + 24 - k * 4, 4, 4 + k * 4, q->rssi > -85 + k * 9 ? INK : LINE);
                    text(in + 52, Y + 10, nn[0] ? nn : "(hidden network)", INK); if (!q->locked) text(in + iw - 60, Y + 10, "open", SOFT); else if (q->wpa3) text(in + iw - 60, Y + 10, "WPA3", SOFT); zone(in, Y, iw, 36, 50 + i);
                }
                if (sel >= 0 && wifi_net(sel) && wifi_net(sel)->locked) input(in, y + 312, iw - 132, "Password", wpass, 4, 1);
                if (sel >= 0) btn(in + iw - 118, y + 334, 118, "Join", 41, 1);
            } else btn(in, y + 118, 200, "Look for Wi-Fi", 40, 0);
        }
    } else if (p == P_ROOT) {
        head(in, y + 40, "Protect the system", INK);
        if (root_has()) text(in, y + 78, "The root password is set. You can change it in the Terminal with: passwd", SOFT);
        else {
            text(in, y + 78, "Choose a root password. Tandem asks for it before its own files can be changed.", SOFT);
            input(in, y + 122, iw, "Password, 4 letters or more", pw1, 2, 1); input(in, y + 208, iw, "The same again", pw2, 3, 1);
        }
    } else if (p == P_AGENT) {
        char u[80]; int on = anet_state(u, sizeof u) != 0;
        head(in, y + 40, "Let agents help?", INK); text(in, y + 78, "AI agents on your network can use this computer, but only if you allow it.", SOFT);
        rrect(in, y + 118, iw, 64, 12, mix(INK, FIELD, 12)); textb(in + 20, y + 132, "Agents can find this computer", INK); text(in + 20, y + 154, "They still have to knock, every time.", SOFT); toggle(in + iw - 66, y + 137, on, 45);
        static const char *const pt[3] = {"You click Allow with a real mouse", "Agents can never become root", "You can end it any time in Agent Bridge"};
        for (int i = 0; i < 3; i++) { circ(in + 10, y + 218 + i * 30, 4, accent(), 255); text(in + 28, y + 210 + i * 30, pt[i], INK); }
    } else if (p == P_DONE) {
        fmt(b, sizeof b, me.name[0] ? "You're all set, %s" : "You're all set", me.name); hero(x + (w - herow(b)) / 2 > x + 20 ? x + (w - herow(b)) / 2 : x + 20, y + 74, b, INK);
        static const char *const l[3] = {"Super key", "poj list", "Top right corner"}, *const r[3] = {"opens your apps", "in the Terminal shows more to install", "has quick settings"};
        for (int i = 0; i < 3; i++) { int Y = y + 176 + i * 38, kw = textbw(l[i]) + 24, tw = kw + 12 + textw(r[i]), X = x + (w - tw) / 2; rrect(X, Y - 7, kw, 30, 8, mix(INK, FIELD, 24)); textb(X + 12, Y, l[i], INK); text(X + kw + 12, Y, r[i], SOFT); }
    }
}
static int ease(int t, int n) { if (t >= n) return 256; int q = 256 - t * 256 / n; return 256 - q * q / 256 * q / 256; }     /* fast, then slower */
void setup_draw(void) {
    nhz = 0; prop = 1; night = 0;
    CW = W - 40 < 800 ? W - 40 : 800; CH = 480; CX = (W - CW) / 2; CY = (H - CH) / 2 - 6; if (CY < 70) CY = 70;
    if (busy) redraw = 1;
    if (page == P_HELLO) {
        glass(0, 0, W, H, 0, 0x120E1E, 96); redraw = 1;
        for (int i = 0; i < 34; i++) { int px_ = (i * 337 + (int)(ticks - began) * (1 + i % 3) / 6) % (W + 40) - 20, py = (i * 197) % H + isin((int)(ticks / 3) + i * 40) * 8 / 1024; circ(px_, py, 2 + i % 3, 0xFFFFFF, 26 + i % 4 * 14); }
        u32 t = ticks - began; int k = (int)(t / 170 % 8), f = (int)(t % 170), a = f < 24 ? f * 255 / 24 : f > 146 ? (170 - f) * 255 / 24 : 255, up = f < 24 ? (24 - f) / 2 : 0;
        const char *h = hello[k]; int hx = (W - herow(h)) / 2, hy = H / 2 - 132; hero(hx, hy + up, h, mix(0xFFFFFF, getpx(hx + 20, hy - 4), a));
        const char *s = "Welcome to Tandem"; head((W - headw(s)) / 2, H / 2 - 52, s, 0xE9E4F0);
        btn(W / 2 - 110, H / 2 + 14, 220, "Get started", 1, 1);
        const char *j = disk_live() ? "Just try it" : "Skip setup"; int jw = textw(j); text((W - jw) / 2, H / 2 + 76, j, hot((W - jw) / 2 - 12, H / 2 + 66, jw + 24, 34) ? 0xFFFFFF : 0xC9C2D6); zone((W - jw) / 2 - 12, H / 2 + 66, jw + 24, 34, 3);
        int cx = W / 2 - 24, cy = H - 92; draw_clawd(cx, cy - (t % 300 < 30 ? isin((int)(t % 300) * 4) * 26 / 1024 : 0), 4, (int)(t / (clawd_dejavu ? 120 : 40)), t % 260 < (clawd_dejavu ? 215 : 10), 0);
        if (t > 120) { int w = textw(line_(0)) + 28; rrect(cx + 24 - w / 2, cy - 50, w, 34, 12, 0xFFFFFF); text(cx + 38 - w / 2, cy - 41, line_(0), 0x241F2B); }
        prop = 0; return;
    }
    glass(0, 0, W, H, 0, 0x120E1E, page == P_LOOK ? 0 : 50);
    if (page == P_LOOK) wall_blit();
    int t = (int)(ticks - moved), e = ease(t, 22); if (e < 256) redraw = 1;
    shadow(CX, CY, CW, CH, 20, 70); glass(CX, CY, CW, CH, 20, me.dark ? 0x211D29 : 0xF7F5F9, 236);
    int sv[4]; clip_save(sv); clip(CX + 2, CY, CW - 4, CH - 76);
    if (e < 256 && from != P_HELLO) { int keep = nhz; draw_page(from, CX - dir * e * CW / 256, CY, CW); nhz = keep; }
    draw_page(page, CX + dir * (256 - e) * CW / 256, CY, CW); clip_load(sv);
    /* the row below: back, how far, on */
    int by = CY + CH - 62;
    if (page != P_DONE) btn(CX + 48, by, 100, "Back", 2, 0);
    for (int i = 1; i < PAGES; i++) { int X = W / 2 + (i * 2 - PAGES) * 9, a = i == page; rrect(X - (a ? 9 : 4), by + 16, a ? 18 : 8, 8, 4, a ? accent() : i < page ? mix(accent(), LINE, 120) : LINE); }
    const char *nx = page == P_DONE ? "Start using Tandem" : (page == P_NAME && !nm[0]) || (page == P_ROOT && !root_has() && !pw1[0]) || (page == P_NET && net_online(note + 100) != 1) ? "Skip" : "Continue"; int nw = textbw(nx) + 48; btn(CX + CW - 48 - nw, by, nw, nx, 1, 1);
    if (note[0]) text(CX + 48, by - 26, note, me.dark ? 0xFF9A8F : 0xB3261E);
    /* Clawd walks along the top of the window */
    int w0 = CX + 60 + (CW - 170) * (from == P_HELLO ? page : from) / (PAGES - 1), w1 = CX + 60 + (CW - 170) * page / (PAGES - 1), cx = w0 + (w1 - w0) * (t > 70 ? 70 : t) / 70, walking = t < 70 && w0 != w1; if (walking) redraw = 1;
    int hop = page == P_DONE ? isin((int)(ticks * 5) & 127) * 20 / 1024 : 0; if (page == P_DONE) redraw = 1;
    draw_clawd(cx, CY - 34 - hop, 4, walking ? (int)(ticks / 5) : page == P_ROOT ? 0 : (int)(ticks / 50), page == P_ROOT || ticks % 300 < (clawd_dejavu ? 240 : 10), 0);
    if (!walking) { const char *s = line_(page); int w = textw(s) + 28, bx = cx + 60; if (bx + w > W - 8) bx = cx - w - 12; if (CY > 90) { rrect(bx, CY - 48, w, 34, 12, 0xFFFFFF); text(bx + 14, CY - 39, s, 0x241F2B); } }
    if (page == P_DONE) { int q = (int)(ticks - doneat); if (q < 400) for (int i = 0; i < 90; i++) { int X = (conf[i].x + conf[i].vx * q) / 16, Y = (conf[i].y + conf[i].vy * q + q * q * 3 / 2) / 16; if (Y < H) rect(X, Y, 5 + i % 3, 3 + (q / 6 + i) % 6, conf[i].c); } }
    prop = 0;
}
static void next(void) {
    if (page == P_NAME) { scpy(me.name, nm, sizeof me.name); me_save(); }
    if (page == P_ROOT && !root_has() && pw1[0]) {
        if (agent_input && !agent_full) return;
        if (slen(pw1) < 4) { scpy(note, "Use 4 letters or more.", sizeof note); return; }
        if (scmp(pw1, pw2)) { scpy(note, "The two passwords aren't the same.", sizeof note); return; }
        root_set(pw1); memset(pw1, 0, sizeof pw1); memset(pw2, 0, sizeof pw2);
    }
    if (page == P_DONE) { setup_end(1); return; }
    go(page + 1, 1);
}
static void act(int id) {
    if (id == 1) next();
    else if (id == 2) { if (page > 0) go(page - 1, -1); }
    else if (id == 3) setup_end(!disk_live());
    else if (id >= 10 && id < 15) { set_style(id - 10); me_save(); }
    else if (id == 20 || id == 21) { me.dark = id - 20; me_save(); }
    else if (id >= 30 && id < 38) { me.acc = id - 29; me_save(); }
    else if (id == 40) { busy = 1; note[0] = 0; }
    else if (id == 41 && !agent_input) { busy = 4; note[0] = 0; }
    else if (id >= 50 && id < 56) { sel = id - 50; field = 4; wpass[0] = 0; }
    else if (id == 45) { char u[80]; anet_set(!anet_state(u, sizeof u)); }
    else if (id > 100) field = id - 100;
    redraw = 1;
}
/* Wi-Fi stops everything else for a few seconds: first the picture that says so, then the work */
void setup_tick(void) {
    if (!setup_on || !busy) return;
    if (busy == 1 || busy == 2 || busy == 4 || busy == 5) { busy++; redraw = 1; return; }
    int was = busy; busy = 0; redraw = 1;
    if (was == 3) { if (wifi_ready() && wifi_scan()) { nethow = 2; sel = -1; if (!wifi_count()) { nethow = 0; scpy(note, "No networks found.", sizeof note); } } else scpy(note, wifi_why(), sizeof note); }
    else { const Bss *q = wifi_net(sel); if (!q) return; Bss c = *q; if (wifi_join(c.name, c.len, wpass, 0)) { wifi_joined(); nethow = 0; } else scpy(note, wifi_why(), sizeof note); memset(wpass, 0, sizeof wpass); }
}
void setup_click(int x, int y) { for (int i = nhz - 1; i >= 0; i--) if (x >= hz[i].x && x < hz[i].x + hz[i].w && y >= hz[i].y && y < hz[i].y + hz[i].h) { act(hz[i].id); return; } }
void setup_key(int k) {
    char *v = field == 1 ? nm : field == 2 ? pw1 : field == 3 ? pw2 : field == 4 ? wpass : 0; int cap = field == 1 ? 23 : field == 4 ? 64 : 39;
    if (agent_input && field > 1 && (k == 8 || k == '\t' || (k >= 32 && k < 127))) return;      /* agents don't choose passwords */
    if (k == '\n') { if (page == P_ROOT && field == 2 && pw1[0]) field = 3; else if (page == P_NET && sel >= 0) act(41); else next(); }
    else if (k == '\t') { if (page == P_ROOT) field = field == 2 ? 3 : 2; }
    else if (k == 27) act(page ? 2 : 3);
    else if (v && k == 8) { int n = slen(v); if (n) v[n - 1] = 0; }
    else if (v && k >= 32 && k < 127) { int n = slen(v); if (n < cap) { v[n] = (char)k; v[n + 1] = 0; } }
    redraw = 1;
}

/* ---------------------------------------------------------------- quick settings */
int quick_on;
static int qx, qy; static struct { int x, y, w, h, id; } qh[8]; static int nqh;
static void tile(int x, int y, int w, const char *t, const char *s, int on, int id) {
    int o = hot(x, y, w, 58); rrect(x, y, w, 58, 13, on ? accent() : me.dark ? (o ? 0x4A4555 : 0x3B3645) : o ? 0xE4DFE8 : 0xEFEBF2);
    textb(x + 14, y + 12, t, on ? 0xFFFFFF : INK); text(x + 14, y + 31, s, on ? 0xFFFFFF : SOFT); qh[nqh].x = x; qh[nqh].y = y; qh[nqh].w = w; qh[nqh].h = 58; qh[nqh++].id = id;
}
void quick_draw(void) {
    if (!quick_on) return;
    char ip[16], u[80], b[60]; int w = 332, h = 292, st, pc = battery(&st), on = net_online(ip), ag = anet_state(u, sizeof u) != 0; nqh = 0;
    qx = W - w - 10; qy = top_h() ? top_h() + 8 : H - bot_h() - h - 8; prop = 1; night = 0;
    shadow(qx, qy, w, h, 18, 60); glass(qx, qy, w, h, 18, me.dark ? 0x211D29 : 0xFAF8FB, 226);
    fmt(b, sizeof b, me.name[0] ? "Hi, %s" : "Quick settings", me.name); head(qx + 18, qy + 14, b, INK);
    if (pc >= 0) { fmt(b, sizeof b, st == 2 ? "%d%%, charging" : "%d%%", pc); text(qx + w - 18 - textw(b), qy + 22, b, SOFT); }
    int hw = (w - 46) / 2, y = qy + 56;
    tile(qx + 18, y, hw, "Dark mode", me.dark ? "On" : "Off", me.dark, 1); tile(qx + 28 + hw, y, hw, "Clawd", clawd_on ? "Here" : "Away", clawd_on, 2);
    y += 68; tile(qx + 18, y, hw, "Agents", ag ? "Can find you" : "Hidden", ag, 3); tile(qx + 28 + hw, y, hw, "Network", on == 1 ? ip : on ? "Not connected" : "Connecting...", on == 1, 4);
    y += 74; textb(qx + 18, y, "Colour", SOFT); for (int i = 0; i < 8; i++) { int X = qx + 32 + i * 38; if (me.acc == i + 1 || (!me.acc && accent() == accents[i])) circ(X, y + 36, 15, INK, 255); circ(X, y + 36, 12, accents[i], 255); }
    text(qx + 18, qy + h - 28, "All settings", hot(qx + 10, qy + h - 34, 110, 30) ? accent() : SOFT); prop = 0;
}
int quick_click(void) {                                                      /* 1 if the click was for it */
    if (!quick_on) return 0;
    if (!hot(qx, qy, 332, 292)) { quick_on = 0; redraw = 1; return my < top_h(); }
    for (int i = 0; i < nqh; i++) if (hot(qh[i].x, qh[i].y, qh[i].w, qh[i].h)) {
        int id = qh[i].id; char u[80];
        if (id == 1) { me.dark = !me.dark; me_save(); } if (id == 2) clawd_on = !clawd_on; if (id == 3) anet_set(!anet_state(u, sizeof u)); if (id == 4) { quick_on = 0; win_open(app_find("settings"), "network"); }
    }
    for (int i = 0; i < 8; i++) if (hot(qx + 14 + i * 38, qy + 56 + 142 + 18, 36, 36)) { me.acc = i + 1; me_save(); }
    if (hot(qx + 10, qy + 292 - 34, 110, 30)) { quick_on = 0; win_open(app_find("settings"), 0); }
    redraw = 1; return 1;
}

/* ================================================================ Settings */
static int pane, dpg, bootask; static const char *const pn[] = {"Appearance", "Desktop", "Network", "Agents", "Security", "Updates", "About", "Customize", "Power", "Desktops"}, *const pk[] = {"appearance", "desktop", "network", "agents", "security", "updates", "about", "customize", "power", "desktops"};
static void sw(Win *w, int ox, int oy, int x, int y, int on, int id) { rrect(ox + x, oy + y, 46, 26, 13, on ? accent() : 0xC9C4CE); night = 0; circ(ox + x + (on ? 33 : 13), oy + y + 13, 9, 0xFFFFFF, 255); night = DUSK; addhit(w, x - 6, y - 6, 58, 38, id); }
static void row(int ox, int y, int cw, const char *t, const char *s) { textb(ox + 220, y, t, 0x241F2B); if (s) text(ox + 220, y + 21, s, 0x6A6372); hline(ox + 220, y + 48, cw - 244, 0xE3DEE7); }
/* everything a theme can change with a click; the rest is in theme.txt */
static const struct { const char *k, *t; int d, step, lo, hi; const char *w; } cu[] = {{"corners", "Round corners", 10, 2, 0, 16, 0}, {"dock-size", "Dock size", 48, 4, 24, 80, 0}, {"bar-height", "Top bar height", 28, 2, 20, 60, 0}, {"shadow", "Shadows", 46, 10, 0, 120, 0}, {"clawd-size", "Clawd's size", 4, 1, 2, 9, 0},
    {"dock", "Dock", 0, 0, 0, 0, "dock panel taskbar off"}, {"buttons", "Window buttons", 0, 0, 0, 0, "left right single"}, {"font", "Letters", 0, 0, 0, 0, "smooth mono"}};
static void nothing(const char *s) { (void)s; }
static void custom_draw(Win *w, int ox, int oy, int cw, int y) {
    int X = ox + 220; char b[40]; static const char *const t[5] = {"Neon", "Paper", "Retro", "Minimal", "Giant"};
    for (int i = 0; i < 5; i++) { int bw = textw(t[i]) + 28; button(w, ox, oy, X - ox, y - oy, bw, t[i], 75 + i, 0); X += bw + 8; } y += 46; X = ox + 220;
    for (int i = 0; i < 8; i++) {
        const char *v = theme_get(cu[i].k); text(X, y + 6, cu[i].t, 0x241F2B); int R = cw - 24;
        if (cu[i].w) { if (v[0]) scpy(b, v, sizeof b); else scpy(b, "as the style", sizeof b); button(w, ox, oy, R - 150, y - oy, 150, b, 200 + i * 2, v[0] != 0); }
        else { fmt(b, sizeof b, "%d", v[0] ? katoi(v) : cu[i].d); button(w, ox, oy, R - 150, y - oy, 40, "-", 200 + i * 2, 0); text(ox + R - 75 - textw(b) / 2, y + 6, b, 0x241F2B); button(w, ox, oy, R - 40, y - oy, 40, "+", 201 + i * 2, 0); }
        y += 36;
    }
    y += 8; button(w, ox, oy, 220, y - oy, 160, "Edit theme.txt", 74, 0); button(w, ox, oy, 390, y - oy, 130, "Reset all", 73, 0);
}
static void custom_click(int n) {
    int i = n / 2; char b[24]; if (i > 7) return; const char *v = theme_get(cu[i].k);
    if (cu[i].w) { char l[4][12]; int k = 0, c = 0, at = -1; for (const char *p = cu[i].w; k < 4; p++) { if (*p && *p != ' ') { l[k][c++] = *p; continue; } l[k][c] = 0; if (sieq(l[k], v)) at = k; k++; c = 0; if (!*p) break; } theme_set(cu[i].k, at + 1 >= k ? "" : l[at + 1]); return; }
    int q = (v[0] ? katoi(v) : cu[i].d) + (n & 1 ? cu[i].step : -cu[i].step); if (q < cu[i].lo) q = cu[i].lo; if (q > cu[i].hi) q = cu[i].hi; fmt(b, sizeof b, "%d", q); theme_set(cu[i].k, b);
}
void settings_open(Win *w, const char *arg) { (void)w; if (arg) for (int i = 0; i < 10; i++) if (sieq(arg, pk[i])) pane = i; }
void settings_draw(Win *w, int ox, int oy, int cw, int ch) {
    char b[120], ip[16], u[80]; int X = ox + 220, y = oy + 22;
    rect(ox, oy, 196, ch, 0xF1EDF4); rect(ox + 196, oy, cw - 196, ch, 0xFFFFFF);
    night = 0; circ(ox + 40, oy + 42, 20, accent(), 255); char ini[2] = {me.name[0] ? me.name[0] : 'T', 0}; head(ox + 40 - headw(ini) / 2, oy + 28, ini, 0xFFFFFF); night = DUSK;
    textb(ox + 72, oy + 26, me.name[0] ? me.name : "Tandem", 0x241F2B); text(ox + 72, oy + 44, TANDEM_VERSION, 0x6A6372);
    static const int shown[10] = {0, 9, 1, 7, 8, 2, 3, 4, 5, 6};
    for (int q = 0; q < 10; q++) { int i = shown[q], Y = oy + 78 + q * 38, h = hot(ox + 10, Y, 176, 34); if (pane == i) rrect(ox + 10, Y, 176, 34, 8, accent()); else if (h) rrect(ox + 10, Y, 176, 34, 8, 0xE2DCE6); if (pane == i) textb(ox + 24, Y + 9, pn[i], 0xFFFFFF); else text(ox + 24, Y + 9, pn[i], 0x241F2B); addhit(w, 10, Y - oy, 176, 34, 100 + i); }
    head(X, y, pn[pane], 0x241F2B); y += 48;
    if (pane == 0) {
        textb(X, y, "Mode", 0x6A6372); y += 24; button(w, ox, oy, 220, y - oy, 90, "Light", 70, !me.dark); button(w, ox, oy, 318, y - oy, 90, "Dark", 71, me.dark); y += 46;
        textb(X, y, "Colour", 0x6A6372); y += 38;
        for (int i = 0; i < 8; i++) { int cx = X + 16 + i * 44; if (me.acc == i + 1 || (!me.acc && accent() == accents[i])) { circ(cx, y, 17, 0x8A8494, 255); circ(cx, y, 15, 0xFFFFFF, 255); } night = 0; circ(cx, y, 12, accents[i], 255); night = DUSK; addhit(w, cx - ox - 18, y - oy - 18, 36, 36, 80 + i); }
        y += 36; textb(X, y, "Wallpaper", 0x6A6372); y += 26;
        int n = wall_count(), bw = (cw - 244 - 40) / 5; night = 0;
        for (int i = 0; i < n; i++) { int x = X + i % 5 * (bw + 10), Y = y + i / 5 * 58; u32 a, c; wall_colours(i, &a, &c); if (wallp == i) rrect(x - 3, Y - 3, bw + 6, 40, 8, accent()); grad(x, Y, bw, 34, a, c); night = DUSK; text(x + (bw - textw(wall_name(i))) / 2, Y + 37, wall_name(i), 0x241F2B); night = 0; addhit(w, x - ox, Y - oy, bw, 54, 400 + i); }
        night = DUSK; y += (n + 4) / 5 * 58 + 6;
        textb(X, y, "Palette", 0x6A6372); y += 24; const char *now = theme_get("palette");
        for (int i = -1; i < pal_count(); i++) { u32 bg = 0xFFFFFF, ink = 0x241F2B, ac = accent(); const char *pn_ = i < 0 ? "none" : pal_get(i, &bg, &ink, &ac); int k = i + 1, pw = (cw - 244 - 32) / 5, x = X + k % 5 * (pw + 8), Y = y + k / 5 * 29, me_ = i < 0 ? !now[0] : !scmp(now, pn_); night = 0; if (me_) rrect(x - 2, Y - 2, pw + 4, 28, 8, accent()); rrect(x, Y, pw, 24, 6, i < 0 ? 0xE9E4EE : bg); circ(x + 11, Y + 12, 4, ac, 255); int sv[4]; clip_save(sv); if (Y + 24 > oy + ch) break; clip(x, Y, pw - 3, 24); text(x + 19, Y + 5, pn_, ink); clip_load(sv); night = DUSK; addhit(w, x - ox, Y - oy, pw, 24, 430 + k); }
    } else if (pane == 9) {
        int n = style_count(), per = 5, bw = (cw - 244 - (per - 1) * 10) / per, bh = 58, PP = 25; static int seen = -1; if (seen != style) { seen = style; dpg = style / PP; } if (dpg * PP >= n) dpg = 0;
        for (int i = dpg * PP; i < n && i < (dpg + 1) * PP; i++) { int q_ = i - dpg * PP, x = X + q_ % per * (bw + 10), Y = y - 6 + q_ / per * (bh + 24); if (style == i) { night = 0; rrect(x - 3, Y - 3, bw + 6, bh + 6, 6, accent()); night = DUSK; } style_card(i, x, Y, bw, bh); int l = textw(style_names[i]); text(x + (bw - l) / 2, Y + bh + 5, style_names[i], 0x241F2B); addhit(w, x - ox, Y - oy, bw, bh + 20, 300 + i); }
        int fy = y - 6 + PP / per * (bh + 24) + 6; button(w, ox, oy, 220, fy - oy, 110, dpg ? "< Before" : "More >", 290, 0); fmt(b, sizeof b, "%d desktops. Ctrl and left or right: 4 workspaces.", n); text(X + 126, fy + 6, b, 0x6A6372);
    } else if (pane == 1) {
        row(ox, y, cw, "Clawd", "Your companion on the desktop"); sw(w, ox, oy, cw - 74, y - oy + 6, clawd_on, 40); y += 66;
        row(ox, y, cw, "Apps run on", boot_mode ? "Fixed: Tandem started with one kernel" : app_runtime ? "Mach personality, started by launchd" : "TK native, started by tinit"); if (!boot_mode) button(w, ox, oy, cw - 124, y - oy + 6, 100, "Change", 30 + app_runtime, 0); y += 66;
        row(ox, y, cw, "Setup assistant", "Go through the first start again"); button(w, ox, oy, cw - 124, y - oy + 6, 100, "Start", 72, 0);
    } else if (pane == 2) {
        int on = net_online(ip); fmt(b, sizeof b, on == 1 ? "Online as %s" : on ? "No network card or cable" : "Connecting...", ip); row(ox, y, cw, "Connection", b); if (on >= 0) button(w, ox, oy, cw - 124, y - oy + 6, 100, "Reconnect", 50, 0); y += 66;
        row(ox, y, cw, "Wi-Fi", "In the Terminal: wifi shows the networks");
    } else if (pane == 3) {
        int st = anet_state(u, sizeof u); row(ox, y, cw, "Agents can find this computer", "They still need you to click Allow"); sw(w, ox, oy, cw - 74, y - oy + 6, st != 0, 45); y += 66;
        row(ox, y, cw, "Address", st == 1 || st == 3 ? u : "Off, or waiting for a network"); y += 66; fmt(b, sizeof b, "%u since the start", agent_cmds); row(ox, y, cw, "Commands received", b); y += 66; button(w, ox, oy, 220, y - oy, 170, "Open Agent Bridge", 46, 0); y += 66;
        char who[44]; int full = anet_full(who, sizeof who); if (full) fmt(b, sizeof b, "%s has the whole computer", who); else if (anet_shut()) fmt(b, sizeof b, "You took control back. Agents stay out"); else fmt(b, sizeof b, "%d trusted agent%s may take over", anet_trusted(), anet_trusted() == 1 ? "" : "s"); row(ox, y, cw, "Takeover", b);
        if (full) button(w, ox, oy, cw - 144, y - oy + 6, 120, "Take back", 48, 1); else if (anet_shut()) button(w, ox, oy, cw - 144, y - oy + 6, 120, "Let them in", 49, 0); else if (anet_trusted()) button(w, ox, oy, cw - 144, y - oy + 6, 120, "Trust nobody", 52, 0);
    } else if (pane == 4) {
        row(ox, y, cw, "Root password", root_has() ? "Set. Change it in the Terminal with: passwd" : "Not set. Choose one in the Terminal with: passwd"); y += 66;
        row(ox, y, cw, "Guard", "Checks programs against a list of known malware"); button(w, ox, oy, cw - 124, y - oy + 6, 100, "Open", 47, 0); y += 66; row(ox, y, cw, "System folders", "Only root can change them, and agents can't be root");
    } else if (pane == 5) {
        upd_describe(b, sizeof b); row(ox, y, cw, "This version", b); button(w, ox, oy, cw - 134, y - oy + 6, 110, upd_label(), 60, upd_ready()); y += 66;
        row(ox, y, cw, "Check every day", "Asks GitHub whether there is something new"); sw(w, ox, oy, cw - 74, y - oy + 6, upd_auto, 61); y += 66;
        { static int bs = 9; static u32 bt; if (bs == 9 || ticks - bt > 200) { bs = boot_state(); bt = ticks; }
        row(ox, y, cw, "Start Tandem first", bs == 1 ? "It's at the top of this computer's boot order" : !bs ? "Another system starts first now" : bs == -1 ? "For Tandem installed on a disk" : bs == -2 ? "On a Mac: hold Option at the start, then Control and Return on EFI Boot" : "This computer's firmware doesn't say");
        if (bs == 0 || bs == 1) sw(w, ox, oy, cw - 74, y - oy + 6, bs, 62); y += 66; if (bootask) { bootask = 0; bs = 9; redraw = 1; } }
        if (wifi_built()) { text(X, y, "This Tandem has Wi-Fi files from your own Mac. An update from here", 0xB3261E); text(X, y + 20, "would remove them. Update the stick on your other computer instead.", 0xB3261E); }
    } else if (pane == 8) {
        static const char *const m[3] = {"Automatic", "Always fast", "Always quiet"}; char d[60]; power_describe(d, sizeof d);
        row(ox, y, cw, "Right now", d); y += 66;
        textb(X, y, "How hard it works", 0x241F2B); y += 28; for (int i = 0; i < 3; i++) { int bw = textw(m[i]) + 28; button(w, ox, oy, X - ox, y - oy, bw, m[i], 110 + i, me.power == i); X += bw + 8; } X = ox + 220; y += 44;
        text(X, y, "Automatic: everything for a game, almost nothing when", 0x6A6372); text(X, y + 20, "you're away, and normal in between.", 0x6A6372); y += 62;
        textb(X, y, "Pointer speed", 0x241F2B); int v = me.ptr ? me.ptr : 7; button(w, ox, oy, 220, y - oy + 28, 40, "-", 114, 0); button(w, ox, oy, 220 + 50 + 10 * 22 + 10, y - oy + 28, 40, "+", 115, 0);
        for (int i = 0; i < 10; i++) rrect(X + 50 + i * 22, y + 36, 16, 14, 5, i < v ? accent() : 0xDDD6E3);
        text(X, y + 72, "For the trackpad and mice. Slow moves stay exact, fast ones go far.", 0x6A6372);
    } else if (pane == 7) {
        custom_draw(w, ox, oy, cw, y);
    } else {
        fmt(b, sizeof b, "%s, %s", TANDEM_VERSION, TANDEM_ARCH); row(ox, y, cw, "Tandem OS", b); y += 66; row(ox, y, cw, "Processor", cpu_brand); y += 66; fmt(b, sizeof b, "%u MB", mem_total >> 20); row(ox, y, cw, "Memory", b); y += 66; fmt(b, sizeof b, "%d x %d", W, H); row(ox, y, cw, "Screen", b); y += 66;
        text(X, y, "Free and open source: github.com/tandemos", 0x6A6372);
    }
}
void settings_click(Win *w, int x, int y) {
    int id = hitat(w, x, y); char u[80];
    if (id >= 100 && id < 110) pane = id - 100;
    else if (id >= 200 && id < 240) custom_click(id - 200);
    else if (id == 290) dpg = !dpg;
    else if (id == 73) theme_reset();
    else if (id == 74) { if (!theme_get("corners")[0]) theme_set("corners", "10"); win_open(app_find("notes"), "/Users/clawd/theme.txt"); }
    else if (id >= 75 && id < 80) { static const char *const t[5] = {"neon", "paper", "retro", "minimal", "giant"}; char *a[3] = {"theme", "use", (char *)t[id - 75]}; theme_cmd(3, a, nothing); }
    else if (id >= 10 && id < 15) set_style(id - 10);
    else if (id >= 20 && id < 25) set_wall(id - 20);
    else if (id >= 300 && id < 300 + style_count()) { if (theme_get("palette")[0]) theme_set("palette", ""); set_style(id - 300); me_save(); }
    else if (id >= 400 && id < 400 + wall_count()) set_wall(id - 400);
    else if (id >= 430 && id <= 430 + pal_count()) { u32 a, b, c; theme_set("palette", id == 430 ? "" : pal_get(id - 431, &a, &b, &c)); }
    else if (id == 70 || id == 71) { me.dark = id - 70; me_save(); }
    else if (id >= 80 && id < 88) { me.acc = id - 79; me_save(); }
    else if (id == 30 || id == 31) { app_runtime = !app_runtime; toast("Apps run on", app_runtime ? "Mach/XNU personality via launchd" : "TK native personality via tinit"); }
    else if (id == 50) { char e[80]; net_config("dhcp", e, sizeof e); }
    else if (id == 40) clawd_on = !clawd_on;
    else if (id == 45) anet_set(!anet_state(u, sizeof u));
    else if (id == 46) win_open(app_find("agent"), 0);
    else if (id >= 110 && id < 113) { me.power = id - 110; me_save(); }
    else if (id == 114 || id == 115) { int v = (me.ptr ? me.ptr : 7) + (id == 115 ? 1 : -1); me.ptr = v < 1 ? 1 : v > 10 ? 10 : v; me_save(); }
    else if (id == 48) { if (!agent_input) { anet_esc(); anet_esc(); } }
    else if (id == 49) { if (!agent_input) anet_reopen(); }
    else if (id == 52) { if (!agent_input) anet_forget(); }
    else if (id == 47) win_open(app_find("guard"), 0);
    else if (id == 60) upd_press();
    else if (id == 61) upd_auto = !upd_auto;
    else if (id == 62) { if (!agent_input || agent_full) { if (!boot_first(boot_state() != 1)) toast("The boot order didn't change", "This computer's firmware didn't allow it"); bootask = 1; } }
    else if (id == 72) setup_start();
    redraw = 1;
}
