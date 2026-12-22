#!/bin/bash
# Find LLVM's linker and run it: tools/lld.sh gnu|link|wasm|darwin args...
# Looks at $TANDEM_LLD, then Rust's bundled rust-lld, the Android SDK, and Homebrew's lld.
F=$1; shift
for c in "${TANDEM_LLD:-}" "$HOME"/.rustup/toolchains/*/lib/rustlib/*/bin/rust-lld "$HOME"/Library/Android/sdk/build-tools/*/lld \
         /opt/homebrew/opt/lld/bin/lld /usr/local/opt/lld/bin/lld /usr/bin/lld; do
  [ -n "$c" ] && [ -x "$c" ] && exec "$c" -flavor "$F" "$@"
done
echo "no lld found: install Rust, the Android SDK build-tools or LLVM, or set TANDEM_LLD" >&2
exit 1
