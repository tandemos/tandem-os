# Linux

## Beside Tandem

Open **Linux** from the dock, or type `linux`. A real, unchanged Linux kernel (Alpine's, for RISC-V) starts in a window, while Tandem goes on.
It is the third kernel in the Activity Monitor, next to TK native and Mach/XNU.

    linux            show it, or start it        Ctrl+] goes back to Tandem, and Linux keeps running
    linux status
    linux stop

It runs on a small computer made of software, `kernel/lin.c`: a RISC-V processor (RV64GC, Sv39), memory, a timer, an interrupt controller and a
serial port, written for Tandem from the public manuals. So it works the same on Intel and ARM, and Linux can only reach the 256 MB set aside for it.

- **It is slow**: every instruction is carried out in software, about 280 million a second on an M-series Mac, which is far below a real processor.
- There is no network, no sound, no graphics and no shared folder in it yet, and what you save there is gone when it stops.
- Tandem itself isn't based on Linux and doesn't use it for anything.

`tools/linux/get.sh` fetches the kernel; without it, builds have no Linux. `tools/besidetest.py --arm` tests it, and `tools/lintest.sh` runs the
machine as a Mac command.

## Java

Click a `.jar`, or type `java -jar FILE.jar words for it`. It runs with the real OpenJDK 21 (Alpine's, for RISC-V, made smaller with jlink), in a Linux of
its own that is started for it and gone when it ends. Files next to the `.jar` go along; what the program writes stays in that Linux and is lost.
Ctrl+C or closing the window stops it.

- It takes about 10 seconds to start on an M4, and about 700 MB of memory. One Java program at a time, and not while the Linux window is open.
- Programs with windows (Swing, JavaFX, Minecraft) don't work: there is no screen in that Linux, and no network either.

`tools/linux/java.sh` makes it (it needs a JDK 21); without it, builds have no Java. `programs/java/clawd` is the test program, and
`tools/files61test.py` runs it.

## Instead of Tandem

CCL can also start a Linux kernel, next to Tandem and XNU. **It is a system of its own: Tandem doesn't use it**, and doesn't get anything from it.

    tools/linux/get.sh          gets Alpine's unchanged kernel (Intel and ARM) and makes its first disk
    ./build.sh                  TANDEM_LINUX=0 leaves it out (35 MB)

For now it ends in a shell (`reboot -f` goes back). The menu only shows Linux if its files are on the drive.
`tools/linuxtest.py --arm` (or `--uefi`) starts it in a virtual machine. It hasn't been tried on a real computer. Macs with a T2 chip need
drivers from the t2linux project for their keyboard, trackpad and Wi-Fi, which this kernel doesn't have.

The kernel is under the GPL-2.0. Whoever passes on a build that contains it has to offer its source too:
https://gitlab.alpinelinux.org/alpine/aports, folder `main/linux-lts`.
