# Changelog - MDB2SQL (Zig + Dear ImGui)

## Unreleased (1.4.1)

- Go version: every count in the texts has the thousands mark (5,381 in English; 5.381 in Portuguese and Spanish), as
  the other three.
- Go version: the save box of the Advanced Search report is titled "Advanced Search report", as in Python.
- Tauri version: copied text (the log and a cell with line breaks too) has Windows line endings (CRLF), as Python and
  Zig.
- The four versions: the Advanced Search boxes have the same height (terms 170 px, terms not found 110 px).
- Go version: no table name above the Advanced Search tab, as in the other three.
- Go version: a copied cell with line breaks also has Windows line endings (CRLF).
- Python version: the program no longer carries pandas (it did not use it): a smaller download.

## 1.4.0 (2026-11-30)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

- **Advanced Search** tab (Ctrl+4): paste a list (one term per line, for example an Excel column) and search every
  column of every table, or of the open one: whole value or contains, case ignored; a numeric term also matches the
  numeric columns by value. The result shows the summary, the tables with hits, the grid of the chosen table (only its
  columns, each row once) and the terms not found with Copy. Export... (Excel, CSV folder, SQLite or DuckDB), Copy Data
  and Save (Excel). "N input lines" counts the lines of the box. A progress window with Cancel while it searches.
- **Preferences...** of the tab (term matching, search in, ignore blank lines and lines with only "-") for the next
  searches; **Settings > Preferences...** with the General settings and the saved Advanced Search defaults.
- **Data** tab: a click on a column title sorts the whole table in the database (ascending, descending, back to the
  table order) and returns to page 1; pages ◀ ▶; marked rows stay on top, with Only marked and the export of the
  marked rows; favorite tables on top of the table list.
- **File > Save** and **Save as...** for any open database (SQLite, DuckDB or Excel); exiting with a converted Access
  not saved asks Save / Back / Exit; the converted file lives in the temporary folder and crash leftovers are removed.
- The SQL tab only reads: statements that write are refused before they run.
- The four versions look and behave the same: one button size (29 px high), only the main action highlighted, the
  thousands mark of the language in every count, the tabs in their own line, a resizable table list with each name on
  one line, the same menus and shortcuts.
- Faithful data: the SQLite converted from Access keeps the Access type of every column; exports keep numeric cells
  and dates.
- The settings are saved in a file in every version (the Rust version moves the old WebView values there once).

Older versions (1.3.0 and before): [docs/TECHNICAL.md](docs/TECHNICAL.md).
