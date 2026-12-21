#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root=$(pwd -P)
work=$(mktemp -d "$root/.verify.XXXXXXXX")
cleanup() {
  [[ $(realpath "$work") == "$root"/.verify.???????? ]] || exit 1
  rm -rf -- "$work"
  test ! -e "$work"
}
trap cleanup EXIT

cmake -S c -B "$work/build" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/build"
cmake --install "$work/build" --prefix "$work/prefix"
cmake -S consumer-c -B "$work/app" -DCMAKE_PREFIX_PATH="$work/prefix" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/app"
(cd "$work/app" && ctest --output-on-failure)

export MOONCALLBACK_LIB_DIR="$work/prefix/lib" CARGO_TARGET_DIR="$work/target"
mkdir "$work/rust" "$work/consumer-rust"
cp -r consumer-rust/{Cargo.toml,src} "$work/consumer-rust/"
if [[ $# == 1 ]]; then
  tar -xzf "$1" -C "$work/rust" --strip-components=1
else
  cp -r rust/{Cargo.toml,build.rs,src} "$work/rust/"
fi
cargo run --offline --manifest-path "$work/consumer-rust/Cargo.toml"
