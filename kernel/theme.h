/* Tandem OS - themes. Part of ui.c: everything about the look that a person may want different, as "key value" lines in /Users/clawd/theme.txt. What a
 * theme doesn't mention comes from the desktop style. Saving the file in Notes, the theme command and Settings > Customize all end up here. */
#define THEME "/Users/clawd/theme.txt"
extern int monofont;
static const struct { const char *k, *help; int lo, hi; } tk[] = {                                /* hi 0: words; -1: a colour */
    {"style", "Tandem GNOME KDE Mac Windows Ubuntu Cinnamon XFCE MATE LXQt LXDE Budgie Pantheon Deepin COSMIC Unity Enlightenment i3 Sway Hyprland WindowMaker CDE Trinity GNOME2", 0, 0}, {"palette", "nord dracula catppuccin latte gruvbox solarized solarized-light tokyo-night everforest rose-pine monokai one-dark adwaita breeze arc kanagawa", 0, 0}, {"mode", "light dark", 0, 0}, {"accent", "", 0, -1}, {"wallpaper", "", 0, 14}, {"font", "smooth mono", 0, 0},
    {"bar", "on off", 0, 0}, {"bar-height", "", 20, 60}, {"bar-color", "", 0, -1}, {"bar-glass", "", 0, 255}, {"clock", "24 12", 0, 0},
    {"dock", "dock panel taskbar off left", 0, 0}, {"dock-size", "", 24, 80}, {"dock-color", "", 0, -1}, {"dock-glass", "", 0, 255}, {"dock-apps", "", 0, 0},
    {"corners", "", 0, 16}, {"buttons", "left right single", 0, 0}, {"shadow", "", 0, 120}, {"glide", "on off", 0, 0}, {"icons", "on off", 0, 0}, {"clawd-size", "", 2, 9}};
#define NTK ((int)(sizeof tk / sizeof *tk))
static char tv[NTK][160];
static const struct { const char *n, *t; } made[] = {
    {"neon", "mode dark\naccent #ff3cac\nwallpaper 2\nbar-color #12061f\ndock-color #1b0830\ndock-glass 90\ncorners 16\nshadow 110\nclawd-size 5\n"},
    {"paper", "mode light\naccent #6a7180\nwallpaper 4\nbar-color #ffffff\nbar-glass 235\ndock-color #ffffff\ndock-glass 225\ncorners 4\nshadow 18\n"},
    {"retro", "mode light\naccent #0f7b0f\nfont mono\ncorners 0\nbuttons right\nshadow 0\nglide off\ndock taskbar\nbar off\nwallpaper 3\n"},
    {"minimal", "mode dark\naccent #6a7180\nbar-height 22\ndock-size 34\ndock-glass 60\nicons off\nclawd-size 3\nshadow 30\n"},
    {"giant", "bar-height 40\ndock-size 72\ncorners 16\nclawd-size 8\nshadow 80\n"}};
static int tix(const char *k) { for (int i = 0; i < NTK; i++) if (!scmp(tk[i].k, k)) return i; return -1; }
static int hexc(const char *s, u32 *o) { u32 v = 0; int n = 0; if (*s == '#') s++; for (; *s; s++, n++) { int c = lower(*s), d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; if (d < 0) return 0; v = v << 4 | (u32)d; } *o = v; return n == 6; }
static int word(const char *list, const char *w) { int i = 0; char t[24]; while (*list) { int k = 0; while (*list && *list != ' ') { if (k < 23) t[k++] = *list; list++; } t[k] = 0; if (*list) list++; if (sieq(t, w)) return i; i++; } return -1; }
static int valid(int i, const char *v) { u32 c; if (!v[0]) return 1; if (tk[i].hi < 0) return hexc(v, &c); if (tk[i].hi) { for (const char *p = v; *p; p++) if (*p < '0' || *p > '9') return 0; int n = katoi(v); return n >= tk[i].lo && n <= tk[i].hi; } return !tk[i].help[0] || word(tk[i].help, v) >= 0; }
const char *theme_get(const char *k) { int i = tix(k); return i < 0 ? "" : tv[i]; }
#define V(k) tv[tix(k)]
static int num(const char *k, int d) { const char *v = V(k); return v[0] ? katoi(v) : d; }
static int one(const char *k, int d) { int i = tix(k); return tv[i][0] ? word(tk[i].help, tv[i]) : d; }
static void theme_apply(void) {                                               /* over the style that was just set */
    u32 c; cs = shs[style];
    int dk = one("dock", -1); if (dk >= 0) { cs.dock = dk == 3 ? 0 : dk == 4 ? 4 : dk + 1; if (dk == 1 || dk == 2) cs.lfull = 0; }
    int pl = one("palette", -1); palon = pl >= 0; if (palon) { palbg = pals[pl].bg; palink = pals[pl].ink; cs.acc = pals[pl].acc; cs.topc = cs.dockc = palbg; cs.toptx = palink; if (lum(cs.tact) < 140) { cs.tact = 0xE4E0E8; cs.tin = 0xF4F2F6; cs.ttx = 0x202020; } cs.frm = mix(palink, palbg, 60); if (cs.tile) cs.frm = cs.acc; }
    int b = one("bar", -1); if (b == 1) cs.top = 0; else if (b == 0 && !cs.top) { cs.top = 28; cs.topc = 0x17141C; cs.toptx = 0xF4EFE8; }
    if (cs.top) cs.top = num("bar-height", cs.top);
    tm.bglass = num("bar-glass", -1); if (hexc(V("bar-color"), &c)) { cs.topc = c; cs.toptx = ((c >> 16 & 255) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10 > 140 ? 0x1D1D1F : 0xF4F1F8; }
    cs.rad = num("corners", cs.rad); if (hexc(V("accent"), &c)) cs.acc = c;
    tm.dsz = num("dock-size", 48); tm.dglass = num("dock-glass", -1); tm.dcol = hexc(V("dock-color"), &c) ? c : 0xFFFFFFFF; tm.shadow = num("shadow", 46); tm.btn = one("buttons", -1);
    tm.icons = one("icons", 0) == 0; tm.glide = one("glide", 0) == 0; tm.h12 = one("clock", 0) == 1; tm.csz = num("clawd-size", 4); monofont = one("font", 0) == 1; scpy(tm.pins, V("dock-apps"), sizeof tm.pins);
    if (tm.btn >= 0) cs.btnleft = tm.btn == 0;
    tm.dark = tm.dcol != 0xFFFFFFFF ? ((tm.dcol >> 16 & 255) * 3 + (tm.dcol >> 8 & 255) * 6 + (tm.dcol & 255)) / 10 < 140 : cs.dockc ? lum(cs.dockc) < 140 : cs.dock == 2 || cs.dock == 4 ? 1 : cs.dock == 3 ? -1 : -2;      /* light or dark letters on the dock; -1 as the mode, -2 as the style */
    cl_y = -1; redraw = 1;
}
static void theme_whole(void) {                                               /* style, mode and wallpaper too */
    int s = one("style", -1), m = one("mode", -1); if (s >= 0 && s != style) { style = s; }
    if (m >= 0) me.dark = m; u32 c; if (hexc(V("accent"), &c)) me.acc = 0; int pl = one("palette", -1); static int before = -1; if (pl >= 0) { if (before < 0) before = me.dark; me.acc = 0; if (m < 0) me.dark = pals[pl].dark; } else if (before >= 0) { if (m < 0) me.dark = before; before = -1; }
    theme_apply(); int w = num("wallpaper", s >= 0 ? cs.wall : wallp); if (w != wallp) set_wall(w);
    for (int i = 0; i < MAXW; i++) if (wins[i].used && wins[i].max) { wins[i].max = 0; toggle_max(&wins[i]); }
}
static int theme_read(const char *p) {                                        /* 0, or the number of the first line that isn't understood */
    int line = 0, bad = 0; for (int i = 0; i < NTK; i++) tv[i][0] = 0;
    while (p && *p) {
        char k[24], v[160]; int a = 0, b = 0; line++;
        while (*p == ' ') p++; while (*p && *p != ' ' && *p != '\n') { if (a < 23) k[a++] = *p; p++; } k[a] = 0; while (*p == ' ') p++; while (*p && *p != '\n') { if (b < 159 && *p != '\r') v[b++] = *p; p++; } while (b && v[b - 1] == ' ') b--; v[b] = 0; if (*p) p++;
        if (!a || k[0] == '#' || k[0] == '/') continue;
        int i = tix(k); if (i < 0 || !valid(i, v)) { if (!bad) bad = line; continue; }
        scpy(tv[i], v, sizeof tv[0]);
    }
    theme_whole(); return bad;
}
static void theme_write(void) {
    Sb o = {0}; sb_add(&o, "# How Tandem looks. Change something and press Save: it happens right away. Delete a line to go back to normal.\n# All the words: theme help\n");
    for (int i = 0; i < NTK; i++) if (tv[i][0]) sb_fmt(&o, "%s %s\n", tk[i].k, tv[i]);
    int f = fs_resolve(THEME, 0); if (f < 0) f = fs_new(fs_resolve("/Users/clawd", 0), "theme.txt", 0, 0); if (f > 0 && o.b) fs_set(f, o.b, o.n); kfree(o.b);
}
void theme_load(void) { int f = fs_resolve(THEME, 0); if (f <= 0) return; int bad = theme_read(fs[f].data); if (bad) { char b[80]; fmt(b, sizeof b, "Line %d of theme.txt isn't understood", bad); toast("Theme", b); } }
int theme_set(const char *k, const char *v) { int i = tix(k); if (i < 0 || !valid(i, v)) return 0; scpy(tv[i], v, sizeof tv[0]); theme_whole(); theme_write(); return 1; }
void theme_reset(void) { for (int i = 0; i < NTK; i++) tv[i][0] = 0; monofont = 0; theme_apply(); set_wall(cs.wall); theme_write(); }
static int theme_use(const char *n) {
    char p[100]; fmt(p, sizeof p, "/Users/clawd/Themes/%s.txt", n); int f = sstr(n, "/") ? -1 : fs_resolve(p, 0); const char *t = f > 0 ? fs[f].data : 0;
    for (u32 i = 0; !t && i < sizeof made / sizeof *made; i++) if (sieq(made[i].n, n)) t = made[i].t;
    if (!t) return 0; theme_read(t); if (!V("wallpaper")[0]) set_wall(cs.wall); theme_write(); return 1;
}
void theme_cmd(int ac, char **av, void (*out)(const char *)) {
    char b[240]; const char *c = ac > 1 ? av[1] : "";
    if (!scmp(c, "set") && ac > 2) {
        char v[160] = ""; for (int i = 3; i < ac; i++) { int l = slen(v); fmt(v + l, sizeof v - (size_t)l, i > 3 ? " %s" : "%s", av[i]); }
        int i = tix(av[2]); if (theme_set(av[2], v)) { out("Done.\n"); return; }
        if (i < 0) fmt(b, sizeof b, "There is no '%s'. See: theme help\n", av[2]); else if (tk[i].hi > 0) fmt(b, sizeof b, "%s needs a number from %d to %d.\n", av[2], tk[i].lo, tk[i].hi); else if (tk[i].hi < 0) fmt(b, sizeof b, "%s needs a colour like #ff8800.\n", av[2]); else fmt(b, sizeof b, "%s can be: %s\n", av[2], tk[i].help); out(b);
    } else if (!scmp(c, "use") && ac > 2) { fmt(b, sizeof b, theme_use(av[2]) ? "Now it's %s.\n" : "There is no theme called %s. See: theme list\n", av[2]); out(b); }
    else if (!scmp(c, "save") && ac > 2) {
        int d = fs_resolve("/Users/clawd/Themes", 0), f = fs_resolve(THEME, 0); if (d < 0) d = fs_new(fs_resolve("/Users/clawd", 0), "Themes", 1, 0); theme_write(); f = fs_resolve(THEME, 0); fmt(b, sizeof b, "%s.txt", av[2]);
        int g = sstr(av[2], "/") || d < 0 ? -1 : fs_child(d, b); if (g < 0 && !sstr(av[2], "/")) g = fs_new(d, b, 0, 0); if (g > 0 && f > 0) { fs_set(g, fs[f].data, fs[f].len); out("Saved in Home > Themes.\n"); } else out("That name doesn't work.\n");
    } else if (!scmp(c, "list")) { for (u32 i = 0; i < sizeof made / sizeof *made; i++) { fmt(b, sizeof b, "  %s\n", made[i].n); out(b); } int d = fs_resolve("/Users/clawd/Themes", 0); for (int i = 1; d > 0 && i < MAXF; i++) if (fs[i].used && fs[i].parent == d) { scpy(b, fs[i].name, 60); int l = slen(b); if (l > 4) b[l - 4] = 0; out("  "); out(b); out("  (yours)\n"); } }
    else if (!scmp(c, "reset")) { theme_reset(); out("Everything looks normal again.\n"); }
    else if (!scmp(c, "help")) { for (int i = 0; i < NTK; i++) { if (tk[i].hi > 0) fmt(b, sizeof b, "  %-12s %d to %d\n", tk[i].k, tk[i].lo, tk[i].hi); else fmt(b, sizeof b, "  %-12s %s\n", tk[i].k, tk[i].hi < 0 ? "a colour like #ff8800" : tk[i].help[0] ? tk[i].help : "names of apps, for example: files,web,linux"); out(b); } }
    else out("theme list | use NAME | save NAME | reset\ntheme set corners 0          change one thing; theme help shows them all\nYou can also edit theme.txt in your Home folder with Notes.\n");
}
