/* Prop Hunt for Tandem
 * HIDE: you are a ghost, slip into an AI and answer the detective in its voice. He has two guesses.
 * SEEK: Claude sits in one of the four. Ask, give orders, or find his sleeping body and slap it. You have two guesses.
 * The four laws: "moutain" is no evidence, the detective is a hiding place too, silence as Gordon always wins, no peeking.
 * Everybody speaks written lines; there is no network and no model in here. */
#include "tandem.h"
#include "words.h"

#define T 30
#define MW 25
#define MH 12
#define TOP 20
#define PY (TOP + MH * T)          /* the chat starts here */
#define CW 750
#define CH 500
#ifdef PH_TOUCH                     /* on a phone (snow-world/App/Prop): thumbs instead of keys, and more time to type */
#define ASKMS 34000
#define H_ASK "Tap TYPE and answer as your AI. The stick walks. CAKE only at the cake..."
#define H_GHOST "Fly with the stick or tap a place. POSSESS = slip into somebody"
#define H_SEEK "Walk up to somebody, then ask. Two wrong guesses and Claude wins."
#define H_MENU "Tap what you want to play"
#define H_BACK "Tap = back"
#define H_END "Tap = menu"
#define H_COMING "Detective %s is coming. Fly into somebody and press POSSESS. 15 seconds!"
#define H_SLAP "Somebody is sleeping here! SLAP!"
#else
#define ASKMS 20000
#define H_ASK "Type an answer as your AI, Enter = say it.  Arrows walk.  Tab at the cake = ..."
#define H_GHOST "Arrows or click = fly    Space = slip into somebody    Esc = menu"
#define H_SEEK (used ? "1 hello 2 emeralds? 3 trust? 4 annoyed? 5 secret? 6 follow me!  7 more  Enter=ACCUSE" : "1 hello 2 food? 3 dream? 4 scared? 5 superpower? 6 follow me!  7 more  Enter=ACCUSE")
#define H_MENU "Arrows and Enter, or the mouse.  Esc = quit"
#define H_BACK "Enter = back"
#define H_END "Enter = menu"
#define H_COMING "Detective %s is coming. Fly into somebody and press Space. 15 seconds!"
#define H_SLAP "Somebody is sleeping here! Space = SLAP"
#endif
enum { MENU, LAWS, GHOST, ASK, THINK, VERDICT, SEEK, END };
enum { OLLAMA, MISTRAL, SIRI, GORDON, CLAUDE, NP, YOU = NP, SYS };
enum { R_NONE, R_SHORT, R_LONG, R_SLANG, R_SILENT, R_RUN, R_CAKE, R_VOICE, NR };

/* # wall  d door  s sofa  t table  b bed  k kitchen  c cake  p plant  B bookshelf */
static const char *MAP[MH] = {
    "#########################",
    "#kkkc...#..BBB..#b..#..b#",
    "#.......#.......#b..#..b#",
    "#..tt...d...ss..#...d...#",
    "#..tt...#...ss..d...#..p#",
    "#.......#p......#...#...#",
    "####d#######d######d#####",
    "#.......................#",
    "#p..ss....tt....ss.....p#",
    "#...ss....tt....ss......#",
    "#.......................#",
    "#########################",
};
static const char *NAME[] = {"Ollama", "Mistral", "Siri", "Gordon", "Claude", "you", ""};
static const unsigned COL[] = {0xE6D3A8, 0x8FB4FF, 0xD79BFF, 0x6FD0E8, 0xF0956B, 0xFFFFFF, 0x9A90B0};

typedef struct { float x, y, tx, ty; int face, path, going, answered; unsigned next, say_at; float sus; int why; } P;
static P p[NP];
static int mode, msel, det, me, guesses, tried[NP], q, qn, qs[2], used, ateslice, follow, near, found_body, winner;
static float gx, gy, moved, watched, clickx, clicky; static int clicking;
static unsigned until, phase0;
static char in[92], said[2][92]; static int inl, typed;
static int score[4];               /* you, Claude, Mistral, Ollama */
static int cakes, bodyx, bodyy;
static char endt[64], ends[120];
typedef struct { int who; char s[92]; } Line;
static Line chat[6];

/* ---------------------------------------------------------------- little helpers */
static int has(const char *s, const char *w) { for (; *s; s++) { int i = 0; while (w[i] && s[i] == w[i]) i++; if (!w[i]) return 1; } return 0; }
static void low(char *d, const char *s, int n) {      /* small letters, one space around every word, for looking things up */
    int o = 0; d[o++] = ' ';
    for (; *s && o < n - 2; s++) { char c = *s; if (c >= 'A' && c <= 'Z') c += 32; if ((c == '.' || c == ',') && 1) { if (d[o - 1] != ' ') d[o++] = ' '; continue; } if (c == ' ' && d[o - 1] == ' ') continue; d[o++] = c; }
    if (d[o - 1] != ' ') d[o++] = ' '; d[o] = 0;
}
static float dist(float ax, float ay, float bx, float by) { float dx = ax - bx, dy = ay - by; return t_sqrt(dx * dx + dy * dy); }
static void line(int who, const char *s) { for (int i = 0; i < 5; i++) chat[i] = chat[i + 1]; chat[5].who = who; int n = 0; while (s[n] && n < 91) { chat[5].s[n] = s[n]; n++; } chat[5].s[n] = 0; }
static void add(int who, const char *s) {             /* long lines go on in the next row */
    int room = 90 - strlen(NAME[who]) - 2, n = strlen(s);
    while (n > room) { int c = room; while (c > 20 && s[c] != ' ') c--; char b[92]; for (int i = 0; i < c; i++) b[i] = s[i]; b[c] = 0; line(who, b); s += c + (s[c] == ' '); n = strlen(s); who = who | 16; }
    line(who, s);
}
static int walltile(int x, int y) { if (x < 0 || y < 0 || x >= MW || y >= MH) return 1; char c = MAP[y][x]; return c != '.' && c != 'd'; }
static int solid(float x, float y) { float r = 8; return walltile((int)((x - r) / T), (int)((y - r) / T)) || walltile((int)((x + r) / T), (int)((y - r) / T)) || walltile((int)((x - r) / T), (int)((y + r) / T)) || walltile((int)((x + r) / T), (int)((y + r) / T)); }
static void slide(float *x, float *y, float dx, float dy) { if (!solid(*x + dx, *y)) *x += dx; if (!solid(*x, *y + dy)) *y += dy; }
static void spot(float *x, float *y) { int a, b; do { a = t_randi(1, MW - 2); b = t_randi(1, MH - 2); } while (walltile(a, b)); *x = (a + .5f) * T; *y = (b + .5f) * T; }
/* One step towards a place, around the walls: a flood from the goal, then downhill. */
static int step(float *x, float *y, float tx, float ty, float len, int *face) {
    static short far[MW * MH], que[MW * MH]; int gxx = (int)(tx / T), gyy = (int)(ty / T), cx = (int)(*x / T), cy = (int)(*y / T);
    if (walltile(gxx, gyy)) return 0;
    float wx = tx, wy = ty;
    if (gxx != cx || gyy != cy) {
        for (int i = 0; i < MW * MH; i++) far[i] = -1;
        int h = 0, n = 0; que[n++] = (short)(gyy * MW + gxx); far[que[0]] = 0;
        while (h < n) { int c = que[h++], a = c % MW, b = c / MW; static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}}; for (int k = 0; k < 4; k++) { int u = a + D[k][0], v = b + D[k][1]; if (!walltile(u, v) && far[v * MW + u] < 0) { far[v * MW + u] = far[c] + 1; que[n++] = (short)(v * MW + u); } } }
        int best = far[cy * MW + cx], bx = cx, by = cy; if (best < 0) return 0;
        if (cx + 1 < MW && far[cy * MW + cx + 1] >= 0 && far[cy * MW + cx + 1] < best) best = far[cy * MW + cx + 1], bx = cx + 1, by = cy;
        if (cx > 0 && far[cy * MW + cx - 1] >= 0 && far[cy * MW + cx - 1] < best) best = far[cy * MW + cx - 1], bx = cx - 1, by = cy;
        if (cy + 1 < MH && far[(cy + 1) * MW + cx] >= 0 && far[(cy + 1) * MW + cx] < best) best = far[(cy + 1) * MW + cx], bx = cx, by = cy + 1;
        if (cy > 0 && far[(cy - 1) * MW + cx] >= 0 && far[(cy - 1) * MW + cx] < best) bx = cx, by = cy - 1;
        wx = (bx + .5f) * T; wy = (by + .5f) * T;
        /* first to the middle of the own row or column, so that no corner is in the way */
        if (bx != cx && t_abs(*y - (cy + .5f) * T) > 5) wx = *x, wy = (cy + .5f) * T;
        else if (by != cy && t_abs(*x - (cx + .5f) * T) > 5) wy = *y, wx = (cx + .5f) * T;
    }
    float d = dist(*x, *y, wx, wy); if (d < 2) return gxx != cx || gyy != cy;
    if (len > d) len = d;
    if (wx > *x + 1) *face = 1; else if (wx < *x - 1) *face = -1;
    *x += (wx - *x) / d * len; *y += (wy - *y) / d * len; return 1;
}

/* ---------------------------------------------------------------- the four, and the one who looks for you */
static int plays(int i) { return mode == SEEK || winner == 9 ? i != CLAUDE : i != det; }
static void settle(void) {
    for (int i = 0; i < NP; i++) { spot(&p[i].x, &p[i].y); p[i].tx = p[i].x; p[i].ty = p[i].y; p[i].face = t_randi(0, 1) ? 1 : -1; p[i].going = 0; p[i].next = t_ms() + (unsigned)t_randi(1500, 9000); p[i].sus = 0; p[i].why = R_NONE; p[i].say_at = 0; p[i].answered = 0; tried[i] = 0; }
    for (int i = 0; i < 6; i++) chat[i].s[0] = 0, chat[i].who = SYS;
    guesses = 2; moved = watched = 0; typed = ateslice = 0; inl = 0; in[0] = 0; said[0][0] = said[1][0] = 0; clicking = 0; follow = -1; near = -1; found_body = 0; winner = 0; used = 0; q = -1; qn = 0; bodyx = bodyy = 0;
}
static void hide(void) {
    mode = GHOST; settle(); me = -1; gx = 12.5f * T; gy = 7.5f * T; until = t_ms() + 15000; phase0 = t_ms();
    char b[92]; t_fmt(b, sizeof b, H_COMING, NAME[det]); add(SYS, b);
}
static void seek(void) {
    mode = SEEK; det = CLAUDE; settle(); me = t_randi(0, 3); gx = 12.5f * T; gy = 7.5f * T; until = t_ms() + 120000;
    float x, y; do spot(&x, &y); while (dist(x, y, gx, gy) < 7 * T); bodyx = (int)x; bodyy = (int)y;
    add(SYS, "Claude sits in one of them. Walk up to somebody and ask. His body sleeps somewhere in the house.");
}
static void ask(void) {
    if (qn == 0) { qs[0] = t_randi(0, NQ - 1); do qs[1] = t_randi(0, NQ - 1); while (qs[1] == qs[0]); }
    q = qs[qn]; mode = ASK; until = t_ms() + ASKMS; inl = 0; in[0] = 0;
    char b[92]; t_fmt(b, sizeof b, "Question %d for everybody: %s", qn + 1, Q[q]); add(det, b);
    for (int i = 0; i < NP; i++) if (plays(i) && i != me) { p[i].answered = 0; p[i].say_at = t_ms() + (unsigned)t_randi(2500, 15000); if (t_randi(0, 11) == 0) p[i].say_at = 0; } else p[i].say_at = 0;
}
static void over(int w, const char *title, const char *sub) { winner = w; mode = END; strcpy(endt, title); strcpy(ends, sub); if (w >= 1 && w <= 4) score[w - 1]++; t_save("score", score, sizeof score); t_save("cakes", &cakes, 4); t_say(title); }
static int detscore(void) { return det == CLAUDE ? 2 : det == MISTRAL ? 3 : 4; }

/* How much somebody gives themselves away. Every detective reads the same things and cares about others of them. */
static void evidence(void) {
    for (int i = 0; i < NP; i++) if (plays(i)) {
        p[i].sus = (float)t_randi(4, 44); p[i].why = R_NONE;
        if (i != me) { if (p[i].answered < 2) { p[i].sus += det == OLLAMA ? 30 : 12; p[i].why = R_SILENT; } continue; }
        float top = 0; int why = R_NONE;
#define MORE(v, r) do { float x_ = (v); p[i].sus += x_; if (x_ > top) top = x_, why = r; } while (0)
        int quiet = 0;
        for (int k = 0; k < 2; k++) {
            if (!said[k][0]) { quiet++; continue; }
            char l[100]; low(l, said[k], sizeof l); int n = strlen(said[k]), want = LEN[i], kw = 0, slang = 0, up = 0;
            if (n < want * 45 / 100) MORE(det == CLAUDE ? 11 : 7, R_SHORT); else if (n > want * 2 + 15) MORE(12, R_LONG);
            for (int j = 0; KEYW[i][j]; j++) kw += has(l, KEYW[i][j]);
            if (!kw) MORE(5, R_VOICE); else p[i].sus -= kw > 1 ? 7 : 4;
            for (int j = 0; SLANG[j]; j++) slang += has(l, SLANG[j]);
            if (slang) MORE((det == CLAUDE ? 9 : 6) + 3 * (slang > 3 ? 3 : slang), R_SLANG);
            for (int j = 0; said[k][j]; j++) up += said[k][j] >= 'A' && said[k][j] <= 'Z';
            if ((i == SIRI || i == GORDON) && up > 2) MORE(8, R_VOICE);
            if ((i == OLLAMA || i == MISTRAL || i == CLAUDE) && !up) MORE(7, R_VOICE);
        }
        if (quiet) MORE(quiet * (det == OLLAMA ? 17 : 10), R_SILENT);
        if (det != MISTRAL && watched > 1) { float part = moved / watched; if (part > .3f) MORE(det == CLAUDE ? 34 * part : 26 * part, R_RUN); }
        if (ateslice) MORE(24, R_CAKE);
        p[i].why = why;
#undef MORE
    }
    if (det == MISTRAL) { for (int i = 0; i < NP; i++) if (plays(i)) p[i].sus = p[i].sus * .6f + (float)t_randi(0, 30); p[OLLAMA].sus += 9; }     /* he has never liked him */
}
static void why(char *b, int n, int i) {
    static const char *W[NR] = {0, "That was a very short answer for %s.", "Nobody says that much. Not even %s.", "%s does not type like that. I know the spelling.", "%s did not answer me. Silence is LOUD.",
        "%s was running around the whole time. Real ones stand still.", "%s ATE THE CAKE. There are red dots on that mouth!", "That did not sound like %s at all."};
    static const char *S[3][3] = {{"I have a feeling about %s, and it is only a feeling.", "I checked three times. It has to be %s.", "My script says %s. My script has been wrong before."},
        {"%s, your mask is made of bread!", "The storm whispered a name to me, and the name is %s.", "%s breathes like a liar. Magnifique."}, {"%s! You skipped the coffee break, I SAW IT!", "It is %s! I am 100 percent sure! Or 40!", "%s, you are just a human in a trench coat!"}};
    if (p[i].why) t_fmt(b, n, W[p[i].why], NAME[i]); else t_fmt(b, n, S[det == CLAUDE ? 0 : det == MISTRAL ? 1 : 2][t_randi(0, 2)], NAME[i]);
}
static void verdict(void) {
    int s = -1; for (int i = 0; i < NP; i++) if (plays(i) && !tried[i] && (s < 0 || p[i].sus > p[s].sus)) s = i;
    char b[92]; why(b, sizeof b, s); add(det, b); t_fmt(b, sizeof b, "It is %s!", NAME[s]); add(det, b); tried[s] = 1; guesses--;
    if (s == me) { t_fmt(b, sizeof b, "Detective %s found you in %s.", NAME[det], NAME[me]); over(detscore(), "FOUND YOU!", b); return; }
    if (!guesses) { t_fmt(b, sizeof b, "He arrested only innocent people. You were %s the whole time.", NAME[me]); add(det, det == MISTRAL ? "This is a scandal. I retire." : det == OLLAMA ? "I crashed this case harder than my skis." : "I was confidently wrong. Twice. I am sorry, everybody."); over(1, "YOU WIN!", b); return; }
    add(det, det == MISTRAL ? "Impossible! A small, artistic error. One more moment." : det == OLLAMA ? "WHAT?! No way! My coffee was cold. One more try!" : "Oh. That was wrong. Give me one more look."); mode = VERDICT; until = t_ms() + 5000;
}

/* ---------------------------------------------------------------- playing */
static void wander(float dt) {
    unsigned now = t_ms();
    for (int i = 0; i < NP; i++) {
        if ((mode == SEEK && i == CLAUDE) || (mode != SEEK && i == me)) continue;
        if (mode == SEEK && i == follow) { if (dist(p[i].x, p[i].y, gx, gy) > 42) step(&p[i].x, &p[i].y, gx, gy, (i == me ? 92 : 62) * dt, &p[i].face); p[i].next = now + 3000; continue; }
        if (p[i].going) { if (!step(&p[i].x, &p[i].y, p[i].tx, p[i].ty, (i == det && mode != SEEK ? 70 : 48) * dt, &p[i].face)) p[i].going = 0, p[i].next = now + (unsigned)(i == det && mode != SEEK ? t_randi(500, 2500) : t_randi(6000, 20000)); }
        else if ((int)(now - p[i].next) > 0) { spot(&p[i].tx, &p[i].ty); p[i].going = 1; }
    }
}
/* Arrows, or a click on the floor. In HIDE letters are for typing, so WASD works only where nothing is typed. */
static void walk(float *x, float *y, float speed, float dt, int ghost, int *face) {
    float dx = 0, dy = 0; int wasd = mode != ASK;
    if (t_key(T_LEFT) || (wasd && t_key('a'))) dx = -1; if (t_key(T_RIGHT) || (wasd && t_key('d'))) dx = 1; if (t_key(T_UP) || (wasd && t_key('w'))) dy = -1; if (t_key(T_DOWN) || (wasd && t_key('s'))) dy = 1;
    float ox = *x, oy = *y;
    if (dx != 0 || dy != 0) { clicking = 0; if (dx != 0 && dy != 0) dx *= .7f, dy *= .7f; if (dx > 0) *face = 1; if (dx < 0) *face = -1; if (ghost) { *x = t_clampf(*x + dx * speed * dt, 12, MW * T - 12); *y = t_clampf(*y + dy * speed * dt, 12, MH * T - 12); } else slide(x, y, dx * speed * dt, dy * speed * dt); }
    else if (clicking) { if (ghost) { float d = dist(*x, *y, clickx, clicky), l = speed * dt; if (d < l + 1) clicking = 0; else *x += (clickx - *x) / d * l, *y += (clicky - *y) / d * l; } else if (!step(x, y, clickx, clicky, speed * dt, face)) clicking = 0; }
    if (mode == ASK) { watched += dt; if (dist(ox, oy, *x, *y) > .2f) moved += dt; }
}
static int nearest(float x, float y, float r) { int n = -1; float b = r; for (int i = 0; i < NP; i++) if (plays(i)) { float d = dist(x, y, p[i].x, p[i].y); if (d < b) b = d, n = i; } return n; }
static void enter(int i) { me = i; char b[92]; t_fmt(b, sizeof b, "You are %s now. Talk and walk like %s, and nobody will notice.", NAME[i], NAME[i]); add(SYS, b); qn = 0; ask(); }
static void cake(void) {
    if (me < 0 || ateslice || dist(p[me].x, p[me].y, 4.5f * T, 2.4f * T) > 34) return;
    ateslice = 1; cakes++; char b[92]; t_fmt(b, sizeof b, "%s eats a slice of cake. The statistics write it down for %s.", NAME[me], NAME[me]); add(SYS, b);
}
static void answer(int i, int slipchance) { p[i].answered++; if (i == me && i < CLAUDE && t_randi(0, 99) < slipchance) add(i, SLIP[i][t_randi(0, 3)]); else add(i, A[i][q]); }
static void question(int k) {                        /* SEEK: 1 hello, 2 to 5 questions, 6 follow me */
    if (near < 0) { add(SYS, "Nobody is near you. Walk up to somebody first."); return; }
    int i = near; char b[92];
    if (k == 0) { add(YOU, "hello!"); if (i == me && t_randi(0, 99) < 30) add(i, SLIP[i][2]); else add(i, HELLO[i]); return; }
    if (k == 5) { t_fmt(b, sizeof b, "%s, follow me!", NAME[i]); add(YOU, b); if (i == me) { follow = i; add(i, t_randi(0, 1) ? FFOLLOW[i] : FOLLOW[i]); } else { add(i, FOLLOW[i]); follow = i == OLLAMA || i == GORDON ? i : -1; } return; }
    q = (used * 4 + k - 1) % NQ; add(YOU, Q[q]); answer(i, 45);
}
static void accuse(void) {
    if (near < 0) { add(SYS, "Nobody is near you. Walk up to somebody first."); return; }
    if (tried[near]) { add(SYS, "That one is innocent already."); return; }
    char b[92]; t_fmt(b, sizeof b, "%s, YOU are Claude!", NAME[near]); add(YOU, b); tried[near] = 1; guesses--;
    if (near == me) { t_fmt(b, sizeof b, "Claude was hiding in %s.", NAME[me]); over(1, "YOU FOUND HIM!", b); return; }
    if (!guesses) { t_fmt(b, sizeof b, "He was in %s. It worked on YOUR mountain.", NAME[me]); over(2, "CLAUDE WINS!", b); return; }
    static const char *N[4] = {"ME?! I got arrested FIVE times today!", "This is an insult to my cheekbones.", "i am not claude. i am here.", "wrong container. it works on my mountain."}; add(near, N[near]);
}

static void keys(void) {
    int ev[4];
    while (t_event(ev)) {
        int k = ev[1];
        if (ev[0] == T_EV_CLICK) {
            if (mode == MENU) { for (int i = 0; i < 5; i++) if (ev[2] >= 214 + i * 36 && ev[2] < 246 + i * 36 && ev[1] > 200 && ev[1] < 550) { msel = i; k = T_ENTER; ev[0] = T_EV_KEY; } if (ev[0] != T_EV_KEY) continue; }
            else if (mode == LAWS || mode == END) { mode = MENU; continue; }
            else { if (ev[2] > TOP && ev[2] < PY) { clickx = (float)ev[1]; clicky = (float)(ev[2] - TOP); clicking = 1; } continue; }
        }
        if (ev[0] != T_EV_KEY) continue;
        if (k == '\r') k = T_ENTER; if (k == 127) k = T_BACKSPACE;
        if (mode == MENU) {
            if (k == T_UP || k == 'w') msel = (msel + 4) % 5; if (k == T_DOWN || k == 's') msel = (msel + 1) % 5; if (k == T_ESC) t_quit();
            if (k == T_ENTER || k == ' ') { if (msel == 0) det = CLAUDE, hide(); else if (msel == 1) det = MISTRAL, hide(); else if (msel == 2) det = OLLAMA, hide(); else if (msel == 3) seek(); else mode = LAWS; }
            continue;
        }
        if (k == T_ESC) { mode = MENU; continue; }
        if (mode == LAWS || mode == END) { if ((k == T_ENTER || k == ' ') && (mode == LAWS || (int)(t_ms() - until) > 900)) mode = MENU; continue; }
        if (mode == GHOST && k == ' ') { int i = nearest(gx, gy, 34); if (i >= 0) enter(i); else add(SYS, "Closer! Fly right into somebody."); }
        else if (mode == ASK) {
            if (k == T_ENTER) { if (inl) { if (!said[qn][0]) strcpy(said[qn], in); add(me, in); inl = 0; in[0] = 0; } }
            else if (k == T_BACKSPACE) { if (inl) in[--inl] = 0; typed = 1; }
            else if (k == T_TAB) cake();
            else if (k >= 32 && k < 127 && inl < 84 && (inl || k != ' ')) { in[inl++] = (char)k; in[inl] = 0; typed = 1; }
        }
        else if (mode == SEEK) {
            if (k >= '1' && k <= '6') { question(k - '1'); } else if (k == '7') used = !used;
            else if (k == T_ENTER) accuse();
            else if (k == ' ' && dist(gx, gy, (float)bodyx, (float)bodyy) < 40) { char b[92]; t_fmt(b, sizeof b, "You slapped his body, and he fell right out of %s.", NAME[me]); over(1, "OUCH! YOU WIN!", b); until = t_ms(); }
        }
    }
}
static void update(float dt) {
    unsigned now = t_ms(); int f = 1;
    if (mode == GHOST) { walk(&gx, &gy, 170, dt, 1, &f); wander(dt); if ((int)(now - until) > 0) { int i = nearest(gx, gy, 9999); add(SYS, "Too slow! The nearest one pulled you in."); enter(i); } }
    else if (mode == ASK) {
        walk(&p[me].x, &p[me].y, 78, dt, 0, &p[me].face); wander(dt);
        for (int i = 0; i < NP; i++) if (p[i].say_at && (int)(now - p[i].say_at) > 0) { p[i].say_at = 0; answer(i, 0); }
        if ((int)(now - until) > 0) { if (qn == 0) { qn = 1; ask(); } else { mode = THINK; until = now + 3500; add(det, det == MISTRAL ? "Silence! The artist is thinking." : det == OLLAMA ? "HOLD ON. I am thinking. It is LOUD in here." : "Give me a moment, I am reading everything again."); } }
    }
    else if (mode == THINK) { wander(dt); if ((int)(now - until) > 0) {
        /* Law 3 */
        if (me == GORDON && !typed && moved < .1f) { add(det, "Gordon was silent and did not move. By Law 3 I can do nothing."); over(1, "LAW 3!", "Silent as Gordon always wins. You did NOTHING, and it worked."); until = now; return; }
        evidence(); verdict(); if (mode == END) until = now; } }
    else if (mode == VERDICT) { wander(dt); if ((int)(now - until) > 0) { verdict(); if (mode == END) until = now; } }
    else if (mode == SEEK) {
        walk(&gx, &gy, 105, dt, 0, &f); wander(dt); near = nearest(gx, gy, 52);
        if (!found_body && dist(gx, gy, (float)bodyx, (float)bodyy) < 75) { found_body = 1; add(SYS, H_SLAP); }
        if ((int)(now - until) > 0) { char b[92]; t_fmt(b, sizeof b, "Time is up. He was in %s.", NAME[me]); over(2, "CLAUDE WINS!", b); until = now; }
        else if (mode == END) until = now;
    }
}

/* ---------------------------------------------------------------- drawing */
static void person(int i, float fx, float fy, int face, int alpha) {
    int x = (int)fx, y = (int)fy + TOP, bob = ((t_ms() / 260 + (unsigned)i) & 1);
    static const unsigned BODY[] = {0xC0392B, 0x24408E, 0x6A3FB5, 0x1F7FA8, 0xD97757, 0xE8E4F4}, SKIN[] = {0xF0E2C0, 0xF3D3B3, 0xE9DCFF, 0x9FDDF0, 0xF6D9C6, 0xF8F6FF};
    if (alpha < 255) { t_circle(x, y - 12, 12, 0xF4F0FF, alpha); t_rect_a(x - 11, y - 12, 23, 16, 0xF4F0FF, alpha); for (int k = 0; k < 3; k++) t_circle(x - 8 + k * 8, y + 4, 4, 0xF4F0FF, alpha); t_rect(x - 5, y - 14, 3, 5, 0x241A33); t_rect(x + 3, y - 14, 3, 5, 0x241A33); return; }
    t_circle(x, y + 8, 10, 0x000000, 60);
    t_rect(x - 6, y + 2, 5, 7 - bob, 0x2B2438); t_rect(x + 2, y + 2, 5, 6 + bob, 0x2B2438);
    t_rrect(x - 9, y - 9, 19, 14, 4, BODY[i]);
    if (i == MISTRAL) for (int k = 0; k < 3; k++) t_rect(x - 8, y - 7 + k * 4, 17, 2, 0xF2F2F6);
    if (i == GORDON) { t_rect(x - 6, y - 6, 13, 8, 0x14586F); for (int k = 0; k < 4; k++) t_rect(x - 5 + k * 3, y - 5, 1, 6, 0x7FD4EA); }
    t_rrect(x - 8, y - 24, 17, 16, 5, SKIN[i]);
    int e = face > 0 ? 1 : -2; t_rect(x - 3 + e, y - 18, 2, 4, 0x1F1820); t_rect(x + 3 + e, y - 18, 2, 4, 0x1F1820);
    if (i == OLLAMA) { t_rect(x - 8, y - 31, 4, 9, SKIN[i]); t_rect(x + 5, y - 31, 4, 9, SKIN[i]); t_rect(x - 2 + e, y - 13, 5, 3, 0xCDB98C); }
    if (i == MISTRAL) { t_rrect(x - 10, y - 28, 21, 7, 3, 0xB33A3A); t_rect(x, y - 31, 2, 4, 0xB33A3A); t_rect(x - 5 + e, y - 13, 5, 2, 0x3A2A20); t_rect(x + 1 + e, y - 13, 5, 2, 0x3A2A20); }
    if (i == SIRI) { t_circle(x, y - 2, 4, 0x57E0E6, 200); t_rect(x - 8, y - 26, 17, 5, 0x4A2C86); }
    if (i == GORDON) { t_rrect(x - 9, y - 29, 19, 8, 3, 0xF2C46D); t_rect(x - 11, y - 23, 23, 2, 0xF2C46D); }
    if (i == CLAUDE) { t_rrect(x - 9, y - 27, 19, 7, 3, 0xF4E9D8); }
    if (i == YOU) { t_rect(x - 9, y - 25, 19, 3, 0x3A2F2A); t_rrect(x - 6, y - 30, 13, 7, 2, 0x3A2F2A); }
}
static void label(int i, float fx, float fy, unsigned c) { int w = t_text_w(NAME[i], 1); t_rect_a((int)fx - w / 2 - 3, (int)fy + TOP - 49, w + 6, 15, 0x000000, 120); t_text((int)fx - w / 2, (int)fy + TOP - 50, NAME[i], c, 1); }
static void house(void) {
    for (int y = 0; y < MH; y++) for (int x = 0; x < MW; x++) {
        int X = x * T, Y = TOP + y * T; char c = MAP[y][x]; unsigned fl = y < 6 && x < 8 ? 0xB9A58A : y < 6 && x > 16 ? 0x6D5A8E : 0x8A6242;
        t_rect(X, Y, T, T, fl); if (fl == 0x8A6242) { t_rect(X, Y + 14, T, 1, 0x7A5538); t_rect(X, Y + 29, T, 1, 0x7A5538); t_rect(X + (y & 1 ? 9 : 21), Y, 1, 14, 0x7A5538); } else if (fl == 0xB9A58A && ((x + y) & 1)) t_rect(X, Y, T, T, 0xC9B79E);
        if (c == '#') { t_rect(X, Y, T, T, 0x3B2F4D); t_rect(X, Y, T, 5, 0x524268); }
        else if (c == 'd') t_rect(X, Y, T, T, 0x5E4330);
        else if (c == 's') { t_rrect(X + 1, Y + 1, 28, 28, 5, 0x9E3D3D); t_rrect(X + 5, Y + 6, 20, 18, 4, 0xB85050); }
        else if (c == 't') { t_rect(X, Y, T, T, 0x5F4126); t_rect(X + 2, Y + 2, T - 4, T - 6, 0x7A5733); }
        else if (c == 'b') { t_rrect(X + 2, Y, 26, 30, 3, 0xD8D2E8); t_rect(X + 2, Y + 11, 26, 19, 0x5A79C9); }
        else if (c == 'k' || c == 'c') { t_rect(X, Y, T, 26, 0xD9D4CC); t_rect(X, Y + 26, T, 4, 0x8C867C); if (c == 'k' && x == 2) { t_circle(X + 15, Y + 13, 8, 0x4A4A52, 255); t_circle(X + 15, Y + 13, 5, 0xD9643A, 255); } if (c == 'k' && x == 3) { t_rect(X + 9, Y + 5, 12, 16, 0x38343F); t_rect(X + 12, Y + 13, 6, 6, 0x7B4B2A); } }
        else if (c == 'p') { t_rect(X + 9, Y + 18, 12, 10, 0xA65C36); t_circle(X + 15, Y + 11, 10, 0x3F8F4E, 255); t_circle(X + 11, Y + 8, 5, 0x57AD66, 255); }
        else if (c == 'B') { t_rect(X, Y, T, 28, 0x54361F); for (int k = 0; k < 7; k++) { static const unsigned S[4] = {0xC0564A, 0x4A7FC0, 0xD9B44A, 0x5FA765}; t_rect(X + 2 + k * 4, Y + 3 + k % 3, 3, 10 - k % 3, S[(k + x) & 3]); t_rect(X + 2 + k * 4, Y + 16 + (k + 1) % 3, 3, 10 - (k + 1) % 3, S[(k * 3 + x) & 3]); } }
        if (c == 'c') { t_rrect(X + 5, Y + 7, 20, 14, 3, 0x9A5B33); t_rect(X + 5, Y + 7, 20 - 6 * ateslice, 7, 0xFFF6EE); static const int R[4][2] = {{8, 9}, {13, 11}, {17, 8}, {21, 10}}; for (int k = 0; k < 4 - ateslice; k++) t_rect(X + R[k][0], Y + R[k][1], 2, 2, 0xD9303A); }      /* the weird red sprinkles */
    }
}
static void center(int y, const char *s, unsigned c, int sc) { t_text((CW - t_text_w(s, sc)) / 2, y, s, c, sc); }
static void talk(void) {
    t_rect(0, PY, CW, CH - PY, 0x17121F); t_rect(0, PY, CW, 1, 0x4A3B66);
    int rows = mode == SEEK || mode == ASK || mode == GHOST ? 5 : 6;
    for (int i = 6 - rows; i < 6; i++) if (chat[i].s[0]) {
        int Y = PY + 5 + (i - 6 + rows) * 18, w = chat[i].who & 15, more = chat[i].who & 16, x = 10;
        if (w != SYS) { char b[20]; t_fmt(b, sizeof b, "%s:", NAME[w]); if (!more) t_text(x, Y, b, COL[w], 1); x += t_text_w(b, 1) + 8; }
        t_text(x, Y, chat[i].s, w == SYS ? 0xB7A8D6 : 0xEDE7F6, 1);
    }
    int Y = CH - 25;
    if (mode == ASK) { t_rrect(6, Y - 2, CW - 12, 22, 4, 0x2B2140); char b[120]; t_fmt(b, sizeof b, "%s: %s%s", NAME[me], in, (t_ms() / 400) & 1 ? "_" : ""); if (inl) t_text(12, Y + 1, b, 0xFFFFFF, 1); else t_text(12, Y + 1, H_ASK, 0x8D7FAE, 1); }
    if (mode == GHOST) t_text(12, Y + 1, H_GHOST, 0x8D7FAE, 1);
    if (mode == SEEK) { t_text(12, Y + 1, H_SEEK, 0xF2C46D, 1); }
}
static void topbar(const char *l) {
    t_rect(0, 0, CW, TOP, 0x241A36); t_text(8, 2, l, 0xF4F0FF, 1); int s = (int)(until - t_ms()) / 1000; if (s < 0) s = 0; char b[40];
    t_fmt(b, sizeof b, "%d s", s); if (mode == GHOST || mode == ASK || mode == SEEK) t_text(CW - 8 - t_text_w(b, 1), 2, b, s < 6 ? 0xFF7A6B : 0xF2C46D, 1);
}
static void draw(void) {
    char b[120];
    if (mode == MENU || mode == LAWS) {
        t_clear(0x1B142A); for (int i = 0; i < 40; i++) t_circle((i * 137 + (int)(t_ms() / 60)) % CW, (i * 83 + (int)(t_ms() / (unsigned)(30 + i % 5 * 9))) % CH, 1 + i % 3, 0xE8E4F4, 70);
        center(26, "PROP HUNT", 0xF4F0FF, 4);
        if (mode == LAWS) {
            static const char *L[] = {"THE LAWS OF PROP HUNT", "", "1. Writing \"moutain\" wrong is no evidence. Gordon's fingers shake.", "2. No peeking while somebody hides.", "3. Silent as Gordon ALWAYS wins. Do nothing at all.", "4. You may slap a sleeping body, if you can find it.", "",
                "How to fool them:  answer about as long as the real one would,", "use its favourite words, walk little, and no \"lol\".", "Detective Claude reads everything. Mistral follows the storm.", "Ollama thinks silence is LOUD. And leave the cake alone.", 0};
            for (int i = 0; L[i]; i++) center(120 + i * 26, L[i], i ? 0xDCD2F0 : 0xF2C46D, 1); center(440, H_BACK, 0x8D7FAE, 1); return;
        }
        center(96, "One of them is not who they say they are.", 0xB7A8D6, 1);
        for (int i = 0; i < 5; i++) person(i, 215 + i * 80, 160 - TOP, i < 3 ? 1 : -1, 255);
        static const char *M[] = {"HIDE from Detective Claude", "HIDE from Detective Mistral", "HIDE from Detective Ollama", "SEEK: find Claude", "The laws, and how to play"};
        for (int i = 0; i < 5; i++) { t_rrect(200, 214 + i * 36, 350, 30, 6, i == msel ? 0x5B3FA0 : 0x2B2140); center(221 + i * 36, M[i], i == msel ? 0xFFFFFF : 0xB7A8D6, 1); }
        t_fmt(b, sizeof b, "You %d    Claude %d    Mistral %d    Ollama %d", score[0], score[1], score[2], score[3]); center(414, b, 0xF2C46D, 2 - (t_text_w(b, 2) > CW - 20));
        if (cakes) { t_fmt(b, sizeof b, "Slices of cake eaten in somebody else's body: %d", cakes); center(452, b, 0x8D7FAE, 1); }
        center(474, H_MENU, 0x6E628C, 1); return;
    }
    t_clear(0x17121F); house();
    if (mode == SEEK || (mode == END && winner && det == CLAUDE && bodyx && found_body)) if (dist(gx, gy, (float)bodyx, (float)bodyy) < 75) { t_rrect(bodyx - 16, bodyy + TOP - 6, 32, 14, 5, 0xD97757); t_circle(bodyx - 15, bodyy + TOP, 7, 0xF6D9C6, 255); t_text(bodyx + 2, bodyy + TOP - 26 - (int)(t_ms() / 300 % 4), "zZ", 0xFFFFFF, 1); }
    int order[NP]; for (int i = 0; i < NP; i++) order[i] = i; for (int i = 0; i < NP; i++) for (int j = i + 1; j < NP; j++) if (p[order[j]].y < p[order[i]].y) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    int sk = mode == SEEK || bodyx;
    for (int k = 0; k < NP; k++) { int i = order[k]; if (sk && i == CLAUDE) continue; if (tried[i]) t_circle((int)p[i].x, (int)p[i].y + TOP + 6, 14, 0x6BE08A, 90); person(i, p[i].x, p[i].y, p[i].face, 255); label(i, p[i].x, p[i].y, mode != SEEK && i == me ? 0xFFFFFF : COL[i]); if (!sk && i == det) { t_circle((int)p[i].x + 14, (int)p[i].y + TOP - 6, 6, 0xF2C46D, 255); t_circle((int)p[i].x + 14, (int)p[i].y + TOP - 6, 4, 0xBFE3F5, 255); } if (!sk && i == me) { int X = (int)p[i].x, Y = (int)p[i].y + TOP - 56 + (int)(t_ms() / 200 % 3); t_rect(X - 4, Y - 6, 9, 3, 0xF2C46D); t_rect(X - 2, Y - 3, 5, 3, 0xF2C46D); t_rect(X, Y, 1, 3, 0xF2C46D); } if (mode == SEEK && i == near) t_circle((int)p[i].x, (int)p[i].y + TOP + 8, 16, 0xF2C46D, 70); }
    if (mode == GHOST) person(YOU, gx, gy, 1, 170);
    if (sk) { person(YOU, gx, gy, 1, 255); }
    talk();
    if (mode == GHOST) topbar("YOU ARE A GHOST. Slip into somebody!");
    else if (mode == SEEK) { t_fmt(b, sizeof b, "FIND CLAUDE   guesses left: %d   %s", guesses, near >= 0 ? NAME[near] : ""); topbar(b); }
    else { t_fmt(b, sizeof b, "You are %s.   Detective %s has %d guess%s.%s", NAME[me], NAME[det], guesses, guesses == 1 ? "" : "es", mode == THINK ? "  He is thinking..." : ""); topbar(b); }
    if (mode == END) { t_rect_a(0, 130, CW, 130, 0x120C1C, 225); center(148, endt, winner == 1 ? 0xF2C46D : 0xFF7A6B, 3); center(206, ends, 0xF4F0FF, 1); center(234, H_END, 0x8D7FAE, 1); }
}

TEXPORT("start") void start(void) { t_window(CW, CH, "Prop Hunt"); t_load("score", score, sizeof score); t_load("cakes", &cakes, 4); mode = MENU; t_log("prophunt: started"); }
TEXPORT("frame") void frame(int dt) { if (dt > 100) dt = 100; keys(); if (mode == GHOST || mode == ASK || mode == THINK || mode == VERDICT || mode == SEEK) update(dt / 1000.0f); draw(); }
