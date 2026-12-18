#!/usr/bin/env bash
set -euo pipefail
if [[ -n ${MOONCALLBACK_MOON_HOME:-${MOON_HOME:-}} ]]; then
  MOON_HOME=$(realpath "${MOONCALLBACK_MOON_HOME:-$MOON_HOME}")
  export MOON_HOME PATH="$MOON_HOME/bin:$PATH"
fi
cd "$(dirname "$0")/../examples/async"
export MOONBIT_NEW_NATIVE=0
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pthread -fsyntax-only async_adapter.c
# Bound a deadlock even if the event loop itself is blocked.
timeout 120s moon run . --target native --target-dir "$PWD/_build/linux-async" -j 1
