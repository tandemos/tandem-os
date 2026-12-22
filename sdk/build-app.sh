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
for f in "$APP"/*.c "$ROOT/sdk/tlib.c"; do
  clang --target=wasm32 -mcpu=mvp -O2 -ffreestanding -nostdlib -fno-builtin -Wall -Wno-unused-function \
    -I"$ROOT/sdk" -I"$APP" -I"$O" -c "$f" -o "$O/$(basename "${f%.c}").o"
done
$WLD --no-entry --export-dynamic --allow-undefined -z stack-size=262144 --initial-memory=8388608 \
  -o "$O/app.wasm" "$O"/*.o
python3 "$ROOT/tools/mktap.py" "$OUT" "$APP" "$O/app.wasm"
