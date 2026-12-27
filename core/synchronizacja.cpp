#include "synchronizacja.h"
#include <iostream>
#include <sstream>
#include <fstream>
#include <cstdio>
#include <iomanip>
#include <cstdlib>
#include <ctime>
#include <chrono>
#include <memory>
#include <optional>
#include <map>
#include <set>
#include <sys/stat.h>
#include <mutex>
#include <thread>
#include <algorithm>
#include <climits>
#include "konfiguracja.h"
#include "podpis_seeda.h"
#include "siec.h"
#include "zapis.h"
#include "wezly.h"

using namespace std;

namespace {
    const int PORT_WYKRYWANIA = 1699;
    const char* PREFIKS_OGLOSZENIA = "EJC1 ";

    // Lista wezlow do WYSLANIA innemu wezlowi: tylko ostatnie MAKS_WEZLOW_W_WYMIANIE wpisow
    // (najnowsze), zeby jedna wymiana nie rosla razem z lista. Od 0.21 SAME ADRESY (ip port)
    // - bez kluczy i nazw: obcy wezel nie powinien moc podsunac nam "Kumpla" ze swoim
    // kluczem na liscie odbiorcow, a my nie rozsylamy po internecie nazw ludzi z naszej
    // sieci domowej.
    string wezlyDoWyslania(const string& plikWezlow) {
        vector<Wezel> wezly = ostatnieWezly(wczytajZnaneWezly(plikWezlow), MAKS_WEZLOW_W_WYMIANIE);
        for (auto& w : wezly) { w.kluczPubliczny.clear(); w.nazwaUzytkownika.clear(); }
        // Od 0.28: wlasny publiczny adres (tylko za zgoda uzytkownika) idzie PIERWSZY - odbiorca przyjmuje
        // z jednej wiadomosci tylko kilka nowych adresow (MAKS_NOWYCH_WEZLOW_Z_WIADOMOSCI), na koncu by przepadl.
        Wezel ja;
        ja.port = 0;
        if (adresDoOgloszenia(ja.ip, ja.port)) {
            wezly.erase(remove_if(wezly.begin(), wezly.end(),
                                  [&](const Wezel& w) { return w.ip == ja.ip && w.port == ja.port; }),
                        wezly.end());
            if (wezly.size() >= MAKS_WEZLOW_W_WYMIANIE) wezly.erase(wezly.begin()); // najstarszy wpis
            wezly.insert(wezly.begin(), ja);
        }
        return serializujWezly(wezly);
    }

    shared_ptr<const Blockchain> wczytajZPamieciPodrecznej(const string& plikLancucha); // definicja nizej

    // --- Pieczatka automatyczna (konfiguracja.h) ---
    string plikPieczatki(const string& plikLancucha) {
        const size_t uko = plikLancucha.find_last_of("/\\");
        return (uko == string::npos ? string() : plikLancucha.substr(0, uko + 1)) + "pieczatka.dat";
    }

    // Czy przyjecie `kandydat` zamiast `moj` zlamaloby pieczatke? Kandydat siegajacy pieczatki musi miec w tym
    // miejscu ten sam blok. Krotszy nie moze zastapic lancucha, ktory przypieczetowany blok juz ma; gdy sami dopiero
    // go dociagamy (np. po skasowaniu blockchain.dat), krotsze porcje przyjmujemy jak dotad.
    bool lamiePieczatke(const Pieczatka& p, const Blockchain& moj, const Blockchain& kandydat) {
        const size_t w = (size_t)p.wysokosc;
        const vector<Blok>& k = kandydat.pobierzLancuch();
        if (k.size() > w) return k[w].aktualnyHash != p.hash;
        const vector<Blok>& m = moj.pobierzLancuch();
        return m.size() > w && m[w].aktualnyHash == p.hash;
    }

    // Numer bloku do nowej pieczatki albo -1: za krotki lancuch, za wczesnie po poprzedniej albo lancuch przeczy
    // poprzedniej (wtedy jej nie nadpisujemy).
    long long blokDoPieczatki(const Blockchain& lancuch, const string& plikLancucha) {
        const vector<Blok>& c = lancuch.pobierzLancuch();
        const long long cel = (long long)c.size() - 1 - GLEBOKOSC_PIECZATKI;
        if (cel < 1) return -1;
        Pieczatka stara;
        if (wczytajPieczatke(plikLancucha, stara)) {
            if (cel < stara.wysokosc + ODSTEP_PIECZATKI) return -1;
            if (c[(size_t)stara.wysokosc].aktualnyHash != stara.hash) return -1;
        }
        return cel;
    }

    // Zapis pod wspolnym zamkiem i tylko, jesli nasz lancuch NADAL ma ten blok (mogl go w miedzyczasie zmienic).
    void zapiszPieczatke(const string& plikLancucha, long long cel, const string& hash) {
        lock_guard<mutex> zamek(mutexPlikuLancucha());
        shared_ptr<const Blockchain> stan = wczytajZPamieciPodrecznej(plikLancucha);
        if (blokDoPieczatki(*stan, plikLancucha) < cel || stan->pobierzLancuch()[(size_t)cel].aktualnyHash != hash) return;
        const string plik = plikPieczatki(plikLancucha), tymczasowy = plik + ".tmp";
        {
            ofstream wy(tymczasowy, ios::trunc);
            wy << cel << " " << hash << " " << HASH_GENEZY << "\n";
            if (!wy.flush()) return;
        }
        remove(plik.c_str()); // Windows nie podmienia istniejacego pliku przez rename
        if (rename(tymczasowy.c_str(), plik.c_str()) != 0) return;
        cout << "Nowa pieczatka: blok #" << cel << ".\n";
    }

    // Decyzja "czy przyjac ten (JUZ ZWALIDOWANY) lancuch zamiast naszego" - jedno
    // miejsce dla pobierania i odbierania blokow. Pod wspolnym zamkiem doczytuje
    // aktualny stan z dysku (jedyne zrodlo prawdy) i przyjmuje lancuch tylko wtedy,
    // gdy ma WIECEJ PRACY (suma trudnosci blokow) niz nasz - jak w Bitcoinie.
    // Rowna praca = zostajemy przy swoim (pierwszy widziany wygrywa).
    //
    // Od sieci nr 2 (wersja 0.20) NIE MA juz "ochrony salda" (odrzucania lancucha,
    // ktory zmniejszylby saldo wlasciciela): przy dwoch kopiacych naraz rozbijala
    // ona siec na osobne odnogi - przegrany odrzucal wspolny lancuch na zawsze.
    // Teraz blok, ktory przegral wyscig, po prostu wypada (tak jak w Bitcoinie),
    // a wszyscy zostaja na jednym, wspolnym lancuchu. Parametr `kluczWlasciciela`
    // zostal tylko dla zgodnosci wywolan.
    bool przyjmijJesliLepszy(Blockchain& mojLancuch, const Blockchain& lancuchZdalny,
                              const string& plikLancucha, const string& kluczWlasciciela) {
        (void)kluczWlasciciela;
        lock_guard<mutex> zamek(mutexPlikuLancucha());
        // `mojLancuch` przekazany przez wywolujacego moze byc juz nieaktualny
        // (np. watek kopania w tym samym procesie doszedl dalej od czasu jego
        // ostatniego wczytania) - doganiamy plik PRZED porownaniem.
        mojLancuch = *wczytajZPamieciPodrecznej(plikLancucha);

        const unsigned long long pracaMoja = mojLancuch.praca();
        const unsigned long long pracaZdalna = lancuchZdalny.praca();
        if (pracaZdalna <= pracaMoja) {
            cout << "Otrzymany lancuch (" << lancuchZdalny.iloscBlokow() << " blokow, praca " << pracaZdalna
                 << ") nie ma wiecej pracy niz moj (" << mojLancuch.iloscBlokow() << " blokow, praca "
                 << pracaMoja << ") - zostaje przy swoim.\n";
            return false;
        }

        Pieczatka pieczatka;
        if (wczytajPieczatke(plikLancucha, pieczatka) && lamiePieczatke(pieczatka, mojLancuch, lancuchZdalny)) {
            cout << "Otrzymany lancuch ma inna historie niz pieczatka na bloku #" << pieczatka.wysokosc
                 << " - odrzucam (jesli to pomylka, usun plik pieczatka.dat).\n";
            return false;
        }

        mojLancuch = lancuchZdalny;
        zapiszLancuch(mojLancuch, plikLancucha);
        cout << "Przyjeto lancuch z wieksza praca (" << mojLancuch.iloscBlokow() << " blokow).\n";
        return true;
    }
}

// ===========================================================================
// SYNCHRONIZACJA PRZYROSTOWA ("EJC4") - wysylamy/odbieramy tylko BRAKUJACE bloki
// ===========================================================================
// Wezly wymieniaja:
//   1. STAN  - klient mowi "mam N blokow o pracy P" + krotka lista hashy kontrolnych
//              ("lokator": szczyt, kilka wstecz, potem coraz rzadziej, geneza);
//   2. ODP   - serwer znajduje po lokatorze ostatni WSPOLNY blok i, jesli jego
//              lancuch ma wiecej pracy, odsyla bloki po nim - porcjami do
//              EJC_PORCJA_BLOKOW (domyslnie 2000, ok. 600 KB), klient pyta o
//              kolejne porcje w petli;
//   3. BLOKI - gdy to KLIENT ma lancuch z wieksza praca, wysyla serwerowi swoje
//              bloki po wspolnym (wychodzace polaczenie klienta - dziala za NAT/CGNAT).
// Kazdy odebrany lancuch (kandydat = wspolny prefiks + nowe bloki) przechodzi
// pelna walidacje i regule "wiecej pracy wygrywa" (przyjmijJesliLepszy).
// "EJC4" = siec nr 2 (wersja 0.20+). Starsze znaczniki (EJC3 i tryb pelnego
// lancucha z sieci nr 1) sa ignorowane - to inna, niezgodna siec.
#ifndef EJC_PORCJA_BLOKOW
#define EJC_PORCJA_BLOKOW 2000
#endif

namespace {
    const int PORCJA_BLOKOW = EJC_PORCJA_BLOKOW;
    // Rozjazd (fork) wypychamy w JEDNEJ ramce, bo serwer przyjmie kandydata dopiero
    // gdy ma wiecej pracy od jego lancucha - porcjami sie nie da, a serwer nie trzyma
    // stanu miedzy ramkami. Dluzsze rozjazdy wyrownuje wezel SLABSZY, sciagajac je
    // porcjami (pobieranie umie skladac kandydata z wielu porcji).
    const int MAKS_BLOKOW_ROZJAZDU_W_RAMCE = 20000;
    const int MAKS_RUND_POBIERANIA = 5000;
    const int MAKS_WPISOW_LOKATORA = 64;
    const string WERSJA_PROTOKOLU = "EJC4";
    const string ZNACZNIK_PROTOKOLU = WERSJA_PROTOKOLU + "\n";

    // Prosty czytnik ramki tekstowej: linie zakonczone '\n' + bloki bajtow o znanej dlugosci.
    struct Czytnik {
        const string& s;
        size_t poz = 0;
        explicit Czytnik(const string& tekst) : s(tekst) {}

        bool linia(string& wyjscie) {
            if (poz >= s.size()) return false;
            size_t koniec = s.find('\n', poz);
            if (koniec == string::npos) return false;
            wyjscie = s.substr(poz, koniec - poz);
            poz = koniec + 1;
            return true;
        }
        bool bajty(size_t ile, string& wyjscie) {
            if (ile > s.size() - poz) return false;
            wyjscie = s.substr(poz, ile);
            poz += ile;
            return true;
        }
        string reszta() const { return s.substr(poz); }
    };

    bool naLiczbe(const string& tekst, long long& wartosc) {
        try {
            size_t uzyte = 0;
            wartosc = stoll(tekst, &uzyte);
            return uzyte == tekst.size();
        } catch (...) {
            return false;
        }
    }

    bool naLiczbeBezZnaku(const string& tekst, unsigned long long& wartosc) {
        if (tekst.empty() || tekst[0] == '-' || tekst[0] == '+') return false;
        try {
            size_t uzyte = 0;
            wartosc = stoull(tekst, &uzyte);
            return uzyte == tekst.size();
        } catch (...) {
            return false;
        }
    }

    // Czyta linie "<liczba>" albo "<liczba1> <liczba2>".
    bool czytajLiczbe(Czytnik& cz, long long& a) {
        string l;
        return cz.linia(l) && naLiczbe(l, a);
    }
    bool czytajPrace(Czytnik& cz, unsigned long long& a) {
        string l;
        return cz.linia(l) && naLiczbeBezZnaku(l, a);
    }
    bool czytajDwieLiczby(Czytnik& cz, long long& a, long long& b) {
        string l;
        if (!cz.linia(l)) return false;
        size_t spacja = l.find(' ');
        if (spacja == string::npos) return false;
        return naLiczbe(l.substr(0, spacja), a) && naLiczbe(l.substr(spacja + 1), b);
    }

    struct WpisLokatora { long long indeks; string hash; };

    // Lokator: szczyt, 3 poprzednie, potem krok podwajany az do genezy (indeks 0
    // zawsze jest na liscie). Przy 100 tys. blokow to ok. 20 wpisow.
    vector<WpisLokatora> zbudujLokator(const vector<Blok>& bloki) {
        vector<WpisLokatora> lokator;
        if (bloki.empty()) return lokator;
        long long i = (long long)bloki.size() - 1;
        long long krok = 1;
        int liczba = 0;
        for (;;) {
            lokator.push_back({ i, bloki[(size_t)i].aktualnyHash });
            if (i == 0) break;
            if (liczba >= 3) krok *= 2;
            i = (i - krok > 0) ? i - krok : 0;
            liczba++;
        }
        return lokator;
    }

    string zbudujZapytanieStan(const Blockchain& lancuch, const string& daneWezlow) {
        const vector<Blok>& bloki = lancuch.pobierzLancuch();
        vector<WpisLokatora> lokator = zbudujLokator(bloki);
        string tekst = ZNACZNIK_PROTOKOLU + "STAN\n" + to_string(bloki.size()) + "\n" + to_string(lancuch.praca()) + "\n"
                     + to_string(lokator.size()) + "\n";
        for (const auto& w : lokator) tekst += to_string(w.indeks) + " " + w.hash + "\n";
        return tekst + daneWezlow;
    }

    string zbudujOdpowiedz(const string& status, long long wysokosc, unsigned long long praca, long long wspolny,
                           long long liczbaBlokow, const string& bloki, const string& daneWezlow) {
        return ZNACZNIK_PROTOKOLU + "ODP\n" + status + "\n" + to_string(wysokosc) + "\n" + to_string(praca) + "\n"
             + to_string(wspolny) + "\n" + to_string(liczbaBlokow) + " " + to_string(bloki.size()) + "\n" + bloki + daneWezlow;
    }

    string zbudujPushBlokow(long long od, const string& hashPoprzednika, long long liczbaBlokow,
                            const string& bloki, const string& daneWezlow) {
        return ZNACZNIK_PROTOKOLU + "BLOKI\n" + to_string(od) + "\n" + hashPoprzednika + "\n"
             + to_string(liczbaBlokow) + " " + to_string(bloki.size()) + "\n" + bloki + daneWezlow;
    }

    struct OdpowiedzSieci {
        string status;                // "OK", "INNASIEC", "PRZYJETO", "ODRZUCONO"
        long long wysokosc = 0;       // ile blokow ma druga strona
        unsigned long long praca = 0; // praca lancucha drugiej strony
        long long wspolny = -1;       // ostatni wspolny indeks (-1 = brak)
        long long liczbaBlokow = 0;
        string bloki;
        string daneWezlow;
        // Od 0.37: odpowiedz wbudowanego seeda, ktory ma klucz podpisu w konfiguracja.h (seedZKluczem), musi miec
        // wazny podpis (podpisDobry). Inne wezly nie podpisuja - dla nich oba pola zostaja false.
        bool seedZKluczem = false;
        bool podpisDobry = false;
        bool niewiarygodna() const { return seedZKluczem && !podpisDobry; }
    };

    bool rozpakujOdpowiedz(const string& tekst, OdpowiedzSieci& o) {
        Czytnik cz(tekst);
        string l;
        if (!cz.linia(l) || l != WERSJA_PROTOKOLU) return false;
        if (!cz.linia(l) || l != "ODP") return false;
        if (!cz.linia(o.status)) return false;
        long long bajty = 0;
        if (!czytajLiczbe(cz, o.wysokosc)) return false;
        if (!czytajPrace(cz, o.praca)) return false;
        if (!czytajLiczbe(cz, o.wspolny)) return false;
        if (!czytajDwieLiczby(cz, o.liczbaBlokow, bajty)) return false;
        if (o.liczbaBlokow < 0 || bajty < 0) return false;
        if (!cz.bajty((size_t)bajty, o.bloki)) return false;
        o.daneWezlow = cz.reszta();
        return true;
    }

    // Zapamietuje wezly otrzymane od innego wezla - z FILTREM (nie przyjmujemy cudzych adresow
    // prywatnych, lokalnych, portow < 1024, nazw hostow) i limitem liczby wpisow z jednej
    // wiadomosci. Patrz czyAdresWezlaDoWymiany.
    void zapamietajWezly(const string& daneWezlow, const string& plikWezlow, int mojPort) {
        const string mojAdresLokalny = mojAdresIpLokalny();
        size_t przetworzono = 0, nowe = 0;
        set<string> znane;
        for (const Wezel& z : wczytajZnaneWezly(plikWezlow)) znane.insert(z.ip + ":" + to_string(z.port));
        for (const auto& w : deserializujWezly(daneWezlow)) {
            if (++przetworzono > MAKS_WEZLOW_W_WYMIANIE) break;
            // Postac kanoniczna adresu (np. IPv6 rozwiniete) - filtr i lista pracuja na tym samym tekscie.
            const string ip = kanonicznyAdresIp(w.ip);
            if (ip.empty()) continue;
            if (czyAdresToJaSam(ip, w.port, mojPort)) continue;
            if (!czyAdresWezlaDoWymiany(ip, w.port, mojAdresLokalny)) continue;
            if (znane.count(ip + ":" + to_string(w.port))) continue; // juz znany - nic do zrobienia
            // Z jednej wiadomosci przyjmujemy najwyzej kilka NOWYCH adresow (od 0.27) - jedna wiadomosc
            // nie moze juz zapelnic calej listy cudzymi adresami.
            if (++nowe > MAKS_NOWYCH_WEZLOW_Z_WIADOMOSCI) break;
            // Klucz i nazwe od OBCEGO wezla ignorujemy (patrz wezlyDoWyslania) - klucze
            // odbiorcow przychodza tylko z sieci lokalnej (LAN) albo od uzytkownika.
            dodajZnanyWezel(plikWezlow, ip, w.port, "", "");
        }
    }

    // Ile kolejnych blokow od `od` (najwyzej `maksBlokow`) zmiesci sie w jednej ramce
    // w limicie LIMIT_BAJTOW_PORCJI - zawsze co najmniej 1. Bez tego porcja 2000 duzych
    // blokow moglaby przekroczyc limit ramki i zablokowac synchronizacje.
    const size_t LIMIT_BAJTOW_PORCJI = 8u * 1024 * 1024;
    size_t ileBlokowWLimicie(const vector<Blok>& c, size_t od, size_t maksBlokow) {
        size_t ile = 0, bajty = 0;
        while (ile < maksBlokow && od + ile < c.size()) {
            bajty += serializujBloki(c, od + ile, 1).size();
            if (ile > 0 && bajty > LIMIT_BAJTOW_PORCJI) break;
            ile++;
        }
        return ile;
    }

    // Rozglaszanie W TLE (osobny watek), zeby obsluga polaczenia przychodzacego nie
    // czekala na laczenie z wieloma (moze nieosiagalnymi) wezlami. Kolejne prosby
    // w trakcie rozglaszania sklejaja sie w jedno ponowne rozgloszenie.
    void rozglosWTle(const string& plikWezlow, int mojPort, const string& plikLancucha, const string& klucz) {
        static mutex zamek;
        static bool trwa = false, ponownie = false;
        {
            lock_guard<mutex> z(zamek);
            if (trwa) { ponownie = true; return; }
            trwa = true;
        }
        // Watek odlaczony (detach): korzysta tylko z WLASNYCH kopii sciezek, nie z obiektow
        // wywolujacego. Przy zamykaniu programu w trakcie rozglaszania przerywa go system -
        // zapis lancucha jest atomowy (plik tymczasowy + podmiana), wiec plik zostaje caly.
        try {
            thread([plikWezlow, mojPort, plikLancucha, klucz]() {
                for (;;) {
                    try {
                        rozglosDoZnanychWezlow(Blockchain(), plikWezlow, mojPort, plikLancucha, klucz);
                    } catch (...) {
                        // wyjatek w odlaczonym watku zamknalby caly program
                    }
                    lock_guard<mutex> z(zamek);
                    if (!ponownie) { trwa = false; return; }
                    ponownie = false;
                }
            }).detach();
        } catch (...) {
            lock_guard<mutex> z(zamek); // brak zasobow na watek - sprobujemy przy nastepnym bloku
            trwa = false;
        }
    }

    // Pamiec podreczna wczytanego lancucha: kazde zapytanie od klienta czytaloby i
    // parsowalo od nowa caly plik, a przy pobieraniu porcjami to kilkadziesiat
    // zapytan z rzedu. Klucz = rozmiar + czas modyfikacji pliku + licznik zapisow
    // w tym procesie (czas pliku ma dokladnosc sekundy - sam by nie wystarczyl przy
    // dwoch zapisach w tej samej sekundzie). Zwraca niemodyfikowalna, wspoldzielona kopie.
    shared_ptr<const Blockchain> wczytajZPamieciPodrecznej(const string& plikLancucha) {
        static mutex zamekPamieci;
        static shared_ptr<const Blockchain> pamiec;
        static string pamietanyPlik;
        static long long pamietanyRozmiar = -1, pamietanyCzas = -1;
        static unsigned long long pamietanyLicznik = 0;

        struct stat st {};
        if (stat(plikLancucha.c_str(), &st) != 0) return make_shared<const Blockchain>(); // brak pliku = sama geneza

        lock_guard<mutex> zamek(zamekPamieci);
        const unsigned long long licznik = licznikZapisowLancucha();
        if (pamiec && pamietanyPlik == plikLancucha && pamietanyRozmiar == (long long)st.st_size
            && pamietanyCzas == (long long)st.st_mtime && pamietanyLicznik == licznik) {
            return pamiec;
        }
        auto nowy = make_shared<Blockchain>();
        if (!wczytajLancuch(*nowy, plikLancucha) && st.st_size > 0) {
            // Plik jest, a wczytac sie nie dal (uszkodzony albo chwilowo zablokowany). Zwracamy sama
            // genezę, ale pierwszy zapis podmieniłby wtedy caly plik i dane przepadly bez sladu - wiec
            // najpierw robimy kopie. Gdy kopii nie da sie zrobic (plik zablokowany), podmiana tez sie
            // nie uda, wiec plik zostaje nietkniety.
            const string kopia = plikLancucha + ".uszkodzony." + to_string((long long)time(nullptr));
            ifstream we(plikLancucha, ios::binary);
            ofstream wy(kopia, ios::binary | ios::trunc);
            if (we.is_open() && wy.is_open() && (wy << we.rdbuf()) && wy.flush().good()) {
                cout << "UWAGA: nie da sie wczytac pliku lancucha - kopia: " << kopia << "\n";
            } else {
                cout << "UWAGA: nie da sie wczytac pliku lancucha, a kopii nie udalo sie zrobic.\n";
                wy.close();
                remove(kopia.c_str());
            }
        }
        pamiec = nowy;
        pamietanyPlik = plikLancucha;
        pamietanyRozmiar = (long long)st.st_size;
        pamietanyCzas = (long long)st.st_mtime;
        pamietanyLicznik = licznik;
        return pamiec;
    }

    // Skladamy kandydata: nasz lancuch obciety do `wspolny + 1` blokow + nowe bloki.
    Blockchain zlozKandydata(const Blockchain& moj, long long wspolny, const vector<Blok>& noweBloki) {
        Blockchain kandydat = moj;
        kandydat.przytnijDo((int)(wspolny + 1));
        kandydat.dolaczBloki(noweBloki);
        return kandydat;
    }

    // ---- LISTA OBECNOSCI (od 0.23) ----
    // Pamiec zgloszen trzymana tylko w RAM (restart seeda = pusta lista, po minucie
    // odbudowana). Klucz mapy = losowy numer sesji programu.
    const long long WAZNOSC_OBECNOSCI_S = 10 * 60;
    const size_t MAKS_WPISOW_OBECNOSCI = 500;
    const int MAKS_SESJI_Z_JEDNEGO_IP = 4;
    const size_t MAKS_WIDOCZNYCH_W_ODPOWIEDZI = 200;
    const size_t MAKS_DLUGOSC_PSEUDONIMU = 32;  // znakow (UTF-8)
    const size_t MAKS_BAJTOW_PSEUDONIMU = 128;  // 32 znaki x najwyzej 4 bajty

    struct WpisObecnosci {
        string ip;
        bool widoczny = false;
        string klucz;
        string nazwa;
        long long czas = 0;
    };

    // Pseudonim: poprawny UTF-8, bez znakow sterujacych i niewidocznych, najwyzej MAKS_DLUGOSC_PSEUDONIMU
    // znakow I MAKS_BAJTOW_PSEUDONIMU bajtow. Dawna wersja liczyla tylko bajty poczatkowe UTF-8, wiec
    // "a" + milion bajtow 0x80 przechodzilo w calosci (OOM seeda) - patrz oczyscTekstUzytkownika.
    string oczyscPseudonim(const string& tekst) {
        return oczyscTekstUzytkownika(tekst, MAKS_DLUGOSC_PSEUDONIMU, MAKS_BAJTOW_PSEUDONIMU);
    }

    bool czyIdSesji(const string& s) {
        return s.size() >= 16 && s.size() <= 64 && Transakcja::czyHexMale(s, s.size());
    }

    // Zapytanie:  OBECNOSC \n <idSesji> \n <0|1> \n <klucz|-> \n <pseudonim|->
    // Odpowiedz:  OBECNI \n <online> \n <n> \n n x "<klucz> <sekundTemu> <pseudonim>"
    string obsluzObecnosc(Czytnik& cz) {
        static mutex zamek;
        static map<string, WpisObecnosci> wpisy;

        string id, flaga, klucz, nazwa;
        if (!cz.linia(id) || !cz.linia(flaga) || !cz.linia(klucz)) return "";
        if (!cz.linia(nazwa)) nazwa.clear();
        if (!czyIdSesji(id) || (flaga != "0" && flaga != "1")) return "";
        if (klucz == "-") klucz.clear();
        nazwa = oczyscPseudonim(nazwa == "-" ? "" : nazwa);
        bool widoczny = flaga == "1" && Transakcja::czyHexMale(klucz, 64) && !nazwa.empty();
        if (!widoczny) { klucz.clear(); nazwa.clear(); }

        const long long teraz = (long long)time(nullptr);
        const string ip = adresBiezacegoPolaczenia();

        lock_guard<mutex> z(zamek);
        for (auto it = wpisy.begin(); it != wpisy.end();) {
            if (teraz - it->second.czas > WAZNOSC_OBECNOSCI_S || it->second.czas > teraz + 60) it = wpisy.erase(it);
            else ++it;
        }
        auto it = wpisy.find(id);
        if (it != wpisy.end() && it->second.ip != ip) {
            // Ten sam numer sesji z innego adresu (zmiana IP albo podszywanie) - stary wpis znika.
            wpisy.erase(it);
            it = wpisy.end();
        }
        if (it == wpisy.end()) {
            int zTegoIp = 0;
            for (const auto& w : wpisy) if (w.second.ip == ip) zTegoIp++;
            if (wpisy.size() < MAKS_WPISOW_OBECNOSCI && zTegoIp < MAKS_SESJI_Z_JEDNEGO_IP) {
                it = wpisy.emplace(id, WpisObecnosci{}).first;
            }
        }
        if (it != wpisy.end()) {
            it->second.ip = ip;
            it->second.widoczny = widoczny;
            it->second.klucz = klucz;
            it->second.nazwa = nazwa;
            it->second.czas = teraz;
        }

        // Widoczni od najswiezszych; jeden adres portfela = jeden wpis (najswiezszy).
        vector<const WpisObecnosci*> widoczni;
        for (const auto& w : wpisy) if (w.second.widoczny) widoczni.push_back(&w.second);
        sort(widoczni.begin(), widoczni.end(), [](const WpisObecnosci* a, const WpisObecnosci* b) { return a->czas > b->czas; });
        set<string> byly;
        string lista;
        size_t n = 0;
        for (const WpisObecnosci* w : widoczni) {
            if (n >= MAKS_WIDOCZNYCH_W_ODPOWIEDZI) break;
            if (!byly.insert(w->klucz).second) continue;
            lista += w->klucz + " " + to_string(teraz - w->czas) + " " + w->nazwa + "\n";
            n++;
        }
        return ZNACZNIK_PROTOKOLU + "OBECNI\n" + to_string(wpisy.size()) + "\n" + to_string(n) + "\n" + lista;
    }

    // ---- POCZEKALNIA PRZELEWOW (od 0.31) ----
    // Telefon (i kazdy program, ktory nie kopie) tylko PODPISUJE przelew i wysyla go wezlowi wiadomoscia PRZELEW.
    // Wezel trzyma go w PAMIECI (restart = pusta poczekalnia; nadawca moze wyslac ponownie) i oddaje kopiacym
    // wiadomoscia OCZEKUJACE - kopiacy wkladaja go do WLASNEGO bloku. Zasady lancucha sie nie zmieniaja: w bloku
    // to ten sam podpisany przelew co zawsze, a stare programy po prostu nie znaja tych wiadomosci.
    // Poczekalnia przyjmuje tylko przelew, ktory dzis przeszedlby do bloku (format, podpis, kwota, nowy numer,
    // nadawca ma srodki) i ma twarde limity, zeby nikt nie zapchal pamieci wezla.
    const size_t MAKS_PRZELEWOW_W_POCZEKALNI = 200;
    const size_t MAKS_PRZELEWOW_NADAWCY_W_POCZEKALNI = 5;
    const long long WAZNOSC_PRZELEWU_W_POCZEKALNI_S = 24 * 60 * 60;
    const long long MAKS_KWOTA_PRZELEWU_W_POCZEKALNI = 4000000000000000000LL; // jak MAKS_KWOTA_TRANSAKCJI w blockchain.cpp

    struct WpisPoczekalni {
        Transakcja przelew;
        long long czas = 0;
    };

    string kluczPrzelewu(const Transakcja& t) { return t.nadawcaKluczPubliczny + ":" + t.id; }

    // "nadawca|odbiorca|kwota|tresc|id|podpis" - dokladnie ten zapis, ktory idzie do bloku (Transakcja::doTekstu).
    bool parsujPrzelew(const string& linia, Transakcja& t) {
        string pola[6];
        size_t start = 0;
        for (int i = 0; i < 6; i++) {
            const size_t koniec = (i == 5) ? string::npos : linia.find('|', start);
            if (i < 5 && koniec == string::npos) return false;
            pola[i] = linia.substr(start, koniec == string::npos ? string::npos : koniec - start);
            if (i < 5) start = koniec + 1;
        }
        if (pola[5].find('|') != string::npos) return false;
        long long kwota = 0;
        if (!naLiczbe(pola[2], kwota)) return false;
        t = Transakcja();
        t.nadawcaKluczPubliczny = pola[0];
        t.odbiorcaKluczPubliczny = pola[1];
        t.kwota = kwota;
        t.tresc = pola[3];
        t.id = pola[4];
        t.podpis = pola[5];
        return t.doTekstu() == linia; // zapis kanoniczny (np. bez "+5" ani "007" w kwocie)
    }

    // Czy przelew nadaje sie do poczekalni (bez patrzenia na lancuch): format, podpis, kwota.
    bool czyPrzelewDoPoczekalni(const Transakcja& t) {
        if (t.nadawcaKluczPubliczny.empty()) return false;
        if (!t.czyPoprawnyFormat()) return false;
        if (t.kwota < MIN_KWOTA_PRZELEWU || t.kwota > MAKS_KWOTA_PRZELEWU_W_POCZEKALNI) return false;
        return t.czyPodpisPoprawny();
    }

    // Jedno przejscie po lancuchu: salda wskazanych nadawcow i to, ktore z podanych numerow przelewow
    // ("nadawca:id") juz sa w lancuchu.
    struct StanDlaPoczekalni {
        map<string, long long> salda;
        set<string> wLancuchu;
    };
    StanDlaPoczekalni stanDlaPoczekalni(const Blockchain& lancuch, const set<string>& nadawcy, const set<string>& numery) {
        StanDlaPoczekalni s;
        for (const string& n : nadawcy) s.salda[n] = 0;
        for (const Blok& b : lancuch.pobierzLancuch()) {
            for (const Transakcja& t : b.transakcje) {
                auto o = s.salda.find(t.odbiorcaKluczPubliczny);
                if (o != s.salda.end()) o->second += t.kwota;
                if (t.nadawcaKluczPubliczny.empty()) continue;
                auto n = s.salda.find(t.nadawcaKluczPubliczny);
                if (n != s.salda.end()) n->second -= t.kwota;
                if (!t.id.empty() && !numery.empty()) {
                    const string k = kluczPrzelewu(t);
                    if (numery.count(k)) s.wLancuchu.insert(k);
                }
            }
        }
        return s;
    }

    struct Poczekalnia {
        mutex zamek;
        vector<WpisPoczekalni> wpisy;
        string hashOstatniegoPrzegladu;
        long long czasOstatniegoPrzegladu = 0;
    };
    Poczekalnia& poczekalnia() {
        static Poczekalnia p;
        return p;
    }

    // Wywolywac pod zamkiem poczekalni. Usuwa przeterminowane, te, ktore juz weszly do lancucha, i te, na
    // ktore nadawcy zabraklo srodkow (np. wydal je w innym przelewie). Pelny przeglad tylko gdy zmienil sie
    // szczyt lancucha (albo minela minuta) - przy kazdym zapytaniu byloby to niepotrzebne liczenie.
    void przegladPoczekalni(Poczekalnia& p, const Blockchain& lancuch, long long teraz) {
        for (auto it = p.wpisy.begin(); it != p.wpisy.end();) {
            if (teraz - it->czas > WAZNOSC_PRZELEWU_W_POCZEKALNI_S || it->czas > teraz + 60) it = p.wpisy.erase(it);
            else ++it;
        }
        if (p.wpisy.empty()) return;
        const vector<Blok>& c = lancuch.pobierzLancuch();
        const string szczyt = c.empty() ? string() : c.back().aktualnyHash;
        if (szczyt == p.hashOstatniegoPrzegladu && teraz - p.czasOstatniegoPrzegladu < 60 && teraz >= p.czasOstatniegoPrzegladu) return;
        p.hashOstatniegoPrzegladu = szczyt;
        p.czasOstatniegoPrzegladu = teraz;

        set<string> nadawcy, numery;
        for (const WpisPoczekalni& w : p.wpisy) {
            nadawcy.insert(w.przelew.nadawcaKluczPubliczny);
            numery.insert(kluczPrzelewu(w.przelew));
        }
        const StanDlaPoczekalni stan = stanDlaPoczekalni(lancuch, nadawcy, numery);
        map<string, long long> wydane;
        for (auto it = p.wpisy.begin(); it != p.wpisy.end();) {
            const Transakcja& t = it->przelew;
            long long& w = wydane[t.nadawcaKluczPubliczny];
            if (stan.wLancuchu.count(kluczPrzelewu(t)) || w + t.kwota > stan.salda.at(t.nadawcaKluczPubliczny)) {
                it = p.wpisy.erase(it);
                continue;
            }
            w += t.kwota;
            ++it;
        }
    }

    // Zapytanie:  PRZELEW \n <nadawca|odbiorca|kwota|tresc|id|podpis> \n
    // Odpowiedz:  PRZELEWODP \n <status> \n
    // Statusy: PRZYJETO (czeka na kopiacego), JUZJEST (ten sam przelew juz czeka), JUZWLANCUCHU,
    //          ZAMALOSRODKOW, PELNA (za duzo oczekujacych), ODRZUCONO (zly format, podpis albo kwota).
    // Wspolna czesc wiadomosci PRZELEW i dodajDoLokalnejPoczekalni (od 0.32): przelew ma juz sprawdzony format i
    // podpis (czyPrzelewDoPoczekalni); tu patrzymy na lancuch i na to, co juz czeka.
    WynikPrzelewuDoPoczekalni przyjmijDoPoczekalni(const Transakcja& t, const string& plikLancucha) {
        const long long teraz = (long long)time(nullptr);
        Poczekalnia& p = poczekalnia();
        lock_guard<mutex> z(p.zamek);
        shared_ptr<const Blockchain> lancuch = wczytajZPamieciPodrecznej(plikLancucha);
        przegladPoczekalni(p, *lancuch, teraz);

        const string klucz = kluczPrzelewu(t);
        size_t odTegoNadawcy = 0;
        long long wydane = t.kwota;
        for (const WpisPoczekalni& w : p.wpisy) {
            if (kluczPrzelewu(w.przelew) == klucz) return WynikPrzelewuDoPoczekalni::JuzJest;
            if (w.przelew.nadawcaKluczPubliczny == t.nadawcaKluczPubliczny) { odTegoNadawcy++; wydane += w.przelew.kwota; }
        }
        const StanDlaPoczekalni stan = stanDlaPoczekalni(*lancuch, { t.nadawcaKluczPubliczny }, { klucz });
        if (stan.wLancuchu.count(klucz)) return WynikPrzelewuDoPoczekalni::JuzWLancuchu;
        if (p.wpisy.size() >= MAKS_PRZELEWOW_W_POCZEKALNI || odTegoNadawcy >= MAKS_PRZELEWOW_NADAWCY_W_POCZEKALNI) return WynikPrzelewuDoPoczekalni::Pelna;
        if (wydane > stan.salda.at(t.nadawcaKluczPubliczny)) return WynikPrzelewuDoPoczekalni::ZaMaloSrodkow;

        WpisPoczekalni w;
        w.przelew = t;
        w.czas = teraz;
        p.wpisy.push_back(w);
        cout << "Poczekalnia: przyjeto przelew (" << p.wpisy.size() << " oczekujacych).\n";
        return WynikPrzelewuDoPoczekalni::Przyjety;
    }

    string obsluzPrzelew(Czytnik& cz, const string& plikLancucha) {
        auto odp = [](const string& status) { return ZNACZNIK_PROTOKOLU + "PRZELEWODP\n" + status + "\n"; };
        string linia;
        Transakcja t;
        if (!cz.linia(linia) || !parsujPrzelew(linia, t) || !czyPrzelewDoPoczekalni(t)) return odp("ODRZUCONO");
        switch (przyjmijDoPoczekalni(t, plikLancucha)) {
            case WynikPrzelewuDoPoczekalni::Przyjety: return odp("PRZYJETO");
            case WynikPrzelewuDoPoczekalni::JuzJest: return odp("JUZJEST");
            case WynikPrzelewuDoPoczekalni::JuzWLancuchu: return odp("JUZWLANCUCHU");
            case WynikPrzelewuDoPoczekalni::ZaMaloSrodkow: return odp("ZAMALOSRODKOW");
            case WynikPrzelewuDoPoczekalni::Pelna: return odp("PELNA");
            default: return odp("ODRZUCONO");
        }
    }

    // Zapytanie:  OCZEKUJACE \n
    // Odpowiedz:  PRZELEWY \n <n> \n n x "<nadawca|odbiorca|kwota|tresc|id|podpis>"
    string obsluzOczekujace(const string& plikLancucha) {
        const long long teraz = (long long)time(nullptr);
        Poczekalnia& p = poczekalnia();
        lock_guard<mutex> z(p.zamek);
        shared_ptr<const Blockchain> lancuch = wczytajZPamieciPodrecznej(plikLancucha);
        przegladPoczekalni(p, *lancuch, teraz);
        string lista;
        for (const WpisPoczekalni& w : p.wpisy) lista += w.przelew.doTekstu() + "\n";
        return ZNACZNIK_PROTOKOLU + "PRZELEWY\n" + to_string(p.wpisy.size()) + "\n" + lista;
    }

    // ---- strona SERWERA (listener) ----
    string obsluzPakietBezPodpisu(const string& pakiet, Blockchain& mojLancuch, int port, const string& plikLancucha,
                                  const string& plikWezlow, const string& kluczWlasciciela) {
        Czytnik cz(pakiet);
        string l;
        if (!cz.linia(l) || l != WERSJA_PROTOKOLU) return "";
        string typ;
        if (!cz.linia(typ)) return "";

        if (typ == "STAN") {
            long long wysokoscKlienta = 0, liczbaWpisow = 0;
            unsigned long long pracaKlienta = 0;
            if (!czytajLiczbe(cz, wysokoscKlienta) || !czytajPrace(cz, pracaKlienta) || !czytajLiczbe(cz, liczbaWpisow)) return "";
            if (liczbaWpisow < 0 || liczbaWpisow > MAKS_WPISOW_LOKATORA) return "";

            vector<WpisLokatora> lokator;
            for (long long i = 0; i < liczbaWpisow; i++) {
                string wiersz;
                if (!cz.linia(wiersz)) return "";
                size_t spacja = wiersz.find(' ');
                long long indeks;
                if (spacja == string::npos || !naLiczbe(wiersz.substr(0, spacja), indeks)) return "";
                lokator.push_back({ indeks, wiersz.substr(spacja + 1) });
            }
            zapamietajWezly(cz.reszta(), plikWezlow, port);
            string wezlyOdp = wezlyDoWyslania(plikWezlow);

            shared_ptr<const Blockchain> moj = wczytajZPamieciPodrecznej(plikLancucha);
            const vector<Blok>& c = moj->pobierzLancuch();
            const unsigned long long mojaPraca = moj->praca();

            long long wspolny = -1;
            for (const auto& w : lokator) { // lokator jest malejacy - pierwszy trafiony to najwyzszy wspolny
                if (w.indeks >= 0 && (size_t)w.indeks < c.size() && c[(size_t)w.indeks].aktualnyHash == w.hash) {
                    wspolny = w.indeks;
                    break;
                }
            }
            if (wspolny < 0) return zbudujOdpowiedz("INNASIEC", (long long)c.size(), mojaPraca, -1, 0, "", wezlyOdp);

            long long ile = 0;
            string bloki;
            if (mojaPraca > pracaKlienta) { // nasz lancuch ma wiecej pracy - dosylamy to, czego klientowi brakuje
                ile = (long long)ileBlokowWLimicie(c, (size_t)(wspolny + 1), (size_t)PORCJA_BLOKOW);
                if (ile > 0) bloki = serializujBloki(c, (size_t)(wspolny + 1), (size_t)ile);
            }
            return zbudujOdpowiedz("OK", (long long)c.size(), mojaPraca, wspolny, ile, bloki, wezlyOdp);
        }

        if (typ == "BLOKI") {
            long long od = 0, liczba = 0, bajty = 0;
            string hashPoprzednika;
            if (!czytajLiczbe(cz, od) || !cz.linia(hashPoprzednika)) return "";
            if (!czytajDwieLiczby(cz, liczba, bajty) || liczba < 0 || bajty < 0) return "";
            if (liczba > MAKS_BLOKOW_ROZJAZDU_W_RAMCE) return "";
            string tekstBlokow;
            if (!cz.bajty((size_t)bajty, tekstBlokow)) return "";
            zapamietajWezly(cz.reszta(), plikWezlow, port);
            string wezlyOdp = wezlyDoWyslania(plikWezlow);

            auto odpowiedzStanu = [&](const string& status) {
                shared_ptr<const Blockchain> aktualny = wczytajZPamieciPodrecznej(plikLancucha);
                return zbudujOdpowiedz(status, aktualny->iloscBlokow(), aktualny->praca(), -1, 0, "", wezlyOdp);
            };

            if (od < 1) return odpowiedzStanu("ODRZUCONO"); // genezy nie podmieniamy
            vector<Blok> nowe;
            // Parser SCISLY (indeksPierwszego = od): zla/pusta transakcja albo nieciagla numeracja = odrzucenie
            // od razu, bez budowania w pamieci setek MB (patrz zapis.h).
            if (!deserializujBloki(tekstBlokow, nowe, (size_t)liczba, od) || (long long)nowe.size() != liczba || liczba == 0) return odpowiedzStanu("ODRZUCONO");
            { string pusty; tekstBlokow.swap(pusty); } // surowy tekst blokow juz niepotrzebny

            shared_ptr<const Blockchain> moj = wczytajZPamieciPodrecznej(plikLancucha);
            const vector<Blok>& c = moj->pobierzLancuch();
            // Nowe bloki musza doczepiac sie do bloku, ktory FAKTYCZNIE mamy.
            if ((size_t)od > c.size() || c[(size_t)od - 1].aktualnyHash != hashPoprzednika || nowe[0].poprzedniHash != hashPoprzednika) return odpowiedzStanu("ODRZUCONO");

            // TANI test dowodu pracy PIERWSZEGO bloku, zanim cokolwiek skopiujemy (od 0.27). Trudnosc tego bloku
            // wynika z naszego wlasnego lancucha, wiec zle zapytanie kosztuje atakujacego prawdziwa prace
            // (ok. jeden blok), a nas jedno liczenie hasha - dawniej kazde zapytanie kopiowalo i walidowalo
            // caly lancuch (koszt rosnacy z jego dlugoscia).
            {
                const string cel = celDlaTrudnosci(moj->trudnoscBloku((size_t)od));
                if (nowe[0].aktualnyHash != nowe[0].generujHash() || !(nowe[0].aktualnyHash < cel)) {
                    cout << "Pierwszy odebrany blok nie ma dowodu pracy - odrzucam.\n";
                    return odpowiedzStanu("ODRZUCONO");
                }
            }

            // Jedno ciezkie przyjmowanie lancucha naraz: reszta czeka chwile, potem dostaje "ODRZUCONO" (i ponowi
            // przy nastepnej synchronizacji) - kilka rownoczesnych kandydatow trzymaloby kilka kopii lancucha w pamieci.
            static timed_mutex zamekCiezkich;
            unique_lock<timed_mutex> ciezki(zamekCiezkich, defer_lock);
            if (!ciezki.try_lock_for(chrono::seconds(5))) return odpowiedzStanu("ODRZUCONO");

            Blockchain kandydat = zlozKandydata(*moj, od - 1, nowe);
            // Pierwsze `od` blokow to nasz wlasny, juz sprawdzony lancuch - pelna kontrola
            // tylko dla nowych blokow.
            if (!kandydat.czyLancuchPoprawny((size_t)od)) {
                cout << "Otrzymane bloki tworza niepoprawny lancuch - odrzucam.\n";
                return odpowiedzStanu("ODRZUCONO");
            }
            bool przyjeto = przyjmijJesliLepszy(mojLancuch, kandydat, plikLancucha, kluczWlasciciela);
            // Pelna porcja zwykle oznacza, ze kolejne dopiero nadchodza - rozsylamy dalej
            // dopiero po ostatniej (krotszej), zeby nie lawinowac przy dlugim pobieraniu.
            if (przyjeto && liczba < PORCJA_BLOKOW) {
                rozglosWTle(plikWezlow, port, plikLancucha, kluczWlasciciela);
            }
            return odpowiedzStanu(przyjeto ? "PRZYJETO" : "ODRZUCONO");
        }

        if (typ == "OBECNOSC") return obsluzObecnosc(cz);
        if (typ == "PRZELEW") return obsluzPrzelew(cz, plikLancucha);
        if (typ == "OCZEKUJACE") return obsluzOczekujace(plikLancucha);

        return "";
    }

    // Seed z kluczem podpisu (od seeda 0.15 / programu 0.37): gdy zapytanie konczy sie wierszem "LOS <numer>", odpowiedz
    // ODP albo OBECNI dostaje na koncu podpis. Bez wiersza LOS (kazdy stary program) odpowiedz jest DOKLADNIE ta sama
    // co dawniej. Program na komputerze nie ma klucza podpisu, wiec nigdy nie podpisuje.
    string obsluzPakiet(const string& pakiet, Blockchain& mojLancuch, int port, const string& plikLancucha,
                        const string& plikWezlow, const string& kluczWlasciciela) {
        string odpowiedz = obsluzPakietBezPodpisu(pakiet, mojLancuch, port, plikLancucha, plikWezlow, kluczWlasciciela);
        if (odpowiedz.empty() || !podpisSeeda::czyMamKluczPodpisu()) return odpowiedz;
        const bool doPodpisu = odpowiedz.compare(0, 9, "EJC4\nODP\n") == 0 || odpowiedz.compare(0, 12, "EJC4\nOBECNI\n") == 0;
        string los;
        if (doPodpisu && podpisSeeda::losZZapytania(pakiet, los)) podpisSeeda::dopiszPodpis(odpowiedz, los);
        return odpowiedz;
    }

    // ---- strona KLIENTA ----
    enum class KodWymiany { Blad, StaryProtokol, Ok };

    // Klucz publiczny podpisu wbudowanego seeda ip:port (od 0.37). Pusty = to nie jest wbudowany seed albo seed nie
    // ma jeszcze klucza w konfiguracja.h - wtedy niczego nie podpisujemy ani nie sprawdzamy (zachowanie jak dawniej).
    string kluczPodpisuWbudowanegoSeeda(const string& ip, int port) {
        for (const WbudowanySeed& s : WBUDOWANE_SEEDY) {
            if (ip == s.ip && port == s.port && s.kluczPodpisu != nullptr) return s.kluczPodpisu;
        }
        return "";
    }

    // Jedna wymiana: wysyla `zapytanie`, odbiera i rozpakowuje odpowiedz.
    // Wobec wbudowanego seeda z kluczem dopisuje do zapytania losowy numer i sprawdza podpis odpowiedzi (od 0.37).
    // Odpowiedz bez waznego podpisu NIE jest wiarygodna: nie bierzemy z niej listy wezlow (mozna by nia podmienic
    // adresy w naszej liscie), a wolajacy nie moze na niej opierac pieczatki (patrz `niewiarygodna`). Bloki z takiej
    // odpowiedzi przyjmujemy dalej - kazdy blok sprawdzamy sami (dowod pracy, zasady, checkpointy, pieczatka).
    KodWymiany wymien(const string& ip, int port, const string& zapytanie, OdpowiedzSieci& odp,
                      const string& plikWezlow, int mojPort) {
        const string kluczSeeda = kluczPodpisuWbudowanegoSeeda(ip, port);
        string los, doWyslania;
        const string* wysylane = &zapytanie;
        if (!kluczSeeda.empty()) {
            los = podpisSeeda::noweLos();
            if (los.empty()) return KodWymiany::Blad; // brak losowosci - nie wysylamy nic
            doWyslania = podpisSeeda::dopiszLos(zapytanie, los);
            wysylane = &doWyslania;
        }
        string surowa;
        if (!polaczWymienDane(ip, port, *wysylane, surowa)) return KodWymiany::Blad;
        // Wezel, ktory przyjal polaczenie i milczy (albo odciety limitem), to NIE "stary protokol" - dawniej
        // dostawal za to zerowa kare i blokowal kazdy cykl na 15+ s; teraz wpada w normalne wycofywanie.
        if (surowa.empty()) return KodWymiany::Blad;
        odp.seedZKluczem = !kluczSeeda.empty();
        odp.podpisDobry = false;
        if (odp.seedZKluczem) {
            string tresc;
            if (podpisSeeda::sprawdzOdpowiedz(surowa, los, kluczSeeda, &tresc) == podpisSeeda::WynikSprawdzenia::Dobry) {
                odp.podpisDobry = true;
                surowa.swap(tresc);
            } else {
                cout << "UWAGA: odpowiedz wbudowanego seeda " << ip << ":" << port
                     << " nie ma waznego podpisu - nie ufam jej liscie wezlow.\n";
            }
        }
        if (!rozpakujOdpowiedz(surowa, odp)) return KodWymiany::StaryProtokol; // druga strona nie zna EJC4
        // Niewiarygodny "INNASIEC" (ktos podszywa sie pod seed) nie moze nas przekonac, ze seed jest w innej sieci.
        if (odp.niewiarygodna() && odp.status == "INNASIEC") return KodWymiany::Blad;
        if (!odp.niewiarygodna()) zapamietajWezly(odp.daneWezlow, plikWezlow, mojPort);
        return KodWymiany::Ok;
    }

    // Czy dodatkowe (podpisane) transakcje da sie wykonac na szczycie `lancuch`:
    // kazdy nadawca musi miec dosc srodkow na wszystkie swoje transakcje z tej listy.
    // Dodatkowo: kazdy przelew musi miec poprawny, NOWY numer (id) - takiego przelewu
    // nie moze juz byc w lancuchu (blok z powtorzeniem zostalby odrzucony przez siec).
    bool czyTransakcjeMozliwe(const Blockchain& lancuch, const vector<Transakcja>& transakcje) {
        map<string, long long> wydatki;
        set<string> numery;
        for (const auto& t : transakcje) {
            if (t.nadawcaKluczPubliczny.empty()) continue;
            if (t.kwota <= 0) return false;
            if (t.kwota < MIN_KWOTA_PRZELEWU) return false; // od 0.27 - nie tworzymy przelewow, ktore siec odrzuci
            if (!Transakcja::czyPoprawneId(t.id)) return false;
            if (!numery.insert(t.nadawcaKluczPubliczny + ":" + t.id).second) return false;
            wydatki[t.nadawcaKluczPubliczny] += t.kwota;
        }
        if (!numery.empty()) {
            for (const auto& b : lancuch.pobierzLancuch()) {
                for (const auto& t : b.transakcje) {
                    if (!t.id.empty() && numery.count(t.nadawcaKluczPubliczny + ":" + t.id)) return false;
                }
            }
        }
        for (const auto& w : wydatki) {
            if (lancuch.obliczSaldo(w.first) < w.second) return false;
        }
        return true;
    }

    // Program pieczetuje dopiero, gdy WBUDOWANY seed potwierdzi, ze ma ten sam blok. Pytamy zwyklym STAN (lokator =
    // ten blok i geneza) - zadnej nowej wiadomosci, wiec dziala tez ze starszym seedem. Deklarujemy najwieksza
    // mozliwa prace, zeby seed niczego nam przy tym nie przysylal.
    void pieczetujPoPotwierdzeniu(const string& ip, int port, const string& plikLancucha, const string& plikWezlow, int mojPort) {
        bool wbudowany = false;
        for (const WbudowanySeed& s : WBUDOWANE_SEEDY) wbudowany = wbudowany || (ip == s.ip && port == s.port);
        if (!wbudowany) return;
        shared_ptr<const Blockchain> moj = wczytajZPamieciPodrecznej(plikLancucha);
        const long long cel = blokDoPieczatki(*moj, plikLancucha);
        if (cel < 0) return;
        const string hash = moj->pobierzLancuch()[(size_t)cel].aktualnyHash;
        const string zapytanie = ZNACZNIK_PROTOKOLU + "STAN\n" + to_string(moj->iloscBlokow()) + "\n"
            + to_string(ULLONG_MAX) + "\n2\n" + to_string(cel) + " " + hash + "\n0 "
            + HASH_GENEZY + "\n" + wezlyDoWyslania(plikWezlow);
        OdpowiedzSieci odp;
        if (wymien(ip, port, zapytanie, odp, plikWezlow, mojPort) != KodWymiany::Ok) return;
        // Od 0.37: gdy seed ma klucz, "potwierdzenie" musi byc przez niego PODPISANE - inaczej ktos po drodze
        // moglby nas przekonac, ze jego blok jest wspolny z seedem, i zamurowac nas na swojej odnodze.
        if (odp.niewiarygodna()) return;
        if (odp.status != "OK" || odp.wspolny != cel) return;
        zapiszPieczatke(plikLancucha, cel, hash);
    }
}

static WynikSynchronizacji synchronizujZWezlemWewn(const string& adresIp, int port, const string& plikLancucha,
                                                    const string& plikWezlow, int mojPort, const string& kluczWlasciciela) {
    // Nasz lancuch ze wspolnej pamieci podrecznej (bez ponownego parsowania calego pliku).
    shared_ptr<const Blockchain> mojPtr = wczytajZPamieciPodrecznej(plikLancucha);
    const Blockchain& moj = *mojPtr;
    const unsigned long long pracaStartowa = moj.praca();

    // Lancuch roboczy powstaje DOPIERO przy pierwszym pobraniu (kopia naszego) i potem
    // rosnie w miejscu o kolejne porcje (kandydat = wspolny prefiks + pobrane bloki) -
    // bez kopiowania calego lancucha w kazdej rundzie.
    unique_ptr<Blockchain> roboczy;
    bool pobieralismy = false;
    // Najnizszy wspolny blok z calego pobierania - wszystko PRZED nim to nasz wlasny,
    // juz sprawdzony lancuch (pelna kontrola tylko od tego miejsca).
    long long najnizszyWspolny = (long long)moj.iloscBlokow() - 1;
    OdpowiedzSieci odp;

    for (int runda = 0; runda < MAKS_RUND_POBIERANIA; runda++) {
        string daneWezlow = wezlyDoWyslania(plikWezlow);
        KodWymiany kod = wymien(adresIp, port, zbudujZapytanieStan(roboczy ? *roboczy : moj, daneWezlow), odp, plikWezlow, mojPort);
        if (kod == KodWymiany::Blad) return WynikSynchronizacji::NieOsiagalny;
        if (kod == KodWymiany::StaryProtokol) return WynikSynchronizacji::StaryProtokol;
        if (odp.status == "INNASIEC") return WynikSynchronizacji::InnaSiec;
        if (odp.status != "OK") break;

        if (odp.liczbaBlokow == 0) break; // nic nowego do pobrania (serwer nie ma wiecej pracy)
        // Serwer przysyla bloki tylko wtedy, gdy deklaruje WIECEJ pracy niz my mielismy na starcie (od 0.27) -
        // inaczej to nie nasz protokol albo proba wpychania nam smieci.
        if (odp.praca <= pracaStartowa) {
            cout << "Wezel przysyla bloki, choc nie deklaruje wiecej pracy niz mamy - przerywam synchronizacje.\n";
            return WynikSynchronizacji::Zsynchronizowano;
        }
        // Wiecej niz porcja w jednej odpowiedzi = nie nasz protokol (albo proba zapchania pamieci).
        if (odp.liczbaBlokow > PORCJA_BLOKOW) {
            cout << "Wezel przyslal za duza porcje blokow - przerywam synchronizacje.\n";
            return WynikSynchronizacji::Zsynchronizowano;
        }
        // Ostatni wspolny blok musi byc blokiem, ktory FAKTYCZNIE mamy - sprawdzamy PRZED parsowaniem bloków.
        const size_t dlugoscBiezaca = roboczy ? roboczy->pobierzLancuch().size() : moj.pobierzLancuch().size();
        if (odp.wspolny < 0 || (size_t)odp.wspolny >= dlugoscBiezaca) break;

        vector<Blok> nowe;
        // Parser scisly: numeracja od wspolny+1, poprawne hashe i transakcje, powiazania kolejnych blokow.
        if (!deserializujBloki(odp.bloki, nowe, (size_t)odp.liczbaBlokow, odp.wspolny + 1) || (long long)nowe.size() != odp.liczbaBlokow) {
            cout << "Odebrane bloki sa uszkodzone - przerywam synchronizacje.\n";
            return WynikSynchronizacji::Zsynchronizowano;
        }
        if (!roboczy) roboczy.reset(new Blockchain(moj));

        roboczy->przytnijDo((int)(odp.wspolny + 1));
        roboczy->dolaczBloki(nowe);
        // Pobierana historia ma inny blok niz pieczatka - nie ciagniemy jej dalej (i tak zostalaby odrzucona).
        Pieczatka pieczatka;
        if (wczytajPieczatke(plikLancucha, pieczatka) && (long long)roboczy->iloscBlokow() > pieczatka.wysokosc
            && roboczy->pobierzLancuch()[(size_t)pieczatka.wysokosc].aktualnyHash != pieczatka.hash) {
            cout << "Wezel ma inna historie niz pieczatka na bloku #" << pieczatka.wysokosc << " - przerywam synchronizacje.\n";
            return WynikSynchronizacji::Zsynchronizowano;
        }
        pobieralismy = true;
        if (odp.wspolny < najnizszyWspolny) najnizszyWspolny = odp.wspolny;

        // Szybka kontrola KAZDEJ porcji od razu (hash zgodny z trescia + dowod pracy) - zeby
        // zlosliwy wezel nie mogl wpychac nam tysiecy porcji smieci, ktore wyszlyby dopiero
        // przy pelnej kontroli na koncu (a do tego czasu zajmowalyby pamiec).
        {
            const vector<Blok>& r = roboczy->pobierzLancuch();
            const size_t start = (size_t)odp.wspolny + 1;
            string cel = celDlaTrudnosci(roboczy->trudnoscBloku(start));
            for (size_t i = start; i < r.size(); i++) {
                // Trudnosc zmienia sie tylko na granicach okien - liczymy ja tylko tam.
                if (i != start && i % (size_t)OKNO_TRUDNOSCI == 0) cel = celDlaTrudnosci(roboczy->trudnoscBloku(i));
                if (r[i].aktualnyHash != r[i].generujHash() || !(r[i].aktualnyHash < cel)) {
                    cout << "Odebrany blok #" << i << " nie ma dowodu pracy - przerywam synchronizacje.\n";
                    return WynikSynchronizacji::Zsynchronizowano;
                }
                // Powiazanie z poprzednim blokiem i regula czasu (od 0.27): bez reguly czasu zlosliwy wezel
                // mogl zanizac trudnosc falszywymi znacznikami i wpychac nam miliony tanich blokow, ktore
                // pelna kontrola odrzucila dopiero na koncu - gdy pamiec byla juz zajeta.
                if (r[i].poprzedniHash != r[i - 1].aktualnyHash || !roboczy->czyCzasBlokuPoprawny(i, true)) {
                    cout << "Odebrany blok #" << i << " ma zly czas albo nie wiaze sie z poprzednim - przerywam synchronizacje.\n";
                    return WynikSynchronizacji::Zsynchronizowano;
                }
            }
        }
        if (roboczy->iloscBlokow() >= odp.wysokosc) break; // dogonilismy serwer
    }

    if (pobieralismy) {
        // Walidacja kandydata raz, na koncu (dowod pracy, trudnosc, czasy, salda, podpisy) -
        // pelna od najnizszego wspolnego bloku; wczesniejsze to nasz sprawdzony lancuch.
        if (!roboczy->czyLancuchPoprawny((size_t)(najnizszyWspolny + 1))) {
            cout << "Pobrany lancuch NIE jest poprawny - odrzucam.\n";
            return WynikSynchronizacji::Zsynchronizowano;
        }
        Blockchain tymczasowy;
        przyjmijJesliLepszy(tymczasowy, *roboczy, plikLancucha, kluczWlasciciela);
        return WynikSynchronizacji::Zsynchronizowano;
    }

    // Nic nie pobralismy. Jesli to MY mamy lancuch z wieksza praca - wypychamy serwerowi nasze bloki.
    // odp.wspolny pochodzi z sieci: musi wskazywac blok, ktory FAKTYCZNIE mamy (< c.size()), inaczej
    // "od = wspolny + 1" przepelnia sie (LLONG_MAX) i dalej czytamy poza lancuchem.
    if (odp.status == "OK" && odp.wspolny >= 0 && odp.wspolny < (long long)moj.pobierzLancuch().size()
        && pracaStartowa > odp.praca) {
        const vector<Blok>& c = moj.pobierzLancuch();
        long long od = odp.wspolny + 1;
        const long long koniec = (long long)c.size();
        bool pierwsza = true;
        while (od < koniec) {
            long long ile = (long long)ileBlokowWLimicie(c, (size_t)od, (size_t)PORCJA_BLOKOW);
            if (ile <= 0) break; // bez postepu nie ma sensu wysylac (i petla nigdy by sie nie skonczyla)
            string wezly = wezlyDoWyslania(plikWezlow);
            string pakiet = zbudujPushBlokow(od, c[(size_t)od - 1].aktualnyHash, ile,
                                              serializujBloki(c, (size_t)od, (size_t)ile), wezly);
            OdpowiedzSieci wynik;
            KodWymiany kod = wymien(adresIp, port, pakiet, wynik, plikWezlow, mojPort);
            if (kod != KodWymiany::Ok) return WynikSynchronizacji::Zsynchronizowano;

            if (wynik.status == "PRZYJETO") { od += ile; pierwsza = false; continue; }

            // Odrzucone. Przy rozjezdzie (nie przedluzenie) porcjami sie nie da - sprobuj
            // calego rozjazdu w jednej ramce, jesli miesci sie w limicie.
            if (pierwsza && ile < koniec - od && koniec - od <= MAKS_BLOKOW_ROZJAZDU_W_RAMCE) {
                long long reszta = koniec - od;
                string pakietCaly = zbudujPushBlokow(od, c[(size_t)od - 1].aktualnyHash, reszta,
                                                      serializujBloki(c, (size_t)od, (size_t)reszta), wezly);
                OdpowiedzSieci w2;
                wymien(adresIp, port, pakietCaly, w2, plikWezlow, mojPort);
            } else {
                cout << "Wezel odrzucil nasze bloki (rozjazd zbyt dlugi albo niepoprawne).\n";
            }
            break;
        }
    }
    return WynikSynchronizacji::Zsynchronizowano;
}

WynikSynchronizacji synchronizujZWezlem(const string& adresIp, int port, const string& plikLancucha,
                                         const string& plikWezlow, int mojPort, const string& kluczWlasciciela) {
    // Brak pamieci przy pobieraniu (np. 32-bitowy program i bardzo dlugi lancuch od obcego wezla)
    // konczy synchronizacje z tym wezlem, a nie caly program.
    try {
        const WynikSynchronizacji wynik = synchronizujZWezlemWewn(adresIp, port, plikLancucha, plikWezlow, mojPort, kluczWlasciciela);
        if (wynik == WynikSynchronizacji::Zsynchronizowano) pieczetujPoPotwierdzeniu(adresIp, port, plikLancucha, plikWezlow, mojPort);
        return wynik;
    } catch (const bad_alloc&) {
        cout << "Brak pamieci podczas synchronizacji - przerywam synchronizacje z tym wezlem.\n";
        return WynikSynchronizacji::Zsynchronizowano;
    }
}

bool wczytajPieczatke(const string& plikLancucha, Pieczatka& pieczatka) {
    ifstream we(plikPieczatki(plikLancucha));
    Pieczatka p;
    string geneza;
    if (!(we >> p.wysokosc >> p.hash >> geneza)) return false;
    if (geneza != HASH_GENEZY || p.wysokosc < 1 || p.hash.size() != 64) return false;
    pieczatka = p;
    return true;
}

void postawPieczatke(const string& plikLancucha) {
    shared_ptr<const Blockchain> moj = wczytajZPamieciPodrecznej(plikLancucha);
    const long long cel = blokDoPieczatki(*moj, plikLancucha);
    if (cel >= 0) zapiszPieczatke(plikLancucha, cel, moj->pobierzLancuch()[(size_t)cel].aktualnyHash);
}

mutex& mutexPlikuLancucha() {
    static mutex zamek;
    return zamek;
}

int potwierdzeniaPrzelewu(const Blockchain& lancuch, const Transakcja& przelew) {
    const vector<Blok>& c = lancuch.pobierzLancuch();
    // Od szczytu w dol - wyslany przelew jest zwykle w jednym z ostatnich blokow.
    for (size_t i = c.size(); i-- > 0;) {
        for (const Transakcja& t : c[i].transakcje) {
            if (t.id == przelew.id && t.nadawcaKluczPubliczny == przelew.nadawcaKluczPubliczny) {
                return (int)(c.size() - i);
            }
        }
    }
    return 0;
}

vector<Transakcja> przelewyDoPonownegoDolaczenia(const Blockchain& lancuch, const vector<Transakcja>& oczekujace) {
    vector<Transakcja> wybrane;
    for (const Transakcja& t : oczekujace) {
        if (wybrane.size() + 1 >= MAKS_TRANSAKCJI_W_BLOKU) break; // miejsce na nagrode
        if (potwierdzeniaPrzelewu(lancuch, t) > 0) continue;       // jest w lancuchu - nic do roboty
        // Po kolei, razem z juz wybranymi: przelew, na ktory po przepisaniu lancucha zabraklo
        // srodkow, po prostu pomijamy (zostaje na liscie), zamiast blokowac pozostale.
        vector<Transakcja> proba = wybrane;
        proba.push_back(t);
        if (czyTransakcjeMozliwe(lancuch, proba)) wybrane.push_back(t);
    }
    return wybrane;
}

WynikKopania wykopBlok(const string& kluczKopiacego, const string& plikLancucha,
                       const vector<Transakcja>& dodatkoweTransakcje,
                       const function<bool()>& czyPrzerwac, Blockchain* wynik) {
    auto przerwano = [&]() { return czyPrzerwac && czyPrzerwac(); };

    for (;;) {
        if (przerwano()) return WynikKopania::Przerwano;

        // 1. Pod zamkiem: aktualny szczyt z pliku, przygotowany blok i jego cel.
        optional<Blok> kandydat;
        string cel;
        unsigned long long wersja = 0;
        {
            lock_guard<mutex> zamek(mutexPlikuLancucha());
            shared_ptr<const Blockchain> stan = wczytajZPamieciPodrecznej(plikLancucha);
            wersja = licznikZapisowLancucha();
            if (!dodatkoweTransakcje.empty() && !czyTransakcjeMozliwe(*stan, dodatkoweTransakcje)) {
                return WynikKopania::TransakcjaNiemozliwa;
            }
            kandydat.emplace(stan->przygotujNastepnyBlok(kluczKopiacego, dodatkoweTransakcje));
            cel = celDlaTrudnosci(stan->trudnoscBloku((size_t)stan->iloscBlokow()));
        }

        // 2. BEZ zamka: wlasciwe kopanie (moze trwac minute). Przerywamy, gdy uzytkownik
        // zatrzyma kopanie albo gdy lancuch sie zmieni (np. przyszedl blok z sieci) -
        // wtedy kopanie dalej na starym szczycie byloby strata czasu.
        bool znaleziono = kandydat->kopBlok(cel, [&]() {
            return przerwano() || licznikZapisowLancucha() != wersja;
        });
        if (!znaleziono) continue; // gora petli: albo koniec (przerwano), albo nowy szczyt

        // 3. Pod zamkiem: dopinamy, jesli szczyt nadal ten sam; inaczej od nowa.
        {
            lock_guard<mutex> zamek(mutexPlikuLancucha());
            Blockchain aktualny = *wczytajZPamieciPodrecznej(plikLancucha);
            if (!aktualny.dolaczWykopanyBlok(*kandydat)) continue;
            if (!zapiszLancuch(aktualny, plikLancucha)) return WynikKopania::BladZapisu;
            cout << "Wykopano blok #" << kandydat->indeks << " (" << kandydat->aktualnyHash.substr(0, 16) << "...).\n";
            if (wynik) *wynik = std::move(aktualny);
            return WynikKopania::Wykopano;
        }
    }
}

WynikRozgloszenia rozglosDoZnanychWezlow(const Blockchain& lancuch, const string& plikWezlow, int mojPort,
                                          const string& plikLancucha, const string& kluczWlasciciela) {
    // Tylko najnowsze wpisy - lista moze miec do MAKS_ZNANYCH_WEZLOW adresow (takze
    // podrzuconych przez obcych), a kazdy nieosiagalny to kilka sekund czekania.
    vector<Wezel> wezly = ostatnieWezly(wczytajZnaneWezly(plikWezlow), MAKS_WEZLOW_ROZGLOSZENIA);
    WynikRozgloszenia wynik;
    wynik.wszystkie = (int)wezly.size();
    for (const auto& w : wezly) {
        if (wyslijLancuchDoWezla(lancuch, w.ip, w.port, plikWezlow, mojPort, plikLancucha, kluczWlasciciela)) {
            cout << "Rozgloszono do " << w.ip << ":" << w.port << "\n";
            wynik.sukcesy++;
        } else {
            cout << "Nie udalo sie rozglosic do " << w.ip << ":" << w.port << " (offline?)\n";
        }
    }
    return wynik;
}

bool wyslijLancuchDoWezla(const Blockchain& lancuch, const string& adresIp, int port,
                           const string& plikWezlow, int mojPort,
                           const string& plikLancucha, const string& kluczWlasciciela) {
    // Zrodlem prawdy jest lancuch W PLIKU - synchronizacja przyrostowa (EJC4) sama
    // wybiera kierunek (pobranie albo wyslanie brakujacych blokow).
    (void)lancuch;
    if (plikLancucha.empty()) return false;
    WynikSynchronizacji wynik = synchronizujZWezlem(adresIp, port, plikLancucha, plikWezlow, mojPort, kluczWlasciciela);
    return wynik == WynikSynchronizacji::Zsynchronizowano;
}

void nasluchujIPrzyjmujLancuchyWPetli(Blockchain& mojLancuch, int port, const string& plikLancucha,
                                       const string& plikWezlow, const function<bool()>& czyPrzerwac,
                                       const function<void(bool)>& naGotowosc,
                                       const string& kluczWlasciciela) {
    nasluchujWPetli(port, czyPrzerwac, [&](const string& pakiet) -> string {
        // Tylko protokol sieci nr 2 (EJC4). Starsze programy (EJC3 i tryb pelnego
        // lancucha) naleza do pierwszej, niezgodnej sieci - dostaja pusta odpowiedz.
        if (pakiet.compare(0, ZNACZNIK_PROTOKOLU.size(), ZNACZNIK_PROTOKOLU) == 0) {
            return obsluzPakiet(pakiet, mojLancuch, port, plikLancucha, plikWezlow, kluczWlasciciela);
        }
        return "";
    }, naGotowosc);
}

int wyczyscWlasneWezly(const string& plikWezlow, int mojPort) {
    vector<Wezel> wezly = wczytajZnaneWezly(plikWezlow);
    vector<Wezel> pozostale;
    int usunieto = 0;
    for (const auto& w : wezly) {
        if (czyAdresToJaSam(w.ip, w.port, mojPort)) usunieto++;
        else pozostale.push_back(w);
    }
    if (usunieto > 0) nadpiszZnaneWezly(plikWezlow, pozostale);
    return usunieto;
}

string generujIdSesji() {
    static bool zainicjalizowano = false;
    if (!zainicjalizowano) {
        srand((unsigned)time(nullptr) ^ (unsigned)(size_t)&zainicjalizowano);
        zainicjalizowano = true;
    }

    ostringstream wyjscie;
    for (int i = 0; i < 8; i++) wyjscie << hex << (rand() % 16);
    return wyjscie.str();
}

bool rozgloszObecnoscWSieciLokalnej(int mojTcpPort, const string& idSesji, const string& mojKluczPubliczny,
                                      const string& mojaNazwaUzytkownika) {
    ostringstream komunikat;
    komunikat << PREFIKS_OGLOSZENIA << idSesji << " " << mojTcpPort << " "
              << (mojKluczPubliczny.empty() ? "-" : mojKluczPubliczny) << " "
              << (mojaNazwaUzytkownika.empty() ? "-" : mojaNazwaUzytkownika);
    return rozgloszObecnosc(PORT_WYKRYWANIA, komunikat.str());
}

void nasluchujObecnosciWPetli(int mojTcpPort, const string& idSesji, const string& plikWezlow,
                               const function<bool()>& czyPrzerwac,
                               const function<void(const string&, int)>& naNowyWezel) {
    (void)mojTcpPort;
    size_t dlugoscPrefiksu = string(PREFIKS_OGLOSZENIA).size();

    // Ograniczenie czestotliwosci (od 0.27): rozgloszenia przychodza co ok. 5 s, a kazde wymaga odczytu pliku
    // wezlow i (przy zalewie z sieci lokalnej) zalewalo watek okna sygnalami - przyjmujemy najwyzej jedno
    // rozgloszenie na adres na MIN_ODSTEP_OGLOSZEN_S sekund.
    const long long MIN_ODSTEP_OGLOSZEN_S = 3;
    const size_t MAKS_NADAWCOW_OGLOSZEN = 256;
    map<string, long long> ostatniePrzyjete;

    nasluchujOgloszenWPetli(PORT_WYKRYWANIA, czyPrzerwac, [&](const string& dane, const string& adresNadawcy) {
        if (dane.rfind(PREFIKS_OGLOSZENIA, 0) != 0) return; // nie nasz protokol - ignoruj
        // Rozgloszenia maja sens tylko z sieci lokalnej (RFC 1918): UDP 1699 nie powinno przyjmowac "wezlow"
        // wpisywanych z internetu (np. gdy router przekierowuje ten port) ani z adresow zarezerwowanych.
        if (!czyAdresSieciLokalnej(adresNadawcy)) return;
        {
            const long long teraz = (long long)time(nullptr);
            auto it = ostatniePrzyjete.find(adresNadawcy);
            if (it != ostatniePrzyjete.end() && teraz - it->second < MIN_ODSTEP_OGLOSZEN_S) return;
            if (it == ostatniePrzyjete.end() && ostatniePrzyjete.size() >= MAKS_NADAWCOW_OGLOSZEN) ostatniePrzyjete.clear();
            ostatniePrzyjete[adresNadawcy] = teraz;
        }

        istringstream tresc(dane.substr(dlugoscPrefiksu));
        string obcaSesja;
        int obcyPort;
        if (!(tresc >> obcaSesja >> obcyPort)) return;
        if (obcaSesja == idSesji) return; // wlasne ogloszenie
        // Numer sesji LAN to 8 cyfr hex (generujIdSesji) - akceptujemy 4-32 znaki hex; port w zakresie uzytkowym.
        if (obcaSesja.size() < 4 || obcaSesja.size() > 32 || !Transakcja::czyHexMale(obcaSesja, obcaSesja.size())
            || obcyPort < 1024 || obcyPort > 65535) return;

        string obcyKlucz;
        if (tresc >> obcyKlucz && obcyKlucz == "-") obcyKlucz.clear();

        // Nazwa to OSTATNIE pole i moze zawierac spacje - bierzemy reszte linii.
        string obcaNazwa;
        getline(tresc, obcaNazwa);
        size_t start = obcaNazwa.find_first_not_of(" \t");
        obcaNazwa = (start == string::npos) ? "" : obcaNazwa.substr(start);
        if (obcaNazwa == "-") obcaNazwa.clear();

        bool czyZnany = false;
        for (const auto& w : wczytajZnaneWezly(plikWezlow)) {
            if (w.ip == adresNadawcy && w.port == obcyPort) { czyZnany = true; break; }
        }

        // Wolamy zawsze (nie tylko dla nowych) - dzieki temu wezel poznany
        // wczesniej bez klucza/nazwy (np. dodany recznie) uzupelni je, gdy
        // tylko ten sam adres zacznie je rozglaszac przez LAN.
        dodajZnanyWezel(plikWezlow, adresNadawcy, obcyPort, obcyKlucz, obcaNazwa);
        if (!czyZnany && naNowyWezel) naNowyWezel(adresNadawcy, obcyPort);
    });
}

shared_ptr<const Blockchain> wczytajLancuchZPamieciPodrecznej(const string& plikLancucha) {
    return wczytajZPamieciPodrecznej(plikLancucha);
}

bool zglosObecnosc(const string& adresIp, int port, const string& idSesji, bool widoczny,
                   const string& kluczPubliczny, const string& nazwa, ListaObecnych& wynik) {
    wynik = ListaObecnych();
    const string pseudonim = oczyscPseudonim(nazwa);
    const bool pokaz = widoczny && Transakcja::czyHexMale(kluczPubliczny, 64) && !pseudonim.empty();
    string zapytanie = ZNACZNIK_PROTOKOLU + "OBECNOSC\n" + idSesji + "\n" + (pokaz ? "1" : "0") + "\n"
                     + (pokaz ? kluczPubliczny : "-") + "\n" + (pokaz ? pseudonim : "-") + "\n";
    // Od 0.37: wbudowany seed z kluczem podpisuje liste obecnych - bez waznego podpisu nie pokazujemy jej wcale
    // (ktos po drodze mogl wpisac dowolnych "obecnych" albo zawyzyc licznik).
    const string kluczSeeda = kluczPodpisuWbudowanegoSeeda(adresIp, port);
    string los;
    if (!kluczSeeda.empty()) {
        los = podpisSeeda::noweLos();
        if (los.empty()) return false;
        zapytanie = podpisSeeda::dopiszLos(zapytanie, los);
    }
    string surowa;
    if (!polaczWymienDane(adresIp, port, zapytanie, surowa)) return false;
    if (!kluczSeeda.empty()) {
        string tresc;
        if (podpisSeeda::sprawdzOdpowiedz(surowa, los, kluczSeeda, &tresc) != podpisSeeda::WynikSprawdzenia::Dobry) {
            if (!surowa.empty()) cout << "UWAGA: lista obecnych od wbudowanego seeda " << adresIp << ":" << port
                                      << " nie ma waznego podpisu - pomijam.\n";
            return false;
        }
        surowa.swap(tresc);
    }

    Czytnik cz(surowa);
    string l;
    long long online = 0, n = 0;
    if (!cz.linia(l) || l != WERSJA_PROTOKOLU) return false;
    if (!cz.linia(l) || l != "OBECNI") return false;
    if (!czytajLiczbe(cz, online) || !czytajLiczbe(cz, n)) return false;
    if (online < 0 || online > 1000000 || n < 0 || n > (long long)MAKS_WIDOCZNYCH_W_ODPOWIEDZI) return false;
    wynik.online = (int)online;
    for (long long i = 0; i < n; i++) {
        if (!cz.linia(l)) break;
        // "<klucz 64 hex> <sekundy> <pseudonim ze spacjami>"
        if (l.size() < 67 || l[64] != ' ') continue;
        ObecnyWezel w;
        w.kluczPubliczny = l.substr(0, 64);
        if (!Transakcja::czyHexMale(w.kluczPubliczny, 64)) continue;
        size_t spacja = l.find(' ', 65);
        if (spacja == string::npos) continue;
        if (!naLiczbe(l.substr(65, spacja - 65), w.sekundTemu) || w.sekundTemu < 0) continue;
        w.nazwa = oczyscPseudonim(l.substr(spacja + 1));
        if (w.nazwa.empty()) continue;
        wynik.widoczni.push_back(w);
    }
    return true;
}

WynikPrzelewuDoPoczekalni wyslijPrzelewDoPoczekalni(const string& adresIp, int port, const Transakcja& przelew) {
    if (przelew.nadawcaKluczPubliczny.empty()) return WynikPrzelewuDoPoczekalni::Odrzucony;
    const string zapytanie = ZNACZNIK_PROTOKOLU + "PRZELEW\n" + przelew.doTekstu() + "\n";
    string surowa;
    if (!polaczWymienDane(adresIp, port, zapytanie, surowa) || surowa.empty()) return WynikPrzelewuDoPoczekalni::BrakOdpowiedzi;
    Czytnik cz(surowa);
    string l, status;
    if (!cz.linia(l) || l != WERSJA_PROTOKOLU) return WynikPrzelewuDoPoczekalni::BrakOdpowiedzi;
    if (!cz.linia(l) || l != "PRZELEWODP" || !cz.linia(status)) return WynikPrzelewuDoPoczekalni::BrakOdpowiedzi;
    if (status == "PRZYJETO") return WynikPrzelewuDoPoczekalni::Przyjety;
    if (status == "JUZJEST") return WynikPrzelewuDoPoczekalni::JuzJest;
    if (status == "JUZWLANCUCHU") return WynikPrzelewuDoPoczekalni::JuzWLancuchu;
    if (status == "ZAMALOSRODKOW") return WynikPrzelewuDoPoczekalni::ZaMaloSrodkow;
    if (status == "PELNA") return WynikPrzelewuDoPoczekalni::Pelna;
    return WynikPrzelewuDoPoczekalni::Odrzucony;
}

bool pobierzPrzelewyZPoczekalni(const string& adresIp, int port, vector<Transakcja>& wynik) {
    wynik.clear();
    const string zapytanie = ZNACZNIK_PROTOKOLU + "OCZEKUJACE\n";
    string surowa;
    if (!polaczWymienDane(adresIp, port, zapytanie, surowa) || surowa.empty()) return false;
    Czytnik cz(surowa);
    string l;
    long long n = 0;
    if (!cz.linia(l) || l != WERSJA_PROTOKOLU) return false;
    if (!cz.linia(l) || l != "PRZELEWY") return false;
    if (!czytajLiczbe(cz, n) || n < 0 || n > (long long)MAKS_PRZELEWOW_W_POCZEKALNI) return false;
    // Wezel moze byc obcy: bierzemy tylko przelewy z poprawnym formatem i PODPISEM (kopiacy, ktory wlozylby do
    // bloku przelew ze zlym podpisem, wykopalby blok odrzucany przez cala siec).
    set<string> widziane;
    for (long long i = 0; i < n; i++) {
        Transakcja t;
        if (!cz.linia(l) || !parsujPrzelew(l, t) || !czyPrzelewDoPoczekalni(t)) continue;
        if (!widziane.insert(kluczPrzelewu(t)).second) continue;
        wynik.push_back(t);
    }
    return true;
}

// --- Przelewy miedzy wezlami (od 0.32) ---

vector<Transakcja> przelewyZLokalnejPoczekalni(const string& plikLancucha) {
    const long long teraz = (long long)time(nullptr);
    Poczekalnia& p = poczekalnia();
    lock_guard<mutex> z(p.zamek);
    shared_ptr<const Blockchain> lancuch = wczytajZPamieciPodrecznej(plikLancucha);
    przegladPoczekalni(p, *lancuch, teraz);
    vector<Transakcja> wynik;
    wynik.reserve(p.wpisy.size());
    for (const WpisPoczekalni& w : p.wpisy) wynik.push_back(w.przelew);
    return wynik;
}

WynikPrzelewuDoPoczekalni dodajDoLokalnejPoczekalni(const Transakcja& przelew, const string& plikLancucha) {
    if (!czyPrzelewDoPoczekalni(przelew)) return WynikPrzelewuDoPoczekalni::Odrzucony;
    return przyjmijDoPoczekalni(przelew, plikLancucha);
}

int rozeslijPrzelew(const Transakcja& przelew, const vector<Wezel>& cele, int mojPort) {
    int przyjeli = 0;
    set<string> bylo;
    for (const Wezel& w : cele) {
        const string klucz = w.ip + ":" + to_string(w.port);
        if (!bylo.insert(klucz).second) continue;
        if (czyAdresToJaSam(w.ip, w.port, mojPort)) continue;
        const WynikPrzelewuDoPoczekalni wynik = wyslijPrzelewDoPoczekalni(w.ip, w.port, przelew);
        if (wynik == WynikPrzelewuDoPoczekalni::Przyjety || wynik == WynikPrzelewuDoPoczekalni::JuzJest) przyjeli++;
    }
    return przyjeli;
}

int pobierzPrzelewyOdWezla(const string& adresIp, int port, const string& plikLancucha) {
    vector<Transakcja> zWezla;
    if (!pobierzPrzelewyZPoczekalni(adresIp, port, zWezla)) return -1;
    int nowe = 0;
    for (const Transakcja& t : zWezla) {
        if (przyjmijDoPoczekalni(t, plikLancucha) == WynikPrzelewuDoPoczekalni::Przyjety) nowe++;
    }
    return nowe;
}
