@echo off
chcp 65001 >nul
cls
setlocal EnableDelayedExpansion

title EUROJACKCOIN GUI - BUDOWANIE INSTALATORA (WIN7 / MinGW)

echo ==========================================
echo   EUROJACKCOIN GUI - INSTALATOR WIN7 (Qt5+MinGW, Release)
echo ==========================================
echo.

set RELEASE_BUILD=%~dp0build\Desktop_Qt_5_15_2_MinGW_32bit_Release
set DYSTRYBUCJA=%~dp0dystrybucja
set DYSTRYBUCJA_GUI=%DYSTRYBUCJA%\EuroJackCoin_GUI_Win7_x86
set MINGW=C:\Qt\Tools\mingw810_32\bin
set QT5MINGW=C:\Qt\5.15.2\mingw81_32
set CMAKE=C:\Qt\Tools\CMake_64\bin\cmake.exe
set WINDEPLOYQT=%QT5MINGW%\bin\windeployqt.exe
set ISCC=C:\Program Files\Inno Setup 7\ISCC.exe
set EXE=%RELEASE_BUILD%\EuroJackCoin_GUI.exe

REM Wersja z wersja.iss - instalator zapisuje sie jako EuropaJoveCoin_Setup_Win7_WERSJA.exe
REM i NIE nadpisuje starszych kompilacji. Stop, jesli ta wersja juz istnieje.
for /f "tokens=3" %%v in ('findstr /b "#define" "%~dp0wersja.iss"') do set WERSJA=%%~v
if exist "%DYSTRYBUCJA%\EuropaJoveCoin_Setup_Win7_%WERSJA%.exe" goto juz_istnieje
goto start_budowy

:juz_istnieje
echo.
echo ==========================================
echo   Wersja %WERSJA% juz istnieje w dystrybucja - stara kompilacja zostaje.
echo   Podbij numer w wersja.iss i uruchom ponownie.
echo ==========================================
pause
exit /b 1

:start_budowy

REM MinGW MUSI byc na poczatku PATH, zeby cmake uzyl WLASCIWEGO
REM mingw32-make.exe/gcc.exe/g++.exe (nie np. mingw1310_64 od Qt6).
set "PATH=%MINGW%;%PATH%"

REM ==================================================
REM 1. KOMPILACJA RELEASE
REM ==================================================
echo [1/4] Kompilacja Release (Qt5 32-bit, MinGW)...
if not exist "%RELEASE_BUILD%" mkdir "%RELEASE_BUILD%"
cd /d "%RELEASE_BUILD%"
if not exist CMakeCache.txt (
    "%CMAKE%" -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH=%QT5MINGW% -DCMAKE_BUILD_TYPE=Release ..\..
)
"%CMAKE%" --build .

if errorlevel 1 (
    echo.
    echo ==========================================
    echo   BLAD KOMPILACJI - przerywam
    echo ==========================================
    echo.
    pause
    cmd /k
)

if not exist "%EXE%" (
    echo.
    echo ==========================================
    echo   NIE UTWORZONO EXE - przerywam
    echo ==========================================
    echo.
    pause
    cmd /k
)

REM ==================================================
REM 2. ZBIERANIE DLL-EK QT5 + MinGW
REM ==================================================
echo.
echo [2/4] Zbieranie bibliotek Qt5 (windeployqt + reczne kopiowanie)...
"%WINDEPLOYQT%" --release "%EXE%" >nul
REM windeployqt dla MinGW czasem zawodzi po cichu (nie kopiuje nawet
REM samego Qt5Core.dll) - dlatego kluczowe pliki kopiujemy tez recznie,
REM zeby paczka na pewno miala wszystko czego potrzebuje.
if not exist "%RELEASE_BUILD%\platforms" mkdir "%RELEASE_BUILD%\platforms"
copy /Y "%QT5MINGW%\bin\Qt5Core.dll" "%RELEASE_BUILD%\" >nul 2>nul
copy /Y "%QT5MINGW%\bin\Qt5Gui.dll" "%RELEASE_BUILD%\" >nul 2>nul
copy /Y "%QT5MINGW%\bin\Qt5Widgets.dll" "%RELEASE_BUILD%\" >nul 2>nul
copy /Y "%QT5MINGW%\bin\Qt5Svg.dll" "%RELEASE_BUILD%\" >nul 2>nul
copy /Y "%QT5MINGW%\plugins\platforms\qwindows.dll" "%RELEASE_BUILD%\platforms\" >nul 2>nul
if not exist "%RELEASE_BUILD%\styles" mkdir "%RELEASE_BUILD%\styles"
copy /Y "%QT5MINGW%\plugins\styles\qwindowsvistastyle.dll" "%RELEASE_BUILD%\styles\" >nul 2>nul
if not exist "%RELEASE_BUILD%\imageformats" mkdir "%RELEASE_BUILD%\imageformats"
copy /Y "%QT5MINGW%\plugins\imageformats\*.dll" "%RELEASE_BUILD%\imageformats\" >nul 2>nul
copy /Y "%MINGW%\libgcc_s_dw2-1.dll" "%RELEASE_BUILD%\" >nul 2>nul
copy /Y "%MINGW%\libstdc++-6.dll" "%RELEASE_BUILD%\" >nul 2>nul
copy /Y "%MINGW%\libwinpthread-1.dll" "%RELEASE_BUILD%\" >nul 2>nul

REM ==================================================
REM 3. PAKOWANIE DO CZYSTEGO FOLDERU DYSTRYBUCYJNEGO
REM ==================================================
echo.
echo [3/4] Pakowanie do folderu dystrybucyjnego...
if exist "%DYSTRYBUCJA_GUI%" rmdir /S /Q "%DYSTRYBUCJA_GUI%"

robocopy "%RELEASE_BUILD%" "%DYSTRYBUCJA_GUI%" /E ^
    /XD CMakeFiles EuroJackCoin_GUI_autogen ^
    /XF CMakeCache.txt CMakeCache.txt.prev Makefile cmake_install.cmake *.manifest *.dat nazwa_uzytkownika.txt jezyk.txt qrc_translations_qt5.cpp translations_qt5.qrc translations_qt5.qrc.depends

if errorlevel 8 (
    echo.
    echo ==========================================
    echo   BLAD KOPIOWANIA robocopy - przerywam
    echo ==========================================
    echo.
    pause
    cmd /k
)

REM ==================================================
REM 4. KOMPILACJA INSTALATORA (Inno Setup)
REM ==================================================
echo.
echo [4/4] Budowanie instalatora (Inno Setup)...
cd /d "%~dp0"
"%ISCC%" instalator_win7.iss

if errorlevel 1 (
    echo.
    echo ==========================================
    echo   BLAD KOMPILACJI INSTALATORA - przerywam
    echo ==========================================
    echo.
    pause
    cmd /k
)

echo.
echo ==========================================
echo   GOTOWE: %DYSTRYBUCJA%\EuropaJoveCoin_Setup_Win7_%WERSJA%.exe
echo ==========================================
echo.

cmd /k
