#!/bin/bash
# The program programs/mac/metal.m draws one picture with Apple's Metal on this Mac and with Tandem's; then they are compared.
cd "$(dirname "$0")/../.."; O=build/gputest; mkdir -p $O; [ "$1" = quick ] || tools/compat-host/build.sh || exit 1
F="-O2 -fobjc-arc -mmacosx-version-min=11.0 -Wno-unused programs/mac/metal.m -framework Cocoa -framework Metal -framework MetalKit"
clang -arch arm64 $F -o $O/metal-arm & clang -arch x86_64 $F -o $O/metal-x86 & wait
$O/metal-arm --test > $O/a.raw; build/compat-host -ms 40000 $O/metal-x86 --test > $O/b.raw 2> $O/metal.log; echo "Tandem: exit $?"; grep -vE '^\[shot' $O/metal.log | tail -5; python3 tools/gputest/rawcmp.py $O/a.raw $O/b.raw 240 160 $O/metal.ppm
