; Przejscie ze starej nazwy (EuroJackCoin) na EuropaJoveCoin i porzadki po starszych wersjach -
; wspolne dla obu instalatorow.
; Dane programu (portfel, lancuch, ustawienia) leza w folderze programu, wiec instalator daje
; nowy folder i KOPIUJE do niego dane ze starego. Niczego w nowym nie nadpisuje.
; Porzadki (od 0.36): usuwane sa tylko PLIKI PROGRAMU ze starych kopii, ich skroty i martwe wpisy
; w "Zainstalowanych aplikacjach" - to, co uzytkownik zostawi zaznaczone. Portfele, lancuch
; i ustawienia (*.dat, *.txt) zostaja zawsze.
; Przed #include trzeba zdefiniowac: KluczOdinstalowania, StaryFolder, NowyFolder.

#define KluczGlowny "{8F2C6C2E-5B7A-4B7D-9B3C-EUROJACKCOIN}}_is1"
#define KluczWin7 "{8F2C6C2E-5B7A-4B7D-9B3C-EUROJACKCOINW7}}_is1"

[Code]
const
  SciezkaWpisow = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\';
  PlikProgramu = 'EuroJackCoin_GUI.exe';

var
  Znalezione: TStringList;      // foldery z programem albo portfelem
  Kandydaci: TStringList;       // rozne portfele, po jednym folderze
  Wybrany: String;              // portfel wskazany przez uzytkownika
  StronaPortfela: TInputOptionWizardPage;
  StronaPorzadkow: TInputOptionWizardPage;
  Smieci: TStringList;          // rownolegle do listy na stronie: F|folder, S|skrot, W|klucz
  SmieciDlaFolderu: String;

function MaPortfel(Folder: String): Boolean;
begin
  Result := (Folder <> '') and FileExists(AddBackslash(Folder) + 'moj_portfel.dat');
end;

function MaProgram(Folder: String): Boolean;
begin
  Result := (Folder <> '') and FileExists(AddBackslash(Folder) + PlikProgramu);
end;

// Kopia zalozona przez instalator (a nie np. folder kompilacji u programisty).
function MaOdinstalator(Folder: String): Boolean;
var
  Szukaj: TFindRec;
begin
  Result := FindFirst(AddBackslash(Folder) + 'unins*.exe', Szukaj);
  if Result then
    FindClose(Szukaj);
end;

function FolderZWpisu(Klucz: String): String;
begin
  if not RegQueryStringValue(HKCU, SciezkaWpisow + Klucz, 'Inno Setup: App Path', Result) then
    Result := '';
  Result := RemoveBackslash(Result);
end;

// Wpis drugiej odmiany instalatora (glowna <-> Win7).
function InnyKlucz(): String;
begin
  if CompareText('{#KluczOdinstalowania}', '{#KluczGlowny}') = 0 then
    Result := '{#KluczWin7}'
  else
    Result := '{#KluczGlowny}';
end;

function CelSkrotu(Plik: String): String;
var
  Powloka, Skrot: Variant;
begin
  Result := '';
  try
    Powloka := CreateOleObject('WScript.Shell');
    Skrot := Powloka.CreateShortcut(Plik);
    Result := Skrot.TargetPath;
  except
    Log('Nie odczytano skrotu: ' + Plik);
  end;
end;

// Skroty do naszego programu w folderze (i opcjonalnie jeden poziom nizej).
procedure ZbierzSkroty(Folder: String; Glebiej: Boolean; Lista: TStringList);
var
  Szukaj: TFindRec;
  P: String;
begin
  if FindFirst(AddBackslash(Folder) + '*', Szukaj) then
  try
    repeat
      if (Szukaj.Name <> '.') and (Szukaj.Name <> '..') then
      begin
        P := AddBackslash(Folder) + Szukaj.Name;
        if Szukaj.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0 then
        begin
          if Glebiej then
            ZbierzSkroty(P, False, Lista);
        end
        else if (CompareText(ExtractFileExt(P), '.lnk') = 0) and
            (CompareText(ExtractFileName(CelSkrotu(P)), PlikProgramu) = 0) and (Lista.IndexOf(P) < 0) then
          Lista.Add(P);
      end;
    until not FindNext(Szukaj);
  finally
    FindClose(Szukaj);
  end;
end;

procedure SkrotyProgramu(Lista: TStringList);
begin
  ZbierzSkroty(ExpandConstant('{autodesktop}'), False, Lista);
  ZbierzSkroty(ExpandConstant('{autoprograms}'), True, Lista);
  ZbierzSkroty(ExpandConstant('{autostartup}'), False, Lista);
end;

procedure DodajFolder(Folder: String);
var
  I: Integer;
begin
  Folder := RemoveBackslash(Folder);
  if not (MaProgram(Folder) or MaPortfel(Folder)) then
    exit;
  for I := 0 to Znalezione.Count - 1 do
    if CompareText(Znalezione[I], Folder) = 0 then
      exit;
  Znalezione.Add(Folder);
end;

procedure DodajZPodfolderami(Folder: String);
var
  Szukaj: TFindRec;
begin
  DodajFolder(Folder);
  if FindFirst(AddBackslash(Folder) + '*', Szukaj) then
  try
    repeat
      if (Szukaj.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Szukaj.Name <> '.') and (Szukaj.Name <> '..') then
        DodajFolder(AddBackslash(Folder) + Szukaj.Name);
    until not FindNext(Szukaj);
  finally
    FindClose(Szukaj);
  end;
end;

// Szuka tylko tam, gdzie program mogl zostac zainstalowany: wpisy w rejestrze, cele skrotow
// i domyslne foldery. Kolejnosc = pierwszenstwo, gdy ten sam portfel jest w kilku miejscach.
procedure ZnajdzFoldery();
var
  Skroty: TStringList;
  I: Integer;
begin
  if Znalezione <> nil then
    exit;
  Znalezione := TStringList.Create;
  DodajFolder(FolderZWpisu('{#KluczOdinstalowania}'));
  Skroty := TStringList.Create;
  try
    SkrotyProgramu(Skroty);
    for I := 0 to Skroty.Count - 1 do
      DodajFolder(ExtractFileDir(CelSkrotu(Skroty[I])));
  finally
    Skroty.Free;
  end;
  DodajFolder(FolderZWpisu(InnyKlucz()));
  DodajZPodfolderami('C:\EuropaJoveCoin');
  DodajZPodfolderami('C:\EuroJackCoin');
  DodajZPodfolderami('C:\EuropaJoveCoin_Win7');
  DodajZPodfolderami('C:\EuroJackCoin_Win7');
end;

function PierwszaLinia(Plik: String): String;
var
  Linie: TArrayOfString;
begin
  Result := '';
  if FileExists(Plik) and LoadStringsFromFile(Plik, Linie) and (GetArrayLength(Linie) > 0) then
    Result := Trim(Linie[0]);
end;

// Pierwsza linia pliku portfela to jawny adres - po niej poznajemy, czy to ten sam portfel.
function AdresPortfela(Folder: String): String;
begin
  Result := PierwszaLinia(AddBackslash(Folder) + 'moj_portfel.dat');
end;

function TenSamPortfel(A, B: String): Boolean;
begin
  Result := (AdresPortfela(A) <> '') and (CompareText(AdresPortfela(A), AdresPortfela(B)) = 0);
end;

function Uzytkownik(Folder: String): String;
begin
  Result := PierwszaLinia(AddBackslash(Folder) + 'nazwa_uzytkownika.txt');
  if Result = '' then
    Result := '(bez nazwy)';
end;

// Rozne portfele: najpierw z folderow z programem, a gdy takich nie ma - z samych danych.
procedure ZbierzKandydatow();
var
  I, J, Proba: Integer;
  F: String;
  Jest: Boolean;
begin
  if Kandydaci <> nil then
    exit;
  ZnajdzFoldery();
  Kandydaci := TStringList.Create;
  for Proba := 1 to 2 do
    if Kandydaci.Count = 0 then
      for I := 0 to Znalezione.Count - 1 do
      begin
        F := Znalezione[I];
        if MaPortfel(F) and ((Proba = 2) or MaProgram(F)) then
        begin
          Jest := False;
          for J := 0 to Kandydaci.Count - 1 do
            if TenSamPortfel(Kandydaci[J], F) then
              Jest := True;
          if not Jest then
            Kandydaci.Add(F);
        end;
      end;
end;

// Portfel, ktory ma trafic do nowego folderu: wskazany przez uzytkownika, jedyny znaleziony,
// a przy kilku bez pytania (instalacja cicha) - z poprzedniej instalacji.
function PortfelZrodlo(): String;
begin
  Result := Wybrany;
  if Result <> '' then
    exit;
  ZbierzKandydatow();
  if Kandydaci.Count = 1 then
    Result := Kandydaci[0]
  else if Kandydaci.Count > 1 then
  begin
    Result := FolderZWpisu('{#KluczOdinstalowania}');
    if not MaPortfel(Result) then
      Result := 'C:\{#StaryFolder}';
    if not MaPortfel(Result) then
      Result := '';
  end;
end;

// Domyslny folder programu dla danych z folderu P: stara nazwa -> folder obok pod nowa nazwa,
// folder drugiej odmiany instalatora -> wlasny domyslny, inna nazwa -> zostaje.
function FolderDla(P: String): String;
var
  N: String;
begin
  N := Lowercase(ExtractFileName(P));
  if not MaPortfel(P) then
    Result := 'C:\{#NowyFolder}'
  else if N = Lowercase('{#StaryFolder}') then
    Result := AddBackslash(ExtractFilePath(P)) + '{#NowyFolder}'
  else if (N <> Lowercase('{#NowyFolder}')) and ((N = 'eurojackcoin') or (N = 'europajovecoin') or
      (N = 'eurojackcoin_win7') or (N = 'europajovecoin_win7')) then
    Result := 'C:\{#NowyFolder}'
  else
    Result := P;
end;

function DomyslnyFolder(Param: String): String;
begin
  Result := FolderDla(PortfelZrodlo());
end;

// Skad skopiowac dane; pusty napis = nie ma czego albo w nowym folderze jest juz portfel.
function FolderZrodlowy(): String;
var
  P, Cel: String;
begin
  Result := '';
  Cel := RemoveBackslash(ExpandConstant('{app}'));
  if MaPortfel(Cel) then
    exit;
  P := PortfelZrodlo();
  if MaPortfel(P) and (CompareText(P, Cel) <> 0) then
    Result := P;
end;

// Portfel, lancuch, wezly i ustawienia - bez plikow samego programu.
function ToPlikDanych(Nazwa: String): Boolean;
var
  N: String;
begin
  N := Lowercase(Nazwa);
  Result := (Pos('unins', N) <> 1) and
    ((ExtractFileExt(N) = '.dat') or (ExtractFileExt(N) = '.txt') or (Pos('portfel', N) > 0));
end;

function KopiujDane(Skad, Dokad: String): Boolean;
var
  Szukaj: TFindRec;
  Nazwy, Skopiowane: TStringList;
  I: Integer;
begin
  Nazwy := TStringList.Create;
  Skopiowane := TStringList.Create;
  try
    if FindFirst(AddBackslash(Skad) + '*', Szukaj) then
    try
      repeat
        if (Szukaj.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0) and ToPlikDanych(Szukaj.Name) and
           (CompareText(Szukaj.Name, 'moj_portfel.dat') <> 0) then
          Nazwy.Add(Szukaj.Name);
      until not FindNext(Szukaj);
    finally
      FindClose(Szukaj);
    end;
    // Portfel na koncu: przerwane kopiowanie nie zostawi w nowym folderze portfela,
    // wiec ponowne uruchomienie instalatora zrobi przenosiny jeszcze raz.
    Nazwy.Add('moj_portfel.dat');

    Result := ForceDirectories(Dokad);
    I := 0;
    while Result and (I < Nazwy.Count) do
    begin
      if not FileExists(AddBackslash(Dokad) + Nazwy[I]) then
      begin
        Result := CopyFile(AddBackslash(Skad) + Nazwy[I], AddBackslash(Dokad) + Nazwy[I], True);
        if Result then
          Skopiowane.Add(AddBackslash(Dokad) + Nazwy[I]);
      end;
      I := I + 1;
    end;

    // Nieudane: usun tylko to, co przed chwila sami skopiowalismy.
    if not Result then
      for I := 0 to Skopiowane.Count - 1 do
        DeleteFile(Skopiowane[I]);
  finally
    Nazwy.Free;
    Skopiowane.Free;
  end;
end;

// Wlaczony program trzyma blokade - nie da sie jej usunac, dopoki nie zostanie zamkniety.
function ProgramZamkniety(Folder: String): Boolean;
var
  Blokada: String;
begin
  Result := True;
  Blokada := AddBackslash(Folder) + 'eurojackcoin.lock';
  while Result and FileExists(Blokada) and not DeleteFile(Blokada) do
    Result := SuppressibleMsgBox('Program z folderu ' + Folder + ' jest wlaczony.' + #13#10 + #13#10 +
      'Zamknij go, a potem kliknij "Ponow probe".', mbError, MB_RETRYCANCEL, IDCANCEL) = IDRETRY;
end;

procedure DodajPozycje(Co, Opis: String; Zaznaczona: Boolean);
begin
  Smieci.Add(Co);
  StronaPorzadkow.Add(Opis);
  StronaPorzadkow.Values[Smieci.Count - 1] := Zaznaczona;
end;

// Lista pozostalosci zalezy od wybranego folderu, wiec powstaje po stronie wyboru folderu.
procedure ZbierzSmieci();
var
  I: Integer;
  F, Cel, Nazwa: String;
  Skroty: TStringList;
begin
  Cel := RemoveBackslash(WizardDirValue);
  if CompareText(Cel, SmieciDlaFolderu) = 0 then
    exit;
  SmieciDlaFolderu := Cel;
  Smieci.Clear;
  StronaPorzadkow.CheckListBox.Items.Clear;
  ZnajdzFoldery();

  // Druga odmiana (Win7 obok glownej) moze byc celowo - domyslnie odznaczona.
  for I := 0 to Znalezione.Count - 1 do
  begin
    F := Znalezione[I];
    if (CompareText(F, Cel) <> 0) and MaProgram(F) and MaOdinstalator(F) then
      DodajPozycje('F|' + F, 'Stara kopia programu i jej skroty - ' + F,
        CompareText(F, FolderZWpisu(InnyKlucz())) <> 0);
  end;

  Skroty := TStringList.Create;
  try
    SkrotyProgramu(Skroty);
    for I := 0 to Skroty.Count - 1 do
      if not FileExists(CelSkrotu(Skroty[I])) then
        DodajPozycje('S|' + Skroty[I], 'Skrot donikad - ' + ExtractFileName(Skroty[I]), True);
  finally
    Skroty.Free;
  end;

  if RegKeyExists(HKCU, SciezkaWpisow + InnyKlucz()) and not MaProgram(FolderZWpisu(InnyKlucz())) then
  begin
    if not RegQueryStringValue(HKCU, SciezkaWpisow + InnyKlucz(), 'DisplayName', Nazwa) then
      Nazwa := InnyKlucz();
    DodajPozycje('W|' + InnyKlucz(), 'Martwy wpis w Zainstalowanych aplikacjach - ' + Nazwa, True);
  end;
end;

// W instalacji cichej nic nie jest usuwane bez wyraznego /PORZADKI=1.
function DoUsuniecia(I: Integer): Boolean;
begin
  Result := StronaPorzadkow.Values[I] and
    (not WizardSilent() or (ExpandConstant('{param:PORZADKI|0}') = '1'));
end;

function TrescPozycji(I: Integer): String;
begin
  Result := Copy(Smieci[I], 3, Length(Smieci[I]));
end;

procedure UsunPliki(Folder, Maska: String);
var
  Szukaj: TFindRec;
begin
  if FindFirst(AddBackslash(Folder) + Maska, Szukaj) then
  try
    repeat
      if (Szukaj.Attributes and FILE_ATTRIBUTE_DIRECTORY = 0) and
         ((Pos('*', Maska) = 0) or (CompareText(ExtractFileExt(Szukaj.Name), ExtractFileExt(Maska)) = 0)) then
        if not DeleteFile(AddBackslash(Folder) + Szukaj.Name) then
          Log('Nie usunieto: ' + AddBackslash(Folder) + Szukaj.Name);
    until not FindNext(Szukaj);
  finally
    FindClose(Szukaj);
  end;
end;

// Tylko pliki programu. Portfel, lancuch i ustawienia zostaja; folder znika dopiero, gdy pusty.
procedure UsunKopieProgramu(Folder: String);
var
  Podfoldery: TStringList;
  I: Integer;
  P: String;
begin
  Log('Porzadki, stara kopia programu: ' + Folder);
  UsunPliki(Folder, PlikProgramu);
  // bez exe nie ruszamy bibliotek: program jest wlaczony albo cos go trzyma
  if MaProgram(Folder) then
    exit;
  UsunPliki(Folder, PlikProgramu + '.przed_bykiem');
  UsunPliki(Folder, 'byk.ico');
  UsunPliki(Folder, '*.dll');
  UsunPliki(Folder, '*.qm');
  UsunPliki(Folder, 'libEuroJackCoin_GUI.dll.a');
  UsunPliki(Folder, 'vc_redist.x64.exe');
  UsunPliki(Folder, 'LICENSE');
  UsunPliki(Folder, 'THIRD_PARTY_NOTICES.md');
  UsunPliki(Folder, 'unins*.exe');
  UsunPliki(Folder, 'unins*.dat');
  UsunPliki(Folder, 'unins*.msg');

  Podfoldery := TStringList.Create;
  try
    Podfoldery.CommaText := 'generic,iconengines,imageformats,networkinformation,platforms,styles,tls,translations';
    for I := 0 to Podfoldery.Count - 1 do
    begin
      P := AddBackslash(Folder) + Podfoldery[I];
      UsunPliki(P, '*.dll');
      UsunPliki(P, '*.qm');
      RemoveDir(P);
    end;
  finally
    Podfoldery.Free;
  end;
  RemoveDir(Folder);
end;

procedure UsunSkrot(Plik: String);
var
  Grupa: String;
begin
  Log('Porzadki, skrot: ' + Plik);
  DeleteFile(Plik);
  // pusta grupa w menu Start (nigdy sam pulpit, menu ani autostart)
  Grupa := ExtractFileDir(Plik);
  if (CompareText(ExtractFileDir(Grupa), RemoveBackslash(ExpandConstant('{autoprograms}'))) = 0) and
     (CompareText(Grupa, RemoveBackslash(ExpandConstant('{autostartup}'))) <> 0) then
    RemoveDir(Grupa);
end;

procedure Posprzataj();
var
  I, J: Integer;
  Cel, F, Znacznik: String;
  Skroty: TStringList;
begin
  Cel := RemoveBackslash(ExpandConstant('{app}'));
  // Znacznik w nowym folderze: jesli widac go w "starym", to ten sam folder pod inna sciezka.
  Znacznik := '~porzadki.tmp';
  if not SaveStringToFile(AddBackslash(Cel) + Znacznik, 'x', False) then
    exit;
  Skroty := TStringList.Create;
  try
    SkrotyProgramu(Skroty);
    for I := 0 to Smieci.Count - 1 do
      if DoUsuniecia(I) then
      begin
        F := TrescPozycji(I);
        if (Copy(Smieci[I], 1, 2) = 'F|') and not FileExists(AddBackslash(F) + Znacznik) then
        begin
          UsunKopieProgramu(F);
          for J := 0 to Skroty.Count - 1 do
            if (CompareText(ExtractFileDir(CelSkrotu(Skroty[J])), F) = 0) and not FileExists(CelSkrotu(Skroty[J])) then
              UsunSkrot(Skroty[J]);
          if (CompareText(FolderZWpisu(InnyKlucz()), F) = 0) and not MaProgram(F) then
            RegDeleteKeyIncludingSubkeys(HKCU, SciezkaWpisow + InnyKlucz());
        end
        else if Copy(Smieci[I], 1, 2) = 'S|' then
        begin
          // nowy skrot o tej samej nazwie juz prowadzi do programu - zostaje
          if FileExists(F) and not FileExists(CelSkrotu(F)) then
            UsunSkrot(F);
        end
        else if Copy(Smieci[I], 1, 2) = 'W|' then
        begin
          Log('Porzadki, martwy wpis: ' + F);
          RegDeleteKeyIncludingSubkeys(HKCU, SciezkaWpisow + F);
        end;
      end;
  finally
    Skroty.Free;
    DeleteFile(AddBackslash(Cel) + Znacznik);
  end;
end;

procedure InitializeWizard();
var
  I: Integer;
begin
  Smieci := TStringList.Create;
  ZbierzKandydatow();
  Log('Rozne portfele: ' + IntToStr(Kandydaci.Count));
  if (Kandydaci.Count > 1) and not WizardSilent() then
  begin
    StronaPortfela := CreateInputOptionPage(wpWelcome, 'Ktory portfel jest Twoj?',
      'Na tym komputerze sa rozne portfele.',
      'Zaznacz ten, ktorego uzywasz. Pozostale zostana na dysku bez zmian.', True, True);
    for I := 0 to Kandydaci.Count - 1 do
      StronaPortfela.Add(Uzytkownik(Kandydaci[I]) + '  -  ' + Kandydaci[I] +
        '  (adres ' + Copy(AdresPortfela(Kandydaci[I]), 1, 8) + '...)');
  end;
  StronaPorzadkow := CreateInputOptionPage(wpSelectDir, 'Porzadki po starszych wersjach',
    'Znalezione pozostalosci po wczesniejszych instalacjach.',
    'Zaznaczone zostana usuniete. Portfele, lancuch i ustawienia zostaja zawsze.', False, True);
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if PageID = StronaPorzadkow.ID then
  begin
    ZbierzSmieci();
    Result := Smieci.Count = 0;
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Cel: String;
begin
  Result := True;
  if (StronaPortfela <> nil) and (CurPageID = StronaPortfela.ID) then
  begin
    if StronaPortfela.SelectedValueIndex < 0 then
    begin
      MsgBox('Zaznacz swoj portfel.', mbInformation, MB_OK);
      Result := False;
    end
    else
    begin
      Wybrany := Kandydaci[StronaPortfela.SelectedValueIndex];
      if ExpandConstant('{param:DIR|}') = '' then
        WizardForm.DirEdit.Text := FolderDla(Wybrany);
    end;
  end
  else if (CurPageID = wpSelectDir) and (Wybrany <> '') then
  begin
    Cel := RemoveBackslash(WizardDirValue);
    if MaPortfel(Cel) and not TenSamPortfel(Cel, Wybrany) then
    begin
      MsgBox('W tym folderze jest inny portfel (uzytkownik ' + Uzytkownik(Cel) + ').' + #13#10 + #13#10 +
        'Instalator go nie nadpisze, wiec program otwieralby wlasnie ten portfel. Wybierz inny folder.',
        mbError, MB_OK);
      Result := False;
    end;
  end;
end;

// Wywolywane przed instalacja plikow i przed usunieciem starych skrotow: blad = nic sie nie zmienia.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Skad: String;
  I: Integer;
  Zamkniete: Boolean;
begin
  Result := '';
  ZbierzSmieci();
  Skad := FolderZrodlowy();

  // Zamkniete musza byc: folder, z ktorego kopiujemy, i kopie do usuniecia.
  Zamkniete := True;
  if Skad <> '' then
    Zamkniete := ProgramZamkniety(Skad);
  for I := 0 to Smieci.Count - 1 do
    if Zamkniete and (Copy(Smieci[I], 1, 2) = 'F|') and DoUsuniecia(I) then
      Zamkniete := ProgramZamkniety(TrescPozycji(I));
  if not Zamkniete then
  begin
    Result := 'Instalacja przerwana: najpierw zamknij stary program. Nic nie zostalo zmienione.';
    exit;
  end;

  if (Skad <> '') and not KopiujDane(Skad, ExpandConstant('{app}')) then
    Result := 'Nie udalo sie skopiowac portfela z folderu ' + Skad + '. Nic nie zostalo zmienione. ' +
      'Zamknij programy, ktore moga uzywac tego folderu, i uruchom instalator ponownie.';
end;

// Porzadki dopiero po udanej instalacji nowej wersji.
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    Posprzataj();
end;
