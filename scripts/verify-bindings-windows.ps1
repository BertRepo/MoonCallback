param([string]$MoonHome = $env:MOON_HOME)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ($MoonHome) {
    $env:MOON_HOME = (Resolve-Path $MoonHome).Path
    $env:PATH = "$env:MOON_HOME\bin;$env:PATH"
}
$env:MOONBIT_NEW_NATIVE = '0'
# Moon does not track changes to external archives in cc-link-flags.
$stage = (New-Item -ItemType Directory -Force -Path (Join-Path $root "_build/bindings-$([guid]::NewGuid().ToString('N'))")).FullName
$env:TEMP = $stage
$env:TMP = $stage
$env:LIB = "$stage;$env:LIB"
foreach ($language in 'cpp','rust') {
    $source = Join-Path $root "examples/$language"
    $app = (New-Item -ItemType Directory -Force -Path (Join-Path $stage $language)).FullName
    Copy-Item "$source/main.mbt","$source/moon.mod" -Destination $app
    'members = ["../../..", "."]' | Set-Content -Encoding ascii "$app/moon.work"
    if ($language -eq 'cpp') {
        & cl.exe /nologo /std:c++17 /EHsc /MT /W4 /WX /c "$source/worker.cpp" "/Fo$stage/worker.obj"
        if ($LASTEXITCODE) { throw 'C++ compilation failed' }
        & lib.exe /nologo "/OUT:$stage/nn_cpp.lib" "$stage/worker.obj"
        if ($LASTEXITCODE) { throw 'C++ archive failed' }
        $flags = 'nn_cpp.lib'
    } else {
        & rustc --edition=2021 --crate-type=staticlib -C panic=unwind -C target-feature=+crt-static -D warnings "$source/worker.rs" -o "$stage/nn_rust.lib"
        if ($LASTEXITCODE) { throw 'Rust compilation failed' }
        $flags = 'nn_rust.lib advapi32.lib userenv.lib ws2_32.lib bcrypt.lib ntdll.lib kernel32.lib synchronization.lib'
    }
    # Use MSVC library names in the staging copy only.
    $manifest = Get-Content -Raw -Encoding UTF8 "$source/moon.pkg"
    if ($manifest -notmatch '"cc-link-flags"\s*:\s*"[^"]+"') { throw "Missing linker flags in $source" }
    ($manifest -replace '"cc-link-flags"\s*:\s*"[^"]+"', ('"cc-link-flags": "' + $flags + '"')) | Set-Content -Encoding ascii "$app/moon.pkg"
    & moon -C $app run . --target native -j 1
    if ($LASTEXITCODE) { throw "$language example failed" }
}
