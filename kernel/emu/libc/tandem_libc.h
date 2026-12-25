/* The bit of C library the emulator cores (third_party/emu) ask for, on top of lib.c. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
void *memset(void *, int, size_t); void *memcpy(void *, const void *, size_t); void *memmove(void *, const void *, size_t); int memcmp(const void *, const void *, size_t);
void *emu_alloc(size_t n, int zero); void *emu_realloc(void *p, size_t n); void emu_free(void *p);      /* emu.c: everything a game took is given back when it closes */
#define malloc(n) emu_alloc(n, 0)
#define calloc(a, b) emu_alloc((size_t)(a) * (b), 1)
#define realloc emu_realloc
#define free emu_free
#define printf(...) ((void)0)
#define fprintf(...) ((void)0)
#define fflush(...) ((void)0)
#define puts(...) ((void)0)
int vfmt(char *, int, const char *, va_list); int fmt(char *, int, const char *, ...);
#define vsnprintf(b, n, f, a) vfmt(b, (int)(n), f, a)
#define snprintf(b, n, ...) fmt(b, (int)(n), __VA_ARGS__)
#define assert(x) ((void)0)
static inline int emu_strncmp(const char *a, const char *b, size_t n) { for (; n--; a++, b++) { if (*a != *b) return (unsigned char)*a - (unsigned char)*b; if (!*a) return 0; } return 0; }
#define strncmp emu_strncmp
static inline size_t emu_strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
#define strlen emu_strlen
/* only for parts of the 68000 core a Macintosh Plus never uses: bus errors and the floating point chip */
typedef int jmp_buf[1];
#define setjmp(x) 0
#define longjmp(x, y) ((void)(x), (void)(y))
#define vfprintf(...) ((void)0)
#define sscanf(...) 0
#define sprintf(b, ...) fmt(b, 32, __VA_ARGS__)
static inline void emu_exit(int x) { (void)x; }
