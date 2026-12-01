# Changelog - MDB2SQL (Zig + Dear ImGui)

## 1.4.1 (2026-11-30)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

- The four versions: the Advanced Search boxes have the same height (terms 170 px, terms not found 110 px); the save box
  of the Advanced Search report is titled "Advanced Search report"; the SQL tab shows only the SQL box, Run and the
  result (no result filter, no Rows or Columns... there), as in Python; the top area (path field, Open... and Export...,
  tabs, the Advanced Search label and boxes) has the same positions and sizes, measured on screen. Opening a database
  shows the table list and the first table at once and fills the row counts after (stopped when the file is closed,
  another one is opened, F5 or exit); with a 287-table SQLite: Python list ready in 0.22 s (was 2.14 s), Tauri first
  table in 0.05 s (was 2.78 s), Zig first table in 0.15 s (was 0.35 s), Go row counts ready in 0.39 s (was 5.64 s).
- Go version: every count in the texts has the thousands mark (5,381 in English; 5.381 in Portuguese and Spanish); a
  copied cell with line breaks has Windows line endings (CRLF); no table name above the Advanced Search tab and no
  search bar in the Schema and SQL tabs; a setting that cannot be read at start shows its error in the log; an open file
  uses one database connection (each extra one loaded the SQLite extension and attached the file again); an Access file
  is written straight to SQLite: row counts ready in 7.8 s through ODBC (was 13.9 s) and 26 s through mdbtools (was
  45 s); a table that cannot be counted (a broken view) gets no number and the others keep theirs (one bad table lost
  all the counts); the Advanced Search scope saved as This table is no longer set back to All tables on every open; a
  refused writing command is shown as is, without "SQL query error:".
- Tauri version: exiting during an Advanced Search cancels it and exits (it asked about an export that was not running);
  copied text (the log and a cell with line breaks) has Windows line endings (CRLF); on Linux the converted SQLite goes
  to the temporary folder ($TMPDIR or /tmp), as the other three; mdbtools is unpacked only when it reads a file; macOS
  settings in ~/Library/Application Support/mdb2sql, as Go; SQLite tables are copied when first used (operations on the
  whole database copy the rest first); a generated column no longer shifts the values of the next columns; Ctrl+4 puts
  the cursor in the terms box, as the other three; changing the Data scope with an empty search keeps the page (it went
  back to page 1); a refused SQL command (DELETE...) shows its message in the status bar also after a good query.
- Zig version: a SQLite .db file no longer opens as DuckDB when the DuckDB sqlite extension is installed on the PC;
  errors that were ignored are written to the log; macOS settings in ~/Library/Application Support/mdb2sql, as Go; the
  test capture code is no longer in the program; the About box is laid out as in the other three (margins, Close as wide
  as Open..., the ODBC line always, the same tip on the links); DuckDB starts after the first frame and the start no
  longer hashes the 37 MB launcher; if the program crashes, the reason and the stack go to
  zig-imgui-crash-<date>_<time>.log next to zig-imgui.ini.
- Python version: the program no longer carries pandas (it did not use it): the single exe went from 92.8 MB to 71.7 MB;
  reading an Access file through ODBC uses one cursor and closes it; changing the Data scope with an empty search keeps
  the page (it went back to page 1); closing a converted Access file waits for its row count, so its temporary folder is
  removed (it stayed); the About box button says Close (it said OK).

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
