# MDB2SQL (Zig + Dear ImGui) - technical notes

Moved from the README (which is for the user) on 2026-11-30, text unchanged.

## Tested

Windows 11 Pro x64 (build 26300) and Debian 13 (WSL 2), Zig 0.17.1, DuckDB 2.0.0, Dear ImGui 1.93.0, GLFW 3.4.
Databases used: COPIES of the real NMR5 files `2026-07-14 DB4.accdb` and `2026-06-25 DB3 1.accdb`, `nwind.mdb` from
the public mdbtools test data, and the small `testdata/mdb2sql_test.mdb` kept in this folder.

- `DB4.accdb` through mdbtools (forced) and through Access ODBC: 287 tables, 113,962 rows both ways, and every table
  name and row count equal to the reference conversion (`2026-07-14 DB4.sqlite`, made by the owner's
  pandas/pyodbc converter): 0 differences. Conversion to SQLite: about 40 s with mdbtools, about 7 s with ODBC.
  The converted file exported again to `.duckdb` and `.sqlite` and reopened: every count equal. Row counts of the
  287 tables after the conversion: 0.7 s (8.7 s before, through DuckDB's SQLite reader).
- `DB3 1.accdb` through mdbtools: 287 tables, 113,826 rows, every name and count equal to its reference
  (`2026-06-25 DB3 1.sqlite`): 0 differences; conversion about 35 s.
- Whole-table search on the converted DB4 (RANGER_SOSTAT, 36,754 rows): `tension de campo` finds the one row
  `EXCITACION TENSION DE CAMPO`, which is not on the first page; `tensao de campo` finds nothing.
- Types of the converted DB4 and DB3 1: 1,681 INTEGER, 5,816 REAL and 2,867 text columns; the text ones are the
  2,861 Access text/memo columns and the 6 DateTime columns (ISO text); no number is stored as text. Six queries with
  a numeric filter, `ORDER BY ... LIMIT` and `SUM` on RTUNO, PNTNO, SCALE and BIAS (and the max of a date) give the
  same result through the program's SQL and directly in SQLite, on the converted file and on the reference: 0
  differences in 6 x 4 results, on both databases.
- Unit tests (`zig build test`) on Windows and on Debian, among them: the versioned `.mdb` read by the embedded
  mdbtools into a SQLite file (the file is a real SQLite file in the temporary folder, 3 tables with 3/2/0 rows,
  types read back, `typeof` in SQLite integer/real for every number, numeric filter, `SUM` and `ORDER BY` on the
  Currency column, ISO date, 0/1, binary, accents, quotes, NULLs, the whole-table search
  without accents through the SQLite path); a file that is not Access fails with a message and leaves no
  temporary; crash cleanup of old temporaries; the three language catalogs have the same keys and arguments; no
  screen text outside the catalogs (`main.zig`, `src/gui/*.zig`, `dialog.zig`, `platform.zig` are scanned); **Show
  all / Hide all**
  only on the listed columns; the session log; settings with the language.
- Screenshots taken by the test aid `--capture` (README-BUILD.txt; only in an exe built with `-Dcapture=true`, never
  in the release exe) on copies of
  `DB4.accdb` and `nwind.mdb` read by mdbtools: table, filter, Columns at the default and maximized size, narrow
  window, Log, Settings > Language, About and the exit question in the three languages, and the window after
  **Close** (the capture also checks that the temporary file is gone and the discard is logged).

### Changes in 1.5.5

- Columns dialog: each cell is the longest name with its check box, at least 172 px (`column_cell_min` 160 plus
  `column_cell_gap` 12, `gui/grid.zig`; owner 17/12).

### Changes since 1.3.0

- Exiting with a converted Access file not saved asks **Save** / **Back** / **Exit**; Close, another file and Reopen
  discard it with a Log line (no question, no "Remember for this session"). An export running asks before exiting.
- **File > Save** and **Save as...** for any open database: SQLite, DuckDB or Excel in one native box; the
  "Database to" exports left the Export menu. Saved as DuckDB the conversion is remembered too.
- Converted SQLite in the user's temporary folder, else the system one, else next to the source; crash leftovers
  cleaned at start with a Log line.
- Menus as in the other three versions: the fixed Export list (marked rows, database schema, all tables to CSV,
  all-tables search result, term search report), Edit and View; new shortcuts Ctrl+S, Ctrl+Shift+S, Ctrl+W, Ctrl+T,
  Ctrl+4, Ctrl+Shift+C, Space.
- Marked rows in the Data tab, kept on top during other searches; **Only marked**; export of the marked rows.
- **Advanced Search** tab: search a pasted list in every column of every table, whole value or contains; report in Excel, CSV,
  SQLite or DuckDB.
- The SQL tab only reads (the statement type decides; writes are refused before running).
- Favorite tables on top of the table list (right-click, View, Ctrl+D), kept by name for the session.
- Dialog buttons of the same size in every language.
- Pages ◀ ▶ in the Data tab; the Data search and the Advanced Search start in All tables; the top bar is
  path | Open... | Export...; a missing file says only `File not found: <path>`; About with the full commit.
- Faithful data: the converted SQLite keeps the Access type of every column in its schema (Currency and Numeric(p,s)
  DECIMAL, Numeric(p,0) INTEGER, DateTime TIMESTAMP); Save as SQLite/DuckDB keeps DECIMAL; Excel exports keep numeric
  cells and dates, with column widths fitted to the content; the Advanced Search grid, copy and report carry only the
  table's columns (no Term column, no summary sheet), each row once; an Access file saved by an older converter is
  converted again.
- Starts in Portuguese (Brazil) when no language was chosen yet (1.5.2; before: English).

### Changes in 1.3.0

- Access first: open dialog, file filters, error messages, About and this README list Access, then SQLite, then
  DuckDB; the export menu lists SQLite, Excel, CSV and DuckDB last.
- Access files are converted once into a SQLite file (before: into DuckDB memory) and read from there, with the
  **Save... / Delete / Cancel** dialog on close, open or exit, the answer remembered for the session, and crash
  cleanup on the next start. `Numeric (p, 0)` columns are now integers (sorting `RTUNO` is numeric, no `.0`), and
  `Currency` and decimal `Numeric` are REAL: no number is stored as text in the SQLite file.
- Row counts of SQLite files and of converted Access files are computed by SQLite itself: opening DB4.sqlite no
  longer spends about 8 s counting.
- Languages: English (default), Portuguese (Brazil), Spanish, in **Settings > Language**, saved, applied at once.
  Every screen text, dialog, message, tooltip and About line comes from `src/lang/en.zig`, `pt_br.zig`, `es.zig`.
- Log panel docked at the bottom (time + text, monospace, selectable, **Copy all**), closed by default, with the
  status bar moved to the bottom showing the last unseen error or warning; right-click the status bar to copy it.
- Numbers right-aligned in the grids and in the table list; `← Prev` / `Next →` with Unicode arrows.
- A NULL cell is shown empty (before: a grey `NULL`), as in the other stacks.
- Columns dialog: **Show all** / **Hide all** act only on the columns listed by the find box.
- Table list: the whole table name is shown (panel as wide as the longest name, sideways scrolling beyond 40% of the
  window).
- **File > Close** closes the open file.
- Linux: X11 first, Wayland only as a fallback with a **Display mode** warning at start (section "Linux: X11 and
  Wayland"); `MDB2SQL_DISPLAY=x11|wayland` chooses without warning.
- Debian 13 amd64 build: `.deb` and `.zip`, mdbtools 1.0.1 compiled from its pinned source, GLFW/OpenGL, `zenity`
  dialogs; `build_debian_amd64_wsl.ps1` builds it through WSL.
- Unit tests now read the small versioned `testdata/mdb2sql_test.mdb` with the embedded mdbtools on every run.

### Changes in 1.2.0

- Short window title: `mdb2sql 1.2.0 - Zig`; the details moved to Help > About, now laid out as a table with
  the stack versions and clickable GitHub and GitLab links.
- **Columns** and the column header right-click menu hide or show several columns at once (about 65% of the window
  width, 420 to 900 px, up to 70% of its height, 1 to 6 check box columns, vertical scrolling only).
- Right-click a cell > **Filter by this value**: exact-value filter in the database query, shown as removable
  buttons, with **Clear filters**.
- One export action per place: the **Export CSV...** / **Export Excel...** buttons of the Data and SQL tabs
  repeated the **Export...** menu and were removed.
- Segoe UI at 16 px instead of 17; shorter texts on screen; nothing cut on a narrow window.
- Whole DOUBLE/FLOAT values show without `.0` in the grids; copy, filter and exports keep the database value.
- Excel export fixes (long non-ASCII sheet names; cut cells and columns are counted and reported).
- License: GPL v2 or later (before: proprietary, all rights reserved).

### Changes in 1.1.1

- Search by words: every word in one cell, any order, ignoring case and accents.
- Program icon on the exe, the window, the single executable and the installer.

### Stability (1.1.0)

- Free SQL results stream (a join without condition no longer fills the memory).
- Start errors and internal errors show a message box (the release program has no console).
- Opening, like every other job, can be canceled; the DuckDB connection lives for the whole run.

## Performance (opening Access)

Measured by the performance protocol of README-BUILD.txt (release build, copies of the files, median of 3 runs, the
same machine: Intel Core Ultra 7 258V, 8 cores, 32 GB, NVMe SSD; whole test process at most about 390 MB). Seconds
until the table list appears (conversion + row counts); the first table appears 0.1 s later.

| Case | DB4 before | DB4 now | DB3 1 before | DB3 1 now |
|---|---|---|---|---|
| Access through ODBC | 16.6 | 6.7 | 19.4 | 6.2 |
| Access through mdbtools | 73.5 | 39.9 | 46.1 | 35.5 |
| of which waiting for `mdb-export` | 57.8 | 33.3 | 36.1 | 29.5 |
| of which writing the SQLite file | 11.3 | 4.4 | 7.4 | 3.8 |
| Reopen the saved SQLite | 1.4 | 0.5 | 0.4 | 0.4 |
| Export to SQLite (Access open) | 15.4 | 1.6 | 12.1 | 1.6 |
| Export to DuckDB (Access open) | 12.2 | 2.4 | 9.3 | 2.5 |
| Open the reference `.sqlite` / `.duckdb` | 0.5 / 0.3 | 0.5 / 0.4 | 0.6 / 0.3 | 0.4 / 0.3 |

What changed: the conversion and the database exports write in one transaction (SQLite commits the file once
instead of once per table); `mdb-export` runs as a queue of up to 6 processes (cores - 1), each one taking the next
table as soon as it ends, and the table it exported is written to SQLite while the others still run (before:
batches of 8 that waited for the slowest). Table and row counts stay identical to the reference conversions (the
real-file test checks every table). Most of the remaining mdbtools time is each `mdb-export` process reading the
file's catalog again (about 0.3 s per table, 287 tables).

### Opening order (1.4.1)

The open job brings the table list and the first table; the row counts of the list (Rows column) follow as a job of
their own (`counts` in `src/worker.zig`), after anything the user asked for, stopped by Cancel, by opening another
file or by closing this one. DuckDB starts after the first frame is on screen, and the single executable gets its
extraction folder name from a hash made at build time (`pack --hash`; before, it hashed its 37 MB payload on every
start). Seconds, copies of DB3 (287 tables), timing protocol of README-BUILD.txt, median of 3:

| Case | before: list + first table + counts | now: list + first table | now: counts done |
|---|---|---|---|
| DB3.sqlite | 0.35 | 0.15 | 0.32 |
| DB3.duckdb | 0.13 | 0.05 | 0.13 |
| DB3.accdb (ODBC) | 3.9 | 3.5 | 3.7 |

From the start of the program until its window is visible (median of 7): the program folder exe 0.17 -> 0.15 s, the
single executable (already extracted) 0.20 -> 0.17 s.

## Build

```powershell
pwsh -NoProfile -File build_w11_amd64.ps1          # Windows -> dist\w11\amd64\
pwsh -NoProfile -File build_debian_amd64_wsl.ps1   # Debian through WSL -> dist\debian\amd64\
```

On Debian itself: `./build_debian_amd64.sh`. Everything about building, products and cleaning:
[README-BUILD.txt](README-BUILD.txt).

## Dependencies

| Dependency | Version | Use | How it is pinned |
|---|---|---|---|
| [Zig](https://ziglang.org) | 0.17.1 | compiler | sha256 in `scripts/setup_tools.ps1` and `scripts/setup_tools_linux.sh` |
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.93.0 docking, commit `6d32174` | UI, GLFW and OpenGL3 backends | hash in `build.zig.zon` |
| [cimgui](https://github.com/cimgui/cimgui) | tag `1.93dock`, commit `2a6a93f` | C API of Dear ImGui | hash in `build.zig.zon` |
| [zglfw](https://github.com/zig-gamedev/zglfw) | commit `2450fe3` (GLFW 3.4) | window, input, OpenGL context | hash in `build.zig.zon` |
| [libduckdb](https://github.com/duckdb/duckdb/releases/tag/v2.0.0) | 2.0.0, `duckdb-shared-libs-{windows,linux}-amd64.tar.gz` | database engine | hash in `build.zig.zon` |
| DuckDB `sqlite_scanner` extension | v2.0.0 windows_amd64 / linux_amd64 (signed by DuckDB) | SQLite read and write | sha256 in the setup scripts |
| [mdbtools_custom](https://github.com/mauriciomenon/mdbtools_custom/releases/tag/win-static-1.0.1) | 1.0.1 static, Windows | Access reader | sha256 in `scripts/setup_tools.ps1` |
| [mdbtools](https://github.com/mdbtools/mdbtools/releases/tag/v1.0.1) | 1.0.1 source, built static on Linux | Access reader | sha256 in `scripts/setup_tools_linux.sh` |
| [NSIS](https://nsis.sourceforge.io) | 3.13 | Windows installer | sha256 in `scripts/setup_tools.ps1` |

SQLite comes inside DuckDB's `sqlite_scanner` extension (no separate SQLite library). The Excel writer and the
gzip payload of the single executable use only Zig's standard library.

## Layout

- `src/query.zig` - extension check, SQL builder with bound parameters and whitelisted identifiers, row limits.
- `src/db.zig` - DuckDB C API: the in-memory instance, read-only `ATTACH` of the file, streaming results, counts.
- `src/access.zig` - Access reader (mdbtools, ODBC on Windows), conversion to SQLite, temporary files and cleanup.
- `src/exporter.zig`, `src/xlsx.zig`, `src/csv.zig` - exports. `src/gridtools.zig` - row copy, word search, filters,
  and the table list width (1.5.3, one rule in the four versions): `tables_list_min` 262 px and `tables_list_max`
  0.35 of the window (`tablesListWidth`, from `tablesListNeeded`: the longest name, with the favorite star, and
  `tables_rows_sample`) when a file opens and when the window width changes; `tables_drag_min` 160 px and
  `tables_drag_max` 0.5, never under `tables_list_min` (`tablesDragWidth`), for the border drag. `src/gui/app.zig` applies them; the resize sets the
  width of the `ImGuiChildFlags_ResizeX` child through `shim_set_window_width` (`src/shim.c`). Nothing is saved.
- `src/worker.zig` - background jobs. `src/settings.zig` - saved settings. `src/log.zig` - session log.
- `src/crashlog.zig` - a Zig panic or a crash (also inside DuckDB, the sqlite extension or the OpenGL driver) writes
  `zig-imgui-crash-<date>_<time>.log` next to `zig-imgui.ini`: reason, thread and the stack (address and module of
  each frame; names and lines when the `.pdb` is next to the exe). A panic then exits with code 3. On Windows a crash
  is only an exception no one handled (`SetUnhandledExceptionFilter`; Windows then goes on as usual: its event and
  the exception code as exit code): Zig's own handler is off there (`std_options` in `main.zig`), because it is a
  vectored handler that sees an exception before the code that raised it can handle it, and it turned an access
  violation the Intel OpenGL driver handles into exit 3. On Linux Zig's signal handler records it (exit 3).
- `src/i18n.zig` and `src/lang/` - the language catalogs (one file per language, same keys).
- `src/about.zig` - window title and About data. `src/dialog.zig` - open/save dialogs. `src/platform.zig` - the
  Windows/Linux differences of the GUI. `src/main.zig` - start of the GUI (window, OpenGL, the frame loop).
  `src/gui/` - the GUI, one part per file: `app.zig` (the App and the frame), `widgets.zig`, `style.zig`,
  `menu.zig`, `sidebar.zig`, `data_tab.zig`, `grid.zig`, `terms_tab.zig`, `dialogs.zig`, `exporting.zig`,
  `status.zig` (Log and status bar), `state.zig`, `jobs.zig`, `actions.zig` and the `capture_*.zig` steps.
  `src/shim.c` - the fields of Dear ImGui structs that Zig's translate-c cannot reach. `src/capture.zig` - the
  screenshot test aid.
- `src/screen.zig` - the GUI's decisions without Dear ImGui (what a state enables, what a click or a key does: button
  states, Enter in the Preferences, the start state, the Data tab search steps, export names, job error lines, the
  idle wait). The GUI calls them; `zig build test` runs them. The tests that read `main.zig` and `src/gui/*.zig`
  (`src/about.zig`) keep only the static part: declaration order, style values and texts that must not exist.
- `src/launcher.zig`, `src/pack.zig` - the Windows single executable.
- `testdata/mdb2sql_test.mdb` (made by `scripts/make_test_mdb.ps1`) - the small Access file of the unit tests.
- `scripts/` - setup, build, test and packaging scripts. `assets/` - icon, Windows resource, Linux menu entry.

## Timings and internals (moved from How to use)
- (a temporary table of terms joined to each table)
