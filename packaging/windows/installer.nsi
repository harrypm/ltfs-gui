; LTFS Manager installer (NSIS 3). Built by build-windows.sh:
;   makensis -DVERSION=x.y.z -DSTAGE=<staged folder> -DOUTFILE=<setup.exe> installer.nsi

Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"
!include "Sections.nsh"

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

!ifndef ICON
  !define ICON "${STAGE}\..\..\gui\resources\ltfs-gui.ico"
!endif
!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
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

; $R9 becomes "1" if FILE exists and cannot be opened for writing: a program running from it.
!macro CheckInUse FILE
  ${If} ${FileExists} "${FILE}"
    ClearErrors
    FileOpen $R8 "${FILE}" a
    ${If} ${Errors}
      StrCpy $R9 "1"
    ${Else}
      FileClose $R8
    ${EndIf}
  ${EndIf}
!macroend

Section "LTFS Manager" SecApp
  SectionIn RO
  ; a running agent of an older version holds its files: stop it first
  ${If} ${FileExists} "$INSTDIR\ltfs-gui-cli.exe"
    nsExec::ExecToLog '"$INSTDIR\ltfs-gui-cli.exe" agent stop'
    Pop $0
    Sleep 1500
  ${EndIf}
  ; An open LTFS Manager, or a mounted tape (ltfs.exe), runs from this folder:
  ; replacing it now would leave parts of both versions. Wait for the user.
  ${Do}
    StrCpy $R9 ""
    !insertmacro CheckInUse "$INSTDIR\ltfs-gui.exe"
    !insertmacro CheckInUse "$INSTDIR\ltfs-gui-agent.exe"
    !insertmacro CheckInUse "$INSTDIR\ltfs\bin\ltfs.exe"
    ${If} $R9 == ""
      ${ExitDo}
    ${EndIf}
    ${If} ${Cmd} `MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${APPNAME} is still running from $INSTDIR, or a tape is still mounted.$\r$\n$\r$\nClose ${APPNAME} and unmount the tape, then choose Retry." /SD IDCANCEL IDCANCEL`
      Abort "Not installed: the version in $INSTDIR is still in use."
    ${EndIf}
  ${Loop}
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
  ; "Eject Tape" on the tape's drive letter in Explorer (Settings turns it off)
  nsExec::ExecToLog '"$INSTDIR\ltfs-gui-cli.exe" shell-menu install'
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

; The agent keeps the tape drive letter in Explorer with the drive's status
; and mounts LTFS cartridges when loaded (also after a restart): a logon task
; with highest privileges for the user installing.
Section "Tape drive in Explorer (agent, starts at logon)" SecAgent
  nsExec::ExecToLog '"$INSTDIR\ltfs-gui-cli.exe" agent install'
SectionEnd

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${APPNAME} needs 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
  ; Updating an installation whose Explorer agent was turned off: leave it off.
  ReadRegStr $0 HKLM "Software\ltfs-gui" "InstallDir"
  ${If} $0 != ""
    nsExec::Exec 'schtasks.exe /Query /TN "LTFS Manager Agent"'
    Pop $1
    ${If} $1 != 0
      !insertmacro UnselectSection ${SecAgent}
    ${EndIf}
  ${EndIf}
FunctionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAgent} "Keeps the tape drive letter in Explorer with the drive's status (no cartridge, mounted, read-only, ...) and mounts an LTFS cartridge when it is loaded, also after a restart. Tray icon with Mount, Unmount and Eject."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecApp} "LTFS Manager, its command-line tool and the LTFS core programs (ltfs, mkltfs, ltfsck)."
!ifdef WINFSP_MSI
  !insertmacro MUI_DESCRIPTION_TEXT ${SecWinFsp} "WinFsp - Windows File System Proxy, Copyright (C) Bill Zissimopoulos (https://github.com/winfsp/winfsp). Needed to mount tapes as drive letters. Skipped when WinFsp is already installed."
!endif
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  SetRegView 64
  ; stop the agent and its logon task (a mounted tape stays mounted)
  IfFileExists "$INSTDIR\ltfs-gui-cli.exe" 0 +2
    nsExec::ExecToLog '"$INSTDIR\ltfs-gui-cli.exe" agent uninstall'
  IfFileExists "$INSTDIR\ltfs-gui-cli.exe" 0 +2
    nsExec::ExecToLog '"$INSTDIR\ltfs-gui-cli.exe" shell-menu remove'
  Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
  Delete "$SMPROGRAMS\${APPNAME}\Uninstall ${APPNAME}.lnk"
  RMDir "$SMPROGRAMS\${APPNAME}"
  ${GetFileName} "$INSTDIR" $0
  StrCmp $0 "${APPNAME}" 0 +2
  RMDir /r "$INSTDIR"
  DeleteRegKey HKLM "${UNINSTKEY}"
  DeleteRegKey HKLM "Software\ltfs-gui"
SectionEnd
