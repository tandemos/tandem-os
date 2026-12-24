#!/bin/bash
# For computers with Secure Boot on: gets Debian's shim, which Microsoft signed, and makes our own key once. usage: tools/secureboot/get.sh KEYFOLDER
# Then build with TANDEM_SIGN=KEYFOLDER. The key stays out of the repository: whoever has it can sign things that computers trusting Tandem will start.
set -euo pipefail
cd "$(dirname "$0")/../.."; K="${1:?folder for the key}"; B=https://deb.debian.org/debian; mkdir -p shim "$K"; T=$(mktemp -d build/shim.XXXX)
for a in amd64:x64 arm64:aa64; do
  A=${a%%:*}; S=${a##*:}; curl -fsS $B/dists/sid/main/binary-$A/Packages.xz | xz -dc > "$T/p"
  for p in shim-signed shim-helpers-$A-signed; do
    read -r f h <<< "$(awk -v p="$p" '/^Package: /{q=($2==p)} q&&/^Filename:/{f=$2} q&&/^SHA256:/{print f,$2; exit}' "$T/p")"
    curl -fsS -o "$T/d.deb" "$B/$f"; echo "$h  $T/d.deb" | shasum -a 256 -c - > /dev/null; echo "$f"; (cd "$T" && ar x d.deb && tar xf data.tar.*); rm -f "$T"/data.tar.* "$T"/control.tar.*
  done
  cp "$T/usr/lib/shim/shim$S.efi.signed" shim/shim$S.efi; cp "$T/usr/lib/shim/mm$S.efi.signed" shim/mm$S.efi
done
[ -f "$K/secureboot.key" ] || { (umask 077; openssl req -new -x509 -newkey rsa:2048 -nodes -sha256 -days 7300 -subj "/CN=Tandem OS Secure Boot/" -keyout "$K/secureboot.key" -out "$K/secureboot.crt" 2> /dev/null); echo "made a new key in $K"; }
openssl x509 -in "$K/secureboot.crt" -outform DER -out "$K/TANDEM.CER"; ls -la shim
