# The Arcade

Old game consoles and one old computer, in a window. Open **Arcade**, or click a game in Files.

| | Files | How it runs |
|---|---|---|
| **NES** | `.nes`, cartridge types 0, 1, 2 and 4 | [agnes](https://github.com/kgabis/agnes), MIT |
| **Super Nintendo** | `.sfc` `.smc`, without extra chips in the cartridge | [LakeSnes](https://github.com/angelo-wf/LakeSnes), MIT |
| **Macintosh Plus** | `.dsk` `.img`, System 1 to 7 | [umac](https://github.com/evansm7/umac) and [Musashi](https://github.com/kstenerud/Musashi), MIT |
| **Xbox, Xbox 360** | `.xbe` `.xex` | **Tandem only reads what they say about themselves. It can't play them.** |

Tandem brings two small games of its own, *Clawd Catch* (NES) and *Clawd Spin* (Super Nintendo): `games/`, assembled by `tools/emu_games.py`.
Use your own games, from cartridges you own. The Macintosh needs the 128 KB ROM of a Macintosh Plus (version 3), which belongs to Apple and isn't
included: put the file anywhere in Tandem, with any name.

Arrows, X = A, Z = B, S = X, A = Y, Q and W = shoulder buttons, Enter = Start, Tab = Select, Esc = pause. The controller under the picture can be
pressed with the mouse, which is better for holding a button down: firmware keyboards don't say when a key is let go. **Save** and **Load** remember a
moment until the game is closed. Super Nintendo games that save on their cartridge keep that in `Documents/Saved Games`. What a Macintosh writes on its
disk goes back into the file when it is closed. There is no sound: Tandem has no sound driver.

Games run natively, not in the app sandbox, so a damaged file could hurt more here. `tools/emutest/` runs the consoles on a Mac; `emutest -fuzz` feeds
them damaged games with memory checking.

## Why no Xbox games, and no Mac OS X

An Xbox is a Pentium III with an NVIDIA graphics chip and its own system; an Xbox 360 has three PowerPC cores and a stranger graphics chip still.
[xemu](https://xemu.app) and [Xenia](https://xenia.jp) took their teams many years, and need a fast graphics card, which Tandem doesn't drive.
Mac OS X needs a whole PowerPC or Intel Mac imitated. For its look, there are the desktops *Mac OS X*, *Mac OS 9*, *System 7* and *macOS 27*.
