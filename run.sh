#!/bin/bash
# Boot Tandem OS in QEMU. COM1 (agent port) -> tcp 127.0.0.1:4555, QEMU monitor -> tcp 127.0.0.1:4556.
#   ./run.sh              BIOS PC from the ISO: TandemBoot -> bare-metal TK
#   ./run.sh --uefi       UEFI PC from the ISO: CCL menu -> Tandem / legacy TK / XNU
#   ./run.sh --usb        UEFI PC booting the USB stick image with USB keyboard + mouse only
#                         (what a modern PC or Intel Mac looks like)
#   ./run.sh --arm        ARM64 UEFI machine (virt) booting the USB stick image; uses Apple's
#                         hypervisor on Apple silicon Macs, emulation elsewhere
#   ./run.sh --utm        the same machine UTM builds on an Apple silicon Mac: ISO on USB, NEC xHCI,
#                         tablet + mouse + keyboard, ramfb
#   TANDEM_STICK=build/tandem.iso uses the ISO as the USB stick with --usb and --arm
#   --disk                adds an empty 2 GB disk (tandem-disk.img) to install Tandem on; TANDEM_DISK=file picks another
#   --installed           starts from that disk instead of the ISO or stick
#   TANDEM_PORT=4600 uses ports 4600-4602 instead, so machines can run side by side
#   add --headless to run without a window (agents still see it via screenshots)
cd "$(dirname "$0")"
[ -f build/tandem.iso ] || ./build.sh
DISPLAY_OPT="-display cocoa"
[ "$(uname)" != "Darwin" ] && DISPLAY_OPT=""
MODE=bios
PORT=${TANDEM_PORT:-4555}   # several machines can run at once with different ports
for a in "$@"; do
  case "$a" in
    --headless) DISPLAY_OPT="-display none" ;;
    --uefi) MODE=uefi ;;
    --usb) MODE=usb ;;
    --arm) MODE=arm ;;
    --utm) MODE=utm ;;
    --disk) DISK=1 ;;
    --installed) DISK=1; INSTALLED=1 ;;
  esac
done
V=build/vars-$PORT-$MODE   # each kind of machine keeps its own firmware settings
AGENT=$((PORT == 4555 ? 4777 : PORT + 3))   # the agent port, on this computer only
UNET=hostfwd=tcp:127.0.0.1:$AGENT-:4777${TANDEM_FWD:+,hostfwd=tcp:127.0.0.1:$TANDEM_FWD-:8080}
NET=(-netdev user,id=n0,$UNET)
# TANDEM_L2=port: also copy raw network frames to and from UDP 127.0.0.1:port+1, for tests
[ -n "${TANDEM_L2:-}" ] && NET=(-netdev user,id=u0,net=10.0.9.0/24,restrict=on,$UNET -netdev hubport,id=n0,hubid=0 -netdev hubport,id=hu,hubid=0,netdev=u0
  -netdev dgram,id=d0,local.type=inet,local.host=127.0.0.1,local.port=$TANDEM_L2,remote.type=inet,remote.host=127.0.0.1,remote.port=$((TANDEM_L2 + 1)) -netdev hubport,id=hd,hubid=0,netdev=d0)
Q=$(dirname "$(dirname "$(command -v qemu-system-x86_64)")")/share/qemu
IO=(-serial tcp:127.0.0.1:$PORT,server,nowait -monitor tcp:127.0.0.1:$((PORT + 1)),server,nowait -qmp tcp:127.0.0.1:$((PORT + 2)),server,nowait -name "Tandem OS" $DISPLAY_OPT)
USBSTICK=(-device qemu-xhci,id=xhci -drive if=none,id=stick,format=raw,file=${TANDEM_STICK:-build/tandem-usb.img},snapshot=on
  -device usb-storage,bus=xhci.0,drive=stick,bootindex=0 -device usb-kbd,bus=xhci.0 -device usb-tablet,bus=xhci.0)

# A machine behind QEMU's network can't be heard outside it, so announce it on this Mac (and nowhere else)
if [ $MODE != bios ] && [ $PORT = 4555 ] && command -v dns-sd > /dev/null; then
  ( dns-sd -lo -R "Tandem OS (this Mac)" _mcp._tcp local $AGENT path=/mcp os=Tandem > /dev/null 2>&1 & d=$!
    while kill -0 $$ 2> /dev/null; do sleep 1; done; kill $d ) &
fi

# a disk to install on, or to start from. Writes to it are kept.
HD=()
if [ -n "${DISK:-}" ]; then
  IMG=${TANDEM_DISK:-tandem-disk.img}
  [ $MODE = bios ] && { echo "installing needs a UEFI machine: add --uefi, --usb, --arm or --utm"; exit 1; }
  [ -f "$IMG" ] || { [ -n "${INSTALLED:-}" ] && { echo "$IMG isn't there: install with --disk first"; exit 1; }; dd if=/dev/zero of="$IMG" bs=1 count=0 seek=2g 2> /dev/null; }
  BI=9; [ -n "${INSTALLED:-}" ] && { BI=0; }
  HD=(-drive "if=none,id=hd,format=raw,file=$IMG" -device "${TANDEM_DISKDEV:-nvme,serial=tandem},drive=hd$([ -n "${TANDEM_ORDER:-}" ] || echo ",bootindex=$BI")")   # TANDEM_ORDER=1: the firmware's own boot order decides
fi

case $MODE in
  bios)
    exec qemu-system-i386 -boot d -cdrom build/tandem.iso -m ${QEMU_MEM:-512} -vga std "${IO[@]}" ${QEMU_EXTRA:-} ;;
  uefi|usb)
    [ -f $V-x64.fd ] || cp "$Q/edk2-i386-vars.fd" $V-x64.fd
    MEDIA=(-drive if=none,media=cdrom,id=cd,file=build/tandem.iso,readonly=on -device ide-cd,drive=cd,bootindex=0)
    [ $MODE = usb ] && MEDIA=("${USBSTICK[@]}")
    [ -n "${INSTALLED:-}" ] && MEDIA=(-device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 -device usb-tablet,bus=xhci.0)
    # XNU only accepts Intel family-6 CPUs (Penryn..Comet Lake); Haswell C0 works under TCG.
    # 4 GiB because XNU expects Mac-sized RAM.
    exec qemu-system-x86_64 -machine pc -cpu ${QEMU_CPU:-Haswell-noTSX,stepping=3,+invtsc} -smp ${QEMU_SMP:-1} -m ${QEMU_MEM:-4096} -vga std \
      -drive if=pflash,format=raw,readonly=on,file="$Q/edk2-x86_64-code.fd" \
      -drive if=pflash,format=raw,file=$V-x64.fd "${MEDIA[@]}" "${HD[@]}" "${NET[@]}" -device e1000,netdev=n0 "${IO[@]}" ${QEMU_EXTRA:-} ;;
  arm)
    [ -n "${INSTALLED:-}" ] && USBSTICK=(-device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0 -device usb-tablet,bus=xhci.0)
    [ -f $V-arm.fd ] || cp "$Q/edk2-arm-vars.fd" $V-arm.fd
    exec qemu-system-aarch64 -machine virt -accel hvf -accel tcg -cpu max -smp 2 -m ${QEMU_MEM:-2048} \
      -drive if=pflash,format=raw,readonly=on,file="$Q/edk2-aarch64-code.fd" \
      -drive if=pflash,format=raw,file=$V-arm.fd \
      -device ramfb "${NET[@]}" -device virtio-net-pci,netdev=n0 "${USBSTICK[@]}" "${HD[@]}" "${IO[@]}" ${QEMU_EXTRA:-} ;;
  utm)
    CD=(-drive if=none,media=cdrom,id=cd,file=build/tandem.iso,readonly=on -device usb-storage,drive=cd,removable=true,bootindex=0,bus=usb-bus.0)
    [ -n "${INSTALLED:-}" ] && CD=()
    [ -f $V-arm.fd ] || cp "$Q/edk2-arm-vars.fd" $V-arm.fd
    exec qemu-system-aarch64 -machine virt,gic-version=3 -accel hvf -accel tcg -cpu max -smp 2 -m ${QEMU_MEM:-2048} \
      -drive if=pflash,format=raw,readonly=on,file="$Q/edk2-aarch64-code.fd" \
      -drive if=pflash,format=raw,file=$V-arm.fd -device ramfb \
      -device nec-usb-xhci,id=usb-bus,p2=8,p3=8 \
      "${CD[@]}" "${HD[@]}" \
      "${NET[@]}" -device virtio-net-pci,netdev=n0 -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
      -device usb-tablet,bus=usb-bus.0 -device usb-mouse,bus=usb-bus.0 -device usb-kbd,bus=usb-bus.0 \
      "${IO[@]}" ${QEMU_EXTRA:-} ;;
esac
