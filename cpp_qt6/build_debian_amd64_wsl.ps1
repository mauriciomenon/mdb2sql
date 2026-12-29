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

# Copia de volta, conferida; o pacote anterior so sai depois da conferencia.
$linuxDist = (wsl.exe -d Debian -e bash -c 'printf %s "$HOME/src/mdb2sql-cpp-qt6/cpp_qt6/dist/debian/amd64"').Trim()
& (Join-Path $PSScriptRoot '..\scripts\copia_dist_do_wsl.ps1') -Origem $linuxDist -Destino (Join-Path $PSScriptRoot 'dist\debian\amd64') -Distro Debian
if ($LASTEXITCODE) { exit 1 }
Write-Output "Source: $(git describe --tags --always)"
