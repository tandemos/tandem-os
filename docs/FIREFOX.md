# Firefox

The real Firefox (ESR), not Tandem's own browser. It is a Linux program, so Tandem starts a small Linux for it in a virtual machine that Tandem runs itself, on the processor's own support for that (Intel VT-x).

**This is an experiment.** Firefox has been seen drawing its window in Tandem's virtual machine, on a pretend PC. The whole of it, inside Tandem and on a real computer, had not been tried when it was published. It may not start, and it may freeze the computer. Save your work first.

## What it needs
- An Intel processor with VT-x switched on (`hardware` says so), and at least two cores. Without VT-x the app doesn't show up.
- About 1.5 GB of free memory, and the internet.

## Starting it
Open **Firefox** and press **Download**: 262 MB from GitHub, checked against fingerprints built into Tandem. The files stay in memory, so after a restart they are downloaded again. To keep them, copy `VMLINUZ`, `INITRD.GZ` and `ROOT.SQF` from the [release](https://github.com/tandemos/tandem-os/releases/tag/firefox-1) to `\TANDEM\FOX` on the drive Tandem starts from.

## What to know
- What Firefox writes (history, logins, downloads) is gone when its window closes.
- It can't reach Tandem's files.
- No sound, no right click and no mouse wheel yet. The keyboard is a US one.
- While it runs, it has some of the processor cores and the memory.

It is Alpine Linux's build. Neither Mozilla nor Alpine made or checked this. [Every package, its licence and its source](FIREFOX-LICENSES.txt); how the files are made: `tools/vmx`.
