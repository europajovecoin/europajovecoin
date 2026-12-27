#pragma once
#include <string>

// Nazwa i symbol naszej kryptowaluty
inline const std::string NAZWA_COINA  = "EuroJackCoin";
inline const std::string SYMBOL_COINA = "EJC";

// Ile najmniejszych jednostek sklada sie na 1 pelna monete - jak satoshi w
// Bitcoinie (10^8) - pozwala na kwoty z czescia ulamkowa, do 8 miejsc po
// przecinku. Wszystkie kwoty (Transakcja::kwota, saldo, itd.) sa wewnetrznie
// przechowywane w tych najmniejszych jednostkach - patrz kwoty.h do
// zamiany na/z czytelnego tekstu z przecinkiem.
inline const long long JEDNOSTEK_W_COINIE = 100000000;

// Nagroda za wykopanie jednego bloku (coinbase), w najmniejszych jednostkach
// - odpowiada 50 pelnym monetom. To nagroda POCZATKOWA - patrz nagrodaZaBlok().
inline const long long NAGRODA_ZA_BLOK = 50 * JEDNOSTEK_W_COINIE;

// POLOWIENIE NAGRODY (jak w Bitcoinie): co POLOWIENIE_CO_BLOKOW blokow nagroda spada
// o polowe. Przy 1 bloku na minute to ok. 4 lata (60*24*365*4 = 2 102 400 blokow).
// Lacznie powstanie najwyzej ok. 210 mln EJC (2 * 50 * 2 102 400).
inline const long long POLOWIENIE_CO_BLOKOW = 2102400;

// Nagroda za blok o danym numerze (indeksie) - z uwzglednieniem polowien.
inline long long nagrodaZaBlok(long long indeksBloku) {
    long long polowienia = indeksBloku / POLOWIENIE_CO_BLOKOW;
    if (polowienia >= 63) return 0;
    return NAGRODA_ZA_BLOK >> polowienia;
}

// TRUDNOSC KOPANIA - dostosowuje sie sama, zeby blok powstawal srednio co
// CZAS_BLOKU_CEL sekund, bez wzgledu na to, ile komputerow kopie.
// Trudnosc D oznacza: hash bloku (liczba 256-bitowa) musi byc mniejszy niz 2^240 / D,
// czyli trzeba policzyc srednio 65 536 * D hashy. Co OKNO_TRUDNOSCI blokow trudnosc
// jest przeliczana z faktycznego czasu kopania ostatniego okna (zmiana najwyzej x4 / :4).
// "Praca" lancucha = suma trudnosci jego blokow - wygrywa lancuch z najwieksza praca.
// (EJC_TEST_CZAS_BLOKU / EJC_TEST_OKNO - TYLKO do testow sieci na przyspieszonym
// zegarze; normalna kompilacja ich nie ustawia.)
#ifndef EJC_TEST_CZAS_BLOKU
#define EJC_TEST_CZAS_BLOKU 60
#endif
#ifndef EJC_TEST_OKNO
#define EJC_TEST_OKNO 60
#endif
inline const long long CZAS_BLOKU_CEL = EJC_TEST_CZAS_BLOKU;  // sekund na blok
inline const long long OKNO_TRUDNOSCI = EJC_TEST_OKNO;        // co tyle blokow przeliczamy trudnosc
// Startowa: ok. 20 s na blok przy ~400 tys. hashy/s (jeden rdzen zwyklego laptopa) -
// od pierwszego przeliczenia siec sama dochodzi do 1 bloku na minute.
#ifndef EJC_TEST_TRUDNOSC_STARTOWA
#define EJC_TEST_TRUDNOSC_STARTOWA 128
#endif
inline const unsigned long long TRUDNOSC_STARTOWA = EJC_TEST_TRUDNOSC_STARTOWA;  // od bloku 1 do pierwszego przeliczenia
inline const unsigned long long TRUDNOSC_MIN = 1;
inline const unsigned long long TRUDNOSC_MAX = 0xFFFFFFFFULL;

// CZAS BLOKU: blok nie moze miec czasu wczesniejszego niz mediana ostatnich
// MEDIANA_CZASU_BLOKOW blokow ani pozniejszego niz MAKS_CZAS_W_PRZYSZLOSCI sekund
// od zegara sprawdzajacego go komputera (jak w Bitcoinie) - bez tego dalo sie
// oszukiwac mechanizm trudnosci falszywymi czasami.
inline const int MEDIANA_CZASU_BLOKOW = 11;
inline const long long MAKS_CZAS_W_PRZYSZLOSCI = 2 * 60 * 60;

// TRUDNOSC Z MEDIANY CZASOW (od wersji 0.21): od bloku WYSOKOSC_TRUDNOSCI_Z_MEDIANY
// czas okna liczymy jako roznice MEDIAN czasow (z MEDIANA_CZASU_BLOKOW blokow) na
// koncu tego okna i na koncu poprzedniego - okna "zazebiaja sie", a mediany nie da
// sie przesunac jednym blokiem z falszywym czasem. Wczesniej (do 0.20) okno liczono
// od pierwszego do ostatniego bloku okna, a jeden blok z czasem +2 h na koncu kazdego
// okna obnizal trudnosc ok. 3x co godzine - az do minimum (dziura znaleziona 08.11.2026).
// Starsze bloki zostaja liczone po staremu (sa juz w lancuchu). Musi byc wielokrotnoscia
// OKNO_TRUDNOSCI. NIE ZMIENIAC po wydaniu - to zasada wspolna dla calej sieci.
#ifndef EJC_TEST_WYSOKOSC_MEDIANY
#define EJC_TEST_WYSOKOSC_MEDIANY 3000
#endif
inline const long long WYSOKOSC_TRUDNOSCI_Z_MEDIANY = EJC_TEST_WYSOKOSC_MEDIANY;

// LIMITY ROZMIARU (od wersji 0.21, obowiazuja dla wszystkich blokow): bez nich jeden
// kopiacy mogl wstawic do bloku dowolnie dlugi tekst albo tysiace przelewow i zapchac
// siec. Tresc przelewu/nagrody: najwyzej MAKS_DLUGOSC_TRESCI bajtow, bez znakow
// sterujacych (np. \r, \n - psuly zapis lancucha na dysku) i bez '|' (separator pol
// w podpisywanych danych - pozwalal przerobic kwote przy zachowaniu podpisu).
inline const size_t MAKS_DLUGOSC_TRESCI = 200;
inline const size_t MAKS_TRANSAKCJI_W_BLOKU = 100;

// ZASADY OD DATY (od 0.27) - same ZAOSTRZENIA (blok poprawny wg nowych zasad jest poprawny takze wg starych,
// wiec programy 0.26 dalej widza i przyjmuja lancuch; kto nie zaktualizuje, moze najwyzej wyprodukowac blok,
// ktory nowe wersje odrzuca). Nowe zasady obowiazuja dla bloku `i`, gdy MEDIANA CZASOW 11 poprzednich blokow
// jest >= CZAS_AKTYWACJI_ZASAD_027 (czas z lancucha, nie z zegara komputera - patrz medianaCzasu w blockchain.cpp;
// ten sam mechanizm co WYSOKOSC_TRUDNOSCI_Z_MEDIANY w 0.21). Bloki starsze liczymy po staremu.
//  1) w kazdym bloku DOKLADNIE jedna nagroda za kopanie (dotad: nie wiecej niz jedna, czyli moglo byc zero),
//  2) tekst nagrody jest stalym tekstem TEKST_NAGRODY_ZA_KOPANIE (dotad: dowolne do 200 bajtow - ktokolwiek
//     kopiacy mogl wpisac w lancuch dowolny napis),
//  3) przelew nie mniejszy niz MIN_KWOTA_PRZELEWU (przeciw zasypywaniu lancucha groszowymi przelewami).
// NIE ZMIENIAC po wydaniu - to zasada wspolna dla calej sieci.
#ifndef EJC_TEST_CZAS_AKTYWACJI
#define EJC_TEST_CZAS_AKTYWACJI 1798761600LL   // 01.01.2027 00:00:00 UTC
#endif
inline const long long CZAS_AKTYWACJI_ZASAD_027 = EJC_TEST_CZAS_AKTYWACJI;
inline const long long MIN_KWOTA_PRZELEWU = 10000;  // 0,0001 EJC w najmniejszych jednostkach (patrz JEDNOSTEK_W_COINIE)
inline const std::string TEKST_NAGRODY_ZA_KOPANIE = "Nagroda za kopanie bloku";

// CHECKPOINT (od 0.27): blok o podanym numerze MUSI miec dokladnie ten hash. Lancuch, ktory ma w tym miejscu
// inny blok, jest odrzucany - nikt nie przepisze starej historii (przy sieci kilku komputerow wystarczy do tego
// niewielka moc). Dodajemy nowe wpisy w kazdym wydaniu (blok ok. 200+ pod szczytem); starych nie usuwamy.
// Wezel, ktorego plik lancucha jest niezgodny z checkpointem, odklada go (kopia) i pobiera lancuch od nowa.
struct Checkpoint {
    long long wysokosc;
    const char* hash;
};
#ifdef EJC_TEST_CHECKPOINT_WYSOKOSC
inline constexpr Checkpoint CHECKPOINTY[] = { { EJC_TEST_CHECKPOINT_WYSOKOSC, EJC_TEST_CHECKPOINT_HASH } };
#else
inline constexpr Checkpoint CHECKPOINTY[] = {
    { 15500, "0000004190a9a611fbf123a30551fb6595a66647b9b5032e9ee79a75586ab97f" },  // 28.11.2026
    { 45600, "00000038a4696966767871d1d35c7b3aca890c1d792ecd16c0ab1f41ff8e8e27" },  // 20.12.2026
};
#endif

// PIECZATKA AUTOMATYCZNA (od 0.35): program sam zapamietuje (plik pieczatka.dat obok lancucha) hash bloku, na ktorym
// lezy juz GLEBOKOSC_PIECZATKI blokow, i od tej pory odrzuca lancuch, ktory ma w tym miejscu inny blok. Program
// stawia ja tylko wtedy, gdy wbudowany seed ma TEN SAM blok - komputer bez internetu, ktory dlugo kopie sam, nie
// przypieczetuje wlasnej odnogi. Seed pieczetuje wlasny lancuch. To ochrona LOKALNA, nie zasada sieci: nowy
// komputer ma tylko CHECKPOINTY, a skasowanie pliku pieczatka.dat ja zdejmuje.
#ifndef EJC_TEST_GLEBOKOSC_PIECZATKI
#define EJC_TEST_GLEBOKOSC_PIECZATKI 1440   // ok. doby przy 1 bloku na minute
#endif
#ifndef EJC_TEST_ODSTEP_PIECZATKI
#define EJC_TEST_ODSTEP_PIECZATKI 60        // nowa pieczatka nie czesciej niz co tyle blokow
#endif
inline const long long GLEBOKOSC_PIECZATKI = EJC_TEST_GLEBOKOSC_PIECZATKI;
inline const long long ODSTEP_PIECZATKI = EJC_TEST_ODSTEP_PIECZATKI;

// Wydanie nie moze zawierac testowych makr (przyspieszony zegar, zmieniona aktywacja/checkpointy/pieczatka/seed) -
// zmieniaja zasady konsensusu albo to, komu program ufa. CMake ustawia EJC_WYDANIE, chyba ze podano -DEJC_TESTOWY=ON.
#if defined(EJC_WYDANIE) && (EJC_TEST_CZAS_BLOKU != 60 || EJC_TEST_OKNO != 60 || EJC_TEST_TRUDNOSC_STARTOWA != 128 \
    || EJC_TEST_WYSOKOSC_MEDIANY != 3000 || EJC_TEST_CZAS_AKTYWACJI != 1798761600LL || defined(EJC_TEST_CHECKPOINT_WYSOKOSC) \
    || EJC_TEST_GLEBOKOSC_PIECZATKI != 1440 || EJC_TEST_ODSTEP_PIECZATKI != 60 || defined(EJC_TEST_SEED_PORT) \
    || defined(EJC_TEST_SEED_KLUCZ))
#error "Wydanie (EJC_WYDANIE) nie moze byc budowane z testowymi makrami EJC_TEST_* - zmienilyby zasady sieci."
#endif

// OFICJALNY blok genezy sieci - taki sam u KAZDEGO wezla (staly czas i tresc),
// zeby wezly startujace niezaleznie mogly sie synchronizowac. Gdyby czas genezy
// byl brany z zegara (time(nullptr)), kazdy wezel mialby inny blok 0, a przez to
// zupelnie niezgodny lancuch. HASH_GENEZY to hash bloku 0 obliczony z CZAS_GENEZY,
// nonce 0 i TRESC_GENEZY (patrz Blockchain::Blockchain()).
// SIEC NR 2 (od wersji 0.20, 07.11.2026): nowe zasady (trudnosc dostosowywana,
// wybor lancucha z najwieksza praca, polowienie nagrody) - wszyscy zaczeli od zera.
// Pierwsza siec (do wersji 0.15) miala geneze 4508166c... i jest z ta niezgodna.
// NIE ZMIENIAC - zmiana oznacza start zupelnie nowej, niezgodnej sieci.
inline const long long CZAS_GENEZY = 1794009600; // 07.11.2026 00:00:00 UTC
inline const std::string TRESC_GENEZY =
    "Blok Genezy - Start sieci EuroJackCoin (EJC) nr 2 - 07.11.2026";
inline const std::string HASH_GENEZY =
    "c78f7f71f53c2f780135e513173b6e958e594daa33dff455f6614d17702a27c9";
// Hash genezy PIERWSZEJ sieci - tylko po to, zeby rozpoznac stary plik lancucha
// i odlozyc go na bok zamiast na nim kopac.
inline const std::string HASH_GENEZY_STAREJ_SIECI =
    "4508166c1ff4c7d1ac63cef5da649da1ade8138a8edafa30ee4fab505520b1dd";

// WBUDOWANE SEEDY - stale punkty wejscia do sieci (serwery z publicznym IP).
// Program probuje ich zawsze, obok seedow dopisanych przez uzytkownika w seedy.dat,
// dzieki czemu nowy uzytkownik (takze za NAT/CGNAT) jest w sieci od pierwszego
// uruchomienia, bez recznego wpisywania adresu. Uzytkownik nie moze ich usunac.
// Tylko adresy IP (siec nie rozwiazuje nazw domen) - zmiana IP serwera wymaga
// nowej wersji programu.
//
// kluczPodpisu (od 0.37): klucz PUBLICZNY, ktorym ten seed podpisuje swoje odpowiedzi (Ed25519, 64 znaki hex
// z `ejc_seed --generuj-klucz`; patrz podpis_seeda.h). Pusty ("") = seed nie ma jeszcze klucza w tej wersji:
// program zachowuje sie wtedy jak dawniej (nie dopisuje numeru zapytania i niczego nie sprawdza). Gdy klucz
// jest wpisany, odpowiedz tego seeda bez waznego podpisu nie jest wiarygodna (program nie bierze z niej listy
// wezlow ani listy obecnych i nie stawia na jej podstawie pieczatki, ale bloki nadal przyjmuje po wlasnej kontroli).
// Klucza NIE zmieniamy po wydaniu bez nowej wersji programu - stary program o nowym kluczu nie wie.
struct WbudowanySeed {
    const char* ip;
    int port;
    const char* kluczPodpisu;
};
inline constexpr WbudowanySeed WBUDOWANE_SEEDY[] = {
#ifdef EJC_TEST_SEED_PORT
  #ifdef EJC_TEST_SEED_KLUCZ
    { "127.0.0.1", EJC_TEST_SEED_PORT, EJC_TEST_SEED_KLUCZ },   // TYLKO testy (wydanie z tym makrem sie nie zbuduje)
  #else
    { "127.0.0.1", EJC_TEST_SEED_PORT, "" },   // TYLKO testy
  #endif
#else
    { "85.255.1.210", 1700, "7ff82e0f236c3904035f1bd07f1474454851d9c388719f8a24d1f19bc37babf8" },   // seed projektu (serwer VPS), od 06.11.2026; klucz publiczny podpisu odpowiedzi (seed 0.15, 27.12.2026)
#endif
};
