# Traz a pasta de pacotes de um clone no WSL para o Windows. Copia para uma pasta ao lado, confere o sha256 de cada arquivo
# e so entao troca a anterior: uma copia que falha nao apaga o pacote que ja estava la. Sai com codigo 1 se algo nao bate.
# Usado pelos build_debian_amd64_wsl.ps1 das cinco versoes.
param([Parameter(Mandatory)][string]$Origem, [Parameter(Mandatory)][string]$Destino, [string]$Distro = '')
$ErrorActionPreference = 'Stop'
$wsl = if ($Distro) { @('-d', $Distro) } else { @() }
$novo = "$Destino.tmp"
if (Test-Path $novo) { Remove-Item -Recurse -Force $novo }
$null = New-Item -ItemType Directory -Force $novo
$novoLinux = (wsl.exe @wsl -e wslpath -a ($novo -replace '\\', '/')).Trim()

wsl.exe @wsl -e cp -rL "$Origem/." "$novoLinux/"
$falha = if ($LASTEXITCODE) { "copia de $Origem falhou (codigo $LASTEXITCODE)" }
$somas = @()
if (-not $falha) {
    $somas = @(wsl.exe @wsl -e bash -c "cd '$Origem' && find . -type f -exec sha256sum {} +")
    $diferentes = @($somas | Where-Object {
            $hash, $nome = $_ -split '\s+\*?', 2
            $arquivo = Join-Path $novo ($nome.Trim() -replace '^\./', '' -replace '/', '\')
            (Get-FileHash -LiteralPath $arquivo -Algorithm SHA256).Hash -ne $hash
        })
    if ($diferentes -or -not $somas) { $falha = "$($diferentes.Count) de $($somas.Count) arquivo(s) diferentes depois da copia" }
}
if ($falha) {
    Remove-Item -Recurse -Force $novo
    Write-Output $falha
    exit 1
}
if (Test-Path $Destino) { Remove-Item -Recurse -Force $Destino }
Move-Item -LiteralPath $novo -Destination $Destino
Write-Output "$Destino`: $($somas.Count) arquivos, sha256 conferido"
exit 0
