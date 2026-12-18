$ErrorActionPreference = 'Stop'
$port = if ($env:NN_PORT) { [uint16]$env:NN_PORT } else { 4187 }
if (!$port) { throw 'Set NN_PORT to the actual listening port (1-65535).' }
Invoke-RestMethod -Method Post -Uri "http://127.0.0.1:$port/api/shutdown" -ContentType 'application/json' -Body '{}' | Out-Null
Write-Host 'Stopping image batches; waiting for native SDK callbacks to settle.'
for ($attempt=0; $attempt -lt 130; $attempt++) {
    if (-not (Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue)) {
        Write-Host 'Image recognition service stopped.'
        exit 0
    }
    Start-Sleep -Milliseconds 500
}
throw 'Service did not stop within 65 seconds. Inspect the service console.'
