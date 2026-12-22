#include "wezly.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <mutex>

using namespace std;

namespace {
    // "-" w pliku/na drucie oznacza "pole nieznane" - unika pustego,
    // niejednoznacznego pola w formacie rozdzielanym spacjami.
    string doZapisu(const string& pole) {
        return pole.empty() ? "-" : pole;
    }
    string zOdczytu(const string& pole) {
        return pole == "-" ? "" : pole;
    }
    string przytnij(const string& s) {
        size_t start = s.find_first_not_of(" \t\r\n");
        if (start == string::npos) return "";
        size_t end = s.find_last_not_of(" \t\r\n");
        return s.substr(start, end - start + 1);
    }

    // Klucz publiczny: dokladnie 64 znaki hex (zapisywany malymi literami) - cokolwiek
    // innego traktujemy jak brak klucza.
    string oczyscKlucz(const string& klucz) {
        if (klucz.size() != 64) return "";
        string wynik = klucz;
        for (char& c : wynik) {
            if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
            else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return "";
        }
        return wynik;
    }

    // Nazwa: bez znakow sterujacych, najwyzej MAKS_DLUGOSC_NAZWY_WEZLA znakow (UTF-8 -
    // nie przecinamy polskiej litery w polowie).
    // Od 0.27 przez wspolny filtr (poprawny UTF-8, bez znakow niewidocznych, limit w znakach I bajtach).
    string oczyscNazwe(const string& nazwa) {
        return oczyscTekstUzytkownika(przytnij(nazwa), MAKS_DLUGOSC_NAZWY_WEZLA, 4 * MAKS_DLUGOSC_NAZWY_WEZLA);
    }

    // Adres: tylko znaki mozliwe w zapisie IPv4/IPv6, rozsadna dlugosc.
    bool czyZnakiAdresu(const string& ip) {
        if (ip.empty() || ip.size() > 45) return false;
        for (char c : ip) {
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == '.' || c == ':'))
                return false;
        }
        return true;
    }

    // "ip port klucz nazwa" - nazwa jako OSTATNIE pole zajmuje reszte linii
    // (moze zawierac spacje), starsze/krotsze linie (bez klucza/nazwy) tez
    // dzialaja - brakujace pola zostaja puste.
    bool wczytajWezelZLinii(const string& linia, Wezel& w) {
        if (linia.size() > MAKS_DLUGOSC_LINII_WEZLA) return false;
        istringstream ss(linia);
        if (!(ss >> w.ip >> w.port)) return false;
        if (!czyZnakiAdresu(w.ip)) return false;

        string klucz;
        if (ss >> klucz) w.kluczPubliczny = oczyscKlucz(zOdczytu(klucz));

        string resztaLinii;
        getline(ss, resztaLinii);
        w.nazwaUzytkownika = oczyscNazwe(zOdczytu(przytnij(resztaLinii)));
        return true;
    }

    // Wszystkie operacje na plikach list wezlow - z wielu watkow naraz (obsluga kilku
    // polaczen jednoczesnie, rozglaszanie w tle) - pod jednym zamkiem.
    recursive_mutex& zamekWezlow() {
        static recursive_mutex zamek;
        return zamek;
    }

    string zapiszWezelDoLinii(const Wezel& w) {
        return w.ip + " " + to_string(w.port) + " " + doZapisu(w.kluczPubliczny) + " " + doZapisu(w.nazwaUzytkownika);
    }
}

vector<Wezel> wczytajZnaneWezly(const string& nazwaPliku) {
    lock_guard<recursive_mutex> zamek(zamekWezlow());
    vector<Wezel> wezly;
    ifstream plik(nazwaPliku);
    if (!plik.is_open()) return wezly;

    string linia;
    while (getline(plik, linia)) {
        // Plik zapisany na Windows ma konce linii \r\n - na Linuxie/Macu \r zostalby
        // w linii (np. doklejony do nazwy uzytkownika).
        if (!linia.empty() && linia.back() == '\r') linia.pop_back();
        Wezel w;
        if (wczytajWezelZLinii(linia, w)) wezly.push_back(w);
    }

    return wezly;
}

void dodajZnanyWezel(const string& nazwaPliku, const string& ipWejsciowe, int port,
                      const string& kluczPublicznySurowy, const string& nazwaUzytkownikaSurowa) {
    lock_guard<recursive_mutex> zamek(zamekWezlow());
    // Ten sam adres zapisany roznie ("010.0.0.1", "2001:DB8::1" vs "2001:db8:0:0:0:0:0:1")
    // nie moze zajmowac wielu miejsc na liscie - zapisujemy postac kanoniczna (od 0.27).
    const string kanoniczny = kanonicznyAdresIp(ipWejsciowe);
    const string ip = kanoniczny.empty() ? ipWejsciowe : kanoniczny;
    if (!czyZnakiAdresu(ip)) return;
    const string kluczPubliczny = oczyscKlucz(kluczPublicznySurowy);
    const string nazwaUzytkownika = oczyscNazwe(nazwaUzytkownikaSurowa);
    vector<Wezel> wezly = wczytajZnaneWezly(nazwaPliku);
    for (auto& w : wezly) {
        if (w.ip == ip && w.port == port) {
            bool zmieniono = false;
            if (w.kluczPubliczny.empty() && !kluczPubliczny.empty()) {
                w.kluczPubliczny = kluczPubliczny;
                zmieniono = true;
            }
            if (w.nazwaUzytkownika.empty() && !nazwaUzytkownika.empty()) {
                w.nazwaUzytkownika = nazwaUzytkownika;
                zmieniono = true;
            }
            if (zmieniono) nadpiszZnaneWezly(nazwaPliku, wezly);
            return; // juz znany
        }
    }

    ofstream plik(nazwaPliku, ios::app);
    if (!plik.is_open()) return;

    if (wezly.size() >= MAKS_ZNANYCH_WEZLOW) return; // lista pelna - nie zasmiecamy jej dalej

    Wezel nowy{ ip, port, kluczPubliczny, nazwaUzytkownika };
    plik << zapiszWezelDoLinii(nowy) << "\n";
}

void nadpiszZnaneWezly(const string& nazwaPliku, const vector<Wezel>& wezly) {
    lock_guard<recursive_mutex> zamek(zamekWezlow());
    ofstream plik(nazwaPliku, ios::trunc);
    if (!plik.is_open()) return;

    for (const auto& w : wezly) plik << zapiszWezelDoLinii(w) << "\n";
}

void usunZnanyWezel(const string& nazwaPliku, const string& ip, int port) {
    lock_guard<recursive_mutex> zamek(zamekWezlow());
    vector<Wezel> wezly = wczytajZnaneWezly(nazwaPliku);
    vector<Wezel> pozostale;
    bool usunieto = false;
    for (const auto& w : wezly) {
        if (w.ip == ip && w.port == port) { usunieto = true; continue; }
        pozostale.push_back(w);
    }
    if (usunieto) nadpiszZnaneWezly(nazwaPliku, pozostale);
}

string serializujWezly(const vector<Wezel>& wezly) {
    ostringstream wyjscie;
    for (const auto& w : wezly) wyjscie << zapiszWezelDoLinii(w) << "\n";
    return wyjscie.str();
}

vector<Wezel> deserializujWezly(const string& dane) {
    vector<Wezel> wezly;
    istringstream ss(dane);
    string linia;
    // Przerywamy po 100 poprawnych wpisach: reszta i tak jest odrzucana, a ramka z milionami linii
    // budowala wczesniej caly wektor, zanim zadzialal limit.
    const size_t MAKS_WPISOW = 100;
    size_t przeczytane = 0;
    while (getline(ss, linia)) {
        if (++przeczytane > 4 * MAKS_WPISOW) break; // takze smieci nie moga ciagnac sie w nieskonczonosc
        Wezel w;
        if (wczytajWezelZLinii(linia, w)) {
            wezly.push_back(w);
            if (wezly.size() >= MAKS_WPISOW) break;
        }
    }
    return wezly;
}

namespace {
    bool parsujIPv4(const string& ip, int oktety[4]) {
        int numer = 0;
        size_t poz = 0;
        while (numer < 4) {
            if (poz >= ip.size() || ip[poz] < '0' || ip[poz] > '9') return false;
            int wartosc = 0, cyfry = 0;
            while (poz < ip.size() && ip[poz] >= '0' && ip[poz] <= '9') {
                wartosc = wartosc * 10 + (ip[poz] - '0');
                if (++cyfry > 3 || wartosc > 255) return false;
                poz++;
            }
            oktety[numer++] = wartosc;
            if (numer < 4) {
                if (poz >= ip.size() || ip[poz] != '.') return false;
                poz++;
            }
        }
        return poz == ip.size();
    }

    bool czyPrywatnyIPv4(const int o[4]) {
        return o[0] == 10
            || (o[0] == 172 && o[1] >= 16 && o[1] <= 31)
            || (o[0] == 192 && o[1] == 168)
            || (o[0] == 100 && o[1] >= 64 && o[1] <= 127); // 100.64.0.0/10 - wspolna przestrzen CGNAT
    }

    bool czyNiezdatnyIPv4(const int o[4]) {
        return o[0] == 0 || o[0] == 127 || (o[0] == 169 && o[1] == 254) || o[0] >= 224
            // zarezerwowane/dokumentacyjne (od 0.27): 192.0.0.0/24, 192.0.2.0/24, 192.88.99.0/24,
            // 198.18.0.0/15 (testy wydajnosci), 198.51.100.0/24, 203.0.113.0/24
            || (o[0] == 192 && o[1] == 0 && (o[2] == 0 || o[2] == 2))
            || (o[0] == 192 && o[1] == 88 && o[2] == 99)
            || (o[0] == 198 && (o[1] == 18 || o[1] == 19))
            || (o[0] == 198 && o[1] == 51 && o[2] == 100)
            || (o[0] == 203 && o[1] == 0 && o[2] == 113);
    }

    int wartoscHex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // IPv6 -> 16 bajtow (od 0.27 klasyfikujemy adresy po BAJTACH, a nie po tekscie: dawny filtr
    // po przedrostku tekstu omijal zapis "0:0:0:0:0:ffff:7f00:1", "::0001" i inne). Obsluguje
    // skracanie "::" oraz koncowy zapis IPv4 (a.b.c.d); odrzuca strefy (%) i smieci.
    bool parsujIPv6(const string& ip, unsigned char wyjscie[16]) {
        if (ip.size() < 2 || ip.size() > 45 || ip.find('%') != string::npos) return false;
        unsigned int g[8];
        int n = 0, skrot = -1; // skrot = ile grup stoi PRZED "::" (-1 = brak skrotu)
        size_t i = 0;
        if (ip[0] == ':') {
            if (ip[1] != ':') return false;
            skrot = 0;
            i = 2;
        }
        while (i < ip.size()) {
            size_t j = i;
            unsigned int wartosc = 0;
            int cyfry = 0;
            while (j < ip.size() && wartoscHex(ip[j]) >= 0) {
                wartosc = wartosc * 16 + (unsigned int)wartoscHex(ip[j]);
                if (++cyfry > 4) return false;
                j++;
            }
            if (j < ip.size() && ip[j] == '.') {
                int o[4];
                if (!parsujIPv4(ip.substr(i), o) || n > 6) return false; // IPv4 zajmuje 2 grupy i musi byc na koncu
                g[n++] = (unsigned int)((o[0] << 8) | o[1]);
                g[n++] = (unsigned int)((o[2] << 8) | o[3]);
                i = ip.size();
                break;
            }
            if (cyfry == 0 || n >= 8) return false;
            g[n++] = wartosc;
            i = j;
            if (i == ip.size()) break;
            if (ip[i] != ':') return false;
            i++;
            if (i < ip.size() && ip[i] == ':') {
                if (skrot >= 0) return false; // drugi "::"
                skrot = n;
                i++;
            } else if (i == ip.size()) {
                return false; // pojedynczy ':' na koncu
            }
        }
        unsigned int pelne[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        if (skrot < 0) {
            if (n != 8) return false;
            for (int k = 0; k < 8; k++) pelne[k] = g[k];
        } else {
            if (n >= 8) return false; // "::" musi zastapic co najmniej jedna grupe
            const int za = n - skrot;
            for (int k = 0; k < skrot; k++) pelne[k] = g[k];
            for (int k = 0; k < za; k++) pelne[8 - za + k] = g[skrot + k];
        }
        for (int k = 0; k < 8; k++) {
            wyjscie[2 * k] = (unsigned char)(pelne[k] >> 8);
            wyjscie[2 * k + 1] = (unsigned char)(pelne[k] & 0xFF);
        }
        return true;
    }

    // Adres, z ktorym ma sens laczyc sie przez internet: globalny unicast 2000::/3, bez blokow
    // przejsciowych i dokumentacyjnych. Wszystko inne (::, ::1, v4-mapped ::ffff:/96, NAT64 64:ff9b::/96,
    // ULA fc00::/7, link-local fe80::/10, multicast ff00::/8 ...) lezy POZA 2000::/3 i odpada samo.
    bool czyPublicznyIPv6(const unsigned char b[16]) {
        if ((b[0] & 0xE0) != 0x20) return false;
        const unsigned int p16 = (unsigned int)((b[0] << 8) | b[1]);
        const unsigned int p32b = (unsigned int)((b[2] << 8) | b[3]);
        if (p16 == 0x2002) return false;                                  // 6to4
        if (p16 == 0x2001 && (p32b < 0x0200 || p32b == 0x0DB8)) return false; // Teredo i 2001::/23 (protokoly IETF), dokumentacja
        if (p16 == 0x3FFF && (b[2] & 0xF0) == 0) return false;            // 3fff::/20 dokumentacja
        return true;
    }
}

bool czyAdresWezlaDoWymiany(const string& ip, int port, const string& mojAdresLokalny) {
    if (port < 1024 || port > 65535) return false;

    int o[4];
    if (parsujIPv4(ip, o)) {
        if (czyNiezdatnyIPv4(o)) return false;
        if (!czyPrywatnyIPv4(o)) return true; // zwykly, publiczny adres

        // Adres prywatny: sensowny tylko w NASZEJ podsieci (/24).
        int moj[4];
        return parsujIPv4(mojAdresLokalny, moj) && moj[0] == o[0] && moj[1] == o[1] && moj[2] == o[2];
    }

    // IPv6: klasyfikacja po bajtach (nie po tekscie), tylko globalne adresy publiczne.
    unsigned char bajty[16];
    if (!parsujIPv6(ip, bajty)) return false; // ani IPv4, ani IPv6 - np. nazwa hosta
    return czyPublicznyIPv6(bajty);
}

string kanonicznyAdresIp(const string& ip) {
    int o[4];
    if (parsujIPv4(ip, o)) {
        return to_string(o[0]) + "." + to_string(o[1]) + "." + to_string(o[2]) + "." + to_string(o[3]);
    }
    unsigned char b[16];
    if (!parsujIPv6(ip, b)) return "";
    static const char* cyfry = "0123456789abcdef";
    string wynik;
    for (int k = 0; k < 8; k++) {
        unsigned int grupa = (unsigned int)((b[2 * k] << 8) | b[2 * k + 1]);
        if (k > 0) wynik += ':';
        string g;
        do { g.insert(g.begin(), cyfry[grupa & 0xF]); grupa >>= 4; } while (grupa);
        wynik += g;
    }
    return wynik;
}

namespace {
    // Dekoduje jeden znak UTF-8 z pozycji i. Zwraca liczbe bajtow (0 = bledna sekwencja).
    // Odrzuca zbyt dlugie zapisy, surogaty i wartosci > U+10FFFF.
    size_t dekodujUtf8(const string& s, size_t i, unsigned int& kod) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { kod = c; return 1; }
        size_t dl;
        unsigned int minimum;
        if (c >= 0xC2 && c <= 0xDF)      { dl = 2; kod = c & 0x1F; minimum = 0x80; }
        else if (c >= 0xE0 && c <= 0xEF) { dl = 3; kod = c & 0x0F; minimum = 0x800; }
        else if (c >= 0xF0 && c <= 0xF4) { dl = 4; kod = c & 0x07; minimum = 0x10000; }
        else return 0;
        if (i + dl > s.size()) return 0;
        for (size_t k = 1; k < dl; k++) {
            const unsigned char n = (unsigned char)s[i + k];
            if ((n & 0xC0) != 0x80) return 0;
            kod = (kod << 6) | (n & 0x3F);
        }
        if (kod < minimum || kod > 0x10FFFF || (kod >= 0xD800 && kod <= 0xDFFF)) return 0;
        return dl;
    }

    // Rozne spacje (NBSP, en/em space, ideograficzna...) - traktowane jak zwykla spacja.
    bool czySpacjaUnicode(unsigned int k) {
        return k == ' ' || k == 0xA0 || k == 0x1680 || (k >= 0x2000 && k <= 0x200A) || k == 0x202F || k == 0x205F || k == 0x3000;
    }

    // Znaki, ktorych nie chcemy w pseudonimie/nazwie: sterujace, niewidoczne, zmieniajace kierunek
    // tekstu (podszywanie sie pod inny pseudonim), wypelniacze, tagi, uzycie prywatne, niecharaktery.
    bool czyZnakNiedozwolony(unsigned int k) {
        return k < 0x20 || k == 0x7F || (k >= 0x80 && k <= 0x9F)
            || k == 0xAD || k == 0x034F || k == 0x061C || k == 0x115F || k == 0x1160 || k == 0x17B4 || k == 0x17B5 || k == 0x180E
            || (k >= 0x200B && k <= 0x200F)   // zero-width, LRM, RLM
            || (k >= 0x2028 && k <= 0x202E)   // separatory, LRE/RLE/PDF/LRO/RLO
            || (k >= 0x2060 && k <= 0x206F)   // word joiner, izolaty kierunku, przestarzale formatujace
            || k == 0x3164 || k == 0xFEFF || k == 0xFFA0
            || (k >= 0xFE00 && k <= 0xFE0F)   // selektory wariantow
            || (k >= 0xE000 && k <= 0xF8FF)   // uzycie prywatne
            || (k >= 0xFFF0 && k <= 0xFFFF)   // specjalne, niecharaktery
            || (k >= 0xE0000);                // tagi i uzycie prywatne w plaszczyznach 14-16
    }
}

namespace {
    struct Podmiana { unsigned int kod; char znak; };
    // Litery z ogonkami (jezyki programu), cyrylica i greka wygladajace jak lacinskie, pelnoszerokie.
    // 'i' i 'l' sprowadzamy do 'l' (w wielu czcionkach "I" i "l" sa nie do odroznienia).
    const Podmiana PODMIANY[] = {
        {0xC0,'a'},{0xC1,'a'},{0xC2,'a'},{0xC3,'a'},{0xC4,'a'},{0xC5,'a'},{0xC6,'a'},{0xC7,'c'},{0xC8,'e'},{0xC9,'e'},{0xCA,'e'},{0xCB,'e'},
        {0xCC,'l'},{0xCD,'l'},{0xCE,'l'},{0xCF,'l'},{0xD1,'n'},{0xD2,'o'},{0xD3,'o'},{0xD4,'o'},{0xD5,'o'},{0xD6,'o'},{0xD8,'o'},
        {0xD9,'u'},{0xDA,'u'},{0xDB,'u'},{0xDC,'u'},{0xDD,'y'},{0xDF,'s'},
        {0xE0,'a'},{0xE1,'a'},{0xE2,'a'},{0xE3,'a'},{0xE4,'a'},{0xE5,'a'},{0xE6,'a'},{0xE7,'c'},{0xE8,'e'},{0xE9,'e'},{0xEA,'e'},{0xEB,'e'},
        {0xEC,'l'},{0xED,'l'},{0xEE,'l'},{0xEF,'l'},{0xF1,'n'},{0xF2,'o'},{0xF3,'o'},{0xF4,'o'},{0xF5,'o'},{0xF6,'o'},{0xF8,'o'},
        {0xF9,'u'},{0xFA,'u'},{0xFB,'u'},{0xFC,'u'},{0xFD,'y'},{0xFF,'y'},
        {0x104,'a'},{0x105,'a'},{0x106,'c'},{0x107,'c'},{0x10C,'c'},{0x10D,'c'},{0x118,'e'},{0x119,'e'},{0x11A,'e'},{0x11B,'e'},
        {0x131,'l'},{0x141,'l'},{0x142,'l'},{0x143,'n'},{0x144,'n'},{0x158,'r'},{0x159,'r'},{0x15A,'s'},{0x15B,'s'},{0x160,'s'},{0x161,'s'},
        {0x16E,'u'},{0x16F,'u'},{0x179,'z'},{0x17A,'z'},{0x17B,'z'},{0x17C,'z'},{0x17D,'z'},{0x17E,'z'},
        // greka
        {0x391,'a'},{0x392,'b'},{0x395,'e'},{0x396,'z'},{0x397,'h'},{0x399,'l'},{0x39A,'k'},{0x39C,'m'},{0x39D,'n'},{0x39F,'o'},
        {0x3A1,'p'},{0x3A4,'t'},{0x3A5,'y'},{0x3A7,'x'},{0x3B1,'a'},{0x3B2,'b'},{0x3B5,'e'},{0x3B9,'l'},{0x3BA,'k'},{0x3BD,'v'},
        {0x3BF,'o'},{0x3C1,'p'},{0x3C4,'t'},{0x3C5,'u'},{0x3C7,'x'},
        // cyrylica
        {0x401,'e'},{0x405,'s'},{0x406,'l'},{0x408,'j'},{0x410,'a'},{0x412,'b'},{0x415,'e'},{0x41A,'k'},{0x41C,'m'},{0x41D,'h'},
        {0x41E,'o'},{0x420,'p'},{0x421,'c'},{0x422,'t'},{0x423,'y'},{0x425,'x'},{0x430,'a'},{0x432,'b'},{0x435,'e'},{0x43A,'k'},
        {0x43C,'m'},{0x43D,'h'},{0x43E,'o'},{0x440,'p'},{0x441,'c'},{0x442,'t'},{0x443,'y'},{0x445,'x'},{0x451,'e'},{0x454,'e'},
        {0x455,'s'},{0x456,'l'},{0x457,'l'},{0x458,'j'},
    };
}

string szkieletPseudonimu(const string& pseudonimUtf8) {
    string wynik;
    for (size_t i = 0; i < pseudonimUtf8.size();) {
        unsigned int kod = 0;
        const size_t dl = dekodujUtf8(pseudonimUtf8, i, kod);
        if (dl == 0) { i++; continue; }
        const size_t poczatek = i;
        i += dl;
        // pelnoszerokie litery i cyfry -> zwykle
        if (kod >= 0xFF21 && kod <= 0xFF3A) kod = kod - 0xFF21 + 'A';
        else if (kod >= 0xFF41 && kod <= 0xFF5A) kod = kod - 0xFF41 + 'a';
        else if (kod >= 0xFF10 && kod <= 0xFF19) kod = kod - 0xFF10 + '0';
        if (kod < 0x80) {
            char c = (char)kod;
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (c == 'i' || c == '1' || c == '|') c = 'l';
            else if (c == '0') c = 'o';
            wynik += c;
            continue;
        }
        char zamiennik = 0;
        for (const Podmiana& p : PODMIANY) {
            if (p.kod == kod) { zamiennik = p.znak; break; }
        }
        if (zamiennik) wynik += zamiennik == 'i' ? 'l' : zamiennik;
        else wynik.append(pseudonimUtf8, poczatek, dl);
    }
    return wynik;
}

string oczyscTekstUzytkownika(const string& tekst, size_t maksZnakow, size_t maksBajtow) {
    string wynik;
    size_t znaki = 0;
    bool poSpacji = true; // true na poczatku = pomijamy spacje wiodace
    // Dalszych bajtow i tak nie zmiescimy - nie analizujemy w nieskonczonosc.
    const size_t zasieg = min(tekst.size(), maksBajtow * 4 + 16);
    for (size_t i = 0; i < zasieg;) {
        unsigned int kod = 0;
        const size_t dl = dekodujUtf8(tekst, i, kod);
        if (dl == 0) { i++; continue; } // bledny bajt - pomijamy
        const size_t poczatek = i;
        i += dl;
        if (czySpacjaUnicode(kod)) {
            if (poSpacji) continue;
            if (znaki + 1 > maksZnakow || wynik.size() + 1 > maksBajtow) break;
            wynik += ' ';
            znaki++;
            poSpacji = true;
            continue;
        }
        if (czyZnakNiedozwolony(kod)) continue;
        if (znaki + 1 > maksZnakow || wynik.size() + dl > maksBajtow) break;
        wynik.append(tekst, poczatek, dl);
        znaki++;
        poSpacji = false;
    }
    while (!wynik.empty() && wynik.back() == ' ') wynik.pop_back();
    return wynik;
}

bool czyAdresSieciLokalnej(const string& ip) {
    int o[4];
    if (!parsujIPv4(ip, o)) return false;
    return o[0] == 10 || (o[0] == 172 && o[1] >= 16 && o[1] <= 31) || (o[0] == 192 && o[1] == 168);
}

vector<Wezel> ostatnieWezly(const vector<Wezel>& wezly, size_t ile) {
    if (wezly.size() <= ile) return wezly;
    return vector<Wezel>(wezly.end() - (long)ile, wezly.end());
}
