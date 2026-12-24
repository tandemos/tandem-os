#!/bin/bash
# Makes the container image "tandem" from build/tandem.iso. usage: docker/build.sh [name:tag]      Uses docker, or podman when there is no docker.
set -euo pipefail; cd "$(dirname "$0")/.."; D=$(command -v docker || command -v podman) || { echo "Docker or Podman is needed."; exit 1; }
[ -f build/tandem.iso ] || ./build.sh; cp build/tandem.iso docker/tandem.iso; trap 'rm -f docker/tandem.iso' EXIT
for f in wifi/CHIP.TRX trust/AGENTS.TXT; do [ -f $f ] && echo "Note: this build has private things in it ($f). Keep the image to yourself."; done
"$D" build -t "${1:-tandem}" docker; echo "Start it:  $(basename "$D") run --rm -p 127.0.0.1:6080:6080 ${1:-tandem}     then open http://localhost:6080"
