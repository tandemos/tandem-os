/* Tandem OS - shared kernel declarations */
#pragma once
#include <stdarg.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef signed char i8;
typedef __SIZE_TYPE__ size_t;
typedef __UINTPTR_TYPE__ uptr;
#define NULL ((void *)0)
#ifndef TANDEM_VERSION
#error build.sh sets TANDEM_VERSION from the VERSION file
#endif

/* ---- platform layer: hw.c (bare-metal i686 PC) or plat_efi.c (UEFI x86_64 / ARM64) ---- */
u64 cycles(void);                         /* free-running counter, used for CPU accounting */
void plat_idle(void);                     /* wait for the next timer tick or input */
void plat_present_span(const u32 *row, int y, int x0, int x1);   /* push one changed row span */
void plat_present_end(void);
const char *plat_name(void);
#if defined(__aarch64__)
#define TANDEM_ARCH "arm64"
#elif defined(__x86_64__)
#define TANDEM_ARCH "x86_64"
#else
#define TANDEM_ARCH "i686"
#endif
extern const u8 *font8x16p;
#define FONT font8x16p

#if defined(__i386__)
static inline void outb(u16 p, u8 v) { __asm__ volatile("outb %0,%1" ::"a"(v), "Nd"(p)); }
static inline u8 inb(u16 p) { u8 v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void outw(u16 p, u16 v) { __asm__ volatile("outw %0,%1" ::"a"(v), "Nd"(p)); }
static inline void io_wait(void) { outb(0x80, 0); }
static inline u64 rdtsc(void) { u32 lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((u64)hi << 32) | lo; }
typedef struct {
    u32 magic, fb;
    u16 w, h, pitch;
    u8 bpp, drive;
    u32 e820n, ksize;
} __attribute__((packed)) BootInfo;
#define BOOTINFO ((BootInfo *)0x500)
#endif

/* ---- lib.c ---- */
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
void memset32(u32 *d, u32 v, size_t n);
void memcpy32(void *d, const void *s, size_t n);
int slen(const char *s);
int scmp(const char *a, const char *b);
int sncmp(const char *a, const char *b, int n);
int sieq(const char *a, const char *b);
void scpy(char *d, const char *s, int n);
int starts(const char *s, const char *p);
const char *sstr(const char *h, const char *n);
const char *sistr(const char *h, const char *n);
int katoi(const char *s);
int lower(int c);
int vfmt(char *b, int n, const char *f, va_list ap);
int fmt(char *b, int n, const char *f, ...);
void heap_init(uptr start, uptr end);
void *kmalloc(u32 n);
void kfree(void *p);
u32 heap_used(void);
u32 heap_total(void);
u32 rnd(void);
typedef struct { char *b; int n, cap; } Sb;
void sb_addn(Sb *s, const char *t, int n);
void sb_add(Sb *s, const char *t);
void sb_fmt(Sb *s, const char *f, ...);
void sb_json(Sb *s, const char *t);

/* ---- hw.c ---- */
extern volatile u32 ticks;
extern char cpu_vendor[13], cpu_brand[49];
extern u32 mem_total, mem_top;
void hw_init(void);
int kb_get(void);
int ms_get(int *dx, int *dy, int *b);
void ser_putc(char c);
void ser_puts(const char *s);
int ser_getc(void);
void klog(const char *f, ...);
void rtc_time(int *h, int *m, int *s);
void rtc_date(int *y, int *mo, int *d);
int clock_state(void);                                   /* 0 the computer's clock is fine, 1 wrong but we have internet time, 2 wrong and only a guess */
void clock_set(u64 epoch);                               /* seconds since 1970, from a time server; used only while the computer's clock is wrong */
extern u32 clock_rev;                                    /* changes when the time was corrected */
int weekday(int y, int m, int d);
void tandem_main(void);
void sleep_ticks(u32 n);
void reboot(void);
#ifdef TANDEM_CHAOS
extern int chaos_left; int chaos_wipe(void); void chaos_tick(void);
#endif
void poweroff(void);
#define K_UP 0x101
#define K_DOWN 0x102
#define K_LEFT 0x103
#define K_RIGHT 0x104
#define K_SUPER 0x110
#define K_DEL 0x111
#define K_F1 0x120                             /* to K_F1 + 11 */
#define K_CTRL 0x200

/* ---- gfx.c ---- */
extern int W, H;
extern u32 *bb, *wallbuf;
void gfx_init(int w, int h);
void flip(void);
void clip(int x, int y, int w, int h);
void unclip(void);
void clip_save(int *c);
void clip_load(const int *c);
u32 mix(u32 a, u32 b, int t);
typedef struct { char name[24]; int dark, acc, done;  int ptr, power; } Profile;      /* acc: 0 the style's colour, 1-8 accents[] */
extern Profile me; extern const u32 accents[8]; const char *accent_name(int i);
void me_save(void); void me_load(void);
extern int setup_on, quick_on;                        /* the first start; the panel behind the top right corner (setup.c) */
void setup_start(void); void setup_end(int done); void setup_draw(void); void setup_tick(void); void setup_click(int x, int y); void setup_key(int k);
void quick_draw(void); int quick_click(void);
int root_has(void); void root_set(const char *pw);
int wifi_ready(void); void wifi_joined(void); int wifi_built(void);
extern int prop, night;                               /* text() in the interface font; draw light surfaces dark */
void hero(int x, int y, const char *s, u32 c);         /* headlines: 54 and 22 pixels */
int herow(const char *s);
void head(int x, int y, const char *s, u32 c);
int headw(const char *s);
int textbw(const char *s);
void glass(int x, int y, int w, int h, int r, u32 tint, int a);     /* frosted: the blurred wallpaper with a tint */
void px(int x, int y, u32 c);
void pxa(int x, int y, u32 c, int a);
u32 getpx(int x, int y);
void hline(int x, int y, int w, u32 c);
void rect(int x, int y, int w, int h, u32 c);
void recta(int x, int y, int w, int h, u32 c, int a);
void frame(int x, int y, int w, int h, u32 c);
void rrect(int x, int y, int w, int h, int r, u32 c);
void shadow(int x, int y, int w, int h, int r, int strength);
void rrecta(int x, int y, int w, int h, int r, u32 c, int a);
int rinset(int r, int j);
void circ(int cx, int cy, int r, u32 c, int a);
void ring(int cx, int cy, int r, int t, u32 c);
void line(int x0, int y0, int x1, int y1, u32 c);
void grad(int x, int y, int w, int h, u32 a, u32 b);
void text(int x, int y, const char *s, u32 c);
void textb(int x, int y, const char *s, u32 c);
void texts(int x, int y, const char *s, u32 c, int sc);
void textn(int x, int y, const char *s, int n, u32 c);
void textc(int cx, int y, const char *s, u32 c);
int textw(const char *s);
int isin(int a);
int isqrt(int v);
typedef struct { u32 *bb; int W, H, c[4]; } GfxTarget;
void gfx_target(GfxTarget *save, u32 *buf, int w, int h);
void gfx_target_restore(const GfxTarget *save);
void gfx_screen(void);                  /* back to the real screen, whatever was being drawn */
void wall_render(int n);
void wall_blit(void);

/* ---- proc.c ---- */
enum { PERS_TK = 0, PERS_MACH = 1, PERS_KERNEL = 2, PERS_LINUX = 3, PERS_TEMPLE = 4 };
enum { INIT_TINIT = 0, INIT_LAUNCHD = 1, INIT_KERNEL = 2 };
typedef struct Proc {
    int used, pid, nspid, pers, init, state, job, win, port;
    char name[32], label[64];
    u32 cpu, cpu_prev, pct, start;
    void (*tick)(struct Proc *);
} Proc;
#define MAXP 48
extern Proc procs[MAXP];
typedef struct {
    int used, init, keep, keep0, solo, pid;
    u32 respawn, restarts;
    char label[64], exec[64], desc[80], file[96];
} Job;
#define MAXJ 24
extern Job jobs[MAXJ];
extern int boot_mode; /* 0 dual, 1 TK only, 2 Mach/XNU only */
int has_pers(int p);
const char *pers_name(int p);
const char *init_name(int i);
Proc *proc_spawn(const char *name, const char *label, int pers, int init, void (*tick)(Proc *));
void proc_exit(int pid);
Proc *proc_get(int pid);
Proc *proc_named(const char *name);
int proc_count(void);
int job_find(const char *label, int init);
int job_start(int j);
int job_stop(int j, int disable);
void init_boot(void (*log)(const char *));
void sched_run(void);
void proc_charge(const char *port, u32 cycles);

typedef struct { int id; char *ool; int len, reply; } Msg;
typedef struct { int used, owner, h, t, n; u32 sent; char name[48]; Msg q[16]; } Port;
#define MAXPORT 32
extern Port ports[MAXPORT];
int port_alloc(int owner, const char *name);
int port_lookup(const char *name);
int msg_send(int port, int id, char *ool, int len, int reply);
int msg_recv(int port, Msg *m);
void port_free_owner(int pid);

typedef struct { int used, parent, dir, len, cap; char name[64]; char *data; } FNode;   /* cap: 0 when data is exactly len + 1 */
#if defined(__i386__)
#define MAXF 512
#else
#define MAXF 4096
#endif
extern FNode fs[MAXF];
void fs_init(void);
int fs_resolve(const char *path, int cwd);
int fs_child(int dir, const char *name);
int fs_new(int parent, const char *name, int dir, const char *data);
void fs_set(int n, const char *data, int len);
void fs_path(int n, char *out, int max);
void fs_del(int n);

/* ---- ui.c ---- */
typedef struct { short x, y, w, h, id; } Hit;
typedef struct Win {
    u32 born;                    /* when it opened */
    int used, id, app, x, y, w, h, min, max, sx, sy, sw, sh, pid;
    int ws, tiled, fx, fy, fw, fh;      /* which workspace; tiled: where it was before a tiling desktop took over */
    int own;                /* dock entry + 1 when that isn't .app (a program's window), or 0 */
    char title[48];
    void *st;
    Hit hit[64];
    int nhit;
} Win;
typedef struct App {
    const char *key, *name;
    u32 color;
    int w, h;
    void (*open)(Win *, const char *arg);
    void (*draw)(Win *, int ox, int oy, int cw, int ch);
    void (*click)(Win *, int x, int y);
    void (*drag)(Win *, int x, int y);
    void (*onkey)(Win *, int k);
    void (*close)(Win *);
    int ext;                /* 0 for built-ins, n for installed .tap app number n-1 */
    const u32 *icon;        /* 48x48 icon (0x00RRGGBB, 0xFF00FF = transparent) or 0 */
    int prog;               /* file number of the Linux, Windows or Mac program this entry starts, or 0 */
} App;
#define MAXAPPS 48
#define APP_FOREIGN (MAXAPPS - 1)       /* windows of Linux, Windows and Mac programs (compat/gui.c) */
extern App apps[MAXAPPS];
extern int napps;
#define MAXW 16
extern Win wins[MAXW];
extern int style, wallp, app_runtime, launcher_open, clawd_on, redraw, mx, my;
extern const char *style_names[]; int style_count(void); void style_card(int i, int x, int y, int w, int h); int pal_count(void); const char *pal_get(int i, u32 *bg, u32 *ink, u32 *acc); extern int wspace; void ws_go(int n);
extern int palon; extern u32 palbg, palink; int lum(u32 c); int wall_count(void); const char *wall_name(int i); void wall_colours(int i, u32 *a, u32 *b);
#define DUSK (me.dark || palon)               /* light areas are drawn in other colours */
int top_h(void);
int bot_h(void);
u32 accent(void);
Win *win_open(int app, const char *arg);
void win_close(Win *w);
void win_close_id(int id);
Win *win_get(int id);
Win *win_focused(void);
void win_focus(Win *w);
int app_find(const char *key);
void addhit(Win *w, int x, int y, int ww, int hh, int id);
int hitat(Win *w, int x, int y);
void button(Win *w, int ox, int oy, int x, int y, int bw, const char *label, int id, int on);
void draw_icon(int a, int x, int y, int sz);
void draw_logo(int x, int y, int sz, u32 c1, u32 c2);
void draw_clawd(int x, int y, int sc, int legs, int blink, int sad);
void ui_init(void);
void ui_frame(void);
void ui_key(int k);
void ui_move(int x, int y);
void ui_button(int down);
void set_style(int s);
void set_wall(int n);
void launcher_set(int open);
void toast(const char *t, const char *b);
void clawd_say(const char *s, int secs);
void clawd_tick(Proc *p);
void clawd_pet(void);
void clawd_agent_ping(void);
void clawd_scare(const char *s);
extern int clawd_dejavu;                    /* the bootloader brought Tandem back: he was there, in the dark */
void clawd_watching(void);                  /* he is looking at a game: no tips */
const char *clawd_mood(void);
int clawd_x(void);
int clawd_y(void);
void boot_menu(void);
void boot_log(const char *s);
void panic_screen(const char *what, const char *detail);   /* doesn't return */
void panic_plain(void);
extern int panicking;
int boot_step(const char *name, void (*fn)(void));              /* a startup step; 0 if the firmware crashed in it and it was given up */
int guard(const char *name, void (*fn)(void *), void *arg);
void step_report(void);
int step_skips(void);
const char *step_skip(int i);

/* ---- apphost.c (UEFI builds): Tandem apps (.tap = manifest + WebAssembly + assets) ---- */
int tapp_add(const u8 *d, u32 n, const char *from, char *why, int wn);
int tapp_remove(const char *id, char *why, int wn);
void guard_hash(const u8 *d, u32 n, char *hex);       /* SHA-256, 64 letters and a zero */
void poj_boot(void);                                  /* installs what is in /Packages */
int root_may(int node);                               /* may the person at the keyboard change this file or folder now? */
void gpu_describe(Sb *o);
/* TandemVR (vr.c), Clawdcraft (craft.c) */
int vr_on(void); void vr_draw(void); void vr_key(int k); void vr_click(int down); int vr_tick(void); void vr_register(void); int craft_gaming(void); void craft_register(void);
/* DOS (dos.c) */
int dos_is(int n); int dos_gaming(void); void dos_open(int f, const char *args); void dos_register(void); void dos_cmd(int ac, char **av, const char *rest, int cwd, void (*out)(const char *));
/* TempleOS (temple.c) */
int temple_have(void); int temple_on(void); const char *temple_start(void); void temple_stop(void); int temple_tick(void); const char *temple_ask(const char *code, Sb *o); void temple_register(void); void temple_cmd(int ac, char **av, const char *rest, void (*out)(const char *));
/* Linux beside Tandem (linapp.c) */
int linux_have(void); int linux_state(void); const char *linux_ver(void); const char *linux_start(void); void linux_stop(void); int linux_tick(void);
void linux_attach(void (*out)(void *, const char *, int), void *ctx); void linux_type(int k); void linux_register(void);
int ed25519_ok(const u8 *pk, const u8 *sig, const u8 *m, u32 n);
extern int agent_full;
/* ---- power.c */
extern int power_now; void power_tick(void); void power_core(void); int power_doze(void); void power_describe(char *b, int n); void power_cmd(int ac, char **av, void (*out)(const char *)); void ptr_pace(int *dx, int *dy, int mouse);
u32 ui_quiet(void); void plat_watchdog(int seconds);       /* the firmware restarts the computer when Tandem hangs that long; 0: off */
int person_since(u32 t);       /* did a person (not an agent) use the keyboard or pointer in the last t ticks? */ int app_gaming(void); void plat_rate(int ms); int plat_guard(const char *what, void (*fn)(void *));       /* 0: it crashed, and was given up */ void ptr_describe(Sb *o);
void anet_person(void); int anet_esc(void); int anet_full(char *who, int n); void anet_reopen(void); int anet_shut(void); int anet_trusted(void); void anet_forget(void);      /* agents that have taken over: agentnet.c */
u8 *drive_file(const char *path, u32 *len, u32 max);  /* a file from the drive Tandem started from; max 0: only whether it is there */
int cores(void); void cores_init(void); void spread(int n, void (*fn)(void *, int), void *arg);      /* the other processor cores (efi/cores.c) */
void cpu_cmd(void (*out)(const char *));
void theme_load(void); int theme_set(const char *k, const char *v); const char *theme_get(const char *k); void theme_cmd(int ac, char **av, void (*out)(const char *)); void theme_reset(void);
void fps_cmd(void (*out)(const char *));                /* the fps command */
void tapp_cmd(int file, void (*out)(const char *));      /* the install command */
int tapp_install(const u8 *pkg, u32 len, const char *origin);
/* ---- compat/run.c: Linux, Windows and Mac programs (UEFI builds; stubs in hw.c) ---- */
int prog_kind(int node);                /* 1..3 a program Tandem can run, 0 not a program, -1 a program it can't run */
const char *prog_kindname(int node);
int prog_isgui(int node);
int prog_find(const char *name, int cwd);
int prog_start(int node, const char *args, int cwd, void (*out)(void *, const char *, int), void *ctx, void (*done)(void *, int code, const char *err), int app);   /* id, or 0: see prog_error */
const char *prog_error(void);
void prog_input(int id, int k);
int prog_alive(int id);
void prog_size(int id, int cols, int rows);
void prog_kill(int id);
int prog_busy(void);
void prog_quiet(int id);                /* don't echo its input */
Win *prog_open(int node, int app);
void prog_capture(int node, const char *args, int cwd, Sb *o);
void prog_dock(const char *text);
void gui_register(void);
void gui_release(void);
void gui_hover(void);
int gui_askclose(Win *w);
void plat_poll(void);                   /* like plat_idle, without waiting */
/* ---- net.c, netcmd.c, web.c (UEFI builds; stubs in hw.c). More in net.h ---- */
void net_poll(void);
void net_pump(void);                    /* take waiting packets off the card; called while drawing */
int net_online(char *ip);               /* 1 online, 0 not yet, -1 no card or cable; ip: 16 bytes */
void net_describe(Sb *o);
void net_stat(Sb *o);
int net_config(const char *args, char *err, int n);   /* "dhcp" or "address/bits router dns" */
int netcmd(int kind, const char *name, int count, void (*out)(void *, const char *, int), void *ctx, void (*done)(void *, int, const char *));   /* 1 ping, 2 nslookup */
int netcmd_alive(int id);
void netcmd_stop(int id, int quiet);
void netcmd_tick(void);
void web_register(void);
/* ---- agentnet.c: agents over the network (stubs in hw.c) ---- */
void anet_tick(void);
int anet_state(char *url, int n);       /* 1 broadcasting (url filled in), 3 same but inside a private virtual network, 2 waiting for a network, 0 switched off, -1 no network card */
void anet_set(int on);
int anet_peer(int i, char *b, int n);   /* 1 and a description if slot i (0-7) is an allowed agent */
void anet_drop(int i);
void anet_draw(void);                   /* the "let this agent in?" question */
int anet_click(int x, int y, int real); /* 1 if the click was for it */
void web_text(Win *w, Sb *o);
/* ---- emu/emu.c: the Arcade; files.c: what opens what (stubs in hw.c) ---- */
void eilik_register(void); void eilik_text(Sb *o); int usbser_find(u32 want); int usbser_open(u32 want); void usbser_close(void); int usbser_write(const u8 *d, int n); int usbser_read(u8 *d, int max);      /* eilik.c, efi/usbser.c */
void fox_register(void); int fox_running(void); int fox_gaming(void); void emu_register(void); int emu_gaming(void); int emu_can(int node); int ui_held(void);
int file_open(int node);                /* opens it with whatever fits. 0: nothing special does */
int dmg_open(int node, char *err, int n); int dmg_is(const char *name, const u8 *d, u32 n);
const char *jar_start(int f, const char *args, int cols, int rows, void (*out)(void *, const char *, int), void *ctx, void (*done)(void *, int, const char *)); int jar_have(void); int jar_is(int node); int jar_on(void);
int cp437(int unicode);
/* ---- efi/disk.c: installing, and keeping files on an installed disk (stubs in hw.c) ---- */
void disk_load(void);                   /* at startup: bring back the saved files */
void disk_settings(void);               /* ... and the desktop's settings */
void disk_tick(void);
int disk_sync(void);                    /* save now; 0 if files aren't kept */
int disk_busy(void);                    /* installing: don't turn off */
int disk_live(void);                    /* 1 when started from a stick or disc, so files are not kept */
void disk_describe(Sb *o); void disk_util(Sb *o, int df);
/* sound: snd.c makes it, efi/hda.c gets it out */
enum { SND_START, SND_NOTIFY, SND_ERROR, SND_CLAWD, SND_SCARE, SND_YAWN, SND_CLICK, SND_OFF };
int snd_on(void); const char *snd_what(void); void snd_stop(void), snd_tick(void), snd_mix(short *o, int n), snd_note(int wave, int hz10, int ms, int vol, int after), snd_play(int s), snd_beat(void), snd_tune(const char *t), snd_push(const short *s, int n), snd_flush(void), snd_speaker(u32 hz), snd_cmd(Sb *o, int ac, char **av, const char *rest); int snd_room(void), snd_waiting(void), snd_volume(int v), snd_mute(int m), snd_tuning(void);
int boot_state(void); int boot_first(int on); void boot_list(Sb *o);      /* the firmware's list of systems (efi/disk.c) */
int disk_canupdate(void);
void disk_update(char *iso, u32 len);
int disk_updating(char *why, int n);
enum { UP_LOOK, UP_SAME, UP_CHANGED, UP_NEW };
typedef struct { char what[40], path[100]; u32 was, now; u64 at; u8 st; } UpF;                /* one file of the new version */
extern UpF upf[]; extern int upf_n, upf_kept, upf_lost; u64 disk_at(void); int disk_looking(int *of);
void serve_boot(void); void serve_tick(void); void serve_cmd(int ac, char **av, int agent, void (*out)(const char *)); int serve_screen(void); int serve_busy(void); void serve_wake(void); void serve_draw(void);      /* serve.c */
void plat_oem(void (*fn)(const char *)); int plat_site(const char *folder);
int upd_screen(void); void upd_draw(void); void upd_key(int k); void upd_name(char *b, int n);
/* ---- update.c: new versions from GitHub (stubs in hw.c) ---- */
extern int upd_auto;                    /* look for them without being asked */
void upd_tick(void);
void upd_check(void);
void upd_press(void);
const char *upd_label(void);
int upd_ready(void);
void upd_describe(char *b, int n);
/* ---- efi/probe.c (stubs in hw.c) ---- */
void hw_report(Sb *o);
int battery(int *st);                        /* percent or -1; st: 0 on battery, 1 plugged in, 2 charging */
void bat_tick(void);
void bat_osd(void);                          /* the charging picture */
void bat_report(Sb *o);
void hw_wifi(Sb *o);
/* ---- guard.c: Tandem Guard ---- */
int guard_look(const u8 *d, u32 n, char *why, int wn);   /* 0 nothing found, 1 suspicious, 2 known malware */
int guard_start(int n, char *why, int wn);               /* may this program start? */
int guard_app(const u8 *d, u32 n, const char *name);
int guard_deny(const char *prog, int n);                 /* 1: programs may not change this file or folder */
int guard_locked(int n);
int guard_new(const char *prog, int parent, const char *name);
void guard_cmd(int ac, char **av, int agent, void (*out)(const char *));
void guard_register(void);
void guard_icon(int x, int y, int s, u32 c);

/* ---- touchbar.c ---- */
#define TBW 1004
#define TBH 30
void tb_register(void);
void tb_draw(int ox, int oy);
void tb_press(int x);
void tb_osd(void);
int tb_look(int keys);       /* -1 only asks: function keys, or Tandem's own buttons */ int tb_config(void);
int tb_star(const char *key);
void tb_find(Sb *o, int keys);                             /* look for the real one; keys: ask it to show F-keys */
void tb_wake(Sb *o);                                       /* power it up and draw on it */
void tb_tick(void);
void tb_sleep(void);
void plat_key(int k);                                      /* input from a driver of ours */
void plat_rel(int dx, int dy, int buttons);
void plat_ptr_reset(void);                                 /* the firmware's mouse drivers went away or came back */
u64 plat_ns(void);
int kernel_start(const u8 *p, u32 n);                      /* switch to another Tandem; comes back only if that fails */
void wifi_cmd(int ac, char **av, const char *rest, void (*out)(const char *));
int hw_save(const char *s, int n);
void plat_load_apps(void);              /* platform finds .tap packages and calls tapp_install */
int tapp_count(void);

/* ---- apps.c ---- */
void term_capture(const char *cmd, Sb *out);
void app_text(Win *w, Sb *out);

/* ---- agent.c ---- */
extern u32 agent_cmds, agent_last;
typedef struct { char dir; char s[92]; } ALog;
extern ALog alog[16];
extern int alog_n;
void agent_tick(Proc *p);
void ws_tick(Proc *p);
void agent_exec(const char *line, Sb *out);
extern int agent_input;                 /* set while an agent, not a person, moves the mouse */
void agent_note(char dir, const char *what, const char *who);
void agent_event(const char *json);
