#include "zapis.h"
#include "konfiguracja.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <mutex>
#include <algorithm>
#include <cstdio>
#include <atomic>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#endif

using namespace std;

namespace {
#ifndef _WIN32
    // Zapis calego pliku z fsync. Zwraca false przy jakimkolwiek bledzie (pelny dysk, brak uprawnien...).
    bool zapiszPlikTrwale(const string& sciezka, const string& tresc) {
        const int fd = open(sciezka.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) return false;
        size_t zapisano = 0;
        while (zapisano < tresc.size()) {
            const ssize_t n = write(fd, tresc.data() + zapisano, tresc.size() - zapisano);
            if (n < 0) {
                if (errno == EINTR) continue;
                close(fd);
                return false;
            }
            zapisano += (size_t)n;
        }
        const bool ok = fsync(fd) == 0;
        return close(fd) == 0 && ok;
    }

    // fsync katalogu, w ktorym lezy plik - utrwala sama podmiane nazwy (rename).
    void zsynchronizujKatalogPliku(const string& sciezkaPliku) {
        const size_t uko = sciezkaPliku.find_last_of('/');
        const string katalog = uko == string::npos ? "." : (uko == 0 ? "/" : sciezkaPliku.substr(0, uko));
        const int fd = open(katalog.c_str(), O_RDONLY);
        if (fd < 0) return;
        fsync(fd);
        close(fd);
    }
#endif

    // Chroni plik lancucha przed rownoczesnym zapisem/odczytem z wielu watkow
    // (np. GUI kopie blok, a rownoczesnie watek nasluchu w tle przyjmuje
    // lancuch od innego wezla) - bez tego dwa jednoczesne zapisy moglyby
    // uszkodzic plik.
    mutex mutexPliku;

    // Licznik udanych zapisow lancucha w tym procesie - patrz licznikZapisowLancucha().
    atomic<unsigned long long> licznikZapisow{0};
}

string serializujBloki(const vector<Blok>& bloki, size_t od, size_t ile) {
    ostringstream wyjscie;

    const size_t koniec = min(bloki.size(), od + ile < od ? bloki.size() : od + ile); // ochrona przed przepelnieniem
    for (size_t i = od; i < koniec; i++) {
        const Blok& b = bloki[i];
        wyjscie << "=== BLOK ===\n";
        wyjscie << b.indeks << "\n";
        wyjscie << b.poprzedniHash << "\n";
        wyjscie << b.aktualnyHash << "\n";
        wyjscie << b.nonce << "\n";
        wyjscie << b.czas << "\n";
        wyjscie << b.transakcje.size() << "\n";
        for (const auto& t : b.transakcje) {
            wyjscie << t.nadawcaKluczPubliczny << "\n";
            wyjscie << t.odbiorcaKluczPubliczny << "\n";
            wyjscie << t.kwota << "\n";
            wyjscie << t.tresc << "\n";
            wyjscie << t.id << "\n";
            wyjscie << t.podpis << "\n";
        }
    }

    return wyjscie.str();
}

string serializujLancuch(const Blockchain& lancuch) {
    const vector<Blok>& bloki = lancuch.pobierzLancuch();
    return serializujBloki(bloki, 0, bloki.size());
}

bool deserializujBloki(const string& dane, vector<Blok>& bloki, size_t maksBlokow, long long indeksPierwszego) {
    istringstream plik(dane);
    bloki.clear();
    string linia;
    // Tryb SCISLY (dane z sieci): kazda linia i kazde pole sprawdzane od razu, nie po zbudowaniu calej
    // listy. Dawniej ramka 14 MB pustych transakcji zajmowala po sparsowaniu ok. 800 MB, a odrzucenie
    // nastepowalo dopiero po fakcie (od 0.27 odrzucamy przy pierwszej zlej transakcji).
    const bool scisle = indeksPierwszego >= 0;

    try {
        while (getline(plik, linia)) {
            if (linia != "=== BLOK ===") {
                if (scisle) return false; // w ramce z sieci nie ma miejsca na nic poza blokami
                continue;
            }
            if (bloki.size() >= maksBlokow) return false; // wiecej blokow niz zadeklarowano

            string wIndeks, poprzedniHash, aktualnyHash, wNonce, wCzas, wLiczbaTransakcji;

            if (!getline(plik, wIndeks)) break;
            if (!getline(plik, poprzedniHash)) break;
            if (!getline(plik, aktualnyHash)) break;
            if (!getline(plik, wNonce)) break;
            if (!getline(plik, wCzas)) break;
            if (!getline(plik, wLiczbaTransakcji)) break;

            int liczbaTransakcji = stoi(wLiczbaTransakcji);
            // Blok z wiecej niz MAKS_TRANSAKCJI_W_BLOKU przelewow i tak jest niepoprawny (walidacja
            // lancucha); nie pozwalamy tez, zeby deklarowane "2 mld transakcji" rozdymalo pamiec.
            if (liczbaTransakcji < 0 || (size_t)liczbaTransakcji > MAKS_TRANSAKCJI_W_BLOKU) return false;
            if (scisle) {
                // Numeracja ciagla od `indeksPierwszego`, hashe w poprawnym formacie, kazdy blok
                // wskazuje na poprzedni (pierwszy sprawdza wolajacy - zna nasz lancuch).
                if (stoll(wIndeks) != indeksPierwszego + (long long)bloki.size()) return false;
                if (!Transakcja::czyHexMale(poprzedniHash, 64) || !Transakcja::czyHexMale(aktualnyHash, 64)) return false;
                if (!bloki.empty() && poprzedniHash != bloki.back().aktualnyHash) return false;
            }
            vector<Transakcja> transakcje;
            transakcje.reserve((size_t)liczbaTransakcji);
            bool bladOdczytu = false;

            for (int i = 0; i < liczbaTransakcji; i++) {
                Transakcja t;
                string wKwota;
                if (!getline(plik, t.nadawcaKluczPubliczny)) { bladOdczytu = true; break; }
                if (!getline(plik, t.odbiorcaKluczPubliczny)) { bladOdczytu = true; break; }
                if (!getline(plik, wKwota)) { bladOdczytu = true; break; }
                if (!getline(plik, t.tresc)) { bladOdczytu = true; break; }
                if (!getline(plik, t.id)) { bladOdczytu = true; break; }
                if (!getline(plik, t.podpis)) { bladOdczytu = true; break; }
                t.kwota = stoll(wKwota);
                if (scisle && !t.czyPoprawnyFormat()) return false; // pusta/niepoprawna transakcja = odrzucamy od razu
                transakcje.push_back(std::move(t));
            }
            if (bladOdczytu) break;

            // Bez liczenia hasha na nowo (zwykly konstruktor to robi) - hash sprawdza walidacja lancucha.
            bloki.emplace_back(Blok::BezHasha{}, stoi(wIndeks), std::move(transakcje), std::move(poprzedniHash),
                               std::move(aktualnyHash), stoll(wNonce), stoll(wCzas));
        }
    } catch (const exception&) {
        // Dane uszkodzone albo w niekompatybilnym, starym formacie
        return false;
    }

    return true;
}

bool deserializujLancuch(Blockchain& lancuch, const string& dane) {
    vector<Blok> bloki;
    if (!deserializujBloki(dane, bloki)) return false;
    if (bloki.empty()) return false;

    lancuch.wczytajZBlokow(bloki);
    return true;
}

bool zapiszLancuch(const Blockchain& lancuch, const string& nazwaPliku) {
    lock_guard<mutex> blokada(mutexPliku);

    // Zapis ATOMOWY: najpierw caly lancuch do pliku tymczasowego, dopiero potem
    // podmiana. Dzieki temu awaria/utrata pradu w trakcie zapisu zostawia
    // nietkniety poprzedni, dzialajacy blockchain.dat (zamiast uciac go do zera).
    const string plikTymczasowy = nazwaPliku + ".tmp";
#ifdef _WIN32
    {
        ofstream plik(plikTymczasowy, ios::trunc);
        if (!plik.is_open()) return false;

        plik << serializujLancuch(lancuch);
        plik.flush();
        if (!plik.good()) {
            plik.close();
            remove(plikTymczasowy.c_str());
            return false;
        }
    }
    // std::rename na Windows nie nadpisuje istniejacego pliku - MoveFileEx tak.
    const bool podmieniono = MoveFileExA(plikTymczasowy.c_str(), nazwaPliku.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    // Linux (seed): dane na dysk (fsync) PRZED podmiana nazwy, a po podmianie jeszcze katalog -
    // inaczej awaria zasilania tuz po rename zostawiala nowy plik bez zawartosci (od 0.27).
    if (!zapiszPlikTrwale(plikTymczasowy, serializujLancuch(lancuch))) {
        remove(plikTymczasowy.c_str());
        return false;
    }
    const bool podmieniono = rename(plikTymczasowy.c_str(), nazwaPliku.c_str()) == 0;
    if (podmieniono) zsynchronizujKatalogPliku(nazwaPliku);
#endif
    if (!podmieniono) {
        remove(plikTymczasowy.c_str());
        return false;
    }
    licznikZapisow++;
    return true;
}

unsigned long long licznikZapisowLancucha() {
    return licznikZapisow.load();
}

bool wczytajLancuch(Blockchain& lancuch, const string& nazwaPliku) {
    lock_guard<mutex> blokada(mutexPliku);

    ifstream plik(nazwaPliku);
    if (!plik.is_open()) return false;

    ostringstream bufor;
    bufor << plik.rdbuf();
    string dane = bufor.str();

    // Plik zapisany na Windows (tryb tekstowy) ma konce linii \r\n. Na Windows
    // odczyt w trybie tekstowym sam zamienia \r\n na \n - na Linuxie/Macu nie, wiec
    // robimy to recznie (tylko pary \r\n, dokladnie jak Windows), zeby plik
    // skopiowany z PC dalo sie wczytac na innym systemie.
    if (dane.find('\r') != string::npos) {
        string bezCr;
        bezCr.reserve(dane.size());
        for (size_t i = 0; i < dane.size(); i++) {
            if (dane[i] == '\r' && i + 1 < dane.size() && dane[i + 1] == '\n') continue;
            bezCr += dane[i];
        }
        dane.swap(bezCr);
    }

    return deserializujLancuch(lancuch, dane);
}

bool zapiszPrzelewyOczekujace(const vector<Transakcja>& przelewy, const string& nazwaPliku) {
    ostringstream tresc;
    for (const Transakcja& t : przelewy) {
        tresc << "=== PRZELEW ===\n" << t.nadawcaKluczPubliczny << "\n" << t.odbiorcaKluczPubliczny << "\n"
              << t.kwota << "\n" << t.tresc << "\n" << t.id << "\n" << t.podpis << "\n";
    }
    const string tymczasowy = nazwaPliku + ".tmp";
    {
        ofstream plik(tymczasowy, ios::trunc);
        if (!plik.is_open()) return false;
        plik << tresc.str();
        plik.flush();
        if (!plik.good()) {
            plik.close();
            remove(tymczasowy.c_str());
            return false;
        }
    }
#ifdef _WIN32
    const bool ok = MoveFileExA(tymczasowy.c_str(), nazwaPliku.c_str(),
                                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    const bool ok = rename(tymczasowy.c_str(), nazwaPliku.c_str()) == 0;
#endif
    if (!ok) remove(tymczasowy.c_str());
    return ok;
}

vector<Transakcja> wczytajPrzelewyOczekujace(const string& nazwaPliku) {
    vector<Transakcja> wynik;
    ifstream plik(nazwaPliku);
    if (!plik.is_open()) return wynik;
    string linia;
    try {
        while (getline(plik, linia)) {
            if (!linia.empty() && linia.back() == '\r') linia.pop_back();
            if (linia != "=== PRZELEW ===") continue;
            if (wynik.size() >= 1000) break; // ochrona przed absurdalnym plikiem
            string pola[6];
            bool caly = true;
            for (string& p : pola) {
                if (!getline(plik, p)) { caly = false; break; }
                if (!p.empty() && p.back() == '\r') p.pop_back();
            }
            if (!caly) break;
            Transakcja t;
            t.nadawcaKluczPubliczny = pola[0];
            t.odbiorcaKluczPubliczny = pola[1];
            t.kwota = stoll(pola[2]);
            t.tresc = pola[3];
            t.id = pola[4];
            t.podpis = pola[5];
            // Tylko przelewy w poprawnym formacie i z poprawnym podpisem - plik moze byc zmieniony recznie.
            if (t.czyPoprawnyFormat() && t.czyPodpisPoprawny()) wynik.push_back(t);
        }
    } catch (const exception&) {
        // uszkodzony wpis - zwracamy to, co bylo poprawne do tej pory
    }
    return wynik;
}
