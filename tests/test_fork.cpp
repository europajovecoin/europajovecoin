// Test zasad od daty (0.27) i checkpointu na lancuchu SYNTETYCZNYM (trudnosc startowa 1, bloki co 60 s w przeszlosci).
// Tryb "gen <katalog>": zapisuje warianty lancuchow i drukuje hash bloku 50 (do checkpointu).
// Tryb "waliduj <katalog>": waliduje kazdy wariant biezacym rdzeniem i drukuje numer pierwszego zlego bloku.
// Budowa: g++ -std=c++17 -O2 -I<src> -DEJC_TEST_TRUDNOSC_STARTOWA=1 -DEJC_TEST_CZAS_AKTYWACJI=<czas> test_fork.cpp <rdzen> -lsodium
#include <iostream>
#include <string>
#include <vector>
#include <sodium.h>
#include "blockchain.h"
#include "konfiguracja.h"
#include "portfel.h"
#include "transakcja.h"
#include "zapis.h"

using namespace std;

static const int N = 120;          // dlugosc lancucha
static const char* WARIANTY[] = { "dobry", "bez_nagrody", "obcy_tekst", "grosz",
                                  "przed_bez_nagrody", "przed_obcy_tekst", "przed_grosz", "inna_historia" };

static Portfel kluczZSeeda(unsigned char b) {
    unsigned char seed[32];
    for (int i = 0; i < 32; i++) seed[i] = (unsigned char)(b + i);
    Portfel p;
    p.ustawZSeeda(seed);
    return p;
}

static Blockchain zbudujLancuch(const string& wariant) {
    const long long T0 = CZAS_GENEZY + 3600;
    Portfel p = kluczZSeeda(1), q = kluczZSeeda(50), r = kluczZSeeda(100);
    Blockchain c;
    for (int i = 1; i <= N; i++) {
        vector<Transakcja> txs;
        const Portfel& gornik = (wariant == "inna_historia" && i == 40) ? r : p;
        Transakcja nagroda = Transakcja::nagrodaZaKopanie(gornik.kluczPublicznyHex(), nagrodaZaBlok(i));
        if ((wariant == "obcy_tekst" && i == 100) || (wariant == "przed_obcy_tekst" && i == 40)) nagroda.tresc = "Kup mi kawe";
        const bool bezNagrody = (wariant == "bez_nagrody" && i == 100) || (wariant == "przed_bez_nagrody" && i == 40);
        if (!bezNagrody) txs.push_back(nagroda);
        if (i == 95) txs.push_back(Transakcja(p, q.kluczPublicznyHex(), 20000, "ok"));      // legalny przelew po aktywacji
        if ((wariant == "grosz" && i == 100) || (wariant == "przed_grosz" && i == 40))
            txs.push_back(Transakcja(p, q.kluczPublicznyHex(), 5000, ""));                  // ponizej minimum
        Blok b(i, txs, c.pobierzLancuch().back().aktualnyHash);
        b.czas = T0 + 60LL * i;
        b.nonce = 0;
        b.aktualnyHash = b.generujHash();
        b.kopBlok(celDlaTrudnosci(c.trudnoscBloku((size_t)i)));
        c.dolaczBloki({ b });
    }
    return c;
}

int main(int argc, char** argv) {
    if (argc < 3 || sodium_init() < 0) { cerr << "uzycie: test_fork gen|waliduj katalog\n"; return 2; }
    const string tryb = argv[1], dir = argv[2];
    if (tryb == "gen") {
        for (const char* w : WARIANTY) {
            Blockchain c = zbudujLancuch(w);
            if (!zapiszLancuch(c, dir + "/" + w + ".dat")) { cerr << "zapis nie powiodl sie: " << w << "\n"; return 1; }
            if (string(w) == "dobry") cout << "CP50=" << c.pobierzLancuch()[50].aktualnyHash << "\n";
        }
        cout << "zasady 0.27 obowiazuja od bloku 91 (mediana czasow 11 poprzednich >= " << CZAS_AKTYWACJI_ZASAD_027 << ")\n";
        return 0;
    }
    int bledy = 0;
    for (const char* w : WARIANTY) {
        Blockchain c;
        if (!wczytajLancuch(c, dir + "/" + w + ".dat")) { cout << w << ": nie da sie wczytac\n"; bledy++; continue; }
        const size_t zly = c.pierwszyNiepoprawnyBlok(0, false, nullptr);
        cout << w << ": " << (zly == c.pobierzLancuch().size() ? string("OK") : "pierwszy_zly=" + to_string(zly)) << "\n";
    }
    return bledy;
}
