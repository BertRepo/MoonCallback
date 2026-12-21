#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
# Linux requires SQLite development headers and library (libsqlite3-dev).
export MOONBIT_NEW_NATIVE=0
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pthread -fsyntax-only samples.c
timeout 60s moon run . --target native -j 1
