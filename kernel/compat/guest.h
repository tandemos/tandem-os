/* Tandem OS compat - foreign processes. One Guest is a running Linux, Windows or Mac program:
 * its memory, threads, files, terminal and windows, plus the host functions standing in for the
 * operating system it was built for. */
#pragma once
#include "x64.h"

enum { OS_LINUX = 1, OS_WIN, OS_MAC };
enum { ACT_RET, ACT_BLOCK, ACT_JUMP, ACT_RETRY };        /* what to do after a host function */
struct Guest; struct Thr;
typedef u64 (*HFn)(struct Guest *g, struct Thr *t);
typedef u64 (*ContFn)(struct Guest *g, struct Thr *t, u64 ret, u64 *ctx);
typedef struct { const char *name; HFn fn; } Sym;
typedef struct { ContFn fn; u64 rsp, rip, ctx[4], arg[6]; } Cont;
typedef struct Thr {
    Cpu c;
    int id, dead, blocked, insys, act, nct, icode;
    u64 b0, bl_arg;                                      /* when the current wait began (ms), scratch for the waiter */
    u64 teb, start, param, h, errno_at, sigmask, clear_tid, altstack;
    u64 cs[8];                                           /* per-thread C library statics; 4-7 belong to waits */
    Cont ct[24];
} Thr;
enum { FD_NONE, FD_TTY, FD_FILE, FD_DIR, FD_PIPE, FD_EVENT, FD_EPOLL, FD_NULL, FD_ZERO, FD_RANDOM, FD_TIMER, FD_SOCK };
typedef struct { int refs, n, writers, readers; char b[8192]; } Pipe;
#define NEP 32
typedef struct { int kind, node, flags, wr, sk; u32 rto; u64 pos; Pipe *p; u64 ev; struct { int fd; u32 mask, rs, ws; u64 data; } ep[NEP]; } Fd;     /* sk: socket number; rto: receive timeout; rs, ws: last events reported (edge triggers) */
#define GFDS 64
#define GTHR 64
typedef struct { int used, fd, eof, err, npb; u8 pb[512]; } GFile;       /* pb: characters pushed back, last one first */
#define GFILES 24
typedef struct Guest {
    int used, os, exiting, dead, code, cur, nthr, nexttid, gui, started, cwd, noexec;
    Space sp;
    Thr *th[GTHR];
    Fd fd[GFDS];
    GFile file[GFILES];
    u64 file_at;
    char exe[160], name[48], err[200], args[256];
    char in[2048];
    int ih, it, ieof, raw, noecho, cols, rows;
    void (*out)(void *ctx, const char *s, int n);
    void *outctx;
    HFn fn[THUNK_MAX];
    const char *fnname[THUNK_MAX];
    int nfn;
    u64 brk0, brk, mmap_at, img, imgend, entry;
    u64 hfree[32], hcur, hend;                           /* malloc: size-class lists and the bump arena */
    u64 envp, argv, atexit_[32];
    int argc, natexit;
    u64 t0;                                              /* ms at start */
    u32 rseed;
    void *objc;
    void *vk;                                            /* Vulkan (vulkan.c) */
    void *gl;                                            /* OpenGL contexts (glapi.c) */
    void *os_data, *ui;                                  /* per-OS state (win.c / mac.c), windows (gui.c) */
    void (*os_free)(struct Guest *);
    int (*fault)(struct Guest *, struct Thr *);          /* deliver a crash to the program's own handler; 1 if taken */
    void (*tick)(struct Guest *);                        /* keep shared clocks fresh */
    void *names;
    u32 syscalls;
    u64 netbuf;                                          /* static results of inet_ntoa and friends */
    int trace, app;                                      /* app: dock entry it was started from, or -1 */
} Guest;

/* guest.c */
u64 plat_ns(void);                                       /* monotonic nanoseconds, from the platform layer */
u64 g_ms(void);
u64 g_epoch(void);                                       /* seconds since 1970 */
Guest *g_new(const char *name, int cwd);
void g_free_all(Guest *g);
int g_load(Guest *g, const char *path, const u8 *d, u32 n, const char *args);   /* 0 ok, else g->err says why */
int g_kind(const u8 *d, u32 n);                          /* OS_x, 0 = not a program, -1 = program we cannot run */
const char *g_kindname(const u8 *d, u32 n);
int g_run(Guest *g, u32 us);                             /* run for about this long; 1 if it still has work to do now */
void g_input(Guest *g, int k);
int g_split(const char *s, char av[][160], int max);      /* command line -> words, with quotes */
void g_exit(Guest *g, int code);
void g_die(Guest *g, const char *f, ...);
void g_out(Guest *g, const char *s, int n);
Thr *g_thread(Guest *g, u64 rip, u64 rsp);
u64 g_thunk(Guest *g, const char *name, HFn fn);         /* guest address that calls fn */
HFn g_sym(const Sym *t, const char *name);
u64 g_call(Guest *g, Thr *t, u64 fn, const u64 *args, int n, ContFn k, const u64 *ctx);   /* call guest code, continue in k */
u64 g_again(Guest *g, Thr *t, u64 r, u64 *ctx);           /* continuation: run the host function again */
u64 g_call_sync(Guest *g, Thr *t, u64 fn, const u64 *args, int n);                        /* only for callbacks that never block */
u64 g_missing(Guest *g, Thr *t);
const char *g_name(Guest *g, const char *s);              /* a copy that lives as long as the program */
int g_bind(Guest *g, Thr *t, u64 key, u64 ms);          /* wait for g_wakekey: 0 waiting, 1 woken, 2 timed out */
int g_wakekey(Guest *g, u64 key, int n);
u64 block(Thr *t);
int waited(Thr *t, u64 ms);                              /* starts a wait on first call; 1 once ms have passed */
/* arguments, in either calling convention */
u64 ga(Guest *g, Thr *t, int i);
double gd(Guest *g, Thr *t, int i, int fpi);
void gretd(Thr *t, double v);
void gretf(Thr *t, float v);
/* memory helpers */
void g_s(Guest *g, Thr *t, u64 a, char *b, int n);       /* C string */
void g_ws(Guest *g, Thr *t, u64 a, char *b, int n);      /* UTF-16 string -> latin-1-ish */
u64 g_len(Thr *t, u64 a);
u64 g_wlen(Thr *t, u64 a);
void g_puts(Thr *t, u64 a, const char *s);
void g_putw(Thr *t, u64 a, const char *s, int max);
u64 g_dup(Guest *g, Thr *t, const char *s);              /* string on the guest heap */
u64 g_alloc(Guest *g, u64 n);
void g_mfree(Guest *g, u64 a);
u64 g_msize(Guest *g, u64 a);
u64 g_realloc(Guest *g, u64 a, u64 n);
/* files: results are bytes or -errno (Linux numbering) */
int g_path(Guest *g, const char *p, char *out, int n);   /* maps Windows paths; returns fs node or -1 */
int g_open(Guest *g, const char *p, int flags);          /* Linux O_ flags */
i64 g_read(Guest *g, Thr *t, int fd, u64 buf, u64 n);
i64 g_write(Guest *g, Thr *t, int fd, u64 buf, u64 n);
i64 g_seek(Guest *g, int fd, i64 off, int wh);
int g_close(Guest *g, int fd);
int g_newfd(Guest *g, int kind);
void g_closeall(Guest *g);
int g_ready(Guest *g, int fd, int wr);
int g_tty_ready(Guest *g);
int g_mk(Guest *g, const char *p, int dir);
void fs_write(int n, u64 off, const void *d, u32 len);
void fs_trunc(int n, u32 len);
void g_random(Thr *t, u64 a, u64 n);                     /* secure random bytes */
void g_dupref(Fd *f);                                    /* another descriptor now shares this one's pipe or socket */
/* gsock.c: sockets. Results are values or -errno (Linux numbering); they may block the thread. */
int g_macerr(int linux_errno);
i64 gs_socket(Guest *g, int dom, int type, int proto, int nonblock);
i64 gs_connect(Guest *g, Thr *t, int fd, u64 addr, u64 len);
i64 gs_accept(Guest *g, Thr *t, int fd, u64 addr, u64 lenp, int nonblock);
i64 gs_read(Guest *g, Thr *t, int fd, u64 buf, u64 n);
i64 gs_write(Guest *g, Thr *t, int fd, u64 buf, u64 n);
i64 gs_send(Guest *g, Thr *t, int fd, u64 buf, u64 n, int flags, u64 addr, u64 len);
i64 gs_recv(Guest *g, Thr *t, int fd, u64 buf, u64 n, int flags, u64 addr, u64 lenp);
i64 gs_msg(Guest *g, Thr *t, int fd, u64 msg, int flags, int send);
i64 gs_bind(Guest *g, int fd, u64 addr, u64 len);
i64 gs_listen(Guest *g, int fd, int backlog);
i64 gs_shutdown(Guest *g, int fd, int how);
i64 gs_name(Guest *g, int fd, u64 addr, u64 lenp, int peer);
i64 gs_setopt(Guest *g, int fd, int level, int opt, u64 p, u64 n);
i64 gs_getopt(Guest *g, int fd, int level, int opt, u64 p, u64 lenp);
int gs_eof(Guest *g, int fd);
int gs_err(Guest *g, int fd);
int gs_edge(Guest *g, int fd, int wr, u32 *last);        /* something new since last time? */
extern const Sym gl_syms[], gl2_syms[], wgl_syms[];                  /* glapi.c: OpenGL and GLU; the Windows side of it */
void glapi_free(Guest *g);
extern const Sym vk_syms[];                              /* vulkan.c */
void vk_free(Guest *g);
extern const Sym sock_syms[], msock_syms[], wsock_syms[];
#define RET(v) return (u64)(v)
#define A(i) ga(g, t, i)
#define LD(a, z) x64_ld(&t->c, a, z)
#define STO(a, v, z) x64_st(&t->c, a, v, z)

/* libc.c: one C library with both calling conventions, used as msvcrt/ucrt and as libSystem */
extern const Sym libc_syms[];
typedef struct { Guest *g; Thr *t; int mode; u64 gp, fp; int gi, fi; } Va;
Va va_args(Guest *g, Thr *t, int fixed, int fixedfp);
Va va_ptr(Guest *g, Thr *t, u64 p);
void g_fmt(Va *v, u64 f, int wide, Sb *o);
int g_dtoa(double v, int conv, int prec, char *out, int alt);
u64 g_fileptr(Guest *g, int i);
void libc_init(Guest *g);
u64 libc_errno(Guest *g, Thr *t);
u64 g_runexit(Guest *g, Thr *t, int code);

/* linux.c, win.c, mac.c */
int linux_load(Guest *g, const u8 *d, u32 n);
u64 linux_syscall(Guest *g, Thr *t);
int win_load(Guest *g, const u8 *d, u32 n);
int mac_load(Guest *g, const u8 *d, u32 n);
u64 mac_syscall(Guest *g, Thr *t);
u64 mac_objc(Guest *g, const char *sym);                 /* cocoa.c: address for an AppKit/objc symbol, or 0 */
void mac_objc_image(Guest *g, const u8 *d, u32 n);
void mac_desc(Guest *g, Thr *t, u64 id, Sb *o);           /* what %@ prints */
void mac_objc_free(Guest *g);

/* gui.c: windows for foreign programs. Coordinates are client pixels. */
typedef struct { int type, x, y, k; } GEv;               /* 1 key 2 down 3 up 4 move 5 close 6 resize(x,y) */
int gw_open(Guest *g, const char *title, int w, int h);  /* returns a window number, or 0 */
void gw_close(Guest *g, int w);
void gw_title(Guest *g, int w, const char *t);
u32 *gw_canvas(Guest *g, int w, int *cw, int *ch);
void gw_dirty(Guest *g, int w);
void gw_present(Guest *g, int w);
void gw_mark(Guest *g, int w);                            /* drawn into; shown at the next gw_flush */
void gw_flush(Guest *g);
int gw_event(Guest *g, int w, GEv *e);                   /* 1 if there was one */
int gw_count(Guest *g);
int gw_msgbox(Guest *g, Thr *t, const char *title, const char *msg, const char *const *btn, int nb);   /* -1 while open, else button */
void gw_freeall(Guest *g);
int gw_first(Guest *g);                                  /* desktop window id of its first window, or 0 */
int gw_key(int k);                                       /* key held right now? */
void gui_register(void);
void gui_release(void);
void gui_hover(void);
