# Running Tandem OS on a real computer

One USB stick image, `build/tandem-usb.img`, boots on x86-64 PCs, Intel Macs, ARM64 UEFI
machines and Apple silicon Macs. It is a GPT disk with one EFI System Partition:

```
EFI/BOOT/BOOTX64.EFI    CCL bootloader for x86-64 UEFI (PCs, Intel Macs)
EFI/BOOT/BOOTAA64.EFI   CCL bootloader for ARM64 UEFI (ARM machines, Apple silicon via U-Boot)
TANDEM/TKX64.EFI        Tandem OS, UEFI-hosted, x86-64
TANDEM/TKAA64.EFI       Tandem OS, UEFI-hosted, ARM64
TANDEM/TK.BIN           Tandem OS bare-metal 32-bit kernel (legacy PCs with PS/2)
TANDEM/KERNEL           Apple's XNU, built from source (x86-64 only, experimental)
```

On real machines Tandem runs **UEFI-hosted**: the firmware's drivers handle the display (GOP),
USB keyboard and mouse, the clock and the timer. So it works without PS/2, a legacy PIT/PIC or
a serial port, none of which modern laptops have.

> Status: runs on a 2019 13-inch MacBook Pro (MacBookPro15,2). Everything else is tested in QEMU only. That covers a UEFI PC with USB-only input, and an ARM64 UEFI machine
> on Apple's hypervisor. On the first real machine, a 2019 MacBook Pro, 1.1.2 started and then crashed inside Apple's
> firmware. Since 1.1.3 every risky talk with the firmware is a step that can fail: on x86-64 Tandem skips a step that
> crashes, shows which one, and goes on. A photo of that screen is the best bug report.

## 1. Write the USB stick

`build/tandem.iso` works too: it is a hybrid, for sticks and discs. Fedora Media Writer, balenaEtcher and Rufus
("DD image" mode) all take it.

This **erases the whole stick**. Pick the right disk.

macOS:
```bash
diskutil list                       # find the stick, e.g. /dev/disk4 (check the size!)
diskutil unmountDisk /dev/disk4
sudo dd if=build/tandem-usb.img of=/dev/rdisk4 bs=4m
diskutil eject /dev/disk4
```
Windows: Rufus in "DD image" mode, or balenaEtcher. Linux: `sudo dd if=build/tandem-usb.img of=/dev/sdX bs=4M conv=fsync`.

In VMs and on CDs, `build/tandem.iso` boots on both BIOS and UEFI. On a stick it is UEFI-only.

## 2. Boot it

| Machine | What to do | Input in Tandem |
|---|---|---|
| **x86-64 PC, UEFI** (most PCs since about 2012) | Turn **Secure Boot off** in the firmware setup (CCL isn't signed). Open the boot menu (often F12, F11, F8 or Esc) and pick the USB stick. | USB keyboard, USB mouse or touchpad if the firmware exposes it |
| **Old BIOS-only PC** | Burn `tandem.iso` to a CD, or boot it in a VM. The USB image is UEFI-only. | PS/2, or USB through BIOS legacy emulation |
| **Intel Mac** (2008-2020) | Hold **Option (⌥)** at power-on and pick **EFI Boot**. On Macs with a **T2 chip** (2018-2020), first open Startup Security Utility from macOS Recovery: set *No Security* and allow booting from external media. | Built-in keyboard works. Apple's firmware has no trackpad pointer driver, so plug in a USB mouse. |
| **ARM64 UEFI machine** (ARM workstations and servers, Raspberry Pi 4/5 with the community UEFI firmware, dev kits) | Secure Boot off, boot from the USB stick. | USB keyboard and mouse |
| **Apple silicon Mac** (M1, M2, M3...) | These have no UEFI. Install the **UEFI environment** from the Asahi Linux project: it sets up m1n1 + U-Boot in their own partition, and U-Boot provides UEFI. Then copy `EFI/BOOT/BOOTAA64.EFI` and the `TANDEM` folder into the EFI partition it creates. Hold the power button at boot and pick that volume. | USB keyboard. Built-in MacBook keyboards depend on U-Boot's support for your model. Use a USB mouse. |

Notes for Apple silicon:

- The Asahi installer changes your Mac's boot setup. It runs alongside macOS, but read its
  documentation first: https://asahilinux.org
- Choose its "UEFI environment only" option; Tandem doesn't need Linux.
- Tandem detects the CPU from `MIDR_EL1`. Under QEMU's hypervisor on an M1 it already reports
  "Apple M1".

Running from the stick changes nothing on the computer. To put Tandem on a disk, see [INSTALL.md](INSTALL.md).

On very dense screens (Retina MacBooks, 4K) Tandem draws everything at twice the size.

## If something doesn't work

Type `hardware save` in the Terminal. It writes a list of what is in the computer to `TANDEM/HARDWARE.TXT` on the
stick, without serial numbers or full network addresses. That list is what writing a driver starts from.
`hardware wifi` also asks a Broadcom Wi-Fi chip which one it is.

## If it crashes

![The panic screen](panic.png)

A photo of this screen is the best bug report. The number after the + says where in the kernel it happened; with the
same version built, `build/efi/x86_64.map` turns it into a function name. `crash now` in the Terminal shows the screen
on purpose. It can't catch everything: if the picture just freezes, or the screen stays black, say at which point.

## 3. In the CCL menu

- **Tandem OS**: the normal choice everywhere.
- **Tandem (bare metal)**: x86 only. The 32-bit kernel drives the hardware directly
  (PS/2, PIT, COM1). Use it on old PCs or VMs.
- **XNU**: x86 only and experimental. It boots Apple's open-source kernel partway, then stops with a panic on the screen: it needs Apple's encryption module, which isn't open source.

In Tandem, **F1** opens the launcher (UEFI keyboards have no Super key). Everything else works
as in the VM.

## Agents on real hardware

The agent bridge uses the serial port. On a UEFI-hosted boot the firmware delivers serial input
through the keyboard, so agent lines are framed as `0x1D` ... `CR`; `tools/agentctl.py` does
this for you. Real machines need a serial port the firmware knows about (servers and some
desktops have one). Most laptops don't, so on those Tandem runs without agent control.

## Try every target in QEMU first

```bash
./run.sh --usb     # UEFI PC, boots the USB image, USB keyboard + mouse only
./run.sh --arm     # ARM64 UEFI machine, boots the same USB image (hypervisor on Apple silicon)
./run.sh --uefi    # UEFI PC from the ISO (CCL menu incl. legacy kernel + XNU)
./run.sh           # BIOS PC from the ISO (TandemBoot)
```

## HP laptops

They are ordinary UEFI PCs, so the stick is the same. **None has been tried yet**, so this is what HP and the design of Tandem say, not experience:

- Press **Esc**, then **F9**, right after switching on, and choose the stick.
- Secure Boot has to be off: Esc, then F10, **Security** or **System Configuration > Boot Options**. HP asks for a four-digit code at the next start.
- Screen, keyboard and USB mice go through the firmware. Touchpads on the I2C bus, which most newer HPs have, probably don't move the pointer: bring a USB mouse.
- Wi-Fi doesn't work. A network cable does, if the firmware knows the socket.
- Some HP firmware only starts Windows from the inside disk. Starting from the stick is not affected.
- Computers that lost the time (1970, or 2070 on PCs) get it from the internet.

`hardware save` writes a report to the stick. With one from an HP, drivers for it become possible.
