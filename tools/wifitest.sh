#!/bin/bash
# Tests the Wi-Fi driver against a pretend chip, and checks that on a WPA2 network it still sends exactly the messages of the
# last version that worked on a real Mac. usage: tools/wifitest.sh [commit of that version]
cd "$(dirname "$0")/.." || exit 1; ok=${1:-e179be2}; T=$(mktemp -d); trap 'rm -r "$T"' EXIT; mkdir "$T/efi"
CC="cc -w -fsanitize=address,undefined -DWIFI_TEST"
$CC -Ikernel/efi -o "$T/all" tools/wifitest.c && "$T/all" wifi | grep -E "FAIL|failed" || exit 1
cp -r tools "$T/tools"; mkdir -p "$T/kernel/efi"; for f in wifi.c wifi.h; do git show "$ok:kernel/efi/$f" > "$T/kernel/efi/$f"; done
cp kernel/efi/wifitest.h "$T/kernel/efi/"
for v in old new; do
  d=$T; a=; [ $v = new ] && { d=.; a=", 0"; }
  { sed '/^int main(/,$d' "$d/tools/wifitest.c" | { [ $v = old ] && sed 's/check("the WPA3.*//' || cat; }
    echo "int main(int ac, char **av) { dir = av[1]; setvbuf(stdout, 0, _IONBF, 0); for (vers = 5; vers <= 7; vers++) for (hostidx = 0; hostidx < 2; hostidx++) { reset_all(\"M=HRPN V=m m=7.7\"); wifi_start(); wifi_scan(); wifi_join(\"Home\", 4, \"wrongpass\"$a); wifi_join(\"Home\", 4, \"sekretpw\"$a); echo(1514, 1); wifi_scan(); wifi_join(\"Home\", 4, \"sekretpw\"$a); wifi_join(\"Cafe Guest\", 10, \"\"$a); } return 0; }"; } > "$T/tools/m_$v.c"
  [ $v = new ] && cp kernel/efi/wifi.c kernel/efi/wifi.h "$T/kernel/efi/"
  (cd "$T" && $CC -Ikernel/efi -Itools -o "$v" "tools/m_$v.c") || exit 1
  WIFI_LOG=1 "$T/$v" "$PWD/wifi" | grep "^SENT" > "$T/$v.txt"
done
n=$(wc -l < "$T/old.txt"); [ "$n" -gt 50 ] && cmp "$T/old.txt" "$T/new.txt" && echo "WPA2: all $((n)) messages are the same as in $ok" || { echo "FAIL WPA2 messages changed since $ok"; diff "$T/old.txt" "$T/new.txt" | head; exit 1; }
