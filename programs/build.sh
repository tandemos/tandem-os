#!/bin/bash
# Build the sample Linux, Windows and Mac programs into build/programs/ (copied to /Programs in Tandem).
# Samples whose compiler isn't installed are skipped.
set -euo pipefail
cd "$(dirname "$0")"
O=../build/programs; T=../build/obj/programs; rm -rf $O; mkdir -p $O $T
: > $O/Dock.txt
dock() { echo "$1" >> $O/Dock.txt; }
clang --target=x86_64-pc-windows-gnu -O2 -ffreestanding -fno-builtin -mno-stack-arg-probe -c win/paint.c -o $T/paint.obj
../tools/winlink.py $O/Paint.exe windows $T/paint.obj && dock "Paint.exe|Paint (Windows)|paint|2F7DD1"
clang --target=x86_64-pc-windows-gnu -O2 -ffreestanding -fno-builtin -mno-stack-arg-probe -c win/clawd3d.c -o $T/clawd3d.obj
../tools/winlink.py $O/Clawd3D.exe windows $T/clawd3d.obj && dock "Clawd3D.exe|Clawd 3D (Windows)|clawd3d|C4593A"
clang --target=x86_64-pc-windows-gnu -O2 -std=gnu11 -w -ffreestanding -fno-builtin -mno-stack-arg-probe -c win/vulkan.c -o $T/vulkan.obj
../tools/winlink.py $O/Vulkan.exe windows $T/vulkan.obj && dock "Vulkan.exe|Clawd in Vulkan (Windows)|vulkan|6B4FB8"
if [ "$(uname)" = Darwin ]; then
  MC="clang -arch x86_64 -O2 -fobjc-arc -mmacosx-version-min=11.0 -Wno-unused"
  mkdir -p $O/Bubbles.app/Contents/MacOS
  $MC mac/bubbles.m -framework Cocoa -o $O/Bubbles.app/Contents/MacOS/Bubbles && dock "Bubbles.app|Bubbles (Mac)|bubbles|4A6FC4"
  printf '<?xml version="1.0"?><plist version="1.0"><dict><key>CFBundleExecutable</key><string>Bubbles</string><key>CFBundleName</key><string>Bubbles</string></dict></plist>\n' > $O/Bubbles.app/Contents/Info.plist
  mkdir -p $O/Metal.app/Contents/MacOS
  $MC mac/metal.m -framework Cocoa -framework Metal -framework MetalKit -o $O/Metal.app/Contents/MacOS/Metal && dock "Metal.app|Clawd in Metal (Mac)|metal|E0A030"
  printf '<?xml version="1.0"?><plist version="1.0"><dict><key>CFBundleExecutable</key><string>Metal</string><key>CFBundleName</key><string>Metal</string></dict></plist>\n' > $O/Metal.app/Contents/Info.plist
  $MC mac/objc.m -framework Foundation -o $T/objctest
fi
clang --target=x86_64-unknown-linux-gnu -O2 -ffreestanding -fno-builtin -fno-stack-protector -fno-pic -mcmodel=small -c linux/life.c -o $T/life.o
../tools/lld.sh gnu -m elf_x86_64 -static -e _start $T/life.o -o $O/life && dock "life|Life (Linux)|life|3A7D54"
if command -v go > /dev/null; then
  pids=()
  (cd go && CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags "-s -w -X main.version=${TANDEM_VERSION:-$(cat ../../VERSION)}${TANDEM_UPDATE_API:+ -X main.api=$TANDEM_UPDATE_API}${TANDEM_POJ:+ -X main.pojurl=$TANDEM_POJ}" -o ../$O/fetch ./fetch) & pids+=($!)
  for t in linux:hello-linux windows:hello.exe darwin:hello-mac; do
    (cd go && CGO_ENABLED=0 GOOS=${t%%:*} GOARCH=amd64 go build -trimpath -ldflags "-s -w" -o ../$O/${t##*:} .) & pids+=($!)
  done
  for p in "${pids[@]}"; do wait $p; done
fi
