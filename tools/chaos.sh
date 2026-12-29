#!/bin/bash
# The chaos box: a Tandem in a virtual machine (QEMU) where rm -rf / is real. It deletes its own kernel and restarts into a bootloader with nobody but Clawd.
# Nothing outside the window can be hurt: the virtual stick forgets everything when the window closes. Run it again for a fresh one. Needs a Mac with Apple silicon.
# usage: tools/chaos.sh [build] [--headless]      build: make it again after changes. CHAOS=folder: where its own copy of the source lives
set -e; cd "$(dirname "$0")/.."; C=${CHAOS:-../tandem-chaos}; M=
if [ "$1" = build ] || [ ! -f "$C/build/tandem-usb.img" ]; then
  [ "$1" = build ] && shift
  echo "Building a Tandem that can be destroyed..."; mkdir -p "$C"; rsync -a --delete --exclude .git --exclude /website --exclude /build/test --exclude /rust/web/target "$PWD/" "$C/"
  (cd "$C" && env -u TANDEM_EXTRA -u TANDEM_SIGN TANDEM_DEFS=-DTANDEM_CHAOS ./build.sh > build.log 2>&1) || { tail "$C/build.log"; rm -f "$C/build/tandem-usb.img"; exit 1; }
fi
[ "$1" = build-only ] && exit
cd "$C"; [ -n "$NORESCUE" ] || export QEMU_EXTRA="${QEMU_EXTRA:-} -drive if=none,id=rescue,format=raw,file=build/tandem-usb.img,snapshot=on -device usb-storage,bus=xhci.0,drive=rescue"      # a second stick with a whole Tandem, for "Put Tandem back"
case " $* " in *" --headless "*) ;; *) export QEMU_EXTRA="${QEMU_EXTRA:-} -audiodev coreaudio,id=snd -device intel-hda -device hda-output,audiodev=snd" ;; esac      # sound, through the Mac
export TANDEM_PORT=${TANDEM_PORT:-4560}; exec ./run.sh --arm "$@"
