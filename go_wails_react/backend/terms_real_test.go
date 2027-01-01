package backend

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/xuri/excelize/v2"

	"mdb2sql/i18n"
)

// Aceitacao da pesquisa de termos, das marcas e do SQL so leitura com banco real opcional
// (COPIAS: <base>.accdb/.sqlite/.duckdb e arquivo de termos em MDB2SQL_TERMS_DIR). Lenta, so roda com as variaveis.
// !T: go test ./backend -run TestRealDB_Terms -v -timeout 30m   with MDB2SQL_TERMS_DIR set
func TestRealDB_Terms(t *testing.T) {
	dir := os.Getenv("MDB2SQL_TERMS_DIR")
	if dir == "" {
		t.Skip("MDB2SQL_TERMS_DIR not set")
	}
	base, termsFile := envOr("MDB2SQL_TERMS_BASE", "sample"), envOr("MDB2SQL_TERMS_FILE", "terms.txt")
	targetTable, dataQuery := os.Getenv("MDB2SQL_TERMS_TABLE"), os.Getenv("MDB2SQL_TERMS_QUERY")
	text, err := os.ReadFile(filepath.Join(dir, termsFile))
	if err != nil {
		t.Fatal(err)
	}
	lines, noProgress := strings.Split(strings.ReplaceAll(string(text), "\r\n", "\n"), "\n"), func(int, int, string) {}
	for _, name := range []string{base + ".accdb", base + ".sqlite", base + ".duckdb"} {
		t.Run(name, func(t *testing.T) {
			m := NewDBManager()
			start := time.Now()
			if err := m.Open(context.Background(), filepath.Join(dir, name), noProgress); err != nil {
				t.Fatal(err)
			}
			conv := m.Converted()
			defer func() { m.Close(); RemoveConverted(conv) }()
			t.Logf("%s: opened with %s in %s", name, m.Source(), time.Since(start).Round(100*time.Millisecond))
			tables, err := m.ListTables()
			if len(tables) == 0 || err != nil {
				t.Fatalf("tables: %v %v", tables, err)
			}
			tb := targetTable
			if tb == "" {
				tb = tables[0]
			}
			if name == base+".accdb" {
				types := map[string]int{}
				rows, err := m.conn.Query("SELECT data_type, count(*) FROM duckdb_columns() WHERE database_name = 'src' GROUP BY 1")
				if err != nil {
					t.Fatal(err)
				}
				for rows.Next() {
					var (
						typ string
						n   int
					)
					rows.Scan(&typ, &n)
					types[typ] = n
				}
				rows.Close()
				t.Logf("%s converted, column types: %v", name, types)
				if len(types) == 0 {
					t.Errorf("converted types empty: %v", types)
				}
				if schema, err := m.tableSchema(tb); err != nil || len(schema) == 0 {
					t.Errorf("%s schema empty: %v", tb, err)
				}
			}
			rowID, err := m.hasRowID(tb)
			if err != nil {
				t.Fatal(err)
			}
			t.Logf("%s: marked rows of %s told apart by %s", name, tb, map[bool]string{true: "rowid", false: "all the values"}[rowID])
			for _, contains := range []bool{false, true} {
				start := time.Now()
				res, err := m.SearchTerms(context.Background(), lines, contains, "", IgnoreBoth, noProgress)
				if err != nil {
					t.Fatal(err)
				}
				took := time.Since(start).Round(10 * time.Millisecond)
				var hitTables []string
				for _, h := range res.Tables {
					hitTables = append(hitTables, fmt.Sprintf("%s (%d)", h.Table, h.Rows))
				}
				t.Logf("%s contains=%v: all tables in %s; %d terms, not found %q; tables %s", name, contains, took, len(res.Terms), res.NotFound, strings.Join(hitTables, ", "))
				if len(res.Terms) == 0 {
					t.Errorf("no terms parsed from %s", termsFile)
				}
				if len(res.Tables) == 0 {
					t.Errorf("no matching tables for %s", name)
				}
				hitTb := tb
				if targetTable == "" && len(res.Tables) > 0 {
					hitTb = res.Tables[0].Table
				}
				rows, err := m.TermRows(context.Background(), hitTb, res.Terms, contains, 0, nil)
				if err != nil {
					t.Fatal(err)
				}
				if len(rows.Rows) == 0 {
					t.Errorf("TermRows returned 0 rows for %s", hitTb)
				}
				if schema, _ := m.tableSchema(hitTb); len(rows.Columns) != len(schema) || (len(schema) > 0 && rows.Columns[0] != schema[0].Name) {
					t.Errorf("grid columns %v, want the %d columns of %s (no Term column)", rows.Columns[:min(3, len(rows.Columns))], len(schema), hitTb)
				}
			}
			if name == base+".accdb" {
				res, err := m.SearchTerms(context.Background(), lines, false, "", IgnoreBoth, noProgress)
				if err != nil {
					t.Fatal(err)
				}
				xlsx := filepath.Join(t.TempDir(), base+" - Advanced Search.xlsx")
				if _, err := m.ExportTerms(context.Background(), res, false, "xlsx", xlsx, noProgress); err != nil {
					t.Fatal(err)
				}
				f, err := excelize.OpenFile(xlsx)
				if err != nil {
					t.Fatal(err)
				}
				defer f.Close()
				if len(f.GetSheetList()) != len(res.Tables) {
					t.Errorf("sheets %v, want %d tables", f.GetSheetList(), len(res.Tables))
				}
				if len(res.Tables) > 0 {
					first := res.Tables[0].Table
					sheet, _ := f.GetRows(SheetName(first, 1, map[string]bool{}))
					schema, _ := m.tableSchema(first)
					names := make([]string, len(schema))
					for i, c := range schema {
						names[i] = c.Name
					}
					if len(sheet) < 2 || !slices.Equal(sheet[0], names) {
						var head []string
						if len(sheet) > 0 {
							head = sheet[0][:min(3, len(sheet[0]))]
						}
						t.Errorf("%s sheet: %d lines, titles %v", first, len(sheet), head)
					}
				}
			}
			if dataQuery != "" {
				if hits, err := m.SearchTables(context.Background(), dataQuery, noProgress); err != nil || len(hits) == 0 {
					t.Errorf("%s: Data search in all tables %v (%v), want hits", name, hits, err)
				}
			}
			for _, q := range []string{"CREATE TABLE x AS SELECT 1", "DELETE FROM " + quoteIdent(tb), "SELECT 1; DROP TABLE " + quoteIdent(tb)} {
				if _, err := m.RunQuery(context.Background(), q, 10); err == nil || !strings.Contains(err.Error(), i18n.T("err.sqlReadOnly")) {
					t.Errorf("%q: %v", q, err)
				}
			}
			if res, err := m.RunQuery(context.Background(), "SELECT count(*) AS n FROM "+quoteIdent(tb), 10); err != nil || len(res.Rows) != 1 {
				t.Errorf("count: %v %v", res, err)
			} else {
				t.Logf("%s: SELECT count(*) = %v (the table is still there)", name, res.Rows[0]["n"])
			}
		})
	}
}
