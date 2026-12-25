# Updates

**Settings > Updates** shows the version you have. A minute after getting online, and then once a day, Tandem asks
GitHub for the latest release of `tandemos/tandem-os`; the switch there turns that off. GitHub sees your IP address and
"TandemWeb" when it asks, nothing else.

If there is a newer version, press **Update**, then **Restart**:

- **Installed on a disk**: the new version replaces the old one. Your files and settings stay.
- **Started from a USB stick** with only Tandem on it: the stick is rewritten.
- **Started from a disc**: it can't be changed. Download the new `tandem.iso`.

Networking needs a cable, or one of the Macs in [WIFI.md](WIFI.md). Tandem 1.0 has no updater: write 1.1 to a stick by hand, and use **Update, keep files** in
Install Tandem if it is on a disk.

While it writes, a black screen lists every file of the new version: what it is (CCL, the TK kernels, XNU, Linux, Java, apps...), whether it is new,
changed or the same, and where the writing is. Up and down make the black lighter, for LCD screens on which real black looks patchy. Tandem can't tell by
itself which kind of screen you have.

**What is yours stays**: Wi-Fi files, CCL's settings, the agents you trust, and apps and programs on the drive that the new version doesn't have. A stick
has 12 MB to spare for them; what doesn't fit is counted on the screen, and has to be copied again.

## What is checked

- The connection to GitHub is HTTPS with certificates checked.
- The whole download is in memory, with the size and SHA-256 that GitHub gives for it, before anything is written.
  It isn't signed separately, so it is as trustworthy as the project's GitHub account.
- What is written is read back and compared.
- Agents can check for updates, but only a person can press **Update**.

Don't turn the computer off while it is writing (a few seconds). If that happens and Tandem doesn't start any more,
start from a stick and use **Update, keep files**.

An update installs the public version. If you built Tandem yourself with your own apps or programs, they aren't in it.

In the Terminal: `update` and `update check`.

## Making a release

Put the new number in `VERSION`, build, and create a GitHub release with the tag `v` + that number and `tandem.iso`
attached. `tools/updatetest.py` updates a pretend 0.9 in a virtual machine, also from a server that sends damaged,
cut-off and wrong files.
