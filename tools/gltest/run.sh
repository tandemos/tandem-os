#!/bin/bash
# Draws the test pictures with Tandem's OpenGL (a Windows program in the compat layer, running on this Mac) and with the Mac's own, and compares.
cd "$(dirname "$0")/../.."; O=build/gltest; mkdir -p $O; [ "$1" = quick ] || tools/compat-host/build.sh || exit 1
clang --target=x86_64-pc-windows-gnu -O2 -ffreestanding -fno-builtin -mno-stack-arg-probe -c tools/gltest/win.c -o $O/win.obj && tools/winlink.py $O/gltest.exe windows $O/win.obj && clang -O1 -w tools/gltest/mac.c -framework OpenGL -o $O/mac || exit 1
build/compat-host -ms 60000 $O/gltest.exe > $O/tandem.raw 2> $O/tandem.log; echo "tandem: exit $? $(tail -1 $O/tandem.log)"; $O/mac $2 > $O/mac.raw && python3 tools/gltest/compare.py $O
