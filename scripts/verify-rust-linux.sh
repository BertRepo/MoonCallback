#!/usr/bin/env bash
set -euo pipefail
if [[ -n ${MOONCALLBACK_MOON_HOME:-${MOON_HOME:-}} ]]; then
  MOON_HOME=$(realpath "${MOONCALLBACK_MOON_HOME:-$MOON_HOME}")
  export MOON_HOME PATH="$MOON_HOME/bin:$PATH"
fi
cd "$(dirname "$0")/../examples/rust"
export MOONBIT_NEW_NATIVE=0
# Moon does not track changes to archives supplied through -l.
mkdir -p _build
out=$(mktemp -d "$PWD/_build/linux-rust.XXXXXXXX")
trap '[[ $out == "$PWD"/_build/linux-rust.???????? ]] && rm -rf -- "$out"' EXIT
"${RUSTC:-rustc}" --edition=2021 --crate-type=staticlib -C panic=unwind -D warnings \
  worker.rs -o "$out/libnn_rust.a"
export LIBRARY_PATH="$out${LIBRARY_PATH:+:$LIBRARY_PATH}"
moon run . --target native --target-dir "$out" -j 1
