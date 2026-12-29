/* Tandem OS - DOS programs, 16 and 32 bits, each on a PC of its own (rust/pc). DOS itself is rust/pc/src/dos.rs; here are the files, the keyboard and the window.
 * A program sees the folder it is in as drive C, and nothing else. The games that come with Tandem are packed on the drive, and unpacked when they are started. */
#include "pc.h"
#define RAM (sizeof(void *) == 4 ? 24u << 20 : 64u << 20)
u8 *gunzip(const u8 *s, u32 n, u32 max, u32 *len);
typedef struct { Pc *pc; void *box; u8 *ram; u64 last; u32 speed; int pid, ended, lx, ly, nk; char name[48], err[120]; struct { short code, rep; u32 t; } key[8]; } Box;

/* ---- files: names DOS can say. LONGNAME.HTML is LONGNA~1.HTM */
static int ups(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int plain(const char *s) { int b = 0, e = -1; for (; *s; s++) { if (*s == '.') { if (e >= 0 || !b) return 0; e = 0; } else if (*s <= ' ' || *s > 126 || *s == '~' || *s == '+' || *s == ',' || *s == ';' || *s == '=' || *s == '[' || *s == ']') return 0; else if (e >= 0) e++; else b++; } return b && b <= 8 && e <= 3; }
static void stem(const char *s, char *o) { int k = 0; const char *dot = 0; for (const char *q = s; *q; q++) if (*q == '.' && q != s) dot = q; for (; *s && s != dot && k < 6; s++) if ((*s >= '0' && *s <= '9') || (ups(*s) >= 'A' && ups(*s) <= 'Z') || *s == '_' || *s == '-') o[k++] = (char)ups(*s); if (!k) o[k++] = '_'; o[k++] = '~'; o[k] = 0; }
static void dname(int n, char *o) {                                            /* o: 13 letters */
    const char *s = fs[n].name; int k = 0; if (plain(s)) { while (*s) o[k++] = (char)ups(*s++); o[k] = 0; return; }
    char a[10], b[10]; stem(s, a); int c = 1; for (int i = 1; i < n; i++) if (fs[i].used && fs[i].parent == fs[n].parent && !plain(fs[i].name)) { stem(fs[i].name, b); if (!scmp(a, b)) c++; }
    if (c > 9) a[4] = '~', a[5] = 0; if (c > 99) a[3] = '~', a[4] = 0; k = fmt(o, 13, "%s%d", a, c > 999 ? 999 : c); const char *dot = 0; for (const char *q = s; *q; q++) if (*q == '.' && q != s) dot = q;
    if (dot && dot[1]) { o[k++] = '.'; for (int i = 0; i < 3 && dot[1 + i]; i++) { int ch = ups(dot[1 + i]); o[k++] = (char)((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ? ch : '_'); } o[k] = 0; }
}
static int walk(int d, const u8 *p, u32 n) { char w[14], q[14]; while (n) { int k = 0; while (n && *p != '\\') { if (k < 13) w[k++] = (char)*p; p++; n--; } w[k] = 0; if (n) p++, n--; int f = -1; for (int i = 1; i < MAXF && f < 0; i++) if (fs[i].used && fs[i].parent == d) { dname(i, q); if (!scmp(q, w)) f = i; } if (f < 0) return -1; d = f; } return d; }
typedef struct { u32 id, size, dir; char name[16]; } Found;
static int tell(int f, Found *o) { o->id = (u32)f; o->size = fs[f].dir ? 0 : (u32)fs[f].len; o->dir = fs[f].dir != 0; dname(f, o->name); return 1; }
int dosf_find(int root, const u8 *p, u32 n, Found *o) { int f = walk(root, p, n); return f >= 0 && tell(f, o); }
int dosf_list(int root, const u8 *p, u32 n, u32 at, Found *o) { int d = walk(root, p, n); if (d < 0 || !fs[d].dir) return 0; for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == d && !at--) return tell(i, o); return 0; }
static int okid(u32 id) { return id > 0 && id < MAXF && fs[id].used && !fs[id].dir; }
u32 dosf_read(u32 id, u32 at, u8 *b, u32 n) { if (!okid(id) || at >= (u32)fs[id].len || !fs[id].data) return 0; u32 k = (u32)fs[id].len - at; if (k > n) k = n; memcpy(b, fs[id].data + at, k); return k; }
/* Programs write a few bytes at a time, so a growing file gets some room to spare; .len is what counts. */
static struct { int id; u32 cap; const char *data; } roomy[8]; static int nroomy;
static int grow(int id, u32 len) {
    for (int i = 0; i < 8; i++) if (roomy[i].id == id && roomy[i].data == fs[id].data && len <= roomy[i].cap) { if (len > (u32)fs[id].len) memset((char *)fs[id].data + fs[id].len, 0, len - (u32)fs[id].len); fs[id].len = (int)len; ((char *)fs[id].data)[len] = 0; return 1; }
    if (len > 64u << 20) return 0; u32 cap = len + len / 2 + 4096; char *b = kmalloc(cap + 1); if (!b) return 0; u32 o = (u32)fs[id].len; if (o > len) o = len; if (o && fs[id].data) memcpy(b, fs[id].data, o); memset(b + o, 0, cap + 1 - o);
    fs_set(id, "", 0); kfree((void *)fs[id].data); fs[id].data = b; fs[id].len = (int)len; roomy[nroomy].id = id; roomy[nroomy].cap = cap; roomy[nroomy].data = b; nroomy = (nroomy + 1) & 7; return 1;
}
u32 dosf_write(u32 id, u32 at, const u8 *b, u32 n) { if (!okid(id) || at > 64u << 20) return 0; if (at + n > (u32)fs[id].len && !grow((int)id, at + n)) return 0; memcpy((char *)fs[id].data + at, b, n); return n; }
int dosf_cut(u32 id, u32 n) { return okid(id) && grow((int)id, n); }
int dosf_make(int root, const u8 *p, u32 n, int dir) { u32 i = n; while (i && p[i - 1] != '\\') i--; int d = walk(root, p, i ? i - 1 : 0); if (d < 0 || n - i > 12 || n == i) return 0; char nm[14]; memcpy(nm, p + i, n - i); nm[n - i] = 0; int f = fs_new(d, nm, dir, dir ? 0 : ""); return f > 0 ? f : 0; }
int dosf_remove(int root, const u8 *p, u32 n) { int f = walk(root, p, n); if (f <= 0 || f == root) return 0; if (fs[f].dir) for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == f) return 0; fs_del(f); return 1; }
int dosf_rename(int root, const u8 *a, u32 an, const u8 *b, u32 bn) { int f = walk(root, a, an); u32 i = bn; while (i && b[i - 1] != '\\') i--; int d = walk(root, b, i ? i - 1 : 0); if (f <= 0 || d < 0 || !fs[d].dir || bn - i > 12 || bn == i) return 0; memcpy(fs[f].name, b + i, bn - i); fs[f].name[bn - i] = 0; fs[f].parent = d; return 1; }

/* ---- which files are for DOS */
int dos_is(int n) {
    if (n <= 0 || fs[n].dir || !fs[n].data || fs[n].len < 2) return 0; const u8 *d = (const u8 *)fs[n].data; u32 len = (u32)fs[n].len; int l = slen(fs[n].name);
    if ((d[0] == 'M' && d[1] == 'Z') || (d[0] == 'Z' && d[1] == 'M')) { if (len < 64) return 1; u32 q = d[60] | d[61] << 8 | d[62] << 16 | (u32)d[63] << 24, rel = d[24] | d[25] << 8; if (rel < 64 || q < 64 || q > len - 4) return 1; return !(d[q] == 'P' && d[q + 1] == 'E') && !(d[q] == 'N' && d[q + 1] == 'E'); }
    return l > 4 && sieq(fs[n].name + l - 4, ".com") && len <= 65280 && memcmp(d, "\177ELF", 4) && d[0] != '#';
}

/* ---- the packs: /TANDEM/DOS/LIST.TXT has "PACK.GZ|Name|PROGRAM.EXE|words|RRGGBB", a pack is "TPAK" and then name length (1), name, length (4), bytes */
typedef struct { char f[4][48]; u32 c; } Pack; static Pack packs[12]; static int npacks = -1;
static int packs_(void) {
    if (npacks >= 0) return npacks; npacks = 0; u32 n = 0; char *t = (char *)drive_file("\\TANDEM\\DOS\\LIST.TXT", &n, 4096); if (!t) return 0;
    for (u32 i = 0; i < n && npacks < 12;) { Pack *p = &packs[npacks]; for (int k = 0; k < 5; k++) { char q[48]; int m = 0; while (i < n && t[i] != '|' && t[i] != '\n') { if (m < 47 && t[i] != '\r') q[m++] = t[i]; i++; } q[m] = 0; if (k < 4) scpy(p->f[k], q, 48); else { p->c = 0; for (char *h = q; *h; h++) p->c = p->c * 16 + (u32)(*h <= '9' ? *h - '0' : (*h | 32) - 'a' + 10); } if (i < n && t[i] == '|') i++; } while (i < n && t[i] != '\n') i++; i++; if (p->f[2][0]) npacks++; }
    kfree(t); return npacks;
}
static int unpack(Pack *p, char *e, int en) {                                  /* the program's file, or 0 */
    int pr = fs_resolve("/Programs", 0), d = pr > 0 ? fs_child(pr, "DOS") : -1; if (pr <= 0) pr = fs_new(0, "Programs", 1, 0); if (d < 0) d = fs_new(pr, "DOS", 1, 0); char nm[48]; scpy(nm, p->f[0], 48); for (char *q = nm; *q; q++) if (*q == '.') { *q = 0; break; }
    int g = fs_child(d, nm); if (g > 0) { int f = fs_child(g, p->f[2]); if (f > 0) return f; } else g = fs_new(d, nm, 1, 0);
    char path[80]; fmt(path, sizeof path, "\\TANDEM\\DOS\\%s", p->f[0]); u32 zn = 0, n = 0; u8 *z = drive_file(path, &zn, 60u << 20), *u = z ? gunzip(z, zn, 120u << 20, &n) : 0; kfree(z); if (!u || n < 4 || memcmp(u, "TPAK", 4)) { kfree(u); scpy(e, "This game couldn't be read from the drive. Is the stick still in?", en); return 0; }
    for (u32 i = 4; i + 5 < n;) { int l = u[i]; if (i + 1 + (u32)l + 4 > n || l > 47) break; char q[48]; memcpy(q, u + i + 1, (size_t)l); q[l] = 0; i += 1 + (u32)l; u32 k = u[i] | u[i + 1] << 8 | u[i + 2] << 16 | (u32)u[i + 3] << 24; i += 4; if (k > n - i) break; int f = fs_new(g, q, 0, ""); if (f > 0) fs_set(f, (char *)u + i, (int)k); i += k; }
    kfree(u); int f = fs_child(g, p->f[2]); if (f <= 0) scpy(e, "This game is damaged.", en); return f > 0 ? f : 0;
}

/* ---- a PC for a program */
static void off(Box *b) { snd_speaker(0); b->pc = 0; kfree(b->box); kfree(b->ram); b->box = b->ram = 0; }
static int start(Box *b, int f, const char *args) {
    off(b); b->err[0] = 0; b->ended = 0; b->nk = 0; if (!dos_is(f)) { scpy(b->err, "This isn't a DOS program.", sizeof b->err); return 0; } char w[100]; if (!guard_start(f, w, sizeof w)) { scpy(b->err, w, sizeof b->err); return 0; }
    b->ram = kmalloc(RAM); b->box = kmalloc(pc_size() + 16); if (!b->ram || !b->box) { off(b); scpy(b->err, "There isn't enough free memory for DOS (it takes 64 MB).", sizeof b->err); return 0; }
    memset(b->ram, 0, RAM); Pc *p = (Pc *)(((uptr)b->box + 15) & ~(uptr)15); pc_make(p, b->ram, RAM, 0, 0, 0, 0, FONT); int y, mo, d, h, m, s; rtc_date(&y, &mo, &d); rtc_time(&h, &m, &s); pc_clock(p, (u32)y, (u32)mo, (u32)d, (u32)h, (u32)m, (u32)s);
    char nm[14], t[128]; dname(f, nm); int tn = args && *args ? fmt(t, sizeof t, " %s", args) : 0; const char *e = pc_dos(p, fs[f].parent, (const u8 *)nm, (u32)slen(nm), (const u8 *)t, (u32)tn); if (e) { scpy(b->err, e, sizeof b->err); off(b); return 0; }
    b->pc = p; b->last = plat_ns(); b->speed = 60; scpy(b->name, fs[f].name, sizeof b->name); klog("dos: %s", b->name); return 1;
}
typedef struct { Box *b; u64 ns; int ok; } Go; static void go(void *x) { Go *g = x; g->ok = pc_run(g->b->pc, g->ns, 3000000); }
static int turn(Box *b, u64 due, u64 lim) {                                    /* let it live for that long; 0: it ended */
    u64 t0 = plat_ns(), n0 = pc_count(b->pc), at = pc_time(b->pc);
    while (pc_time(b->pc) - at < due && plat_ns() - t0 < lim) { u64 left = due - (pc_time(b->pc) - at); Go g = {b, left < 2000000 ? left : 2000000, 0}; if (!guard("a DOS program", go, &g)) { scpy(b->err, "This program crashed its PC. Nothing else in Tandem noticed.", sizeof b->err); b->ended = 1; return 0; } if (!g.ok) { scpy(b->err, pc_why(b->pc), sizeof b->err); b->ended = 1; return 0; } }
    u64 n = pc_count(b->pc) - n0, t = plat_ns() - t0; if (n > 200000) { u32 v = (u32)(t * 11 / n); if (v < 12) v = 12; if (v > 900) v = 900; b->speed = (b->speed * 15 + v) / 16; pc_speed(b->pc, b->speed); }       /* as fast a PC as this computer can pretend to be, and no faster */
    return 1;
}

/* ---- keyboard: a key counts as held for a moment after each press, longer while it repeats (nobody tells us when it is let go) */
static int scan(int k, int *sh) {
    static const char a[] = "\0\0331234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ", b[] = "\0\033!@#$%^&*()_+\b\tQWERTYUIOP{}\n\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 "; *sh = 0;
    static const struct { short k, s; } m[] = {{K_UP, 0x148}, {K_DOWN, 0x150}, {K_LEFT, 0x14B}, {K_RIGHT, 0x14D}, {K_DEL, 0x153}}; for (int i = 0; i < 5; i++) if (m[i].k == k) return m[i].s;
    if (k >= K_F1 && k < K_F1 + 12) return k - K_F1 < 10 ? 0x3B + k - K_F1 : 0x57 + k - K_F1 - 10; if (k <= 0 || k > 126) return 0; for (int i = 1; i < 58; i++) if (a[i] == k) return i; for (int i = 1; i < 58; i++) if (b[i] == k) { *sh = 1; return i; } return 0;
}
static u32 wire(int c) { return c & 0x100 ? 0xE000u | (u32)(c & 255) : (u32)c; }
static void press(Box *b, int k) {
    int sh, c = scan(k & K_CTRL ? k & 255 : k, &sh), ct = (k & K_CTRL) != 0; if (!c || !b->pc) return;
    for (int i = 0; i < b->nk; i++) if (b->key[i].code == c) { b->key[i].rep = ticks - b->key[i].t < 60; b->key[i].t = ticks; pc_key(b->pc, wire(c), 1); return; }
    if (b->nk == 8) { pc_key(b->pc, wire(b->key[0].code), 0); memmove(b->key, b->key + 1, sizeof b->key[0] * 7); b->nk = 7; }
    if (sh) pc_key(b->pc, 0x2A, 1); if (ct) pc_key(b->pc, 0x1D, 1); pc_key(b->pc, wire(c), 1); if (sh) pc_key(b->pc, 0x2A, 0); if (ct) pc_key(b->pc, 0x1D, 0); b->key[b->nk].code = (short)c; b->key[b->nk].rep = 0; b->key[b->nk++].t = ticks;
}
static void let_go(Box *b) { for (int i = 0; i < b->nk;) if (ticks - b->key[i].t > (b->key[i].rep ? 9u : 32u)) { pc_key(b->pc, wire(b->key[i].code), 0); b->key[i] = b->key[--b->nk]; } else i++; }

/* ---- the window */
static u32 *scr; static int scrn;
static void place(Win *w, int sw, int sh, int *x, int *y, int *dw, int *dh) { int cw = w->w - 2, ch = w->h - 32, th = sh == 400 || sh >= 480 ? sh : 480, s = 1; if (sw < 640) sw = 640; while ((s + 1) * sw <= cw && (s + 1) * th <= ch) s++; *dw = sw * s; *dh = th * s; if (*dh > ch && ch > 0) { *dw = *dw * ch / *dh; *dh = ch; } *x = (cw - *dw) / 2; *y = (ch - *dh) / 2; }
static Box *spkw;                                                             /* whose beeper we hear */
static void tick(Proc *p) {
    Win *w = win_get(p->win); if (!w || !w->st) return; Box *b = w->st; if (!b->pc || b->ended) return; u64 now = plat_ns(), due = now - b->last; b->last = now; if (w->min) return; if (due > 50000000) due = 50000000; let_go(b);
    if (w == win_focused() && !launcher_open) { u32 z = pc_screen(b->pc); int sw = (int)(z & 0xFFFF), sh = (int)(z >> 16), X, Y, dw, dh; place(w, sw, sh, &X, &Y, &dw, &dh); int x = (mx - w->x - 1 - X) * sw / (dw ? dw : 1), y = (my - w->y - 31 - Y) * sh / (dh ? dh : 1), in = x >= 0 && y >= 0 && x < sw && y < sh; if (in) pc_point(b->pc, x, y, (mx - b->lx) * 2, (my - b->ly) * 2, ui_held() ? 1 : 0); b->lx = mx; b->ly = my; }
    if (!turn(b, due, 13000000) && !b->err[0]) { u8 t[4]; (void)t; } if (w == win_focused() || spkw == b) { snd_speaker(b->pc && !b->ended ? pc_beeper(b->pc) : 0); spkw = b; } static u64 shown; if (now - shown > 16000000) { shown = now; redraw = 1; }
}
static void d_open(Win *w, const char *a) {
    Box *b = kmalloc(sizeof *b); if (!b) return; memset(b, 0, sizeof *b); w->st = b; Proc *p = proc_get(w->pid); if (p) { p->tick = tick; p->state = 0; } if (!a || !*a) return;
    char f[160]; int k = 0; const char *r = a; while (*r && *r != '\t' && k < 159) f[k++] = *r++; f[k] = 0; if (*r) r++; int n = fs_resolve(f, 0); if (n > 0 && start(b, n, r)) fmt(w->title, sizeof w->title, "DOS - %s", b->name);
}
static void d_draw(Win *w, int ox, int oy, int cw, int ch) {
    Box *b = w->st; if (!b) return;
    if (!b->pc) {
        rect(ox, oy, cw, ch, 0xFAF7F2); head(ox + 24, oy + 18, "DOS", 0x241F2B); text(ox + 24, oy + 48, b->err[0] ? b->err : sizeof(void *) == 4 ? "This Tandem has some in /Programs. Open them from Files." : "Programs from 1981 to 1995, with 16 and 32 bits.", b->err[0] ? 0xB3261E : 0x6A6372); int y = oy + 80, n = packs_();
        for (int i = 0; i < n && y + 38 < oy + ch - 72; i++, y += 41) { int hov = mx >= ox + 20 && mx < ox + cw - 20 && my >= y && my < y + 38; rrect(ox + 20, y, cw - 40, 38, 8, hov ? 0xEFE9E2 : 0xF4EFE8); rrect(ox + 28, y + 7, 24, 24, 6, packs[i].c); char q[2] = {packs[i].f[1][0], 0}; textc(ox + 40, y + 11, q, 0xFFFFFF); text(ox + 64, y + 11, packs[i].f[1], 0x241F2B); addhit(w, 20, y - oy, cw - 40, 38, 100 + i); }
        text(ox + 24, oy + ch - 68, "Or open any .exe or .com for DOS from Files.", 0x8A8494); text(ox + 24, oy + ch - 48, "In DOOM: arrows walk, X shoots, Space opens doors.", 0x8A8494); text(ox + 24, oy + ch - 28, "Beeps, but no Sound Blaster yet. Games you save here are gone after a restart.", 0x8A8494); return;
    }
    u32 z = pc_screen(b->pc); int sw = (int)(z & 0xFFFF), sh = (int)(z >> 16), X, Y, dw, dh; rect(ox, oy, cw, ch, 0x000000); if (sw * sh > scrn) { kfree(scr); scr = kmalloc((u32)(sw * sh * 4)); scrn = scr ? sw * sh : 0; } if (!scr) return;
    pc_draw(b->pc, scr, (u32)sw, ticks / 30 & 1); place(w, sw, sh, &X, &Y, &dw, &dh); if (dw < 1 || dh < 1) return; u32 sx = ((u32)sw << 16) / (u32)dw;
    for (int r = 0; r < dh && Y + r < ch; r++) { int yy = oy + Y + r; if (Y + r < 0 || yy < 0 || yy >= H) continue; const u32 *src = scr + r * sh / dh * sw; u32 *d = bb + yy * W; int x0 = ox + X, i0 = X < 0 ? -X : 0; if (x0 + i0 < 0) i0 = -x0; int i1 = dw; if (X + i1 > cw) i1 = cw - X; if (x0 + i1 > W) i1 = W - x0; if (dw == sw && i1 > i0) memcpy32(d + x0 + i0, src + i0, (size_t)(i1 - i0)); else { u32 q = (u32)i0 * sx; for (int i = i0; i < i1; i++, q += sx) d[x0 + i] = src[q >> 16]; } }
    if (b->ended) { rect(ox, oy + ch - 26, cw, 26, 0x2A2338); textc(ox + cw / 2, oy + ch - 21, b->err[0] ? b->err : "The program has ended. Press a key.", 0xFFFFFF); }
}
static void d_click(Win *w, int x, int y) { Box *b = w->st; if (!b) return; int id = hitat(w, x, y); if (b->pc) { if (b->ended) { off(b); b->err[0] = 0; scpy(w->title, "DOS", sizeof w->title); redraw = 1; } return; } if (id >= 100 && id < 100 + packs_()) { Pack *p = &packs[id - 100]; toast(p->f[1], "One moment..."); int f = unpack(p, b->err, sizeof b->err); if (f > 0 && start(b, f, p->f[3])) scpy(w->title, p->f[1], sizeof w->title); redraw = 1; } }
static void d_drag(Win *w, int x, int y) { (void)w; (void)x; (void)y; }
static void d_key(Win *w, int k) { Box *b = w->st; if (!b) return; if (b->pc && b->ended) { off(b); b->err[0] = 0; scpy(w->title, "DOS", sizeof w->title); redraw = 1; return; } press(b, k); }
static void d_close(Win *w) { Box *b = w->st; if (b) off(b); }
int dos_gaming(void) { Win *w = win_focused(); return w && w->st && !scmp(apps[w->app].key, "dos") && ((Box *)w->st)->pc && !((Box *)w->st)->ended; }
void dos_open(int f, const char *args) { char p[300]; fs_path(f, p, 128); if (args && *args) { int n = slen(p); fmt(p + n, (int)sizeof p - n, "\t%s", args); } win_open(app_find("dos"), p); }
int sse_on(void); void dos_builtin(void);
void dos_register(void) { if (sizeof(void *) == 4) { if (!sse_on()) return; dos_builtin(); } static const App a = {"dos", "DOS", 0x1B1B1B, 642, 512, d_open, d_draw, d_click, d_drag, d_key, d_close, 0, 0}; if (napps < APP_FOREIGN) apps[napps++] = a; }

/* ---- "dos" in the Terminal */
void dos_cmd(int ac, char **av, const char *rest, int cwd, void (*out)(const char *)) {
    if (ac < 2) { out("dos PROGRAM.EXE [words]     in a window\ndos -t PROGRAM.EXE [words]  its text comes here (for programs that ask nothing)\ndos list                    the games that come with Tandem\ndos play NAME               starts one of them\n"); return; }
    if (!scmp(av[1], "list")) { int n = packs_(); for (int i = 0; i < n; i++) { char q[80]; fmt(q, sizeof q, "%-14s %s\n", packs[i].f[0], packs[i].f[1]); out(q); } if (!n) out("No games are on this drive.\n"); return; }
    if (!scmp(av[1], "play") && ac > 2) { int n = packs_(), l = slen(av[2]); char e[120] = "There is no such game. dos list shows them."; for (int i = 0; i < n; i++) { char q[48]; scpy(q, packs[i].f[0], 48); q[l < 47 ? l : 47] = 0; if (sieq(q, av[2])) { int f = unpack(&packs[i], e, sizeof e); if (f > 0) { dos_open(f, packs[i].f[3]); return; } break; } } out(e); out("\n"); return; }
    int t = !scmp(av[1], "-t"); if (t && ac < 3) return; const char *a = rest; while (*a == ' ') a++; for (int i = t; i >= 0; i--) { while (*a && *a != ' ') a++; while (*a == ' ') a++; } int f = fs_resolve(av[1 + t], cwd); if (f <= 0) f = prog_find(av[1 + t], cwd); if (f <= 0) { char q[100]; int p = fs_resolve("/Programs", 0); f = p > 0 ? fs_child(p, av[1 + t]) : -1; if (f <= 0) { fmt(q, sizeof q, "dos: %s isn't here\n", av[1 + t]); out(q); return; } }
    if (!t) { if (!dos_is(f)) out("This isn't a DOS program.\n"); else dos_open(f, a); return; }
    Box *b = kmalloc(sizeof *b); if (!b) return; memset(b, 0, sizeof *b); if (start(b, f, a)) { u64 end = plat_ns() + 20000000000ull; u8 s[258]; int on = 1; while (on || 1) { on = on && turn(b, 20000000, 20000000); u32 n; while ((n = pc_said(b->pc, s, 256)) > 0) { u32 k = 0; for (u32 i = 0; i < n; i++) if (s[i] != '\r') s[k++] = s[i]; s[k] = 0; out((char *)s); } if (!on) break; if (plat_ns() > end) { out("\n[still running after 20 seconds, stopped]"); break; } plat_poll(); } out("\n"); }
    if (b->err[0]) { out(b->err); out("\n"); } off(b); kfree(b);
}
