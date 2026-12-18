#!/usr/bin/env bash
set -euo pipefail
if [[ -n ${MOONCALLBACK_MOON_HOME:-} ]]; then
  MOON_HOME=$(realpath "$MOONCALLBACK_MOON_HOME")
  export MOON_HOME PATH="$MOON_HOME/bin:$PATH"
fi
cd "$(dirname "$0")/../examples/tasks"
export MOONBIT_NEW_NATIVE=0
"${CC:-cc}" -std=c11 -pthread -Wall -Wextra -Werror -fsyntax-only tasks.c
timeout 60s moon run . --target native --target-dir "$PWD/_build/linux-tasks" -j 1
