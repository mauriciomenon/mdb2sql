package backend

import (
	"context"
	"database/sql"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"reflect"
	"runtime"
	"slices"
	"sort"
	"strconv"
	"strings"
	"testing"

	"github.com/xuri/excelize/v2"

	"mdb2sql/i18n"
)

// featureDBs: one DuckDB file and, when the sqlite extension is embedded (after a build), the same data as SQLite
// (there the view "dupla" is a table). Tables in list order: dupla, outra, pontos, termos, vazia.
func featureDBs(t *testing.T) map[string]string {
	t.Helper()
	dir := t.TempDir()
	duck := filepath.Join(dir, "f.duckdb")
	db, err := sql.Open("duckdb", duck)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE pontos (id INTEGER, nome VARCHAR, sub VARCHAR, num INTEGER, valor DOUBLE);
		INSERT INTO pontos VALUES (1, 'GERADOR A', 'U9A', 10, 1.5), (2, ' gerador a ', 'U9A', 20, 2), (3, 'Turbina B', 'gerador a', 30, 3),
		                          (4, 'Turbina C', NULL, 238, 4), (5, 'GERADOR A', 'GERADOR A', 50, 5);
		CREATE TABLE outra (codigo VARCHAR, obs VARCHAR); INSERT INTO outra VALUES ('238', 'turbina b fora'), ('x', NULL);
		CREATE TABLE termos ("Term" VARCHAR, x INTEGER); INSERT INTO termos VALUES ('gerador a', 1);
		CREATE TABLE vazia (a INTEGER);
		CREATE VIEW dupla AS SELECT * FROM (VALUES ('a', 1), ('a', 1), ('b', 2)) v(k, n);`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	files := map[string]string{SourceDuckDB: duck}
	if hasAsset(sqliteExtensionAsset) {
		m := NewDBManager()
		if err := m.Connect(duck); err != nil {
			t.Fatal(err)
		}
		lite := filepath.Join(dir, "f.sqlite")
		if _, err := m.ExportDatabase(context.Background(), "sqlite", lite, func(int, int, string) {}); err != nil {
			t.Fatal(err)
		}
		m.Close()
		files[SourceSQLite] = lite
	}
	return files
}

// eachFeatureDB runs the test on the DuckDB file and on the SQLite file
func eachFeatureDB(t *testing.T, test func(t *testing.T, m *DBManager, source string)) {
	for source, file := range featureDBs(t) {
		t.Run(source, func(t *testing.T) {
			m := NewDBManager()
			if err := m.Connect(file); err != nil {
				t.Fatal(err)
			}
			defer m.Close()
			test(t, m, source)
		})
	}
}

func noProgress(int, int, string) {}

// 1.5.1 (audit): E'...' (the backslash escapes), $$...$$, $tag$...$tag$ and nested /* */ are text or comment, as in
// DuckDB: a writing function after them is a call (refused), inside them it is not
func TestCalledFunctionsKnowsEveryText(t *testing.T) {
	for q, refused := range map[string]bool{
		`SELECT E'\'' AS a, * FROM sqlite_attach('x')`: true, `SELECT $$'$$ AS a, * FROM sqlite_attach('x')`: true,
		`SELECT $t$'$t$ AS a, * FROM sqlite_attach('x')`: true, `SELECT 1 AS a$$, * FROM sqlite_attach('x')`: true,
		`SELECT 1 /* a /* b */ sqlite_attach( */`: false, `SELECT E'\' sqlite_attach(' AS a`: false,
		`SELECT $$ sqlite_attach('x') $$`: false,
	} {
		if got := checkFunctions(q) != nil; got != refused {
			t.Errorf("%s: refused %v, want %v", q, got, refused)
		}
	}
}

// section 5: the SQL tab runs reads only, classified by DuckDB's statement type; nothing else runs at all, and the
// file, its copy and the in-memory catalog stay as they were
func TestSQLTabIsReadOnly(t *testing.T) {
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		ctx := context.Background()
		for _, q := range []string{
			`SELECT * FROM pontos`, `FROM pontos`, `WITH a AS (SELECT 1 AS x) SELECT * FROM a`, `VALUES (1)`, `SHOW TABLES`,
			`DESCRIBE pontos`, `SUMMARIZE pontos`, `EXPLAIN SELECT * FROM pontos`, `EXPLAIN ANALYZE SELECT count(*) FROM pontos`,
			`PRAGMA table_info('pontos')`, `PRAGMA database_size`, `select 1;`, `SELECT 1; SELECT 2 AS two`,
			`PIVOT pontos ON sub USING count(*)`,
			`SELECT 'sqlite_attach(x) it''s' AS s /* checkpoint() */ -- force_checkpoint()`, // names in text and comments are no calls
		} {
			res, err := m.RunQuery(ctx, q, 10)
			if err != nil || len(res.Columns) == 0 {
				t.Errorf("read refused: %s: %v", q, err)
			}
			if q == `SELECT 1; SELECT 2 AS two` && !reflect.DeepEqual(res.Columns, []string{"two"}) {
				t.Errorf("script of reads: columns %v", res.Columns)
			}
		}
		target := filepath.Join(t.TempDir(), "copied.csv")
		refused := i18n.T("err.sqlReadOnly")
		for _, q := range []string{
			`INSERT INTO pontos VALUES (9, 'z', 'z', 9, 9)`, `UPDATE pontos SET id = 0`, `DELETE FROM pontos`, `DROP TABLE pontos`,
			`ALTER TABLE pontos ADD COLUMN q INTEGER`, `CREATE TABLE memory.main.zz (a INTEGER)`, `CREATE TEMP TABLE zz (a INTEGER)`,
			`CREATE VIEW memory.main.zv AS SELECT 1`, `COPY pontos TO ` + quoteLiteral(target), `SET threads = 2`, `PRAGMA threads = 2`,
			`USE memory`, `ATTACH ':memory:' AS zm`, `DETACH src`, `BEGIN`, `COMMIT`, `CALL pragma_table_info('pontos')`, `CHECKPOINT`,
			`VACUUM`, `SELECT 1; CREATE TABLE memory.main.zz (a INTEGER)`, `CREATE TABLE memory.main.zz (a INTEGER); SELECT 1`,
			`COMMIT; CREATE TABLE memory.main.zz (a INTEGER); SELECT 1`,
			// review 26/11 (B1): a SELECT whose table function attaches or writes
			`SELECT * FROM sqlite_attach(` + quoteLiteral(filepath.Join(t.TempDir(), "outro.sqlite")) + `, overwrite=true)`,
			`FROM SQLITE_ATTACH('x.sqlite')`, `SELECT * FROM checkpoint()`, `SELECT 1; SELECT * FROM force_checkpoint()`,
			`SELECT * FROM (SELECT * FROM postgres_attach('dbname=x')) s`,
			// audit 1.5.1: EXPLAIN ANALYZE runs what it explains and a COPY ... TO wrote the file (the read-only transaction
			// does not stop it): EXPLAIN only of a query, alone and without a comment, as Tauri
			`EXPLAIN ANALYZE COPY pontos TO ` + quoteLiteral(target), `explain analyse copy (select 1) to ` + quoteLiteral(target),
			`EXPLAIN (ANALYZE) COPY pontos TO ` + quoteLiteral(target), `EXPLAIN ANALYZE /* x */ COPY pontos TO ` + quoteLiteral(target),
			`EXPLAIN ANALYZE SELECT 1; SELECT 2`, `EXPLAIN (FORMAT 'json') SELECT 1`,
			`EXPLAIN ANALYZE (FORMAT JSON) COPY pontos TO ` + quoteLiteral(target), // 1.5.1: the inner text is no statement
		} {
			if _, err := m.RunQuery(ctx, q, 10); err == nil || err.Error() != refused {
				t.Errorf("write not refused: %s: %v", q, err)
			}
			if _, err := m.ExportQuery(ctx, q, "csv", filepath.Join(t.TempDir(), "q.csv"), noProgress); err == nil || err.Error() != refused {
				t.Errorf("export of a write not refused: %s: %v", q, err)
			}
		}
		// EXPLAIN is a read for DuckDB, but EXPLAIN ANALYZE runs what it explains: the read-only transaction stops it
		if _, err := m.RunQuery(ctx, `EXPLAIN ANALYZE CREATE TABLE memory.main.zz AS SELECT 1 AS a`, 10); err == nil {
			t.Error("EXPLAIN ANALYZE of a CREATE ran")
		}
		// a query the engine cannot run says why, in the engine's words
		if _, err := m.RunQuery(ctx, `selec 1`, 10); err == nil || !strings.Contains(err.Error(), "syntax error") {
			t.Errorf("syntax error: %v", err)
		}
		if _, err := m.RunQuery(ctx, `SELECT * FROM nada`, 10); err == nil || err.Error() == refused {
			t.Errorf("unknown table: %v", err)
		}
		// nothing changed: the tables and their rows, no new table or view anywhere, no file written
		left := queryText(t, m, `SELECT table_name FROM duckdb_tables() WHERE table_name LIKE 'z%' UNION ALL SELECT view_name FROM duckdb_views() WHERE view_name LIKE 'z%'`)
		if len(left) != 0 {
			t.Errorf("created by a refused command: %v", left)
		}
		if n, _ := m.GetRowCount("pontos", ""); n != 5 {
			t.Errorf("pontos has %d rows", n)
		}
		if tables, _ := m.ListTables(); len(tables) != 5 {
			t.Errorf("tables %v", tables)
		}
		if _, err := os.Stat(target); !os.IsNotExist(err) {
			t.Errorf("COPY wrote %s", target)
		}
		// the SQL result still exports, on its read-only connection
		out := filepath.Join(t.TempDir(), "r.csv")
		if _, err := m.ExportQuery(ctx, `SELECT id FROM pontos WHERE id < 3 ORDER BY id`, "csv", out, noProgress); err != nil {
			t.Fatal(err)
		}
		if data, _ := os.ReadFile(out); string(data) != "\xEF\xBB\xBFid\r\n1\r\n2\r\n" {
			t.Errorf("exported result %q", data)
		}
		xlsx := filepath.Join(t.TempDir(), "r.xlsx")
		if _, err := m.ExportQuery(ctx, `SELECT id FROM pontos ORDER BY id`, "xlsx", xlsx, noProgress); err != nil {
			t.Fatal(err)
		}
		// review 1.4.1: one pooled connection (each new one loaded sqlite_scanner and attached again); the sheet's count
		// and widths run before its rows on the result's own connection, so the export ends with every row, and a
		// query that cannot be counted (EXPLAIN, a script of reads) still exports
		if n := m.conn.Stats().MaxOpenConnections; n != 1 {
			t.Errorf("pool of %d connections, want 1", n)
		}
		book, err := excelize.OpenFile(xlsx)
		if err != nil {
			t.Fatal(err)
		}
		sheet, _ := book.GetRows(QueryTable)
		book.Close()
		if want := [][]string{{"id"}, {"1"}, {"2"}, {"3"}, {"4"}, {"5"}}; !reflect.DeepEqual(sheet, want) {
			t.Errorf("exported result sheet %v", sheet)
		}
		for _, q := range []string{`EXPLAIN SELECT id FROM pontos`, `SELECT 1; SELECT 2 AS two`} {
			if _, err := m.ExportQuery(ctx, q, "xlsx", filepath.Join(t.TempDir(), "e.xlsx"), noProgress); err != nil {
				t.Errorf("export of %s: %v", q, err)
			}
		}
	})
}

func ids(rows []map[string]any, col string) []any {
	out := make([]any, len(rows))
	for i, r := range rows {
		out[i] = r[col]
	}
	return out
}

// item 31: the marked rows of a table by the engine's rowid (DuckDB and SQLite tables), in table order whatever the
// order of marking; with no rowid (a view, a column named rowid) by all their values, equal rows marked together
func TestMarkedRows(t *testing.T) {
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		rows, err := m.QueryTable("pontos", 100, "")
		if err != nil || len(rows) != 5 {
			t.Fatalf("rows %v %v", rows, err)
		}
		for _, r := range rows {
			if _, ok := r[RowIDKey]; !ok {
				t.Fatalf("row without rowid: %v", r)
			}
		}
		// the search does not change which row is which
		found, _ := m.QueryTable("pontos", 100, "turbina c")
		if len(found) != 1 || found[0][RowIDKey] != rows[3][RowIDKey] {
			t.Errorf("rowid of the row found %v, want %v", found, rows[3][RowIDKey])
		}
		marks := []map[string]any{ // marked 4, then 2: as the UI sends them back (through JSON)
			{RowIDKey: uiValue(t, rows[3][RowIDKey])},
			{RowIDKey: uiValue(t, rows[1][RowIDKey])},
		}
		marked, err := m.MarkedRows("pontos", marks)
		if err != nil || !reflect.DeepEqual(ids(marked, "id"), []any{int32(2), int32(4)}) && !reflect.DeepEqual(ids(marked, "id"), []any{int64(2), int64(4)}) {
			t.Errorf("marked ids %v (%v), want 2 and 4 in table order", ids(marked, "id"), err)
		}
		if len(marked) == 2 && marked[0][RowIDKey] != rows[1][RowIDKey] {
			t.Errorf("marked row without its rowid: %v", marked[0])
		}
		if none, err := m.MarkedRows("pontos", nil); err != nil || none == nil || len(none) != 0 {
			t.Errorf("no marks: %v %v (want an empty list)", none, err)
		}
		if _, err := m.MarkedRows("nope", marks); err == nil {
			t.Error("unknown table must fail")
		}
		if _, err := m.MarkedRows("pontos", []map[string]any{{"id": 1.0}}); err == nil {
			t.Error("a mark without the rowid must fail on a table that has one")
		}
		out := filepath.Join(t.TempDir(), "m.csv")
		if _, err := m.ExportMarked(context.Background(), "pontos", marks, "csv", out, noProgress); err != nil {
			t.Fatal(err)
		}
		want := "\xEF\xBB\xBFid,nome,sub,num,valor\r\n2,\" gerador a \",U9A,20,2\r\n4,Turbina C,,238,4\r\n"
		if data, _ := os.ReadFile(out); string(data) != want {
			t.Errorf("marked csv\n%q\nwant\n%q", data, want)
		}
		if _, err := m.ExportMarked(context.Background(), "pontos", nil, "csv", out, noProgress); err == nil {
			t.Error("export without marks must fail")
		}
		if source != SourceDuckDB {
			return
		}
		// a view has no rowid: the row is all its values, and the two equal rows are marked together
		view, err := m.QueryTable("dupla", 100, "")
		if err != nil || len(view) != 3 {
			t.Fatalf("view rows %v %v", view, err)
		}
		if _, ok := view[0][RowIDKey]; ok {
			t.Fatalf("a view row with a rowid: %v", view[0])
		}
		both, err := m.MarkedRows("dupla", []map[string]any{uiValue(t, view[0]).(map[string]any)})
		if err != nil || !reflect.DeepEqual(ids(both, "k"), []any{"a", "a"}) {
			t.Errorf("marked by values %v (%v), want the two equal rows", both, err)
		}
	})
}

// a column named rowid hides the engine's rowid: such a table marks by values too
func TestMarkedRowsOfATableWithARowidColumn(t *testing.T) {
	src := filepath.Join(t.TempDir(), "r.duckdb")
	db, _ := sql.Open("duckdb", src)
	_, err := db.Exec(`CREATE TABLE r (rowid INTEGER, a VARCHAR); INSERT INTO r VALUES (7, 'x'), (7, NULL), (8, 'x')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(src); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	rows, _ := m.QueryTable("r", 100, "")
	if _, ok := rows[1][RowIDKey]; ok || len(rows) != 3 {
		t.Fatalf("rows %v", rows)
	}
	marked, err := m.MarkedRows("r", []map[string]any{uiValue(t, rows[1]).(map[string]any)})
	if err != nil || len(marked) != 1 || marked[0]["a"] != nil {
		t.Errorf("marked %v (%v), want only the row with the NULL", marked, err)
	}
}

func hitsOf(res TermsResult) []string {
	out := []string{}
	for _, h := range res.Hits {
		out = append(out, h.Term+"/"+h.Table+"/"+strings.Repeat("i", h.Rows))
	}
	return out
}

// item 32: terms are the pasted lines without the spaces at the ends, a repeated one searched once; whole value =
// the cell as trimmed text equals the term, ignoring case; contains = the cell has the term inside; every column of
// every table; hits in the order of the pasted list, a row found by two terms once per term
func TestSearchTerms(t *testing.T) {
	lines := []string{"gerador a", "  GERADOR A  ", "", "238", "PNTNAM", "   ", "turbina b", "Gerador A"}
	terms, repeated := CleanTerms(lines, IgnoreBoth)
	if !reflect.DeepEqual(terms, []string{"gerador a", "238", "PNTNAM", "turbina b"}) || repeated != 2 {
		t.Fatalf("terms %q, %d repeated", terms, repeated)
	}
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		ctx := context.Background()
		var seen []string
		res, err := m.SearchTerms(ctx, lines, false, "", IgnoreBoth, func(done, total int, table string) { seen = append(seen, table) })
		if err != nil {
			t.Fatal(err)
		}
		// "gerador a": rows 1, 2 (spaces at the ends), 3 (another column) and 5 (two cells, one row); 238 is a number
		// in pontos and a text in outra; "turbina b fora" is not the whole value
		if want := []string{"gerador a/pontos/iiii", "gerador a/termos/i", "238/outra/i", "238/pontos/i", "turbina b/pontos/i"}; !reflect.DeepEqual(hitsOf(res), want) {
			t.Errorf("whole value hits %v\nwant %v", hitsOf(res), want)
		}
		// per table, each row once: pontos row 3 (found by "gerador a" and "turbina b") counts once (standard 19d)
		if want := []TableHits{{"outra", 1}, {"pontos", 5}, {"termos", 1}}; !reflect.DeepEqual(res.Tables, want) {
			t.Errorf("tables %v, want %v", res.Tables, want)
		}
		if !reflect.DeepEqual(res.NotFound, []string{"PNTNAM"}) || !reflect.DeepEqual(res.Terms, terms) || res.Repeated != 2 {
			t.Errorf("not found %q, terms %q, repeated %d", res.NotFound, res.Terms, res.Repeated)
		}
		if want := []string{"dupla", "outra", "pontos", "termos", "vazia"}; !reflect.DeepEqual(seen, want) {
			t.Errorf("progress %v", seen)
		}
		// contains: the same, plus "turbina b fora"
		has, err := m.SearchTerms(ctx, lines, true, "", IgnoreBoth, noProgress)
		if want := []string{"gerador a/pontos/iiii", "gerador a/termos/i", "238/outra/i", "238/pontos/i", "turbina b/outra/i", "turbina b/pontos/i"}; err != nil || !reflect.DeepEqual(hitsOf(has), want) {
			t.Errorf("contains hits %v (%v)\nwant %v", hitsOf(has), err, want)
		}
		// one table only (scope "Current table")
		one, err := m.SearchTerms(ctx, lines, false, "outra", IgnoreBoth, noProgress)
		if err != nil || !reflect.DeepEqual(hitsOf(one), []string{"238/outra/i"}) || !reflect.DeepEqual(one.NotFound, []string{"gerador a", "PNTNAM", "turbina b"}) {
			t.Errorf("one table: %v, not found %q (%v)", hitsOf(one), one.NotFound, err)
		}
		if _, err := m.SearchTerms(ctx, lines, false, "nope", IgnoreBoth, noProgress); err == nil {
			t.Error("unknown table must fail")
		}
		if empty, err := m.SearchTerms(ctx, []string{" ", ""}, false, "", IgnoreBoth, noProgress); err != nil || empty.Terms == nil || len(empty.Hits) != 0 {
			t.Errorf("no term: %+v %v", empty, err)
		}
		cancelled, cancel := context.WithCancel(ctx)
		cancel()
		if _, err := m.SearchTerms(cancelled, lines, false, "", IgnoreBoth, noProgress); err == nil {
			t.Error("cancelled search must fail")
		}

		// the grid of a table (standard 19d): its own columns, no Term column; each row once, in the order of the first
		// term that finds it, then of the table (row 3, found by "gerador a" and "turbina b", once)
		grid, err := m.TermRows(ctx, "pontos", res.Terms, false, 0, nil)
		if err != nil {
			t.Fatal(err)
		}
		if want := []string{"id", "nome", "sub", "num", "valor"}; !reflect.DeepEqual(grid.Columns, want) {
			t.Errorf("grid columns %v", grid.Columns)
		}
		var got []string
		for _, r := range grid.Rows {
			got = append(got, cellString(r["id"]))
		}
		if want := []string{"1", "2", "3", "5", "4"}; !reflect.DeepEqual(got, want) {
			t.Errorf("grid rows %v\nwant %v", got, want)
		}
		if first, err := m.TermRows(ctx, "pontos", res.Terms, false, 2, nil); err != nil || len(first.Rows) != 2 || !first.More {
			t.Errorf("limited grid: %d rows, more %v (%v)", len(first.Rows), first.More, err)
		}
		// a column of the table called Term keeps its name and values
		if same, err := m.TermRows(ctx, "termos", res.Terms, false, 0, nil); err != nil || !reflect.DeepEqual(same.Columns, []string{"Term", "x"}) || len(same.Rows) != 1 {
			t.Errorf("table with a Term column: %v (%v)", same, err)
		}

		// the report: Excel
		dir := t.TempDir()
		xlsx := filepath.Join(dir, "t.xlsx")
		if _, err := m.ExportTerms(ctx, res, false, "xlsx", xlsx, noProgress); err != nil {
			t.Fatal(err)
		}
		f, err := excelize.OpenFile(xlsx)
		if err != nil {
			t.Fatal(err)
		}
		defer f.Close()
		// standard 19d: one sheet per table found, no result sheet; the columns of the table, numbers as numbers
		if want := []string{"outra", "pontos", "termos"}; !reflect.DeepEqual(f.GetSheetList(), want) {
			t.Errorf("sheets %v", f.GetSheetList())
		}
		if sheet, _ := f.GetRows("pontos"); len(sheet) != 6 || !reflect.DeepEqual(sheet[0], []string{"id", "nome", "sub", "num", "valor"}) {
			t.Errorf("pontos sheet %v", sheet)
		}
		for _, cell := range []string{"A2", "D2", "E2"} { // id, num, valor
			if !numericCell(f, "pontos", cell) {
				t.Errorf("pontos %s is not a number", cell)
			}
		}
		// CSV: a folder, one file per sheet
		csvDir := filepath.Join(dir, "csv")
		os.Mkdir(csvDir, 0o755)
		if _, err := m.ExportTerms(ctx, res, false, "csv", csvDir, noProgress); err != nil {
			t.Fatal(err)
		}
		var files []string
		entries, _ := os.ReadDir(csvDir)
		for _, e := range entries {
			files = append(files, e.Name())
		}
		sort.Strings(files)
		if want := []string{"outra.csv", "pontos.csv", "termos.csv"}; !reflect.DeepEqual(files, want) || !reflect.DeepEqual(CSVNames(TermsSheets(res)), want) {
			t.Errorf("csv files %v", files)
		}
		if data, _ := os.ReadFile(filepath.Join(csvDir, "termos.csv")); string(data) != "\xEF\xBB\xBFTerm,x\r\ngerador a,1\r\n" {
			t.Errorf("termos.csv %q", data)
		}
		// SQLite and DuckDB: the same sheets as tables
		for _, format := range []string{"duckdb", "sqlite"} {
			if format == "sqlite" && !hasAsset(sqliteExtensionAsset) {
				continue
			}
			out := filepath.Join(dir, "t."+format)
			if _, err := m.ExportTerms(ctx, res, false, format, out, noProgress); err != nil {
				t.Fatalf("%s: %v", format, err)
			}
			back := NewDBManager()
			if err := back.Connect(out); err != nil {
				t.Fatalf("%s: %v", format, err)
			}
			tables, _ := back.ListTables()
			sort.Strings(tables)
			if want := []string{"outra", "pontos", "termos"}; !reflect.DeepEqual(tables, want) {
				t.Errorf("%s tables %v", format, tables)
			}
			if n, _ := back.GetRowCount("pontos", ""); n != 5 {
				t.Errorf("%s: pontos has %d rows", format, n)
			}
			if schema, _ := back.GetTableSchema("pontos"); len(schema) != 5 || schema[0].Name != "id" || !strings.Contains(schema[0].Type, "INT") {
				t.Errorf("%s: pontos columns %+v", format, schema)
			}
			back.Close()
		}
	})
}

// 1.5.11 ("In results", as Python search_steps): each step searches only the rows the one before it left; the terms not
// found are those of every step, once; the grid and the report have the rows of the last step; a step taken out leaves
// the others in their order
func TestSearchTermsInResults(t *testing.T) {
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		ctx := context.Background()
		first := TermStep{[]string{"gerador a", "AUSENTE_1"}, false} // pontos 1, 2, 3, 5 and termos 1
		second := TermStep{[]string{"u9", "AUSENTE_2"}, true}        // of those: pontos 1, 2
		last := []string{"20", "3", "ausente_1"}                     // 20: pontos 2; 3 is in pontos 3, which second left out
		for _, c := range []struct {
			before             []TermStep
			hits, missing, ids []string
		}{
			{[]TermStep{first, second}, []string{"20/pontos/i"}, []string{"AUSENTE_1", "AUSENTE_2", "3"}, []string{"2"}},
			{[]TermStep{first}, []string{"20/pontos/i", "3/pontos/i"}, []string{"AUSENTE_1"}, []string{"2", "3"}},
		} {
			res, err := m.SearchTerms(ctx, last, false, "", IgnoreBoth, noProgress, c.before...)
			if err != nil {
				t.Fatal(err)
			}
			if !reflect.DeepEqual(hitsOf(res), c.hits) || !reflect.DeepEqual(res.NotFound, c.missing) || !reflect.DeepEqual(res.Tables, []TableHits{{"pontos", len(c.ids)}}) {
				t.Errorf("%d steps before: hits %v, tables %v, not found %q", len(c.before), hitsOf(res), res.Tables, res.NotFound)
			}
			grid, err := m.TermRows(ctx, "pontos", res.Terms, false, 0, nil, res.Before...)
			if err != nil {
				t.Fatal(err)
			}
			xlsx := filepath.Join(t.TempDir(), "steps.xlsx")
			if _, err := m.ExportTerms(ctx, res, false, "xlsx", xlsx, noProgress); err != nil {
				t.Fatal(err)
			}
			f, err := excelize.OpenFile(xlsx)
			if err != nil {
				t.Fatal(err)
			}
			sheet, _ := f.GetRows("pontos")
			f.Close()
			var shown, saved []string
			for i, r := range grid.Rows {
				shown = append(shown, cellString(r["id"]))
				if i+1 < len(sheet) {
					saved = append(saved, sheet[i+1][0])
				}
			}
			if !reflect.DeepEqual(shown, c.ids) || !reflect.DeepEqual(saved, c.ids) || len(sheet) != len(c.ids)+1 {
				t.Errorf("%d steps before: grid %v, report %v, want %v", len(c.before), shown, saved, c.ids)
			}
		}
		// a view (no rowid): the equal rows of the first step are still two in the next one
		if two, err := m.TermRows(ctx, "dupla", []string{"1"}, false, 0, nil, TermStep{[]string{"a"}, false}); err != nil || len(two.Rows) != 2 {
			t.Errorf("view: %v (%v)", two.Rows, err)
		}
	})
}

// owner 31/12 (as Python terms_marks): the rows of the Advanced Search carry the identity of the Data tab; only the marked
// ones: the grid also gives the one past its limit, another step leaves out the ones it does not find, and the report
// has only the tables with marks
func TestMarkedTermRows(t *testing.T) {
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		ctx := context.Background()
		res, err := m.SearchTerms(ctx, []string{"gerador a"}, false, "", IgnoreBoth, noProgress)
		if err != nil {
			t.Fatal(err)
		}
		rows := func(limit int, table string, terms []string, marks []map[string]any, before ...TermStep) []map[string]any {
			t.Helper()
			got, err := m.TermRows(ctx, table, terms, len(before) > 0, limit, marks, before...)
			if err != nil || slices.Contains(got.Columns, RowIDKey) {
				t.Fatalf("columns %q (%v)", got.Columns, err)
			}
			return got.Rows
		}
		mark := func(row map[string]any) map[string]any { return uiValue(t, row).(map[string]any) } // as the UI sends it back
		all := rows(0, "pontos", res.Terms, nil)                                                    // 1, 2, 3 and 5
		data, _ := m.QueryTable("pontos", 100, "")
		if len(all) != 4 || all[2][RowIDKey] == nil || all[2][RowIDKey] != data[2][RowIDKey] {
			t.Fatalf("rows %v, the Data tab %v", all, data)
		}
		marks := []map[string]any{mark(data[3]), mark(all[3]), mark(all[0])} // 4 (not found), 5 and 1
		if got := fmt.Sprint(ids(rows(0, "pontos", res.Terms, marks), "id"), ids(rows(2, "pontos", res.Terms, marks[1:2]), "id")); got != "[1 5] [5]" {
			t.Errorf("marked rows %s", got)
		}
		step := TermStep{res.Terms, false}
		if got := ids(rows(0, "pontos", []string{"u9a"}, marks, step), "id"); fmt.Sprint(got) != "[1]" {
			t.Errorf("marked rows left by another step: %v", got)
		}
		report := res
		report.Marks = map[string][]map[string]any{"pontos": marks, "termos": {}}
		for _, format := range []string{"xlsx", "duckdb"} {
			out := filepath.Join(t.TempDir(), "r."+format)
			if w, err := m.ExportTerms(ctx, report, false, format, out, noProgress); err != nil || w != (Written{Path: out, Count: 1}) {
				t.Fatalf("%s: %+v (%v)", format, w, err)
			}
			if format == "xlsx" {
				f, _ := excelize.OpenFile(out)
				sheet, _ := f.GetRows("pontos")
				if f.Close(); len(f.GetSheetList()) != 1 || len(sheet) != 3 || sheet[1][0]+sheet[2][0] != "15" {
					t.Errorf("sheets %v, pontos %v", f.GetSheetList(), sheet)
				}
				continue
			}
			back := NewDBManager()
			if err := back.Connect(out); err != nil {
				t.Fatal(err)
			}
			tables, _ := back.ListTables()
			if got := fmt.Sprint(tables, queryText(t, back, "SELECT id FROM pontos ORDER BY id")); got != "[pontos] [[1] [5]]" {
				t.Errorf("duckdb report %s", got)
			}
			back.Close()
		}
		if source != SourceDuckDB {
			return
		}
		// a view has no rowid: marked by the values, the equal rows together
		view := rows(0, "dupla", []string{"a", "b"}, nil)
		if got := ids(rows(0, "dupla", []string{"a", "b"}, []map[string]any{mark(view[0])}), "k"); len(view) != 3 || view[0][RowIDKey] != nil || fmt.Sprint(got) != "[a a]" {
			t.Errorf("view %v, marked %v", view, got)
		}
	})
}

// owner 31/12: one table, the marked rows and the SQL result go to a new SQLite or DuckDB file too, one table named as the
// table ("query" for the SQL); the engine counts the rows. The SQL: the last query of the box, a repeated column renamed
// without regard to case, the question about integers beyond 64 bits, and never over the open file
func TestExportOneTableToADatabase(t *testing.T) {
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		ctx := context.Background()
		rows, _ := m.QueryTable("pontos", 100, "")
		marks := []map[string]any{uiValue(t, rows[1]).(map[string]any)}
		sub := []Filter{{"sub", "U9A"}}
		script := "SELECT 'x;y'; SELECT 1 AS a, 2 AS a, 3 AS A -- one; two\n UNION ALL SELECT 4, 5, 6 ORDER BY 1; -- end; all"
		for _, format := range []string{"sqlite", "duckdb"} {
			if format == "sqlite" && !hasAsset(sqliteExtensionAsset) {
				continue
			}
			for name, c := range map[string]struct {
				export func(out string) (Written, error)
				rows   int
				query  string
				want   string
			}{
				"table": {func(out string) (Written, error) {
					return m.ExportTable(ctx, "pontos", format, out, noProgress, "", nil, nil)
				}, 5, "SELECT count(*), sum(num) FROM pontos", "[[5 348]]"},
				"found": {func(out string) (Written, error) {
					return m.ExportTable(ctx, "pontos", format, out, noProgress, "gerador", sub, nil)
				}, 2, "SELECT id, sub FROM pontos ORDER BY id", "[[1 U9A] [2 U9A]]"},
				"marked": {func(out string) (Written, error) {
					return m.ExportMarked(ctx, "pontos", marks, format, out, noProgress)
				}, 1, "SELECT id, nome FROM pontos", "[[2  gerador a ]]"},
				"sql": {func(out string) (Written, error) { return m.ExportQuery(ctx, script, format, out, noProgress) }, 2, `SELECT a, a_2, A_3 FROM query ORDER BY a`, "[[1 2 3] [4 5 6]]"},
			} {
				out := filepath.Join(t.TempDir(), "one."+format)
				if w, err := c.export(out); err != nil || w != (Written{Path: out, Count: c.rows, Rows: true}) {
					t.Errorf("%s %s: %+v (%v)", format, name, w, err)
					continue
				}
				back := NewDBManager()
				if err := back.Connect(out); err != nil {
					t.Fatal(err)
				}
				if tables, _ := back.ListTables(); len(tables) != 1 || fmt.Sprint(queryText(t, back, c.query)) != c.want {
					t.Errorf("%s %s: tables %v, %v, want %s", format, name, tables, queryText(t, back, c.query), c.want)
				}
				back.Close()
			}
		}
		out := filepath.Join(t.TempDir(), "w.sqlite")
		wide, big := &WideIntegers{}, "SELECT 18446744073709551615::UBIGINT AS u"
		if _, err := m.ExportQuery(ctx, big, "sqlite", out, noProgress); hasAsset(sqliteExtensionAsset) && (!errors.As(err, &wide) || len(wide.Columns) != 1) {
			t.Errorf("integer beyond 64 bits: %v", err)
		}
		if w, err := m.ExportQuery(ctx, big, "sqlite", out, noProgress, "text"); hasAsset(sqliteExtensionAsset) && (err != nil || w.Count != 1) {
			t.Errorf("as text: %+v (%v)", w, err)
		}
		if _, err := m.ExportTable(ctx, "pontos", source2format[source], m.Path(), noProgress, "", nil, nil); err == nil || err.Error() != i18n.T("err.exportOverOpen") {
			t.Errorf("over the open file: %v", err)
		}
	})
}

var source2format = map[string]string{SourceDuckDB: "duckdb", SourceSQLite: "sqlite"}

// owner 31/12: a text longer than an Excel cell holds (32,767 UTF-16 units) is cut there, never in the middle of a
// surrogate pair, and counted
func TestExcelCountsTheTextsItCuts(t *testing.T) {
	path := filepath.Join(t.TempDir(), "long.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE x (t VARCHAR); INSERT INTO x VALUES (repeat('a', 40000)), (repeat('a', 32766) || '😀'), (repeat('a', 32767)), (repeat('😀', 16383) || 'a'), (NULL)`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	out := filepath.Join(t.TempDir(), "long.xlsx")
	if w, err := m.ExportTable(context.Background(), "x", "xlsx", out, noProgress, "", nil, nil); err != nil || w != (Written{out, 5, true, 2}) {
		t.Fatalf("%+v (%v)", w, err)
	}
	f, err := excelize.OpenFile(out)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	for i, want := range []string{strings.Repeat("a", 32767), strings.Repeat("a", 32766), strings.Repeat("a", 32767), strings.Repeat("😀", 16383) + "a"} {
		if got, _ := f.GetCellValue("x", fmt.Sprintf("A%d", i+2)); got != want {
			t.Errorf("A%d: %d units, want %d", i+2, utf16Len(got), utf16Len(want))
		}
	}
	if w, err := m.ExportDatabase(context.Background(), "xlsx", out, noProgress); err != nil || w != (Written{out, 1, false, 2}) {
		t.Errorf("whole file: %+v (%v)", w, err)
	}
}

// section 4: the schema of a table and of the database, every table to a folder of CSV files (all or nothing) and the
// "All tables" search to Excel
func TestSchemaFolderAndSearchExports(t *testing.T) {
	defer i18n.SetLang(i18n.Lang())
	if got, want := CSVNames([]string{"a/b", "A_B", "CON", "x.", `q:"*?<>|\`}), []string{"a_b.csv", "A_B (2).csv", "_CON.csv", "x.csv", "q" + strings.Repeat("_", 8) + ".csv"}; !reflect.DeepEqual(got, want) {
		t.Errorf("CSVNames %q, want %q", got, want)
	}
	eachFeatureDB(t, func(t *testing.T, m *DBManager, source string) {
		ctx := context.Background()
		dir := t.TempDir()
		text := map[string]string{SourceSQLite: "TEXT", SourceDuckDB: "VARCHAR"}[source] // each file shows its own types
		read := func(name string) string {
			data, err := os.ReadFile(filepath.Join(dir, name))
			if err != nil {
				t.Fatal(err)
			}
			return strings.TrimPrefix(string(data), "\xEF\xBB\xBF")
		}
		i18n.SetLang("pt-BR")
		if _, err := m.ExportSchema(ctx, "outra", "csv", filepath.Join(dir, "outra_schema.csv"), noProgress); err != nil {
			t.Fatal(err)
		}
		if got, want := read("outra_schema.csv"), "Coluna,Tipo,Aceita nulo\r\ncodigo,"+text+",Sim\r\nobs,"+text+",Sim\r\n"; got != want {
			t.Errorf("table schema %q, want %q", got, want)
		}
		i18n.SetLang("en")
		if _, err := m.ExportSchema(ctx, "", "csv", filepath.Join(dir, "db_schema.csv"), noProgress); err != nil {
			t.Fatal(err)
		}
		all := read("db_schema.csv")
		if !strings.HasPrefix(all, "Table,Column,Type,Nullable\r\ndupla,k,"+text+",Yes\r\n") || !strings.Contains(all, "\r\npontos,id,") || strings.Count(all, "\r\n") != 13 {
			t.Errorf("database schema %q", all)
		}
		if _, err := m.ExportSchema(ctx, "nope", "csv", filepath.Join(dir, "x.csv"), noProgress); err == nil {
			t.Error("schema of an unknown table must fail")
		}
		xlsx := filepath.Join(dir, "db_schema.xlsx")
		if _, err := m.ExportSchema(ctx, "", "xlsx", xlsx, noProgress); err != nil {
			t.Fatal(err)
		}
		if f, err := excelize.OpenFile(xlsx); err != nil || f.GetSheetList()[0] != "Schema" {
			t.Errorf("schema workbook: %v", err)
		} else {
			f.Close()
		}

		// every table to CSV: a cancelled export changes nothing in the folder
		folder := filepath.Join(dir, "all")
		os.Mkdir(folder, 0o755)
		os.WriteFile(filepath.Join(folder, "pontos.csv"), []byte("old"), 0o644)
		cancelled, cancel := context.WithCancel(ctx)
		cancel()
		if _, err := m.ExportTablesCSV(cancelled, folder, noProgress); err == nil || err.Error() != i18n.T("err.exportCancelled") {
			t.Errorf("cancelled folder export: %v", err)
		}
		if entries, _ := os.ReadDir(folder); len(entries) != 1 {
			t.Errorf("cancelled export left %d entries", len(entries))
		}
		if data, _ := os.ReadFile(filepath.Join(folder, "pontos.csv")); string(data) != "old" {
			t.Errorf("cancelled export changed pontos.csv: %q", data)
		}
		if _, err := m.ExportTablesCSV(ctx, folder, noProgress); err != nil {
			t.Fatal(err)
		}
		var names []string
		entries, _ := os.ReadDir(folder)
		for _, e := range entries {
			names = append(names, e.Name())
		}
		if want := []string{"dupla.csv", "outra.csv", "pontos.csv", "termos.csv", "vazia.csv"}; !reflect.DeepEqual(names, want) {
			t.Errorf("folder %v", names)
		}
		if data, _ := os.ReadFile(filepath.Join(folder, "outra.csv")); string(data) != "\xEF\xBB\xBFcodigo,obs\r\n238,turbina b fora\r\nx,\r\n" {
			t.Errorf("outra.csv %q", data)
		}

		// the "All tables" search to Excel: one sheet per table of the list, the rows the search finds
		found := filepath.Join(dir, "busca.xlsx")
		if _, err := m.ExportSearch(ctx, "turbina", []string{"outra", "pontos"}, found, noProgress); err != nil {
			t.Fatal(err)
		}
		f, err := excelize.OpenFile(found)
		if err != nil {
			t.Fatal(err)
		}
		defer f.Close()
		if !reflect.DeepEqual(f.GetSheetList(), []string{"outra", "pontos"}) {
			t.Errorf("search sheets %v", f.GetSheetList())
		}
		if rows, _ := f.GetRows("pontos"); len(rows) != 3 || rows[1][1] != "Turbina B" || rows[2][1] != "Turbina C" {
			t.Errorf("pontos sheet %v", rows)
		}
		if rows, _ := f.GetRows("outra"); len(rows) != 2 {
			t.Errorf("outra sheet %v", rows)
		}
		if _, err := m.ExportSearch(ctx, "turbina", []string{"nope"}, found, noProgress); err == nil {
			t.Error("search export of an unknown table must fail")
		}
		if _, err := m.ExportSearch(ctx, "turbina", nil, found, noProgress); err == nil {
			t.Error("search export without tables must fail")
		}
	})
	if q := valuesQuery([]string{"a", "b"}, nil); q != `SELECT CAST(NULL AS VARCHAR) AS "a", CAST(NULL AS VARCHAR) AS "b" WHERE false` {
		t.Errorf("empty valuesQuery: %s", q)
	}
}

// D2 (1.5.1): the end of a folder export is all-or-nothing too: b.csv held by another program (as Excel holds it) fails
// the export before any file is replaced; a.csv keeps its old content too and nothing else is left in the folder. A
// folder named b.csv is no old CSV: it is never moved away (it went with the temporary folder), the export fails
func TestFolderExportReplacesAllOrNothing(t *testing.T) {
	dir := t.TempDir()
	src := filepath.Join(dir, "ab.duckdb")
	db, err := sql.Open("duckdb", src)
	if err == nil {
		_, err = db.Exec("CREATE TABLE a AS SELECT 1 AS x; CREATE TABLE b AS SELECT 2 AS x")
		db.Close()
	}
	m := NewDBManager()
	if err == nil {
		err = m.Connect(src)
	}
	if err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	folder := filepath.Join(dir, "out")
	os.MkdirAll(filepath.Join(folder, "b.csv"), 0o755)
	os.WriteFile(filepath.Join(folder, "a.csv"), []byte("old"), 0o644)
	os.WriteFile(filepath.Join(folder, "b.csv", "keep.txt"), []byte("keep"), 0o644)
	listing := func() (names []string) {
		entries, _ := os.ReadDir(folder)
		for _, e := range entries {
			data, _ := os.ReadFile(filepath.Join(folder, e.Name())) // a folder reads as ""
			names = append(names, e.Name()+": "+string(data))
		}
		return names
	}
	if _, err := m.ExportTablesCSV(context.Background(), folder, noProgress); err == nil {
		t.Fatal("the export over a folder b.csv did not fail")
	}
	if data, err := os.ReadFile(filepath.Join(folder, "b.csv", "keep.txt")); err != nil || string(data) != "keep" {
		t.Errorf("b.csv/keep.txt after the failed export: %q %v", data, err)
	}
	if names, want := listing(), []string{"a.csv: old", "b.csv: "}; !reflect.DeepEqual(names, want) {
		t.Errorf("folder after the export over a folder %q, want %q", names, want)
	}
	if runtime.GOOS != "windows" {
		t.Skip("only Windows refuses to rename a file another program holds open")
	}
	os.RemoveAll(filepath.Join(folder, "b.csv"))
	os.WriteFile(filepath.Join(folder, "b.csv"), []byte("old"), 0o644)
	held, err := os.Open(filepath.Join(folder, "b.csv")) // Go opens without delete sharing on Windows: no rename
	if err != nil {
		t.Fatal(err)
	}
	_, err = m.ExportTablesCSV(context.Background(), folder, noProgress)
	held.Close()
	if err == nil {
		t.Fatal("the export over a held b.csv did not fail")
	}
	if names, want := listing(), []string{"a.csv: old", "b.csv: old"}; !reflect.DeepEqual(names, want) {
		t.Errorf("folder after the failed export %q, want %q", names, want)
	}
}

// REVISAO1 U (1.5.1): the undo of a folder export tries every old file; one it cannot put back stays in the temporary
// folder, which is kept, and the error names that folder
func TestFolderExportUndoKeepsABackupItCannotRestore(t *testing.T) {
	dir := t.TempDir()
	src := filepath.Join(dir, "abc.duckdb")
	db, err := sql.Open("duckdb", src)
	if err == nil {
		_, err = db.Exec("CREATE TABLE a AS SELECT 1 AS x; CREATE TABLE b AS SELECT 2 AS x; CREATE TABLE c AS SELECT 3 AS x")
		db.Close()
	}
	m := NewDBManager()
	if err == nil {
		err = m.Connect(src)
	}
	if err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	folder := filepath.Join(dir, "out")
	os.Mkdir(folder, 0o755)
	for _, name := range []string{"a.csv", "b.csv", "c.csv"} {
		os.WriteFile(filepath.Join(folder, name), []byte("old"), 0o644)
	}
	// the new c.csv cannot be moved in, and then the old b.csv cannot be put back
	renameFile = func(from, to string) error {
		if to == filepath.Join(folder, "c.csv") && !strings.HasSuffix(from, ".old") || strings.HasSuffix(from, "b.csv.old") {
			return os.ErrInvalid
		}
		return os.Rename(from, to)
	}
	defer func() { renameFile = os.Rename }()
	_, err = m.ExportTablesCSV(context.Background(), folder, noProgress)
	kept, _ := filepath.Glob(filepath.Join(folder, ".mdb2sql-export-*"))
	if len(kept) != 1 || err == nil || !strings.HasSuffix(err.Error(), "\n"+i18n.T("err.oldFilesKept", kept[0])) {
		t.Fatalf("temporary folder %q, error %v", kept, err)
	}
	var got []string
	for _, f := range []string{"a.csv", "b.csv", "c.csv", filepath.Join(filepath.Base(kept[0]), "b.csv.old")} {
		data, err := os.ReadFile(filepath.Join(folder, f))
		got = append(got, f+": "+string(data)+" "+strconv.FormatBool(err == nil))
	}
	if want := []string{"a.csv: old true", "b.csv:  false", "c.csv: old true", filepath.Join(filepath.Base(kept[0]), "b.csv.old") + ": old true"}; !reflect.DeepEqual(got, want) {
		t.Errorf("after the undo %q, want %q", got, want)
	}
}

// REVISAO1 C (1.5.1, as Python): the control characters U+0000-U+001F of a name become "_" in its CSV file name
// (Windows refuses them: the folder export failed)
func TestCSVNamesReplaceControlCharacters(t *testing.T) {
	if got := CSVNames([]string{"a\tb"}); !reflect.DeepEqual(got, []string{"a_b.csv"}) {
		t.Errorf("CSVNames %q", got)
	}
}

// review 26/11 (P1): the marked rows of a big table come in table order, by rowid and by values (a view has no
// rowid), whatever the order of marking, also in their export
func TestMarkedRowsOfABigTableInTableOrder(t *testing.T) {
	skipShort(t)
	path := filepath.Join(t.TempDir(), "big.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE big AS SELECT i, i % 7 AS k FROM range(500000) t(i); CREATE VIEW bigv AS SELECT * FROM big`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	want := []any{int64(5), int64(250000), int64(499990)}
	rows, err := m.MarkedRows("big", []map[string]any{{RowIDKey: float64(499990)}, {RowIDKey: float64(5)}, {RowIDKey: float64(250000)}})
	if err != nil || !reflect.DeepEqual(ids(rows, "i"), want) {
		t.Errorf("by rowid: %v (%v)", ids(rows, "i"), err)
	}
	var byValues []map[string]any
	for _, i := range []float64{499990, 5, 250000} {
		row, err := m.QueryTable("bigv", 1, "", Filter{"i", i})
		if err != nil || len(row) != 1 {
			t.Fatalf("row %v: %v (%v)", i, row, err)
		}
		byValues = append(byValues, uiValue(t, row[0]).(map[string]any))
	}
	rows, err = m.MarkedRows("bigv", byValues)
	if err != nil || !reflect.DeepEqual(ids(rows, "i"), want) {
		t.Errorf("by values: %v (%v)", ids(rows, "i"), err)
	}
	out := filepath.Join(t.TempDir(), "m.csv")
	if _, err := m.ExportMarked(context.Background(), "bigv", byValues, "csv", out, noProgress); err != nil {
		t.Fatal(err)
	}
	if data, _ := os.ReadFile(out); string(data) != "\xEF\xBB\xBFi,k\r\n5,5\r\n250000,"+strconv.Itoa(250000%7)+"\r\n499990,"+strconv.Itoa(499990%7)+"\r\n" {
		t.Errorf("export %q", data)
	}
}

// standard 19d (owner 26/11): the grid of the Advanced Search has the columns of the table, with their own titles, in
// every language: no Term column added, no title changed (it had "Term", then "Term (2)" for a table column Term)
func TestTermColumnNameOfTheTable(t *testing.T) {
	path := filepath.Join(t.TempDir(), "t.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE t ("Term" VARCHAR, "Termo" VARCHAR, "Término" VARCHAR, x VARCHAR, rn VARCHAR); INSERT INTO t VALUES ('en', 'pt', 'es', 'abc', 'own')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	defer i18n.SetLang("en")
	for _, lang := range []string{"en", "pt-BR", "es"} {
		i18n.SetLang(lang)
		res, err := m.TermRows(context.Background(), "t", []string{"abc"}, false, 0, nil)
		if err != nil || len(res.Rows) != 1 || !reflect.DeepEqual(res.Columns, []string{"Term", "Termo", "Término", "x", "rn"}) {
			t.Fatalf("%s: %v (%v)", lang, res, err)
		}
		if r := res.Rows[0]; r["Term"] != "en" || r["Termo"] != "pt" || r["Término"] != "es" || r["x"] != "abc" || r["rn"] != "own" { // rn: the name the key of the row has in the SQL
			t.Errorf("%s: row %v", lang, r)
		}
	}
}

// owner 16/12 (request 98): the Advanced Search ignores accents as the Data tab: "acao" finds "Ação" in both modes, and
// "AÇÃO" after "acao" is a repeated term
func TestTermsIgnoreAccents(t *testing.T) {
	path := filepath.Join(t.TempDir(), "a.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE t (id INTEGER, txt VARCHAR); INSERT INTO t VALUES (1, 'Ação'), (2, ' AÇÃO '), (3, 'reação x'), (4, 'outra')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	for contains, want := range map[bool]int{false: 2, true: 3} {
		res, err := m.SearchTerms(context.Background(), []string{"acao", "AÇÃO"}, contains, "", IgnoreBoth, func(int, int, string) {})
		if err != nil || res.Repeated != 1 || len(res.Tables) != 1 || res.Tables[0].Rows != want {
			t.Errorf("contains %v: %+v (%v)", contains, res, err)
		}
	}
	// PR 35: a term that is only an accent mark folds to nothing: Contains finds no row, never every row
	if res, err := m.SearchTerms(context.Background(), []string{"\u0301"}, true, "", IgnoreBoth, func(int, int, string) {}); err != nil || len(res.Tables) != 0 {
		t.Errorf("accent mark alone: %+v (%v)", res, err)
	}
}

// PR 35 C (the 4): a line with only an accent mark folds to "", as the blank line: with blank lines kept both are terms,
// neither a repeat of the other, and the empty term still finds the empty cells after the accent line
func TestTermsAccentMarkLineAndBlankLine(t *testing.T) {
	lines := []string{"\u0301", ""}
	if terms, repeated := CleanTerms(lines, Ignore{}); !reflect.DeepEqual(terms, lines) || repeated != 0 {
		t.Fatalf("terms %q, %d repeated", terms, repeated)
	}
	path := filepath.Join(t.TempDir(), "e.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE e (id INTEGER, txt VARCHAR); INSERT INTO e VALUES (1, ''), (2, 'x')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	res, err := m.SearchTerms(context.Background(), lines, false, "", Ignore{}, noProgress)
	blank := false // the empty term finds row 1
	for _, h := range res.Hits {
		blank = blank || h.Term == "" && h.Table == "e" && h.Rows == 1
	}
	if err != nil || !reflect.DeepEqual(res.Terms, lines) || !blank {
		t.Errorf("terms %q, hits %v (%v)", res.Terms, hitsOf(res), err)
	}
}

// final review 16/12 (Python, Rust and Zig had it): the examples of the empty Advanced Search box (TERM_EXAMPLES of
// frontend/src/logic.ts) run in the engine: each term finds its two cells and none of the two it does not find
func TestHintExamplesInTheEngine(t *testing.T) {
	examples := []struct {
		contains      bool
		term          string
		finds, misses [2]string
	}{
		{false, "ABC-123", [2]string{"ABC-123", "abc-123"}, [2]string{"ABC-1234", "AB"}},
		{false, "ação", [2]string{"Ação", "ACAO"}, [2]string{"reação", "ações"}},
		{true, "ABC", [2]string{"ABC-123", "xabcx"}, [2]string{"AB-C", "A BC"}},
		{true, "ação", [2]string{"Reação", "ACAO 1"}, [2]string{"aça", "ações"}},
		{false, "U9A", [2]string{"U9A", "u9a"}, [2]string{"U19A", "U9A1"}}, // owner 17/12: 3 a mode
		{true, "U9", [2]string{"U9A", "XU9"}, [2]string{"U19A", "U 9"}},
	}
	for i, ex := range examples {
		path := filepath.Join(t.TempDir(), "ex.duckdb")
		db, err := sql.Open("duckdb", path)
		if err != nil {
			t.Fatal(err)
		}
		_, err = db.Exec(`CREATE TABLE f (txt VARCHAR); CREATE TABLE m (txt VARCHAR)`)
		if err == nil {
			_, err = db.Exec(`INSERT INTO f VALUES (?), (?)`, ex.finds[0], ex.finds[1])
		}
		if err == nil {
			_, err = db.Exec(`INSERT INTO m VALUES (?), (?)`, ex.misses[0], ex.misses[1])
		}
		db.Close()
		if err != nil {
			t.Fatal(err)
		}
		m := NewDBManager()
		if err := m.Connect(path); err != nil {
			t.Fatal(err)
		}
		res, err := m.SearchTerms(context.Background(), []string{ex.term}, ex.contains, "", IgnoreBoth, func(int, int, string) {})
		m.Close()
		if err != nil || len(res.Tables) != 1 || res.Tables[0].Table != "f" || res.Tables[0].Rows != 2 {
			t.Errorf("example %d (%s): %+v (%v)", i, ex.term, res, err)
		}
	}
}

// review 30/11 (parity with Zig and Python): the Data header sorts the whole table in the engine, NULLs last, ties in
// table order, page by page; an unknown column is an error, not a query
func TestQueryTableSorted(t *testing.T) {
	path := filepath.Join(t.TempDir(), "s.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE s (i INTEGER, n VARCHAR); INSERT INTO s VALUES (1, 'b'), (2, NULL), (3, 'a'), (4, 'b'), (5, 'c')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	for _, c := range []struct {
		by   *Sort
		want []any
	}{
		{nil, []any{int32(1), int32(2), int32(3), int32(4), int32(5)}},
		{&Sort{Column: "n"}, []any{int32(3), int32(1), int32(4), int32(5), int32(2)}},
		{&Sort{Column: "n", Desc: true}, []any{int32(5), int32(1), int32(4), int32(3), int32(2)}},
	} {
		first, err := m.QueryTableSorted("s", 3, 0, "", c.by)
		if err != nil {
			t.Fatal(err)
		}
		rest, err := m.QueryTableSorted("s", 3, 3, "", c.by)
		if err != nil {
			t.Fatal(err)
		}
		if got := append(ids(first, "i"), ids(rest, "i")...); !reflect.DeepEqual(got, c.want) {
			t.Errorf("%v: %v, want %v", c.by, got, c.want)
		}
	}
	if _, err := m.QueryTableSorted("s", 3, 0, "", &Sort{Column: "nope"}); err == nil {
		t.Error("an unknown column sorted")
	}
}

// owner 26/11 (13h): pages of the Data tab: a table of more than 1000 rows read page by page in table order, the last
// page short; the search holds on every page; a view (no rowid) pages too
func TestQueryTablePages(t *testing.T) {
	path := filepath.Join(t.TempDir(), "p.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE p AS SELECT i, CASE WHEN i % 10 = 0 THEN 'ten' ELSE 'x' END AS s FROM range(1050) t(i); CREATE VIEW pv AS SELECT * FROM p`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	for _, table := range []string{"p", "pv"} {
		var got []any
		for offset := 0; offset < 1050; offset += 500 {
			rows, err := m.QueryTablePage(table, 500, offset, "")
			if err != nil {
				t.Fatal(err)
			}
			got = append(got, ids(rows, "i")...)
		}
		if len(got) != 1050 || got[0] != int64(0) || got[500] != int64(500) || got[1049] != int64(1049) {
			t.Errorf("%s: %d rows, %v %v %v", table, len(got), got[0], got[500], got[len(got)-1])
		}
		last, err := m.QueryTablePage(table, 500, 1000, "")
		if err != nil || len(last) != 50 {
			t.Errorf("%s: last page %d rows (%v)", table, len(last), err)
		}
		found, err := m.QueryTablePage(table, 50, 50, "ten")
		if got := ids(found, "i"); err != nil || len(got) != 50 || got[0] != int64(500) {
			t.Errorf("%s: second page of the search: %v (%v)", table, got, err)
		}
	}
}

// standard 19d (owner 26/11, replaces 13i): the Advanced Search report has only one sheet per table found, named as
// the table, in any language; nothing found: nothing to export
func TestTermsReportResultSheet(t *testing.T) {
	defer i18n.SetLang("en")
	for _, lang := range []string{"en", "pt-BR", "es"} {
		i18n.SetLang(lang)
		if got := TermsSheets(TermsResult{Tables: []TableHits{{"RANGER_SOSTAT", 8}, {"RANGER_SOEQID", 8}}}); !reflect.DeepEqual(got, []string{"RANGER_SOSTAT", "RANGER_SOEQID"}) {
			t.Errorf("%s: sheets %q", lang, got)
		}
	}
	m := NewDBManager()
	if err := m.Connect(featureDBs(t)[SourceDuckDB]); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	i18n.SetLang("en")
	_, err := m.ExportTerms(context.Background(), TermsResult{Terms: []string{"zzz"}}, false, "xlsx", filepath.Join(t.TempDir(), "n.xlsx"), noProgress)
	if err == nil || err.Error() != "No row found to export." {
		t.Errorf("empty report: %v", err)
	}
}

// owner 26/11 (13a, corrected by standard 20): in Whole value only the TERM is read as a number (the readings of the
// Python), compared by value with the numeric columns of the schema; a text column compares as text. "216" finds
// 216.0 and 216 (never 2160 nor 216.5); "216,0" and "0,1" find their numbers and, as text, the cells "216,0" and
// "0,1"; "0.1" and "1234.5" find only the numbers (the text cells "0,1" and "1.234,5" are text); "1.234" finds
// nothing (no number 1.234 or 1234; "1,234" is text); a row met twice by one term is one row
// standard 22: blank lines and lines with only "-" (" - " too) are skipped by default, "CGS-1" stays; kept, the empty
// term finds the empty cells (spaces at the ends do not count), never every row, in both modes, and "-" is a term
func TestTermsIgnoreBlankAndDash(t *testing.T) {
	lines := []string{"a", " - ", "", "CGS-1", "  ", "-"}
	for _, c := range []struct {
		ignore Ignore
		want   []string
		rep    int
	}{{IgnoreBoth, []string{"a", "CGS-1"}, 0}, {Ignore{Blank: true}, []string{"a", "-", "CGS-1"}, 1}, {Ignore{Dash: true}, []string{"a", "", "CGS-1"}, 1}} {
		if terms, rep := CleanTerms(lines, c.ignore); !reflect.DeepEqual(terms, c.want) || rep != c.rep {
			t.Errorf("%+v: %q %d", c.ignore, terms, rep)
		}
	}
	path := filepath.Join(t.TempDir(), "b.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE b (id INTEGER, txt VARCHAR); INSERT INTO b VALUES (1, ''), (2, '  '), (3, '-'), (4, 'CGS-1'), (5, NULL), (6, 'x')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	for contains, want := range map[bool][]string{false: {"1", "2", "3"}, true: {"1", "2", "3", "4"}} {
		res, err := m.SearchTerms(context.Background(), []string{"", "-"}, contains, "b", Ignore{}, noProgress)
		if err != nil {
			t.Fatal(err)
		}
		rows, err := m.TermRows(context.Background(), "b", res.Terms, contains, 0, nil)
		if err != nil {
			t.Fatal(err)
		}
		var ids []string
		for _, r := range rows.Rows {
			ids = append(ids, strconv.FormatInt(reflect.ValueOf(r["id"]).Int(), 10))
		}
		sort.Strings(ids)
		if !reflect.DeepEqual(ids, want) {
			t.Errorf("contains=%v: ids %v, want %v", contains, ids, want)
		}
	}
}

func TestTermsFindNumbersLoosely(t *testing.T) {
	path := filepath.Join(t.TempDir(), "n.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE n (d DOUBLE, m DECIMAL(10,2), i INTEGER, s VARCHAR);
		INSERT INTO n VALUES (216.0, 0.10, 7, '216,0'), (5.5, 1234.50, 2160, 'abc'), (216.5, 3.00, 216, '1.234,5'), (1.0, 2.00, 9, '1,234'), (NULL, NULL, 11, '0,1'), (NULL, NULL, 12, '1234,567'); CREATE VIEW nv AS SELECT * FROM n`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	ctx := context.Background()
	lines := []string{"216", "216,0", "0,1", "0.1", "1234.5", "1.234", "216.5", "abc", "2160", "1", "1234567", "999"}
	res, err := m.SearchTerms(ctx, lines, false, "n", IgnoreBoth, noProgress)
	if err != nil {
		t.Fatal(err)
	}
	want := []string{"216/n/ii", "216,0/n/ii", "0,1/n/ii", "0.1/n/i", "1234.5/n/i", "216.5/n/i", "abc/n/i", "2160/n/i", "1/n/i"}
	if !reflect.DeepEqual(hitsOf(res), want) || !reflect.DeepEqual(res.NotFound, []string{"1.234", "1234567", "999"}) {
		t.Errorf("hits %v, not found %q\nwant %v", hitsOf(res), res.NotFound, want)
	}
	grid, err := m.TermRows(ctx, "n", res.Terms, false, 0, nil)
	if err != nil {
		t.Fatal(err)
	}
	// each row once (standard 19d), in the order of the first term that finds it: 216 (i 7, 216), 0,1 (11),
	// 1234.5 (2160), 1 (9)
	var got []string
	for _, r := range grid.Rows {
		got = append(got, cellString(r["i"]))
	}
	wantGrid := []string{"7", "216", "11", "2160", "9"}
	if !reflect.DeepEqual(got, wantGrid) {
		t.Errorf("grid rows %v\nwant %v", got, wantGrid)
	}
	// a view has no rowid: the rows are told apart by position, the same rows in the same order
	resView, err := m.SearchTerms(ctx, lines, false, "nv", IgnoreBoth, noProgress)
	if err != nil {
		t.Fatal(err)
	}
	if got := strings.ReplaceAll(strings.Join(hitsOf(resView), " "), "/nv/", "/n/"); got != strings.Join(want, " ") {
		t.Errorf("view hits %s", got)
	}
	gridView, err := m.TermRows(ctx, "nv", res.Terms, false, 0, nil)
	if err != nil {
		t.Fatal(err)
	}
	got = nil
	for _, r := range gridView.Rows {
		got = append(got, cellString(r["i"]))
	}
	if !reflect.DeepEqual(got, wantGrid) {
		t.Errorf("view grid rows %v", got)
	}
}

// numericCell: an Excel cell that holds a number (a date is one too): not a text type (excelize leaves a number's type
// unset or "n"), and its raw value parses as a number
func numericCell(f *excelize.File, sheet, cell string) bool {
	typ, _ := f.GetCellType(sheet, cell)
	raw, _ := f.GetCellValue(sheet, cell, excelize.Options{RawCellValue: true})
	_, err := strconv.ParseFloat(raw, 64)
	return (typ == excelize.CellTypeUnset || typ == excelize.CellTypeNumber) && err == nil
}

// standard 19c and 19g (owner 26/11): an Excel export has the columns and titles of the table, numbers as numeric
// cells, a date as a date, NULL empty; each column as wide as its longest text (title or cell), at most 60
func TestExcelKeepsTypesAndFitsColumns(t *testing.T) {
	path := filepath.Join(t.TempDir(), "x.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE x (RTUNO BIGINT, "Nome do ponto" VARCHAR, quando TIMESTAMP, valor DECIMAL(10,2), vazio VARCHAR, memo VARCHAR);
		INSERT INTO x VALUES (50, 'GENERADOR CGS VIBRACION ANORMAL 1 CANAL 1', '2024-01-02 03:04:05', 12.5, NULL, repeat('m', 200))`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	m := NewDBManager()
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	out := filepath.Join(t.TempDir(), "x.xlsx")
	if _, err := m.ExportTable(context.Background(), "x", "xlsx", out, noProgress, "", nil, nil); err != nil {
		t.Fatal(err)
	}
	f, err := excelize.OpenFile(out)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	rows, _ := f.GetRows("x")
	if len(rows) != 2 || !reflect.DeepEqual(rows[0], []string{"RTUNO", "Nome do ponto", "quando", "valor", "vazio", "memo"}) {
		t.Fatalf("rows %v", rows)
	}
	for _, cell := range []string{"A2", "C2", "D2"} {
		if !numericCell(f, "x", cell) {
			t.Errorf("%s is not a number", cell)
		}
	}
	if typ, _ := f.GetCellType("x", "B2"); typ != excelize.CellTypeSharedString && typ != excelize.CellTypeInlineString {
		t.Errorf("B2: cell type %v, want text", typ)
	}
	if v, _ := f.GetCellValue("x", "E2"); v != "" {
		t.Errorf("NULL shows %q", v)
	}
	if v, _ := f.GetCellValue("x", "C2"); !strings.Contains(v, "1/2/24") { // Excel date format m/d/yy h:mm
		t.Errorf("date cell shows %q", v)
	}
	for col, want := range map[string]float64{"A": 8, "B": 43, "C": 21, "D": 8, "E": 8, "F": 60} {
		if got, _ := f.GetColWidth("x", col); got != want {
			t.Errorf("column %s width %v, want %v", col, got, want)
		}
	}
}
