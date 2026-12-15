# MDB2SQL (Python + PyQt6) - technical notes

Moved from the README (which is for the user) on 2026-11-30, text unchanged.

## Tested (2026-11-18)

Windows 11 Pro (10.0.26300) amd64, Python 3.12.16, PyQt6/Qt 6.10.0, DuckDB 2.0.0, SQLite 3.53.1; Debian 13 (WSL).
Copies of two real databases ("2026-07-14 DB4" and "2026-06-25 DB3 1", 287 tables each) and the conversions of
the same files made by another converter as reference.

- DB4 and DB3 `.accdb`, by mdbtools and by Access ODBC: 287 tables each, 113,962 rows (DB4) and 113,826 rows (DB3),
  every table with the same row count as the reference SQLite; all cells identical between the two readers.
  Release exe on DB4 by mdbtools: "tension de campo" in RANGER_SOSTAT (36,754 rows) finds the only match, row 18,148.
- Public files of the mdbtools project (mdbtestdata): `nwind.mdb` (Access 97: 9 tables, 4,032 rows, mdbtools only),
  `ASampleDatabase.accdb` (both readers identical), `DateTestDatabase.mdb` (dates before 1900 and year 9999: see
  Known limits).
- Generated `tests/data/sample.mdb` (versioned, made by `tests/data/make_sample_mdb.py`): integer, Byte, Integer,
  Currency (exact `18.0000`, `12.3456`), Double, text with accents, quotes and line breaks, dates, Yes/No, binary
  (empty and NULL), NULL, a table name with spaces; read by both readers, also on Debian.
- Search beyond the loaded rows, value filters, Save / Save as, the exit question, marked rows, the term search
  (whole value, contains, case, spaces, repeats, list order, not found), the read-only SQL tab, the temporary
  folder fallback, the menu tree, three language catalogs with the same keys and no screen text outside them.
  192 automatic tests (pytest + pytest-qt); the real-database comparison runs with `MDB2SQL_TEST_ACCDB`.
- 2026-11-26: copies of DB3 (`.accdb`, and its `.sqlite` and `.duckdb` conversions), a list of 9 terms,
  whole value, all tables: RANGER_SOSTAT 8 rows (RTUNO 50, PNTNO 238, 242, 254, 256, 260, 304, 308, 2190, SUBNAM
  U9A) in the order of the list, RANGER_SOEQID 8 rows, `PNTNAM` not found; contains adds RANGER_SOTEXT (72 rows of
  `PNTNAM`).

## Source, tests, build

Code: <https://github.com/mauriciomenon/mdb2sql>, folder `python_pyqt6/`. Prerequisite: [uv](https://docs.astral.sh/uv/).

```powershell
pwsh -NoProfile -File scripts\setup_tools.ps1                     # once: Python, mdbtools, sqlite extension, NSIS
uv run --python 3.12 python src/main.py [database]              # run from source
$env:QT_QPA_PLATFORM='offscreen'; uv run --python 3.12 pytest -q  # tests
pwsh -NoProfile -File build_w11_amd64.ps1                        # Windows products in dist\w11\amd64\
pwsh -NoProfile -File build_debian_amd64_wsl.ps1                 # Debian products (WSL) in dist\debian\amd64\
```

Commands, products, work folders and cleaning: [README-BUILD.txt](README-BUILD.txt).

Layout: `src/main.py` entry point; `src/ui/` the window (`main_window.py`: assembly and window events; one mixin per
area: `actions.py` (actions and shortcuts), `menus.py` (menu bar, About), `top_bar.py` (path, Open, Export, drop a
file), `exit_flow.py` (questions on exit), `sidebar.py`, `data_tab.py`, `data_marks.py` (marked rows),
`data_filters.py` (value filters, hidden columns), `schema_tab.py`, `sql_tab.py`, `terms_tab.py`, `preferences.py`,
`exporting.py`, `database.py` (open/close), `grids.py`, `log_panel.py`; `worker.py` the thread pool task), dialogs,
widgets and table model; `src/backend/` database access
(`db_manager.py`), Access to SQLite conversion (`access.py`), session temporary folder (`temp_store.py`), exports
(`export.py`), term search (`terms.py`); `src/shared/` About data, language catalogs loader (`i18n.py`), TAB copy, bundled files;
`src/resources/i18n/` the three catalogs; `tests/`; `mdb2sql.spec` PyInstaller spec; `scripts/` build steps and
`installer.nsi`.

Table list width (1.5.3, one rule in the four versions, same constant names, snake_case in Zig): `TABLES_LIST_MIN`
262 px and `TABLES_LIST_MAX` 0.35 of the window when a file opens (`Sidebar.tables_panel_width`) and when the
window is resized (`MainWindow.resizeEvent` -> `Sidebar.fit_tables_to_window`); `TABLES_DRAG_MIN` 160 px and
`TABLES_DRAG_MAX` 0.5, never under `TABLES_LIST_MIN` (`tables_drag_width`), for the dock separator, in
`src/ui/sidebar.py`. The Rows column is measured with
`TABLES_ROWS_SAMPLE` (`0.000.000`), so the counts that arrive later do not change the width. Nothing is saved. The
status line menu opens above the click, 4 px inside the right edge of the window (`LogPanel._status_popup` in
`src/ui/log_panel.py`).

## Timings and internals (moved from How to use)
- A 115 MB `.accdb` with 287 tables takes 20-35 s by mdbtools and 8-18 s by ODBC (Intel Core Ultra 7 258V, 8 cores; the time is mostly one big table, 36,754 rows x 123 columns, in mdb-export).
- DB3 (287 tables), a list of 9 terms, whole value, all tables: 6.8 s on the SQLite file, 3.6 s on the DuckDB file.
- Opening DB3 `.sqlite` up to the table list (backend, median of 3, 2026-11-30): 0.22 s; 2.5 s in 1.4.0, which made
  one DuckDB view per table. The attached SQLite file is read directly; views only when a column is DECIMAL/BOOLEAN
  (the cast back from DOUBLE/BIGINT) or the file has views, and then one per table in a single transaction (DB3
  opened that way: 0.66 s).
- The row counts of the table list run after the open, in the background (`table_counts(stop)`, stopped when the file
  is closed or another one is opened; `close()` waits for the sqlite3 connection of the count before the converted
  file is deleted). In the window (median of 3, 2026-11-30): DB3 `.sqlite` list 0.25 s and first table 0.53 s (0.30
  and 0.56 s while the list waited for the counts), the Rows column 0.06 s after the list; DB3 `.accdb` by ODBC
  10-17 s either way (the conversion is the time).
