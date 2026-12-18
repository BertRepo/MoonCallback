#!/usr/bin/env bash
set -euo pipefail
export MOON_HOME="${MOONCALLBACK_MOON_HOME:-${MOON_HOME:-$HOME/.moon}}"
export PATH="$MOON_HOME/bin:$PATH" MOONBIT_NEW_NATIVE=0
cd "$(dirname "$0")/../examples/cpp"
# Moon does not track changes to archives supplied via -l.
mkdir -p _build
out=$(mktemp -d "$PWD/_build/linux-cpp.XXXXXXXX")
trap 'rm -rf -- "${out:?}"' EXIT
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -pthread -c worker.cpp -o "$out/worker.o"
ar rcs "$out/libnn_cpp.a" "$out/worker.o"
export LIBRARY_PATH="$out${LIBRARY_PATH:+:$LIBRARY_PATH}"
moon run . --target native --target-dir "$out" -j 1
