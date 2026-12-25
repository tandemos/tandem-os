/* Runs Tandem's Linux machine (kernel/lin.c) as a Mac command, to test it: tools/lintest.sh Image.gz initrd.gz "commands to type" [seconds] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
typedef unsigned char u8; typedef unsigned int u32; typedef unsigned long long u64;
int lin_boot(const u8 *, u32, const u8 *, u32, u32, const char *, void (*)(void *, const char *, int), void *), lin_run(u64), lin_idle(void); void lin_key(int); u64 lin_count(void);
void *kmalloc(u32 n) { return malloc(n); } void kfree(void *p) { free(p); } int slen(const char *s) { return (int)strlen(s); } int scmp(const char *a, const char *b) { return strcmp(a, b); } u64 plat_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); } void rand_bytes(void *b, u32 n) { arc4random_buf(b, n); }
static char log_[1 << 20]; static int ln; static int prompt(void) { char *e = log_ + ln; if (ln > 4 && !memcmp(e - 4, "\x1b[6n", 4)) e -= 4; return e - log_ > 2 && e[-1] == ' ' && e[-2] == '#'; }
static void out(void *c, const char *s, int n) { fwrite(s, 1, n, stdout); fflush(stdout); if (ln + n < (int)sizeof log_ - 1) { memcpy(log_ + ln, s, n); ln += n; log_[ln] = 0; } }
static u8 *gz(const char *f, u32 *n, int plain) { FILE *q = fopen(f, "rb"); if (!q) exit(2); if (plain) { fseek(q, 0, 2); *n = (u32)ftell(q); rewind(q); u8 *b = malloc(*n); fread(b, 1, *n, q); fclose(q); return b; } fclose(q); gzFile g = gzopen(f, "rb"); u8 *b = malloc(64 << 20); *n = (u32)gzread(g, b, 64 << 20); gzclose(g); return b; }
int main(int ac, char **av) {
    u32 il, rl; u8 *im = gz(av[1], &il, 0), *rd = gz(av[2], &rl, 1); double lim = ac > 4 ? atof(av[4]) : 40; const char *cmd = ac > 3 ? av[3] : ""; int up = 0, at = 0;
    if (!lin_boot(im, il, rd, rl, getenv("LTMB") ? (u32)atoi(getenv("LTMB")) : 256, "console=ttyS0 earlycon=sbi loglevel=6", out, 0)) { printf("no\n"); return 1; }
    u64 t0 = plat_ns(), tu = 0, iu = 0; double t;
    while ((t = (plat_ns() - t0) / 1e9) < lim) {
        if (!lin_run(5000000)) { printf("\n[off]\n"); break; }
        if (lin_idle()) { struct timespec s = {0, 2000000}; nanosleep(&s, 0); }
        if (!up && strstr(log_, "LINUX-IS-UP")) { up = 1; tu = plat_ns() - t0; iu = lin_count(); }
        if (up && cmd[at] && prompt()) { ln = 1; log_[0] = 0; while (cmd[at]) { char k = cmd[at++]; lin_key(k == ';' ? '\n' : k); if (k == ';') break; } }
        if (up && !cmd[at] && prompt()) break;
    }
    printf("\n[%s after %.1f s and %llu million instructions, %.0f a microsecond]\n", up ? "up" : "NOT UP", tu / 1e9, (up ? iu : lin_count()) / 1000000, (double)lin_count() / ((plat_ns() - t0) / 1e3)); return !up;
}
