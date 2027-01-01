// Exportacao: banco inteiro para .duckdb/.sqlite/.xlsx; tabela, linhas marcadas ou resultado de SQL tambem para .csv
// !T: Writes into a new private folder next to the target and renames at the end, so a cancelled or failed export
// leaves no half file and never touches another file or the old target

package backend

import (
	"bufio"
	"bytes"
	"context"
	"database/sql"
	"encoding/csv"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"slices"
	"strings"
	"time"
	"unicode/utf16"
	"unicode/utf8"

	"github.com/duckdb/duckdb-go/v2"
	"github.com/xuri/excelize/v2"

	"mdb2sql/i18n"
)

// MaxExcelDataRows: an Excel sheet has 1,048,576 rows and the first is the header (a var so tests can split small tables)
var MaxExcelDataRows = 1048575

const (
	maxSheetName = 31    // Excel limit, in UTF-16 units
	maxCellText  = 32767 // the same, for the text of a cell
)

// Written is what an export wrote: the file or folder; how many rows (Rows: one table or result) or how many tables; and
// the texts cut at the limit of an Excel cell
type Written struct {
	Path  string `json:"path"`
	Count int    `json:"count"`
	Rows  bool   `json:"rows"`
	Cut   int    `json:"cut"`
}

var sheetBad = strings.NewReplacer(":", "_", `\`, "_", "/", "_", "?", "_", "*", "_", "[", "_", "]", "_")

// SheetName returns the Excel name for part (1-based) of a table: invalid characters replaced, cut to 31,
// " (2)", " (3)"... for continuation sheets and "~2", "~3"... when the cut name is already used (case-insensitive)
func SheetName(table string, part int, used map[string]bool) string {
	base := strings.Trim(sheetBad.Replace(table), "'")
	if strings.TrimSpace(base) == "" {
		base = "Sheet"
	}
	if strings.EqualFold(base, "History") { // reserved by Excel
		base += "_"
	}
	suffix := ""
	if part > 1 {
		suffix = fmt.Sprintf(" (%d)", part)
	}
	for n := 1; ; n++ {
		tag := suffix
		if n > 1 {
			tag = fmt.Sprintf("~%d", n) + suffix
		}
		// a cut may leave an apostrophe at the end, which Excel rejects
		head := strings.TrimRight(truncUTF16(base, maxSheetName-utf16Len(tag)), "'")
		name := head + tag
		if key := strings.ToLower(name); !used[key] {
			used[key] = true
			return name
		}
	}
}

func utf16Len(s string) int { return len(utf16.Encode([]rune(s))) }

func truncUTF16(s string, max int) string {
	n := 0
	for i, r := range s {
		if n += utf16.RuneLen(r); n > max {
			return s[:i]
		}
	}
	return s
}

// exportItem: the sheet/table name, its SELECT and the values of the SELECT's ? parameters (search and filters)
type exportItem struct {
	name, query string
	args        []any
	on          queryer // nil = the connection pool; the SQL tab result is read on its read-only connection
}

func (m *DBManager) queryerOf(it exportItem) queryer {
	if it.on != nil {
		return it.on
	}
	return m.conn
}

// valuesQuery is a SELECT that returns rows under header (schema and report sheets go through the same writers as the
// tables); an int becomes a number, nil NULL, anything else a text
func valuesQuery(header []string, rows [][]any) string {
	cols := make([]string, len(header))
	if len(rows) == 0 {
		for i, h := range header {
			cols[i] = "CAST(NULL AS VARCHAR) AS " + quoteIdent(h)
		}
		return "SELECT " + strings.Join(cols, ", ") + " WHERE false"
	}
	lines := make([]string, len(rows))
	for i, r := range rows {
		cells := make([]string, len(r))
		for j, v := range r {
			switch v.(type) {
			case nil:
				cells[j] = "NULL"
			case int:
				cells[j] = fmt.Sprint(v)
			default:
				cells[j] = quoteLiteral(fmt.Sprint(v))
			}
		}
		lines[i] = "(" + strings.Join(cells, ", ") + ")"
	}
	for i, h := range header {
		cols[i] = quoteIdent(h)
	}
	return "SELECT * FROM (VALUES " + strings.Join(lines, ", ") + ") AS v(" + strings.Join(cols, ", ") + ")"
}

var (
	fileBad = func() *strings.Replacer {
		pairs := []string{"<", "_", ">", "_", ":", "_", `"`, "_", "/", "_", `\`, "_", "|", "_", "?", "_", "*", "_"}
		for c := range 0x20 { // the control characters U+0000-U+001F too, as Python: Windows refuses them in a name
			pairs = append(pairs, string(rune(c)), "_")
		}
		return strings.NewReplacer(pairs...)
	}()
	fileReserved = regexp.MustCompile(`(?i)^(con|prn|aux|nul|com[1-9]|lpt[1-9])$`) // device names on Windows
)

// uniqueFold gives a name already taken, ignoring case (as file and table names do), the suffix " (2)", " (3)"...
func uniqueFold(names []string) []string { return uniqueAs("%s (%d)", names) }

// uniqueAs gives a name already taken, ignoring case, its base and a number (2, 3...) in format
func uniqueAs(format string, names []string) []string {
	used := map[string]bool{}
	out := make([]string, len(names))
	for i, base := range names {
		name := base
		for k := 2; used[strings.ToLower(name)]; k++ {
			name = fmt.Sprintf(format, base, k)
		}
		used[strings.ToLower(name)] = true
		out[i] = name
	}
	return out
}

// CSVNames gives each table or report sheet its file name "<name>.csv": the characters a file name cannot have become
// "_", and a name already taken gets " (2)", " (3)"...
func CSVNames(names []string) []string {
	out := make([]string, len(names))
	for i, n := range names {
		out[i] = strings.TrimRight(fileBad.Replace(n), " .")
		if out[i] == "" || fileReserved.MatchString(out[i]) {
			out[i] = "_" + out[i]
		}
	}
	out = uniqueFold(out)
	for i := range out {
		out[i] += ".csv"
	}
	return out
}

func tableItems(tables []string) []exportItem {
	items := make([]exportItem, len(tables))
	for i, t := range tables {
		items[i] = exportItem{name: t, query: "SELECT * FROM " + quoteIdent(t)}
	}
	return items
}

// savedSelects gives each table its SELECT for Save as: from a converted Access file a column declared REAL comes back
// as REAL (DuckDB reads DOUBLE; there it holds an Access Single); in any other file it stays DOUBLE, exact, as Python
// and Tauri. DECIMAL(p,s) and BOOLEAN come typed from the view of the file, only where every value fits
// (sqliteViews): the schema, standard 19h and 20. One query for the whole file (it was one per table, before the
// progress started)
func (m *DBManager) savedSelects(items []exportItem) {
	if m.converted == "" || m.savedSelectsOf(items, "") {
		return
	}
	// a table the file cannot describe (a view of a dropped table) fails the whole query: each one by itself, as it
	// was, so only that one loses its types
	for i := range items {
		m.savedSelectsOf(items[i:i+1], " AND m.name = "+quoteLiteral(items[i].name))
	}
}

func (m *DBManager) savedSelectsOf(items []exportItem, only string) bool {
	pragma := "SELECT m.name AS tbl, p.name AS col, p.type AS decl FROM sqlite_master m, pragma_table_info(m.name) p WHERE m.type IN ('table', 'view')" + only + " ORDER BY m.name, p.cid"
	rows, err := m.conn.Query("SELECT * FROM sqlite_query('src', " + quoteLiteral(pragma) + ")")
	if err != nil {
		return false
	}
	defer rows.Close()
	cols, cast := map[string][]string{}, map[string]bool{}
	for rows.Next() {
		var table, name, typ string
		if err := rows.Scan(&table, &name, &typ); err != nil {
			return false
		}
		col := quoteIdent(name)
		if strings.EqualFold(strings.TrimSpace(typ), "REAL") {
			col, cast[table] = "CAST("+col+" AS REAL) AS "+col, true
		}
		cols[table] = append(cols[table], col)
	}
	if rows.Err() != nil {
		return false
	}
	for i, it := range items {
		if cast[it.name] {
			items[i].query = "SELECT " + strings.Join(cols[it.name], ", ") + " FROM " + quoteIdent(it.name)
		}
	}
	return true
}

// ExportDatabase writes every table to out; format is "duckdb", "sqlite" or "xlsx"; wide: see copyDatabase
func (m *DBManager) ExportDatabase(ctx context.Context, format, out string, progress Progress, wide ...string) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	items := tableItems(m.tableList)
	m.savedSelects(items)
	return m.writeTables(ctx, items, format, out, progress, wide)
}

// ExportTable writes one table to out (see writeFile): every row, or with a search or filters only the rows the Data tab
// finds with them (the user chose "only the rows found"); by: the order of its grid (nil: the table order)
func (m *DBManager) ExportTable(ctx context.Context, table, format, out string, progress Progress, search string, filters []Filter, by *Sort, wide ...string) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	if _, err := m.validateTableName(table); err != nil {
		return Written{}, err
	}
	total, err := m.rowCount(ctx, table, search, filters...)
	if err != nil {
		return Written{}, err
	}
	where, args, err := m.tableWhere(table, filters, search)
	if err != nil {
		return Written{}, err
	}
	rowID, err := m.hasRowID(table)
	if err != nil {
		return Written{}, err
	}
	r := m.rowsOf(table, rowID)
	order, err := m.sortedBy(table, by, r.id)
	if err != nil {
		return Written{}, err
	}
	return m.writeFile(ctx, []exportItem{{name: table, query: "SELECT " + r.cols + " FROM " + r.from + where + order, args: args}}, format, out, progress, total, wide)
}

// ExportQuery writes the full result of a SQL tab query to out (see writeFile); the sheet is QueryTable, as the table of a
// SQLite or DuckDB file QueryTable. The query runs as in the SQL tab: only reads, inside a read-only transaction
// (readonly.go); that connection cannot write a database, so there the checked query runs on another one, as a subquery
// (the open file is attached read-only)
func (m *DBManager) ExportQuery(ctx context.Context, query, format, out string, progress Progress, wide ...string) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	conn, done, err := m.readOnlyConn(ctx, query)
	if err != nil {
		return Written{}, err
	}
	if format == "sqlite" || format == "duckdb" {
		it, err := resultTable(ctx, conn, query)
		done() // the pool has one connection
		if err != nil {
			return Written{}, err
		}
		return m.writeFile(ctx, []exportItem{it}, format, out, progress, 0, wide)
	}
	defer done()
	return m.writeFile(ctx, []exportItem{{name: QueryTable, query: query, on: conn}}, format, out, progress, 0, nil)
}

// QueryTable is the table of the SQL result in a SQLite or DuckDB file, and the file name the save box proposes
const QueryTable = "query"

// resultTable is the result of query as the rows of a table: of its last statement (the one the SQL tab shows), with a
// repeated column renamed (uniqueNames)
func resultTable(ctx context.Context, conn *sql.Conn, query string) (exportItem, error) {
	last, err := lastStatement(conn, query)
	if err != nil {
		return exportItem{}, err
	}
	table, err := describeForSQLite(ctx, conn, last)
	if err != nil {
		return exportItem{}, err
	}
	cols := uniqueNames(table.names)
	for i, c := range cols {
		cols[i] = quoteIdent(c)
	}
	return exportItem{name: QueryTable, query: "SELECT * FROM (" + last + "\n) AS q(" + strings.Join(cols, ", ") + ")"}, nil
}

// ExportMarked writes the marked rows of table (see markedTail) to out (see writeFile): every column, in table order
func (m *DBManager) ExportMarked(ctx context.Context, table string, marks []map[string]any, format, out string, progress Progress, wide ...string) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	r, tail, args, err := m.markedTail(table, marks)
	if err != nil {
		return Written{}, err
	}
	if tail == "" {
		return Written{}, fmt.Errorf("no marked row")
	}
	return m.writeFile(ctx, []exportItem{{name: table, query: "SELECT " + r.cols + tail, args: args}}, format, out, progress, len(marks), wide)
}

// ExportSchema writes the schema of table, or with table "" of every table, to out (format "csv" or "xlsx"): the
// columns of the Schema tab under its translated titles (Column, Type, Nullable and, of a table with a primary key,
// Primary key; the database schema starts with Table and has no key), nullability as the translated Yes/No
func (m *DBManager) ExportSchema(ctx context.Context, table, format, out string, progress Progress) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	header := []string{i18n.T("schema.table"), i18n.T("schema.column"), i18n.T("schema.type"), i18n.T("schema.nullable")}
	tables, sheet, first := m.tableList, i18n.T("tab.schema"), 0
	if table != "" {
		tables, sheet, first = []string{table}, table, 1
	}
	var rows [][]any
	for _, t := range tables {
		schema, err := m.fileSchema(t)
		if err != nil {
			return Written{}, err
		}
		hasKey := table != "" && slices.ContainsFunc(schema, func(c ColumnSchema) bool { return c.Key > 0 })
		if hasKey {
			header = append(header, i18n.T("schema.key"))
		}
		for _, c := range schema {
			row := []any{t, c.Name, c.Decl, i18n.T("schema.yes"), nil}
			if c.Null == "NO" {
				row[3] = i18n.T("schema.no")
			}
			if c.Key > 0 {
				row[4] = c.Key
			}
			rows = append(rows, row[first:len(header)])
		}
	}
	return m.writeFile(ctx, []exportItem{{name: sheet, query: valuesQuery(header[first:], rows)}}, format, out, progress, len(rows), nil)
}

// ExportTablesCSV writes every table to dir, one "<table>.csv" each (see CSVNames)
func (m *DBManager) ExportTablesCSV(ctx context.Context, dir string, progress Progress) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	return m.writeCSVFolder(ctx, dir, tableItems(m.tableList), progress)
}

// ExportSearch writes the result of the "All tables" search to an Excel file: one sheet per table of tables (the ones
// with a match) with the rows the Data tab search finds there, every column
func (m *DBManager) ExportSearch(ctx context.Context, search string, tables []string, out string, progress Progress) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return Written{}, noDatabase()
	}
	if len(tables) == 0 {
		return Written{}, fmt.Errorf("no table to export")
	}
	items := make([]exportItem, len(tables))
	for i, t := range tables {
		if _, err := m.validateTableName(t); err != nil {
			return Written{}, err
		}
		where, args, err := m.tableWhere(t, nil, search)
		if err != nil {
			return Written{}, err
		}
		items[i] = exportItem{name: t, query: "SELECT * FROM " + quoteIdent(t) + where, args: args}
	}
	return m.writeTables(ctx, items, "xlsx", out, progress, nil)
}

// renameFile is os.Rename; a test makes one rename of a folder export fail
var renameFile = os.Rename

// KeptError: the undo of a folder export could not put every old file back; they stay in Dir, told on a second line
type KeptError struct {
	Err error
	Dir string
}

func (e *KeptError) Error() string { return e.Err.Error() + KeptLine(e) }
func (e *KeptError) Unwrap() error { return e.Err }

// KeptLine is that second line ("" for another error): app.go keeps it under its own "cannot write" text
func KeptLine(err error) string {
	var kept *KeptError
	if !errors.As(err, &kept) {
		return ""
	}
	return "\n" + i18n.T("err.oldFilesKept", kept.Dir)
}

// writeCSVFolder writes one CSV per item into dir (names by CSVNames): all of them go to a private folder inside dir
// first and are moved at the end, so a cancelled or failed export leaves dir as it was
func (m *DBManager) writeCSVFolder(ctx context.Context, dir string, items []exportItem, progress Progress) (Written, error) {
	sheets := make([]string, len(items))
	for i, it := range items {
		sheets[i] = it.name
	}
	names := CSVNames(sheets)
	tmp, err := os.MkdirTemp(dir, ".mdb2sql-export-*")
	if err != nil {
		return Written{}, err
	}
	keep := false // an old file the undo could not put back is still in tmp
	defer func() {
		if !keep {
			os.RemoveAll(tmp)
		}
	}()
	for i, it := range items {
		progress(i, len(items), it.name)
		if err := m.writeCSV(ctx, filepath.Join(tmp, names[i]), it, func(int, int, string) {}, 0, &Written{}); err != nil {
			if ctx.Err() != nil {
				return Written{}, errors.New(i18n.T("err.exportCancelled"))
			}
			return Written{}, fmt.Errorf("%s: %w", it.name, err)
		}
		if ctx.Err() != nil { // a small table ends before its writer looks at the cancel
			return Written{}, errors.New(i18n.T("err.exportCancelled"))
		}
	}
	progress(len(items), len(items), "")
	var backups, moved []string
	// every step is tried; when one fails, tmp (with the old files) is kept and the error names it
	undo := func(err error) (Written, error) {
		failed := false
		for _, name := range moved {
			failed = os.Remove(filepath.Join(dir, name)) != nil || failed
		}
		for _, name := range backups {
			failed = renameFile(filepath.Join(tmp, name+".old"), filepath.Join(dir, name)) != nil || failed
		}
		if keep = failed; failed {
			return Written{}, &KeptError{err, tmp}
		}
		return Written{}, err
	}
	// a file held by another program fails here, before anything is replaced; a folder would go with tmp: not moved
	for _, name := range names {
		if st, err := os.Lstat(filepath.Join(dir, name)); err != nil || !st.Mode().IsRegular() {
			continue
		}
		if err := renameFile(filepath.Join(dir, name), filepath.Join(tmp, name+".old")); err != nil {
			return undo(err)
		}
		backups = append(backups, name)
	}
	for _, name := range names {
		if err := renameFile(filepath.Join(tmp, name), filepath.Join(dir, name)); err != nil {
			return undo(err)
		}
		moved = append(moved, name)
	}
	return Written{Path: dir, Count: len(items)}, nil
}

// writeFile writes items to out: a CSV (its only item), or a sheet (xlsx) or a table (sqlite, duckdb; wide: see
// copyDatabase) for each; it counts their rows. total: see rowProgress
func (m *DBManager) writeFile(ctx context.Context, items []exportItem, format, out string, progress Progress, total int, wide []string) (Written, error) {
	w := Written{Path: out, Rows: true}
	err := m.writeAtomically(ctx, out, func(tmp string) error {
		switch format {
		case "csv":
			return m.writeCSV(ctx, tmp, items[0], progress, total, &w)
		case "xlsx":
			return m.writeXLSX(ctx, tmp, items, progress, total, &w)
		case "sqlite", "duckdb":
			return copyDatabase(ctx, m.conn, format, tmp, items, progress, wide, &w)
		}
		return fmt.Errorf("unknown export format %q", format)
	})
	if err != nil {
		return Written{}, err
	}
	return w, nil
}

// writeTables is writeFile of whole tables or of a report with one sheet or table per table: it counts the tables
func (m *DBManager) writeTables(ctx context.Context, items []exportItem, format, out string, progress Progress, wide []string) (Written, error) {
	w, err := m.writeFile(ctx, items, format, out, progress, 0, wide)
	if err == nil {
		w.Count, w.Rows = len(items), false
	}
	return w, err
}

// SaveConverted copies the SQLite file an Access file was converted to (File > Save as SQLite); the database stays
// open on the temporary file
func (m *DBManager) SaveConverted(ctx context.Context, out string) (Written, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.converted == "" {
		return Written{}, fmt.Errorf("no converted file")
	}
	if err := m.writeAtomically(ctx, out, func(tmp string) error { return copyFile(ctx, m.converted, tmp) }); err != nil {
		return Written{}, err
	}
	return Written{Path: out, Count: len(m.tableList)}, nil
}

// SamePath tells whether two paths name the same file by their text: on Windows without case and with / as \
// (filepath.Clean), elsewhere exact, as Python, Rust and Zig (review 16/12: on Linux /d/A.db was the open /d/a.db)
func SamePath(a, b string) bool {
	a, b = filepath.Clean(a), filepath.Clean(b)
	if runtime.GOOS == "windows" {
		return strings.EqualFold(a, b)
	}
	return a == b
}

func (m *DBManager) writeAtomically(ctx context.Context, out string, write func(tmp string) error) error {
	// never over the open file, nor over the temporary SQLite an Access file is read from
	if same, _ := filepath.Abs(out); m.currentDB != "" && (SamePath(same, m.currentDB) || (m.converted != "" && SamePath(same, m.converted))) {
		return errors.New(i18n.T("err.exportOverOpen"))
	}
	// a folder of our own (unique name, same disk as the target): a user file named "x.partial.csv" is never
	// overwritten or deleted, and the .wal/-journal side files of the engines stay inside it
	dir, err := os.MkdirTemp(filepath.Dir(out), ".mdb2sql-export-*")
	if err != nil {
		return err
	}
	defer os.RemoveAll(dir)
	tmp := filepath.Join(dir, filepath.Base(out))
	err = write(tmp)
	if err == nil {
		err = ctx.Err() // Cancel while the last bytes were written
	}
	if errors.Is(err, context.Canceled) {
		return errors.New(i18n.T("err.exportCancelled"))
	}
	if err != nil {
		return err
	}
	// Rename replaces the old target in one step (MoveFileEx REPLACE_EXISTING); if it fails the old target stays
	return os.Rename(tmp, out)
}

// sqliteColumn gives the declared SQLite type of a DuckDB column and the expression that writes it (the conversion of
// Access and Save as SQLite). The type is the column's (standard 20): the declared name carries the nature of the
// number and the values go as they are, no cast that changes it (DuckDB reads DATETIME as TIMESTAMP and a declared
// DECIMAL as DOUBLE; Save as reads DECIMAL and BOOLEAN back by that name, savedSelect).
func sqliteColumn(name, duckType string) (decl, expr string) {
	col := quoteIdent(name)
	t := strings.ToUpper(duckType)
	switch t {
	case "BOOLEAN", "DOUBLE", "DATE", "BLOB":
		return t, col
	case "TINYINT", "SMALLINT", "INTEGER", "BIGINT", "UTINYINT", "USMALLINT", "UINTEGER":
		return "INTEGER", col
	case "FLOAT", "REAL":
		// through text: Access Single 0.1 must stay 0.1, not 0.10000000149011612
		return "REAL", "CAST(CAST(" + col + " AS VARCHAR) AS DOUBLE)"
	case "HUGEINT", "UBIGINT", "UHUGEINT":
		// an integer column; a value beyond SQLite's 64 bits is asked about first (copySQLiteTable)
		return "INTEGER", col
	case "TIMESTAMP", "TIMESTAMP_S", "TIMESTAMP_MS", "TIMESTAMP_NS":
		return "DATETIME", col
	}
	if strings.HasPrefix(t, "DECIMAL(") {
		// a whole DECIMAL (Access Numeric(p,0)) is an integer: DuckDB reads a declared DECIMAL back as
		// DOUBLE and an INTEGER as BIGINT (standard 19a); up to 18 digits it fits SQLite's 64-bit integer
		var p, s int
		if _, err := fmt.Sscanf(t, "DECIMAL(%d,%d)", &p, &s); err == nil && s == 0 && p <= 18 {
			return "INTEGER", col
		}
		// with places (Currency DECIMAL(19,4), Numeric(p,s)) or wider: declared as it is
		return t, col
	}
	// VARCHAR, UUID, TIME, lists...: text keeps every character
	return "TEXT", "CAST(" + col + " AS VARCHAR)"
}

// the ends of SQLite's 64-bit integer
const (
	maxInt64 = "9223372036854775807"
	minInt64 = "-9223372036854775808"
)

// WideColumn is a column with integers SQLite cannot hold: how many, the one farthest past the limit and that limit
type WideColumn struct {
	Table  string `json:"table"`
	Column string `json:"column"`
	Count  int    `json:"count"`
	Value  string `json:"value"`
	Limit  string `json:"limit"`
}

// WideIntegers: nothing was written; the user chooses and the save runs again with wide = "limit" (the largest value
// SQLite accepts) or "text" (the whole column as exact text) (owner 28/12)
type WideIntegers struct{ Columns []WideColumn }

func (e *WideIntegers) Error() string { return fmt.Sprintf("integers beyond 64 bits: %v", e.Columns) }

// beyondInt64 gives the columns of names (HUGEINT, UHUGEINT, UBIGINT) with some value beyond 64 bits
func beyondInt64(ctx context.Context, conn *sql.Conn, it exportItem, names []string) ([]WideColumn, error) {
	if len(names) == 0 {
		return nil, nil
	}
	exprs := make([]string, len(names))
	found, ptrs := make([]WideColumn, len(names)), []any{}
	for i, name := range names {
		exprs[i] = fmt.Sprintf("count(%[1]s) FILTER (WHERE TRY_CAST(%[1]s AS BIGINT) IS NULL), coalesce(CAST(CASE WHEN max(%[1]s) > %[2]s THEN max(%[1]s) ELSE min(%[1]s) END AS VARCHAR), '')",
			quoteIdent(name), maxInt64)
		found[i] = WideColumn{Table: it.name, Column: name, Limit: maxInt64}
		ptrs = append(ptrs, &found[i].Count, &found[i].Value)
	}
	if err := conn.QueryRowContext(ctx, "SELECT "+strings.Join(exprs, ", ")+" FROM ("+it.query+")", it.args...).Scan(ptrs...); err != nil {
		return nil, err
	}
	for i := range found {
		if strings.HasPrefix(found[i].Value, "-") {
			found[i].Limit = minInt64
		}
	}
	return slices.DeleteFunc(found, func(c WideColumn) bool { return c.Count == 0 }), nil
}

// sqliteTable is how a query goes into a SQLite table: per column its name, its "name TYPE" and the expression that writes
// it; big are the columns HUGEINT, UHUGEINT and UBIGINT
type sqliteTable struct{ names, defs, exprs, big []string }

func describeForSQLite(ctx context.Context, conn *sql.Conn, query string, args ...any) (t sqliteTable, err error) {
	rows, err := conn.QueryContext(ctx, "SELECT column_name, column_type FROM (DESCRIBE "+query+"\n)", args...)
	if err != nil {
		return t, err
	}
	defer rows.Close()
	for rows.Next() {
		var name, typ string
		if err := rows.Scan(&name, &typ); err != nil {
			return t, err
		}
		decl, expr := sqliteColumn(name, typ)
		t.names, t.defs, t.exprs = append(t.names, name), append(t.defs, quoteIdent(name)+" "+decl), append(t.exprs, expr)
		if slices.Contains([]string{"HUGEINT", "UHUGEINT", "UBIGINT"}, typ) {
			t.big = append(t.big, name)
		}
	}
	return t, rows.Err()
}

// choose writes the columns with integers beyond 64 bits as the user chose: "limit" or the exact text
func (t *sqliteTable) choose(beyond []WideColumn, choice string) {
	for _, c := range beyond {
		i, col := slices.Index(t.names, c.Column), quoteIdent(c.Column)
		if choice == "limit" {
			t.exprs[i] = fmt.Sprintf("coalesce(TRY_CAST(%[1]s AS BIGINT), CASE WHEN %[1]s > 0 THEN %[2]s WHEN %[1]s < 0 THEN %[3]s END)", col, maxInt64, minInt64)
			continue
		}
		decl, expr := sqliteColumn(c.Column, "VARCHAR")
		t.defs[i], t.exprs[i] = col+" "+decl, expr
	}
}

// copySQLiteTable creates the table in the attached SQLite file with typed columns (raw DDL through sqlite_query,
// because DuckDB's own CREATE TABLE would declare only BIGINT/DOUBLE/VARCHAR/BLOB) and inserts the rows. With integers
// beyond 64 bits in this table or an earlier one and no choice for them (wide), it only adds its columns to asked (nil
// result)
func copySQLiteTable(ctx context.Context, conn *sql.Conn, it exportItem, wide []string, asked *WideIntegers) (sql.Result, error) {
	table, err := describeForSQLite(ctx, conn, it.query, it.args...)
	if err != nil {
		return nil, err
	}
	beyond, err := beyondInt64(ctx, conn, it, table.big)
	if err != nil {
		return nil, err
	}
	if len(wide) > 0 {
		table.choose(beyond, wide[0])
	} else if asked.Columns = append(asked.Columns, beyond...); len(asked.Columns) > 0 {
		return nil, nil
	}
	if err := createSQLiteTable(ctx, conn, it.name, table.defs); err != nil {
		return nil, err
	}
	return conn.ExecContext(ctx, fmt.Sprintf("INSERT INTO "+outDB+".%s SELECT %s FROM (%s)",
		quoteIdent(it.name), strings.Join(table.exprs, ", "), it.query), it.args...)
}

// createSQLiteTable creates table in the attached SQLite file mdb2sql_out with defs ("name TYPE") as SQLite declares them
func createSQLiteTable(ctx context.Context, conn *sql.Conn, table string, defs []string) error {
	ddl := fmt.Sprintf("CREATE TABLE %s (%s)", quoteIdent(table), strings.Join(defs, ", "))
	_, err := conn.ExecContext(ctx, "CALL sqlite_query('"+outDB+"', "+quoteLiteral(ddl)+")")
	return err
}

// copyDatabase attaches the target file and copies each item (two names that differ only in case: uniqueFold): DuckDB with
// CREATE TABLE AS, SQLite typed (wide: the choice for the integers SQLite cannot hold; empty: they stop it with
// WideIntegers, every column of the file in it)
func copyDatabase(ctx context.Context, db *sql.DB, format, path string, items []exportItem, progress Progress, wide []string, w *Written) error {
	conn, err := db.Conn(ctx)
	if err != nil {
		return err
	}
	defer conn.Close()
	names := make([]string, len(items))
	for i, it := range items {
		names[i] = it.name
	}
	names = uniqueFold(names)
	return intoFile(ctx, conn, format, path, func() error {
		asked := &WideIntegers{}
		for i, it := range items {
			it.name = names[i]
			progress(i, len(items), it.name)
			var res sql.Result
			var err error
			if format == "sqlite" {
				res, err = copySQLiteTable(ctx, conn, it, wide, asked)
			} else {
				res, err = conn.ExecContext(ctx, fmt.Sprintf("CREATE TABLE "+outDB+".%s AS %s", quoteIdent(it.name), it.query), it.args...)
			}
			if err != nil {
				return fmt.Errorf("%s: %w", it.name, err)
			}
			if res != nil {
				n, _ := res.RowsAffected()
				w.Count += int(n)
			}
		}
		if len(asked.Columns) > 0 {
			return asked
		}
		progress(len(items), len(items), "")
		return nil
	})
}

// outDB is the name the output file is attached under while an export writes into it (intoFile)
const outDB = "mdb2sql_out"

// intoFile attaches the file path to conn as outDB, runs fill (which writes into it on conn) and detaches it
func intoFile(ctx context.Context, conn *sql.Conn, format, path string, fill func() error) error {
	attach := "ATTACH " + quoteLiteral(path) + " AS " + outDB
	if format == "sqlite" {
		ext, err := sqliteExtension()
		if err != nil {
			return err
		}
		if _, err := conn.ExecContext(ctx, "LOAD "+quoteLiteral(ext)); err != nil {
			return err
		}
		attach += " (TYPE sqlite)"
	}
	if _, err := conn.ExecContext(ctx, attach); err != nil {
		return err
	}
	// on error the file must still be closed before it is deleted
	defer conn.ExecContext(context.Background(), "DETACH DATABASE IF EXISTS "+outDB)
	if format == "sqlite" {
		// every table in one transaction: one commit for the file, not one per table (the sqlite extension runs
		// sqlite_query inside a transaction, so PRAGMA synchronous/journal_mode cannot be changed from here)
		if _, err := conn.ExecContext(ctx, "BEGIN TRANSACTION"); err != nil {
			return err
		}
		defer conn.ExecContext(context.Background(), "ROLLBACK") // no-op after COMMIT
	}
	if err := fill(); err != nil {
		return err
	}
	if format == "sqlite" {
		if _, err := conn.ExecContext(ctx, "COMMIT"); err != nil {
			return err
		}
	}
	_, err := conn.ExecContext(ctx, "DETACH DATABASE "+outDB)
	return err
}

// rowProgress reports rows when one table is exported (total 0 = unknown) and checks for cancel
func rowProgress(ctx context.Context, progress Progress, label string, total int) func(n int) error {
	return func(n int) error {
		if n%5000 != 0 {
			return nil
		}
		progress(n, total, label)
		return ctx.Err()
	}
}

func (m *DBManager) writeCSV(ctx context.Context, path string, it exportItem, progress Progress, total int, written *Written) error {
	rows, err := m.queryerOf(it).QueryContext(ctx, it.query, it.args...)
	if err != nil {
		return err
	}
	defer rows.Close()
	cols, err := rows.Columns()
	if err != nil {
		return err
	}
	uuids := uuidColumns(rows)
	f, err := os.Create(path)
	if err != nil {
		return err
	}
	defer f.Close()
	bw := bufio.NewWriter(f)
	bw.WriteString("\xEF\xBB\xBF") // BOM: Excel then reads the file as UTF-8
	var line bytes.Buffer
	w := csv.NewWriter(&line) // its UseCRLF would also change the breaks inside a cell
	write := func(record []string) error {
		line.Reset()
		if err := w.Write(record); err != nil {
			return err
		}
		w.Flush()
		text := bytes.TrimSuffix(line.Bytes(), []byte("\n"))
		if len(text) == 0 {
			text = []byte(`""`) // the only cell, empty: programs that read a CSV skip a blank line
		}
		bw.Write(text)
		_, err := bw.WriteString("\r\n")
		return err
	}
	if err := write(cols); err != nil {
		return err
	}
	values, ptrs := scanTargets(len(cols))
	record := make([]string, len(cols))
	onRow := rowProgress(ctx, progress, it.name, total)
	for n := 1; rows.Next(); n++ {
		if err := rows.Scan(ptrs...); err != nil {
			return err
		}
		fixUUIDs(values, uuids)
		for i, v := range values {
			record[i] = cellString(v)
		}
		if err := write(record); err != nil {
			return err
		}
		written.Count++
		if err := onRow(n); err != nil {
			return err
		}
	}
	if err := rows.Err(); err != nil {
		return err
	}
	if err := bw.Flush(); err != nil {
		return err
	}
	return f.Close()
}

func scanTargets(n int) ([]any, []any) {
	values := make([]any, n)
	ptrs := make([]any, n)
	for i := range values {
		ptrs[i] = &values[i]
	}
	return values, ptrs
}

// writeXLSX writes one sheet per item (more when an item has more rows than an Excel sheet holds)
func (m *DBManager) writeXLSX(ctx context.Context, path string, items []exportItem, progress Progress, total int, w *Written) error {
	f := excelize.NewFile()
	defer f.Close()
	used := map[string]bool{}
	first := true
	for i, it := range items {
		onRow := func(int) error { return ctx.Err() }
		if len(items) == 1 {
			onRow = rowProgress(ctx, progress, it.name, total)
		} else {
			progress(i, len(items), it.name)
		}
		if err := m.writeSheets(ctx, f, used, &first, it, onRow, w); err != nil {
			return fmt.Errorf("%s: %w", it.name, err)
		}
	}
	if len(items) > 1 {
		progress(len(items), len(items), "")
	}
	return f.SaveAs(path)
}

func (m *DBManager) writeSheets(ctx context.Context, f *excelize.File, used map[string]bool, first *bool, it exportItem, onRow func(int) error, w *Written) error {
	// counted and measured before the rows are read, on their own connection: the pool has one connection (openMemory)
	// and a SQL tab result has its read-only one. A query that cannot be counted (EXPLAIN) fails in the parser, which
	// leaves the read-only transaction usable (TestSQLTabIsReadOnly exports one)
	q := m.queryerOf(it)
	total, longest := xlsxMeasure(ctx, q, it) // row count for the sheet dimension; unknown (-1) if it cannot be counted
	rows, err := q.QueryContext(ctx, it.query, it.args...)
	if err != nil {
		return err
	}
	defer rows.Close()
	cols, err := rows.Columns()
	if err != nil {
		return err
	}
	widths := xlsxWidths(cols, longest)
	uuids := uuidColumns(rows)
	header := make([]any, len(cols))
	for i, c := range cols {
		header[i] = c
	}
	var sw *excelize.StreamWriter
	part, line := 0, 0 // line = last written sheet row
	newSheet := func() error {
		if sw != nil {
			if err := sw.Flush(); err != nil {
				return err
			}
		}
		part++
		name := SheetName(it.name, part, used)
		if *first {
			if err := f.SetSheetName("Sheet1", name); err != nil {
				return err
			}
			*first = false
		} else if _, err := f.NewSheet(name); err != nil {
			return err
		}
		// the stream writer leaves <dimension ref="A1">; openpyxl read-only (and so pandas) would then see one cell
		if total >= 0 {
			last, _ := excelize.CoordinatesToCellName(max(len(cols), 1), min(total-(part-1)*MaxExcelDataRows, MaxExcelDataRows)+1)
			if err := f.SetSheetDimension(name, "A1:"+last); err != nil {
				return err
			}
		}
		if sw, err = f.NewStreamWriter(name); err != nil {
			return err
		}
		for i, w := range widths { // before the first row: the stream writer takes widths only then
			if err := sw.SetColWidth(i+1, i+1, w); err != nil {
				return err
			}
		}
		line = 1
		return sw.SetRow("A1", header)
	}
	if err := newSheet(); err != nil {
		return err
	}
	values, ptrs := scanTargets(len(cols))
	cells := make([]any, len(cols))
	for n := 1; rows.Next(); n++ {
		if line > MaxExcelDataRows {
			if err := newSheet(); err != nil {
				return err
			}
		}
		if err := rows.Scan(ptrs...); err != nil {
			return err
		}
		fixUUIDs(values, uuids)
		for i, v := range values {
			cells[i] = xlsxValue(v)
			if s, ok := cells[i].(string); ok && len(s) > maxCellText { // bytes: never fewer than the UTF-16 units
				if cut := truncUTF16(s, maxCellText); cut != s {
					cells[i] = cut
					w.Cut++
				}
			}
		}
		w.Count++
		line++
		cell, _ := excelize.CoordinatesToCellName(1, line)
		if err := sw.SetRow(cell, cells); err != nil {
			return err
		}
		if err := onRow(n); err != nil {
			return err
		}
	}
	if err := rows.Err(); err != nil {
		return err
	}
	return sw.Flush()
}

// xlsxMeasure: the row count of a sheet (-1 if it cannot be counted) and the longest text of each column (nil if it
// cannot be measured), in ONE query on q (they were three, and preparing each one is what costs on a SQLite file).
// COLUMNS(*) takes the columns by position, so a result that repeats a name is measured too
func xlsxMeasure(ctx context.Context, q queryer, it exportItem) (int, []int64) {
	inner := strings.TrimRight(strings.TrimSpace(it.query), "; \t\r\n")
	total := -1
	rows, err := q.QueryContext(ctx, "SELECT count(*), coalesce(max(length(CAST(COLUMNS(*) AS VARCHAR))), 0) FROM ("+inner+")", it.args...)
	if err == nil {
		names, _ := rows.Columns()
		longest := make([]int64, max(len(names)-1, 0))
		ptrs := []any{&total}
		for i := range longest {
			ptrs = append(ptrs, &longest[i])
		}
		ok := len(longest) > 0 && rows.Next() && rows.Scan(ptrs...) == nil
		rows.Close() // before the count below: the pool has one connection
		if ok {
			return total, longest
		}
	}
	// what cannot be measured still gets its row count, when it has one
	if err := q.QueryRowContext(ctx, "SELECT count(*) FROM ("+inner+")", it.args...).Scan(&total); err != nil {
		return -1, nil
	}
	return total, nil
}

// xlsxWidths: the width of each column of a sheet, fitted to the longest text of its title and cells (best fit,
// standard 19g), between 8 and 60 characters; nil (Excel's default) if the result was not measured
func xlsxWidths(cols []string, longest []int64) []float64 {
	if len(longest) != len(cols) {
		return nil
	}
	widths := make([]float64, len(cols))
	for i, c := range cols {
		n := max(longest[i], int64(utf8.RuneCountInString(c)))
		widths[i] = min(max(float64(n)+2, 8), 60)
	}
	return widths
}

// xlsxValue keeps numbers, booleans and dates as Excel values; the rest becomes text
func xlsxValue(v any) any {
	if s, ok := nonFiniteText(v); ok {
		return s
	}
	switch x := v.(type) {
	case duckdb.Decimal:
		return x.Float64()
	case []byte:
		return cellString(x)
	case time.Time:
		if x.Year() < 1900 { // before Excel's first date
			return cellString(x)
		}
	case nil, bool, string, int8, int16, int32, int64, uint8, uint16, uint32, uint64, int, uint, float64, float32:
	default:
		return cellString(v)
	}
	return v
}
