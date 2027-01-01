# MDB2SQL (Rust + Tauri + Svelte) 1.5.11

A program to open Microsoft Access (`.accdb`, `.mdb`), SQLite (`.sqlite`, `.sqlite3`, `.db`) and DuckDB (`.duckdb`)
databases, see tables, schema and data, search, run SQL and export the whole database to SQLite, DuckDB or Excel (one
sheet per table), or the current table/result to CSV or Excel. The opened file is never changed.
**Access opens without Access installed**: mdbtools ships inside the program.

Rust backend (SQLite and DuckDB embedded), Tauri 2 window (WebView2 on Windows, WebKitGTK on Linux) and a Svelte 5
interface. Interface in Portuguese (Brazil) (default), English or Spanish.

Changes of each version: [CHANGELOG.md](CHANGELOG.md).

## Which file to download

Release `rust_tauri_svelte-v1.5.11` (folder `dist\w11\amd64\` of the build; `<commit>` in the names is the first 12
characters of the commit of the build):

| File | For whom |
| --- | --- |
| `mdb2sql-1.5.11-<commit>-w11-amd64-rust-tauri-svelte.exe` | **Windows, single executable**: download and double-click. Installs nothing. |
| `mdb2sql-1.5.11-<commit>-w11-amd64-rust-tauri-svelte.zip` | The same exe, this README and the LICENSE in a folder; extract and run `mdb2sql.exe`. |
| `mdb2sql-1.5.11-<commit>-w11-amd64-rust-tauri-svelte-installer.exe` | NSIS installer: Start menu shortcut and uninstaller. Does not ask for administrator. |
| `mdb2sql-1.5.11-<commit>-w11-amd64-rust-tauri-svelte-installer.msi` | MSI installer (WiX), for distribution by policy/GPO. |

Debian/Ubuntu amd64: release `rust_tauri_svelte-v1.5.11` also includes the `.deb` package and `.zip` folder, built with
`rust_tauri_svelte\build_debian_amd64_wsl.ps1` (folder `dist/debian/amd64/`).

The Windows exe is not digitally signed: on the first run SmartScreen may warn ("More info" > "Run anyway").

## Requirements

- **Windows 11 x64** (or an updated Windows 10 x64) with the **Microsoft Edge WebView2 Runtime** (it comes with
  Windows 11; the installers download it if missing).
- **Debian 13 amd64** (or a derivative with WebKitGTK 4.1): the `.deb` asks for `libwebkit2gtk-4.1-0` and `libgtk-3-0`,
  which `apt` installs with it. For the `.zip`: `sudo apt install libwebkit2gtk-4.1-0 libgtk-3-0`.
- **.accdb and .mdb: nothing to install.** **mdbtools 1.0.1** ships inside the program. On Windows, if the 64-bit ODBC
  driver "Microsoft Access Driver (*.mdb, *.accdb)" exists (64-bit Office or Access Database Engine), it is used because
  it is faster; without it, mdbtools. `MDB2SQL_ACCESS_READER=mdbtools` forces mdbtools (or `=odbc`).
- **SQLite and DuckDB**: nothing to install.

## How to use

**Open a database** (any of these ways):
- the **Open...** button (= File > Open..., `Ctrl+O`): the system dialog, with the Access, SQLite and DuckDB filters
  (starts in the Downloads folder, or in the folder chosen in Settings > Preferences > General);
- type or paste the full path in the field at the top and press **Enter** (or File > Open the typed path; empty field:
  the dialog; the quotes of "Copy as path" are accepted); a path longer than the field shows its end (the file name)
  and the start becomes "...". A file that does not exist (or a relative path): only "File not found: <path>";
- drag the file onto the window;
- command line: `mdb2sql.exe "D:\data\database.accdb"`; or the variable `MDB2SQL_DB_PATH` with the path.

The **Export...** button next to **Open...** opens the same export list as the File menu.

**Access**: the file is read once (into an in-memory DuckDB, the engine of the screen) and written once to a
**temporary SQLite** with the same data and types (integer, exact decimal, text, date, boolean and binary, and the
NULLs); nothing is converted twice. The status bar shows the step (reading Access, writing SQLite) and then "Opened via
mdbtools, converted to SQLite" (or "Opened via Access ODBC, converted to SQLite"). The app only asks on **exit** (X,
File > Exit, `Ctrl+Q`, `Alt+F4`) with the converted Access not saved (**Database not saved**: "Save the converted
SQLite of `<name>` before exiting?"): **Save** opens the save box (cancelled, the question comes back); **Back** returns to the app
(Esc and the X of the box too); **Exit** deletes the temporary file and exits. **Close** (File > Close), **opening
another** and **Reopen** (F5) do not ask: the unsaved conversion is deleted and the Log says so. With an export
running, exiting asks first (**Back** / **Exit**; Exit cancels the export, no half-written file). If the app crashes,
the temporary file is deleted at the next start (a line in the Log).

**File > Save** (`Ctrl+S`), with any database open: the system save box in the folder of the original, with its name,
the SQLite, DuckDB and Excel types (one sheet per table) and the type of the open one already chosen (Access and
SQLite: SQLite; DuckDB: DuckDB). If the suggested name is the open file itself, it becomes `<name> (copy)`; writing over
the open file or over the temporary one is refused. **Save as...** (`Ctrl+Shift+S`): the same, starting in the last
folder where you saved or exported. The converted Access saved as SQLite is a copy of the temporary file; the other
cases write the database with progress and **Cancel**. .mdb/.accdb files cannot be written (Microsoft's proprietary
format).

**Access already saved**: opening the same .accdb/.mdb again (same path, size and date) opens the SQLite or DuckDB saved
from it, without converting or asking on exit, also after closing and opening the app (the list is in the settings);
if the Access or the saved file changed, the Access is converted again.

SQLite and Access stay in an in-memory DuckDB while the database is open (the engine of the queries, filters and
export); DuckDB files are opened directly, read-only. A SQLite file opens with its list of tables only: each table is
read from the file the first time it is opened, and the SQL tab, the search in all tables, the Advanced Search and
the export read the tables still missing first.

**Screen**:
- **Tables** (left): the list of tables with the whole name on one line (a long one scrolls sideways) and the rows of
  each (columns **Table** and **Rows**; the rows are counted after the list and the first table show); **Filter N
  tables** filters by name (300 ms after the last key, as the search of
  the Data tab; Enter filters at once). A click or the arrows (Home/End) open the table. On opening a file the list
  takes the width of the longest name and the **Rows** column, from 262 px up to 35% of the window; a resized window
  brings it back inside those limits. Drag the right edge of the list to change its width, from 160 px to half the
  window (at least 262 px); it lasts until another file opens and is not saved. **Favorites**: right-click a table > **Add to
  favorites** (or **View > Favorite or unfavorite table**, `Ctrl+D`, on the open table): it goes to the top of the
  list, in alphabetical order ignoring case, with "★ " before the name; it holds by name while the program is open.
- **Data** tab, top to bottom (the same in the 5 versions): one line with the search, **Current table | All tables**,
  **Rows** (50/100/500/1000 or **Fit to window**: the rows that fit whole in the grid, following its height) and
  **Columns**; the value filters, when there are any; the grid; under it
  "<table>: rows 1 to 100 of Y" with the pages **◀ ▶** (the size of **Rows**; search and filters hold on all of them;
  another search, filter or table goes back to page 1). A click on a column title sorts the **whole table** by it in
  the database (ascending, descending, then the table order again; empty values last) and goes back to page 1. The
  **search** (the empty box says where it looks: "Search the current table <table>" or "Search all tables") runs in the database over the **whole table** (every row and column, not only
  the loaded ones): a row shows when one cell has all the words, in any order, ignoring case and accents
  (`estacion central` finds `ESTACIÓN CENTRAL`; `estacao` finds `ESTAÇÃO` but not `ESTACION`: there is no
  approximate search). The count becomes "<table>: rows 1 to 100 of Y found". The search runs 300 ms after the last key
  (Enter: at once).
- Next to the search, **Current table | All tables**: in **All tables** the term is searched in every table (same rule, in
  every column: numbers and dates as text, as in the other 3 versions) and the list of tables with the number of rows
  found appears; choosing one opens that table with the same search, and a curved arrow inside the search box (left of
  its x) goes back to that list while the table stays in Current table with that term (another term, scope or file, F5
  or Close take the arrow away). Another table chosen in the list at the left keeps the term of the box. The default
  scope (at first: **All tables**) is in **Settings > Default search scope**.
- **Marked rows** (Data tab): the first column of the grid has a box per row (click, `Space` on the row of the chosen
  cell, right-click or **Edit > Mark or unmark row**). The marked rows always stay at the top, in table order, whatever
  the search or filter; under the grid ", N marked" and the **Only marked** box. They hold per table while the file is
  open (closing, opening another and F5 clear them). A row is told apart by DuckDB's `rowid` (tables of the .duckdb and
  those copied from SQLite and Access); in a view, by all its values (identical rows mark together).
  The **Advanced Search** grid has the same boxes, with marks of its own for each table found: the rows stay in their
  place, **Only marked** reads only the marked ones from the database (up to **Rows**), **Unmark all**, beside it, clears
  those of the table on the screen, **New search** clears them all, and **In results** (search only in the rows found) and
  **Back** keep those of the rows still found.
- **Advanced Search** tab: one line above the box: **Exact | Contains** (the mode of this search, the same as in **Preferences...**) and, at the right, "One term per line; Ctrl+Enter new line" and a
  **?** in a circle that opens "How the search compares" (the rules and the examples); the empty box shows the two modes
  side by side, the chosen one on the left, each with its rule and 3 example terms (the third only when it fits whole in the box), with two cells each one finds and
  two it does not find. Type or paste the terms
  (for example an Excel column); a line with spaces is one term. Under the box: "N input lines" (the lines of the box)
  at the left, and **Clear** (the terms and the result) and **Search** at the right (`Enter` in the box also searches;
  `Ctrl+Enter` breaks the line; View > Search terms too); the search runs in the engine, in every column, with a
  progress window and **Cancel**. **Exact**: the whole cell, without spaces at the ends, equals the term (a
  numeric term, written the US or the Brazilian way, matches the numeric columns by value: 216 finds 216.0, 1.234,5
  finds 1234.5, 216 does not find 2160; a text column compares as text); **Contains**: the cell contains the term;
  case and accents do not count. The result starts with the summary ("(only in <table>)" with Current table; it ends
  with the mode it was searched in, "(Exact)" or "(Contains)") and shows the tables
  with hits and the grid of the chosen one (only the table's columns, with its titles and types; each row found once,
  in the order of the pasted list). Then: **Preferences...** at the left and, at the right, **Export...** (the report,
  the same as Export > Advanced Search report: Excel, CSV (folder), SQLite or DuckDB with one sheet, table or file per
  table with hits, the same columns and types as the table), **Copy Data** (every row found in the chosen table, with
  the header) and **Save** (the report in Excel); with marked rows each of them asks **All found** or **Only the N
  marked**. Last, the terms not found, with **Copy** under the box, at the right.
  **Preferences...** applies to the next searches while the app is open: **Term matching** (Exact / Contains;
  the tip of each option says what it compares), **Search in** (Current table / All tables) and **Input lines**
  (**Ignore blank lines**, **Ignore lines with only "-"**: " - " is skipped, "ITEM-1" stays; unchecked, a blank line is
  a term that finds empty cells and "-" is a term like any other). The defaults (Exact, All tables, both
  checked) are in **Settings > Preferences... > Advanced Search**.
- **Columns**: check and uncheck columns (search by name at the top, boxes in a grid that follows the window).
  **Show all** and **Hide all** act on the listed columns (with a search, only on them). The status bar shows "N hidden
  columns". The search looks at every column and the export carries all of them.
- **Right-click on a column title**, in every grid (Data, Schema, SQL, Advanced Search; the same menu in the 4
  versions): **Size column to fit** / **Size all columns to fit** (dragging the right edge of the title changes the
  width; fitting brings back room for the name and the values), **Hide this column**, **Columns**, **Show all
  columns** and the list of columns with a check: a click toggles and the last visible one does not leave. Each grid
  keeps its hidden columns and widths until it shows another table or result (F5 keeps them; another language starts
  the Schema over); the status bar counts the hidden columns of the grid on screen.
- **Filter by this value** (right-click a cell of the Data tab): column = exact value in the database query
  (`WHERE "column" = ?`; an empty NULL cell becomes `IS NULL`). Several filters add up (AND); the active ones show above
  the grid (`Filter: code = 'A-01' x`) with **Clear filters**. Filters and search hold together.
- **Schema** tab: the columns of the table, their type, whether they accept null (Yes/No in the screen language) and, when
  the table has a primary key, the place of each column in it (1, 2...; in a .duckdb, always 1).
- **SQL** tab: DuckDB SQL over the open tables (e.g. `SELECT * FROM "orders" WHERE status = 2`), read-only:
  queries (SELECT, WITH, SHOW, DESCRIBE, SUMMARIZE, read PRAGMAs) and EXPLAIN of a query; the command type comes from
  DuckDB and any other (INSERT, CREATE, ATTACH, COPY, SET...) is refused before it runs. The database, the in-memory
  copy and the files never change. **Run** (under the box) or `Ctrl+Enter`. The grid shows up to the number of **Rows**;
  the export of the result carries every row, and the Log says how long the query took. Error: the previous grid leaves
  and the error shows next to the button and in the status bar; the next SQL without error clears both.
- **Grid**: a click selects the cell; `Ctrl+C` copies the value; right-click (or the menu key) opens **Copy value**,
  **Copy row**, **Copy row with header** (TAB, ready to paste into Excel). NULL shows as an empty cell (or `NULL` with
  **Settings > Show NULL** on; only the screen: copying, searching and exporting do not change) and a whole number
  without ".0", as in the other versions. The columns fit their content; nothing is cut.

**File menu**: **Open...** (`Ctrl+O`), **Open the typed path**, **Reopen** (`F5`), **Save** (`Ctrl+S`), **Save
as...** (`Ctrl+Shift+S`), **Export** (submenu, below; the same list as the **Export...** button), **Close** (`Ctrl+W`)
and **Exit** (`Ctrl+Q`). The other menus: **Edit** (copy, Log, search, filters, mark), **View** (the tabs,
Rows, Columns, scope, Only marked rows, table list, favorite `Ctrl+D`, Run SQL, Templates..., Search terms, Log),
**Settings** and **Help**: every button of the screen has its item.
  - Export (a fixed list; what does not apply is disabled): **Current table** (in the order of the grid), **Marked rows**
    and **SQL result** (CSV, Excel, SQLite or DuckDB, the last two with one table: the name of the table, or `query`),
    **Current table schema** (the columns of the Schema tab) and **Database schema** (table, column, type and nullable) (CSV
    or Excel), **All tables to CSV (one file per table)** (a folder; one question only if some file already exists),
    **All-tables search result (Excel)**, **Advanced Search report** and **Whole database** (Excel, SQLite or DuckDB: a
    copy; it does not count as Save, so a converted Access is still unsaved).
  - Save as SQLite / DuckDB: every table, with the types. In SQLite dates go as ISO text and the type stays declared in
    the column (the file reopens with the same types). A decimal column keeps its declared type (Access Currency is
    `DECIMAL(19,4)`) and its values go as numbers, so in sqlite3 `WHERE price > 20`, `ORDER BY` and `SUM` compare as
    numbers; SQLite keeps about 15 digits of each one. The same holds for the SQLite converted from Access. A HUGEINT, UHUGEINT or UBIGINT column goes as `INTEGER` (it reopens as
    BIGINT) when every value fits in 64 bits; otherwise nothing is written and the app shows the columns and asks **Save
    the largest value** (the default: 9223372036854775807 or -9223372036854775808 in place of each value that does not
    fit), **Save as text** (the whole column as exact text) or **Cancel**.
  - Save as Excel (.xlsx): one sheet per table (name without `[ ] : * ? / \`, up to 31 characters, repeats get `~2`);
    a table with more than 1,048,575 rows continues in `<name> (2)`... A text longer than 32,767 characters, the limit
    of an Excel cell, is cut, and the last message (a warning) says how many were.
  - **Current table** (the whole table; with a search or a filter in the Data tab the app asks **Whole table** or **Only
    the N rows found**) and **SQL result** (runs the last SQL again; suggested file `query.csv`, `query.xlsx`...; in
    SQLite and DuckDB a repeated column name gets `_2`, `_3`..., and the result of EXPLAIN or PRAGMA only goes to CSV or
    Excel).
  - CSV: UTF-8 with BOM, comma, quotes when needed, empty NULL, dates `YYYY-MM-DD HH:MM:SS`.
  - The save dialog opens in the folder of the open database and does not suggest the file itself; writing over the
    open database is refused. The export runs in the background with a progress bar and **Cancel**; the file is written
    in its own temporary folder next to the target and only at the end gets the chosen name (cancelling or an error
    never leaves a half-written file nor touches the previous one).
  - **Writing .mdb/.accdb: no.** There is no reliable library to write Access.

**View > Log menu**: a panel with the messages of the session (time and text), selectable (`Ctrl+C`), **Copy all** and
**Clear** (only the text of the panel).
The text of the status bar can be copied too: right-click > **Copy** (the menu opens above the click, inside the
window).

**Settings menu**: **Theme** (System, Light, Dark), **Language** (English, Português (Brasil), Español), **Default
search scope** (Current table, All tables), **Term matching** (Exact, Contains: the default of the Advanced Search),
**Show NULL** (off by default: a NULL cell stays empty; on, it shows `NULL`) and **Preferences...** (a window with the
tabs General, the same as this menu, and Advanced Search, the defaults of the search); the choices are saved and apply
at once. General also has the default **Rows** (100 when nothing is saved) and "Default folder to open databases" with
Choose...: File > Open starts there (Downloads when empty).

**Help > About mdb2sql menu**, the same in the 5 versions: "MDB2SQL (Rust)", "Version 1.5.11 - commit <hash>",
the runtime line (Rust, Tauri, Svelte, WebView2/WebKitGTK), "Tools: SQLite, DuckDB, mdbtools" with the versions, "ODBC
driver support, if installed.", author, "License: GPLv2" and the GitHub / GitLab links (the app can only open these two
addresses).

**Shortcuts** (those of the menu items; they work when the item works): `Ctrl+O` open, `F5` open the database again
(no database open: the dialog), `Ctrl+S` save, `Ctrl+Shift+S` save as, `Ctrl+W` close, `Ctrl+Q` exit, `Ctrl+F` search in
the Data tab, `Ctrl+D` favorite the open table, `Ctrl+Enter` run the SQL (in the SQL box), `Ctrl+C` copy the chosen
cell, `Space` mark the row.

**Environment variables** (optional): `MDB2SQL_DB_PATH` = database opened at start; `MDB2SQL_ACCESS_READER=mdbtools`
(or `odbc`) forces the .mdb/.accdb reader.

## What the program saves on the computer

- Windows `%LOCALAPPDATA%\mdb2sql\rust-tauri-svelte-1.5.11\mdbtools\`, Linux
  `~/.local/share/mdb2sql/rust-tauri-svelte-1.5.11/mdbtools/`: the embedded mdbtools, extracted the first time an Access
  file is read with it (not when the Access ODBC driver reads the file; 3 programs + the GPL and LGPL licenses, less
  than 1 MB). Old versions are deleted by themselves.
- Windows `%TEMP%\mdb2sql-rust-tauri-svelte\`, Linux `/tmp/mdb2sql-rust-tauri-svelte/` (or `$TMPDIR`): the SQLite converted from
  Access while it is open (deleted on close, on opening another or on exit; what a crash leaves is deleted at the next
  start) and the mdbtools work CSV during the reading. Without permission there, the system temporary folder
  (`%SystemRoot%\Temp`, `/tmp`) and, last, the Access folder, always in the subfolder `mdb2sql-rust-tauri-svelte`.
- The settings (theme, language, last folder, default folder of Open, Show NULL, the default search scope, the
  defaults of the Advanced Search, the SQLite saved from each Access: path, size and date): Windows
  `%APPDATA%\mdb2sql\rust-tauri-svelte.json`, Linux `~/.config/mdb2sql/rust-tauri-svelte.json`, as the other
  versions. The width of the table list is not saved. The webview data: Windows `%LOCALAPPDATA%\com.mdb2sql.app\`,
  Linux `~/.local/share/com.mdb2sql.app/`.
- Only the files you export or save. The open database is never changed.

## Linux: X11 and Wayland

The program opens the window on **X11** (GTK gets `GDK_BACKEND=x11,wayland`) and uses **Wayland** only as a fallback.
If you set `GDK_BACKEND`, your choice holds and there is no warning. Without X11 (the `DISPLAY` variable empty, or no X
server answering on it) the window opens on Wayland and the **Display mode** warning shows (selectable text, also in
View > Log) with the command that installs the X server of your distribution. Without X11 and without Wayland the
program says so in the terminal and exits with code 1. The GTK and WebKitGTK libraries come as dependencies of the
`.deb`; what may be missing is only the X server (XWayland):

| Distribution (ID / ID_LIKE of /etc/os-release) | Command |
| --- | --- |
| Debian, Ubuntu and derivatives | `sudo apt install xwayland` |
| Fedora, RHEL, CentOS, Rocky | `sudo dnf install xorg-x11-server-Xwayland` |
| Arch | `sudo pacman -S xorg-xwayland` |
| openSUSE | `sudo zypper install xwayland` |
| Others | install XWayland (or an X server) with the package manager of the distribution |

## Known limits

- Through mdbtools Access takes longer than through ODBC (the numbers are in the technical notes); saving the SQLite
  and opening it the next times avoids reading the Access again.
- mdbtools does not tell empty text from NULL: an Access field `""` arrives as NULL (through ODBC it arrives as `""`).
- SQLite and Access stay in memory while open (RAM ~ the size of the data); a database of several GB does not fit.
- The search compares the text of each value as DuckDB writes it (e.g. `2.0` for a DOUBLE the grid shows as `2`).
- A SQLite view that reads a table no longer in the file (the table was dropped, the view stayed) is listed without a
  row count; opening it shows the SQLite error `no such table`, and the searches in all tables pass over it. The other
  tables open normally; the export of the whole file stops with an error.
- Excel: text longer than 32,767 characters is cut (Excel's limit); numbers with more than 15 digits and dates before
  1900 go as text; BLOB goes as text.
- EXPLAIN only with one query, alone in the text and without a comment (`EXPLAIN SELECT 1; SELECT 2` is refused):
  DuckDB does not say which command an EXPLAIN explains, and EXPLAIN ANALYZE runs that command.
- Technical messages from the engines (a DuckDB SQL error, the file system) show as the engine writes them, in English.
- macOS, Arch and BSD: no script or package in this version.

## License

License: GPL v2 or later (SPDX `GPL-2.0-or-later`), text in [LICENSE](LICENSE), which ships in the zip, the installers
and the .deb. Third-party components (Tauri, DuckDB, SQLite, mdbtools etc.) keep their licenses; the mdbtools texts
(`COPYING`, `COPYING.LIB`) ship with the extracted folder.
