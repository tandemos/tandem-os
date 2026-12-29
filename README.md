# Tandem OS "Clawd"

An independent hobby operating system written from scratch: its own bootloader, its own kernel,
no Linux, no BSD and no GRUB. It boots from a `.iso` or USB stick on UEFI and BIOS machines, x86-64 and ARM64.

![The Tandem desktop](docs/desktop.png)

> A hobby project. It is tested in virtual machines, and it runs on one real computer so far, a 2019 MacBook Pro.
> Don't rely on it for anything important.
>
> The code here is ahead of the [latest release](https://github.com/tandemos/tandem-os/releases/latest) and isn't fully tested.

Website: https://tandem-os.jdj212223.workers.dev

## Runs on

| Target | Boot path | Tested |
|---|---|---|
| x86-64 UEFI PCs, Intel Macs | USB stick → CCL → Tandem (UEFI-hosted, USB input) | QEMU + OVMF, USB-only input; a 2019 13-inch MacBook Pro |
| ARM64 UEFI machines | USB stick → CCL (ARM64) → Tandem (ARM64) | QEMU virt + AAVMF on Apple's hypervisor (M1) |
| Apple silicon Macs | an app with the ARM64 Tandem in it: [docs/APPLE-SILICON.md](docs/APPLE-SILICON.md) | a Mac mini with M4 |
| BIOS PCs / VMs | ISO → TandemBoot → bare-metal TK | QEMU |

How to write the stick and boot each kind of machine: [docs/REAL-HARDWARE.md](docs/REAL-HARDWARE.md).

## Build and run

```bash
./build.sh            # -> build/tandem.iso  (clang, nasm, an ELF lld, Rust, hdiutil or xorriso; docs/RUST.md)
./run.sh              # boots it in QEMU with a window
./run.sh --headless   # no window; agents still see it through screenshots
./run.sh --utm        # the same machine UTM makes
./run.sh --utm --disk # with an empty disk to install Tandem on; later: --installed
tools/testall.sh      # boot five kinds of machine and test each
```

`build.sh` uses `ld.lld` if you have it, else the `lld` inside the Android SDK.
To boot a real computer, see [docs/REAL-HARDWARE.md](docs/REAL-HARDWARE.md); to install it, [docs/INSTALL.md](docs/INSTALL.md).
Tandem updates itself from this repository's releases: [docs/UPDATES.md](docs/UPDATES.md).

On a Mac: `brew install nasm qemu lld go` plus Xcode's command line tools. Go is optional (it builds `fetch`, which the
Web app needs). QEMU is needed to build too: the 8x16 screen font is read from its VGA BIOS; set `FONTROM` if it
isn't in the Homebrew folder.

## What's inside

| Part | File | What it does |
|---|---|---|
| TandemBoot | `boot/boot.asm` | El Torito CD loader: finds itself through the boot catalog, loads the kernel, takes the BIOS font and E820 map, picks a 1024x768x32 VBE mode, enters 32-bit protected mode |
| TK core | `kernel/hw.c` | IDT, 8259 PIC, PIT, PS/2 keyboard and mouse, COM1, CMOS RTC, CPUID, TSC timebase calibrated against the RTC |
| Personalities | `kernel/proc.c` | Two kernel personalities over one core: **TK native** and an **XNU-style Mach personality** (tasks, Mach ports with out-of-line messages, a bootstrap port, separate PID namespaces) |
| Two init systems | `kernel/proc.c` | **tinit** reads `/etc/tinit/*.unit` (`restart=always`); **launchd** reads real `.plist` files in `/System/Library/LaunchDaemons` (`Label`, `Program`, `RunAtLoad`, `KeepAlive`). Stopped services are respawned. |
| Desktop | `kernel/ui.c` | Window manager plus 44 desktops, from GNOME and KDE to i3, macOS 27 and System 7: [docs/THEMES.md](docs/THEMES.md). Dock, panel or taskbar, launcher, notifications |
| Apps | `kernel/apps.c` | Terminal (`launchctl`, `tinit`, `ps`, `kill`, `ls`, `cat`, `neofetch`...), Files, Notes, Settings, Activity Monitor, Agent Bridge, Sketch, About |
| Clawd | `kernel/ui.c` | Desktop companion that walks, blinks, sleeps, gives tips, reacts to apps and agents. Click to pet, drag to move. Run by `clawdd` under tinit or launchd |
| Agent bridge | `kernel/agent.c` | Line protocol on COM1 with JSON replies: COM1 -> agentd -> Mach port `com.tandem.WindowServer` -> reply port |

The boot menu offers three entries: dual kernel, TK native only, or Mach/XNU personality only.
Each init skips the services the other one provides.
Apps launch through launchd or tinit; choose which in Settings.

## Kernels, side by side

One Tandem runs four at once: TK, the Mach/XNU personality, a real Linux ([docs/LINUX.md](docs/LINUX.md)) and TempleOS
([docs/TEMPLEOS.md](docs/TEMPLEOS.md)). `kernels` shows them. Linux and TempleOS each have a processor in software, because the real one can have only one owner.

![TempleOS in a window](docs/templeos.png)

Web draws pages with Stylo, the style engine of Firefox ([docs/WEB.md](docs/WEB.md)). Also: DOS programs with 16 and 32 bits, DOOM included ([docs/DOS.md](docs/DOS.md)), TandemVR ([docs/VR.md](docs/VR.md)), and Clawdcraft, a small world of blocks.

## Apps

Tandem has its own app format, `.tap`: a WebAssembly program plus a manifest, an icon and assets.
One file runs on every UEFI build (x86-64 and ARM64). Included:

- **Hollow Hours**: the whole [game](https://github.com/jdj212223-ctrl/hollow-hours), in 3D. `tools/hollow_build.sh` builds it from its source
- **Hollow Night**: a small top-down edition of it
- **Hello Tandem**: the SDK sample

More come from the package server: `poj list`, `poj install snake`. The list is signed. [docs/POJ.md](docs/POJ.md)

How to write one: [docs/APP-FORMAT.md](docs/APP-FORMAT.md).

An app can also be a WASI program that draws with OpenGL ES 2 or WebGL 1, such as a game made with macroquad. The processor
runs its shaders, so 3D is slow. Sound, network and threads aren't there for apps yet.

## Linux, Windows and Mac programs

![A Windows program and a Mac program running in Tandem](docs/programs.png)

UEFI builds also run 64-bit Linux, Windows and Mac programs, including simple windowed Win32 and AppKit
ones. Put your own in `programs/mine/` and rebuild. What works and what doesn't:
[docs/PROGRAMS.md](docs/PROGRAMS.md).

**Java**: `java -jar FILE.jar` runs programs without windows, with the real OpenJDK 21. **Mac disk images**: click a `.dmg`. **Old games**: NES, Super
Nintendo and a Macintosh Plus in the [Arcade](docs/ARCADE.md). **As a server**: `serve` shows a folder to your network, also in a container:
[docs/SERVER.md](docs/SERVER.md). **Eilik**, the desk robot: [docs/EILIK.md](docs/EILIK.md).

**OpenGL 3.3 and Vulkan work for Windows programs, and Metal for Mac programs**, with shaders. The processor draws all of it, so it suits
small 3D programs. Clawd in Vulkan and Clawd in Metal are in the dock. See [docs/GRAPHICS.md](docs/GRAPHICS.md).

## Networking

Wired internet through Tandem's own TCP/IP stack, a text web browser with HTTPS, `ping`, `fetch` and more:
[docs/NETWORK.md](docs/NETWORK.md).

## Agent control

**Over the network:** Tandem broadcasts itself with Bonjour and speaks MCP, so agents like Claude Code can find it and
connect with nothing installed. Someone has to press Allow on Tandem's screen first. See [docs/AGENTS.md](docs/AGENTS.md).

![An agent asking for permission](docs/agent-ask.png)

**Over the serial port** (works everywhere, QEMU only on this computer):

Any agent that can open a TCP socket can drive the OS. QEMU maps COM1 to `127.0.0.1:4555`.

```bash
python3 tools/agentctl.py state
python3 tools/agentctl.py open terminal
python3 tools/agentctl.py type 'launchctl list\n'
python3 tools/agentctl.py read focused
python3 tools/agentctl.py screenshot shot.png
```

MCP server for Claude Code, Claude Desktop and other MCP agents:

```bash
claude mcp add tandem-os -- python3 "$PWD/tools/tandem_mcp.py"
```

Commands: `ping help state apps windows read open close focus move resize minimize maximize type key click mouse drag exec launcher style wallpaper say pet notify reboot poweroff`.
The full list is in `/Users/clawd/Documents/agents.txt` inside the OS.

## CCL, the Tandem UEFI bootloader

`ccl/` is our own UEFI bootloader (`BOOTX64.EFI`, about 34 KB, written from the UEFI spec with no EDK2 or
gnu-efi). It draws a graphical menu on the GOP framebuffer and boots:

1. **Tandem OS**: loads `\TANDEM\TK.BIN`, converts the UEFI memory map to E820, hands over the
   framebuffer and font, drops from 64-bit long mode to 32-bit protected mode (`ccl/tramp.asm`) and
   enters the TK kernel. Same kernel and desktop as the BIOS path.
2. **XNU**: loads the real Mach-O kernel from `\TANDEM\KERNEL`, places its segments, and builds
   what Apple's `boot.efi` would. That is `boot_args` v2, a flattened device tree (`/chosen` with a
   random seed, `/efi/platform` with the measured TSC frequency) and an EFI memory map with the
   kernel carved out. It then enters `pstart` in 32-bit mode with `boot_args` in EAX.

`./build.sh` now makes one hybrid ISO: BIOS machines boot TandemBoot, UEFI machines boot CCL
(`tools/isoefi.py` adds the second El Torito entry). `build/ccl-usb.img` is the FAT boot volume.

```bash
./run.sh --uefi        # QEMU with UEFI firmware -> CCL menu
```

Agents can pick an entry over the serial port: the firmware feeds COM1 into the keyboard, so send `1`, `2` or `3`.

### XNU bring-up status

XNU boots from CCL to about here:

- memory, zones and VM set up, CPU and APIC identified, scheduler and IPC subsystems running
- its first kernel thread starts (`kernel_bootstrap_thread`)

It then panics in `kmem_crypto_init`: it needs corecrypto, Apple's encryption module, which isn't part of the XNU source.
With a serial port the log goes there; without one (a Mac) it is on the screen.

Three small patches in `xnu/patches/tandem-xnu.patch` let XNU run here:

- `kalloc.c`: the list of zones for one size had 32 places, and a kernel without kexts needs 33. The last one landed
  on the zone counts next to it, so XNU made thousands of zones and wrote over `vm_pages`.
- `tsc.c` takes the TSC frequency from CCL (QEMU's clock MSRs read as zero).
- `kalloc.c` accepts a bare kernel instead of a Boot Kernel Collection.

QEMU needs `-cpu Haswell-noTSX,stepping=3` (XNU rejects pre-C0 Haswell); `run.sh --uefi` sets it.

Debugging tools:

- `tools/xnu_debug.py` boots XNU and shows the serial log, or the triple-fault state.
- `tools/xnu_gdbstub.py SYMBOL` stops at a kernel function and prints a symbolised backtrace.
- `tools/xnu_gdbstub.py --watch ADDR` logs every write to an address.

## Real XNU (second kernel), built from Apple's source

`xnu/build-xnu.sh` downloads Apple's open-source XNU (APSL 2.0) and its build dependencies
(dtrace CTF tools, AvailabilityVersions, libplatform, libdispatch/firehose) and builds an x86_64
RELEASE kernel against a private SDK copy, without touching Xcode. Output: `xnu/out/kernel.release.x86_64`
(Darwin Kernel Version 25.0.0, xnu-12377.1.9).

XNU includes a few Apple-internal library headers that aren't public: TrustCache, CodeSignature
entitlements, CoreEntitlements V2 and AppleFeatures. `xnu/stubs/` holds small stand-ins with only
the types and constants the x86_64 build needs. They contain no Apple code, and trust-cache
loading is a no-op.

Getting XNU all the way to userland also needs platform drivers, and the key x86 one,
AppleACPIPlatform, is closed source. So is the modern launchd: the last open release is launchd-842,
from 2013.

## Honest limits

- Tandem's own Mach/XNU *personality* is modelled on XNU's design; the real XNU kernel above is a separate binary.
- Tandem apps and daemons are built-in kernel tasks, scheduled cooperatively. Foreign programs run inside an interpreter, which also keeps them away from the kernel's memory.
- On real machines Tandem is UEFI-hosted: it uses the firmware's display, USB input, clock and serial drivers rather than its own.
- Files live in memory. They are kept only when Tandem is [installed on a disk](docs/INSTALL.md), up to 64 MB.
- Sound works with Intel HD Audio, the chip of most PCs, but not on Macs: [docs/SOUND.md](docs/SOUND.md). Wi-Fi works on one MacBook Pro model so far, with files from your own macOS: [docs/WIFI.md](docs/WIFI.md).
- `touchbar wake now` (T2 Macs) is an experiment. On a real MacBook it froze the keyboard and trackpad; since 1.2 Tandem gives them
  back to Apple's driver after 20 seconds without an answer. That is only tested against a pretend T2.
- Tandem's own folders can only be changed as [root](docs/POJ.md#root), but there is one user, and root protects files, not memory.
- No 3D drivers for any graphics card: the processor draws everything. `fps` shows how fast a 3D game runs.
- The antivirus, [Guard](docs/GUARD.md), only knows malware that is on its list.

## License

The letters are Geist and Geist Mono ([SIL Open Font License](third_party/geist/LICENSE.txt)). The names of graphics cards in `etc/gpus.txt`
come from the [PCI ID project](https://pci-ids.ucw.cz) (3-clause BSD License). The rest is
[MIT](LICENSE), except `xnu/patches/`, which changes Apple's XNU and is under the
[Apple Public Source License 2.0](https://opensource.org/license/apsl-2-0-php). Apple's sources aren't included;
`xnu/build-xnu.sh` downloads them.

Discs you build also contain things that aren't in this repository, each under its own terms: the font from QEMU's
VGA BIOS, your computer's list of certificate authorities, Go's runtime and, if you built it, XNU.

Tandem isn't connected to or endorsed by Anthropic, Apple, Microsoft, or the GNOME, KDE and Linux projects.
Their names belong to them.
