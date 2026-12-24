#!/bin/bash
# Build The Last Captcha for Tandem from its own source. usage: tools/captcha_build.sh PATH/TO/last-captcha   -> apps/captcha/app.wasm
# HOUSE_ADDRESS=192.168.1.20 fills in the Mac's address on the "Connect to the house" screen.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; SRC="$(cd "${1:?path to last-captcha}" && pwd)"
if [ "$(uname)" = Darwin ]; then AR=$(ls "$(rustc --print sysroot)"/lib/rustlib/*/bin/llvm-ar 2>/dev/null | head -1 || true); [ -z "$AR" ] || export AR_wasm32_wasip1=$AR; fi
export RUSTFLAGS="${RUSTFLAGS:--C target-cpu=mvp -C target-feature=+sign-ext,+bulk-memory,+nontrapping-fptoint} --remap-path-prefix=$HOME=home --remap-path-prefix=$SRC=last-captcha"
(cd "$SRC" && cargo build --release --target wasm32-wasip1)
cp "$SRC/target/wasm32-wasip1/release/last-captcha.wasm" "$ROOT/apps/captcha/app.wasm"; ls -la "$ROOT/apps/captcha/app.wasm"
