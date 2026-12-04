//go:build windows

// Pasta Downloads do Windows, onde Arquivo > Abrir comeca sem pasta escolhida nas Preferencias
// !T: The known folder, not ~/Downloads: the user may have moved it

package main

import "golang.org/x/sys/windows"

func downloadsDir() string {
	dir, _ := windows.KnownFolderPath(windows.FOLDERID_Downloads, windows.KF_FLAG_DEFAULT)
	return dir
}
