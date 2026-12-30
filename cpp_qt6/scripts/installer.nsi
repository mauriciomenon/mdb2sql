; Per-user NSIS installer for mdb2sql (C++ + Qt 6).
; Installs under %LOCALAPPDATA%\Programs\<APP_NAME> without admin privileges.
; Invoked by scripts\package_w11.ps1:
;   makensis /DAPP_NAME=<name> /DAPP_SLUG=<slug> /DAPP_VERSION=<ver> /DAPP_DIR=<dir> /DOUT_FILE=<out> installer.nsi
Unicode true
!define APP_EXE "mdb2sql-cpp-qt6.exe"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_SLUG}"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "${OUT_FILE}"
VIProductVersion "${APP_VERSION}.0"
VIFileVersion "${APP_VERSION}.0"
VIAddVersionKey "ProductName" "${APP_NAME}"
VIAddVersionKey "ProductVersion" "${APP_VERSION}"
VIAddVersionKey "FileVersion" "${APP_VERSION}"
VIAddVersionKey "FileDescription" "${APP_NAME} installer"
VIAddVersionKey "CompanyName" "Mauricio Menon"
VIAddVersionKey "LegalCopyright" "GPL-2.0-or-later"
Icon "${__FILEDIR__}\..\resources\mdb2sql.ico"
UninstallIcon "${__FILEDIR__}\..\resources\mdb2sql.ico"
InstallDir "$LOCALAPPDATA\Programs\${APP_NAME}"
RequestExecutionLevel user
SetCompressor /SOLID lzma
Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

; An open exe cannot be written: installing over it left old and new files mixed under the new version.
!macro REQUIRE_CLOSED ID ACTION
  IfFileExists "$INSTDIR\${APP_EXE}" 0 closed_${ID}
  ClearErrors
  FileOpen $0 "$INSTDIR\${APP_EXE}" a
  IfErrors 0 free_${ID}
  MessageBox MB_ICONSTOP "Feche o ${APP_NAME} antes de ${ACTION}." /SD IDOK
  Abort
free_${ID}:
  FileClose $0
closed_${ID}:
!macroend

Section
  SetShellVarContext current
  !insertmacro REQUIRE_CLOSED install "instalar"
  SetOutPath "$INSTDIR"
  File /r "${APP_DIR}\*.*"
  CreateShortCut "$SMPROGRAMS\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  WriteUninstaller "$INSTDIR\uninstall.exe"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "Mauricio Menon"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${APP_EXE}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  !insertmacro REQUIRE_CLOSED uninstall "desinstalar"
  Delete "$SMPROGRAMS\${APP_NAME}.lnk"
  !ifdef UNINSTALL_LIST
    !include "${UNINSTALL_LIST}"
  !else
    !error "UNINSTALL_LIST must be provided by scripts\package_w11.ps1 so uninstall removes only shipped files."
  !endif
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
SectionEnd
