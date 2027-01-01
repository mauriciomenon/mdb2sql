# MDB2SQL (Zig + Dear ImGui)

Desktop program to open Microsoft Access (`.accdb`, `.mdb`), SQLite (`.sqlite`, `.sqlite3`, `.db`) and DuckDB
(`.duckdb`) databases, browse and search their tables, run SQL, and export them to SQLite, Excel (`.xlsx`, one sheet
per table), CSV and DuckDB. Written in Zig with Dear ImGui (GLFW + OpenGL 3.3) and the DuckDB C API. Version
**1.5.11**. Windows 10/11 x64 and Debian 13 amd64. Portuguese (Brazil) (default), English and Spanish.

The file you open is never changed. An Access file is read once, without Microsoft Access, by the **mdbtools that
ship with the program**, and converted into a SQLite file; the program then reads that SQLite file. SQLite and DuckDB
files are attached read-only.

Changes of each version: [CHANGELOG.md](CHANGELOG.md).

## Which file to download

Release `zig_imgui-v1.5.11`; every file holds the same program (`<commit>` in the names is the first 12 characters of the
commit of the build):

| File | What it is | When to use it |
| --- | --- | --- |
| `mdb2sql-1.5.11-<commit>-w11-amd64-zig-imgui.exe` | single executable (Windows) | copy anywhere and double-click; nothing to install |
| `mdb2sql-1.5.11-<commit>-w11-amd64-zig-imgui.zip` | the program folder (Windows) | unzip anywhere and run `mdb2sql-zig.exe`; keep the files together |
| `mdb2sql-1.5.11-<commit>-w11-amd64-zig-imgui-installer.exe` | installer (NSIS) | installs for the current user (no administrator), Start menu shortcut, uninstall in Settings > Apps |

Debian 13 amd64: release `zig_imgui-v1.5.11` also includes the `.deb` package (command `mdb2sql-zig`, menu entry) and
the Linux `.zip` folder, built with `zig_imgui\build_debian_amd64_wsl.ps1`.

The single executable carries the program folder compressed inside it. On its first run it extracts the folder
once to `%LOCALAPPDATA%\mdb2sql\zig-imgui-1.5.11-<hash>\` and starts the program from there; the next runs start at
once. Older `zig-imgui-*` folders there are deleted automatically.

The program folder holds `mdb2sql-zig(.exe)`, the DuckDB 2.0.0 library (`duckdb.dll` / `libduckdb.so`),
`sqlite_scanner.duckdb_extension` (DuckDB's SQLite reader and writer, loaded from disk, never downloaded) and
`mdbtools/` (mdbtools 1.0.1 built statically: `mdb-tables`, `mdb-schema`, `mdb-export`, with their GPL/LGPL license
files). Nothing else is needed to open Access files.

## Requirements

- Windows 10 or 11, 64 bits, or Debian 13 amd64, with a graphics driver that supports OpenGL 3.3 (a remote desktop
  session or a virtual machine without 3D may fail to start, and then a message says so).
- Debian: the `.deb` pulls in what the program loads at run time: `libgl1`, `libx11-6`, `libxrandr2`,
  `libxinerama1`, `libxcursor1`, `libxi6` (GLFW), `zenity` (open and save dialogs), `xdg-utils` (links in About),
  `fonts-dejavu-core` (text with accents), plus `libc6`, `libstdc++6` and `libgcc-s1` found by `dpkg-shlibdeps`.
  With the `.zip`, install those packages yourself.
- Access files (`.accdb`, `.mdb`), in this order:
  1. on Windows, the **Microsoft Access ODBC driver** "Microsoft Access Driver (*.mdb, *.accdb)", 64-bit, when it is
     installed (64-bit Office or the free "Microsoft Access Database Engine 2016 Redistributable"). Optional and
     faster;
  2. otherwise the **mdbtools** that ship with the program (no installation, no driver, nothing from the computer);
  3. if neither is available (the `mdbtools` folder was deleted), a message says so.

  `MDB2SQL_ACCESS_READER=mdbtools` forces mdbtools (also on a computer with the ODBC driver), `=odbc` forces ODBC,
  `auto` or unset: the order above. The status line says which way was used.

## Access files: one conversion to SQLite

Opening an `.accdb`/`.mdb` converts every table once into a temporary SQLite file in the subfolder `mdb2sql-zig` (Linux:
`mdb2sql-zig-<user id>`, one per user) of the user's temporary folder (Windows `%TEMP%`), else of the system one
(`%SystemRoot%\Temp`, Linux `/tmp`), last in the same subfolder next to the source file (the first where a file can be created;
on Linux only the user who opened the file can read that subfolder, and a link in its place is never followed), and the
program reads that file (the status line says `Opened via mdbtools, converted to SQLite`). Each table
is created by SQLite itself with the Access type of every column in its schema: `Byte`, `Integer`, `Long Integer` and
`Numeric (p, 0)` up to 18 digits INTEGER, `Currency` DECIMAL(19,4), `Numeric (p, s)` DECIMAL(p,s), `Single` REAL,
`Double` DOUBLE, `DateTime` TIMESTAMP (ISO text `2026-07-14 10:30:00`), Yes/No BOOLEAN (0/1), OLE/binary BLOB, text
TEXT; NULL stays NULL. Every number column has numeric affinity and its values are stored as numbers, so a filter
(`WHERE SCALE > 100`), `ORDER BY` and `SUM` compare numbers, in the program and in any tool that opens the saved file.
**Save as** SQLite keeps the same declared types (DECIMAL stays DECIMAL), **Save as** DuckDB turns them back into
DuckDB types (DECIMAL(p,s), BOOLEAN, FLOAT), and an Access file saved by an older converter is converted again.

**File > Save** (Ctrl+S) writes the open database, whatever its kind, through the native save box: the folder and the
name of the original file, the types SQLite (`.sqlite`), DuckDB (`.duckdb`) and Excel (`.xlsx`, one sheet per table),
the type of the open file already chosen (Access and SQLite: SQLite; DuckDB: DuckDB); when that name is the open file
itself the box suggests `<name> (copy)`. **File > Save as...** (Ctrl+Shift+S) is the same box, starting in the last
folder saved or exported to. `.mdb`/`.accdb` files cannot be written (the box title and About say so). A converted
Access saved as SQLite is a copy of the temporary file; the other cases are the database export (written to
`<file>.part` first, in a progress window titled Save, `Saving to <file>`, with **Cancel**). Every export has the same
window, titled Export, `Exporting to <file>`; Enter, Esc and the X of these windows are Cancel.

DuckDB columns of type HUGEINT, UHUGEINT and UBIGINT go to SQLite as INTEGER while every value fits in 64 signed bits.
When one does not, nothing is written and a question lists the columns, each with the value and what would be saved:
**Save the largest value** (the default: 9223372036854775807 or -9223372036854775808), **Save as text** (the whole column,
exact) or **Cancel** (also Esc and the X).

Saved as SQLite or DuckDB, the conversion is kept in the settings with the key of the Access file (path, size and
modification date): opening the same, unchanged Access file again, also in a later run, opens the saved file at once,
with no conversion; if the Access file (or the saved file) changed, it is converted again.

Closing the file (**File > Close**, Ctrl+W), opening another one and **Reopen** (F5) never ask: a conversion that was
not saved is deleted and the Log says `SQLite converted from <file> discarded`. Only exiting the program (the window's
X, **File > Exit**, Ctrl+Q, Alt+F4) with a converted Access file not saved asks, in a box titled Database not saved,
`Save the converted SQLite of <name> before exiting?` (`<name>`: the file name without its extension): **Save** (the save box; canceling it brings the question back), **Back** (also
Esc and the X of the box) and **Exit** (deletes the temporary file). An export still running asks first: **Back** or
**Exit** (which cancels it, leaving no half file). Temporary files left by a program that crashed are deleted at the
next start (in the temporary folders; next to the source when that Access file is opened), with a line in the Log.

## How to use

### Opening a file

- The top bar is the path box, **Open...** and **Export...**. **Open...** (= **File > Open...**, Ctrl+O): open dialog
  titled Open database,
  filtered by type (Access first, then SQLite and DuckDB);
  Windows dialog on Windows, `zenity` on Linux.
- Type or paste the full path in the box and press Enter (or **File > Open the typed path**); an empty box opens the
  dialog, a relative path is never resolved against the program folder, quotes around the path (Windows "Copy as
  path") are removed, and a file that does not exist (or a folder) gives only `File not found: <path>` in the status
  bar and the Log. Any other error starts with `Could not open the file:` (`Could not open the file: Unsupported
  database format: .txt`; an engine error: its first line, the whole text in the Log). Drag the file onto the window.
- Command line: `mdb2sql-zig "C:\data\file.accdb"`; environment variable `MDB2SQL_DB_PATH` when no file is given.

While a file opens, the status line shows `Opening: <file>` (an Access file: `Converting <file>`), a progress bar
(tables converted) and **Cancel** at once.
Any other job without a progress window shows only a bar beside the message after 1 s; the table being loaded shows
as `Loading <table>` in the line under the grid.

### Window

- **Table list** (left): every table with its row count, the whole name shown (on opening a file the list takes the
  width of the longest name and the Rows column, from 262 px up to 35% of the window, and scrolls sideways beyond
  that; a resized window brings it back inside those limits; dragging its right edge changes the width, from 160 px
  to half the window (at least 262 px), until another file opens; the width is not saved); the box on top filters by name 300 ms
  after the last key (Enter: at once). Right-click a table: **Add to favorites** / **Remove from favorites** (also
  **View > Favorite or unfavorite table**, Ctrl+D, for the open table): favorites come first, in alphabetical order
  ignoring case (only for the letters of ASCII and Latin-1: a name with Greek or Cyrillic capitals can sort in another
  place than in the other three versions), with `★ ` before the name, then the other tables; the filter applies to them too. They are kept by
  table name while the program is open (Close, another file and Reopen keep them; a name the file does not have is
  not shown) and are not saved.
- **Data** tab, top to bottom: one line with the search box, **Current table** | **All tables**, **Rows** (pages of 50,
  100, 500 or 1000 rows, or **Fit to window**: the rows that fit whole in the grid, following its height) and
  **Columns** (a narrow window wraps it, nothing cut; the empty search box says where it looks: `Search the current
  table <table>` or `Search all tables`); the value filters line, only when
  there are filters; the grid (click a column header to sort); under the grid `<table>: rows <first> to <last> of <total>`
  (with a search or filter: `... found`) and the pages ◀ ▶ (disabled at the ends; the marked rows stay on top of every
  page; a new search, filter, sort, Rows or table goes back to page 1). The search
  runs 300 ms after the last key (Enter: at once), in the database over the **whole table** (every column), for
  Access, SQLite and DuckDB alike, before the row limit: the row count follows it.
- Next to the search box, **Current table** | **All tables**: with **All tables** the text is searched in every table
  (same rule and same query as the table search) and the Data tab shows `<n> tables with rows matching "<text>"` and
  the list `<table> (<rows found>)`; clicking one opens that table with the same search and without value filters, showing that same number of rows,
  and a curved arrow at the right inside the search box goes back to that list while the table stays in Current table
  with that term (another term, scope, table or file, F5 or Close take the arrow away). Clicking another table in the
  table list keeps the term of the box: the new table opens with it.
  Changing the term, the scope, the table or the file stops the running search and its result is dropped. The default
  is in **Settings > Default search scope** (All tables unless changed there); opening a file clears the search and the table filter and goes back to
  it.
- **Columns** (the button of the Data tab or the column title menu of any grid; dialog "Columns of <table>"): one
  check box per column, a box to find a column by name (every word, any order, no case, no accents of the Latin-1
  letters such as á, ç, ñ; Enter closes), `<n> of <m> visible`, **Show all**,
  **Hide all** (with text in the find box they act only on the columns listed) and **Close** (the default, with the
  keyboard focus; 420 to 900 px at the screen scale).
  Right-click a column header, in every grid (Data, Schema, SQL, Advanced Search; the same menu in the 5 versions):
  **Size column to fit**, **Size all columns to fit**, **Hide this column**, **Columns**, **Show all columns**
  (disabled with no hidden column) and the list of columns with a check mark (a click shows or hides it). The last
  visible column cannot be hidden. Each grid keeps its hidden columns and widths until it shows another table or
  result (F5 keeps them; another language starts the Schema over); they are not saved, and are still searched and
  exported; the status bar counts those of the grid on screen.
- **Filter by this value** (right-click a cell of the Data tab): exact `column = value` filter in the database
  query; several add up (AND) and combine with the search; each is a button above the grid (click to remove).
- **Marked rows** (Data tab): the first grid column is a narrow box per row (tip `Mark rows`); its click, Space on the
  selected row, the cell menu and **Edit > Mark or unmark row** mark or unmark it. Marks are kept per table while the
  file is open (Close, another file and Reopen clear them). The marked rows always come first, in table order,
  whatever the search, the value filters, the sort or the scope; below them the current search without repeating
  them. The line under the grid adds `, <n> marked` and, only with marks, the box **Only marked** on the right (also
  **View > Only marked rows**). **Export > Marked rows** and the cell menu (**Export marked rows**, **Unmark all
  rows**) write the marked rows of the table: every column, table order, `<table>_marcadas`. Row identity: the
  engine's rowid (DuckDB tables; SQLite tables, so also the converted Access file); a view, a SQLite table
  `WITHOUT ROWID` or a table with a column of its own called `rowid` has none and uses the text of the whole row, so
  identical rows are marked together.
- **Schema** tab: column, type, nullable (Yes / No in the screen language) and, only when the table has a primary key,
  **Primary key**: the position of each column in the key (1, 2...; in a DuckDB file always 1), empty in the others.
  **Export > Current table schema** has the same columns; **Database schema** never has the key.
- **SQL** tab: read-only. Statements are classified by DuckDB's statement type, not by text: queries (`SELECT`,
  `WITH`, `VALUES`, `SHOW`, `DESCRIBE`, `SUMMARIZE`, reading `PRAGMA`s) and `EXPLAIN` (inside a rolled back
  transaction) run; anything else is refused before running with `The SQL tab only reads the database: this command
  is not allowed` (the file, the converted copy and the memory database never change). The empty box shows
  `SELECT * FROM ...`; **Run** (Ctrl+Enter in the box), the grid shows up to the number of **Rows**, as the other 3; a run that works clears the previous error next
  to the button and in the status bar and leaves a line in the Log with its time (`SQL: 2 rows, 3 columns in 12 ms`); an
  error clears the old grid.
- **Advanced Search** tab, top to bottom: one line above the box with **Exact** | **Contains** (the mode of this search, the same as in **Preferences...**) and, at the right, "One term
  per line; Ctrl+Enter new line" and a circled **?** that opens "How the search compares" (the examples in a table and
  the rules; Close, Enter, Esc and the X close it); the box (type or paste the terms, for example an Excel column; a
  line with spaces is one term; Enter searches, Ctrl+Enter adds a line), which shows while empty the rule of each mode
  and 3 examples (`term   finds: X, Y   does not find: Z, W`; the third only when it fits whole in the height of the
  box), side by side, the chosen mode at the left; under it
  `<n> input lines` at the left and **New search** | **In results**, **Clear** (the terms, the steps and the result),
  **Back** and **Search** at the right (in a narrow window the three buttons go to the line below); the
  result (the summary, with Current table ending in `(only in <table>)` and always in the mode it was searched in,
  `(Exact)` or `(Contains)`, the tables and the grid, then `showing X of Y rows`); **Preferences...** at the left and **Export...** (Excel, CSV, SQLite, DuckDB, as Export > Advanced Search
  report), **Copy Data** (the rows found in the chosen table) and **Save** (the report in Excel) at the right, the
  last three need a result; **Not found (<n>)** with its box and **Copy** under it at the right. **Preferences...**
  sets, for the next searches while the program is open: **Term matching** (Exact / Contains; the tip of each
  option says what it compares), **Search in**
  (Current table / All tables) and **Input lines** (**Ignore blank lines**, **Ignore lines with only "-"**: " - " is
  skipped, "ITEM-1" stays; unchecked, a blank line is a term that finds empty cells and "-" is a term like any other);
  a repeated term is searched once. The defaults (Exact, All tables, both boxes checked) are in **Settings >
  Preferences... > Advanced Search**. Exact: the cell as text, without the spaces at the ends, equals the term
  ignoring case and accents; when a term reads as a number (either reading, as "1.234,5" alone) it also matches the columns that are numeric in the schema by value,
  with a loose reading of the term for US and BR/European formats: up to two readings, "." decimal with "," thousands
  and "," decimal with "." thousands, a thousands mark only before groups of 3 digits (1,234 = 1.234 or 1234; 216,0 =
  216, never 2160; 0,1 = 0.1; 216 finds 216.0 and 216 in numeric columns, not 2160 or 216.5); a text column compares
  as text (no number is read inside a text cell); contains: the cell holds the term ignoring case and accents; every column of
  every table in the scope, numbers and dates as text. The search runs in the database, in a window titled Search terms with `Searching terms: table i of n (name)`, a bar and **Cancel** (also Enter, Esc and the X). Then the summary
  `<found> of <n> terms found: <rows> rows in <tables> tables` on the first line of the result area, the tables with
  rows found as `<table> (<rows>)` and the grid of the chosen one: only the table's columns, with their names, order
  and types; each row found once, in the order of the first pasted term that found it and then of the table; limited
  like the Data tab with `showing X of Y rows` (the rows count each row once). **Not found (<n>)**: a read-only box,
  one term per line in the pasted order. Grid menu: the three copies, **Copy the rows found in this table** (every row
  found, with the header, TAB separated) and **Advanced Search report** > Excel / CSV / SQLite / DuckDB (suggested
  name `<database> - Advanced Search.xlsx` in the screen language): one sheet (table, CSV file) per table with rows
  found, named after the table, with only its columns and types; no summary sheet and no term column. SQLite and
  DuckDB hold the same tables, CSV is a folder with one file per sheet.
- **Advanced Search in steps**: with **In results** the next search looks only in the rows already found, each step with
  its own Exact or Contains (the summary shows them in order, `(Exact → Contains)`) and in the table, or all tables, of
  the first step. The steps searched are lines at the top of the terms box (`1. first, second (+2 terms) · Exact`; the tip
  lists the terms): a click on a line puts it back in the box to edit, its × removes it, and **Back** undoes the last one;
  the steps left are searched again. **Not found** lists the terms without rows of every step. The grid, Copy Data, Save
  and the report have the rows of the last step. A canceled new search keeps the steps there were. F5, another file and
  Close clear them (the list of the first step goes back to an empty box).
- **Marked rows of the Advanced Search**: the grid of the rows found has the same boxes, Space and menu items as the Data
  tab, with marks of its own, per table. **Only marked**, at the right of the line under the grid, asks the database only
  for them, also the ones past the Rows limit; a row just unmarked stays until the next query. **Unmark all**, beside it,
  does the same as the menu item. With marks, Copy Data asks
  `Copy all rows found in this table or only the <n> marked?` and Save, Export... and the report ask `Export all rows
  found or only the <n> marked?`: **All found** (the default), **Only the <n> marked** or **Cancel**. Another step, Back,
  editing and removing a step keep the marks of the rows still found; a new search, Clear, F5, another file and Close
  clear them.
- **Search rule**: the text is split into words; a row matches when one cell holds every word, in any order,
  ignoring case and accents (`Estación central` finds `ESTACION CENTRAL`; `estacao` does not: there is no
  fuzzy matching).
- A NULL cell is shown empty; with **Settings > Show NULL** on it shows `NULL` (display only: copy gives an empty
  value, search and export do not change).
- Every grid: click a cell, **Ctrl+C** copies it, right-click: (Data tab) **Filter by this value** / **Clear
  filters**, then **Copy value**, **Copy row** (TAB separated) and **Copy row with header**. The status bar and the Log say
  what was copied (`Copied row`, `Copied 12 rows`, `Copied 3 terms`, `Copied the log`).
- Long work runs in the background; opening a file, an export and the Advanced Search have **Cancel**.

### Menus

- **File**: **Open...** (Ctrl+O, the **Open...** button), **Open the typed path** (Enter in the path box), **Reopen**
  (F5; with no file open it opens the file dialog, never a default relative database), **Save** (Ctrl+S), **Save
  as...** (Ctrl+Shift+S), **Export**, **Close** (Ctrl+W), **Exit** (Ctrl+Q).
- **Export** (also the **Export...** button; the save box or folder picker is titled as the item), a fixed list where
  what does not apply is disabled: **Current table** >
  CSV / Excel / SQLite / DuckDB (the Data table; with a search or value filter it asks first `Export the whole table or only the <n>
  rows found?`: **Whole table** (the default, also Enter), **Only the <n> rows found** or **Cancel** (also Esc and the
  X), at the right; in a narrow window Cancel goes to the line below, nothing is cut; the rows go sorted as the grid), **Marked rows** > CSV / Excel /
  SQLite / DuckDB, **Current table schema** > CSV / Excel, **Database schema** > CSV / Excel
  (table, column, type, nullable; `<database>_schema`), **All tables to CSV (one file per table)...** (a native folder
  picker; when some files already exist, one question of the program, titled Export: `<n> files already exist in this
  folder. Replace them?` with **Yes** and **No**, the default; Esc and the X are No), **SQL result** > CSV / Excel /
  SQLite / DuckDB (the result of the last command; a repeated column name gets `_2`, `_3`... in SQLite and DuckDB, as on
  the grid, and CSV and Excel keep it; the result of `EXPLAIN` or `PRAGMA` goes only to CSV or Excel), **All-tables search
  result (Excel)...** (one sheet per table with rows: the rows the search finds, every column; `<database>_busca`),
  **Advanced Search report** > Excel / CSV / SQLite / DuckDB, and, after a line, **Whole database** > Excel / SQLite /
  DuckDB: a copy of every table, which does not count as Save (a converted Access file is still asked about on exit). The
  SQLite or DuckDB file of a table, of its marked rows or of the SQL result is new and holds only that table (`query` for
  the SQL result). The status bar ends with `Exported <n> tables to <path>` or `Exported <n> rows to <path>`.
- **Edit**: **Copy value** (Ctrl+C), **Copy row**, **Copy row with header** (the grid of the current
  tab), **Copy the whole log**; **Search** (Ctrl+F), **Filter by this value**, **Clear filters**; **Mark or unmark
  row** (Space), **Unmark all rows**.
- **View**: **Data**, **Schema**, **SQL**, **Advanced Search**; **Rows** > 50 / 100 / 500 /
  1000 / Fit to window, **Columns**, **Search in** > Current table / All tables, **Only marked rows**, **Go to the table list**,
  **Favorite or unfavorite table** (Ctrl+D); **Run SQL** (Ctrl+Enter in the SQL box), **Templates...**, **Search terms**
  (Enter in the terms box); **Log**.
- **Log** panel at the bottom (**View > Log**, or the arrow at the left of the status bar and in the panel
  header): every message of the session with its time, in the font and size of the whole window; select and Ctrl+C, or
  **Copy all**, **Clear**. About 10% of the window high (at least 3 lines, at most 25%), resized by dragging its top
  edge; its height is saved; it always starts closed. While it is closed, the status bar shows the most
  important message not yet seen in the log (last error in red, else last warning, else the last action; one line,
  a longer one ends with `…` and shows whole in the tooltip; a file that cannot be written says `Cannot write the
  file: it is open in another program or the folder is read-only`, the system's error name only in the Log; a canceled
  Advanced Search is the warning `Search cancelled`) and, on the
  right, how many errors and warnings are unread; clicking the message opens the log. Right-click the status bar:
  **Copy** (the whole text) and **Log**, in a menu that opens above the click, inside the window. Also on the right,
  always: the hidden columns of the grid on screen and how the open file was read (`Opened via Access ODBC, converted
  to SQLite`, `Opened via mdbtools, ...`, `Opened via SQLite`, `Opened via DuckDB`). Opening a file says
  `Loaded: <file> (<n> tables)`.
- Shortcuts (the same in the 5 versions): Ctrl+O open, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+W close, Ctrl+Q exit,
  F5 open the file again, Ctrl+F Data search, Ctrl+Enter run the SQL (in the SQL box; in the terms box Enter searches and
  Ctrl+Enter adds a line), Ctrl+C copy the cell, Space mark the row, Ctrl+D favorite the open table.
- Dialog buttons: in a dialog every button has the same width and height (29 px), the longest of their texts in the
  three languages + 32 px (a count as shown, with the thousands mark), never narrower than **Open...** and
  **Export...**; no dialog button is colored: the default one has the keyboard focus. Every dialog keeps its texts,
  fields and buttons 20 px from its borders, the buttons in the bottom right corner exactly 20 px from the right and
  the bottom, 8 px apart; every dialog has the X, which does what Esc does.
- Numbers are right-aligned in the grids and in the row counts of the table list (headers too); arrows are `←` `→`.
- **Settings > Theme**: System, Light, Dark. **Settings > Language**: English, Português (Brasil), Español.
  **Settings > Default search scope**: Current table, All tables. **Settings > Term matching**: Exact, Contains.
  **Settings > Show NULL** (off by default). **Settings > Preferences...**: a window (at least 460 px wide, the same
  size on both tabs; the Preferences... of the Advanced Search tab at least 340 px; Esc and the X are Cancel) with the
  tabs General (the same
  settings as this menu, plus the default Rows, 100 when nothing is saved, and "Default folder to open databases" with Choose...: File > Open starts there, Downloads
  when empty) and Advanced Search (the defaults of the search). All are saved and apply at once, without restarting.
- **Help > About mdb2sql** (the same lines in the 5 versions, with the app icon at the left on Windows):
  `MDB2SQL (Zig)`, `Version 1.5.11 - commit <full hash>` (`dev` outside the official build), the runtime
  (Zig, Dear ImGui, GLFW, OpenGL), `Tools: SQLite, DuckDB, mdbtools` with their versions, `ODBC driver support, if
  installed.`, the author, `License: GPLv2` and the GitHub / GitLab links.

### Saved settings

Windows: `%APPDATA%\mdb2sql\zig-imgui.ini`; Linux: `~/.config/mdb2sql/zig-imgui.ini` (`$XDG_CONFIG_HOME` if set).
Theme, language, Log panel height, default search scope, default Rows, term matching, Show NULL, the last folder used, the default
folder of Open and the last 8 Access files saved as SQLite or DuckDB (converter version, path, size and date of both files: a file saved by an
older converter is converted again). The Log panel always starts closed. If the program crashes, the reason and the
stack go to `zig-imgui-crash-<date>_<time>.log` in the same folder.

### Command line

```
mdb2sql-zig [file] [--table NAME] [--sql "SELECT ..."] [--search TEXT] [--cell ROW,COL]
            [--theme system|light|dark] [--lang en|pt_br|es] [--about] [--menu File|Edit|View|Settings|Help|Export]
            [--export KIND]
```

The flags set the start state (for scripts and screenshots); `--theme` and `--lang` apply to this run only.

## Linux: X11 and Wayland

The program opens its window with X11 (on a Wayland desktop, through XWayland). Native Wayland is only the fallback:
when X11 is not available (no `DISPLAY`, or one of the X11 libraries below is missing), the program opens on Wayland
and shows a **Display mode** warning at every start (also in **View > Log**) naming what is missing and the command
to install it. With neither X11 nor Wayland it prints the reason on the terminal and exits with code 3.

To choose yourself (no warning): `MDB2SQL_DISPLAY=x11` or `MDB2SQL_DISPLAY=wayland`; an empty `WAYLAND_DISPLAY=`
also means X11 only.

| What X11 needs | Debian / Ubuntu (`apt install`) | Fedora / RHEL (`dnf install`) | Arch (`pacman -S`) | openSUSE (`zypper install`) |
|---|---|---|---|---|
| X server on a Wayland desktop | `xwayland` | `xorg-x11-server-Xwayland` | `xorg-xwayland` | `xwayland` |
| `libX11.so.6` | `libx11-6` | `libX11` | `libx11` | `libX11-6` |
| `libXrandr.so.2` | `libxrandr2` | `libXrandr` | `libxrandr` | `libXrandr2` |
| `libXinerama.so.1` | `libxinerama1` | `libXinerama` | `libxinerama` | `libXinerama1` |
| `libXcursor.so.1` | `libxcursor1` | `libXcursor` | `libxcursor` | `libXcursor1` |
| `libXi.so.6` | `libxi6` | `libXi` | `libxi` | `libXi6` |

The `.deb` already depends on these libraries; on Debian the warning normally means the desktop runs without
XWayland (`sudo apt install xwayland`). Why X11 first: under native Wayland GLFW draws the window frame through
libdecor, which loads GTK; two early starts on WSLg crashed inside it (README-BUILD.txt, section 7).

## Known limits

- x86_64 only (Windows and Debian). Other systems are not built in this version.
- mdbtools reads Access 97 `.mdb` text as Latin-1: characters 0x80-0x9F of Windows-1252 may come out wrong. Access
  2000 and later files are fine. mdbtools cannot tell an empty text from NULL: both come out as NULL.
- In the converted SQLite file, `Currency` and `Numeric` columns with decimals are declared DECIMAL(p,s) and their
  values are stored as SQLite numbers (REAL, or INTEGER when whole): exact up to 15 significant digits (any value
  below 100 billion with 4 decimals); longer values are rounded to the nearest double. The program reads them as
  DOUBLE.
- A SQLite view that reads a table no longer in the file (the table was dropped, the view stayed) is listed without a
  row count; opening it shows the SQLite error `no such table`, and the searches in all tables pass over it. The other
  tables open normally; the export of the whole file stops with an error.
- SQLite stores any value in any column. A column with a value that is not of its declared type (an empty text or 1.5 in an
  INTEGER, a free text in a DATE) is read as text, with the value of the file; the other columns keep their types. The first
  time such a value appears the program reads every table of the file once, which takes longer in a large one.
- A table or view with identical rows and no rowid (a view, a table `WITHOUT ROWID`) counts them once in the Advanced Search.
- The ODBC driver may create a `.laccdb` lock file next to the `.accdb` while it reads it (normal Access behavior).
- The single executable (Windows) needs `%LOCALAPPDATA%` to be writable.
- The open and save dialogs block the window while open (running work continues). On Linux without `zenity` there
  is no dialog: type the path in the box.
- On Linux without X11 the window opens on native Wayland, where GLFW decorates it through libdecor/GTK; two early
  WSLg starts crashed there (README-BUILD.txt, section 7).
- The table filter ignores case and accents of ASCII and Latin-1 letters only; the Data
  search, done by the database, covers all of Unicode.
- Excel keeps at most 32,767 characters per cell and 16,384 columns per sheet (the status line says how many were
  cut). Grids show at most 509 columns (Dear ImGui limit; the status bar counts the others as hidden); exports write all of them.
- Every Excel export keeps the column types (numbers are numeric cells, DATE and TIMESTAMP are Excel dates, NULL is
  an empty cell) and sets each column's width to its content (the title and the first 2,048 rows are measured).
- The GUI has no UI Automation tree (Dear ImGui); it is checked with the `--capture` screenshots.

## License

GPL v2 or later (`GPL-2.0-or-later`), full text in [LICENSE](LICENSE).

Third-party parts keep their own licenses: mdbtools (in `mdbtools/`) is GPL/LGPL, DuckDB is MIT, Dear ImGui is MIT,
GLFW is zlib.
