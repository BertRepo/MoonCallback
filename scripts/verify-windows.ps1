param([string]$MoonHome = $env:MOON_HOME, [string]$Compiler = $env:MOON_CC)
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
if ($MoonHome) { $env:MOON_HOME = $MoonHome; $env:PATH = "$MoonHome\bin;$env:PATH" }
if ($Compiler) { $env:MOON_CC = $Compiler }
$env:MOONBIT_NEW_NATIVE = '0'
# Keep MSVC response files out of redirected user temp directories.
$tempDir = New-Item -ItemType Directory -Force -Path '_build/windows/tmp'
$env:TEMP = $tempDir.FullName
$env:TMP = $env:TEMP
moon version
moon check -j 1 --target native --target-dir _build/windows
if ($LASTEXITCODE) { throw 'MoonBit check failed' }
moon build -j 1 --target native --target-dir _build/windows
if ($LASTEXITCODE) { throw 'MoonBit build failed' }
moon test -j 1 --target native --target-dir _build/windows
if ($LASTEXITCODE) { throw 'MoonBit tests failed' }
moon run cmd/main -j 1 --target native --target-dir _build/windows
if ($LASTEXITCODE) { throw 'CLI failed' }
moon -C examples/consumer run . -j 1 --target native --target-dir _build/windows
if ($LASTEXITCODE) { throw 'Independent consumer failed' }
