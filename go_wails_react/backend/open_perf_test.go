package backend

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"
)

// Tempo de abertura como o app abre (onda 2, 30/11): MDB2SQL_PERF_OPEN = arquivos separados por ";" (Access pelos dois
// leitores). 3 vezes, mediana, em segundos desde o Open: (a) lista de tabelas pronta (Open + ListTables = LoadDatabase);
// (b) 1a tabela com linhas: as 3 chamadas do loadTable do App.tsx ao mesmo tempo, com TableCounts ja rodando, como a UI
// pede; (c) TableCounts terminado. "etapas" = fim de cada sequencia de progresso da ultima vez (leitura, gravacao).
// !T: go test ./backend -run PerfOpen -v -timeout 60m
func TestPerfOpen(t *testing.T) {
	files := os.Getenv("MDB2SQL_PERF_OPEN")
	if files == "" {
		t.Skip("MDB2SQL_PERF_OPEN not set")
	}
	for _, path := range strings.Split(files, ";") {
		readers := []string{""}
		if fileKind(path) == "access" {
			readers = []string{"mdbtools"}
			if odbcInstalled() {
				readers = append(readers, "odbc")
			}
		}
		for _, r := range readers {
			t.Setenv("MDB2SQL_ACCESS_READER", r)
			var list, first, counted []time.Duration
			var ends []time.Duration
			tables, rows := 0, 0
			for run := 0; run < 3; run++ {
				m := NewDBManager()
				ends = nil
				t0 := time.Now()
				err := m.Open(context.Background(), path, func(done, total int, _ string) {
					if total > 0 && done == total {
						ends = append(ends, time.Since(t0))
					}
				})
				if err != nil {
					t.Fatal(err)
				}
				names, err := m.ListTables()
				if err != nil || len(names) == 0 {
					t.Fatalf("tables %v %v", names, err)
				}
				a := time.Since(t0)
				var c time.Duration
				var counts []int
				var cerr error
				countDone := make(chan struct{})
				go func() {
					counts, cerr = m.TableCounts(context.Background())
					c = time.Since(t0)
					close(countDone)
				}()
				var wg sync.WaitGroup
				errs := make([]error, 3)
				wg.Add(3)
				go func() { defer wg.Done(); _, errs[0] = m.QueryTableSorted(names[0], 100, 0, "", &Sort{}) }()
				go func() { defer wg.Done(); _, errs[1] = m.GetRowCount(names[0], "") }()
				go func() { defer wg.Done(); _, errs[2] = m.GetTableSchema(names[0]) }()
				wg.Wait()
				b := time.Since(t0)
				<-countDone
				for _, e := range append(errs, cerr) {
					if e != nil {
						t.Fatal(e)
					}
				}
				tables, rows = len(counts), 0
				for _, n := range counts {
					rows += n
				}
				list, first, counted = append(list, a), append(first, b), append(counted, c)
				conv := m.Converted()
				m.Close()
				RemoveConverted(conv)
			}
			steps := make([]string, len(ends))
			for i, d := range ends {
				steps[i] = secs2(d)
			}
			t.Logf("OPEN %s %s: (a) lista %s | (b) 1a tabela %s | (c) contagens %s s (mediana de 3) | %d tabelas, %d linhas | etapas %v",
				filepath.Base(path), r, secs2(median(list)), secs2(median(first)), secs2(median(counted)), tables, rows, steps)
		}
	}
}

func secs2(d time.Duration) string { return fmt.Sprintf("%.2f", d.Seconds()) }
