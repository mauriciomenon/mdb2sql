# Changelog - MDB2SQL (C++ + Qt 6)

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
