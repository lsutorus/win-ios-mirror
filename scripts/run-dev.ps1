<# Launches the built win-ios-mirror.exe using project-local MSYS2 UCRT64 and Bonjour runtime paths.
   Never modifies the global system PATH. #>
[CmdletBinding()]
param(
    [string]$Name = "win-ios-mirror",
    [ValidateSet("d3d11videosink", "d3d12videosink")]
    [string]$Sink = "d3d11videosink"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "out\x64\build\win-ios-mirror.exe"
if (-not (Test-Path -LiteralPath $exe)) {
    throw "Executable not found at $exe. Build first."
}

$ucrtBin = Join-Path $root ".toolchain\msys64\ucrt64\bin"
$bonjourBin = Join-Path $root ".toolchain\bonjour-sdk\Bin\x64"
$env:PATH = "$ucrtBin;$bonjourBin;$env:PATH"
$env:QT_PLUGIN_PATH = Join-Path $root ".toolchain\msys64\ucrt64\share\qt6\plugins"
$env:GST_PLUGIN_PATH = Join-Path $root ".toolchain\msys64\ucrt64\lib\gstreamer-1.0"

& $exe -n $Name -s $Sink
