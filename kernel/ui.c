/* Tandem OS - window manager, desktop shells (Tandem/GNOME/KDE/Mac/Windows), launcher,
 * dock/panel/taskbar, notifications, Clawd companion, boot menu and boot log. */
#include "os.h"

int style, wallp, app_runtime = 1, launcher_open, clawd_on = 1, redraw = 1, mx, my;
Win wins[MAXW]; static int mb_down; int top_h(void), bot_h(void), left_w(void); Win *win_get(int id); u32 accent(void);
static struct { int dsz, dglass, shadow, btn, icons, glide, h12, csz, bglass, dark; u32 dcol; char pins[160]; } tm;      /* what the theme says; -1: as the style wants (theme.h) */
#include "desks.h"
static int cl_x = -1, cl_y = -1;
static void toggle_max(Win *w);

int top_h(void) { return S.top; }
u32 accent(void) { return me.acc ? accents[me.acc - 1] : S.acc; }

static const u32 tpal[8] = {0xE6E1D8, 0xD97757, 0x8BD17C, 0x7AA2F7, 0xE5C07B, 0xF07178, 0x8A8F98, 0xFFFFFF};
static void textp(int x, int y, const char *s, u32 def) {
    u32 c = def;
    char one[2] = {0, 0};
    for (; *s; s++) {
        if (*s == 1 && s[1]) { s++; c = *s == '0' ? def : tpal[(*s - '0') & 7]; continue; }
        one[0] = *s;
        text(x, y, one, c);
        x += 8;
    }
}

/* ================================================================ windows */
void set_wall(int n);
#include "theme.h"
int left_w(void) { return S.dock == 4 ? tm.dsz * 5 / 6 + 14 : 0; }
int bot_h(void) { return S.dock == 1 ? tm.dsz + 32 : S.dock == 2 ? 44 : S.dock == 3 ? 48 : 0; }
static int zo[MAXW], nz, nextid = 1, focus_id, opened;
static int drag_id, drag_ox, drag_oy, rs_id, cap_id, mb_down, last_title_id;
static u32 last_title_t, last_input;

Win *win_get(int id) {
    for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].id == id) return &wins[i];
    return 0;
}
Win *win_focused(void) { Win *w = win_get(focus_id); return w && !HID(w) ? w : 0; }
static void z_remove(int id) {
    int k = 0;
    for (int i = 0; i < nz; i++) if (zo[i] != id) zo[k++] = zo[i];
    nz = k;
}
void win_focus(Win *w) {
    if (!w) return;
    z_remove(w->id);
    zo[nz++] = w->id;
    focus_id = w->id;
    w->min = 0; wspace = w->ws;
    redraw = 1;
}
static void focus_top(void) {
    focus_id = 0;
    for (int i = nz - 1; i >= 0; i--) {
        Win *w = win_get(zo[i]);
        if (w && !HID(w)) { focus_id = w->id; break; }
    }
}
int app_find(const char *k) {
    if (!k) return -1;
    for (int a = 0; a < napps; a++) if (sieq(apps[a].key, k) || sieq(apps[a].name, k)) return a;
    for (int a = 0; a < napps; a++) if (sistr(apps[a].name, k) == apps[a].name) return a;
    return -1;
}
Win *win_open(int a, const char *arg) {
    if (a < 0 || (a >= napps && a != APP_FOREIGN)) return 0;
    if (apps[a].prog) return prog_open(apps[a].prog, a);
    Win *w = 0;
    for (int i = 0; i < MAXW; i++) if (!wins[i].used) { w = &wins[i]; break; }
    if (!w) { toast("Too many windows", "Close one first"); return 0; }
    memset(w, 0, sizeof *w);
    w->used = 1;
    w->id = nextid++; w->born = ticks;
    w->app = a; w->ws = wspace;
    w->w = apps[a].w;
    w->h = apps[a].h;
    int wah = H - top_h() - bot_h();
    if (w->w > W - 16) w->w = W - 16;
    if (w->h > wah - 8) w->h = wah - 8;
    int k = opened++ % 7;
    w->x = (W - w->w) / 2 - 90 + k * 30;
    w->y = top_h() + 18 + k * 26;
    if (w->x < 112 && W - w->w > 116) w->x = 112;
    if (w->x < left_w() + 4) w->x = left_w() + 4;
    if (w->x + w->w > W) w->x = W - w->w;
    if (w->y + w->h > H - bot_h()) w->y = H - bot_h() - w->h;
    if (w->y < top_h()) w->y = top_h();
    scpy(w->title, apps[a].name, sizeof w->title);
    int pers = boot_mode == 1 ? PERS_TK : boot_mode == 2 ? PERS_MACH : (app_runtime ? PERS_MACH : PERS_TK);
    char label[64];
    if (pers == PERS_MACH) fmt(label, sizeof label, "com.tandem.app.%s", apps[a].key);
    else fmt(label, sizeof label, "app-%s.unit", apps[a].key);
    Proc *p = a == APP_FOREIGN ? 0 : proc_spawn(apps[a].name, label, pers, pers == PERS_MACH ? INIT_LAUNCHD : INIT_TINIT, 0);
    if (p) { p->win = w->id; p->state = 0; w->pid = p->pid; }
    if (apps[a].open) apps[a].open(w, arg);
    zo[nz++] = w->id;
    focus_id = w->id;
    redraw = 1;
    if (a != APP_FOREIGN && rnd() % 3 == 0) { char b[64]; fmt(b, sizeof b, "Ooh, %s!", apps[a].name); clawd_say(b, 3); }
    return w;
}
void win_close(Win *w) {
    if (!w || !w->used) return;
    if (w->app == APP_FOREIGN && w->st && gui_askclose(w)) return;   /* the program decides: it may ask to save first */
    int id = w->id;
    w->used = 0;
    if (apps[w->app].close) apps[w->app].close(w);
    kfree(w->st);
    w->st = 0;
    z_remove(id);
    if (drag_id == id) drag_id = 0;
    if (rs_id == id) rs_id = 0;
    if (cap_id == id) cap_id = 0;
    if (proc_get(w->pid)) proc_exit(w->pid);
    focus_top();
    redraw = 1;
}
void win_close_id(int id) { win_close(win_get(id)); }
static void toggle_max(Win *w) {
    if (w->max) { w->x = w->sx; w->y = w->sy; w->w = w->sw; w->h = w->sh; w->max = 0; }
    else {
        w->sx = w->x; w->sy = w->y; w->sw = w->w; w->sh = w->h;
        w->x = left_w(); w->y = top_h(); w->w = W - left_w(); w->h = H - top_h() - bot_h();
        w->max = 1;
    }
    redraw = 1;
}
static int app_running(int a) {
    for (int i = 0; i < MAXW; i++) if (wins[i].used && (wins[i].own ? wins[i].own - 1 : wins[i].app) == a) return 1;
    return 0;
}

void addhit(Win *w, int x, int y, int ww, int hh, int id) {
    if (w->nhit >= 64) return;
    Hit *h = &w->hit[w->nhit++];
    h->x = x; h->y = y; h->w = ww; h->h = hh; h->id = id;
}
int hitat(Win *w, int x, int y) {
    for (int i = w->nhit - 1; i >= 0; i--) {
        Hit *h = &w->hit[i];
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) return h->id;
    }
    return -1;
}
void button(Win *w, int ox, int oy, int x, int y, int bw, const char *label, int id, int on) {
    int bh = 28;
    int hov = mx >= ox + x && mx < ox + x + bw && my >= oy + y && my < oy + y + bh;
    u32 bg = on ? accent() : hov ? 0xDCD6E0 : 0xECE8EE;
    rrect(ox + x, oy + y, bw, bh, 8, bg);
    textc(ox + x + bw / 2, oy + y + 6, label, on ? 0xFFFFFF : 0x2A2522);
    addhit(w, x, y, bw, bh, id);
}

/* ================================================================ drawings */
static void draw_logo_(int x, int y, int sz, u32 c1, u32 c2) {
    int s = sz * 2 / 3, r = sz / 6 + 1;
    rrect(x, y, s, s, r, c1);
    rrecta(x + sz / 3, y + sz / 3, s, s, r, c2, 225);
}
void draw_logo(int x, int y, int sz, u32 c1, u32 c2) { int sv = night, pv = prop; night = prop = 0; draw_logo_(x, y, sz, c1, c2); night = sv; prop = pv; }
static void draw_icon_(int a, int x, int y, int sz) {
    if (a >= 0 && a < napps && apps[a].icon) {           /* installed app: its own 48x48 icon, scaled */
        const u32 *ic = apps[a].icon;
        for (int j = 0; j < sz; j++)
            for (int i = 0; i < sz; i++) {
                u32 c = ic[(j * 48 / sz) * 48 + i * 48 / sz];
                if (c != 0xFF00FF) px(x + i, y + j, c);
            }
        return;
    }
    u32 c = a >= 0 && a < napps ? apps[a].color : 0x888888;
    int r = sz / 4, u = sz / 16, cx = x + sz / 2, cy = y + sz / 2;
    if (u < 1) u = 1;
    int sv[4];
    clip_save(sv);
    rrect(x, y, sz, sz, r, c);
    for (int j = 0; j < sz; j++) { clip(x, y + j, sz, 1); int k = j * 100 / sz; rrecta(x, y, sz, sz, r, k < 60 ? 0xFFFFFF : 0x000000, k < 60 ? (60 - k) * 46 / 60 : (k - 60) * 34 / 40); clip_load(sv); }      /* light from above */
    const char *k = a >= 0 && a < napps ? apps[a].key : "";
    if (!scmp(k, "terminal")) {
        rrect(x + 2 * u, y + 3 * u, 12 * u, 10 * u, u, 0x16161C);
        int sc = sz >= 40 ? 2 : 1;
        texts(cx - 8 * sc, cy - 8 * sc, ">_", 0x8BD17C, sc);
    } else if (!scmp(k, "files")) {
        rrect(x + 2 * u, y + 4 * u, 6 * u, 3 * u, u, 0xCFE4FF);
        rrect(x + 2 * u, y + 5 * u + u / 2, 12 * u, 8 * u, u, 0xFFFFFF);
        rect(x + 2 * u, y + 7 * u, 12 * u, u > 1 ? u / 2 : 1, 0xCFE4FF);
    } else if (!scmp(k, "notes")) {
        rrect(x + 4 * u, y + 2 * u, 8 * u, 12 * u, u, 0xFFFFFF);
        for (int i = 0; i < 4; i++) rect(x + 5 * u, y + (5 + i * 2) * u, 6 * u, u > 1 ? u / 2 + 1 : 1, 0xB8A97A);
    } else if (!scmp(k, "settings")) {
        for (int i = 0; i < 8; i++)
            circ(cx + isin(i * 32 + 64) * 5 * u / 1024, cy + isin(i * 32) * 5 * u / 1024, u + u / 2 + 1, 0xFFFFFF, 255);
        circ(cx, cy, 4 * u + 1, 0xFFFFFF, 255);
        circ(cx, cy, 2 * u, c, 255);
    } else if (!scmp(k, "activity")) {
        rrect(x + 2 * u, y + 3 * u, 12 * u, 10 * u, u, 0x101418);
        static const int hs[] = {3, 6, 4, 8, 5};
        for (int i = 0; i < 5; i++) rect(x + (3 + i * 2) * u, y + (12 - hs[i]) * u, u + u / 2 + 1, hs[i] * u, i == 3 ? 0xD97757 : 0x8BD17C);
    } else if (!scmp(k, "agent")) {
        rect(cx - u / 2, y + 2 * u, u + 1, 3 * u, 0xFFFFFF);
        circ(cx, y + 2 * u, u + 1, 0xFFD27A, 255);
        rrect(x + 3 * u, y + 5 * u, 10 * u, 8 * u, 2 * u, 0xFFFFFF);
        circ(x + 6 * u, y + 9 * u, u + 1, 0x1E2A3A, 255);
        circ(x + 10 * u, y + 9 * u, u + 1, 0x1E2A3A, 255);
    } else if (!scmp(k, "install")) {
        rect(cx - u, y + 2 * u, 2 * u, 5 * u, 0xFFFFFF);
        for (int i = 0; i < 4 * u; i++) hline(cx - 4 * u + i, y + 6 * u + i, 8 * u - 2 * i, 0xFFFFFF);
        rrect(x + 2 * u, y + 11 * u, 12 * u, 3 * u, u, 0xFFFFFF);
        circ(x + 12 * u, y + 12 * u + u / 2, u / 2 + 1, c, 255);
    } else if (!scmp(k, "sketch")) {
        circ(cx, cy, 6 * u, 0xFFFFFF, 255);
        circ(cx - 3 * u, cy - 2 * u, u + 1, 0xE5484D, 255);
        circ(cx, cy - 3 * u, u + 1, 0xF5B83D, 255);
        circ(cx + 3 * u, cy - 2 * u, u + 1, 0x30A46C, 255);
        circ(cx + 3 * u, cy + 2 * u, u + 1, 0x3E63DD, 255);
        circ(cx - 2 * u, cy + 3 * u, 2 * u, c, 255);
    } else if (!scmp(k, "web")) {
        circ(cx, cy, 6 * u, 0xFFFFFF, 255); circ(cx, cy, 5 * u + u / 2, c, 255);
        for (int i = -1; i < 2; i++) { int hw = i ? 5 * u : 5 * u + u / 2; rect(cx - hw, cy + i * 3 * u, 2 * hw, u > 1 ? u / 2 + 1 : 1, 0xFFFFFF); }
        for (int a = 0; a < 256; a += 4) { int px_ = isin(a) * 5 * u / 2048, py = isin(a + 64) * 11 * u / 2048; circ(cx + px_, cy + py, u / 2, 0xFFFFFF, 255); }
        rect(cx - u / 4, cy - 5 * u - u / 2, u / 2 + 1, 11 * u, 0xFFFFFF);
    } else if (!scmp(k, "paint")) {
        circ(cx - u, cy + u, 5 * u, 0xFFF6E8, 255); circ(cx + 2 * u, cy + 2 * u, u + u / 2, c, 255);
        circ(cx - 3 * u, cy, u, 0xE5484D, 255); circ(cx - u, cy - 2 * u, u, 0xF5B83D, 255); circ(cx - 3 * u, cy + 3 * u, u, 0x3E63DD, 255);
        for (int i = 0; i < 2 * u + 1; i++) line(cx + 5 * u - i, cy - 5 * u, cx - i, cy + u, 0x7A4A2A);
    } else if (!scmp(k, "bubbles")) {
        circ(cx - 2 * u, cy + 2 * u, 4 * u, 0xBFE6FF, 210); circ(cx + 3 * u, cy - u, 3 * u, 0xFFC4E1, 220); circ(cx - u, cy - 4 * u, 2 * u, 0xD8FFB8, 220);
        circ(cx - 3 * u, cy + u, u, 0xFFFFFF, 230); circ(cx + 2 * u, cy - 2 * u, u, 0xFFFFFF, 230);
    } else if (!scmp(k, "life")) {
        rrect(x + 2 * u, y + 2 * u, 12 * u, 12 * u, u, 0x101418);
        static const char lf[6][7] = {".#....", "..#...", "###...", "....##", "...#.#", ".....#"};
        for (int j = 0; j < 6; j++) for (int i = 0; i < 6; i++) if (lf[j][i] == '#') rect(x + (2 + i * 2) * u + 1, y + (2 + j * 2) * u + 1, 2 * u - 1, 2 * u - 1, 0x8BD17C);
    } else if (!scmp(k, "linux")) {                                          /* a penguin, our own */
        circ(cx, cy + u, 5 * u + u / 2, 0x111318, 255); circ(cx, cy - 3 * u, 3 * u + u / 2, 0x111318, 255); circ(cx, cy + 2 * u, 4 * u, 0xF4F4F6, 255);
        circ(cx - u - u / 2, cy - 4 * u, u, 0xFFFFFF, 255); circ(cx + u + u / 2, cy - 4 * u, u, 0xFFFFFF, 255); circ(cx - u, cy - 4 * u, u / 2, 0x111318, 255); circ(cx + u, cy - 4 * u, u / 2, 0x111318, 255);
        rrect(cx - u - u / 2, cy - 3 * u, 3 * u, u + u / 2, u / 2, 0xF2A33A); rrect(cx - 5 * u, cy + 6 * u - u / 2, 4 * u, u + u / 2, u / 2, 0xF2A33A); rrect(cx + u, cy + 6 * u - u / 2, 4 * u, u + u / 2, u / 2, 0xF2A33A);
    } else if (!scmp(k, "about")) {
        draw_logo(x + 3 * u, y + 3 * u, 10 * u, 0xFFFFFF, 0xF6C8B4);
    } else if (!scmp(k, "guard")) {
        guard_icon(x + 3 * u, y + 3 * u, 10 * u, 0xFFFFFF); guard_icon(x + 5 * u, y + 5 * u, 6 * u, c);
    } else {
        char l[2] = {a >= 0 && (a < napps || a == APP_FOREIGN) ? apps[a].name[0] : '?', 0};
        int sc = sz >= 32 ? 2 : 1;
        texts(cx - 4 * sc, cy - 8 * sc, l, 0xFFFFFF, sc);
    }
}
void draw_icon(int a, int x, int y, int sz) { int sv = night, pv = prop; night = prop = 0; draw_icon_(a, x, y, sz); night = sv; prop = pv; }
static void draw_doc_icon_(int x, int y, int sz) {
    int u = sz / 16;
    rrect(x + 3 * u, y + u, 10 * u, 14 * u, u, 0xFFFFFF);
    rect(x + 3 * u, y + u, 10 * u, 2 * u, 0xE6E1D8);
    for (int i = 0; i < 4; i++) rect(x + 5 * u, y + (6 + i * 2) * u, 6 * u, u / 2 + 1, 0xA8A39C);
}
static void draw_doc_icon(int x, int y, int sz) { int sv = night, pv = prop; night = prop = 0; draw_doc_icon_(x, y, sz); night = sv; prop = pv; }
static void launcher_glyph_(int x, int y, int sz) {
    if (S.base == 4) {
        int q = sz / 2 - 6;
        u32 c = 0x0078D4;
        rect(x + 4, y + 4, q, q, c); rect(x + 8 + q, y + 4, q, q, c);
        rect(x + 4, y + 8 + q, q, q, c); rect(x + 8 + q, y + 8 + q, q, q, c);
        return;
    }
    rrect(x, y, sz, sz, sz / 4, S.base == 2 ? 0x2E3238 : S.base == 3 ? 0x8E8E93 : 0x2A2433);
    int d = sz / 5;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) circ(x + d + i * (sz - 2 * d) / 2, y + d + j * (sz - 2 * d) / 2, sz / 14 + 1, S.base == 2 ? 0x3DAEE9 : 0xFFFFFF, 255);
}
static void launcher_glyph(int x, int y, int sz) { int sv = night, pv = prop; night = prop = 0; launcher_glyph_(x, y, sz); night = sv; prop = pv; }

/* ---- Clawd sprite ---- */
static const char *CB[7] = {"..########..", "..########..", "..#E####E#..", "###E####E###", "############", "..########..", "..########.."};
static const char *CL[2] = {"..#.#..#.#..", "...#.#..#.#."};
static void draw_clawd_(int x, int y, int sc, int legs, int blink, int sad) {
    for (int r = 0; r < 7; r++)
        for (int c = 0; c < 12; c++) {
            char ch = CB[r][c];
            if (ch == '.') continue;
            u32 col = r >= 5 ? 0xC2654A : r == 0 ? 0xE38B6D : 0xD97757;
            if (ch == 'E' && !((blink || sad) && r == 2)) col = 0x1F1E1D;
            rect(x + c * sc, y + r * sc, sc, sc, col);
        }
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 12; c++)
            if (CL[legs & 1][c] == '#') rect(x + c * sc, y + (7 + r) * sc, sc, sc, 0xB55A40);
}
void draw_clawd(int x, int y, int sc, int legs, int blink, int sad) { int sv = night, pv = prop; night = prop = 0; draw_clawd_(x, y, sc, legs, blink, sad); night = sv; prop = pv; }

/* ================================================================ Clawd companion */
static int cl_vy, cl_tx, cl_state, cl_timer, cl_legs, cl_drag, cl_moved, cl_offx, cl_offy;
static u32 cl_last, cl_blink_until, cl_next_blink = 300, cl_say_until, cl_agent_said;
static char cl_say[100];
static struct { int x, y; u32 t; } hearts[6];
static const char *tips[] = {
    "Hi! Press the Super key to see your apps.",
    "Two kernels, one desk. I live right in between.",
    "Try 'launchctl list' and 'tinit list' in Terminal.",
    "Agents can drive this whole OS over COM1!",
    "Settings has 44 desktops, and a dark mode.",
    "Stop a daemon in Activity Monitor. Its init brings it back.",
    "'neofetch' in Terminal looks extra cute.",
    "Drag me around. I don't mind. Much.",
    "Apps launch through launchd or tinit - your pick.",
};
static const char *petl[] = {"Hehe!", "\x03 \x03 \x03", "That tickles!", "Best day ever.", "More pets please."};
#define CLW (12 * tm.csz)
#define CLH (9 * tm.csz)
static int clawd_ground(void) { return H - bot_h() - CLH - 2; }
static int clawd_alive(void) { return clawd_on && proc_named("clawdd"); }
int clawd_x(void) { return cl_x; }
int clawd_y(void) { return cl_y; }
const char *clawd_mood(void) {
    if (!clawd_alive()) return "away";
    static const char *m[] = {"idle", "walking", "sleeping", "happy"};
    return cl_drag ? "carried" : m[cl_state & 3];
}
void clawd_say(const char *s, int secs) {
    scpy(cl_say, s, sizeof cl_say);
    cl_say_until = ticks + secs * 100; if (!scmp(s, "*yaaawn*")) snd_play(SND_YAWN); else if (s[0] != 'z') snd_play(SND_CLAWD);
    redraw = 1;
}
void clawd_pet(void) {
    cl_state = 3;
    cl_timer = 24;
    cl_vy = -9;
    cl_y -= 1;
    for (int i = 0; i < 6; i++) { hearts[i].x = cl_x + 6 + (int)(rnd() % 36); hearts[i].y = cl_y - (int)(rnd() % 10); hearts[i].t = ticks + 80 + i * 8; }
    clawd_say(petl[rnd() % 5], 2);
}
static u32 cl_scared, cl_watch;             /* running away until; watching a game until: no tips then */
void clawd_scare(const char *s) {           /* up in the air, then off to the far side of the screen */
    if (!clawd_alive() || cl_drag || cl_y < 0) return;
    cl_state = 1; cl_vy = -15; cl_y -= 1; cl_scared = ticks + 250;
    cl_tx = cl_x > W / 2 ? 24 : W - CLW - 24;
    clawd_say(s, 4); snd_play(SND_SCARE);
}
void clawd_watching(void) { cl_watch = ticks + 300; }
void clawd_agent_ping(void) {
    if (!cl_agent_said || ticks - cl_agent_said > 3000) { clawd_say("An agent is driving! beep boop", 4); cl_agent_said = ticks; }
}
int clawd_dejavu;
static int cl_dv; static u32 cl_dvt, cl_tired;                               /* which line, when the next one comes; worn out until */
static int dejavu(void) {                                                    /* the first minutes after "Put Tandem back" */
    static const struct { const char *s; int secs; } l[] = {{"...mmh?", 3}, {"why do i remember like something happened", 5}, {"and why am i so tired....???", 5}, {"it was dark. there was a snake.", 5}, {"...anyway. hi.", 4}};
    if (!cl_dvt) { cl_dvt = ticks + 150; cl_tired = ticks + 30000; }
    if (cl_dv == 5 || (int)(ticks - cl_dvt) < 0) return cl_dv < 5;
    clawd_say(l[cl_dv].s, l[cl_dv].secs); cl_dvt = ticks + (u32)l[cl_dv].secs * 100 + 60; cl_dv++; return 1;
}
void clawd_tick(Proc *p) {
    (void)p;
    if (!clawd_on || ticks - cl_last < 5) return;
    if (power_doze() && cl_state == 2) return;                               /* asleep like the rest */
    cl_last = ticks;
    redraw = 1;
    int g = clawd_ground();
    if (cl_y < 0) { cl_y = g; cl_x = W / 2 + 60; cl_timer = 40; clawd_say(tips[0], 6); }
    if (cl_drag) return;
    if (cl_y < g) { cl_vy += 2; cl_y += cl_vy; if (cl_y >= g) { cl_y = g; cl_vy = 0; } }
    else if (cl_y > g) cl_y = g;
    if (ticks >= cl_next_blink) { cl_blink_until = ticks + 12; cl_next_blink = ticks + 250 + rnd() % 300; }
    if (clawd_dejavu && !setup_on && cl_state != 3 && (int)(cl_scared - ticks) <= 0 && dejavu()) { cl_state = 0; return; }
    if (ticks - last_input > 4500 && cl_state != 2) { cl_state = 2; clawd_say("z z z", 4); }
    switch (cl_state) {
    case 0:
        if (--cl_timer <= 0) {
            if (rnd() % 4 == 0 && (int)(cl_watch - ticks) < 0) { clawd_say((int)(cl_tired - ticks) > 0 && rnd() % 2 ? "*yaaawn*" : tips[1 + rnd() % 8], 6); cl_timer = 60; }
            else { cl_state = 1; cl_tx = 40 + (int)(rnd() % (u32)(W - 120)); }
        }
        break;
    case 1: {
        int d = cl_tx - cl_x, v = (int)(cl_scared - ticks) > 0 ? 14 : (int)(cl_tired - ticks) > 0 ? 1 : 3;
        if (d > v) cl_x += v;
        else if (d < -v) cl_x -= v;
        else { cl_state = 0; cl_timer = 20 + rnd() % 50; }
        cl_legs ^= 1;
        break;
    }
    case 2:
        if (ticks - last_input < 4500) { cl_state = 0; cl_timer = 10; clawd_say("Oh! You're back!", 3); }
        else if (ticks > cl_say_until + 300) clawd_say("z z z", 3);
        break;
    case 3:
        if (--cl_timer <= 0) { cl_state = 0; cl_timer = 20; }
        break;
    }
}
static void wrap_lines(const char *s, char out[4][34], int *n) {
    *n = 0;
    while (*s && *n < 4) {
        int l = slen(s);
        if (l <= 30) { scpy(out[(*n)++], s, 34); break; }
        int cut = 30;
        while (cut > 0 && s[cut] != ' ') cut--;
        if (!cut) cut = 30;
        int i = 0;
        for (; i < cut; i++) out[*n][i] = s[i];
        out[*n][i] = 0;
        (*n)++;
        s += cut;
        while (*s == ' ') s++;
    }
}
static void draw_clawd_layer(void) {
    if (!clawd_alive() || cl_y < 0) return;
    int g = clawd_ground();
    int sh = cl_y < g ? 40 - (g - cl_y) / 4 : 70;
    if (sh > 0) rrecta(cl_x + 4, g + CLH - 3, CLW - 8, 6, 3, 0x000000, sh);
    int bob = cl_state == 1 ? (cl_legs ? 0 : 2) : 0;
    int sleep = cl_state == 2;
    draw_clawd(cl_x, cl_y + bob, tm.csz, cl_legs, sleep || ticks < cl_blink_until || (cl_tired && (int)(cl_tired - ticks) > 0 && ticks % 400 < 330), 0);
    for (int i = 0; i < 6; i++)
        if (hearts[i].t > ticks) {
            int age = 80 - (int)(hearts[i].t - ticks);
            if (age < 0) continue;
            int a = 255 - age * 3;
            if (a < 0) a = 0;
            char hs[2] = {3, 0};
            int sv[4]; clip_save(sv);
            texts(hearts[i].x, hearts[i].y - age, hs, mix(0xE5484D, getpx(hearts[i].x, hearts[i].y - age), a), 1);
            clip_load(sv);
        }
    if (cl_say_until > ticks && cl_say[0]) {
        char ln[4][34];
        int n;
        wrap_lines(cl_say, ln, &n); prop = 1;
        int bw = 0;
        for (int i = 0; i < n; i++) if (textw(ln[i]) > bw) bw = textw(ln[i]);
        bw += 20;
        int bh = n * 16 + 12;
        int bx = cl_x + CLW / 2 - bw / 2, by = cl_y - bh - 12;
        if (bx < 6) bx = 6;
        if (bx + bw > W - 6) bx = W - 6 - bw;
        if (by < top_h() + 4) by = cl_y + CLH + 8;
        rrecta(bx + 2, by + 3, bw, bh, 10, 0x000000, 50);
        rrect(bx, by, bw, bh, 10, 0xFFFFFF);
        if (by < cl_y) for (int i = 0; i < 6; i++) hline(cl_x + CLW / 2 - 6 + i, by + bh + i, 12 - 2 * i, 0xFFFFFF);
        for (int i = 0; i < n; i++) text(bx + 10, by + 6 + i * 16, ln[i], 0x2A2522);
        prop = 0;
    }
}
static int clawd_hit(int x, int y) {
    return clawd_alive() && cl_y >= 0 && x >= cl_x && x < cl_x + CLW && y >= cl_y && y < cl_y + CLH;
}

/* ================================================================ chrome */
static void clock_str(char *b, int n, int with_day) {
    static const char *dn[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *mn[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int h, m, s, y, mo, d;
    rtc_time(&h, &m, &s);
    rtc_date(&y, &mo, &d);
    if (mo < 1 || mo > 12) mo = 1;
    if (tm.h12) { char t[24]; fmt(t, sizeof t, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "am" : "pm"); if (with_day) fmt(b, n, "%s %s %d  %s", dn[weekday(y, mo, d)], mn[mo - 1], d, t); else scpy(b, t, n); return; }
    if (with_day) fmt(b, n, "%s %s %d  %02d:%02d", dn[weekday(y, mo, d)], mn[mo - 1], d, h, m);
    else fmt(b, n, "%02d:%02d", h, m);
}
static int draw_tray(int rx, int y, u32 tx, int dark, int minx) {            /* labels that would go left of minx are left out */
    char ip[16];
    int nst = net_online(ip);
    struct { const char *t; int on; u32 c; } pills[2] = {
        {nst == 1 ? "Online" : nst ? "Offline" : "Connecting", nst == 1, 0x5FC7B8},
        {"agent", agent_cmds && ticks - agent_last < 400, 0x8BD17C},
    };
    int st, pc = battery(&st);
    if (pc >= 0) {                                                           /* 87% and a little battery; green while charging, red when nearly empty */
        char b[8]; fmt(b, sizeof b, "%d%%", pc);
        u32 c = st == 2 ? 0x4CB944 : pc <= 20 && !st ? 0xE5484D : tx;
        int w = textw(b) + 32; rx -= w;
        text(rx, y + 1, b, tx);
        int bx = rx + w - 26, by = y + 4;
        rect(bx, by, 22, 1, tx); rect(bx, by + 10, 22, 1, tx); rect(bx, by, 1, 11, tx); rect(bx + 21, by, 1, 11, tx); rect(bx + 22, by + 3, 2, 5, tx);
        rect(bx + 2, by + 2, pc * 18 / 100 > 0 ? pc * 18 / 100 : 1, 7, c);
        if (st) { rect(bx + 10, by + 3, 2, 5, 0xFFFFFF); rect(bx + 8, by + 5, 6, 1, 0xFFFFFF); }
        rx -= 8;
    }
    for (int i = 0; i < 2; i++) {
        if (i == 1 && !pills[i].on) continue;
        int w = textw(pills[i].t) + 22;
        if (rx - w < minx) break;
        rx -= w;
        rrecta(rx, y, w, 18, 9, dark ? 0xFFFFFF : 0x000000, 28);
        circ(rx + 8, y + 9, 3, pills[i].on ? pills[i].c : 0x777777, 255);
        text(rx + 15, y + 1, pills[i].t, pills[i].on ? tx : mix(tx, 0x808080, 110));
        rx -= 6;
    }
    return rx;
}
static int tb_launch_x1;
static void draw_topbar(void) {
    if (!S.top) return;
    int th = S.top, ty = (th - 16) / 2;
    u32 tx = S.toptx;
    glass(0, 0, W, th, 0, S.base == 3 && !theme_get("bar-color")[0] ? 0xF7F5F9 : S.topc, tm.bglass >= 0 ? tm.bglass : S.base == 1 ? 215 : 120); prop = 1;
    char clk[40];
    clock_str(clk, sizeof clk, 1);
    if (S.base == 1) {
        const char *mn = S.menu ? S.menu : "Activities"; int mw = textbw(mn) + 28; if ((my < th && mx < mw) || launcher_open) rrecta(4, 3, mw - 4, th - 6, S.rad ? (th - 6) / 2 : 0, S.toptx, 40);
        textb(16, ty, mn, tx); tb_launch_x1 = mw; ws_draw(mw + 12, (th - 18) / 2, tx);
    } else {
        draw_logo(12, (th - 16) / 2, 18, accent(), mix(0xFFFFFF, accent(), 110));
        tb_launch_x1 = 36;
        Win *f = win_focused();
        const char *an = !f ? "Desktop" : f->own ? apps[f->own - 1].name : f->app == APP_FOREIGN ? f->title : apps[f->app].name;
        int x = 42;
        textb(x, ty, an, tx); ws_draw(x + textbw(an) + 20, (th - 18) / 2, tx);
    }
    int rx = W - 12;
    if (S.base == 3) { rx -= textw(clk); text(rx, ty, clk, tx); rx -= 14; }
    else textb(W / 2 - textbw(clk) / 2, ty, clk, tx);
    draw_tray(rx, (th - 18) / 2, tx, S.base != 3, 0); prop = 0;
}

typedef struct { int kind, app, x, y, w, h; } DI;
static DI di[MAXAPPS + 2];
static int ndi, dkx, dky, dkw, dkh;
static int pinned(int a) { static const char *const P[] = {"terminal", "files", "web", "notes", "settings", "linux", "hollow"}; if (tm.pins[0]) { const char *q = tm.pins; char t[24]; while (*q) { int k = 0; while (*q && *q != ',' && *q != ' ') { if (k < 23) t[k++] = *q; q++; } t[k] = 0; while (*q == ',' || *q == ' ') q++; if (k && sieq(t, apps[a].key)) return 1; } return 0; }
    for (int i = 0; i < 7; i++) if (!scmp(apps[a].key, P[i])) return 1; return !apps[a].prog && apps[a].ext && disk_live() && 0; }
static int dlist[MAXAPPS], nd;
static void dock_layout(void) {
    ndi = nd = 0;
    for (int k = 0; k < 2; k++) for (int a = 0; a < napps; a++) if (pinned(a) == !k && (!k || app_running(a))) dlist[nd++] = a;
    if (S.dock == 1) {
        int isz = tm.dsz, gap = 10, n = nd + 1;
        while (isz > 20 && n * isz + (n - 1) * gap + 54 > W) { isz -= 2; gap = isz < 40 ? 6 : 8; }      /* many apps or a small screen */
        dkw = n * isz + (n - 1) * gap + 24 + 14;
        dkh = isz + 20;
        dkx = (W - dkw) / 2;
        dky = H - dkh - 8;
        int x = dkx + 12;
        di[ndi++] = (DI){0, -1, x, dky + 10, isz, isz};
        x += isz + gap + 14;
        for (int a = 0; a < nd; a++) { di[ndi++] = (DI){1, dlist[a], x, dky + 10, isz, isz}; x += isz + gap; }
    } else if (S.dock == 4) {
        int isz = tm.dsz * 5 / 6, gap = 9, n = nd + 1; dkx = 0; dky = top_h(); dkw = left_w(); dkh = H - dky; while (isz > 18 && n * (isz + gap) + 16 > dkh) { isz -= 2; if (gap > 4) gap--; }
        int x = (dkw - isz) / 2, y = dky + 10, last = S.base == 1;            /* Ubuntu has the launcher at the bottom */
        if (!last) { di[ndi++] = (DI){0, -1, x, y, isz, isz}; y += isz + gap; }
        for (int a = 0; a < nd; a++) { di[ndi++] = (DI){1, dlist[a], x, y, isz, isz}; y += isz + gap; }
        if (last) di[ndi++] = (DI){0, -1, x, H - isz - 10, isz, isz};
    } else if (S.dock == 2) {
        dkx = 0; dky = H - 44; dkw = W; dkh = 44;
        int x = 6;
        int st = (W - 230) / (nd + 1); if (st > 42) st = 42; if (st < 22) st = 22;
        di[ndi++] = (DI){0, -1, x, dky + 5, 34, 34};
        x += 46;
        for (int a = 0; a < nd; a++) { di[ndi++] = (DI){1, dlist[a], x, dky + 5 + (42 - st) / 2, st - 8, st - 8}; x += st; }
    } else if (S.dock == 3) {
        dkx = 0; dky = H - 48; dkw = W; dkh = 48;
        int n = nd + 1, isz = 36, gap = 10;
        while (isz > 18 && n * isz + (n - 1) * gap > W - 230) { isz -= 2; if (gap > 5) gap--; }
        int tw = n * isz + (n - 1) * gap, x = (W - tw) / 2; if (x + tw > W - 218) x = W - 218 - tw; if (x < 6) x = 6;
        di[ndi++] = (DI){0, -1, x, dky + 6, isz, isz};
        x += isz + gap;
        for (int a = 0; a < nd; a++) { di[ndi++] = (DI){1, dlist[a], x, dky + 6, isz, isz}; x += isz + gap; }
    }
}
static void draw_dock(void) {
    if (!S.dock) return;
    dock_layout();
    int dark = tm.dark >= 0 ? tm.dark : tm.dark == -1 ? me.dark : S.dockc ? lum(S.dockc) < 140 : (S.base != 3 && S.base != 4) || me.dark; prop = 1;
    if (S.dock == 1) {
        shadow(dkx, dky, dkw, dkh, 22, 34); glass(dkx, dky, dkw, dkh, 22, tm.dcol != 0xFFFFFFFF ? tm.dcol : dark ? 0x1E1A26 : 0xF7F5F9, tm.dglass >= 0 ? tm.dglass : dark ? 130 : 120);
        int sx = di[0].x + di[0].w + 11;
        rect(sx, dky + 14, 1, dkh - 28, dark ? 0x55505C : 0xBBBBBB);
    } else if (S.dock == 4) {
        glass(0, dky, dkw, dkh, 0, tm.dcol != 0xFFFFFFFF ? tm.dcol : S.dockc ? S.dockc : 0x1F2329, tm.dglass >= 0 ? tm.dglass : S.top ? 200 : 255);
    } else if (S.dock == 2) {
        glass(0, dky, W, dkh, 0, tm.dcol != 0xFFFFFFFF ? tm.dcol : S.dockc ? S.dockc : 0x1F2329, tm.dglass >= 0 ? tm.dglass : 205);
        hline(0, dky, W, S.dockc ? mix(0xFFFFFF, S.dockc, 50) : 0x3B4048);
    } else {
        glass(0, dky, W, dkh, 0, tm.dcol != 0xFFFFFFFF ? tm.dcol : me.dark ? 0x201F24 : 0xF1F0F3, tm.dglass >= 0 ? tm.dglass : 185);
        hline(0, dky, W, me.dark ? 0x3A393F : 0xD6D4DA);
    }
    int hov_i = -1;
    for (int i = 0; i < ndi; i++) {
        DI *d = &di[i];
        int hov = mx >= d->x && mx < d->x + d->w && my >= d->y && my < d->y + d->h;
        if (hov) { hov_i = i; rrecta(d->x - 3, d->y - 3, d->w + 6, d->h + 6, 9, dark ? 0xFFFFFF : 0x000000, 30); }
        if (d->kind == 0) launcher_glyph(d->x, d->y, d->w);
        else {
            draw_icon(d->app, d->x, d->y, d->w);
            if (app_running(d->app)) {
                if (S.dock == 1) circ(d->x + d->w / 2, d->y + d->h + 5, 2, dark ? 0xFFFFFF : 0x333333, 255);
                else if (S.dock == 4) rrect(dkx + 1, d->y + d->h / 2 - 3, 4, 7, 2, accent());
                else if (S.dock == 2) rect(d->x + 4, dky + 1, d->w - 8, 3, accent());
                else rrect(d->x + d->w / 2 - 6, d->y + d->h + 2, 12, 3, 1, accent());
            }
        }
    }
    if (hov_i >= 0 && S.dock == 4) { const char *lb = di[hov_i].kind == 0 ? "Launcher" : apps[di[hov_i].app].name; int w = textw(lb) + 18, y = di[hov_i].y + di[hov_i].h / 2 - 12; rrecta(dkw + 8, y, w, 24, 8, 0x1E1A22, 240); text(dkw + 17, y + 4, lb, 0xFFFFFF); }
    if (hov_i >= 0 && S.dock == 1) {
        const char *lb = di[hov_i].kind == 0 ? "Launcher" : apps[di[hov_i].app].name;
        int w = textw(lb) + 18, x = di[hov_i].x + di[hov_i].w / 2 - w / 2, y = dky - 30;
        rrecta(x, y, w, 24, 8, dark ? 0x1E1A22 : 0xFFFFFF, 240);
        text(x + 9, y + 4, lb, dark ? 0xFFFFFF : 0x1D1D1F);
    }
    if (!S.top && S.dock != 2 && S.dock != 3) {                                /* no bar anywhere: a small corner with the clock */
        char ck[16]; clock_str(ck, sizeof ck, 0); int w = NWS * 22 + textw(ck) + 34, x = W - w - 12, y = H - 42; glass(x, y, w, 30, S.rad ? 15 : 0, S.dockc ? S.dockc : 0x1F2329, 215); ws_draw(x + 10, y + 6, 0xFFFFFF); text(x + NWS * 22 + 20, y + 7, ck, 0xFFFFFF);
    }
    if (S.dock == 2 || S.dock == 3) {
        u32 tx = dark ? 0xEFF0F1 : 0x1B1B1B;
        char clk[16], dt[40];
        clock_str(clk, sizeof clk, 0);
        int rx = W - 12;
        if (S.dock == 3) {
            int y, mo, d; rtc_date(&y, &mo, &d);
            fmt(dt, sizeof dt, "%d/%d/%d", mo, d, y);
            int w = textw(dt);
            text(rx - w, dky + 7, clk, tx);
            text(rx - w, dky + 24, dt, tx);
            rx -= w + 14;
        } else { rx -= textw(clk); text(rx, dky + 14, clk, tx); rx -= 14; }
        if (!S.top) { int e = 0; for (int i = 0; i < ndi; i++) if (di[i].x + di[i].w > e) e = di[i].x + di[i].w; if (S.dock == 3) e = -2; if (e + 14 + NWS * 22 < W - 240) ws_draw(e + 14, dky + (dkh - 18) / 2, tx); }
        draw_tray(rx, dky + (dkh - 18) / 2, tx, dark, di[ndi - 1].x + di[ndi - 1].w + 8);
    }
    prop = 0;
}
static int dock_click(void) {
    dock_layout();
    for (int i = 0; i < ndi; i++) {
        DI *d = &di[i];
        if (mx >= d->x - 3 && mx < d->x + d->w + 3 && my >= d->y - 3 && my < d->y + d->h + 3) {
            if (d->kind == 0) { launcher_set(!launcher_open); return 1; }
            Win *best = 0;
            for (int k = nz - 1; k >= 0; k--) { Win *w = win_get(zo[k]); if (w && (w->own ? w->own - 1 : w->app) == d->app) { best = w; break; } }
            if (!best) win_open(d->app, 0);
            else if (best->id == focus_id && !HID(best)) { best->min = 1; focus_top(); }
            else win_focus(best);
            redraw = 1;
            return 1;
        }
    }
    return mx >= dkx && mx < dkx + dkw && my >= dky;
}

/* ---- launcher ---- */
static char lq[32];
static int lql, lres[MAXAPPS], nres;
typedef struct { int x, y, w, h, id; } LR;
static LR lr[MAXAPPS + 4];
static int nlr, lp_x, lp_y, lp_w, lp_h;
void launcher_set(int open) { launcher_open = open; lql = 0; lq[0] = 0; redraw = 1; }
static void lfilter(void) {
    nres = 0;
    for (int a = 0; a < napps; a++)
        if (!lql || sistr(apps[a].name, lq) || sistr(apps[a].key, lq)) lres[nres++] = a;
}
static void lr_add(int x, int y, int w, int h, int id) { if (nlr < MAXAPPS + 4) lr[nlr++] = (LR){x, y, w, h, id}; }
static int lhov(int x, int y, int w, int h) { return mx >= x && mx < x + w && my >= y && my < y + h; }
static void draw_launcher(void) {
    if (!launcher_open) return;
    lfilter();
    nlr = 0;
    const char *via = boot_mode == 1 ? "TK native (tinit)" : boot_mode == 2 ? "Mach/XNU (launchd)" : app_runtime ? "Mach/XNU via launchd" : "TK native via tinit";
    char vb[80];
    fmt(vb, sizeof vb, "Apps launch on %s", via);
    prop = 1;
    if (S.lfull) {
        glass(0, 0, W, H, 0, 0x14101E, 120);
        lp_x = 0; lp_y = 0; lp_w = W; lp_h = H;
        int sw = 420, sx = (W - sw) / 2, sy = top_h() + 34;
        rrecta(sx, sy, sw, 42, 21, 0xFFFFFF, 40);
        text(sx + 22, sy + 13, lql ? lq : "Search your apps", lql ? 0xFFFFFF : 0xC9C2D6);
        if (lql && (ticks / 50) % 2) rect(sx + 23 + textw(lq), sy + 11, 2, 20, 0xFFFFFF);
        int cell = 140, cols = (W - 80) / cell;
        if (cols > 7) cols = 7;
        int gx = (W - cols * cell) / 2, gy = sy + 72, ch_ = (H - bot_h() - 90 - gy) / ((nres + cols - 1) / cols > 0 ? (nres + cols - 1) / cols : 1); if (ch_ > 122) ch_ = 122;
        for (int i = 0; i < nres; i++) {
            int cx = gx + (i % cols) * cell, cy = gy + (i / cols) * ch_;
            if (lhov(cx + 13, cy - 8, 114, 108)) rrecta(cx + 13, cy - 8, 114, 108, 16, 0xFFFFFF, 34);
            draw_icon(lres[i], cx + 38, cy, 64);
            textc(cx + 70, cy + 72, apps[lres[i]].name, 0xFFFFFF);
            lr_add(cx + 13, cy - 8, 114, 108, lres[i]);
        }
        if (!nres) textc(W / 2, gy + 20, "No apps match. Try 'term' or 'set'.", 0xCCCCCC);
        textc(W / 2, H - bot_h() - 70, vb, 0xBFB8C8);
        int by = H - bot_h() - 44;
        static const char *pw[2] = {"Restart", "Shut down"};
        for (int i = 0; i < 2; i++) {
            int bx = W / 2 - 118 + i * 124;
            rrecta(bx, by, 112, 30, 15, 0xFFFFFF, lhov(bx, by, 112, 30) ? 70 : 36);
            textc(bx + 56, by + 7, pw[i], 0xFFFFFF);
            lr_add(bx, by, 112, 30, -2 - i);
        }
    } else {
        int dark = S.base == 2 || me.dark;
        lp_w = 480; lp_h = nres > 12 ? 566 : 470; if (lp_h > H - bot_h() - 16) lp_h = H - bot_h() - 16;
        lp_x = S.base == 2 ? 6 : (W - lp_w) / 2;
        lp_y = H - bot_h() - lp_h - 8;
        u32 bg = dark ? 0x232629 : 0xF3F3F3, fg = dark ? 0xEFF0F1 : 0x1B1B1B;
        rrecta(lp_x + 3, lp_y + 5, lp_w, lp_h, 10, 0, 60);
        rrecta(lp_x, lp_y, lp_w, lp_h, 10, bg, 248);
        rrect(lp_x + 20, lp_y + 18, lp_w - 40, 34, 17, dark ? 0x31363B : 0xFFFFFF);
        text(lp_x + 38, lp_y + 27, lql ? lq : "Search apps", lql ? fg : 0x8A8A8A);
        textb(lp_x + 24, lp_y + 66, S.base == 2 ? "Applications" : "Pinned", fg);
        for (int i = 0; i < nres; i++) {
            int cx = lp_x + 24 + (i % 4) * 108, cy = lp_y + 94 + (i / 4) * 98;
            if (lhov(cx, cy, 100, 90)) rrecta(cx, cy, 100, 90, 8, dark ? 0xFFFFFF : 0x000000, 24);
            draw_icon(lres[i], cx + 26, cy + 8, 48);
            const char *nm = apps[lres[i]].name;
            char sn[16];
            if (textw(nm) > 98) { int k = 0; while (nm[k] && nm[k] != ' ' && k < 15) { sn[k] = nm[k]; k++; } sn[k] = 0; nm = sn; }
            textc(cx + 50, cy + 64, nm, fg);
            lr_add(cx, cy, 100, 90, lres[i]);
        }
        int fy = lp_y + lp_h - 56;
        hline(lp_x, fy, lp_w, dark ? 0x3A3F45 : 0xDDDDDD);
        draw_clawd(lp_x + 22, fy + 14, 2, 0, 0, 0);
        text(lp_x + 54, fy + 12, me.name[0] ? me.name : "clawd", fg);
        text(lp_x + 54, fy + 28, boot_mode == 1 || (!boot_mode && !app_runtime) ? "apps via tinit" : "apps via launchd", 0x8A8A8A);
        static const char *pw[2] = {"Restart", "Power"};
        for (int i = 0; i < 2; i++) {
            int bx = lp_x + lp_w - 160 + i * 76;
            rrect(bx, fy + 14, 68, 28, 6, lhov(bx, fy + 14, 68, 28) ? (dark ? 0x3A3F45 : 0xE2E2E2) : (dark ? 0x2E3238 : 0xEAEAEA));
            textc(bx + 34, fy + 20, pw[i], fg);
            lr_add(bx, fy + 14, 68, 28, -2 - i);
        }
    }
    prop = 0;
}
static void launcher_click(void) {
    for (int i = 0; i < nlr; i++)
        if (lhov(lr[i].x, lr[i].y, lr[i].w, lr[i].h)) {
            int id = lr[i].id;
            launcher_set(0);
            if (id >= 0) win_open(id, 0);
            else if (id == -2) reboot();
            else poweroff();
            return;
        }
    if (!S.lfull && lhov(lp_x, lp_y, lp_w, lp_h)) return;
    if (S.dock && my >= dky && (S.dock != 4 || mx < dkw) && dock_click()) return;
    launcher_set(0);
}

/* ---- desktop icons ---- */
typedef struct { const char *label, *app, *arg; } DIc;
static const DIc dicons[] = {
    {"Home", "files", "/Users/clawd"},
    {"Welcome.txt", "notes", "/Users/clawd/Desktop/Welcome.txt"},
    {"Install", "install", 0},          /* last: only there when running from a stick or disc */
};
#define NDI ((int)(sizeof dicons / sizeof dicons[0]) - (!disk_live() || app_find("install") < 0))
static void draw_desk_icons(void) {
    if (!tm.icons) return;
    prop = 1;
    for (int i = 0; i < NDI; i++) {
        int x = 16 + left_w(), y = top_h() + 16 + i * 96;
        if (y + 84 > H - bot_h()) break;
        if (mx >= x && mx < x + 84 && my >= y && my < y + 84) rrecta(x, y - 4, 84, 88, 10, 0xFFFFFF, 40);
        if (dicons[i].arg && !scmp(dicons[i].app, "notes")) draw_doc_icon(x + 18, y + 2, 48);
        else draw_icon(app_find(dicons[i].app), x + 18, y + 2, 48);
        int tw = textw(dicons[i].label);
        text(x + 42 - tw / 2 + 1, y + 59, dicons[i].label, 0x000000);
        text(x + 42 - tw / 2, y + 58, dicons[i].label, 0xFFFFFF);
    }
    prop = 0;
}
static int desk_icon_click(void) {
    if (!tm.icons) return 0;
    for (int i = 0; i < NDI; i++) {
        int x = 16 + left_w(), y = top_h() + 16 + i * 96;
        if (mx >= x && mx < x + 84 && my >= y && my < y + 84) { win_open(app_find(dicons[i].app), dicons[i].arg); return 1; }
    }
    return 0;
}

/* ---- notifications ---- */
typedef struct { char t[40], b[96]; u32 until; } Toast;
static Toast toasts[3];
void toast(const char *t, const char *b) {
    toasts[2] = toasts[1];
    toasts[1] = toasts[0];
    scpy(toasts[0].t, t, sizeof toasts[0].t);
    scpy(toasts[0].b, b, sizeof toasts[0].b);
    toasts[0].until = ticks + 450;
    klog("notify: %s - %s", t, b); snd_play(SND_NOTIFY);
    redraw = 1;
}
static void draw_toasts(void) {
    int k = 0;
    for (int i = 0; i < 3; i++) {
        if (toasts[i].until <= ticks) continue;
        int x = W - 344, y = top_h() + 12 + k * 74;
        prop = 1; shadow(x, y, 330, 64, 16, 40);
        glass(x, y, 330, 64, 16, 0x24212B, 214);
        draw_logo(x + 14, y + 18, 26, accent(), 0xF6C8B4);
        textb(x + 52, y + 13, toasts[i].t, 0xFFFFFF);
        { int sv[4]; clip_save(sv); clip(x + 52, y, 268, 64); text(x + 52, y + 33, toasts[i].b, 0xC9C2D2); clip_load(sv); } prop = 0;
        k++;
    }
}

/* ---- windows ---- */
static u32 csave[2][16 * 16];
static void corners(Win *w, int r, int restore) {
    for (int side = 0; side < 2; side++)
        for (int k = 0; k < r; k++) {
            int yy = w->y + w->h - r + k;
            int in = rinset(r, r - 1 - k);
            for (int c = 0; c < r; c++) {
                int xx = side ? w->x + w->w - r + c : w->x + c;
                if (xx < 0 || xx >= W || yy < 0 || yy >= H) continue;
                int outside = side ? c >= r - in : c < in;
                if (!restore) csave[side][k * 16 + c] = bb[yy * W + xx];
                else if (outside) bb[yy * W + xx] = csave[side][k * 16 + c];
            }
        }
}
static int inlist(const char *k, const char *const *l) { for (; *l; l++) if (!scmp(k, *l)) return 1; return 0; }
static void draw_win(Win *w, int act) {
    static const char *const ui[] = {"files", "settings", "agent", "about", "guard", "install", "activity", 0}, *const plain[] = {"terminal", "linux", "sketch", "touchbar", 0};
    int age = (int)(ticks - w->born), glide = tm.glide && age < 14 && !w->max ? (14 - age) * (14 - age) / 9 : 0, own = w->app < napps && !apps[w->app].ext && !apps[w->app].prog;
    if (glide) redraw = 1;
    w->y += glide; night = DUSK; prop = 1;
    int r = w->max ? 0 : S.rad + (S.rad > 6 ? 2 : 0), x = w->x, y = w->y, ww = w->w, hh = w->h;
    if (r > 16) r = 16;
    if (tm.shadow) shadow(x, y, ww, hh, r, act ? tm.shadow : tm.shadow * 26 / 46);
    corners(w, r, 0);
    rrect(x, y, ww, hh, r, S.tile ? act ? S.frm : 0x3A3F4A : act ? mix(0, S.frm, 30) : S.frm);
    u32 tc = act ? S.tact : S.tin;
    int sv[4];
    clip_save(sv);
    clip(x + 1, y + 1, ww - 2, 29);
    rrect(x + 1, y + 1, ww - 2, hh - 2, r ? r - 1 : 0, tc);
    clip_load(sv);
    hline(x + 1, y + 30, ww - 2, mix(0, tc, 22));
    u32 ttx = act ? S.ttx : mix(S.ttx, S.tin, 170);
    buttons_draw(w, x, y, ww, act, tc, ttx);
    clip(x + 1, y + 31, ww - 2, hh - 32);
    rect(x + 1, y + 31, ww - 2, hh - 32, S.wbg); prop = night = 0;
    w->nhit = 0;
    prop = own && inlist(apps[w->app].key, ui); night = DUSK && own && !inlist(apps[w->app].key, plain);
    if (apps[w->app].draw) apps[w->app].draw(w, x + 1, y + 31, ww - 2, hh - 32);
    prop = 0; night = 0;
    clip_load(sv);
    if (!w->max && !S.tile) for (int i = 0; i < 3; i++) line(x + ww - 4 - i * 4, y + hh - 3, x + ww - 3, y + hh - 4 - i * 4, 0xB0AAA2);
    corners(w, r, 1); w->y -= glide;
}

/* ================================================================ input */
static void wake(void) { last_input = ticks; redraw = 1; }
u32 ui_quiet(void) { return ticks - last_input; }
/* a key is a person for certain; a pointer only when it moved at five different moments: a driver that comes back can twitch by itself */
static u32 handt, ptrt[5]; int person_since(u32 t) { return (handt && ticks - handt < t) || (ptrt[4] && ticks - ptrt[4] < t); }
static void moved(void) { if (ticks - ptrt[0] < 10) return; for (int i = 4; i; i--) ptrt[i] = ptrt[i - 1]; ptrt[0] = ticks | 1; }
void ui_key(int k) {
    if (upd_screen()) { upd_key(k); return; }
    if (serve_screen()) { serve_wake(); return; }
    wake();
    if (vr_on()) { vr_key(k); return; }
    if (!agent_input) { handt = ticks | 1; anet_person(); if (k == 27 && anet_esc()) return; }
    if (setup_on) { setup_key(k); return; }
    if (quick_on && k == 27) { quick_on = 0; return; }
    if (k == K_SUPER || k == K_F1) { launcher_set(!launcher_open); return; }
    if (launcher_open) {
        if (k == 27) launcher_set(0);
        else if (k == 8) { if (lql) lq[--lql] = 0; }
        else if (k == '\n') { lfilter(); if (nres) { int a = lres[0]; launcher_set(0); win_open(a, 0); } }
        else if (k >= 32 && k < 127 && lql < 30) { lq[lql++] = (char)k; lq[lql] = 0; }
        return;
    }
    if (k == (K_CTRL | K_LEFT) || k == (K_CTRL | K_RIGHT)) { ws_go(wspace + (k == (K_CTRL | K_RIGHT) ? 1 : -1)); return; }
    Win *f = win_focused();
    if (k == K_F1 + 10 && f) { toggle_max(f); return; }                       /* F11 */
    if (f && apps[f->app].onkey) apps[f->app].onkey(f, k);
}
void ui_move(int x, int y) {
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= W) x = W - 1;
    if (y >= H) y = H - 1;
    if (x == mx && y == my) return;
    mx = x; my = y;
    if (!agent_input) { moved(); anet_person(); }
    redraw = 1;
    if (setup_on) return;
    if (!mb_down) gui_hover();
    if (cl_drag) { cl_x = mx - cl_offx; cl_y = my - cl_offy; cl_moved = 1; cl_vy = 0; return; }
    Win *w;
    if (drag_id && (w = win_get(drag_id))) {
        w->x = mx - drag_ox;
        w->y = my - drag_oy;
        if (w->y < top_h()) w->y = top_h();
        if (w->y > H - 40) w->y = H - 40;
        if (w->x > W - 60) w->x = W - 60;
        if (w->x + w->w < 60) w->x = 60 - w->w;
    } else if (rs_id && (w = win_get(rs_id))) {
        w->w = mx - w->x; w->h = my - w->y;
        if (w->w < 280) w->w = 280;
        if (w->h < 180) w->h = 180;
    } else if (cap_id && mb_down && (w = win_get(cap_id)) && apps[w->app].drag)
        apps[w->app].drag(w, mx - (w->x + 1), my - (w->y + 31));
}
int ui_held(void) { return mb_down; }
void ui_button(int down) {
    if (upd_screen()) { mb_down = 0; if (down) upd_key(0); return; }
    if (vr_on()) { mb_down = 0; vr_click(down); return; }
    wake();
    if (!agent_input) { handt = ticks | 1; anet_person(); }
    if (!down) {
        mb_down = 0;
        gui_release();
        if (cl_drag) { cl_drag = 0; if (!cl_moved) clawd_pet(); }
        drag_id = rs_id = cap_id = 0;
        return;
    }
    if (anet_click(mx, my, !agent_input)) return;
    if (setup_on) { setup_click(mx, my); return; }
    if (quick_click()) return;
    mb_down = 1;
    if (launcher_open) { launcher_click(); return; }
    if (clawd_hit(mx, my)) { cl_drag = 1; cl_moved = 0; cl_offx = mx - cl_x; cl_offy = my - cl_y; return; }
    if (S.top && my < top_h() && ws_click()) return;
    if (my < top_h()) { if (mx < tb_launch_x1) launcher_set(1); else if (mx > W - 260) { quick_on = !quick_on; redraw = 1; } return; }
    if (ws_click()) return;
    if (!S.top && S.dock != 2 && S.dock != 3 && my >= H - 42 && mx > W - 70) { quick_on = !quick_on; redraw = 1; return; }
    if ((S.dock == 2 || S.dock == 3) && my >= H - bot_h() && mx > W - 200) { quick_on = !quick_on; redraw = 1; return; }
    if (S.dock == 4 ? mx < left_w() && dock_click() : S.dock && my >= H - bot_h() && dock_click()) return;
    for (int i = nz - 1; i >= 0; i--) {
        Win *w = win_get(zo[i]);
        if (!w || HID(w)) continue;
        if (mx < w->x || mx >= w->x + w->w || my < w->y || my >= w->y + w->h) continue;
        win_focus(w);
        int b = tb_hit(w, mx, my);
        if (b == 1) { win_close(w); return; }
        if (b == 2) { w->min = 1; focus_top(); return; }
        if (b == 3) { toggle_max(w); return; }
        if (my < w->y + 30) {
            if (last_title_id == w->id && ticks - last_title_t < 40) { toggle_max(w); last_title_id = 0; return; }
            last_title_id = w->id;
            last_title_t = ticks;
            if (!w->max && !S.tile) { drag_id = w->id; drag_ox = mx - w->x; drag_oy = my - w->y; }
            return;
        }
        if (!w->max && !S.tile && mx >= w->x + w->w - 14 && my >= w->y + w->h - 14) { rs_id = w->id; return; }
        cap_id = w->id;
        if (apps[w->app].click) apps[w->app].click(w, mx - (w->x + 1), my - (w->y + 31));
        return;
    }
    desk_icon_click();
}

/* ================================================================ frame */
static const char *CUR[] = {
    "X...........", "XX..........", "XOX.........", "XOOX........", "XOOOX.......", "XOOOOX......",
    "XOOOOOX.....", "XOOOOOOX....", "XOOOOOOOX...", "XOOOOOOOOX..", "XOOOOOXXXXX.", "XOOXOOX.....",
    "XOX.XOOX....", "XX..XOOX....", "X....XOOX...", ".....XOOX...", "......XX....",
};
static void draw_cursor(void) {
    for (int r = 0; r < 17; r++)
        for (int c = 0; c < 12; c++) {
            char ch = CUR[r][c];
            if (ch == 'X') px(mx + c, my + r, 0x000000);
            else if (ch == 'O') px(mx + c, my + r, 0xFFFFFF);
        }
    if (agent_cmds && ticks - agent_last < 400) {
        rrect(mx + 12, my + 14, 50, 16, 8, 0x8BD17C);
        text(mx + 17, my + 14, "agent", 0x12301A);
    }
}
void set_wall(int n) { int c = wall_count(); wallp = ((n % c) + c) % c; wall_render(wallp); redraw = 1; }
void set_style(int s) {
    style = ((s % NSTY) + NSTY) % NSTY;
    if (theme_get("style")[0]) theme_set("style", style_names[style]);
    theme_apply(); set_wall(theme_get("wallpaper")[0] ? katoi(theme_get("wallpaper")) : S.wall);
    for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].x < left_w()) wins[i].x = left_w() + 6;
    for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].max) { wins[i].max = 0; toggle_max(&wins[i]); }
    char b[64];
    fmt(b, sizeof b, "Ta-da! %s style.", style_names[style]);
    clawd_say(b, 3);
}
void ui_init(void) {
    mx = W / 2; my = H / 2;
    set_style(0);
    last_input = ticks;
}
void ui_frame(void) {
    unclip(); prop = night = 0;
    wall_blit(); tile_all();
    if (upd_screen()) { upd_draw(); flip(); return; }
    if (serve_screen()) { serve_draw(); anet_draw(); flip(); return; }
    if (vr_on()) { vr_draw(); flip(); return; }
    if (setup_on) { setup_draw(); anet_draw(); draw_cursor(); flip(); return; }
    net_pump();
    draw_desk_icons();
    for (int i = 0; i < nz; i++) {
        Win *w = win_get(zo[i]);
        if (w && !HID(w)) draw_win(w, w->id == focus_id);
        net_pump();
    }
    unclip();
    draw_topbar();
    draw_dock();
    if (port_lookup("com.tandem.WindowServer") < 0) {
        const char *m = has_pers(PERS_MACH) ? "WindowServer exited - launchd is restarting it" : "compositor exited - tinit is restarting it";
        int w = textw(m) + 40;
        rrect(W / 2 - w / 2, top_h() + 10, w, 30, 15, 0xE5484D);
        textc(W / 2, top_h() + 17, m, 0xFFFFFF);
    }
    draw_clawd_layer();
    draw_launcher();
    quick_draw();
    draw_toasts();
    tb_osd();
    bat_osd();
    anet_draw();
    draw_cursor();
    flip();
}

/* ================================================================ boot */
static void bg_boot(void) { grad(0, 0, W, H, 0x0D0B12, 0x1F1828); }
void boot_menu(void) {
    static const char *ent[3] = {"Tandem OS  -  dual kernel", "Tandem OS  -  TK native kernel only", "Tandem OS  -  Mach/XNU personality only"};
    static const char *sub[3] = {
        "TK native + Mach/XNU personalities side by side, tinit and launchd both run",
        "The native TK kernel personality, tinit as init",
        "XNU-style Mach personality (tasks, ports, BSD layer), launchd as init"};
    int sel = 0, autob = 1, go = 0, sll = 0;
    char sl[64];
    int quick = sizeof(void *) == 8;                                          /* CCL already asked: only a key pressed right now opens this one as well */
    u32 deadline = ticks + (quick ? 50 : 600);
    mx = W / 2; my = H - 60;
    ser_puts("TandemBoot: choose with 'boot 1' (dual), 'boot 2' (TK) or 'boot 3' (Mach/XNU). Default 1 in 6 s.\n");
    int bx = W / 2 - 330, by0 = H / 2 - 40;
    while (!go) {
        int k;
        while ((k = kb_get()) >= 0) {
            autob = 0;
            if (k == K_UP && sel > 0) sel--;
            else if (k == K_DOWN && sel < 2) sel++;
            else if (k == '\n') go = 1;
            else if (k >= '1' && k <= '3') { sel = k - '1'; go = 1; }
        }
        int dx, dy, b;
        while (ms_get(&dx, &dy, &b)) {
            mx += dx; my += dy;
            if (mx < 0) mx = 0;
            if (my < 0) my = 0;
            if (mx >= W) mx = W - 1;
            if (my >= H) my = H - 1;
            for (int i = 0; i < 3; i++)
                if (mx >= bx && mx < bx + 660 && my >= by0 + i * 76 && my < by0 + i * 76 + 66) {
                    if (sel != i) autob = 0;
                    sel = i;
                    if (b & 1) go = 1;
                }
        }
        int c;
        while ((c = ser_getc()) >= 0) {
            if (c == '\r') continue;
            if (c == '\n') {
                sl[sll] = 0;
                if (starts(sl, "boot ")) { int n = katoi(sl + 5); if (n >= 1 && n <= 3) { sel = n - 1; go = 1; } }
                sll = 0;
            } else if (sll < 62) sl[sll++] = (char)c;
        }
        if (autob && (int)(ticks - deadline) >= 0) go = 1;
        unclip();
        bg_boot();
        if (quick && autob) { draw_clawd(W / 2 - 36, H / 2 - 60, 6, (ticks / 40) & 1, 0, 0); flip(); plat_idle(); continue; }
        draw_clawd(W / 2 - 36, by0 - 210, 6, (ticks / 40) & 1, (ticks % 300) < 12, 0);
        texts(W / 2 - 5 * 24, by0 - 140, "TandemBoot", 0xFFFFFF, 3);
        textc(W / 2, by0 - 82, "Choose a kernel to start", 0xB8AFC4);
        for (int i = 0; i < 3; i++) {
            int y = by0 + i * 76;
            rrect(bx, y, 660, 66, 12, i == sel ? 0xD97757 : 0x2A2433);
            textb(bx + 24, y + 14, ent[i], 0xFFFFFF);
            text(bx + 24, y + 36, sub[i], i == sel ? 0xFFE9DF : 0xA79FB3);
        }
        char tip[120];
        if (autob) fmt(tip, sizeof tip, "Up/Down and Enter to choose  \xFA  booting the highlighted kernel in %d s", (int)(deadline - ticks) / 100 + 1);
        else fmt(tip, sizeof tip, "Up/Down and Enter to choose  \xFA  agents: send 'boot N' on COM1");
        textc(W / 2, by0 + 250, tip, 0x8E86A0);
        draw_cursor();
        flip();
        plat_idle();
    }
    boot_mode = sel;
    klog("TandemBoot: booting entry %d (%s)", sel + 1, ent[sel]);
}

static char blines[40][110];
static int nbl;
void boot_log(const char *s) {
    klog("%s", s);
    if (nbl == 40) { memmove(blines[0], blines[1], sizeof blines[0] * 39); nbl = 39; }
    scpy(blines[nbl++], s, 110);
    unclip();
    rect(0, 0, W, H, 0x0B0A0F);
    draw_clawd(W / 2 - 36, 36, 6, 0, 0, 0);
    textc(W / 2, 108, "Tandem OS", 0xFFFFFF);
    int maxl = (H - 160) / 18;
    int st = nbl > maxl ? nbl - maxl : 0;
    for (int i = st; i < nbl; i++) textp(48, 146 + (i - st) * 18, blines[i], 0xC9C2D2);
    flip();
    if (sizeof(void *) == 4) sleep_ticks(4);
}
/* Clawd when it all went wrong. u is one of his pixels, t the time in ms. */
static void sad_clawd(int cx, int y, int u, u32 t) {
    static const signed char rain[14] = {-9, -7, -6, -4, -3, -1, 0, 1, 3, 4, 6, 7, 8, 9};
    int x = cx - 6 * u, sob = (int)(t / 180 % 4 == 1) * u / 4, gy = y + 12 * u;
    u32 body = 0xB9684E, dark = 0x9A5340, tear = 0x7CC7F5;
    for (int i = 0; i < 14; i++) {                                           /* his own rain cloud */
        int d = (int)((t / 3 + (u32)i * 137) % (u32)(12 * u));
        rect(cx + rain[i] * u - u / 2, y - u + d, u / 4, u * 2 / 3, 0x5C86A8);
    }
    for (int i = 0; i < 5; i++) circ(cx + (i - 2) * 3 * u, y - 3 * u + (i & 1 ? -u : 0), (i == 2 ? 9 : 7) * u / 4, 0x6D7078, 255);
    rrect(cx - 8 * u, y - 3 * u, 16 * u, 2 * u, u, 0x6D7078);
    for (int r = 0; r < 5; r++) hline(cx - (9 + r) * u, gy + r * u / 5, 2 * (9 + r) * u, 0x3E6E92);        /* the puddle */
    for (int r = 5; r < 9; r++) hline(cx - (18 - r) * u, gy + r * u / 5, 2 * (18 - r) * u, 0x3E6E92);
    rect(cx - 13 * u, gy, 26 * u, u, 0x3E6E92); rect(cx - 11 * u, gy + u, 22 * u, u / 2, 0x3E6E92);
    { int w = (int)(t / 60 % 40) * u / 8; rect(cx - 4 * u - w, gy + u / 3, 2 * w, u / 6 + 1, 0x7FB4D6); }
    for (int i = 0; i < 4; i++) { static const u8 lx[4] = {2, 4, 7, 9}; rect(x + lx[i] * u, y + 9 * u, u, 3 * u, dark); }
    rect(x + 2 * u, y + 2 * u + sob, 8 * u, 8 * u - sob, body);
    rect(x + 2 * u, y + 2 * u + sob, 8 * u, u / 2, 0xC97F66);
    for (int i = 0; i < 4; i++) { rect(x + u - i * u / 3, y + 6 * u + i * u + sob, u + u / 3, u, dark); rect(x + 10 * u - u / 3 + i * u / 3, y + 6 * u + i * u + sob, u + u / 3, u, dark); }   /* arms hanging down */
    for (int e = 0; e < 2; e++) {
        int ex = x + (e ? 7 : 3) * u, ey = y + 4 * u + sob;
        rect(ex, ey, 2 * u, 2 * u, 0x1B1614);                                /* big wet eyes */
        rect(ex + u / 4, ey + u / 4, u * 2 / 3, u * 2 / 3, 0xFFFFFF);
        rect(ex + u * 5 / 4, ey + u, u / 3, u / 3, 0xFFFFFF);
        rect(ex, ey + 2 * u - u / 3, 2 * u, u / 3, tear);
        for (int k = 0; k < 8; k++) rect(ex + k * u / 4, ey - u * 3 / 4 - (e ? 7 - k : k) * u / 10, u / 4 + 1, u / 3, 0x4A2318);   /* eyebrows up in the middle */
        rect(ex + u / 3, ey + 2 * u, u * 4 / 3, gy - ey - 2 * u, 0x5FB3E8);  /* streams of tears */
        for (int k = 0; k < 5; k++) { int d = (int)((t / 4 + (u32)k * 97 + (u32)e * 40) % (u32)(gy - ey - 3 * u)); rect(ex + u * 2 / 3, ey + 2 * u + d, u / 2, u * 3 / 4, 0xC8EBFF); }
    }
    for (int k = -6; k <= 6; k++) rect(cx + k * u / 6 - u / 12, y + 7 * u + sob + k * k * u / 40 + (int)(t / 90 & 1) * (k & 1), u / 5 + 1, u / 2, 0x4A2318);      /* a wobbling lip */
}
int panicking;
#if defined(__i386__)
static u32 panic_ms(void) { return (u32)(rdtsc() >> 21); }                   /* about right is good enough to cry by */
#else
u64 plat_ns(void);
static u32 panic_ms(void) { return (u32)(plat_ns() / 1000000); }
#endif
void panic_plain(void) {                                                     /* when even the panic screen crashes: no text, no Clawd, but not a silent freeze either */
    for (int y = 0; bb && y < H; y++) { for (int x = 0; x < W; x++) bb[y * W + x] = y / 40 & 1 ? 0x8E1B26 : 0x2B0F14; plat_present_span(bb + y * W, y, 0, W - 1); }
    plat_present_end();
}
void panic_screen(const char *what, const char *detail) {                    /* doesn't return */
    panicking = 1;
    gfx_screen();
    if (!bb) for (;;) ;
    int u = H >= 760 ? 16 : 12, y = H / 2 - 15 * u;
    char b[120];
    if (y < 5 * u) y = 5 * u;
    for (int first = 1;; first = 0) {
        u32 t = panic_ms();
        unclip();
        rect(0, 0, W, H, 0x1A2030);
        sad_clawd(W / 2, y, u, t);
        int ty = y + 15 * u;
        texts(W / 2 - 15 * 12, ty, "Tandem crashed.", 0xFFFFFF, 3);
        textc(W / 2, ty + 56, "Clawd is very, very sorry.", 0xA9C4DC);
        textb(W / 2 - textw(what) / 2, ty + 92, what, 0xFFD9A8);
        { int n = slen(detail), c = n > 110 ? 110 : n; char l[112]; while (n > 110 && c > 60 && detail[c] != ' ') c--; scpy(l, detail, c + 1); textc(W / 2, ty + 114, l, 0xFFD9A8); textc(W / 2, ty + 132, detail + c, 0xFFD9A8); }
        fmt(b, sizeof b, "Tandem " TANDEM_VERSION " " TANDEM_ARCH "  \xFA  %s  \xFA  %s", plat_name(), cpu_brand);
        textc(W / 2, ty + 156, b, 0x8FA3B8);
        textc(W / 2, ty + 180, "Take a photo of this, then hold the power button to turn the computer off.", 0xFFFFFF);
        flip();
        if (first) klog("PANIC: %s; %s", what, detail);                      /* after drawing: the log could hang */
        while (panic_ms() - t < 40) ;
    }
}
