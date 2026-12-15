Unicode true
Target amd64-unicode
!include "MUI2.nsh"
!define REGKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\4 Audio Ringo"
!define VSTROOT "$COMMONFILES64\VST3"
!define BUNDLE "${VSTROOT}\Ringo.vst3"
!define BIN "${BUNDLE}\Contents\x86_64-win"
!define APP "$PROGRAMFILES64\4 Audio\Ringo"
Name "4 Audio Ringo ${VERSION}"
OutFile "${OUTPUT}"
RequestExecutionLevel admin
InstallDir "${APP}"
SetCompressor /SOLID lzma
ShowInstDetails show
VIProductVersion "${VERSION_DOTTED}"
VIAddVersionKey "ProductName" "Ringo"
VIAddVersionKey "CompanyName" "4 Audio"
VIAddVersionKey "FileDescription" "Ringo VST3 for Windows x64"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Copyright 4 Audio"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "Install Ringo for all users in the standard VST3 folder. Close your DAW before continuing.$\r$\n$\r$\nThis beta is for Windows x64."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Ringo VST3"
  SetRegView 64
  ClearErrors
  SetOutPath "${APP}"
  File "${PAYLOAD}\licenses\NotoCJK.txt"
  File "${PAYLOAD}\licenses\Steinberg.txt"
  File "${PAYLOAD}\licenses\OFL-Archivo.txt"
  File "${PAYLOAD}\licenses\OFL-ArchivoBlack.txt"
  File "${PAYLOAD}\licenses\OFL-ArchivoNarrow.txt"
  File "${PAYLOAD}\licenses\OFL-IBMPlexMono.txt"
  WriteUninstaller "${APP}\Uninstall.exe"
  IfErrors failed
  SetOutPath "${BIN}"
  IfErrors failed
  IfFileExists "${BIN}\Ringo.vst3" 0 stage
  ; Refuse a loaded or otherwise locked DLL before swapping files.
  ClearErrors
  FileOpen $0 "${BIN}\Ringo.vst3" a
  IfErrors failed
  FileClose $0
  stage:
  InitPluginsDir
  SetOutPath "$PLUGINSDIR"
  File "/oname=Ringo.vst3" "${PAYLOAD}\Ringo.vst3\Contents\x86_64-win\Ringo.vst3"
  IfErrors failed
  ; Copy to the destination volume before touching a working installation.
  ClearErrors
  CopyFiles /SILENT /FILESONLY "$PLUGINSDIR\Ringo.vst3" "${BIN}\Ringo.new"
  IfErrors failed
  IfFileExists "${BIN}\Ringo.old" failed
  IfFileExists "${BIN}\Ringo.vst3" 0 place
  Rename "${BIN}\Ringo.vst3" "${BIN}\Ringo.old"
  IfErrors failed
  place:
  Rename "${BIN}\Ringo.new" "${BIN}\Ringo.vst3"
  IfErrors rollback
  WriteRegStr HKLM "${REGKEY}" "DisplayName" "4 Audio Ringo"
  WriteRegStr HKLM "${REGKEY}" "Publisher" "4 Audio"
  WriteRegStr HKLM "${REGKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${REGKEY}" "InstallLocation" "${APP}"
  WriteRegStr HKLM "${REGKEY}" "UninstallString" '"${APP}\Uninstall.exe"'
  WriteRegDWORD HKLM "${REGKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${REGKEY}" "NoRepair" 1
  IfErrors regfailed
  Delete "${BIN}\Ringo.old"
  Goto done
  regfailed:
  Delete "${BIN}\Ringo.vst3"
  rollback:
  Rename "${BIN}\Ringo.old" "${BIN}\Ringo.vst3"
  failed:
  Delete "${BIN}\Ringo.new"
  MessageBox MB_ICONSTOP|MB_OK "Could not install Ringo. Close your DAW and check the VST3 folder permissions." /SD IDOK
  SetErrorLevel 2
  Abort
  done:
SectionEnd

Section "Uninstall"
  SetRegView 64
  ClearErrors
  Delete "${BIN}\Ringo.vst3"
  IfFileExists "${BIN}\Ringo.vst3" 0 remove
  MessageBox MB_ICONSTOP|MB_OK "Close your DAW before removing Ringo." /SD IDOK
  SetErrorLevel 2
  Abort
  remove:
  RMDir "${BIN}"
  RMDir "${BUNDLE}\Contents"
  RMDir "${BUNDLE}"
  Delete "${APP}\NotoCJK.txt"
  Delete "${APP}\Steinberg.txt"
  Delete "${APP}\OFL-Archivo.txt"
  Delete "${APP}\OFL-ArchivoBlack.txt"
  Delete "${APP}\OFL-ArchivoNarrow.txt"
  Delete "${APP}\OFL-IBMPlexMono.txt"
  Delete "${APP}\Uninstall.exe"
  DeleteRegKey HKLM "${REGKEY}"
  RMDir "${APP}"
SectionEnd
