package main

// Abrir um arquivo em dois passos (1.5.1): LoadDatabase prepara o novo ao lado do aberto, que segue respondendo;
// SwitchDatabase troca. Abertura que falha ou e cancelada nao mexe no banco aberto

import (
	"errors"
	"fmt"
	"mdb2sql/backend"
	"mdb2sql/i18n"
	"os"
	"path/filepath"
	"time"
)

// LoadDatabase abre o arquivo (Access e importado, com progresso) e retorna lista de tabelas
// !T: Wails automatically exposes this to frontend via IPC
func (a *App) LoadDatabase(dbPath string) ([]string, error) {
	typed := dbPath // what the UI sent (path bar, file dialog, dropped file, startupPath: absolute but the bar)
	// Se path vazio, tenta env var ou usa default
	if dbPath == "" {
		if envPath := os.Getenv("MDB2SQL_DB_PATH"); envPath != "" {
			dbPath = envPath
		} else {
			dbPath = filepath.Join("data", "sample.duckdb")
			// !T: the macOS .app bundle keeps data/ in Contents/Resources/
			if exePath, err := os.Executable(); err == nil {
				bundled := filepath.Join(filepath.Dir(filepath.Dir(exePath)), "Resources", "data", "sample.duckdb")
				if _, err := os.Stat(bundled); err == nil {
					dbPath = bundled
				}
			}
		}
	}

	// Valida caminho do banco
	// !T: Prevent path traversal and validate file extension
	validatedPath, err := a.validateDatabasePath(dbPath)
	if typed != "" && !filepath.IsAbs(typed) {
		// a relative path typed in the path bar would resolve against the folder of the exe (standard 14)
		validatedPath, err = "", errors.New(i18n.T("err.notFound", typed))
	}
	// the file open until now stays open and on the screen: a wrong path, a failed or a cancelled opening change
	// nothing. It is only left when the new one is ready and the UI asks for the switch (SwitchDatabase)
	a.dropPending()
	if err != nil {
		return nil, err
	}
	ctx, done := a.startJob(false)
	defer done()
	start := time.Now()
	// the same Access file (path, size, date) saved as SQLite, in this run or an earlier one: open that file, no new
	// conversion
	openPath := validatedPath
	saved := a.savedConversion(validatedPath)
	if saved != "" {
		openPath = saved
	}
	p, err := backend.Prepare(ctx, openPath, a.progress)
	if err == nil && ctx.Err() != nil { // Cancel arrived when the file was already open: nothing opens either
		p.Discard()
		err = ctx.Err()
	}
	if err != nil {
		if ctx.Err() != nil {
			return nil, errors.New(i18n.T("err.loadCancelled"))
		}
		return nil, fmt.Errorf("%s: %w", i18n.T("err.openFailed"), err)
	}
	a.pendingMu.Lock()
	if ctx.Err() != nil { // a Cancel or the exit between the check above and the lock found no file here to close
		a.pendingMu.Unlock()
		p.Discard()
		return nil, errors.New(i18n.T("err.loadCancelled"))
	}
	old := a.pending
	a.pending, a.pendingPath, a.pendingSaved, a.pendingStart = p, validatedPath, saved, start
	a.pendingMu.Unlock()
	if old != nil { // another opening prepared a file meanwhile: only the last one stays
		old.Discard()
	}
	return p.Tables, nil
}

// SwitchDatabase leaves the file open until now (its queries and searches stop, and the unsaved SQLite of an Access
// file is deleted, nobody asked) and makes the file LoadDatabase prepared the open one. The UI calls it right after
// dropping what it showed of the old file: the "cancelled" answers of the reads stopped here are not shown as errors
func (a *App) SwitchDatabase() {
	a.pendingMu.Lock()
	p, path, saved, start := a.pending, a.pendingPath, a.pendingSaved, a.pendingStart
	a.pending = nil
	a.pendingMu.Unlock()
	if p == nil {
		return
	}
	a.cancelReads()
	a.dbManager.Switch(p)
	a.dropConverted()
	if saved != "" { // the format the saved file was read as: SQLite or DuckDB (standard 13)
		a.log("log.reused", filepath.Base(path), a.dbManager.Source(), saved)
	}
	a.dbName = filepath.Base(path)
	a.dbPath = path
	if conv := a.dbManager.Converted(); conv != "" {
		a.converted, a.convertedFrom, a.convertedFromKey = conv, path, accessKey(path)
		a.log("log.converted", a.dbName, a.dbManager.Source(), time.Since(start).Round(100*time.Millisecond), conv)
	}
	a.updateTitle()
}

// DropPending: the UI cancelled the opening when Go had already prepared the file (Cancel in its first instants)
func (a *App) DropPending() {
	a.dropPending()
}

// dropPending closes a file LoadDatabase prepared that was never switched to (another opening, the app is leaving)
func (a *App) dropPending() {
	a.pendingMu.Lock()
	p := a.pending
	a.pending = nil
	a.pendingMu.Unlock()
	if p != nil {
		p.Discard()
	}
}
