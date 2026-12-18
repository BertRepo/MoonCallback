$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
$root = (New-Item -ItemType Directory -Force .tools/moon-rc1).FullName
New-Item -ItemType Directory -Force "$root/lib", '.tools/downloads' | Out-Null
$version = '1.0.0-rc1%2B3c0520448'

function Install-MoonArchive($path, $sha256, $destination) {
    $archive = Join-Path '.tools/downloads' (Split-Path $path -Leaf)
    curl.exe -fL --retry 3 "https://cli.moonbitlang.com/$path" -o $archive
    if ($LASTEXITCODE) { throw "Download failed: $path" }
    if ((Get-FileHash $archive -Algorithm SHA256).Hash -ne $sha256) { throw "SHA256 mismatch: $path" }
    & "$env:SystemRoot/System32/tar.exe" -xf $archive -C $destination
    if ($LASTEXITCODE) { throw "Extraction failed: $path" }
}

Install-MoonArchive "binaries/$version/moonbit-windows-x86_64.zip" '6f2d0b32a2327decbcee14b39bd037c831ab055b6faf5bb9d1afe5db28fda0ab' $root
Install-MoonArchive "cores/core-$version.zip" '77e1b9c73a9aba7bfa7a5c06687ba7ab2335305c8328e168bdc25d9f6237a08c' "$root/lib"
$env:MOON_HOME = $root
$env:PATH = "$root\bin;$env:PATH"
moon -C "$root/lib/core" bundle --warn-list -a --all
if ($LASTEXITCODE) { throw 'MoonBit core bundle failed' }
if ($env:GITHUB_ENV) { "MOON_HOME=$root" | Out-File $env:GITHUB_ENV -Encoding utf8 -Append }
