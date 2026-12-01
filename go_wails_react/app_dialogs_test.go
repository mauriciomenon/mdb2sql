package main

import (
	"context"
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

// dialog standard 1.4.1 (GO-A11): the folder box of the CSV exports is titled as the item of the Export list, as
// Python (it said "Export to CSV")
func TestFolderBoxTitles(t *testing.T) {
	defer i18n.SetLang("en")
	defer func(f func(context.Context, runtime.OpenDialogOptions) (string, error)) { folderDialog = f }(folderDialog)
	var title string
	folderDialog = func(_ context.Context, o runtime.OpenDialogOptions) (string, error) { title = o.Title; return "", nil }
	a := &App{ctx: context.Background()}
	if got, err := a.ExportTerms(backend.TermsResult{}, false, "csv"); got != "" || err != nil || title != "Advanced Search report" {
		t.Errorf("terms CSV: %q %v, title %q", got, err, title)
	}
	i18n.SetLang("pt-BR")
	if got, err := a.runFolderExport(itemTitle("export.allCsv"), nil, nil); got != "" || err != nil || title != "Todas as tabelas em CSV (um arquivo por tabela)" {
		t.Errorf("all CSV: %q %v, title %q", got, err, title)
	}
}
