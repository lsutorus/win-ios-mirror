<# Launches the standalone Milestone 3 composite HID spike (Mouse + Keyboard + Consumer Control).
   Pass -Mock to run without Bluetooth. #>
[CmdletBinding()]
param(
    [switch]$Mock
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\x64\build\hid-input-spike.exe"
if (-not (Test-Path -LiteralPath $exe)) {
    throw "Executable not found at $exe. Build first."
}

$env:PATH = "$(Join-Path $root '.toolchain\msys64\ucrt64\bin');$env:PATH"
if ($Mock) {
    & $exe --mock
} else {
    & $exe
}
