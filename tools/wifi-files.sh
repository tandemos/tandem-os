#!/bin/bash
# Copies the Wi-Fi files Tandem needs from this Mac's own macOS into wifi/, for your own stick. They belong to Apple and
# Broadcom: don't share them, or an ISO made with them. wifi/ is ignored by git. See docs/WIFI.md.
cd "$(dirname "$0")/.." || exit 1
S=/usr/share/firmware/wifi/C-4364__s-B2; N=maui        # the 13-inch MacBook Pro of 2018 and 2019 with 4 ports
[ -f $S/$N.trx ] || { echo "This macOS doesn't have $S/$N.trx"; exit 1; }
mkdir -p wifi
cat $S/$N.trx > wifi/CHIP.TRX; cat $S/$N.clmb > wifi/CHIP.CLM; cat $S/$N.txcb > wifi/CHIP.TXC
for f in $S/P-${N}_M-*.txt; do                         # P-maui_M-HRPN_V-m__m-7.7.txt -> HRPN-m-7.7.TXT
  b=$(basename "$f" .txt); m=${b#*_M-}; m=${m%%_V-*}; v=${b#*_V-}; v=${v%%__m-*}; cat "$f" > "wifi/$m-$v-${b##*__m-}.TXT"
done
ls -l wifi
