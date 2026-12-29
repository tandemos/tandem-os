# The Rust half

New parts of Tandem are written in Rust, in `rust/`:

| Crate | What |
|---|---|
| `pc` | a PC in software: a processor with 16, 32 and 64 bits, VGA, BIOS, timers, keyboard, mouse, disks, and DOS. No `std`, no allocation |
| `tk` | what the C half can call: `kernel/pc.h` |
| `pctest` | runs `pc` on the computer you build on |

The rest of the kernel is still C. Pieces move over one at a time, each compared with what it replaces.

**How the processor is checked:** `chip` runs 1.75 million tests recorded from a real Intel 386
([SingleStepTests/80386](https://github.com/SingleStepTests/80386)). 142 differ, most of them corners where the 386 does something Intel doesn't document.
Protected mode, 64-bit mode and the number stack have no such tests: TempleOS, DOOM and others running on them is what we have. `dosfuzz` runs broken programs;
they may stop their PC, but nothing else.

Rust has to be installed with the targets `x86_64-unknown-uefi`, `aarch64-unknown-uefi` and `i686-unknown-linux-gnu`.

**Rattle**, Anthropic's language for proved programs, makes only programs for 64-bit Linux so far. Tandem runs such programs, but none is written in it yet.
