@echo off
chcp 65001 >nul
cls
setlocal EnableDelayedExpansion

title EUROJACKCOIN GUI - BUDOWANIE INSTALATORA

echo ==========================================
echo   EUROJACKCOIN GUI - INSTALATOR (Release)
echo ==========================================
echo.

set RELEASE_BUILD=%~dp0build\Desktop_Qt_6_11_1_MSVC2022_64bit_Release
set DYSTRYBUCJA=%~dp0dystrybucja
set DYSTRYBUCJA_GUI=%DYSTRYBUCJA%\EuroJackCoin_GUI
set VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat
set JOM=C:\Qt\Tools\QtCreator\bin\jom
set CMAKE=C:\Qt\Tools\CMake_64\bin\cmake.exe
set WINDEPLOYQT=C:\Qt\6.11.1\msvc2022_64\bin\windeployqt.exe
set ISCC=C:\Program Files\Inno Setup 7\ISCC.exe
set EXE=%RELEASE_BUILD%\EuroJackCoin_GUI.exe

:: Wersja z wersja.iss - instalator zapisuje sie jako EuropaJoveCoin_Setup_WERSJA.exe
:: i NIE nadpisuje starszych kompilacji. Stop, jesli ta wersja juz istnieje.
for /f "tokens=3" %%v in ('findstr /b "#define" "%~dp0wersja.iss"') do set WERSJA=%%~v
if exist "%DYSTRYBUCJA%\EuropaJoveCoin_Setup_%WERSJA%.exe" goto juz_istnieje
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

call "%VCVARS%" >nul
set "PATH=%JOM%;%PATH%"

:: ==================================================
:: 1. KOMPILACJA RELEASE
:: ==================================================
echo [1/4] Kompilacja Release...
if not exist "%RELEASE_BUILD%" mkdir "%RELEASE_BUILD%"
cd /d "%RELEASE_BUILD%"
if not exist CMakeCache.txt (
    "%CMAKE%" -G "NMake Makefiles" -DCMAKE_PREFIX_PATH=C:\Qt\6.11.1\msvc2022_64 -DCMAKE_BUILD_TYPE=Release ..\..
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

:: ==================================================
:: 2. ZBIERANIE DLL-EK QT (windeployqt)
:: ==================================================
echo.
echo [2/4] Zbieranie bibliotek Qt (windeployqt)...
"%WINDEPLOYQT%" --release "%EXE%"

if errorlevel 1 (
    echo.
    echo ==========================================
    echo   BLAD windeployqt - przerywam
    echo ==========================================
    echo.
    pause
    cmd /k
)

:: ==================================================
:: 3. PAKOWANIE DO CZYSTEGO FOLDERU DYSTRYBUCYJNEGO
:: ==================================================
echo.
echo [3/4] Pakowanie do folderu dystrybucyjnego...
if exist "%DYSTRYBUCJA_GUI%" rmdir /S /Q "%DYSTRYBUCJA_GUI%"

robocopy "%RELEASE_BUILD%" "%DYSTRYBUCJA_GUI%" /E ^
    /XD CMakeFiles EuroJackCoin_GUI_autogen .lupdate .qt ^
    /XF CMakeCache.txt CMakeCache.txt.prev Makefile cmake_install.cmake *.manifest *.dat nazwa_uzytkownika.txt jezyk.txt

if errorlevel 8 (
    echo.
    echo ==========================================
    echo   BLAD KOPIOWANIA robocopy - przerywam
    echo ==========================================
    echo.
    pause
    cmd /k
)

:: ==================================================
:: 4. KOMPILACJA INSTALATORA (Inno Setup)
:: ==================================================
echo.
echo [4/4] Budowanie instalatora (Inno Setup)...
cd /d "%~dp0"
"%ISCC%" instalator.iss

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
echo   GOTOWE: %DYSTRYBUCJA%\EuropaJoveCoin_Setup_%WERSJA%.exe
echo ==========================================
echo.

cmd /k
