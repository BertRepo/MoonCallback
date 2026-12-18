#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -n "${MOONCALLBACK_MOON_HOME:-}" ]; then export MOON_HOME="$MOONCALLBACK_MOON_HOME"; export PATH="$MOON_HOME/bin:$PATH"; fi
export MOONBIT_NEW_NATIVE=0
export SDL_VIDEODRIVER=dummy
pkg-config --modversion sdl2
moon -C examples/sdl run . --target native
