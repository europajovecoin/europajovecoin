// Test portfela (0.27) na Windows: zapis jawny/zaszyfrowany, odczyt, haslo, uszkodzenia, ACL, kontrola krzywej.
// Build: see tests/README.md
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include "portfel.h"

using namespace std;
static int bledy = 0, razem = 0;
#define SPRAWDZ(w, opis) do { razem++; if (!(w)) { bledy++; cout << "BLAD: " << opis << "\n"; } } while (0)

int main(int argc, char** argv) {
    if (sodium_init() < 0) return 2;
    const string dir = argc > 1 ? argv[1] : ".";
    const string plik = dir + "/test_portfel.dat";
    remove(plik.c_str());

    // 1) jawny zapis/odczyt, ta sama para kluczy
    unsigned char seed[32];
    for (int i = 0; i < 32; i++) seed[i] = (unsigned char)(i * 7 + 1);
    Portfel a; a.ustawZSeeda(seed);
    SPRAWDZ(a.zapiszDoPliku(plik), "zapis jawny");
    Portfel b; b.wczytajZPliku(plik);
    SPRAWDZ(b.kluczPublicznyHex() == a.kluczPublicznyHex() && !b.tylkoKluczPubliczny, "odczyt jawny = ten sam klucz");
    const string podpis = a.podpisz("wiadomosc");
    SPRAWDZ(!podpis.empty() && Portfel::zweryfikuj("wiadomosc", podpis, a.kluczPublicznyHex()), "podpis weryfikuje sie");
    SPRAWDZ(!Portfel::zweryfikuj("inna", podpis, a.kluczPublicznyHex()), "podpis nie pasuje do innej wiadomosci");
    SPRAWDZ(sprawdzPlikPortfela(plik) == StanPlikuPortfela::Jawny, "stan pliku = Jawny");

    // 2) zaszyfrowanie haslem; zle haslo; podpis bez klucza prywatnego
    SPRAWDZ(a.zapiszZaszyfrowany(plik, "dobre-haslo-123"), "zapis zaszyfrowany");
    SPRAWDZ(sprawdzPlikPortfela(plik) == StanPlikuPortfela::Zaszyfrowany, "stan pliku = Zaszyfrowany");
    Portfel c; c.wczytajZPliku(plik);
    SPRAWDZ(c.tylkoKluczPubliczny && c.kluczPublicznyHex() == a.kluczPublicznyHex(), "zaszyfrowany: wczytany sam klucz publiczny");
    SPRAWDZ(c.podpisz("x").empty(), "portfel bez klucza prywatnego nie podpisuje (nowe w 0.27)");
    Portfel d; d.wczytajZPliku(plik);
    SPRAWDZ(d.odszyfrujZPliku(plik, "zle-haslo-xyz") == WynikOdszyfrowania::ZleHaslo, "zle haslo odrzucone");
    SPRAWDZ(d.odszyfrujZPliku(plik, "dobre-haslo-123") == WynikOdszyfrowania::Ok && !d.tylkoKluczPubliczny, "dobre haslo odszyfrowuje");
    SPRAWDZ(d.podpisz("wiadomosc") == podpis, "po odszyfrowaniu ten sam podpis (Ed25519 deterministyczny)");

    // 3) uszkodzenie pliku: przeklamanie jednego znaku szyfrogramu
    { ifstream we(plik); string l1, l2; getline(we, l1); getline(we, l2); we.close();
      l2[l2.size() - 3] = (l2[l2.size() - 3] == 'a') ? 'b' : 'a';
      ofstream wy(plik, ios::trunc); wy << l1 << "\n" << l2 << "\n"; }
    Portfel e; e.wczytajZPliku(plik);
    SPRAWDZ(e.odszyfrujZPliku(plik, "dobre-haslo-123") != WynikOdszyfrowania::Ok, "uszkodzony szyfrogram nie otwiera sie");

    // 4) brak dostepu/uszkodzenie nie nadpisuje: zapis do nieistniejacego katalogu zwraca false
    SPRAWDZ(!a.zapiszDoPliku(dir + "/nie_ma_takiego_katalogu/p.dat"), "zapis do nieistniejacego katalogu = false, bez wyjatku");

    // 5) ACL (Windows) / prawa 600 (Linux): wywolanie nie psuje pliku; sprawdzenie przez icacls robi skrypt zewnetrzny
    SPRAWDZ(a.zapiszDoPliku(plik), "ponowny zapis po zmianie ACL");
    zabezpieczPlikPortfela(plik);
    Portfel f; SPRAWDZ(f.wczytajZPliku(plik), "plik nadal czytelny po zabezpieczeniu");
#ifdef _WIN32
    { string polecenie = "icacls \"" + plik + "\""; for (char& ch : polecenie) if (ch == '/') ch = '\\';
      cout << "--- icacls (lista dostepu pliku portfela):\n"; fflush(stdout); system(polecenie.c_str()); }
#endif

    // 6) kontrola punktu na krzywej
    SPRAWDZ(czyAdresNaKrzywej(a.kluczPublicznyHex()), "prawdziwy klucz jest punktem na krzywej");
    int poprawne = 0, proby = 400;
    for (int i = 0; i < proby; i++) {
        unsigned char r[32]; randombytes_buf(r, 32);
        string h; static const char* H = "0123456789abcdef";
        for (unsigned char x : r) { h += H[x >> 4]; h += H[x & 15]; }
        if (czyAdresNaKrzywej(h)) poprawne++;
    }
    cout << "losowe 64-znakowe ciagi hex bedace punktem na krzywej: " << poprawne << "/" << proby << " (oczekiwane ok. 5%)\n";
    SPRAWDZ(poprawne < proby * 0.12, "tylko niewielki ulamek (ok. 5%) losowych ciagow jest punktami glownej podgrupy");
    
    SPRAWDZ(!czyAdresNaKrzywej(string(63, 'a')) && !czyAdresNaKrzywej(string(64, 'A')) && !czyAdresNaKrzywej(string(64, 'g')),
            "zla dlugosc/wielkie litery/nie-hex odrzucone");
    // mutacja jednego znaku prawdziwego adresu
    int wykryte = 0, mut = 0;
    const string pr = a.kluczPublicznyHex();
    for (size_t i = 0; i < pr.size(); i++) {
        string m = pr; m[i] = (m[i] == '0') ? '1' : '0';
        mut++; if (!czyAdresNaKrzywej(m)) wykryte++;
    }
    cout << "literowka (zmiana 1 znaku) wykryta jako punkt spoza krzywej: " << wykryte << "/" << mut << "\n";

    remove(plik.c_str());
    cout << "Test portfela: " << razem << " sprawdzen, bledy: " << bledy << "\n";
    return bledy ? 1 : 0;
}
