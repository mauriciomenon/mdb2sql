package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"mdb2sql/i18n"
)

// dialog standard 1.4.1 (decision 6, GO-A13, GO-D4): a folder is "File not found", as Python; a file that is no
// database says "Could not open the file: " and the engine's text, with no English words of the app in between
// ("failed to open database"), in the language of the screen
func TestOpenErrorsInTheCatalog(t *testing.T) {
	defer i18n.SetLang("en")
	app := NewApp()
	t.Cleanup(func() { _ = app.dbManager.Close() })
	dir := t.TempDir()
	if _, err := app.LoadDatabase(dir); err == nil || err.Error() != "File not found: "+dir {
		t.Errorf("folder: %v", err)
	}
	bad := filepath.Join(dir, "bad.duckdb")
	if err := os.WriteFile(bad, []byte("not a database, only text"), 0o644); err != nil {
		t.Fatal(err)
	}
	for lang, prefix := range map[string]string{"en": "Could not open the file: ", "pt-BR": "Não foi possível abrir o arquivo: "} {
		i18n.SetLang(lang)
		_, err := app.LoadDatabase(bad)
		if err == nil || !strings.HasPrefix(err.Error(), prefix) || strings.Contains(err.Error(), "failed to") {
			t.Errorf("%s: %v", lang, err)
		}
	}
}
