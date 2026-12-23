#!/bin/bash
# Puts this build of Tandem on a USB stick that already has Tandem (macOS). Everything else on that stick is replaced.
# usage: sudo tools/stick-update.sh     First saves the stick's hardware report, if there is one, as HARDWARE.TXT.
cd "$(dirname "$0")/.." || exit 1
[ "$(id -u)" = 0 ] || { echo "Run it with sudo."; exit 1; }
iso=build/tandem.iso; [ -s $iso ] || { echo "Build Tandem first: ./build.sh"; exit 1; }
found=
for d in $(diskutil list external physical | sed -n 's|^/dev/\(disk[0-9]*\) .*|\1|p'); do
  i=$(diskutil info "$d"); s=$(echo "$i" | sed -n 's/.*Disk Size:.*(\([0-9]*\) Bytes).*/\1/p')
  echo "$i" | grep -q "Protocol: *USB" && [ "${s:-0}" -gt 0 ] && [ "$s" -lt 140000000000 ] || continue      # never a big drive
  diskutil info "${d}s1" 2> /dev/null | grep -q "Volume Name: *CCL BOOT" || continue                        # only one that has Tandem
  diskutil info "${d}s2" > /dev/null 2>&1 && continue                                                       # and nothing else
  [ -z "$found" ] || { echo "More than one Tandem stick is plugged in."; exit 1; }
  found=$d; name=$(echo "$i" | sed -n 's/.*Media Name: *//p')
done
[ -n "$found" ] || { echo "No Tandem stick found."; exit 1; }
if diskutil mount readOnly "${found}s1" > /dev/null; then
  m=$(diskutil info "${found}s1" | sed -n 's/^ *Mount Point: *//p')
  [ -f "$m/TANDEM/HARDWARE.TXT" ] && cat "$m/TANDEM/HARDWARE.TXT" > HARDWARE.TXT && chmod 644 HARDWARE.TXT && echo "Saved the hardware report."
else echo "Couldn't open the stick to look for a hardware report. Close Fedora Media Writer and try again."; exit 1; fi
diskutil unmountDisk "$found" > /dev/null || { echo "macOS won't let go of the stick."; exit 1; }
echo "Writing Tandem $(cat VERSION) to $name ($found)..."
n=$(stat -f %z $iso)
dd if=$iso of="/dev/r$found" bs=1m conv=sync 2> /dev/null && sync && cmp -n "$n" $iso <(dd if="/dev/r$found" bs=1m count=$((n / 1048576 + 1)) 2> /dev/null); ok=$?
diskutil eject "$found"
[ $ok = 0 ] && echo "DONE: Tandem $(cat VERSION) is on the stick." || { echo "FAILED: try again, or write $iso with Fedora Media Writer."; exit 1; }
