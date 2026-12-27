#include "podpis_seeda.h"

#include <sodium.h>

#include <cstring>
#include <mutex>

using namespace std;

namespace {
    const char* const ETYKIETA_LOSU = "LOS ";
    const char* const ETYKIETA_PODPISU = "PODPIS ";
    // Domena podpisu: podpis seeda nie zadziala w zadnym innym kontekscie (np. jako podpis przelewu).
    const char* const DOMENA_PODPISU = "EJC4-PODPIS-SEEDA-1\n";

    const size_t DLUGOSC_LOSU = 32;                         // znakow hex
    const size_t DLUGOSC_PODPISU_HEX = crypto_sign_BYTES * 2; // 128
    const size_t DLUGOSC_KLUCZA_HEX = crypto_sign_PUBLICKEYBYTES * 2; // 64
    const size_t DLUGOSC_ZIARNA_HEX = crypto_sign_SEEDBYTES * 2;      // 64
    // "PODPIS " + 128 znakow + "\n"
    const size_t DLUGOSC_WIERSZA_PODPISU = 7 + DLUGOSC_PODPISU_HEX + 1;
    // "LOS " + 32 znaki + "\n"
    const size_t DLUGOSC_WIERSZA_LOSU = 4 + DLUGOSC_LOSU + 1;

    bool inicjalizujSodium() {
        static const int wynik = sodium_init(); // bezpieczne wielokrotnie i z wielu watkow
        return wynik >= 0;
    }

    bool czyHexMaly(const string& s, size_t dlugosc) {
        if (s.size() != dlugosc) return false;
        for (char c : s) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        }
        return true;
    }

    string naHex(const unsigned char* dane, size_t dlugosc) {
        static const char* cyfry = "0123456789abcdef";
        string wynik;
        wynik.reserve(dlugosc * 2);
        for (size_t i = 0; i < dlugosc; i++) {
            wynik += cyfry[dane[i] >> 4];
            wynik += cyfry[dane[i] & 15];
        }
        return wynik;
    }

    // Tylko dla tekstu, ktory przeszedl czyHexMaly.
    void zHex(const string& hex, unsigned char* wyjscie) {
        for (size_t i = 0; i < hex.size() / 2; i++) {
            auto wartosc = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            wyjscie[i] = (unsigned char)(wartosc(hex[2 * i]) << 4 | wartosc(hex[2 * i + 1]));
        }
    }

    // Wiadomosc, ktora faktycznie podpisujemy: domena + numer zapytania + SHA-256 odpowiedzi.
    // (Podpisujemy skrot, a nie cala odpowiedz - ta moze miec kilka MB bloku.)
    string wiadomoscDoPodpisu(const char* tresc, size_t dlugosc, const string& los) {
        unsigned char skrot[crypto_hash_sha256_BYTES];
        crypto_hash_sha256(skrot, (const unsigned char*)tresc, dlugosc);
        string w = DOMENA_PODPISU;
        w += los;
        w += '\n';
        w.append((const char*)skrot, sizeof(skrot));
        return w;
    }

    struct KluczPodpisu {
        mutex zamek;
        bool jest = false;
        unsigned char tajny[crypto_sign_SECRETKEYBYTES] = {0};
    };
    KluczPodpisu& klucz() {
        static KluczPodpisu k;
        return k;
    }
}

namespace podpisSeeda {

    string noweLos() {
        if (!inicjalizujSodium()) return "";
        unsigned char b[DLUGOSC_LOSU / 2];
        randombytes_buf(b, sizeof(b));
        return naHex(b, sizeof(b));
    }

    bool czyPoprawnyLos(const string& los) {
        return czyHexMaly(los, DLUGOSC_LOSU);
    }

    string dopiszLos(const string& zapytanie, const string& los) {
        string wynik = zapytanie;
        if (!wynik.empty() && wynik.back() != '\n') wynik += '\n';
        wynik += ETYKIETA_LOSU;
        wynik += los;
        wynik += '\n';
        return wynik;
    }

    bool losZZapytania(const string& zapytanie, string& los) {
        if (zapytanie.size() < DLUGOSC_WIERSZA_LOSU + 1) return false;
        const size_t poczatek = zapytanie.size() - DLUGOSC_WIERSZA_LOSU;
        // Wiersz LOS musi zaczynac sie od poczatku linii (poprzedni znak to '\n').
        if (zapytanie[poczatek - 1] != '\n') return false;
        if (zapytanie.compare(poczatek, 4, ETYKIETA_LOSU) != 0) return false;
        const string kandydat = zapytanie.substr(poczatek + 4, DLUGOSC_LOSU);
        if (!czyPoprawnyLos(kandydat)) return false;
        los = kandydat;
        return true;
    }

    bool wygenerujZiarno(string& ziarnoHex) {
        if (!inicjalizujSodium()) return false;
        unsigned char ziarno[crypto_sign_SEEDBYTES];
        randombytes_buf(ziarno, sizeof(ziarno));
        ziarnoHex = naHex(ziarno, sizeof(ziarno));
        sodium_memzero(ziarno, sizeof(ziarno));
        return true;
    }

    bool kluczPublicznyZZiarna(const string& ziarnoHex, string& publicznyHex) {
        if (!inicjalizujSodium() || !czyHexMaly(ziarnoHex, DLUGOSC_ZIARNA_HEX)) return false;
        unsigned char ziarno[crypto_sign_SEEDBYTES];
        unsigned char pub[crypto_sign_PUBLICKEYBYTES];
        unsigned char tajny[crypto_sign_SECRETKEYBYTES];
        zHex(ziarnoHex, ziarno);
        crypto_sign_seed_keypair(pub, tajny, ziarno);
        publicznyHex = naHex(pub, sizeof(pub));
        sodium_memzero(ziarno, sizeof(ziarno));
        sodium_memzero(tajny, sizeof(tajny));
        return true;
    }

    bool ustawKluczPodpisu(const string& ziarnoHex) {
        if (!inicjalizujSodium() || !czyHexMaly(ziarnoHex, DLUGOSC_ZIARNA_HEX)) return false;
        unsigned char ziarno[crypto_sign_SEEDBYTES];
        unsigned char pub[crypto_sign_PUBLICKEYBYTES];
        zHex(ziarnoHex, ziarno);
        KluczPodpisu& k = klucz();
        lock_guard<mutex> z(k.zamek);
        crypto_sign_seed_keypair(pub, k.tajny, ziarno);
        k.jest = true;
        sodium_memzero(ziarno, sizeof(ziarno));
        return true;
    }

    bool czyMamKluczPodpisu() {
        KluczPodpisu& k = klucz();
        lock_guard<mutex> z(k.zamek);
        return k.jest;
    }

    bool dopiszPodpis(string& odpowiedz, const string& los) {
        if (!inicjalizujSodium() || !czyPoprawnyLos(los)) return false;
        if (!odpowiedz.empty() && odpowiedz.back() != '\n') odpowiedz += '\n';
        const string wiadomosc = wiadomoscDoPodpisu(odpowiedz.data(), odpowiedz.size(), los);
        unsigned char podpis[crypto_sign_BYTES];
        {
            KluczPodpisu& k = klucz();
            lock_guard<mutex> z(k.zamek);
            if (!k.jest) return false;
            crypto_sign_detached(podpis, nullptr, (const unsigned char*)wiadomosc.data(), wiadomosc.size(), k.tajny);
        }
        odpowiedz += ETYKIETA_PODPISU;
        odpowiedz += naHex(podpis, sizeof(podpis));
        odpowiedz += '\n';
        return true;
    }

    WynikSprawdzenia sprawdzOdpowiedz(const string& surowa, const string& los, const string& publicznyHex,
                                      string* tresc) {
        // Wiersz PODPIS ma stala dlugosc i stoi na samym koncu; przed nim musi byc koniec poprzedniego wiersza.
        if (surowa.size() < DLUGOSC_WIERSZA_PODPISU + 1) return WynikSprawdzenia::BrakPodpisu;
        const size_t poczatek = surowa.size() - DLUGOSC_WIERSZA_PODPISU;
        if (surowa[poczatek - 1] != '\n') return WynikSprawdzenia::BrakPodpisu;
        if (surowa.compare(poczatek, 7, ETYKIETA_PODPISU) != 0) return WynikSprawdzenia::BrakPodpisu;
        const string podpisHex = surowa.substr(poczatek + 7, DLUGOSC_PODPISU_HEX);
        if (!czyHexMaly(podpisHex, DLUGOSC_PODPISU_HEX)) return WynikSprawdzenia::BrakPodpisu;

        if (!inicjalizujSodium() || !czyPoprawnyLos(los) || !czyHexMaly(publicznyHex, DLUGOSC_KLUCZA_HEX)) {
            return WynikSprawdzenia::ZlyPodpis;
        }
        unsigned char pub[crypto_sign_PUBLICKEYBYTES];
        unsigned char podpis[crypto_sign_BYTES];
        zHex(publicznyHex, pub);
        zHex(podpisHex, podpis);

        const string wiadomosc = wiadomoscDoPodpisu(surowa.data(), poczatek, los);
        if (crypto_sign_verify_detached(podpis, (const unsigned char*)wiadomosc.data(), wiadomosc.size(), pub) != 0) {
            return WynikSprawdzenia::ZlyPodpis;
        }
        if (tresc) *tresc = surowa.substr(0, poczatek);
        return WynikSprawdzenia::Dobry;
    }
}
