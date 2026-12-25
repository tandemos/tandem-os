/* Tandem OS - the desktops. Part of ui.c: how each one looks and behaves (the names say after which desktop), colour palettes, workspaces and tiling. */
typedef struct {
    int top; u32 topc; int topa; u32 toptx;
    int dock, btnleft, rad;                                                   /* dock: 0 none, 1 floating, 2 panel, 3 taskbar in the middle, 4 at the left */
    u32 tact, tin, ttx, wbg, acc, frm;
    int lfull, wall;
    int base, deco, tile;                                                     /* base: whose bar and menu; deco: window buttons, D_...; tile: gap + 1, windows arrange themselves */
    const char *menu; u32 dockc;                                              /* words at the left of the bar; the panel's colour, 0 the usual */
} Sh;
enum { D_AUTO, D_FLAT, D_CIRC, D_PAN, D_BEVEL, D_NONE, D_NEXT, D_UNITY, D_GNOME, D_DOTS };
const char *style_names[] = {"Tandem", "GNOME", "KDE", "Mac", "Windows", "Ubuntu", "Cinnamon", "XFCE", "MATE", "LXQt", "LXDE", "Budgie", "Pantheon", "Deepin", "COSMIC", "Unity", "Enlightenment", "i3", "Sway", "Hyprland", "WindowMaker", "CDE", "Trinity", "GNOME2", "Fluxbox", "Openbox", "IceWM", "FVWM", "JWM", "bspwm", "awesome", "dwm", "Qtile", "niri", "xmonad", "Wayfire", "Lumina", "UKUI", "Cutefish", "GNUstep", "macOS 27", "Mac OS X", "Mac OS 9", "System 7"};
#define NSTY ((int)(sizeof shs / sizeof *shs))
int style_count(void);
static const Sh shs[] = {
    {28, 0x17141C, 215, 0xF4EFE8, 1, 1, 10, 0xF6F1EA, 0xEAE4DC, 0x2A2522, 0xFFFFFF, 0xD97757, 0xB9AFA4, 1, 0, 0, D_DOTS, 0, 0, 0},
    {32, 0x000000, 255, 0xFFFFFF, 0, 0, 12, 0xEBEBEB, 0xF6F5F4, 0x2E3436, 0xFFFFFF, 0x3584E4, 0xBFBDBA, 1, 1, 1, D_GNOME, 0, "Activities", 0},
    {0, 0, 0, 0, 2, 0, 5, 0xDEE0E2, 0xEFF0F1, 0x232629, 0xFCFCFC, 0x3DAEE9, 0x9EA2A8, 0, 2, 2, D_FLAT, 0, 0, 0},
    {26, 0xF5F5F5, 200, 0x1D1D1F, 1, 1, 11, 0xE8E6E5, 0xF5F5F5, 0x3C3C3C, 0xFFFFFF, 0x007AFF, 0xB4B4B4, 1, 4, 3, D_DOTS, 0, 0, 0},
    {0, 0, 0, 0, 3, 0, 8, 0xF3F3F3, 0xFAFAFA, 0x1B1B1B, 0xFFFFFF, 0x0067C0, 0xA8A8A8, 0, 3, 4, D_FLAT, 0, 0, 0},
    {28, 0x1D1A1E, 255, 0xFFFFFF, 4, 0, 11, 0xEBEBEB, 0xFAFAFA, 0x2D2D2D, 0xFFFFFF, 0xE95420, 0xBDB8BC, 1, 5, 1, D_CIRC, 0, "Activities", 0x241F25},
    {0, 0, 0, 0, 2, 0, 8, 0xE3E6E0, 0xF2F2F0, 0x303030, 0xFFFFFF, 0x6DAE4F, 0xB4B8B0, 0, 6, 2, D_CIRC, 0, 0, 0x2B2D2B},
    {26, 0x23262B, 235, 0xE8EBEF, 1, 0, 6, 0xDDE2E7, 0xEDF0F2, 0x2B3138, 0xFFFFFF, 0x4A90D9, 0xA9B1B9, 0, 7, 1, D_FLAT, 0, "Applications", 0},
    {26, 0x3B3E38, 255, 0xECEEE6, 2, 0, 7, 0xDCE0D3, 0xEDEFE8, 0x33372E, 0xFFFFFF, 0x7FA650, 0xAAB0A0, 0, 6, 1, D_FLAT, 0, "Applications   Places   System", 0x3B3E38},
    {0, 0, 0, 0, 2, 0, 4, 0xD8E3EC, 0xEAF0F4, 0x24313B, 0xFFFFFF, 0x4F9FDB, 0xA3B2BE, 0, 7, 2, D_FLAT, 0, 0, 0x26323B},
    {0, 0, 0, 0, 2, 0, 3, 0xCFD9E3, 0xE6EBF0, 0x222A33, 0xFFFFFF, 0x3C78B4, 0x98A4B0, 0, 7, 2, D_BEVEL, 0, 0, 0xD7DEE5},
    {30, 0x1F242C, 225, 0xEEF1F5, 1, 0, 9, 0xE4E7EB, 0xF1F3F5, 0x2A3038, 0xFFFFFF, 0x5294E2, 0xAEB5BD, 0, 8, 0, D_CIRC, 0, 0, 0},
    {26, 0x20160F, 70, 0xFFFFFF, 1, 0, 9, 0xEDEDED, 0xF7F7F7, 0x3A3A3A, 0xFFFFFF, 0x3689E6, 0xB8B8B8, 0, 9, 1, D_PAN, 0, "Applications", 0},
    {0, 0, 0, 0, 3, 0, 14, 0xF7F8FA, 0xFFFFFF, 0x20242B, 0xFFFFFF, 0x0081FF, 0xBCC3CC, 1, 8, 4, D_FLAT, 0, 0, 0},
    {30, 0x1B1B1B, 240, 0xEDEDED, 1, 0, 12, 0xDCE4E6, 0xEBF0F1, 0x1F2A2D, 0xFFFFFF, 0x2AA1B3, 0xA4B2B5, 0, 10, 1, D_FLAT, 0, "Workspaces   Applications", 0x1B1B1B},
    {24, 0x3C3B37, 235, 0xF3F0EA, 4, 0, 7, 0x4A4944, 0x5B5A55, 0xE6E2DA, 0xFFFFFF, 0xDD4814, 0x33322E, 1, 5, 0, D_UNITY, 0, 0, 0x2C1A27},
    {22, 0x1C1C1C, 200, 0xE4E4E4, 1, 0, 5, 0x3A3A3A, 0x4A4A4A, 0xF0F0F0, 0xFFFFFF, 0x3399FF, 0x202020, 0, 10, 1, D_CIRC, 0, "Menu", 0x1C1C1C},
    {22, 0x000000, 255, 0xD7D7D7, 0, 0, 0, 0x285577, 0x222222, 0xFFFFFF, 0xFFFFFF, 0x4C7899, 0x4C7899, 0, 10, 1, D_NONE, 1, "i3", 0},
    {24, 0x10151A, 235, 0xE2EAF0, 0, 0, 0, 0x1F4E5F, 0x1A2229, 0xFFFFFF, 0xFFFFFF, 0x2FA7A0, 0x2FA7A0, 0, 7, 1, D_NONE, 7, "Sway", 0},
    {30, 0x11111B, 170, 0xE6EDFF, 0, 0, 12, 0xE3E6F5, 0xD2D6E6, 0x23263A, 0xFFFFFF, 0x7C6FF0, 0x33CCFF, 1, 11, 1, D_NONE, 13, "Hyprland", 0},
    {0, 0, 0, 0, 4, 0, 0, 0x000000, 0x7F7F87, 0xFFFFFF, 0xFFFFFF, 0x55558C, 0x000000, 0, 12, 2, D_NEXT, 0, 0, 0x52525F},
    {0, 0, 0, 0, 2, 0, 0, 0xB24D7A, 0xAEB2C3, 0xFFFFFF, 0xFFFFFF, 0xB24D7A, 0x5C6178, 0, 13, 2, D_BEVEL, 0, 0, 0xAEB2C3},
    {0, 0, 0, 0, 2, 0, 3, 0x3E7CC8, 0x9DB3CC, 0xFFFFFF, 0xFFFFFF, 0x3E7CC8, 0x2A5A96, 0, 14, 2, D_BEVEL, 0, 0, 0xD9DFE6},
    {26, 0xEDECEB, 255, 0x2E2E2E, 2, 0, 5, 0x86ABD9, 0xD9D5D0, 0x1C1C1C, 0xFFFFFF, 0x5B87BE, 0x8C8984, 0, 1, 1, D_BEVEL, 0, "Applications   Places   System", 0xEDECEB},
    {0, 0, 0, 0, 2, 0, 0, 0x3E5871, 0x23282E, 0xF0F3F6, 0xFFFFFF, 0x4E7CA8, 0x14181C, 0, 7, 2, D_FLAT, 0, 0, 0x2B3138},
    {0, 0, 0, 0, 0, 0, 3, 0x46505C, 0x2E343B, 0xF1F3F5, 0xFFFFFF, 0x5F84A8, 0x1B1F24, 0, 10, 1, D_FLAT, 0, 0, 0},
    {0, 0, 0, 0, 2, 0, 0, 0x2F5FA8, 0x8A93A0, 0xFFFFFF, 0xFFFFFF, 0x2F5FA8, 0x5A6270, 0, 12, 2, D_BEVEL, 0, 0, 0xC3C7CF},
    {0, 0, 0, 0, 4, 0, 0, 0x2E7D7A, 0x8F9A9A, 0xFFFFFF, 0xFFFFFF, 0x2E7D7A, 0x4C5656, 0, 13, 2, D_BEVEL, 0, 0, 0xA9B4B4},
    {0, 0, 0, 0, 2, 0, 2, 0x4C6C8C, 0x777F88, 0xFFFFFF, 0xFFFFFF, 0x4C6C8C, 0x3C444C, 0, 9, 2, D_BEVEL, 0, 0, 0x5C646C},
    {24, 0x1D2021, 255, 0xEBDBB2, 0, 0, 0, 0x3C3836, 0x282828, 0xEBDBB2, 0xFFFFFF, 0xB57614, 0xB57614, 0, 10, 1, D_NONE, 11, "bspwm", 0},
    {22, 0x222222, 255, 0xBBBBBB, 0, 0, 0, 0x535D6C, 0x222222, 0xFFFFFF, 0xFFFFFF, 0x535D6C, 0x535D6C, 0, 10, 1, D_FLAT, 1, "awesome", 0},
    {20, 0x222222, 255, 0xBBBBBB, 0, 0, 0, 0x005577, 0x222222, 0xEEEEEE, 0xFFFFFF, 0x005577, 0x005577, 0, 12, 1, D_NONE, 1, "dwm", 0},
    {24, 0x171C24, 245, 0xD6E0EE, 0, 0, 0, 0x215578, 0x1B2230, 0xFFFFFF, 0xFFFFFF, 0x2F7CB0, 0x2F7CB0, 0, 11, 1, D_NONE, 5, "Qtile", 0},
    {26, 0x101014, 190, 0xF2F2F7, 0, 0, 14, 0x2B2B35, 0x1D1D24, 0xF2F2F7, 0xFFFFFF, 0xE0852F, 0xE0852F, 1, 6, 1, D_NONE, 17, "niri", 0},
    {20, 0x000000, 255, 0xB8D6B8, 0, 0, 0, 0x3A3A3A, 0x1A1A1A, 0xFFFFFF, 0xFFFFFF, 0xC23B3B, 0xC23B3B, 0, 13, 1, D_NONE, 1, "xmonad", 0},
    {28, 0x13202B, 120, 0xFFFFFF, 1, 0, 11, 0xDCE7EE, 0xEEF4F7, 0x1F2D36, 0xFFFFFF, 0x3BA7C9, 0x9FB4BF, 1, 1, 1, D_CIRC, 0, "Menu", 0x13202B},
    {0, 0, 0, 0, 2, 0, 4, 0xD7DDE8, 0xEDF0F5, 0x252D3A, 0xFFFFFF, 0x4169B8, 0x98A3B8, 0, 5, 2, D_FLAT, 0, 0, 0x38435A},
    {0, 0, 0, 0, 2, 0, 9, 0xEEF2FA, 0xFAFBFE, 0x20242E, 0xFFFFFF, 0x3D6BE5, 0xB9C3DB, 0, 8, 4, D_FLAT, 0, 0, 0x2A3040},
    {26, 0xFFFFFF, 120, 0x26282C, 1, 0, 13, 0xF4F5F8, 0xFBFBFD, 0x26282C, 0xFFFFFF, 0x3385FF, 0xC4C8D0, 1, 3, 3, D_CIRC, 0, 0, 0},
    {0, 0, 0, 0, 4, 0, 0, 0x3E3E46, 0xB4B4BC, 0xFFFFFF, 0xFFFFFF, 0x5F5F86, 0x000000, 0, 14, 2, D_NEXT, 0, 0, 0xA2A2AA},
    {28, 0xFFFFFF, 36, 0xFFFFFF, 1, 1, 18, 0xF1F2F6, 0xF8F8FB, 0x1D1D1F, 0xFFFFFF, 0x0A84FF, 0xD3D5DC, 1, 1, 3, D_DOTS, 0, 0, 0},
    {22, 0xF7F7F7, 235, 0x101010, 1, 1, 8, 0xDADADA, 0xF0F0F0, 0x101010, 0xFFFFFF, 0x2A6FD6, 0x8E8E8E, 0, 4, 3, D_DOTS, 0, 0, 0},
    {20, 0xDDDDDD, 255, 0x000000, 0, 1, 0, 0xCCCCCC, 0xE8E8E8, 0x000000, 0xFFFFFF, 0x5A5AB5, 0x3A3A3A, 0, 14, 3, D_BEVEL, 0, 0, 0},
    {20, 0xFFFFFF, 255, 0x000000, 0, 1, 0, 0xEEEEEE, 0xFFFFFF, 0x000000, 0xFFFFFF, 0x333399, 0x000000, 0, 12, 3, D_BEVEL, 0, 0, 0},
};
static Sh cs = {28, 0x17141C, 215, 0xF4EFE8, 1, 1, 10, 0xF6F1EA, 0xEAE4DC, 0x2A2522, 0xFFFFFF, 0xD97757, 0xB9AFA4, 1, 0, 0, D_DOTS, 0, 0, 0};      /* the style with the theme over it (theme.h) */
#define S cs
int style_count(void) { return NSTY; }

/* ---- colour palettes, after the well-known themes of that name */
static const struct { const char *n; u32 bg, ink, acc; int dark; } pals[] = {{"nord", 0x2E3440, 0xECEFF4, 0x5E81AC, 1}, {"dracula", 0x282A36, 0xF8F8F2, 0x9A6BE0, 1}, {"catppuccin", 0x1E1E2E, 0xCDD6F4, 0x9B6FE0, 1}, {"latte", 0xEFF1F5, 0x3C3F56, 0x8839EF, 0},
    {"gruvbox", 0x282828, 0xEBDBB2, 0xC4631A, 1}, {"solarized", 0x002B36, 0xE0DCC8, 0x268BD2, 1}, {"solarized-light", 0xFDF6E3, 0x3F5259, 0x268BD2, 0}, {"tokyo-night", 0x1A1B26, 0xC0CAF5, 0x4F78D8, 1}, {"everforest", 0x2D353B, 0xD3C6AA, 0x6C8B45, 1},
    {"rose-pine", 0x191724, 0xE0DEF4, 0xB4637A, 1}, {"monokai", 0x272822, 0xF8F8F2, 0x628C14, 1}, {"one-dark", 0x282C34, 0xD7DAE0, 0x3F87C9, 1}, {"adwaita", 0x242424, 0xFFFFFF, 0x3584E4, 1}, {"breeze", 0x232629, 0xFCFCFC, 0x2A8FC4, 1}, {"arc", 0x383C4A, 0xD9DFE8, 0x5294E2, 1}, {"kanagawa", 0x1F1F28, 0xDCD7BA, 0x5C7CC0, 1}};
#define NPAL ((int)(sizeof pals / sizeof *pals))
int pal_count(void) { return NPAL; }
const char *pal_get(int i, u32 *bg, u32 *ink, u32 *acc) { if (i < 0 || i >= NPAL) return 0; *bg = pals[i].bg; *ink = pals[i].ink; *acc = pals[i].acc; return pals[i].n; }
/* a small picture of a desktop, for Settings */
void style_card(int i, int x, int y, int w, int h) {
    const Sh *s = &shs[i]; int sv = night, pv = prop; night = prop = 0; u32 a, b; wall_colours(s->wall, &a, &b); grad(x, y, w, h, a, b);
    int t = s->top ? 7 : 0, d = s->dock; if (t) rect(x, y, w, t, s->topc);
    u32 dc = s->dockc ? s->dockc : s->base == 4 ? 0xF1F0F3 : 0x24212B; int bx = d == 4 ? 12 : 0, by = d == 2 || d == 3 ? 9 : 0;
    if (d == 1) rrect(x + w / 4, y + h - 11, w / 2, 8, 3, dc); else if (by) rect(x, y + h - by, w, by, dc); else if (d == 4) rect(x, y + t, 9, h - t, dc);
    for (int k = 0; k < (d ? 4 : 0); k++) { static const u32 ic[4] = {0x57E389, 0x62A0EA, 0xF8C25C, 0xE57373}; if (d == 4) rect(x + 2, y + t + 4 + k * 8, 5, 5, ic[k]); else rect(d == 2 ? x + 4 + k * 8 : x + w / 2 - 16 + k * 8, y + h - (d == 1 ? 9 : 7), 5, 5, ic[k]); }
    int n = s->tile ? 2 : 1, g = s->tile ? s->tile / 3 : 0, W_ = s->tile ? (w - 3 * g) / 2 : w * 56 / 100, H_ = s->tile ? h - t - 2 * g : (h - t - by) * 60 / 100;
    for (int k = 0; k < n; k++) {
        int wx = s->tile ? x + g + k * (W_ + g) : x + bx + (w - bx - W_) / 2, wy = s->tile ? y + t + g : y + t + 5, r = s->rad / 4; rrect(wx, wy, W_, H_, r, s->frm); rrect(wx + 1, wy + 1, W_ - 2, H_ - 2, r, 0xFFFFFF); rect(wx + 1, wy + 1, W_ - 2, 7, k ? s->tin : s->tact);
        if (s->deco == D_DOTS) for (int q = 0; q < 3; q++) rect(wx + 3 + q * 5, wy + 3, 3, 3, (const u32[]){0xFF5F57, 0xFEBC2E, 0x28C840}[q]); else if (s->deco == D_UNITY) for (int q = 0; q < 3; q++) rect(wx + 3 + q * 5, wy + 3, 3, 3, q ? 0xC9C4BB : 0xDD4814); else if (s->deco != D_NONE) for (int q = 0; q < (s->deco == D_GNOME ? 1 : 3); q++) rect(wx + W_ - 6 - q * 5, wy + 3, 3, 3, s->ttx);
        rect(wx + 5, wy + 12, W_ / 2, 2, 0xC9C4CE); rect(wx + 5, wy + 17, W_ - 16, 2, 0xDDD8E1);
    }
    night = sv; prop = pv;
}

/* ---- workspaces: four, each with its own windows */
#define NWS 4
int wspace; static int wsx, wsy;
#define HID(w) ((w)->min || (w)->ws != wspace)
static void focus_top(void);
void ws_go(int n) { if (n < 0) n = NWS - 1; if (n >= NWS) n = 0; if (n == wspace) return; wspace = n; focus_top(); redraw = 1; }
static int ws_used(int n) { for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].ws == n) return 1; return 0; }
static int ws_draw(int x, int y, u32 tx) {                                    /* 4 marks; gives back their width */
    wsx = x; wsy = y; int num = S.tile || S.base == 2;
    for (int i = 0; i < NWS; i++) {
        int X = x + i * 22; char t[2] = {(char)('1' + i), 0};
        if (num) { if (i == wspace) rrect(X, y, 20, 18, S.rad > 4 ? 6 : 0, accent()); textc(X + 10, y + 1, t, i == wspace ? 0xFFFFFF : ws_used(i) ? tx : mix(tx, S.topc, 110)); }
        else if (i == wspace) rrecta(X + 1, y + 6, 18, 7, 3, tx, 255); else rrecta(X + 6, y + 6, 7, 7, 3, tx, ws_used(i) ? 190 : 90);
    }
    return NWS * 22;
}
static int ws_click(void) { if (!wsx || mx < wsx || mx >= wsx + NWS * 22 || my < wsy - 6 || my > wsy + 24) return 0; ws_go((mx - wsx) / 22); return 1; }

/* ---- tiling: the first window has the left half, the others share the right one */
static void tile_all(void) {
    if (!S.tile) { for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].tiled) { Win *w = &wins[i]; w->tiled = 0; w->x = w->fx; w->y = w->fy; w->w = w->fw; w->h = w->fh; if (w->x < left_w()) w->x = left_w() + 6; if (w->y < top_h()) w->y = top_h(); } return; }
    int id[MAXW], n = 0, g = S.tile - 1, X = left_w() + g, Y = top_h() + g, w_ = W - left_w() - 2 * g, h_ = H - top_h() - bot_h() - 2 * g;
    for (int i = 0; i < MAXW; i++) if (wins[i].used && !HID(&wins[i]) && wins[i].app != APP_FOREIGN) { int k = n++; while (k && id[k - 1] > wins[i].id) { id[k] = id[k - 1]; k--; } id[k] = wins[i].id; }
    for (int i = 0; i < n; i++) {
        Win *w = win_get(id[i]); if (!w->tiled) { w->tiled = 1; w->fx = w->x; w->fy = w->y; w->fw = w->w; w->fh = w->h; } w->max = 0;
        int half = (w_ - g) / 2, rows = n - 1, rh = rows ? (h_ - g * (rows - 1)) / rows : 0;
        if (n == 1) { w->x = X; w->y = Y; w->w = w_; w->h = h_; } else if (!i) { w->x = X; w->y = Y; w->w = half; w->h = h_; } else { w->x = X + half + g; w->y = Y + (i - 1) * (rh + g); w->w = w_ - half - g; w->h = rh; }
    }
}

/* ---- window buttons. 1 close, 2 minimize, 3 maximize */
static int deco(void) { return tm.btn == 0 ? D_DOTS : tm.btn == 1 ? D_FLAT : tm.btn == 2 ? D_GNOME : S.deco; }
static int spot(int d, int ww, int b, int *half) {                            /* the middle of button b, or -1 */
    *half = 9;
    switch (d) {
    case D_DOTS: return 18 + (b - 1) * 20; case D_UNITY: return 18 + (b == 1 ? 0 : b == 2 ? 1 : 2) * 22;
    case D_GNOME: *half = 12; return b == 1 ? ww - 20 : -1; case D_CIRC: *half = 11; return ww - 20 - (b == 1 ? 0 : b == 3 ? 1 : 2) * 28;
    case D_PAN: *half = 11; return b == 1 ? 18 : b == 3 ? ww - 18 : -1; case D_BEVEL: *half = 10; return b == 1 ? 15 : b == 3 ? ww - 15 : ww - 37;
    case D_NEXT: *half = 9; return b == 1 ? ww - 15 : b == 2 ? 15 : -1; case D_NONE: return -1;
    default: *half = 23; return ww - 24 - (b == 1 ? 0 : b == 3 ? 1 : 2) * 46;
    }
}
static int tb_hit(Win *w, int x, int y) {
    if (y < w->y || y >= w->y + 30) return 0;
    for (int b = 1; b < 4; b++) { int h, c = spot(deco(), w->w, b, &h); if (c >= 0 && x >= w->x + c - h && x < w->x + c + h) return b; }
    return 0;
}
static void raised(int x, int y, int w, int h, u32 c, int in) { u32 a = mix(0xFFFFFF, c, 120), b = mix(0, c, 110); rect(x, y, w, h, c); hline(x, y, w, in ? b : a); rect(x, y, 1, h, in ? b : a); hline(x, y + h - 1, w, in ? a : b); rect(x + w - 1, y, 1, h, in ? a : b); }
static void sign(int b, int cx, int cy, int r, u32 c) { if (b == 1) { line(cx - r, cy - r, cx + r, cy + r, c); line(cx + r, cy - r, cx - r, cy + r, c); } else if (b == 2) hline(cx - r, cy + 1, 2 * r + 1, c); else frame(cx - r, cy - r, 2 * r + 1, 2 * r + 1, c); }
static void buttons_draw(Win *w, int x, int y, int ww, int act, u32 tc, u32 ttx) {
    int d = deco(), hov = tb_hit(w, mx, my), over = my >= y && my < y + 30 && mx >= x && mx < x + ww, mid = 1, tx0 = 34;
    if (d == D_DOTS) {
        static const u32 tl[3] = {0xFF5F57, 0xFEBC2E, 0x28C840}; int hovl = over && mx < x + 70;
        for (int i = 0; i < 3; i++) {
            circ(x + 18 + i * 20, y + 15, 6, act || hovl ? tl[i] : 0xCFCAC4, 255);
            if (hovl) { u32 g = mix(0, tl[i], 120); if (i == 0) { line(x + 15, y + 12, x + 21, y + 18, g); line(x + 21, y + 12, x + 15, y + 18, g); } else if (i == 1) hline(x + 34, y + 15, 7, g); else { hline(x + 55, y + 15, 7, g); rect(x + 58, y + 12, 1, 7, g); } }
        }
    } else if (d != D_NONE) for (int b = 1; b < 4; b++) {
        int h, c = spot(d, ww, b, &h), cx = x + c, cy = y + 15; if (c < 0) continue; int on = hov == b;
        if (d == D_FLAT) { mid = 0; if (on) rect(cx - 23, y + 1, 46, 29, b == 1 ? 0xE81123 : mix(0, tc, 25)); sign(b, cx, cy, 5, b == 1 && on ? 0xFFFFFF : ttx); }
        else if (d == D_GNOME || d == D_CIRC) { circ(cx, cy, 11, b == 1 && d == D_CIRC && act ? accent() : on ? mix(0, tc, 60) : mix(0, tc, 26), 255); sign(b, cx, cy, b == 1 ? 4 : 3, b == 1 && d == D_CIRC && act ? 0xFFFFFF : ttx); }
        else if (d == D_PAN) { if (on) circ(cx, cy, 11, mix(0, tc, 30), 255); if (b == 1) sign(1, cx, cy, 4, ttx); else { line(cx - 4, cy + 4, cx + 4, cy - 4, ttx); hline(cx, cy - 4, 5, ttx); rect(cx + 4, cy - 4, 1, 5, ttx); hline(cx - 4, cy + 4, 5, ttx); rect(cx - 4, cy, 1, 5, ttx); } }
        else if (d == D_UNITY) { circ(cx, cy, 7, b == 1 ? act ? 0xDD4814 : 0x86837C : 0x86837C, 255); sign(b, cx, cy, b == 1 ? 3 : 2, 0x2A2926); }
        else if (d == D_NEXT) { raised(cx - 9, cy - 9, 18, 18, 0xAAAAB2, on && mb_down); sign(b, cx, cy, 4, 0x101010); }
        else { raised(cx - 10, cy - 10, 20, 20, tc, on && mb_down); if (b == 1) raised(cx - 6, cy - 2, 12, 5, tc, 0); else if (b == 2) raised(cx - 2, cy - 2, 5, 5, tc, 0); else raised(cx - 6, cy - 6, 12, 12, tc, 0); }
    }
    if (mid) { int l = textbw(w->title); textb(x + ww / 2 - l / 2, y + 7, w->title, ttx); } else { draw_icon(w->app, x + 10, y + 7, 16); text(x + tx0, y + 7, w->title, ttx); }
}
