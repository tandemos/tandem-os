#!/bin/bash
# Build Apple's open-source XNU kernel (x86_64, RELEASE) from source on macOS + Xcode,
# for Tandem OS's second kernel. Sources: github.com/apple-oss-distributions (APSL 2.0).
# Result: out/kernel.release.x86_64. Nothing is installed into Xcode; a private SDK copy is used.
set -euo pipefail
X="$(cd "$(dirname "$0")" && pwd)"; SRC=$X/src; B=$X/build; S=$B/MacOSX.sdk
mkdir -p "$SRC" "$B" "$X/out"

# 1. Sources
cd "$SRC"
for r in xnu dtrace AvailabilityVersions libplatform libdispatch; do
  [ -d $r ] || git clone --depth 1 https://github.com/apple-oss-distributions/$r.git
done

# 2. Private SDK copy + AvailabilityVersions scripts
[ -d "$S" ] || ditto "$(xcrun --sdk macosx --show-sdk-path)" "$S"
mkdir -p "$S/usr/local/libexec"
cp AvailabilityVersions/availability.pl AvailabilityVersions/availability AvailabilityVersions/availability.dsl "$S/usr/local/libexec/"

# 3. CTF tools from dtrace
(cd dtrace && xcodebuild install -sdk macosx -target ctfconvert -target ctfdump -target ctfmerge ARCHS=arm64 \
  SRCROOT=$PWD OBJROOT=$B/dtrace.obj SYMROOT=$B/dtrace.sym DSTROOT=$B/dtrace.dst CODE_SIGNING_ALLOWED=NO >/dev/null)

# 4. make wrapper (SDK path overrides xcrun can't resolve for an out-of-Xcode SDK)
cat > "$B/xnu-make.sh" <<EOF
#!/bin/bash
exec make SDKROOT_RESOLVED=$S SDKVERSION=$(xcrun --sdk macosx --show-sdk-version) PLATFORM=MacOSX \\
  PLATFORMPATH=$(xcrun --sdk macosx --show-sdk-platform-path) RC_DARWIN_KERNEL_VERSION=25.0.0 \\
  ARCH_CONFIGS=X86_64 KERNEL_CONFIGS=RELEASE BUILD_WERROR=0 \\
  CTFCONVERT=$B/dtrace.dst/usr/local/bin/ctfconvert CTFMERGE=$B/dtrace.dst/usr/local/bin/ctfmerge \\
  CTFDUMP=$B/dtrace.dst/usr/local/bin/ctfdump "\$@"
EOF
chmod +x "$B/xnu-make.sh"

# 5. xnu headers, libplatform private headers, stub headers for Apple-internal libraries
(cd xnu && "$B/xnu-make.sh" OBJROOT=$B/xnu.hdrs.obj SYMROOT=$B/xnu.hdrs.sym DSTROOT=$B/xnu.hdrs.dst installhdrs -j8 >/dev/null)
ditto "$B/xnu.hdrs.dst" "$S"
ditto libplatform/private "$S/usr/local/include"
ditto "$X/stubs/usr/local/include" "$S/usr/local/include"
P=$S/System/Library/Frameworks/Kernel.framework/Versions/A/PrivateHeaders
mkdir -p "$P/platform" && ditto "$X/stubs/PrivateHeaders" "$P"

# 6. libfirehose_kernel from libdispatch
(cd libdispatch && xcodebuild install -sdk macosx -target libfirehose_kernel ARCHS=x86_64 VALID_ARCHS=x86_64 \
  SRCROOT=$PWD OBJROOT=$B/fh.obj SYMROOT=$B/fh.sym DSTROOT=$B/fh.dst CODE_SIGNING_ALLOWED=NO \
  HEADER_SEARCH_PATHS="$B/fh.dst/usr/local/include/kernel $SRC/xnu/libkern/firehose $S/System/Library/Frameworks/Kernel.framework/PrivateHeaders $S/System/Library/Frameworks/Kernel.framework/Headers $S/usr/local/include $SRC/xnu/osfmk" >/dev/null || true
 xcodebuild install -sdk macosx -target libfirehose_kernel ARCHS=x86_64 VALID_ARCHS=x86_64 \
  SRCROOT=$PWD OBJROOT=$B/fh.obj SYMROOT=$B/fh.sym DSTROOT=$B/fh.dst CODE_SIGNING_ALLOWED=NO \
  HEADER_SEARCH_PATHS="$B/fh.dst/usr/local/include/kernel $SRC/xnu/libkern/firehose $S/System/Library/Frameworks/Kernel.framework/PrivateHeaders $S/System/Library/Frameworks/Kernel.framework/Headers $S/usr/local/include $SRC/xnu/osfmk" >/dev/null)
mkdir -p "$S/usr/local/lib/kernel" "$S/usr/local/include/kernel/os"
cp "$B/fh.dst/usr/local/lib/kernel/liblibfirehose_kernel.a" "$S/usr/local/lib/kernel/libfirehose_kernel.a"
cp "$B/fh.dst/usr/local/include/kernel/os/firehose_buffer_private.h" "$S/usr/local/include/kernel/os/"

# 7. The kernel (~13 min on Apple silicon)
(cd xnu && "$B/xnu-make.sh" OBJROOT=$B/xnu.obj SYMROOT=$B/xnu.sym DSTROOT=$B/xnu.dst -j10 > "$B/kernel.log" 2>&1)
cp "$B/xnu.obj/RELEASE_X86_64/kernel" "$X/out/kernel.release.x86_64"
file "$X/out/kernel.release.x86_64"
