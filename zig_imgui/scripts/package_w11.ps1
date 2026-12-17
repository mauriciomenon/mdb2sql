# Monta os tres produtos Windows em dist\.stage e so no fim troca dist\w11\amd64 (se algo falhar, os anteriores ficam):
#   mdb2sql-<versao>-<commit>-w11-amd64-zig-imgui.exe             executavel unico (zig-out\onefile)
#   mdb2sql-<versao>-<commit>-w11-amd64-zig-imgui.zip             pasta do app
#   mdb2sql-<versao>-<commit>-w11-amd64-zig-imgui-installer.exe   instalador NSIS (por usuario, sem administrador)
# Caminho feito da pasta do repo vai com -LiteralPath onde o cmdlet le o caminho como padrao (num clone com [ ] no caminho
# o -Path le [ ] como curinga, PR 35); o -Path do New-Item e o -Destination do Copy-Item ja sao literais (testado com [ab]
# na pasta, pwsh 7, PR 36)
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
Set-Location -LiteralPath $Root

$version = (Select-String -LiteralPath (Join-Path $Root 'build.zig.zon') -Pattern '\.version = "(.+)"').Matches[0].Groups[1].Value
# o commit (12 digitos) no nome, como o SSA C++: cada build tem o seu nome e um exe aberto nao trava o novo (dono 16/12)
$commit = "$(git rev-parse --short=12 HEAD)".Trim()
if ($LASTEXITCODE -or -not $commit) { throw 'commit do git nao encontrado' }
if (git status --porcelain) { $commit += '-dirty' }  # arvore com alteracao: o nome nao e so o commit (PR 35)
$name = "mdb2sql-$version-$commit-w11-amd64-zig-imgui"
$makensis = Get-ChildItem -LiteralPath (Join-Path $Root '.tools') -Directory -Filter 'nsis-*' -ErrorAction Ignore |
    ForEach-Object { Join-Path $_.FullName 'makensis.exe' } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $makensis) { throw 'NSIS nao encontrado: rode scripts\setup_tools.ps1' }

$stage = Join-Path $Root 'dist\.stage'
$out = Join-Path $Root 'dist\w11\amd64'
$bin = Join-Path $Root 'zig-out\bin'
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore
$app = Join-Path $stage 'mdb2sql-zig-imgui'
New-Item -ItemType Directory -Force (Join-Path $app 'mdbtools'), (Split-Path $out) | Out-Null

# pasta do app: exe, duckdb.dll, extensao sqlite e mdbtools\ (o .pdb fica de fora)
Copy-Item -LiteralPath (Join-Path $bin 'mdb2sql-zig.exe'), (Join-Path $bin 'duckdb.dll'), (Join-Path $bin 'sqlite_scanner.duckdb_extension') -Destination $app
Get-ChildItem -LiteralPath (Join-Path $bin 'mdbtools') | Copy-Item -Destination (Join-Path $app 'mdbtools')
Copy-Item -LiteralPath (Join-Path $Root 'README.md') -Destination (Join-Path $app 'README.md')
Copy-Item -LiteralPath (Join-Path $Root 'LICENSE') -Destination (Join-Path $app 'LICENSE') # GPL v2 (texto integral)

Copy-Item -LiteralPath (Join-Path $Root 'zig-out\onefile\mdb2sql-zig-onefile.exe') -Destination (Join-Path $stage "$name.exe")
# o Compress-Archive 1.2.7 falha com [ ] no caminho do zip mesmo com -LiteralPath: o ZipFile do .NET, com a pasta no zip
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($app, (Join-Path $stage "$name.zip"), [IO.Compression.CompressionLevel]::Optimal, $true)

& $makensis /V2 "/DVERSION=$version" "/DAPPDIR=$app" "/DOUTFILE=$(Join-Path $stage "$name-installer.exe")" scripts\installer.nsi
if ($LASTEXITCODE) { throw "makensis falhou ($LASTEXITCODE)" }
Remove-Item -LiteralPath $app -Recurse -Force # o zip e o instalador ja levam a pasta

Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction Ignore
# um exe aberto em dist\w11\amd64 impede a troca: Move-Item poria o novo dentro do velho, sem erro (PR 35)
if (Test-Path -LiteralPath $out) { throw "nao consegui apagar $out (um exe dele aberto?); os produtos novos estao em $stage" }
Move-Item -LiteralPath $stage -Destination $out
"Source: $(git describe --tags --always --dirty)"
Get-ChildItem -LiteralPath $out -File | Select-Object Name, Length
