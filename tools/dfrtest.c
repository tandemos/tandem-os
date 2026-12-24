/* The Touch Bar settings reader alone (kernel/dfr.h), with good, odd and broken files. cc -w -fsanitize=address,undefined -I. -o build/dfrtest tools/dfrtest.c && build/dfrtest CONFIG.TOML (tiny-dfr has one in share/tiny-dfr) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint32_t u32; typedef struct { int len; char *data; } F; static F fs[2]; static u32 ticks, presst; static int pressed, redraw;
#define TBW 1004
#define TBH 30
enum { K_UP = 0x101, K_DOWN, K_LEFT, K_RIGHT, K_DEL = 0x111, K_SUPER = 0x110, K_CTRL = 0x200, K_F1 = 0x120 };
#define fmt snprintf
static void scpy(char *d, const char *s, int n) { snprintf(d, n, "%s", s); } static int sieq(const char *a, const char *b) { return !strcasecmp(a, b); } static int starts(const char *a, const char *b) { return !strncmp(a, b, strlen(b)); } static const char *sstr(const char *a, const char *b) { return strstr(a, b); } static int katoi(const char *s) { return (int)strtol(s, 0, 10); }
static int fs_resolve(const char *p, int c) { return 1; } static int fs_new(int a, const char *b, int c, const char *d) { return 1; } static int fs_child(int a, const char *b) { return 1; }
#define N(...) { }
static void circ(int a,int b,int c,u32 d,int e) N() static void line(int a,int b,int c,int d,u32 e) N() static void rect(int a,int b,int c,int d,u32 e) N() static void rrect(int a,int b,int c,int d,int r,u32 e) N() static void frame(int a,int b,int c,int d,u32 e) N() static void hline(int a,int b,int c,u32 d) N() static void textc(int a,int b,const char*s,u32 c) { if (strlen(s) > 40) abort(); }
static void rtc_time(int*a,int*b,int*c){*a=13;*b=5;*c=0;} static int battery(int*a){*a=0;return 55;} static void toast(const char*a,const char*b) N() static int lastk; static void ui_key(int k){lastk=k;} static void *win_open(int a,const char*b){return 0;} static int app_find(const char*a){return 0;}
#include "kernel/dfr.h"
static int vols; static void volume(int d) { vols += d; }
static int bad; static void ck(const char *n, int ok) { printf("%s %s\n", ok ? "PASS" : "FAIL", n); bad += !ok; }
static void use(const char *t) { free(fs[1].data); fs[1].data = strdup(t); fs[1].len = (int)strlen(t); dload(); ddraw(0, 0); }
static int at(int i) { int w, x = dspot(i, &w); return x + w / 2; }
int main(int ac, char **av) {
    use(DTEXT); ck("the usual keys", df.n[0] == 12 && df.n[1] == 13 && !dlayer); dpress(at(4)); ck("F5", lastk == K_F1 + 4); dpress(5); ck("esc", lastk == 27); dpress(TBW - 5); ck("fn shows the media keys", dlayer == 1); dpress(at(10)); ck("volume up", vols == 1); dpress(at(2)); ck("search opens the launcher", lastk == K_SUPER);
    static char b[20000]; FILE *f = fopen(av[1], "r"); b[fread(b, 1, 19999, f)] = 0; use(b); ck("tiny-dfr's own file, with all its comments", df.n[0] == 12 && df.n[1] == 12 && df.bright == 128 && !df.bad[0]); dpress(at(11)); ck("F12", lastk == K_F1 + 11);
    use("MediaLayerDefault = true\nPrimaryLayerKeys=[{Text=\"A\",Action=\"A\"},]\nMediaLayerKeys = [ { Text = \"Copy\", Action = [ \"LeftCtrl\", \"C\" ], Stretch = 3 }, # one\n { Stretch = 2 }, { Icon = \"volume_up\", Theme = \"x\", Action = \"VolumeUp\" } ]"); ck("media first, stretch, combination", dlayer == 1 && df.n[1] == 3 && df.k[1][0].stretch == 3); dpress(at(0)); ck("ctrl c", lastk == (K_CTRL | 'c'));
    use("nonsense ][ {{{"); ck("nonsense: the usual keys, and it says so", df.n[0] == 12 && df.bad[0]);
    srand(3); for (int i = 0; i < 60000; i++) { int l = (int)strlen(b), k = rand() % 9 + 1; char *c = strdup(b + (i & 1 ? rand() % l : 5200)); int m = (int)strlen(c); while (k-- && m) c[rand() % m] = "{}[]\"=,#\\ \n\0aF1"[rand() % 15]; if (rand() % 3 == 0 && m) c[rand() % m] = 0; use(c); for (int q = 0; q < 6; q++) dpress(rand() % TBW); free(c); } ck("60000 damaged files", 1);
    printf("failed: %d\n", bad); return bad;
}
