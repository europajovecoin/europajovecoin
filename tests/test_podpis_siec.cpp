// Test przez SIEC: program (klient) kontra seed z podpisami odpowiedzi (0.37 / seed 0.15) i kontra "czlowiek po drodze".
// Tylko Linux/WSL (chdir). Dwa tryby:
//   klient <katalog>                          jedna synchronizacja z wbudowanym seedem + zgloszenie obecnosci (2x),
//                                             drukuje wiersz WYNIK=... (patrz nizej); katalog = swiezy, pusty
//   relay <port> <port_seeda> <tryb>          posrednik miedzy klientem a seedem; tryby:
//        przepusc            nic nie zmienia
//        podmien_wezly       w odpowiedzi ODP zmienia adres wezla 8.8.8.8 na 9.9.9.9, podpis zostaje stary
//        bez_podpisu         odcina wiersz PODPIS z odpowiedzi ODP i OBECNI
//        powtorka_obecnosci  pierwsza odpowiedz OBECNI przekazuje, kazda nastepna zastepuje ta pierwsza (stary podpis)
//   surowa <port> <plik_zapytania>            wysyla zapytanie z pliku i drukuje surowa odpowiedz (do porownan bajt po bajcie)
// Budowa (klient i posrednik z tego samego pliku): g++ -std=c++17 -I<rdzen> -DEJC_TEST_TRUDNOSC_STARTOWA=1
//   -DEJC_TEST_GLEBOKOSC_PIECZATKI=50 -DEJC_TEST_ODSTEP_PIECZATKI=10 -DEJC_TEST_SEED_PORT=<port> ["-DEJC_TEST_SEED_KLUCZ=\"<hex>\""]
//   test_podpis_siec.cpp <rdzen: blockchain blok hex_utils kwoty portfel sha256 transakcja zapis wezly siec synchronizacja podpis_seeda> -lsodium -pthread
// Wiersz wyniku klienta:
//   WYNIK=<kod> BLOKI=<n> WEZEL_8888=<tak|nie> WEZEL_9999=<tak|nie> PIECZATKA=<tak|nie> OBECNOSC1=<ok|blad> OBECNOSC2=<ok|blad>
#include <atomic>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <unistd.h>
#include "blockchain.h"
#include "konfiguracja.h"
#include "siec.h"
#include "synchronizacja.h"
#include "wezly.h"
#include "zapis.h"

using namespace std;

static int klient(const string& katalog) {
    if (chdir(katalog.c_str()) != 0) { cerr << "chdir nie powiodl sie\n"; return 2; }
    const string lancuch = "blockchain.dat", wezly = "wezly.dat";
    const WbudowanySeed& seed = WBUDOWANE_SEEDY[0];
    const WynikSynchronizacji w = synchronizujZWezlem(seed.ip, seed.port, lancuch, wezly, -1, "");
    Blockchain c;
    wczytajLancuch(c, lancuch);
    bool jest8888 = false, jest9999 = false;
    for (const Wezel& z : wczytajZnaneWezly(wezly)) {
        if (z.ip == "8.8.8.8" && z.port == 1700) jest8888 = true;
        if (z.ip == "9.9.9.9" && z.port == 1700) jest9999 = true;
    }
    Pieczatka p;
    const bool pieczatka = wczytajPieczatke(lancuch, p);
    ListaObecnych l1, l2;
    const bool o1 = zglosObecnosc(seed.ip, seed.port, "0123456789abcdef0123456789abcdef", false, "", "", l1);
    const bool o2 = zglosObecnosc(seed.ip, seed.port, "0123456789abcdef0123456789abcdef", false, "", "", l2);
    const char* kod = w == WynikSynchronizacji::Zsynchronizowano ? "Zsynchronizowano"
                    : w == WynikSynchronizacji::NieOsiagalny ? "NieOsiagalny"
                    : w == WynikSynchronizacji::InnaSiec ? "InnaSiec" : "StaryProtokol";
    cout << "WYNIK=" << kod << " BLOKI=" << c.pobierzLancuch().size() << " WEZEL_8888=" << (jest8888 ? "tak" : "nie") << " WEZEL_9999=" << (jest9999 ? "tak" : "nie")
         << " PIECZATKA=" << (pieczatka ? "tak" : "nie") << " OBECNOSC1=" << (o1 ? "ok" : "blad")
         << " OBECNOSC2=" << (o2 ? "ok" : "blad") << "\n";
    return 0;
}

static int relay(int port, int portSeeda, const string& tryb) {
    string pierwszaObecnosc;
    nasluchujWPetli(port, []() { return false; }, [&](const string& zapytanie) -> string {
        string odp;
        if (!polaczWymienDane("127.0.0.1", portSeeda, zapytanie, odp)) return "";
        const bool odpowiedzOdp = odp.compare(0, 9, "EJC4\nODP\n") == 0;
        const bool odpowiedzObecni = odp.compare(0, 12, "EJC4\nOBECNI\n") == 0;
        if (tryb == "podmien_wezly" && odpowiedzOdp) {
            const size_t poz = odp.find("8.8.8.8 1700");
            if (poz != string::npos) odp.replace(poz, 7, "9.9.9.9");
        } else if (tryb == "bez_podpisu" && (odpowiedzOdp || odpowiedzObecni)) {
            if (odp.size() > 136 && odp.compare(odp.size() - 136, 7, "PODPIS ") == 0) odp.resize(odp.size() - 136);
        } else if (tryb == "powtorka_obecnosci" && odpowiedzObecni) {
            if (pierwszaObecnosc.empty()) pierwszaObecnosc = odp;
            else odp = pierwszaObecnosc;
        }
        return odp;
    });
    return 0;
}

static int surowa(int port, const string& plikZapytania) {
    ifstream we(plikZapytania, ios::binary);
    string zapytanie((istreambuf_iterator<char>(we)), istreambuf_iterator<char>());
    string odp;
    if (!polaczWymienDane("127.0.0.1", port, zapytanie, odp)) return 1;
    cout.write(odp.data(), (streamsize)odp.size());
    return 0;
}

int main(int argc, char** argv) {
    if (!inicjalizujSiec()) return 2;
    int wynik = 2;
    if (argc >= 3 && string(argv[1]) == "klient") wynik = klient(argv[2]);
    else if (argc >= 4 && string(argv[1]) == "surowa") wynik = surowa(atoi(argv[2]), argv[3]);
    else if (argc >= 5 && string(argv[1]) == "relay") wynik = relay(atoi(argv[2]), atoi(argv[3]), argv[4]);
    else cerr << "uzycie: test_podpis_siec klient <katalog> | relay <port> <port_seeda> <tryb>\n";
    zamknijSiec();
    return wynik;
}
