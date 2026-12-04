//go:build !windows

// Linux: a pasta Downloads, onde Arquivo > Abrir comeca sem pasta escolhida nas Preferencias

package main

import (
	"os"
	"path/filepath"
)

// downloadsDir: XDG_DOWNLOAD_DIR of $XDG_CONFIG_HOME/user-dirs.dirs (default ~/.config); without it ~/Downloads
func downloadsDir() string {
	home, _ := os.UserHomeDir()
	config := os.Getenv("XDG_CONFIG_HOME")
	if config == "" {
		config = filepath.Join(home, ".config")
	}
	text, _ := os.ReadFile(filepath.Join(config, "user-dirs.dirs"))
	return xdgDownloadDir(string(text), home)
}
