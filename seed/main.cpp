// EuroJackCoin - SEED (wezel wejsciowy sieci) dla Linuxa.
//
// Program bez okna i bez menu, dziala w tle (np. jako usluga systemd na VPS):
//  - nasluchuje na porcie TCP (domyslnie 1700) i przyjmuje/oddaje lancuch
//    tym samym protokolem co GUI (EJC4 - siec nr 2, od wersji GUI 0.20),
//  - co 60 s synchronizuje sie z innymi seedami i znanymi wezlami,
//  - nie ma portfela. Od 0.11 moze KOPAC, ale TYLKO gdy w poczekalni czeka przelew (np. z telefonu) i tylko
//    gdy w katalogu danych lezy plik adres_kopacza.txt (publiczny adres portfela, ktory dostaje nagrode;
//    zadnych kluczy prywatnych). Bez tego pliku seed tylko przechowuje i przekazuje lancuch.
//
//    Po co: telefon nie kopie, a kopiacy ze starszym programem nie widzi poczekalni - bez kopania na seedzie
//    przelew z telefonu czekalby, az ktos z programem 0.31 wlaczy kopanie.
//
// Uzycie:
//   ejc_seed [--port 1700] [--katalog /var/lib/ejc-seed] [--seed IP:PORT ...]
//
// Dane (blockchain.dat, wezly.dat, seedy.dat) leza w katalogu --katalog.

#include <atomic>
#include <chrono>
#include <csignal>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "blockchain.h"
#include "podpis_seeda.h"
#include "siec.h"
#include "synchronizacja.h"
#include "wezly.h"
#include "zapis.h"

using namespace std;

namespace {
    const char* PLIK_LANCUCHA = "blockchain.dat";
    const char* PLIK_WEZLOW   = "wezly.dat";
    const char* PLIK_SEEDOW   = "seedy.dat";
    const int   CO_ILE_SYNCHRONIZACJA_S = 60;
    const char* PLIK_ADRESU_KOPACZA = "adres_kopacza.txt";
    // Klucz podpisu odpowiedzi (od 0.15): tajne ziarno Ed25519 (64 znaki hex) i jego klucz publiczny do wpisania w konfiguracja.h.
    const char* PLIK_KLUCZA_PODPISU = "klucz_podpisu.dat";
    const char* PLIK_KLUCZA_PUBLICZNEGO = "klucz_podpisu_publiczny.txt";
    // Ile przelewow z poczekalni seed wklada do jednego bloku (limit sieci to 100 razem z nagroda).
    const size_t MAKS_PRZELEWOW_W_BLOKU_SEEDA = 20;
    const char* WERSJA_SEEDA  = "0.15"; // 0.15 = podpisy odpowiedzi seeda (klucz_podpisu.dat, --generuj-klucz; podpisuje tylko, gdy zapytanie ma numer LOS - stare programy dostaja te same bajty co dawniej); 0.14 = automatyczna pieczatka (pieczatka.dat); 0.13 = checkpoint blok 45600; 0.12 =wymiana przelewow z innymi wezlami (poczekalnia nie tylko na seedzie); 0.11 = kopie przelewy z poczekalni (gdy jest adres_kopacza.txt); 0.10 = poczekalnia przelewow (wiadomosci PRZELEW i OCZEKUJACE, od GUI 0.31); 0.9 = odpornosc na ataki zasobowe (limity ramek wg typu, parser scisly, limit szybkosci), start odporny na zly zegar/uszkodzony plik; 0.8 = rdzen z GUI 0.26

    atomic<bool> zatrzymaj{false};

    void naSygnal(int) { zatrzymaj = true; }

    string teraz() {
        time_t t = time(nullptr);
        char bufor[32];
        strftime(bufor, sizeof(bufor), "%Y-%m-%d %H:%M:%S", localtime(&t));
        return bufor;
    }

    void log(const string& tekst) {
        cout << "[" << teraz() << "] " << tekst << endl;
    }

    // Czeka `sekundy`, ale wraca od razu po sygnale zatrzymania.
    void spij(int sekundy) {
        for (int i = 0; i < sekundy * 10 && !zatrzymaj.load(); i++) {
            this_thread::sleep_for(chrono::milliseconds(100));
        }
    }

    // Kopia pliku lancucha pod nazwa "blockchain.dat.uszkodzony.<czas>" (zanim go przytniemy/zastapimy).
    bool odlozKopieUszkodzonego() {
        const string kopia = string(PLIK_LANCUCHA) + ".uszkodzony." + to_string((long long)time(nullptr));
        error_code blad;
        filesystem::copy_file(PLIK_LANCUCHA, kopia, filesystem::copy_options::overwrite_existing, blad);
        if (blad) { log("Nie udalo sie zrobic kopii " + kopia + ": " + blad.message()); return false; }
        log("Kopia pliku lancucha: " + kopia);
        return true;
    }

    // "IP:PORT" -> ip, port. IPv6 w nawiasach: "[2a02::1]:1700".
    bool rozbierzAdres(const string& tekst, string& ip, int& port) {
        size_t dwukropek = tekst.rfind(':');
        if (dwukropek == string::npos || dwukropek == 0) return false;
        ip = tekst.substr(0, dwukropek);
        if (ip.size() >= 2 && ip.front() == '[' && ip.back() == ']') ip = ip.substr(1, ip.size() - 2);
        try {
            port = stoi(tekst.substr(dwukropek + 1));
        } catch (...) {
            return false;
        }
        return !ip.empty() && port > 0 && port <= 65535;
    }

    void pokazPomoc() {
        cout << "EuroJackCoin seed " << WERSJA_SEEDA << "\n"
             << "Uzycie: ejc_seed [--port N] [--katalog SCIEZKA] [--seed IP:PORT ...]\n"
             << "        ejc_seed --generuj-klucz [--katalog SCIEZKA]\n"
             << "  --port N           port nasluchu TCP (domyslnie 1700)\n"
             << "  --katalog SCIEZKA  katalog na dane (domyslnie biezacy)\n"
             << "  --seed IP:PORT     inny seed do synchronizacji (mozna powtarzac;\n"
             << "                     zapamietywany w seedy.dat)\n"
             << "  --generuj-klucz    tworzy klucz podpisu odpowiedzi (klucz_podpisu.dat, tajny) i wypisuje\n"
             << "                     klucz PUBLICZNY do wpisania w konfiguracja.h; nie nadpisuje istniejacego\n";
    }

    // Ziarno klucza podpisu z pliku klucz_podpisu.dat (jedna linia, 64 znaki hex, male litery).
    // `jest` = plik istnieje; zwraca puste, gdy brak pliku albo zly format.
    string wczytajZiarnoPodpisu(bool& jest) {
        ifstream plik(PLIK_KLUCZA_PODPISU);
        jest = plik.is_open();
        string linia;
        if (!jest || !getline(plik, linia)) return "";
        while (!linia.empty() && isspace((unsigned char)linia.back())) linia.pop_back();
        size_t poczatek = 0;
        while (poczatek < linia.size() && isspace((unsigned char)linia[poczatek])) poczatek++;
        linia = linia.substr(poczatek);
        if (linia.size() != 64) return "";
        for (char c : linia) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return "";
        }
        return linia;
    }

    // --generuj-klucz: tworzy NOWY klucz podpisu. Plik tajny powstaje z uprawnieniami 0600 (tylko wlasciciel) i
    // NIGDY nie nadpisuje istniejacego: nowy klucz oznaczalby, ze programy z wpisanym starym przestana ufac seedowi.
    int generujKlucz() {
        if (filesystem::exists(PLIK_KLUCZA_PODPISU)) {
            cerr << "Plik " << PLIK_KLUCZA_PODPISU << " juz istnieje - nie nadpisuje go.\n"
                 << "(Nowy klucz oznacza, ze programy z wpisanym starym kluczem przestana ufac odpowiedziom tego seeda.\n"
                 << " Jesli naprawde chcesz nowy, skasuj najpierw ten plik recznie.)\n";
            return 1;
        }
        string ziarno, publiczny;
        if (!podpisSeeda::wygenerujZiarno(ziarno) || !podpisSeeda::kluczPublicznyZZiarna(ziarno, publiczny)) {
            cerr << "Nie udalo sie wygenerowac klucza (libsodium).\n";
            return 1;
        }
        const int fd = ::open(PLIK_KLUCZA_PODPISU, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0) { cerr << "Nie moge utworzyc pliku " << PLIK_KLUCZA_PODPISU << ".\n"; return 1; }
        const string tresc = ziarno + "\n";
        const bool zapisano = ::write(fd, tresc.data(), tresc.size()) == (ssize_t)tresc.size();
        ::close(fd);
        if (!zapisano) {
            ::unlink(PLIK_KLUCZA_PODPISU);
            cerr << "Nie udalo sie zapisac pliku " << PLIK_KLUCZA_PODPISU << " (dysk pelny?).\n";
            return 1;
        }
        { ofstream pub(PLIK_KLUCZA_PUBLICZNEGO, ios::trunc); pub << publiczny << "\n"; }
        cout << "Utworzono " << PLIK_KLUCZA_PODPISU << " (TAJNY - nie kopiowac, nie wysylac, nie pokazywac).\n"
             << "Klucz PUBLICZNY (do konfiguracja.h, pole kluczPodpisu seeda):\n" << publiczny << "\n";
        return 0;
    }

    // Adres nagrody za kopanie z pliku adres_kopacza.txt: 64 znaki hex (male litery), PUBLICZNY adres portfela.
    // Pusty wynik = brak pliku albo zly adres = kopanie wylaczone.
    string wczytajAdresKopacza() {
        ifstream plik(PLIK_ADRESU_KOPACZA);
        string linia;
        if (!plik || !getline(plik, linia)) return "";
        while (!linia.empty() && isspace((unsigned char)linia.back())) linia.pop_back();
        size_t poczatek = 0;
        while (poczatek < linia.size() && isspace((unsigned char)linia[poczatek])) poczatek++;
        linia = linia.substr(poczatek);
        if (linia.size() != 64) return "";
        for (char c : linia) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return "";
        }
        return linia;
    }

    // Kopanie na seedzie (od 0.11): gdy w poczekalni czeka przelew, ktory da sie dolaczyc do nastepnego bloku,
    // seed kopie blok z tym przelewem (nagroda idzie na `klucz`) i rozsyla go. Poczekalnia czytana przez
    // petle zwrotna (127.0.0.1) - ta sama wiadomosc OCZEKUJACE, co u kopiacych programow, wiec rdzen sie nie zmienia.
    // Kopie wylacznie przy niepustej poczekalni (seed ma jeden rdzen).
    void petlaKopania(const string& klucz, int port) {
        // Priorytetu watku NIE obnizamy (setpriority/nice): unit systemd seeda blokuje @resources
        // (SystemCallFilter=~@resources), a zabronione wywolanie konczy caly proces sygnalem SIGSYS.
        // Nasluch i tak ma pierwszenstwo, bo kopanie nigdy nie czeka na polaczenia, a CPUQuota zostawia rdzen dla sshd.
        log("Kopanie przelewow z poczekalni wlaczone (nagroda dla " + klucz.substr(0, 8) + "...).");
        while (!zatrzymaj.load()) {
            try {
                // Poczekalnia tego procesu (od 0.12 napelniana tez przelewami pobranymi od innych wezlow).
                const vector<Transakcja> oczekujace = przelewyZLokalnejPoczekalni(PLIK_LANCUCHA);
                if (oczekujace.empty()) { spij(5); continue; }

                shared_ptr<const Blockchain> lancuch = wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
                vector<Transakcja> doBloku = przelewyDoPonownegoDolaczenia(*lancuch, oczekujace);
                if (doBloku.size() > MAKS_PRZELEWOW_W_BLOKU_SEEDA) doBloku.resize(MAKS_PRZELEWOW_W_BLOKU_SEEDA);
                lancuch.reset(); // nie trzymamy kopii lancucha podczas kopania
                if (doBloku.empty()) { spij(5); continue; }

                log("Kopanie: w poczekalni czeka " + to_string(oczekujace.size()) + " przelewow, do bloku wchodzi " +
                    to_string(doBloku.size()) + ".");
                Blockchain poBloku;
                const WynikKopania wynik = wykopBlok(klucz, PLIK_LANCUCHA, doBloku, []() { return zatrzymaj.load(); }, &poBloku);
                if (wynik == WynikKopania::Wykopano) {
                    log("Kopanie: wykopano blok z przelewami z poczekalni, rozsylam.");
                    WynikRozgloszenia r = rozglosDoZnanychWezlow(poBloku, PLIK_WEZLOW, port, PLIK_LANCUCHA, "");
                    for (const Wezel& s : wczytajZnaneWezly(PLIK_SEEDOW)) {
                        if (zatrzymaj.load()) break;
                        if (czyAdresToJaSam(s.ip, s.port, port)) continue;
                        r.wszystkie++;
                        if (wyslijLancuchDoWezla(poBloku, s.ip, s.port, PLIK_WEZLOW, port, PLIK_LANCUCHA, "")) r.sukcesy++;
                    }
                    log("Kopanie: rozeslano do " + to_string(r.sukcesy) + " z " + to_string(r.wszystkie) + " wezlow.");
                } else if (wynik == WynikKopania::TransakcjaNiemozliwa) {
                    // Saldo albo lancuch zmienily sie w miedzyczasie (np. ktos wykopal ten sam przelew) - zaczynamy od poczekalni.
                    spij(2);
                } else if (wynik == WynikKopania::BladZapisu) {
                    log("BLAD: kopanie - nie udalo sie zapisac lancucha, probuje za chwile.");
                    spij(10);
                }
            } catch (const exception& e) {
                log(string("BLAD w kopaniu przelewow: ") + e.what() + " - kontynuuje.");
                spij(10);
            } catch (...) {
                log("BLAD w kopaniu przelewow (nieznany wyjatek) - kontynuuje.");
                spij(10);
            }
        }
    }

    // Jeden cykl synchronizacji - jak MainWindow::naTimerSynchronizacji w GUI:
    // seedy zawsze, znane wezly z rosnaca przerwa po kolejnych niepowodzeniach.
    void cyklSynchronizacji(int mojPort, map<string, pair<int, int>>& stanWezlow) {
        vector<Wezel> cele = wczytajZnaneWezly(PLIK_SEEDOW);
        set<string> kluczeSeedow;
        for (const Wezel& s : cele) kluczeSeedow.insert(s.ip + ":" + to_string(s.port));
        for (const Wezel& w : wczytajZnaneWezly(PLIK_WEZLOW)) {
            if (!kluczeSeedow.count(w.ip + ":" + to_string(w.port))) cele.push_back(w);
        }
        if (cele.empty()) return;

        int odpowiedzialo = 0, wszystkich = 0;
        for (const Wezel& w : cele) {
            if (zatrzymaj.load()) break;
            if (czyAdresToJaSam(w.ip, w.port, mojPort)) continue;

            const string klucz = w.ip + ":" + to_string(w.port);
            pair<int, int>& stan = stanWezlow[klucz]; // {niepowodzenia, cykle do pominiecia}
            const bool toSeed = kluczeSeedow.count(klucz) > 0;
            if (!toSeed && stan.second > 0) { stan.second--; continue; }

            wszystkich++;
            // Seed nie ma wlasciciela - bez ochrony salda (pusty klucz): przyjmuje
            // po prostu najdluzszy POPRAWNY lancuch z ta sama geneza.
            WynikSynchronizacji wynik = synchronizujZWezlem(w.ip, w.port, PLIK_LANCUCHA, PLIK_WEZLOW, mojPort, "");
            if (wynik == WynikSynchronizacji::Zsynchronizowano) {
                odpowiedzialo++;
                stan = {0, 0};
                // Od 0.12: przelewy czekajace u tego wezla (np. wyslane z programu na komputerze) trafiaja tez do naszej
                // poczekalni - stad kopie je seed i stad biora je inne wezly. Wezel bez poczekalni: -1, bez skutku.
                pobierzPrzelewyOdWezla(w.ip, w.port, PLIK_LANCUCHA);
            } else if (wynik == WynikSynchronizacji::StaryProtokol) {
                stan = {0, 0};
            } else {
                stan.first++;
                stan.second = min(30, 1 << min(stan.first - 1, 5));
                if (wynik == WynikSynchronizacji::InnaSiec) log("Wezel " + klucz + " ma inna geneze - pomijam.");
                // Od 0.9: wezel poznany z cudzej wymiany (bez klucza i nazwy), nieosiagalny przez ok. dobe
                // (40 kolejnych niepowodzen), znika z listy - zatrute/martwe adresy nie zajmuja jej na zawsze.
                if (!toSeed && stan.first >= 40 && w.kluczPubliczny.empty() && w.nazwaUzytkownika.empty()) {
                    usunZnanyWezel(PLIK_WEZLOW, w.ip, w.port);
                    log("Usunieto martwy wezel z listy: " + klucz);
                    stan = {0, 0};
                }
            }
        }

        auto lancuch = wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
        log("Synchronizacja: odpowiedzialo " + to_string(odpowiedzialo) + " z " + to_string(wszystkich) +
            " wezlow, wysokosc lancucha: " + to_string(lancuch->pobierzLancuch().size()) + " blokow.");
    }
}

int main(int argc, char* argv[]) {
    // Wyjscie do pliku/systemd (journalctl) jest buforowane - komunikaty rdzenia
    // (bez endl) pojawialyby sie z duzym opoznieniem. Wypisujemy od razu.
    cout << unitbuf;

    int port = 1700;
    string katalog;
    vector<string> noweSeedy;
    bool tylkoGenerujKlucz = false;

    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if ((a == "--port" || a == "--katalog" || a == "--seed") && i + 1 >= argc) {
            cerr << "Brak wartosci dla " << a << "\n";
            return 2;
        }
        if (a == "--port") {
            try { port = stoi(argv[++i]); } catch (...) { port = -1; }
            if (port <= 0 || port > 65535) { cerr << "Niepoprawny port.\n"; return 2; }
        } else if (a == "--katalog") {
            katalog = argv[++i];
        } else if (a == "--seed") {
            noweSeedy.push_back(argv[++i]);
        } else if (a == "--generuj-klucz") {
            tylkoGenerujKlucz = true;
        } else if (a == "--help" || a == "-h") {
            pokazPomoc();
            return 0;
        } else {
            cerr << "Nieznany parametr: " << a << "\n";
            pokazPomoc();
            return 2;
        }
    }

    if (!katalog.empty()) {
        error_code blad;
        filesystem::create_directories(katalog, blad);
        filesystem::current_path(katalog, blad);
        if (blad) { cerr << "Nie moge wejsc do katalogu " << katalog << ": " << blad.message() << "\n"; return 1; }
    }

    if (tylkoGenerujKlucz) return generujKlucz();

    signal(SIGINT, naSygnal);
    signal(SIGTERM, naSygnal);
#ifndef _WIN32
    // Zapis do gniazda zamknietego przez druga strone wysyla SIGPIPE, ktory
    // domyslnie ZABIJA proces - seed musi to przezyc (send zwroci wtedy blad).
    signal(SIGPIPE, SIG_IGN);
#endif

    for (const string& s : noweSeedy) {
        string ip; int p;
        if (!rozbierzAdres(s, ip, p)) { cerr << "Niepoprawny adres seeda: " << s << " (oczekiwane IP:PORT)\n"; return 2; }
        dodajZnanyWezel(PLIK_SEEDOW, ip, p);
    }

    if (!inicjalizujSiec()) { cerr << "Nie udalo sie zainicjalizowac sieci.\n"; return 1; }

    log("EuroJackCoin seed " + string(WERSJA_SEEDA) + ", katalog danych: " + filesystem::current_path().string());

    // Podpisy odpowiedzi (od 0.15). Brak albo zly plik klucza NIE zatrzymuje seeda (dostepnosc jest wazniejsza):
    // seed odpowiada wtedy jak dawniej, a programy 0.37+ nie ufaja takim odpowiedziom w listach wezlow i obecnych.
    {
        bool plikJest = false;
        const string ziarno = wczytajZiarnoPodpisu(plikJest);
        if (!plikJest) {
            log("UWAGA: brak pliku " + string(PLIK_KLUCZA_PODPISU) + " - seed NIE podpisuje odpowiedzi (utworz klucz: ejc_seed --generuj-klucz).");
        } else if (!podpisSeeda::ustawKluczPodpisu(ziarno)) {
            log("BLAD: plik " + string(PLIK_KLUCZA_PODPISU) + " ma zly format (oczekiwane 64 znaki hex) - seed NIE podpisuje odpowiedzi.");
        } else {
            string publiczny;
            podpisSeeda::kluczPublicznyZZiarna(ziarno, publiczny);
            log("Podpisywanie odpowiedzi wlaczone, klucz publiczny: " + publiczny);
        }
    }

    // Pierwsze uruchomienie: zapisujemy sama geneze, zeby plik lancucha istnial.
    {
        Blockchain lancuch;
        if (!wczytajLancuch(lancuch, PLIK_LANCUCHA)) {
            if (filesystem::exists(PLIK_LANCUCHA)) {
                // Od 0.9: uszkodzony plik NIE zabija juz seeda na stale (kod 1 jest w usludze systemd oznaczony
                // "nie restartuj", wiec seed - jedyny punkt wejscia do sieci - zostawal martwy do recznej interwencji).
                // Odkladamy kopie uszkodzonego pliku, startujemy od genezy i dociagamy lancuch z sieci.
                if (!odlozKopieUszkodzonego()) {
                    log("BLAD: plik " + string(PLIK_LANCUCHA) + " jest uszkodzony, a jego kopii nie da sie zrobic - nie ruszam go. Koniec.");
                    zamknijSiec();
                    return 1;
                }
                log("UWAGA: plik " + string(PLIK_LANCUCHA) + " byl uszkodzony - odlozony, startuje od genezy i dociagam lancuch z sieci.");
            } else {
                log("Brak lancucha - utworzony nowy (sama geneza).");
            }
            lancuch = Blockchain();
            zapiszLancuch(lancuch, PLIK_LANCUCHA);
        }
        // Walidacja WLASNEGO pliku bez reguly "czas bloku <= teraz + 2 h" (od 0.9): po restarcie VPS ze zle
        // ustawionym zegarem (przed synchronizacja NTP) dobre bloki wygladaly na "z przyszlosci", seed konczyl
        // z kodem 1 i juz nie wstawal. Zly blok = przycinamy lancuch do ostatniego dobrego i dociagamy reszte z sieci.
        const size_t zly = lancuch.pierwszyNiepoprawnyBlok(0, false, nullptr);
        if (zly < lancuch.pobierzLancuch().size()) {
            if (zly == 0) {
                log("BLAD: blok 0 nie jest oficjalna geneza tej sieci (inna siec?). Koniec.");
                zamknijSiec();
                return 1;
            }
            if (!odlozKopieUszkodzonego()) {
                log("BLAD: lancuch w pliku ma zly blok #" + to_string(zly) + ", a kopii nie da sie zrobic - nie ruszam go. Koniec.");
                zamknijSiec();
                return 1;
            }
            lancuch.przytnijDo((int)zly);
            zapiszLancuch(lancuch, PLIK_LANCUCHA);
            log("UWAGA: lancuch w pliku mial zly blok #" + to_string(zly) + " - przycieto do " + to_string(zly)
                + " blokow (kopia odlozona), reszta zostanie dociagnieta z sieci.");
        }
        log("Lancuch wczytany: " + to_string(lancuch.pobierzLancuch().size()) + " blokow.");
    }

    // Nasluch w osobnym watku.
    atomic<int> stanNasluchu{0}; // 0 = uruchamianie, 1 = dziala, -1 = blad
    thread watekNasluchu([&]() {
        Blockchain lokalny;
        wczytajLancuch(lokalny, PLIK_LANCUCHA);
        nasluchujIPrzyjmujLancuchyWPetli(lokalny, port, PLIK_LANCUCHA, PLIK_WEZLOW,
            []() { return zatrzymaj.load(); },
            [&](bool sukces) { stanNasluchu = sukces ? 1 : -1; },
            "");
    });

    while (stanNasluchu.load() == 0 && !zatrzymaj.load()) this_thread::sleep_for(chrono::milliseconds(50));
    if (stanNasluchu.load() == -1) {
        log("BLAD: nie udalo sie nasluchiwac na porcie " + to_string(port) + " (port zajety?). Koniec.");
        zatrzymaj = true;
        watekNasluchu.join();
        zamknijSiec();
        return 1;
    }
    log("Nasluch aktywny na porcie " + to_string(port) + ".");
    int usuniete = wyczyscWlasneWezly(PLIK_WEZLOW, port);
    if (usuniete > 0) log("Usunieto " + to_string(usuniete) + " wpisow wskazujacych na siebie z listy wezlow.");

    // Kopanie przelewow z poczekalni - tylko gdy podano adres nagrody (adres_kopacza.txt).
    thread watekKopania;
    {
        const string adresKopacza = wczytajAdresKopacza();
        if (adresKopacza.empty()) {
            log("Kopanie wylaczone (brak poprawnego adresu w pliku " + string(PLIK_ADRESU_KOPACZA) + ").");
        } else {
            watekKopania = thread(petlaKopania, adresKopacza, port);
        }
    }

    // Petla synchronizacji: pierwsza po 3 s, potem co 60 s.
    map<string, pair<int, int>> stanWezlow;
    spij(3);
    while (!zatrzymaj.load()) {
        // Wyjatek w jednym cyklu (np. brak pamieci przy pobieraniu od obcego wezla) nie moze zabic seeda
        // (od 0.9) - dawniej konczyl proces, a kazdy restart liczyl sie do limitu uslugi systemd.
        try {
            cyklSynchronizacji(port, stanWezlow);
            postawPieczatke(PLIK_LANCUCHA); // od 0.14: nie pozwalamy potem przepisac starszej niz doba historii
        } catch (const exception& e) {
            log(string("BLAD w cyklu synchronizacji: ") + e.what() + " - kontynuuje.");
        } catch (...) {
            log("BLAD w cyklu synchronizacji (nieznany wyjatek) - kontynuuje.");
        }
        spij(CO_ILE_SYNCHRONIZACJA_S);
    }

    log("Zatrzymywanie...");
    if (watekKopania.joinable()) watekKopania.join();
    watekNasluchu.join();
    zamknijSiec();
    log("Seed zatrzymany.");
    return 0;
}
