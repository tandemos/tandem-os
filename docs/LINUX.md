# Linux in the boot menu

CCL can also start a Linux kernel, next to Tandem and XNU. **It is a system of its own: Tandem doesn't use it**, and doesn't get anything from it.

    tools/linux/get.sh          gets Alpine's unchanged kernel (Intel and ARM) and makes its first disk
    TANDEM_LINUX=1 ./build.sh

For now it ends in a shell (`reboot -f` goes back). The menu only shows Linux if its files are on the drive, and normal builds don't include them.
`tools/linuxtest.py --arm` (or `--uefi`) starts it in a virtual machine. It hasn't been tried on a real computer. Macs with a T2 chip need
drivers from the t2linux project for their keyboard, trackpad and Wi-Fi, which this kernel doesn't have.

The kernel is under the GPL-2.0. Whoever passes on a build that contains it has to offer its source too:
https://gitlab.alpinelinux.org/alpine/aports, folder `main/linux-lts`.
