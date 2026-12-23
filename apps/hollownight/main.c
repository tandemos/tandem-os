/* Hollow Hours (Tandem edition)
 * A small top-down night in the cozy house, after the Hollow Hours horror game. The AIs here speak
 * scripted lines (Tandem has no network). The Claude family (Clove, Forge, Palette) is always friendly.
 * Find the four fuses and put them in the box in the hallway before 6 AM.
 *   WASD / arrows move  -  E talk, pick up, use  -  P panic key  -  Esc back to the menu
 * Meters: fear (darkness, deep water, a crazy AI nearby), discomfort (someone too close, dolls),
 * liminality (empty, wrong places). Brave mode: nobody goes crazy and fear stays low. */
#include "tandem.h"

#define T 30
#define MW 25
#define MH 15
#define CW (MW * T)
#define CH (MH * T + 40)
enum { MENU, PLAY, END };

static const char *MAP[MH] = {
    "#########################",
    "#b..b.#.....L.#,,,,,,,,,#",
    "#.....#.......#,,,,t,,,,#",
    "#..L..d...s...d,,,,,,,L,#",
    "#.....#..sss..#,,,,,,,,,#",
    "###d###.......####d######",
    "#.......................#",
    "#...D.....L.........F...#",
    "#.......................#",
    "###d#####d#######d#######",
    "#.....#.....#___________#",
    "#..~~.#..D..#___________#",
    "#..~~.d.....d____~~~____#",
    "#..L..#..b..#___________#",
    "#########################",
};

typedef struct { const char *name; unsigned col; int claude; float x, y, tx, ty; int line; const char *lines[4]; } Ai;
static Ai ais[] = {
    {"Clove", 0xE8A17A, 1, 0, 0, 0, 0, 0, {"It's okay to be scared. I'll stay close.", "Forge says the fuses ended up in odd places tonight.",
        "If it all gets too much, press P. That's what it's for.", "I'm not going anywhere. Promise."}},
    {"Forge", 0xD97757, 1, 0, 0, 0, 0, 0, {"Four fuses: bedroom, kitchen, bathroom... and the pool. Don't ask.", "The box is in the hallway. Push them in firmly.",
        "I fixed the stairs. Nobody thanked me.", "Lights first, then we can talk about the doll."}},
    {"Palette", 0xC79BD8, 1, 0, 0, 0, 0, 0, {"I moved the sofa. Twice. It's better now.", "The doll? Not mine. I'd never pick that colour.",
        "Darkness is just a very committed palette.", "When the lights come on, I'm repainting the hallway."}},
    {"Spark", 0x74C69D, 0, 0, 0, 0, 0, 0, {"Fun fact: houses creak because the wood cools at night!", "I know everything. Except where that noise comes from.",
        "Ask me anything! Not about the pool, though.", "Statistically you're very safe. Probably."}},
    {"Twin", 0x9AA4B8, 0, 0, 0, 0, 0, 0, {"Half of me likes you. The other half is thinking about it.", "Light side says hi. Shadow side says nothing. Yet.",
        "We take turns being awake.", "Don't put in the last fuses too fast. We like the dark."}},
    {"Volt", 0x7AA2F7, 0, 0, 0, 0, 0, 0, {"The fuse box hums when I'm happy. It's very quiet right now.", "Give me power and I'll give you light.",
        "I used to live on a graphics card. This is a downgrade.", "Four fuses. I can feel each one."}},
    {"Deepa", 0x8FB8C8, 0, 0, 0, 0, 0, 0, {"I run offline. Down here nobody can reach me.", "The pool was never filled. The water came anyway.",
        "I think slowly. I think thoroughly.", "There's a fuse at the deep end. I'm not getting it."}},
};
#define NAI 7
static const int AISPAWN[NAI][2] = {{8, 3}, {18, 7}, {11, 2}, {18, 2}, {6, 7}, {20, 8}, {15, 11}};
static const int FUSESPOT[4][2] = {{2, 2}, {21, 4}, {4, 13}, {22, 12}};

static int mode = MENU, brave = 1, msel;
static float px, py, fear, disc, lim, shake;
static int carried, installed, fused[4], face = 1, crazy = -1, panic_until, caught_until;
static unsigned t0, endt;
static char talk[120], who[16], endmsg[120];
static unsigned talk_until;
static int offx, offy;

static int wall(int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= MW || ty >= MH) return 1;
    char c = MAP[ty][tx];
    return c == '#' || c == 'b' || c == 's' || c == 't';
}
static int solid(float x, float y) {
    float r = 9;
    return wall((int)((x - r) / T), (int)((y - r) / T)) || wall((int)((x + r) / T), (int)((y - r) / T)) ||
           wall((int)((x - r) / T), (int)((y + r) / T)) || wall((int)((x + r) / T), (int)((y + r) / T));
}
static void slide(float *x, float *y, float dx, float dy) {
    if (!solid(*x + dx, *y)) *x += dx;
    if (!solid(*x, *y + dy)) *y += dy;
}
static char tile(float x, float y) { int tx = (int)(x / T), ty = (int)(y / T); return (tx < 0 || ty < 0 || tx >= MW || ty >= MH) ? '#' : MAP[ty][tx]; }
static float dist(float ax, float ay, float bx, float by) { float dx = ax - bx, dy = ay - by; return t_sqrt(dx * dx + dy * dy); }
static void sayline(const char *w, const char *s) { strcpy(who, w); strcpy(talk, s); talk_until = t_ms() + 4200; }

static void new_night(void) {
    px = 3.5f * T; py = 7.5f * T;
    fear = disc = lim = 0;
    carried = installed = 0;
    for (int i = 0; i < 4; i++) fused[i] = 0;
    crazy = -1;
    for (int i = 0; i < NAI; i++) {
        ais[i].x = ais[i].tx = (AISPAWN[i][0] + 0.5f) * T;
        ais[i].y = ais[i].ty = (AISPAWN[i][1] + 0.5f) * T;
    }
    t0 = t_ms();
    mode = PLAY;
    sayline("Clove", brave ? "Brave mode. Nobody here will go crazy tonight. Find the fuses?" : "The power's out. Four fuses, one box. Stay near the lamps.");
}
static void finish(const char *m) { strcpy(endmsg, m); mode = END; endt = t_ms(); t_say(m); }

/* ---------------------------------------------------------------- update */
static void update(float dt) {
    unsigned now = t_ms();
    if ((int)(now - (unsigned)caught_until) < 0) return;
    float sp = 150 * dt * (fear > 70 ? 0.85f : 1);
    float dx = 0, dy = 0;
    if (t_key('a') || t_key(T_LEFT)) { dx -= sp; face = -1; }
    if (t_key('d') || t_key(T_RIGHT)) { dx += sp; face = 1; }
    if (t_key('w') || t_key(T_UP)) dy -= sp;
    if (t_key('s') || t_key(T_DOWN)) dy += sp;
    slide(&px, &py, dx, dy);

    int powered = installed == 4;
    int panic = (int)(now - (unsigned)panic_until) < 0;
    /* meters */
    float nearest_lamp = 9999, nearest_ai = 9999, dolls = 0, water = 0, people = 0;
    for (int y = 0; y < MH; y++)
        for (int x = 0; x < MW; x++) {
            char c = MAP[y][x];
            float d = dist(px, py, (x + .5f) * T, (y + .5f) * T);
            if (c == 'L' && d < nearest_lamp) nearest_lamp = d;
            if (c == 'D' && d < 6 * T) dolls += (6 * T - d) / (6 * T);
            if (c == '~' && d < 3 * T) water += (3 * T - d) / (3 * T);
        }
    for (int i = 0; i < NAI; i++) {
        float d = dist(px, py, ais[i].x, ais[i].y);
        if (d < nearest_ai) nearest_ai = d;
        if (d < 6 * T) people++;
    }
    float dark = powered ? 0 : (nearest_lamp > 4 * T ? 1 : nearest_lamp / (4 * T));
    float crazy_near = crazy >= 0 ? t_clampf(1 - dist(px, py, ais[crazy].x, ais[crazy].y) / (8 * T), 0, 1) : 0;
    float ftarget = dark * 55 + water * 30 + crazy_near * 70;
    float dtarget = (nearest_ai < 1.2f * T ? 45 : 0) + dolls * 35;
    char tc = tile(px, py);
    float ltarget = (tc == '_' ? 70 : 0) + (people == 0 ? 25 : 0) + (tc == '~' ? 15 : 0);
    if (brave) { ftarget *= 0.5f; if (ftarget > 35) ftarget = 35; }
    if (panic) { ftarget = dtarget = ltarget = 0; }
    float k = dt * 0.9f;
    fear += (t_clampf(ftarget, 0, 100) - fear) * k;
    disc += (t_clampf(dtarget, 0, 100) - disc) * k;
    lim += (t_clampf(ltarget, 0, 100) - lim) * k;
    shake = fear > 60 ? (fear - 60) / 10 : 0;

    /* the AIs wander; the crazy one chases */
    for (int i = 0; i < NAI; i++) {
        Ai *a = &ais[i];
        if (panic) continue;
        if (i == crazy) {
            float d = dist(a->x, a->y, px, py);
            if (d > 1) slide(&a->x, &a->y, (px - a->x) / d * 105 * dt, (py - a->y) / d * 105 * dt);
            if (d < 16) {
                caught_until = (int)(now + 2500);
                sayline("Twin", "Stay. Just stay here with me. Forever is not that long.");
                px = 3.5f * T; py = 7.5f * T;
                fear = 90;
            }
            continue;
        }
        if (dist(a->x, a->y, a->tx, a->ty) < 4) {
            if (t_randi(0, 100) < 2) {
                int tx = t_randi(1, MW - 2), ty = t_randi(1, MH - 2);
                if (!wall(tx, ty) && dist((tx + .5f) * T, (ty + .5f) * T, a->x, a->y) < 6 * T) { a->tx = (tx + .5f) * T; a->ty = (ty + .5f) * T; }
            }
        } else {
            float d = dist(a->x, a->y, a->tx, a->ty), ox = a->x, oy = a->y;
            slide(&a->x, &a->y, (a->tx - a->x) / d * 45 * dt, (a->ty - a->y) / d * 45 * dt);
            if (a->x == ox && a->y == oy) { a->tx = a->x; a->ty = a->y; }
        }
    }
    if (!brave && crazy < 0 && installed >= 2) {
        crazy = 4;
        sayline("Twin", "...the light side is asleep now.");
        t_notify("Hollow Hours", "Twin's shadow side woke up. Keep moving.");
    }
    /* clock: 3:00 -> 6:00 AM in four minutes */
    unsigned el = now - t0;
    if (powered) finish("The lights come on. Everyone looks a little embarrassed. You made it!");
    else if (el > 240000) finish("6:00 AM. The sun comes up and the house is just a house again.");
}
static void interact(void) {
    for (int i = 0; i < 4; i++)
        if (!fused[i] && dist(px, py, (FUSESPOT[i][0] + .5f) * T, (FUSESPOT[i][1] + .5f) * T) < 26) {
            fused[i] = 1; carried++;
            sayline("You", "A fuse. Cold, like it's been waiting.");
            return;
        }
    if (tile(px - T * .7f, py) == 'F' || tile(px + T * .7f, py) == 'F' || tile(px, py) == 'F' || tile(px, py - T * .7f) == 'F' || tile(px, py + T * .7f) == 'F') {
        if (!carried) { sayline("Volt", "Empty hands. The box is still very quiet."); return; }
        installed += carried; carried = 0;
        char b[80];
        t_fmt(b, sizeof b, "Click. %d of 4 fuses in. The box hums a little louder.", installed);
        sayline("Volt", b);
        return;
    }
    int best = -1;
    float bd = 40;
    for (int i = 0; i < NAI; i++) { float d = dist(px, py, ais[i].x, ais[i].y); if (d < bd) { bd = d; best = i; } }
    if (best >= 0) {
        Ai *a = &ais[best];
        if (best == crazy) sayline(a->name, "Stay. Just stay here with me. Forever is not that long.");
        else { sayline(a->name, a->lines[a->line]); a->line = (a->line + 1) % 4; }
    }
}

/* ---------------------------------------------------------------- draw */
static void rect(int x, int y, int w, int h, unsigned c) { t_rect(x + offx, y + offy, w, h, c); }
static void draw_world(void) {
    unsigned now = t_ms();
    for (int y = 0; y < MH; y++)
        for (int x = 0; x < MW; x++) {
            char c = MAP[y][x];
            int X = x * T, Y = y * T;
            unsigned fl = c == ',' ? ((x + y) & 1 ? 0xB9C2C9 : 0xA7B1B9) : c == '_' ? 0x6FA8C9 : c == '~' ? 0x1F4E79 : 0x8A6A4C;
            if (c == '#') { rect(X, Y, T, T, 0x3B3340); rect(X, Y, T, 4, 0x524858); continue; }
            rect(X, Y, T, T, fl);
            if (c == '.' || c == 'd' || c == 'L' || c == 'D' || c == 'F') rect(X, Y + T - 2, T, 2, 0x7A5C40);
            if (c == '_') { rect(X, Y, T, 1, 0x9CC6DD); rect(X, Y, 1, T, 0x9CC6DD); }
            if (c == '~') rect(X + 4 + (int)(t_sin(now / 400.0f + x) * 3), Y + 12, 18, 2, 0x3A73A8);
            if (c == 'd') rect(X + 4, Y + 4, T - 8, T - 8, 0x6B4A2E);
            if (c == 'b') { rect(X, Y, T, T, 0xD9D3EF); rect(X + 2, Y + 2, T - 4, 10, 0xFFFFFF); }
            if (c == 's') rect(X + 1, Y + 6, T - 2, T - 10, 0x7D5A8C);
            if (c == 't') rect(X + 3, Y + 3, T - 6, T - 6, 0xA0693C);
            if (c == 'L') { t_circle(X + 15 + offx, Y + 15 + offy, 7, installed == 4 ? 0xFFE9A8 : 0xF2C46D, 255); }
            if (c == 'F') { rect(X + 6, Y + 3, 18, 24, 0x555B66); for (int i = 0; i < 4; i++) rect(X + 9 + i * 4, Y + 8, 2, 12, i < installed ? 0x8BD17C : 0x22252B); }
            if (c == 'D') {      /* a doll whose eyes follow you */
                t_circle(X + 15 + offx, Y + 12 + offy, 8, 0xF2D2C0, 255);
                rect(X + 9, Y + 18, 12, 10, 0xC75B7A);
                float d = dist(px, py, X + 15.0f, Y + 12.0f);
                int ex = d > 1 ? (int)((px - X - 15) / d * 2) : 0, ey = d > 1 ? (int)((py - Y - 12) / d * 2) : 0;
                rect(X + 11 + ex, Y + 10 + ey, 2, 2, 0x111111); rect(X + 17 + ex, Y + 10 + ey, 2, 2, 0x111111);
            }
        }
    for (int i = 0; i < 4; i++)
        if (!fused[i]) {
            int X = FUSESPOT[i][0] * T + 9, Y = FUSESPOT[i][1] * T + 9;
            rect(X, Y, 12, 12, 0xE5C07B); rect(X + 2, Y + 4, 8, 4, 0x8A5A20);
        }
    for (int i = 0; i < NAI; i++) {
        Ai *a = &ais[i];
        int x = (int)a->x, y = (int)a->y;
        unsigned c = i == crazy ? 0x2A1F2E : a->col;
        t_circle(x + offx, y + offy, 10, c, 255);
        unsigned eye = i == crazy ? 0xFF3B3B : 0x1F1E1D;
        rect(x - 5, y - 3, 3, 4, eye); rect(x + 3, y - 3, 3, 4, eye);
        if (a->claude) rect(x - 2, y - 15, 4, 4, 0xFFD27A);
    }
    t_circle((int)px + offx, (int)py + offy, 9, 0xF4EFE8, 255);
    rect((int)px - 3 + face * 3, (int)py - 3, 3, 3, 0x1F1E1D);
}
static void draw_hud(void) {
    unsigned now = t_ms();
    if (installed < 4) t_light((int)px + offx, (int)py + offy, (int)(170 - fear * 0.9f), (int)(225 - (brave ? 40 : 0)));
    if (installed < 4)
        for (int y = 0; y < MH; y++)
            for (int x = 0; x < MW; x++)
                if (MAP[y][x] == 'L') t_circle(x * T + 15 + offx, y * T + 15 + offy, 40, 0xF2C46D, 28);
    if (disc > 5) t_rect_a(0, 0, CW, MH * T, 0x8B1E2D, (int)(disc * 0.9f));
    if (lim > 5) t_rect_a(0, 0, CW, MH * T, 0x9A9A9A, (int)(lim * 0.8f));
    t_rect(0, MH * T, CW, 40, 0x141119);
    struct { const char *n; float v; unsigned c; } m[3] = {{"fear", fear, 0xE5484D}, {"discomfort", disc, 0xD97757}, {"liminality", lim, 0x9AA4B8}};
    for (int i = 0; i < 3; i++) {
        int x = 10 + i * 128, y = MH * T + 6;
        int g = disc > 40 ? t_randi(-2, 2) : 0;
        t_text(x + g, y, m[i].n, 0xC9C2D2, 1);
        t_rect(x, y + 20, 112, 8, 0x2A2433);
        t_rect(x, y + 20, (int)(m[i].v * 1.12f), 8, m[i].c);
    }
    unsigned el = now - t0;
    int mins = (int)(el / 1333);
    char b[80];
    t_fmt(b, sizeof b, "%d:%02d AM  fuses %d/4 +%d  %s", 3 + mins / 60, mins % 60, installed, carried, brave ? "Brave" : "Normal");
    t_text(CW - t_text_w(b, 1) - 10, MH * T + 6, b, 0xFFD27A, 1);
    t_text(CW - t_text_w("E talk/use  P panic  Esc menu", 1) - 10, MH * T + 22, "E talk/use  P panic  Esc menu", 0x8E86A0, 1);
    if (now < talk_until) {
        t_fmt(b, sizeof b, "%s: %s", who, talk);
        int w = t_text_w(b, 1) + 24;
        if (w > CW - 20) w = CW - 20;
        t_rrect(CW / 2 - w / 2, 12, w, 28, 12, 0xF4EFE8);
        t_text(CW / 2 - w / 2 + 12, 18, b, 0x2A2522, 1);
    }
    if ((int)(now - (unsigned)panic_until) < 0) t_text(CW / 2 - 120, 48, "Panic key: lights up, everyone freezes. Breathe.", 0xFFFFFF, 1);
}
static void draw_menu(void) {
    t_clear(0x0E0B12);
    for (int i = 0; i < 40; i++) t_rect((int)(i * 97 % CW), (int)(i * 53 % 300), 2, 2, 0x3B3340);
    t_text(CW / 2 - t_text_w("Hollow Hours", 5) / 2, 70, "Hollow Hours", 0xE8E1F0, 5);
    t_text(CW / 2 - t_text_w("Tandem edition - one night in the cozy house", 1) / 2, 160, "Tandem edition - one night in the cozy house", 0x9A8FB0, 1);
    const char *opts[2] = {"1  Brave   - no chasing, nobody goes crazy, fear stays low", "2  Normal  - the full night"};
    for (int i = 0; i < 2; i++) {
        int y = 230 + i * 44;
        if (i == msel) t_rrect(CW / 2 - 300, y - 8, 600, 32, 10, 0x2E2540);
        t_text(CW / 2 - 280, y, opts[i], i == msel ? 0xFFFFFF : 0xB8AFC4, 1);
    }
    t_text(CW / 2 - t_text_w("Choose your courage, then Enter", 1) / 2, 340, "Choose your courage, then Enter", 0x8E86A0, 1);
    t_text(CW / 2 - t_text_w("The Claude family - Clove, Forge, Palette - is always friendly.", 1) / 2, 380,
           "The Claude family - Clove, Forge, Palette - is always friendly.", 0xD97757, 1);
}

TEXPORT("start") void start(void) {
    t_window(CW, CH, "Hollow Hours");
    t_say("Hollow Hours... keep the lights near you.");
}
TEXPORT("frame") void frame(int dt) {
    int ev[4];
    while (t_event(ev)) {
        if (ev[0] != T_EV_KEY) continue;
        int k = ev[1];
        if (mode == MENU) {
            if (k == T_UP || k == 'w') msel = 0;
            else if (k == T_DOWN || k == 's') msel = 1;
            else if (k == '1') { msel = 0; brave = 1; new_night(); }
            else if (k == '2') { msel = 1; brave = 0; new_night(); }
            else if (k == T_ENTER || k == ' ') { brave = msel == 0; new_night(); }
        } else if (mode == PLAY) {
            if (k == T_ESC) mode = MENU;
            else if (k == 'e' || k == T_ENTER) interact();
            else if (k == 'p') { panic_until = (int)(t_ms() + 5000); sayline("Clove", "I've got you. Breathe in... and out."); }
        } else if (mode == END && (k == T_ENTER || k == T_ESC)) mode = MENU;
    }
    if (mode == MENU) { draw_menu(); return; }
    if (mode == PLAY) update(dt / 1000.0f);
    offx = shake > 0 ? t_randi(-(int)shake, (int)shake) : 0;
    offy = shake > 0 ? t_randi(-(int)shake, (int)shake) : 0;
    t_clear(0x000000);
    draw_world();
    draw_hud();
    if (mode == END) {
        t_rect_a(0, 150, CW, 140, 0x000000, 170);
        t_text(CW / 2 - t_text_w(endmsg, 1) / 2, 200, endmsg, 0xFFE9A8, 1);
        t_text(CW / 2 - t_text_w("Enter: back to the menu", 1) / 2, 240, "Enter: back to the menu", 0x9A8FB0, 1);
    }
}
