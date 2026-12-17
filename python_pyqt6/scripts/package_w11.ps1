# Monta os tres produtos em dist\.stage e so no fim troca dist\w11\amd64 (se algo falhar, os produtos anteriores ficam):
#   <nome>.exe            exe unico (build\dist\mdb2sql-pyqt.exe)
#   <nome>.zip            pasta do app (build\dist\mdb2sql\) dentro de uma pasta <nome>\
#   <nome>-installer.exe  instalador NSIS por usuario da mesma pasta (scripts\installer.nsi)
. (Join-Path $PSScriptRoot 'env_w11.ps1')

# -LiteralPath onde o cmdlet le o caminho como padrao: um clone com [ ] no caminho (robos do PR 35, D); o -Path do
# New-Item e o -Destination do Copy-Item ja sao literais (testado com [ab] na pasta, pwsh 7, PR 36)
$version = (Select-String -LiteralPath pyproject.toml -Pattern '^version = "(.+)"').Matches[0].Groups[1].Value
# o commit (12 digitos) no nome, como o SSA C++: cada build tem o seu nome e um exe aberto nao trava o novo (dono 16/12)
$commit = "$(git rev-parse --short=12 HEAD)".Trim()
if ($LASTEXITCODE -or -not $commit) { throw 'commit do git nao encontrado' }
if (git status --porcelain) { $commit += '-dirty' }  # arvore com alteracao: o nome nao e so o commit (PR 35)
$name = "mdb2sql-$version-$commit-w11-amd64-python-pyqt6"

$stage = Join-Path $Root 'dist\.stage'
$out = Join-Path $Root 'dist\w11\amd64'
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore
New-Item -ItemType Directory -Force $stage, (Split-Path $out) | Out-Null

Copy-Item -LiteralPath (Join-Path $Root 'build\dist\mdb2sql-pyqt.exe') -Destination (Join-Path $stage "$name.exe")

$appDir = Join-Path $Root 'build\dist\mdb2sql'
Copy-Item -LiteralPath (Join-Path $Root 'LICENSE') -Destination $appDir  # GPL v2 ou posterior: vai no zip e no instalador
$zipDir = Join-Path $stage $name
Copy-Item -LiteralPath $appDir -Destination $zipDir -Recurse
# o Compress-Archive 1.2.7 falha com [ ] no destino (mesmo com -LiteralPath); o ZipFile do .NET poe a pasta <nome>\ no zip igual
[System.IO.Compression.ZipFile]::CreateFromDirectory($zipDir, (Join-Path $stage "$name.zip"), [System.IO.Compression.CompressionLevel]::Optimal, $true)
Remove-Item -LiteralPath $zipDir -Recurse -Force

$makensis = Join-Path $Root '.tools\nsis\makensis.exe'
& $makensis /V2 "/DAPP_NAME=MDB2SQL (Python + PyQt6)" '/DAPP_SLUG=mdb2sql-python-pyqt6' "/DAPP_VERSION=$version" `
    "/DAPP_DIR=$appDir" "/DOUT_FILE=$(Join-Path $stage "$name-installer.exe")" (Join-Path $PSScriptRoot 'installer.nsi')
if ($LASTEXITCODE) { throw "makensis falhou ($LASTEXITCODE)" }

Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction Ignore
# um exe aberto em dist\w11\amd64 impede a troca: Move-Item poria o novo dentro do velho, sem erro (PR 35)
if (Test-Path -LiteralPath $out) { throw "nao consegui apagar $out (um exe dele aberto?); os produtos novos estao em $stage" }
Move-Item -LiteralPath $stage -Destination $out
"Source: $(git describe --tags --always --dirty)"
Get-ChildItem -LiteralPath $out | Select-Object FullName, Length
