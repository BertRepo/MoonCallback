#!/usr/bin/env bash
# Linux: install libsdl2-dev, libglib2.0-dev and pkg-config, then run bash examples/mixed/run.sh.
set -euo pipefail
cd "$(dirname "$0")"
export MOONBIT_NEW_NATIVE=0 SDL_VIDEODRIVER=dummy
pkg-config --modversion sdl2 glib-2.0
for flag in $(pkg-config --cflags-only-I glib-2.0 sdl2); do
  export CPATH="${flag#-I}${CPATH:+:$CPATH}"
done
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsyntax-only mixed.c
timeout 60s moon run . --target native -j 1
