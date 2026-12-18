# Testes unitarios (zig build test) e o formato do fonte (zig fmt --check: A12, um arquivo fora do formato passava).
. (Join-Path $PSScriptRoot 'env_w11.ps1')

& $zig fmt --check src build.zig build.zig.zon
if ($LASTEXITCODE) { throw "zig fmt --check: os arquivos acima estao fora do formato (rode zig fmt neles)" }

& $zig build test --summary all
if ($LASTEXITCODE) { throw "zig build test falhou ($LASTEXITCODE)" }
