#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: bash scripts/verify-example-linux.sh {cpp|rust|tasks|curl|glib|sdl|async|mixed|sqlite|request}" >&2
  exit 2
}

check_c() {
  "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsyntax-only "$@"
}

[[ $# == 1 ]] || usage
example=$1
export MOONBIT_NEW_NATIVE=0
moon_home=${MOONCALLBACK_MOON_HOME:-}
case "$example" in
  cpp) moon_home=${moon_home:-${MOON_HOME:-$HOME/.moon}} ;;
  rust|async) moon_home=${moon_home:-${MOON_HOME:-}} ;;
  tasks|curl|glib|mixed|sqlite|request) ;;
  sdl)
    cd "$(dirname "$0")/.."
    if [[ -n $moon_home ]]; then
      export MOON_HOME="$moon_home" PATH="$moon_home/bin:$PATH"
    fi
    export SDL_VIDEODRIVER=dummy
    pkg-config --modversion sdl2
    moon -C examples/sdl run . --target native
    exit 0
    ;;
  *) usage ;;
esac
if [[ -n $moon_home ]]; then
  if [[ $example != cpp ]]; then
    moon_home=$(realpath "$moon_home")
  fi
  export MOON_HOME="$moon_home" PATH="$moon_home/bin:$PATH"
fi

cd "$(dirname "$0")/../examples/$example"
out="$PWD/_build/linux-$example"
runner=()
case "$example" in
  cpp|rust)
    # Moon does not track changes to archives supplied via -l.
    mkdir -p _build
    out=$(mktemp -d "$out.XXXXXXXX")
    trap '[[ $out == "$PWD/_build/linux-$example".???????? ]] && rm -rf -- "$out"' EXIT
    if [[ $example == cpp ]]; then
      "${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -pthread -c worker.cpp -o "$out/worker.o"
      ar rcs "$out/libnn_cpp.a" "$out/worker.o"
    else
      "${RUSTC:-rustc}" --edition=2021 --crate-type=staticlib -C panic=unwind -D warnings \
        worker.rs -o "$out/libnn_rust.a"
    fi
    export LIBRARY_PATH="$out${LIBRARY_PATH:+:$LIBRARY_PATH}"
    ;;
  request)
    check_c -pthread workers.c ../../extensions/request/request.c
    runner=(timeout 60s)
    "${runner[@]}" moon test . --target native --target-dir "$out" -j 1
    ;;
  tasks)
    check_c -pthread tasks.c
    runner=(timeout 60s)
    ;;
  async)
    check_c -pthread ../../extensions/async/watch.c
    # Bound a deadlock even if the event loop itself is blocked.
    runner=(timeout 120s)
    "${runner[@]}" moon test . ../../extensions/async --target native --target-dir "$out" -j 1
    ;;
  curl) check_c curl_adapter.c ;;
  sqlite)
    check_c -pthread samples.c
    runner=(timeout 60s)
    ;;
  glib|mixed)
    packages=(glib-2.0)
    source=glib_adapter.c
    if [[ $example == mixed ]]; then
      packages+=(sdl2)
      export SDL_VIDEODRIVER=dummy
      source=mixed.c
      runner=(timeout 60s)
    fi
    pkg-config --modversion "${packages[@]}"
    # GLib installs glibconfig.h in a separate, architecture-dependent directory.
    for flag in $(pkg-config --cflags-only-I "${packages[@]}"); do
      export CPATH="${flag#-I}${CPATH:+:$CPATH}"
    done
    check_c "$source"
    ;;
esac
"${runner[@]}" moon run . --target native --target-dir "$out" -j 1
