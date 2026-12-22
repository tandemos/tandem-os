/* Tandem OS app SDK - the API a Tandem app (.tap) can call.
 *
 * An app is a WebAssembly module. Export two functions:
 *     void start(void);        called once when the app opens
 *     void frame(int dt_ms);   called about 30 times a second; draw the whole canvas each time
 * Build:  sdk/build-app.sh apps/<yourapp>       (C, compiled with clang to wasm32)
 *
 * Colours are 0xRRGGBB. In t_blit pixel data, 0xFF00FF means transparent. */
#pragma once
#define TAPI(n) __attribute__((import_module("tandem"), import_name(n)))
#define TEXPORT(n) __attribute__((export_name(n)))

/* window + canvas */
TAPI("window") void t_window(int w, int h, const char *title);   /* resize the canvas, set the title */
TAPI("width") int t_width(void);
TAPI("height") int t_height(void);
/* drawing */
TAPI("clear") void t_clear(unsigned color);
TAPI("rect") void t_rect(int x, int y, int w, int h, unsigned color);
TAPI("rect_a") void t_rect_a(int x, int y, int w, int h, unsigned color, int alpha);   /* alpha 0-255 */
TAPI("rrect") void t_rrect(int x, int y, int w, int h, int radius, unsigned color);
TAPI("circle") void t_circle(int cx, int cy, int r, unsigned color, int alpha);
TAPI("line") void t_line(int x0, int y0, int x1, int y1, unsigned color);
TAPI("text") void t_text(int x, int y, const char *s, unsigned color, int scale);      /* 8x16 font */
TAPI("text_w") int t_text_w(const char *s, int scale);
TAPI("blit") void t_blit(int x, int y, int w, int h, const unsigned *pixels, int scale);
TAPI("light") void t_light(int cx, int cy, int radius, int darkness);   /* darken all but a soft circle */
/* input */
TAPI("key") int t_key(int code);            /* 1 while held: 'a'-'z', '0'-'9', ' ', T_ENTER, T_UP... */
TAPI("event") int t_event(int *ev4);        /* next event: returns type and fills {type, a, b, c}; 0 = none */
TAPI("mouse") void t_mouse(int *xyb);       /* canvas x, y, button */
/* system */
TAPI("ms") unsigned t_ms(void);             /* milliseconds since boot */
TAPI("rand") unsigned t_rand(void);
TAPI("say") void t_say(const char *s);      /* Clawd says it in a speech bubble */
TAPI("notify") void t_notify(const char *title, const char *body);
TAPI("log") void t_log(const char *s);      /* system log (serial console) */
TAPI("asset") int t_asset(const char *name, void *buf, int max);   /* read a file from your package */
TAPI("save") int t_save(const char *name, const void *buf, int len);   /* your folder in Documents */
TAPI("load") int t_load(const char *name, void *buf, int max);
TAPI("quit") void t_quit(void);

enum { T_EV_KEY = 1, T_EV_CLICK = 2, T_EV_MOVE = 4 };
enum { T_ENTER = '\n', T_ESC = 27, T_BACKSPACE = 8, T_TAB = 9,
       T_UP = 0x101, T_DOWN = 0x102, T_LEFT = 0x103, T_RIGHT = 0x104, T_F1 = 0x110 };

/* ---- tiny C runtime (sdk/tlib.c) ---- */
typedef unsigned long size_t;
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int strlen(const char *s);
int strcmp(const char *a, const char *b);
char *strcpy(char *d, const char *s);
int t_fmt(char *out, int n, const char *f, ...);       /* %d %u %x %s %c, width and 0-padding */
float t_sin(float x);
float t_cos(float x);
float t_sqrt(float x);
float t_abs(float x);
int t_clampi(int v, int lo, int hi);
float t_clampf(float v, float lo, float hi);
int t_randi(int lo, int hi);                             /* lo..hi inclusive */
