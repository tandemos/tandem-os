# Firefox

The real Firefox (ESR), not Tandem's own browser. It is a Linux program, so Tandem starts a small Linux for it in a virtual machine that Tandem runs itself, on the processor's own support for that (Intel VT-x).

**This is an experiment.** Firefox has been seen drawing its window in Tandem's virtual machine, on a pretend PC. The whole of it, inside Tandem and on a real computer, had not been tried when it was published. It may not start, and it may freeze the computer. Save your work first.

## What it needs
- An Intel processor with VT-x switched on (`hardware` says so), and at least two cores. Without VT-x the app doesn't show up.
- About 1.5 GB of free memory, and the internet.

## Starting it
Open **Firefox**. It asks for its files, 262 MB from GitHub, checked against fingerprints built into Tandem.

- **Download and keep**, on an installed Tandem with at least 336 MB of *unused* space on its drive: Tandem adds a third partition there, "Tandem Firefox", and puts the files into it. Nothing that is on the drive is moved or written to; only the partition table changes, its backup copy first. Only a person can press it, not an agent. Have a backup anyway, as with any change to partitions. Updates leave Firefox where it is. To remove it, delete that partition.
- **Until I restart**: the files stay in memory only. Without unused space, or on a USB stick, this is the only choice.

## What to know
- What Firefox writes (history, logins, downloads) is gone when its window closes.
- It can't reach Tandem's files.
- No sound, no right click and no mouse wheel yet. The keyboard is a US one.
- While it runs, it has some of the processor cores and the memory.

It is Alpine Linux's build. Neither Mozilla nor Alpine made or checked this. [Every package, its licence and its source](FIREFOX-LICENSES.txt); how the files are made: `tools/vmx`.
