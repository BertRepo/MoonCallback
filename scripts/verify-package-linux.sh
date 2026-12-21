#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ -n ${MOONCALLBACK_MOON_HOME:-} ]]; then
  export MOON_HOME="$MOONCALLBACK_MOON_HOME"
  export PATH="$MOON_HOME/bin:$PATH"
fi
export MOONBIT_NEW_NATIVE=0
mkdir -p _build
stage=$(mktemp -d "$PWD/_build/package.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
moon package --target-dir "$stage/out"
python3 - "$stage" <<'PY'
from pathlib import Path
from zipfile import ZipFile
import sys
stage = Path(sys.argv[1])
archive, = (stage / 'out/publish').glob('*.zip')
expected = set('''LICENSE README.md README.en.md moon.mod moon.pkg
ffi.mbt task.mbt task_test.mbt mooncallback.mbt mooncallback_test.mbt mooncallback.c mooncallback.h
pkg.generated.mbti'''.split())
with ZipFile(archive) as z:
    actual = set(z.namelist())
    if actual != expected or len(z.infolist()) != len(expected):
        sys.exit(f'Unexpected package contents: extra={actual-expected} missing={expected-actual}')
    z.extractall(stage / 'lib')
    print(f'{archive.name}: {len(actual)} files')
PY
moon -C "$stage/lib" build --target native
moon -C "$stage/lib" info --target native
diff -u pkg.generated.mbti "$stage/lib/pkg.generated.mbti"
moon -C "$stage/lib" test --target native
mkdir "$stage/app"
cp examples/consumer/{main.mbt,moon.mod,moon.pkg,device.c} "$stage/app/"
cp "$stage/lib/mooncallback.h" "$stage/app/"
printf 'members = ["../lib", "."]\n' > "$stage/app/moon.work"
moon -C "$stage/app" run . --target native
