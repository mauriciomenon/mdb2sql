# Changelog - mdb2sql (Rust + Tauri + Svelte)

## 1.5.11 (2027-01-01)

Same release for the five versions: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui and cpp_qt6. From now on the
C++ version has the same number as the others (the last one was 0.3.4).

New:

- Export has the same list in the five versions. "Whole database" writes every table to one Excel, SQLite or DuckDB file; it is
  a copy, and Save stays as it was. The current table, the marked rows and the SQL result also go to SQLite and DuckDB, not only
  to CSV and Excel (in Go, Rust and Zig the result of EXPLAIN and PRAGMA goes only to CSV and Excel).
- Go, Rust and Zig: marked rows in the Advanced Search (Space), as in Python and C++. They can be shown alone, and Copy, Save and
  Export ask whether to take all the rows found or only the marked ones. The marks stay when a step is added or removed.
- Go, Rust and Zig: Advanced Search in steps, as in Python and C++. "In results" searches only in the rows already found, each
  step with its own Exact or Contains. A click on a step edits it, the x removes it, and Back undoes the last one.
- C++ now has what the other versions had:
  - Portuguese, English and Spanish, changed at once; the theme of the system; the Preferences window. The choices are kept.
  - Search in all tables, with a list of the tables that have the words and how many rows each one has.
  - Marked rows (Space): they stay on top of the grid, can be shown alone and exported.
  - Columns to show or hide in every grid, favorite tables on top of the list, NULL shown as a word, and "Fit to window" in Rows.
  - Export of the marked rows, of the schemas, of the search in all tables, and of the Advanced Search with every table found.
  - Seven SQL templates made with the open table.
  - A window with the progress and Cancel in long exports and in the Advanced Search.
  - An Access file saved as SQLite or DuckDB opens the saved file the next time, without converting again.

Changes:

- A table without rows shows the same line under the grid and the same sentence in it in the five versions.
- Python, C++ and Zig: the status bar says what was copied, as in Go and Rust.
- Export of the current table: the rows go sorted as the grid, in the five versions (Python, Go and Rust wrote them in the
  order of the table).
- Python, Go, Rust and Zig now have what only C++ had: the Clear button of the Log, the time of each query of the SQL tab in the
  Log, the primary key in the Schema tab, and the "Unmark all" button beside "Only marked" in the Advanced Search.
- Log: in Python, Copy all and Clear have a frame and the same width; in Go, the text box is white and the panel has the color
  of the window (light theme). Both as in the other versions.
- Rust: the end of an export to Excel no longer says in how many sheets.
- Go: the end of an export says how many rows or tables were written.
- C++: the Advanced Search shows the rows in the order of the pasted terms and as many as Rows says, Copy Data takes every row
  found (it stopped at 5,000 per table), and "Only marked" is of the table on the screen.
- C++: Export and Save in the Advanced Search write all the tables found, not only the one on the screen.
- C++: an error or a warning that nobody read stays in the status bar, with how many there are, until the Log opens.

Fixes:

- Python, Go and Rust: Excel takes at most 32,767 characters in a cell. A longer text was cut without a word; now the end of the
  export says how many were cut.
- Linux: a converted Access file can be read only by the user who opened it (Python, Rust, Zig and C++; Go already did this).
- C++: a converted Access file left in the temporary folder by a crash is removed the next time an Access file opens.
- Rust: in the Data tab, marking a row that moved to the top also showed a mark in the row that took its place.
- Rust: an SQL result with repeated column names showed the values of the last one in all of them. Now each one has its own,
  as a, a_2 and a_3 on the grid and in SQLite and DuckDB files. CSV and Excel keep the names of the SQL.
- Python, Go and Zig: in a SQLite file, a table WITHOUT ROWID (every FTS5 index has two) did not open. In Go the Advanced
  Search in all tables failed too.
- Zig: a SQL result with repeated column names shows them as a, a_2, a_3, on the grid and in SQLite and DuckDB files, as the
  other versions.
- Go, Rust, Zig and C++: Cancel in the last moments of an export did not stop it. Now the old file stays. In Rust, Cancel also
  stops the query that an export is running.
- Go, Rust and Zig: without the Access driver, a picture of more than 1 MB in an Access file stopped the whole conversion.
- Rust and Zig: a row marked while another table was loading put the mark in the other table.
- Go: in a view with binary or list columns, the marked rows could bring others along when they were exported.
- Rust:
  - The Advanced Search report lost rows of a view that reads another table of the report.
  - A fraction in an INTEGER column of a SQLite file was rounded. Now the table opens as text, with the value of the file.
  - The pages of a sorted view could repeat or skip rows.
  - "Filter by this value" did not find the row in a Single (FLOAT) column.
  - Infinity and NaN showed as empty. Now they show, and go to the files, as inf, -inf and nan.
  - A SQLite view that cannot be read stopped the export of the SQL result, of the search in all tables and of the database
    schema.
  - A table did not open while a long SQL query ran, and closing the file waited for the rows of the Advanced Search.
  - Linux: a converted Access file saved as SQLite could be read only by the user who saved it.
- Zig:
  - The export of a SQL result takes only the last command, also with a comment after it, and keeps dates and numbers in the
    four formats. The result of a PIVOT keeps the column names of the grid.
  - The Advanced Search did not find a term pasted with a non-breaking space at its ends.
  - A text cut to fit a cell of Excel is a warning in the status bar, not an error.
  - Linux: each user has a temporary folder of their own for the converted Access files.
  - Opening a table with 510 columns or more closed the program. Now the grid shows the first 509 and says how many are hidden;
    the exports write all of them.
  - In a SQLite file, a table with a value that is not of the type of its column (an empty text or 1.5 in an INTEGER, a free
    text in a DATE) did not open. Now that column opens as text, with the value of the file.
  - Exporting the marked rows could close the program when another table, with more columns, had been sorted before.
  - Cancel while the first table of a file loads goes back to the file that was open, and Cancel no longer waits for mdbtools.
  - A file whose first view cannot be read opens on the next table, and the rows of the others are counted.
  - The question of the export said more rows than it writes when there were marked rows.
  - The SQL box takes up to 64 KB (it was 8 KB).
  - The single-file program extracts its files again when one of them is missing, for example taken by an antivirus.
- C++:
  - A DuckDB table with a date or time of "infinity" closed the program. Now it shows "infinity", and the years before Christ
    show as DuckDB writes them.
  - A long query in a DuckDB file held everything after it. Another query, another table, closing or leaving now stops it.
  - The SQL tab in a DuckDB file also takes FROM, VALUES, TABLE, SUMMARIZE, PIVOT, a query in parentheses and lists inside lists.
  - A SQLite table with a name like "SQLite Config" was missing from the list and from the exports.
  - In the Advanced Search, a mark on a row of a view could move to another row when a step was added.
  - In the SQL tab of a SQLite file, a renamed column could show true and false instead of its numbers.
  - A DuckDB column of durations, lists or enum values was sorted by its text. Now it is sorted by the value.
  - A click on the title of a column with a quote in its name emptied the grid. An order that fails now goes back to the one
    before.
  - One view that cannot be read stopped the export of the database schema. Now the Log says which one was left out.
  - The tables are in alphabetical order also in the exports and in the searches.
  - Line breaks of Windows stay whole in Excel, an empty binary value is no longer saved as NULL in SQLite, and Exact leaves out
    only the spaces around a cell.
- Go: built with Go 1.26.12, which has the security fixes of the 1.26 line.
- CSV of one column: an empty value is written as "" (Go, Rust, Zig and C++; Python already did it). Many programs skip a blank
  line, and the row was lost. Go also keeps the line breaks inside a cell as they are.
- Python: a DuckDB table with a TIMESTAMPTZ column did not open. A new package in the program, pytz, reads it.
- Python: true and false in a CSV are in lower case, as on the grid and in the other versions.
- Python, dark theme on Debian and Windows 10: the frame of the check boxes had the color of the background; now it shows.

## 1.5.10 (2026-12-29)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

New:

- Saving to SQLite: an integer that does not fit in 64 bits (`HUGEINT`, `UHUGEINT`, `UBIGINT`) no longer changes silently.
  Nothing is written until you choose: the largest value SQLite accepts (default; the original and the saved value are
  shown), exact text for the whole column, or Cancel.

Changes:

- Advanced Search: the line over the terms box starts with Exact | Contains, without the "Search terms" label.

Fixes:

- Access Single: 0.1 shows and saves as 0.1, not 0.10000000149011612 (Python, Rust and Zig; Go already did).
- Access 97 files open even with the Access ODBC driver installed: when the driver refuses the file, the program reads it
  with mdbtools (Python and Rust; Go and Zig already did).
- Go: an Access Decimal without decimals and with 16 to 18 digits keeps every digit through ODBC, and a Decimal with 20 to
  38 digits keeps its type (it became DOUBLE).
- Go: the Windows uninstaller removes only the files of the program. It used to delete the whole installation folder,
  with anything else in it.
- Python: in Advanced Search, "New search" and "In results" are never selected together; F5 keeps the pasted list; canceling
  the edit of a step does not duplicate it.
- Python and Zig: `HUGEINT` and `UBIGINT` columns whose values fit in 64 bits are saved to SQLite as exact integers (they were
  text in Python and rounded above 2^53 in Zig).
- Python: in Advanced Search, Cancel also stops the last step, and "Only marked rows" no longer shows "2 of 1".
- Zig: a failed save of a converted Access file shows the reason given by the system (disk full, file in use).
- Zig: an export no longer deletes a file of yours named `<target>.part`.
- Python: `BOOLEAN` values show and copy as `true` and `false`, as in the other versions and in the CSV.
- Python: the chosen table in the list of tables with matches has the highlight of the theme, as in the other versions.
- Python and Rust: Cancel while an export to SQLite counts the integers cancels; it no longer opens the question.
- Python, Go and Rust: the Schema tab and its export show the types and the NOT NULL written in the SQLite file
  (`DECIMAL(19,4)`, `DATETIME`, `TEXT`), also for a converted Access file. They showed the types of DuckDB.
- Rust: a SQLite file it writes declares the same type names as the other versions (`INTEGER`, `TEXT`, `DATETIME`, `REAL`).
- Python and Rust: a binary cell shows, copies and exports readable text as it is and the rest in capital hexadecimal, as Go. It
  showed `b'\x01'` in Python and `Blob([1])` in Rust, there also in the CSV and Excel files.
- Rust: `ENUM`, list, struct, map and interval values of a DuckDB file show and export the text DuckDB gives them.
  Texts inside them have quotes when needed (`['a,b', '']`).
- Python: an empty table, or a search that finds nothing, says so in the grid, as in Go and Rust. Rust: one row reads "row 1 of 1"
  (it read "rows 1 to 1 of 1").

## 1.5.9 (2026-12-27)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

Fixed:

- Rust: Win32 `MultiByteToWideChar(CP_ACP)` decoding for ANSI Access ODBC strings and bracket escaping in Access `SELECT` (PR #57).
- Python: ODBC connection string escaping (`_odbc_escape`), exact table filtering when reading ODBC column catalog, bracket escaping (`]` -> `]]`) in Access `SELECT`, UTF-16 length clipping in XLSX sheet names, and preserving `HUGEINT`/`UHUGEINT`/`UBIGINT` as `TEXT` in SQLite export (PR #57).
- Go: exact `DECIMAL` scaling via `big.Int`/`*big.Int` without `float64` loss or silent `NULL` on wide `DECIMAL(19,4)`/`DECIMAL(19,0)`, bracket escaping in Access ODBC queries, and numeric-column matching in whole-value term search (PR #57).
- Zig: `SQL_C_WCHAR` fetch for ODBC `SQL_NUMERIC`/`SQL_DECIMAL`, connection/identifier escaping, Unicode case-insensitive XLSX sheet name deduplication, numeric-column matching in term search, and exclusive file-descriptor copy staging when saving converted Access files (PR #57).
- UI alignment across stacks: compact menu bar spacing matching `cpp_qt6`, `accessibleName` attributes on Python dialogs/terms panel, and GitHub Actions `CI Tests` for `cpp_qt6`, `python_pyqt6`, `go_wails_react` and `rust_tauri_svelte` (`zig_imgui` has no CI test job) (PR #54, PR #57).

## 1.5.8 (2026-12-25)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

New:

- Python: Advanced Search now supports staged filtering ("New search" and "In results" steps) with step navigation
  and independent row markings in the Advanced Search results grid.
- Repository: added the native C++ + Qt 6 stack (`cpp_qt6`, released separately as `cpp_qt6-v0.3.0`).

Changes:

- Build scripts and documentation: optional `sccache`
  and `lld-link` acceleration for Rust, and Go `-short` test support.
- Documentation and test fixtures: sanitized public READMEs, technical notes and sample test fixtures.

Fixes:

- Python: Advanced Search preserves scope and input state across refinements, Back navigation and text edits, and
  clears stale state cleanly when starting a new search.
- Go and Rust: hardened test suite SQL identifier quoting and UI test environment stability.
- Zig: multi-sheet `.xlsx` export verification covers every table sheet and technical documentation matches runtime
  behavior.

## 1.5.5 (2026-12-17)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

Changes:

- Help > About: the version line ends with the commit; the build time stays only beside the name.
- Python and Go have the sizes, spacing and drawing of the Rust version: the tabs, the Data tab bar (search box, Current table |
  All tables, Rows, Columns), the Advanced Search label line, Exact | Contains, the text boxes, How the search compares,
  About and Settings > Preferences; in Python also the Rows list and the disabled buttons.
- Python, Go and Rust, Advanced Search: in a narrow window the line "N input lines · Exact · Current table" breaks only
  between its items.
- Go and Python: the Advanced Search tab in a 720 px window has no scroll bar when everything fits.
- Advanced Search: the tables found and the grid share one frame, with the border of the text boxes and a faint line
  between them; above it the title "Found (0)" before a search, then the summary on the same line ("Found (2 of 3
  terms): 3 rows in 2 tables (Contains)").
- Advanced Search: "Search terms" is a plain frame on the tab background; the hint of the empty box, the help line and
  the ? are a lighter gray, with no frame around each mode and a third example for each (U9A, U9); in Spanish the
  examples say "halla" and "no halla".
- The wait shown in the status bar is a thin line in the four versions.
- The progress box of a search or an export keeps one size from start to end (it grew with long table names).
- Columns: each name box is at least 160 px wide and grows with the longest name, the same in the four versions.

Fixes:

- Python, Go and Zig: a SQLite file with a view over a deleted table opens, as in Rust: the view is listed without a row
  count and only it shows the error (the whole file did not open). In the four, the search in All tables and Advanced
  Search pass over that view; in Rust 1.5.4 both, and the SQL tab, stopped with its error.
- With Rows "Fit to window", ▶ and ◀ right after a window resize no longer skip rows.
- Advanced Search: a line with only an accent mark is no longer taken as a repeat of a blank line.
- Go: the "Loading" line of the Advanced Search grid stays during a long load.
- Python: a blank line before the last line break of the Advanced Search box counts as a line, as in the other versions.
- Python: the check boxes of Columns are drawn like the ones of the Data grid (the unchecked ones did not show), and
  Columns is only as tall as its list of names (it opened 300 px tall).
- Python: the Cancel beside the status bar wait sits where the other versions have it.
- Python: the letters are drawn again by Qt's own engine on Windows (1.5.3 and 1.5.4 used FreeType, with taller,
  stretched letters).
- Go: the default button of a dialog keeps its border when the window opens without the focus.
- Zig: a reload that fails keeps the first row on screen; after F5, sorting or filtering no longer jumps to the page
  shown before F5.

## 1.5.4 (2026-12-16)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

New:

- Rows: 50 and "Fit to window" (the rows that fit whole in the grid, following its height) in the Rows list, in
  View > Rows and as the default in Settings > Preferences > General (100 when nothing is saved).
- Advanced Search: the line above the box has "Search terms" in a frame, the Exact | Contains choice, the help "One
  term per line; Ctrl+Enter new line" and a ? in a circle that explains how the search compares, with examples. The
  empty box shows both modes side by side, the chosen one on the left, each with its rule and two example terms; each
  example shows two cells it finds and two it does not. "Whole value" is now called "Exact" everywhere. The summary ends
  with the mode of the search.
- Advanced Search ignores accents, as the Data tab: "acao" finds "Ação". A term that differs from another only by
  accents counts as repeated.
- Data tab: the search box says where it looks: "Search the current table NAME" or "Search all tables". After a table
  is opened from the All tables list, a back arrow inside the box returns to that list.
- About: the build time beside the name. The package names carry the commit.

Changes:

- The question on exit with an unsaved converted Access file is titled "Database not saved" and asks "Save the converted
  SQLite of <name> before exiting?" (Save | Back, Exit).
- Go, Rust and Zig: every dialog of the app has a title strip like a window, with the X at its right; the window behind
  a dialog is shaded the same in the three.
- Settings > Preferences > General: Rows is the same drop-down list as in the Data tab, so the window fits 1280 x 800.
- Data tab: another table chosen in the table list keeps the term of the search box in the four versions (Rust and
  Zig cleared it).
- View > Columns only on the Data tab with a table open.
- A click on the table already open does nothing. Zig: opening the same file again is the same as F5.

Fixes:

- A table that fails to load, or a sort, page, filter or search that fails, leaves the table on screen as it was
  (rows, order, filters, page and search box); a click on the failed table tries it again.
- Table A, then B, then A again before B arrives: A starts over, and an older answer never replaces a newer one.
- Another Rows keeps the hidden columns and widths of the Advanced Search grid.
- Zig: a reopen that fails or is canceled keeps the open file, its filters and the unsaved converted copy.
- Python: F5 with changed table columns keeps the width of a hidden Schema column.
- Rust: an arrow, Home or End at the end of the table list does not reload the open table.
- Another table turns Only marked off in the four (Zig kept the box checked with every row shown; Go kept it on); with
  Only marked on, the pages are off in the four (Go left them on). Columns opens with the focus on Close in the four.
- The same file is recognized by the rule of the system: on Windows case and / or \ do not matter, accented letters
  included.
- Go: Rows changed on the SQL tab after File > Close no longer shows an SQL error.

## 1.5.3 (2026-12-15)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

Fixes:

- Python: switching the theme and then opening a menu could close the program. Menus that open after the window
  (right-click menus of the grids, the table list and the status line) now have the same look as the menu bar.
- The exit question stays inside a narrow window.
- Zig: a grid with few rows (Schema, a short SQL result) no longer stops the program.
- Rust: after a successful Advanced Search an error already read in the Log no longer stays on the status line.

The four versions look the same:

- The table list opens at least 262 px wide (wider for long table names, see below), 16 px from the window edge, and the tabs
  start 16 px after it; the tabs end 16 px from the right edge. In the list the Rows column is as wide as the counts
  and the name takes the rest.
- Every grid ends at its last column: after it only the plain list background, with no title, row stripes or row
  lines (the grid keeps its size). The lines between the columns stop at the last row. The line under the titles is 2 px.
- A faint line runs under the tabs; the chosen tab is underlined.
- The line under the grid (Data rows, Advanced Search "showing" line) is in the text color.
- Menus: the shortcut sits at the right end of the item in the muted color, the boxes have the same minimum width
  (250 px for the menu bar) and a 4 px corner, and the separator spans the item highlight (the Zig menus were wider; Python showed the shortcuts in
  a column on the left). The status line menu opens above the click in the four versions (Python opened it below,
  out of the window; Go kept a fixed margin from the right edge).
- Preferences: the two term-matching options show a tip that says what each one does.
- Dialogs: the default button (Enter) and a button that Tab reaches have a slightly stronger border of their own
  instead of a ring around it.
- Check boxes and option circles are 13 px with the control border and the mark in the accent line color, in both
  themes (Go and Rust showed gray filled boxes in the dark theme); in a Windows contrast theme Go and Rust show the
  native box. Rust: the check box of a grid row shows the keyboard focus ring.
- A border drag released outside the window stops when the mouse comes back (Go: column, table list and Log borders;
  Rust: table list border).
- Table list: one rule in the four versions. On opening a file it takes the width of the longest name and the Rows
  column, from 262 px up to 35% of the window; a resized window brings it back inside those limits; the border drag
  goes from 160 px to half the window (at least 262 px) and lasts until another file opens. Go and Rust no longer
  save the width.
- Favorite tables sort by name without case in the four versions (Go put upper case first; Rust used the language
  order). Go: the Log arrow stays in the status bar while the Log is open, and the Log opens at the newest line.
- Columns dialog: the search lists the names that have every word, without case or accents (the rule of the table
  list), and Enter in it closes the dialog (Python kept the accents; Zig matched the whole text and Enter only filtered).
- Go: the right edge of a column title resizes the column in every grid (Schema, SQL, Advanced Search), not only in Data.
- Go: a long SQL error beside Run breaks into more lines instead of ending with "…".
- Python: the Yes/No questions (files that already exist, cancel the opening) have no "?" icon.
- Python: the Log arrow is at the left of the Log title.
- Zig: a table chosen again in the list measures its column widths again (it kept the widths dragged before).
- Zig: a value filter shows its whole value (it was cut at 40 bytes with "...").
- Zig: a Log entry has two spaces after the time and keeps the line breaks of the message.
- Zig waits as the other three: opening a file shows "Opening: {file}", the bar and Cancel at once (it was after
  0.15 s); the other jobs show only the bar after 1 s, beside the usual message, without the seconds and without Cancel;
  "Loading {table}" shows in the line under the grid and "Searching all tables" in the line of the All tables list.
- Every grid (Data, Schema, SQL, Advanced Search) has the same column title menu in the four versions: Size column to
  fit, Size all columns to fit, Hide this column, Columns, Show all columns and the list of columns. Each grid keeps its
  hidden columns and dragged widths until it shows another table or result (F5 keeps them; another language starts
  the Schema over), and the status bar counts the hidden columns of the grid on screen (Go had the menu only in Data;
  Rust hid columns only in Data, Python in Data and SQL; the Zig Schema had the Dear ImGui menu, in English).
- Python: a dialog opens with the focus on its default button, and the stronger border follows the focus.
- Zig: Schema, SQL and Advanced Search measure their columns again for another table or result (they kept the widths
  of the first one); the focused dialog button keeps its border after a mouse click.

SQL tab:

- Before a query runs, the result area shows the empty grid frame, as wide as the SQL box.
- The count of the result is beside Run: "3 rows, 3 columns". The status bar keeps the open file.

Advanced Search:

- Before a search, the found list and the grid show their empty frames, as the terms and not-found boxes; the summary
  and "showing" lines keep their place, so nothing moves when the result arrives.
- The found list is 220 px wide, 8 px from the grid, before and after a search and in a narrow window. With no table
  found it stays empty in its frame.
- Only the terms box takes typing. The not-found box takes no click while empty; with terms in it, they can be
  selected and copied.
- The status bar keeps the open file; the summary stays in the tab.

## 1.5.2 (2026-12-10)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

The four versions look the same, in the light and in the dark theme:

- The same colors, frames, row stripes and faint lines in the table list and the grids, and one highlight color for
  the selection. Buttons and text boxes have a stronger border (3:1 contrast). Scroll bars are thin, without arrows.
- One text size per group: text 14 px, tab titles 15 px in normal weight, row numbers 13 px. Column titles are in
  normal text and on the left.
- Every grid has a row number column. In the Data tab the number goes on in the next page (101, 102, ...).
- The status bar is a framed box with muted text. Side margins are 16 px.
- "Columns..." is now "Columns" and "This table" is now "Current table".
- The SQL box of the SQL tab opens 100 px high and can be stretched. The two questions on exit are 580 px wide (one
  line in English and Spanish with a short file name); every question has 14 px from its text to its buttons.
- Advanced Search: the terms, the result and the terms not found share the height of the tab in equal parts and grow
  with the window, 80 px each at least; the lines between them can be dragged.

Data tab:

- The grid keeps the same height on every table: the horizontal scroll bar always has its 5 px place.
- The line under the grid is as high as its text, 4 px from the grid and from the status bar. The page arrows stay at
  the right edge, with "Only marked" just before them.
- Column widths are measured when a table opens and stay the same on the other pages and when sorting. Every column
  title has room for the sort arrow.
- A wait shows in the status bar only when it takes more than 1 second. Opening a file and exporting show their
  progress at once.
- F5 (File > Reopen) keeps the filters, the sort and the hidden columns by column name. When that column is no longer
  in the file, they are dropped and the table opens without an error.

Keyboard and menus:

- Ctrl+1 to Ctrl+4, Ctrl+T, Ctrl+L and Ctrl+Shift+C are removed. Ctrl+Enter runs the SQL only in the SQL box.
- With a menu or a dialog open, no shortcut acts behind it. Esc closes a menu and gives the focus back to where it was.
- The arrow keys move in the menus, the menu bar, the tabs and the grid cells. Tab reaches the column titles of the
  Data tab; Enter or Space sorts.

Other changes:

- The four versions start in Portuguese (Brazil) when no language was chosen yet.
- The exit question with a converted Access file not saved has Exit (without saving) as the default button.
- SQL tab: EXPLAIN ANALYZE with options in parentheses before a write (COPY ... TO ...) is refused as a write.
- Python version: the texts of the window can be selected and copied, as in the Go and Rust versions.
- Python version: the Advanced Search tab no longer scrolls in a window of the default size.
- Rust version: a SQLite file lists its views with the tables.
- Go version: the Windows title bar of a window in the background is light and readable.
- Zig version: a file that does not open leaves the open file on the screen and only shows the error. F5 on a file
  that was moved or deleted also only shows the error.

## 1.5.1 (2026-12-04)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

- Go version: opening another file keeps the open one on the screen until the new one arrives. A wrong path, a
  cancelled or a failed opening no longer leave the window empty, as in the Python and Tauri versions.
- Python, Tauri and Zig versions, View menu: Search terms shows Enter, the key that searches in the terms box, as in
  the Go version (there Ctrl+Enter starts a new line).
- The four versions, SQL tab: a template added after SQL that did not end with a semicolon puts the semicolon there.
  Run then reads both commands and shows the result of the last one; it was a syntax error.
- Python version: the path field shows the file from the start of the opening (command line, Open..., Reload), as
  in the other versions; it stayed empty until the file had opened.
- Zig version, SQL tab: several read-only commands in the box run and the result shown is the one of the last, as
  in the other versions; it refused more than one command.
- Go version: the first Advanced Search after opening a file reads the columns of all the tables in one query, as
  the other versions; it asked table by table. A table without a row id is asked about it once.
- Go version: a DECIMAL value shows every digit of its scale (1.50, it was 1.5) in the grid, in a copy and in a
  CSV file, as in the other versions. Its type and its value in the SQLite, DuckDB and Excel files written are the
  same as before.
- Go and Tauri versions: Cancel pressed in the first instants of an opening is no longer lost; the file does not
  open and the one open before stays.
- Tauri version: the progress of an opening that was cancelled no longer shows in the opening that follows.
- Python, Tauri and Zig versions: an export to a folder of CSV files that is cancelled, or fails, in the middle
  no longer leaves the files of the first tables there nor replaces the ones that were there, as in the Go version.
- The four versions: an export to a folder of CSV files that cannot replace one of the files there (open in another
  program) leaves every file of the folder as it was; the first ones were already replaced and the others kept old.
- Python, Tauri and Zig versions: two tables whose names differ only in characters a file name cannot have, or only
  in upper and lower case, each get their own file in an export to a folder of CSV files ("name (2).csv"), as in
  the Go version; the second one wrote over the first one. In the Zig version this holds for Latin letters; with
  other letters (Greek, Cyrillic) such an export fails and changes nothing in the folder.
- The four versions: File > Open starts in the Downloads folder the system gives (also when it was moved), or in the
  folder chosen in Settings > Preferences > General ("Default folder to open databases", with Choose...). It
  started in the last folder used, which an export changed.
- Go and Zig versions: a SQLite file (also a converted Access file) with a column declared DECIMAL(p,s) or BOOLEAN
  reads it with that type, as in the Python and Tauri versions: 1.50 and true/false in the grid, in a copy and in a
  CSV file (it was 1.5 and 1/0). In an Excel file a BOOLEAN cell is TRUE/FALSE, as in the Python version. In the SQL
  tab the tables of such a file have no rowid, as in the Python version.
- The four versions: a SQLite column declared DECIMAL(p,s) or BOOLEAN takes that type only when every value stored
  in it fits the type (SQLite does not check it); if one does not fit, the column is read and written as stored.
  Before, where a version used the declared type, a value with more decimal places was rounded (1.239 in a
  DECIMAL(10,2) became 1.24), a value with 16 digits or more could change in its last digit (90782541791057.33 in
  a DECIMAL(18,2) became 90782541791057.32), 2 and -1 in a BOOLEAN became true, and a value too large for the type
  gave an error (the Tauri version read the whole table as text).
- Python version: a SQLite file with a column declared DECIMAL(0,0) or NUMERIC(0,0) opens, with that column read
  as stored; the file did not open.
- The four versions read a SQLite column declared DECIMAL(p,s) the same way: DECIMAL(p) is DECIMAL(p,0) (Python, Go
  and Zig read it as a plain number, 3.0), a precision above 38 is 38 and a scale above the precision is the
  precision (the Tauri version read such a column as a plain number).
- Tauri version: Save as SQLite writes a DECIMAL value without decimal places exactly (9007199254740993 in a
  DECIMAL(20,0) became 9007199254740992).
- Go and Zig versions: Save as of a SQLite file keeps the exact value of a REAL column (0.1 became
  0.10000000149011612 and 1e300 gave an error), as in the Python and Tauri versions; in a DuckDB file the column is
  DOUBLE. A converted Access file keeps its Single columns as before.
- The four versions: when an export to a folder of CSV files fails and an old file cannot be put back, the old
  files stay in a folder inside the chosen folder, and the error message names it; that folder was deleted with
  them. Python version: the temporary folder of that export is never a folder that was already there.
- Go, Tauri and Zig versions: a control character (a tab, a line break) in a table name becomes _ in the name of its
  CSV file, as in the Python version; in the Go and Zig versions the export to a folder failed. The Tauri version
  keeps the characters U+007F to U+009F, as the others.
- Python version: with no database open, the items that need one are off (Export, the copies, Search, Filter by
  this value, Columns..., Go to the table list, Run SQL), as in the other versions. Open the typed path needs a path
  in the field, and Copy the whole log a line in the Log.
- Go version: after the new file is in, the status bar no longer shows Cancel, which could not stop anything then.
  A filter on a DECIMAL value shows the value without quotes.
- Zig version: Cancel during the opening of a SQLite or DuckDB file stops it before the first table loads and
  leaves no file open. The SQL tab button reads Run, as in the other versions (Ctrl+Enter is in the View menu).
- Tauri version: a cancelled Access conversion stops at once and deletes the temporary files that were ready; some
  stayed until the next opening or until the program was closed.
- Python and Tauri versions: leaving the program while another file opens stops that opening, as in the Go
  version. The question about the unsaved converted file, and its Save, are then about the file that is open.
- Go and Zig versions: a SQLite table with a column named mdb2sql_id shows the values of that column; the Go version
  showed it empty and the Zig version showed the row number in it.
- Go version: the question of Esc during an opening closes when the new file is in; its Yes then stopped the
  loading of the first table.
- Zig version, SQL tab: a comment inside a comment (/* a /* b */ c */) with a semicolon in it runs, as in the other
  versions; it gave a syntax error. A command that attaches a file is refused also after a text between $$ and $$.
  The error line that names the folder with the old CSV files shows a long folder path in full.
- The four versions, File > Open: the same file types in the same order (All databases, Access, SQLite, DuckDB, All
  files). The Python and Zig versions named the first one Databases, the Go version had no All files and the DuckDB
  type of the Zig version also listed .db files.
- Tauri and Zig versions: in the Preferences windows the OK and Cancel buttons are as far from the last item as in
  the Python and Go versions; they were closer.
- The four versions, SQL tab: EXPLAIN runs only alone, on one read-only command and with no comment, as in the Tauri
  version. In the Python, Go and Zig versions an EXPLAIN ANALYZE of a COPY ... TO wrote the file. A PIVOT without
  its list of values runs as a read in the four versions; a table made with CREATE ... AS PIVOT is not kept.
- Zig version, SQL tab: the export of the result of a PIVOT runs it as the tab does and leaves no table behind.
- Tauri version: a SQLite column declared INTEGER or FLOAT is read as a 64-bit number, as in the other versions; a
  value above 2147483647 put the whole table in text and a FLOAT value lost digits.
- Python version: Save as SQLite keeps the fraction of a second of a date and time (12:00:00.5), as in the other
  versions; it was dropped.
- Go and Tauri versions: in a table with few columns each column is as wide as its content, as in the Python and Zig
  versions; the first column took up to half of the grid.
- Go version: the status bar shows an error without the kind the engine gives it ("Catalog Error:", "Invalid
  Error:"), as in the Python version; its tip and the Log keep the whole text. A file of a type it does not open
  gives "Could not open the file: Unsupported database format: ...", as in the other versions.
- Python, Tauri and Zig versions open with the same window size as the Go version (1280 x 800 on Windows, 1264 x
  761 inside the frame).
- Python, Go and Zig versions, SQL tab: Run and View > Run SQL are off while the box is empty, as in the Tauri
  version. Go version: View > Run SQL from another tab goes to the SQL tab.
- Go and Zig versions: File > Open the typed path needs a path in the field, as in the Python and Tauri versions;
  with the field empty it showed the file box.
- Go, Tauri and Zig versions: F5 (File > Reopen) keeps the open table, its search, sort order, value filters and
  hidden columns and the search scope, as in the Python version, and with All tables chosen it lists the tables found
  again; it went back to the first table with no search. Another file starts with none of them.
- Zig version: a path that does not exist, a file type it does not read or a missing Access reader leave the open
  file whole and on the screen, as in the other versions; it stayed half open under the name of the new file.
- Zig version: Cancel at the very end of an Access opening deletes the converted file; Exit then asked about saving
  a file that was not open.
- Zig version, SQL tab: one command with a comment after its ";" shows dates and decimals as text; they showed "(not
  text)".
- Go and Zig versions, SQL tab: a command that attaches a file is refused also after a text E'...' with \' in it.
- Zig version on Linux: the Open dialog lists the file types one by one and All files, as on Windows.
- Zig version: with All tables chosen for the search (the default), the Data tab shows the table when a file opens,
  as in the other versions; it stayed empty until a term was searched.

## 1.5.0 (2026-12-03)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

- The four versions, SQL tab: Templates... at the left of Run opens a menu with 7 read-only queries (Preview rows,
  Filter by text, Sort by column, Count by value, Duplicate values, Distinct values, Count empty or null) written with
  the open table and its first column. The one picked goes into the SQL box, alone or after a blank line at the end,
  and does not run by itself. View > Templates... opens the same list.
- The four versions, Advanced Search: the label says "one per line; Enter searches, Ctrl+Enter new line", the hint in
  the box shows the paste from Excel, and the line under the box shows the mode in use next to the line count (match
  and scope). In a narrow window these texts wrap instead of pushing the buttons out.
- The four versions, opening a file: the text and the progress are in the status bar and the screen stays free. A
  Cancel that looks like text stays there only during the wait and cancels at once; Esc asks "Cancel opening {name}?"
  with No as the default (Enter, Esc and the X keep opening). A cancelled opening is reported as a warning, "Opening
  cancelled: {name}". The wait text is "Opening: {name}" and, for an Access file, "Converting {name}: table 2 of 4
  ({table})" (the Zig version shows "Converting {name}" with the count in its bar); the Tauri and Zig versions said
  "Opening the database".
- The four versions, leaving with a converted Access file not saved: the question names the file without its
  extension, "The database converted from DB3 was not saved. Save before exiting?" (it said "DB3.accdb"; an .mdb or
  .accdb file is never written).
- Python, Go and Tauri versions: a table with a dot or a double quote in its name opens. It showed no columns and no
  rows; in the Go version the Advanced Search found nothing in it and in the Tauri version Save as SQLite failed.
- Python version: opening another file keeps the open one on the screen until the new one arrives: a cancelled or
  failed opening no longer leaves the window empty (Reopen already worked this way). While a file opens, Enter in the
  path box and a file dropped on the window wait, as Open... does, and so do Save, Export and Search terms. Export >
  Schema works for a table with a dot or a double quote in its name.
- Go version: the progress window of the opening is gone; File > Open, opening the typed path and Reopen are off while a
  file opens. Exporting to Excel is faster: each sheet is counted and measured in one query instead of three, and Save
  as reads the declared types of the whole file at once (a SQLite file with 287 tables: about 40% less time). The
  columns of a table are read once per open file: from the second Advanced Search over all tables on, about half the
  time on that file. File > Close also clears the table the Templates... use.
- Tauri version: the conversion of an Access file can be cancelled (it stops at the next table); the database open
  before stays open. While a file opens, Enter in the path box waits, as Open... does. Two instances that open an
  Access file for the first time at the same moment no longer write the same temporary file while extracting the
  embedded mdbtools (the same fix the Go version got in 1.4.3). An Access table with a double quote in its name and an
  OLE column converts.
- Zig version: Settings > Preferences opened from the Advanced Search tab opens on the Advanced Search tab (it showed
  General). In a narrow window the three action buttons at the right of the Advanced Search go to a second row instead
  of being cut. A cancelled export or Save is reported as a warning, "Export cancelled: {name} not written", and a
  cancelled opening as the warning above; both showed "Canceled" in red. While a file opens, Open... (the button,
  File > Open, Ctrl+O and the typed path) is off, as in the other three, and a file dropped on the window is ignored
  (it replaced the file that had just opened).

## 1.4.3 (2026-12-03)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

- Zig version: opening a file, the row count, loading a table and running an SQL are no longer stopped by the closed
  progress window. In 1.4.1 and 1.4.2 a file opened from the command line (or by double-click on an associated file)
  could end with "Canceled" in red and no database loaded.
- Go version: with a database that has no tables open, Export... (the button and File > Export) and the tab shortcuts
  Ctrl+1 to Ctrl+4 (the same items of the View menu) work, as in Python and Tauri. Two instances that start at the same
  time no longer fail to extract the embedded SQLite extension (opening an Access file reported "The process cannot
  access the file").
- Tauri version: the cookie crate goes from 0.18.2 to 0.18.3 (security fix).
- Python version: no change besides the version number.

## 1.4.2 (2026-12-02)

Same release for the four stacks: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui.

- The four versions: with no database open, the content area shows only "No database loaded" in the middle, with no
  tabs, as in Python.
- Go version: opening a database with no tables shows the tabs (SQL remains available) and "No table open" on Data and
  Schema instead of "No database loaded" or an empty table footer.
- Tauri version: copying the remaining tables of a large SQLite file on the first full-database export or Advanced
  Search reports progress and stops on Cancel between tables; single-table exports and "This table" Advanced Search copy
  only that table (saving a converted Access file or exporting an Advanced Search report skips copying); on Linux,
  leftover temporary files from 1.4.0 in ~/.cache/mdb2sql-rust-tauri-svelte (or an absolute $XDG_CACHE_HOME) are cleaned
  at startup.
- Zig version: any user action (picking another table, search, filter, mark, favorite, SQL, Save, export or Advanced
  Search) stops the background row count and lets it resume afterward (a count that already finished does not run a
  second time); on Windows, the crash-log exception filter is installed again after creating the OpenGL context and
  chains to the previous filter without re-entering on a loop.

## 1.4.1 (2026-12-01)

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
- The four versions, dialogs: buttons are 29 px high and every button of a dialog has the same width (the longest
  text in the three languages); the content keeps 20 px from the edges and nothing goes out of the box; no accent color
  in dialogs; the X does what Esc does; the export question (whole table or found rows) fits also in a 720 px window;
  the replace-files question is the program's own, titled Export, with No as the default; Save shows "Saving to
  <file>"; an open error starts with "Could not open the file"; a long error in the status bar stays on one line (the
  full text in the tip and in the Log); a file that cannot be written (open in another program, folder without
  permission) gets a translated sentence; a cancelled Advanced Search says "Search cancelled"; both Preferences boxes
  keep their size when the tab changes; the About box shows the program icon; Columns... shows "N of M visible".
- Go version (more): the Cancel of the export question no longer goes out of the box; replacing a file is asked once;
  the Advanced Search tab fits the 1280 x 800 window; the keyboard focus ring of the scope buttons and table lists is
  whole and shows on the chosen item; bridge errors in the screen language; Exit during an export says the export was cancelled (it showed a failure); the Access
  conversion counts tables from 1 (it showed "table 0 of N"); a file dropped on the window while a dialog is open or a
  task runs is ignored; a question opened over another no longer leaves the first one waiting (the program could stop
  answering or not close); Tab stays in the dialog on top; in a 720 px window the Advanced Search buttons and the
  export question fit.
- Tauri version (more): the Advanced Search tab fits the 1280 x 800 window; the same focus ring as Go; Columns... from
  the grid header menu opens again; in a 720 px window the Columns names are whole; Cancel at the start of an export of
  a SQLite file is no longer lost (the file was written); commands run outside the window thread (the window answers
  during long operations); the Advanced Search runs one query per table.
- Zig version (more): a crash is logged (reason and stack) only when nothing handles it, also on a stack overflow, and
  Windows records it with the real exception code; after Yes in the replace question, a later export to a folder no
  longer writes without asking; Exit then Back while the row counts run keeps the counts.
  Known: the program can still close inside the Intel OpenGL driver (igxe2lpgicd64.dll) on some machines (now logged);
  on a large SQLite, clicking another table waits for the row counts to finish.
- Python version (more): the Advanced Search tab fits the 1280 x 800 window; the export, Save and search progress box
  is centered on the window; Enter in the replace question answers No (it answered Yes and overwrote the file); the
  SQL tab no longer fails when the result shows 1 row with more to come.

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

## 1.3.0

### Novo

- **Access sem nada instalado**: .accdb/.mdb abre pelo mdbtools 1.0.1 que vai dentro do exe (Windows e agora
  Linux); o driver ODBC do Access so e usado no Windows e se existir. `MDB2SQL_ACCESS_READER=mdbtools` forca o
  mdbtools. A leitura pelo mdbtools roda varios mdb-export ao mesmo tempo.
- **Conversao para SQLite**: ao abrir um Access o app grava uma vez um SQLite (arquivo, nao memoria), com
  os tipos (inteiro, decimal exato, texto, data, booleano, binario) e os NULL. Ao fechar o banco, abrir outro ou
  sair o app pergunta: **Save...** (padrao ao lado do Access, `<nome>.sqlite`), **Delete** ou **Cancel**;
  "Remember for this session" repete a escolha ate fechar o app. Temporario nunca fica orfao: se o app cair, a
  proxima abertura apaga.
- **Pesquisa na tabela inteira**: a busca da aba Data roda no banco (todas as linhas e colunas, mesma regra: todas
  as palavras na mesma celula, sem maiusculas nem acentos), com "N of M matching rows".
- **Idiomas**: ingles (padrao), portugues (Brasil) e espanhol em Settings > Language, gravado; troca na hora.
  Todos os textos em catalogos (`ui/src/i18n/`); teste confere as chaves e que nenhum texto fica fora.
- **Log**: painel embaixo (~10% da altura, 3 linhas a 25%, redimensionavel, fonte de codigo menor) com as mensagens
  da sessao no idioma do app, selecionaveis (Ctrl+C) e **Copy all**. Recolhido por padrao e lembrado; abre e recolhe
  pela seta no log e na barra de status, View > Log ou Ctrl+L. Recolhido, a barra de status mostra o ultimo erro
  (destacado), senao o ultimo aviso, senao a ultima acao, com contador de nao lidos; clique nela abre o log. Botao
  direito na barra de status > **Copy**.
- Seta Unicode na tela: "Opened via mdbtools → SQLite".
- Erro do motor (DuckDB/SQLite) na barra de status em uma linha com prefixo traduzido ("SQL query error: ..."); o
  texto inteiro (LINE 1, ^^^) fica no log.
- Todo dialogo tem botao visivel (OK/Close/Cancel) com o foco inicial; Enter = botao padrao, Esc fecha (na exportacao,
  Esc = Cancel). Pergunta do SQLite convertido: Enter = Save..., Esc e o X = Cancel; cancelar o dialogo de arquivo
  volta para a pergunta.
- Abrir Access mais rapido: a sessao usa o DuckDB da leitura (sem reler o SQLite convertido) e ate min(nucleos - 1, 6)
  mdb-export ao mesmo tempo (numeros no README, secao Desempenho).
- **File > Close database**.
- **Debian amd64**: `build_debian_amd64_wsl.ps1` (pelo WSL) / `build_debian_amd64.sh` geram .deb e .zip, com o
  mdbtools dentro do binario.

### Mudado

- Ordem em tudo que aparece: Access, SQLite, DuckDB (dialogo Abrir, exportacao, Sobre, README).
- Lista de tabelas e seletor de colunas mostram o nome inteiro (quebra a linha; nada de "...").
- Colunas...: **Show all**/**Hide all** agem so nas colunas listadas pela busca do dialogo.
- O temporario da exportacao fica numa pasta propria, criada de forma exclusiva ao lado do destino.
- odbc-api so no Windows (o pacote Linux nao depende do unixODBC).
- Linux: X11 primeiro (`GDK_BACKEND=x11,wayland` quando o usuario nao definiu), Wayland so de reserva, com aviso
  "Display mode" e o comando da distro quando o X11 falta (README, secao "Linux: X11 e Wayland").

### Corrigido

- Campo Moeda (Currency) do Access pelo mdbtools perdia a 3a e a 4a casa (`1234567.8912` virava `1234567.89`).
- SQLite (convertido do Access e Exportar > SQLite): Moeda e decimais com mais de 15 digitos iam como texto, e no
  sqlite3 `WHERE preco > 20`, `ORDER BY` e `SUM` comparavam como texto (nwind: 47 linhas e soma 1670.87 em vez de
  37 e 1695.11). Agora vao como REAL quando cabem exatos num DOUBLE (`REAL_DECIMAL(p,s)`).

## 1.2.0

### Novo

- Titulo curto: `mdb2sql 1.2.0 - Rust`; os detalhes foram para o About.
- About novo: nome e versao em destaque, build, stack com versoes (Rust + Tauri + Svelte), WebView2, DuckDB,
  SQLite, leitor do Access, autor, licenca e links clicaveis para GitHub e GitLab (plugin opener do Tauri,
  liberado so para esses dois enderecos).
- **Colunas...**: ocultar e mostrar varias colunas de uma vez (Mostrar todas / Ocultar todas); botao direito no
  cabecalho: Ocultar esta coluna, Colunas..., Mostrar todas. "N colunas ocultas" na barra de status. Busca e
  exportacao continuam com todas as colunas. O dialogo acompanha a janela: ~65% da largura (420 a 900 px), ate
  70% da altura, busca no topo, caixas em grade de 1 a 6 colunas pelo nome mais longo, rolagem so vertical.
- Botao direito na celula > **Filtrar por este valor**: coluna = valor exato na consulta ao banco (valor por
  parametro, NULL vira IS NULL), varios filtros somam, chips com remover um a um e Limpar filtros; contagem de
  linhas filtradas.
- Licenca: GPL v2 ou posterior (antes: proprietaria). LICENSE vai no zip e nos instaladores.

### Mudado

- Sem acoes repetidas: saiu o botao Export... da barra (repetia File > Export) e o File > Open... (repetia o
  Browse...). Teste conta os botoes e itens de menu.
- Sem instrucoes na tela: campos e avisos so com rotulos curtos (ex.: "Search loaded rows", "Filter tables");
  atalho e detalhe ficam em dica de uma linha ou no README.
- Textos um passo menores (base 14 -> 13 px; titulos, grade e notas na mesma proporcao; nada abaixo de 11 px).
- Grade igual as outras stacks: NULL aparece como celula vazia e DOUBLE inteiro sem ".0" (so na tela; copiar,
  filtrar e exportar nao mudam).

### Corrigido

- Exportar apagava um arquivo do usuario que tivesse o nome do temporario (`<nome>.partial` e `.partial.wal`).
  Agora o temporario tem nome unico por exportacao e o destino anterior so e trocado no sucesso.
- Exportar para SQLite arredondava decimais com mais de 15 digitos, HUGEINT/UHUGEINT e UBIGINT acima de 2^63
  (a afinidade do SQLite convertia o texto em REAL). Agora ficam como texto exato e reabrem com o tipo DuckDB.
- Inteiros acima de 2^53 (BIGINT/UBIGINT) perdiam digitos na grade, na copia e no filtro (Number do
  JavaScript); agora vao como texto. UHUGEINT aparecia como `UHugeInt(...)`.
- Colunas quase so de NULL (ex.: as depois de PNTNAM no RANGER_SOSTAT) pareciam transparentes (cor apagada e
  opacity 0,7) e o texto das linhas passava por cima do cabecalho fixo.
- Nome da tabela acima da grade e cabecalhos de coluna sempre inteiros (a coluna cresce ate caber nome e
  valores); nome longo na lista de tabelas ganha dica com o nome inteiro.
- O menu do botao direito perto da borda da janela era cortado; agora fica dentro da janela.

## 1.1.1

- Icone proprio do mdb2sql (exe, janela, instaladores) e versao na barra de titulo.
- Busca da aba Data e filtro de tabelas por palavras (todas numa mesma celula, qualquer ordem, sem maiusculas nem
  acentos). Antes a busca procurava o texto exato: texto com espacos repetidos (2.499 valores no DB4, que a grade
  mostra com um espaco so) nao era achado pelo que aparecia na tela, nem `tensao` achava `TENSÃO`.

## 1.1.0

- Abre .duckdb/.sqlite/.mdb/.accdb e exporta para DuckDB, SQLite, Excel e CSV.
