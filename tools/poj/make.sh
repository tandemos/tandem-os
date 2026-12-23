#!/bin/bash
# Builds every package and puts them, with the signed list, in website/public/poj. tools/poj/make.sh KEYFILE
set -e; cd "$(dirname "$0")/../.."; KEY="$(cd "$(dirname "${1:?key file}")" && pwd)/$(basename "$1")"; O="$PWD/build/packages"; mkdir -p $O
for a in packages/*/ apps/hello/ apps/hollow/; do n=$(basename $a); OUT_TAP=$O/$n.tap; sdk/build-app.sh "$a" "$OUT_TAP" > /dev/null; done
(cd tools/poj && go run . "$KEY" ../../website/public/poj "$O"/*.tap)
