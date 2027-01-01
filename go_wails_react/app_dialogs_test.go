package main

import (
	"context"
	"database/sql"
	"fmt"
	"os"
	"path/filepath"
	"slices"
	"testing"

	"mdb2sql/backend"
	"mdb2sql/i18n"

	"github.com/wailsapp/wails/v2/pkg/runtime"
)

// dialog standard 1.4.1 (GO-D2, decisions 12-13): replacing files is asked by the app's own question (title Export,
// or Save for File > Save; the buttons of the catalog; No by default; Esc and the x = No), never Wails' native Yes/No
// box (Esc and the x did nothing, the buttons spoke the language of Windows); No writes nothing
func TestReplaceAsksInTheApp(t *testing.T) {
	defer func(f func(*App, string, string) bool) { askUI = f }(askUI)
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	defer func(f func(context.Context, runtime.OpenDialogOptions) (string, error)) { folderDialog = f }(folderDialog)
	var asked []string
	yes := false
	askUI = func(_ *App, title, text string) bool {
		asked = append(asked, title+" | "+text)
		return yes
	}
	dir := t.TempDir()
	out := filepath.Join(dir, "query.csv")
	if err := os.WriteFile(out, []byte("old"), 0o644); err != nil {
		t.Fatal(err)
	}
	// the name typed without its extension: the app adds it, and only the app can ask about that file
	saveFileDialog = func(context.Context, runtime.SaveDialogOptions) (string, error) {
		return filepath.Join(dir, "query"), nil
	}
	a := &App{ctx: context.Background()}
	// No (or Esc, or the x): nothing written, no error
	if got, err := a.saveDialog("SQL result", "query", "csv"); got != "" || err != nil {
		t.Errorf("No: %q %v", got, err)
	}
	yes = true
	if got, err := a.saveDialog("SQL result", "query", "csv"); got != out || err != nil {
		t.Errorf("Yes: %q %v", got, err)
	}
	// the whole name: the native box already asked (its own "Confirm Save As", seen in the capture of 01/12); asking
	// again would be the same question twice
	saveFileDialog = func(context.Context, runtime.SaveDialogOptions) (string, error) { return out, nil }
	if got, err := a.saveDialog("SQL result", "query", "csv"); got != out || err != nil {
		t.Errorf("whole name: %q %v", got, err)
	}
	// a folder of CSV files: one question for all of them
	folderDialog = func(context.Context, runtime.OpenDialogOptions) (string, error) { return dir, nil }
	if err := os.WriteFile(filepath.Join(dir, "b.csv"), nil, 0o644); err != nil {
		t.Fatal(err)
	}
	if got, err := a.csvFolder("All tables to CSV (one file per table)", []string{"query.csv", "b.csv", "c.csv"}); got != dir || err != nil {
		t.Errorf("folder: %q %v", got, err)
	}
	want := []string{
		"Export | query.csv already exists. Replace it?",
		"Export | query.csv already exists. Replace it?",
		"Export | 2 files already exist in this folder. Replace them?",
	}
	if !slices.Equal(asked, want) {
		t.Errorf("asked %q, want %q", asked, want)
	}
	// the UI's answer reaches the question waiting for it
	a = &App{ctx: context.Background()}
	got, shown := make(chan bool), make(chan struct{})
	go func() { got <- a.waitAnswer(func() { close(shown) }) }()
	<-shown // the question is on the screen
	a.ReplaceAnswer(true)
	if !<-got {
		t.Error("ReplaceAnswer(true) did not reach the question")
	}
}

// savedWide saves and gives what the SQLite file got: the value and type of w.u, or the error
func savedWide(t *testing.T, out string, save func() error) string {
	t.Helper()
	if err := save(); err != nil {
		return err.Error()
	}
	back := backend.NewDBManager()
	if err := back.Connect(out); err != nil {
		t.Fatal(err)
	}
	defer back.Close()
	rows, _ := back.QueryTableSorted("w", 10, 0, "", nil)
	schema, _ := back.GetTableSchema("w")
	return fmt.Sprint(rows[0]["u"], " ", schema[0].Type)
}

// owner 28/12: File > Save as SQLite and the Advanced Search report in SQLite ask once about an integer beyond 64 bits:
// the largest value, the exact text, or Cancel (no file, an error)
func TestSaveAsksAboutWideIntegers(t *testing.T) {
	defer func(f func(*App, []backend.WideColumn) string) { askWide = f }(askWide)
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	// not t.TempDir: the sqlite extension unpacked here stays loaded in this process, so Windows cannot delete it
	cache, _ := os.MkdirTemp("", "mdb2sql-cache-")
	t.Cleanup(func() { os.RemoveAll(cache) }) // best effort
	t.Setenv("LOCALAPPDATA", cache)
	t.Setenv("XDG_CACHE_HOME", cache)
	if v, _ := backend.SQLiteVersion(); v == "" {
		t.Skip("no embedded sqlite extension (run a build first)")
	}
	dir := t.TempDir()
	src, out := filepath.Join(dir, "wide.duckdb"), filepath.Join(dir, "wide.sqlite")
	db, err := sql.Open("duckdb", src)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec("CREATE TABLE w AS SELECT 18446744073709551615::UBIGINT AS u")
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	if _, err := app.open(src); err != nil {
		t.Fatal(err)
	}
	res, err := app.SearchTerms([]string{"18446744073709551615"}, true, "", false, false)
	if err != nil {
		t.Fatal(err)
	}
	saveFileDialog = func(context.Context, runtime.SaveDialogOptions) (string, error) { return out, nil }
	for name, save := range map[string]func() error{
		"save":   func() error { _, err := app.saveTo(out, "sqlite"); return err },
		"report": func() error { _, err := app.ExportTerms(res, true, "sqlite"); return err },
	} {
		for choice, want := range map[string]string{"": "Export cancelled", "limit": "9223372036854775807 BIGINT", "text": "18446744073709551615 VARCHAR"} {
			var asked []backend.WideColumn
			askWide = func(_ *App, columns []backend.WideColumn) string { asked = append(asked, columns...); return choice }
			if got := savedWide(t, out, save); got != want || fmt.Sprint(asked) != "[{w u 1 18446744073709551615 9223372036854775807}]" {
				t.Errorf("%s, choice %q: %q, want %q; asked %v", name, choice, got, want, asked)
			}
			if err := os.Remove(out); (err == nil) != (choice != "") {
				t.Errorf("%s, choice %q: the file: %v", name, choice, err)
			}
		}
	}
	// the UI's answer reaches the question waiting for it
	got, shown := make(chan string), make(chan struct{})
	go func() { got <- app.waitChoice(func() { close(shown) }) }()
	<-shown
	app.WideAnswer("text")
	if choice := <-got; choice != "text" {
		t.Errorf("WideAnswer(text) reached the question as %q", choice)
	}
}

// dialog standard 1.4.1 (GO-A11): the folder box of the CSV exports is titled as the item of the Export list, as
// Python (it said "Export to CSV")
func TestFolderBoxTitles(t *testing.T) {
	defer i18n.SetLang("en")
	defer func(f func(context.Context, runtime.OpenDialogOptions) (string, error)) { folderDialog = f }(folderDialog)
	var title string
	folderDialog = func(_ context.Context, o runtime.OpenDialogOptions) (string, error) { title = o.Title; return "", nil }
	a := &App{ctx: context.Background()}
	if got, err := a.ExportTerms(backend.TermsResult{}, false, "csv"); got.Path != "" || err != nil || title != "Advanced Search report" {
		t.Errorf("terms CSV: %v %v, title %q", got, err, title)
	}
	i18n.SetLang("pt-BR")
	if got, err := a.runFolderExport(itemTitle("export.allCsv"), nil, nil); got.Path != "" || err != nil || title != "Todas as tabelas em CSV (um arquivo por tabela)" {
		t.Errorf("all CSV: %v %v, title %q", got, err, title)
	}
}
