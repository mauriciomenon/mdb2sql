# Testes do backend (go test) e do frontend (vitest). Rodar depois do build: o go:embed precisa de
# frontend/dist e o vitest de node_modules, e os dois sao criados pelo `wails build`.
. (Join-Path $PSScriptRoot 'env_w11.ps1')

go test ./...
if ($LASTEXITCODE) { throw "go test falhou ($LASTEXITCODE)" }
go vet ./...  # A12: o vet do Go (chamadas de Printf, copias de lock, codigo inalcancavel) nao rodava em lugar nenhum
if ($LASTEXITCODE) { throw "go vet falhou ($LASTEXITCODE)" }
pnpm --dir frontend exec vitest run 2>&1 | Tee-Object -Variable saida
if ($LASTEXITCODE) {
    # com a maquina carregada o worker do vitest as vezes nao sobe a tempo ("Timeout waiting for worker"): so esse
    # caso roda de novo; um teste que falha, mesmo de vez em quando, para aqui (A12: repetia em qualquer falha)
    if (-not ($saida -match 'Timeout waiting for worker')) { throw "vitest falhou ($LASTEXITCODE)" }
    'vitest: o worker nao subiu a tempo; repetindo uma vez'
    pnpm --dir frontend exec vitest run
    if ($LASTEXITCODE) { throw "vitest falhou ($LASTEXITCODE)" }
}
