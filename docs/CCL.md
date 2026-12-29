# CCL, the boot menu

CCL starts Tandem, and every other system it finds on the computer: macOS, Windows, and Linux systems such as Ubuntu, Fedora, Debian and Arch.

- **Arrows and Enter** start one, or press its number
- **S** makes the chosen one start by itself from now on
- **C** customizes the menu: which one starts, how long it waits, tiles or a list, colours, background, title, Clawd. Every system can be hidden, renamed (R) and moved (+ and -).

**Computer setup** opens the computer's own settings (BIOS), if its firmware allows that.

## CCL.TXT

The choices are kept in `TANDEM/CCL.TXT` on the drive that CCL starts from. You can edit it on another computer, one thing a line:

    wait 8                      seconds, 0, or forever
    start Windows               what starts by itself
    title My computer
    look list                   or tiles
    colour Blue                 Clay Blue Teal Green Gold Rose Violet Graphite
    background Ocean            Dusk Night Ocean Forest Cherry Snow
    clawd off
    hide Fedora
    name Ubuntu = Penguin land
    order macOS                 a line for each system, in the order you want
    entry Memory test | /tools/memtest.efi | options for it

`entry` adds anything that is an EFI program: a name, where it is, and options if it needs some. CCL looks on every drive the firmware can read.
A mistake in this file can't stop the computer from starting: lines that aren't understood are skipped, and something is always shown.

## Limits

- Only drives that the firmware can read are searched, usually FAT, and on Macs also Apple's own. Old systems that need a BIOS aren't found.
- CCL starts another system's own boot loader. It doesn't change it, and nothing is written to other drives.
- On a CD, or another drive that can't be written, changes only count until the restart. Updating Tandem resets the menu.
- Tested with pretend systems in virtual machines (`tools/ccltest.py`). Real macOS, Windows and Linux systems haven't been tried yet.
- With Secure Boot on, a system only starts if the computer or shim trusts it. XNU and the old 32-bit Tandem are left out then.

## When Tandem is gone

If the bootloader is there but Tandem isn't, Clawd stands alone in the dark and wonders where he is. He looks for Tandem every few seconds and starts it when it is back. `M` shows the other systems, `R` restarts. To visit him while everything is fine, press `?` in the menu.
