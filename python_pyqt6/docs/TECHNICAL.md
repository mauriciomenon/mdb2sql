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

## 1.5.5

The Columns dialog (`ColumnsDialog`, `src/ui/dialogs.py`) lays the names out in cells of the longest name with
its check box, at least `COLUMN_CELL_MIN` 160 px plus `COLUMN_CELL_GAP` 12 (the Go rule, owner 17/12), 1 to 6 a row,
the list as tall as its rows (`COLUMN_LIST_MIN` 80 px at least).

## 1.5.4

View > Columns is on only on the Data tab with a table loaded (`_update_run_actions` in `src/ui/terms_tab.py`); the
other grids keep Columns in the header menu. A click on the table already open does nothing: the table list calls
`on_table_selected` only from `currentItemChanged` (`src/ui/sidebar.py`).

Rows: `ROW_LIMITS` (50, 100, 500, 1000) and `FIT_ROWS` (0, Fit to window) make `ROW_CHOICES` in `src/ui/data_tab.py`,
the order of the Rows list, View > Rows and Preferences > General. `rows_field` builds the label and the list in one line
(the list 29 px high, `CONTROL_HEIGHT`) for the Data tab and for Preferences > General (owner 16/12: the same control, so
the General tab fits the 1280 x 800 window). The default is the setting `rows` (`default_rows`:
100 when it is missing or unknown). `_page_rows` turns `FIT_ROWS` into the rows that fit whole: the viewport height
divided by `defaultSectionSize`, at least 1. `_ResizeWatch` watches the viewport of the four grids
(`main_window.py`); in Fit to window a new height starts `fit_timer` (150 ms, single shot), and `_fit_to_window`
reloads the Data page and the Advanced Search grid only when the count changed. The Data page starts at the page that
holds the first row on screen (`loaded_offset // rows * rows`). The SQL tab measures at Run (`sql_tab.py`).

A failed load leaves the table on screen as it was. `_on_table_loaded` and `_on_table_error` act only for the last
request (`_table_request`), so an older answer never replaces a newer one. Another table that failed: the table on
screen gets back `left_view` (filters, hidden columns, order, Only marked, page), saved by `on_table_selected` before
`_reset_view` cleared them. The same table that failed (order, page, filter, search): filters, order, page and Only
marked come back from `loaded_filters`, `loaded_sort`, `loaded_offset` and `loaded_only_marked`. The rows change only
in `_on_table_loaded`; F5 with the open table now failing drops the rows of the closed file (`loaded_manager`). Rows
goes back to `loaded_rows`, the Rows choice of the rows on screen (`FIT_ROWS` too), with `reload_table` disconnected:
nothing reloads or is saved, and View > Rows and the Advanced Search grid follow the list. In Current table the search
box gets `loaded_search` back; with the All tables list on screen the box keeps the term of the list. The table list
selects the table on screen again with its signals blocked, so a click on the failed table tries again. Advanced
Search grid: `_terms_request` drops older answers, and `_on_term_rows_error` puts the found list back on
`terms_shown` without reloading.

Advanced Search accents: `fold` (`src/backend/db_manager.py`: lowercase, NFD, combining marks dropped) is the Python
side of the engine's `strip_accents(lower())`. `parse_terms` (`src/backend/terms.py`) counts a term whose `fold` was
already seen as repeated, so a term that differs from an earlier one only by accents is searched once. `_hits_cte`
compares `strip_accents(lower(trim(cell)))` in Exact (also, a column numeric by the schema type, `_NUMERIC`, compares
its value with the readings of a term that reads as a number, `_sql_readings`: 1.234,5 and 1,234.5 are 1234.5) and `strip_accents(lower(concat_ws(...)))` in Contains. Contains
also needs `strip_accents(lower(term)) <> ''`: a term made only of an accent mark finds nothing (`contains(text, '')`
found every row).

Empty Advanced Search box: `TermsHint` (`terms_tab.py`) paints both modes side by side, each in one half of the text
area, the mode of `terms_options()["match"]` on the left. Each block is the rule and the 3 examples of `examples()`
(`dialogs.py`, the data of Rust `grid.js`, also the table of How the search compares; the number row left on 16/12, its
rule stays there; 2 examples until 17/12) in 3 aligned columns (term, finds, does not find), in the hint color, with no
frame around a mode (17/12); the third example shows only when it fits whole in the height of the box
(`TermsHint.shown_rows()`, at least `HINT_ROWS_MIN` 2 rows), as the other three. Since
16/12 (owner: the spacing of the theme, never less to
fit) the constants of `src/ui/theme.py` are `FIELD_PAD` (3 and 6 px, the padding of the text fields in the QSS, also
the text inside each frame), `HINT_COLUMN` 12 px between the example columns and `HINT_GAP` 8 px between the frames (as
the found list and grid); the frames start at the viewport, inside the field padding of the box. `frames()` puts the
two side by side only when `width_of` (the rule or the columns, plus `FIELD_PAD`) of both fits in half of the area;
else only the chosen mode, as wide as the area, its text cut inside the padding (`setClipRect`). Measured at 1264 px
(Segoe UI 10.5 pt, windows11): half 466 px; the Exact block needs 427 px in en, 452 in pt-BR and 459 in es.

Data search: `_show_search_hint` sets the placeholder by scope (`search.placeholder_table` with the open table, or
`search.placeholder_all`); `_fit_search_minimum` keeps the box wide enough for both hints without the table name (plus
40 px), and at least 160 px. `open_found_table` stores the term of the All tables list in `found_back` (`_set_back`), which shows
`back_button`, the curved arrow inside the search box, left of the clear button. Another term (`_search_edited`),
another scope (`_scope_changed`), another table (`on_table_selected`), a failed table and another file, F5 or Close
(`_drop_manager` in `database.py`) remove it. `back_to_found` sets All tables with that term and searches again.
`_set_back` with a term also sets `found_pick` (the table of the list has not arrived); `_on_table_loaded` clears it.
A table of the list that fails to open (R4-3, 16/12): `_on_table_error` sees `found_pick`, keeps the box and sets All
tables again (`_scope_changed`: the list searched again, no arrow), so a click tries again; a failed reload after the
table opened keeps the arrow.
Another table keeps the term of the box: `on_table_selected` and `_reset_view` never touch `search_edit`; only another
file clears it (`_on_database_loaded`).

About: `mdb2sql.spec` writes `build/BUILD` with the full commit (`git rev-parse HEAD`), the build date and the build
time to the minute, from one `datetime.now()`. `build_stamp` (`src/shared/about.py`) reads it in the exe (a BUILD of
two fields, from before 1.5.4, has no time). `about_lines` shows "MDB2SQL (Python) - YYYY-MM-DDTHH:MM", then "Version
<version> - commit <40 digits>"; from source, "Version <version> - dev" and no time.

The same file: `_on_database_loaded` treats the file as the open one (F5: the table, filters, order and hidden columns
stay) when `db_path == self.current_db_path`. That is the pathlib rule: a `WindowsPath` compares lowercased
(`str.lower`, accented letters too) with / as \; a `PosixPath` compares exactly.

Package names: `scripts/package_w11.ps1` names the products `mdb2sql-<version>-<commit>-w11-amd64-python-pyqt6`, with
`<commit>` = `git rev-parse --short=12 HEAD` plus `-dirty` when `git status --porcelain` lists a change.
`build_debian_amd64.sh` uses the same 12 digits and stops on uncommitted changes, so a Debian name has no `-dirty`.

Known limit: in Exact a term made only of an accent mark (U+0301 alone, for example) folds to the empty text and finds
the empty cells (`''`, not NULL), as a blank line kept by the Preferences does. Pathological input, left as is.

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
