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
| `wifi wpa3 2 password` | the same, but insists on WPA3 where a network offers both |
| `wifi status` | what the chip said about itself, and the last problem |
| `wifi save` | writes that and the hardware list to `TANDEM/HARDWARE.TXT` on the stick, for bug reports |

WPA2, WPA3 and open networks; company networks (user name and password) don't work. WPA2 works on a real MacBook Pro. **WPA3 has only been
tested against a pretend chip so far.** The chip's own program does the WPA3 handshake (SAE), with protected control frames switched on.
Networks that offer both use WPA2 unless you ask for WPA3, until that is known to work on a real Mac.

The driver is `kernel/efi/wifi.c`. How to speak to the chip comes from Linux's brcmfmac (ISC licence). Its tests:

```bash
cc -fsanitize=address,undefined -DWIFI_TEST -Ikernel/efi -o build/wifitest tools/wifitest.c && build/wifitest wifi
```
