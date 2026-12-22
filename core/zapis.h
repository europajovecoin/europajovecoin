#pragma once
#include <string>
#include <vector>
#include "blockchain.h"

// Zamienia caly lancuch na jeden tekst w naszym formacie — uzywane zarowno do
// zapisu na dysk, jak i do wyslania przez siec (jeden format, jedno miejsce prawdy).
std::string serializujLancuch(const Blockchain& lancuch);

// Odtwarza lancuch z tekstu wyprodukowanego przez serializujLancuch(). Zwraca
// false jesli tekst jest pusty/uszkodzony/w starym formacie — lancuch zostaje
// wtedy bez zmian.
bool deserializujLancuch(Blockchain& lancuch, const std::string& dane);

// Zapisuje caly lancuch do pliku tekstowego (nadpisuje plik). Zwraca false,
// jesli nie udalo sie otworzyc pliku do zapisu.
bool zapiszLancuch(const Blockchain& lancuch, const std::string& nazwaPliku);

// Ile razy w tym procesie udal sie zapis lancucha (zapiszLancuch). Kopanie sprawdza
// go w trakcie pracy: gdy wzrosl, lancuch zmienil sie (np. przyszedl blok z sieci)
// i trzeba zaczac kopac od nowa na nowym szczycie.
unsigned long long licznikZapisowLancucha();

// Wczytuje lancuch z pliku i podmienia nim zawartosc podanego Blockchaina.
// Zwraca false, jesli plik nie istnieje lub jest pusty/uszkodzony — wtedy
// Blockchain zostaje bez zmian (np. z domyslnym blokiem genezyjskim).
bool wczytajLancuch(Blockchain& lancuch, const std::string& nazwaPliku);

// --- Fragmenty lancucha (do wysylania/odbierania SAMYCH BRAKUJACYCH blokow) ---

// Zapisuje `ile` blokow zaczynajac od pozycji `od` (ten sam format co
// serializujLancuch - ktory jest po prostu wywolaniem tego dla calego lancucha).
// Zbyt duze `od`/`ile` sa bezpiecznie obcinane do rozmiaru wektora.
std::string serializujBloki(const std::vector<Blok>& bloki, size_t od, size_t ile);

// Odczytuje bloki z tekstu w formacie serializujBloki/serializujLancuch.
// Zwraca false tylko przy uszkodzonych danych (wyjatek przy odczycie liczb);
// pusty wynik (zero blokow) to nie blad - wolajacy sam sprawdza liczbe blokow.
// UWAGA: urwany na koncu blok jest po cichu pomijany - przy odbiorze z sieci
// wolajacy powinien porownac liczbe odczytanych blokow z zadeklarowana.
// maksBlokow: gorny limit liczby blokow (dla danych z sieci = liczba zadeklarowana w ramce;
// bez niego ramka pelna pustych linii rozrastala sie ponad 30-krotnie w pamieci). Domyslnie bez limitu
// (wczytywanie wlasnego pliku lancucha).
//
// indeksPierwszego >= 0 = tryb SCISLY dla danych z SIECI (od 0.27): numeracja blokow ciagla od tej wartosci,
// hashe w poprawnym formacie, kolejne bloki powiazane (poprzedni = hash poprzedniego), kazda transakcja w
// poprawnym formacie (Transakcja::czyPoprawnyFormat) - przy pierwszym bledzie odrzucamy CALOSC od razu,
// zamiast najpierw zbudowac w pamieci tysiace pustych transakcji. Domyslnie -1 = tryb luzny (wlasny plik).
bool deserializujBloki(const std::string& dane, std::vector<Blok>& bloki, size_t maksBlokow = (size_t)-1,
                       long long indeksPierwszego = -1);

// Lista wyslanych, jeszcze niepotwierdzonych przelewow (od 0.26) - same podpisane przelewy,
// bez klucza prywatnego. Zapis atomowy; uszkodzony/nieistniejacy plik = pusta lista.
bool zapiszPrzelewyOczekujace(const std::vector<Transakcja>& przelewy, const std::string& nazwaPliku);
std::vector<Transakcja> wczytajPrzelewyOczekujace(const std::string& nazwaPliku);
