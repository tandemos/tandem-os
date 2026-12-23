/* What kernel/efi/wifi.c needs, on a normal computer: see tools/wifitest.c */
#pragma once
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef uintptr_t uptr;
typedef struct { char *b; int n, cap; } Sb;
u32 r32(u32 a); void w32(u32 a, u32 v); u16 r16(u32 a); u32 t32(u32 a); void tw32(u32 a, u32 v); u16 t16(u32 a); void tw16(u32 a, u16 v);
u32 cfgr(u32 a); void cfgw(u32 a, u32 v); void ms(u32 n); void us(u32 n);
#define barrier() __sync_synchronize()
u8 *dma_alloc(u32 size, u64 *dev); u8 *file_load(const char *name, u32 *len);
#define kmalloc malloc
#define kfree free
#define fmt snprintf
#define vfmt vsnprintf
#define slen(s) ((int)strlen(s))
#define klog(...) (printf("   . " __VA_ARGS__), puts(""))
static int plat_entropy(void *b, u32 n) { memset(b, 0x5A, n); return 1; }
static u32 rnd(void) { return 4; }
static void sb_fmt(Sb *o, const char *f, ...) { va_list a; (void)o; va_start(a, f); vprintf(f, a); va_end(a); }
static int guard(const char *n, void (*f)(void *), void *a) { (void)n; f(a); return 1; }
static int attach(void) { return 1; }
