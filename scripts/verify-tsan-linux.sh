#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .tools/out
gcc -std=c11 -O1 -g -pthread -fno-omit-frame-pointer -fsanitize=thread mooncallback.c fixture/fixture.c tests/native_stress.c -o .tools/out/native-tsan
TSAN_OPTIONS=halt_on_error=1 .tools/out/native-tsan
