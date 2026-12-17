# Monta os produtos em dist\.stage e so no fim troca dist\w11\amd64 (se algo falhar, os produtos anteriores ficam).
# Produtos: executavel unico, zip da pasta do app e instaladores NSIS e MSI (ver README-BUILD.txt, secao 4).
# Caminho feito da pasta do repo vai com -LiteralPath onde o cmdlet le o caminho como padrao (num clone com [ ] no caminho
# o -Path le [ ] como curinga, PR 35); o -Path do New-Item e o -Destination do Copy-Item ja sao literais (testado com [ab]
# na pasta, pwsh 7, PR 36)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
Set-Location -LiteralPath $Root

$version = (Select-String -LiteralPath (Join-Path $Root 'Cargo.toml') -Pattern '^version = "(.+)"').Matches[0].Groups[1].Value
# o commit (12 digitos) no nome, como o SSA C++: cada build tem o seu nome e um exe aberto nao trava o novo (dono 16/12)
$commit = "$(git rev-parse --short=12 HEAD)".Trim()
if ($LASTEXITCODE -or -not $commit) { throw 'commit do git nao encontrado' }
if (git status --porcelain) { $commit += '-dirty' }  # arvore com alteracao: o nome nao e so o commit (PR 35)
$name = "mdb2sql-$version-$commit-w11-amd64-rust-tauri-svelte"

$stage = Join-Path $Root 'dist\.stage'
$out = Join-Path $Root 'dist\w11\amd64'
$release = Join-Path $Root 'target\release'
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore
New-Item -ItemType Directory -Force $stage, (Split-Path $out) | Out-Null

Copy-Item -LiteralPath (Join-Path $release 'mdb2sql.exe') -Destination (Join-Path $stage "$name.exe")
# o Tauri nomeia os instaladores com a versao; o filtro pega so o desta versao (o arquivo achado segue literal no pipeline)
Get-ChildItem -LiteralPath (Join-Path $release 'bundle\nsis') -Filter "*_${version}_x64-setup.exe" | Copy-Item -Destination (Join-Path $stage "$name-installer.exe")
Get-ChildItem -LiteralPath (Join-Path $release 'bundle\msi') -Filter "*_${version}_x64_*.msi" | Copy-Item -Destination (Join-Path $stage "$name-installer.msi")

# zip da pasta do app: o exe (UI, DuckDB, SQLite e mdbtools dentro), o README e o LICENSE (GPL v2)
$appDir = Join-Path $stage $name
New-Item -ItemType Directory $appDir | Out-Null
Copy-Item -LiteralPath (Join-Path $release 'mdb2sql.exe'), (Join-Path $Root 'README.md'), (Join-Path $Root 'LICENSE') -Destination $appDir
# o Compress-Archive 1.2.7 falha com [ ] no caminho do zip mesmo com -LiteralPath: o ZipFile do .NET, com a pasta no zip
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($appDir, (Join-Path $stage "$name.zip"), [IO.Compression.CompressionLevel]::Optimal, $true)
Remove-Item -LiteralPath $appDir -Recurse -Force

if ((Get-ChildItem -LiteralPath $stage).Count -ne 4) { throw "esperados 4 produtos em $stage; o nome dos instaladores do Tauri mudou?" }

Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction Ignore
# um exe aberto em dist\w11\amd64 impede a troca: Move-Item poria o novo dentro do velho, sem erro (PR 35)
if (Test-Path -LiteralPath $out) { throw "nao consegui apagar $out (um exe dele aberto?); os produtos novos estao em $stage" }
Move-Item -LiteralPath $stage -Destination $out
"Source: $(git describe --tags --always --dirty)"
Get-ChildItem -LiteralPath $out | Select-Object FullName, Length
