#Requires -Version 5.1
# Configure, build and test the POC on Windows (Qt kit and MinGW taken from C:\Qt, as the SSA scripts do:
# tools\qt-detect.conf says Qt 6.12.1 mingw_64, compilers from C:\Qt\Tools\mingw*).
[CmdletBinding()]
param(
    [string]$Preset = "dev",
    [string]$QtRoot = "C:\Qt",
    [string]$QtVersion = "6.12.1",
    [string]$QtSubdir = "mingw_64",
    [switch]$SemTestes
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$qt = Join-Path $QtRoot "$QtVersion\$QtSubdir"
if (-not (Test-Path (Join-Path $qt "lib\cmake\Qt6\Qt6Config.cmake"))) { throw "Qt kit not found: $qt" }
$mingw = Get-ChildItem (Join-Path $QtRoot "Tools") -Directory -Filter "mingw*" |
    Sort-Object Name -Descending | Where-Object { Test-Path (Join-Path $_.FullName "bin\g++.exe") } |
    Select-Object -First 1
if (-not $mingw) { throw "MinGW not found under $QtRoot\Tools" }
$ninja = Join-Path $QtRoot "Tools\Ninja"
$cmakeBin = Join-Path $QtRoot "Tools\CMake_64\bin"
# MinGW first: another g++ on PATH (llvm-mingw) must not win.
$previous = @{ Path = $env:Path; QT_QPA_PLATFORM = $env:QT_QPA_PLATFORM; QT_QPA_FONTDIR = $env:QT_QPA_FONTDIR }
Push-Location $root
try {
    $env:Path = "$($mingw.FullName)\bin;$qt\bin;$ninja;$cmakeBin;$env:Path"
    $env:QT_QPA_PLATFORM = "offscreen"  # tests only: the console of the caller gets its own value back
    # Offscreen has no fonts of its own (every letter a wide square) and takes the first of a folder: only the one of the screen.
    $fontes = Join-Path $root "build\Windows\native\fontes"
    $null = New-Item -ItemType Directory -Force $fontes
    Copy-Item (Join-Path $env:SystemRoot "Fonts\segoeui*.ttf") $fontes
    $env:QT_QPA_FONTDIR = $fontes
    $cmakeArgs = @("--preset", $Preset, "-DCMAKE_PREFIX_PATH=$qt", "-DCMAKE_CXX_COMPILER=$($mingw.FullName)\bin\g++.exe")
    $cacheFile = Join-Path $root "build\Windows\native\$Preset\CMakeCache.txt"
    if (Test-Path $cacheFile) {
        $vkLine = Select-String -Path $cacheFile -Pattern "^Vulkan_INCLUDE_DIR:PATH=(.+)$" | Select-Object -First 1
        if ($vkLine -and -not (Test-Path $vkLine.Matches[0].Groups[1].Value)) {
            $cmakeArgs += "--fresh"
        }
    }
    $sccache = if (-not $env:MDB2SQL_NO_SCCACHE) { Get-Command sccache -ErrorAction Ignore } else { $null }
    if ($sccache) {
        $cmakeArgs += "-DCMAKE_CXX_COMPILER_LAUNCHER=$($sccache.Source)"
    } else {
        $cmakeArgs += "-DCMAKE_CXX_COMPILER_LAUNCHER="
    }
    cmake @cmakeArgs
    if ($LASTEXITCODE) { throw "configure failed" }
    cmake --build --preset $Preset
    if ($LASTEXITCODE) { throw "build failed" }
    if (-not $SemTestes) {
        ctest --preset $Preset
        if ($LASTEXITCODE) { throw "tests failed" }
    }
} finally {
    Pop-Location
    $env:Path = $previous.Path
    $env:QT_QPA_PLATFORM = $previous.QT_QPA_PLATFORM
    $env:QT_QPA_FONTDIR = $previous.QT_QPA_FONTDIR
}
