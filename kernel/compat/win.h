/* Tandem OS compat - state shared by win.c (kernel32, C runtime start-up) and winui.c (user32, gdi32). */
#pragma once
#include "guest.h"
enum { H_NONE, H_FILE, H_EVENT, H_MUTEX, H_SEM, H_THREAD, H_TIMER, H_PROC, H_FIND, H_IOCP, H_MAP, H_SOCK };
typedef struct { u64 key, ov; u32 bytes; } Pkt;
typedef struct { int kind, fd, set, manual, cnt, tid, dead, code, dir, pos; u64 due, per, size; char pat[64]; Pkt *q; int qn; u64 iocp, key; } Hn;
#define NHN 256
#define HBASE 0x100
typedef struct WinS {
    Hn h[NHN];
    u64 peb, base, data, cmda, cmdw, wargv, wenv, tlsdir, tlssz, ft0, ns0;
    u32 res, ressz;
    u64 tlsused, resv[1024][2];
    int nresv, ninits;
    u64 inits[32], veh[8], uef;
    int nveh;
    void *ui, *pd;                                       /* pd: socket operations in progress (gsock.c) */
    int npd;
} WinS;
void gs_tick(Guest *g);
void gs_free(Guest *g);
void gs_drop(Guest *g, u64 h);
u64 win_fn(Guest *g, const char *name);
#define WS ((WinS *)g->os_data)
#define F(n) static u64 w_##n(Guest *g, Thr *t)
#define UN (void)g; (void)t
u64 werr(Guest *g, Thr *t, u32 code);                    /* SetLastError(code), returns 0 */
extern const Sym user_syms[];
u64 win_res(Guest *g, u64 type, u64 name, u32 *size);    /* integer ids only; address of the data or 0 */
void winui_free(Guest *g);
int wu_dc(Guest *g, u64 dc);                             /* the window a device context draws on, or -1 */
u32 *wu_area(Guest *g, int wn, int *cw, int *ch, int *x, int *y, int *w, int *h, int *gwn);   /* its place on the picture of the whole window */
