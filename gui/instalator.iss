; Skrypt instalatora EuroJackCoin GUI (Inno Setup)
; Buduje instalator z gotowego folderu dystrybucyjnego (patrz aktualizuj.bat / windeployqt)

#define MyAppName "EuropaJoveCoin"
; Przejscie na nowy folder i przeniesienie portfela: patrz przenosiny.iss.
#define StaraNazwa "EuroJackCoin"
#define KluczOdinstalowania "{8F2C6C2E-5B7A-4B7D-9B3C-EUROJACKCOIN}}_is1"
#define StaryFolder "EuroJackCoin"
#define NowyFolder "EuropaJoveCoin"
#include "wersja.iss"
#define MyAppExeName "EuroJackCoin_GUI.exe"
#define MySourceDir "dystrybucja\EuroJackCoin_GUI"

[Setup]
AppId={{8F2C6C2E-5B7A-4B7D-9B3C-EUROJACKCOIN}}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
; CELOWO nie {autopf} (Program Files) - program zapisuje blockchain.dat/
; moj_portfel.dat/wezly.dat WZGLEDEM folderu .exe (jak portable app), a
; Program Files jest chroniony przed zapisem dla zwyklego uzytkownika. Zapis
; albo by sie nie udal, albo zostalby po cichu przekierowany do ukrytego
; VirtualStore (UAC virtualization) - w obu przypadkach wygladaloby to jak
; "znikajace" wykopane monety.
DefaultDirName={code:DomyslnyFolder}
SetupIconFile=obrazy\ikona.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UsePreviousGroup=no
PrivilegesRequired=lowest
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; Zawsze pokazuj strone wyboru katalogu instalacji. Propozycje wylicza
; DomyslnyFolder (przenosiny.iss) - uzytkownik moze ja zmienic; portfel
; ze starej instalacji jest kopiowany do wybranego folderu.
DisableDirPage=no
UsePreviousAppDir=no
OutputDir=dystrybucja
OutputBaseFilename=EuropaJoveCoin_Setup_{#MyAppVersion}
Compression=lzma
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Dane portfela/lancucha (*.dat) NIE sa czescia instalatora - pierwsza instalacja
; startuje z nowym portfelem, a aktualizacja zostawia istniejacy.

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
Source: "{#MySourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
; Licencja programu i informacje o bibliotekach zewnetrznych (libsodium, Qt, ...) - zawsze razem z programem.
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Uruchom {#MyAppName} teraz"; Flags: nowait postinstall skipifsilent

#include "przenosiny.iss"
