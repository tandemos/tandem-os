# Tandem from the power button, on Macs with Apple silicon

Apple's startup -> m1n1 -> U-Boot -> CCL -> Tandem. m1n1, U-Boot and the device trees are the work of the Asahi Linux project; U-Boot is under the GPL-2.0, and so are the two patches.

- In a virtual machine, Tandem starts from U-Boot: desktop, keyboard, network, and a USB mouse with `u-boot-mouse.patch`, which gives U-Boot an EFI pointer. Only mice whose first interface is a boot mouse: receivers that say they are a keyboard first don't work yet.
- `u-boot-m4.patch` teaches U-Boot the memory map of the M4 (t8132), taken from Asahi's device tree. **It compiles, and has never run on a Mac.**
- The package is m1n1 + the device tree of the Mac + U-Boot (gzip), one after the other. `VERSIONS` says which ones.
- Asahi's installer, which sets up the first stage, doesn't take M4 Macs yet.

Installing a first stage changes the disk's partitions and lowers the security of that one system. Only the owner of the Mac can do it, and should have a backup.
