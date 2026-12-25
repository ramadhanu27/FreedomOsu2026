@echo off
setlocal EnableExtensions
title Freedom Build Tool

cd /d "%~dp0"

set "INTERACTIVE=0"
set "TARGET=%~1"
set "EXTRA_FLAGS="

:parse_extra
if "%~2"=="" goto after_parse
set "ARG=%~2"
if "%ARG:~0,1%"=="-" (
    set "EXTRA_FLAGS=%EXTRA_FLAGS% %ARG%"
) else (
    set "EXTRA_FLAGS=%EXTRA_FLAGS% -%ARG%"
)
shift
goto parse_extra
:after_parse

rem Auto-detect Visual Studio Build Tools installation
set "VS_DIR="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        set "VS_DIR=%%i"
    )
)
if not defined VS_DIR if exist "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
    set "VS_DIR=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
)

if not defined VS_DIR (
    echo [ERROR] Visual Studio Build Tools ^(VC++ x86/x64^) tidak ditemukan.
    echo         Install "Desktop development with C++" dari Visual Studio Installer.
    pause
    exit /b 1
)

set "VCVARS64=%VS_DIR%\VC\Auxiliary\Build\vcvars64.bat"
set "VCVARS32=%VS_DIR%\VC\Auxiliary\Build\vcvars32.bat"

if defined TARGET goto dispatch

:menu
set "INTERACTIVE=1"
echo ============================================
echo          FREEDOM BUILD TOOL (MSVC)
echo ============================================
echo VS Path: %VS_DIR%
echo.
echo   1. Build osu!lazer  (freedom-lazer.dll  x64)
echo   2. Build osu!legacy (freedom-legacy.dll x86)
echo   3. Build Keduanya   (lazer + legacy)
echo   4. Build osu!lazer + Inject (-run)
echo   5. Bersihkan file .obj sementara
echo   0. Keluar
echo.
set "CHOICE="
set /p "CHOICE=Pilih [0-5]: "
if "%CHOICE%"=="1" set "TARGET=lazer"
if "%CHOICE%"=="2" set "TARGET=legacy"
if "%CHOICE%"=="3" set "TARGET=all"
if "%CHOICE%"=="4" set "TARGET=lazer-run"
if "%CHOICE%"=="5" set "TARGET=clean"
if "%CHOICE%"=="0" exit /b 0
if not defined TARGET (
    echo [!] Pilihan tidak valid.
    echo.
    goto menu
)

:dispatch
set "RC=0"
if /i "%TARGET%"=="lazer" goto do_lazer
if /i "%TARGET%"=="lazer-run" goto do_lazer_run
if /i "%TARGET%"=="legacy" goto do_legacy
if /i "%TARGET%"=="all" goto do_all
if /i "%TARGET%"=="clean" goto do_clean

echo [ERROR] Argumen tidak dikenal: %TARGET%
echo Pemakaian: build.bat [lazer^|legacy^|all^|lazer-run^|clean] [debug^|rebuild^|console]
set "RC=1"
goto done

:do_lazer
call :build_lazer ""
set "RC=%errorlevel%"
goto done

:do_lazer_run
call :build_lazer "-run"
set "RC=%errorlevel%"
goto done

:do_legacy
call :build_legacy
set "RC=%errorlevel%"
goto done

:do_all
call :build_lazer ""
set "RC=%errorlevel%"
if not "%RC%"=="0" goto done
call :build_legacy
set "RC=%errorlevel%"
goto done

:do_clean
echo [INFO] Menghapus file *.obj ...
del /q "*.obj" 2>nul
echo [OK] Selesai dibersihkan.
goto done

:done
echo.
if "%RC%"=="0" (
    echo [OK] Proses selesai tanpa error.
) else (
    echo [ERROR] Proses gagal ^(exit code: %RC%^).
)
if "%INTERACTIVE%"=="1" pause
exit /b %RC%

:ensure_nob
if not exist "nob.exe" (
    echo [INFO] nob.exe belum ada, mengompilasi nob.c ...
    cl.exe /nologo /O2 nob.c /Fe:nob.exe
    if errorlevel 1 exit /b 1
)
exit /b 0

:build_lazer
setlocal
set "RUN_FLAG=%~1"
echo.
echo === Build freedom-lazer.dll (x64) ===
if not exist "%VCVARS64%" echo [ERROR] vcvars64.bat tidak ditemukan: "%VCVARS64%" & exit /b 1
call "%VCVARS64%" >nul
if errorlevel 1 exit /b 1
call :ensure_nob
if errorlevel 1 exit /b 1
.\nob.exe -lazer %RUN_FLAG% %EXTRA_FLAGS%
set "ERR=%errorlevel%"
if "%ERR%"=="0" if exist "freedom-lazer.dll" (
    for %%F in ("freedom-lazer.dll") do echo [OK] %%~nxF ^(%%~zF bytes, %%~tF^)
)
exit /b %ERR%

:build_legacy
setlocal
echo.
echo === Build freedom-legacy.dll (x86) ===
if not exist "%VCVARS32%" echo [ERROR] vcvars32.bat tidak ditemukan: "%VCVARS32%" & exit /b 1
call "%VCVARS32%" >nul
if errorlevel 1 exit /b 1
call :ensure_nob
if errorlevel 1 exit /b 1
.\nob.exe -legacy %EXTRA_FLAGS%
set "ERR=%errorlevel%"
if "%ERR%"=="0" if exist "freedom-legacy.dll" (
    for %%F in ("freedom-legacy.dll") do echo [OK] %%~nxF ^(%%~zF bytes, %%~tF^)
)
exit /b %ERR%
