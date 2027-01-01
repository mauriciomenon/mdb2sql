# mdb2sql (C++20 + Qt 6)

Native Qt 6 desktop viewer and exporter for Microsoft Access (`.accdb`/`.mdb`), SQLite, and DuckDB databases.

## Features

- Read-only SQLite (`PRAGMA query_only = ON`) and DuckDB (C API loaded dynamically from `duckdb.dll` / `libduckdb.so` / `libduckdb.dylib`).
- Microsoft Access conversion via native Windows ODBC (`Microsoft Access Driver (*.mdb, *.accdb)`) with automatic `mdbtools` fallback on Windows, Linux, and FreeBSD.
- Data tab: pages, search in the current table or in all of them, sorting, value filters, marked rows, columns to show or hide. Schema tab, with the primary key when the table has one. Read-only SQL tab with templates. Advanced Search in steps, with marked rows and Unmark all.
- Log: the messages of the session and the time of each query of the SQL tab, with Copy all and Clear.
- Export: the table, the marked rows, the result of the SQL and the Advanced Search to CSV, Excel (`.xlsx`), SQLite or DuckDB; the schemas to CSV or Excel; the search in all tables to Excel; the whole database to Excel, SQLite or DuckDB, or to a folder with one CSV per table. The table goes sorted as the grid.
- An Access file saved as SQLite or DuckDB opens the saved file the next time, while neither of them changes.
- Portuguese, English and Spanish; light, dark or the theme of the system. The choices stay in `mdb2sql/cpp-qt6.ini`, in the settings folder of the user.

## Limits

- SQLite stores decimals as 8-byte floats: Currency and Decimal values are exact up to 15 significant digits; beyond that they are rounded. DuckDB keeps every digit.
- SQLite holds integers of up to 64 bits: for a larger one the program asks before saving (largest value, text, or cancel).
- In a SQLite file or a converted Access one, the SQL tab runs in SQLite itself: a whole number divided by another gives a whole number (`1/2` is `0`; write `1.0/2`). The other versions run it in DuckDB, where `1/2` is `0.5`.

## Build and test

### Windows 11 (x86_64)

Requires Qt 6.6+ (MinGW kit), CMake 3.25+, Ninja, `mdbtools` (`MDB2SQL_MDBTOOLS_DIR` or `zig_imgui/.tools/mdbtools-1.0.1`), `duckdb.dll` (`MDB2SQL_DUCKDB_DLL` or `zig_imgui/zig-out/bin/duckdb.dll`), and NSIS (`makensis.exe`) for packaging:

```powershell
pwsh -NoProfile -File cpp_qt6\scripts\build-windows.ps1 -Preset dev
pwsh -NoProfile -File cpp_qt6\scripts\build-windows.ps1 -Preset release
pwsh -NoProfile -File cpp_qt6\scripts\package_w11.ps1
```

Generates single-file portable `.exe` bundle, per-user NSIS `-installer.exe`, portable `.zip`, and `SHA256SUMS.txt` in `cpp_qt6/dist/w11/amd64/`.

### Debian 13 (amd64)

Requires official Debian packages (`cmake`, `ninja-build`, `g++`, `qt6-base-dev`, `libqt6sql6-sqlite`, `mdbtools`, `dpkg-dev`, `zip`, plus `curl` when `libduckdb-dev` is not installed):

```bash
bash cpp_qt6/scripts/build_debian.sh
```

From Windows, `pwsh -NoProfile -File cpp_qt6\build_debian_amd64_wsl.ps1` runs it in a clone inside WSL and brings the result back, checked by sha256.

Generates portable `.zip` bundle, native `.deb` package, and `SHA256SUMS.txt` in `cpp_qt6/dist/debian/amd64/`.

### Arch Linux (x86_64)

Requires official `pacman` packages only (`cmake`, `ninja`, `gcc`, `qt6-base`, `duckdb`, `curl`, `libarchive`, `make`):

```bash
bash cpp_qt6/scripts/build_arch.sh
```

Generates portable `.zip` bundle, native `.pkg.tar.zst` package (`pacman -U`), and `SHA256SUMS.txt` in `cpp_qt6/dist/arch/amd64/`.

### FreeBSD (amd64)

Requires official `pkg` packages only (`cmake`, `ninja`, `qt6-base`, `duckdb`, `mdbtools`):

```sh
sh cpp_qt6/scripts/build_freebsd.sh
```

Generates portable `.zip` bundle, native `.pkg` package (`pkg add`), and `SHA256SUMS.txt` in `cpp_qt6/dist/freebsd/amd64/`.

## License

GPL-2.0-or-later (see [../LICENSE](../LICENSE)).
