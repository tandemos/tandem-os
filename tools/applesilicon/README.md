# Tandem from the power button, on Macs with Apple silicon

Apple's startup -> m1n1 -> U-Boot -> CCL -> Tandem. m1n1, U-Boot and the device trees are the work of the Asahi Linux project; U-Boot is under the GPL-2.0, and so are the two patches.

- In a virtual machine, Tandem starts from U-Boot: desktop, keyboard, network, and a USB mouse with `u-boot-mouse.patch`, which gives U-Boot an EFI pointer. Only mice whose first interface is a boot mouse: receivers that say they are a keyboard first don't work yet.
- `u-boot-m4.patch` teaches U-Boot the memory map of the M4 (t8132), taken from Asahi's device tree. **It compiles, and has never run on a Mac.**
- The package is m1n1 + the device tree of the Mac + U-Boot (gzip), one after the other. `VERSIONS` says which ones.
- `installer/` makes Asahi's installer accept the Mac mini M4 (firmware 15.6 for j773g). `install.sh check` fetches everything it would need and changes nothing: that passes. **The installation itself has never been done.** It wants a Time Machine backup and 13 GB free (2.5 for Tandem, 10 stay free for macOS), and ends with Tandem as the startup system.
- This U-Boot has no driver for the internal disk, on purpose: Tandem runs from a USB stick there and can't touch macOS.

Installing a first stage changes the disk's partitions and lowers the security of that one system. Only the owner of the Mac can do it, and should have a backup.
