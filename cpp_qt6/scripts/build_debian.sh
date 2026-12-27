#!/usr/bin/env bash
# Debian 13 (amd64): native build, CTest (Debug -Werror + Release), portable .zip bundle and native .deb.
# Uses official Debian packages (qt6-base-dev, cmake, ninja-build, g++, mdbtools, dpkg-dev, zip) and
# official libduckdb.so (from libduckdb-dev or pinned official release if unavailable in apt).
# Exit codes: 0 ok, 1 build/test/scan failure, 2 wrong host/arch, 3 missing official Debian package.
set -euo pipefail
shopt -s inherit_errexit

script_dir=$(cd -- "$(dirname -- "$0")" && pwd)
root=$(cd -- "$script_dir/.." && pwd)
repo_root=$(cd -- "$root/.." && pwd)
slug="mdb2sql-cpp-qt6"

fail() {
    echo "ERRO: $2" >&2
    exit "$1"
}

[ "$(uname -s)" = "Linux" ] || fail 2 "este script roda apenas em Linux (Debian amd64)"
[ "$(uname -m)" = "x86_64" ] || fail 2 "este script gera pacotes amd64 (arquitetura atual: $(uname -m))"
command -v dpkg-deb >/dev/null 2>&1 || fail 2 "dpkg-deb nao encontrado (este script e para Debian)"

missing=()
for pkg in cmake ninja-build g++ qt6-base-dev mdbtools dpkg-dev zip; do
    dpkg -s "$pkg" >/dev/null 2>&1 || missing+=("$pkg")
done
if [ "${#missing[@]}" -gt 0 ]; then
    fail 3 "faltam pacotes oficiais do Debian: sudo apt install ${missing[*]}"
fi

version=$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\+\([0-9][0-9.]*\).*/\1/p' "$root/CMakeLists.txt" | head -n1)
[ -n "$version" ] || fail 1 "nao foi possivel ler VERSION em CMakeLists.txt"
if [ -n "${MDB2SQL_SHORT_SHA:-}" ]; then
    [[ "$MDB2SQL_SHORT_SHA" =~ ^[0-9a-fA-F]{7,40}(-dirty)?$ ]] || fail 1 "MDB2SQL_SHORT_SHA invalido: $MDB2SQL_SHORT_SHA"
    short_sha="$MDB2SQL_SHORT_SHA"
else
    short_sha=$(git -C "$repo_root" rev-parse --short=12 HEAD 2>/dev/null) || fail 1 "git SHA indisponivel: defina MDB2SQL_SHORT_SHA"
fi
if [ -n "$(git -C "$repo_root" status --porcelain 2>/dev/null)" ] && [[ "$short_sha" != *-dirty ]]; then
    short_sha="${short_sha}-dirty"
fi

duckdb_so=""
if [ -n "${MDB2SQL_DUCKDB_DLL:-}" ] && [ -f "$MDB2SQL_DUCKDB_DLL" ]; then
    duckdb_so="$MDB2SQL_DUCKDB_DLL"
else
    for cand in /usr/lib/x86_64-linux-gnu/libduckdb.so /usr/lib/libduckdb.so "$repo_root/zig_imgui/zig-out/bin/libduckdb.so"; do
        if [ -f "$cand" ]; then
            duckdb_so="$cand"
            break
        fi
    done
fi
if [ -z "$duckdb_so" ]; then
    duck_ver="2.0.0"
    duck_sha256="993ad89e7dfca66cd6da994c2cad090c2fc160ddf9f550498a098ab4bb13cfb1"
    duck_dir="$root/.tools/libduckdb-${duck_ver}-linux-amd64"
    if [ ! -f "$duck_dir/.sha256-${duck_sha256}" ]; then
        command -v curl >/dev/null 2>&1 || fail 3 "falta curl para baixar libduckdb oficial"
        mkdir -p "$root/.tools"
        work=$(mktemp -d "$root/.tools/_libduckdb.XXXXXX")
        trap 'rm -rf -- "$work"' EXIT
        curl --proto '=https' --tlsv1.2 --connect-timeout 15 --max-time 300 -fsSL --retry 3 -o "$work/libduckdb.tar.gz" \
            "https://github.com/duckdb/duckdb/releases/download/v${duck_ver}/duckdb-shared-libs-linux-amd64.tar.gz"
        echo "${duck_sha256}  $work/libduckdb.tar.gz" | sha256sum -c --quiet - || fail 1 "sha256 do libduckdb nao confere"
        mkdir -p "$work/extracted"
        tar -xzf "$work/libduckdb.tar.gz" -C "$work/extracted"
        touch "$work/extracted/.sha256-${duck_sha256}"
        rm -rf -- "$duck_dir"
        mv "$work/extracted" "$duck_dir"
        rm -rf -- "$work"
        trap - EXIT
    fi
    duckdb_so="$duck_dir/libduckdb.so"
fi
[ -f "$duckdb_so" ] || fail 1 "libduckdb.so nao encontrada"

prefix_flags="-ffile-prefix-map=$repo_root=. -ffile-prefix-map=$HOME=~"
export QT_QPA_PLATFORM=offscreen

# 1. Debug (-Werror) build + full CTest
dev_dir="$root/build/Linux/native/dev"
cmake -S "$root" -B "$dev_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug \
    -DMDB2SQL_BUILD_TESTS=ON \
    -DMDB2SQL_DUCKDB_DLL="$duckdb_so" \
    -DCMAKE_CXX_FLAGS="$prefix_flags"
cmake --build "$dev_dir" -j"$(nproc)"
ctest --test-dir "$dev_dir" --output-on-failure

# 2. Release build + full CTest
rel_dir="$root/build/Linux/native/release"
cmake -S "$root" -B "$rel_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DMDB2SQL_BUILD_TESTS=ON \
    -DMDB2SQL_DUCKDB_DLL="$duckdb_so" \
    -DCMAKE_CXX_FLAGS="$prefix_flags"
cmake --build "$rel_dir" -j"$(nproc)"
ctest --test-dir "$rel_dir" --output-on-failure

# 3. Stage neutral stripped binary and scan for personal paths
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

bundle_dir="$stage/$slug"
mkdir -p "$bundle_dir"
install -m 755 "$rel_dir/mdb2sql_cpp_qt6" "$bundle_dir/$slug"
strip "$bundle_dir/$slug"
install -m 755 "$duckdb_so" "$bundle_dir/libduckdb.so"
bundled_duckdb=0
case "$duckdb_so" in
    /usr/lib/*) ;;
    *) bundled_duckdb=1 ;;
esac
install -m 644 "$root/resources/mdb2sql.png" "$bundle_dir/$slug.png"
if [ -f "$repo_root/LICENSE" ]; then
    install -m 644 "$repo_root/LICENSE" "$bundle_dir/LICENSE"
fi
if [ -f "$root/README.md" ]; then
    install -m 644 "$root/README.md" "$bundle_dir/README.md"
fi

cat >"$bundle_dir/$slug.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=mdb2sql (C++/Qt6)
Comment=Open Access, SQLite and DuckDB databases and export data
Exec=mdb2sql-cpp-qt6
Icon=mdb2sql-cpp-qt6
Terminal=false
Categories=Utility;Database;
EOF

cat >"$bundle_dir/README-DEBIAN.txt" <<'EOF'
mdb2sql (C++/Qt6) for Debian 13 amd64

Runtime dependencies (official Debian packages):
  sudo apt install libqt6widgets6 libqt6sql6-sqlite mdbtools

Run:
  ./mdb2sql-cpp-qt6
EOF

user_name=$(id -un)
if grep -a -q -F -e "$HOME" -e "/${user_name}/" "$bundle_dir/$slug"; then
    fail 1 "$bundle_dir/$slug contem caminho pessoal ($HOME ou /${user_name}/)"
fi
echo "Varredura binario Debian: 0 caminhos pessoais"

stage_out="$stage/out"
mkdir -p "$stage_out"

# 4. Portable .zip bundle
name="mdb2sql-${version}-${short_sha}-debian-amd64-cpp-qt6"
(cd "$stage" && zip -q -r -X "$stage_out/${name}.zip" "$slug")

# 5. Native Debian package (.deb)
pkg="$stage/deb"
mkdir -p "$pkg/usr/lib/$slug" "$pkg/usr/bin" "$pkg/DEBIAN"
install -m 755 "$bundle_dir/$slug" "$pkg/usr/lib/$slug/$slug"
if [ "$bundled_duckdb" -eq 1 ]; then
    install -m 755 "$bundle_dir/libduckdb.so" "$pkg/usr/lib/$slug/libduckdb.so"
fi
ln -s "../lib/$slug/$slug" "$pkg/usr/bin/$slug"
install -D -m 644 "$bundle_dir/$slug.desktop" "$pkg/usr/share/applications/$slug.desktop"
install -D -m 644 "$root/resources/mdb2sql.png" "$pkg/usr/share/icons/hicolor/256x256/apps/$slug.png"
install -D -m 644 "$root/README.md" "$pkg/usr/share/doc/$slug/README.md"
echo "License: GPL-2.0-or-later. Full text at /usr/share/common-licenses/GPL-2." >"$pkg/usr/share/doc/$slug/copyright"

mkdir -p "$stage/shlibs/debian"
printf 'Source: %s\n\nPackage: %s\nArchitecture: any\n' "$slug" "$slug" >"$stage/shlibs/debian/control"
shlib_targets=("$pkg/usr/lib/$slug/$slug")
if [ "$bundled_duckdb" -eq 1 ]; then
    shlib_targets+=("$pkg/usr/lib/$slug/libduckdb.so")
fi
depends=$(cd "$stage/shlibs" && dpkg-shlibdeps -l"$pkg/usr/lib/$slug" -O "${shlib_targets[@]}" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
[ -n "$depends" ] || fail 1 "dpkg-shlibdeps nao achou as dependencias"
extra_deps="mdbtools, libqt6sql6-sqlite"
if [ "$bundled_duckdb" -eq 0 ]; then
    extra_deps="$extra_deps, libduckdb-dev | libduckdb0"
fi

{
    echo "Package: $slug"
    echo "Version: $version"
    echo "Architecture: amd64"
    echo "Maintainer: Mauricio Menon <54405514+mauriciomenon@users.noreply.github.com>"
    echo "Section: database"
    echo "Priority: optional"
    echo "Installed-Size: $(du -sk --exclude=DEBIAN "$pkg" | cut -f1)"
    echo "Depends: $depends, $extra_deps"
    echo "Homepage: https://github.com/mauriciomenon/mdb2sql"
    echo "Description: mdb2sql (C++/Qt6): read-only viewer and exporter for Access, SQLite and DuckDB"
    echo " Opens Access (.accdb/.mdb via mdbtools), SQLite and DuckDB databases"
    echo " and exports to SQLite, DuckDB, XLSX and CSV."
} >"$pkg/DEBIAN/control"

dpkg-deb --root-owner-group --build "$pkg" "$stage_out/${name}.deb" >/dev/null
dpkg-deb --info "$stage_out/${name}.deb" >/dev/null || fail 1 "pacote .deb invalido"

(cd "$stage_out" && sha256sum -- * >SHA256SUMS.txt)
out_dir="$root/dist/debian/amd64"
mkdir -p "$(dirname "$out_dir")"
rm -rf -- "$out_dir"
mv "$stage_out" "$out_dir"
cat "$out_dir/SHA256SUMS.txt"
