# Running Linux, Windows and Mac programs

Tandem runs 64-bit Intel/AMD programs made for Linux (ELF), Windows (PE) and macOS (Mach-O), on both
the x86-64 and the ARM64 build. It has its own x86-64 CPU interpreter and its own versions of the
system calls and libraries, so there is no Linux, Wine or Apple code involved.

## Add your own

Put files or `.app` folders in `programs/mine/`, then build and boot again. They show up in
`/Programs` inside Tandem.

```bash
./build.sh
```

Ways to start one:

- **Files** → Programs → click it (L, W and M badges show what kind it is)
- **Terminal**: `run hello.exe`, `hello-linux --help`, or `./file` in the current folder
- **Agents**: `exec run hello.exe` returns the output

## What works

| | Works | Doesn't |
|---|---|---|
| Linux | static programs (Go, musl, plain C): files, threads, signals, epoll, terminal control | programs that need shared libraries (unless you add them), X11/Wayland windows, starting other programs |
| Windows | console programs, and windows made with user32/gdi32: buttons, text boxes, lists, dialogs, painting; [OpenGL 3.3 and Vulkan](GRAPHICS.md) | .NET, DirectX, C++ exceptions, extra DLL files, menus and icons (accepted, not drawn) |
| Mac | command-line programs, Objective-C with ARC and blocks, a basic AppKit (windows, buttons, sliders, text fields, alerts, drawing, timers), [Metal](GRAPHICS.md) with shaders as text | Swift, Interface Builder files, images, most of Cocoa's thousands of classes |

Sockets work (IPv4). These programs get no sound, 32-bit and ARM-only programs
don't run, and AVX isn't supported. Big commercial apps (browsers, Office, Photoshop, games) will not run.
A program that needs something missing stops with a message that names it.

The interpreter is much slower than the real CPU. x87 (`long double`) maths uses 64-bit precision, so
its last digit can differ.

Mac programs run on this layer, not on the XNU kernel in `xnu/`: XNU still panics during its own start-up,
and it wouldn't bring Cocoa, which Apple doesn't publish.

## Samples (`programs/`)

Paint (Windows, C), Clawd in Vulkan (Windows, C), Clawd in Metal (Mac, Objective-C), Bubbles (Mac, Objective-C), Life (Linux, C, no libraries), and `hello-linux`,
`hello.exe` and `hello-mac`, which are one Go file built three times.

## Code and tests

`kernel/compat/`: `x64.c` CPU, `mem.c` memory, `guest.c` threads and files, `libc.c` C library,
`linux.c`, `win.c` + `winui.c`, `mac.c` + `cocoa.c`, `gui.c` windows, `gpu.c` and friends for [3D](GRAPHICS.md), `run.c` processes.

```bash
tools/compat-host/build.sh && build/compat-host build/programs/hello.exe   # same code as a Mac command, for quick tests
tools/testall.sh                                                          # boots five kinds of machine and checks each
```

## JavaScript in Web

Web shows pages as they look ([WEB.md](WEB.md)) and runs their scripts, with [goja](https://github.com/dop251/goja) as the engine and our own document, window and element objects
(`programs/go/fetch/js.go`, `prelude.js`). Buttons and everything else that listens for clicks become links. Scripts get 12 seconds, may
only load data from the page's own site, and run inside `/Programs/fetch`, so they can't touch the system.

Not there: typing into fields, pictures, CSS layout, modules (`type="module"`), cookies and logins. Big web apps won't work.

## Mac disk images

Click a `.dmg`, or type `open FILE.dmg`: what is in it appears in `/Volumes`, and `eject NAME` takes it away. HFS+ and APFS, unpacked, zlib, bzip2, LZFSE
and ADC. Not encrypted ones, and not LZMA. Everything is copied into memory, so a very big image comes in only partly, and Tandem says so. Only simple Mac
programs run, see above. `tools/dmgtest/run.sh` makes ten kinds with macOS and compares every file.

Java programs: [LINUX.md](LINUX.md). Games: [ARCADE.md](ARCADE.md).
