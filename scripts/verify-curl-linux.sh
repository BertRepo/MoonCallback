#!/usr/bin/env bash
set -euo pipefail
if [[ -n ${MOONCALLBACK_MOON_HOME:-} ]]; then
  MOON_HOME=$(realpath "$MOONCALLBACK_MOON_HOME")
  export MOON_HOME PATH="$MOON_HOME/bin:$PATH"
fi
cd "$(dirname "$0")/../examples/curl"
export MOONBIT_NEW_NATIVE=0
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fsyntax-only curl_adapter.c
moon run . --target native --target-dir "$PWD/_build/linux-curl" -j 1
