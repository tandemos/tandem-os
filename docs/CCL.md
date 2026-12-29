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

If the bootloader is there but Tandem isn't, Clawd stands alone in the dark and wonders where he is. After a while he builds **BLD, the Bootloader Desktop** (`B` does it at once). It has windows, a dock, a mouse and keyboard, and:

- **Put Tandem back** copies every missing file of Tandem from another drive that has one, such as a USB stick, checks it, and starts Tandem. It never writes over a file that is there. The kernel comes last, so a copy that is cut off doesn't look whole.
- **Files** and a **Terminal** that look at every drive and change nothing.
- Snake, and Clawd's diary.

`M` shows the other systems, `R` restarts. In the boot menu, `D` opens BLD while everything is fine, and `?` visits Clawd. Only on computers with UEFI. On Macs, only mice that the firmware knows work.

`tools/chaos.sh` starts a virtual machine where `rm -rf /` really deletes Tandem, to try all this.
