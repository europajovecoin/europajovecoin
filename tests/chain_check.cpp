// Test tool: wczytuje plik lancucha rdzeniem EuroJackCoin,
// waliduje go pelnymi regulami i wypisuje "odcisk" stanu - do porownania 0.26 vs 0.27.
// Budowa:  g++ -std=c++17 -O2 -I<katalog_src> walidacja.cpp <src>/{blockchain,blok,hex_utils,kwoty,portfel,sha256,transakcja,zapis}.cpp -lsodium
// Usage:  chain_check file.dat [--bez-czasu]   (--bez-czasu = jak walidacja wlasnego pliku: bez reguly "czas <= teraz+2h")
#include <chrono>
#include <iostream>
#include <map>
#include <sodium.h>
#include <string>
#include "blockchain.h"
#include "sha256.h"
#include "zapis.h"

using namespace std;

int main(int argc, char** argv) {
    if (argc < 2) { cerr << "uzycie: walidacja plik.dat [--bez-czasu]\n"; return 2; }
    bool sprawdzCzas = true;
    for (int i = 2; i < argc; i++) if (string(argv[i]) == "--bez-czasu") sprawdzCzas = false;
    if (sodium_init() < 0) { cerr << "sodium_init nie powiodlo sie\n"; return 2; }

    Blockchain lancuch;
    auto t0 = chrono::steady_clock::now();
    if (!wczytajLancuch(lancuch, argv[1])) { cout << "WCZYTANIE: BLAD (plik uszkodzony lub brak)\n"; return 1; }
    auto t1 = chrono::steady_clock::now();
    const size_t n = lancuch.pobierzLancuch().size();
    size_t zly = lancuch.pierwszyNiepoprawnyBlok(0, sprawdzCzas, nullptr);
    auto t2 = chrono::steady_clock::now();

    // Odcisk stanu: salda posortowane po kluczu + liczba transakcji + hash ostatniego bloku.
    map<string, long long> salda;
    long long transakcji = 0, nagrod = 0, przelewow = 0, podaz = 0, minPrzelew = -1;
    for (const Blok& b : lancuch.pobierzLancuch()) {
        for (const Transakcja& t : b.transakcje) {
            transakcji++;
            if (t.nadawcaKluczPubliczny.empty()) {
                if (!t.odbiorcaKluczPubliczny.empty()) { nagrod++; salda[t.odbiorcaKluczPubliczny] += t.kwota; podaz += t.kwota; }
            } else {
                przelewow++;
                salda[t.nadawcaKluczPubliczny] -= t.kwota;
                salda[t.odbiorcaKluczPubliczny] += t.kwota;
                if (minPrzelew < 0 || t.kwota < minPrzelew) minPrzelew = t.kwota;
            }
        }
    }
    string wszystko;
    for (const auto& kv : salda) wszystko += kv.first + ":" + to_string(kv.second) + "\n";
    SHA256 sha;
    string odcisk = sha.oblicz(wszystko);
    const string ostatni = n ? lancuch.pobierzLancuch().back().aktualnyHash : "";

    cout << "bloki=" << n << "\n"
         << "praca=" << lancuch.praca() << "\n"
         << "pierwszy_zly=" << zly << (zly == n ? " (OK: lancuch w pelni poprawny)" : " (BLAD)") << "\n"
         << "transakcje=" << transakcji << " nagrody=" << nagrod << " przelewy=" << przelewow
         << " najmniejszy_przelew=" << minPrzelew << " (jednostek)\n"
         << "podaz_jednostek=" << podaz << " adresow_z_saldem=" << salda.size() << "\n"
         << "ostatni_hash=" << ostatni << "\n"
         << "odcisk_sald_sha256=" << odcisk << "\n"
         << "czas_wczytania_ms=" << chrono::duration_cast<chrono::milliseconds>(t1 - t0).count()
         << " czas_walidacji_ms=" << chrono::duration_cast<chrono::milliseconds>(t2 - t1).count() << "\n";
    return zly == n ? 0 : 1;
}
