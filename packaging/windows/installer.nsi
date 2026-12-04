; Instalador de PSX2XBOX para Windows — desarrollado por raterito66
; Se compila con makensis (funciona también desde Linux).
Unicode true
SetCompressor /SOLID lzma
SetCompressorDictSize 64

!define APPNAME "PSX2XBOX"
!define APPVER "0.1.0"
!define AUTHOR "raterito66"
!ifndef STAGE
  !define STAGE "stage\PSX2XBOX"
!endif

Name "${APPNAME} ${APPVER}"
OutFile "PSX2XBOX-Setup-${APPVER}.exe"
; instalación por usuario: no requiere permisos de administrador
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\${APPNAME}"
InstallDirRegKey HKCU "Software\${AUTHOR}\${APPNAME}" "InstallDir"
BrandingText "${APPNAME} ${APPVER} — desarrollado por ${AUTHOR}"
VIProductVersion "0.1.0.0"
VIAddVersionKey /LANG=1034 "ProductName" "${APPNAME}"
VIAddVersionKey /LANG=1034 "CompanyName" "${AUTHOR}"
VIAddVersionKey /LANG=1034 "FileDescription" "Instalador de ${APPNAME}"
VIAddVersionKey /LANG=1034 "FileVersion" "${APPVER}"
VIAddVersionKey /LANG=1034 "LegalCopyright" "Desarrollado por ${AUTHOR}"

!include "MUI2.nsh"
!define MUI_ICON "psx2xbox.ico"
!define MUI_UNICON "psx2xbox.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "welcome.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "header.bmp"
!define MUI_HEADERIMAGE_RIGHT
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Bienvenido a ${APPNAME}"
!define MUI_WELCOMEPAGE_TEXT "Recompilador de juegos de PlayStation para el Xbox clásico.$\r$\n$\r$\nDesarrollado por ${AUTHOR}.$\r$\n$\r$\nIncluye todo lo necesario: la aplicación, el compilador LLVM/clang para el Xbox, las librerías de nxdk y las herramientas cxbe y extract-xiso. No hace falta instalar nada más.$\r$\n$\r$\nPulsa Siguiente para continuar."
!define MUI_FINISHPAGE_RUN "$INSTDIR\PSX2XBOX.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Abrir ${APPNAME} ahora"
!define MUI_FINISHPAGE_LINK "Desarrollado por ${AUTHOR}"
!define MUI_FINISHPAGE_LINK_LOCATION "https://github.com/XboxDev/nxdk"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "LICENCIAS.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Spanish"

Section "PSX2XBOX (aplicación y compilador integrado)" SecMain
  SectionIn RO
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\*.*"
  WriteUninstaller "$INSTDIR\Desinstalar.exe"
  WriteRegStr HKCU "Software\${AUTHOR}\${APPNAME}" "InstallDir" "$INSTDIR"
  ; entrada en "Agregar o quitar programas"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayName" "${APPNAME} ${APPVER}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayVersion" "${APPVER}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "Publisher" "${AUTHOR}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayIcon" "$INSTDIR\PSX2XBOX.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "UninstallString" '"$INSTDIR\Desinstalar.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoRepair" 1
  CreateDirectory "$SMPROGRAMS\${APPNAME}"
  CreateShortCut "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\PSX2XBOX.exe" "" "$INSTDIR\PSX2XBOX.exe" 0
  CreateShortCut "$SMPROGRAMS\${APPNAME}\Desinstalar ${APPNAME}.lnk" "$INSTDIR\Desinstalar.exe"
  CreateDirectory "$DOCUMENTS\PSX2XBOX Builds"
SectionEnd

Section "Acceso directo en el escritorio" SecDesktop
  CreateShortCut "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\PSX2XBOX.exe" "" "$INSTDIR\PSX2XBOX.exe" 0
SectionEnd

Section /o "Abrir imágenes .cue y .pbp con PSX2XBOX" SecAssoc
  WriteRegStr HKCU "Software\Classes\PSX2XBOX.disco" "" "Juego de PlayStation"
  WriteRegStr HKCU "Software\Classes\PSX2XBOX.disco\DefaultIcon" "" "$INSTDIR\PSX2XBOX.exe,0"
  WriteRegStr HKCU "Software\Classes\PSX2XBOX.disco\shell\open\command" "" '"$INSTDIR\PSX2XBOX.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\.cue\OpenWithProgids" "PSX2XBOX.disco" ""
  WriteRegStr HKCU "Software\Classes\.pbp\OpenWithProgids" "PSX2XBOX.disco" ""
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "La aplicación con su compilador integrado (clang, lld-link, nxdk, cxbe y extract-xiso)."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} "Crea un acceso directo en el escritorio."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAssoc} "Añade PSX2XBOX al menú «Abrir con» de los archivos .cue y .pbp."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  Delete "$DESKTOP\${APPNAME}.lnk"
  RMDir /r "$SMPROGRAMS\${APPNAME}"
  ; solo se borra la carpeta de la aplicación; los builds del usuario se conservan
  RMDir /r "$INSTDIR"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
  DeleteRegKey HKCU "Software\${AUTHOR}\${APPNAME}"
  DeleteRegKey HKCU "Software\Classes\PSX2XBOX.disco"
  DeleteRegValue HKCU "Software\Classes\.cue\OpenWithProgids" "PSX2XBOX.disco"
  DeleteRegValue HKCU "Software\Classes\.pbp\OpenWithProgids" "PSX2XBOX.disco"
SectionEnd
