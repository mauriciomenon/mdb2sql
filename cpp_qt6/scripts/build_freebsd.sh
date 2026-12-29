#!/bin/sh
# FreeBSD amd64: native build, CTest (Debug -Werror + Release), portable .zip bundle and native .pkg.
# Uses only official FreeBSD pkg packages (qt6-base, duckdb, mdbtools, cmake, ninja) and base toolchain.
# Exit codes: 0 ok, 1 build/test/scan failure, 2 wrong host/arch, 3 missing official pkg.
set -eu

script_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH='' cd -- "$script_dir/.." && pwd)
repo_root=$(CDPATH='' cd -- "$root/.." && pwd)
slug="mdb2sql-cpp-qt6"

fail() {
    echo "ERRO: $2" >&2
    exit "$1"
}

[ "$(uname -s)" = "FreeBSD" ] || fail 2 "este script roda apenas em FreeBSD"
[ "$(uname -m)" = "amd64" ] || fail 2 "este script gera pacotes amd64 (arquitetura atual: $(uname -m))"
command -v pkg >/dev/null 2>&1 || fail 2 "pkg nao encontrado"

missing=""
for p in cmake ninja qt6-base duckdb mdbtools; do
    pkg info -e "$p" >/dev/null 2>&1 || missing="$missing $p"
done
if [ -n "$missing" ]; then
    fail 3 "faltam pacotes oficiais do FreeBSD: sudo pkg install$missing"
fi

version=$(sed -n 's/^[[:space:]]*VERSION[[:space:]]\{1,\}\([0-9][0-9.]*\).*/\1/p' "$root/CMakeLists.txt" | head -n 1)
[ -n "$version" ] || fail 1 "nao foi possivel ler VERSION em CMakeLists.txt"
if [ -n "${MDB2SQL_SHORT_SHA:-}" ]; then
    printf '%s\n' "$MDB2SQL_SHORT_SHA" | grep -Eq '^[0-9a-fA-F]{7,40}(-dirty)?$' || fail 1 "MDB2SQL_SHORT_SHA invalido: $MDB2SQL_SHORT_SHA"
    short_sha="$MDB2SQL_SHORT_SHA"
else
    short_sha=$(git -C "$repo_root" rev-parse --short=12 HEAD 2>/dev/null) || fail 1 "git SHA indisponivel: defina MDB2SQL_SHORT_SHA"
fi
if [ -n "$(git -C "$repo_root" status --porcelain 2>/dev/null)" ]; then
    case "$short_sha" in
        *-dirty) ;;
        *) short_sha="${short_sha}-dirty" ;;
    esac
fi
jobs=$(sysctl -n hw.ncpu 2>/dev/null || echo 2)

prefix_flags="-ffile-prefix-map=$repo_root=. -ffile-prefix-map=$HOME=~"
export QT_QPA_PLATFORM=offscreen

# 1. Debug (-Werror) build + full CTest
dev_dir="$root/build/FreeBSD/native/dev"
cmake -S "$root" -B "$dev_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug \
    -DMDB2SQL_BUILD_TESTS=ON \
    -DCMAKE_CXX_FLAGS="$prefix_flags"
cmake --build "$dev_dir" -j "$jobs"
ctest --test-dir "$dev_dir" --output-on-failure

# 2. Release build + full CTest
rel_dir="$root/build/FreeBSD/native/release"
cmake -S "$root" -B "$rel_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DMDB2SQL_BUILD_TESTS=ON \
    -DCMAKE_CXX_FLAGS="$prefix_flags"
cmake --build "$rel_dir" -j "$jobs"
ctest --test-dir "$rel_dir" --output-on-failure

# 3. Stage neutral stripped binary and scan for personal paths
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT

bundle_dir="$stage/$slug"
mkdir -p "$bundle_dir"
install -m 755 "$rel_dir/mdb2sql_cpp_qt6" "$bundle_dir/$slug"
strip "$bundle_dir/$slug"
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

cat >"$bundle_dir/README-FREEBSD.txt" <<'EOF'
mdb2sql (C++/Qt6) for FreeBSD amd64

Runtime dependencies (official FreeBSD packages):
  pkg install qt6-base duckdb mdbtools

Run:
  ./mdb2sql-cpp-qt6
EOF

user_name=$(id -un)
if grep -a -q -F -e "$HOME" -e "/${user_name}/" "$bundle_dir/$slug"; then
    fail 1 "$bundle_dir/$slug contem caminho pessoal ($HOME ou /${user_name}/)"
fi
echo "Varredura binario FreeBSD: 0 caminhos pessoais"

# Everything goes to the stage first: a failure below keeps the packages of the last good run.
out_dir="$stage/out"
mkdir -p "$out_dir"

# 4. Portable .zip bundle (via native bsdtar)
zip_name="mdb2sql-${version}-${short_sha}-freebsd-amd64-cpp-qt6.zip"
(cd "$stage" && tar -a -cf "$out_dir/$zip_name" "$slug")

# 5. Native installable FreeBSD package (.pkg via pkg create)
pkg_root="$stage/pkgroot"
mkdir -p "$pkg_root/usr/local/bin" \
    "$pkg_root/usr/local/share/applications" \
    "$pkg_root/usr/local/share/icons/hicolor/256x256/apps" \
    "$pkg_root/usr/local/share/licenses/$slug"
install -m 755 "$bundle_dir/$slug" "$pkg_root/usr/local/bin/$slug"
install -m 644 "$bundle_dir/$slug.desktop" "$pkg_root/usr/local/share/applications/$slug.desktop"
install -m 644 "$bundle_dir/$slug.png" "$pkg_root/usr/local/share/icons/hicolor/256x256/apps/$slug.png"
if [ -f "$bundle_dir/LICENSE" ]; then
    install -m 644 "$bundle_dir/LICENSE" "$pkg_root/usr/local/share/licenses/$slug/LICENSE"
fi

qt6_ver=$(pkg query '%v' qt6-base)
qt6_orig=$(pkg query '%o' qt6-base)
duck_ver=$(pkg query '%v' duckdb)
duck_orig=$(pkg query '%o' duckdb)
mdb_ver=$(pkg query '%v' mdbtools)
mdb_orig=$(pkg query '%o' mdbtools)
abi=$(pkg config abi)
flatsize=$(du -sk "$pkg_root" | awk '{print $1 * 1024}')

cat >"$stage/+MANIFEST" <<EOF
name: "$slug"
version: "$version"
origin: "databases/$slug"
comment: "Read-only viewer and exporter for Access, SQLite and DuckDB (C++/Qt6)"
desc: "Opens Access (.accdb/.mdb via mdbtools), SQLite and DuckDB databases and exports to SQLite, DuckDB, XLSX and CSV."
maintainer: "54405514+mauriciomenon@users.noreply.github.com"
www: "https://github.com/mauriciomenon/mdb2sql"
abi: "$abi"
prefix: "/usr/local"
flatsize: $flatsize
categories: [ "databases" ]
licenses: [ "GPLv2+" ]
deps: {
  qt6-base: { origin: "$qt6_orig", version: "$qt6_ver" },
  duckdb: { origin: "$duck_orig", version: "$duck_ver" },
  mdbtools: { origin: "$mdb_orig", version: "$mdb_ver" }
}
EOF

(cd "$pkg_root" && find usr -type f | sed 's|^|/|' | sort) >"$stage/plist"
pkg create -M "$stage/+MANIFEST" -p "$stage/plist" -r "$pkg_root" -o "$out_dir"

(cd "$out_dir" && sha256 -r -- * >SHA256SUMS.txt)
final_dir="$root/dist/freebsd/amd64"
mkdir -p "$(dirname "$final_dir")"
rm -rf -- "$final_dir.novo"
mv "$out_dir" "$final_dir.novo" # another disk: the old delivery leaves only after the whole copy
rm -rf -- "$final_dir"
mv "$final_dir.novo" "$final_dir"
cat "$final_dir/SHA256SUMS.txt"
