# Monta os produtos em dist\.stage e so no fim troca dist\w11\amd64 (se algo falhar, os produtos anteriores ficam).
# Produtos: executavel unico, zip da pasta do app e instaladores NSIS e MSI (ver README-BUILD.txt, secao 4).
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
Set-Location $Root

$version = (Select-String -Path Cargo.toml -Pattern '^version = "(.+)"').Matches[0].Groups[1].Value
# o commit (12 digitos) no nome, como o SSA C++: cada build tem o seu nome e um exe aberto nao trava o novo (dono 16/12)
$commit = "$(git rev-parse --short=12 HEAD)".Trim()
if ($LASTEXITCODE -or -not $commit) { throw 'commit do git nao encontrado' }
if (git status --porcelain) { $commit += '-dirty' }  # arvore com alteracao: o nome nao e so o commit (PR 35)
$name = "mdb2sql-$version-$commit-w11-amd64-rust-tauri-svelte"

$stage = Join-Path $Root 'dist\.stage'
$out = Join-Path $Root 'dist\w11\amd64'
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore
New-Item -ItemType Directory -Force $stage, (Split-Path $out) | Out-Null

Copy-Item target\release\mdb2sql.exe (Join-Path $stage "$name.exe")
# o Tauri nomeia os instaladores com a versao; o curinga pega so o desta versao
Copy-Item "target\release\bundle\nsis\*_${version}_x64-setup.exe" (Join-Path $stage "$name-installer.exe")
Copy-Item "target\release\bundle\msi\*_${version}_x64_*.msi" (Join-Path $stage "$name-installer.msi")

# zip da pasta do app: o exe (UI, DuckDB, SQLite e mdbtools dentro), o README e o LICENSE (GPL v2)
$appDir = Join-Path $stage $name
New-Item -ItemType Directory $appDir | Out-Null
Copy-Item target\release\mdb2sql.exe, README.md, LICENSE $appDir
Compress-Archive -Path $appDir -DestinationPath (Join-Path $stage "$name.zip")
Remove-Item -Recurse -Force $appDir

if ((Get-ChildItem $stage).Count -ne 4) { throw "esperados 4 produtos em $stage; o nome dos instaladores do Tauri mudou?" }

Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction Ignore
# um exe aberto em dist\w11\amd64 impede a troca: Move-Item poria o novo dentro do velho, sem erro (PR 35)
if (Test-Path -LiteralPath $out) { throw "nao consegui apagar $out (um exe dele aberto?); os produtos novos estao em $stage" }
Move-Item -LiteralPath $stage -Destination $out
"Source: $(git describe --tags --always --dirty)"
Get-ChildItem $out | Select-Object FullName, Length
