package backend

import (
	"context"
	"database/sql"
	"encoding/json"
	"errors"
	"fmt"
	"math"
	"math/big"
	"os"
	"path/filepath"
	"reflect"
	"regexp"
	"runtime"
	"slices"
	"strconv"
	"strings"
	"testing"
	"time"

	"github.com/xuri/excelize/v2"

	"mdb2sql/i18n"
)

// QueryTable and QueryTablePage: the first page and a page in the table order, for the tests (1.5.3: moved here, the
// app calls only QueryTableSorted)
func (m *DBManager) QueryTable(tableName string, limit int, search string, filters ...Filter) ([]map[string]interface{}, error) {
	return m.QueryTablePage(tableName, limit, 0, search, filters...)
}

func (m *DBManager) QueryTablePage(tableName string, limit, offset int, search string, filters ...Filter) ([]map[string]interface{}, error) {
	return m.QueryTableSorted(tableName, limit, offset, search, nil, filters...)
}

// review 16/12: one rule for "the same file" (Save, Export over the open file): Windows without case and with / as \,
// elsewhere exact (Linux /d/A.db is another file than /d/a.db), as Python, Rust and Zig
func TestSamePath(t *testing.T) {
	windows := runtime.GOOS == "windows"
	if got := SamePath(`C:\dados\A.db`, "c:/dados/a.db"); got != windows {
		t.Fatalf("C:\\dados\\A.db against c:/dados/a.db = %v, want %v", got, windows)
	}
	if got := SamePath("/dados/A.db", "/dados/a.db"); got != windows {
		t.Fatalf("/dados/A.db against /dados/a.db = %v, want %v", got, windows)
	}
	if !SamePath("/dados/./a.db", "/dados/a.db") || SamePath("/dados/a.db", "/dados/b.db") {
		t.Fatal("the same path written two ways is one file; another name is another file")
	}
}

func TestSheetName(t *testing.T) {
	used := map[string]bool{}
	long := strings.Repeat("A", 40)
	cases := []struct {
		table string
		part  int
		want  string
	}{
		{"RANGER_SOSTAT", 1, "RANGER_SOSTAT"},
		{"RANGER_SOSTAT", 2, "RANGER_SOSTAT (2)"},
		{"a/b:c*d?e[f]g\\h", 1, "a_b_c_d_e_f_g_h"},
		{long, 1, long[:31]},
		{long, 2, long[:27] + " (2)"},
		{long + "x", 1, long[:29] + "~2"},       // same first 31 characters as the one above
		{"ranger_sostat", 1, "ranger_sostat~2"}, // Excel names ignore case
		{"'quoted'", 1, "quoted"},
		{"History", 1, "History_"},
		{"", 1, "Sheet"},
		{strings.Repeat("é", 35), 1, strings.Repeat("é", 31)},
	}
	for _, c := range cases {
		got := SheetName(c.table, c.part, used)
		if got != c.want {
			t.Errorf("SheetName(%q, %d) = %q, want %q", c.table, c.part, got, c.want)
		}
		if utf16Len(got) > 31 {
			t.Errorf("%q is longer than 31", got)
		}
	}
	// a cut must not end with an apostrophe
	if got := SheetName(strings.Repeat("b", 30)+"'c", 1, used); strings.HasSuffix(got, "'") {
		t.Errorf("name ends with apostrophe: %q", got)
	}
}

func TestChooseAccessReader(t *testing.T) {
	cases := []struct {
		force          string
		odbc, mdbtools bool
		want           string // "" = error
	}{
		{"", true, true, SourceODBC},
		{"", false, true, SourceMdbtools},
		{"auto", false, true, SourceMdbtools},
		{"", false, false, ""},
		{"mdbtools", true, true, SourceMdbtools},
		{"MDBTOOLS", true, false, ""},
		{"odbc", false, true, ""},
		{"odbc", true, false, SourceODBC},
		{"jet", true, true, ""},
	}
	for _, c := range cases {
		got, err := chooseAccessReader(c.force, c.odbc, c.mdbtools)
		if got != c.want || (c.want == "") != (err != nil) {
			t.Errorf("chooseAccessReader(%q, %v, %v) = %q, %v; want %q", c.force, c.odbc, c.mdbtools, got, err, c.want)
		}
	}
	// with nothing available the message must say what to install
	if _, err := chooseAccessReader("", false, false); !strings.Contains(err.Error(), "Access Database Engine") {
		t.Errorf("unhelpful message: %v", err)
	}
}

func TestParseAccessSchema(t *testing.T) {
	ddl := "-- header\r\n\r\nCREATE TABLE [T 1]\r\n (\r\n\t[ID]\t\t\tLong Integer, \r\n\t[V]\t\t\tNumeric (10, 2), \r\n" +
		"\t[NAME]\t\t\tText (8), \r\n\t[OK]\t\t\tBoolean, \r\n\t[AT]\t\t\tDateTime\r\n);\r\n\r\nCREATE TABLE [EMPTY]\r\n (\r\n\t[X]\t\t\tCurrency\r\n);\r\n"
	got := parseAccessSchema(ddl)
	want := map[string][]string{
		"T 1":   {"ID INTEGER", "V DECIMAL(10,2)", "NAME VARCHAR", "OK BOOLEAN", "AT TIMESTAMP"},
		"EMPTY": {"X DECIMAL(19,4)"},
	}
	if len(got) != len(want) {
		t.Fatalf("tables: %v", got)
	}
	for table, cols := range want {
		if len(got[table]) != len(cols) {
			t.Fatalf("%s: %v", table, got[table])
		}
		for i, c := range got[table] {
			if s := c.name + " " + accessToDuck(c.typ); s != cols[i] {
				t.Errorf("%s column %d: %q, want %q", table, i, s, cols[i])
			}
		}
	}
}

func TestFileKind(t *testing.T) {
	dir := t.TempDir()
	write := func(name, content string) string {
		p := filepath.Join(dir, name)
		if err := os.WriteFile(p, []byte(content), 0o644); err != nil {
			t.Fatal(err)
		}
		return p
	}
	cases := map[string]string{
		write("a.db", "SQLite format 3\x00 rest of header"): "sqlite",
		write("b.db", "not sqlite at all, duckdb maybe"):    "duckdb",
		write("c.ACCDB", "x"):                               "access",
		write("d.mdb", "x"):                                 "access",
	}
	for path, want := range cases {
		if got := fileKind(path); got != want {
			t.Errorf("fileKind(%s) = %s, want %s", filepath.Base(path), got, want)
		}
	}
}

func TestUniqueNamesAndCellString(t *testing.T) {
	if got := strings.Join(uniqueNames([]string{"id", "x", "id", "id"}), ","); got != "id,x,id_2,id_3" {
		t.Errorf("uniqueNames: %s", got)
	}
	cases := map[string]any{
		"1000000":             1000000.0,
		"0.1":                 0.1,
		"1e+20":               1e20,
		"2026-07-14":          time.Date(2026, 7, 14, 0, 0, 0, 0, time.UTC),
		"2026-07-14 10:20:30": time.Date(2026, 7, 14, 10, 20, 30, 0, time.UTC),
		"":                    nil,
		"0AFF":                []byte{0x0a, 0xff}, // not UTF-8 -> hex
		"abc":                 []byte("abc"),
	}
	for want, v := range cases {
		if got := cellString(v); got != want {
			t.Errorf("cellString(%v) = %q, want %q", v, got, want)
		}
	}
}

// every SQL result must reach the UI as JSON (Wails encodes it); MAP keys, NaN and UUID used to break or print bytes
func TestRunQueryResultsAreJSON(t *testing.T) {
	m := NewDBManager()
	if err := m.Connect(fixtureDB(t)); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	sameSchemas(t, m) // DECIMAL(10,2), DOUBLE, BOOLEAN, TIMESTAMP
	res, err := m.RunQuery(context.Background(), `SELECT MAP {1: 'a'} AS m, 'nan'::DOUBLE AS d, 12.5::DECIMAL(5,2) AS dec,
		'0e7f1b43-9d2c-4f1a-8a50-6f3c3f0b1a2c'::UUID AS u, [1, 2] AS l, {'k': 1} AS s, '\xC3\xA9'::BLOB AS b,
		TIMESTAMP '2026-07-14 10:20:30' AS ts, 1 AS id, 2 AS id`, 10)
	if err != nil {
		t.Fatal(err)
	}
	data, err := json.Marshal(res)
	if err != nil {
		t.Fatalf("not JSON: %v", err)
	}
	for _, want := range []string{`"d":"NaN"`, `"dec":"12.50"`, `"decimal":["dec"]`, `"u":"0e7f1b43-9d2c-4f1a-8a50-6f3c3f0b1a2c"`, `"ts":"2026-07-14 10:20:30"`, `"id_2":2`, `"b":"é"`} {
		if !strings.Contains(string(data), want) {
			t.Errorf("%s missing in %s", want, data)
		}
	}
}

// 1.5.3: jsonValue and xlsxValue share nonFiniteText; Excel keeps finite floats as numbers and the rest as text
func TestXlsxValueKeepsFiniteFloatsAndWritesNaNAsText(t *testing.T) {
	got := []any{xlsxValue(1.5), xlsxValue(float32(2)), xlsxValue(math.NaN()), xlsxValue(float32(math.Inf(1))), xlsxValue(big.NewInt(7))}
	want := []any{1.5, float32(2), "NaN", "+Inf", "7"}
	if !reflect.DeepEqual(got, want) { // the types too: "NaN" must be text, not a float printed as NaN
		t.Errorf("got %v, want %v", got, want)
	}
}

// fixture: a DuckDB file with the types the readers produce, accents and NULLs
func fixtureDB(t *testing.T) string {
	t.Helper()
	path := filepath.Join(t.TempDir(), "fixture.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	defer db.Close()
	_, err = db.Exec(`CREATE TABLE "Pontos A" (id INTEGER, valor DECIMAL(10,2), x DOUBLE, nome VARCHAR, ok BOOLEAN, em TIMESTAMP);
		INSERT INTO "Pontos A" VALUES (1, 12.34, 0.5, 'LÍMITE "a", b', true, '2026-07-14 10:20:30'),
		                              (2, NULL, NULL, NULL, NULL, NULL), (3, -1, 1e6, '', false, '2026-01-02');
		CREATE TABLE seven AS SELECT range AS n FROM range(7);
		CREATE TABLE vazia (a INTEGER);`)
	if err != nil {
		t.Fatal(err)
	}
	return path
}

// 1.5.0: the columns and the rowid of a table are read once per open file; a table of the same name in the next file
// opened gets its own (here a view: other columns and no rowid)
func TestTableFactsAreReadAgainForAnotherFile(t *testing.T) {
	m := NewDBManager()
	defer m.Close()
	for i, ddl := range []string{`CREATE TABLE t (id INTEGER, nome VARCHAR)`, `CREATE VIEW t AS SELECT 'x' AS outra`} {
		path := filepath.Join(t.TempDir(), "f.duckdb")
		db, err := sql.Open("duckdb", path)
		if err == nil {
			_, err = db.Exec(ddl)
			db.Close()
		}
		if err != nil {
			t.Fatal(err)
		}
		if err := m.Connect(path); err != nil {
			t.Fatal(err)
		}
		for read := 1; read <= 2; read++ { // the second read is the kept one
			schema, err := m.tableSchema("t")
			rowID, _ := m.hasRowID("t")
			if kept, ok := m.rowIDs.Load("t"); !ok || kept != (i == 0) {
				t.Errorf("file %d: rowid kept as %v (%v), want %v", i+1, kept, ok, i == 0)
			}
			if err != nil || len(schema) != 2-i || rowID != (i == 0) {
				t.Errorf("file %d, read %d: columns %v rowid %v (%v)", i+1, read, schema, rowID, err)
			}
		}
	}
}

// 1.5.1: only the engine's Binder Error (no rowid column: a view) is kept as "no rowid"; another failed probe (here a
// table not created yet) is asked again, and the table created after it in the same open file has its rowid
func TestFailedRowIDProbeIsNotKept(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE a (x INTEGER)")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if has, _ := m.rowIDIn("novo", nil); has {
		t.Fatal("rowid of a table that does not exist")
	}
	write("CREATE TABLE novo (x INTEGER)")
	if has, err := m.rowIDIn("novo", nil); !has || err != nil {
		t.Fatalf("table created after the probe: rowid %v (%v)", has, err)
	}
}

// sqliteWriter makes an empty SQLite file: its path and a function that runs raw SQLite statements in it; a statement
// with arguments runs in DuckDB, bound, on the file attached as w (REVISAO4 R2: the SQLite inside the extension parses
// float literals differently from run to run)
func sqliteWriter(t *testing.T) (string, func(string, ...any)) {
	t.Helper()
	if !hasAsset(sqliteExtensionAsset) {
		t.Skip("no embedded sqlite extension (run a build first)")
	}
	ext, _ := sqliteExtension()
	lite := filepath.Join(t.TempDir(), "f.sqlite")
	w, err := openMemory("LOAD "+quoteLiteral(ext), "ATTACH "+quoteLiteral(lite)+" AS w (TYPE sqlite)")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { w.Close() })
	return lite, func(stmt string, args ...any) {
		q := "CALL sqlite_query('w', " + quoteLiteral(stmt) + ")"
		if len(args) > 0 {
			q = stmt
		}
		if _, err := w.Exec(q, args...); err != nil {
			t.Fatal(err)
		}
	}
}

// 412 (the file did not open in Python, Go and Zig; Tauri opens it): a SQLite view over a dropped table stays in the
// list without a count, only opening it fails with the error of SQLite, the other tables read as before
func TestSQLiteViewOverADroppedTable(t *testing.T) {
	lite, write := sqliteWriter(t)
	for _, stmt := range []string{"CREATE TABLE boa (id INTEGER)", "INSERT INTO boa VALUES (1)", "CREATE TABLE apagada (id INTEGER)",
		"CREATE VIEW quebrada AS SELECT * FROM apagada"} {
		write(stmt)
	}
	// the DROP runs in SQLite; the extension then reads the catalog again and fails on the view it just broke, which is
	// the state the test needs (the error of that reread is expected)
	ext, _ := sqliteExtension()
	d, err := openMemory("LOAD "+quoteLiteral(ext), "ATTACH "+quoteLiteral(lite)+" AS d (TYPE sqlite)")
	if err != nil {
		t.Fatal(err)
	}
	_, _ = d.Exec("CALL sqlite_query('d', 'DROP TABLE apagada')")
	d.Close()
	m := NewDBManager()
	defer m.Close()
	if err = m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	tables, _ := m.ListTables()
	counts, err := m.TableCounts(t.Context())
	rows, rowsErr := m.QueryTable("boa", 10, "")
	_, broken := m.QueryTable("quebrada", 10, "")
	if fmt.Sprint(tables, counts, err, len(rows), rowsErr) != "[boa quebrada] [1 -1] <nil> 1 <nil>" || broken == nil || !strings.Contains(broken.Error(), "apagada") {
		t.Errorf("tables %v, counts %v (%v), rows of boa %d (%v), the broken view %v", tables, counts, err, len(rows), rowsErr, broken)
	}
	// the searches in all tables pass the broken view and find in the others (PR 36)
	found, foundErr := m.SearchTables(t.Context(), "1", noProgress)
	terms, termsErr := m.SearchTerms(t.Context(), []string{"1"}, false, "", IgnoreBoth, noProgress)
	if fmt.Sprint(found, foundErr, terms.Tables, termsErr) != "[{boa 1}] <nil> [{boa 1}] <nil>" {
		t.Errorf("search %v (%v), terms %v (%v)", found, foundErr, terms.Tables, termsErr)
	}
	// the export of the whole file stops with an error, as in the other 3 (the README says so; PR 36); here
	// DuckDB's, the view is not in its catalog
	for _, format := range []string{"xlsx", "duckdb"} {
		if _, err := m.ExportDatabase(t.Context(), format, filepath.Join(t.TempDir(), "all."+format), noProgress); err == nil || !strings.Contains(err.Error(), "quebrada does not exist") {
			t.Errorf("the whole export to %s: %v", format, err)
		}
	}
}

// G8 (1.5.1, as Python): a SQLite column declared DECIMAL(p,s) or BOOLEAN reads with that type (DuckDB reads DOUBLE and
// BIGINT) through one view per table; a file with no such column and no view reads its tables directly, no view. The
// exports read back are logged: the type and value of every cell
func TestSQLiteDeclaredDecimalAndBoolean(t *testing.T) {
	plain, writePlain := sqliteWriter(t)
	writePlain("CREATE TABLE p (id INTEGER, name TEXT, x REAL)")
	writePlain("INSERT INTO p VALUES (1, 'a', 1.5)")
	lite, write := sqliteWriter(t)
	write("CREATE TABLE t (id INTEGER, price DECIMAL(10,2), ok BOOLEAN)")
	write("INSERT INTO t VALUES (1, 1.5, 1), (2, -1, 0), (3, NULL, NULL)")
	m := NewDBManager()
	defer m.Close()
	views := "SELECT database_name || '.' || view_name FROM duckdb_views() WHERE NOT internal"
	if err := m.Connect(plain); err != nil {
		t.Fatal(err)
	}
	tables, _ := m.ListTables()
	rows, err := m.QueryTable("p", 10, "")
	if v := queryText(t, m, views); len(v) != 0 || fmt.Sprint(tables, rows, err) != "[p] [map[\x00rowid:1 id:1 name:a x:1.5]] <nil>" {
		t.Errorf("the file with no DECIMAL/BOOLEAN column: views %v, tables %v, rows %v (%v)", v, tables, rows, err)
	}
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	if v := queryText(t, m, views); fmt.Sprint(v) != "[[memory.t]]" {
		t.Errorf("views over the typed file: %v", v)
	}
	rows, err = m.QueryTable("t", 10, "")
	for _, r := range rows {
		delete(r, RowIDKey)
	}
	grid, _ := json.Marshal(rows)
	if want := `[{"id":1,"ok":true,"price":"1.50"},{"id":2,"ok":false,"price":"-1.00"},{"id":3,"ok":null,"price":null}]`; err != nil || string(grid) != want {
		t.Errorf("grid %s (%v), want %s", grid, err, want)
	}
	dir, ctx := t.TempDir(), context.Background()
	for _, format := range []string{"csv", "xlsx"} {
		out := filepath.Join(dir, "t."+format)
		_, err := m.ExportTable(ctx, "t", format, out, noProgress, "", nil, nil)
		data, _ := os.ReadFile(out)
		cells := []string{fmt.Sprintf("%q", data)}
		if f, e := excelize.OpenFile(out); format == "xlsx" && e == nil {
			cells = nil
			for i := range 12 {
				axis, _ := excelize.CoordinatesToCellName(i%3+1, i/3+1)
				typ, _ := f.GetCellType(f.GetSheetName(0), axis)
				v, _ := f.GetCellValue(f.GetSheetName(0), axis)
				cells = append(cells, fmt.Sprintf("%s %s %q", axis, []string{"unset", "bool", "date", "error", "formula", "inlineString", "number", "sharedString"}[typ], v))
			}
			f.Close()
		}
		t.Logf("%s (%v): %v", format, err, cells)
	}
	for _, format := range []string{"sqlite", "duckdb"} {
		out := filepath.Join(dir, "copy."+format)
		_, err := m.ExportDatabase(ctx, format, out, noProgress)
		back := NewDBManager()
		if err == nil {
			err = back.Connect(out)
		}
		q := `SELECT typeof(id) || ' ' || coalesce(id::VARCHAR, 'NULL'), typeof(price) || ' ' || coalesce(price::VARCHAR, 'NULL'),
			typeof(ok) || ' ' || coalesce(ok::VARCHAR, 'NULL') FROM t ORDER BY id`
		if format == "sqlite" { // as SQLite keeps them: the declared types, then the storage class and value of every cell
			q = "SELECT * FROM sqlite_query('src', " + quoteLiteral(`SELECT group_concat(name || ' ' || type, ', ') FROM pragma_table_info('t')
				UNION ALL SELECT typeof(id) || ' ' || quote(id) || ', ' || typeof(price) || ' ' || quote(price) || ', ' || typeof(ok) || ' ' || quote(ok) FROM t`) + ")"
		}
		if err == nil {
			t.Logf("%s: %v", format, queryText(t, back, q))
		} else {
			t.Errorf("%s: %v", format, err)
		}
		back.Close()
	}
	// a SQLite view of a dropped table: its columns cannot be read (Python fails such a file too)
	broken, writeBroken := sqliteWriter(t)
	for _, stmt := range []string{"CREATE TABLE c (x INTEGER)", "CREATE VIEW b AS SELECT * FROM c", "CREATE TABLE d (x INTEGER)", "DROP TABLE c"} {
		writeBroken(stmt)
	}
	t.Logf("a SQLite file with a view of a dropped table: %v", m.Connect(broken))
}

// safeguards 1.5.3 (F34): a SQLite file lists its views with its tables, as Python, Rust and Zig
func TestSQLiteListsItsViews(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE c (x INTEGER)")
	write("CREATE VIEW v AS SELECT x FROM c")
	m := NewDBManager()
	defer m.Close()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	if tables, _ := m.ListTables(); strings.Join(tables, ",") != "c,v" {
		t.Fatalf("tables %v, want c and v", tables)
	}
}

// a SQLite table WITHOUT ROWID in a file with no view and no typed column: the grid and the Advanced Search of all the tables
// read it (they failed); a rowid past 2^53, which goes to the screen as text, marks its row
func TestSQLiteWithoutRowIDAndBigRowID(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE k (id TEXT PRIMARY KEY, n INTEGER) WITHOUT ROWID")
	write("INSERT INTO k VALUES ('a', 7), ('b', 8)")
	write("CREATE TABLE big (id INTEGER PRIMARY KEY, n INTEGER)")
	write("INSERT INTO big VALUES (1234567890123456789, 7), (2, 7)")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	ctx := context.Background()
	if rows, err := m.QueryTable("k", 10, ""); err != nil || len(rows) != 2 {
		t.Errorf("grid %v (%v)", rows, err)
	}
	if n, err := m.GetRowCount("k", ""); err != nil || n != 2 {
		t.Errorf("count %d (%v)", n, err)
	}
	if res, err := m.SearchTerms(ctx, []string{"7"}, false, "", Ignore{}, noProgress); err != nil || fmt.Sprint(res.Tables) != "[{big 2} {k 1}]" {
		t.Errorf("search %v (%v)", res.Tables, err)
	}
	marks := []map[string]any{{RowIDKey: "1234567890123456789"}}
	if res, err := m.TermRows(ctx, "big", []string{"7"}, false, 0, marks); err != nil || len(res.Rows) != 1 || res.Rows[0]["id"] != marks[0][RowIDKey] {
		t.Errorf("marked row %v (%v)", res.Rows, err)
	}
}

// a NULL in a result of one column is "" (a blank line is skipped by the programs that read a CSV) and the breaks inside a cell
// stay as they are, as Python
func TestCSVKeepsEveryRowAndBreak(t *testing.T) {
	path := filepath.Join(t.TempDir(), "c.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec("CREATE TABLE t AS SELECT unnest(['a' || chr(10) || 'b', NULL, 'c' || chr(13)]) AS x")
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	out := filepath.Join(t.TempDir(), "c.csv")
	_, err = m.ExportQuery(context.Background(), "FROM t", "csv", out, noProgress)
	if data, _ := os.ReadFile(out); err != nil || string(data) != "\xEF\xBB\xBFx\r\n\"a\nb\"\r\n\"\"\r\n\"c\r\"\r\n" {
		t.Errorf("csv %q (%v)", data, err)
	}
}

// MARCAS (1.5.1, as Python): a typed SQLite table, read through its view, keeps its rowid for the grid, the marks and
// the term search (its keyed SELECT): two equal rows are two rows, and the id column is never shown nor exported
func TestTypedSQLiteKeepsTheRowID(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE t (id INTEGER, price DECIMAL(10,2))")
	write("INSERT INTO t VALUES (1, 1.5), (1, 1.5), (2, 2.5)")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if has, err := m.hasRowID("t"); !has || err != nil {
		t.Errorf("row identity of the typed table: %v (%v)", has, err)
	}
	rows, err := m.QueryTable("t", 10, "")
	if fmt.Sprint(rows, err) != "[map[\x00rowid:1 id:1 price:1.50] map[\x00rowid:2 id:1 price:1.50] map[\x00rowid:3 id:2 price:2.50]] <nil>" {
		t.Errorf("grid %q (%v)", rows, err)
	}
	if len(rows) == 0 {
		t.FailNow()
	}
	marks, ctx, dir := []map[string]any{rows[0]}, context.Background(), t.TempDir()
	if marked, err := m.MarkedRows("t", marks); fmt.Sprint(marked, err) != "[map[\x00rowid:1 id:1 price:1.50]] <nil>" {
		t.Errorf("marked rows %q (%v)", marked, err)
	}
	csv := func(export func(out string) error) string {
		out := filepath.Join(dir, "out.csv")
		err := export(out)
		data, _ := os.ReadFile(out)
		return fmt.Sprint(string(data), err)
	}
	const bom = "\xef\xbb\xbf"
	if got := csv(func(out string) error { _, err := m.ExportMarked(ctx, "t", marks, "csv", out, noProgress); return err }); got != bom+"id,price\r\n1,1.50\r\n<nil>" {
		t.Errorf("marked export %q", got)
	}
	if got := csv(func(out string) error {
		_, err := m.ExportTable(ctx, "t", "csv", out, noProgress, "", nil, nil)
		return err
	}); got != bom+"id,price\r\n1,1.50\r\n1,1.50\r\n2,2.50\r\n<nil>" {
		t.Errorf("table export %q", got)
	}
	if res, err := m.SearchTerms(ctx, []string{"1.5"}, false, "t", Ignore{}, noProgress); fmt.Sprint(res.Tables, err) != "[{t 2}] <nil>" {
		t.Errorf("term 1.5 in t: %v (%v)", res.Tables, err)
	}
}

// REVISAO1 L (1.5.1): SQLite does not enforce a declared type, so a DECIMAL/BOOLEAN column gets it only when every
// stored value fits; one that does not reads as without the feature (DOUBLE, BIGINT): no value changes, no table fails
func TestDeclaredTypeOnlyWhenEveryValueFits(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE t (id INTEGER, a DECIMAL(10,2), b DECIMAL(10,2), c DECIMAL(5,2), f BOOLEAN, g BOOLEAN)")
	write("INSERT INTO w.t VALUES (?, ?, ?, ?, ?, ?), (?, ?, ?, ?, ?, ?)", 1, 1.5, 1.239, 1e6, 1, 2, 2, nil, 2, 3, 0, -1)
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	schema, err := m.GetTableSchema("t")
	var types []string
	for _, c := range schema {
		types = append(types, c.Name+" "+c.Type)
	}
	if fmt.Sprint(types, err) != "[id BIGINT a DECIMAL(10,2) b DOUBLE c DOUBLE f BOOLEAN g BIGINT] <nil>" {
		t.Errorf("types %v (%v)", types, err)
	}
	rows, err := m.QueryTable("t", 10, "")
	if fmt.Sprint(rows, err) != "[map[\x00rowid:1 a:1.50 b:1.239 c:1e+06 f:true g:2 id:1] map[\x00rowid:2 a:<nil> b:2 c:3 f:false g:-1 id:2]] <nil>" {
		t.Errorf("grid %q (%v)", rows, err)
	}
	ctx, dir := context.Background(), t.TempDir()
	out := filepath.Join(dir, "t.csv")
	_, err = m.ExportTable(ctx, "t", "csv", out, noProgress, "", nil, nil)
	data, _ := os.ReadFile(out)
	if got := fmt.Sprint(string(data), err); got != "\xef\xbb\xbfid,a,b,c,f,g\r\n1,1.50,1.239,1000000,true,2\r\n2,,2,3,false,-1\r\n<nil>" {
		t.Errorf("csv %q", got)
	}
	// Save as SQLite keeps every value: a typed column and id also the storage class; b and c, read as DOUBLE, are
	// written as REAL, as any DOUBLE column (decision D-L1). Save as DuckDB has the types of the grid
	cells := "SELECT * FROM sqlite_query('src', " + quoteLiteral(`SELECT typeof(id) || ' ' || quote(id), typeof(a) || ' ' || quote(a),
		typeof(b) || ' ' || quote(b), typeof(c) || ' ' || quote(c), typeof(f) || ' ' || quote(f), typeof(g) || ' ' || quote(g) FROM t ORDER BY rowid`) + ")"
	source := "[[integer 1 real 1.5 real 1.239 integer 1000000 integer 1 integer 2] [integer 2 null NULL integer 2 integer 3 integer 0 integer -1]]"
	if got := fmt.Sprint(queryText(t, m, cells)); got != source {
		t.Errorf("source cells %s", got)
	}
	want := "[[integer 1 real 1.5 real 1.239 real 1000000.0 integer 1 integer 2] [integer 2 null NULL real 2.0 real 3.0 integer 0 integer -1]]"
	for _, format := range []string{"sqlite", "duckdb"} {
		out := filepath.Join(dir, "saved."+format)
		_, err := m.ExportDatabase(ctx, format, out, noProgress)
		back := NewDBManager()
		if err == nil {
			err = back.Connect(out)
		}
		if err != nil {
			t.Fatalf("%s: %v", format, err)
		}
		got := ""
		if format == "sqlite" {
			got = fmt.Sprint(queryText(t, back, cells))
		} else {
			want = "[[BIGINT 1 DECIMAL(10,2) 1.50 DOUBLE 1.239 DOUBLE 1000000.0 BOOLEAN true BIGINT 2] [BIGINT 2 DECIMAL(10,2) NULL DOUBLE 2.0 DOUBLE 3.0 BOOLEAN false BIGINT -1]]"
			got = fmt.Sprint(queryText(t, back, `SELECT concat_ws(' ', typeof(id), id, typeof(a), coalesce(a::VARCHAR, 'NULL'), typeof(b), b,
				typeof(c), c, typeof(f), f, typeof(g), g) FROM t ORDER BY id`))
		}
		back.Close()
		if got != want {
			t.Errorf("Save as %s:\n got %s\nwant %s", format, got, want)
		}
	}
}

// REVISAO1 G-R (1.5.1, as Python and Tauri): a REAL column of a plain SQLite file holds a 64-bit double: Save as keeps
// it DOUBLE and exact (the cast to a 32-bit REAL is only for a converted Access file, whose REAL holds a Single)
func TestSaveAsKeepsSQLiteRealExact(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE r (id INTEGER, x REAL)")
	write("INSERT INTO w.r VALUES (?, ?), (?, ?)", 1, 0.1, 2, 1e300)
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	dir := t.TempDir()
	for format, want := range map[string]string{"sqlite": "real", "duckdb": "DOUBLE"} {
		out := filepath.Join(dir, "saved."+format)
		_, err := m.ExportDatabase(context.Background(), format, out, noProgress)
		back := NewDBManager()
		if err == nil {
			err = back.Connect(out)
		}
		q := "SELECT typeof(x), x FROM r ORDER BY id"
		if format == "sqlite" {
			q = "SELECT * FROM sqlite_query('src', " + quoteLiteral(q) + ")"
		}
		var types []string
		var values []float64
		if err == nil {
			var rows *sql.Rows
			if rows, err = back.conn.Query(q); err == nil {
				for rows.Next() {
					var typ string
					var x float64
					err = rows.Scan(&typ, &x)
					types, values = append(types, typ), append(values, x)
				}
				rows.Close()
			}
		}
		back.Close()
		if err != nil || len(values) != 2 || values[0] != 0.1 || values[1] != 1e300 || fmt.Sprint(types) != "["+want+" "+want+"]" {
			t.Errorf("Save as %s: types %v, values %v (%v)", format, types, values, err)
		}
	}
}

// owner 28/12: a 128-bit or unsigned column is an INTEGER in SQLite; a value beyond its 64 bits stops the save with the
// columns of every table and nothing written, and the save runs again with the largest value or the exact text
func TestSaveAsSQLiteKeepsWideIntegersExact(t *testing.T) {
	if !hasAsset(sqliteExtensionAsset) {
		t.Skip("no embedded sqlite extension (run a build first)")
	}
	dir := t.TempDir()
	src, out := filepath.Join(dir, "wide.duckdb"), filepath.Join(dir, "wide.sqlite")
	db, err := sql.Open("duckdb", src)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE w (h HUGEINT, i HUGEINT, u UBIGINT); INSERT INTO w VALUES (100, 9007199254740993, 18446744073709551615), (20, 1, 7), (3, NULL, NULL);
		CREATE TABLE x (n HUGEINT, p UHUGEINT); INSERT INTO x VALUES ('-170141183460469231731687303715884105728', '340282366920938463463374607431768211455'), ('-9223372036854775809', 0)`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(out, []byte("old"), 0o600); err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	defer m.Close()
	if err := m.Connect(src); err != nil {
		t.Fatal(err)
	}
	var wide *WideIntegers
	if _, err := m.ExportDatabase(context.Background(), "sqlite", out, noProgress); !errors.As(err, &wide) {
		t.Fatalf("no choice: %v, want WideIntegers", err)
	}
	columns := []WideColumn{{"w", "u", 1, "18446744073709551615", maxInt64}, {"x", "n", 2, "-170141183460469231731687303715884105728", minInt64},
		{"x", "p", 1, "340282366920938463463374607431768211455", maxInt64}}
	if !reflect.DeepEqual(wide.Columns, columns) {
		t.Errorf("columns %v, want %v", wide.Columns, columns)
	}
	old, err := os.ReadFile(out)
	if left, _ := filepath.Glob(filepath.Join(dir, "*")); err != nil || string(old) != "old" || !reflect.DeepEqual(left, []string{src, out}) {
		t.Errorf("no choice left %v, the target with %q", left, old)
	}
	for choice, want := range map[string]string{
		"limit": "[[INTEGER,INTEGER,INTEGER]] [[100 9007199254740993 9223372036854775807] [20 1 7] [3 NULL NULL]] [[-9223372036854775808 9223372036854775807] [-9223372036854775808 0]]",
		"text": "[[INTEGER,INTEGER,TEXT]] [[100 9007199254740993 '18446744073709551615'] [20 1 '7'] [3 NULL NULL]] " +
			"[['-170141183460469231731687303715884105728' '340282366920938463463374607431768211455'] ['-9223372036854775809' '0']]",
	} {
		if _, err := m.ExportDatabase(context.Background(), "sqlite", out, noProgress, choice); err != nil {
			t.Fatalf("%s: %v", choice, err)
		}
		back := NewDBManager()
		if err := back.Connect(out); err != nil {
			t.Fatal(err)
		}
		lite := func(q string) [][]string {
			return queryText(t, back, "SELECT * FROM sqlite_query('src', "+quoteLiteral(q)+")")
		}
		got := fmt.Sprint(lite("SELECT group_concat(type) FROM pragma_table_info('w')"), lite("SELECT quote(h), quote(i), quote(u) FROM w ORDER BY h DESC"),
			lite("SELECT quote(n), quote(p) FROM x ORDER BY rowid"))
		back.Close()
		if got != want {
			t.Errorf("%s:\n got %s\nwant %s", choice, got, want)
		}
	}
}

// REVISAO2 L2 (1.5.1): the DECIMAL flag never overflows: SQLite's abs() fails on -9223372036854775808, so a DECIMAL
// column holding it stopped the file from opening; it reads untyped (DOUBLE), as column c of the L test
func TestDecimalFlagOfTheSmallestInteger(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE n (id INTEGER, d DECIMAL(10,2))")
	write("INSERT INTO n VALUES (1, -9223372036854775808)")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	schema, err := m.GetTableSchema("n")
	var types []string
	for _, c := range schema {
		types = append(types, c.Name+" "+c.Type)
	}
	rows, err2 := m.QueryTable("n", 10, "")
	if fmt.Sprint(types, err, len(rows), err2) != "[id BIGINT d DOUBLE] <nil> 1 <nil>" {
		t.Errorf("types %v (%v), %d rows (%v)", types, err, len(rows), err2)
	}
}

// schemaText is the schema of table as "name TYPE" per column
func schemaText(t *testing.T, m *DBManager, table string) string {
	t.Helper()
	schema, err := m.GetTableSchema(table)
	var types []string
	for _, c := range schema {
		types = append(types, c.Name+" "+c.Type)
	}
	return fmt.Sprint(types, err)
}

// owner 29/12: the Schema tab and its export show the type and the NOT NULL written in the SQLite file, not DuckDB's
// (BIGINT, VARCHAR, and DOUBLE for a DECIMAL with a value that does not fit); a DuckDB file keeps its own types
func TestSchemaShowsTheTypesOfTheSQLiteFile(t *testing.T) {
	lite, write := sqliteWriter(t)
	write(`CREATE TABLE t (id INTEGER NOT NULL, nome TEXT, price DECIMAL(10,2), "at" DATETIME)`)
	write("INSERT INTO t VALUES (1, 'a', 1.239, '2020-01-02 03:04:05')")
	write("CREATE VIEW v AS SELECT id, id + 1 AS n FROM t")
	m := NewDBManager()
	defer m.Close()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	for table, want := range map[string]string{
		"t": "[{id BIGINT NO INTEGER 0} {nome VARCHAR YES TEXT 0} {price DOUBLE YES DECIMAL(10,2) 0} {at TIMESTAMP YES DATETIME 0}] <nil>",
		"v": "[{id BIGINT YES INTEGER 0} {n BIGINT YES  0}] <nil>",
	} {
		if schema, err := m.GetTableSchema(table); fmt.Sprint(schema, err) != want {
			t.Errorf("schema of %s: %v (%v), want %s", table, schema, err, want)
		}
	}
	out := filepath.Join(t.TempDir(), "schema.csv")
	_, err := m.ExportSchema(context.Background(), "t", "csv", out, noProgress)
	if data, _ := os.ReadFile(out); err != nil || !strings.Contains(string(data), "\r\nid,INTEGER,") || !strings.Contains(string(data), "\r\nprice,\"DECIMAL(10,2)\",") {
		t.Errorf("exported schema %q (%v)", data, err)
	}
}

// duckDB opens a new DuckDB file made with ddl
func duckDB(t *testing.T, ddl string) *DBManager {
	t.Helper()
	path := filepath.Join(t.TempDir(), "d.duckdb")
	db, err := sql.Open("duckdb", path)
	if err == nil {
		_, err = db.Exec(ddl)
		db.Close()
	}
	m := NewDBManager()
	if err == nil {
		err = m.Connect(path)
	}
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { m.Close() })
	return m
}

// csvLines is the CSV an export writes, its lines joined by "|"
func csvLines(t *testing.T, export func(out string) (Written, error)) string {
	t.Helper()
	out := filepath.Join(t.TempDir(), "out.csv")
	if _, err := export(out); err != nil {
		t.Fatal(err)
	}
	data, _ := os.ReadFile(out)
	return strings.ReplaceAll(strings.TrimSuffix(strings.TrimPrefix(string(data), "\xEF\xBB\xBF"), "\r\n"), "\r\n", "|")
}

// owner 31/12: Export > Current table writes the rows in the order of the grid (NULLs last, ties in the table order),
// all of them or the ones found, of a view too; with no order chosen, in the table order
func TestExportTableInTheOrderOfTheGrid(t *testing.T) {
	m := duckDB(t, `CREATE TABLE o (n INTEGER, s VARCHAR); INSERT INTO o VALUES (2, 'b'), (NULL, 'x'), (1, 'a'), (2, 'ab'); CREATE VIEW v AS FROM o`)
	for _, c := range []struct {
		table, search string
		by            *Sort
		want          string
	}{
		{"o", "", nil, "2,b|,x|1,a|2,ab"},
		{"o", "", &Sort{"n", true}, "2,b|2,ab|1,a|,x"},
		{"v", "", &Sort{"n", false}, "1,a|2,b|2,ab|,x"},
		{"o", "b", &Sort{"s", false}, "2,ab|2,b"},
	} {
		got := csvLines(t, func(out string) (Written, error) {
			return m.ExportTable(context.Background(), c.table, "csv", out, noProgress, c.search, nil, c.by)
		})
		if got != "n,s|"+c.want {
			t.Errorf("%s by %v: %s, want %s", c.table, c.by, got, c.want)
		}
		rows, err := m.QueryTableSorted(c.table, 100, 0, c.search, c.by)
		if grid := strings.ReplaceAll(strings.Trim(fmt.Sprint(ids(rows, "s")), "[]"), " ", ""); err != nil || grid != regexp.MustCompile(`[\d,|]`).ReplaceAllString(c.want, "") {
			t.Errorf("%s by %v: grid %s (%v), export %s", c.table, c.by, grid, err, c.want)
		}
	}
	if _, err := m.ExportTable(context.Background(), "o", "csv", filepath.Join(t.TempDir(), "x.csv"), noProgress, "", nil, &Sort{"nope", false}); err == nil {
		t.Error("the order by an unknown column must fail")
	}
}

// review of 31/12, as Python: a marked row of a view is the whole row, also where only a binary value, a list or a struct
// tells it apart (they were left out of the comparison: marking one row exported the three)
func TestMarkedRowsOfAViewWithBinaryAndLists(t *testing.T) {
	m := duckDB(t, `CREATE VIEW v AS SELECT * FROM (VALUES (1, 'ab'::BLOB, [1], {'k': 1}), (1, '\x01'::BLOB, [1], {'k': 1}), (1, 'ab'::BLOB, [1, 2], {'k': 1}), (1, 'ab'::BLOB, [1], {'k': 2})) t(n, b, l, s)`)
	ctx := context.Background()
	rows, err := m.QueryTable("v", 100, "")
	if err != nil || len(rows) != 4 {
		t.Fatalf("rows %v (%v)", rows, err)
	}
	for i, row := range rows {
		marks := []map[string]any{uiValue(t, row).(map[string]any)}
		marked, err := m.MarkedRows("v", marks)
		if err != nil || !reflect.DeepEqual(marked, rows[i:i+1]) {
			t.Errorf("row %d: marked %v (%v)", i, marked, err)
		}
		found, err := m.TermRows(ctx, "v", []string{"1"}, false, 0, marks)
		if err != nil || !reflect.DeepEqual(found.Rows, rows[i:i+1]) || len(found.Columns) != 4 {
			t.Errorf("row %d: found %v (%v)", i, found, err)
		}
		got := csvLines(t, func(out string) (Written, error) { return m.ExportMarked(ctx, "v", marks, "csv", out, noProgress) })
		if !strings.HasPrefix(got, "n,b,l,s|1,") || strings.Count(got, "|") != 1 {
			t.Errorf("row %d: export %s", i, got)
		}
	}
}

// owner 31/12: the Schema of a table with a primary key gives the position of each column in it (a SQLite file) or 1 (DuckDB
// keeps no order); its export has the column too, the one of the database stays with four
func TestSchemaShowsThePrimaryKey(t *testing.T) {
	defer i18n.SetLang(i18n.Lang())
	i18n.SetLang("en")
	lite, write := sqliteWriter(t)
	write("CREATE TABLE p (x INTEGER NOT NULL, y TEXT, z TEXT, PRIMARY KEY (z, x))")
	write("CREATE TABLE q (a TEXT)")
	sqlite := NewDBManager()
	if err := sqlite.Connect(lite); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { sqlite.Close() })
	duck := duckDB(t, "CREATE TABLE p (x INTEGER, y VARCHAR, z VARCHAR, PRIMARY KEY (z, x)); CREATE TABLE q (a VARCHAR)")
	for m, want := range map[*DBManager]string{
		sqlite: "Column,Type,Nullable,Primary key|x,INTEGER,No,2|y,TEXT,Yes,|z,TEXT,Yes,1",
		duck:   "Column,Type,Nullable,Primary key|x,INTEGER,No,1|y,VARCHAR,Yes,|z,VARCHAR,No,1",
	} {
		sameSchemas(t, m)
		export := func(table string) string {
			return csvLines(t, func(out string) (Written, error) {
				return m.ExportSchema(context.Background(), table, "csv", out, noProgress)
			})
		}
		if got := export("p"); got != want {
			t.Errorf("%s: %s, want %s", m.Source(), got, want)
		}
		if got := export("q"); !strings.HasPrefix(got, "Column,Type,Nullable|a,") {
			t.Errorf("%s, no key: %s", m.Source(), got)
		}
		if got := export(""); !strings.HasPrefix(got, "Table,Column,Type,Nullable|p,x,") {
			t.Errorf("%s, database: %s", m.Source(), got)
		}
	}
}

// owner 31/12: the SQL tab tells how long the query took, without the time of the screen
func TestRunQueryTellsItsTime(t *testing.T) {
	m := duckDB(t, "CREATE TABLE t (a INTEGER)")
	start := time.Now()
	res, err := m.RunQuery(context.Background(), "SELECT count(*) FROM range(3000) a, range(30000) b WHERE a.range % 7 = b.range % 7", 10)
	if spent := time.Since(start).Milliseconds(); err != nil || res.Ms < 1 || res.Ms > spent {
		t.Errorf("%d ms of %d (%v)", res.Ms, spent, err)
	}
}

// csvColumn is the text of column i in the CSV export of table, header first
func csvColumn(t *testing.T, m *DBManager, table string, i int) []string {
	t.Helper()
	out := filepath.Join(t.TempDir(), "out.csv")
	if _, err := m.ExportTable(context.Background(), table, "csv", out, noProgress, "", nil, nil); err != nil {
		t.Fatal(err)
	}
	data, _ := os.ReadFile(out)
	var col []string
	for _, line := range strings.Split(strings.TrimSpace(string(data)), "\r\n") {
		col = append(col, strings.Split(line, ",")[i])
	}
	return col
}

// REVISAO3 M (1.5.1): DuckDB multiplies by 10^s in double, so a DECIMAL value with too many digits in all changes in the
// cast although round(c, s) = c in SQLite: such a column reads as DOUBLE, exact
func TestDecimalTooLargeToConvertExactly(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE m (id INTEGER, a DECIMAL(18,2), b DECIMAL(16,1), c DECIMAL(18,2))")
	write("INSERT INTO w.m VALUES (?, ?, ?, ?), (?, ?, ?, ?)", 1, 90782541791057.33, 999999999999999.9, 1.25, 2, nil, nil, 2.5)
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if got := schemaText(t, m, "m"); got != "[id BIGINT a DOUBLE b DOUBLE c DECIMAL(18,2)] <nil>" {
		t.Errorf("types %s", got)
	}
	rows, err := m.QueryTable("m", 10, "")
	if err != nil || len(rows) != 2 || rows[0]["a"] != 90782541791057.33 || rows[0]["b"] != 999999999999999.9 {
		t.Errorf("grid %q (%v)", rows, err)
	}
	if got := fmt.Sprint(csvColumn(t, m, "m", 3)); got != "[c 1.25 2.50]" {
		t.Errorf("csv column c %s", got)
	}
}

// REVISAO3 V (1.5.1): a SQLite view that fails when it runs makes its flag query fail; its columns read without the
// cast and the file still opens
func TestFailingFlagQueryDoesNotStopTheOpen(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE t (id INTEGER, d DECIMAL(10,2), n INTEGER)")
	write("INSERT INTO w.t VALUES (?, ?, ?), (?, ?, ?)", 1, 1.5, 1, 2, 2.5, -9223372036854775808)
	write("CREATE VIEW v AS SELECT DISTINCT d, abs(n) AS a FROM t")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if got := schemaText(t, m, "t"); got != "[id BIGINT d DECIMAL(10,2) n BIGINT] <nil>" {
		t.Errorf("types %s", got)
	}
	if got := fmt.Sprint(csvColumn(t, m, "t", 1)); got != "[d 1.50 2.50]" {
		t.Errorf("csv column d %s", got)
	}
}

// REVISAO3 Z (1.5.1): DuckDB refuses DECIMAL(0,0), so a column declared with precision 0 reads as without the
// declared type
func TestDecimalOfPrecisionZero(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE z (id INTEGER, d DECIMAL(0,0))")
	write("INSERT INTO z VALUES (1, 0)")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	rows, err := m.QueryTable("z", 10, "")
	if got := schemaText(t, m, "z"); err != nil || len(rows) != 1 || strings.Contains(got, "d DECIMAL") {
		t.Errorf("types %s, %d rows (%v)", got, len(rows), err)
	}
}

// REVISAO4 R1 (1.5.1): the decimal part of the fit check runs in DuckDB, so the same file opens with the same types
// every time (the SQLite inside the extension rounds differently from run to run)
func TestDecimalFitIsTheSameOnEveryOpen(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE q (id INTEGER, x DECIMAL(15,2), y DECIMAL(10,2))")
	write("INSERT INTO w.q VALUES (?, ?, ?), (?, ?, ?), (?, ?, ?)", 1, 1234567890123.45, 1.239, 2, 0.07, 1.5, 3, 98765432109.87, nil)
	for i := range 30 {
		m := NewDBManager()
		if err := m.Connect(lite); err != nil {
			t.Fatal(err)
		}
		types, x := schemaText(t, m, "q"), fmt.Sprint(csvColumn(t, m, "q", 1))
		m.Close()
		if types != "[id BIGINT x DECIMAL(15,2) y DOUBLE] <nil>" || x != "[x 1234567890123.45 0.07 98765432109.87]" {
			t.Fatalf("open %d: types %s, csv column x %s", i+1, types, x)
		}
	}
}

// REVISAO5 T (1.5.1): a value that rounds past the DECIMAL type in the DuckDB check drops only its own column, not
// every DECIMAL column of the table
func TestDecimalCheckRoundingPastTheType(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE w (id INTEGER, x DECIMAL(10,2), y DECIMAL(10,2))")
	write("INSERT INTO w.w VALUES (?, ?, ?), (?, ?, ?)", 1, 99999999.999, 1.5, 2, 1.25, 3)
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if got := schemaText(t, m, "w"); got != "[id BIGINT x DOUBLE y DECIMAL(10,2)] <nil>" {
		t.Errorf("types %s", got)
	}
	if got := fmt.Sprint(csvColumn(t, m, "w", 2)); got != "[y 1.50 3.00]" {
		t.Errorf("csv column y %s", got)
	}
}

// REVISAO5 I (1.5.1, as Tauri): an INTEGER at or above M whose cast is exact (|c| * 5^s < 2^53) keeps the DECIMAL type
func TestDecimalIntegerWithExactCast(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE i (id INTEGER, a DECIMAL(38,10), b DECIMAL(18,0), c DECIMAL(38,10))")
	write("INSERT INTO w.i VALUES (?, ?, ?, ?), (?, ?, ?, ?)", 1, 200000, 1125899906842625, 200000, 2, 7, 3, 1000000000)
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if got := schemaText(t, m, "i"); got != "[id BIGINT a DECIMAL(38,10) b DECIMAL(18,0) c DOUBLE] <nil>" {
		t.Errorf("types %s", got)
	}
	if got := fmt.Sprint(csvColumn(t, m, "i", 1), csvColumn(t, m, "i", 2)); got != "[a 200000.0000000000 7.0000000000] [b 1125899906842625 3]" {
		t.Errorf("csv columns a, b %s", got)
	}
}

// REVISAO6 D (1.5.1, as Tauri): DECIMAL(p) or NUMERIC(p) with one number is DECIMAL(p,0)
func TestDecimalWithPrecisionOnly(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE d1 (id INTEGER, a DECIMAL(10), b NUMERIC(5))")
	write("INSERT INTO d1 VALUES (1, 3, 7), (2, 12, NULL)")
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if got := schemaText(t, m, "d1"); got != "[id BIGINT a DECIMAL(10,0) b DECIMAL(5,0)] <nil>" {
		t.Errorf("types %s", got)
	}
	if got := fmt.Sprint(csvColumn(t, m, "d1", 1), csvColumn(t, m, "d1", 2)); got != "[a 3 12] [b 7 ]" {
		t.Errorf("csv columns a, b %q", got)
	}
}

// REVISAO7 A (1.5.1): a table with a column named as the row key gets no keyed SELECT; it reads as a view does
func TestColumnNamedAsTheRowKey(t *testing.T) {
	lite, write := sqliteWriter(t)
	write("CREATE TABLE u (mdb2sql_id INTEGER, price DECIMAL(10,2))")
	write("INSERT INTO w.u VALUES (?, ?), (?, ?)", 5, 1.5, 6, 2.25)
	m := NewDBManager()
	if err := m.Connect(lite); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	if got := schemaText(t, m, "u"); got != "[mdb2sql_id BIGINT price DECIMAL(10,2)] <nil>" {
		t.Errorf("types %s", got)
	}
	rows, err := m.QueryTableSorted("u", 10, 0, "", &Sort{})
	if fmt.Sprint(rows, err) != "[map[\x00row:{'mdb2sql_id': 5, 'price': 1.50} mdb2sql_id:5 price:1.50] map[\x00row:{'mdb2sql_id': 6, 'price': 2.25} mdb2sql_id:6 price:2.25]] <nil>" {
		t.Errorf("grid %q (%v)", rows, err)
	}
}

// a table whose name has a dot, quotes, a space or other signs, in a folder with a space and an apostrophe: columns,
// rows, count, term search and export work as for any table, in a DuckDB file and in the SQLite file saved from it
func TestOddTableNamesAndPathsWork(t *testing.T) {
	names := []string{"a.b", `we"ird`, "it's", "sp ace", "100%", "ção", `back\slash`, "[x]"}
	dir := filepath.Join(t.TempDir(), "odd dir's")
	path := filepath.Join(dir, "the file.duckdb")
	err := os.Mkdir(dir, 0o755)
	if db, e := sql.Open("duckdb", path); err == nil && e == nil {
		for _, n := range names {
			if _, e := db.Exec("CREATE TABLE " + quoteIdent(n) + " AS SELECT 1 AS " + quoteIdent(n) + ", 'x' AS v"); e != nil {
				err = e
			}
		}
		db.Close()
	}
	m := NewDBManager()
	defer m.Close()
	for _, file := range []string{path, filepath.Join(dir, "out the file.duckdb.sqlite")} {
		if err == nil {
			err = m.Connect(file)
		}
		if err != nil {
			t.Fatal(err)
		}
		sameSchemas(t, m)
		for _, n := range names {
			schema, e1 := m.GetTableSchema(n)
			rows, e2 := m.QueryTable(n, 10, "x")
			count, e3 := m.GetRowCount(n, "")
			if e1 != nil || e2 != nil || e3 != nil || len(schema) != 2 || schema[0].Name != n || len(rows) != 1 || count != 1 {
				t.Errorf("%s, %s: columns %v (%v), rows %v (%v), count %d (%v)", filepath.Base(file), n, schema, e1, rows, e2, count, e3)
			}
		}
		res, e4 := m.SearchTerms(context.Background(), []string{"x"}, false, "", Ignore{}, noProgress)
		if e4 != nil || len(res.Hits) != len(names) {
			t.Errorf("%s: search hits %d of %d (%v)", filepath.Base(file), len(res.Hits), len(names), e4)
		}
		for _, format := range []string{"xlsx", "sqlite"} { // the SQLite written from the DuckDB file is the second file
			if _, e := m.ExportDatabase(context.Background(), format, filepath.Join(dir, "out "+filepath.Base(file)+"."+format), noProgress); e != nil {
				t.Errorf("%s: export %s: %v", filepath.Base(file), format, e)
			}
		}
	}
}

// 1.5.1: the columns of every table, read in one query, are the ones PRAGMA table_info gives table by table; a
// table without a rowid is asked once (it was asked again at every search)
func sameSchemas(t *testing.T, m *DBManager) {
	t.Helper()
	m.allSchemas()
	for _, tb := range m.tableList {
		kept, _ := m.schemas.LoadAndDelete(tb)
		one, _ := kept.([]ColumnSchema)
		if fresh, err := m.tableSchema(tb); err != nil || !slices.Equal(one, fresh) {
			t.Errorf("%s: columns in one query %v, by PRAGMA %v (%v)", tb, one, fresh, err)
		}
	}
}

// Help > About names the embedded mdbtools with the version of its VERSION.txt (standard item 21, as Rust)
func TestMdbtoolsVersionLabel(t *testing.T) {
	for text, want := range map[string]string{
		"mdbtools 1.0.1 (8eedb1b) - Windows amd64, static, no iconv/GLib.\r\n": "mdbtools 1.0.1",
		"":               "mdbtools",
		"something else": "mdbtools",
	} {
		if got := mdbtoolsVersionLabel(text); got != want {
			t.Errorf("%q: %q, want %q", text, got, want)
		}
	}
}

// standard item 6: the table list shows each table's row count (as Zig), in table list order; a cancel stops it
func TestTableCounts(t *testing.T) {
	m := NewDBManager()
	if err := m.Connect(fixtureDB(t)); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	tables, _ := m.ListTables()
	counts, err := m.TableCounts(context.Background())
	if err != nil || len(counts) != len(tables) {
		t.Fatalf("counts %v for %v: %v", counts, tables, err)
	}
	want := map[string]int{"Pontos A": 3, "seven": 7, "vazia": 0}
	for i, table := range tables {
		if counts[i] != want[table] {
			t.Errorf("%s: %d rows, want %d", table, counts[i], want[table])
		}
	}
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	if _, err := m.TableCounts(ctx); err == nil {
		t.Error("a cancelled count must fail")
	}
}

// wave 2.1 (30/11): the counts go countBlock tables per query and a SQLite file is counted by SQLite itself. 70 tables
// (three blocks), table i with i rows, names with both quotes; the same counts from the DuckDB file and its SQLite copy
// review 1.4.1: a table that cannot be counted (a view of a dropped table) gets -1; the others keep their counts
// (one broken table aborted all the counts of the file)
func TestTableCountsSkipABrokenView(t *testing.T) {
	path := filepath.Join(t.TempDir(), "broken.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	for _, q := range []string{
		`CREATE TABLE a AS SELECT range AS n FROM range(3)`,
		`CREATE TABLE c AS SELECT 1 AS n`,
		`CREATE VIEW b AS SELECT * FROM c`,
		`DROP TABLE c`,
		`CREATE TABLE d AS SELECT range AS n FROM range(2)`,
	} {
		if _, err := db.Exec(q); err != nil {
			t.Fatal(q, err)
		}
	}
	db.Close()
	m := NewDBManager()
	defer m.Close()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	tables, _ := m.ListTables()
	counts, err := m.TableCounts(context.Background())
	if err != nil {
		t.Fatal(err)
	}
	got := map[string]int{}
	for i, table := range tables {
		got[table] = counts[i]
	}
	if got["a"] != 3 || got["d"] != 2 || got["b"] != -1 {
		t.Fatalf("counts %v for tables %v", got, tables)
	}
}

func TestTableCountsInBlocks(t *testing.T) {
	path := filepath.Join(t.TempDir(), "many.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	for i := range 70 {
		if _, err := db.Exec(fmt.Sprintf(`CREATE TABLE %s AS SELECT range AS n FROM range(%d)`, quoteIdent(fmt.Sprintf(`t'"%02d`, i)), i)); err != nil {
			t.Fatal(err)
		}
	}
	db.Close()
	m := NewDBManager()
	defer m.Close()
	files := []string{path}
	if hasAsset(sqliteExtensionAsset) {
		if err := m.Connect(path); err != nil {
			t.Fatal(err)
		}
		lite := filepath.Join(t.TempDir(), "many.sqlite")
		if _, err := m.ExportDatabase(context.Background(), "sqlite", lite, func(int, int, string) {}); err != nil {
			t.Fatal(err)
		}
		files = append(files, lite)
	} else {
		t.Log("no embedded sqlite extension: SQLite not checked (run a build first)")
	}
	for _, f := range files {
		if err := m.Connect(f); err != nil {
			t.Fatal(err)
		}
		tables, _ := m.ListTables()
		counts, err := m.TableCounts(context.Background())
		if err != nil || len(counts) != 70 || len(tables) != 70 {
			t.Fatalf("%s: counts %v for %d tables: %v", m.Source(), counts, len(tables), err)
		}
		for i, table := range tables {
			if want, _ := strconv.Atoi(table[3:]); counts[i] != want {
				t.Errorf("%s %s: %d rows, want %d", m.Source(), table, counts[i], want)
			}
		}
	}
}

func TestExportXLSXSplitsSheets(t *testing.T) {
	old := MaxExcelDataRows
	MaxExcelDataRows = 3
	t.Cleanup(func() { MaxExcelDataRows = old })
	m := NewDBManager()
	if err := m.Connect(fixtureDB(t)); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	out := filepath.Join(t.TempDir(), "all.xlsx")
	var steps []string
	_, err := m.ExportDatabase(context.Background(), "xlsx", out, func(done, total int, label string) {
		steps = append(steps, label)
	})
	if err != nil {
		t.Fatal(err)
	}
	f, err := excelize.OpenFile(out)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	want := map[string]int{"Pontos A": 3, "seven": 3, "seven (2)": 3, "seven (3)": 1, "vazia": 0}
	if got := f.GetSheetList(); len(got) != len(want) {
		t.Fatalf("sheets %v", got)
	}
	for sheet, n := range want {
		rows, err := f.GetRows(sheet)
		if err != nil || len(rows) != n+1 || rows[0][0] == "" {
			t.Errorf("sheet %q: %d rows (want header + %d) %v", sheet, len(rows), n, err)
		}
	}
	// the dimension must cover the data: openpyxl read-only (pandas) trusts it
	for sheet, want := range map[string]string{"Pontos A": "A1:F4", "seven": "A1:A4", "seven (3)": "A1:A2", "vazia": "A1:A1"} {
		if got, _ := f.GetSheetDimension(sheet); got != want {
			t.Errorf("dimension of %q = %q, want %q", sheet, got, want)
		}
	}
	// numbers stay numbers; text with accents survives
	if v, _ := f.GetCellValue("Pontos A", "B2"); v != "12.34" {
		t.Errorf("decimal cell %q", v)
	}
	if v, _ := f.GetCellValue("Pontos A", "D2"); v != `LÍMITE "a", b` {
		t.Errorf("text cell %q", v)
	}
	if typ, _ := f.GetCellType("Pontos A", "C2"); typ != excelize.CellTypeNumber && typ != excelize.CellTypeUnset {
		t.Errorf("double cell type %v", typ)
	}
	if len(steps) != 4 {
		t.Errorf("progress labels %v", steps)
	}
}

// audit item 2: the old temp name "<name>.partial.<ext>" deleted a user file with that name (and its .wal), and
// the target was removed before the rename. Now other files and the old target survive every outcome.
func TestExportKeepsOtherFilesAndOldTarget(t *testing.T) {
	src := fixtureDB(t)
	m := NewDBManager()
	if err := m.Connect(src); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	dir := t.TempDir()
	noop := func(int, int, string) {}
	write := func(name, text string) {
		if err := os.WriteFile(filepath.Join(dir, name), []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	check := func(name, want string) {
		t.Helper()
		if data, err := os.ReadFile(filepath.Join(dir, name)); err != nil || string(data) != want {
			t.Errorf("%s: %q %v, want %q", name, data, err, want)
		}
	}
	out := filepath.Join(dir, "p.csv")
	write("p.csv", "old target")
	write("p.partial.csv", "user file")
	write("p.partial.csv.wal", "user wal")

	if _, err := m.ExportTable(context.Background(), "nope", "csv", out, noop, "", nil, nil); err == nil {
		t.Fatal("unknown table must fail")
	}
	check("p.csv", "old target") // failed export: old target intact
	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	if _, err := m.ExportTable(ctx, "Pontos A", "csv", out, noop, "", nil, nil); err == nil {
		t.Fatal("cancelled export must fail")
	}
	check("p.csv", "old target")
	if _, err := m.ExportTable(context.Background(), "Pontos A", "csv", out, noop, "", nil, nil); err != nil {
		t.Fatal(err)
	}
	if data, _ := os.ReadFile(out); !strings.HasPrefix(string(data), "\xEF\xBB\xBFid,") {
		t.Errorf("target not replaced: %q", data)
	}
	check("p.partial.csv", "user file")
	check("p.partial.csv.wal", "user wal")
	if left, _ := filepath.Glob(filepath.Join(dir, ".mdb2sql-export-*")); len(left) != 0 {
		t.Errorf("temporary folder left behind: %v", left)
	}
}

func TestExportTableCSVAndDatabases(t *testing.T) {
	src := fixtureDB(t)
	m := NewDBManager()
	if err := m.Connect(src); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	dir := t.TempDir()
	noop := func(int, int, string) {}

	csvPath := filepath.Join(dir, "p.csv")
	if _, err := m.ExportTable(context.Background(), "Pontos A", "csv", csvPath, noop, "", nil, nil); err != nil {
		t.Fatal(err)
	}
	data, _ := os.ReadFile(csvPath)
	want := "\xEF\xBB\xBFid,valor,x,nome,ok,em\r\n1,12.34,0.5,\"LÍMITE \"\"a\"\", b\",true,2026-07-14 10:20:30\r\n" +
		"2,,,,,\r\n3,-1.00,1000000,,false,2026-01-02\r\n"
	if string(data) != want {
		t.Errorf("csv:\n%q\nwant\n%q", data, want)
	}
	if _, err := m.ExportTable(context.Background(), "nope", "csv", csvPath, noop, "", nil, nil); err == nil {
		t.Error("unknown table must fail")
	}
	// standard item 17: with the search active the user may export only the rows found (search and value filters)
	found := filepath.Join(dir, "found.csv")
	if _, err := m.ExportTable(context.Background(), "Pontos A", "csv", found, noop, "limite", []Filter{{"ok", true}}, nil); err != nil {
		t.Fatal(err)
	}
	if data, _ := os.ReadFile(found); string(data) != "\xEF\xBB\xBFid,valor,x,nome,ok,em\r\n1,12.34,0.5,\"LÍMITE \"\"a\"\", b\",true,2026-07-14 10:20:30\r\n" {
		t.Errorf("rows found to csv: %q", data)
	}
	foundX := filepath.Join(dir, "found.xlsx")
	if _, err := m.ExportTable(context.Background(), "Pontos A", "xlsx", foundX, noop, "", []Filter{{"id", float64(3)}}, nil); err != nil {
		t.Fatal(err)
	}
	if f, err := excelize.OpenFile(foundX); err != nil {
		t.Error(err)
	} else {
		rows, _ := f.GetRows("Pontos A")
		f.Close()
		if len(rows) != 2 || rows[1][0] != "3" {
			t.Errorf("rows found to xlsx: %v", rows)
		}
	}
	if _, err := m.ExportDatabase(context.Background(), "duckdb", src, noop); err == nil {
		t.Error("exporting over the open file must fail")
	}

	formats := []string{"duckdb"}
	if hasAsset(sqliteExtensionAsset) {
		formats = append(formats, "sqlite")
	}
	for _, format := range formats {
		out := filepath.Join(dir, "copy."+format)
		if _, err := m.ExportDatabase(context.Background(), format, out, noop); err != nil {
			t.Fatalf("%s: %v", format, err)
		}
		if left, _ := filepath.Glob(filepath.Join(dir, ".mdb2sql-export-*")); len(left) != 0 {
			t.Errorf("%s: temporary folder left behind: %v", format, left)
		}
		back := NewDBManager()
		if err := back.Connect(out); err != nil {
			t.Fatal(err)
		}
		tables, _ := back.ListTables()
		res, err := back.RunQuery(context.Background(), `SELECT nome FROM "Pontos A" WHERE id = 1`, 5)
		// 1.5.1: the screen shows a DECIMAL as text with its scale; the file written keeps its type and its value
		typed := `SELECT typeof(valor) || ' ' || CAST(valor AS VARCHAR) AS k FROM "Pontos A" WHERE id = 3`
		if format == "sqlite" {
			typed = `SELECT * FROM sqlite_query('src', 'SELECT p.type || '' '' || typeof(valor) || '' '' || valor AS k FROM pragma_table_info(''Pontos A'') p, "Pontos A" WHERE p.name = ''valor'' AND id = 3')`
		}
		if kind, e := back.RunQuery(context.Background(), typed, 5); e != nil || kind.Rows[0]["k"] != map[string]string{"duckdb": "DECIMAL(10,2) -1.00", "sqlite": "DECIMAL(10,2) integer -1"}[format] {
			t.Errorf("%s: DECIMAL written as %v (%v)", format, kind.Rows, e)
		}
		back.Close()
		if err != nil || len(tables) != 3 || res.Rows[0]["nome"] != `LÍMITE "a", b` {
			t.Errorf("%s: tables %v, rows %v, %v", format, tables, res.Rows, err)
		}
	}

	ctx, cancel := context.WithCancel(context.Background())
	cancel()
	out := filepath.Join(dir, "cancelled.xlsx")
	if _, err := m.ExportDatabase(ctx, "xlsx", out, noop); err == nil || !strings.Contains(err.Error(), "cancel") {
		t.Errorf("cancelled export: %v", err)
	}
	if entries, _ := filepath.Glob(filepath.Join(dir, "cancelled*")); len(entries) != 0 {
		t.Errorf("cancelled export left %v", entries)
	}
}
