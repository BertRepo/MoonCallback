#!/usr/bin/env bash
set -euo pipefail
if [[ -n ${MOONCALLBACK_MOON_HOME:-} ]]; then
  MOON_HOME=$(realpath "$MOONCALLBACK_MOON_HOME")
  export MOON_HOME PATH="$MOON_HOME/bin:$PATH"
fi
cd "$(dirname "$0")/../examples/glib"
export MOONBIT_NEW_NATIVE=0
pkg-config --modversion glib-2.0
# GLib installs glibconfig.h in a separate, architecture-dependent directory.
for flag in $(pkg-config --cflags-only-I glib-2.0); do
  export CPATH="${flag#-I}${CPATH:+:$CPATH}"
done
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsyntax-only glib_adapter.c
moon run . --target native --target-dir "$PWD/_build/linux-glib" -j 1
