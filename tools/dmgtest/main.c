/* Opens disk images without Tandem. usage: dmgtest FILE.dmg [OUTDIR]     dmgtest -fuzz SECONDS SEED FILE... */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "../../kernel/os.h"
#undef NULL
#define NULL 0
FNode fs[MAXF]; void *kmalloc(u32 n) { return n > 900u << 20 ? 0 : malloc(n); } void kfree(void *p) { free(p); } u32 heap_total(void) { return 1u << 30; } u32 heap_used(void) { return 0; }
int slen(const char *s) { return (int)strlen(s); } int scmp(const char *a, const char *b) { return strcmp(a, b); } int sieq(const char *a, const char *b) { return !strcasecmp(a, b); } void scpy(char *d, const char *s, int n) { snprintf(d, (size_t)n, "%.*s", n - 1, s); } int starts(const char *s, const char *p) { return !strncmp(s, p, strlen(p)); }
int fmt(char *b, int n, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, (size_t)n, f, a); va_end(a); return r; } int vfmt(char *b, int n, const char *f, va_list a) { return vsnprintf(b, (size_t)n, f, a); }
int guard(const char *n, void (*f)(void *), void *a) { f(a); return 1; } void memcpy32(void *d, const void *s, size_t n) { memcpy(d, s, n * 4); }
void *emu_alloc(size_t n, int z) { return calloc(n, 1); } void *emu_realloc(void *p, size_t n) { return realloc(p, n); } void emu_free(void *p) { free(p); }
int fs_child(int d, const char *n) { for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == d && !strcmp(fs[i].name, n)) return i; return -1; }
int fs_resolve(const char *p, int c) { return *++p ? fs_child(0, p) : 0; }
int fs_new(int p, const char *n, int dir, const char *data) { int e = fs_child(p, n); if (e > 0) return e; for (int i = 1; i < MAXF; i++) if (!fs[i].used) { fs[i] = (FNode){1, p, dir, 0, 0}; scpy(fs[i].name, n, 64); fs[i].data = dir ? 0 : calloc(1, 1); return i; } return -1; }
void fs_del(int n) { for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) fs_del(i); free(fs[n].data); memset(&fs[n], 0, sizeof fs[n]); }
int linux_have(void);
static unsigned char *rd_(const char *p, u32 *n) { FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(2); } fseek(f, 0, 2); *n = (u32)ftell(f); rewind(f); unsigned char *d = malloc(*n + 1); fread(d, 1, *n, f); fclose(f); return d; }
static void out(int n, const char *to) { mkdir(to, 0755); for (int i = 1; i < MAXF; i++) if (fs[i].used && fs[i].parent == n) { char p[2000]; snprintf(p, sizeof p, "%s/%s", to, fs[i].name); if (fs[i].dir) out(i, p); else { FILE *f = fopen(p, "wb"); if (f) { fwrite(fs[i].data, 1, (size_t)fs[i].len, f); fclose(f); } } } }
int main(int ac, char **av) {
    char e[200]; int f = fs_new(0, "x", 0, ""); if (ac > 4 && !strcmp(av[1], "-fuzz")) {
        time_t end = time(0) + atoi(av[2]); srand((unsigned)atoi(av[3])); int runs = 0, ok = 0;
        while (time(0) < end) { u32 n; unsigned char *d = rd_(av[4 + rand() % (ac - 4)], &n); int h = 1 + rand() % 60; for (int i = 0; i < h; i++) { u32 a = rand() % 4 ? (u32)rand() % n : n > 9000 ? n - 1 - (u32)rand() % 9000 : 0; d[a] = (unsigned char)rand(); } if (rand() % 8 == 0) n = (u32)rand() % n; char *was = fs[f].data; fs[f].data = (char *)d; fs[f].len = (int)n; int r = dmg_open(f, e, sizeof e); ok += r > 0; int v = fs_child(0, "Volumes"); if (v > 0) fs_del(v); free(d); fs[f].data = was; runs++; }
        printf("fuzz: %d damaged images, %d still opened, no memory error\n", runs, ok); return 0;
    }
    u32 n; free(fs[f].data); fs[f].data = (char *)rd_(av[1], &n); fs[f].len = (int)n; clock_t t = clock(); int r = dmg_open(f, e, sizeof e); printf("%s: %s \"%s\" %.0f ms\n", r > 0 ? "opened" : "NOT OPENED", r > 0 ? fs[r].name : "", e, (double)(clock() - t) * 1000 / CLOCKS_PER_SEC); if (r > 0 && ac > 2) out(r, av[2]); return r <= 0;
}
