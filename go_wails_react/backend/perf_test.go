package backend

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"testing"
	"time"
)

// Medicao de desempenho ao abrir Access: MDB2SQL_PERF=1, MDB2SQL_TEST_DB_DIR e MDB2SQL_TEST_DB_BASES.
// 3 execucoes por caso, mediana; etapas: leitura do Access gravada direto no SQLite (uma passada), abertura com a
// lista de tabelas e a 1a tabela (100 linhas). Memoria: pico do processo no fim (peak_*_test.go).
// MDB2SQL_PERF_BASE limita a um banco (ex.: "sample").
// !T: go test ./backend -run Perf -v -timeout 120m

func median(d []time.Duration) time.Duration {
	s := append([]time.Duration(nil), d...)
	sort.Slice(s, func(i, j int) bool { return s[i] < s[j] })
	return s[len(s)/2]
}

func secs(d time.Duration) string { return fmt.Sprintf("%.1f", d.Seconds()) }

func TestPerfAccessOpen(t *testing.T) {
	if os.Getenv("MDB2SQL_PERF") == "" {
		t.Skip("MDB2SQL_PERF not set")
	}
	dir, bases := realDBDir(t), realDBBases()
	if len(bases) == 0 {
		t.Fatal("MDB2SQL_TEST_DB_DIR is set: also set MDB2SQL_TEST_DB_BASES (file names without .accdb, separated by commas)")
	}
	readers, noProgress := []string{"mdbtools"}, func(int, int, string) {}
	if odbcInstalled() {
		readers = append(readers, "odbc")
	}
	for _, base := range bases {
		if only := os.Getenv("MDB2SQL_PERF_BASE"); only != "" && only != base {
			continue
		}
		for _, r := range readers {
			var write, open, total []time.Duration
			saved := ""
			for run := 0; run < 3; run++ {
				t.Setenv("MDB2SQL_ACCESS_READER", r)
				ctx := context.Background()
				t0 := time.Now()
				reader := SourceODBC
				if r == "mdbtools" {
					reader = SourceMdbtools
				}
				// read and written to SQLite in one pass (wave 2.2, 30/11)
				out, _ := newConvertedPath(base + ".accdb")
				if err := importAccess(ctx, reader, filepath.Join(dir, base+".accdb"), out, noProgress); err != nil {
					t.Fatal(err)
				}
				t2 := time.Now()
				m := NewDBManager()
				if err := m.Connect(out); err != nil {
					t.Fatal(err)
				}
				list, _ := m.ListTables()
				if _, err := m.QueryTable(list[0], 100, ""); err != nil {
					t.Fatal(err)
				}
				t3 := time.Now()
				m.Close()
				write, open, total = append(write, t2.Sub(t0)), append(open, t3.Sub(t2)), append(total, t3.Sub(t0))
				if saved != "" {
					RemoveConverted(saved)
				}
				saved = out
			}
			t.Logf("PERF %s %s: read and write SQLite %s | open+list+1st table %s | total %s s (median of 3)",
				base, r, secs(median(write)), secs(median(open)), secs(median(total)))

			// the saved SQLite reopened, and the exports from it
			var reopen, expS, expD []time.Duration
			for run := 0; run < 3; run++ {
				t0 := time.Now()
				m := NewDBManager()
				if err := m.Connect(saved); err != nil {
					t.Fatal(err)
				}
				list, _ := m.ListTables()
				m.QueryTable(list[0], 100, "")
				t1 := time.Now()
				tmp := t.TempDir()
				if _, err := m.ExportDatabase(context.Background(), "sqlite", filepath.Join(tmp, "e.sqlite"), noProgress); err != nil {
					t.Fatal(err)
				}
				t2 := time.Now()
				if _, err := m.ExportDatabase(context.Background(), "duckdb", filepath.Join(tmp, "e.duckdb"), noProgress); err != nil {
					t.Fatal(err)
				}
				t3 := time.Now()
				m.Close()
				reopen, expS, expD = append(reopen, t1.Sub(t0)), append(expS, t2.Sub(t1)), append(expD, t3.Sub(t2))
			}
			RemoveConverted(saved)
			t.Logf("PERF %s %s: reopen saved SQLite %s | Export→SQLite %s | Export→DuckDB %s s", base, r,
				secs(median(reopen)), secs(median(expS)), secs(median(expD)))
		}
		for _, ext := range []string{".sqlite", ".duckdb"} {
			var d []time.Duration
			for run := 0; run < 3; run++ {
				t0 := time.Now()
				m := NewDBManager()
				if err := m.Connect(filepath.Join(dir, base+ext)); err != nil {
					t.Fatal(err)
				}
				list, _ := m.ListTables()
				m.QueryTable(list[0], 100, "")
				d = append(d, time.Since(t0))
				m.Close()
			}
			t.Logf("PERF %s reference %s: open+list+1st table %s s", base, ext, secs(median(d)))
		}
	}
	t.Logf("PERF peak memory of the test process: %.0f MB", peakMB())
}
