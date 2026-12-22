#pragma once
#include <string>
#include "sodium.h"

// Portfel — para kluczy (publiczny/prywatny) do podpisywania transakcji.
// Uzywa Ed25519 z biblioteki libsodium (sprawdzona, bezpieczna implementacja —
// wlasnych obliczen kryptografii podpisow tu NIE piszemy, zbyt latwo o blad
// ktory realnie moglby wyciec czyjs klucz prywatny).
// Co jest w pliku portfela (patrz sprawdzPlikPortfela).
// BrakDostepu = plik ISTNIEJE, ale nie da sie go otworzyc (blokada przez antywirus/backup, brak
// uprawnien) - to nie to samo co "brak pliku": nie wolno wtedy tworzyc nowego portfela.
enum class StanPlikuPortfela { Brak, Jawny, Zaszyfrowany, Uszkodzony, BrakDostepu };

// Wynik odszyfrowania portfela haslem.
enum class WynikOdszyfrowania { Ok, ZleHaslo, Uszkodzony };

struct Portfel {
    unsigned char kluczPubliczny[crypto_sign_PUBLICKEYBYTES];
    unsigned char kluczPrywatny[crypto_sign_SECRETKEYBYTES];
    // true = klucz prywatny NIE jest w pamieci (portfel zaszyfrowany haslem, wczytany sam
    // klucz publiczny) - podpisac przelew mozna dopiero po odszyfrowaniu (odszyfrujZPliku).
    bool tylkoKluczPubliczny = false;

    Portfel();
    // Klucz prywatny jest kasowany z pamieci przy niszczeniu obiektu (sodium_memzero -
    // kompilator nie moze tego "wyoptymalizowac" jak zwyklego memset).
    ~Portfel();
    Portfel(const Portfel& inny);
    Portfel& operator=(const Portfel& inny);

    // Nadpisuje klucze deterministycznie wyliczonymi z 32-bajtowego seeda
    // (patrz fraza.h/fraszaNaSeed) - do odtworzenia portfela z 12-slownej
    // frazy odzyskiwania. Ta sama fraza -> zawsze ta sama para kluczy.
    void ustawZSeeda(const unsigned char seed[crypto_sign_SEEDBYTES]);

    std::string kluczPublicznyHex() const;

    // Podpisuje wiadomosc kluczem prywatnym tego portfela, zwraca podpis jako hex
    std::string podpisz(const std::string& wiadomosc) const;

    // Sprawdza czy podpis (hex) pasuje do wiadomosci i klucza publicznego (hex)
    static bool zweryfikuj(const std::string& wiadomosc, const std::string& podpisHex, const std::string& kluczPublicznyHex);

    // Zapisuje klucz publiczny i PRYWATNY (hex, po jednym na linie) do pliku —
    // zeby tozsamosc przetrwala miedzy uruchomieniami programu. Plik zawiera
    // klucz prywatny, wiec nie powinien trafic do gita. Zapis ATOMOWY (plik
    // tymczasowy + podmiana): awaria w trakcie zostawia poprzedni plik nietkniety.
    bool zapiszDoPliku(const std::string& nazwaPliku) const;

    // Zapisuje portfel ZASZYFROWANY haslem (od 0.22): klucz publiczny jawnie (do salda
    // i kopania), ziarno klucza prywatnego zaszyfrowane: Argon2id (z hasla) +
    // XChaCha20-Poly1305 (szyfr z kontrola integralnosci; klucz publiczny jako dane
    // dodatkowe - podmiana czesci pliku tez jest wykrywana). Zapis atomowy.
    // Wymaga klucza prywatnego w pamieci (nie tylkoKluczPubliczny).
    bool zapiszZaszyfrowany(const std::string& nazwaPliku, const std::string& haslo) const;

    // Wczytuje klucze zapisane przez zapiszDoPliku(). Zwraca false, jesli plik
    // nie istnieje, ma zly format albo para kluczy jest NIESPOJNA (klucz publiczny nie
    // pasuje do prywatnego - np. przeklamany plik) — portfel zostaje wtedy bez zmian.
    // Plik ZASZYFROWANY: wczytuje sam klucz publiczny (tylkoKluczPubliczny = true).
    bool wczytajZPliku(const std::string& nazwaPliku);

    // Odszyfrowuje zaszyfrowany plik portfela haslem. Przy bledzie (zle haslo, uszkodzony
    // plik) portfel zostaje bez zmian, a plik NIGDY nie jest zmieniany.
    WynikOdszyfrowania odszyfrujZPliku(const std::string& nazwaPliku, const std::string& haslo);

    // Kasuje klucz prywatny z pamieci (zostaje klucz publiczny).
    void wyczyscKluczPrywatny();
};

// Sprawdza plik portfela BEZ hasla: brak / jawny / zaszyfrowany / uszkodzony
// (zla budowa pliku, zly klucz). Zaszyfrowany = poprawna budowa; czy haslo pasuje,
// wiadomo dopiero przy odszyfrowaniu.
StanPlikuPortfela sprawdzPlikPortfela(const std::string& nazwaPliku);

// Minimalna dlugosc hasla portfela.
constexpr size_t MIN_DLUGOSC_HASLA = 8;

// Sprawdza czy string WYGLADA jak prawdziwy klucz publiczny (poprawna dlugosc +
// same znaki hex) — nie sprawdza czy taki klucz naprawde gdzies istnieje, tylko
// czy ma sensowny format. Do uzycia przy wpisywaniu klucza odbiorcy transakcji,
// zeby literowka nie wyslala monet w nicosc bez ostrzezenia.
bool czyPoprawnyKluczPubliczny(const std::string& kluczHex);

// Ustawia prawa pliku portfela na "tylko wlasciciel". Linux/Mac: 600. Windows (od 0.27): lista dostepu
// tylko dla biezacego uzytkownika i SYSTEM, bez dziedziczenia z folderu. Bledy sa ignorowane.
void zabezpieczPlikPortfela(const std::string& nazwaPliku);

// Czy adres (klucz publiczny, 64 znaki hex malymi literami) jest PUNKTEM NA KRZYWEJ Ed25519 (od 0.27) -
// literowka w srodku adresu daje poprawny FORMAT, a w ok. 95% przypadkow nie jest juz prawdziwym kluczem.
bool czyAdresNaKrzywej(const std::string& kluczHex);
