#!/usr/bin/env bash
# Arch Linux x86_64: native build, CTest (Debug -Werror + Release), portable .zip bundle and native .pkg.tar.zst.
# Uses only official Arch pacman packages (never AUR) plus static mdbtools 1.0.1 compiled from the official tarball.
# Exit codes: 0 ok, 1 build/test/scan failure, 2 wrong host/arch, 3 missing official pacman package.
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

[ "$(uname -s)" = "Linux" ] || fail 2 "este script roda apenas em Linux (Arch x86_64)"
[ "$(uname -m)" = "x86_64" ] || fail 2 "este script gera pacotes x86_64 (arquitetura atual: $(uname -m))"
command -v pacman >/dev/null 2>&1 || fail 2 "pacman nao encontrado (este script e para Arch Linux)"

missing=()
for pkg in cmake ninja gcc qt6-base duckdb curl libarchive; do
    pacman -Q "$pkg" >/dev/null 2>&1 || missing+=("$pkg")
done
for cmd in bsdtar strip make; do
    command -v "$cmd" >/dev/null 2>&1 || missing+=("$cmd")
done
if [ "${#missing[@]}" -gt 0 ]; then
    fail 3 "faltam ferramentas/pacotes oficiais do Arch (nunca AUR): ${missing[*]}"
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

# 1. Static mdbtools 1.0.1 from verified official release tarball (no AUR, no libmdb.so)
mdbtools_version="1.0.1"
mdbtools_sha256="ff9c425a88bc20bf9318a332eec50b17e77896eef65a0e69415ccb4e396d1812"
mdb_dir="$root/.tools/mdbtools-${mdbtools_version}-linux"
if [ ! -f "$mdb_dir/.sha256-${mdbtools_sha256}" ]; then
    work="$root/.tools/_mdbtools"
    rm -rf -- "$work"
    mkdir -p "$work"
    curl --proto '=https' --tlsv1.2 --connect-timeout 15 --max-time 300 -fsSL --retry 3 -o "$work/src.tar.gz" \
        "https://github.com/mdbtools/mdbtools/releases/download/v${mdbtools_version}/mdbtools-${mdbtools_version}.tar.gz"
    echo "${mdbtools_sha256}  $work/src.tar.gz" | sha256sum -c --quiet - || fail 1 "sha256 do mdbtools nao confere"
    tar -xzf "$work/src.tar.gz" -C "$work"
    (
        cd "$work/mdbtools-${mdbtools_version}"
        CFLAGS="-O2 -ffile-prefix-map=$work=mdbtools" ./configure \
            --disable-shared --enable-static --disable-glib --disable-man >../configure.log
        make -j"$(nproc)" >../make.log
    )
    rm -rf -- "$mdb_dir"
    mkdir -p "$mdb_dir"
    for tool in mdb-tables mdb-schema mdb-export; do
        install -m 755 "$work/mdbtools-${mdbtools_version}/src/util/$tool" "$mdb_dir/$tool"
        strip "$mdb_dir/$tool"
    done
    install -m 644 "$work/mdbtools-${mdbtools_version}/COPYING" \
        "$work/mdbtools-${mdbtools_version}/COPYING.LIB" "$mdb_dir/"
    rm -rf -- "$work"
    touch "$mdb_dir/.sha256-${mdbtools_sha256}"
fi

prefix_flags="-ffile-prefix-map=$repo_root=. -ffile-prefix-map=$HOME=~"
export QT_QPA_PLATFORM=offscreen

# 2. Debug (-Werror) build + full CTest
dev_dir="$root/build/Linux/native/dev"
cmake -S "$root" -B "$dev_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug \
    -DMDB2SQL_BUILD_TESTS=ON \
    -DMDB2SQL_MDBTOOLS_DIR="$mdb_dir" \
    -DCMAKE_CXX_FLAGS="$prefix_flags"
cmake --build "$dev_dir" -j"$(nproc)"
ctest --test-dir "$dev_dir" --output-on-failure

# 3. Release build + full CTest
rel_dir="$root/build/Linux/native/release"
cmake -S "$root" -B "$rel_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DMDB2SQL_BUILD_TESTS=ON \
    -DMDB2SQL_MDBTOOLS_DIR="$mdb_dir" \
    -DCMAKE_CXX_FLAGS="$prefix_flags"
cmake --build "$rel_dir" -j"$(nproc)"
ctest --test-dir "$rel_dir" --output-on-failure

# 4. Stage neutral stripped binaries and scan for personal paths
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

bundle_dir="$stage/$slug"
mkdir -p "$bundle_dir/mdbtools"
install -m 755 "$rel_dir/mdb2sql_cpp_qt6" "$bundle_dir/$slug"
strip "$bundle_dir/$slug"
install -m 755 "$mdb_dir"/mdb-* "$bundle_dir/mdbtools/"
install -m 644 "$mdb_dir"/COPYING* "$bundle_dir/mdbtools/"
install -m 644 "$root/resources/mdb2sql.png" "$bundle_dir/$slug.png"
if [ -f "$repo_root/LICENSE" ]; then
    install -m 644 "$repo_root/LICENSE" "$bundle_dir/LICENSE"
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

cat >"$bundle_dir/README-ARCH.txt" <<'EOF'
mdb2sql (C++/Qt6) for Arch Linux x86_64

Runtime dependencies (official Arch pacman packages):
  pacman -S qt6-base duckdb

Run:
  ./mdb2sql-cpp-qt6
EOF

user_name=$(id -un)
for bin in "$bundle_dir/$slug" "$bundle_dir"/mdbtools/mdb-*; do
    if grep -a -q -F -e "$HOME" -e "/${user_name}/" "$bin"; then
        fail 1 "$bin contem caminho pessoal ($HOME ou /${user_name}/)"
    fi
done
echo "Varredura binarios Arch: 0 caminhos pessoais"

# Everything goes to the stage first: a failure below keeps the packages of the last good run.
out_dir="$stage/out"
mkdir -p "$out_dir"

# 5. Portable .zip bundle (via native bsdtar)
zip_name="mdb2sql-${version}-${short_sha}-arch-amd64-cpp-qt6.zip"
(cd "$stage" && bsdtar -a -cf "$out_dir/$zip_name" "$slug")

# 6. Native installable Arch package (.pkg.tar.zst, zero AUR)
# Uses makepkg when fakeroot is available, or native bsdtar --uid 0 --gid 0 --zstd otherwise.
if command -v makepkg >/dev/null 2>&1 && command -v fakeroot >/dev/null 2>&1; then
    pkg_work="$stage/makepkg"
    mkdir -p "$pkg_work"
    cp -a "$bundle_dir" "$pkg_work/$slug"
    cat >"$pkg_work/PKGBUILD" <<EOF
pkgname=$slug
pkgver=$version
pkgrel=1
pkgdesc='mdb2sql (C++/Qt6): read-only viewer and exporter for Access, SQLite and DuckDB'
arch=('x86_64')
url='https://github.com/mauriciomenon/mdb2sql'
license=('GPL-2.0-or-later')
depends=('qt6-base' 'duckdb')
options=('!debug' '!strip')

package() {
    install -d "\$pkgdir/usr/lib/$slug/mdbtools" "\$pkgdir/usr/bin"
    install -m 755 "\$startdir/$slug/$slug" "\$pkgdir/usr/lib/$slug/$slug"
    install -m 755 "\$startdir/$slug"/mdbtools/mdb-* "\$pkgdir/usr/lib/$slug/mdbtools/"
    install -m 644 "\$startdir/$slug"/mdbtools/COPYING* "\$pkgdir/usr/lib/$slug/mdbtools/"
    ln -s "../lib/$slug/$slug" "\$pkgdir/usr/bin/$slug"
    install -D -m 644 "\$startdir/$slug/$slug.desktop" "\$pkgdir/usr/share/applications/$slug.desktop"
    install -D -m 644 "\$startdir/$slug/$slug.png" "\$pkgdir/usr/share/icons/hicolor/256x256/apps/$slug.png"
    if [ -f "\$startdir/$slug/LICENSE" ]; then
        install -D -m 644 "\$startdir/$slug/LICENSE" "\$pkgdir/usr/share/licenses/$slug/LICENSE"
    fi
}
EOF
    (
        cd "$pkg_work"
        PKGDEST="$out_dir" PACKAGER="Mauricio Menon <54405514+mauriciomenon@users.noreply.github.com>" \
            makepkg -f --noconfirm --nodeps
    )
else
    pkg_root="$stage/pkgroot"
    install -d "$pkg_root/usr/lib/$slug/mdbtools" "$pkg_root/usr/bin"
    install -m 755 "$bundle_dir/$slug" "$pkg_root/usr/lib/$slug/$slug"
    install -m 755 "$bundle_dir"/mdbtools/mdb-* "$pkg_root/usr/lib/$slug/mdbtools/"
    install -m 644 "$bundle_dir"/mdbtools/COPYING* "$pkg_root/usr/lib/$slug/mdbtools/"
    ln -s "../lib/$slug/$slug" "$pkg_root/usr/bin/$slug"
    install -D -m 644 "$bundle_dir/$slug.desktop" "$pkg_root/usr/share/applications/$slug.desktop"
    install -D -m 644 "$bundle_dir/$slug.png" "$pkg_root/usr/share/icons/hicolor/256x256/apps/$slug.png"
    if [ -f "$bundle_dir/LICENSE" ]; then
        install -D -m 644 "$bundle_dir/LICENSE" "$pkg_root/usr/share/licenses/$slug/LICENSE"
    fi
    pkg_size=$(du -sb "$pkg_root/usr" | awk '{print $1}')
    build_date=$(date +%s)
    cat >"$pkg_root/.PKGINFO" <<EOF
pkgname = $slug
pkgbase = $slug
pkgver = ${version}-1
pkgdesc = mdb2sql (C++/Qt6): read-only viewer and exporter for Access, SQLite and DuckDB
url = https://github.com/mauriciomenon/mdb2sql
builddate = $build_date
packager = Mauricio Menon <54405514+mauriciomenon@users.noreply.github.com>
size = $pkg_size
arch = x86_64
license = GPL-2.0-or-later
depend = qt6-base
depend = duckdb
EOF
    pkg_file="$out_dir/${slug}-${version}-1-x86_64.pkg.tar.zst"
    (
        cd "$pkg_root"
        LANG=C bsdtar --uid 0 --gid 0 --uname root --gname root -czf .MTREE \
            --format=mtree \
            --options='!all,use-set,type,uid,gid,mode,time,size,md5,sha256,link' \
            .PKGINFO usr
        LANG=C bsdtar --uid 0 --gid 0 --uname root --gname root --zstd -cf "$pkg_file" \
            .PKGINFO .MTREE usr
    )
    pacman -Qpi "$pkg_file" >/dev/null || fail 1 "pacote Arch invalido segundo pacman -Qpi"
fi

(cd "$out_dir" && sha256sum -- * >SHA256SUMS.txt)
final_dir="$root/dist/arch/amd64"
mkdir -p "$(dirname "$final_dir")"
rm -rf -- "$final_dir.novo"
mv "$out_dir" "$final_dir.novo" # another disk: the old delivery leaves only after the whole copy
rm -rf -- "$final_dir"
mv "$final_dir.novo" "$final_dir"
cat "$final_dir/SHA256SUMS.txt"
