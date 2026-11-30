; Screen Time Desktop - installer (NSIS 3, Modern UI 2)
; Build: ./build.sh --installer

Unicode true
SetCompressor /SOLID lzma
ManifestDPIAware true

!define APPNAME   "Screen Time Desktop"
!define APPEXE    "ScreenTimeDesktop.exe"
!define VERSION   "1.0.0"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ScreenTimeDesktop"
!define RUNKEY    "Software\Microsoft\Windows\CurrentVersion\Run"

!include "MUI2.nsh"
!include "x64.nsh"

Name "${APPNAME}"
OutFile "..\dist\ScreenTimeDesktop-Setup-${VERSION}.exe"
InstallDir "$PROGRAMFILES64\${APPNAME}"
RequestExecutionLevel admin   ; needed for Program Files and to read the Windows activity history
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
!define MUI_WELCOMEPAGE_TEXT "Veja quanto tempo você realmente passa no computador, como no Tempo de Uso do celular.$\r$\n$\r$\nO app fica na bandeja, inicia com o Windows e conta só o uso real: teclado, mouse e as pausas curtas entre eles. Tempo com o PC ligado e você longe não entra na conta.$\r$\n$\r$\nDurante a instalação, o seu histórico recente de uso registrado pelo próprio Windows é lido para que os dias anteriores já apareçam.$\r$\n$\r$\nClique em Instalar para continuar."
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
    MessageBox MB_ICONSTOP "O ${APPNAME} requer o Windows 10 ou 11 de 64 bits."
    Abort
  ${EndIf}
  SetRegView 64
FunctionEnd

Function WelcomeShow
  ; the Next button installs directly (no extra pages)
  GetDlgItem $0 $HWNDPARENT 1
  SendMessage $0 ${WM_SETTEXT} 0 "STR:Instalar"
FunctionEnd

Function LaunchApp
  ; start without elevation (as the logged-in user), via Explorer
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\${APPEXE}"'
FunctionEnd

Section "Install"
  SetShellVarContext current

  ; upgrading: close the running copy first (it saves its data on exit)
  IfFileExists "$INSTDIR\${APPEXE}" 0 +3
    DetailPrint "Fechando a versão em execução..."
    ExecWait '"$INSTDIR\${APPEXE}" --quit'

  SetOutPath "$INSTDIR"
  File "..\build\${APPEXE}"
  WriteUninstaller "$INSTDIR\Desinstalar.exe"

  CreateShortCut "$SMPROGRAMS\${APPNAME}.lnk" "$INSTDIR\${APPEXE}" "" "$INSTDIR\${APPEXE}" 0
  WriteRegStr HKCU "${RUNKEY}" "${APPNAME}" '"$INSTDIR\${APPEXE}" --autostart'

  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr   HKLM "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\${APPEXE}"
  WriteRegStr   HKLM "${UNINSTKEY}" "Publisher" "${APPNAME}"
  WriteRegStr   HKLM "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr   HKLM "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
  WriteRegStr   HKLM "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Desinstalar.exe" /S'
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKLM "${UNINSTKEY}" "EstimatedSize" 300

  ; real past usage recorded by Windows (SRUM); needs the elevation we already have
  DetailPrint "Lendo o seu histórico de uso registrado pelo Windows..."
  ExecWait '"$INSTDIR\${APPEXE}" --import-history' $0
  ${If} $0 == 0
    DetailPrint "Histórico importado."
  ${Else}
    DetailPrint "Histórico do Windows indisponível (código $0). A medição começa agora."
  ${EndIf}
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  SetRegView 64
  ExecWait '"$INSTDIR\${APPEXE}" --quit'
  Delete "$INSTDIR\${APPEXE}"
  Delete "$INSTDIR\Desinstalar.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${APPNAME}.lnk"
  DeleteRegValue HKCU "${RUNKEY}" "${APPNAME}"
  DeleteRegKey HKLM "${UNINSTKEY}"
  MessageBox MB_YESNO|MB_ICONQUESTION "Remover também o seu histórico de uso?$\r$\n$\r$\nSe escolher Não, ele será mantido caso você reinstale." /SD IDNO IDNO keep
    RMDir /r "$LOCALAPPDATA\${APPNAME}"
    DeleteRegKey HKCU "Software\ScreenTimeDesktop"
  keep:
SectionEnd
