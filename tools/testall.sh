#!/bin/bash
# Boot Tandem on five kinds of machine at once and run the checks on each. "testall.sh net" runs only the network checks, "testall.sh install" only installing,
# "testall.sh apps" only programs, apps and pointers;
# INTERNET=1 also tries real websites. Logs and screenshots: build/test/
cd "$(dirname "$0")/.."
rm -rf build/test; mkdir -p build/test build/nettest
if command -v go > /dev/null; then   # the network checks need test programs that aren't in the normal disc
  for t in linux:nettest-linux windows:nettest.exe darwin:nettest-mac; do (cd programs/go && CGO_ENABLED=0 GOOS=${t%%:*} GOARCH=amd64 go build -trimpath -ldflags "-s -w" -o ../../build/nettest/${t##*:} ./nettest) & done; wait
fi
one() {  # port mode test
  local n=${2#--}-$3 m=$2 t=$3; [ "$m" = bios ] && m=""; local d=build/test/$n; mkdir -p $d; export TANDEM_PORT=$1
  [ $t = agent ] && export TANDEM_L2=$(($1 + 5))
  [[ $t = install* || $t = update || $t = crash* ]] && local q= || { ./run.sh $m --headless > $d/qemu.log 2>&1 & local q=$!; }   # the install test starts its own
  echo "== $n" > $d/log
  case $t in
    prog) [ "$m" = --uefi ] && x=--agent-mouse || x=; python3 tools/progtest.py $d $x ;;
    app) [ -z "$m" ] && x=--bios || x=; python3 tools/apptest.py $d $x ;;
    net) x=; [ "$m" = --utm ] && { x=${INTERNET:+--internet}; }; case $m in --usb|--uefi) x=--slow ;; esac; python3 tools/nettest.py $d $x ;;
    install*) x=${t#install}; python3 tools/installtest.py $d $m ${x//-/ } ;;
    update) python3 tools/updatetest.py $d $m ;;
    crash*) python3 tools/crashtest.py $d ${m:---bios} ${t#crash} ;;
    agent) python3 tools/agentnettest.py $d ;;
    takeover) python3 tools/takeovertest.py $d ;;
    ptr) [ "$m" = --utm ] && x= || x=--no-rel; python3 tools/pointertest.py $x ;;
  esac >> $d/log 2>&1 || echo "FAILED: $n" >> $d/log
  [ -z "$q" ] || { kill $q; wait $q; } 2>/dev/null
}
# waves, so the computer is never overloaded: fast (hypervisor) machines, then emulated ones
[ -n "$1" ] && [ "$1" != apps ] || { one 4600 --utm ptr & one 4610 --utm prog & one 4620 --utm app & one 4630 --arm ptr & one 4640 --arm prog & wait; }
[ "$1" = net ] || [ "$1" = apps ] || { one 4700 --utm install & one 4710 --arm install & one 4720 --arm update & wait; one 4700 --usb install & one 4710 --uefi install & wait
  one 4700 --usb install-next & one 4710 --usb install-next-4096 & one 4720 --arm install-next & one 4730 --utm install-4096 & wait
  [ "$(uname)" = Darwin ] && one 4700 --usb install-mac; }
[ "$1" = install ] || {
[ "$1" = apps ] || {
one 4600 --usb crash & one 4610 --usb crashmem & one 4620 --arm crash & one 4630 --arm crashmem & one 4640 bios crash & wait
one 4600 --utm agent & one 4610 --arm agent & one 4620 --usb agent & wait
TANDEM_FWD=18080 one 4600 --utm net & one 4610 --arm net & wait
one 4600 --usb net & one 4610 --uefi net & wait; }
[ "$1" = net ] || {
one 4600 --usb ptr & one 4610 --usb prog & one 4620 --uefi prog & one 4630 --uefi app & one 4640 bios app & wait; }; }
grep -hE "^==|FAIL|PASS|ok  |Trace|Error|never|not start|stopped" build/test/*/log
! grep -qE "FAIL|Trace|never|not start" build/test/*/log
