# Ambiente comum de build e teste (dot-source: . scripts\env_w11.ps1). Vai para a raiz do subprojeto.
# Build e teste usam as mesmas flags para o cargo reaproveitar o DuckDB ja compilado.
$ErrorActionPreference = 'Stop'
$Root = Split-Path $PSScriptRoot
Set-Location -LiteralPath $Root # -LiteralPath: num clone com [ ] no caminho o -Path le [ ] como curinga (PR 35)

# troca a pasta do usuario (registry do cargo) e a pasta do projeto por caminhos neutros nas mensagens do binario
$env:RUSTFLAGS = "--remap-path-prefix=$HOME=~ --remap-path-prefix=$Root=."
# o duckdb bundled e C++ compilado pelo MSVC (crate cc le CFLAGS/CXXFLAGS); /d1trimfile tira o prefixo do __FILE__
$env:CFLAGS = "/d1trimfile:$Root\"
$env:CXXFLAGS = "/d1trimfile:$Root\"

# commit (hash completo) no dialogo Sobre (build.rs), como Go, Python e Zig; o mesmo valor no build e no teste evita recompilar
$env:MDB2SQL_COMMIT = (git rev-parse HEAD)

# no maximo 4 nucleos em todo build e teste (cargo e o C++ do DuckDB pelo jobserver do cargo): a maquina continua usavel
$env:CARGO_BUILD_JOBS = '4'

# cache compartilhado de compilacao (sccache) e linker rapido (lld-link), quando instalados localmente
if ($env:MDB2SQL_NO_SCCACHE) {
    Remove-Item Env:RUSTC_WRAPPER -ErrorAction Ignore
} else {
    $sccache = Get-Command sccache -ErrorAction Ignore
    if ($sccache) {
        $env:RUSTC_WRAPPER = $sccache.Source
        $env:CARGO_INCREMENTAL = '0' # o sccache recusa compilacao incremental
    }
}
if ($env:MDB2SQL_NO_LLD) {
    Remove-Item Env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER -ErrorAction Ignore
} else {
    $lld = Get-Command lld-link -ErrorAction Ignore
    $lldPath = if ($lld) { $lld.Source } else {
        Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Tools\Llvm\x64\bin\lld-link.exe' -ErrorAction Ignore |
            Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
    if ($lldPath) { $env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER = $lldPath }
}

# o build oficial sempre leva o mdbtools dentro do exe: sem .tools\mdbtools-1.0.1-w11-amd64\ o build.rs para
$env:MDB2SQL_REQUIRE_MDBTOOLS = '1'

# pnpm fixo de setup_tools.ps1 (.tools\pnpm), com store e cache tambem em .tools: nada do pnpm fica fora desta pasta
if (Test-Path -LiteralPath (Join-Path $Root '.tools\pnpm\pnpm.exe')) {
    $env:PATH = "$Root\.tools\pnpm;$env:PATH"
    $env:pnpm_config_store_dir = "$Root\.tools\pnpm-store"
    $env:pnpm_config_cache_dir = "$Root\.tools\pnpm-cache"
}
