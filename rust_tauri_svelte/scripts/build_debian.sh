#!/usr/bin/env bash
# Debian 13 amd64: prepara as ferramentas fixas, compila o mdbtools 1.0.1 estatico, testa, gera o .deb e o .zip em
# dist/debian/amd64/. Chamado por ../build_debian_amd64.sh (num clone no disco do Linux; pelo Windows:
# build_debian_amd64_wsl.ps1). Codigos de saida: 0 ok, 1 falha de build/teste/varredura, 2 maquina/pasta errada
# ou arvore suja, 3 falta ferramenta ou pacote do sistema.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
slug=rust-tauri-svelte

fail() {
    echo "ERRO: $2" >&2
    exit "$1"
}

[ "$(uname -m)" = x86_64 ] || fail 2 "esta maquina e $(uname -m); o comando e para amd64 (sem build cruzado)"
case "$root" in
    /mnt/*) fail 2 "rode num clone no disco do Linux (ex.: ~/src/mdb2sql-rust-tauri-svelte), nao em $root" ;;
esac

# Um shell nao interativo (wsl.exe -e bash -c) nao tem a pasta do rustup no PATH
cargo_home=${CARGO_HOME:-$HOME/.cargo}
rustup_home=${RUSTUP_HOME:-$HOME/.rustup}
[ ! -d "$cargo_home/bin" ] || PATH="$cargo_home/bin:$PATH"
for tool in git curl rustup cargo node make gcc zip dpkg-deb; do
    command -v "$tool" >/dev/null || fail 3 "$tool nao encontrado"
done
# pacotes do sistema que o Tauri (WebKitGTK) pede para compilar; o .deb pede so as bibliotecas de execucao
missing=""
for p in build-essential pkg-config libwebkit2gtk-4.1-dev libgtk-3-dev libsoup-3.0-dev librsvg2-dev libxdo-dev libssl-dev; do
    dpkg -s "$p" >/dev/null 2>&1 || missing="$missing $p"
done
[ -z "$missing" ] || fail 3 "faltam pacotes: sudo apt install$missing"

if [ -n "$(git status --porcelain)" ]; then
    git status --short
    fail 2 "arvore com alteracoes nao commitadas; commite antes do build"
fi

version=$(sed -n 's/^version = "\(.*\)"/\1/p' Cargo.toml | head -n1)
source_id=$(git describe --tags --always --long 2>/dev/null || git rev-parse --short HEAD)
MDB2SQL_COMMIT=$(git rev-parse HEAD)
MDB2SQL_BUILD_TIME=$(date +%Y-%m-%dT%H:%M)  # ao lado do nome no Sobre (dono 15/12)
export MDB2SQL_COMMIT MDB2SQL_BUILD_TIME
echo "Source: $source_id  versao $version  commit $MDB2SQL_COMMIT ($MDB2SQL_BUILD_TIME)"

# no maximo 4 nucleos em todo build e teste (cargo e o C++ do DuckDB pelo jobserver do cargo), como no Windows; com
# menos de 6 GiB de RAM (o WSL2 daqui tem 4), 1: o DuckDB em 4 processos enchia a memoria e travava a VM. Quem chama
# pode dar outro numero em CARGO_BUILD_JOBS
min_ram_kib=$((6 * 1024 * 1024))
ram_kib=$(awk '/^MemTotal:/ { print $2 }' /proc/meminfo)
jobs=4
[[ "${ram_kib:-0}" -ge "$min_ram_kib" ]] || jobs=1
export CARGO_BUILD_JOBS="${CARGO_BUILD_JOBS:-$jobs}"
echo "Compilacao em $CARGO_BUILD_JOBS processo(s), RAM $((${ram_kib:-0} / 1024)) MiB"
if [ -z "${MDB2SQL_NO_SCCACHE:-}" ] && command -v sccache >/dev/null 2>&1; then
    RUSTC_WRAPPER="$(command -v sccache)"
    export RUSTC_WRAPPER
    export CARGO_INCREMENTAL=0 # o sccache recusa compilacao incremental
    # o WSL divide as portas com o Windows: na 4226 (a padrao) o servidor daqui respondia ao sccache de la, e o build caia
    export SCCACHE_SERVER_PORT="${SCCACHE_SERVER_PORT:-4227}"
fi

# --- ferramentas fixas em .tools/ (como no Windows) ---------------------------------------------------------
rustup toolchain install # le rust-toolchain.toml (Rust 1.99.1)
tauri_cli_version=2.12.4 # mesma do scripts/setup_tools.ps1
mkdir -p .tools/bin
if ! .tools/bin/cargo-tauri tauri --version 2>/dev/null | grep -q "$tauri_cli_version"; then
    cargo install --root .tools tauri-cli --version "$tauri_cli_version" --locked
fi
# pnpm (mesma versao do scripts/setup_tools.ps1; sha256 publicado no release), com store e cache em .tools (o Tauri
# chama "pnpm" no build)
pnpm_version=12.23.0
pnpm_sha256=b515e29f2ac1adc0fbe63173414a6682827baff24f17e7ad3476821bdef236ac
pnpm_tgz=.tools/pnpm-$pnpm_version-linux-x64.tar.gz
if ! echo "$pnpm_sha256  $pnpm_tgz" | sha256sum -c - >/dev/null 2>&1; then
    curl -fsSL --retry 3 -o "$pnpm_tgz" "https://github.com/pnpm/pnpm/releases/download/v$pnpm_version/pnpm-linux-x64.tar.gz" ||
        fail 3 "download do pnpm $pnpm_version falhou"
    echo "$pnpm_sha256  $pnpm_tgz" | sha256sum -c - >/dev/null 2>&1 || { rm -f "$pnpm_tgz"; fail 1 "sha256 do pnpm $pnpm_version errado"; }
fi
rm -rf .tools/pnpm
mkdir -p .tools/pnpm
tar -xzf "$pnpm_tgz" -C .tools/pnpm
PATH="$root/.tools/pnpm:$root/.tools/bin:$PATH"
export pnpm_config_store_dir="$root/.tools/pnpm-store" pnpm_config_cache_dir="$root/.tools/pnpm-cache"
# um node_modules ligado a outro store (o do corepack de antes) faz o install recusar; refeito do store de .tools
rm -rf ../node_modules ui/node_modules
pnpm --dir .. install --frozen-lockfile --filter mdb2sql-ui

# mdbtools 1.0.1 do fonte oficial (sha256 conferido), estatico e sem GLib: os exes so dependem da libc.
# Vai para dentro do binario do app (include_bytes! em src/backend/access.rs), como o do Windows.
mdbtools_dir=.tools/mdbtools-1.0.1-linux-amd64
if [ ! -x "$mdbtools_dir/mdb-export" ]; then
    tarball=mdbtools-1.0.1.tar.gz
    sha=ff9c425a88bc20bf9318a332eec50b17e77896eef65a0e69415ccb4e396d1812
    work=.tools/mdbtools-build
    rm -rf "${work:?}"
    mkdir -p "$work"
    curl -fsSL -o "$work/$tarball" "https://github.com/mdbtools/mdbtools/releases/download/v1.0.1/$tarball"
    echo "$sha  $work/$tarball" | sha256sum -c - >/dev/null || fail 1 "sha256 de $tarball errado"
    tar -xzf "$work/$tarball" -C "$work"
    (
        cd "$work/mdbtools-1.0.1"
        ./configure --disable-shared --enable-static --disable-glib --disable-man \
            CFLAGS="-O2 -ffile-prefix-map=$PWD=mdbtools-1.0.1" >/dev/null
        make -s -C src/libmdb >/dev/null
        make -s -C src/util mdb-tables mdb-schema mdb-export >/dev/null
    ) || fail 1 "compilacao do mdbtools falhou"
    mkdir -p "$mdbtools_dir"
    for exe in mdb-tables mdb-schema mdb-export; do
        install -m 755 "$work/mdbtools-1.0.1/src/util/$exe" "$mdbtools_dir/"
        strip "$mdbtools_dir/$exe"
    done
    install -m 644 "$work/mdbtools-1.0.1/COPYING" "$work/mdbtools-1.0.1/COPYING.LIB" "$mdbtools_dir/"
    echo "mdbtools 1.0.1 ($tarball, sha256 $sha), estatico, sem GLib" >"$mdbtools_dir/VERSION.txt"
    rm -rf "${work:?}"
fi

# --- build e testes --------------------------------------------------------------------------------------------
# caminhos neutros no binario: pasta do usuario e do projeto (Rust e o C/C++ do DuckDB e do SQLite embutidos)
export RUSTFLAGS="--remap-path-prefix=$HOME=~ --remap-path-prefix=$cargo_home=cargo --remap-path-prefix=$rustup_home=rustup --remap-path-prefix=$root=."
export CFLAGS="-ffile-prefix-map=$HOME=~ -ffile-prefix-map=$root=."
export CXXFLAGS="$CFLAGS"
export MDB2SQL_REQUIRE_MDBTOOLS=1
.tools/bin/cargo-tauri tauri build --bundles deb || fail 1 "cargo tauri build falhou"
cargo test --release || fail 1 "cargo test falhou"
pnpm --filter mdb2sql-ui test || fail 1 "teste do frontend falhou"

built=target/release/mdb2sql
deb=$(ls target/release/bundle/deb/*_"${version}"_amd64.deb)

# --- varredura de dados pessoais: binario e conteudo do .deb ----------------------------------------------------
user=$(id -un)
scan() {
    if grep -a -l -r -F -e "$HOME" -e "/$user/" -e "$(hostname)" "$@"; then
        fail 1 "caminho do usuario ou nome da maquina em: $*"
    fi
}
scan "$built"
check=$(mktemp -d)
dpkg-deb -x "$deb" "$check"
scan "$check"
rm -rf "${check:?}"
echo "Varredura: nenhum $HOME, /$user/ ou $(hostname) no binario nem no .deb"

# --- produtos ---------------------------------------------------------------------------------------------------
name="mdb2sql-$version-$(git rev-parse --short=12 HEAD)-debian-amd64-$slug"  # o commit no nome, como o SSA C++ (dono 16/12)
stage="$root/dist/.stage"
rm -rf "${stage:?}"
mkdir -p "$stage/$name"
cp "$deb" "$stage/$name.deb"
# zip: o binario (interface, DuckDB, SQLite e mdbtools dentro), README e LICENSE; precisa do WebKitGTK instalado
install -m 755 "$built" "$stage/$name/mdb2sql"
install -m 644 README.md LICENSE "$stage/$name/"
(cd "$stage" && zip -q -r -X "$name.zip" "$name")
rm -rf "${stage:?}/$name"
(cd "$stage" && sha256sum -- "$name".* >SHA256SUMS.txt)
out="$root/dist/debian/amd64"
rm -rf "${out:?}"
mkdir -p "$(dirname "$out")"
mv "$stage" "$out"
dpkg-deb -f "$out/$name.deb" Package Version Depends
cat "$out/SHA256SUMS.txt"
echo "Source: $source_id"
