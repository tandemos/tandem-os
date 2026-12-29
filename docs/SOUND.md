# Sound

Tandem has a driver for Intel High Definition Audio, the sound chip of most PCs since 2005 (`kernel/efi/hda.c`), and a small synthesizer (`kernel/snd.c`): the start, notifications, Clawd, and the beeper of DOS programs.

In the Terminal: `sound` shows the card and the volume, `sound 0`-`10` sets it, `sound mute`, `sound on`, `sound test`, `sound play c4 4 e4 4 g4 8` plays notes and their lengths.

Tested on QEMU's sound card, by recording it and looking for the notes (`tools/soundtest.py`). Not on a real PC yet. Not there: Macs (theirs hides behind the T2 chip or needs its own setup), USB and Bluetooth sound, microphones, sound from Linux, Windows and Mac programs, and a Sound Blaster for DOS.
