# Ambiente comum de build e teste (dot-source: . scripts\env_w11.ps1): define $zig. Vai para a raiz do subprojeto.
# Usa o Zig de .tools/ (setup_tools.ps1) quando existe; senao o `zig` do PATH.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
# -LiteralPath: num clone com [ ] no caminho o -Path le [ ] como curinga (PR 35)
Set-Location -LiteralPath $Root

$zig = Get-ChildItem -LiteralPath (Join-Path $Root '.tools') -Directory -Filter 'zig-*' -ErrorAction Ignore |
    ForEach-Object { Join-Path $_.FullName 'zig.exe' } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $zig) { $zig = (Get-Command zig -ErrorAction Ignore).Source }
if (-not $zig) { throw 'Zig nao encontrado: rode scripts\setup_tools.ps1 (baixa o Zig fixado para .tools/)' }
"Zig $(& $zig version): $zig"
