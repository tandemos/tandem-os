# DOS programs

Open an `.exe` or `.com` for DOS from **Files**, or the **DOS** app for the ones that come with Tandem: DOOM (Boom, with the levels of Freedoom),
Tetris, Floppy Bird, Space Invaders, BlockDrop, a snake, and a DOS prompt.

    dos PROGRAM.EXE [words]        in a window
    dos -t PROGRAM.EXE [words]     what it prints comes to the Terminal
    dos list | dos play doom

16-bit programs run, and 32-bit ones that go to protected mode, with DOS extenders such as CWSDPMI. A program sees the folder it is in as drive C, and
nothing else of Tandem. Names that are too long for DOS are shortened (`LONGNA~1.TXT`).

- In DOOM the arrows walk, X shoots and Space opens doors. Keyboards don't tell Tandem when a key is let go, so a tap counts for a third of a second.
- Only the PC's beeper, no Sound Blaster, no EMS memory, no Windows 3 programs, no floppy or CD drives.
- Games unpacked from the drive, and what they save, are gone after a restart.
- The old 32-bit Tandem for BIOS computers runs DOS programs as well. It can't read drives, so four are built in.

The games are free software. Their sources and licences are attached to every release, and `tools/dosgames.sh` says where they come from.
