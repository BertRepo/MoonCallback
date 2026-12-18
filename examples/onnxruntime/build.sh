#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export MOON_HOME="${MOONCALLBACK_MOON_HOME:-${MOON_HOME:-$HOME/.moon}}"
export PATH="$MOON_HOME/bin:$PATH"
if [[ ! -f .tools/ort/include/onnxruntime_c_api.h || ! -f .tools/ort/lib/libonnxruntime.so ]]; then
  echo '67db4dc1561f1e3fd42e619575c82c601ef89849afc7ea85a003abbac1a1a105  .tools/ort/sdk.tgz' | sha256sum -c -
  tar xzf .tools/ort/sdk.tgz -C .tools/ort --strip-components=1
fi
export LIBRARY_PATH="$PWD/.tools/ort/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
cd examples/onnxruntime
moon build . --target native --target-dir "${1:-_build}"
