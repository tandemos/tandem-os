/* Tandem OS - runs the emulator cores in third_party/emu: agnes (NES), LakeSnes (Super Nintendo) and umac with Musashi (Macintosh Plus). */
#include "tandem_libc.h"
#include "consoles.h"
#include "../../third_party/emu/agnes/agnes.h"
#include "../../third_party/emu/lakesnes/snes.h"
#include "umac.h"
#include "keymap.h"
#undef printf
static int kind, stage, dumped; static agnes_t *nes; static uint8_t *cart; static Snes *snes; static uint8_t *ram, *rom; static uint32_t disk, tick60; extern char umac_error[];
static uint8_t keyq[64]; static int kh, kt, kwait;

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]; }
static int ends(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); if (b > a) return 0; for (size_t i = 0; i < b; i++) { char c = s[a - b + i]; if (c >= 'A' && c <= 'Z') c += 32; if (c != e[i]) return 0; } return 1; }
int con_kind(const char *n, const uint8_t *d, uint32_t len) {
    if (len > 16 && !memcmp(d, "NES\x1a", 4)) return C_NES;
    if (len > 0x200 && !memcmp(d, "XBEH", 4)) return C_XBOX;
    if (len > 64 && (!memcmp(d, "XEX2", 4) || !memcmp(d, "XEX1", 4))) return C_X360;
    if ((ends(n, ".sfc") || ends(n, ".smc")) && len >= 0x8000) return C_SNES;
    if ((ends(n, ".dsk") || ends(n, ".img") || ends(n, ".image")) && len > 1536 && (d[1024] == 0x42 && d[1025] == 0x44 || d[1024] == 0xD2 && d[1025] == 0xD7)) return C_MAC;       /* an HFS or MFS disk */
    if ((ends(n, ".dsk") || ends(n, ".img") || ends(n, ".image")) && len > 1620 && d[82] == 1 && d[83] == 0 && (d[84 + 1024] == 0x42 || d[84 + 1024] == 0xD2)) return C_MAC;        /* DiskCopy 4.2 */
    return C_NONE;
}
void con_stop(void) {
    if (kind == C_NES) { free(nes); free(cart); } else if (kind == C_SNES) { if (snes) snes_free(snes); } else if (kind == C_MAC) { free(ram); free(rom); }
    nes = 0; cart = 0; snes = 0; ram = rom = 0; kind = 0;
}
const char *con_start(int k, uint8_t *d, uint32_t n, const uint8_t *r, uint32_t rn) {
    con_stop(); kh = kt = kwait = 0; tick60 = 0;
    if (k == C_NES) {
        kind = k; if (!(nes = agnes_make()) || !(cart = malloc(n + 0x10000))) { con_stop(); return "There isn't enough memory for this game."; }
        memcpy(cart, d, n); memset(cart + n, 0, 0x10000);
        if (!agnes_load_ines_data(nes, cart, n)) { static char w[90]; int m = (d[6] >> 4) | (d[7] & 0xF0); con_stop(); if (m == 0 || m == 1 || m == 2 || m == 4) return "This cartridge file is damaged or cut off."; fmt(w, sizeof w, "Its cartridge has a chip Tandem doesn't know (mapper %d).", m); return w; }
        return 0;
    }
    if (k == C_SNES) {
        kind = k; if (!(snes = snes_init())) { con_stop(); return "There isn't enough memory for this game."; }
        if (!snes_loadRom(snes, d, (int)n)) { con_stop(); return "This isn't a Super Nintendo cartridge Tandem understands."; }
        snes_setPixelFormat(snes, pixelFormatXRGB); return 0;
    }
    if (k == C_MAC) {
        if (rn != 131072 || be32(r) != 0x4D1F8172) return "It needs the ROM of a Macintosh Plus (version 3, 128 KB).";
        kind = k; ram = malloc(RAM_SIZE + 64); rom = malloc(rn + 64); if (!ram || !rom) { con_stop(); return "There isn't enough memory for a Macintosh."; }
        memset(ram, 0, RAM_SIZE + 64); memcpy(rom, r, rn); memset(rom + rn, 0, 64); rom_patch(rom);
        uint32_t off = n > 1620 && d[82] == 1 && d[83] == 0 && be32(d + 64) <= n - 84 ? 84 : 0; disc_descr_t dd[DISC_NUM_DRIVES]; memset(dd, 0, sizeof dd);
        dd[0].base = d + off; dd[0].size = (off ? be32(d + 64) : n) & ~511u; disk = dd[0].size;
        umac_init(ram, rom, dd); return 0;
    }
    return "Tandem can't run this.";
}
int con_on(void) { return kind; }
int con_rate(void) { return kind == C_SNES && snes->palTiming ? 5000 : kind == C_MAC ? 6015 : 6010; }
const char *con_frame(uint32_t b) {
    if (kind == C_NES) {
        agnes_input_t in = {b & B_A, b & B_B, b & B_SELECT, b & B_START, b & B_UP, b & B_DOWN && !(b & B_UP), b & B_LEFT, b & B_RIGHT && !(b & B_LEFT)};
        agnes_set_input(nes, &in, 0); return agnes_next_frame(nes) ? 0 : "The game did something no real one does, and stopped.";
    }
    if (kind == C_SNES) {
        static const uint16_t m[12] = {B_B, B_Y, B_SELECT, B_START, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_X, B_L, B_R};
        for (int i = 0; i < 12; i++) snes_setButtonState(snes, 1, i, (b & m[i]) != 0);
        snes_runFrame(snes); return 0;
    }
    if (kind == C_MAC) {
        if (kwait) kwait--; else if (kt != kh) { uint8_t c = keyq[kt++ & 63]; umac_kbd_event((uint8_t)((c & 127) << 1 | 1), !(c & 128)); kwait = 1; }
        for (int t = 0; t < 16667;) { if (umac_loop()) return umac_error[0] ? umac_error : "The Macintosh stopped."; t += 5000; }
        umac_vsync_event(); if (++tick60 % 60 == 0) umac_1hz_event(); return 0;
    }
    return "Nothing is running.";
}
void con_point(int x, int y, int down) {                                     /* straight into the Mac's own variables: MTemp, RawMouse, and "the pointer moved" */
    if (kind != C_MAC || overlay) return; umac_mouse(0, 0, down); for (int a = 0x828; a <= 0x82C; a += 4) { ram[a] = 0; ram[a + 1] = (uint8_t)(y & 255); ram[a] = (uint8_t)(y >> 8); ram[a + 2] = (uint8_t)(x >> 8); ram[a + 3] = (uint8_t)x; } ram[0x8CE] = ram[0x8CF];
}
static void press(int c, int shift) { if (kh - kt > 50) return; if (shift) keyq[kh++ & 63] = MKC_Shift; keyq[kh++ & 63] = (uint8_t)c; keyq[kh++ & 63] = (uint8_t)(c | 128); if (shift) keyq[kh++ & 63] = MKC_Shift | 128; }
void con_key(int c) {
    static const uint8_t az[26] = {0, 0x0B, 8, 2, 14, 3, 5, 4, 0x22, 0x26, 0x28, 0x25, 0x2E, 0x2D, 0x1F, 0x23, 12, 15, 1, 0x11, 0x20, 9, 13, 7, 0x10, 6}, dg[10] = {0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19};
    static const char *p = "-=\\,./;'[]`", *q = "_+|<>?:\"{}~", *n = ")!@#$%^&*("; static const uint8_t pc[] = {0x1B, 0x18, 0x2A, 0x2B, 0x2F, 0x2C, 0x29, 0x27, 0x21, 0x1E, 0x32};
    if (kind != C_MAC) return;
    if (c & 0x200) { int l = c & 255; if (l >= 'a' && l <= 'z' && kh - kt < 50) { keyq[kh++ & 63] = MKC_Command; keyq[kh++ & 63] = az[l - 'a']; keyq[kh++ & 63] = az[l - 'a'] | 128; keyq[kh++ & 63] = MKC_Command | 128; } return; }
    if (c >= 'a' && c <= 'z') press(az[c - 'a'], 0); else if (c >= 'A' && c <= 'Z') press(az[c - 'A'], 1); else if (c >= '0' && c <= '9') press(dg[c - '0'], 0);
    else if (c == ' ') press(MKC_Space, 0); else if (c == '\n') press(MKC_Return, 0); else if (c == 8) press(MKC_BackSpace, 0); else if (c == '\t') press(MKC_Tab, 0);
    else { for (int i = 0; p[i]; i++) if (c == p[i] || c == q[i]) { press(pc[i], c == q[i]); return; } for (int i = 0; i < 10; i++) if (c == n[i]) press(dg[i], 1); }
}
void con_size(int *w, int *h) { *w = EMU_W; *h = kind == C_MAC ? 342 : 480; }
void con_draw(uint32_t *px) {
    if (kind == C_NES) for (int y = 0; y < 240; y++) {
        uint32_t *o = px + y * 2 * EMU_W; for (int x = 0; x < 256; x++) { agnes_color_t c = agnes_get_screen_pixel(nes, x, y); o[x * 2] = o[x * 2 + 1] = (uint32_t)c.r << 16 | c.g << 8 | c.b; }
        memcpy(o + EMU_W, o, EMU_W * 4);
    } else if (kind == C_SNES) snes_setPixels(snes, (uint8_t *)px);
    else if (kind == C_MAC) { const uint8_t *s = ram + umac_get_fb_offset(); for (int i = 0; i < 512 * 342; i++) px[i] = s[i >> 3] >> (7 - (i & 7)) & 1 ? 0x101010 : 0xF4F4F0; }
}
int con_battery(uint8_t *out) { return kind == C_SNES ? snes_saveBattery(snes, out) : 0; }
int con_setbattery(uint8_t *d, uint32_t n) { return kind == C_SNES && snes_loadBattery(snes, d, (int)n); }
int con_dump(uint8_t **out) {
    int n = kind == C_NES ? (int)agnes_state_size() : kind == C_SNES ? snes_saveState(snes, 0) : 0; if (!n || !(*out = malloc(n))) return 0;
    if (kind == C_NES) agnes_dump_state(nes, (agnes_state_t *)*out); else snes_saveState(snes, *out);
    return n;
}
int con_undump(uint8_t *d, uint32_t n) { return kind == C_NES && n == agnes_state_size() ? agnes_restore_state(nes, (agnes_state_t *)d) : kind == C_SNES ? snes_loadState(snes, d, (int)n) : 0; }
void con_describe(int k, const uint8_t *d, uint32_t n, char *out, int max) {
    char t[44] = ""; int m = 0; out[0] = 0;
    if (k == C_XBOX) {
        uint32_t base = le32(d + 0x104), cert = le32(d + 0x118) - base, secs = le32(d + 0x11C); if (cert < n && n - cert > 0x5C) for (int i = 0; i < 40; i++) { uint32_t c = d[cert + 12 + i * 2] | d[cert + 13 + i * 2] << 8; if (!c) break; t[m++] = c >= 32 && c < 127 ? (char)c : '?'; }
        t[m] = 0; fmt(out, max, "\"%s\", an Xbox program for its Pentium III, in %u parts", t[0] ? t : "no name", secs);
    } else if (k == C_X360) {
        uint32_t cnt = be32(d + 20), id = 0, entry = 0; for (uint32_t i = 0; i < cnt && 32 + i * 8 <= n; i++) { uint32_t key = be32(d + 24 + i * 8), v = be32(d + 28 + i * 8); if (key == 0x40006 && v < n && n - v >= 16) id = be32(d + v + 12); if (key == 0x10100) entry = v; }
        fmt(out, max, "title %08x, an Xbox 360 program for its three PowerPC cores, starting at %08x", id, entry);
    }
}
