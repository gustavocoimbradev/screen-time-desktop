; Screen Time Desktop - installer (NSIS 3, Modern UI 2)
; Per-user install: no administrator prompt, and silent updates (/S /UPDATE) from the app.
; Build: ./build.sh --installer

Unicode true
SetCompressor /SOLID lzma
ManifestDPIAware true

!define APPNAME   "Screen Time Desktop"
!define APPEXE    "ScreenTimeDesktop.exe"
!ifndef VERSION
  !define VERSION "1.1.0"
!endif
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ScreenTimeDesktop"
!define RUNKEY    "Software\Microsoft\Windows\CurrentVersion\Run"

!include "MUI2.nsh"
!include "x64.nsh"
!include "FileFunc.nsh"

Name "${APPNAME}"
OutFile "..\dist\ScreenTimeDesktop-Setup-${VERSION}.exe"
InstallDir "$LOCALAPPDATA\Programs\${APPNAME}"
RequestExecutionLevel user
BrandingText "${APPNAME} ${VERSION}"

VIProductVersion "${VERSION}.0"
VIFileVersion "${VERSION}.0"

!define MUI_ICON "..\res\app.ico"
!define MUI_UNICON "..\res\app.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "header.bmp"
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TITLE "Bem-vindo ao ${APPNAME}"
!define MUI_WELCOMEPAGE_TEXT "Veja quanto tempo você realmente passa no computador, como no Tempo de Uso do celular.$\r$\n$\r$\nO app fica na bandeja, inicia com o Windows e conta só o uso real: teclado, mouse e as pausas curtas entre eles. Tempo com o PC ligado e você longe não entra na conta.$\r$\n$\r$\nEle se mantém atualizado sozinho, em segundo plano.$\r$\n$\r$\nClique em Instalar para continuar."
!define MUI_FINISHPAGE_TITLE "Tudo pronto!"
!define MUI_FINISHPAGE_TEXT "O ${APPNAME} foi instalado e vai iniciar junto com o Windows.$\r$\n$\r$\nProcure o tempo de hoje no ícone ao lado do relógio."
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "Abrir o ${APPNAME} agora"
!define MUI_FINISHPAGE_RUN_FUNCTION LaunchApp

!define MUI_PAGE_CUSTOMFUNCTION_SHOW WelcomeShow
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "PortugueseBR"

VIAddVersionKey /LANG=${LANG_PORTUGUESEBR} "ProductName" "${APPNAME}"
VIAddVersionKey /LANG=${LANG_PORTUGUESEBR} "FileDescription" "Instalador do ${APPNAME}"
VIAddVersionKey /LANG=${LANG_PORTUGUESEBR} "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_PORTUGUESEBR} "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_PORTUGUESEBR} "LegalCopyright" "${APPNAME}"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "O ${APPNAME} requer o Windows 10 ou 11 de 64 bits." /SD IDOK
    Abort
  ${EndIf}
  SetShellVarContext current
  SetRegView 64
FunctionEnd

Function WelcomeShow
  GetDlgItem $0 $HWNDPARENT 1
  SendMessage $0 ${WM_SETTEXT} 0 "STR:Instalar"
FunctionEnd

Function LaunchApp
  Exec '"$INSTDIR\${APPEXE}"'
FunctionEnd

Section "Install"
  SetShellVarContext current

  ; close any running copy (it saves its data on exit), including an older install
  DetailPrint "Fechando a versão em execução..."
  IfFileExists "$INSTDIR\${APPEXE}" 0 +2
    ExecWait '"$INSTDIR\${APPEXE}" --quit'
  ReadRegStr $0 HKLM "${UNINSTKEY}" "InstallLocation"
  StrCmp $0 "" +3
    IfFileExists "$0\${APPEXE}" 0 +2
      ExecWait '"$0\${APPEXE}" --quit'
  Sleep 300

  SetOutPath "$INSTDIR"
  File "..\build\${APPEXE}"
  WriteUninstaller "$INSTDIR\Desinstalar.exe"

  CreateShortCut "$SMPROGRAMS\${APPNAME}.lnk" "$INSTDIR\${APPEXE}" "" "$INSTDIR\${APPEXE}" 0
  WriteRegStr HKCU "${RUNKEY}" "${APPNAME}" '"$INSTDIR\${APPEXE}" --autostart'

  WriteRegStr   HKCU "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr   HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr   HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\${APPEXE}"
  WriteRegStr   HKCU "${UNINSTKEY}" "Publisher" "${APPNAME}"
  WriteRegStr   HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr   HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
  WriteRegStr   HKCU "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Desinstalar.exe" /S'
  WriteRegStr   HKCU "${UNINSTKEY}" "URLInfoAbout" "https://github.com/gustavocoimbradev/screen-time-desktop"
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" 300

  ; silent install / auto-update: bring the app back in the tray
  IfSilent 0 +2
    Exec '"$INSTDIR\${APPEXE}" --autostart'
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  ExecWait '"$INSTDIR\${APPEXE}" --quit'
  Delete "$INSTDIR\${APPEXE}"
  Delete "$INSTDIR\Desinstalar.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${APPNAME}.lnk"
  DeleteRegValue HKCU "${RUNKEY}" "${APPNAME}"
  DeleteRegKey HKCU "${UNINSTKEY}"
  MessageBox MB_YESNO|MB_ICONQUESTION "Remover também o seu histórico de uso?$\r$\n$\r$\nSe escolher Não, ele será mantido caso você reinstale." /SD IDNO IDNO keep
    RMDir /r "$LOCALAPPDATA\${APPNAME}"
    DeleteRegKey HKCU "Software\ScreenTimeDesktop"
  keep:
SectionEnd
