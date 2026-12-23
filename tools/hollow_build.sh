#!/bin/bash
# Build Hollow Hours for Tandem: the whole game, from its own source, as a WASI + OpenGL ES program.
# usage: tools/hollow_build.sh PATH/TO/hollow-hours        -> apps/hollow/app.wasm
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$(cd "${1:?path to the hollow-hours checkout}" && pwd)"
rustup target list --installed | grep -q wasm32-wasip1 || rustup target add wasm32-wasip1
(cd "$SRC" && CARGO_TARGET_DIR="$ROOT/build/hollow-target" cargo build --release --target wasm32-wasip1 --bin hollow-hours)
cp "$ROOT/build/hollow-target/wasm32-wasip1/release/hollow-hours.wasm" "$ROOT/apps/hollow/app.wasm"
ls -la "$ROOT/apps/hollow/app.wasm"
