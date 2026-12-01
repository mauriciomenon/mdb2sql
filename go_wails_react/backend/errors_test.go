package backend

import (
	"database/sql"
	"path/filepath"
	"strings"
	"testing"

	"mdb2sql/i18n"
)

// dialog standard 1.4.1 (GO-D4, R13): no English words made by the app reach the screen. "no database connected",
// "failed to open database", "failed to get table info"... wrapped the engine's text: now the app's words come from
// the catalog, in the language of the screen, and the engine's text is shown as it came
func TestErrorTextsFromTheCatalog(t *testing.T) {
	defer i18n.SetLang("en")
	i18n.SetLang("pt-BR")
	m := NewDBManager()
	if _, err := m.ListTables(); err == nil || err.Error() != "Nenhum banco de dados aberto" {
		t.Errorf("nothing open: %v", err)
	}
	if _, err := m.RunQuery(t.Context(), "SELECT 1", 1); err == nil || err.Error() != "Nenhum banco de dados aberto" {
		t.Errorf("nothing open, SQL tab: %v", err)
	}
	// a view whose table is gone: its schema and its rows fail in the engine
	path := filepath.Join(t.TempDir(), "v.duckdb")
	db, err := sql.Open("duckdb", path)
	if err != nil {
		t.Fatal(err)
	}
	_, err = db.Exec("CREATE TABLE x (a INTEGER); CREATE TABLE ok (b INTEGER); CREATE VIEW v AS SELECT * FROM x; DROP TABLE x")
	db.Close()
	if err != nil {
		t.Fatal(err)
	}
	if err := m.Connect(path); err != nil {
		t.Fatal(err)
	}
	defer m.Close()
	for what, err := range map[string]error{
		"schema": func() error { _, err := m.GetTableSchema("v"); return err }(),
		"rows":   func() error { _, err := m.QueryTableSorted("v", 10, 0, "", nil); return err }(),
		"count":  func() error { _, err := m.GetRowCount("v", ""); return err }(),
	} {
		if err == nil || strings.Contains(err.Error(), "failed to") || !strings.Contains(err.Error(), "x") {
			t.Errorf("%s: %v", what, err)
		}
	}
	if _, err := m.GetTableSchema("nao_existe"); err == nil || err.Error() != "Tabela não encontrada: nao_existe" {
		t.Errorf("unknown table: %v", err)
	}
}
