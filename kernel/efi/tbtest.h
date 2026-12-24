/* What kernel/efi/tbhw.c needs, on a normal computer: see tools/touchbarsim.c */
#pragma once
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef u64 UINTN, EFI_STATUS;
typedef struct { char *b; int n, cap; } Sb; typedef struct { int x; } GfxTarget;
typedef struct { u8 RequestType, Request; u16 Value, Index, Length; } EFI_USB_REQ;
typedef EFI_STATUS (*EFI_USB_ASYNC_CB)(void *data, UINTN len, void *ctx, u32 status);
enum { EfiUsbDataIn, EfiUsbDataOut, EfiUsbNoData };
#define TBW 1004
#define TBH 30
#define sb_fmt(o, ...) ((void)(o), printf("   . " __VA_ARGS__))
#define sb_add(o, s) ((void)(o), printf("   . %s", s))
#define klog(...) (printf("   . " __VA_ARGS__), puts(""))
static u32 ticks; static int pressed_at = -1; static u32 *target, tint;
static u64 clock_; static void ms(u32 n) { clock_ += n * 1000000ull; ticks = (u32)(clock_ / 10000000); } static void us(u32 n) { clock_ += n * 1000ull; ticks = (u32)(clock_ / 10000000); } static u64 nanos(void) { return clock_ + 1; }
#define fence() __sync_synchronize()
#define fmt snprintf
#define scpy(d, s, n) snprintf(d, n, "%s", s)
enum { K_UP = 0x101, K_DOWN, K_LEFT, K_RIGHT, K_DEL, K_SUPER = 0x110, K_CTRL = 0x200 };
static u32 mbr(u32 a); static void mbw(u32 a, u32 v); static void dmw(u32 a, u32 v); static int regs_ok(void) { return 1; } static int t2take(Sb *o); static void t2give(void); static u8 *t2mem(u32 n, u64 *d);
static int lastkey, nkeys, mdx, mdy, mbt; static void plat_key(int k) { lastkey = k; nkeys++; } static void plat_rel(int x, int y, int b) { mdx += x; mdy += y; mbt = b; } static int presets; static void plat_ptr_reset(void) { presets++; }
static void gfx_target(GfxTarget *s, u32 *b, int w, int h) { (void)s; (void)w; (void)h; target = b; } static void gfx_target_restore(GfxTarget *s) { (void)s; }
static void tb_draw(int x, int y) { (void)x; (void)y; for (int i = 0; i < TBW * TBH; i++) target[i] = (u32)(i % TBW) << 8 | (u32)(i / TBW) | (i % TBW < 100 ? tint << 16 : 0); }
static void tb_press(int x) { pressed_at = x; }
static void toast(const char *a, const char *b) { (void)a; (void)b; }
static int person, boots, dog; static void plat_watchdog(int s) { dog = s; } static int person_since(u32 t) { (void)t; return person; } static void reboot(void) { boots++; }
#include <setjmp.h>
static jmp_buf *back; static int crashes;
static int guard(const char *n, void (*f)(void *), void *a) { jmp_buf j, *o = back; (void)n; back = &j; if (setjmp(j)) { back = o; return 0; } f(a); back = o; return 1; }
struct Hc; static struct Hc *find_t2(void); static u8 *tb_mem(u32 n) { return calloc(1, n); }
