// Gerenciador de conexoes DuckDB em Go - carrega bancos, lista tabelas, executa queries
// !T: Core database manager handling DuckDB connections, query execution and schema inspection

package backend

import (
	"bytes"
	"context"
	"database/sql"
	"database/sql/driver"
	"errors"
	"fmt"
	"maps"
	"math"
	"math/big"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"
	"unicode/utf8"

	"mdb2sql/i18n"

	"github.com/duckdb/duckdb-go/v2"
)

// Struct que gerencia acesso aos bancos DuckDB - conectar, listar tabelas, queries
// !T: Every format ends up in one in-memory DuckDB: DuckDB/SQLite files attached read-only as "src", Access imported
type DBManager struct {
	// every read (query, count, "All tables" search, export) holds mu.RLock for its whole run and Open/Close change
	// the connection under mu.Lock: they wait for the reads, so none meets a closed or another file's connection
	mu        sync.RWMutex
	conn      *sql.DB // !T: Standard sql.DB interface from database/sql
	currentDB string
	source    string // reader used: DuckDB, SQLite, Access ODBC or mdbtools
	converted string // Access only: the SQLite file it was converted to, which is what conn reads
	tableSet  map[string]struct{}
	tableList []string
	// read once per table of the open file (attached read-only): its columns and that it has a rowid. Asking the
	// engine again for every table was almost half of an Advanced Search over a file with many tables
	schemas, rowIDs, inFile sync.Map          // inFile: the columns as the SQLite file declares them (fileSchema)
	keyed                   map[string]string // the keyed SELECT of each table of a typed SQLite file with a rowid (sqliteViews)
	// a SQLite view that cannot be read (its table was dropped) -> its error: listed without a count, as Tauri, and
	// only opening it fails (412: the whole file did not open)
	broken map[string]string
}

// Progress reports long work (Access import, export): done of total steps; label = current table
type Progress func(done, total int, label string)

// Readers shown in the status bar
const (
	SourceDuckDB   = "DuckDB"
	SourceSQLite   = "SQLite"
	SourceODBC     = "Access ODBC"
	SourceMdbtools = "mdbtools"
)

// Cria novo DBManager sem conectar - conexao sera feita com Connect()
// !T: Factory function returning unconnected DBManager, lazy initialization pattern
func NewDBManager() *DBManager {
	return &DBManager{}
}

// Connect abre o arquivo sem progresso nem cancelamento (testes e chamadas simples)
func (m *DBManager) Connect(dbPath string) error {
	return m.Open(context.Background(), dbPath, nil)
}

// Prepared is a file opened beside the one open now, which keeps answering: Switch makes it the open file, Discard
// gives it up (1.5.1: a cancelled or failed opening leaves the open file on the screen, as the other versions)
type Prepared struct {
	conn                    *sql.DB
	path, source, converted string
	Tables                  []string
	keyed                   map[string]string
	broken                  map[string]string // a SQLite view over a dropped table -> its error (412)
}

// Open abre dbPath e, so se abriu, troca o banco anterior por ele
func (m *DBManager) Open(ctx context.Context, dbPath string, progress Progress) error {
	p, err := Prepare(ctx, dbPath, progress)
	if err == nil {
		m.Switch(p)
	}
	return err
}

// Discard closes a prepared file nobody switched to; the SQLite converted for it goes too
func (p *Prepared) Discard() {
	p.conn.Close()
	RemoveConverted(p.converted)
}

// Switch closes the file open now (it waits for its reads) and makes p the open file
func (m *DBManager) Switch(p *Prepared) {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.close() // also forgets the columns kept for the file that goes
	m.conn, m.currentDB, m.source, m.converted, m.tableList, m.keyed, m.broken = p.conn, p.path, p.source, p.converted, p.Tables, p.keyed, p.broken
	m.tableSet = make(map[string]struct{}, len(p.Tables)) // table names are validated against it, no query per call
	for _, t := range p.Tables {
		m.tableSet[t] = struct{}{}
	}
}

// Prepare abre dbPath pelo leitor do formato, sem mexer no banco aberto; Access e convertido para SQLite antes
func Prepare(ctx context.Context, dbPath string, progress Progress) (*Prepared, error) {
	if progress == nil {
		progress = func(int, int, string) {}
	}
	var a *attached
	var source, converted string
	var err error
	switch fileKind(dbPath) {
	case "access":
		if converted, source, err = openAccess(ctx, dbPath, progress); err == nil {
			a, err = openAttached(converted, true)
		}
	case "sqlite":
		a, err = openAttached(dbPath, true)
		source = SourceSQLite
	default:
		a, err = openAttached(dbPath, false)
		source = SourceDuckDB
	}
	if err == nil {
		// attached files are only opened here, by the connection setup
		if err = a.db.PingContext(ctx); err != nil {
			a.db.Close()
		}
	}
	if err == nil && a.tables == nil {
		if a.tables, err = listTables(a.db); err != nil {
			a.db.Close()
		}
	}
	if err != nil {
		RemoveConverted(converted)
		return nil, err
	}
	return &Prepared{a.db, dbPath, source, converted, a.tables, a.keyed, a.broken}, nil
}

// Source returns the reader used for the open file ("" when nothing is open)
func (m *DBManager) Source() string {
	m.mu.RLock()
	defer m.mu.RUnlock()
	return m.source
}

// Converted is the SQLite file an Access file was converted to ("" for other files); the caller owns it: Close
// does not delete it (app.go removes it when the file is left)
func (m *DBManager) Converted() string {
	m.mu.RLock()
	defer m.mu.RUnlock()
	return m.converted
}

// Path is the file given to Open ("" when nothing is open)
func (m *DBManager) Path() string {
	m.mu.RLock()
	defer m.mu.RUnlock()
	return m.currentDB
}

// fileKind: Access by extension; SQLite by its file header (a .db may be either); otherwise DuckDB
func fileKind(path string) string {
	switch strings.ToLower(filepath.Ext(path)) {
	case ".mdb", ".accdb":
		return "access"
	}
	f, err := os.Open(path)
	if err != nil {
		return "duckdb" // the open error is reported by DuckDB
	}
	defer f.Close()
	head := make([]byte, 16)
	if n, _ := f.Read(head); n == 16 && bytes.Equal(head, []byte("SQLite format 3\x00")) {
		return "sqlite"
	}
	return "duckdb"
}

// openAttached attaches the file read-only as "src" in an in-memory DuckDB, so exports can ATTACH writable files
func openAttached(path string, sqlite bool) (*attached, error) {
	var setup []string
	attach := "ATTACH IF NOT EXISTS " + quoteLiteral(path) + " AS src (READ_ONLY)"
	if sqlite {
		ext, err := sqliteExtension()
		if err != nil {
			return nil, err
		}
		setup = append(setup, "LOAD "+quoteLiteral(ext))
		attach = "ATTACH IF NOT EXISTS " + quoteLiteral(path) + " AS src (TYPE sqlite, READ_ONLY)"
		if a, err := typedSQLite(append(setup, attach)); a != nil || err != nil {
			return a, err
		}
	}
	db, err := openMemory(append(setup, attach, "USE src")...)
	if err != nil {
		return nil, err
	}
	return &attached{db: db}, nil
}

// typedSQLite reads a SQLite file as Python does when a column is declared DECIMAL(p,s) or BOOLEAN (DuckDB reads DOUBLE
// and BIGINT) or the file has a view (DuckDB does not list its columns): one view per table and view, in memory, with
// those columns cast to the declared type, and the keyed SELECTs (sqliteViews). nil: none needed, the tables are read
// directly (USE src)
func typedSQLite(setup []string) (*attached, error) {
	db, err := openMemory(setup...)
	if err != nil {
		return nil, err
	}
	views, keyed, tables, broken, err := sqliteViews(db)
	if err == nil && len(views)+len(broken) > 0 {
		// one transaction, as Python: 287 single CREATE VIEW took 1.5 s on a 287-table file, one transaction 0.3 s
		if _, err = db.Exec("BEGIN; " + strings.Join(views, "; ") + "; COMMIT"); err == nil {
			return &attached{db, keyed, tables, broken}, nil
		}
	}
	db.Close()
	return nil, err
}

// attached is the file opened by openAttached: tables is set only when SHOW TABLES cannot list them (a SQLite view
// over a dropped table, in broken with its error)
type attached struct {
	db     *sql.DB
	keyed  map[string]string
	tables []string
	broken map[string]string
}

// sqliteViews: the CREATE VIEW of every table and view of the SQLite file attached as src, or none when no column
// needs a cast and the file has no view. keyed: per table with a rowid (not WITHOUT ROWID, not a view, no column named
// mdb2sql_id), the SELECT of its view with that rowid first as mdb2sql_id: the view has none, the marks need it. A column keeps
// its declared DECIMAL/BOOLEAN only when every value fits (SQLite does not enforce it): one query per such table, and
// one in DuckDB for the decimal part of its DECIMAL columns (the SQLite inside the extension rounds differently from
// run to run)
func sqliteViews(db *sql.DB) ([]string, map[string]string, []string, map[string]string, error) {
	cols, err := sqliteColumns(db, nil)
	var broken map[string]string
	if err != nil {
		// a view over a dropped table fails the whole query (412: the file did not open; Tauri opens it): find the
		// views that cannot be read, read the rest without them
		if broken = brokenViews(db); len(broken) == 0 {
			return nil, nil, nil, nil, err
		}
		if cols, err = sqliteColumns(db, broken); err != nil {
			return nil, nil, nil, nil, err
		}
	}
	var names []string
	exprs, casts, flags, checks := map[string][]string{}, map[string][]string{}, map[string][]string{}, map[string][]string{}
	rowID, keyName, first, needed := map[string]bool{}, map[string]bool{}, map[string]string{}, len(broken) > 0
	for _, c := range cols {
		table, col, declared, hasRowID := c.table, c.col, c.declared, c.hasRowID
		if exprs[table] == nil {
			names, first[table] = append(names, table), quoteIdent(col)
		}
		cast, flag, check := columnCast(col, declared)
		exprs[table], casts[table], rowID[table] = append(exprs[table], quoteIdent(col)), append(casts[table], cast), hasRowID
		// a column named as the row key: no keyed SELECT, the table reads as a view does
		keyName[table] = keyName[table] || strings.EqualFold(col, "mdb2sql_id")
		if flag != "" {
			flags[table], checks[table] = append(flags[table], flag), append(checks[table], check)
		}
		// a table without rowid too: the engine takes its rowid and only fails when the rows are read; a view has none
		needed = needed || !hasRowID
	}
	for _, name := range names {
		if len(flags[name]) == 0 {
			continue
		}
		q := "SELECT " + strings.Join(flags[name], ", ") + " FROM " + quoteIdent(name)
		misfit, err := flagRow(db, "SELECT * FROM sqlite_query('src', "+quoteLiteral(q)+")", len(flags[name]))
		if err != nil {
			continue // it fails when it runs (a view with bad data): its columns read without the cast, the open goes on
		}
		var second []string
		var at []int
		for f, check := range checks[name] {
			if check != "" && misfit[f].Int64 != 1 {
				second, at = append(second, check), append(at, f)
			}
		}
		if len(second) > 0 {
			got, err := flagRow(db, "SELECT "+strings.Join(second, ", ")+" FROM src."+quoteIdent(name), len(second))
			for k, f := range at {
				if err != nil || got[k].Int64 == 1 { // a failing query: no DECIMAL column of it fits, the open goes on
					misfit[f].Int64 = 1
				}
			}
		}
		for i, f := 0, 0; i < len(casts[name]); i++ {
			if casts[name][i] == "" {
				continue
			}
			if misfit[f].Int64 != 1 { // NULL: an empty table fits
				exprs[name][i], needed = casts[name][i], true
			}
			f++
		}
	}
	if !needed {
		return nil, nil, nil, nil, nil
	}
	keyed, views := map[string]string{}, make([]string, len(names))
	for i, name := range names {
		sel, from := strings.Join(exprs[name], ", "), " FROM src."+quoteIdent(name)
		if rowID[name] && !keyName[name] {
			keyed[name] = "SELECT rowid AS mdb2sql_id, " + sel + from
		}
		if !rowID[name] { // always true, but the engine then counts the rows by a column: it asked for the rowid and failed
			from += " WHERE (" + first[name] + " IS NULL) IS NOT NULL"
		}
		views[i] = "CREATE VIEW " + quoteIdent(name) + " AS SELECT " + sel + from
	}
	var tables []string // only with a view that cannot be read: SHOW TABLES reads the attached file and fails on it
	if len(broken) > 0 {
		tables = append(names, slices.Collect(maps.Keys(broken))...)
		slices.Sort(tables)
	}
	return views, keyed, tables, broken, nil
}

// sqliteField is one column of a table or view of the attached SQLite file
type sqliteField struct {
	table, col, declared, null string // null: YES or NO
	hasRowID                   bool
	key                        int // the position in the primary key, 0 = not in it
}

// sqliteColumns reads every column of the tables and views of the attached SQLite file in one query, without skip
func sqliteColumns(db *sql.DB, skip map[string]string) ([]sqliteField, error) {
	q := `SELECT m.name AS tbl, p.name AS col, p.type AS decl,
		m.type = 'table' AND upper(m.sql) NOT LIKE '%WITHOUT ROWID%' AS has_rowid, iif(p."notnull", 'NO', 'YES') AS accepts_null, p.pk
		FROM sqlite_master m, pragma_table_info(m.name) p
		WHERE m.type IN ('table', 'view') AND m.name NOT LIKE 'sqlite~_%' ESCAPE '~'`
	for name := range skip {
		q += " AND m.name <> " + quoteLiteral(name)
	}
	// the SQLite text goes as a bound value: the names in it are literals of the file (Sonar S2077)
	rows, err := db.Query("SELECT * FROM sqlite_query('src', ?)", q+" ORDER BY m.name, p.cid")
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var cols []sqliteField
	for rows.Next() {
		var c sqliteField
		if err := rows.Scan(&c.table, &c.col, &c.declared, &c.hasRowID, &c.null, &c.key); err != nil {
			return nil, err
		}
		cols = append(cols, c)
	}
	return cols, rows.Err()
}

// brokenViews: the views of the attached SQLite file whose columns cannot be read (the table under them was
// dropped), with the error of each
func brokenViews(db *sql.DB) map[string]string {
	rows, err := db.Query("SELECT name FROM sqlite_query('src', 'SELECT name FROM sqlite_master WHERE type = ''view''')")
	if err != nil {
		return nil
	}
	var views []string
	for rows.Next() {
		var name string
		if rows.Scan(&name) == nil {
			views = append(views, name)
		}
	}
	rows.Close()
	broken := map[string]string{}
	for _, name := range views {
		q := "SELECT count(*) FROM pragma_table_info(" + quoteLiteral(name) + ")" // the name itself: quoted it is not found (0 rows, no error)
		var n int
		if err := db.QueryRow("SELECT * FROM sqlite_query('src', ?)", q).Scan(&n); err != nil {
			broken[name] = err.Error()
		}
	}
	return broken
}

var (
	// DECIMAL(p) is DECIMAL(p,0), as Tauri: a missing s is "", which Atoi reads as 0
	declaredDecimal = regexp.MustCompile(`(?i)^\s*(?:DECIMAL|NUMERIC)\s*\(\s*(\d+)\s*(?:,\s*(\d+)\s*)?\)\s*$`)
	declaredBoolean = regexp.MustCompile(`(?i)^\s*BOOL(?:EAN)?\s*$`)
)

// flagRow runs q, which gives one row of n flags (NULL: an empty table)
func flagRow(db *sql.DB, q string, n int) ([]sql.NullInt64, error) {
	flags, ptrs := make([]sql.NullInt64, n), make([]any, n)
	for i := range flags {
		ptrs[i] = &flags[i]
	}
	return flags, db.QueryRow(q).Scan(ptrs...)
}

// columnCast: for a SQLite column declared DECIMAL(p,s) or BOOLEAN, its plain CAST to that type as Python, the SQLite
// flag (1) of a stored value that does not fit it, and for a DECIMAL the DuckDB check (1) of a value that is not the
// double of a decimal with s places; "", "", "" for any other column
func columnCast(name, declared string) (cast, flag, check string) {
	c := quoteIdent(name)
	kind, flag := "BOOLEAN", "max(CASE WHEN "+c+" IS NULL OR "+c+" IN (0, 1) THEN 0 ELSE 1 END)"
	if d := declaredDecimal.FindStringSubmatch(declared); d != nil {
		p, _ := strconv.Atoi(d[1])
		if p == 0 { // DuckDB refuses DECIMAL(0,0): read as without the declared type
			return "", "", ""
		}
		s, _ := strconv.Atoi(d[2])
		p, s = min(p, 38), min(s, p, 38)
		// most: 2^50 / 10^s; beyond it DuckDB's cast (x 10^s in double) can change the value although round(c, s) = c
		limit, most := "1e"+strconv.Itoa(p-s), "1125899906842624"
		if p-s <= 18 {
			limit = "1" + strings.Repeat("0", p-s)
		}
		if s > 0 {
			most += "e-" + strconv.Itoa(s)
		}
		// exact: (2^53 - 1) div 5^s, an INTEGER at most this far from 0 casts exactly (0 once 5^s passes 2^53, s > 22)
		exact := int64(1<<53 - 1)
		for range s {
			exact /= 5
		}
		kind = fmt.Sprintf("DECIMAL(%d,%d)", p, s)
		flag = fmt.Sprintf("max(CASE WHEN %[1]s IS NULL THEN 0 WHEN typeof(%[1]s) NOT IN ('integer', 'real') THEN 1 "+
			"WHEN (%[1]s >= %[2]s OR %[1]s <= -%[2]s) THEN 1 WHEN typeof(%[1]s) = 'integer' AND %[1]s <= %[4]d AND %[1]s >= -%[4]d THEN 0 "+
			"WHEN (%[1]s >= %[3]s OR %[1]s <= -%[3]s) THEN 1 ELSE 0 END)", c, limit, most, exact)
		// TRY_CAST: a value that rounds past the type drops only its own column (a failing query drops them all)
		check = fmt.Sprintf("max(CASE WHEN %[1]s IS NULL THEN 0 WHEN CAST(TRY_CAST(%[1]s AS %[2]s) AS DOUBLE) = %[1]s THEN 0 ELSE 1 END)", c, kind)
	} else if !declaredBoolean.MatchString(declared) {
		return "", "", ""
	}
	return "CAST(" + c + " AS " + kind + ") AS " + c, flag, check
}

// openMemory opens an in-memory DuckDB; setup runs on every pooled connection because USE is per connection
func openMemory(setup ...string) (*sql.DB, error) {
	connector, err := duckdb.NewConnector("", func(execer driver.ExecerContext) error {
		for _, q := range setup {
			if _, err := execer.ExecContext(context.Background(), q, nil); err != nil {
				return err
			}
		}
		return nil
	})
	if err != nil {
		return nil, err
	}
	db := sql.OpenDB(connector)
	// one connection: each new one runs setup again (LOAD sqlite_scanner, ATTACH). Nothing may hold a result open while
	// it queries the pool again (writeSheets counts and measures before it reads the rows)
	db.SetMaxOpenConns(1)
	return db, nil
}

// noDatabase: a read with nothing open (after Close), in the words of the catalog (dialog standard 1.4.1, GO-D4: the
// app's own English text reached the screen); the engine's errors go out as the engine wrote them
func noDatabase() error { return errors.New(i18n.T("err.noDatabase")) }

func quoteIdent(name string) string { return `"` + strings.ReplaceAll(name, `"`, `""`) + `"` }

func quoteLiteral(s string) string { return "'" + strings.ReplaceAll(s, "'", "''") + "'" }

// jsonValue makes a scanned DuckDB value safe for the UI: JSON has no NaN, DECIMAL and BLOB need plain forms
// Integers beyond 2^53 and decimals a float64 cannot hold go as text: a JS Number would change their digits.
func jsonValue(v any) any {
	const maxSafe = 1<<53 - 1 // Number.MAX_SAFE_INTEGER
	if s, ok := nonFiniteText(v); ok {
		return s
	}
	switch x := v.(type) {
	case int64:
		if x > maxSafe || x < -maxSafe {
			return strconv.FormatInt(x, 10)
		}
	case uint64:
		if x > maxSafe {
			return strconv.FormatUint(x, 10)
		}
	case duckdb.Decimal:
		return decimalText(x)
	case []byte, time.Time, duckdb.UUID, duckdb.Map: // Map has non-string keys, which JSON cannot encode
		return cellString(v)
	}
	return v
}

// nonFiniteText is the text of a value that neither JSON nor Excel holds as a number: a HUGEINT (*big.Int) and a
// NaN or Infinity float (one place for jsonValue and xlsxValue, 1.5.3); ok is false for any other value
func nonFiniteText(v any) (string, bool) {
	switch x := v.(type) {
	case *big.Int:
		return x.String(), true
	case float64:
		if math.IsNaN(x) || math.IsInf(x, 0) {
			return fmt.Sprint(x), true
		}
	case float32:
		if math.IsNaN(float64(x)) || math.IsInf(float64(x), 0) {
			return fmt.Sprint(x), true
		}
	}
	return "", false
}

// cellString is the text form of a value for CSV, the UI and copy (dates without a zero time part)
// decimalText: a DECIMAL with every digit of its scale ("1.50"), as the other versions show it in the grid, in a copy
// and in a CSV; it went as a number (1.5), and the driver's own text drops the zeros at the end
func decimalText(d duckdb.Decimal) string {
	unit := new(big.Int).Exp(big.NewInt(10), big.NewInt(int64(d.Scale)), nil)
	return new(big.Rat).SetFrac(d.Value, unit).FloatString(int(d.Scale))
}

func cellString(v any) string {
	switch x := v.(type) {
	case nil:
		return ""
	case duckdb.Decimal:
		return decimalText(x)
	case string:
		return x
	case duckdb.UUID:
		return x.String() // String has a pointer receiver, so fmt alone would print the 16 bytes
	case time.Time:
		if x.Hour() == 0 && x.Minute() == 0 && x.Second() == 0 && x.Nanosecond() == 0 {
			return x.Format("2006-01-02")
		}
		return x.Format("2006-01-02 15:04:05.999999")
	case []byte:
		// readable text stays text; anything with control characters (binary data) is shown as hex
		if utf8.Valid(x) && !bytes.ContainsFunc(x, func(r rune) bool { return r < 32 && r != '\t' && r != '\n' && r != '\r' }) {
			return string(x)
		}
		return fmt.Sprintf("%X", x)
	case float64:
		return formatFloat(x)
	case float32:
		return formatFloat(float64(x))
	}
	return fmt.Sprint(v)
}

// formatFloat avoids "1e+06" for ordinary numbers; keeps the exponent for very large or small ones
func formatFloat(f float64) string {
	if a := math.Abs(f); a == 0 || (a >= 1e-6 && a < 1e15) {
		return strconv.FormatFloat(f, 'f', -1, 64)
	}
	return fmt.Sprint(f)
}

// QueryResult is a free SQL result; Columns keeps the order (and duplicate names get a suffix)
type QueryResult struct {
	Columns []string         `json:"columns"`
	Rows    []map[string]any `json:"rows"`
	More    bool             `json:"more"`    // more rows than the limit
	Decimal []string         `json:"decimal"` // its DECIMAL columns: text with the scale, still numbers for the grid
	Ms      int64            `json:"ms"`      // SQL tab: how long the query took (the Log)
}

// queryer runs a SELECT: the connection pool, or the one connection of a SQL tab query (readOnlyConn)
type queryer interface {
	QueryContext(ctx context.Context, query string, args ...any) (*sql.Rows, error)
	QueryRowContext(ctx context.Context, query string, args ...any) *sql.Row
}

// RunQuery executa o SQL da aba SQL (so comandos de leitura, ver readonly.go) e devolve no maximo limit linhas
func (m *DBManager) RunQuery(ctx context.Context, query string, limit int) (QueryResult, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return QueryResult{}, noDatabase()
	}
	conn, done, err := m.readOnlyConn(ctx, query)
	if err != nil {
		return QueryResult{}, err
	}
	defer done()
	start := time.Now()
	res, err := queryResult(ctx, conn, query, limit, "")
	res.Ms = time.Since(start).Milliseconds()
	return res, err
}

// queryResult runs a SELECT and returns at most limit rows (limit 0 = all of them); key ("" = none): its first column
// is what tells the rows apart, kept in each row under it and out of the columns
func queryResult(ctx context.Context, q queryer, query string, limit int, key string, args ...any) (QueryResult, error) {
	rows, err := q.QueryContext(ctx, query, args...)
	if err != nil {
		return QueryResult{}, err
	}
	defer rows.Close()
	cols, err := rows.Columns()
	if err != nil {
		return QueryResult{}, err
	}
	uuids := uuidColumns(rows)
	if key != "" {
		cols[0] = key // before the names are made unique: the table may have a column with the name it has in the SQL
	}
	keys := uniqueNames(cols)
	res := QueryResult{Columns: keys, Rows: []map[string]any{}, Decimal: []string{}}
	if key != "" {
		res.Columns = keys[1:]
	}
	if types, err := rows.ColumnTypes(); err == nil {
		for i, t := range types {
			if strings.HasPrefix(t.DatabaseTypeName(), "DECIMAL") {
				res.Decimal = append(res.Decimal, keys[i])
			}
		}
	}
	values := make([]any, len(cols))
	ptrs := make([]any, len(cols))
	for i := range values {
		ptrs[i] = &values[i]
	}
	for rows.Next() {
		if limit > 0 && len(res.Rows) == limit {
			res.More = true
			break
		}
		if err := rows.Scan(ptrs...); err != nil {
			return QueryResult{}, err
		}
		fixUUIDs(values, uuids)
		row := make(map[string]any, len(cols))
		for i, key := range keys {
			row[key] = jsonValue(values[i])
		}
		res.Rows = append(res.Rows, row)
	}
	return res, rows.Err()
}

// uuidColumns marks UUID columns: the driver hands them over as 16 raw bytes, which would look like a BLOB
func uuidColumns(rows *sql.Rows) []bool {
	types, err := rows.ColumnTypes()
	if err != nil {
		return nil
	}
	out := make([]bool, len(types))
	for i, t := range types {
		out[i] = t.DatabaseTypeName() == "UUID"
	}
	return out
}

func fixUUIDs(values []any, uuids []bool) {
	for i, isUUID := range uuids {
		if b, ok := values[i].([]byte); isUUID && ok && len(b) == 16 {
			values[i] = fmt.Sprintf("%x-%x-%x-%x-%x", b[0:4], b[4:6], b[6:8], b[8:10], b[10:16])
		}
	}
}

// uniqueNames renames repeated result columns (a, a, A: a, a_2, A_3, as Python), on the screen and in a file: each one keeps
// its own value, and a SQLite or DuckDB table does not take "a" and "A"
func uniqueNames(cols []string) []string { return uniqueAs("%s_%d", cols) }

// Retorna lista de nomes de tabelas no banco atual
// !T: Executes DuckDB-specific SHOW TABLES query and returns string slice
func (m *DBManager) ListTables() ([]string, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return nil, noDatabase()
	}

	// cache filled by Open (the attached file is read-only); a read never rewrites it, others may be reading it
	copied := make([]string, len(m.tableList))
	copy(copied, m.tableList)
	return copied, nil
}

// Struct que representa schema de uma coluna com nome, tipo e nullable
// !T: Column metadata struct exported to frontend via JSON tags
type ColumnSchema struct {
	Name string `json:"name"`
	Type string `json:"type"`
	Null string `json:"null"`
	Decl string `json:"decl"` // the type shown: the one in the SQLite file, DuckDB's in a DuckDB file (fileSchema)
	Key  int    `json:"key"`  // its position in the primary key, 0 = not in it; the engine gives 1 for every column of the key
}

// Retorna schema de uma tabela (colunas, tipos, nullable)
// !T: Executes PRAGMA table_info() which is more efficient than DESCRIBE SELECT *
func (m *DBManager) GetTableSchema(tableName string) ([]ColumnSchema, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	return m.fileSchema(tableName)
}

// fileSchema is tableSchema with the type, the NOT NULL and the positions in the primary key of the SQLite file (a
// converted Access file too), which the Schema tab and its export show as C++ and Python
func (m *DBManager) fileSchema(table string) ([]ColumnSchema, error) {
	known, err := m.tableSchema(table)
	if err != nil {
		return nil, err
	}
	fields, err := m.fileFields(table)
	if err != nil {
		return nil, err
	}
	schema := slices.Clone(known)
	for i, c := range schema {
		schema[i].Decl = c.Type
		if f, ok := fields[c.Name]; ok {
			schema[i].Decl, schema[i].Null, schema[i].Key = f.declared, f.null, f.key
		}
	}
	return schema, nil
}

// fileFields gives the columns of table by name as the SQLite file declares them, none for a DuckDB file; every table
// of the file is read in one query, once
func (m *DBManager) fileFields(table string) (map[string]sqliteField, error) {
	if m.source == SourceDuckDB {
		return nil, nil
	}
	if kept, ok := m.inFile.Load(table); ok {
		return kept.(map[string]sqliteField), nil
	}
	cols, err := sqliteColumns(m.conn, m.broken)
	if err != nil {
		return nil, err
	}
	byTable := map[string]map[string]sqliteField{}
	for _, c := range cols {
		if byTable[c.table] == nil {
			byTable[c.table] = map[string]sqliteField{}
		}
		byTable[c.table][c.col] = c
	}
	for name, fields := range byTable {
		m.inFile.Store(name, fields)
	}
	return byTable[table], nil
}

// tableSchema: GetTableSchema for callers that hold mu (a second RLock could wait behind a waiting Close forever)
func (m *DBManager) tableSchema(tableName string) ([]ColumnSchema, error) {
	if m.conn == nil {
		return nil, noDatabase()
	}

	// Valida tableName contra lista de tabelas
	// !T: Prevent SQL injection by validating input
	validatedName, err := m.validateTableName(tableName)
	if err != nil {
		return nil, err
	}
	tableName = validatedName
	if s, ok := m.schemas.Load(tableName); ok {
		return s.([]ColumnSchema), nil
	}

	// PRAGMA table_info retorna metadata sem varrer dados
	// !T: More efficient than DESCRIBE SELECT *
	// the quoted name inside a string: with a dot or a quote in it the PRAGMA read schema.table and failed (1.5.0)
	query := fmt.Sprintf(`PRAGMA table_info(%s)`, quoteLiteral(quoteIdent(tableName)))
	rows, err := m.conn.Query(query)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	// Le metadata de cada coluna
	// !T: PRAGMA returns: cid, name, type, notnull, dflt_value, pk
	var schema []ColumnSchema
	for rows.Next() {
		var cid int
		var name, colType string
		var notNull bool // DuckDB returns BOOLEAN for notnull and pk
		var dfltValue interface{}
		var pk bool

		if err := rows.Scan(&cid, &name, &colType, &notNull, &dfltValue, &pk); err != nil {
			return nil, err
		}

		nullStr := "YES"
		if notNull {
			nullStr = "NO"
		}

		key := 0
		if pk {
			key = 1
		}

		schema = append(schema, ColumnSchema{
			Name: name,
			Type: colType,
			Null: nullStr,
			Key:  key,
		})
	}

	if err := rows.Err(); err != nil {
		return nil, err
	}
	m.schemas.Store(tableName, schema)
	return schema, nil
}

// Valida se tableName existe no banco
// !T: Prevents SQL injection using parameterized query against information_schema
func (m *DBManager) validateTableName(tableName string) (string, error) {
	if m.conn == nil {
		return "", noDatabase()
	}

	// Usa cache para evitar overhead de conexao repetida
	if _, ok := m.tableSet[tableName]; !ok {
		return "", errors.New(i18n.T("err.noTable", tableName))
	}
	if msg, ok := m.broken[tableName]; ok { // the SQLite view over a dropped table: its own error, the file stays open
		return "", errors.New(msg)
	}

	return tableName, nil
}

// Filter e uma condicao "coluna = valor exato" vinda do clique direito numa celula; Value nil = IS NULL
// !T: Value is the cell as the UI got it (JSON string, number or bool)
type Filter struct {
	Column string `json:"column"`
	Value  any    `json:"value"`
}

// filterWhere monta " WHERE ..." (AND entre os filtros) e os parametros; types = tipo DuckDB de cada coluna da tabela
// !T: Column names must exist in types and are quoted; values are always bound. The value is cast to the column
// type (text read from the catalog, never user input) so the comparison happens in that type: REAL 0.1 equals the
// shown 0.1, a timestamp equals its shown text.
// search (Data tab): EVERY word inside ONE cell of any column, ignoring case and accents, over the whole table.
func filterWhere(filters []Filter, types map[string]string, search string) (string, []any, error) {
	var conds []string
	var args []any
	if words := strings.Fields(search); len(words) > 0 {
		cols := make([]string, 0, len(types))
		for c := range types {
			cols = append(cols, c)
		}
		sort.Strings(cols) // a stable query text
		var cells []string
		for _, c := range cols {
			cell := "lower(strip_accents(CAST(" + quoteIdent(c) + " AS VARCHAR)))"
			parts := make([]string, len(words))
			for i, w := range words {
				parts[i] = "contains(" + cell + ", lower(strip_accents(?)))"
				args = append(args, w)
			}
			cells = append(cells, "("+strings.Join(parts, " AND ")+")")
		}
		conds = append(conds, "("+strings.Join(cells, " OR ")+")")
	}
	for _, f := range filters {
		typ, ok := types[f.Column]
		if !ok {
			return "", nil, fmt.Errorf("column not found: %s", f.Column)
		}
		switch f.Value.(type) {
		case nil:
			conds = append(conds, quoteIdent(f.Column)+" IS NULL")
			continue
		case string, bool, float64, float32, int, int64:
		default:
			return "", nil, fmt.Errorf("cannot filter column %s by a list or struct value", f.Column)
		}
		conds = append(conds, quoteIdent(f.Column)+" = CAST(? AS "+typ+")")
		args = append(args, f.Value)
	}
	if len(conds) == 0 {
		return "", nil, nil
	}
	return " WHERE " + strings.Join(conds, " AND "), args, nil
}

// tableWhere reads the column types of the (already validated) table only when there are filters or a search
func (m *DBManager) tableWhere(tableName string, filters []Filter, search string) (string, []any, error) {
	if len(filters) == 0 && strings.TrimSpace(search) == "" {
		return "", nil, nil
	}
	schema, err := m.tableSchema(tableName)
	if err != nil {
		return "", nil, err
	}
	types := make(map[string]string, len(schema))
	for _, c := range schema {
		types[c.Name] = c.Type
	}
	return filterWhere(filters, types, search)
}

// Sort: the Data tab order chosen on the header (parity review 30/11, as Zig and Python): the whole table in the engine
type Sort struct {
	Column string `json:"column"`
	Desc   bool   `json:"desc"`
}

// QueryTableSorted runs SELECT on the table from row offset on and returns the rows as maps, for the frontend's
// dynamic columns (pages of the Data tab, standard 13h): in rowid order when the table has one, so every page follows
// the last; search and filters hold on every page. sort (nil: the table order)
// orders the whole table by a column, NULLs last, ties in rowid order (no page repeats or skips a row)
func (m *DBManager) QueryTableSorted(tableName string, limit, offset int, search string, by *Sort, filters ...Filter) ([]map[string]interface{}, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return nil, noDatabase()
	}

	// Valida tableName contra lista de tabelas
	// !T: Prevent SQL injection by validating input
	validatedName, err := m.validateTableName(tableName)
	if err != nil {
		return nil, err
	}
	tableName = validatedName

	// SELECT com LIMIT parametrizado
	// !T: Only limit is parameterized, table name is validated
	where, args, err := m.tableWhere(tableName, filters, search)
	if err != nil {
		return nil, err
	}
	rowID, err := m.hasRowID(tableName)
	if err != nil {
		return nil, err
	}
	r := m.rowsOf(tableName, rowID)
	order, err := m.sortedBy(tableName, by, r.id)
	if err != nil {
		return nil, err
	}
	if order == "" && rowID {
		order = " ORDER BY " + r.id
	}
	return m.rowMaps(r.key, r.withKey(" FROM "+r.from+where+order+" LIMIT ? OFFSET ?"), append(args, limit, max(offset, 0))...)
}

// sortedBy is the ORDER BY of the order chosen on the Data header, for the grid and its export ("" = none): NULLs last,
// ties in the order of id
func (m *DBManager) sortedBy(table string, by *Sort, id string) (string, error) {
	if by == nil || by.Column == "" {
		return "", nil
	}
	schema, err := m.tableSchema(table)
	if err != nil {
		return "", err
	}
	if !slices.ContainsFunc(schema, func(c ColumnSchema) bool { return c.Name == by.Column }) {
		return "", fmt.Errorf("column not found: %s", by.Column)
	}
	dir := " ASC"
	if by.Desc {
		dir = " DESC"
	}
	return " ORDER BY " + quoteIdent(by.Column) + dir + " NULLS LAST, " + id, nil
}

// tableRows is how the rows of a table are read by the Data tab, its marks and its export: cols are the columns of the
// table over from; id the place of each row, its rowid or, without one, the position read; key the name, in each row
// sent to the UI, of what tells it apart
type tableRows struct{ from, cols, id, key string }

func (m *DBManager) rowsOf(table string, rowID bool) tableRows {
	if !rowID {
		return tableRows{"(SELECT row_number() OVER () AS mdb2sql_rn, * FROM (" + withText("SELECT * FROM "+quoteIdent(table)) + "))",
			"* EXCLUDE (mdb2sql_rn, mdb2sql_text)", "mdb2sql_rn", RowTextKey}
	}
	from, id := m.rowIDFrom(table)
	if id == "rowid" {
		return tableRows{from, "*", id, RowIDKey}
	}
	return tableRows{from, "* EXCLUDE (" + id + ")", id, RowIDKey}
}

// withKey is the SELECT of the rows of tail (FROM...), first what tells each one apart and then the columns of the table
func (r tableRows) withKey(tail string) string {
	if r.key == RowTextKey {
		return withText("SELECT " + r.cols + tail)
	}
	return "SELECT " + r.id + ", " + r.cols + tail
}

// withText puts before the columns of each row of query the text of the whole row, mdb2sql_text: what tells a row
// without rowid apart, as Python (equal rows are one; lists and binary values count too)
func withText(query string) string {
	return "SELECT CAST(mdb2sql_q AS VARCHAR) AS mdb2sql_text, mdb2sql_q.* FROM (" + query + ") mdb2sql_q"
}

// RowIDKey is the key that holds, in each row sent to the Data tab and to the Advanced Search, the engine's rowid of that
// row (no column can be named like this): the UI tells the marked rows apart by it
const RowIDKey = "\x00rowid"

// RowTextKey is the same for a row without rowid: the text of the whole row (withText)
const RowTextKey = "\x00row"

// hasRowID tells whether the engine gives the rows of table a rowid (DuckDB and SQLite tables). A view has none and a
// column named rowid hides it: the rows of such a table are told apart by their text (RowTextKey).
func (m *DBManager) hasRowID(table string) (bool, error) {
	schema, err := m.tableSchema(table)
	if err != nil {
		return false, err
	}
	return m.rowIDIn(table, schema)
}

// allSchemas reads the columns of every table of the open file in one query, as the other versions (one PRAGMA per
// table: 287 statements prepared before the first Advanced Search). A table it does not give is read by tableSchema
func (m *DBManager) allSchemas() {
	rows, err := m.conn.Query(`SELECT table_name, column_name, data_type, is_nullable, CAST((table_name, column_name) IN
			(SELECT (table_name, unnest(constraint_column_names)) FROM duckdb_constraints()
			WHERE constraint_type = 'PRIMARY KEY' AND database_name = current_database() AND schema_name = current_schema()) AS INTEGER)
		FROM information_schema.columns WHERE table_catalog = current_database() AND table_schema = current_schema() ORDER BY table_name, ordinal_position`)
	if err != nil {
		return
	}
	defer rows.Close()
	found := map[string][]ColumnSchema{}
	for rows.Next() {
		var table string
		var c ColumnSchema
		if rows.Scan(&table, &c.Name, &c.Type, &c.Null, &c.Key) != nil {
			return
		}
		found[table] = append(found[table], c)
	}
	for table, schema := range found {
		if _, ok := m.tableSet[table]; ok && rows.Err() == nil {
			m.schemas.LoadOrStore(table, schema)
		}
	}
}

// rowIDIn is hasRowID for a schema the caller already read: a term search reads each table's schema once, not twice
func (m *DBManager) rowIDIn(table string, schema []ColumnSchema) (bool, error) {
	for _, c := range schema {
		if strings.EqualFold(c.Name, "rowid") {
			return false, nil
		}
	}
	if _, ok := m.keyed[table]; ok {
		return true, nil
	}
	if kept, ok := m.rowIDs.Load(table); ok {
		return kept.(bool), nil
	}
	rows, err := m.conn.Query("SELECT rowid FROM " + quoteIdent(table) + " LIMIT 0")
	// a view has none (the engine's Binder Error): asked once too; another error (no such table yet, busy) asks again
	if err == nil || strings.Contains(err.Error(), "Binder Error") {
		m.rowIDs.Store(table, err == nil)
	}
	if err != nil {
		return false, nil // no rowid for this table: not an error
	}
	return true, rows.Close()
}

// rowIDFrom is what a rowid path reads for table: the keyed SELECT of a typed SQLite table and its id column (the view
// has no rowid), else the table and its rowid
func (m *DBManager) rowIDFrom(table string) (from, id string) {
	if keyed, ok := m.keyed[table]; ok {
		return "(" + keyed + ")", "mdb2sql_id"
	}
	return quoteIdent(table), "rowid"
}

// rowMaps runs a SELECT of tableRows.withKey and returns each row as a map column -> value, its first column under key
func (m *DBManager) rowMaps(key, query string, args ...any) ([]map[string]interface{}, error) {
	rows, err := m.conn.Query(query, args...)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	// Pega nomes das colunas
	columns, err := rows.Columns()
	if err != nil {
		return nil, err
	}
	columns[0] = key
	uuids := uuidColumns(rows)

	// Le cada row e converte para map
	var results []map[string]interface{}
	for rows.Next() {
		// !T: Create slice of interface{} to scan into
		values := make([]interface{}, len(columns))
		valuePtrs := make([]interface{}, len(columns))
		for i := range values {
			valuePtrs[i] = &values[i]
		}

		if err := rows.Scan(valuePtrs...); err != nil {
			return nil, err
		}
		fixUUIDs(values, uuids)

		// Cria map com nome_coluna -> valor
		row := make(map[string]interface{})
		for i, col := range columns {
			row[col] = jsonValue(values[i])
		}
		results = append(results, row)
	}

	return results, rows.Err()
}

// markedTail is the " FROM ... WHERE ... ORDER BY ..." that selects the marked rows of table, in table order (ORDER BY
// rowid, else the position of the row in the table: a big table read in parallel keeps its order), over the rows r, and
// its parameters ("" = no mark)
func (m *DBManager) markedTail(table string, marks []map[string]any) (r tableRows, tail string, args []any, err error) {
	where, args, rowID, err := m.markedWhere(table, marks)
	if err != nil || where == "" {
		return r, "", nil, err
	}
	r = m.rowsOf(table, rowID)
	return r, " FROM " + r.from + where + " ORDER BY " + r.id, args, nil
}

// markedWhere is the " WHERE ..." that keeps the marked rows of table (over rowIDFrom when it has a rowid, else over
// withText) and its parameters; "" = no mark. Each mark is what the UI keeps of a marked row: its rowid (RowIDKey) or the
// text of the whole row (RowTextKey), so equal rows are marked together.
func (m *DBManager) markedWhere(table string, marks []map[string]any) (where string, args []any, rowID bool, err error) {
	if rowID, err = m.hasRowID(table); err != nil || len(marks) == 0 {
		return "", nil, rowID, err
	}
	if rowID {
		ids := make([]string, 0, len(marks))
		for _, mark := range marks {
			switch v := mark[RowIDKey].(type) {
			case float64: // through JSON
				ids = append(ids, strconv.FormatInt(int64(v), 10))
			case int64:
				ids = append(ids, strconv.FormatInt(v, 10))
			case string: // beyond 2^53 (jsonValue)
				n, err := strconv.ParseInt(v, 10, 64)
				if err != nil {
					return "", nil, rowID, err
				}
				ids = append(ids, strconv.FormatInt(n, 10))
			default:
				return "", nil, rowID, fmt.Errorf("marked row without its rowid")
			}
		}
		_, id := m.rowIDFrom(table)
		return " WHERE " + id + " IN (" + strings.Join(ids, ", ") + ")", nil, rowID, nil
	}
	for _, mark := range marks {
		text, ok := mark[RowTextKey].(string)
		if !ok {
			return "", nil, rowID, fmt.Errorf("marked row without its text")
		}
		args = append(args, text)
	}
	return " WHERE mdb2sql_text IN (?" + strings.Repeat(", ?", len(marks)-1) + ")", args, rowID, nil
}

// MarkedRows returns the marked rows of table (see markedTail) as QueryTableSorted returns rows, in table order
func (m *DBManager) MarkedRows(table string, marks []map[string]any) ([]map[string]any, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return nil, noDatabase()
	}
	r, tail, args, err := m.markedTail(table, marks)
	if err != nil || tail == "" {
		return []map[string]any{}, err
	}
	return m.rowMaps(r.key, r.withKey(tail), args...)
}

// Retorna numero total de linhas em uma tabela
// !T: Executes COUNT(*) query with validated table name
func (m *DBManager) GetRowCount(tableName string, search string, filters ...Filter) (int, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	return m.rowCount(context.Background(), tableName, search, filters...)
}

// rowCount: GetRowCount for callers that hold mu; ctx stops a count that is running
func (m *DBManager) rowCount(ctx context.Context, tableName string, search string, filters ...Filter) (int, error) {
	if m.conn == nil {
		return 0, noDatabase()
	}

	// Valida tableName contra lista de tabelas
	// !T: Prevent SQL injection by validating input
	validatedName, err := m.validateTableName(tableName)
	if err != nil {
		return 0, err
	}
	tableName = validatedName

	// COUNT(*) retorna total de linhas
	// !T: Table name validated, safe to use in query
	where, args, err := m.tableWhere(tableName, filters, search)
	if err != nil {
		return 0, err
	}
	query := fmt.Sprintf(`SELECT COUNT(*) FROM %s%s`, quoteIdent(tableName), where)
	var count int
	if err = m.conn.QueryRowContext(ctx, query, args...).Scan(&count); err != nil {
		return 0, fmt.Errorf("%s: %w", i18n.T("err.countFailed"), err)
	}

	return count, nil
}

// countBlock tables are counted per query (as Zig: all 287 sqlite_query in one query crashed the sqlite extension)
const countBlock = 32

// TableCounts is the row count of every table, in table list order (the table list shows it, as Zig); ctx stops it.
// countBlock tables per query (UNION ALL); a SQLite file (also the one converted from Access) is counted by SQLite
// itself through sqlite_query, as Zig and Python: one COUNT(*) per table through DuckDB's SQLite reader was slow.
// A block that fails is counted table by table: a table that cannot be counted (a broken view) gets -1 (no number
// in the list) and the others keep theirs, as Python, Tauri and Zig (review 1.4.1: one table lost all 287 counts).
func (m *DBManager) TableCounts(ctx context.Context) ([]int, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return nil, noDatabase()
	}
	countOne := func(i int, table string) string {
		if m.source != SourceDuckDB {
			return fmt.Sprintf("SELECT %d, * FROM sqlite_query('src', %s)", i, quoteLiteral("SELECT COUNT(*) FROM "+quoteIdent(table)))
		}
		return fmt.Sprintf("SELECT %d, COUNT(*) FROM %s", i, quoteIdent(table))
	}
	counts := make([]int, len(m.tableList))
	for first := 0; first < len(m.tableList); first += countBlock {
		block := m.tableList[first:min(first+countBlock, len(m.tableList))]
		parts := make([]string, len(block))
		for i, table := range block {
			parts[i] = countOne(first+i, table)
		}
		err := scanCounts(ctx, m.conn, strings.Join(parts, " UNION ALL "), counts)
		if err == nil {
			continue
		}
		if ctx.Err() != nil {
			return nil, fmt.Errorf("%s: %w", i18n.T("err.countFailed"), err)
		}
		for i, table := range block {
			if scanCounts(ctx, m.conn, countOne(first+i, table), counts) != nil {
				if ctx.Err() != nil {
					return nil, fmt.Errorf("%s: %w", i18n.T("err.countFailed"), ctx.Err())
				}
				counts[first+i] = -1
			}
		}
	}
	return counts, nil
}

// scanCounts runs a query of (table index, row count) rows into counts
func scanCounts(ctx context.Context, db *sql.DB, query string, counts []int) error {
	rows, err := db.QueryContext(ctx, query)
	if err != nil {
		return err
	}
	defer rows.Close()
	for rows.Next() {
		var i, n int
		if err := rows.Scan(&i, &n); err != nil {
			return err
		}
		counts[i] = n
	}
	return rows.Err()
}

// TableHits is one table of the "All tables" search and how many of its rows match
type TableHits struct {
	Table string `json:"table"`
	Rows  int    `json:"rows"`
}

// SearchTables counts, table by table, the rows that match search with the rule of the Data tab search, so the
// table opened from the list shows those same rows; only tables with a match, in table list order. progress gets
// each table as it is counted (287 tables of a large SQLite take 10-20 s; counting several at once was slower).
func (m *DBManager) SearchTables(ctx context.Context, search string, progress Progress) ([]TableHits, error) {
	m.mu.RLock()
	defer m.mu.RUnlock()
	if m.conn == nil {
		return nil, noDatabase()
	}
	hits := []TableHits{}
	for i, table := range m.tableList {
		if err := ctx.Err(); err != nil {
			return nil, err
		}
		progress(i+1, len(m.tableList), table)
		if _, ok := m.broken[table]; ok { // the SQLite view over a dropped table has no columns: passed, as in Rust
			continue
		}
		n, err := m.rowCount(ctx, table, search) // a cancel also stops the count running, the last table's too
		if err != nil {
			return nil, err
		}
		if n > 0 {
			hits = append(hits, TableHits{table, n})
		}
	}
	return hits, nil
}

// DuckDBVersion retorna a versao da biblioteca DuckDB linkada (ex.: "v2.0.0")
// !T: Uses a throwaway in-memory database so it works before any file is opened
// SQLiteVersion is the version of the SQLite inside DuckDB's sqlite extension, the one that reads and writes the SQLite
// files (About, standard 18b); an error without the extension
func SQLiteVersion() (string, error) {
	ext, err := sqliteExtension()
	if err != nil {
		return "", err
	}
	db, err := openMemory("LOAD "+quoteLiteral(ext), "ATTACH ':memory:' AS mdb2sql_lite (TYPE sqlite)")
	if err != nil {
		return "", err
	}
	defer db.Close()
	var version string
	err = db.QueryRow("SELECT * FROM sqlite_query('mdb2sql_lite', 'SELECT sqlite_version()')").Scan(&version)
	return version, err
}

func DuckDBVersion() (string, error) {
	conn, err := sql.Open("duckdb", "")
	if err != nil {
		return "", err
	}
	defer conn.Close()
	var version string
	err = conn.QueryRow("SELECT version()").Scan(&version)
	return version, err
}

// Fecha conexao com o banco - sempre chame ao finalizar uso
// !T: Closes sql.DB connection and resets manager state. It waits for the reads in progress: a running search or
// query is cancelled first (app.go), so the wait is short
func (m *DBManager) Close() error {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.close()
}

func (m *DBManager) close() error {
	if m.conn != nil {
		err := m.conn.Close()
		m.conn = nil
		m.currentDB = ""
		m.source = ""
		m.converted = ""
		m.tableSet = nil
		m.tableList = nil
		m.schemas.Clear() // File > Close: the columns kept for the file go with it
		m.rowIDs.Clear()
		m.inFile.Clear()
		m.keyed, m.broken = nil, nil
		return err
	}
	return nil
}

// listTables returns the tables of the current database of db, sorted by name
func listTables(db *sql.DB) ([]string, error) {
	rows, err := db.Query("SHOW TABLES")
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var tables []string
	for rows.Next() {
		var name string
		if err := rows.Scan(&name); err != nil {
			return nil, err
		}
		tables = append(tables, name)
	}
	return tables, rows.Err()
}
