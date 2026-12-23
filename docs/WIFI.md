# Wi-Fi

Tandem has a driver for one Wi-Fi chip so far: the Broadcom BCM4364 (revision B2) in the **13-inch MacBook Pro of 2018 and
2019 with four USB-C ports** (MacBookPro15,2). It works on one real MacBook Pro of 2019, and is new.

The chip needs a program and settings that belong to Apple and Broadcom. They can't be part of Tandem or its download, so
Wi-Fi only works with a stick you build yourself on a Mac:

```bash
tools/wifi-files.sh     # copies them from this Mac's own macOS into wifi/, which git ignores
./build.sh
```

Don't share an ISO built this way.

## Borrowing the Mac's own Wi-Fi

Intel Macs can do Wi-Fi before any system starts, for Internet Recovery. If the startup screen (hold Option) has a Wi-Fi
menu, join your network there and then start Tandem: Tandem tries to use that connection as its network card. No files needed.
Not confirmed on a real Mac yet. Typing `wifi` in Terminal ends that connection and starts Tandem's own driver.

## Tandem's driver

| In Terminal | |
|---|---|
| `wifi` | starts the chip and lists the networks nearby |
| `wifi 2 password` | joins the second one (the password shows as stars, and isn't saved) |
| `wifi status` | what the chip said about itself, and the last problem |
| `wifi save` | writes that and the hardware list to `TANDEM/HARDWARE.TXT` on the stick, for bug reports |

WPA2 and open networks work; WPA3-only and company networks (user name and password) don't.

The driver is `kernel/efi/wifi.c`. How to speak to the chip comes from Linux's brcmfmac (ISC licence). Its tests:

```bash
cc -fsanitize=address,undefined -DWIFI_TEST -Ikernel/efi -o build/wifitest tools/wifitest.c && build/wifitest wifi
```
