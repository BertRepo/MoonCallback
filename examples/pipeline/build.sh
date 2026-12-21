#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
export MOON_HOME="${MOONCALLBACK_MOON_HOME:-${MOON_HOME:-$HOME/.moon}}"
export PATH="$MOON_HOME/bin:$PATH"
export LIBRARY_PATH="$PWD/../../.tools/ort/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
moon build . --target native
