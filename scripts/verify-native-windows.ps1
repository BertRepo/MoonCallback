param([string]$Compiler = 'cl.exe')
# Run from an x64 MSVC developer shell, or pass Compiler plus INCLUDE/LIB.
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
New-Item -ItemType Directory -Force .tools/out | Out-Null
& $Compiler /nologo /W4 /WX /O2 /std:c11 /Fe.tools/out/native-stress-win.exe /Fo.tools/out/ mooncallback.c fixture/fixture.c tests/native_stress.c
if ($LASTEXITCODE) { throw 'Standalone Windows C stress compilation failed' }
& .\.tools\out\native-stress-win.exe
if ($LASTEXITCODE) { throw 'Standalone Windows C stress failed' }
