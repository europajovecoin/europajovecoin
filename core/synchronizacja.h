#pragma once
#include <string>
#include <functional>
#include <mutex>
#include <memory>
#include <vector>
#include "blockchain.h"
#include "transakcja.h"
#include "wezly.h"

// Laczy sie z wezlem pod adresIp:port i synchronizuje z nim lancuch (protokol EJC4,
// patrz synchronizujZWezlem nizej): pobiera brakujace bloki albo wysyla mu nasze -
// zaleznie od tego, czyj lancuch ma wiecej pracy. Przy okazji wymienia z nim listy
// znanych wezlow (peer exchange) - dzieki temu wystarczy znac JEDEN wezel w danej
// sieci, zeby przez niego poznac reszte. Dziala tez za NAT-em/CGNAT (polaczenie
// wychodzace). Zwraca false w razie bledu.
// `lancuch` - nieuzywany (zrodlem prawdy jest plik `plikLancucha`), zostal dla zgodnosci.
// `mojPort` (opcjonalny) - port, na ktorym SAM nasluchuje wywolujacy, jesli
// akurat wiadomo. Uzywany do odfiltrowania siebie samego z listy wezlow
// otrzymanej w odpowiedzi. -1 = nieznany, brak filtrowania.
// `plikLancucha` - wymagany (pusty = nic nie robi, zwraca false).
bool wyslijLancuchDoWezla(const Blockchain& lancuch, const std::string& adresIp, int port,
                           const std::string& plikWezlow, int mojPort = -1,
                           const std::string& plikLancucha = "", const std::string& kluczWlasciciela = "");

// Wynik rozgloszenia: ile z probowanych wezlow faktycznie odpowiedzialo
// (sukcesy) na tle wszystkich znanych wezlow (wszystkie).
struct WynikRozgloszenia {
    int sukcesy = 0;
    int wszystkie = 0;
};

// Rozglasza (synchronizuje) nasz lancuch do wszystkich wezlow z pliku znanych wezlow.
// Uzywane zarowno po wykopaniu wlasnego bloku, jak i jako "relay" po przyjeciu
// lancucha odebranego od kogos innego - dzieki temu informacja rozlewa sie po
// calej sieci, nawet jesli zaden pojedynczy wezel nie zna wszystkich innych.
WynikRozgloszenia rozglosDoZnanychWezlow(const Blockchain& lancuch, const std::string& plikWezlow, int mojPort = -1,
                                          const std::string& plikLancucha = "", const std::string& kluczWlasciciela = "");

// Nasluchuje na porcie W PETLI (obsluguje wiele przychodzacych polaczen po
// kolei), az `czyPrzerwac()` zwroci true. Odebrane bloki sa walidowane i
// przyjmowane, jesli tworza POPRAWNY lancuch z WIEKSZA praca niz nasz. Po kazdym
// przyjeciu automatycznie przekazuje go dalej (relay) do wlasnych znanych wezlow.
// `naGotowosc` (opcjonalny) - patrz opis w siec.h::nasluchujWPetli.
// `kluczWlasciciela` - nieuzywany od sieci nr 2 (zostal dla zgodnosci wywolan).
void nasluchujIPrzyjmujLancuchyWPetli(Blockchain& mojLancuch, int port, const std::string& plikLancucha,
                                       const std::string& plikWezlow, const std::function<bool()>& czyPrzerwac,
                                       const std::function<void(bool)>& naGotowosc = nullptr,
                                       const std::string& kluczWlasciciela = "");

// --- Automatyczne wykrywanie wezlow w sieci lokalnej (LAN) ---
// Dziala TYLKO w tej samej sieci lokalnej (broadcast nie przechodzi przez
// internet). Do polaczen miedzy roznymi sieciami/przez internet sluzy
// wymiana wezlow "przy okazji" synchronizacji - wystarczy znac jeden wezel wejsciowy.

// Losowy identyfikator tej sesji programu - do odrozniania wlasnych ogloszen
// od cudzych (zeby program nie dodal sam siebie do znanych wezlow).
std::string generujIdSesji();

// Rozglasza w sieci lokalnej "tu jestem, moj port TCP to X, moj klucz
// publiczny to Y, nazywam sie Z". Wywolywac cyklicznie (np. co kilka sekund).
bool rozgloszObecnoscWSieciLokalnej(int mojTcpPort, const std::string& idSesji,
                                      const std::string& mojKluczPubliczny = "",
                                      const std::string& mojaNazwaUzytkownika = "");

// Nasluchuje ogloszen obecnosci W PETLI (az czyPrzerwac() zwroci true) i
// automatycznie dopisuje nowo wykryte wezly do pliku znanych wezlow.
// `naNowyWezel` (opcjonalny) jest wywolywany dla kazdego faktycznie NOWEGO wezla.
void nasluchujObecnosciWPetli(int mojTcpPort, const std::string& idSesji, const std::string& plikWezlow,
                               const std::function<bool()>& czyPrzerwac,
                               const std::function<void(const std::string& ip, int port)>& naNowyWezel = nullptr);

// Mutex chroniacy WSZYSTKIE odczyty/zapisy pliku lancucha wykonywane przez
// funkcje w tym module. Kopanie i nasluch sieciowy dzialaja na osobnych watkach
// i oba czytaja/nadpisuja ten sam plik - bez wspolnego zamka moglyby sie scigac.
std::mutex& mutexPlikuLancucha();

// --- Kopanie ---
enum class WynikKopania {
    Wykopano,             // blok dopisany do lancucha i zapisany w pliku
    Przerwano,            // czyPrzerwac() zwrocilo true
    TransakcjaNiemozliwa, // nadawca dodatkowych transakcji nie ma juz dosc srodkow na szczycie lancucha
    BladZapisu            // nie udalo sie zapisac pliku lancucha
};

// Kopie JEDEN blok na szczycie lancucha z `plikLancucha` (nagroda dla kluczKopiacego
// + dodatkowe transakcje, np. przelew) i zapisuje go. Wlasciwe kopanie dziala BEZ
// zamka pliku, wiec siec w tym czasie normalnie przyjmuje bloki; gdy lancuch sie
// zmieni (przyszedl blok z sieci), kopanie zaczyna sie od nowa na nowym szczycie -
// takze z tymi samymi dodatkowymi transakcjami (przelew nie przepada).
// Wraca dopiero z wynikiem - przy trudnosci sieci zwykle po ok. minucie.
// `wynik` (opcjonalny) dostaje lancuch po dopisaniu bloku.
WynikKopania wykopBlok(const std::string& kluczKopiacego, const std::string& plikLancucha,
                       const std::vector<Transakcja>& dodatkoweTransakcje,
                       const std::function<bool()>& czyPrzerwac,
                       Blockchain* wynik = nullptr);

// --- Przelewy oczekujace na potwierdzenie (od 0.26) ---
// Ile blokow lacznie z tym, w ktorym jest przelew, lezy na nim (0 = przelewu nie ma w lancuchu,
// np. jego blok przegral z cudzym i zostal osierocony).
int potwierdzeniaPrzelewu(const Blockchain& lancuch, const Transakcja& przelew);
// Te z `oczekujace`, ktorych nie ma w lancuchu i ktore razem da sie dolaczyc do nastepnego
// bloku (wystarczy srodkow) - do ponownego wlozenia do kopanego bloku. Ten sam podpisany przelew
// (ten sam id), wiec nie da sie go "wydac dwa razy".
std::vector<Transakcja> przelewyDoPonownegoDolaczenia(const Blockchain& lancuch,
                                                     const std::vector<Transakcja>& oczekujace);

// Usuwa z pliku znanych wezlow wszystkie stare wpisy wskazujace na SAMEGO
// SIEBIE. Wolac po udanym starcie nasluchu, kiedy znamy juz na pewno
// mojPort. Zwraca liczbe usunietych wpisow.
int wyczyscWlasneWezly(const std::string& plikWezlow, int mojPort);

// --- Synchronizacja PRZYROSTOWA (protokol "EJC4") ---
// Wymienia tylko BRAKUJACE bloki:
//  - drugi wezel ma lancuch z wieksza praca -> pobieramy po wspolnym bloku (porcjami,
//    w jednym polaczeniu WYCHODZACYM - dziala tez za NAT/CGNAT),
//  - to MY mamy lancuch z wieksza praca -> wysylamy mu nasze bloki po wspolnym.
// Zawsze czyta i zapisuje lancuch przez `plikLancucha` (zrodlo prawdy), kazdy
// przyjmowany lancuch przechodzi pelna walidacje. Dodatkowo wymienia listy znanych wezlow.
enum class WynikSynchronizacji {
    NieOsiagalny,   // nie udalo sie polaczyc / wymienic danych
    StaryProtokol,  // wezel odpowiada, ale nie zna EJC4 (stary program z sieci nr 1)
    InnaSiec,       // wezel ma inna geneze - lancuchy sie nie zgadzaja, nic nie wymieniamy
    Zsynchronizowano // wymiana przebiegla (niezaleznie od tego, czy cokolwiek sie zmienilo)
};

WynikSynchronizacji synchronizujZWezlem(const std::string& adresIp, int port,
                                         const std::string& plikLancucha, const std::string& plikWezlow,
                                         int mojPort = -1, const std::string& kluczWlasciciela = "");

// --- Pieczatka automatyczna (od 0.35, patrz konfiguracja.h) ---
struct Pieczatka {
    long long wysokosc = 0;
    std::string hash;
};
// false = brak pieczatki (albo plik uszkodzony lub z innej sieci).
bool wczytajPieczatke(const std::string& plikLancucha, Pieczatka& pieczatka);
// Pieczetuje blok lezacy GLEBOKOSC_PIECZATKI pod szczytem NASZEGO lancucha bez pytania nikogo - dla seeda.
// Program na komputerze pieczetuje w synchronizujZWezlem, po potwierdzeniu przez wbudowany seed.
void postawPieczatke(const std::string& plikLancucha);

// WERSJE PROTOKOLU: kazda ramka zaczyna sie znacznikiem wersji w osobnej linii.
//   "EJC3" i wczesniejsze - siec nr 1 (do wersji 0.15), ignorowane
//   "EJC4"  - siec nr 2 (od wersji 0.20): STAN / ODP / BLOKI z praca lancucha

// --- Lista obecnosci "Ludzie w sieci" (od 0.23, wiadomosc OBECNOSC) ---
// Program co minute zglasza sie seedowi: "jestem (losowy numer sesji)". Kto zaznaczyl
// "Pokaz mnie w sieci", dolacza pseudonim i adres portfela (klucz publiczny). Seed
// pamieta zgloszenia z ostatnich 10 minut i odsyla: ile wezlow jest online + liste
// WIDOCZNYCH (pseudonim + adres portfela). Adresow IP nikt nie dostaje.
// Starsze programy/seedy nie znaja tej wiadomosci - ignoruja ja (pusta odpowiedz).
struct ObecnyWezel {
    std::string kluczPubliczny;
    std::string nazwa;
    long long sekundTemu = 0;
};
struct ListaObecnych {
    int online = 0;                    // wszystkie aktywne wezly (takze niewidoczne)
    std::vector<ObecnyWezel> widoczni; // tylko ci, ktorzy sami wlaczyli widocznosc
};
// Zwraca false, gdy wezel nie odpowiedzial albo nie zna tej wiadomosci.
bool zglosObecnosc(const std::string& adresIp, int port, const std::string& idSesji, bool widoczny,
                   const std::string& kluczPubliczny, const std::string& nazwa, ListaObecnych& wynik);

// --- Poczekalnia przelewow (od 0.31, wiadomosci PRZELEW i OCZEKUJACE) ---
// Telefon (i kazdy program, ktory nie kopie) tylko podpisuje przelew i wysyla go wezlowi (np. seedowi), ktory
// trzyma go w pamieci. Kopiacy pobiera oczekujace przelewy i wklada je do swojego bloku - zasady lancucha sie
// nie zmieniaja. Starsze wezly nie znaja tych wiadomosci (pusta odpowiedz).
enum class WynikPrzelewuDoPoczekalni {
    Przyjety,       // czeka na kopiacego
    JuzJest,        // ten sam przelew (nadawca + numer) juz czeka
    JuzWLancuchu,   // juz jest w lancuchu
    ZaMaloSrodkow,  // nadawca nie ma dosc srodkow (razem z jego innymi oczekujacymi)
    Pelna,          // poczekalnia pelna albo nadawca ma juz za duzo oczekujacych
    Odrzucony,      // zly format, podpis albo kwota
    BrakOdpowiedzi  // wezel nieosiagalny albo nie zna tej wiadomosci
};
WynikPrzelewuDoPoczekalni wyslijPrzelewDoPoczekalni(const std::string& adresIp, int port, const Transakcja& przelew);

// Pobiera z wezla oczekujace przelewy; zwraca tylko te z poprawnym formatem i podpisem. false = brak odpowiedzi.
bool pobierzPrzelewyZPoczekalni(const std::string& adresIp, int port, std::vector<Transakcja>& wynik);

// --- Przelewy miedzy wezlami (od 0.32) ---
// Poczekalnia nie jest tylko sprawa seedow: KAZDY proces, ktory nasluchuje (program na komputerze tak samo jak seed),
// ma wlasna poczekalnie i oddaje ja wiadomoscia OCZEKUJACE. Wezly wymieniaja sie przelewami przy kazdej synchronizacji
// (pobierzPrzelewyOdWezla), nadawca wysyla swoj przelew od razu do znanych wezlow (rozeslijPrzelew), a kopiacy wklada
// do bloku przelewy z poczekalni SWOJEGO procesu. Seed jest tylko jednym z wezlow. Zasady lancucha bez zmian.

// Przelewy z poczekalni tego procesu: te, ktorych nie ma jeszcze w lancuchu `plikLancucha` i na ktore nadawcom
// wystarcza srodkow (przeterminowane i wlaczone do lancucha znikaja). Gotowe do wlozenia do kopanego bloku
// (kopiacy i tak sprawdza je przelewyDoPonownegoDolaczenia / wykopBlok).
std::vector<Transakcja> przelewyZLokalnejPoczekalni(const std::string& plikLancucha);

// Dodaje przelew do poczekalni tego procesu - te same zasady co dla wiadomosci PRZELEW (format, podpis, kwota,
// nowy numer, srodki, limity).
WynikPrzelewuDoPoczekalni dodajDoLokalnejPoczekalni(const Transakcja& przelew, const std::string& plikLancucha);

// Wysyla przelew (PRZELEW) do podanych wezlow, pomijajac nasz wlasny adres. Blokuje (kazdy martwy wezel to timeout
// laczenia) - wolac z watku w tle. Zwraca, ilu wezlow go przyjelo (nowy albo juz mieli).
int rozeslijPrzelew(const Transakcja& przelew, const std::vector<Wezel>& cele, int mojPort);

// Pobiera od jednego wezla jego oczekujace przelewy (OCZEKUJACE) i dodaje nowe do poczekalni tego procesu.
// Zwraca liczbe nowych albo -1, gdy wezel nie odpowiedzial (np. starszy, bez poczekalni).
int pobierzPrzelewyOdWezla(const std::string& adresIp, int port, const std::string& plikLancucha);

// Wczytuje lancuch z pliku przez wspolna pamiec podreczna: gdy plik sie nie zmienil
// od ostatniego wczytania, nie parsuje go od nowa. Zwraca niemodyfikowalna,
// wspoldzielona kopie - bezpieczna do uzycia z dowolnego watku. Brak pliku = sama geneza.
std::shared_ptr<const Blockchain> wczytajLancuchZPamieciPodrecznej(const std::string& plikLancucha);
