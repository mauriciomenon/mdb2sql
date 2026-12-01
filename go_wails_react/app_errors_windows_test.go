package main

import (
	"context"
	"database/sql"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"testing"

	"github.com/wailsapp/wails/v2/pkg/runtime"
)

// dialog standard 1.4.1 (decision 8): a file open in another program (Excel holds it with no sharing) cannot be
// replaced: the screen says so with a sentence of the catalog, never the system's English text ("Access is denied.",
// "being used by another process"); that text goes to the Log. The old file stays as it was.
func TestExportOverFileInUse(t *testing.T) {
	defer func(f func(*App, string, string) bool) { askUI = f }(askUI)
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	defer func(f func(string)) { logHook = f }(logHook)
	dir := t.TempDir()
	dbPath := filepath.Join(dir, "db.duckdb")
	db, err := sql.Open("duckdb", dbPath)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec("CREATE TABLE t (a INTEGER); INSERT INTO t VALUES (1)")
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	if _, err := app.LoadDatabase(dbPath); err != nil {
		t.Fatal(err)
	}
	out := filepath.Join(dir, "query.csv")
	if err := os.WriteFile(out, []byte("old"), 0o644); err != nil {
		t.Fatal(err)
	}
	name, _ := syscall.UTF16PtrFromString(out)
	h, err := syscall.CreateFile(name, syscall.GENERIC_READ|syscall.GENERIC_WRITE, 0, nil, syscall.OPEN_EXISTING, syscall.FILE_ATTRIBUTE_NORMAL, 0)
	if err != nil {
		t.Fatal(err)
	}
	defer syscall.CloseHandle(h)
	askUI = func(*App, string, string) bool { return true } // Replace it? Yes
	saveFileDialog = func(context.Context, runtime.SaveDialogOptions) (string, error) { return out, nil }
	var logged []string
	logHook = func(s string) { logged = append(logged, s) }
	_, err = app.ExportQuery("SELECT * FROM t", "csv")
	if want := "Cannot write the file: it is open in another program or the folder is read-only"; err == nil || err.Error() != want {
		t.Errorf("error %v, want %q", err, want)
	}
	if len(logged) == 0 || !strings.Contains(strings.Join(logged, "\n"), "query.csv") {
		t.Errorf("the system's text is not in the Log: %q", logged)
	}
}
