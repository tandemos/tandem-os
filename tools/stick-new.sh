#!/bin/bash
# Puts build/tandem.iso on a USB stick that doesn't have Tandem yet. EVERYTHING ON THE STICK IS ERASED. It asks first, and never touches a drive of 140 GB or more.
# usage: sudo tools/stick-new.sh        (a stick that has Tandem: tools/stick-update.sh)
cd "$(dirname "$0")/.." || exit 1
[ "$(id -u)" = 0 ] || { echo "Run it with sudo."; exit 1; }
iso=build/tandem.iso; [ -s $iso ] || { echo "Build Tandem first: ./build.sh"; exit 1; }; n=$(stat -f%z $iso)
ok() { local i; i=$(diskutil info "$1" 2>/dev/null) || return 1; s=$(echo "$i" | sed -n 's/.*Disk Size:.*(\([0-9]*\) Bytes).*/\1/p'); name=$(echo "$i" | sed -n 's/.*Media Name: *//p')
  echo "$i" | grep -q "Protocol: *USB" && echo "$i" | grep -q "Device Location: *External" && echo "$i" | grep -q "Removable Media: *Removable" && [ "${s:-0}" -gt "$n" ] && [ "$s" -lt 140000000000 ]; }
found=; for d in $(diskutil list external physical | sed -n 's|^/dev/\(disk[0-9]*\) .*|\1|p'); do ok "$d" || continue; [ -z "$found" ] || { echo "More than one USB stick is plugged in. Leave only the one for Tandem."; exit 1; }; found=$d; size=$s; what=$name; done
[ -n "$found" ] || { echo "No USB stick found."; exit 1; }
echo "Stick: $what, $((size / 1000000000)) GB"; diskutil list "$found"; echo "Tandem $(cat VERSION) goes on it. EVERYTHING on this stick will be gone for good."
read -r -p "Type ERASE to go on: " a; [ "$a" = ERASE ] || { echo "Nothing was changed."; exit 1; }
ok "$found" && [ "$s" = "$size" ] && [ "$name" = "$what" ] || { echo "The stick changed in the meantime. Nothing was written."; exit 1; }
diskutil unmountDisk "$found" || exit 1; echo "Writing..."; dd if=$iso of="/dev/r$found" bs=1m || { echo "Writing failed."; exit 1; }; sync
echo "Checking..."; if cmp -s <(dd if="/dev/r$found" bs=1m count=$(((n + 1048575) / 1048576)) 2>/dev/null | head -c "$n") $iso; then diskutil eject "$found"; echo "Done: Tandem $(cat VERSION) is on the stick, and every byte was checked."; else echo "What is on the stick isn't what was written. Try again, or another stick."; exit 1; fi
