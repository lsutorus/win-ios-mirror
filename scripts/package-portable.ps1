<# Packages win-ios-mirror into a self-contained portable ZIP using project-local
   .toolchain/msys64 and .toolchain/bonjour-sdk, collects all transitive DLLs via
   objdump, stages GStreamer plugins from packaging/gstreamer-features.txt, runs an
   isolated runtime self-test (no MSYS2/GStreamer in PATH), and creates the ZIP. #>
[CmdletBinding()]
param(
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$root = Split-Path -Parent $PSScriptRoot
$msysUcrtBin = Join-Path $root ".toolchain\msys64\ucrt64\bin"
$msysUsrBin = Join-Path $root ".toolchain\msys64\usr\bin"
$gstPluginSrc = Join-Path $root ".toolchain\msys64\ucrt64\lib\gstreamer-1.0"
$bonjourBin = Join-Path $root ".toolchain\bonjour-sdk\Bin\x64"
$buildDir = Join-Path $root "out\x64\build-portable"
$stageDir = Join-Path $root "release\win-ios-mirror-x64"
$artifactDir = Join-Path $root "out\x64\artifacts"
$featuresFile = Join-Path $root "packaging\gstreamer-features.txt"

if (-not $SkipBuild) {
    Write-Host "==> Clean portable configure & build in $buildDir (-DNO_MARCH_NATIVE=ON)..."
    if (Test-Path -LiteralPath $buildDir) {
        Remove-Item -LiteralPath $buildDir -Recurse -Force
    }
    $env:MSYSTEM = "UCRT64"
    $env:BONJOUR_SDK_HOME = Join-Path $root ".toolchain\bonjour-sdk"
    $env:PATH = "$msysUcrtBin;$msysUsrBin;$env:PATH"
    $cmakeOut = & "$msysUcrtBin\cmake.exe" -S $root -B $buildDir -G Ninja -DCMAKE_BUILD_TYPE=Release -DNO_MARCH_NATIVE=ON 2>&1
    $cmakeOut | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed." }
    if (-not ($cmakeOut -match "Not using -march=native")) {
        throw "Expected libuxplay CMake output to confirm 'Not using -march=native'."
    }
    & "$msysUcrtBin\cmake.exe" --build $buildDir --target win-ios-mirror --parallel
    if ($LASTEXITCODE -ne 0) { throw "Build failed." }
}

$exeSrc = Join-Path $buildDir "win-ios-mirror.exe"
if (-not (Test-Path -LiteralPath $exeSrc)) {
    throw "Missing built executable: $exeSrc"
}

Write-Host "==> Preparing staging directory: $stageDir"
if (Test-Path -LiteralPath $stageDir) {
    Remove-Item -LiteralPath $stageDir -Recurse -Force
}
$gstPluginDst = Join-Path $stageDir "lib\gstreamer-1.0"
New-Item -ItemType Directory -Force -Path $gstPluginDst | Out-Null

Copy-Item $exeSrc (Join-Path $stageDir "win-ios-mirror.exe") -Force
Copy-Item (Join-Path $bonjourBin "dnssd.dll") (Join-Path $stageDir "dnssd.dll") -Force
Copy-Item (Join-Path $bonjourBin "mDNSResponder.exe") (Join-Path $stageDir "mDNSResponder.exe") -Force
Copy-Item (Join-Path $root "LICENSE") (Join-Path $stageDir "LICENSE") -Force
Copy-Item (Join-Path $root "NOTICE") (Join-Path $stageDir "NOTICE") -Force
Copy-Item (Join-Path $root "README.md") (Join-Path $stageDir "README.md") -Force

Write-Host "==> Running windeployqt6..."
$savedPath = $env:PATH
$env:PATH = "$msysUcrtBin;$msysUsrBin;$savedPath"
& "$msysUcrtBin\windeployqt6.exe" --release --no-translations --no-opengl-sw --no-compiler-runtime (Join-Path $stageDir "win-ios-mirror.exe")
if ($LASTEXITCODE -ne 0) { throw "windeployqt6 failed." }

Write-Host "==> Resolving GStreamer plugins from packaging/gstreamer-features.txt..."
$gstInspect = Join-Path $msysUcrtBin "gst-inspect-1.0.exe"
$features = Get-Content -LiteralPath $featuresFile | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith("#") }
$pluginFiles = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
$missingFeatures = New-Object 'System.Collections.Generic.List[string]'

foreach ($feat in $features) {
    $out = & $gstInspect $feat 2>$null
    if ($LASTEXITCODE -ne 0) {
        $missingFeatures.Add($feat)
        continue
    }
    $filenameLine = $out | Where-Object { $_ -match '^\s*Filename\s+(.+)$' } | Select-Object -First 1
    if ($filenameLine -and $filenameLine -match '^\s*Filename\s+(.+)$') {
        $dllPath = $matches[1].Trim()
        if (Test-Path -LiteralPath $dllPath) {
            $dllName = [IO.Path]::GetFileName($dllPath)
            if ($pluginFiles.Add($dllName)) {
                Copy-Item -LiteralPath $dllPath -Destination (Join-Path $gstPluginDst $dllName) -Force
            }
        }
    }
}

Write-Host "    Staged $($pluginFiles.Count) GStreamer plugin DLLs."
if ($missingFeatures.Count -gt 0) {
    Write-Warning "    Optional/unavailable features skipped: $($missingFeatures -join ', ')"
}

Write-Host "==> Collecting transitive MSYS2 runtime DLLs via objdump..."
$objdump = Join-Path $msysUcrtBin "objdump.exe"
$visited = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
$queue = New-Object 'System.Collections.Generic.Queue[string]'

Get-ChildItem -Path $stageDir -Recurse -File | Where-Object { $_.Extension -in ".exe", ".dll" } | ForEach-Object {
    if ($visited.Add($_.FullName)) {
        $queue.Enqueue($_.FullName)
    }
}

$copiedDeps = 0
while ($queue.Count -gt 0) {
    $binary = $queue.Dequeue()
    $imports = & $objdump -p $binary 2>$null | Select-String -Pattern 'DLL Name:\s*(\S+)' | ForEach-Object {
        $_.Matches[0].Groups[1].Value
    }
    foreach ($dll in $imports) {
        $destPath = Join-Path $stageDir $dll
        if (Test-Path -LiteralPath $destPath) {
            if ($visited.Add($destPath)) { $queue.Enqueue($destPath) }
            continue
        }
        $srcPath = Join-Path $msysUcrtBin $dll
        if (Test-Path -LiteralPath $srcPath) {
            Copy-Item -LiteralPath $srcPath -Destination $destPath -Force
            $copiedDeps++
            if ($visited.Add($destPath)) { $queue.Enqueue($destPath) }
        }
    }
}
Write-Host "    Copied $copiedDeps transitive DLL dependencies."

Write-Host "==> Running isolated runtime self-test (no MSYS2 or GStreamer on PATH)..."
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$env:GST_PLUGIN_PATH = $null
$env:GST_PLUGIN_PATH_1_0 = $null
$env:GST_PLUGIN_SYSTEM_PATH_1_0 = $null
$env:QT_PLUGIN_PATH = $null

$stagedExe = Join-Path $stageDir "win-ios-mirror.exe"
$p = Start-Process -FilePath $stagedExe -ArgumentList "-n", "win-ios-mirror-selftest", "--mock-input" -PassThru
Start-Sleep -Seconds 3
if ($p.HasExited) {
    $env:PATH = $savedPath
    throw "Isolated self-test FAILED: win-ios-mirror.exe exited prematurely with code $($p.ExitCode) (0x$($p.ExitCode.ToString('X8')))"
}
$title = $p.MainWindowTitle
$p | Stop-Process -Force
Write-Host "    Isolated self-test PASSED (window title: '$title')."

$env:PATH = $savedPath

Write-Host "==> Creating portable ZIP..."
New-Item -ItemType Directory -Force -Path $artifactDir | Out-Null
$zipPath = Join-Path $artifactDir "win-ios-mirror-x64-portable.zip"
if (Test-Path -LiteralPath $zipPath) {
    Remove-Item -LiteralPath $zipPath -Force
}
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zipPath -CompressionLevel Optimal
$sizeMb = [Math]::Round((Get-Item $zipPath).Length / 1MB, 1)
Write-Host "==> Portable ZIP ready: $zipPath ($sizeMb MB)"
