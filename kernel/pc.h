/* Tandem OS - the PC in software, written in Rust (rust/pc), as C sees it. rust/tk/src/lib.rs has the other side. */
#pragma once
#include "os.h"
typedef struct Pc Pc;
u32 pc_size(void);                                                            /* how much memory a Pc takes; aligned to 16 */
void pc_make(Pc *p, u8 *ram, u32 ramn, const u8 *cd, u32 cdn, u8 *hd, u32 hdn, const u8 *font);        /* all of these stay ours, and have to outlive it */
void pc_clock(Pc *p, u32 y, u32 mo, u32 d, u32 h, u32 mi, u32 s);
const char *pc_boot(Pc *p);                                                   /* 0, or why not */
int pc_wake(Pc *p, u8 *frozen, u32 n);                                        /* go on from a frozen PC; its memory has to be zero */
int pc_run(Pc *p, u64 ns, u64 max);                                           /* that long in its own time; 0: it stopped, see pc_why */
const char *pc_why(Pc *p);
u64 pc_time(Pc *p), pc_count(Pc *p);
void pc_key(Pc *p, u32 code, int down);                                       /* scan code, 0xE0.. for the grey keys */
int pc_type(Pc *p, u32 ch);                                                   /* a letter; 0: still busy */
void pc_mouse(Pc *p, int dx, int dy, int wheel, u32 buttons);
u32 pc_tell(Pc *p, const u8 *s, u32 n); int pc_hear(Pc *p); u32 pc_beeper(Pc *p);                   /* ports E8 and E9: a line between Tandem and the system inside */
u32 pc_screen(Pc *p);                                                         /* width | height << 16 */
void pc_draw(Pc *p, u32 *px, u32 stride, int blink);
void pc_speed(Pc *p, u32 v);                                                  /* ns eight instructions take in its own time */
/* DOS: the PC runs one program, and INT 21h is answered by rust/pc/src/dos.rs with Tandem's own files */
const char *pc_dos(Pc *p, int root, const u8 *name, u32 nn, const u8 *tail, u32 tn);
void pc_point(Pc *p, int x, int y, int dx, int dy, u32 buttons);
u32 pc_said(Pc *p, u8 *o, u32 max);
int pc_dirty(Pc *p);                                                          /* was the disk written to since the last time? */
