/* Racing against people: the private rooms of Snow World for iPhone and Mac, with the same account and the same messages.
 * The connection belongs to Tandem or the browser and goes only to the address in the manifest. */
enum { N_NONE, N_OUT, N_ASK, N_CODE, N_IN, N_JOINING, N_ROOM };
enum { W_NONE, W_START, W_CHECK, W_ME, W_ROOM, W_BEST };
typedef struct { int id, host, race, run, live, got; char name[20]; unsigned suit, helmet, face; double a[8], b[8]; double at; double done; } Person;
static Person pe[16]; static int npe, net_, waits_, pingt, host_, starts_, called = -1; static char key_[90], secret[90], code_[8], myname[20], room_[8], note[90], typein[84]; static int tl, typing; static unsigned nextask;
static int str2(char *d, const char *s, int n) { int i = 0; while (s[i] && i < n - 1) d[i] = s[i], i++; d[i] = 0; return i; }
static int same(const char *a, const char *b) { while (*b) if (*a++ != *b++) return 0; return 1; }
/* A little of JSON: the value of a key, looked for from s on, not behind end. */
static const char *jat(const char *s, const char *k) { int n = strlen(k), q = 0; for (; *s; s++) { if (q) { if (*s == '\\' && s[1]) s++; else if (*s == '"') q = 0; continue; } if (*s == '"') { if (same(s + 1, k) && s[n + 1] == '"' && s[n + 2] == ':') return s + n + 3; q = 1; } } return 0; }
static int jstr(const char *s, const char *k, char *d, int n) {
    d[0] = 0; const char *p = jat(s, k); if (!p || *p != '"') return 0; int o = 0;
    for (p++; *p && *p != '"'; p++) { char c = *p; if (c == '\\' && p[1]) { c = *++p; if (c == 'n') c = ' '; if (c == 'u') { for (int i = 0; i < 4 && p[1]; i++) p++; c = '?'; } } else if ((unsigned char)c >= 0xC0) { while ((p[1] & 0xC0) == 0x80) p++; c = '?'; } if (o < n - 1 && c >= 32) d[o++] = c; } d[o] = 0; return 1;
}
static double num(const char **p) { const char *s = *p; double v = 0, f = 1; int neg = 0; while (*s == ' ' || *s == ',' || *s == '[') s++; if (*s == '-') neg = 1, s++; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); if (*s == '.') for (s++; *s >= '0' && *s <= '9'; s++) f /= 10, v += (*s - '0') * f; if (*s == 'e' || *s == 'E') { s++; int m = *s == '-', x = 0; if (*s == '-' || *s == '+') s++; while (*s >= '0' && *s <= '9') x = x * 10 + *s++ - '0'; while (x-- > 0 && x < 40) v = m ? v / 10 : v * 10; } *p = s; return neg ? -v : v; }
static double jnum(const char *s, const char *k) { const char *p = jat(s, k); return p ? num(&p) : 0; }
static int jyes(const char *s, const char *k) { const char *p = jat(s, k); return p && *p == 't'; }
static int runof(const char *id) { for (int i = 0; i < 25; i++) if (!strcmp(DEF[i].id, id)) return i; return -1; }
static int netdo(const char *op, char *b) { return t_asset(op, b, strlen(b)); }
static void post(const char *path, const char *body, int what) { static char b[700]; t_fmt(b, sizeof b, "%s\n%s\n%s", path, key_, body); waits_ = what; if (netdo("@net:post", b) < 0) str2(note, "No connection.", sizeof note), waits_ = 0; }
static void put(char *d, int n, const char *s) { int o = strlen(d); for (; *s && o < n - 3; s++) { if (*s == '"' || *s == '\\') d[o++] = '\\'; d[o++] = *s; } d[o] = 0; }
static int dec(char *b, double v) { int n = 0; if (v < 0) b[n++] = '-', v = -v; int i = (int)v, f = (int)((v - i) * 100 + .5); if (f == 100) i++, f = 0; return n + t_fmt(b + n, 14, "%d.%02d", i, f); }
static Person *who(int id) { for (int i = 0; i < npe; i++) if (pe[i].id == id) return &pe[i]; return 0; }
static void gone(int id) { for (int i = 0; i < npe; i++) if (pe[i].id == id) { for (; i + 1 < npe; i++) pe[i] = pe[i + 1]; npe--; } }
static unsigned hex6(const char *s) { unsigned v = 0; for (int i = 0; i < 6; i++) { char c = s[i]; v = v << 4 | (unsigned)(c >= 'a' ? c - 'a' + 10 : c - '0'); } return v; }
static void person(const char *o) {                   /* {"id":2,"name":"...","skin":"...","host":false,"place":"menu","run":""} */
    if (npe >= 16) return; char s[80], r[20]; Person q; memset(&q, 0, sizeof q); q.id = (int)jnum(o, "id"); jstr(o, "name", q.name, sizeof q.name); jstr(o, "skin", s, sizeof s); jstr(o, "place", r, sizeof r); q.race = !strcmp(r, "race"); jstr(o, "run", r, sizeof r); q.run = runof(r); q.host = jyes(o, "host");
    int ok = strlen(s) > 48; for (int i = 0; ok && i < 48; i++) ok = i % 7 == 6 ? s[i] == '-' : (s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'); static const unsigned C[8] = {0x2E8B40, 0x18A0A0, 0xE05CC0, 0xF07A18, 0x8A3CD0, 0x40C8F0, 0xA8703C, 0x78C020}; q.suit = ok ? hex6(s) : C[q.id & 7]; q.helmet = ok ? hex6(s + 28) : 0x24262C; q.face = ok ? hex6(s + 35) : 0xE9BE98; gone(q.id); pe[npe++] = q;
}
static void said(const char *n, const char *t);       /* a line of chat on the screen */
static void place(int race, int r) { char b[80]; if (net_ != N_ROOM) return; t_fmt(b, sizeof b, "{\"t\":\"at\",\"place\":\"%s\",\"run\":\"%s\"}", race ? "race" : "menu", race ? DEF[r].id : ""); netdo("@net:send", b); }
static void leave(const char *why) { char b[2] = ""; netdo("@net:close", b); npe = 0; room_[0] = 0; if (net_ >= N_JOINING) net_ = N_IN; str2(note, why, sizeof note); }
static void join(const char *c) { static char b[200]; str2(room_, c, sizeof room_); t_fmt(b, sizeof b, "/ws?room=%s\n%s", c, key_); npe = 0; net_ = N_JOINING; str2(note, "Going in...", sizeof note); if (netdo("@net:ws", b) < 0) leave("No connection."); }
static void answer(const char *b) {                   /* R 200 {...} */
    int w = waits_, st = 0; waits_ = 0; while (*b >= '0' && *b <= '9') st = st * 10 + *b++ - '0'; char e[90]; if (!jstr(b, "error", e, sizeof e)) str2(e, st ? "That didn't work." : "No connection. Is this computer online?", sizeof e); if (w == W_BEST) return;
    if (st == 401 && net_ == N_IN) { key_[0] = 0; t_save("key", key_, sizeof key_); net_ = N_OUT; str2(note, "Please log in again.", sizeof note); return; }
    if (w == W_START) { if (st == 200 && jstr(b, "secret", secret, sizeof secret) && jstr(b, "code", code_, sizeof code_)) net_ = N_CODE, nextask = t_ms() + 3000, note[0] = 0; else net_ = N_OUT, str2(note, e, sizeof note); }
    else if (w == W_CHECK) { if (st == 200 && jstr(b, "token", key_, sizeof key_)) { jstr(b, "name", myname, sizeof myname); t_save("key", key_, sizeof key_); net_ = N_IN; note[0] = 0; } else if (st != 200 && st) net_ = N_OUT, str2(note, e, sizeof note); else nextask = t_ms() + 3000; }
    else if (w == W_ME) { if (st == 200) jstr(b, "name", myname, sizeof myname), note[0] = 0; else str2(note, e, sizeof note); }
    else if (w == W_ROOM) { char c[8]; if (st == 200 && jstr(b, "code", c, sizeof c)) join(c); else str2(note, e, sizeof note); }
}
static void message(const char *b) {
    if (*b != '{') return; char t[12], n[20], s[170]; jstr(b, "t", t, sizeof t); int id = (int)jnum(b, "id"); Person *q = who(id);
    if (!strcmp(t, "me")) { if (!q) return; const char *p = jat(b, "p"); if (!p) return; double v[8]; for (int i = 0; i < 8; i++) v[i] = num(&p); int first = !q->live; q->live = 1; q->got = 0; double k = cl(first ? 1 : q->at / .1, 0, 1.6); for (int i = 0; i < 8; i++) { double d = q->b[i] - q->a[i]; if (i == 3) d = wrapd(d); q->a[i] = first || (i == 6 && ab(d) > 180) || ab(q->b[0] - v[0]) + ab(q->b[2] - v[2]) > 40 ? v[i] : q->a[i] + d * k; q->b[i] = v[i]; } q->at = 0; return; }
    if (!strcmp(t, "hi")) { net_ = N_ROOM; note[0] = 0; host_ = jyes(b, "host"); starts_ = jyes(b, "start"); npe = 0; pingt = 0; const char *p = jat(b, "people"); if (p) for (; *p && *p != ']'; p++) if (*p == '{') { static char o[260]; int k = 0; while (*p && *p != '}' && k < 258) o[k++] = *p++; o[k] = 0; person(o); if (!*p) break; } place(mode == COUNT || mode == RACE || mode == DONE, (int)(run ? run - runs : 0)); }
    else if (!strcmp(t, "joined")) { const char *p = jat(b, "who"); if (p) { person(p); jstr(p, "name", n, sizeof n); said(n, "is here!"); } }
    else if (!strcmp(t, "left")) { if (q) said(q->name, "went away."); gone(id); }
    else if (!strcmp(t, "at")) { if (q) { char r[20]; jstr(b, "place", r, sizeof r); q->race = !strcmp(r, "race"); jstr(b, "run", r, sizeof r); q->run = runof(r); q->live = 0; q->done = 0; } }
    else if (!strcmp(t, "chat")) { jstr(b, "name", n, sizeof n); jstr(b, "text", s, sizeof s); said(n, s); }
    else if (!strcmp(t, "race")) { char r[20]; jstr(b, "run", r, sizeof r); called = runof(r); }
    else if (!strcmp(t, "done")) { if (q) { char c[16]; q->done = jnum(b, "seconds"); int k = (int)(q->done * 100 + .5); t_fmt(c, sizeof c, "%d:%02d.%02d", k / 6000, k / 100 % 60, k % 100); t_fmt(s, sizeof s, "is through in %s!", c); said(q->name, s); } }
    else if (!strcmp(t, "you")) host_ = jyes(b, "host"), starts_ = jyes(b, "start");
    else if (!strcmp(t, "record")) { jstr(b, "name", n, sizeof n); said(n, "has the server record now!"); }
    else if (!strcmp(t, "bye")) { jstr(b, "why", s, sizeof s); leave(s); }
}
static void nettick(double dt) {
    if (net_ == N_NONE) return; static char b[6100]; for (int i = 0; i < npe; i++) pe[i].at += dt, pe[i].got++;
    for (int i = 0; i < 40; i++) { int n = t_asset("@net:recv", b, sizeof b - 1); if (n <= 0) break; b[n] = 0; if (b[0] == 'R') answer(b + 2); else if (b[0] == 'M') message(b + 2); else if (b[0] == 'C' && net_ >= N_JOINING) { int was = net_; leave(was == N_ROOM ? "The connection was lost." : "That room isn't there, or it is full."); if (was == N_ROOM) said("Snow World", "The connection was lost. You ski alone now."); } }
    if (net_ == N_CODE && !waits_ && (int)(t_ms() - nextask) > 0) { char s[120]; t_fmt(s, sizeof s, "{\"secret\":\"%s\"}", secret); post("/api/game/check", s, W_CHECK); }
    if (net_ == N_ROOM && (pingt += (int)(dt * 1000)) > 20000) { char p[8] = "ping"; pingt = 0; netdo("@net:send", p); }
}
/* Where I am and how I ski: lean, tumble or flip, and 1 for tucked, 2 for braking, 4 for in the air. */
static void sendme(const Skier *s, const In *i) { if (net_ != N_ROOM || !npe) return; double v[8] = {s->x, s->y, s->z, wrapd(s->yaw), mn(400, kmh(s)), s->lean * 40, s->down > 0 ? fmd(s->tumble, 7200) : s->flip, (i->tuck ? 1 : 0) + (i->brake ? 2 : 0) + (s->grounded ? 0 : 4)}; char b[200]; int n = t_fmt(b, 20, "{\"t\":\"me\",\"p\":["); for (int k = 0; k < 8; k++) { if (k) b[n++] = ','; n += dec(b + n, v[k]); } t_fmt(b + n, 6, "]}"); netdo("@net:send", b); }
static int racers(void) { int n = 0; for (int i = 0; i < npe; i++) n += pe[i].race && run && pe[i].run == run - runs; return n; }
