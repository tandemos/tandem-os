/* Tandem OS - the game consoles and computers Tandem can pretend to be. consoles.c runs them, emu.c shows them. */
#pragma once
#include <stdint.h>
enum { C_NONE, C_NES, C_SNES, C_MAC, C_XBOX, C_X360, C_NEEDROM };
enum { B_A = 1, B_B = 2, B_SELECT = 4, B_START = 8, B_UP = 16, B_DOWN = 32, B_LEFT = 64, B_RIGHT = 128, B_X = 256, B_Y = 512, B_L = 1024, B_R = 2048 };
#define EMU_W 512
#define EMU_H 480
int con_kind(const char *name, const uint8_t *d, uint32_t n);                 /* C_..., by what is in the file, then by its name */
const char *con_start(int kind, uint8_t *d, uint32_t n, const uint8_t *rom, uint32_t romn);   /* 0, or what is wrong. Mac: d is the disk (kept, written to), rom the Mac's own */
void con_stop(void);
int con_on(void);
int con_rate(void);                                                          /* pictures a second, times 100 */
const char *con_frame(uint32_t buttons);                                     /* 0, or why it stopped */
void con_point(int x, int y, int down);                                      /* where the Mac's pointer is */
void con_key(int c);                                                         /* a key for the Mac, in the way Tandem names them */
void con_size(int *w, int *h);
void con_draw(uint32_t *px);                                                 /* EMU_W wide, 0x00RRGGBB */
int con_battery(uint8_t *out);                                               /* saved games in the cartridge: how many bytes */
int con_setbattery(uint8_t *d, uint32_t n);
int con_dump(uint8_t **out);                                                 /* the whole console as it is now; from emu_alloc */
int con_undump(uint8_t *d, uint32_t n);
void con_describe(int kind, const uint8_t *d, uint32_t n, char *out, int max);   /* what an Xbox program says about itself */
