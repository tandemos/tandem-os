# Tandem apps (`.tap`)

A Tandem app is one `.tap` file. Its program is **WebAssembly**, so the same file runs on every
Tandem build: x86-64 PCs, Intel Macs, ARM64 machines and Apple silicon. Tandem runs it in its own
interpreter (`kernel/wasm.c`), sandboxed:

- Memory is bounds-checked.
- A stuck app is stopped after a fuel budget instead of freezing the desktop.
- A crash shows in its window, not as a kernel panic.

The UEFI builds run apps. The legacy 32-bit bare-metal kernel doesn't.

## The package

```
"TAP1" | u32 file count | { u16 name length, name, u32 size, bytes } ...
```

| File | What it is |
|---|---|
| `manifest` | text, `key=value` per line: `id`, `name`, `version`, `author`, `color` (#hex), `window` (WxH), `description` |
| | `network=lan` lets a WASI + OpenGL program connect to computers on the local network (private addresses, ports from 1024), and to nothing else. Without that line it has no network. |
| | `network=example.com` lets a small app (C or Rust) talk to this one address over HTTPS and one WebSocket, and to nothing else: see *A connection* below. From 9.8.10 on |
| `app.wasm` | the program |
| `icon` | optional 48×48 pixels, u32 little-endian `0x00RRGGBB`, `0xFF00FF` = transparent |
| anything else | assets, readable with `t_asset("name", buf, max)` |

`tools/mktap.py` builds it from a folder. It turns `icon.txt` (16×16 pixel art) into the icon and
packs everything in `assets/`.

## Install

Put the `.tap` in `TANDEM/APPS/` on the boot volume, either on the USB stick or in the ISO's EFI image.
At boot Tandem installs every app it finds:

- the app appears in the dock and launcher, with its icon,
- a copy goes in `/Applications`,
- it opens like any built-in app and is launched through **launchd** or **tinit** (Settings > Apps run on),
- it shows up in Activity Monitor with its CPU time.

Agents can open it too: `python3 tools/agentctl.py open hollow`.

## Writing one (C)

```c
#include "tandem.h"

TEXPORT("start") void start(void) {          // once, when the app opens
    t_window(480, 300, "My app");
}
TEXPORT("frame") void frame(int dt_ms) {     // ~30 times a second: draw the whole canvas
    int ev[4];
    while (t_event(ev)) if (ev[0] == T_EV_KEY && ev[1] == ' ') t_say("Space!");
    t_clear(0x16141B);
    t_text(20, 20, "Hello, Tandem", 0xFFFFFF, 2);
}
```

```bash
sdk/build-app.sh apps/myapp        # -> build/apps/MYAPP.TAP  (./build.sh does all of apps/)
```

The folder needs `manifest` and `.c` files, and optionally `icon.txt` and `assets/`. Builds use
clang's `wasm32` target with no libc: `sdk/tlib.c` supplies `memcpy`, `strlen`, `t_fmt` (printf-like),
`t_sin`, `t_cos`, `t_sqrt` and random helpers.

## The API (`sdk/tandem.h`)

| Area | Calls |
|---|---|
| Window | `t_window(w, h, title)`, `t_width()`, `t_height()` |
| Drawing | `t_clear`, `t_rect`, `t_rect_a` (alpha), `t_rrect`, `t_circle`, `t_line`, `t_text` (8×16 font, scalable), `t_text_w`, `t_blit` (pixel art from memory, `0xFF00FF` = transparent), `t_light` (darkness with a soft light circle) |
| Input | `t_event(ev)` (key `T_EV_KEY`, click `T_EV_CLICK`, mouse move `T_EV_MOVE`), `t_key(code)` (is it held), `t_mouse(xyb)` |
| System | `t_ms`, `t_rand`, `t_say` (Clawd says it), `t_notify`, `t_log` |
| Files | `t_asset` (your package), `t_save` / `t_load` (your folder in `/Users/clawd/Documents`), `t_quit` |

Key codes: `'a'`-`'z'`, `'0'`-`'9'`, `' '`, `T_ENTER`, `T_ESC`, `T_UP/DOWN/LEFT/RIGHT`, `T_F1`.

On UEFI machines the keyboard reports presses, not releases. So `t_key` counts a key as held for a
moment after each press, and keeps it held while the key auto-repeats.

## Included apps

| App | Folder | What it is |
|---|---|---|
| **The Last Captcha** | `apps/captcha` | Everyone on Earth is an AI, except you. Clawd's computer in it is real: it connects to the Claude on your Mac. `tools/captcha_build.sh` builds it from its source |
| **Hollow Hours** | `apps/hollow` | One night in the cozy house, after the Hollow Hours horror game. Find 4 fuses before 6 AM. Has the cast (the Claude family is always friendly), the fear / discomfort / liminality meters, Brave / Normal and the panic key. The AIs speak scripted lines; Tandem has no network. |
| **Snow World** | `apps/snowworld` | The ski game of the iPhone and Mac app: the same mountain, 25 runs and physics, with a small 3D engine of its own on top of `t_blit`. `tools/snowworld/run.sh` skis every run and times it in the WebAssembly engine |
| **Prop Hunt** | `apps/prophunt` | Hide inside an AI and answer in its voice, or find the one who is a fake. Written lines, no network. `tools/prophunt/run.sh` plays it a few thousand times and tries the finished file in the WebAssembly engine |
| **Hello Tandem** | `apps/hello` | The SDK sample: drawing, keys, clicks, saving, Clawd. |

## Rust

Apps can also be written in Rust (`#![no_std]`, `wasm32-unknown-unknown`) by declaring the same
imports with `#[link(wasm_import_module = "tandem")]`. That target isn't installed on this machine yet:
`rustup target add wasm32-unknown-unknown`.

## Trying an app without a restart

`install /tmp/app.tap` in the Terminal adds an app while Tandem runs, or replaces its older version. Get the file onto Tandem with
`fetch -o /tmp/app.tap http://...`. It is gone after a restart; apps that stay are in `TANDEM/APPS` on the drive. Guard checks it first.

## A connection

An app with `network=example.com` in its manifest reaches that address through `t_asset`, so it still starts on an older Tandem, where all of these answer -1:

| Call | What it does |
|---|---|
| `t_asset("@net:ok", b, 0)` | 1 when there is a connection to use |
| `t_asset("@net:post", b, n)` | `PATH\nKEY\nBODY`: a POST request; KEY goes along as `Authorization: Bearer`, and may be empty |
| `t_asset("@net:ws", b, n)` | `PATH\nKEY`: opens the WebSocket, and closes the one before |
| `t_asset("@net:send", b, n)` | a line of text into the WebSocket |
| `t_asset("@net:recv", b, max)` | the next piece of news, 0 when there is none: `R 200 body`, `O ` (open), `M text`, `C ` (closed) |
| `t_asset("@net:close", b, 0)` | closes it |

`/Programs/fetch -line` does the talking, with the certificates checked. In a browser `sdk/player.html` does it; the key travels as the protocol name `key.KEY` there.
Example: `apps/snowworld/net.h`. Tests: `tools/snowworld/people.mjs`.
