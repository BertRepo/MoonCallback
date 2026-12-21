#!/usr/bin/env bash
# Requires the real nanomsg headers (Debian/Ubuntu: libnanomsg-dev).
set -euo pipefail
cd "$(dirname "$0")/.."
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
cc=${CC:-cc}
cxx=${CXX:-c++}
flags=(-I. -Wall -Wextra -Werror -pthread)
"$cc" -std=c11 "${flags[@]}" -c mooncallback.c -o "$stage/lib.o"

# Include MoonBit FFI helpers in the namespace check as well as the public API.
nm -g --defined-only -P "$stage/lib.o" | awk '
  $1 !~ /^mooncallback_/ { print "Unexpected global symbol:", $1; bad=1 }
  END { exit bad || !NR }'
"$cc" -dM -E -x c mooncallback.h | awk '
  $2 ~ /^(nn_|NN_)/ { print "Unexpected default macro:", $2; bad=1 }
  END { exit bad }'

for lang in c c++; do
  compiler=("$cc" -std=c11)
  if [[ $lang == c++ ]]; then compiler=("$cxx" -std=c++17); fi
  for first in mooncallback.h nanomsg/nn.h; do
    "${compiler[@]}" "${flags[@]}" -x "$lang" -include "$first" -fsyntax-only - <<'EOF'
#include <nanomsg/nn.h>
#include "mooncallback.h"
#if MOONCALLBACK_ABI_VERSION != 2
#error Unexpected MoonCallback ABI
#endif
int (*socket_close)(int) = nn_close;
void (*context_close)(mooncallback_context *) = mooncallback_close;
EOF
  done
  # Legacy adapters must recompile and link to the same default ABI v2 object.
  "${compiler[@]}" "${flags[@]}" -x "$lang" - -x none "$stage/lib.o" -o "$stage/legacy" <<'EOF'
#define MOONCALLBACK_ENABLE_LEGACY_NAMES
#include "mooncallback.h"
#include <assert.h>
#if NN_ABI_VERSION != 2
#error Unexpected legacy ABI alias
#endif
int main(void) {
  nn_context *q = nn_create(1, 8, 8);
  assert(q && nn_poll_fd(q) >= 0);
  nn_retain(q);
  nn_result result = nn_post_latest(q, 7, 3, "a", 1);
  assert(result == NN_ACCEPTED);
  assert(nn_post(q, 7, 3, "b", 1) == NN_FULL);
  assert(nn_post_final(q, 7, 3, "c", 1) == NN_ACCEPTED);
  assert(nn_wait(q, 0) == 1 && nn_counter(q, 2) == 1);
  nn_event *e = nn_pop(q);
  assert(e && nn_event_id(e) == 7 && nn_event_generation(e) == 3);
  assert(nn_event_length(e) == 1 && *nn_event_data(e) == 'c');
  nn_event_free(e);
  nn_close(q);
  assert(nn_is_closed(q) && nn_post(q, 7, 3, NULL, 0) == NN_CLOSED);
  nn_release(q);
  nn_release(q);
  return 0;
}
EOF
  "$stage/legacy"
  echo "$lang: nanomsg in both header orders and legacy source compatibility passed"
done
echo 'ABI v2 namespace checks passed'
