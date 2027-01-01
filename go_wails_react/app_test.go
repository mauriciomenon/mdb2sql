package main

import (
	"context"
	"database/sql"
	"encoding/json"
	"maps"
	"mdb2sql/backend"
	"mdb2sql/i18n"
	"os"
	"path/filepath"
	"reflect"
	"regexp"
	goruntime "runtime"
	"slices"
	"strings"
	"testing"
	"time"

	"github.com/wailsapp/wails/v2/pkg/runtime"
	"github.com/xuri/excelize/v2"
)

// GPL v2 text shipped in the zip and the installer; package metadata says GPL-2.0-or-later
func TestLicense(t *testing.T) {
	read := func(name string) string {
		data, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		return string(data)
	}
	if text := read("LICENSE"); !regexp.MustCompile(`^\s*GNU GENERAL PUBLIC LICENSE\s+Version 2, June 1991`).MatchString(text) {
		t.Errorf("LICENSE must be the GPL v2 text, starts with %q", text[:min(80, len(text))])
	}
	if !strings.Contains(read("frontend/package.json"), `"license": "GPL-2.0-or-later"`) {
		t.Error(`frontend/package.json must say "license": "GPL-2.0-or-later"`)
	}
	if !strings.Contains(read("build/windows/installer/project.nsi"), `File "..\..\..\LICENSE"`) {
		t.Error("the installer must install LICENSE")
	}
	if !strings.Contains(read("scripts/package_w11.ps1"), `Copy-Item build\bin\mdb2sql.exe, LICENSE $appDir`) {
		t.Error("the zip must carry LICENSE")
	}
}

func TestGetAppInfo(t *testing.T) {
	info := NewApp().GetAppInfo()
	if info.Version != "1.5.11" {
		t.Fatalf("version must come from wails.json info.productVersion, got %q", info.Version)
	}
	if got := windowTitle(); got != "mdb2sql 1.5.11 - Go" {
		t.Fatalf("window title must carry the wails.json version, got %q", got)
	}
	// standard item 3: the open file's name in front of the title, as Python
	if got := titleFor("DB4.accdb"); got != "DB4.accdb - mdb2sql 1.5.11 - Go" {
		t.Fatalf("title with a file open: %q", got)
	}
	if got := titleFor(""); got != "mdb2sql 1.5.11 - Go" {
		t.Fatalf("title without a file: %q", got)
	}
	if !regexp.MustCompile(`^\d+\.\d+`).MatchString(info.Go) {
		t.Fatalf("unexpected Go version %q", info.Go)
	}
	if !regexp.MustCompile(`^v\d+\.\d+\.\d+`).MatchString(info.DuckDB) {
		t.Fatalf("unexpected DuckDB version %q", info.DuckDB)
	}
	// About > Ferramentas (standard 18b): the real SQLite of the sqlite extension (with an embedded extension) and
	// the embedded mdbtools on Windows; no build here: commit empty, the About says "dev"
	if lite, err := backend.SQLiteVersion(); err == nil && (info.SQLite != lite || !regexp.MustCompile(`^3\.\d+\.\d+$`).MatchString(lite)) {
		t.Fatalf("unexpected SQLite version %q (%q)", info.SQLite, lite)
	}
	if info.Commit != "" {
		t.Fatalf("commit %q outside a build", info.Commit)
	}
	// About > Janela: the full WebView2 version (Windows 11 has the runtime), not the 158.0.0.0 of the user agent
	if goruntime.GOOS == "windows" && !regexp.MustCompile(`^WebView2 \d+\.\d+\.\d+\.\d+$`).MatchString(info.Webview) {
		t.Fatalf("unexpected window engine %q", info.Webview)
	}
}

// audit item 16: a long SQL tab query ignored Cancel and a second one ran beside it. Now a new query, CancelJob
// and opening another file stop the running one, which returns "query cancelled".
func TestRunQueryOneAtATime(t *testing.T) {
	dbPath := filepath.Join(t.TempDir(), "q.duckdb")
	db, err := sql.Open("duckdb", dbPath)
	if err != nil {
		t.Fatal(err)
	}
	const slow = "SELECT sum(a.range * b.range) AS n FROM range(1000000000) a, range(1000) b" // minutes if not stopped
	if _, err := db.Exec("CREATE TABLE t (id INTEGER); CREATE VIEW v AS " + slow); err != nil {
		t.Fatal(err)
	}
	db.Close()
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	if _, err := app.open(dbPath); err != nil {
		t.Fatal(err)
	}
	stopped := func(stop func()) {
		t.Helper()
		errc := make(chan error, 1)
		go func() { _, err := app.RunQuery(slow, 10); errc <- err }()
		time.Sleep(300 * time.Millisecond)
		stop()
		select {
		case err := <-errc:
			if err == nil || !strings.Contains(err.Error(), "cancelled") {
				t.Errorf("slow query: %v, want cancelled", err)
			}
		case <-time.After(20 * time.Second):
			t.Fatal("slow query was not stopped")
		}
	}
	stopped(func() {
		if res, err := app.RunQuery("SELECT 42 AS n", 10); err != nil || len(res.Rows) != 1 {
			t.Errorf("second query: %v %v", res, err)
		}
	})
	stopped(app.CancelJob)
	// the marked rows read again after a step of the Advanced Search stop too
	ctx, endCancels := context.WithCancel(context.Background())
	go func() {
		for ctx.Err() == nil { // repeated: the first one may come before the job starts
			time.Sleep(100 * time.Millisecond)
			app.CancelJob()
		}
	}()
	if _, err := app.StepRows(nil, "v", []string{"1"}, false, 0, nil); err == nil || !strings.Contains(err.Error(), "cancelled") {
		t.Errorf("rows of a step: %v, want cancelled", err)
	}
	endCancels()
	// a job that ends after an export started leaves that export its Cancel
	_, endCopy := app.startJob(false)
	export, endExport := app.startJob(true)
	endCopy()
	if app.CancelJob(); !app.exporting || export.Err() == nil {
		t.Errorf("export after the end of another job: exporting %v, cancelled %v", app.exporting, export.Err())
	}
	endExport()
	stopped(func() {
		if _, err := app.open(dbPath); err != nil {
			t.Errorf("reopen: %v", err)
		}
	})
}

// audit 2026-11-24: an "All tables" search kept counting on the connection while another file opened or the file
// closed. Now both stop the search first: its slow count is interrupted and it returns an error. 141d: the same for
// the row counts of the table list (TableCounts, asked by the UI after the list shows)
func TestSearchStopsWhenFileChanges(t *testing.T) {
	dbPath := filepath.Join(t.TempDir(), "s.duckdb")
	db, err := sql.Open("duckdb", dbPath)
	if err != nil {
		t.Fatal(err)
	}
	// minutes to count if not stopped
	if _, err := db.Exec("CREATE VIEW slow AS SELECT a.range * b.range AS n FROM range(1000000000) a, range(1000) b"); err != nil {
		t.Fatal(err)
	}
	db.Close()
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	reopen := func() error { _, err := app.open(dbPath); return err }
	if err := reopen(); err != nil {
		t.Fatal(err)
	}
	readers := []struct {
		name string
		run  func() error
		slot *context.CancelFunc // where the reader keeps its cancel
	}{
		{"search", func() error { _, err := app.SearchAllTables("x"); return err }, &app.searchCancel},
		{"count", func() error { _, err := app.TableCounts(); return err }, &app.countCancel},
	}
	for _, r := range readers {
		for change, do := range map[string]func() error{"open": reopen, "close": app.CloseDatabase} {
			name := r.name + "/" + change
			if app.dbName == "" {
				if err := reopen(); err != nil {
					t.Fatal(err)
				}
			}
			searched, changed := make(chan error, 1), make(chan error, 1)
			registered := func() bool { app.jobMu.Lock(); defer app.jobMu.Unlock(); return *r.slot != nil }
			app.jobMu.Lock()
			*r.slot = nil
			app.jobMu.Unlock()
			go func() { searched <- r.run() }()
			for !registered() { // a loaded machine may start the goroutine late; the change must find the search
				time.Sleep(20 * time.Millisecond)
			}
			time.Sleep(300 * time.Millisecond) // counting the view by now
			go func() { changed <- do() }()
			select {
			case err := <-searched:
				if err == nil {
					t.Errorf("%s: the search must stop with an error", name)
				}
			case <-time.After(20 * time.Second):
				t.Fatalf("%s: the search was not stopped", name)
			}
			if err := <-changed; err != nil {
				t.Errorf("%s: %v", name, err)
			}
		}
	}
}

// "Sample data" com MDB2SQL_DB_PATH deve informar o nome real do arquivo, nao "sample.duckdb"
func TestLoadDatabase_ReportsRealFileNameFromEnv(t *testing.T) {
	dbPath := filepath.Join(t.TempDir(), "other name.duckdb")
	db, err := sql.Open("duckdb", dbPath)
	if err != nil {
		t.Fatal(err)
	}
	if _, err := db.Exec("CREATE TABLE t (id INTEGER)"); err != nil {
		t.Fatal(err)
	}
	db.Close()
	t.Setenv("MDB2SQL_DB_PATH", dbPath)

	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	tables, err := app.open("")
	if err != nil {
		t.Fatalf("load failed: %v", err)
	}
	if len(tables) != 1 || app.DatabaseName() != "other name.duckdb" {
		t.Fatalf("got tables %v, name %q", tables, app.DatabaseName())
	}
	// a wrong path typed in the path bar: the open file stays open (1.5.1; it was closed, and the UI dropped it)
	if _, err := app.open(filepath.Join(t.TempDir(), "missing.duckdb")); err == nil {
		t.Fatal("a missing file opened")
	}
	if app.DatabaseName() != "other name.duckdb" || app.DatabasePath() != dbPath || app.dbManager.Source() != backend.SourceDuckDB {
		t.Fatalf("a failed open closed the open file: %q %q", app.DatabaseName(), app.dbManager.Source())
	}
	// the same file prepared again (F5): the open one answers until SwitchDatabase; never switched to, it is closed
	// when the app leaves (its file can be deleted) and the open one too
	if tables, err := app.LoadDatabase(dbPath); err != nil || len(tables) != 1 || app.pending == nil {
		t.Fatalf("prepare: %v %v", tables, err)
	}
	if rows, err := app.GetRowCount("t", nil, ""); err != nil || rows != 0 {
		t.Fatalf("the open file must answer while another is prepared: %d rows (%v)", rows, err)
	}
	// Cancel pressed in the first instants, which only the UI saw: it asks Go to close the prepared file at once
	if app.DropPending(); app.pending != nil {
		t.Fatal("DropPending kept the prepared file")
	}
	if _, err := app.LoadDatabase(dbPath); err != nil || app.pending == nil {
		t.Fatalf("prepare again: %v", err)
	}
	app.shutdown(context.Background())
	if err := os.Remove(dbPath); err != nil || app.pending != nil {
		t.Fatalf("after leaving the file is still held: %v", err)
	}
}

// open opens path as the UI does: LoadDatabase prepares the file beside the open one, SwitchDatabase leaves the old
// one for it
func (a *App) open(path string) ([]string, error) {
	tables, err := a.LoadDatabase(path)
	if err == nil {
		a.SwitchDatabase()
	}
	return tables, err
}

func TestValidateDatabasePath_AllowsSupportedExts(t *testing.T) {
	app := NewApp()

	exts := []string{".duckdb", ".db", ".sqlite", ".sqlite3", ".mdb", ".accdb"}
	for _, ext := range exts {
		t.Run(ext, func(t *testing.T) {
			tmp, err := os.CreateTemp("", "mdb2sql_*"+ext)
			if err != nil {
				t.Fatalf("failed to create temp file: %v", err)
			}
			defer os.Remove(tmp.Name())
			tmp.Close()

			validated, err := app.validateDatabasePath(tmp.Name())
			if err != nil {
				t.Fatalf("expected success for ext %s, got err: %v", ext, err)
			}
			if validated != filepath.Clean(validated) {
				t.Fatalf("expected clean path, got: %s", validated)
			}
		})
	}
}

func TestValidateDatabasePath_RejectsDirectory(t *testing.T) {
	app := NewApp()
	dir := t.TempDir()

	if _, err := app.validateDatabasePath(dir); err == nil {
		t.Fatalf("expected error for directory path")
	}
}

func TestValidateDatabasePath_RejectsUnsupportedExt(t *testing.T) {
	app := NewApp()
	tmp, err := os.CreateTemp("", "mdb2sql_*.txt")
	if err != nil {
		t.Fatalf("failed to create temp file: %v", err)
	}
	defer os.Remove(tmp.Name())
	tmp.Close()

	if _, err := app.validateDatabasePath(tmp.Name()); err == nil {
		t.Fatalf("expected error for unsupported extension")
	} else if want := i18n.T("err.openFailed") + ": " + i18n.T("err.unsupported", ".txt"); err.Error() != want {
		t.Errorf("message %q, want %q (the prefix of the other three)", err, want) // audit 1.5.1
	}
}

// Pasta padrao do dialogo de salvar: a do arquivo aberto; sem ele, a ultima usada; pastas que sumiram nao valem
func TestDefaultSaveDir(t *testing.T) {
	open := t.TempDir()
	last := t.TempDir()
	gone := filepath.Join(last, "removed")
	cases := []struct{ file, last, want string }{
		{filepath.Join(open, "db.accdb"), last, open},
		{"", last, last},
		{"", gone, ""},
		{filepath.Join(gone, "db.duckdb"), last, last},
		{"", "", ""},
	}
	for _, c := range cases {
		if got := defaultSaveDir(c.file, c.last); got != c.want {
			t.Errorf("defaultSaveDir(%q, %q) = %q, want %q", c.file, c.last, got, c.want)
		}
	}
}

// 1.5.1 (D1): File > Open starts in the folder of Settings > Preferences; without it (or gone) in Downloads, else in the
// home folder; no longer in the last folder used (an export changed it)
func TestOpenStartsInTheDefaultFolder(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())         // Windows
	t.Setenv("XDG_CONFIG_HOME", t.TempDir()) // Linux
	last, chosen := t.TempDir(), t.TempDir()
	app := &App{settings: Settings{LastDir: last}}
	first := app.OpenDir()
	if first == last || existingDir(first) == "" {
		t.Fatalf("Open starts in %q (last folder %q)", first, last)
	}
	if got, err := app.SetDefaultDir(" " + chosen + " "); got != chosen || err != nil {
		t.Fatalf("SetDefaultDir: %q, %v", got, err)
	}
	if got := NewApp().OpenDir(); got != chosen {
		t.Fatalf("after restart %q, want %q", got, chosen)
	}
	if got, err := app.SetDefaultDir(filepath.Join(chosen, "gone")); got != first || err != nil {
		t.Fatalf("folder gone: %q, %v, want %q", got, err, first)
	}
}

// REVISAO1 G-X (1.5.1): on Linux, Downloads is XDG_DOWNLOAD_DIR of user-dirs.dirs, with "$HOME" expanded; no file, no
// line or an empty value: ~/Downloads
func TestXDGDownloadDir(t *testing.T) {
	home := filepath.Join("/home", "u")
	for _, c := range [][2]string{
		{"", filepath.Join(home, "Downloads")},
		{"XDG_DESKTOP_DIR=\"$HOME/Desktop\"\n", filepath.Join(home, "Downloads")},
		{"XDG_DOWNLOAD_DIR=\"\"\n", filepath.Join(home, "Downloads")},
		{"# x\nXDG_DOWNLOAD_DIR=\"$HOME/Baixados\"\nXDG_MUSIC_DIR=\"$HOME/Music\"\n", filepath.Join(home, "Baixados")},
		{"XDG_DOWNLOAD_DIR=\"/data/dl\"\n", "/data/dl"},
	} {
		if got := xdgDownloadDir(c[0], home); got != c[1] {
			t.Errorf("%q: %q, want %q", c[0], got, c[1])
		}
	}
}

// standard 19e (owner 26/11): the Advanced Search report is proposed as "<database> - Pesquisa Avançada", in the
// language of the screen, never "_termos"
func TestTermsReportName(t *testing.T) {
	defer i18n.SetLang("en")
	for lang, want := range map[string]string{"pt-BR": "DB3 - Pesquisa Avançada", "en": "DB3 - Advanced Search", "es": "DB3 - Búsqueda Avanzada"} {
		i18n.SetLang(lang)
		if got := termsReportName("DB3"); got != want {
			t.Errorf("%s: %q, want %q", lang, got, want)
		}
	}
}

// review 1.4.1: the save box of the Advanced Search report is titled as in Python ("Advanced Search report"), not
// "Export to XLSX". Dialog standard 1.4.1 (GO-A11): every export's save box is titled as its item of the Export list
// (without "..."), as Python; they said "Export to <FORMAT>"
func TestTermsSaveBoxTitle(t *testing.T) {
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	var title string
	saveFileDialog = func(_ context.Context, o runtime.SaveDialogOptions) (string, error) { title = o.Title; return "", nil }
	a := &App{ctx: context.Background()}
	if out, err := a.ExportTerms(backend.TermsResult{}, false, "xlsx"); out.Path != "" || err != nil || title != "Advanced Search report" {
		t.Errorf("terms: %v %v, title %q", out, err, title)
	}
	if _, err := a.ExportQuery("SELECT 1", "xlsx"); err != nil || title != "SQL result" {
		t.Errorf("query: %v, title %q", err, title)
	}
	for _, c := range []struct {
		want   string
		export func() (backend.Written, error)
	}{
		{"Current table", func() (backend.Written, error) { return a.ExportTable("t", "csv", nil, "", "", false) }},
		{"Marked rows", func() (backend.Written, error) { return a.ExportMarked("t", "xlsx", nil) }},
		{"Current table schema", func() (backend.Written, error) { return a.ExportSchema("t", "csv") }},
		{"Database schema", func() (backend.Written, error) { return a.ExportSchema("", "xlsx") }},
		{"All-tables search result (Excel)", func() (backend.Written, error) { return a.ExportSearch("x", nil) }},
	} {
		title = ""
		if _, err := c.export(); err != nil || title != c.want {
			t.Errorf("%s: %v, title %q", c.want, err, title)
		}
	}
}

// review 1.4.1: the Advanced Search report saved through the app (save box, job, backend) is a real .xlsx, read back:
// one sheet per table with rows found, the table's columns and the rows found
func TestExportTermsWritesXLSX(t *testing.T) {
	dbPath := filepath.Join(t.TempDir(), "db.duckdb")
	db, err := sql.Open("duckdb", dbPath)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec(`CREATE TABLE pontos (id INTEGER, nome VARCHAR); INSERT INTO pontos VALUES (1, 'gerador a'), (2, 'turbina');
		CREATE TABLE outra (x VARCHAR); INSERT INTO outra VALUES ('nada')`)
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	if _, err := app.open(dbPath); err != nil {
		t.Fatal(err)
	}
	res, err := app.SearchTerms([]string{"gerador a", "nada mais"}, false, "", false, false)
	if err != nil {
		t.Fatal(err)
	}
	out := filepath.Join(t.TempDir(), "report.xlsx")
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	saveFileDialog = func(context.Context, runtime.SaveDialogOptions) (string, error) { return out, nil }
	if got, err := app.ExportTerms(res, false, "xlsx"); err != nil || got != (backend.Written{Path: out, Count: 1}) {
		t.Fatalf("ExportTerms = %v, %v", got, err)
	}
	book, err := excelize.OpenFile(out)
	if err != nil {
		t.Fatal(err)
	}
	defer book.Close()
	if sheets := book.GetSheetList(); !slices.Equal(sheets, []string{"pontos"}) {
		t.Errorf("sheets %v", sheets)
	}
	if rows, _ := book.GetRows("pontos"); !reflect.DeepEqual(rows, [][]string{{"id", "nome"}, {"1", "gerador a"}}) {
		t.Errorf("pontos sheet %v", rows)
	}
}

// owner 31/12: Export > Whole database writes every table to Excel, SQLite or DuckDB; its box is titled as the item and
// proposes the name of the open file, never the open file itself; the engine counts the tables
func TestExportWholeDatabase(t *testing.T) {
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	dir := t.TempDir()
	db, err := sql.Open("duckdb", filepath.Join(dir, "db.duckdb"))
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec("CREATE TABLE a AS SELECT 1 AS n; CREATE TABLE b AS SELECT i FROM range(3) r(i)")
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	if _, err := app.open(filepath.Join(dir, "db.duckdb")); err != nil {
		t.Fatal(err)
	}
	for format, name := range map[string]string{"xlsx": "db.xlsx", "sqlite": "db.sqlite", "duckdb": "db (copy).duckdb"} {
		if v, _ := backend.SQLiteVersion(); format == "sqlite" && v == "" {
			continue // no embedded sqlite extension (run a build first)
		}
		var box runtime.SaveDialogOptions
		out := filepath.Join(dir, "out."+format)
		saveFileDialog = func(_ context.Context, o runtime.SaveDialogOptions) (string, error) { box = o; return out, nil }
		if w, err := app.ExportDatabase(format); err != nil || w != (backend.Written{Path: out, Count: 2}) || box.Title != "Whole database" || box.DefaultFilename != name {
			t.Errorf("%s: %+v (%v), title %q, name %q", format, w, err, box.Title, box.DefaultFilename)
		}
		if format == "xlsx" {
			book, _ := excelize.OpenFile(out)
			sheet, _ := book.GetRows("b")
			if a, _ := book.GetRows("a"); len(sheet) != 4 || len(book.GetSheetList()) != 2 || !reflect.DeepEqual(a, [][]string{{"n"}, {"1"}}) {
				t.Errorf("sheets %v, a %v, b %v", book.GetSheetList(), a, sheet)
			}
			book.Close()
			continue
		}
		back := backend.NewDBManager()
		if err := back.Connect(out); err != nil {
			t.Fatal(err)
		}
		if n, err := back.GetRowCount("b", ""); n != 3 || err != nil {
			t.Errorf("%s: b has %d rows (%v)", format, n, err)
		}
		if n, err := back.GetRowCount("a", "1"); n != 1 || err != nil {
			t.Errorf("%s: a has %d rows with its value (%v)", format, n, err)
		}
		back.Close()
	}
}

// owner 26/11: the progress of a search goes to the UI at most 5 times a second, the first and the last always
func TestProgressAtMostFiveASecond(t *testing.T) {
	a := &App{}
	t0 := time.Now()
	ms := func(n int) time.Time { return t0.Add(time.Duration(n) * time.Millisecond) }
	steps := []struct {
		done, total int
		at          time.Time
		want        bool
	}{
		{1, 287, ms(0), true},    // the first
		{2, 287, ms(10), false},  // 10 ms later
		{3, 287, ms(199), false}, // still inside the 200 ms
		{4, 287, ms(200), true},  // 200 ms after the last one sent
		{5, 287, ms(350), false},
		{287, 287, ms(360), true}, // the last
		{40, 0, ms(370), false},   // unknown total: also limited
		{41, 0, ms(560), true},
	}
	for _, s := range steps {
		if got := a.progressDue(s.done, s.total, s.at); got != s.want {
			t.Errorf("progressDue(%d, %d) at %v = %v, want %v", s.done, s.total, s.at.Sub(t0), got, s.want)
		}
	}
}

// standard 14 (owner 26/11): a file that does not exist gives only "File not found: {path}", never the text of the
// system (GetFileAttributesEx, errno); a relative path typed in the path bar is never resolved against the folder of
// the exe; a relative file on the command line is, against the folder the program was called from
func TestOpenMissingFileShortMessage(t *testing.T) {
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	dir := t.TempDir()
	for _, path := range []string{
		filepath.Join(dir, "missing.duckdb"),        // the file is missing
		filepath.Join(dir, "no folder", "db.accdb"), // its folder too
		"data",                                 // relative: what the owner hit (...\amd64\data)
		filepath.Join("data", "sample.duckdb"), // relative, even where it exists
	} {
		_, err := app.open(path)
		if want := "File not found: " + path; err == nil || err.Error() != want {
			t.Errorf("LoadDatabase(%q) = %v, want %q", path, err, want)
		}
	}
	args := os.Args
	t.Cleanup(func() { os.Args = args })
	os.Args = []string{"mdb2sql", "-flag", filepath.Join("sub", "db.accdb")}
	if want, _ := filepath.Abs(filepath.Join("sub", "db.accdb")); app.GetBootstrap().StartupPath != want {
		t.Errorf("StartupPath = %q, want %q", app.GetBootstrap().StartupPath, want)
	}
	os.Args = []string{"mdb2sql"}
	t.Setenv("MDB2SQL_DB_PATH", "")
	if got := app.GetBootstrap().StartupPath; got != "" {
		t.Errorf("StartupPath without a file = %q", got)
	}
}

// the user's real settings (a saved language, for one) must not change what the tests see
func TestMain(m *testing.M) {
	dir, _ := os.MkdirTemp("", "mdb2sql-settings-")
	os.Setenv("APPDATA", dir)
	os.Setenv("XDG_CONFIG_HOME", dir)
	// o padrao e portugues (dono 07/12); estes testes leem as mensagens em ingles
	if defaultLang != "pt-BR" {
		panic("default language " + defaultLang)
	}
	defaultLang = "en"
	code := m.Run()
	os.RemoveAll(dir)
	os.Exit(code)
}

// standard items 27-29: Access is converted once to a SQLite file in the temporary folder. Only leaving the app asks
// about it, and only while it was not saved; another file, Close and Reopen just delete it. File > Save writes it as
// SQLite (a copy), DuckDB or Excel, the database stays open, and the same unchanged Access file then opens the SQLite or
// DuckDB saved from it.
func TestConvertedSQLiteLifecycle(t *testing.T) {
	// not t.TempDir: the sqlite extension unpacked here stays loaded in this process, so Windows cannot delete it
	cache, _ := os.MkdirTemp("", "mdb2sql-cache-")
	t.Cleanup(func() { os.RemoveAll(cache) }) // best effort
	t.Setenv("LOCALAPPDATA", cache)
	t.Setenv("XDG_CACHE_HOME", cache)
	t.Setenv("MDB2SQL_ACCESS_READER", "")
	mdb, _ := filepath.Abs(filepath.Join("backend", "testdata", "types.mdb")) // a relative path is refused, and the test was skipped
	other := filepath.Join(t.TempDir(), "other.duckdb")
	db, _ := sql.Open("duckdb", other)
	db.Exec("CREATE TABLE t (id INTEGER)")
	db.Close()
	gone := func(path string) bool { _, err := os.Stat(path); return os.IsNotExist(err) }
	// each conversion needs its own Access file: the same one reopened uses what was saved from it
	copyMDB := func(name string) string {
		data, _ := os.ReadFile(mdb)
		p := filepath.Join(t.TempDir(), name)
		os.WriteFile(p, data, 0o644)
		return p
	}

	var logged []string
	logHook = func(text string) { logged = append(logged, text) }
	t.Cleanup(func() { logHook = nil })
	app := NewApp()
	t.Cleanup(func() { app.shutdown(context.Background()) })
	if _, err := app.open(mdb); err != nil {
		t.Skipf("no Access reader or sqlite extension here (run a build first): %v", err)
	}
	first := app.converted
	if app.PendingConversion() != "types.mdb" || !strings.HasPrefix(first, filepath.Join(os.TempDir(), "mdb2sql-go-wails-react")+string(filepath.Separator)) {
		t.Fatalf("pending %q, converted file %q (want it in the temporary folder)", app.PendingConversion(), first)
	}
	if !app.asksOnExit() {
		t.Fatal("leaving with the converted file not saved must ask")
	}
	// owner 31/12: Export > Whole database is no save: the file is written, leaving still asks and the Access file is converted
	// again next time
	defer func(f func(context.Context, runtime.SaveDialogOptions) (string, error)) { saveFileDialog = f }(saveFileDialog)
	whole := filepath.Join(t.TempDir(), "whole.sqlite")
	saveFileDialog = func(context.Context, runtime.SaveDialogOptions) (string, error) { return whole, nil }
	if w, err := app.ExportDatabase("sqlite"); err != nil || w.Path != whole || w.Count == 0 || w.Rows || !app.asksOnExit() || app.savedConversion(mdb) != "" || app.dbName != "types.mdb" {
		t.Fatalf("whole database: %+v (%v), asks %v, remembered %q", w, err, app.asksOnExit(), app.savedConversion(mdb))
	}
	// another file: nobody is asked, the converted file is deleted
	if _, err := app.open(other); err != nil || app.dbName != "other.duckdb" || app.converted != "" || !gone(first) {
		t.Fatalf("another file: %v, open %q, converted %q left=%v", err, app.dbName, app.converted, !gone(first))
	}
	if app.asksOnExit() {
		t.Fatal("nothing to ask with a DuckDB file open")
	}
	// Close: the same
	if _, err := app.open(mdb); err != nil {
		t.Fatal(err)
	}
	second := app.converted
	if err := app.CloseDatabase(); err != nil || app.dbName != "" || !gone(second) {
		t.Fatalf("close: %v, open %q, left=%v", err, app.dbName, !gone(second))
	}

	// Save as SQLite: a copy of the converted file; the database stays open, nothing more to ask, and it is remembered
	dir := t.TempDir()
	if _, err := app.open(mdb); err != nil {
		t.Fatal(err)
	}
	third, saved := app.converted, filepath.Join(dir, "types.sqlite")
	if _, err := app.saveTo(saved, "sqlite"); err != nil {
		t.Fatal(err)
	}
	if gone(saved) || gone(third) || app.dbName != "types.mdb" || app.PendingConversion() != "" || app.asksOnExit() {
		t.Fatalf("after save: saved gone=%v, temp gone=%v, open %q, pending %q", gone(saved), gone(third), app.dbName, app.PendingConversion())
	}
	if rows, err := app.GetRowCount("Tipos", nil, ""); err != nil || rows != 3 {
		t.Fatalf("the database must stay open after a save: %d rows (%v)", rows, err)
	}
	// Reopen (F5): the temporary file goes, and the same unchanged Access file opens the SQLite saved from it
	if _, err := app.open(mdb); err != nil || !gone(third) || app.converted != "" || app.dbManager.Source() != backend.SourceSQLite {
		t.Fatalf("reopen: %v, temp left=%v, converted %q, source %q", err, !gone(third), app.converted, app.dbManager.Source())
	}
	// the name Save proposes there would be the file that is open: "<name> (copy)"; and saving over it is refused
	if got := saveName(dir, app.dbStem(), "sqlite", app.dbPath, app.dbManager.Path()); got != "types (copy).sqlite" {
		t.Errorf("proposed name %q", got)
	}
	if got := saveName(dir, app.dbStem(), "duckdb", app.dbPath, app.dbManager.Path()); got != "types.duckdb" {
		t.Errorf("proposed name %q", got)
	}
	if _, err := app.saveTo(saved, "sqlite"); err == nil || err.Error() != i18n.T("err.exportOverOpen") {
		t.Errorf("save over the open file: %v", err)
	}

	// Save as DuckDB: remembered too (the same Access file then opens the DuckDB file)
	second2 := copyMDB("duck.mdb")
	if _, err := app.open(second2); err != nil {
		t.Fatal(err)
	}
	duck := filepath.Join(dir, "duck.duckdb")
	if _, err := app.saveTo(duck, "duckdb"); err != nil || app.asksOnExit() {
		t.Fatalf("save as DuckDB: %v", err)
	}
	if _, err := app.open(second2); err != nil || app.converted != "" || app.dbManager.Source() != backend.SourceDuckDB || app.dbManager.Path() != duck {
		t.Fatalf("reopen after DuckDB: %v, converted %q, source %q", err, app.converted, app.dbManager.Source())
	}
	// the Log says the format of the saved file (standard 13), SQLite or DuckDB, never "SQLite" for a .duckdb
	for _, want := range []string{"types.mdb: opened the SQLite saved from it (" + saved + ")", "duck.mdb: opened the DuckDB saved from it (" + duck + ")"} {
		if !slices.Contains(logged, want) {
			t.Errorf("Log without %q: %q", want, logged)
		}
	}
	// Save as Excel: nothing more to ask, but the Access file is converted again next time
	third2 := copyMDB("sheet.mdb")
	if _, err := app.open(third2); err != nil {
		t.Fatal(err)
	}
	if _, err := app.saveTo(filepath.Join(dir, "sheet.xlsx"), "xlsx"); err != nil || app.asksOnExit() || app.savedConversion(third2) != "" {
		t.Fatalf("save as Excel: %v, asks %v, remembered %q", err, app.asksOnExit(), app.savedConversion(third2))
	}
	// a save that fails leaves the question in place
	if _, err := app.open(copyMDB("fail.mdb")); err != nil {
		t.Fatal(err)
	}
	if _, err := app.saveTo(filepath.Join(dir, "missing", "x.sqlite"), "sqlite"); err == nil || !app.asksOnExit() {
		t.Fatalf("failed save: %v, asks %v", err, app.asksOnExit())
	}
	// Exit: the UI asked (Exit), nothing more is asked and the converted file is removed
	last := app.converted
	app.Exit()
	if app.asksOnExit() {
		t.Fatal("asked again after Exit")
	}
	app.shutdown(context.Background())
	if !gone(last) {
		t.Fatalf("converted file left after exit: %s", last)
	}
}

// standard item 29: what a crash left is removed at startup from the temporary folders, from the folders beside
// Access files that had to hold a converted file (kept in the settings) and from where 1.3.0 kept them; the Log line
// waits for the UI to ask for it
func TestStartupCleansLeftovers(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())         // Windows
	t.Setenv("XDG_CONFIG_HOME", t.TempDir()) // Linux
	cache, temp := t.TempDir(), t.TempDir()
	t.Setenv("LOCALAPPDATA", cache)
	t.Setenv("XDG_CACHE_HOME", cache)
	for _, k := range []string{"TMP", "TEMP", "TMPDIR"} {
		t.Setenv(k, temp)
	}
	beside := filepath.Join(t.TempDir(), "mdb2sql-go-wails-react")
	roots := []string{backend.ConvertedRoots("")[0], beside, backend.LegacyConvertedRoot()}
	if roots[0] != filepath.Join(temp, "mdb2sql-go-wails-react") {
		t.Fatalf("temporary root %q", roots[0])
	}
	for _, root := range roots {
		dead := filepath.Join(root, "2147483646", "x") // no such process
		if err := os.MkdirAll(dead, 0o755); err != nil {
			t.Fatal(err)
		}
		os.WriteFile(filepath.Join(dead, "old.sqlite"), []byte("x"), 0o644)
	}
	NewApp().rememberTempDir(beside)
	app := NewApp() // the next run
	if len(app.settings.TempDirs) != 1 || app.settings.TempDirs[0] != beside {
		t.Fatalf("folder beside the Access file not kept: %q", app.settings.TempDirs)
	}
	app.cleanStale()
	for _, root := range roots {
		if _, err := os.Stat(root); !os.IsNotExist(err) {
			t.Errorf("leftover folder %s: %v", root, err)
		}
	}
	lines := app.GetBootstrap().Log
	if len(lines) != 1 || !strings.Contains(lines[0], "3") || app.GetBootstrap().Log != nil {
		t.Errorf("startup log %q", lines)
	}
	if len(NewApp().settings.TempDirs) != 0 {
		t.Errorf("a folder that is gone still kept: %q", NewApp().settings.TempDirs)
	}
}

// standard item 22: the SQLite saved from an Access file is kept in the settings between runs; the same unchanged file
// opens it without converting, and a change in the Access file or in the saved SQLite converts again
func TestSavedConversionPersists(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())         // Windows
	t.Setenv("XDG_CONFIG_HOME", t.TempDir()) // Linux
	dir := t.TempDir()
	src, dest := filepath.Join(dir, "DB4.accdb"), filepath.Join(dir, "DB4.sqlite")
	write := func(path, text string) {
		t.Helper()
		if err := os.WriteFile(path, []byte(text), 0o644); err != nil {
			t.Fatal(err)
		}
	}
	write(src, "access")
	write(dest, "sqlite")
	// standard 19b: saved by an older conversion (its key has no converter version): converted again, entry dropped
	NewApp().rememberConversion(src, fileKey(src), dest)
	if got := NewApp().savedConversion(src); got != "" {
		t.Fatalf("a conversion of an older converter reused: %q", got)
	}
	if _, ok := NewApp().settings.Converted[pathKey(src)]; ok {
		t.Fatal("entry of an older conversion kept")
	}
	NewApp().rememberConversion(src, accessKey(src), dest)
	if got := NewApp().savedConversion(src); got != dest { // a new run
		t.Fatalf("saved conversion after restart: %q", got)
	}
	write(src, "access, changed") // another size: converted again, and the old entry is dropped
	if got := NewApp().savedConversion(src); got != "" {
		t.Fatalf("changed Access file reused %q", got)
	}
	if _, ok := NewApp().settings.Converted[pathKey(src)]; ok {
		t.Fatal("entry of a changed Access file kept")
	}
	NewApp().rememberConversion(src, accessKey(src), dest)
	write(dest, "sqlite, changed")
	if got := NewApp().savedConversion(src); got != "" {
		t.Fatalf("changed SQLite reused %q", got)
	}
	if got := NewApp().savedConversion(filepath.Join(dir, "DB4.duckdb")); got != "" {
		t.Fatalf("not an Access file: %q", got)
	}
}

// Tema, idioma e ultima pasta sobrevivem a um reinicio; valor desconhecido e recusado
func TestSettingsPersist(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())         // Windows
	t.Setenv("XDG_CONFIG_HOME", t.TempDir()) // Linux
	app := NewApp()
	if app.GetBootstrap().Theme != "system" {
		t.Fatalf("default theme %q", app.GetBootstrap().Theme)
	}
	if err := app.SetTheme("dark"); err != nil {
		t.Fatal(err)
	}
	if err := app.SetTheme("blue"); err == nil {
		t.Fatal("unknown theme accepted")
	}
	if got := NewApp().GetBootstrap().Theme; got != "dark" {
		t.Fatalf("theme after restart %q", got)
	}
	defer i18n.SetLang("en")
	if app.GetBootstrap().Language != "en" {
		t.Fatalf("default language %q", app.GetBootstrap().Language)
	}
	if err := app.SetLanguage("es"); err != nil || app.SetLanguage("fr") == nil {
		t.Fatalf("SetLanguage: %v", err)
	}
	if got := NewApp().GetBootstrap().Language; got != "es" || i18n.T("menu.file") != "Archivo" {
		t.Fatalf("language after restart %q", got)
	}
	// Show NULL: off by default, also for a settings file written before the option existed
	if err := os.WriteFile(settingsPath(), []byte(`{"theme": "dark"}`), 0o644); err != nil {
		t.Fatal(err)
	}
	if app = NewApp(); app.GetBootstrap().ShowNull {
		t.Fatal("Show NULL on by default")
	}
	if err := app.SetShowNull(true); err != nil || !NewApp().GetBootstrap().ShowNull {
		t.Fatalf("Show NULL after restart: %v", err)
	}
	// default search scope (standard 18a): all tables, also over the "searchScope": "table" that older versions wrote
	// for everyone; then what was chosen; an unknown one is refused
	if err := os.WriteFile(settingsPath(), []byte(`{"theme": "dark", "searchScope": "table"}`), 0o644); err != nil {
		t.Fatal(err)
	}
	if app = NewApp(); app.GetBootstrap().SearchScope != "all" {
		t.Fatalf("default search scope %q", app.GetBootstrap().SearchScope)
	}
	if err := app.SetSearchScope("table"); err != nil || app.SetSearchScope("everything") == nil || NewApp().GetBootstrap().SearchScope != "table" {
		t.Fatalf("search scope after restart: %v", err)
	}
	// 1.5.4 (owner 15/12): Preferences > General > Default rows: 100 in an older file without it, then what was chosen
	// (Fit to window is "fit"); an unknown one is refused
	if b := NewApp().GetBootstrap(); b.Rows != "100" {
		t.Fatalf("default rows %q", b.Rows)
	}
	if err := app.SetDefaultRows("fit"); err != nil || app.SetDefaultRows("0") == nil || NewApp().GetBootstrap().Rows != "fit" {
		t.Fatalf("rows after restart: %v", err)
	}
}

// 141d: the UI reads all it needs at startup in one call. Every saved setting comes back as saved, with the JSON names
// App.tsx reads; the Log lines of the startup only in the first call; the display warning and the startup file too
func TestGetBootstrap(t *testing.T) {
	t.Setenv("APPDATA", t.TempDir())         // Windows
	t.Setenv("XDG_CONFIG_HOME", t.TempDir()) // Linux
	defer i18n.SetLang("en")
	saved := Settings{Theme: "dark", Language: "pt-BR", ShowNull: true, SearchScope: "table", TermMatch: "contains", TermScope: "table", TermKeepDash: true}
	data, _ := json.Marshal(saved)
	if err := os.MkdirAll(filepath.Dir(settingsPath()), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(settingsPath(), data, 0o644); err != nil {
		t.Fatal(err)
	}
	args := os.Args
	t.Cleanup(func() { os.Args = args })
	db := filepath.Join(t.TempDir(), "DB3.sqlite")
	os.Args = []string{"mdb2sql", db}
	app := NewApp()
	app.startLog = []string{"3 converted files from an earlier session removed"}
	app.displayWarn = &DisplayWarning{Text: "X11 unavailable; using Wayland.", Distro: "Debian", Command: "sudo apt install xwayland"}
	want := Bootstrap{
		Theme: "dark", Language: "pt-BR", ShowNull: true, SearchScope: "table", Rows: "100", // an older file: 100 (1.5.4)
		TermPrefs:   TermPrefs{Match: "contains", Scope: "table", IgnoreBlank: true, IgnoreDash: false},
		Log:         app.startLog,
		Display:     app.displayWarn,
		StartupPath: db,
	}
	got := app.GetBootstrap()
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("bootstrap\n got %+v\nwant %+v", got, want)
	}
	out, _ := json.Marshal(got)
	var fields map[string]any
	if err := json.Unmarshal(out, &fields); err != nil {
		t.Fatal(err)
	}
	names := slices.Sorted(maps.Keys(fields))
	// 1.5.3 (owner 14/12): the table list width is no longer saved (it fits each opened file)
	if want := []string{"display", "language", "log", "rows", "searchScope", "showNull", "startupPath", "termPrefs", "theme"}; !slices.Equal(names, want) {
		t.Fatalf("JSON fields %q, App.tsx reads %q", names, want)
	}
	// a second call (StrictMode in development): the same settings, the startup Log lines already given
	want.Log = nil
	if again := app.GetBootstrap(); !reflect.DeepEqual(again, want) {
		t.Fatalf("second call %+v", again)
	}
}
