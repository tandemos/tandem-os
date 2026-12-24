#!/bin/bash
# programs/win/vulkan.c draws one picture with MoltenVK (real Vulkan on this Mac's graphics chip) and, as a Windows program, with Tandem's Vulkan; then they are compared.
# vk.sh shaders  makes programs/win/vulkan-shaders.h anew (needs cargo).
cd "$(dirname "$0")/../.."; O=build/gputest; mkdir -p $O; D=programs/win
if [ "$1" = shaders ]; then (cd tools/gputest/naga && CARGO_TARGET_DIR=$PWD/../../../$O/cargo cargo build -q --release --offline) && $O/cargo/release/shaders $D/vulkan.wgsl $O/vk && python3 -c "
import struct; d = open('$O/vk.spv', 'rb').read(); w = struct.unpack('<%dI' % (len(d) // 4), d)
open('$D/vulkan-shaders.h', 'w').write('/* vulkan.wgsl as SPIR-V: tools/gputest/vk.sh shaders */\nstatic const unsigned int SHADERS[] = {\n' + '\n'.join(' '.join('0x%x,' % x for x in w[i:i + 24]) for i in range(0, len(w), 24)) + '\n};\n')" || exit 1; fi
[ "$1" = quick ] || tools/compat-host/build.sh || exit 1
clang --target=x86_64-pc-windows-gnu -O2 -std=gnu11 -w -ffreestanding -fno-builtin -mno-stack-arg-probe -c $D/vulkan.c -o $O/vk.obj && tools/winlink.py $O/vk.exe windows $O/vk.obj || exit 1
M=$(ls /opt/homebrew/lib/libMoltenVK.dylib /usr/local/lib/libMoltenVK.dylib 2>/dev/null | head -1); [ -n "$M" ] || { echo "no MoltenVK here: nothing to compare with"; exit 0; }
clang -O1 -std=gnu11 -w -DTEST_MAC $D/vulkan.c $M -Wl,-rpath,$(dirname $M) -o $O/vk-mac && $O/vk-mac > $O/va.raw 2> $O/vkmac.log || { tail -3 $O/vkmac.log; exit 1; }
build/compat-host -ms 40000 $O/vk.exe --test > $O/vb.raw 2> $O/vk.log; echo "Tandem: exit $?"; tail -5 $O/vk.log; python3 tools/gputest/rawcmp.py $O/va.raw $O/vb.raw 240 160 $O/vk.ppm
