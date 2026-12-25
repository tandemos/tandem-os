# Installing Tandem on a disk

Started from a stick or disc, Tandem is **live**: it runs from memory, changes nothing on the computer, and forgets
everything when it restarts. **Install Tandem** (on the desktop) puts it on a disk. Then it starts without the stick
and keeps your files and settings.

![Choosing a disk](install.png)

1. Start Tandem from the stick and open **Install Tandem**.
2. Choose a disk. The list says what is on each one now.
3. Choose how:
   - **Install in free space** puts Tandem next to the systems that are there. See below for making the space.
   - **Erase and install**, after typing `ERASE`, takes the whole disk. **Everything on it is erased.**
4. Restart and take the stick out. To start Tandem next to another system:
   - Mac: hold Option while it starts and choose **EFI Boot**. If there are two, try both.
   - PC: open the boot menu (often F12, F11, F8 or Esc) and choose **Tandem OS**.

   Otherwise the computer starts what it always did.

A second USB stick works as the disk too, and leaves the computer's own drive alone. That's the safest way to try it.

## Next to macOS, Windows or Linux

**Have a backup first.** Changing partitions always carries some risk, and this hasn't been tried on a real computer yet.

Tandem needs 403 MB of *unused* space: not a partition, not an empty drive letter. Tandem never shrinks anything
itself, so make the space in the system that is there now:

- **macOS**: Disk Utility can't leave space unused, but Terminal can. `diskutil list internal` shows the size of
  the container, for example 500.0 GB on `disk0s2`. Make it 2 GB smaller: `diskutil apfs resizeContainer disk0s2 498g`.
  To undo it: `diskutil apfs resizeContainer disk0s2 0`.
- **Windows**: Disk Management, right-click C:, *Shrink Volume*, 1000 MB, and leave it "Unallocated". With BitLocker,
  have the recovery key at hand.

Tandem then adds two partitions there. It doesn't write to the others. The option isn't offered if the partition table
is damaged, or its two copies differ, or partitions overlap. On PCs it also adds "Tandem OS" to the end of the
firmware's boot list.

To remove Tandem: delete its two partitions (268 MB and 134 MB; on a Mac `diskutil eraseVolume free none disk0sN` for
each), then give the space back.

## What it does not do

- Make space, or move and resize partitions.
- Install on BIOS-only computers or Apple silicon Macs' internal drives.
- Change what starts by itself.

## Agents can't do it

Clicks and keys sent by an agent don't count in Install Tandem, neither for choosing a disk nor for typing `ERASE`
nor for the last button. A person has to be at the computer.

## Your files

- Saved a few seconds after they change, and when you restart or shut down from the menu. `sync` saves right away.
- Kept: everything outside `/System`, `/Applications`, `/Programs`, `/etc`, `/var`, `/dev` and `/tmp`, so your home
  folder and any folder you make in `/`. Also the desktop style, wallpaper, Clawd and which kernel runs apps.
- Up to 64 MB together. Over that, Tandem warns that it stopped saving.
- There are always two saves with checksums. If power fails during one, or one gets damaged, Tandem uses the other.
- Not encrypted.

To update: start from a stick with the new version, choose the same disk, and press **Update, keep files**.

`disks` in the Terminal lists the disks and says whether files are being kept.

## Try it in QEMU

```bash
./run.sh --utm --disk        # adds an empty disk, tandem-disk.img
./run.sh --utm --installed   # afterwards: starts from that disk
```

`tools/installtest.py` checks all of this in a virtual machine, including that other disks aren't touched. It hasn't
been tried on a real computer yet.

## On the disk

GPT, with two partitions of ours: a 256 MiB EFI System Partition, which is a copy of the volume Tandem started from,
and "Tandem files" (128 MiB, two slots). Disks with 512 and 4096-byte sectors both work; many internal SSDs are 4096,
those in T2 Macs among them. The code is in `kernel/efi/disk.c`.

## How much room is there?

The installer draws every disk: what belongs to macOS, Windows, Linux, Tandem or something else, and what belongs to nobody. It says how big the biggest
free stretch is, whether Tandem fits (it takes 403 MB), and how much stays free. In the Terminal, `diskutil list` and `df` say the same in words.
Neither changes anything.
