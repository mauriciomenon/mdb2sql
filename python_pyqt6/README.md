# MDB2SQL (Python + PyQt6)

Desktop program that opens Microsoft Access (`.accdb`, `.mdb`), SQLite (`.sqlite`, `.sqlite3`, `.db`) and DuckDB
(`.duckdb`) databases read-only, shows tables, schema and data, runs SQL, and exports the whole database to
SQLite, DuckDB or Excel (one sheet per table), or the current table / SQL result to CSV, Excel, SQLite or DuckDB.
Access files open without Microsoft Access, drivers or anything else installed. Version 1.5.11.

Changes of each version: [CHANGELOG.md](CHANGELOG.md).

## Which file to download

Release `python_pyqt6-v1.5.11`. Windows: the three files are the same program, pick one (`<commit>` in the names is
the first 12 characters of the commit of the build).

| File | What it is | When to use |
| --- | --- | --- |
| `mdb2sql-1.5.11-<commit>-w11-amd64-python-pyqt6.exe` | Single exe. Double-click, nothing to install. At every start it unpacks the whole program into a temporary folder (a few seconds) and removes it on exit. | Try it, run from a USB stick or a shared folder. |
| `mdb2sql-1.5.11-<commit>-w11-amd64-python-pyqt6.zip` | The app folder (`mdb2sql.exe` + `_internal\`). Unzip anywhere, run `mdb2sql.exe`. Starts faster than the single exe: nothing to unpack. | Daily use without installing. |
| `mdb2sql-1.5.11-<commit>-w11-amd64-python-pyqt6-installer.exe` | Installer for the current user (no administrator): `%LOCALAPPDATA%\Programs\MDB2SQL (Python + PyQt6)`, Start menu shortcut, uninstaller in Settings > Apps. Starts as fast as the zip (nothing to unpack). | Daily use, installed like any program. |

Debian 13 / Ubuntu amd64: release `python_pyqt6-v1.5.11` also includes the `.deb` package (command
`mdb2sql-python-pyqt6` and menu entry) and the `.zip` app folder, built with `python_pyqt6\build_debian_amd64_wsl.ps1`.

Windows may show SmartScreen ("Windows protected your PC") because the files are not signed:
More info > Run anyway.

## Requirements

- Windows 10/11 64 bits, or Debian 13 (or derived) amd64. Nothing else, also for Access files.
- Access files are read by mdbtools 1.0.1, inside the program (Windows: static build; Debian: the Debian
  mdbtools programs and `libmdb`). When the Microsoft Access ODBC driver "Microsoft Access Driver (*.mdb, *.accdb)"
  (64 bits, from 64-bit Office or the free Access Database Engine) is installed, it is used instead because it is
  faster. To force one: environment variable `MDB2SQL_ACCESS_READER=mdbtools` or `MDB2SQL_ACCESS_READER=odbc`.
- The right end of the status bar says how the file was read: `Opened via mdbtools, converted to SQLite`,
  `Opened via Access ODBC, converted to SQLite`, `Opened via SQLite` or `Opened via DuckDB`.

## How to use

The top line holds the path of the open file (a path longer than the field shows its end, the file name) and the
buttons Open... and Export.... Open a file with Open... or File > Open... (Ctrl+O), which show the file chooser,
by typing or pasting its full path in the field and pressing Enter (or File > Open the typed path; an empty field
shows the file chooser), by dragging it onto the window, by passing the path on the command line
(`mdb2sql.exe "C:\data\base.accdb"`), or with the environment variable `MDB2SQL_DB_PATH` (opened at start). F5
(File > Reopen) opens the open file again; with no file open it shows the file chooser. A path that is not a
file, or not a full path, gives only "File not found: <path>" in the bottom bar and the Log.

**Access files** are converted once, when opened, into a SQLite file in a temporary folder, and the program reads
from there (status bar: "Converting ... table N of M", then `Loaded: <file> (N tables)`; the right end says
`Opened via mdbtools, converted to SQLite`). The SQLite
keeps the column types (integer, decimal, double, text, date, true/false, binary) and NULLs. The source file is
never changed. The temporary folder is the user one (`%TEMP%`), else the system one (`%SystemRoot%\Temp`, `/tmp`),
last the folder of the Access file: the first where a file can be created (subfolder `mdb2sql-python-pyqt6`).

**File > Save** (Ctrl+S) and **Save as...** (Ctrl+Shift+S) write the open database, whatever its format, to SQLite,
DuckDB or Excel (one sheet per table). The native dialog opens with the name of the original and the type of the
open file already chosen (Access -> SQLite); Save starts in the folder of the original, Save as... in the last
folder used to save or export. The open file and the converted temporary file are refused as targets. `.mdb` and
`.accdb` files cannot be written: the Access format is proprietary to Microsoft. An Access file saved to SQLite or
DuckDB is remembered in the settings with the path, size and date of both files: opening the same Access file again
opens the saved file at once, also in later runs; if either file changed, the Access file is converted again.

Closing the file (File > Close, Ctrl+W), opening another one or F5 never asks: a converted SQLite that was not saved
is deleted and the Log says `SQLite converted from <file> discarded`. Only exiting the program (X, File > Exit,
Ctrl+Q, Alt+F4) with an unsaved conversion asks, in a window titled "Database not saved", "Save the converted SQLite
of <name> before exiting?" (<name>: the file name without its extension): "Save" (the save dialog; cancelled, the question comes back),
"Back" or "Exit" (Esc and the X of the question = Back). Exiting during an export asks first: Back, or Exit, which
cancels the export (no half-written file). Temporary files are never left behind: the folder of the session is
removed on exit, and the leftovers of a session that crashed are removed at the next start, with a Log line.

Left panel: list of tables with the row count of each one (Table | Rows), and a filter box (View > Go to the table list goes to the
list); all words, any order, no case or accents, applied 300 ms after the last key or at once with Enter.
Opening does not wait for the counts: the list and the first table show first, the Rows column fills in after
(counted in the background, stopped when the file is closed or another one is opened).
Names are never cut: on opening a file the list takes the width of the longest name and the Rows column, from 262 px
up to 35% of the window (a longer name scrolls sideways); a resized window brings it back inside those limits. Drag
the right edge of the panel to change the width, from 160 px to half the window (at least 262 px); it lasts until another file opens
and is not saved.
Favorite tables (right-click on a table > Add to favorites / Remove from favorites, or View > Favorite or unfavorite
table, Ctrl+D, for the current one) stay at the top in alphabetical order, ignoring case, marked `★ `; they are kept
by name while the program is open (closing, opening another file and F5 keep them; nothing is saved).
Tabs:

- **Data**: first rows of the selected table. Click a header to sort the whole table in the database (numbers sort as
  numbers; third click returns to the original order). One line above the grid holds the search field (Ctrl+F),
  "Current table | All tables" (All tables by default), "Rows" (rows loaded from the table and from the SQL result: 50, 100 by default, 500,
  1000, or Fit to window: the rows that fit whole in the grid, following its height) and Columns; in a narrow window it
  wraps to a second line. The empty search field says where it looks: "Search the current table <table>" or "Search
  all tables". The search runs 300 ms after the last key, or at once with Enter, over the **whole table in the database**, not only
  the loaded rows: a row stays when one of its cells has all the words typed, in any order, ignoring case and
  accents (`estacion central` finds `ESTACIÓN CENTRAL`; words that are only in different cells do not
  match; `estacao` does not find `ESTACIÓN`, there is no fuzzy match). "All tables" lists the tables with matching
  rows as `table (n)`; choosing one opens it with the same search and no value filter, and a curved arrow inside the
  search field (left of its x) goes back to that list (another term, scope or file, F5 or Close take the arrow away).
  Another table chosen in the table list keeps the term of the field. The table is shown in
  pages of "Rows" lines: the line under the grid says `orders: rows 1 to 100 of 36,804` (with a search
  or value filter: `... of 25 found`) and has the previous / next page buttons, disabled at the ends. A new
  search, filter, Rows value or table goes back to page 1.
  Columns fit the header name and the longest loaded value, so nothing is cut with "..." (only above 1,200 px; the
  tooltip shows the full text; header tooltip: name and type).
  - **Columns**: check boxes in a grid that follows the dialog width (1 to 6 per row,
    4 at the default window size), a filter field on top with "N of M visible" at its right, "Show all" / "Hide all" (only the columns the filter
    shows) and "Close"; each change applies at once; one column always stays visible. With several boxes selected,
    checking one checks them all. Right-click on a column header, in every grid (Data, Schema, SQL, Advanced Search;
    the same menu in the 5 versions): "Size column to fit", "Size all columns to fit", "Hide this column",
    "Columns", "Show all columns" (only with a hidden column) and the list of the columns with a check mark. The
    right side of the status bar shows "N hidden columns" of the grid on screen. Each grid keeps its hidden columns
    and widths until it shows another table or result (F5 keeps them; another language starts the Schema over).
    Search still looks at every column and exports still write every column.
  - **Filter by this value** (right-click on a cell, or Edit menu): only the rows where that column has exactly that
    value (an empty NULL cell filters `IS NULL`), in the database query. Several filters add up (AND) and combine
    with the search. Each active filter is a button in a line above the grid (`region = 'North' ×`, click to remove
    it); "Clear filters" removes all. Selecting another table clears them.
  - **Marked rows**: the first column of the grid is a check box per row (click it, Space on the current row, the
    cell menu or Edit > Mark or unmark row). Marks are kept per table while the file is open (Close, opening another
    file and F5 clear them). Marked rows always stay at the top of the grid, in table order, whatever the search,
    the value filters or the scope; the rows of the current search follow without repeats (a newly marked row moves
    to the top at the next query). The line under the grid adds `, N marked` and, only with marks, the "Only
    marked" box (= View > Only marked rows). Export > Marked rows and the cell menu export them (all columns, table
    order, `<table>_marcadas`). A row is identified by the engine rowid (DuckDB and SQLite tables, also the
    converted Access); in a view or a SQLite `WITHOUT ROWID` table by all its values, so identical rows mark
    together.
- **Schema**: columns, types, nullability (Yes / No) and, when the table has one, the primary key (the place of the column in
  it), 6 px more on each side of the text.
- **SQL**: SQL (DuckDB dialect) over the open database, run with Ctrl+Enter (in the SQL box) or Run. Only reading commands
  run (SELECT/WITH, SHOW, DESCRIBE, EXPLAIN, SUMMARIZE, reading PRAGMA, by the DuckDB statement type); anything else
  is refused before it runs ("The SQL tab only reads the database"), so the file, the converted copy and the memory
  never change. Shows up to
  the "Rows" limit. Table names with spaces or symbols go in double quotes: `SELECT * FROM "My Table"`. The line of
  the Run button shows the result (`SQL result: 3 rows`) or the error; an error clears the previous result, and the
  next query that works clears the error there and in the status bar.
- **Advanced Search**: one line above the box: Exact | Contains (the mode of this search, the same as in Preferences...) and, at the right, "One term per line; Ctrl+Enter new line" and a ? in a
  circle that opens "How the search compares" (the rules and the examples). The empty box shows the two modes side by
  side, the chosen one on the left, each with its rule and 3 example terms (the third only when it fits whole in the box), with two cells each one finds and two it
  does not find. Type or paste the terms (for example an Excel column); a line with spaces is one term. Enter
  searches, Ctrl+Enter starts a new line. The line under the box: `N input lines` at the left, Clear (the terms and
  the result) and Search at the right. Every column of every table is compared as text: Exact = the cell without
  spaces at the ends is the term; Contains = the cell contains it; case and accents do not count. A repeated term
  (also one that differs only by accents) is searched once; a header pasted from Excel is a term like any other.
  Preferences... (left of the result actions) sets, for the next searches of this run: Term matching (Exact /
  Contains; the tip of each option says what it compares), Search in (Current table / All tables; with Current
  table the summary ends with `(only in <table>)`)
  and Input lines (Ignore blank lines, Ignore lines with only "-": " - " is skipped, "ITEM-1" stays). Unchecked, a
  blank line is a term that finds empty cells and "-" is a term like any other. The defaults (Exact, All tables,
  both boxes checked) are in Settings > Preferences... > Advanced Search. The search runs in the database engine with
  progress and Cancel. The result: the summary, `X of Y terms found: N rows in M tables`, ending with the mode it was searched in,
  `(Exact)` or `(Contains)`; the tables with hits as
  `table (n)` and the grid of the chosen one: the columns of the table (names, order and types as in the table,
  nothing added), each row found once, in the order of the first term that found it and then of the table, limited by
  "Rows"; then `table: showing X of Y rows`. Then Preferences... at the left and, at the right, Export... (the report:
  Excel, CSV folder, SQLite or DuckDB, one sheet/table/file per table with hits, named after it, with the rows found;
  name `<database> - Advanced Search.xlsx`, in Portuguese `<banco> - Pesquisa Avançada.xlsx`), Copy Data (the rows
  found in this table, with header, TAB separated, pastes into Excel as exactly the found rows) and Save (the report
  in Excel). Last, the terms not found, one per line, with Copy under the box at the right. Right-click on the grid:
  the three copy items, Copy the rows found in this table and the report. In Exact, a term that reads as a
  number (dot or comma decimal: 216, 216,0, 1.234,5, 1,234.5) matches the numeric columns of the table by value (216
  finds 216 and 216.0, never 2160 or 216.5); text columns are compared as text.

Menus:

- **File**: Open... (Ctrl+O, = the Open... button), Open the typed path (= Enter in the path), Reopen (F5), Save (Ctrl+S), Save as...
  (Ctrl+Shift+S), Export (submenu, also the Export... button at the top), Close (Ctrl+W), Exit (Ctrl+Q).
- **Export** (a fixed list; what does not apply is disabled): Current table, Marked rows and SQL result, each to CSV,
  Excel, SQLite or DuckDB (the last two: a new file with one table); Current table schema (Column, Type, Nullable and, in a
  table that has one, Primary key; `<table>_schema`) and Database schema (Table, Column, Type, Nullable;
  `<database>_schema`), each to CSV or Excel; All tables to CSV (a folder, `<table>.csv` each; files that already exist:
  one question); All-tables search result (Excel: one sheet per table with hits, the rows the search finds;
  `<database>_busca`); Advanced Search report (see Advanced Search); Whole database (Excel, SQLite or DuckDB: a copy, it does
  not count as Save).
  - Excel: sheet name = table name, cleaned of `[]:*?/\` and cut to the 31-character Excel limit (repeated names
    get `~2`, `~3`); header in row 1; each column as wide as its longest text (at most 80 characters); numbers
    and dates are number and date cells, NULL an empty cell; a table with more than 1,048,575 rows continues in sheets `<name> (2)`, ...
  - Current table: the whole current table (not only the loaded rows). When the grid shows part of the
    table (a search or a value filter) it asks first: "Whole table" or "Only the N rows found" (the rows the grid counts, value filters included).
  - SQL result: the whole result of the last query that ran; default name `query.csv` /
    `query.xlsx`. CSV is UTF-8 with BOM, comma separated.
  - The save dialog opens in the folder of the open database (after that, the last folder used). Exports run in the
    background with a progress window; Cancel stops and deletes the partial file.
- **Edit**: Copy value (Ctrl+C), Copy row, Copy row with header, Copy the whole log, Search (Ctrl+F),
  Filter by this value, Clear filters, Mark or unmark row (Space), Unmark all rows. Right-click on a cell of the
  Data grid: Filter by this value and Clear filters first, then the three copy items, then the mark items and
  Export marked rows (the other grids: copy only). Copied rows are TAB-separated: they paste as columns in Excel.
- **View**: Data / Schema / SQL / Advanced Search tabs, Rows (50 / 100 / 500 / 1000 / Fit to window), Columns, Search in
  (Current table / All tables), Only marked rows, Go to the table list, Run SQL (Ctrl+Enter in the SQL box), Templates..., Search terms
  (Enter in the terms box), Log. The tables panel cannot be closed.
  The **Log** panel, at the bottom (about 10% of the height, drag the edge to resize), lists the messages of the
  session with the time, in the app font like the rest of the window (selectable, Ctrl+C, "Copy all", "Clear"), and how long each query of the SQL tab that worked took. It always starts collapsed; the arrow in its header and the arrow at the left of the status bar collapse and expand it. While
  it is collapsed, the status bar shows the most important message (last error in red, then last warning, then
  the last action) and, at its right end, the number of errors and warnings not seen yet; a click on the message
  opens the log. The status bar is one line: a long message ends with "…" and its tooltip has the whole text.
  Right-click on the status bar: Copy (the whole message) and Log, in a menu that opens above the click, inside the
  window. Numeric columns and their headers
  are right-aligned.
- **Settings**: Theme (System, Light or Dark; switching changes the whole window), Language (Português (Brasil) by
  default, English, Español; applies at once), Default search scope (All tables by default, or Current table;
  the Data tab only), Term matching (Exact or Contains), Show NULL
  (off by default: a NULL cell is empty) and Preferences...: a window with the tabs General (the same settings as
  this menu, plus the default Rows, 100 when nothing is saved, and "Default folder to open databases" with Choose...: File > Open starts there, Downloads when
  empty) and Advanced Search (the defaults of Term matching, Search in and Input lines).
  All are saved (Windows registry `HKCU\Software\MDB2SQL`,
  Linux `~/.config/MDB2SQL/MDB2SQL.conf`; with the environment variable `MDB2SQL_SETTINGS=<file.ini>`, in that file).
- **Help > About mdb2sql**: the same lines in the five versions: `MDB2SQL (Python)`, `Version 1.5.11 - commit
  <full hash>` (`dev` when run from the source; the build time is beside the name), `Python x, PyQt6 x (Qt x)`, `Tools: SQLite x,
  DuckDB x, mdbtools x`, `ODBC driver support, if installed.`, `Author: Mauricio Menon`, `License: GPLv2`, and
  the GitHub / GitLab links.

The window title is short, `mdb2sql 1.5.11 - Python` (with a file open, `<file> - mdb2sql 1.5.11 - Python`).
Changes of each version: [CHANGELOG.md](CHANGELOG.md).

## Linux: X11 and Wayland

On Linux the program uses X11 (Qt `xcb`) and falls back to Wayland only when X11 cannot start. In that case a
"Display mode" warning appears at every start (also in View > Log) naming what is missing and the install command
for the distribution. A `QT_QPA_PLATFORM` set by the user is always respected and gives no warning. With neither
X11 nor Wayland the program prints the reason on stderr and exits with code 1.

The package carries Qt, `libX11`, `libxcb-cursor` and the other xcb helper libraries; X11 still needs these from
the system:

| Needed | Debian / Ubuntu (apt) | Fedora / RHEL (dnf) | Arch (pacman) | openSUSE (zypper) |
| --- | --- | --- | --- | --- |
| X server in a Wayland session (`DISPLAY`) | `xwayland` | `xorg-x11-server-Xwayland` | `xorg-xwayland` | `xwayland` |
| `libxcb.so.1` | `libxcb1` | `libxcb` | `libxcb` | `libxcb1` |
| `libGL.so.1` | `libgl1` | `libglvnd-glx` | `libglvnd` | `libGL1` |
| `libEGL.so.1` | `libegl1` | `libglvnd-egl` | `libglvnd` | `libEGL1` |

Other distributions: the warning lists the missing libraries without a command.

## Known limits

- mdbtools reads an empty Access text (`""`) as NULL (mdb-export cannot tell them apart); the ODBC driver keeps `""`.
- mdbtools 1.0.1 cannot read dates before 1900 or after about 9998 (for example `1898-01-01`, `9999-01-01`):
  they become NULL. The ODBC driver reads them; Access 97 files (Jet 3, such as `nwind.mdb`) open only by mdbtools: when the
  driver refuses a file and no reader is forced, the program tries mdbtools by itself.
- Other mdbtools limits: attachment and multi-value fields are not read; on Windows the path of the
  Access file must be in the Windows ANSI code page.
- SQLite stores decimals as REAL: values with more than 15 significant digits lose the last digits (Access Currency
  up to 100 billion with 4 decimals is exact). The program shows them again as DECIMAL(p,s).
- A SQLite view that reads a table no longer in the file (the table was dropped, the view stayed) is listed without a
  row count; opening it shows the SQLite error `no such table`, and the searches in all tables pass over it. The other
  tables open normally; the export of the whole file stops with an error.
- Sort, search and filters run on the whole table in the database; the grid displays up to the selected Rows page size (50–1000 or Fit to window). Export > Current table writes the rows sorted as the grid (the marked ones in their place, not at the top).
- Every file is opened read-only and the SQL tab only reads: changes are made in a saved copy with another tool.
- Excel limits: text longer than 32,767 characters is cut; dates before 1900 are written as text.
- The Windows exe and installer are not code-signed. macOS, Arch and BSD builds are not provided in this version.

## License

License: GPL v2 or later (`GPL-2.0-or-later`, text in [LICENSE](LICENSE); the zip, the installed folder and the
`.deb` carry it).

Third-party parts keep their own licenses: Qt and PyQt6, DuckDB, XlsxWriter, pyodbc, and mdbtools (GPL/LGPL,
license files inside the program, folder `mdbtools`, run as a separate program).
