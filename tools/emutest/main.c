/* Runs a game or a Mac disk without Tandem. usage: emutest FILE FRAMES OUT.ppm [ROM] [buttons@frame,buttons@frame...]      -fuzz SECONDS SEED FILE... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include "../../kernel/emu/consoles.h"
void *emu_alloc(size_t n, int z) { return n > 200u << 20 ? 0 : z ? calloc(n, 1) : malloc(n); } void *emu_realloc(void *p, size_t n) { return realloc(p, n); } void emu_free(void *p) { free(p); }
int vfmt(char *b, int n, const char *f, va_list a) { return vsnprintf(b, (size_t)n, f, a); } int fmt(char *b, int n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, (size_t)n, f, a); va_end(a); return r; }
static unsigned char *rd(const char *p, uint32_t *n) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(2); } fseek(f, 0, 2); *n = (uint32_t)ftell(f); rewind(f); unsigned char *d = malloc(*n + 1); fread(d, 1, *n, f); fclose(f); return d; }
int main(int ac, char **av) {
    static uint32_t px[EMU_W * EMU_H]; uint32_t n, rn = 0;
    if (ac > 4 && !strcmp(av[1], "-fuzz")) {
        time_t end = time(0) + atoi(av[2]); srand((unsigned)atoi(av[3])); int runs = 0, ok = 0, saves = 0;
        while (time(0) < end) {
            unsigned char *d = rd(av[4 + rand() % (ac - 4)], &n); const char *nm = memcmp(d, "NES", 3) ? "x.sfc" : "x.nes"; int hits = rand() % 4 ? 1 + rand() % 40 : 2000;
            for (int i = 0; i < hits; i++) { uint32_t at = rand() % 3 ? (uint32_t)rand() % n : !memcmp(d, "NES", 3) ? 4 + (uint32_t)rand() % 12 : 0x7FC0 + (uint32_t)rand() % 64; if (at < n) d[at] = (unsigned char)rand(); }
            uint32_t m = rand() % 5 ? n : (uint32_t)rand() % n; unsigned char *c = malloc(m ? m : 1); memcpy(c, d, m); int k = con_kind(nm, c, m); char t[200]; if (k >= C_XBOX) con_describe(k, c, m, t, sizeof t);
            if (k && !con_start(k, c, m, 0, 0)) { ok++; for (int f = 0; f < 20; f++) { if (con_frame((uint32_t)rand() & 0xFFF)) break; con_draw(px); } uint8_t *s = 0; int l = con_dump(&s); if (l) { saves++; con_undump(s, (uint32_t)l); con_frame(0); } free(s); int b = con_battery(0); if (b) { uint8_t *q = malloc((size_t)b); con_battery(q); con_setbattery(q, (uint32_t)b); free(q); } }
            con_stop(); free(c); free(d); runs++;
        }
        printf("fuzz: %d damaged games, %d started, %d saved and loaded, no memory error\n", runs, ok, saves); return 0;
    }
    unsigned char *d = rd(av[1], &n), *r = ac > 4 && av[4][0] != '-' ? rd(av[4], &rn) : 0; int k = con_kind(av[1], d, n), fr = atoi(av[2]);
    const char *e = con_start(k, d, n, r, rn); if (e) { printf("%s\n", e); return 1; }
    uint32_t b = 0; char *s = ac > 5 ? av[5] : 0; clock_t t0 = clock();
    for (int f = 0; f < fr; f++) { while (s && *s) { char *q; uint32_t v = (uint32_t)strtoul(s, &q, 0); int at = atoi(q + 1); if (at > f) break; b = v; s = strchr(q, ','); if (s) s++; } if ((e = con_frame(b))) { printf("frame %d: %s\n", f, e); break; } }
    double ms = (double)(clock() - t0) * 1000 / CLOCKS_PER_SEC; int w, h; con_draw(px); con_size(&w, &h);
    FILE *o = fopen(av[3], "wb"); fprintf(o, "P6\n%d %d\n255\n", w, h); for (int i = 0; i < w * h; i++) { fputc(px[i] >> 16 & 255, o); fputc(px[i] >> 8 & 255, o); fputc(px[i] & 255, o); } fclose(o);
    printf("kind %d, %d pictures in %.0f ms: %.2f ms each%s\n", k, fr, ms, ms / fr, e ? "" : ", still running"); return e != 0;
}
