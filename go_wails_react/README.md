# MDB2SQL (Go + Wails + React) 1.5.11

Program to open, browse and convert databases: Microsoft Access (`.accdb`, `.mdb`), SQLite (`.sqlite`,
`.sqlite3`, `.db`) and DuckDB (`.duckdb`). Access files open without Microsoft Access or any driver installed
(mdbtools is inside the program) and are converted once to a SQLite file, which you can keep. It lists the
tables, shows data and schema, searches the whole table, runs SQL, and exports the whole database to SQLite,
DuckDB or Excel, and one table, its marked rows or a query result to these and to CSV. It never changes the file it opens.
Portuguese (Brazil) (default), English and Spanish.

Changes of each version: [CHANGELOG.md](CHANGELOG.md).

## Which file to download

Release `go_wails_react-v1.5.11`. Windows 11, 64-bit, three files with the same program (`<commit>` in the names is the
first 12 characters of the commit of the build):

| File | What it is | When to use |
| --- | --- | --- |
| `mdb2sql-1.5.11-<commit>-w11-amd64-go-wails-react.exe` | single executable, nothing to install | copy anywhere and double-click |
| `mdb2sql-1.5.11-<commit>-w11-amd64-go-wails-react.zip` | folder with `mdb2sql.exe`, `LEIAME.txt` and `LICENSE` | unzip to a folder (USB stick, shared drive) |
| `mdb2sql-1.5.11-<commit>-w11-amd64-go-wails-react-installer.exe` | NSIS installer: `Program Files\Mauricio Menon\MDB2SQL`, Start menu and desktop shortcuts, uninstaller | permanent install; asks for administrator rights |

Debian 13 (trixie), amd64: release `go_wails_react-v1.5.11` also includes the `.deb` package (command
`mdb2sql-go-wails-react`, menu entry) and the `.zip` folder, built with `go_wails_react\build_debian_amd64_wsl.ps1`.

Debian runtime libraries (the `.deb` declares them; for the `.zip`: `sudo apt install libgtk-3-0t64
libwebkit2gtk-4.1-0 libglib2.0-0t64`): GTK 3 and WebKitGTK 4.1 draw the window (Wails on Linux),
GLib is used by the embedded mdbtools. Nothing else: DuckDB, mdbtools (with `libmdb.so.3`) and the
SQLite extension are inside the binary.

Windows SmartScreen may warn because the files are not code-signed: "More info" > "Run anyway".

## Requirements

- Windows 11 (or Windows 10) 64-bit, or Debian 13 amd64 (libraries above).
- Windows: Microsoft Edge WebView2 Runtime, already part of Windows 11 (the installer installs it if missing).
- Access files: nothing to install. If the 64-bit "Microsoft Access Driver (*.mdb, *.accdb)" exists (64-bit
  Office or the free Microsoft Access Database Engine 2016 Redistributable,
  https://www.microsoft.com/download/details.aspx?id=54920), the Windows program uses it because it is faster;
  otherwise the embedded mdbtools 1.0.1; a file the driver refuses (Access 97 `.mdb`) is read by mdbtools too.
  `MDB2SQL_ACCESS_READER=mdbtools` (or `=odbc`) forces one reader.
- No internet connection: DuckDB, its SQLite extension and mdbtools are inside the program.

## How to use

Open a file with the path bar on top (Open... opens the file dialog; type the full path and press Enter, or File >
Open the typed path; Enter with the field empty opens the file dialog, as F5 and File > Reopen with nothing open;
a long path shows its end; a file that does
not exist, or a relative path, gives "File not found: {path}"), File > Open... (Ctrl+O,
the dialog lists Access, SQLite and DuckDB files), by dropping the file on the window, on the command line
(`mdb2sql.exe "C:\data\sample.accdb"`, or drag the file onto the exe) or with `MDB2SQL_DB_PATH`. The status bar says
"Loaded: sample.accdb (12 tables)" (pt-BR "Aberto: ...") and the window title starts with the file name.

- Left: the tables with their row count; "Filter N tables" narrows the list (same word rule as the search) after
  a 300 ms pause in typing; Enter applies it at once. On opening a file the list takes the width of the longest name
  and the Rows column, from 262 px up to 35% of the window (a longer name scrolls sideways); a resized window brings
  it back inside those limits. Dragging its right edge changes the width, from 160 px to half the window (at least 262 px), until
  another file opens; the width is not saved.
- Right, four tabs:
  - Data: the first rows of the table (Rows: 50, 100, 500, 1000, or Fit to window: the rows that fit whole in the
    grid, following its height). The empty search box says where it looks ("Search the current table <table>" or
    "Search all tables"). The search keeps the rows with
    one cell containing every word typed, in any order, ignoring case and accents, over the whole table in the
    database: `estacion central` finds "ESTACIÓN CENTRAL" even beyond the first rows; there is no
    fuzzy match (`estacao` does not find "ESTACIÓN"). It runs after a 300 ms pause in typing (Enter: at once).
    Beside it, Current table | All tables: All tables lists the tables with matching rows (same rule) as
    `table (n)`; a click opens that table with the same search and no value filters, and a curved arrow inside the
    search box (left of its x) goes back to that list while the table stays in Current table with that term (another
    term, scope or file, F5 or Close take the arrow away). Another table chosen in the table list keeps the term of the
    box. The default is All tables
    (Settings > Default search scope changes it). Opening another file empties the search and the table list filter
    and returns to that default. The Advanced Search has its own default (Settings > Preferences...), All tables at first.
  - Schema: column names, types and nullability (Yes/No); of a table with a primary key also Primary key, the position
    of each column in it (a DuckDB file keeps no order: 1 in each).
  - SQL: any DuckDB SQL over the open database (the field starts empty); Run or Ctrl+Enter. A query that runs
    fine takes an earlier SQL error off the status bar, and the Log tells its rows, columns and time ("SQL: 2 rows, 3
    columns in 12 ms").
  - Advanced Search: search a pasted list of terms across tables (see section below).
  - Only the Data tab has the search bar, as Python; Ctrl+F in another tab goes back to it.
- Click a cell; Ctrl+C copies the value. Right-click a cell: Filter by this value, Clear filters, Copy value,
  Copy row, Copy row with header (TAB-separated, pastes into Excel in columns).
- A NULL cell is empty; Settings > Show NULL (off by default) shows NULL there. Display only: copy, search and
  exports are the same either way.
- Filter by a value: a `WHERE column = value` (`IS NULL` for a NULL cell) in the database query; filters on
  several columns add up (AND) and show as removable chips. With the search or a filter on, exporting the current
  table asks: the whole table or only the rows found. The file has the order of the grid: the one chosen on a column
  header or, without it, the one of the table.
- Columns: one checkbox per column, a field to filter the list; "Show all" and "Hide all" act on the
  listed columns only, and one column always stays visible. Right-click a column header in any grid (Data, Schema,
  SQL, Advanced Search; the same menu in the 5 versions): Size column to fit, Size all columns to fit, Hide this
  column, Columns, Show all columns, then the columns with a check mark (a click shows or hides one; the last visible
  one stays). Dragging the right edge of a header resizes the column; fit returns it to its content. Each grid keeps
  its hidden columns and widths until it shows another table or result (F5 keeps them; another language starts the
  Schema over); the status bar counts those of the grid on screen.
  Hidden columns and widths last while the table is open.
- Status bar: the last message, or the last unread error or warning while the log is collapsed (click: opens
  the log; right-click > Copy, in a menu that opens above the click, inside the window), and the reader used
  ("Opened via mdbtools, converted to SQLite", "Opened via SQLite"...). The arrow at its left opens and closes the
  Log and stays there, pointing down, while the Log is open; the Log opens at its newest line. Copy all copies its text
  and Clear erases it.

Menus (every button has a menu item):

- File: Open... Ctrl+O, Open the typed path, Reopen F5, Save Ctrl+S, Save as... Ctrl+Shift+S, Export >, Close
  Ctrl+W, Exit Ctrl+Q. Save (any open file) opens the native save dialog in the folder of the file, with its name,
  as SQLite, DuckDB or Excel (one sheet per table); Save as... starts in the last folder saved or exported to.
  .mdb and .accdb files cannot be written.
- Export > (the same list under the Export... button; what does not apply now is disabled): Current table, Marked
  rows and SQL result (CSV, Excel, SQLite or DuckDB; the last two with one table, named as the table, or `query`),
  Current table schema (as the Schema tab shows it), Database schema (each CSV or Excel), All tables to CSV (one file per table, in a folder),
  All-tables search result (Excel), Advanced Search report (Excel, CSV, SQLite or DuckDB) and Whole database (Excel,
  SQLite or DuckDB: a copy; it does not count as Save, so a converted Access file is still not saved). All with progress
  and Cancel; a failed export leaves no half file. At the end the status bar says how many rows or tables were exported
  and, as a warning, how many texts were cut at the limit of an Excel cell.
- Edit: Copy value Ctrl+C, Copy row, Copy row with header, Copy the whole log, Search Ctrl+F, Filter
  by this value, Clear filters, Mark or unmark row (Space), Unmark all rows.
- View: Data, Schema, SQL, Advanced Search, Rows (50/100/500/1000/Fit to window), Columns, Search in (Current
  table, All tables), Only marked rows, Go to the table list, Favorite or unfavorite table Ctrl+D, Run SQL
  (Ctrl+Enter in the SQL box), Templates..., Search terms (Enter in the terms box), Log.

Favorite tables: right-click a table of the list (Add to favorites / Remove from favorites) or Ctrl+D on the open
table. Favorites come first in the list, in alphabetical order ignoring case, with "★ " before the name; they are
kept by name while the program is open (also for another file), never saved.
- Settings: Theme, Language, Default search scope, Term matching (Exact, Contains), Show NULL, Preferences...
  (a window with the tabs General, the same settings as this menu, and Advanced Search, the saved defaults). General
  also has the default Rows (100 when nothing is saved) and "Default folder to open databases" with Choose...: File > Open starts there (Downloads when empty).
- Help: About mdb2sql.

An Access file is converted to a SQLite file in the temporary folder. Close, another file and Reopen leave it
without a question (the Log says it was discarded); exiting with it not saved asks "Save the converted SQLite of <name> before exiting?" (<name>: the file name without its extension; title "Database not saved"): Save | Back, Exit. Exiting
during an export asks Back or Exit (Exit cancels the export). The SQL tab only reads: a command that would write
is refused before it runs.

Pages (Data tab): the line under the grid says "orders: rows 1 to 100 of 36,804" ("... found" with a
search or filter) and ◀ ▶ go to the previous and next page; a page has the rows of the Rows list; another table,
search, filter or Rows goes back to the first page.

Marked rows (Data tab): a box at the start of each row (also Space and the menus); the marked rows of a table stay
on top of the grid, in table order, on every page, whatever the search or filter; "Only marked" under the grid shows
only them. A row is told apart by the engine's rowid (DuckDB and SQLite tables, Access converted to SQLite); a view
has none: there all the values of the row count (binary values and lists too), so equal rows are marked together. The grid of the Advanced Search has
the same boxes, with marks of its own for each table found: the rows stay in their place, "Only marked" reads the marked
ones again from the file (also those past Rows), Unmark all beside it unmarks the table on screen, New search takes the marks out, and In results, Back and a step edited or
taken out keep the ones of the rows still found.

Advanced Search tab: one line above the box: Exact | Contains (the mode of this search, the same as in Preferences...) and, at the right, "One term per line; Ctrl+Enter new line" and a ? in a circle
that opens "How the search compares" (the rules and the examples); the empty box shows the two modes side by side, the
chosen one on the left, each with its rule and 3 example terms (the third only when it fits whole in the box), with two cells each one finds and two it does not
find. Type or paste the terms (for example an Excel column); a line with spaces is one term. Each term is searched in
every column of this table or of all tables, the whole cell (Exact) or inside it (Contains), ignoring case, accents
and the spaces at the ends. In Exact a term
that reads as a number also finds the numeric columns (by the schema) with that value; a text column compares as text.
The term reads as a number with a decimal point and commas of thousands, or with a decimal comma and points of
thousands; a thousands mark only stands between groups of 3 digits. So "216" and "216,0" find 216 and 216.0 (never
2160), "0,1" and "0.1" find 0.1, "1234.5" and "1.234,5" find 1234.5; the text "1,234" is found only by "1,234". The
tab, top to bottom: the box of the terms (Enter searches, Ctrl+Enter starts a new line) and the line under it (the
input lines at the left; New search | In results, Clear, Back and Search at the right); the result: the summary (it ends with the mode it was
searched in, "(Exact)" or "(Contains)"), the tables found and their rows (the
columns of the table as they are, each row once, in the order of the first term that finds it); then Preferences... at
the left and Export... (the report: one sheet, table or CSV file per table found, with those rows), Copy Data and Save
(the report in Excel) at the right, which ask "All found" or "Only the N marked" when there are marked rows; the terms not
found with Copy under them at the right. Preferences... sets, for
the next searches while the program is open: Term matching (Exact / Contains; the tip of each option says what
it compares), Search in (Current table / All tables) and Input lines (Ignore blank lines, Ignore lines with only "-":
" - " is skipped, "ITEM-1" stays; unchecked, a blank line is a term that finds empty cells and "-" is a term like any
other). The defaults (Exact, All tables, both boxes checked) are in Settings > Preferences... > Advanced Search.

In results searches only the rows already found, in the tables of the first search: a row stays when every step finds it.
The earlier steps show as lines on top of the box ("1. U9A, turbina (+3 terms) · Exact", all the terms in the tip): a click
puts the step back in the box to edit, the × takes it out, and the other steps are searched again. Back takes out the last
step. New search starts over. A cancelled search leaves the result that was on the screen; after a step was edited, taken
out or undone with Back, there is none to leave, as it was of the steps before. F5 and another file give the
list of the first step back to the box and take out the steps and the result; Clear takes out all.

Opening Access: the progress window counts the tables; Cancel (or Esc) stops it. The table list and the first table appear when the
conversion ends.

Files the program creates (nothing else):

- `%LOCALAPPDATA%\mdb2sql\go-wails-react-<version>-<build>\` (Linux: `~/.cache/mdb2sql/...`): mdbtools and the
  SQLite extension, unpacked on first use; folders of older builds are deleted automatically.
- `%TEMP%\mdb2sql-go-wails-react\<process id>\` (else `%SystemRoot%\Temp\...`, else beside the Access file;
  Linux: `/tmp/...`): the SQLite converted from an Access file, deleted when the file is left or the program
  exits; left-overs of a crash are deleted at the next start.
- `%LOCALAPPDATA%\mdb2sql\go-wails-react-webview\`: WebView2 data (Windows).
- `%APPDATA%\mdb2sql\go-wails-react.json` (Linux: `~/.config/mdb2sql/`): theme, language, last folder,
  default folder of Open, Show NULL, default search scope, default Rows, the Advanced Search defaults (term matching, search in,
  input lines) and the files saved from Access files. The Log always starts collapsed; the width of the table list
  is not saved.

## Linux: X11 and Wayland

The window (GTK 3 + WebKitGTK 4.1) opens on X11 when it can, with Wayland as fallback (`GDK_BACKEND=x11,wayland`).
A `GDK_BACKEND` you set yourself is used as is, without warning. Without X11 (no `DISPLAY`: the X server or
XWayland is missing) the program opens on Wayland and shows "Display mode" at start, with the command below for
your distribution (the same text goes to the log and to the terminal); it shows again at each start while X11 is
missing. With neither X11 nor Wayland it stops with a message on the terminal (exit code 1). The X11 libraries
come with GTK, so the X server is the only part that can be missing.

| Distribution (`ID` / `ID_LIKE` of /etc/os-release) | Command |
| --- | --- |
| Debian, Ubuntu | `sudo apt install xwayland` |
| Fedora, RHEL | `sudo dnf install xorg-x11-server-Xwayland` |
| Arch | `sudo pacman -S xorg-xwayland` |
| openSUSE | `sudo zypper install xwayland` |
| other | install the X server or XWayland of your distribution |

## Known limits

- Writing `.mdb`/`.accdb` is not offered: there is no reliable library to create Access files.
- SQLite stores decimals as 8-byte floats: Currency/Decimal values are exact up to 15 significant digits; beyond that they are rounded. Integers are exact; for one beyond 64 bits the program asks before saving: the largest value SQLite accepts, or the whole column as text.
- A SQLite view that reads a table no longer in the file (the table was dropped, the view stayed) is listed without a
  row count; opening it shows the SQLite error `no such table`, and the searches in all tables pass over it. The other
  tables open normally; the export of the whole file stops with an error.
- mdbtools 1.0.1 exports an Access zero-length text ("") as NULL; the ODBC reader keeps "".
- The grid shows at most 1000 rows; search, filters and exports cover every row.
- Excel dates before 1900 are written as text; texts longer than 32,767 characters, the limit of an Excel cell, are cut
  there (the last message counts them); numbers above 15 significant digits lose precision in Excel.
- The result of `EXPLAIN` or `PRAGMA` in the SQL tab goes only to CSV or Excel. A repeated column name of a SQL result
  gets `_2`, `_3`... on the grid and in SQLite and DuckDB files, upper and lower case taken as equal; CSV and Excel keep it.
- Messages that come from the database engines themselves (an error in a SQL typed in the SQL tab) stay in
  English.
- Arch, macOS and BSD builds are not offered in 1.5.11.

---

## License

GPL v2 or later (`GPL-2.0-or-later`), text in [`LICENSE`](LICENSE).
Third-party parts keep their own licenses (Go, Wails, React, DuckDB, excelize; the embedded mdbtools is
GPL/LGPL, its license files go inside the program).
