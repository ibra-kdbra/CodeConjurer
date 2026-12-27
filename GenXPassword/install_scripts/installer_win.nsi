; installer_win.nsi
; NSIS script for GenXPassword installer
;
; 1. Build GenXPassword.exe.
; 2. Put the Qt libraries next to it: windeployqt win_build\bin\GenXPassword.exe
; 3. makensis install_scripts\installer_win.nsi
;
; Paths in this file are relative to install_scripts. A different folder with the finished program:
;   makensis -DAPP_FILES=C:\path\to\folder -DOUT_FILE=C:\path\to\setup.exe install_scripts\installer_win.nsi

Unicode true
!include "LogicLib.nsh"

!ifndef APP_FILES
    !define APP_FILES "..\win_build\bin"
!endif
!ifndef OUT_FILE
    !define OUT_FILE "GenXPasswordInstaller.exe"
!endif
; -DWITHOUT_QT_CHECK is for a program that has Qt inside.
!ifndef WITHOUT_QT_CHECK
    !if ! /FileExists "${APP_FILES}\Qt6Core.dll"
        !if ! /FileExists "${APP_FILES}\Qt5Core.dll"
            !error "The Qt libraries are missing in ${APP_FILES}. Run windeployqt first, see README.md."
        !endif
    !endif
!endif
!searchparse /file "..\core\version.h" '#define GENX_VERSION "' VERSION '"'
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\GenXPassword"

; Define basic attributes
Name "GenXPassword ${VERSION}"
OutFile "${OUT_FILE}"
InstallDir "$PROGRAMFILES64\GenXPassword"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

; Define installer icon
Icon "..\icons\appIcon.ico"
UninstallIcon "..\icons\appIcon.ico"

; Pages
Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

; Shortcuts and registry entries for all users, in the 64-bit part of the registry
Function .onInit
    SetShellVarContext all
    SetRegView 64
FunctionEnd

Function un.onInit
    SetShellVarContext all
    SetRegView 64
FunctionEnd

; Sections
Section "Install"

    ; The uninstaller removes the whole folder. Never take over one that holds something else. An earlier installation has
    ; both of these files. GenXPassword.exe alone may be a portable copy in a folder with other programs.
    ${IfNot} ${FileExists} "$INSTDIR\GenXPassword.exe"
    ${OrIfNot} ${FileExists} "$INSTDIR\Uninstall.exe"
        FindFirst $0 $1 "$INSTDIR\*.*"
        ${DoWhile} $1 != ""
            ${If} $1 != "."
            ${AndIf} $1 != ".."
                FindClose $0
                SetErrorLevel 2
                MessageBox MB_OK|MB_ICONSTOP "$INSTDIR is not empty. Please choose another folder." /SD IDOK
                Abort "$INSTDIR is not empty."
            ${EndIf}
            FindNext $0 $1
        ${Loop}
        FindClose $0
    ${EndIf}

    ; Copy the program and its libraries. Translations, style sheets and icons are inside GenXPassword.exe.
    SetOutPath "$INSTDIR"
    File /r /x "config" "${APP_FILES}\*.*"
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    ; Create Start Menu and Desktop shortcuts
    CreateShortCut "$SMPROGRAMS\GenXPassword.lnk" "$INSTDIR\GenXPassword.exe"
    CreateShortCut "$DESKTOP\GenXPassword.lnk" "$INSTDIR\GenXPassword.exe"

    ; Entry in the list of installed programs
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "GenXPassword"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\GenXPassword.exe"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "ibra-kdbra"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKLM "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1

SectionEnd

Section "Uninstall"

    ${IfNot} ${FileExists} "$INSTDIR\GenXPassword.exe"
        SetErrorLevel 2
        Abort "GenXPassword.exe not found in $INSTDIR, nothing removed."
    ${EndIf}

    ; Remove shortcuts
    Delete "$SMPROGRAMS\GenXPassword.lnk"
    Delete "$DESKTOP\GenXPassword.lnk"

    ; Remove installation directory. The settings of the users are not in it.
    RMDir /r "$INSTDIR"

    DeleteRegKey HKLM "${UNINSTALL_KEY}"

SectionEnd
