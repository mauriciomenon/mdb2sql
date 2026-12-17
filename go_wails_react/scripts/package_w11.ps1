# Monta os produtos em dist\.stage e so no fim troca dist\w11\amd64 (se algo falhar, os produtos anteriores ficam).
# Os tres de sempre: executavel unico, zip da pasta do app e instalador NSIS (gerado pelo wails build -nsis).
$ErrorActionPreference = 'Stop'
# a path made from the folder of the repo goes with -LiteralPath where the cmdlet reads it as a pattern: a clone under a
# folder with [ ] in its name (PR 35 D); New-Item -Path and Copy-Item -Destination already take it as it is (tested with
# [ab] in the folder, pwsh 7, PR 36)
$Root = Split-Path $PSScriptRoot
Set-Location -LiteralPath $Root

$version = (Get-Content -LiteralPath (Join-Path $Root 'wails.json') -Raw | ConvertFrom-Json).info.productVersion
# o commit (12 digitos) no nome, como o SSA C++: cada build tem o seu nome e um exe aberto nao trava o novo (dono 16/12)
$commit = "$(git rev-parse --short=12 HEAD)".Trim()
if ($LASTEXITCODE -or -not $commit) { throw 'commit do git nao encontrado' }
if (git status --porcelain) { $commit += '-dirty' }  # arvore com alteracao: o nome nao e so o commit (PR 35)
$name = "mdb2sql-$version-$commit-w11-amd64-go-wails-react"

$stage = Join-Path $Root 'dist\.stage'
$out = Join-Path $Root 'dist\w11\amd64'
Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction Ignore
New-Item -ItemType Directory -Force $stage, (Split-Path $out) | Out-Null

# 1) executavel unico: o exe do Wails ja e autossuficiente (DuckDB estatico, UI e ferramentas embutidas)
$exe = Join-Path $Root 'build\bin\mdb2sql.exe'
Copy-Item -LiteralPath $exe -Destination (Join-Path $stage "$name.exe")

# 2) zip da pasta do app: <name>\mdb2sql.exe + LEIAME.txt + LICENSE (GPL v2)
$appDir = Join-Path $stage "zip\$name"
New-Item -ItemType Directory -Force $appDir | Out-Null
# relative to the location set above (taken as is, [ ] too); the text is checked by TestLicense (app_test.go)
Copy-Item build\bin\mdb2sql.exe, LICENSE $appDir
@(
    "MDB2SQL (Go + Wails + React) $version"
    ''
    'Abra mdb2sql.exe (nao precisa instalar). Abre Access (.accdb, .mdb), SQLite (.sqlite, .sqlite3, .db) e'
    'DuckDB (.duckdb) e exporta para .sqlite, .duckdb, .xlsx e .csv. Precisa do Microsoft Edge WebView2 Runtime'
    '(parte do Windows 11). Idiomas: ingles, portugues (Brasil), espanhol (Configuracoes > Idioma).'
    'Access sem nada instalado: mdbtools embutido (ou o driver ODBC do Access 64 bits, se existir). O Access e'
    'convertido uma vez para SQLite; ao sair sem ter salvo (Arquivo > Salvar), o programa pergunta se salva.'
    'Cache das ferramentas embutidas: %LOCALAPPDATA%\mdb2sql\go-wails-react-<versao>-<build>.'
    'Codigo: https://github.com/mauriciomenon/mdb2sql  e  https://gitlab.com/mauricio.menon/mdb2sql'
    'Licenca: GPL v2 ou posterior (arquivo LICENSE)'
) | Set-Content -LiteralPath (Join-Path $appDir 'LEIAME.txt') -Encoding utf8
# o Compress-Archive 1.2.7 falha com [ ] no caminho do zip mesmo com -LiteralPath: o ZipFile do .NET, com a pasta no zip
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($appDir, (Join-Path $stage "$name.zip"), [IO.Compression.CompressionLevel]::Optimal, $true)
Remove-Item -LiteralPath (Join-Path $stage 'zip') -Recurse -Force

# 3) instalador
Copy-Item -LiteralPath (Join-Path $Root 'build\bin\mdb2sql-amd64-installer.exe') -Destination (Join-Path $stage "$name-installer.exe")

Remove-Item -LiteralPath $out -Recurse -Force -ErrorAction Ignore
# um exe aberto em dist\w11\amd64 impede a troca: Move-Item poria o novo dentro do velho, sem erro (PR 35)
if (Test-Path -LiteralPath $out) { throw "nao consegui apagar $out (um exe dele aberto?); os produtos novos estao em $stage" }
Move-Item -LiteralPath $stage -Destination $out
"Source: $(git describe --tags --always --dirty)"
Get-ChildItem -LiteralPath $out | Select-Object FullName, Length
