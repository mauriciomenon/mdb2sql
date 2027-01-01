package main

import (
	"context"
	_ "embed"
	"encoding/json"
	"errors"
	"fmt"
	"io/fs"
	"mdb2sql/backend"
	"mdb2sql/i18n"
	"os"
	"path/filepath"
	goruntime "runtime"
	"runtime/debug"
	"slices"
	"strings"
	"sync"
	"syscall"
	"time"

	"github.com/wailsapp/wails/v2/pkg/runtime"
)

// wails.json e a fonte unica da versao (info.productVersion); o Wails CLI usa o mesmo campo no recurso do exe
// !T: Single source of the app version, embedded so the About dialog and the exe resource always agree
//
//go:embed wails.json
var wailsJSON []byte

// Numero (pasta de cache), commit completo e hora do build, gravados por scripts\build_w11.ps1 (-ldflags -X); vazios
// fora do build: o Sobre diz "dev"
var (
	buildNumber string
	buildCommit string
	buildTime   string // AAAA-MM-DDTHH:MM do build, ao lado do nome no Sobre (dono 15/12)
)

// App struct principal do Wails - contem contexto e DB manager
// !T: Main Wails application struct holding context and database manager singleton
type App struct {
	ctx       context.Context
	dbManager *backend.DBManager
	dbName    string
	dbPath    string // resolved path of the open file; default folder of the save dialogs
	settings  Settings
	// LoadDatabase opened this file beside the open one, which keeps answering until SwitchDatabase: the file asked for,
	// the SQLite or DuckDB saved from it that was opened in its place ("" = none) and when the opening began
	pendingMu                 sync.Mutex // the three fields below: LoadDatabase, SwitchDatabase and shutdown may meet
	pending                   *backend.Prepared
	pendingPath, pendingSaved string
	pendingStart              time.Time

	// Access file converted to SQLite: the temporary file it is read from and the Access file it came from
	converted, convertedFrom string
	convertedFromKey         string          // accessKey of the Access file converted now
	convSaved                bool            // File > Save already wrote it somewhere: leaving it asks nothing
	startLog                 []string        // Log lines of the startup, read by the UI once it listens (GetBootstrap)
	displayWarn              *DisplayWarning // Linux: X11 missing, running on Wayland (display.go)

	progressMu   sync.Mutex
	lastProgress time.Time // when the last "progress" event went to the UI (progressDue)

	jobMu        sync.Mutex
	cancel       context.CancelFunc // of the running load, export or term search
	jobSeq       int                // the last job started: one that ends after another started leaves the state of that one
	exporting    bool               // the running job is an export or a save: leaving the app asks first
	exitOK       bool               // the UI asked what it had to (Exit): the window may close
	queryCancel  context.CancelFunc // of the running SQL tab query (one at a time)
	querySeq     int
	searchCancel context.CancelFunc // of the running "All tables" search
	countCancel  context.CancelFunc // of the running row count of the table list
	answer       chan string        // the question on the screen, waiting for ReplaceAnswer or WideAnswer
}

// AppInfo alimenta o dialogo Sobre: versao do app e versoes de runtime lidas em execucao
// !T: Data for the About dialog; React adds its own version on the frontend side
type AppInfo struct {
	Version   string `json:"version"`
	Commit    string `json:"commit"`    // full commit hash of the build; "" = not an official build ("dev")
	BuildTime string `json:"buildTime"` // "2026-12-15T14:33" beside the name in the About; "" outside the official build
	Go        string `json:"go"`
	Wails     string `json:"wails"`
	Webview   string `json:"webview"` // what draws the window: "WebView2 158.0.4370.33", "WebKitGTK"
	DuckDB    string `json:"duckdb"`
	SQLite    string `json:"sqlite"`   // the SQLite inside DuckDB's sqlite extension, the one that reads the files; "" = none
	Mdbtools  string `json:"mdbtools"` // "mdbtools 1.0.1" (embedded) or "mdbtools" (on PATH); "" = none
}

func productVersion() string {
	var cfg struct {
		Info struct {
			ProductVersion string `json:"productVersion"`
		} `json:"info"`
	}
	if err := json.Unmarshal(wailsJSON, &cfg); err != nil || cfg.Info.ProductVersion == "" {
		return "unknown"
	}
	return cfg.Info.ProductVersion
}

// wailsVersion le a versao do modulo Wails realmente linkado no binario
func wailsVersion() string {
	if bi, ok := debug.ReadBuildInfo(); ok {
		for _, dep := range bi.Deps {
			if dep.Path == "github.com/wailsapp/wails/v2" {
				return dep.Version
			}
		}
	}
	return "unknown"
}

// GetAppInfo retorna versao do app e dos runtimes para o dialogo Sobre
func (a *App) GetAppInfo() AppInfo {
	duck, err := backend.DuckDBVersion()
	if err != nil {
		duck = "unknown"
	}
	lite, _ := backend.SQLiteVersion()
	mdbtools, _ := backend.MdbtoolsLabel()
	return AppInfo{
		Version:   productVersion(),
		Commit:    buildCommit,
		BuildTime: buildTime,
		Go:        strings.TrimPrefix(goruntime.Version(), "go"),
		Wails:     wailsVersion(),
		Webview:   webviewVersion(),
		DuckDB:    duck,
		SQLite:    lite,
		Mdbtools:  mdbtools,
	}
}

// DatabaseName retorna o nome do arquivo aberto (sem pasta); "" se nenhum
// !T: The frontend cannot know which file an empty path resolved to (MDB2SQL_DB_PATH or sample)
func (a *App) DatabaseName() string {
	return a.dbName
}

// DatabasePath is the full path of the open file ("" if none): the path field of the top bar shows it
func (a *App) DatabasePath() string {
	return a.dbPath
}

// SourceKind diz por qual leitor o arquivo foi aberto (DuckDB, SQLite, Access ODBC, mdbtools)
func (a *App) SourceKind() string {
	return a.dbManager.Source()
}

// Cria nova instancia App com DB manager inicializado
// !T: Factory function returning App with initialized database manager singleton
func NewApp() *App {
	a := &App{
		dbManager: backend.NewDBManager(),
		settings:  loadSettings(),
	}
	backend.OnSourceFolderTemp = a.rememberTempDir
	return a
}

// Callback de startup chamado quando app inicia - salva contexto
// !T: Wails lifecycle hook called on app startup, stores context for runtime methods
func (a *App) startup(ctx context.Context) {
	a.ctx = ctx
	a.cleanStale()
}

// cleanStale removes the converted files a crash left behind: in the two temporary folders, in the folders beside
// Access files that had to hold one (kept in the settings) and where 1.3.0 kept them (%LOCALAPPDATA%)
func (a *App) cleanStale() {
	roots := append(backend.ConvertedRoots(""), a.settings.TempDirs...)
	if n := backend.CleanStaleConverted(append(roots, backend.LegacyConvertedRoot())...); n > 0 {
		a.startLog = append(a.startLog, i18n.N("log.staleRemoved", n, n))
	}
	// a folder that is gone needs no more looking
	kept := slices.DeleteFunc(slices.Clone(a.settings.TempDirs), func(d string) bool { return existingDir(d) == "" })
	if len(kept) != len(a.settings.TempDirs) {
		a.settings.TempDirs = kept
		_ = a.saveSettings()
	}
}

// rememberTempDir keeps in the settings the folder created beside an Access file to hold its converted SQLite (no
// temporary folder could): the next start also looks there for leftovers
func (a *App) rememberTempDir(root string) {
	if !slices.Contains(a.settings.TempDirs, root) {
		a.settings.TempDirs = append(a.settings.TempDirs, root)
		_ = a.saveSettings()
	}
}

// Bootstrap is all the UI reads at startup, in one call (one IPC instead of nine, 141d): the saved settings, the Log
// lines of the startup, the Linux display warning and the file to open
type Bootstrap struct {
	Theme       string    `json:"theme"`
	Language    string    `json:"language"`
	ShowNull    bool      `json:"showNull"`
	SearchScope string    `json:"searchScope"`
	Rows        string    `json:"rows"` // Preferences > General > Default rows: "50" ... "1000" or "fit"
	TermPrefs   TermPrefs `json:"termPrefs"`
	// the Log lines of the startup, only in the first call: the events of Go sent before the UI listens would be lost
	Log         []string        `json:"log"`
	Display     *DisplayWarning `json:"display"`     // nil = none (display.go)
	StartupPath string          `json:"startupPath"` // "" = nothing to open at startup
}

// GetBootstrap is what the UI reads once at startup
func (a *App) GetBootstrap() Bootstrap {
	s := a.settings
	lines := a.startLog
	a.startLog = nil
	return Bootstrap{
		Theme:       s.Theme,
		Language:    s.Language,
		ShowNull:    s.ShowNull,
		SearchScope: s.SearchScope,
		Rows:        s.Rows,
		TermPrefs:   a.termPrefs(),
		Log:         lines,
		Display:     a.displayWarn,
		StartupPath: startupPath(),
	}
}

// log sends one line to the Log panel (View > Log) in the current language
func (a *App) log(key string, args ...any) {
	a.logText(i18n.T(key, args...))
}

// logHook gets every Log line too (tests read them; the Wails runtime only works inside the app)
var logHook func(text string)

func (a *App) logText(text string) {
	if logHook != nil {
		logHook(text)
	}
	if a.ctx != nil { // nil in tests: the Wails runtime only works inside the app
		runtime.EventsEmit(a.ctx, "log", text)
	}
}

// beforeClose (window close button, Alt+F4): with an export running, or the SQLite converted from an Access file not
// saved, the UI asks first and then calls Exit (standard item 27)
func (a *App) beforeClose(ctx context.Context) bool {
	ask := a.asksOnExit()
	if ask {
		runtime.EventsEmit(ctx, "exit-asked")
	}
	return ask
}

func (a *App) asksOnExit() bool {
	a.jobMu.Lock()
	defer a.jobMu.Unlock()
	return !a.exitOK && (a.exporting || a.PendingConversion() != "")
}

// Exit closes the app with no more questions: the UI calls it after asking what it had to (File > Exit, Ctrl+Q and
// the window close button). shutdown cancels a running export and deletes the converted file.
func (a *App) Exit() {
	a.jobMu.Lock()
	a.exitOK = true
	a.jobMu.Unlock()
	if a.ctx != nil { // nil in tests: the Wails runtime only works inside the app
		runtime.Quit(a.ctx)
	}
}

// shutdown: never leave the temporary SQLite behind; Close waits for the work in progress, so a running load, export,
// query or search is stopped first and an export has already removed its half-written file
func (a *App) shutdown(context.Context) {
	a.CancelJob()
	a.cancelReads()
	a.dropPending()
	a.dbManager.Close()
	backend.RemoveConverted(a.converted)
}

// PendingConversion is the name of the Access file whose converted SQLite was not saved yet: leaving the app asks about
// it ("" = nothing to ask)
func (a *App) PendingConversion() string {
	if a.converted == "" || a.convSaved {
		return ""
	}
	return filepath.Base(a.convertedFrom)
}

// fileKey identifies a file version: path, size and modification time ("" if it cannot be read)
func fileKey(path string) string {
	st, err := os.Stat(path)
	if err != nil {
		return ""
	}
	return fmt.Sprintf("%s|%d|%d", pathKey(path), st.Size(), st.ModTime().UnixNano())
}

// pathKey: the path as a key of the settings; only Windows takes A.mdb and a.mdb as the same file
func pathKey(path string) string {
	if goruntime.GOOS == "windows" {
		return strings.ToLower(path)
	}
	return path
}

// converterVersion goes into the key of an Access file converted and saved (standard 19b): a file saved by an older
// conversion (2 = Numeric(p,0) as integers, 19a) is converted again instead of reopened with the old column types
const converterVersion = "2"

// accessKey is the fileKey of an Access file plus the converter version
func accessKey(path string) string {
	if k := fileKey(path); k != "" {
		return k + "|conv" + converterVersion
	}
	return ""
}

// rememberConversion keeps in the settings, between runs, the SQLite or DuckDB file saved from an Access file: the
// Access file's fileKey (path, size, date), the saved file and its own fileKey (standard item 22). One entry per
// Access file.
func (a *App) rememberConversion(src, srcKey, dest string) {
	if src == "" || srcKey == "" {
		return
	}
	if a.settings.Converted == nil {
		a.settings.Converted = map[string]SavedConversion{}
	}
	a.settings.Converted[pathKey(src)] = SavedConversion{Key: srcKey, Dest: dest, DestKey: fileKey(dest)}
	_ = a.saveSettings() // best effort: unsaved, the next run converts the file again
}

// savedConversion returns the file saved from this same Access file (SQLite or DuckDB), in this run or an earlier one,
// if neither file changed since; a changed one is forgotten, so the file is converted again
func (a *App) savedConversion(src string) string {
	if ext := strings.ToLower(filepath.Ext(src)); ext != ".accdb" && ext != ".mdb" {
		return ""
	}
	id := pathKey(src)
	s, ok := a.settings.Converted[id]
	if !ok {
		return ""
	}
	if s.Key != "" && s.Key == accessKey(src) && s.DestKey != "" && fileKey(s.Dest) == s.DestKey {
		return s.Dest
	}
	delete(a.settings.Converted, id)
	_ = a.saveSettings()
	return ""
}

// replaceOK asks before writing over an existing file: the Wails save dialog does not ask (seen with the
// release exe: Save over an existing name replaced it without a prompt). title: Export, or Save for File > Save
func (a *App) replaceOK(title, path string) bool {
	if _, err := os.Stat(path); err != nil {
		return true
	}
	return askUI(a, title, i18n.T("dlg.replace", filepath.Base(path)))
}

// askUI asks the UI whether to replace files and waits for the answer (dialog standard 1.4.1, decisions 12-13: the
// app's own question, Yes / No of the catalog, No by default, Esc and the x = No; Wails' MessageDialog was the native
// Yes/No box, Esc and the x dead, the buttons in the language of Windows). A variable: tests answer it
var askUI = func(a *App, title, text string) bool {
	return a.waitAnswer(func() { runtime.EventsEmit(a.ctx, "replace-ask", title, text) })
}

// waitAnswer shows the question (show) and waits for ReplaceAnswer; the app closing answers No
func (a *App) waitAnswer(show func()) bool { return a.waitChoice(show) == "yes" }

// waitChoice shows a question (show) and waits for ReplaceAnswer or WideAnswer; the app closing answers "" (No, Cancel)
func (a *App) waitChoice(show func()) string {
	ch := make(chan string, 1)
	a.jobMu.Lock()
	a.answer = ch
	a.jobMu.Unlock()
	show()
	var closing <-chan struct{} // nil (waits only for the answer) without the app's context
	if a.ctx != nil {
		closing = a.ctx.Done()
	}
	select {
	case choice := <-ch:
		return choice
	case <-closing:
		return ""
	}
}

// ReplaceAnswer is the UI's answer to the replace question: true = Yes
func (a *App) ReplaceAnswer(yes bool) {
	if yes {
		a.WideAnswer("yes")
	} else {
		a.WideAnswer("")
	}
}

// WideAnswer is the UI's answer to askWide: "limit", "text" or "" (Cancel)
func (a *App) WideAnswer(choice string) {
	a.jobMu.Lock()
	ch := a.answer
	a.answer = nil
	a.jobMu.Unlock()
	if ch != nil {
		ch <- choice
	}
}

// askWide asks the UI what a save as SQLite does with integers beyond its 64 bits. A variable: tests answer it
var askWide = func(a *App, columns []backend.WideColumn) string {
	return a.waitChoice(func() { runtime.EventsEmit(a.ctx, "wide-ask", columns) })
}

// saveWide runs save; when it stops at integers SQLite cannot hold (nothing written), it asks once and runs again
func (a *App) saveWide(save func(wide ...string) (backend.Written, error)) (backend.Written, error) {
	written, err := save()
	var wide *backend.WideIntegers
	if !errors.As(err, &wide) {
		return written, err
	}
	choice := askWide(a, wide.Columns)
	if choice == "" {
		return backend.Written{}, errors.New(i18n.T("err.exportCancelled"))
	}
	return save(choice)
}

// itemTitle is the title of a native save or folder box: the item of the Export list, without "...", as Python
// (dialog standard 1.4.1, GO-A11; it was "Export to CSV/XLSX" for all)
func itemTitle(key string) string { return strings.TrimSuffix(i18n.T(key), "...") }

// closeDatabase leaves the open file (Close, another file, Reopen): nobody is asked; the temporary SQLite of an Access
// file is deleted and, when it was never saved, the Log says so (standard item 27)
func (a *App) closeDatabase() {
	a.cancelReads()
	a.dbManager.Close()
	a.dbName, a.dbPath = "", ""
	a.updateTitle()
	a.dropConverted()
}

// dropConverted deletes the SQLite converted for the Access file that was open (its connection is already closed)
func (a *App) dropConverted() {
	if a.converted != "" {
		backend.RemoveConverted(a.converted)
		if !a.convSaved {
			a.log("log.discarded", filepath.Base(a.convertedFrom))
		}
		a.converted, a.convertedFrom, a.convertedFromKey, a.convSaved = "", "", "", false
	}
}

// titleFor: "{file} - mdb2sql 1.5.5 - Go" with a file open, "mdb2sql 1.5.5 - Go" without (as Python)
func titleFor(name string) string {
	if name == "" {
		return windowTitle()
	}
	return name + " - " + windowTitle()
}

// updateTitle puts the name of the open file in the window title
func (a *App) updateTitle() {
	if a.ctx != nil { // nil in tests: the Wails runtime only works inside the app
		runtime.WindowSetTitle(a.ctx, titleFor(a.dbName))
	}
}

// CloseDatabase fecha o arquivo aberto (Arquivo > Fechar), sem perguntar nada
func (a *App) CloseDatabase() error {
	a.closeDatabase()
	return nil
}

// startupPath: arquivo da linha de comando ou, sem ele, MDB2SQL_DB_PATH; "" = nada para abrir ao iniciar. Relativo:
// contra a pasta de onde o programa foi chamado, aqui (LoadDatabase nao resolve caminho relativo, padrao 14)
func startupPath() string {
	path := os.Getenv("MDB2SQL_DB_PATH")
	for _, arg := range os.Args[1:] {
		if !strings.HasPrefix(arg, "-") {
			path = arg
			break
		}
	}
	if abs, err := filepath.Abs(path); path != "" && err == nil {
		return abs
	}
	return path
}

// SelectDatabase abre o seletor de arquivo nativo; retorna "" se o usuario cancelar
// !T: Only returns a path; LoadDatabase still validates it
func (a *App) SelectDatabase() (string, error) {
	return runtime.OpenFileDialog(a.ctx, runtime.OpenDialogOptions{
		Title:            i18n.T("dlg.open"),
		DefaultDirectory: a.OpenDir(),
		Filters:          openFilters(),
	})
}

// openFilters: "All databases" (default), Access, SQLite, DuckDB (owner's order), "All files", as the other three
func openFilters() []runtime.FileFilter {
	return []runtime.FileFilter{
		{DisplayName: i18n.T("filter.all") + " (*.accdb;*.mdb;*.sqlite;*.sqlite3;*.db;*.duckdb)", Pattern: "*.accdb;*.mdb;*.sqlite;*.sqlite3;*.db;*.duckdb"},
		{DisplayName: "Access (*.accdb;*.mdb)", Pattern: "*.accdb;*.mdb"},
		{DisplayName: "SQLite (*.sqlite;*.sqlite3;*.db)", Pattern: "*.sqlite;*.sqlite3;*.db"},
		{DisplayName: "DuckDB (*.duckdb)", Pattern: "*.duckdb"},
		{DisplayName: i18n.T("filter.files") + " (*)", Pattern: "*"},
	}
}

var allowedExts = map[string]struct{}{
	".accdb": {}, ".mdb": {}, ".sqlite": {}, ".sqlite3": {}, ".db": {}, ".duckdb": {},
}

// Valida caminho do banco de dados com protecao contra path traversal
// !T: Prevents path traversal via symlinks and validates file extension
func (a *App) validateDatabasePath(dbPath string) (string, error) {
	// Converte para caminho absoluto
	absPath, err := filepath.Abs(dbPath)
	if err != nil {
		return "", fmt.Errorf("%s: %w", i18n.T("err.badPath"), err)
	}

	// Resolve symlinks para prevenir path traversal
	// !T: EvalSymlinks prevents attacks via malicious.db -> /etc/passwd
	resolvedPath, err := filepath.EvalSymlinks(absPath)
	if errors.Is(err, fs.ErrNotExist) {
		return "", errors.New(i18n.T("err.notFound", dbPath)) // only the path, never the system text (standard 14)
	}
	if err != nil {
		return "", fmt.Errorf("%s: %w", i18n.T("err.badPath"), err)
	}

	// Garante que o caminho e um arquivo, nao diretorio: a folder is no file to open, "File not found", as Python
	// (GO-A13), whatever its name ends with
	info, err := os.Stat(resolvedPath)
	if errors.Is(err, fs.ErrNotExist) || err == nil && info.IsDir() {
		return "", errors.New(i18n.T("err.notFound", dbPath))
	}
	if err != nil {
		return "", fmt.Errorf("%s: %w", i18n.T("err.badPath"), err)
	}

	// Valida extensao do arquivo no caminho final
	ext := strings.ToLower(filepath.Ext(resolvedPath))
	if _, ok := allowedExts[ext]; !ok {
		return "", fmt.Errorf("%s: %s", i18n.T("err.openFailed"), i18n.T("err.unsupported", ext)) // the prefix of the other 3
	}

	return resolvedPath, nil
}

// Progress is sent to the UI as the "progress" event during loads and exports
type Progress struct {
	Done  int    `json:"done"`
	Total int    `json:"total"` // 0 = unknown
	Label string `json:"label"`
}

func (a *App) progress(done, total int, label string) {
	if a.ctx != nil && a.progressDue(done, total, time.Now()) { // ctx nil in tests: the Wails runtime only works inside the app
		runtime.EventsEmit(a.ctx, "progress", Progress{done, total, label})
	}
}

// progressDue: at most one progress event per 200 ms (5 a second, owner 26/11), always the first and the last; each
// event goes through the window's thread, and with that thread busy (an accessibility client) one event per table made
// the 287-table term search take 472 s instead of 22 s
func (a *App) progressDue(done, total int, now time.Time) bool {
	a.progressMu.Lock()
	defer a.progressMu.Unlock()
	if done > 1 && (total == 0 || done < total) && now.Sub(a.lastProgress) < 200*time.Millisecond {
		return false
	}
	a.lastProgress = now
	return true
}

// startJob gives a load, an export (export true: leaving the app asks first) or a term search its own cancellable
// context; CancelJob stops it
func (a *App) startJob(export bool) (context.Context, func()) {
	ctx, cancel := context.WithCancel(context.Background())
	a.jobMu.Lock()
	a.jobSeq++
	seq := a.jobSeq
	a.cancel, a.exporting = cancel, export
	a.jobMu.Unlock()
	return ctx, func() {
		a.jobMu.Lock()
		if seq == a.jobSeq {
			a.cancel, a.exporting = nil, false
		}
		a.jobMu.Unlock()
		cancel()
	}
}

// CancelJob cancela a carga, exportacao ou consulta SQL em andamento (botao Cancelar)
func (a *App) CancelJob() {
	a.jobMu.Lock()
	defer a.jobMu.Unlock()
	if a.cancel != nil {
		a.cancel()
	}
	if a.queryCancel != nil {
		a.queryCancel()
	}
}

// cancelReads stops the running SQL tab query, "All tables" search and table list count, if any: another file or
// Close replaces the connection they read, and Close waits for them
func (a *App) cancelReads() {
	a.jobMu.Lock()
	defer a.jobMu.Unlock()
	for _, cancel := range []context.CancelFunc{a.queryCancel, a.searchCancel, a.countCancel} {
		if cancel != nil {
			cancel()
		}
	}
}

// GetTableData retorna linhas de uma tabela com limite configuravel; filters = coluna = valor (clique direito) e
// search = pesquisa da aba Data, as duas no banco sobre a tabela inteira
// !T: Returns slice of maps with column names as keys, limit defaults to 100 rows
func (a *App) GetTableData(tableName string, limit int, filters []backend.Filter, search string, offset int, sortColumn string, sortDesc bool) ([]map[string]interface{}, error) {
	if limit <= 0 {
		limit = 100
	}
	// sortColumn "": the table order; else the whole table sorted by it in the engine (Data header, review 30/11)
	return a.dbManager.QueryTableSorted(tableName, limit, offset, search, &backend.Sort{Column: sortColumn, Desc: sortDesc}, filters...)
}

// GetRowCount retorna total de linhas em tabela (das que casam com os filtros e a pesquisa, se houver)
// !T: Executes COUNT(*) query and returns integer result
func (a *App) GetRowCount(tableName string, filters []backend.Filter, search string) (int, error) {
	return a.dbManager.GetRowCount(tableName, search, filters...)
}

// SearchAllTables: the tables with rows matching search (Data tab, "All tables") and how many, with a progress
// event per table; a new search stops the previous one
func (a *App) SearchAllTables(search string) ([]backend.TableHits, error) {
	ctx, cancel := context.WithCancel(context.Background())
	a.jobMu.Lock()
	if a.searchCancel != nil {
		a.searchCancel()
	}
	a.searchCancel = cancel
	a.jobMu.Unlock()
	defer cancel()
	return a.dbManager.SearchTables(ctx, search, a.progress)
}

// TableCounts: the row count of each table, in table list order, for the table list (asked after the file opens,
// so the list shows at once); another file or Close stops it
func (a *App) TableCounts() ([]int, error) {
	ctx, cancel := context.WithCancel(context.Background())
	a.jobMu.Lock()
	if a.countCancel != nil {
		a.countCancel()
	}
	a.countCancel = cancel
	a.jobMu.Unlock()
	defer cancel()
	return a.dbManager.TableCounts(ctx)
}

// GetTableSchema retorna schema da tabela com tipos de colunas
// !T: Returns slice of ColumnSchema with name and type for each column
func (a *App) GetTableSchema(tableName string) ([]backend.ColumnSchema, error) {
	return a.dbManager.GetTableSchema(tableName)
}

// RunQuery executa SQL livre (aba SQL) e devolve no maximo limit linhas; uma consulta por vez: a nova cancela a
// anterior, e CancelJob ou abrir outro arquivo tambem a cancelam
func (a *App) RunQuery(query string, limit int) (backend.QueryResult, error) {
	if limit <= 0 {
		limit = 100
	}
	ctx, cancel := context.WithCancel(context.Background())
	a.jobMu.Lock()
	if a.queryCancel != nil {
		a.queryCancel()
	}
	a.querySeq++
	seq := a.querySeq
	a.queryCancel = cancel
	a.jobMu.Unlock()
	defer func() {
		a.jobMu.Lock()
		if a.querySeq == seq {
			a.queryCancel = nil
		}
		a.jobMu.Unlock()
		cancel()
	}()
	res, err := a.dbManager.RunQuery(ctx, query, limit)
	if ctx.Err() != nil {
		return backend.QueryResult{}, errors.New(i18n.T("err.queryCancelled"))
	}
	return res, err
}

// export file types: catalog key of the name and the pattern
var exportFilters = map[string][2]string{
	"duckdb": {"filter.duckdbOut", "*.duckdb"},
	"sqlite": {"filter.sqliteOut", "*.sqlite"},
	"xlsx":   {"filter.xlsxOut", "*.xlsx"},
	"csv":    {"filter.csvOut", "*.csv"},
}

// defaultSaveDir: pasta do arquivo aberto; sem arquivo aberto, a ultima pasta usada (se ainda existir)
func defaultSaveDir(openFile, lastDir string) string {
	if openFile != "" {
		if dir := existingDir(filepath.Dir(openFile)); dir != "" {
			return dir
		}
	}
	return existingDir(lastDir)
}

func existingDir(dir string) string {
	if info, err := os.Stat(dir); dir != "" && err == nil && info.IsDir() {
		return dir
	}
	return ""
}

// the native save box (a variable so a test can see the title it gets)
var saveFileDialog = runtime.SaveFileDialog

// saveDialog asks for the target file; "" = cancelled. The chosen folder becomes the last used folder.
func (a *App) saveDialog(title, name, format string) (string, error) {
	filter, ok := exportFilters[format]
	if !ok {
		return "", fmt.Errorf("unknown export format %q", format)
	}
	dir := defaultSaveDir(a.dbPath, a.settings.LastDir)
	path, err := saveFileDialog(a.ctx, runtime.SaveDialogOptions{
		Title:            title,
		DefaultDirectory: dir,
		DefaultFilename:  a.proposedName(dir, name, format),
		Filters:          []runtime.FileFilter{{DisplayName: i18n.T(filter[0]), Pattern: filter[1]}},
	})
	if err != nil || path == "" {
		return "", err
	}
	// the native box asks itself about the name it returns ("Confirm Save As"); a name the app completes with the
	// extension is a file the box never saw, so only that one is asked here (never the same question twice)
	if !strings.EqualFold(filepath.Ext(path), "."+format) {
		path += "." + format
		if !a.replaceOK(i18n.T("exportAsk.title"), path) {
			return "", nil
		}
	}
	a.settings.LastDir = filepath.Dir(path)
	a.saveSettings()
	return path, nil
}

// jobFile names the file (or folder) the running export or File > Save writes, once chosen: the progress window says
// "Exporting to {file}", "Saving to {file}", as Python (dialog standard 1.4.1, GO-A5, decision 10)
func (a *App) jobFile(path string) {
	if a.ctx != nil { // nil in tests: the Wails runtime only works inside the app
		runtime.EventsEmit(a.ctx, "job-file", filepath.Base(path))
	}
}

// runExportAs: an export to one file; title = the save box's (itemTitle), name = the file name it proposes. What it wrote,
// nothing (no path) when the box is cancelled; wide: the answer to the question of saveWide
func (a *App) runExportAs(title, name, format string, export func(ctx context.Context, out string, wide ...string) (backend.Written, error)) (backend.Written, error) {
	out, err := a.saveDialog(title, name, format)
	if err != nil || out == "" {
		return backend.Written{}, err
	}
	return a.exportJob(out, func(ctx context.Context) (backend.Written, error) {
		return a.saveWide(func(wide ...string) (backend.Written, error) { return export(ctx, out, wide...) })
	})
}

// exportJob runs export, which writes to out, as a job with progress and Cancel
func (a *App) exportJob(out string, export func(ctx context.Context) (backend.Written, error)) (backend.Written, error) {
	a.jobFile(out)
	ctx, done := a.startJob(true)
	defer done()
	written, err := export(ctx)
	if err != nil {
		return backend.Written{}, a.writeError(err)
	}
	return written, nil
}

// the native folder box (a variable so a test can see the title it gets)
var folderDialog = runtime.OpenDirectoryDialog

// csvFolder asks for the folder of an export that writes one CSV per table or sheet ("" = cancelled); title = the
// box's (itemTitle), names = the files it will write there. Files already there are replaced only after ONE question
// for all of them.
func (a *App) csvFolder(title string, names []string) (string, error) {
	dir, err := folderDialog(a.ctx, runtime.OpenDialogOptions{
		Title:            title,
		DefaultDirectory: defaultSaveDir(a.dbPath, a.settings.LastDir),
	})
	if err != nil || dir == "" {
		return "", err
	}
	n := 0
	for _, name := range names {
		if _, err := os.Stat(filepath.Join(dir, name)); err == nil {
			n++
		}
	}
	if n > 0 && !askUI(a, i18n.T("exportAsk.title"), i18n.N("dlg.overwriteMany", n, n)) {
		return "", nil
	}
	a.settings.LastDir = dir
	a.saveSettings()
	return dir, nil
}

// runFolderExport: an export of one CSV per item into a folder the user picks (nothing written when it is cancelled)
func (a *App) runFolderExport(title string, names []string, export func(ctx context.Context, dir string) (backend.Written, error)) (backend.Written, error) {
	dir, err := a.csvFolder(title, backend.CSVNames(names))
	if err != nil || dir == "" {
		return backend.Written{}, err
	}
	return a.exportJob(dir, func(ctx context.Context) (backend.Written, error) { return export(ctx, dir) })
}

// dbStem is the name of the open file without its extension: the start of the names the exports propose
func (a *App) dbStem() string {
	return strings.TrimSuffix(a.dbName, filepath.Ext(a.dbName))
}

// termsReportName: the name proposed for the Advanced Search report, "sample - Pesquisa Avançada" (the save dialog adds
// .xlsx, .sqlite or .duckdb; standard 19e)
func termsReportName(stem string) string { return stem + " - " + i18n.T("tab.terms") }

// types of File > Save, in the order of the dialog: catalog key of the name and the pattern
var saveFormats = []string{"sqlite", "duckdb", "xlsx"}

var saveFilters = map[string][2]string{
	"sqlite": {"filter.sqliteOut", "*.sqlite"},
	"duckdb": {"filter.duckdbOut", "*.duckdb"},
	"xlsx":   {"filter.xlsxDb", "*.xlsx"},
}

// proposedName is saveName with the open file and, of an Access file, the SQLite it was converted to
func (a *App) proposedName(dir, stem, format string) string {
	if a.dbPath == "" {
		return stem + "." + format
	}
	return saveName(dir, stem, format, a.dbPath, a.dbManager.Path())
}

// saveName is the name File > Save proposes in dir: the open file's own name with the extension of format; when that
// is the open file itself, "<name> (copy)"
func saveName(dir, stem, format string, open ...string) string {
	name := stem + "." + format
	for _, o := range open {
		if backend.SamePath(filepath.Join(dir, name), o) {
			return i18n.T("dlg.copyName", stem) + "." + format
		}
	}
	return name
}

// SaveDatabase is File > Save (saveAs false: the dialog starts in the folder of the open file) and File > Save as...
// (in the last folder saved or exported to). The native dialog offers SQLite, DuckDB and Excel, starting on the type of
// the open file (Access: SQLite). Returns what it wrote (no path: cancelled). An Access file saved as SQLite or DuckDB
// is remembered (standard item 22), and once saved in any type, leaving it asks nothing (standard item 28).
func (a *App) SaveDatabase(saveAs bool) (backend.Written, error) {
	none := backend.Written{}
	if a.dbPath == "" {
		return none, nil
	}
	format := "sqlite"
	if a.dbManager.Source() == backend.SourceDuckDB {
		format = "duckdb"
	}
	dir := existingDir(filepath.Dir(a.dbPath))
	if last := existingDir(a.settings.LastDir); saveAs && last != "" {
		dir = last
	}
	// the dialog starts on its first type (Wails cannot choose another), so the type of the open file goes first
	var filters []runtime.FileFilter
	for _, f := range append([]string{format}, saveFormats...) {
		if f != format || len(filters) == 0 {
			filters = append(filters, runtime.FileFilter{DisplayName: i18n.T(saveFilters[f][0]), Pattern: saveFilters[f][1]})
		}
	}
	path, err := runtime.SaveFileDialog(a.ctx, runtime.SaveDialogOptions{
		Title:            i18n.T("dlg.save"),
		DefaultDirectory: dir,
		DefaultFilename:  a.proposedName(dir, a.dbStem(), format),
		Filters:          filters,
	})
	if err != nil || path == "" {
		return none, err
	}
	// the dialog puts the extension of the type chosen in it; a name with any other extension gets the starting type
	added := false
	if ext := strings.ToLower(strings.TrimPrefix(filepath.Ext(path), ".")); saveFilters[ext][0] != "" {
		format = ext
	} else {
		path += "." + format
		added = true
	}
	for _, open := range []string{a.dbManager.Path(), a.converted} {
		if open != "" && backend.SamePath(path, open) {
			return none, errors.New(i18n.T("err.exportOverOpen")) // refused before "replace it?" is asked
		}
	}
	// the native box already asked about the name it returned; only a name the app completed is asked here
	if added && !a.replaceOK(i18n.T("menu.save"), path) {
		return none, nil
	}
	a.settings.LastDir = filepath.Dir(path)
	a.saveSettings()
	return a.saveTo(path, format)
}

// saveTo is File > Save to path (format sqlite, duckdb or xlsx) as a job with progress and Cancel; with an Access file
// open, leaving it asks nothing more
func (a *App) saveTo(path, format string) (backend.Written, error) {
	written, err := a.exportJob(path, func(ctx context.Context) (backend.Written, error) {
		return a.saveWide(func(wide ...string) (backend.Written, error) { return a.writeDatabase(ctx, path, format, wide...) })
	})
	if err == nil && a.converted != "" {
		a.convSaved = true
		if format != "xlsx" { // the same unchanged Access file now opens the saved database
			a.rememberConversion(a.convertedFrom, a.convertedFromKey, path)
		}
	}
	return written, err
}

// writeDatabase writes the whole open file to path. The SQLite an Access file was converted to is already that file: it is
// copied; the other cases write table by table
func (a *App) writeDatabase(ctx context.Context, path, format string, wide ...string) (backend.Written, error) {
	if a.converted != "" && format == "sqlite" {
		return a.dbManager.SaveConverted(ctx, path)
	}
	return a.dbManager.ExportDatabase(ctx, format, path, a.progress, wide...)
}

// ExportDatabase is Export > Whole database (format xlsx, sqlite or duckdb): the file of File > Save, but it does not
// count as a save (an Access file is not remembered, and leaving it still asks)
func (a *App) ExportDatabase(format string) (backend.Written, error) {
	return a.runExportAs(itemTitle("export.database"), a.dbStem(), format, func(ctx context.Context, out string, wide ...string) (backend.Written, error) {
		return a.writeDatabase(ctx, out, format, wide...)
	})
}

// writeError: a file that cannot be written (open in another program, which holds it, or a read-only folder) is told
// with the sentence of the catalog, never the system's English text (dialog standard 1.4.1, decision 8); that text
// goes to the Log. Other errors go out as they are.
func (a *App) writeError(err error) error {
	var errno syscall.Errno // Windows: ERROR_SHARING_VIOLATION (32), ERROR_LOCK_VIOLATION (33)
	inUse := goruntime.GOOS == "windows" && errors.As(err, &errno) && (errno == 32 || errno == 33)
	if !inUse && !errors.Is(err, fs.ErrPermission) {
		return err
	}
	a.logText(err.Error())
	return errors.New(i18n.T("err.cannotWrite") + backend.KeptLine(err))
}

// ExportTable exporta a tabela atual (format csv, xlsx, sqlite ou duckdb): inteira, ou com search/filters so as linhas
// encontradas (com a busca ativa a UI pergunta qual das duas), na ordem da grade (sortColumn "": a da tabela)
func (a *App) ExportTable(table, format string, filters []backend.Filter, search, sortColumn string, sortDesc bool) (backend.Written, error) {
	return a.runExportAs(itemTitle("export.table"), table, format, func(ctx context.Context, out string, wide ...string) (backend.Written, error) {
		return a.dbManager.ExportTable(ctx, table, format, out, a.progress, search, filters, &backend.Sort{Column: sortColumn, Desc: sortDesc}, wide...)
	})
}

// ExportQuery exporta o resultado completo do SQL (format csv, xlsx, sqlite ou duckdb); nome proposto query.<ext>
func (a *App) ExportQuery(query, format string) (backend.Written, error) {
	return a.runExportAs(itemTitle("export.sql"), backend.QueryTable, format, func(ctx context.Context, out string, wide ...string) (backend.Written, error) {
		return a.dbManager.ExportQuery(ctx, query, format, out, a.progress, wide...)
	})
}

// MarkedRows: the marked rows of a table (Data tab), in table order; marks = what the UI keeps of each marked row
func (a *App) MarkedRows(table string, marks []map[string]any) ([]map[string]any, error) {
	return a.dbManager.MarkedRows(table, marks)
}

// ExportMarked exporta as linhas marcadas da tabela (format csv, xlsx, sqlite ou duckdb), todas as colunas, na ordem da
// tabela; nome proposto <tabela>_marcadas
func (a *App) ExportMarked(table, format string, marks []map[string]any) (backend.Written, error) {
	return a.runExportAs(itemTitle("export.marked"), table+"_marcadas", format, func(ctx context.Context, out string, wide ...string) (backend.Written, error) {
		return a.dbManager.ExportMarked(ctx, table, marks, format, out, a.progress, wide...)
	})
}

// ExportSchema exporta o esquema da tabela (nome <tabela>_schema) ou, com table "", do banco inteiro (<banco>_schema);
// format csv ou xlsx
func (a *App) ExportSchema(table, format string) (backend.Written, error) {
	name, title := table, itemTitle("export.tableSchema")
	if table == "" {
		name, title = a.dbStem(), itemTitle("export.dbSchema")
	}
	return a.runExportAs(title, name+"_schema", format, func(ctx context.Context, out string, _ ...string) (backend.Written, error) {
		return a.dbManager.ExportSchema(ctx, table, format, out, a.progress)
	})
}

// ExportAllCSV exporta todas as tabelas, <tabela>.csv cada uma, na pasta escolhida
func (a *App) ExportAllCSV() (backend.Written, error) {
	tables, err := a.dbManager.ListTables()
	if err != nil {
		return backend.Written{}, err
	}
	return a.runFolderExport(itemTitle("export.allCsv"), tables, func(ctx context.Context, dir string) (backend.Written, error) {
		return a.dbManager.ExportTablesCSV(ctx, dir, a.progress)
	})
}

// ExportSearch exporta para Excel o resultado da busca em todas as tabelas: uma aba por tabela da lista, com as linhas
// que a busca acha nela (todas as colunas); nome proposto <banco>_busca
func (a *App) ExportSearch(search string, tables []string) (backend.Written, error) {
	return a.runExportAs(itemTitle("export.searchAll"), a.dbStem()+"_busca", "xlsx", func(ctx context.Context, out string, _ ...string) (backend.Written, error) {
		return a.dbManager.ExportSearch(ctx, search, tables, out, a.progress)
	})
}

// SearchTerms is the search of the Terms tab: lines = the pasted text, one term per line; table "" = all tables;
// ignoreBlank / ignoreDash: the preferences of this search (standard 22). A job
// with progress events and Cancel.
func (a *App) SearchTerms(lines []string, contains bool, table string, ignoreBlank, ignoreDash bool) (backend.TermsResult, error) {
	return a.SearchSteps(nil, lines, contains, table, ignoreBlank, ignoreDash)
}

// SearchSteps is SearchTerms among the rows the earlier steps found ("In results")
func (a *App) SearchSteps(before []backend.TermStep, lines []string, contains bool, table string, ignoreBlank, ignoreDash bool) (backend.TermsResult, error) {
	ctx, done := a.startJob(false)
	defer done()
	res, err := a.dbManager.SearchTerms(ctx, lines, contains, table, backend.Ignore{Blank: ignoreBlank, Dash: ignoreDash}, a.progress, before...)
	if ctx.Err() != nil {
		return backend.TermsResult{}, errors.New(i18n.T("err.queryCancelled"))
	}
	return res, err
}

// TermRows: the rows of table the terms found, the term first and then every column, in term order; at most limit
// (0 = all of them, for "Copy the rows found")
func (a *App) TermRows(table string, terms []string, contains bool, limit int) (backend.QueryResult, error) {
	return a.StepRows(nil, table, terms, contains, limit, nil)
}

// StepRows is TermRows of a SearchSteps with the same earlier steps; marks: only these rows (as MarkedRows) of them. All the
// rows (limit 0) can take long: CancelJob stops them, as the search that reads again the marked ones
func (a *App) StepRows(before []backend.TermStep, table string, terms []string, contains bool, limit int, marks []map[string]any) (backend.QueryResult, error) {
	ctx := context.Background()
	if limit == 0 {
		job, done := a.startJob(false)
		defer done()
		ctx = job
	}
	res, err := a.dbManager.TermRows(ctx, table, terms, contains, limit, marks, before...)
	if ctx.Err() != nil {
		return backend.QueryResult{}, errors.New(i18n.T("err.queryCancelled"))
	}
	return res, err
}

// ExportTerms exporta o relatorio da Pesquisa Avancada: xlsx, sqlite ou duckdb num arquivo "<banco> - Pesquisa
// Avançada" (nome da aba no idioma da tela, padrao 19e); csv numa pasta, um arquivo por tabela; so as linhas de res.Marks,
// quando ha
func (a *App) ExportTerms(res backend.TermsResult, contains bool, format string) (backend.Written, error) {
	if format == "csv" {
		return a.runFolderExport(itemTitle("export.terms"), backend.TermsSheets(res), func(ctx context.Context, dir string) (backend.Written, error) {
			return a.dbManager.ExportTerms(ctx, res, contains, format, dir, a.progress)
		})
	}
	// the save box titled "Advanced Search report", as Python (not "Export to XLSX")
	return a.runExportAs(itemTitle("export.terms"), termsReportName(a.dbStem()), format, func(ctx context.Context, out string, wide ...string) (backend.Written, error) {
		return a.dbManager.ExportTerms(ctx, res, contains, format, out, a.progress, wide...)
	})
}
