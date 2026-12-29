#!/bin/bash
# Tandem OS.app for Macs with Apple silicon, out of what ./build.sh made: build/Tandem OS.app and build/Tandem-OS-Mac.zip
set -euo pipefail; cd "$(dirname "$0")/.."; [ -f build/files.txt ] || { echo "run ./build.sh first"; exit 1; }; V=$(cat VERSION); A="build/Tandem OS.app"; rm -rf "$A"; mkdir -p "$A/Contents/MacOS" "$A/Contents/Resources" build/mac
printf 'wait 0\n' > build/mac/CCL.TXT; F=""; for f in $(cat build/files.txt); do case $f in *X64.EFI=*|TANDEM/TK.BIN=*|TANDEM/KERNEL=*) ;; *) F="$F $f" ;; esac; done             # nothing for Intel processors
python3 tools/mkfat.py build/mac/vol.img $F TANDEM/CCL.TXT=build/mac/CCL.TXT; python3 tools/mkgpt.py build/mac/vol.img "$A/Contents/Resources/tandem.img"; rm build/mac/vol.img
swiftc -O -target arm64-apple-macos13.0 -o "$A/Contents/MacOS/Tandem OS" mac/src/main.swift; cat > build/mac/icon.swift <<'S'
import Cocoa
let i = NSImage(size: NSSize(width: 1024, height: 1024)); i.lockFocus(); NSColor(red: 0.11, green: 0.1, blue: 0.16, alpha: 1).setFill(); NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824), xRadius: 185, yRadius: 185).fill()
NSColor(red: 0.85, green: 0.47, blue: 0.34, alpha: 1).setFill(); NSBezierPath(roundedRect: NSRect(x: 270, y: 420, width: 330, height: 330), xRadius: 80, yRadius: 80).fill(); NSColor(red: 0.98, green: 0.78, blue: 0.7, alpha: 0.88).setFill(); NSBezierPath(roundedRect: NSRect(x: 425, y: 275, width: 330, height: 330), xRadius: 80, yRadius: 80).fill(); i.unlockFocus()
let b = NSBitmapImageRep(data: i.tiffRepresentation!)!; b.size = NSSize(width: 1024, height: 1024); try! b.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
S
swift build/mac/icon.swift build/mac/icon.png; S=build/mac/icon.iconset; mkdir -p $S; for s in 16 32 128 256 512; do sips -z $s $s build/mac/icon.png --out $S/icon_${s}x$s.png > /dev/null; sips -z $((s*2)) $((s*2)) build/mac/icon.png --out $S/icon_${s}x$s@2x.png > /dev/null; done; iconutil -c icns -o "$A/Contents/Resources/icon.icns" $S
cat > "$A/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>CFBundleName</key><string>Tandem OS</string><key>CFBundleExecutable</key><string>Tandem OS</string><key>CFBundleIdentifier</key><string>io.github.jdj212223-ctrl.tandem-os</string><key>CFBundleIconFile</key><string>icon</string>
<key>CFBundlePackageType</key><string>APPL</string><key>CFBundleShortVersionString</key><string>$V</string><key>CFBundleVersion</key><string>$V</string><key>LSMinimumSystemVersion</key><string>13.0</string><key>NSHighResolutionCapable</key><true/></dict></plist>
P
codesign -f -s - --entitlements mac/entitlements.plist "$A"; rm -f build/Tandem-OS-Mac.zip; ditto -c -k --keepParent "$A" build/Tandem-OS-Mac.zip; du -sh "$A" build/Tandem-OS-Mac.zip
