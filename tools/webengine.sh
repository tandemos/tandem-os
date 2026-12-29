#!/bin/bash
# Builds the engine of the Web app (rust/web) for both processors, and packs it with its fonts into web/. Only needed once, and after changes in rust/web.
# Downloads the Rust packages it is made of the first time. Needs rustup with the source of the standard library: rustup component add rust-src
set -euo pipefail; cd "$(dirname "$0")/../rust/web"; T=${CARGO_TARGET_DIR:-$PWD/target}; export CARGO_TARGET_DIR=$T RUSTC_BOOTSTRAP=1; V=0.26.0
if [ ! -f stylo/Cargo.toml ]; then      # Stylo, with one condition changed: UEFI has no threads, like WebAssembly
  mkdir -p stylo; curl -sfL -A tandem-build "https://static.crates.io/crates/stylo/stylo-$V.crate" | tar xz --strip-components 1 -C stylo
  perl -pi -e 's/all\(target_arch = "wasm32", not\(feature = "gecko"\)\)/all(any(target_arch = "wasm32", target_os = "uefi"), not(feature = "gecko"))/' stylo/global_style_data.rs
fi
# error messages would carry the folder names of this computer
export RUSTFLAGS="--remap-path-prefix=${CARGO_HOME:-$HOME/.cargo}=cargo --remap-path-prefix=$(rustc --print sysroot)=rust --remap-path-prefix=$T=build --remap-path-prefix=$(cd ../.. && pwd -P)=tandem --remap-path-prefix=$HOME=home"
for t in aarch64-unknown-uefi "$PWD/x86_64-tandem.json"; do nice cargo build --release -Zbuild-std=std,panic_abort -Zbuild-std-features=compiler-builtins-mem -Zjson-target-spec --target "$t"; done
cd ../..; mkdir -p web; gzip -9 -n -c "$T/aarch64-unknown-uefi/release/web.efi" > web/WEBAA64.GZ; gzip -9 -n -c "$T/x86_64-tandem/release/web.efi" > web/WEBX64.GZ
f() { gzip -9 -n -c "third_party/webfonts/$1.ttf" > web/$2.GZ; }; f Arimo SANS; f Arimo-Italic SANSI; f Tinos-Regular SERIF; f Tinos-Bold SERIFB; f Tinos-Italic SERIFI; f Cousine-Regular MONO; f Cousine-Bold MONOB; ls -l web
