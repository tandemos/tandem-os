#!/bin/bash
# Build Hollow Hours for Tandem: the whole game, from its own source, as a WASI + OpenGL ES program.
# usage: tools/hollow_build.sh PATH/TO/hollow-hours        -> apps/hollow/app.wasm
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$(cd "${1:?path to the hollow-hours checkout}" && pwd)"
rustup target list --installed | grep -q wasm32-wasip1 || rustup target add wasm32-wasip1
# macOS's ar can't index WebAssembly objects: use the one that comes with Rust (rustup component add llvm-tools)
if [ "$(uname)" = Darwin ]; then AR=$(ls "$(rustc --print sysroot)"/lib/rustlib/*/bin/llvm-ar 2>/dev/null | head -1 || true); [ -n "$AR" ] || { rustup component add llvm-tools; AR=$(ls "$(rustc --print sysroot)"/lib/rustlib/*/bin/llvm-ar | head -1); }; export AR_wasm32_wasip1=$AR; fi
export RUSTFLAGS="${RUSTFLAGS:--C target-cpu=mvp -C target-feature=+sign-ext,+bulk-memory,+nontrapping-fptoint}"
export RUSTFLAGS="$RUSTFLAGS --remap-path-prefix=$HOME=home --remap-path-prefix=$SRC=hollow-hours"      # no folder names of this computer in the game
(cd "$SRC" && CARGO_TARGET_DIR="$ROOT/build/hollow-target" cargo build --release --target wasm32-wasip1 --bin hollow-hours)
cp "$ROOT/build/hollow-target/wasm32-wasip1/release/hollow-hours.wasm" "$ROOT/apps/hollow/app.wasm"
ls -la "$ROOT/apps/hollow/app.wasm"
