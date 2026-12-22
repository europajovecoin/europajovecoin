#pragma once
#include <QString>

// Zapis/odczyt prostych ustawien aplikacji (jezyk, nazwa uzytkownika) w
// plikach tekstowych w katalogu roboczym programu.

struct Jezyk {
    const char* kod;      // np. "en_US" - nazwa pliku .qm bez rozszerzenia
    const char* etykieta; // flaga + nazwa jezyka we WLASNYM jezyku
};

// "pl_PL" jako pierwszy = domyslny (i jezyk zrodlowy - nie potrzebuje
// pliku tlumaczenia, teksty w kodzie sa juz po polsku).
extern const Jezyk DOSTEPNE_JEZYKI[6];

QString wczytajZapisanyJezyk();
void zapiszJezyk(const QString& kod);

QString wczytajZapisanaNazwe();
void zapiszNazwe(const QString& nazwa);

// "Pokaz mnie w sieci" (od 0.23): domyslnie wylaczone.
bool wczytajWidocznoscWSieci();
void zapiszWidocznoscWSieci(bool widoczny);

// "Oglaszaj moj adres IP w sieci" (od 0.28): domyslnie wylaczone.
bool wczytajOglaszanieAdresu();
void zapiszOglaszanieAdresu(bool oglaszac);
