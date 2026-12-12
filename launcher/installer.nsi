!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "StrFunc.nsh"
${StrStr}

!searchparse /file ./AppDef.h '#define APP_VERSIONSTR _T("' APP_VERSION '")'

; The name of the installer
Name "Seventh Umbral Launcher v${APP_VERSION}"

; Both are set by tools/build-release.sh
!ifndef STAGE_DIR
  !error "STAGE_DIR (the directory holding the files to install) is not defined."
!endif
!ifndef OUT_DIR
  !error "OUT_DIR (where the installer is written) is not defined."
!endif

; Windows XP and later
Unicode true

; The hosted server's API address: the first https ApiUrl in the shipped list
!searchparse /file "${STAGE_DIR}/servers.xml" `ApiUrl="https://` HOSTED_API `"`

; The file to write
OutFile "${OUT_DIR}/sumlauncher-${APP_VERSION}.exe"

; The default installation directory
InstallDir "$PROGRAMFILES\Seventh Umbral Launcher"

; Registry key to check for directory (so if you install again, it will 
; overwrite the old one automatically)
InstallDirRegKey HKLM "Software\NSIS_SeventhUmbralLauncher" "Install_Dir"

; Request application privileges for Windows Vista
RequestExecutionLevel admin

;--------------------------------
;Interface Settings

  !define MUI_ABORTWARNING

;--------------------------------
;Pages

;!insertmacro MUI_PAGE_LICENSE "${NSISDIR}\Docs\Modern UI\License.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
  
;--------------------------------
;Languages
 
!insertmacro MUI_LANGUAGE "English"
;--------------------------------

; Pages

;Page components
;Page directory
;Page instfiles

;UninstPage uninstConfirm
;UninstPage instfiles

;--------------------------------

!define REG_UNINSTALL "Software\Microsoft\Windows\CurrentVersion\Uninstall\SeventhUmbralLauncher"

; A server list naming the hosted Bahamut server is kept, edits included.
; Any other list is backed up and replaced, so upgraders receive the Bahamut entries.
Function InstallServerList

  IfFileExists "$INSTDIR\servers.xml" 0 install

  FileOpen $0 "$INSTDIR\servers.xml" r
  ${Do}
    ClearErrors
    FileRead $0 $1
    ${If} ${Errors}
      ${ExitDo}
    ${EndIf}
    ${StrStr} $2 $1 "https://${HOSTED_API}"
    ${If} $2 != ""
      FileClose $0
      DetailPrint "Keeping the existing servers.xml."
      Return
    ${EndIf}
  ${Loop}
  FileClose $0

  StrCpy $3 "$INSTDIR\servers.xml.bak"
  StrCpy $4 1
  ${While} ${FileExists} "$3"
    IntOp $4 $4 + 1
    StrCpy $3 "$INSTDIR\servers.xml.bak$4"
  ${EndWhile}
  ClearErrors
  Rename "$INSTDIR\servers.xml" "$3"
  ${If} ${Errors}
    DetailPrint "Could not back up servers.xml, so it was left unchanged."
    MessageBox MB_OK|MB_ICONEXCLAMATION "servers.xml could not be backed up and was not updated." /SD IDOK
    Return
  ${EndIf}
  DetailPrint "The previous server list was saved as $3"
  MessageBox MB_OK|MB_ICONINFORMATION "Your previous server list was saved as:$\r$\n$3$\r$\n$\r$\nCopy any servers you added back into servers.xml." /SD IDOK

install:
  File "${STAGE_DIR}/servers.xml"

FunctionEnd

; The stuff to install
Section "Seventh Umbral Launcher (required)"

  SectionIn RO
  
  ; Set output path to the installation directory.
  SetOutPath $INSTDIR
  
  ; Put file there
  File "${STAGE_DIR}/Launcher.exe"
  File "${STAGE_DIR}/changelog.html"
  File "${STAGE_DIR}/License.txt"
  File /r "${STAGE_DIR}/licenses"
  Call InstallServerList

  ; Installed by launchers before 1.04
  Delete "$INSTDIR\TDEmu.dll"
  
  ; Write the installation path into the registry
  WriteRegStr HKLM SOFTWARE\NSIS_SeventhUmbralLauncher "Install_Dir" "$INSTDIR"
  
  ; Write the uninstall keys for Windows
  WriteRegStr HKLM "${REG_UNINSTALL}" "DisplayName" "Seventh Umbral Launcher"
  WriteRegStr HKLM "${REG_UNINSTALL}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKLM "${REG_UNINSTALL}" "NoModify" 1
  WriteRegDWORD HKLM "${REG_UNINSTALL}" "NoRepair" 1
  WriteRegStr HKLM "${REG_UNINSTALL}" "DisplayIcon" '"$INSTDIR\Launcher.exe"'
  WriteRegStr HKLM "${REG_UNINSTALL}" "DisplayVersion" "${APP_VERSION}"
  WriteUninstaller "uninstall.exe"
  
SectionEnd

; Optional section (can be disabled by the user)
Section "Start Menu Shortcuts"

  ; Set output path to the installation directory (this path is used when creating shortcuts).
  SetOutPath $INSTDIR

  CreateDirectory "$SMPROGRAMS\Seventh Umbral Launcher"
  CreateShortCut "$SMPROGRAMS\Seventh Umbral Launcher\Uninstall.lnk" "$INSTDIR\uninstall.exe" "" "$INSTDIR\uninstall.exe" 0
  CreateShortCut "$SMPROGRAMS\Seventh Umbral Launcher\Seventh Umbral Launcher.lnk" "$INSTDIR\Launcher.exe" "" "$INSTDIR\Launcher.exe" 0
  CreateShortCut "$SMPROGRAMS\Seventh Umbral Launcher\changelog.html.lnk" "$INSTDIR\changelog.html" "" "$INSTDIR\changelog.html" 0
  
SectionEnd

;--------------------------------

; Uninstaller

Section "Uninstall"
  
  ; Remove registry keys
  DeleteRegKey HKLM "${REG_UNINSTALL}"
  DeleteRegKey HKLM SOFTWARE\NSIS_SeventhUmbralLauncher

  ; Remove files and uninstaller. Server list backups and cacert.pem are the user's.
  Delete $INSTDIR\Launcher.exe
  Delete $INSTDIR\servers.xml
  Delete $INSTDIR\changelog.html
  Delete $INSTDIR\License.txt
  Delete "$INSTDIR\licenses\*.txt"
  RMDir "$INSTDIR\licenses"
  Delete $INSTDIR\uninstall.exe

  ; Remove shortcuts, if any
  Delete "$SMPROGRAMS\Seventh Umbral Launcher\*.*"

  ; Remove directories used
  RMDir "$SMPROGRAMS\Seventh Umbral Launcher"
  RMDir "$INSTDIR"

SectionEnd
