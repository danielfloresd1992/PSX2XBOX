@echo off
rem ==========================================================================
rem  PSX2XBOX - Crea el instalador de Windows: PSX2XBOX-Setup-<version>.exe
rem  Doble clic para ejecutarlo. Llama a packaging\windows\build_installer.py
rem  El instalador queda en packaging\windows\build\
rem ==========================================================================
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0"
title PSX2XBOX - Crear instalador

rem --------------------------------------------------------------------------
rem  RUTAS. Edita las que necesites (clic derecho en este archivo - Editar).
rem  Si dejas una vacia, se busca sola en el lugar de instalacion habitual.
rem --------------------------------------------------------------------------
rem  Python para Windows que va dentro del instalador (carpeta con pythonw.exe)
set "PY_DIR="
rem  LLVM para Windows (carpeta con bin\clang.exe y bin\lld-link.exe)
set "LLVM_DIR="
rem  NSIS (carpeta con makensis.exe)
set "NSIS_DIR="
rem  nxdk con las librerias ya compiladas. OBLIGATORIO: no se busca solo.
set "NXDK_DIR=C:\nxdk"
rem  Carpeta con cxbe.exe y extract-xiso.exe (vacia = se buscan en nxdk\tools)
set "TOOLS_DIR="
rem  Paquetes .whl de PySide6 y Pillow (si no hay ninguno, se descargan con pip)
set "WHEELS_DIR=%~dp0packaging\windows\wheels"
rem --------------------------------------------------------------------------

set "OUT_DIR=%~dp0packaging\windows\build"
set "PYTHONUTF8=1"
set "FALTA="

echo.
echo  PSX2XBOX - Crear instalador de Windows
echo  ======================================
echo.
echo  Revisando lo necesario...
echo.

rem ---- Python ----
if not defined PY_DIR call :detectar_python
call :sin_barra PY_DIR
if not defined PY_DIR (
    call :falta "Python 3 para Windows"
) else if exist "%PY_DIR%\pythonw.exe" (
    call :ok "Python" "%PY_DIR%"
) else (
    call :falta "Python: no hay pythonw.exe en %PY_DIR%"
)

rem ---- LLVM ----
if not defined LLVM_DIR if exist "%ProgramFiles%\LLVM\bin\clang.exe" set "LLVM_DIR=%ProgramFiles%\LLVM"
if not defined LLVM_DIR for /f "delims=" %%i in ('where clang.exe 2^>nul') do if not defined LLVM_DIR for %%j in ("%%~dpi..") do set "LLVM_DIR=%%~fj"
call :sin_barra LLVM_DIR
if not defined LLVM_DIR (
    call :falta "LLVM para Windows: clang y lld-link"
) else if not exist "%LLVM_DIR%\bin\clang.exe" (
    call :falta "LLVM: no hay bin\clang.exe en %LLVM_DIR%"
) else if not exist "%LLVM_DIR%\bin\lld-link.exe" (
    call :falta "LLVM: no hay bin\lld-link.exe en %LLVM_DIR%"
) else if not exist "%LLVM_DIR%\lib\clang\" (
    call :falta "LLVM: no hay lib\clang en %LLVM_DIR%"
) else (
    call :ok "LLVM" "%LLVM_DIR%"
)

rem ---- NSIS ----
if not defined NSIS_DIR for %%d in ("%ProgramFiles(x86)%\NSIS" "%ProgramFiles%\NSIS") do if not defined NSIS_DIR if exist "%%~d\makensis.exe" set "NSIS_DIR=%%~d"
if not defined NSIS_DIR for /f "delims=" %%i in ('where makensis.exe 2^>nul') do if not defined NSIS_DIR set "NSIS_DIR=%%~dpi"
call :sin_barra NSIS_DIR
if not defined NSIS_DIR (
    call :falta "NSIS: makensis.exe"
) else if exist "%NSIS_DIR%\makensis.exe" (
    call :ok "NSIS" "%NSIS_DIR%"
) else (
    call :falta "NSIS: no hay makensis.exe en %NSIS_DIR%"
)

rem ---- nxdk ----
call :sin_barra NXDK_DIR
if not defined NXDK_DIR (
    call :falta "nxdk compilado: pon su carpeta en NXDK_DIR"
) else if not exist "%NXDK_DIR%\lib\" (
    call :falta "nxdk: no hay carpeta lib en %NXDK_DIR%"
) else (
    dir /s /b "%NXDK_DIR%\lib\*.lib" >nul 2>&1 && call :ok "nxdk" "%NXDK_DIR%" || call :falta "nxdk sin compilar: no hay librerias .lib en %NXDK_DIR%\lib"
)

rem ---- cxbe y extract-xiso ----
call :sin_barra TOOLS_DIR
set "CXBE="
set "XISO="
if defined TOOLS_DIR (
    if exist "%TOOLS_DIR%\cxbe.exe" set "CXBE=%TOOLS_DIR%\cxbe.exe"
    if exist "%TOOLS_DIR%\extract-xiso.exe" set "XISO=%TOOLS_DIR%\extract-xiso.exe"
) else if defined NXDK_DIR (
    for /f "delims=" %%i in ('dir /s /b "%NXDK_DIR%\tools\cxbe.exe" 2^>nul') do if not defined CXBE set "CXBE=%%i"
    for /f "delims=" %%i in ('dir /s /b "%NXDK_DIR%\tools\extract-xiso.exe" 2^>nul') do if not defined XISO set "XISO=%%i"
)
if defined CXBE (call :ok "cxbe" "%CXBE%") else call :falta "cxbe.exe: viene con nxdk, o pon su carpeta en TOOLS_DIR"
if defined XISO (call :ok "extract-xiso" "%XISO%") else call :falta "extract-xiso.exe: viene con nxdk, o pon su carpeta en TOOLS_DIR"

rem ---- wheels ----
if exist "%WHEELS_DIR%\*.whl" (call :ok "Wheels" "%WHEELS_DIR%") else echo   [--]     Wheels: no hay; se descargaran PySide6 y Pillow con pip

if defined FALTA goto :faltan

rem ==========================================================================
rem  Todo listo: preparar y compilar
rem ==========================================================================
echo.
if exist "%WHEELS_DIR%\*.whl" goto :wheels_ok
echo  Descargando PySide6 y Pillow para este Python...
"%PY_DIR%\python.exe" -m pip download PySide6_Essentials Pillow --only-binary=:all: --dest "%WHEELS_DIR%"
if errorlevel 1 goto :error_pip
:wheels_ok

rem build_installer.py toma cxbe.exe y extract-xiso.exe de una sola carpeta
if defined TOOLS_DIR goto :tools_ok
set "TOOLS_DIR=%OUT_DIR%\herramientas"
if not exist "%TOOLS_DIR%\" mkdir "%TOOLS_DIR%"
copy /y "%CXBE%" "%TOOLS_DIR%\" >nul
copy /y "%XISO%" "%TOOLS_DIR%\" >nul
:tools_ok

rem build_installer.py llama a makensis por el PATH
set "PATH=%NSIS_DIR%;%PATH%"

echo.
echo  Creando el instalador. Puede tardar varios minutos...
echo.
"%PY_DIR%\python.exe" "%~dp0packaging\windows\build_installer.py" --python "%PY_DIR%" --wheels "%WHEELS_DIR%" --llvm "%LLVM_DIR%" --nxdk "%NXDK_DIR%" --tools "%TOOLS_DIR%" --out "%OUT_DIR%"
if errorlevel 1 goto :error_build

set "SETUP="
for %%f in ("%OUT_DIR%\PSX2XBOX-Setup-*.exe") do set "SETUP=%%~ff"
if not defined SETUP set "SETUP=%OUT_DIR%"
echo.
echo  ======================================
echo   LISTO. Instalador creado:
echo   %SETUP%
echo  ======================================
if defined SETUP explorer /select,"%SETUP%"
echo.
pause
exit /b 0

rem ==========================================================================
rem  Errores
rem ==========================================================================
:faltan
echo.
echo  No se puede crear el instalador: falta lo marcado con [FALTA].
echo  Instala lo que falte o escribe su carpeta al principio de este archivo
echo  (clic derecho - Editar).
echo.
echo  Donde conseguir cada cosa:
echo    Python 3 ...... https://www.python.org/downloads/windows/
echo    LLVM .......... winget install LLVM.LLVM
echo    NSIS .......... winget install NSIS.NSIS
echo    nxdk .......... https://github.com/XboxDev/nxdk  (compilado; trae cxbe y extract-xiso)
echo.
pause
exit /b 1

:error_pip
echo.
echo  [ERROR] No se pudieron descargar PySide6 y Pillow.
echo  Revisa tu conexion a internet, o deja los .whl a mano en:
echo    %WHEELS_DIR%
echo.
pause
exit /b 1

:error_build
echo.
echo  [ERROR] build_installer.py fallo. Revisa los mensajes de arriba.
echo.
pause
exit /b 1

rem ==========================================================================
rem  Subrutinas
rem ==========================================================================
:detectar_python
for /f "delims=" %%i in ('py -3 -c "import sys;print(sys.base_prefix)" 2^>nul') do set "PY_DIR=%%i"
if defined PY_DIR exit /b 0
for /f "delims=" %%i in ('python -c "import sys;print(sys.base_prefix)" 2^>nul') do set "PY_DIR=%%i"
exit /b 0

:sin_barra
rem Quita la barra final de la variable %1 (una "C:\x\" rompe las comillas)
setlocal EnableDelayedExpansion
set "_v=!%~1!"
if defined _v if "!_v:~-1!"=="\" set "_v=!_v:~0,-1!"
endlocal & set "%~1=%_v%"
exit /b 0

:ok
echo   [OK]     %~1: %~2
exit /b 0

:falta
echo   [FALTA]  %~1
set "FALTA=1"
exit /b 0
