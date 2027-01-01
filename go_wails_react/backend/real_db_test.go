package backend

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/xuri/excelize/v2"
)

// Conferencia com bancos reais (COPIAS em MDB2SQL_TEST_DB_DIR): "<base>.accdb" e as referencias
// "<base>.sqlite" e "<base>.duckdb" do mesmo .accdb. Lenta, so roda com as variaveis de ambiente.
// !T: go test ./backend -run RealDB -v -timeout 30m   with MDB2SQL_TEST_DB_DIR set
func skipShort(t *testing.T) { if testing.Short() { t.Skip("skipped in -short mode") } }
func envOr(key, fallback string) string {
	if v := strings.TrimSpace(os.Getenv(key)); v != "" {
		return v
	}
	return fallback
}
func realDBBases() []string {
	var out []string
	for _, part := range strings.Split(os.Getenv("MDB2SQL_TEST_DB_BASES"), ",") {
		if p := strings.TrimSpace(part); p != "" {
			out = append(out, p)
		}
	}
	return out
}
func realDBDir(t *testing.T) string {
	dir := os.Getenv("MDB2SQL_TEST_DB_DIR")
	if dir == "" {
		t.Skip("MDB2SQL_TEST_DB_DIR not set")
	}
	return dir
}
func rowCounts(t *testing.T, m *DBManager) map[string]int {
	t.Helper()
	tables, err := m.ListTables()
	if err != nil {
		t.Fatal(err)
	}
	out := map[string]int{}
	for _, tb := range tables {
		n, err := m.GetRowCount(tb, "")
		if err != nil {
			t.Fatal(err)
		}
		out[tb] = n
	}
	return out
}
type realCase struct{ ext, reader, source string }

// every Access reader (converted to SQLite) must match the reference files: table list and rows of every table,
// plus a fingerprint of the big table (accents, sums)
func TestRealDB_OpenAllFormats(t *testing.T) {
	skipShort(t)
	dir, bases := realDBDir(t), realDBBases()
	if len(bases) == 0 {
		t.Fatal("MDB2SQL_TEST_DB_DIR is set: also set MDB2SQL_TEST_DB_BASES (file names without .accdb, separated by commas)")
	}
	bigTable, keyCol, numCol, textCol := os.Getenv("MDB2SQL_TEST_BIG_TABLE"), os.Getenv("MDB2SQL_TEST_KEY_COL"), os.Getenv("MDB2SQL_TEST_NUM_COL"), os.Getenv("MDB2SQL_TEST_TEXT_COL")
	for _, base := range bases {
		if _, err := os.Stat(filepath.Join(dir, base+".accdb")); err != nil {
			t.Logf("%s.accdb not in %s: skipped", base, dir)
			continue
		}
		cases := []realCase{{".duckdb", "", SourceDuckDB}, {".sqlite", "", SourceSQLite}, {".accdb", "mdbtools", SourceMdbtools}}
		if odbcInstalled() {
			cases = append(cases, realCase{".accdb", "odbc", SourceODBC})
		}
		ref, refPrint := map[string]int(nil), ""
		for _, c := range cases {
			t.Run(base+" "+c.source, func(t *testing.T) {
				t.Setenv("MDB2SQL_ACCESS_READER", c.reader)
				m := NewDBManager()
				defer m.Close()
				start := time.Now()
				if err := m.Connect(filepath.Join(dir, base+c.ext)); err != nil {
					t.Fatal(err)
				}
				t.Logf("opened in %s", time.Since(start).Round(time.Millisecond))
				if conv := m.Converted(); conv != "" {
					defer RemoveConverted(conv)
				}
				if m.Source() != c.source {
					t.Fatalf("source %q, want %q", m.Source(), c.source)
				}
				sameSchemas(t, m)
				counts := rowCounts(t, m)
				total := 0
				for _, n := range counts {
					total += n
				}
				t.Logf("%d tables, %d rows", len(counts), total)
				if ref == nil {
					ref = counts
				} else {
					if len(counts) != len(ref) {
						t.Errorf("%d tables, reference %d", len(counts), len(ref))
					}
					for tb, n := range ref {
						if got, ok := counts[tb]; !ok || got != n {
							t.Errorf("%s: %d rows (present %v), reference %d", tb, got, ok, n)
						}
					}
				}
				if bigTable != "" && keyCol != "" && numCol != "" && textCol != "" {
					q := fmt.Sprintf("SELECT count(DISTINCT %s) AS keys, CAST(sum(%s) AS DOUBLE) AS s, max(%s) AS n FROM %s",
						quoteIdent(keyCol), quoteIdent(numCol), quoteIdent(textCol), quoteIdent(bigTable))
					res, err := m.RunQuery(context.Background(), q, 10)
					if err != nil {
						t.Fatal(err)
					}
					got := fmt.Sprint(res.Rows[0])
					if refPrint == "" {
						refPrint = got
					} else if got != refPrint {
						t.Errorf("fingerprint %s, reference %s", got, refPrint)
					}
					t.Logf("fingerprint %s", got)
				}
				if base != bases[0] || bigTable == "" {
					return
				}
				if len(counts) == 0 || counts[bigTable] <= 0 {
					t.Fatalf("%d tables, %s %d rows", len(counts), bigTable, counts[bigTable])
				}
				cols, err := m.GetTableSchema(bigTable)
				if err != nil || len(cols) == 0 {
					t.Fatalf("schema: %d columns %v", len(cols), err)
				}
				if rows, err := m.QueryTable(bigTable, 1000, ""); err != nil || len(rows) == 0 {
					t.Fatalf("data: %d rows %v", len(rows), err)
				}
				checkRealSearch(t, m, bigTable, textCol)
				if c.ext == ".accdb" {
					// the converted data must also go to xlsx
					out := filepath.Join(t.TempDir(), "a.xlsx")
					if _, err := m.ExportDatabase(context.Background(), "xlsx", out, func(int, int, string) {}); err != nil {
						t.Fatalf("export xlsx: %v", err)
					}
				}
			})
		}
	}
}

// the Data search runs in the database over the whole table: a row past the first 100 rows is found, by words
// in any order, ignoring case and accents; no fuzzy match
func checkRealSearch(t *testing.T, m *DBManager, bigTable, textCol string) {
	t.Helper()
	if bigTable == "" || textCol == "" {
		return
	}
	qt, qc := quoteIdent(bigTable), quoteIdent(textCol)
	q := fmt.Sprintf("SELECT %s FROM %s WHERE %s IS NOT NULL AND %s NOT IN (SELECT %s FROM (SELECT %s FROM %s LIMIT 100) WHERE %s IS NOT NULL) LIMIT 1 OFFSET 100",
		qc, qt, qc, qc, qc, qc, qt, qc)
	far, err := m.RunQuery(context.Background(), q, 1)
	if err != nil || len(far.Rows) != 1 {
		t.Fatalf("far row: %v %v", far.Rows, err)
	}
	name := fmt.Sprint(far.Rows[0][textCol])
	got, err := m.QueryTable(bigTable, 100, strings.ToLower(name))
	if err != nil || len(got) == 0 {
		t.Fatalf("search %q beyond the first 100 rows: %d rows %v", name, len(got), err)
	}
	t.Logf("%s: %q (not in the first 100 rows) found by the search: %d row(s)", bigTable, name, len(got))
	table, query := os.Getenv("MDB2SQL_TEST_SEARCH_TABLE"), os.Getenv("MDB2SQL_TEST_SEARCH_QUERY")
	if table == "" || query == "" {
		return
	}
	total, _ := m.GetRowCount(table, "")
	n, err := m.GetRowCount(table, query)
	if err != nil || n < 1 {
		t.Fatalf("search %q: %d rows %v", query, n, err)
	}
	rows, err := m.QueryTable(table, 100, strings.ToLower(query))
	if err != nil {
		t.Fatal(err)
	}
	if len(rows) != min(n, 100) {
		t.Errorf("%q: got %d rows, count %d", query, len(rows), n)
	}
	t.Logf("%s: %d rows; %q finds %d", table, total, query, n)
	if noMatch := os.Getenv("MDB2SQL_TEST_SEARCH_NOMATCH"); noMatch != "" {
		other, err := m.QueryTable(table, 100, noMatch)
		if err != nil {
			t.Fatal(err)
		}
		matched := make(map[string]bool, len(rows))
		for _, r := range rows {
			matched[fmt.Sprint(r)] = true
		}
		for _, r := range other {
			if matched[fmt.Sprint(r)] {
				t.Errorf("%q unexpectedly matched a row from %q", noMatch, query)
			}
		}
	}
}

// Currency must stay a number in the converted SQLite and in Export > SQLite: compared, sorted and summed as numbers
// (TEXT would make "263.5" < "97"). nwind.mdb of mdbtestdata has no license to be versioned: MDB2SQL_TEST_NWIND points
// to a copy. Expected (Products.UnitPrice > 20): 37 rows, sum 1695.11, top 263.5, 123.79, 97.
func TestRealDB_NwindCurrencyIsNumeric(t *testing.T) {
	skipShort(t)
	path := os.Getenv("MDB2SQL_TEST_NWIND")
	if path == "" {
		t.Skip("MDB2SQL_TEST_NWIND not set")
	}
	// NUMERIC affinity stores 97.0 as integer 97 and 263.5 as real: both numbers; no value may be TEXT
	const want = "0|37|1695.11|263.5,123.79,97"
	readers := []string{"mdbtools", ""} // "": automatic order (the Access driver refuses this Access 97 file)
	check := func(t *testing.T, m *DBManager, what string) {
		t.Helper()
		// in SQLite itself (sqlite_query runs on the file) and in DuckDB SQL, as the SQL tab runs it
		lite := queryText(t, m, `SELECT * FROM sqlite_query('src', 'SELECT (SELECT count(*) FROM Products WHERE typeof(UnitPrice) = ''text''),
			count(*), round(sum(UnitPrice), 2), (SELECT group_concat(UnitPrice + 0) FROM (SELECT UnitPrice FROM Products ORDER BY UnitPrice DESC LIMIT 3))
			FROM Products WHERE UnitPrice > 20')`)
		got := strings.Join(lite[0], "|")
		if got != want && got != strings.Replace(want, ",97", ",97.0", 1) {
			t.Errorf("%s, sqlite: %s, want %s", what, got, want)
		}
		duck := queryText(t, m, `SELECT count(*), round(sum(UnitPrice), 2), (SELECT string_agg(CAST(UnitPrice AS VARCHAR), ',')
			FROM (SELECT UnitPrice FROM Products ORDER BY UnitPrice DESC LIMIT 3)) FROM Products WHERE UnitPrice > 20`)
		if g := strings.Join(duck[0], "|"); g != "37|1695.11|263.5000,123.7900,97.0000" { // Currency reads as DECIMAL(19,4) since 1.5.1
			t.Errorf("%s, SQL tab: %s", what, g)
		}
		t.Logf("%s: sqlite %s; SQL tab %s", what, got, strings.Join(duck[0], "|"))
	}
	for _, r := range readers {
		t.Run(r, func(t *testing.T) {
			t.Setenv("MDB2SQL_ACCESS_READER", r)
			m := NewDBManager()
			if err := m.Connect(path); err != nil {
				t.Fatal(err)
			}
			defer RemoveConverted(m.Converted())
			defer m.Close()
			t.Logf("reader %s", m.Source())
			check(t, m, "converted")
			out := filepath.Join(t.TempDir(), "export.sqlite")
			if _, err := m.ExportDatabase(context.Background(), "sqlite", out, func(int, int, string) {}); err != nil {
				t.Fatal(err)
			}
			e := NewDBManager()
			defer e.Close()
			if err := e.Connect(out); err != nil {
				t.Fatal(err)
			}
			check(t, e, "Export > SQLite")
		})
	}
}

func TestRealDB_ExportRoundTrip(t *testing.T) {
	skipShort(t)
	dir, bases := realDBDir(t), realDBBases()
	if len(bases) == 0 {
		t.Fatal("MDB2SQL_TEST_DB_DIR is set: also set MDB2SQL_TEST_DB_BASES (file names without .accdb, separated by commas)")
	}
	m := NewDBManager()
	defer m.Close()
	if err := m.Connect(filepath.Join(dir, bases[0]+".duckdb")); err != nil {
		t.Fatal(err)
	}
	want, tables, out, noProgress := rowCounts(t, m), []string(nil), t.TempDir(), func(int, int, string) {}
	tables, _ = m.ListTables()
	if keep := os.Getenv("MDB2SQL_TEST_OUT_DIR"); keep != "" {
		out = keep
	}
	for _, format := range []string{"duckdb", "sqlite"} {
		path := filepath.Join(out, "sample."+format)
		if _, err := m.ExportDatabase(context.Background(), format, path, noProgress); err != nil {
			t.Fatalf("%s: %v", format, err)
		}
		back := NewDBManager()
		if err := back.Connect(path); err != nil {
			t.Fatal(err)
		}
		got, _ := back.ListTables()
		if len(got) != len(want) {
			t.Fatalf("%s: %d tables", format, len(got))
		}
		for _, tb := range got {
			if n, err := back.GetRowCount(tb, ""); err != nil || n != want[tb] {
				t.Fatalf("%s %s: %d rows, want %d (%v)", format, tb, n, want[tb], err)
			}
		}
		back.Close()
	}
	xlsx := filepath.Join(out, "sample.xlsx")
	if _, err := m.ExportDatabase(context.Background(), "xlsx", xlsx, noProgress); err != nil {
		t.Fatal(err)
	}
	f, err := excelize.OpenFile(xlsx)
	if err != nil {
		t.Fatal(err)
	}
	defer f.Close()
	if n := len(f.GetSheetList()); n != len(want) {
		t.Fatalf("xlsx: %d sheets", n)
	}
	checkTables := []string{tables[0]}
	if bt := os.Getenv("MDB2SQL_TEST_BIG_TABLE"); bt != "" {
		checkTables = append(checkTables, bt)
	}
	for _, tb := range checkTables {
		rows, err := f.GetRows(SheetName(tb, 1, map[string]bool{}))
		if err != nil || len(rows)-1 != want[tb] {
			t.Fatalf("xlsx %s: %d data rows, want %d (%v)", tb, len(rows)-1, want[tb], err)
		}
	}
}
