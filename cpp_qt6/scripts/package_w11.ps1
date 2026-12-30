#Requires -Version 5.1
# Builds (unless -SemBuild) and packages mdb2sql (C++ + Qt 6) for Windows 11 amd64:
#   dist\w11\amd64\mdb2sql-<ver>-<sha>-w11-amd64-cpp-qt6.exe            single-file portable NSIS bundle
#   dist\w11\amd64\mdb2sql-<ver>-<sha>-w11-amd64-cpp-qt6-installer.exe  per-user NSIS installer
#   dist\w11\amd64\mdb2sql-<ver>-<sha>-w11-amd64-cpp-qt6.zip            portable zip bundle
#   dist\w11\amd64\SHA256SUMS.txt                                       SHA-256 checksums
[CmdletBinding()]
param(
    [string]$QtRoot = 'C:\Qt',
    [string]$QtVersion = '6.12.1',
    [string]$QtSubdir = 'mingw_64',
    [switch]$SemBuild,
    [switch]$SemTestes
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$repoRoot = (Resolve-Path (Join-Path $root '..')).Path
$qt = Join-Path $QtRoot "$QtVersion\$QtSubdir"
$windeployqt = Join-Path $qt 'bin\windeployqt.exe'
if (-not (Test-Path -LiteralPath $windeployqt -PathType Leaf)) {
    throw "windeployqt.exe not found: $windeployqt"
}
$mingw = Get-ChildItem -LiteralPath (Join-Path $QtRoot 'Tools') -Directory -Filter 'mingw*' |
    Sort-Object Name -Descending |
    Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'bin\g++.exe') -PathType Leaf } |
    Select-Object -First 1
if (-not $mingw) { throw "MinGW toolchain not found under $QtRoot\Tools" }

function Resolve-MakeNsis {
    $cmd = Get-Command 'makensis.exe' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $searchDirs = @(
        (Join-Path $root '.tools'),
        (Join-Path $repoRoot 'zig_imgui\.tools'),
        (Join-Path $repoRoot 'python_pyqt6\.tools'),
        (Join-Path $repoRoot 'go_wails_react\.tools')
    )
    foreach ($dir in $searchDirs) {
        if (-not (Test-Path -LiteralPath $dir -PathType Container)) { continue }
        $direct = Join-Path $dir 'nsis\makensis.exe'
        if (Test-Path -LiteralPath $direct -PathType Leaf) { return $direct }
        $found = Get-ChildItem -LiteralPath $dir -Directory -Filter 'nsis*' -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending |
            ForEach-Object {
                @(
                    (Join-Path $_.FullName 'makensis.exe'),
                    (Get-ChildItem -LiteralPath $_.FullName -Directory -Filter 'nsis*' -ErrorAction SilentlyContinue |
                        ForEach-Object { Join-Path $_.FullName 'makensis.exe' })
                )
            } |
            Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } |
            Select-Object -First 1
        if ($found) { return $found }
    }
    foreach ($p in @("${env:ProgramFiles(x86)}\NSIS\makensis.exe", "$env:ProgramFiles\NSIS\makensis.exe")) {
        if ($p -and (Test-Path -LiteralPath $p -PathType Leaf)) { return $p }
    }
    throw 'makensis.exe not found; install NSIS or run zig_imgui\scripts\setup_tools.ps1'
}

function Get-Sha256Hex {
    param([Parameter(Mandatory)][string]$FilePath)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $stream = [System.IO.File]::OpenRead($FilePath)
        try {
            $bytes = $sha.ComputeHash($stream)
            return ([System.BitConverter]::ToString($bytes) -replace '-', '').ToLowerInvariant()
        } finally {
            $stream.Dispose()
        }
    } finally {
        $sha.Dispose()
    }
}

$makensis = Resolve-MakeNsis

if (-not $SemBuild) {
    $buildArgs = @{
        Preset    = 'release'
        QtRoot    = $QtRoot
        QtVersion = $QtVersion
        QtSubdir  = $QtSubdir
    }
    if ($SemTestes) { $buildArgs.SemTestes = $true }
    & (Join-Path $PSScriptRoot 'build-windows.ps1') @buildArgs
    if ($LASTEXITCODE) { throw "Release build failed ($LASTEXITCODE)" }
}

$cmakeContent = Get-Content -LiteralPath (Join-Path $root 'CMakeLists.txt') -Raw
$verMatch = [regex]::Match($cmakeContent, '(?m)^\s*VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)')
if (-not $verMatch.Success) { throw 'Could not read VERSION from cpp_qt6/CMakeLists.txt' }
$version = $verMatch.Groups[1].Value

$commit = "$(git -C $repoRoot rev-parse --short=12 HEAD)".Trim()
if ($LASTEXITCODE -or -not $commit) { throw 'Could not resolve git commit' }
if (git -C $repoRoot status --porcelain) { $commit += '-dirty' }

$relDir = Join-Path $root 'build\Windows\native\release'
$srcExe = Join-Path $relDir 'mdb2sql_cpp_qt6.exe'
if (-not (Test-Path -LiteralPath $srcExe -PathType Leaf)) {
    throw "Release binary not found: $srcExe"
}
# -SemBuild: the exe may come from another commit; the one of the file name must be the one Help > About shows (UTF-16)
$exeBytes = [System.Text.Encoding]::Latin1.GetString([System.IO.File]::ReadAllBytes($srcExe))
$shownCommit = [System.Text.Encoding]::Latin1.GetString([System.Text.Encoding]::Unicode.GetBytes(($commit -replace '-dirty$')))
if (-not $exeBytes.Contains($shownCommit, [System.StringComparison]::Ordinal)) {
    throw "The release exe was not built from commit $commit; run without -SemBuild"
}
$iconPath = Join-Path $root 'resources\mdb2sql.ico'
if (-not (Test-Path -LiteralPath $iconPath -PathType Leaf)) {
    throw "Standard icon not found: $iconPath"
}

$name = "mdb2sql-$version-$commit-w11-amd64-cpp-qt6"
$stage = Join-Path $root "dist\.stage-$PID"
$keepStage = $false
# A failure leaves no partial package behind.
trap { if (-not $keepStage) { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore }; break }
$out = Join-Path $root 'dist\w11\amd64'
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore
$appDir = Join-Path $stage 'mdb2sql-cpp-qt6'
New-Item -ItemType Directory -Force -Path $appDir, (Split-Path $out -Parent) | Out-Null

$stagedExe = Join-Path $appDir 'mdb2sql-cpp-qt6.exe'
Copy-Item -LiteralPath $srcExe -Destination $stagedExe -Force

$prevPath = $env:Path
try {
    $env:Path = "$($mingw.FullName)\bin;$qt\bin;$prevPath"
    & $windeployqt --release --no-compiler-runtime --no-translations --no-opengl-sw $stagedExe | Out-Null
    if ($LASTEXITCODE) { throw "windeployqt failed ($LASTEXITCODE)" }
} finally {
    $env:Path = $prevPath
}

foreach ($dll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    $dllSrc = Join-Path $mingw.FullName "bin\$dll"
    if (-not (Test-Path -LiteralPath $dllSrc -PathType Leaf)) {
        throw "MinGW runtime DLL missing: $dllSrc"
    }
    Copy-Item -LiteralPath $dllSrc -Destination $appDir -Force
}

$duckDll = Join-Path $relDir 'duckdb.dll'
if (-not (Test-Path -LiteralPath $duckDll -PathType Leaf)) {
    throw "duckdb.dll missing from release build dir: $duckDll"
}
Copy-Item -LiteralPath $duckDll -Destination $appDir -Force

$mdbDir = Join-Path $relDir 'mdbtools'
foreach ($helper in @('mdb-export.exe', 'mdb-schema.exe')) {
    if (-not (Test-Path -LiteralPath (Join-Path $mdbDir $helper) -PathType Leaf)) {
        throw "mdbtools helper missing from release build dir: $mdbDir\$helper (set MDB2SQL_MDBTOOLS_DIR or run zig_imgui\scripts\setup_tools.ps1)"
    }
}
Copy-Item -LiteralPath $mdbDir -Destination (Join-Path $appDir 'mdbtools') -Recurse -Force
Copy-Item -LiteralPath (Join-Path $repoRoot 'LICENSE') -Destination $appDir -Force
Copy-Item -LiteralPath (Join-Path $root 'README.md') -Destination $appDir -Force

# 1. Portable .zip bundle
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zipPath = Join-Path $stage "$name.zip"
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $appDir, $zipPath, [System.IO.Compression.CompressionLevel]::Optimal, $true)

# 2. Single-file portable NSIS bundle (atomic extraction to %LOCALAPPDATA%\mdb2sql-cpp-qt6\portable\<id>)
$appFiles = @(Get-ChildItem -LiteralPath $appDir -Recurse -File | Sort-Object FullName)
$manifestLines = New-Object System.Collections.Generic.List[string]
$fileCheckLines = New-Object System.Collections.Generic.List[string]
foreach ($f in $appFiles) {
    $rel = $f.FullName.Substring($appDir.Length).TrimStart('\')
    $relPosix = $rel.Replace('\', '/')
    $hash = Get-Sha256Hex -FilePath $f.FullName
    $manifestLines.Add("$hash  $relPosix")
    $escapedRel = $rel.Replace('$', '$$')
    $fileCheckLines.Add(('IfFileExists "$3\{0}" 0 broken_copy' -f $escapedRel))
}
$shaAlg = [System.Security.Cryptography.SHA256]::Create()
try {
    $manifestBytes = [System.Text.Encoding]::UTF8.GetBytes(($manifestLines -join "`n"))
    $contentHash = ([System.BitConverter]::ToString($shaAlg.ComputeHash($manifestBytes)) -replace '-', '').ToLowerInvariant().Substring(0, 16)
} finally {
    $shaAlg.Dispose()
}
$contentId = "$version-$contentHash"
$ownPartial = "partial-$contentId-"
$portableExe = Join-Path $stage "$name.exe"
$portableNsi = Join-Path $stage 'portable.nsi'

$nsiLines = New-Object System.Collections.Generic.List[string]
foreach ($line in @(
    'Unicode true',
    '!include "FileFunc.nsh"',
    "Name `"MDB2SQL C++ Qt6 $version`"",
    "OutFile `"$portableExe`"",
    "VIProductVersion `"$version.0`"",
    "VIFileVersion `"$version.0`"",
    'VIAddVersionKey "ProductName" "MDB2SQL (C++ + Qt 6)"',
    "VIAddVersionKey `"ProductVersion`" `"$version`"",
    "VIAddVersionKey `"FileVersion`" `"$version`"",
    'VIAddVersionKey "FileDescription" "MDB2SQL (C++ + Qt 6) portable"',
    'VIAddVersionKey "CompanyName" "Mauricio Menon"',
    'VIAddVersionKey "LegalCopyright" "GPL-2.0-or-later"',
    'RequestExecutionLevel user',
    'SilentInstall silent',
    'AutoCloseWindow true',
    "Icon `"$iconPath`"",
    'SetCompressor /SOLID lzma',
    'Section',
    'StrCpy $9 $OUTDIR',
    'StrCpy $2 "$LOCALAPPDATA\mdb2sql-cpp-qt6\portable"',
    "StrCpy `$3 `"`$2\$contentId`"",
    'IfFileExists "$3\mdb2sql-cpp-qt6.exe" check_copy',
    'extract:',
    "System::Call 'Kernel32::GetCurrentProcessId() i .r4'",
    'ClearErrors',
    "SetOutPath `"`$2\$ownPartial`$4`"",
    "File /r `"$appDir\*.*`"",
    'SetOutPath "$2"',
    'IfErrors drop_partial',
    "Rename `"`$2\$ownPartial`$4`" `"`$3`"",
    'IfErrors 0 ready',
    'IfFileExists "$3\mdb2sql-cpp-qt6.exe" drop_partial',
    'ClearErrors',
    'RMDir /r "$3"',
    "Rename `"`$2\$ownPartial`$4`" `"`$3`"",
    'IfErrors 0 ready',
    'drop_partial:',
    "RMDir /r `"`$2\$ownPartial`$4`"",
    'IfFileExists "$3\mdb2sql-cpp-qt6.exe" ready',
    'MessageBox MB_ICONSTOP "Nao foi possivel preparar o programa em $3"',
    'SetErrorLevel 2',
    'Quit',
    'check_copy:'
)) { $nsiLines.Add($line) }
foreach ($chk in $fileCheckLines) { $nsiLines.Add($chk) }
foreach ($line in @(
    'Goto ready',
    'broken_copy:',
    'IfFileExists "$3\mdb2sql-cpp-qt6.exe" 0 extract',
    'ClearErrors',
    'FileOpen $8 "$3\mdb2sql-cpp-qt6.exe" a',
    'IfErrors ready',
    'FileClose $8',
    'RMDir /r "$3"',
    'Goto extract',
    'ready:',
    'FindFirst $5 $6 "$2\*"',
    'clean_loop:',
    'StrCmp $6 "" clean_done',
    'StrCmp $6 "." clean_next',
    'StrCmp $6 ".." clean_next',
    "StrCmp `$6 `"$contentId`" clean_next",
    "StrCpy `$7 `$6 $($ownPartial.Length)",
    "StrCmp `$7 `"$ownPartial`" clean_remove",
    'StrCpy $7 $6 8',
    'StrCmp $7 "partial-" clean_next',
    'IfFileExists "$2\$6\mdb2sql-cpp-qt6.exe" 0 clean_remove',
    'ClearErrors',
    'FileOpen $8 "$2\$6\mdb2sql-cpp-qt6.exe" a',
    'IfErrors clean_next',
    'FileClose $8',
    'clean_remove:',
    'RMDir /r "$2\$6"',
    'clean_next:',
    'FindNext $5 $6',
    'Goto clean_loop',
    'clean_done:',
    'FindClose $5',
    '${GetParameters} $0',
    'SetOutPath "$9"',
    'ExecWait ''"$3\mdb2sql-cpp-qt6.exe" $0'' $1',
    'SetErrorLevel $1',
    'SectionEnd'
)) { $nsiLines.Add($line) }

[System.IO.File]::WriteAllText($portableNsi, ($nsiLines -join "`r`n") + "`r`n", [System.Text.UTF8Encoding]::new($false))
& $makensis /V2 $portableNsi
if ($LASTEXITCODE -or -not (Test-Path -LiteralPath $portableExe -PathType Leaf)) {
    throw "makensis failed generating portable bundle ($LASTEXITCODE)"
}

# 3. Per-user NSIS installer (exact file/dir uninstall list generated from $appDir)
$uninstallNsh = Join-Path $stage 'uninstall_files.nsh'
$uninstLines = New-Object System.Collections.Generic.List[string]
foreach ($f in $appFiles) {
    $rel = $f.FullName.Substring($appDir.Length).TrimStart('\').Replace('$', '$$')
    $uninstLines.Add(('Delete "$INSTDIR\{0}"' -f $rel))
}
$appDirs = @(Get-ChildItem -LiteralPath $appDir -Recurse -Directory | Sort-Object { $_.FullName.Length } -Descending)
foreach ($d in $appDirs) {
    $rel = $d.FullName.Substring($appDir.Length).TrimStart('\').Replace('$', '$$')
    $uninstLines.Add(('RMDir "$INSTDIR\{0}"' -f $rel))
}
[System.IO.File]::WriteAllText($uninstallNsh, ($uninstLines -join "`r`n") + "`r`n", [System.Text.UTF8Encoding]::new($false))

$installerExe = Join-Path $stage "$name-installer.exe"
& $makensis /V2 '/DAPP_NAME=MDB2SQL (C++ + Qt 6)' '/DAPP_SLUG=mdb2sql-cpp-qt6' `
    "/DAPP_VERSION=$version" "/DAPP_DIR=$appDir" "/DUNINSTALL_LIST=$uninstallNsh" "/DOUT_FILE=$installerExe" `
    (Join-Path $PSScriptRoot 'installer.nsi')
if ($LASTEXITCODE -or -not (Test-Path -LiteralPath $installerExe -PathType Leaf)) {
    throw "makensis failed generating installer ($LASTEXITCODE)"
}

Remove-Item -LiteralPath $appDir, $portableNsi, $uninstallNsh -Recurse -Force

# 4. SHA256SUMS.txt
$outFiles = @(Get-ChildItem -LiteralPath $stage -File | Sort-Object Name)
$sumLines = foreach ($f in $outFiles) {
    '{0}  {1}' -f (Get-Sha256Hex -FilePath $f.FullName), $f.Name
}
[System.IO.File]::WriteAllText((Join-Path $stage 'SHA256SUMS.txt'), ($sumLines -join "`n") + "`n", [System.Text.Encoding]::ASCII)

Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction Ignore
if (Test-Path -LiteralPath $out) {
    $keepStage = $true
    throw "Could not replace $out (an executable inside may be open); new artifacts are in $stage"
}
Move-Item -LiteralPath $stage -Destination $out
Get-Content -LiteralPath (Join-Path $out 'SHA256SUMS.txt')
Get-ChildItem -LiteralPath $out | Select-Object FullName, Length
