#!/bin/bash
# Tandem on the Mac mini M4, with Asahi Linux's installer (MIT) and boot files. EXPERIMENTAL.
cd "$(dirname "$0")" || exit 1
no() { echo; echo "  STOP: $1"; echo "  Nothing was changed."; echo; exit 1; }
[ "$(sysctl -n hw.target)" = J773gAP ] || no "this package is only for the Mac mini M4 (Mac16,10)."
export LC_ALL=en_US.UTF-8 LANG=en_US.UTF-8 DISTRO="Tandem OS" DISTRO_DOCS="https://tandem-os.jdj212223.workers.dev/docs"
unset EXPERT REPORT REPORT_TAG INSTALLER_DATA
export DYLD_LIBRARY_PATH=$PWD/Frameworks/Python.framework/Versions/Current/lib DYLD_FRAMEWORK_PATH=$PWD/Frameworks
export SSL_CERT_FILE=/etc/ssl/cert.pem PATH="$PWD/bin:/usr/bin:/bin:/usr/sbin:/sbin"
py=Frameworks/Python.framework/Versions/3.13/bin/python3.13
if [ "$1" = check ]; then exec $py dry.py; fi
[ "$(id -u)" = 0 ] || no "start it with sudo."
shasum -s -a 256 -c SUMS || no "a file of the package is damaged."
C=$(diskutil info -plist / | plutil -extract APFSContainerReference raw -)
free=$(( $(diskutil info -plist / | plutil -extract APFSContainerFree raw -) / 1000000000 ))
[ "$free" -ge 13 ] || no "the inside disk has $free GB free, this needs 13: 2.5 for Tandem, and 10 stay free for macOS."
lim=$(diskutil apfs resizeContainer "$C" limits -plist)
give=$(( ($(echo "$lim" | plutil -extract CurrentSize raw -) - $(echo "$lim" | plutil -extract MinimumSizePreferred raw -)) / 1000000 ))
[ "$give" -ge 2600 ] || no "macOS lets go of only $give MB of its disk now, Tandem needs 2600. Free up some more space."
last=$(tmutil latestbackup 2>/dev/null) && [ -n "$last" ] || no "no Time Machine backup found. Make one and leave its drive connected."
echo; echo "  Tandem OS for the Mac mini M4. NOBODY HAS EVER RUN THIS ON A REAL M4."
echo "  Newest backup: $last"
echo "  It shrinks macOS by about 2.5 GB, adds a small system named Tandem, and makes it the startup system."
echo "  macOS stays: hold the power button at startup to choose it."; echo
read -r -p "  Type GO TANDEM to continue: " a; [ "$a" = "GO TANDEM" ] || no "you didn't type GO TANDEM."
exec $py main.py
