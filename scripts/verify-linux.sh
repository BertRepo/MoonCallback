#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -n "${MOONCALLBACK_MOON_HOME:-}" ]; then export MOON_HOME="$MOONCALLBACK_MOON_HOME"; export PATH="$MOON_HOME/bin:$PATH"; fi
export MOONBIT_NEW_NATIVE=0
moon version --all
moon fmt --check
moon info --target native
git diff --exit-code -- '*.mbti'
moon check --target native
moon build --target native
moon test --target native
moon -C examples/consumer run . --target native
mkdir -p .tools/out
gcc -std=c11 -Wall -Wextra -Werror -O2 -g -pthread mooncallback.c fixture/fixture.c tests/native_stress.c -o .tools/out/native-stress
.tools/out/native-stress
gcc -std=c11 -O1 -g -pthread -fno-omit-frame-pointer -fsanitize=address,undefined mooncallback.c fixture/fixture.c tests/native_stress.c -o .tools/out/native-asan
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 .tools/out/native-asan
gcc -std=c11 -O1 -g -pthread -fno-omit-frame-pointer -fsanitize=address,undefined mooncallback.c tests/cache.c -o .tools/out/cache-asan
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 .tools/out/cache-asan
