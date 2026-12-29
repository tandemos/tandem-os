/* Tandem OS - what sounds are made of: a small synthesizer (24 notes at once), one stream of samples for programs, and the sounds of the desktop.
 * snd_mix runs from a timer, in between everything else, so it only uses whole numbers and never waits. */
#include "os.h"
typedef struct { volatile int on; int wave, vol, atk, len, wait, at; u32 ph, inc; } Note;
static Note nt[24]; static short sine[256]; static int ready, master = 7, quiet; static u32 noise = 1;
#define SR 48000
#define PCM (1 << 16)
static short pcm[PCM][2]; static volatile u32 ph_, pt_; static volatile u32 spk; static u32 spkp; static int spkv;
static void tables(void) { for (int i = 0; i < 128; i++) { int x = i * 256, v = (int)((long long)x * (32768 - x) * 4 / 32768); v = (int)((long long)v * (int)(7373 + (long long)v * 1819 / 32768) / 9192); sine[i] = (short)(v > 32767 ? 32767 : v); sine[i + 128] = (short)-sine[i]; } ready = 1; }
static inline int wave(Note *n) {
    u32 p = n->ph; int t = (int)(p >> 16);
    switch (n->wave) { case 1: return t < 32768 ? t * 2 - 32768 : 98303 - t * 2; case 2: return p >> 31 ? -14000 : 14000; case 3: noise = noise * 1664525 + 1013904223; return (int)(short)(noise >> 16);
    case 4: { int a = sine[p >> 24], b = sine[(p * 2) >> 24], c = sine[(p * 3) >> 24]; return (a * 10 + b * 4 + c * 2) >> 4; } default: { int i = (int)(p >> 24), f = (int)(p >> 16 & 255); return sine[i] + ((sine[(i + 1) & 255] - sine[i]) * f >> 8); } }
}
void snd_mix(short *o, int n) {
    int mv = quiet ? 0 : master * master * 256 / 100;
    for (int i = 0; i < n; i++) {
        int l = 0, r = 0;
        for (int k = 0; k < 24; k++) {
            Note *v = &nt[k]; if (!v->on) continue; if (v->wait > 0) { v->wait--; continue; }
            int left = v->len - v->at, e = v->at < v->atk ? v->at * 256 / v->atk : (int)((long long)left * left / (v->len / 256 + 1) / v->len); if (e > 256) e = 256;
            int s = (wave(v) * e >> 8) * v->vol >> 8, pan = k % 3 * 24 - 24; l += s * (128 - pan) >> 7; r += s * (128 + pan) >> 7; v->ph += v->inc; if (++v->at >= v->len) v->on = 0;
        }
        if (pt_ != ph_) { l += pcm[pt_ & (PCM - 1)][0]; r += pcm[pt_ & (PCM - 1)][1]; pt_++; }
        { u32 s = spk; int want = s ? (spkp >> 31 ? 5200 : -5200) : 0; spkp += s; spkv += (want - spkv) / 3; l += spkv; r += spkv; }
        l = l * mv >> 8; r = r * mv >> 8; o[i * 2] = (short)(l > 32767 ? 32767 : l < -32768 ? -32768 : l); o[i * 2 + 1] = (short)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
    }
}
void snd_note(int wave_, int hz10, int ms, int vol, int after) {               /* hz10: tenths of a Hz. vol 0..256 */
    if (!snd_on()) return; if (!ready) tables(); if (hz10 < 100 || ms < 5) return;
    for (int k = 0; k < 24; k++) if (!nt[k].on) { Note *v = &nt[k]; v->wave = wave_; v->vol = vol; v->len = ms * 48; v->atk = v->len / 8 < 240 ? v->len / 8 : 240; if (v->atk < 1) v->atk = 1; v->wait = after * 48; v->at = 0; v->ph = 0; v->inc = (u32)(((u64)hz10 << 32) / (SR * 10)); __sync_synchronize(); v->on = 1; return; }
}
int snd_room(void) { return snd_on() ? (int)(PCM - 1 - (ph_ - pt_)) : 0; }      /* samples that still fit; at 48000 Hz */
int snd_waiting(void) { return (int)(ph_ - pt_); }
void snd_push(const short *s, int n) { for (int i = 0; i < n && ph_ - pt_ < PCM - 1; i++) { pcm[ph_ & (PCM - 1)][0] = s[i * 2]; pcm[ph_ & (PCM - 1)][1] = s[i * 2 + 1]; __sync_synchronize(); ph_++; } }
void snd_flush(void) { ph_ = pt_; }
void snd_speaker(u32 hz) { spk = hz > 20 && hz < 16000 ? (u32)(((u64)hz << 32) / SR) : 0; }      /* the beeper of a PC, for DOS */
int snd_volume(int v) { if (v >= 0) master = v > 10 ? 10 : v; return master; }
int snd_mute(int m) { if (m >= 0) quiet = m; return quiet; }
/* the desktop's own */
void snd_play(int s) {
    static const short start[] = {2616, 3296, 3920, 5233, 6593, 7840}; if (!snd_on()) return;
    switch (s) {
    case SND_START: for (int i = 0; i < 6; i++) snd_note(4, start[i], 2600 - i * 150, 60, i * 110); snd_note(1, 1308, 3000, 70, 0); snd_note(0, 10465, 900, 26, 760); break;
    case SND_NOTIFY: snd_note(4, 8800, 380, 60, 0); snd_note(4, 11747, 620, 60, 90); break;
    case SND_ERROR: snd_note(1, 2200, 180, 110, 0); snd_note(1, 1650, 320, 110, 130); break;
    case SND_CLAWD: { int b = 7000 + (int)(ticks * 7919 % 2500); for (int i = 0; i < 4; i++) snd_note(1, b + (int)(ticks * (u32)(i + 3) * 31 % 1900), 55, 46, i * 62); break; }
    case SND_SCARE: for (int i = 0; i < 9; i++) snd_note(1, 9000 + i * 900, 45, 90, i * 26); break;
    case SND_YAWN: for (int i = 0; i < 12; i++) snd_note(0, 5200 - i * 260, 130, 70, i * 70); break;
    case SND_CLICK: snd_note(0, 14000, 18, 40, 0); break;
    case SND_OFF: for (int i = 5; i >= 0; i--) snd_note(4, start[i], 700, 55, (5 - i) * 90); break;
    }
}
static const char *const song = "e5 8 b4 4 c5 4 d5 8 c5 4 b4 4 a4 8 a4 4 c5 4 e5 8 d5 4 c5 4 b4 12 c5 4 d5 8 e5 8 c5 8 a4 8 a4 16 d5 12 f5 4 a5 8 g5 4 f5 4 e5 12 c5 4 e5 8 d5 4 c5 4 b4 8 b4 4 c5 4 d5 8 e5 8 c5 8 a4 8 a4 16";
static int freq(const char *s) { static const int f[12] = {41860, 44349, 46986, 49780, 52740, 55877, 59199, 62719, 66449, 70400, 74586, 79021}, no[7] = {9, 11, 0, 2, 4, 5, 7}; int n = s[0] >= 'a' && s[0] <= 'g' ? no[s[0] - 'a'] : -1; if (n < 0) return 0; s++; if (*s == '#') { n++; s++; } int o = *s >= '0' && *s <= '8' ? *s - '0' : 4; if (n > 11) { n = 0; o++; } return f[n] >> (8 - o); }
static const char *tune; static u32 tune_next; static char tbuf[1200]; static int tstep;
void snd_tune(const char *t) { if (!t) { tune = 0; return; } scpy(tbuf, *t ? t : song, sizeof tbuf); tune = tbuf; tune_next = ticks; tstep = 22; }      /* notes as text: "c4 8 e4 8 - 4", a note and its length in sixteenths of a bar's half */
int snd_tuning(void) { return tune != 0; }
void snd_beat(void) {                                                          /* from the main loop: the next notes of a tune, a little early */
    snd_tick(); if (!tune) return;
    while (tune && (int)(tune_next - ticks) < 12) {
        while (*tune == ' ' || *tune == '\n') tune++; if (!*tune) { tune = 0; break; } char n[6]; int k = 0; while (*tune && *tune != ' ' && *tune != '\n') { if (k < 5) n[k++] = *tune; tune++; } n[k] = 0; while (*tune == ' ' || *tune == '\n') tune++; int len = 0; while (*tune >= '0' && *tune <= '9') len = len * 10 + *tune++ - '0'; if (len < 1 || len > 64) len = 4;
        int f = freq(n), ms = len * tstep / 2 * 5, after = (int)(tune_next - ticks) * 10; if (after < 0) after = 0; if (f) { snd_note(4, f, ms + 90, 90, after); snd_note(1, f / 2, ms, 34, after); } tune_next += (u32)(len * tstep / 4 * 10 / 10) + 1;
    }
}
void snd_cmd(Sb *o, int ac, char **av, const char *rest) {
    if (!snd_on()) { sb_fmt(o, "%s.\n", snd_what()); return; }
    if (ac > 1 && av[1][0] >= '0' && av[1][0] <= '9') { snd_volume(katoi(av[1])); quiet = 0; me_save(); snd_play(SND_NOTIFY); } else if (ac > 1 && !scmp(av[1], "mute")) quiet = 1; else if (ac > 1 && !scmp(av[1], "on")) { quiet = 0; snd_play(SND_NOTIFY); } else if (ac > 1 && !scmp(av[1], "stop")) { snd_tune(0); return; }
    else if (ac > 1 && !scmp(av[1], "test")) { snd_play(SND_START); return; } else if (ac > 1 && !scmp(av[1], "play")) { const char *p = rest; while (*p && *p != ' ') p++; while (*p == ' ') p++; snd_tune(p); return; }
    sb_fmt(o, "%s\nVolume %d of 10%s\nsound 0-10, sound mute, sound on, sound test, sound stop\nsound play c4 4 e4 4 g4 8     your own tune: a note, then how long. Without notes: something you know\n", snd_what(), master, quiet ? ", muted" : "");
}
