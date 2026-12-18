param([switch]$NoBrowser)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
$python = if ($env:NN_PYTHON) { $env:NN_PYTHON } else { (Get-Command python -ErrorAction Stop).Source }
& $python -c 'import sys; sys.exit(sys.version_info < (3, 11))'
if ($LASTEXITCODE -ne 0) { throw 'Set NN_PYTHON to a Python 3.11+ interpreter.' }
$env:PYTHONPATH = (Join-Path $root '.tools/image-python')
& $python -c 'import PIL,numpy'
if ($LASTEXITCODE -ne 0) {
    & $python -m pip install --target (Join-Path $root '.tools/image-python') pillow==11.1.0 numpy==2.3.5
    if ($LASTEXITCODE -ne 0) { throw 'Image preprocessing dependencies failed to install.' }
}
$port = if ($env:NN_PORT) { [uint16]$env:NN_PORT } else { 4187 }
if ($port -and (Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue)) { throw "Port $port is occupied. Choose another NN_PORT." }
& $python (Join-Path $PSScriptRoot '../download.py')
if ($LASTEXITCODE -ne 0) { throw 'Artifact download/checksum verification failed.' }
$wslArgs = @()
if ($env:NN_WSL_DISTRO) { $wslArgs += @('-d', $env:NN_WSL_DISTRO) }
$wslArgs += @('--cd', $root, '--exec', 'env')
if ($env:MOONCALLBACK_MOON_HOME) { $wslArgs += "MOONCALLBACK_MOON_HOME=$env:MOONCALLBACK_MOON_HOME" }
& wsl.exe @wslArgs bash examples/onnxruntime/build.sh
if ($LASTEXITCODE -ne 0) { throw 'MoonBit native build failed.' }
$env:NN_OPEN_BROWSER = if ($NoBrowser) { '0' } else { '1' }
& $python (Join-Path $PSScriptRoot 'server.py')
exit $LASTEXITCODE
