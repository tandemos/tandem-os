# Touch Bar

The Touch Bar app shows it on every computer with a screen at least 1044 pixels wide. On a T2 MacBook, `touchbar wake now` tries to use the real one.

    touchbar fkeys | apps       function keys, or Tandem's own buttons
    touchbar config             change the keys

## Function keys, like tiny-dfr

`/etc/tiny-dfr/config.toml` is read the way [tiny-dfr](https://github.com/AsahiLinux/tiny-dfr) reads it on Linux, so a file from there can be used here.
Saving it changes the bar at once. The code is Tandem's own; the settings' names and the idea are tiny-dfr's (MIT licence).

| Works | |
|---|---|
| Keys | `Text`, `Icon` (tiny-dfr's own names), `Time` (`24hr`, `12hr`), `Battery` (always as a percentage), `Stretch`, empty places, up to 24 on each layer |
| `Action` | `F1` to `F12`, letters, `Num1`, `Enter`, `Up`, ..., combinations like `[ "LeftCtrl", "C" ]`, volume, `Search` (the launcher) |
| Settings | `MediaLayerDefault`, `ShowButtonOutlines`, `EnablePixelShift` |

Not here: brightness of screen and keys and media control (Tandem has no drivers for them), brightness of the bar, fonts, icon files, other time formats.
A Mac's Fn key doesn't reach Tandem, so the bar has an **fn** button for the other layer. F1 opens the launcher and F11 makes a window big.

## The real one

On T2 Macs the Touch Bar, keyboard and trackpad are all behind the T2 chip. **It hasn't worked on a real Mac yet.** If keyboard and trackpad stay silent
afterwards, the computer starts again by itself: after 30 seconds, or after 60 if Tandem itself hangs.

Tests: `tools/touchbarsim.c` (a pretend T2), `tools/dfrtest.c` (the settings file), `tools/touchbartest.py --usb`.
