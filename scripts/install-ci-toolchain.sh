#!/usr/bin/env bash
# Isolated, checksum-pinned RC1 installation. Never modifies ~/.moon.
set -euo pipefail
cd "$(dirname "$0")/.."
root="$(pwd)/.tools/moon-rc1"
mkdir -p "$root/lib" .tools/downloads
curl -fL --retry 3 'https://cli.moonbitlang.com/binaries/1.0.0-rc1%2B3c0520448/moonbit-linux-x86_64.tar.gz' -o .tools/downloads/moon.tar.gz
curl -fL --retry 3 'https://cli.moonbitlang.com/cores/core-1.0.0-rc1%2B3c0520448.tar.gz' -o .tools/downloads/core.tar.gz
printf '%s  %s\n' '113527a9037fe12e463e6ac1e7698116bf703730243096328e4ac7e2774307c0' '.tools/downloads/moon.tar.gz' 'a3f7d82f1195e28ad9aad7b9b8b4cbca490cbf8146b306a376ea3beba4173751' '.tools/downloads/core.tar.gz' | sha256sum -c -
tar -xzf .tools/downloads/moon.tar.gz -C "$root"
tar -xzf .tools/downloads/core.tar.gz -C "$root/lib"
# The RC1 archive ships the Linux tools without executable bits.
chmod u+x "$root"/bin/*
export MOON_HOME="$root"
export PATH="$MOON_HOME/bin:$PATH"
moon -C "$MOON_HOME/lib/core" bundle --warn-list -a --all
moon version
if [ -n "${GITHUB_ENV:-}" ]; then printf 'MOONCALLBACK_MOON_HOME=%s\n' "$root" >> "$GITHUB_ENV"; fi
