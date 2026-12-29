# Macs with Apple silicon

Get `Tandem-OS-Mac.zip` from the release, unpack it and open **Tandem OS**. macOS 13 or later. It isn't notarized by Apple, so macOS stops it the first time:
**System Settings > Privacy & Security > Open Anyway**.

Tandem's own ARM64 kernel runs on the Mac's real processor, in a window, through Apple's Virtualization framework. macOS stays underneath, so it can't harm
anything on the Mac. Screen, keyboard, mouse and network work. Tried on a Mac mini with M4.

- The disk is a copy in `~/Library/Application Support/Tandem OS`. It starts like a USB stick: files you make are gone after a restart, unless you install
  Tandem on a disk.
- Tandem uses one processor core there.
- **Starting such a Mac directly from a stick isn't possible**: Apple's startup code only starts systems made for it. Asahi's m1n1 and U-Boot can start
  CCL in theory; nobody has tried.

To build it: `./build.sh`, then `mac/build.sh`.
