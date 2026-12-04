//go:build !windows

// Linux: a pasta Downloads, onde Arquivo > Abrir comeca sem pasta escolhida nas Preferencias

package main

import (
	"os"
	"path/filepath"
)

// shortcut: ~/Downloads without reading the XDG user-dirs file; the preference covers a moved folder
func downloadsDir() string {
	home, _ := os.UserHomeDir()
	return filepath.Join(home, "Downloads")
}
