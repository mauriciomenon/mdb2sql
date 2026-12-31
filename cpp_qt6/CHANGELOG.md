# Changelog - MDB2SQL (C++ + Qt 6)

## 1.5.11 (2026-12-31)

Same release for the five versions: python_pyqt6, go_wails_react, rust_tauri_svelte, zig_imgui and cpp_qt6. From now on the
C++ version has the same number as the others (the last one was 0.3.4).

New:

- Go and Rust: Advanced Search in steps, as in Python and C++. "In results" searches only in the rows already found, each step
  with its own Exact or Contains. A click on a step edits it, the x removes it, and Back undoes the last one.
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
- C++: Export and Save in the Advanced Search write all the tables found, not only the one on the screen.
- C++: an error or a warning that nobody read stays in the status bar, with how many there are, until the Log opens.

Fixes:

- C++: a converted Access file left in the temporary folder by a crash is removed the next time an Access file opens. On Linux and
  FreeBSD only the user who opened it can read it.

## 0.3.4 (2026-12-29)

New:

- Cancel button in the status bar while a file opens or an export runs; one job at a time.
- Saving to SQLite asks what to do with an integer that does not fit in 64 bits: the largest value SQLite accepts
  (default), exact text, or Cancel. Nothing is written before the answer.
- Advanced Search: button to copy the terms that were not found. The export writes every row found (it stopped at 5,000 rows
  per table).

Changes:

- The window matches the other versions: buttons of one width, the actions of the search under the terms box, the table
  list as wide as the longest name, nothing after the last column of a grid, the path with Windows separators, the
  three boxes of the Advanced Search with the same height, and the Log with its arrow and the time before each line.
- Advanced Search: the line over the terms box starts with Exact | Contains, without the "Search terms" label.
- Help > About shows the same lines as the other versions (build date, full commit, versions of Qt, SQLite, DuckDB and
  mdbtools). The questions have the same text, size and buttons, and the menus the same names.
- A third click on a column title goes back to the order of the table. The messages of the status bar and of the SQL tab use the
  words of the other versions; the time of a query is in the Log.
- F5 keeps the table, the search, the filters and the order. Filtering the table list does not change the open table.
- The question about the converted Access file appears only on exit.

Fixes:

- Export to DuckDB no longer rounds a declared DECIMAL nor an integer above 2^53 in a column that also has decimals.
- Table and SQL result exports to DuckDB and SQLite keep the column types. A converted Access file has the same types as in the
  other versions (Currency was text and sorted as text).
- Access Single: 0.1 stays 0.1, and a number with 8 or 9 digits keeps all of them.
- Binary cells show, copy and export the same text as in the other versions: readable text as it is, the rest in
  hexadecimal (the grid showed `<BLOB 4 bytes>`).
- The line under the grid says "found" with a search or a filter, and an empty grid says why, as in the other versions.
- Advanced Search: Back is off with one step in "New search", and leaving "In results" keeps the result (it was cleared).
- Exporting over the open file says so in correct Portuguese ("Não é possível", not "Não e possível").
- A decimal with more than 15 digits is saved to SQLite as a number, as in the other versions (the whole column became text).
- A `DECIMAL(p,s)` column of a SQLite file shows every decimal (1.2500, not 1.25) and the SQL tab shows `true` and `false`;
  the search box, the value filter and the exports use the same text, as in the other versions.
- A SQLite error shows only its message, without "Unable to execute statement".
- Generated columns of a SQLite table appear in the Schema tab and can be sorted.
- Export: an empty text in a DECIMAL column no longer stops the DuckDB export; MEDIUMINT, NUMERIC and the other numeric names
  of SQLite stay numbers in a SQLite export (they became text).
- Canceling an open keeps the previous file in use; when the new file had already opened, the window shows it. Closing the window during an open or an export asks about the
  unsaved Access file only after the work stops.
- When an export fails for another reason, the window shows that reason, not the question about the integers.
- `SELECT` with repeated column names shows UUID, lists and intervals.
- An error in the middle of a SQLite query shows as an error, not as a shorter result.
- The export of the whole file stops at a view that cannot be read, and says which one.
- Search in the Data tab: every word in the same cell, without accents, as in the other versions.
- Pages sorted by a column with equal values no longer repeat or skip rows (DuckDB).
- Editing a step of the Advanced Search keeps the steps after it.
- Tips show the text as it is stored, tags included.
- The installer stops when the program is open.

Versions before 0.3.4: see the page of each release.
