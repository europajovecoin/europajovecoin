; Skrypt instalatora EuroJackCoin GUI dla Windows 7+ (Inno Setup)
; Wersja zbudowana z Qt5.15 (32-bit) + kompilator MinGW/GCC (NIE MSVC!) -
; w przeciwienstwie do glownego instalatora (Qt6+MSVC, wymaga Windows 10+),
; ta dziala tez na starszych systemach. MinGW zostal uzyty celowo zamiast
; MSVC, bo lokalny MSVC ("Visual Studio 18") jest zbyt nowy i produkuje
; pliki niekompatybilne z Windows 7 (patrz historia zmian w git -
; probowano najpierw MSVC ze statycznym linkowaniem CRT, potem osobnego
; kompilatora VS2019 - oba podejscia zawiodly z roznych powodow). GCC/MinGW
; nie ma tego problemu w ogole - zero zaleznosci od jakiegokolwiek
; redystrybutora Microsoftu (tylko zwykle DLL-e MinGW, dolaczone tutaj).
; Buduje sie z gotowego folderu dystrybucyjnego (patrz zbuduj_instalator_win7.bat)

#define MyAppName "EuroJackCoin"
#define MyAppDisplayName "EuropaJoveCoin (Win7)"
#define StaraNazwa "EuroJackCoin (Win7)"
#define KluczOdinstalowania "{8F2C6C2E-5B7A-4B7D-9B3C-EUROJACKCOINW7}}_is1"
#define StaryFolder "EuroJackCoin_Win7"
#define NowyFolder "EuropaJoveCoin_Win7"
#include "wersja.iss"
#define MyAppExeName "EuroJackCoin_GUI.exe"
#define MySourceDir "dystrybucja\EuroJackCoin_GUI_Win7_x86"

[Setup]
; CELOWO inny AppId niz glowny instalator (Qt6) - to osobna, rownolegla
; wersja aplikacji (inna architektura/Qt), nie aktualizacja tej samej.
AppId={{8F2C6C2E-5B7A-4B7D-9B3C-EUROJACKCOINW7}}
AppName={#MyAppDisplayName}
AppVersion={#MyAppVersion}
; CELOWO nie {autopf} (Program Files) - program zapisuje blockchain.dat/
; moj_portfel.dat/wezly.dat WZGLEDEM folderu .exe (jak portable app), a
; Program Files jest chroniony przed zapisem dla zwyklego uzytkownika. Zapis
; albo by sie nie udal, albo zostalby po cichu przekierowany do ukrytego
; VirtualStore (UAC virtualization) - w obu przypadkach wygladaloby to jak
; "znikajace" wykopane monety.
; Inny katalog domyslny i inna grupa Menu Start niz glowny (Qt6) instalator -
; zeby obie wersje mogly bezpiecznie wspolistniec na tym samym komputerze
; (np. do testow) bez nadpisywania sie nawzajem.
DefaultDirName={code:DomyslnyFolder}
SetupIconFile=obrazy\ikona.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UsePreviousGroup=no
PrivilegesRequired=lowest
DefaultGroupName={#MyAppDisplayName}
DisableProgramGroupPage=yes
; Zawsze pokazuj strone wyboru katalogu instalacji. Propozycje wylicza
; DomyslnyFolder (przenosiny.iss) - uzytkownik moze ja zmienic; portfel
; ze starej instalacji jest kopiowany do wybranego folderu.
DisableDirPage=no
UsePreviousAppDir=no
OutputDir=dystrybucja
OutputBaseFilename=EuropaJoveCoin_Setup_Win7_{#MyAppVersion}
Compression=lzma
SolidCompression=yes
WizardStyle=modern
; CELOWO brak ArchitecturesAllowed/ArchitecturesInstallIn64BitMode - build
; jest 32-bit, ma dzialac na KAZDEJ architekturze (x86 i x64), w tym na
; 32-bitowym Windows 7, gdzie x64compatible by go zablokowalo.
; Dane portfela/lancucha (*.dat) NIE sa czescia instalatora - kazda instalacja
; startuje z czystym, nowym portfelem, tak jak swiezo skopiowany folder.

[Languages]
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl"

[Tasks]
Name: "desktopicon"; Description: "Utworz skrot na pulpicie"; GroupDescription: "Dodatkowe skroty:"

; Od wersji 0.21 instalator NIE kasuje danych z poprzedniej instalacji (portfel,
; lancuch, wezly, ustawienia) - aktualizacja programu zachowuje portfel i monety.
; Wczesniej [InstallDelete] usuwal moj_portfel.dat i kazda reinstalacja zaczynala
; od nowego, pustego portfela (do odzyskania tylko z 12 slow).

; Skroty pod stara nazwa (z poprzednich wersji) - zastepuja je nowe z [Icons].
[InstallDelete]
Type: files; Name: "{autodesktop}\{#StaraNazwa}.lnk"
Type: files; Name: "{autoprograms}\{#StaraNazwa}\{#StaraNazwa}.lnk"
Type: dirifempty; Name: "{autoprograms}\{#StaraNazwa}"

[Files]
; Wszystko potrzebne (w tym DLL-e MinGW: libgcc_s_dw2-1.dll, libstdc++-6.dll,
; libwinpthread-1.dll) jest juz w folderze dystrybucyjnym - brak zaleznosci
; od jakiegokolwiek redystrybutora Microsoftu, wiec nie ma nic wiecej do
; dolaczenia poza samym folderem.
Source: "{#MySourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
; Licencja programu i informacje o bibliotekach zewnetrznych (libsodium, Qt, MinGW) - zawsze razem z programem.
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppDisplayName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#MyAppDisplayName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Uruchom {#MyAppDisplayName} teraz"; Flags: nowait postinstall skipifsilent

#include "przenosiny.iss"
