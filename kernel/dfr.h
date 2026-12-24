/* Tandem OS - function keys on the Touch Bar, the way tiny-dfr (Asahi Linux, MIT licence) has them, with the same settings file: /etc/tiny-dfr/config.toml.
 * This is our own code for Tandem's own screen and keys; the names of settings and keys are tiny-dfr's. Part of touchbar.c. */
#define DKEYS 24
typedef struct { char text[16], act[3][20]; int nact, kind, stretch; } Dk;    /* kind: 0 empty, 1 text, 2 icon, 3 time, 4 battery */
static struct { int media, outline, shift, bright, n[2]; Dk k[2][DKEYS]; char bad[60]; } df;
static int dlayer = -1; static u32 dseen;
#define DFILE "/etc/tiny-dfr/config.toml"
static const char DTEXT[] = "# Function keys on the Touch Bar. The same file as tiny-dfr's on Linux.\n# Each key: Text, Icon, Time or Battery, and an Action, or [ \"LeftCtrl\", \"C\" ] for several keys. Stretch makes it wider.\n\n"
    "MediaLayerDefault = false\nShowButtonOutlines = true\nEnablePixelShift = false\nActiveBrightness = 128\n\nPrimaryLayerKeys = [\n"
    "    { Text = \"F1\", Action = \"F1\" },\n    { Text = \"F2\", Action = \"F2\" },\n    { Text = \"F3\", Action = \"F3\" },\n    { Text = \"F4\", Action = \"F4\" },\n    { Text = \"F5\", Action = \"F5\" },\n    { Text = \"F6\", Action = \"F6\" },\n"
    "    { Text = \"F7\", Action = \"F7\" },\n    { Text = \"F8\", Action = \"F8\" },\n    { Text = \"F9\", Action = \"F9\" },\n    { Text = \"F10\", Action = \"F10\" },\n    { Text = \"F11\", Action = \"F11\" },\n    { Text = \"F12\", Action = \"F12\" }\n]\n\nMediaLayerKeys = [\n"
    "    { Icon = \"brightness_low\", Action = \"BrightnessDown\" },\n    { Icon = \"brightness_high\", Action = \"BrightnessUp\" },\n    { Icon = \"search\", Action = \"Search\" },\n    { Icon = \"backlight_low\", Action = \"IllumDown\" },\n    { Icon = \"backlight_high\", Action = \"IllumUp\" },\n"
    "    { Icon = \"fast_rewind\", Action = \"PreviousSong\" },\n    { Icon = \"play_pause\", Action = \"PlayPause\" },\n    { Icon = \"fast_forward\", Action = \"NextSong\" },\n    { Icon = \"volume_off\", Action = \"Mute\" },\n    { Icon = \"volume_down\", Action = \"VolumeDown\" },\n    { Icon = \"volume_up\", Action = \"VolumeUp\" },\n    { Battery = \"percentage\", Action = \"Battery\" },\n    { Time = \"24hr\", Action = \"Time\", Stretch = 2 }\n]\n";
/* ---- just enough TOML */
static const char *dws(const char *p) { for (;;) { while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',') p++; if (*p != '#') return p; while (*p && *p != '\n') p++; } }
static const char *dword(const char *p, char *o, int n) { int k = 0; while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_') { if (k < n - 1) o[k++] = *p; p++; } o[k] = 0; return p; }
static const char *dstr(const char *p, char *o, int n) {                      /* "text"; other characters than ASCII become a dot */
    int k = 0; if (*p != '"') { o[0] = 0; return p; }
    for (p++; *p && *p != '"' && *p != '\n'; p++) { if (*p == '\\' && p[1]) p++; if (k < n - 1) o[k++] = *p >= 32 && *p < 127 ? *p : '.'; } o[k] = 0; return *p == '"' ? p + 1 : p;
}
static const char *dskip(const char *p) { int d = 0; char t[4]; do { if (*p == '"') { p = dstr(p, t, sizeof t); continue; } if (*p == '[' || *p == '{') d++; else if (*p == ']' || *p == '}') d--; else if (*p == '#') { while (*p && *p != '\n') p++; continue; } if (*p) p++; } while (*p && (d > 0 || (*p != ',' && *p != '\n' && *p != '}'))); return p; }
static const char *dkey(const char *p, Dk *k) {                               /* { Name = value, ... } */
    memset(k, 0, sizeof *k); k->stretch = 1; p++;
    for (;;) {
        char n[20]; p = dws(p); if (*p == '}') return p + 1; if (!*p || *p == ']') return p;
        const char *q = dword(p, n, sizeof n); if (q == p) { p++; continue; } p = dws(q); if (*p == '=') p = dws(p + 1);
        if (sieq(n, "Text")) { p = dstr(p, k->text, sizeof k->text); k->kind = 1; } else if (sieq(n, "Icon")) { p = dstr(p, k->text, sizeof k->text); k->kind = 2; } else if (sieq(n, "Time")) { p = dstr(p, k->text, sizeof k->text); k->kind = 3; } else if (sieq(n, "Battery")) { p = dstr(p, k->text, sizeof k->text); k->kind = 4; }
        else if (sieq(n, "Stretch")) { k->stretch = katoi(p); if (k->stretch < 1) k->stretch = 1; if (k->stretch > 12) k->stretch = 12; p = dskip(p); }
        else if (sieq(n, "Action")) { if (*p == '[') { p++; while (*(p = dws(p)) == '"') { char t[20]; p = dstr(p, t, sizeof t); if (k->nact < 3) scpy(k->act[k->nact++], t, 20); } if (*p == ']') p++; } else if (*p == '"') { p = dstr(p, k->act[0], 20); k->nact = 1; } else p = dskip(p); }
        else p = dskip(p);
    }
}
static void dparse(const char *p) {
    df.media = 0; df.outline = 1; df.shift = 0; df.bright = 128; df.n[0] = df.n[1] = 0; df.bad[0] = 0;
    while (*(p = dws(p))) {
        char n[28]; const char *q = dword(p, n, sizeof n); if (q == p) { if (!df.bad[0]) scpy(df.bad, "A line isn't understood", sizeof df.bad); while (*p && *p != '\n') p++; continue; }
        p = dws(q); if (*p == '=') p = dws(p + 1); int yes = starts(p, "true"), l = sieq(n, "PrimaryLayerKeys") ? 0 : sieq(n, "MediaLayerKeys") ? 1 : -1;
        if (l >= 0 && *p == '[') { p++; while (*(p = dws(p)) == '{') { Dk k; p = dkey(p, &k); if (df.n[l] < DKEYS) df.k[l][df.n[l]++] = k; } if (*p == ']') p++; continue; }
        if (sieq(n, "MediaLayerDefault")) df.media = yes; else if (sieq(n, "ShowButtonOutlines")) df.outline = yes; else if (sieq(n, "EnablePixelShift")) df.shift = yes; else if (sieq(n, "ActiveBrightness")) df.bright = katoi(p) & 255;
        const char *r = dskip(p); p = r == p && *p ? p + 1 : r;                 /* always forward */
    }
}
static void dload(void) {                                                     /* again whenever the file changed */
    int f = fs_resolve(DFILE, 0); const char *t = f > 0 && fs[f].len ? fs[f].data : DTEXT; u32 h = 2166136261u; for (const char *p = t; *p; p++) h = (h ^ (u8)*p) * 16777619u;
    if (h == dseen) return; dseen = h; dparse(t); if (!df.n[0] && !df.n[1]) { dparse(DTEXT); scpy(df.bad, "No keys in the file: showing the usual ones", sizeof df.bad); }
    dlayer = df.media && df.n[1] ? 1 : 0;
}
static int dopen(void) {                                                      /* the file, made if it isn't there; for Notes */
    int f = fs_resolve(DFILE, 0); if (f > 0) return f; int e = fs_resolve("/etc", 0), d; if (e < 0) e = fs_new(0, "etc", 1, 0);
    d = fs_child(e, "tiny-dfr"); if (d < 0) d = fs_new(e, "tiny-dfr", 1, 0); return d < 0 ? -1 : fs_new(d, "config.toml", 0, DTEXT);
}
/* ---- pictures, 20 high, around the middle x, y */
static void dsun(int x, int y, int big) { int r = big ? 4 : 3, l = big ? 9 : 6; circ(x, y, r, 0xFFFFFF, 255); for (int i = 0; i < 8; i++) { static const int c[8][2] = {{10, 0}, {7, 7}, {0, 10}, {-7, 7}, {-10, 0}, {-7, -7}, {0, -10}, {7, -7}}; line(x + c[i][0] * (r + 2) / 10, y + c[i][1] * (r + 2) / 10, x + c[i][0] * l / 10, y + c[i][1] * l / 10, 0xFFFFFF); } }
static void dtri(int x, int y, int d) { for (int i = 0; i < 8; i++) rect(d > 0 ? x + i : x - i, y - 7 + i, 1, 15 - 2 * i, 0xFFFFFF); }
static void dspk(int x, int y, int k) { rect(x - 9, y - 3, 4, 7, 0xFFFFFF); for (int i = 0; i < 5; i++) rect(x - 5 + i, y - 3 - i, 1, 7 + 2 * i, 0xFFFFFF); if (k == 0) { line(x + 4, y - 3, x + 10, y + 3, 0xFFFFFF); line(x + 10, y - 3, x + 4, y + 3, 0xFFFFFF); } if (k > 0) rect(x + 3, y - 3, 1, 7, 0xFFFFFF); if (k > 1) rect(x + 6, y - 5, 1, 11, 0xFFFFFF); if (k > 1) rect(x + 9, y - 7, 1, 15, 0xFFFFFF); }
static void dicon(int x, int y, const char *n) {
    if (starts(n, "brightness") || starts(n, "backlight")) { int big = sstr(n, "high") != 0; if (*n == 'b' && n[1] == 'r') dsun(x, y, big); else { frame(x - 10, y + 2, 21, 7, 0xFFFFFF); hline(x - 6, y + 5, 13, 0xFFFFFF); for (int i = -1; i < 2; i++) line(x + i * 6, y - 1, x + i * (big ? 9 : 7), y - (big ? 8 : 5), 0xFFFFFF); } }
    else if (starts(n, "search")) { circ(x - 2, y - 2, 6, 0xFFFFFF, 255); circ(x - 2, y - 2, 4, 0x2F2F33, 255); line(x + 3, y + 3, x + 8, y + 8, 0xFFFFFF); line(x + 4, y + 3, x + 9, y + 8, 0xFFFFFF); }
    else if (starts(n, "fast_rew")) { dtri(x - 1, y, -1); dtri(x + 7, y, -1); } else if (starts(n, "fast_for")) { dtri(x - 7, y, 1); dtri(x + 1, y, 1); } else if (starts(n, "play")) { dtri(x - 9, y, 1); rect(x + 2, y - 7, 3, 15, 0xFFFFFF); rect(x + 8, y - 7, 3, 15, 0xFFFFFF); }
    else if (starts(n, "volume")) dspk(x, y, sstr(n, "off") ? 0 : sstr(n, "down") ? 1 : 2); else if (starts(n, "mic")) { rrect(x - 3, y - 8, 7, 11, 3, 0xFFFFFF); hline(x - 5, y + 5, 11, 0xFFFFFF); rect(x, y + 5, 1, 4, 0xFFFFFF); if (sstr(n, "off")) line(x - 8, y - 7, x + 8, y + 8, 0xE5533D); } else { char t[9]; scpy(t, n, sizeof t); textc(x, y - 8, t, 0xFFFFFF); }
}
/* ---- on the bar: esc, the keys, and a key for the other layer (a Mac's Fn key doesn't reach us) */
#define DLEFT 72
static int dspot(int i, int *w) { int l = dlayer, tot = 0, at = 0, room = TBW - DLEFT - 60; for (int k = 0; k < df.n[l]; k++) { if (k < i) at += df.k[l][k].stretch; tot += df.k[l][k].stretch; } if (!tot) tot = 1; int a = at * room / tot, b = (at + df.k[l][i].stretch) * room / tot; *w = b - a - 5; return DLEFT + a; }
static void dbox(int x, int oy, int w, int on) { if (df.outline || on) rrect(x, oy + 1, w, TBH - 2, 6, on ? 0x6A6A70 : 0x2F2F33); }
static void ddraw(int ox, int oy) {
    dload(); if (df.shift) ox += (int)(ticks / 6000 % 5) - 2;
    dbox(ox, oy, 64, pressed == 1 && (int)(presst - ticks) > 0); textc(ox + 32, oy + 7, "esc", 0xFFFFFF);
    for (int i = 0; i < df.n[dlayer]; i++) {
        const Dk *k = &df.k[dlayer][i]; int w, x = ox + dspot(i, &w); if (!k->kind) continue; dbox(x, oy, w, pressed == 200 + i && (int)(presst - ticks) > 0); int c = x + w / 2;
        if (k->kind == 1) { int n = w / 8; char t[16]; scpy(t, k->text, n < 16 ? n > 1 ? n : 2 : 16); textc(c, oy + 7, t, 0xFFFFFF); } else if (k->kind == 2) dicon(c, oy + TBH / 2, k->text);
        else if (k->kind == 3) { int h, m, s; char t[12]; rtc_time(&h, &m, &s); if (sieq(k->text, "12hr")) fmt(t, sizeof t, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM"); else fmt(t, sizeof t, "%02d:%02d", h, m); textc(c, oy + 7, t, 0xFFFFFF); }
        else { int plug = 0, p = battery(&plug); char t[8]; if (p < 0) scpy(t, "AC", sizeof t); else fmt(t, sizeof t, "%d%%", p); textc(c, oy + 7, t, plug ? 0x57E389 : p >= 0 && p < 10 ? 0xFF6B57 : 0xFFFFFF); }
    }
    dbox(ox + TBW - 56, oy, 56, pressed == 2 && (int)(presst - ticks) > 0); textc(ox + TBW - 28, oy + 7, "fn", dlayer ? 0xF5C542 : 0xFFFFFF);
}
static int dcode(const char *a) {                                             /* a key's name -> Tandem's key, or -1 */
    static const struct { const char *n; int k; } t[] = {{"Esc", 27}, {"Escape", 27}, {"Enter", '\n'}, {"Tab", '\t'}, {"Space", ' '}, {"Backspace", 8}, {"Delete", K_DEL}, {"Up", K_UP}, {"Down", K_DOWN}, {"Left", K_LEFT}, {"Right", K_RIGHT}, {"LeftMeta", K_SUPER}, {"Search", K_SUPER}, {"Slash", '/'}, {"Minus", '-'}, {"Dot", '.'}, {"Comma", ','}};
    for (u32 i = 0; i < sizeof t / sizeof *t; i++) if (sieq(t[i].n, a)) return t[i].k;
    if (starts(a, "Num") && a[3] >= '0' && a[3] <= '9' && !a[4]) return a[3]; if ((a[0] == 'F' || a[0] == 'f') && a[1] >= '1' && a[1] <= '9') { int n = katoi(a + 1); return n >= 1 && n <= 12 ? K_F1 + n - 1 : -1; }
    return a[0] && !a[1] && ((a[0] | 32) >= 'a' && (a[0] | 32) <= 'z') ? a[0] | 32 : -1;
}
static void volume(int d); static void dact(const Dk *k) {
    int ctrl = 0;
    for (int i = 0; i < k->nact; i++) {
        const char *a = k->act[i]; int c;
        if (sieq(a, "LeftCtrl") || sieq(a, "RightCtrl")) ctrl = K_CTRL; else if (sieq(a, "VolumeUp")) volume(1); else if (sieq(a, "VolumeDown")) volume(-1); else if (sieq(a, "Mute")) volume(0); else if (sieq(a, "Time") || sieq(a, "Battery")) win_open(app_find("settings"), "power");
        else if (starts(a, "Brightness") || starts(a, "Illum")) toast("Not yet", "Tandem can't change the brightness of the screen or keys"); else if (sieq(a, "PlayPause") || sstr(a, "Song") || sieq(a, "MicMute")) toast("Not yet", "Tandem has no sound driver so far");
        else if ((c = dcode(a)) >= 0) ui_key(ctrl && c < 128 ? ctrl | c : ctrl && c >= K_UP && c <= K_RIGHT ? ctrl | c : c);
    }
}
static void dpress(int x) {
    dload(); int at = -1; if (x < 64) at = 1; else if (x >= TBW - 56) at = 2; else for (int i = 0; i < df.n[dlayer]; i++) { int w, X = dspot(i, &w); if (x >= X && x < X + w) at = 200 + i; }
    if (at < 0) return; pressed = at; presst = (int)ticks + 15; redraw = 1;
    if (at == 1) ui_key(27); else if (at == 2) { if (df.n[!dlayer]) dlayer = !dlayer; } else dact(&df.k[dlayer][at - 200]);
}
