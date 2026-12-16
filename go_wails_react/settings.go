package main

import (
	"encoding/json"
	"fmt"
	"os"
	"path/filepath"
	"strings"

	"mdb2sql/i18n"

	"github.com/wailsapp/wails/v2/pkg/runtime"
)

// Settings sao gravadas em %APPDATA%\mdb2sql\go-wails-react.json (tema, idioma e ultima pasta usada)
// !T: In Go, not in WebView localStorage: the WebView store depends on the exe name (single exe vs installed)
type Settings struct {
	Theme    string `json:"theme"`    // system, light or dark
	Language string `json:"language"` // pt-BR (default), en or es
	LastDir  string `json:"lastDir"`
	// the folder File > Open starts in, of Settings > Preferences; "" = Downloads
	DefaultDir string `json:"defaultDir"`
	ShowNull   bool   `json:"showNull"` // a NULL cell shows "NULL"; off (default) it stays empty
	// Data tab search when the app starts: "all" (all tables, default, standard 18a) or "table" (the open table). A new
	// key: older versions wrote "searchScope": "table" for everyone, chosen or not, so that one is no longer read
	SearchScope string `json:"dataScope"`
	// Rows of the Data tab, the SQL result and the Advanced Search grid when the app starts (Preferences > General,
	// 1.5.4): "50", "100" (default, also for an older file without it), "500", "1000" or "fit" (Fit to window)
	Rows string `json:"rows"`
	// Terms tab comparison when the app starts: "whole" (the whole cell equals the term, default) or "contains"
	TermMatch string `json:"termMatch"`
	// Advanced Search defaults of Settings > Preferences... (standard 22): where to search ("all" by default) and the
	// lines kept as terms (stored as "keep" so that false, the zero value of an older file, is the default: ignored)
	TermScope     string `json:"termScope"`
	TermKeepBlank bool   `json:"termKeepBlank"`
	TermKeepDash  bool   `json:"termKeepDash"`
	// SQLite or DuckDB saved from each Access file (lowercase path), so the same unchanged file opens it without converting
	Converted map[string]SavedConversion `json:"converted,omitempty"`
	// folders created beside Access files to hold their converted SQLite (no temporary folder could): the startup
	// looks there for what a crash left
	TempDirs []string `json:"tempDirs,omitempty"`
}

// SavedConversion: the Access file's version when converted (fileKey: path, size, date), the file saved from it and
// that file's own version when saved; a change in either converts again
type SavedConversion struct {
	Key     string `json:"key"`
	Dest    string `json:"dest"`
	DestKey string `json:"destKey"`
}

var searchScopes = map[string]bool{"table": true, "all": true}

var rowChoices = map[string]bool{"50": true, "100": true, "500": true, "1000": true, "fit": true}

// SetDefaultRows: Preferences > General > Default rows (read at startup in GetBootstrap, as the other settings)
func (a *App) SetDefaultRows(rows string) error {
	if !rowChoices[rows] {
		return fmt.Errorf("unknown rows %q", rows)
	}
	a.settings.Rows = rows
	return a.saveSettings()
}

// SetSearchScope: Settings > Default search scope (read at startup in GetBootstrap, as the other settings)
func (a *App) SetSearchScope(scope string) error {
	if !searchScopes[scope] {
		return fmt.Errorf("unknown search scope %q", scope)
	}
	a.settings.SearchScope = scope
	return a.saveSettings()
}

var termMatches = map[string]bool{"whole": true, "contains": true}

// SetTermMatch: Settings > Term matching

func (a *App) SetTermMatch(match string) error {
	if !termMatches[match] {
		return fmt.Errorf("unknown term matching %q", match)
	}
	a.settings.TermMatch = match
	return a.saveSettings()
}

// TermPrefs are the Advanced Search preferences: the defaults saved in Settings > Preferences... and the ones of one
// search (the Preferences... button of the tab, kept only in the window)
type TermPrefs struct {
	Match       string `json:"match"`
	Scope       string `json:"scope"`
	IgnoreBlank bool   `json:"ignoreBlank"`
	IgnoreDash  bool   `json:"ignoreDash"`
}

// termPrefs / SetTermPrefs: Settings > Preferences... > Advanced Search (the matching is the same setting as
// Settings > Term matching)
func (a *App) termPrefs() TermPrefs {
	s := a.settings
	return TermPrefs{Match: s.TermMatch, Scope: s.TermScope, IgnoreBlank: !s.TermKeepBlank, IgnoreDash: !s.TermKeepDash}
}

func (a *App) SetTermPrefs(p TermPrefs) error {
	if !termMatches[p.Match] || !searchScopes[p.Scope] {
		return fmt.Errorf("unknown term preferences %+v", p)
	}
	a.settings.TermMatch, a.settings.TermScope = p.Match, p.Scope
	a.settings.TermKeepBlank, a.settings.TermKeepDash = !p.IgnoreBlank, !p.IgnoreDash
	return a.saveSettings()
}

// SetShowNull: Settings > Show NULL
func (a *App) SetShowNull(show bool) error {
	a.settings.ShowNull = show
	return a.saveSettings()
}

// OpenDir: the folder File > Open starts in; a chosen folder that is gone is skipped, not forgotten
func (a *App) OpenDir() string {
	for _, dir := range []string{a.settings.DefaultDir, downloadsDir()} {
		if existingDir(dir) != "" {
			return dir
		}
	}
	home, _ := os.UserHomeDir()
	return home
}

// xdgDownloadDir: on Linux, the Downloads folder of the text of user-dirs.dirs: XDG_DOWNLOAD_DIR="..." with a leading
// $HOME expanded; no such line or an empty value: ~/Downloads
func xdgDownloadDir(text, home string) string {
	dir := ""
	for _, line := range strings.Split(text, "\n") {
		if value, ok := strings.CutPrefix(strings.TrimSpace(line), "XDG_DOWNLOAD_DIR="); ok {
			dir = strings.Trim(value, `"`)
		}
	}
	if rest, ok := strings.CutPrefix(dir, "$HOME"); ok {
		dir = filepath.Join(home, rest)
	}
	if dir == "" {
		return filepath.Join(home, "Downloads")
	}
	return dir
}

// SetDefaultDir: Settings > Preferences, the folder of File > Open ("" = Downloads); answers the folder in use
func (a *App) SetDefaultDir(dir string) (string, error) {
	a.settings.DefaultDir = strings.TrimSpace(dir)
	return a.OpenDir(), a.saveSettings()
}

// ChooseFolder: the folder box of Settings > Preferences, starting at the folder of the field
func (a *App) ChooseFolder(start string) (string, error) {
	return folderDialog(a.ctx, runtime.OpenDialogOptions{Title: i18n.T("prefs.defaultDir"), DefaultDirectory: existingDir(start)})
}

var themes = map[string]bool{"system": true, "light": true, "dark": true}

func settingsPath() string {
	dir, err := os.UserConfigDir()
	if err != nil {
		return ""
	}
	return filepath.Join(dir, "mdb2sql", "go-wails-react.json")
}

// portugues por padrao (dono 07/12); os testes trocam para ingles (TestMain)
var defaultLang = "pt-BR"

func loadSettings() Settings {
	s := Settings{Theme: "system", Language: defaultLang}
	if data, err := os.ReadFile(settingsPath()); err == nil {
		_ = json.Unmarshal(data, &s) // a broken file just falls back to the defaults
	}
	if !themes[s.Theme] {
		s.Theme = "system"
	}
	if !rowChoices[s.Rows] {
		s.Rows = "100"
	}
	if !searchScopes[s.SearchScope] {
		s.SearchScope = "all"
	}
	if !termMatches[s.TermMatch] {
		s.TermMatch = "whole"
	}
	if !searchScopes[s.TermScope] {
		s.TermScope = "all"
	}
	if !i18n.Valid(s.Language) {
		s.Language = defaultLang
	}
	i18n.SetLang(s.Language)
	return s
}

func (a *App) saveSettings() error {
	path := settingsPath()
	if path == "" {
		return fmt.Errorf("no user config folder")
	}
	data, _ := json.MarshalIndent(a.settings, "", "  ")
	if err := os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return err
	}
	return os.WriteFile(path, data, 0o644)
}

// SetTheme grava o tema escolhido em Settings > Theme
func (a *App) SetTheme(theme string) error {
	if !themes[theme] {
		return fmt.Errorf("unknown theme %q", theme)
	}
	a.settings.Theme = theme
	return a.saveSettings()
}

// SetLanguage grava o idioma (Settings > Language) e passa a usa-lo nas mensagens e dialogos do Go
func (a *App) SetLanguage(lang string) error {
	if !i18n.Valid(lang) {
		return fmt.Errorf("unknown language %q", lang)
	}
	a.settings.Language = lang
	i18n.SetLang(lang)
	return a.saveSettings()
}
