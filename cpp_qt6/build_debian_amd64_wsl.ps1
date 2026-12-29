# Gera os pacotes Debian amd64 pelo WSL (distro Debian) e traz o resultado para dist\debian\amd64\.
# O build Linux nao roda na pasta do Windows, so compila num clone dele: este script mantem um
# clone no disco do Linux (~/src/mdb2sql-cpp-qt6), coloca nele o MESMO commit do Windows, roda o build la e copia
# dist/debian/amd64 de volta, conferindo o sha256 de cada arquivo.
# Uso (nesta pasta, arvore commitada): pwsh -NoProfile -File .\build_debian_amd64_wsl.ps1
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
Set-Location $root

if (git status --porcelain --untracked-files=no) { Write-Output 'Arvore com alteracoes nao commitadas; commite antes.'; exit 2 }
$commit = (git rev-parse HEAD).Trim()
$repo = (git rev-parse --show-toplevel).Trim()
$winRepo = (wsl.exe -d Debian -e wslpath -a $repo).Trim()

# O clone Linux busca o commit direto do repo do Windows; as pastas .tools/ (downloads conferidos) ficam.
$linux = @"
set -euo pipefail
src="`$HOME/src/mdb2sql-cpp-qt6"
if [ ! -d "`$src/.git" ]; then mkdir -p "`$HOME/src"; git clone -q '$winRepo' "`$src"; fi
cd "`$src"
git fetch -q '$winRepo' '$commit'
git checkout -q --detach '$commit'
# cpp_qt6/build fica: a compilacao seguinte so refaz o que mudou; o pacote pela metade o proprio build apaga
git clean -q -fdx -e cpp_qt6/.tools -e zig_imgui/.tools -e cpp_qt6/build
bash cpp_qt6/scripts/build_debian.sh
"@ -replace "`r", ''
wsl.exe -d Debian -e bash -c $linux
if ($LASTEXITCODE) { Write-Output "build Debian falhou no WSL (codigo $LASTEXITCODE)"; exit $LASTEXITCODE }

# Copia de volta para uma pasta ao lado e confere: cada arquivo tem de ter o mesmo sha256 do arquivo no Linux. O pacote
# anterior so sai depois da conferencia.
$final = Join-Path $root 'dist\debian\amd64'
$dest = "$final.tmp"
$linuxDist = (wsl.exe -d Debian -e bash -c 'printf %s "$HOME/src/mdb2sql-cpp-qt6/cpp_qt6/dist/debian/amd64"').Trim()
$winDest = (wsl.exe -d Debian -e wslpath -a $dest.Replace('\', '/')).Trim()
if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
New-Item -ItemType Directory -Force $dest | Out-Null
wsl.exe -d Debian -e cp -rL "$linuxDist/." "$winDest/"
if ($LASTEXITCODE) { Remove-Item -Recurse -Force $dest; Write-Output "copia de $linuxDist falhou (codigo $LASTEXITCODE)"; exit 1 }
$sums = wsl.exe -d Debian -e bash -c "cd '$linuxDist' && find . -type f -exec sha256sum {} +"
$bad = 0
foreach ($line in $sums) {
    $hash, $rel = ($line -split '\s+', 2)
    $file = Join-Path $dest ($rel.Trim().TrimStart('.', '/') -replace '/', '\')
    if ((Get-FileHash $file SHA256).Hash.ToLower() -ne $hash) { Write-Output "  DIFERENTE: $rel"; $bad++ }
}
if ($bad) { Remove-Item -Recurse -Force $dest; Write-Output "$bad arquivo(s) diferentes depois da copia"; exit 1 }
if (Test-Path $final) { Remove-Item -Recurse -Force $final }
Move-Item $dest $final
Write-Output "Source: $(git describe --tags --always) -> $final ($(@($sums).Count) arquivos, sha256 conferido)"
