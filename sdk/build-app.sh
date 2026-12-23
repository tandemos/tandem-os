#!/bin/bash
# Build a Tandem app: sdk/build-app.sh apps/<name> [OUT.tap]
# Compiles every .c file in the folder (plus the SDK runtime) to WebAssembly and packs a .tap.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP="$(cd "$1" && pwd)"
NAME="$(basename "$APP")"
OUT="${2:-$ROOT/build/apps/$(echo "$NAME" | tr a-z A-Z | cut -c1-8).TAP}"
WLD="$ROOT/tools/lld.sh wasm"
O="$ROOT/build/apps/obj/$NAME"
mkdir -p "$O" "$(dirname "$OUT")"
# A ready-made program (app.wasm in the folder, e.g. a WASI + OpenGL ES game built elsewhere): pack it as it is.
if [ -f "$APP/app.wasm" ]; then
  python3 "$ROOT/tools/mktap.py" "$OUT" "$APP" "$APP/app.wasm"
  exit 0
fi
if [ ! -f "$APP/Cargo.toml" ] && ! ls "$APP"/*.c > /dev/null 2>&1; then
  echo "skipping $NAME: nothing to build (for Hollow Hours run tools/hollow_build.sh PATH/TO/hollow-hours)" >&2
  exit 0
fi
# A Rust app (a folder with Cargo.toml): no_std, built for the interpreter's features (MVP plus
# sign-extension, bulk memory and saturating truncation; no multi-value).
if [ -f "$APP/Cargo.toml" ]; then
  if ! rustup target list --installed 2>/dev/null | grep -q wasm32-unknown-unknown; then
    echo "skipping $NAME: needs Rust with: rustup target add wasm32-unknown-unknown" >&2
    exit 0
  fi
  (cd "$APP" && RUSTFLAGS="-C target-cpu=mvp -C target-feature=+sign-ext,+bulk-memory,+nontrapping-fptoint" \
    CARGO_TARGET_DIR="$O/target" cargo build --quiet --release --target wasm32-unknown-unknown)
  cp "$O"/target/wasm32-unknown-unknown/release/*.wasm "$O/app.wasm"
  python3 "$ROOT/tools/mktap.py" "$OUT" "$APP" "$O/app.wasm"
  exit 0
fi
for f in "$APP"/*.c "$ROOT/sdk/tlib.c"; do
  clang --target=wasm32 -mcpu=mvp -O2 -ffreestanding -nostdlib -fno-builtin -Wall -Wno-unused-function \
    -I"$ROOT/sdk" -I"$APP" -I"$O" -c "$f" -o "$O/$(basename "${f%.c}").o"
done
$WLD --no-entry --export-dynamic --allow-undefined -z stack-size=262144 --initial-memory=8388608 \
  -o "$O/app.wasm" "$O"/*.o
python3 "$ROOT/tools/mktap.py" "$OUT" "$APP" "$O/app.wasm"
