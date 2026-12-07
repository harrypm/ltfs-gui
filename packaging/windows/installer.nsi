; LTFS Manager installer (NSIS 3). Built by build-windows.sh:
;   makensis -DVERSION=x.y.z -DSTAGE=<staged folder> -DOUTFILE=<setup.exe> installer.nsi

Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"

!ifndef VERSION
  !error "VERSION not defined"
!endif
!ifndef STAGE
  !error "STAGE not defined"
!endif

!define APPNAME "LTFS Manager"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ltfs-gui"

Name "${APPNAME} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\${APPNAME}"
InstallDirRegKey HKLM "Software\ltfs-gui" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!define MUI_ICON "${STAGE}\..\..\gui\resources\ltfs-gui.ico"
!define MUI_UNICON "${STAGE}\..\..\gui\resources\ltfs-gui.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\ltfs-gui.exe"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE}\LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
; The install folder always ends in "\LTFS Manager", so the folder removal
; in Install/Uninstall can never hit a shared folder such as Program Files.
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE EnsureAppFolder
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Function EnsureAppFolder
  ${GetFileName} "$INSTDIR" $0
  StrCmp $0 "${APPNAME}" done
  StrCpy $INSTDIR "$INSTDIR\${APPNAME}"
  done:
FunctionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APPNAME} needs 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Section "LTFS Manager" SecApp
  SectionIn RO
  ; replace the app folder so files from an older version do not linger
  ; (INSTDIR always ends in "\LTFS Manager", see EnsureAppFolder)
  ${GetFileName} "$INSTDIR" $0
  StrCmp $0 "${APPNAME}" 0 +2
  RMDir /r "$INSTDIR"
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\*.*"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\ltfs-gui.exe"
  CreateShortcut "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk" "$INSTDIR\uninstall.exe"

  WriteRegStr HKLM "Software\ltfs-gui" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINSTKEY}" "Publisher" "harrypm/ltfs-gui"
  WriteRegStr HKLM "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\ltfs-gui.exe"
  WriteRegStr HKLM "${UNINSTKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
SectionEnd

!ifdef WINFSP_MSI
; Runs after SecApp has put the MSI in $INSTDIR\redist. WinFsp is shared
; with other programs, so the uninstaller leaves it in place.
Section "WinFsp (mount tapes as drive letters)" SecWinFsp
  SetRegView 32
  ReadRegStr $0 HKLM "SOFTWARE\WinFsp" "InstallDir"
  SetRegView 64
  ${If} $0 != ""
    DetailPrint "WinFsp is already installed in $0"
  ${Else}
    DetailPrint "Installing WinFsp..."
    ExecWait '"$SYSDIR\msiexec.exe" /i "$INSTDIR\redist\${WINFSP_MSI}" /passive /norestart' $1
    DetailPrint "WinFsp installer finished (exit code $1)"
    ${If} $1 != 0
    ${AndIf} $1 != 3010
      MessageBox MB_ICONEXCLAMATION "WinFsp was not installed (msiexec exit code $1). Mounting tapes needs it: run $INSTDIR\redist\${WINFSP_MSI} later."
    ${EndIf}
  ${EndIf}
SectionEnd
!endif

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecApp} "LTFS Manager, its command-line tool and the LTFS core programs (ltfs, mkltfs, ltfsck)."
!ifdef WINFSP_MSI
  !insertmacro MUI_DESCRIPTION_TEXT ${SecWinFsp} "WinFsp - Windows File System Proxy, Copyright (C) Bill Zissimopoulos (https://github.com/winfsp/winfsp). Needed to mount tapes as drive letters. Skipped when WinFsp is already installed."
!endif
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetRegView 64
  Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
  Delete "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk"
  RMDir "$SMPROGRAMS\${APPNAME}"
  ${GetFileName} "$INSTDIR" $0
  StrCmp $0 "${APPNAME}" 0 +2
  RMDir /r "$INSTDIR"
  DeleteRegKey HKLM "${UNINSTKEY}"
  DeleteRegKey HKLM "Software\ltfs-gui"
SectionEnd
