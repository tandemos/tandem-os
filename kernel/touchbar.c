/* Tandem OS - Touch Bar: what is on it and what a touch does. It is drawn 1004x30, half the real one's 2008x60, and shown in the
 * Touch Bar app; kernel/efi/probe.c looks for the real one. The idea of a small bar of buttons follows tiny-dfr (Asahi Linux). */
#include "os.h"
#include "net.h"
static int page, vol = 5, muted_note, keys = 1;                               /* keys: function keys (dfr.h); otherwise Tandem's own buttons */
static u32 osd;                             /* until when the volume shows */
static char star[24];                       /* which app the star button opens (its key), or empty */
typedef struct { int x, w, id; } Bt;        /* 1 esc, 2 app list, 3 star, 4 quieter, 5 louder, 6 back, 100+ app */
static Bt bt[MAXAPPS + 8];
static int nbt, pressed, presst;

static int etc(void) { int d = fs_resolve("/etc", 0); return d < 0 ? fs_new(0, "etc", 1, 0) : d; }
static void loadcfg(void) {                                                  /* /etc/touchbar: "star=notes" */
    int f = fs_child(etc(), "touchbar");
    star[0] = 0;
    if (f <= 0 || !fs[f].data) return;
    const char *p = sstr(fs[f].data, "star=");
    keys = !sstr(fs[f].data, "look=apps");
    if (p) { int k = 0; for (p += 5; *p > 32 && k < 23; p++) star[k++] = *p; star[k] = 0; }
}
static void savecfg(void) {
    char b[64]; int d = etc(), f = fs_child(d, "touchbar");
    fmt(b, sizeof b, "star=%s\nlook=%s\n", star, keys ? "keys" : "apps");
    if (f < 0) fs_new(d, "touchbar", 0, b); else fs_set(f, b, slen(b));
}
int tb_star(const char *key) {                                               /* 1 if there is such an app; "" for none */
    if (key[0] && app_find(key) < 0) return 0;
    scpy(star, key, sizeof star); savecfg(); redraw = 1;
    return 1;
}
static void place(int id, int x, int w) { if (nbt < MAXAPPS + 8) bt[nbt++] = (Bt){x, w, id}; }
static void layout(void) {
    nbt = 0;
    if (page) {
        place(6, 0, 56);
        int n = napps, w = n ? (TBW - 64) / n : 0; if (w > 96) w = 96;
        for (int i = 0; i < n; i++) place(100 + i, 64 + i * w, w - 4);
        return;
    }
    place(1, 0, 64); place(2, 72, 112); place(3, 192, 260); place(4, TBW - 312, 72); place(5, TBW - 72, 72);
}
static void label(int x, int w, int y, const char *s) { textc(x + w / 2, y + 7, s, 0xFFFFFF); }
#include "dfr.h"
static void volume(int d) { static int was = 5; if (d) vol += d; else if (vol) { was = vol; vol = 0; } else vol = was; if (vol < 0) vol = 0; if (vol > 10) vol = 10; osd = ticks + 150; redraw = 1; if (!muted_note++) toast("Volume works, sound doesn't yet", "Tandem has no sound driver so far"); }
int tb_look(int k) { static int up; if (!up) { up = 1; loadcfg(); } if (k >= 0) { keys = k; page = 0; savecfg(); redraw = 1; } return keys; }
int tb_config(void) { return dopen(); }
void tb_draw(int ox, int oy) {
    static int up;
    if (!up) { up = 1; loadcfg(); }
    layout();
    rect(ox, oy, TBW, TBH, 0x000000);
    if (keys) { ddraw(ox, oy); return; }
    for (int i = 0; i < nbt; i++) {
        int x = ox + bt[i].x, w = bt[i].w, id = bt[i].id, on = pressed == id && (int)(presst - ticks) > 0, a = id - 100;
        rrect(x, oy + 1, w, TBH - 2, 6, on ? 0x6A6A70 : 0x2F2F33);
        if (id == 1) label(x, w, oy, "esc");
        else if (id == 6) label(x, w, oy, "back");
        else if (id == 2) { for (int k = 0; k < 9; k++) rect(x + 14 + k % 3 * 6, oy + 7 + k / 3 * 6, 4, 4, 0xFFFFFF); text(x + 42, oy + 7, "Apps", 0xFFFFFF); }
        else if (id == 3) {
            int s = star[0] ? app_find(star) : -1;
            text(x + 10, oy + 7, "*", 0xF5C542); textb(x + 11, oy + 7, "*", 0xF5C542);
            if (s >= 0) { draw_icon(s, x + 28, oy + 4, 22); textn(x + 60, oy + 7, apps[s].name, 24, 0xFFFFFF); } else text(x + 28, oy + 7, "Choose your button", 0xB8B8C0);
        } else if (id == 4) label(x, w, oy, "vol -");
        else if (id == 5) label(x, w, oy, "vol +");
        else if (a >= 0 && a < napps) draw_icon(a, x + (w - 24) / 2, oy + 3, 24);
    }
    if (!page) for (int i = 0; i < 10; i++) rrect(ox + TBW - 232 + i * 15, oy + 11, 11, 8, 2, i < vol ? 0xFFFFFF : 0x3A3A40);
}
void tb_press(int x) {
    if (keys) { dpress(x); return; }
    layout();
    for (int i = 0; i < nbt; i++) {
        if (x < bt[i].x || x >= bt[i].x + bt[i].w) continue;
        int id = bt[i].id, a = id - 100;
        pressed = id; presst = (int)ticks + 15; redraw = 1;
        if (id == 1) ui_key(27);
        else if (id == 2) page = 1;
        else if (id == 6) page = 0;
        else if (id == 3) { int s = star[0] ? app_find(star) : -1; win_open(s >= 0 ? s : app_find("touchbar"), 0); }
        else if (id == 4 || id == 5) {
            volume(id == 4 ? -1 : 1);
        } else if (a >= 0 && a < napps) { page = 0; win_open(a, 0); }
        return;
    }
}
void tb_osd(void) {                                                          /* the volume, on the screen for a moment */
    if ((int)(osd - ticks) <= 0) return;
    int x = W / 2 - 110, y = H - 190;
    rrecta(x, y, 220, 52, 14, 0x1E1A22, 225);
    textc(W / 2, y + 8, "Volume", 0xFFFFFF);
    for (int i = 0; i < 10; i++) rrect(x + 20 + i * 18, y + 32, 14, 8, 2, i < vol ? 0xFFFFFF : 0x55505C);
    redraw = 1;
}
static void app_draw(Win *w, int ox, int oy, int cw, int ch) {
    rect(ox, oy, cw, ch, 0xFFFDF8);
    rrect(ox + 8, oy + 12, TBW + 16, TBH + 16, 10, 0x1A1A1C);
    tb_draw(ox + 16, oy + 20);
    static const char *const lk[2] = {"Tandem's buttons", "Function keys"}; prop = 1;
    for (int i = 0; i < 2; i++) { int x = 16 + i * 158; addhit(w, x, 66, 150, 30, 3 + i); rrect(ox + x, oy + 66, 150, 30, 9, keys == i ? accent() : 0xE6E1DA); textc(ox + x + 75, oy + 73, lk[i], keys == i ? 0xFFFFFF : 0x2A2522); }
    if (keys) {
        text(ox + 16, oy + 116, "The keys work like tiny-dfr on Linux, with the same settings file. fn shows the other keys.", 0x5C544C);
        text(ox + 16, oy + 138, DFILE, 0x5C544C); addhit(w, 16, 164, 150, 30, 5); rrect(ox + 16, oy + 164, 150, 30, 9, 0xE6E1DA); textc(ox + 91, oy + 171, "Change the keys", 0x2A2522);
        if (df.bad[0]) text(ox + 182, oy + 171, df.bad, 0xB3261E);
        prop = 0; return;
    }
    oy += 32; prop = 0; textb(ox + 16, oy + 76, "The * button opens:", 0x2A2522);
    addhit(w, 190, 102, 100, 28, 1); rrect(ox + 190, oy + 70, 100, 28, 8, star[0] ? 0xE6E1DA : accent()); textc(ox + 240, oy + 76, "nothing", star[0] ? 0x2A2522 : 0xFFFFFF);
    for (int i = 0; i < napps; i++) {
        int x = 16 + i % 8 * 126, y = 110 + i / 8 * 74, sel = !scmp(apps[i].key, star);
        if (y + 102 > ch) break;
        rrect(ox + x, oy + y, 118, 66, 8, sel ? accent() : 0xF0EBE3);
        draw_icon(i, ox + x + 43, oy + y + 8, 32);
        char n[15]; scpy(n, apps[i].name, sizeof n); textc(ox + x + 59, oy + y + 45, n, sel ? 0xFFFFFF : 0x2A2522);
        addhit(w, x, y + 32, 118, 66, 10 + i);
    }
}
static void app_click(Win *w, int x, int y) {
    if (y >= 20 && y < 20 + TBH) { tb_press(x - 16); return; }
    int id = hitat(w, x, y);
    if (id == 3 || id == 4) tb_look(id - 3); else if (id == 5) { if (dopen() > 0) win_open(app_find("notes"), DFILE); }
    else if (id == 1) tb_star(""); else if (id >= 10 && id - 10 < napps) tb_star(apps[id - 10].key);
}
void tb_register(void) {
    static const App a = {"touchbar", "Touch Bar", 0x2B2B30, TBW + 34, 372, 0, app_draw, app_click, 0, 0, 0, 0, 0, 0};
    if (napps < APP_FOREIGN) apps[napps++] = a;
}
