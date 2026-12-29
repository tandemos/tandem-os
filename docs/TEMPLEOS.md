# TempleOS inside Tandem

TempleOS, the 64-bit system Terry A. Davis wrote on his own, runs inside Tandem next to TK, the Mach/XNU personality and Linux. It is in the public domain.

    kernels                              who is awake
    holyc "%d\n",6*7;                    TempleOS compiles and runs it, the answer comes back here
    temple                               its window
    temple status | temple stop

- It runs on a PC in software, written in Rust ([RUST.md](RUST.md)), and can't touch the real computer.
- It wakes up from a frozen picture of itself, taken after it had started once (`tools/temple.sh`), so it is there in a second.
- It takes 512 MB of memory while it is awake, and dozes when its window is closed and nobody asks it anything.
- A mistake in your HolyC comes back as TempleOS's own message.
- There is no sound, and nothing is kept: every time it wakes up it is the same as before.
