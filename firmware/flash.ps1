param([string]$Port = 'COM8', [switch]$Provision)
$ErrorActionPreference = 'Stop'
$secrets = Join-Path $PSScriptRoot 'include\secrets.h'
if (-not (Test-Path -LiteralPath $secrets)) { throw 'Create include\secrets.h first.' }
$configuration = Get-Content -LiteralPath $secrets -Raw
if (-not $Provision -and $configuration -match 'SET_2_4_GHZ|#define BUZZER_PIN\s+-1') {
  throw 'Set the 2.4 GHz Wi-Fi credentials and buzzer GPIO before flashing.'
}
$cli = (Get-Command arduino-cli -ErrorAction SilentlyContinue).Source
if (-not $cli) {
  $cli = Join-Path $env:LOCALAPPDATA 'Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
}
if (-not (Test-Path -LiteralPath $cli)) { throw 'Arduino CLI was not found.' }
$sketch = Join-Path $PSScriptRoot '.arduino-build\desk_firmware'
$output = Join-Path $PSScriptRoot '.arduino-output'
New-Item -ItemType Directory -Force $sketch, $output | Out-Null
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'src\main.cpp') -Destination (Join-Path $sketch 'desk_firmware.ino') -Force
Copy-Item -LiteralPath $secrets -Destination (Join-Path $sketch 'secrets.h') -Force
$board = 'esp32:esp32:esp32:PartitionScheme=no_fs'
& $cli compile --fqbn $board --output-dir $output $sketch
if ($LASTEXITCODE -ne 0) { throw 'Firmware compile failed.' }
& $cli upload --fqbn $board --port $Port --input-dir $output $sketch
if ($LASTEXITCODE -ne 0) { throw 'Firmware upload failed.' }
Write-Host "Uploaded Smart Study Desk firmware to $Port"
