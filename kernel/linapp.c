/* Tandem OS - looks after the Linux that runs beside Tandem (lin.c): gets the kernel from the drive, gives it processor time, keeps what it wrote. */
#include "lin.h"
#define KEEP 24000
#define MB 256
static char back[KEEP]; static int bn, state; static u32 upat; static char ver[40];        /* state: 0 off, 1 starting, 2 up */
static void (*sink)(void *, const char *, int); static void *sinkctx; static Proc *pr;

/* ---------------------------------------------------------------- unpacking .gz (RFC 1951 and 1952) */
#include "inflate.h"
u8 *gunzip(const u8 *s, u32 n, u32 max, u32 *len) {
    if (n < 20 || s[0] != 31 || s[1] != 139 || s[2] != 8 || s[3] & 0xE2) return 0;
    Inf z = {s, n, 10, 0, 0, 0, 0, 0, 0}; if (s[3] & 4) z.p += 2u + s[10] + (s[11] << 8); for (int k = 8; k <= 16; k *= 2) if (s[3] & k) { while (z.p < n && s[z.p]) z.p++; z.p++; }
    u32 size = s[n - 4] | s[n - 3] << 8 | s[n - 2] << 16 | (u32)s[n - 1] << 24; if (!size || size > max || !(z.o = kmalloc(size))) return 0;
    z.cap = size; if (!infl(&z) || z.on != size) { kfree(z.o); return 0; }
    *len = size; return z.o;
}

/* ---------------------------------------------------------------- */
/* A .jar runs in a Linux of its own: started for it, with OpenJDK and the file on its first disk, and gone when it ends. */
static struct { int on, talk, code, n, mark; char m[24]; void (*done)(void *, int, const char *); void *ctx; } jar;
static void jheard(const char *s, int n) {                                    /* only what comes between "\x1eJAR" and "\x1eEND code" is the program's */
    char o[256]; int k = 0;
    for (; n--; s++) {
        if (jar.mark) { if (*s == '\n') { jar.m[jar.n] = 0; jar.mark = 0; if (starts(jar.m, "JAR")) { jar.talk = 1; state = 2; } else if (starts(jar.m, "END ")) { jar.talk = 0; jar.code = katoi(jar.m + 4); jar.on = 2; } } else if (*s != '\r' && jar.n < 23) jar.m[jar.n++] = *s; continue; }
        if (*s == 0x1E) { jar.mark = 1; jar.n = 0; continue; }
        if (jar.talk) { o[k++] = *s; if (k == 256) { if (sink) sink(sinkctx, o, k); k = 0; } }
    }
    if (k && sink) sink(sinkctx, o, k);
}
static void heard(void *x, const char *s, int n) {
    (void)x; if (jar.on) { jheard(s, n); return; } if (sink) sink(sinkctx, s, n);
    if (n > KEEP / 2) { s += n - KEEP / 2; n = KEEP / 2; }
    if (bn + n > KEEP - 1) { int k = KEEP / 2; memmove(back, back + bn - k, (size_t)k); bn = k; }
    memcpy(back + bn, s, (size_t)n); bn += n; back[bn] = 0;
    if (state == 1) { const char *u = sstr(back, "LINUX-IS-UP "); if (u) { int k = 0; for (u += 12; *u > ' ' && k < 39; u++) ver[k++] = *u; if (*u) { ver[k] = 0; state = 2; klog("linux: %s is up beside Tandem after %u.%u s", ver, (ticks - upat) / 100, (ticks - upat) / 10 % 10); clawd_say("A penguin just moved in!", 5); } } }
}
int linux_have(void) { static int k = -1; if (k < 0) k = drive_file("\\TANDEM\\LINUX\\RVLINUX.GZ", 0, 0) != 0; return k; }
int linux_state(void) { return state; }
const char *linux_ver(void) { return ver; }
const char *linux_start(void) {                                               /* 0, or what is wrong */
    if (jar.on) return "A Java program is using the Linux beside Tandem. Close it first.";
    if (state) return 0;
    if (!linux_have()) return "Linux isn't on this drive. Your Tandem was built without it.";
    u32 zn = 0, rn = 0, il = 0; u8 *z = drive_file("\\TANDEM\\LINUX\\RVLINUX.GZ", &zn, 40u << 20), *r = drive_file("\\TANDEM\\LINUX\\RVINIT.GZ", &rn, 60u << 20), *im = z ? gunzip(z, zn, 90u << 20, &il) : 0; const char *e = 0;
    bn = 0; ver[0] = 0;
    if (!z || !r) e = "Linux couldn't be read from the drive. Is the stick still in?"; else if (!im) e = "The Linux kernel on the drive is damaged.";
    else if (!lin_boot(im, il, r, rn, MB, "console=ttyS0 earlycon=sbi loglevel=6", heard, 0)) e = "There isn't enough free memory for Linux (it takes 256 MB).";
    kfree(z); kfree(r); kfree(im); if (e) return e;
    state = 1; upat = ticks; pr = proc_spawn("linux", "linux.kernel", PERS_LINUX, INIT_KERNEL, 0); if (pr) pr->state = 0; klog("linux: starting beside Tandem"); return 0;
}
static void ended(void) { state = 0; if (jar.on) { int ok = jar.on == 2; void (*d)(void *, int, const char *) = jar.done; void *c = jar.ctx; sink = 0; jar.on = 0; if (d) d(c, jar.code, ok ? 0 : "Java was stopped."); } if (pr) { Proc *p = pr; pr = 0; proc_exit(p->pid); } redraw = 1; }
void linux_stop(void) { if (!state) return; lin_stop(); ended(); klog("linux: switched off"); }
int linux_tick(void) {                                                        /* from the main loop. 1: it has work, don't sleep */
    if (!state) return 0;
    if (pr && !proc_get(pr->pid)) { pr = 0; linux_stop(); return 0; }
    u64 t0 = cycles();
    if (!lin_run(sink ? 9000000 : 5000000)) { if (jar.on) { lin_stop(); ended(); return 0; } static const char bye[] = "\r\n[Linux switched itself off]\r\n"; heard(0, bye, sizeof bye - 1); lin_stop(); ended(); return 0; }
    if (pr) pr->cpu += (u32)((cycles() - t0) >> 8);
    return !lin_idle();
}
int jar_have(void) { static int k = -1; if (k < 0) k = linux_have() && drive_file("\\TANDEM\\LINUX\\JAVA.GZ", 0, 0) != 0; return k; }
int jar_is(int f) { int l = f > 0 && !fs[f].dir ? slen(fs[f].name) : 0; return l > 4 && sieq(fs[f].name + l - 4, ".jar") && fs[f].len > 22 && fs[f].data && !memcmp(fs[f].data, "PK", 2); }
static u8 *cpf(u8 *p, const char *name, u32 mode, const void *d, u32 n) {     /* one file for Linux's first disk (cpio, newc) */
    static u32 ino = 900000; int l = slen(name) + 1; p += fmt((char *)p, 120, "070701%08X%08X%08X%08X%08X%08X%08X%08X%08X%08X%08X%08X%08X", ++ino, mode, 0, 0, 1, 0, n, 0, 0, 0, 0, l, 0);
    memcpy(p, name, (size_t)l); p += l; for (l += 110; l & 3; l++) *p++ = 0; if (n) memcpy(p, d, n); p += n; for (; n & 3; n++) *p++ = 0; return p;
}
#define JMB 512
const char *jar_start(int f, const char *args, int cols, int rows, void (*out)(void *, const char *, int), void *ctx, void (*done)(void *, int, const char *)) {      /* 0, or what is wrong */
    if (!jar_have()) return "Java isn't on this drive. Your Tandem was built without it."; if (state) return jar.on ? "Another Java program is still running. Tandem runs one at a time." : "Linux is running beside Tandem, and Java needs its place. Switch it off with: linux stop";
    if (!jar_is(f)) return "This isn't a Java program.";
    u32 zn = 0, rn = 0, jn = 0, il = 0, jl = 0, extra = 0; int dir = fs[f].parent; for (int i = 1; i < MAXF; i++) if (fs[i].used && !fs[i].dir && fs[i].parent == dir && (i == f || (fs[i].len < 8 << 20 && extra < 32u << 20))) extra += (u32)fs[i].len + 300;      /* the files next to it go along */
    u8 *z = drive_file("\\TANDEM\\LINUX\\RVLINUX.GZ", &zn, 40u << 20), *r = drive_file("\\TANDEM\\LINUX\\RVINIT.GZ", &rn, 60u << 20), *j = drive_file("\\TANDEM\\LINUX\\JAVA.GZ", &jn, 90u << 20), *im = z ? gunzip(z, zn, 90u << 20, &il) : 0; kfree(z); u8 *jv = j ? gunzip(j, jn, 300u << 20, &jl) : 0; kfree(j);
    u32 pad = (512 - rn % 512) % 512; u8 *rd = jv && r ? kmalloc(rn + pad + jl + extra + 4096) : 0; const char *e = 0;
    if (!r || !im) e = "Linux couldn't be read from the drive. Is the stick still in?"; else if (!jv || !rd) e = "There isn't enough free memory for Java (it takes about 700 MB).";
    else {
        memcpy(rd, r, rn); memset(rd + rn, 0, pad); memcpy(rd + rn + pad, jv, jl); kfree(jv); jv = 0; u8 *p = rd + rn + pad + jl; char s[900], q[90]; u32 used = 0; p = cpf(p, "jar", 040755, 0, 0);
        for (int i = 1; i < MAXF; i++) if (fs[i].used && !fs[i].dir && fs[i].parent == dir && fs[i].data && (i == f || (fs[i].len < 8 << 20 && used < 32u << 20))) { used += (u32)fs[i].len + 300; fmt(q, sizeof q, "jar/%s", fs[i].name); p = cpf(p, q, 0100644, fs[i].data, (u32)fs[i].len); }
        fmt(s, sizeof s, "ROWS=%d COLS=%d\n", rows, cols); p = cpf(p, "jar/size", 0100644, s, (u32)slen(s)); int n = fmt(s, sizeof s, "exec java -Xmx256m -XX:TieredStopAtLevel=1 -XX:+UseSerialGC -Xshare:auto -Djava.awt.headless=true -jar '"); for (const char *c = fs[f].name; *c && n < 600; c++) { if (*c == '\'') { s[n++] = '\''; s[n++] = '\\'; s[n++] = '\''; } s[n++] = *c; } s[n++] = '\''; s[n++] = ' ';
        for (const char *c = args ? args : ""; *c && n < 880; c++) { if (*c == '\n' || *c == ';' || *c == '&' || *c == '|' || *c == '`' || *c == '$' || *c == '<' || *c == '>' || *c == '(' || *c == ')') { if (n > 870) break; s[n++] = '\\'; } if (*c != '\n') s[n++] = *c; } s[n++] = '\n';
        p = cpf(p, "jar/run", 0100755, s, (u32)n); p = cpf(p, "TRAILER!!!", 0, 0, 0); memset(&jar, 0, sizeof jar); jar.on = 1; jar.code = -1; jar.done = done; jar.ctx = ctx; sink = out; sinkctx = ctx;
        if (!lin_boot(im, il, rd, (u32)(p - rd), JMB, "console=ttyS0 quiet loglevel=0", heard, 0)) { jar.on = 0; sink = 0; e = "There isn't enough free memory for Java (it takes about 700 MB)."; }
    }
    kfree(r); kfree(im); kfree(jv); kfree(rd); if (e) return e;
    state = 1; upat = ticks; pr = proc_spawn("java", "linux.java", PERS_LINUX, INIT_KERNEL, 0); if (pr) pr->state = 0; klog("java: %s", fs[f].name); return 0;
}
int jar_on(void) { return jar.on; }
void linux_attach(void (*out)(void *, const char *, int), void *ctx) { sink = out; sinkctx = ctx; if (out && bn) out(ctx, back, bn); }
void linux_type(int k) {
    static const struct { int k; const char *s; } m[] = {{K_UP, "\x1b[A"}, {K_DOWN, "\x1b[B"}, {K_RIGHT, "\x1b[C"}, {K_LEFT, "\x1b[D"}};
    for (int i = 0; i < 4; i++) if (m[i].k == k) { for (const char *s = m[i].s; *s; s++) lin_key(*s); return; }
    if (k == 8) lin_key(127); else if ((k & K_CTRL) && (k & 255) >= 'a' && (k & 255) <= 'z') lin_key(k & 31); else if (k == '\n') lin_key('\r'); else if (k == '\t' || k == 27 || (k >= 32 && k < 127)) lin_key(k);
}
