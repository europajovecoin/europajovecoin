#include "portfel.h"
#include "hex_utils.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <cctype>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif

using namespace std;

namespace {
    // Znacznik formatu zaszyfrowanego portfela (druga linia pliku). Numer wersji pozwala
    // kiedys zmienic parametry/szyfr bez psucia starszych plikow.
    const char* ZNACZNIK_SZYFRU_V1 = "EJC-SZYFR-1";

    // Parametry Argon2id dla NOWO zapisywanych portfeli: 3 przebiegi, 64 MiB pamieci
    // (ok. 0,3-1 s na zwyklym komputerze - wystarczy, zeby zgadywanie hasel bylo
    // bardzo kosztowne, a nadal miesci sie w pamieci 32-bitowego Win7).
    const unsigned long long OPS_ARGON = 3;
    const size_t MEM_ARGON = 64u * 1024 * 1024;
    // Granice parametrow przy ODCZYCIE - plik moglby inaczej zazadac np. 100 GB pamieci.
    const unsigned long long MAKS_OPS_ARGON = 10;
    const size_t MAKS_MEM_ARGON = 1024u * 1024 * 1024;

    const size_t DL_SOLI = crypto_pwhash_SALTBYTES;                          // 16
    const size_t DL_NONCE = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;    // 24
    const size_t DL_SZYFRU = crypto_sign_SEEDBYTES + crypto_aead_xchacha20poly1305_ietf_ABYTES; // 32 + 16

    bool czyHexMaleDl(const string& s, size_t dlugoscBajtow) {
        if (s.size() != dlugoscBajtow * 2) return false;
        for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        return true;
    }

    // Hex -> bajty (dokladnie `dlugosc` bajtow; wczesniej sprawdzone czyHexMaleDl).
    bool zHexa(const string& hex, unsigned char* wyjscie, size_t dlugosc) {
        size_t zapisano = 0;
        return sodium_hex2bin(wyjscie, dlugosc, hex.c_str(), hex.size(), nullptr, &zapisano, nullptr) == 0
            && zapisano == dlugosc;
    }

    // Pierwsze dwie linie pliku (bez \r z Windows).
    bool wczytajDwieLinie(const string& nazwaPliku, string& l1, string& l2) {
        ifstream plik(nazwaPliku);
        if (!plik.is_open()) return false;
        if (!getline(plik, l1) || !getline(plik, l2)) return false;
        if (!l1.empty() && l1.back() == '\r') l1.pop_back();
        if (!l2.empty() && l2.back() == '\r') l2.pop_back();
        return true;
    }

    // Rozbiory drugiej linii zaszyfrowanego portfela.
    struct DaneSzyfru {
        unsigned long long ops = 0;
        size_t mem = 0;
        unsigned char sol[crypto_pwhash_SALTBYTES];
        unsigned char nonce[crypto_aead_xchacha20poly1305_ietf_NPUBBYTES];
        unsigned char szyfr[crypto_sign_SEEDBYTES + crypto_aead_xchacha20poly1305_ietf_ABYTES];
    };

    // "EJC-SZYFR-1 <ops> <mem> <sol hex> <nonce hex> <szyfr hex>" - kazde pole sprawdzone
    // (liczby w granicach, dlugosci hex dokladne).
    bool rozbierzLinieSzyfru(const string& linia, DaneSzyfru& d) {
        istringstream ss(linia);
        string znacznik, ops, mem, sol, nonce, szyfr, nadmiar;
        if (!(ss >> znacznik >> ops >> mem >> sol >> nonce >> szyfr) || (ss >> nadmiar)) return false;
        if (znacznik != ZNACZNIK_SZYFRU_V1) return false;
        if (ops.empty() || ops.size() > 3 || mem.empty() || mem.size() > 11) return false;
        for (char c : ops + mem) if (c < '0' || c > '9') return false;
        d.ops = stoull(ops);
        d.mem = (size_t)stoull(mem);
        if (d.ops < crypto_pwhash_OPSLIMIT_MIN || d.ops > MAKS_OPS_ARGON) return false;
        if (d.mem < crypto_pwhash_MEMLIMIT_MIN || d.mem > MAKS_MEM_ARGON) return false;
        return czyHexMaleDl(sol, DL_SOLI) && czyHexMaleDl(nonce, DL_NONCE) && czyHexMaleDl(szyfr, DL_SZYFRU)
            && zHexa(sol, d.sol, DL_SOLI) && zHexa(nonce, d.nonce, DL_NONCE) && zHexa(szyfr, d.szyfr, DL_SZYFRU);
    }

    // Zapis ATOMOWY: tresc do pliku tymczasowego (na Linuxie od razu z prawami 600),
    // utrwalenie na dysku, dopiero potem podmiana. Awaria w trakcie zostawia stary plik.
    bool zapiszAtomowo(const string& nazwaPliku, const string& tresc) {
        const string tymczasowy = nazwaPliku + ".tmp";
        {
            ofstream plik(tymczasowy, ios::trunc);
            if (!plik.is_open()) return false;
            zabezpieczPlikPortfela(tymczasowy); // zanim trafi tam klucz
            plik << tresc;
            plik.flush();
            if (!plik.good()) {
                plik.close();
                remove(tymczasowy.c_str());
                return false;
            }
        }
        // Odczyt zwrotny: to, co lezy na dysku, musi byc dokladnie tym, co mielismy zapisac.
        // Dopiero wtedy podmieniamy (inaczej stary, dzialajacy plik zostaje).
        {
            ifstream sprawdz(tymczasowy, ios::binary);
            stringstream bufor;
            bufor << sprawdz.rdbuf();
            string zDysku = bufor.str();
            // Na Windows tryb tekstowy zapisu zamienia \n na \r\n - porownujemy po usunieciu \r.
            zDysku.erase(remove(zDysku.begin(), zDysku.end(), '\r'), zDysku.end());
            string oczekiwane = tresc;
            oczekiwane.erase(remove(oczekiwane.begin(), oczekiwane.end(), '\r'), oczekiwane.end());
            if (zDysku != oczekiwane) {
                remove(tymczasowy.c_str());
                return false;
            }
        }
#ifdef _WIN32
        // Utrwalenie ZAWARTOSCI na dysku przed podmiana (od 0.27): samo flush() strumienia oddaje dane
        // tylko systemowi, a odczyt zwrotny czyta z jego pamieci podrecznej - utrata pradu zaraz po
        // podmianie mogla zostawic pusty plik portfela (wtedy tylko 12 slow ratuje portfel).
        {
            HANDLE uchwyt = CreateFileA(tymczasowy.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (uchwyt != INVALID_HANDLE_VALUE) {
                const BOOL zrzucono = FlushFileBuffers(uchwyt);
                CloseHandle(uchwyt);
                if (!zrzucono) { remove(tymczasowy.c_str()); return false; }
            }
        }
        const bool ok = MoveFileExA(tymczasowy.c_str(), nazwaPliku.c_str(),
                                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
        int fd = open(tymczasowy.c_str(), O_RDONLY);
        if (fd >= 0) { fsync(fd); close(fd); }
        const bool ok = rename(tymczasowy.c_str(), nazwaPliku.c_str()) == 0;
#endif
        if (!ok) remove(tymczasowy.c_str());
        return ok;
    }
}

Portfel::Portfel() {
    crypto_sign_keypair(kluczPubliczny, kluczPrywatny);
}

Portfel::~Portfel() {
    sodium_memzero(kluczPrywatny, sizeof(kluczPrywatny));
}

Portfel::Portfel(const Portfel& inny) {
    memcpy(kluczPubliczny, inny.kluczPubliczny, sizeof(kluczPubliczny));
    memcpy(kluczPrywatny, inny.kluczPrywatny, sizeof(kluczPrywatny));
    tylkoKluczPubliczny = inny.tylkoKluczPubliczny;
}

Portfel& Portfel::operator=(const Portfel& inny) {
    if (this != &inny) {
        memcpy(kluczPubliczny, inny.kluczPubliczny, sizeof(kluczPubliczny));
        memcpy(kluczPrywatny, inny.kluczPrywatny, sizeof(kluczPrywatny));
        tylkoKluczPubliczny = inny.tylkoKluczPubliczny;
    }
    return *this;
}

void Portfel::ustawZSeeda(const unsigned char seed[crypto_sign_SEEDBYTES]) {
    crypto_sign_seed_keypair(kluczPubliczny, kluczPrywatny, seed);
    tylkoKluczPubliczny = false;
}

void Portfel::wyczyscKluczPrywatny() {
    sodium_memzero(kluczPrywatny, sizeof(kluczPrywatny));
    tylkoKluczPubliczny = true;
}

string Portfel::kluczPublicznyHex() const {
    return bajtyNaHex(kluczPubliczny, crypto_sign_PUBLICKEYBYTES);
}

string Portfel::podpisz(const string& wiadomosc) const {
    // Portfel bez klucza prywatnego w pamieci (zaszyfrowany, jeszcze nieodszyfrowany) nie moze podpisywac -
    // inaczej podpis robiony z wyzerowanego klucza dawalby bezuzyteczna, ale "poprawnie wygladajaca" transakcje.
    if (tylkoKluczPubliczny) return "";
    unsigned char podpis[crypto_sign_BYTES];
    unsigned long long dlugoscPodpisu;
    crypto_sign_detached(
        podpis, &dlugoscPodpisu,
        (const unsigned char*)wiadomosc.c_str(), wiadomosc.size(),
        kluczPrywatny);
    return bajtyNaHex(podpis, crypto_sign_BYTES);
}

bool Portfel::zweryfikuj(const string& wiadomosc, const string& podpisHex, const string& kluczPublicznyHex) {
    if (podpisHex.size() != crypto_sign_BYTES * 2) return false;
    if (kluczPublicznyHex.size() != crypto_sign_PUBLICKEYBYTES * 2) return false;

    unsigned char podpis[crypto_sign_BYTES];
    unsigned char kluczPub[crypto_sign_PUBLICKEYBYTES];

    // podpisHex/kluczPublicznyHex moga pochodzic z sieci (lancuch odebrany od
    // innego wezla) - dlugosc juz sprawdzona wyzej, ale tresc wciaz moze byc
    // dowolnym smieciem (nie-hex znaki). hexNaBajty() uzywa stoi(), ktore przy
    // takich danych rzuca wyjatek - bez tego try/catch caly program by sie
    // wywalal na kazdej probie zweryfikowania spreparowanej/uszkodzonej
    // transakcji, zamiast po prostu ja odrzucic.
    try {
        hexNaBajty(podpisHex, podpis, crypto_sign_BYTES);
        hexNaBajty(kluczPublicznyHex, kluczPub, crypto_sign_PUBLICKEYBYTES);
    } catch (...) {
        return false;
    }

    return crypto_sign_verify_detached(
        podpis,
        (const unsigned char*)wiadomosc.c_str(), wiadomosc.size(),
        kluczPub) == 0;
}

bool Portfel::zapiszDoPliku(const string& nazwaPliku) const {
    if (tylkoKluczPubliczny) return false; // nie zapiszemy "portfela" bez klucza prywatnego
    string tresc = kluczPublicznyHex() + "\n" + bajtyNaHex(kluczPrywatny, crypto_sign_SECRETKEYBYTES) + "\n";
    const bool ok = zapiszAtomowo(nazwaPliku, tresc);
    sodium_memzero(&tresc[0], tresc.size());
    return ok;
}

bool Portfel::zapiszZaszyfrowany(const string& nazwaPliku, const string& haslo) const {
    if (tylkoKluczPubliczny || haslo.size() < MIN_DLUGOSC_HASLA) return false;

    unsigned char sol[DL_SOLI], nonce[DL_NONCE], klucz[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
    unsigned char ziarno[crypto_sign_SEEDBYTES], szyfr[DL_SZYFRU];
    randombytes_buf(sol, sizeof(sol));
    randombytes_buf(nonce, sizeof(nonce));

    if (crypto_pwhash(klucz, sizeof(klucz), haslo.data(), haslo.size(), sol,
                      OPS_ARGON, MEM_ARGON, crypto_pwhash_ALG_ARGON2ID13) != 0) {
        return false; // brak pamieci
    }
    crypto_sign_ed25519_sk_to_seed(ziarno, kluczPrywatny);
    unsigned long long dlSzyfru = 0;
    crypto_aead_xchacha20poly1305_ietf_encrypt(szyfr, &dlSzyfru, ziarno, sizeof(ziarno),
                                               kluczPubliczny, sizeof(kluczPubliczny), // dane dodatkowe
                                               nullptr, nonce, klucz);
    // Proba odszyfrowania od razu, w pamieci: zanim cokolwiek trafi na dysk, wiemy, ze ten szyfrogram
    // da sie otworzyc tym haslem i daje to samo ziarno.
    unsigned char proba[crypto_sign_SEEDBYTES];
    unsigned long long dlProby = 0;
    const bool dziala = dlSzyfru == DL_SZYFRU
        && crypto_aead_xchacha20poly1305_ietf_decrypt(proba, &dlProby, nullptr, szyfr, (unsigned long long)dlSzyfru,
                                                      kluczPubliczny, sizeof(kluczPubliczny), nonce, klucz) == 0
        && dlProby == sizeof(proba) && sodium_memcmp(proba, ziarno, sizeof(proba)) == 0;
    sodium_memzero(proba, sizeof(proba));
    sodium_memzero(ziarno, sizeof(ziarno));
    sodium_memzero(klucz, sizeof(klucz));
    if (!dziala) return false;

    const string tresc = kluczPublicznyHex() + "\n" + ZNACZNIK_SZYFRU_V1 + " " + to_string(OPS_ARGON) + " "
                       + to_string(MEM_ARGON) + " " + bajtyNaHex(sol, sizeof(sol)) + " "
                       + bajtyNaHex(nonce, sizeof(nonce)) + " " + bajtyNaHex(szyfr, sizeof(szyfr)) + "\n";
    return zapiszAtomowo(nazwaPliku, tresc);
}

bool Portfel::wczytajZPliku(const string& nazwaPliku) {
    string pubHex, privHex;
    if (!wczytajDwieLinie(nazwaPliku, pubHex, privHex)) {
        if (!privHex.empty()) sodium_memzero(&privHex[0], privHex.size());
        return false;
    }
    if (pubHex.size() != crypto_sign_PUBLICKEYBYTES * 2) {
        if (!privHex.empty()) sodium_memzero(&privHex[0], privHex.size()); // moze to jawny klucz - nie zostawiamy w pamieci
        return false;
    }

    // Portfel zaszyfrowany: wczytujemy sam klucz publiczny (saldo, kopanie). Klucz
    // prywatny dopiero po podaniu hasla (odszyfrujZPliku).
    if (privHex.compare(0, strlen(ZNACZNIK_SZYFRU_V1), ZNACZNIK_SZYFRU_V1) == 0) {
        DaneSzyfru d;
        unsigned char pub[crypto_sign_PUBLICKEYBYTES];
        if (!czyHexMaleDl(pubHex, sizeof(pub)) || !rozbierzLinieSzyfru(privHex, d) || !zHexa(pubHex, pub, sizeof(pub))) {
            return false;
        }
        memcpy(kluczPubliczny, pub, sizeof(pub));
        wyczyscKluczPrywatny();
        return true;
    }

    if (privHex.size() != crypto_sign_SECRETKEYBYTES * 2) {
        if (!privHex.empty()) sodium_memzero(&privHex[0], privHex.size());
        return false;
    }

    // Dekodujemy do BUFOROW TYMCZASOWYCH i dopiero po sprawdzeniu zgodnosci kopiujemy do
    // portfela - przy bledzie portfel zostaje nietkniety (tak obiecuje portfel.h).
    unsigned char pub[crypto_sign_PUBLICKEYBYTES];
    unsigned char priv[crypto_sign_SECRETKEYBYTES];
    try {
        hexNaBajty(pubHex, pub, crypto_sign_PUBLICKEYBYTES);
        hexNaBajty(privHex, priv, crypto_sign_SECRETKEYBYTES);
    } catch (...) {
        sodium_memzero(priv, sizeof(priv));
        sodium_memzero(&privHex[0], privHex.size());
        return false;
    }
    sodium_memzero(&privHex[0], privHex.size());

    // Spojnosc pary kluczy: klucz prywatny (64 B) to ziarno (32 B) + kopia klucza
    // publicznego, wiec samo porownanie pub z koncowka priv nie wykryje przeklamania
    // w ziarnie. Dlatego ODTWARZAMY pare z ziarna i porownujemy CALOSC. Plik z przeklamanym
    // bitem inaczej wczytalby sie "poprawnie", ale podpisy transakcji nie zgadzalyby sie
    // z adresem (saldo, ktorym nie da sie rozporzadzac).
    unsigned char ziarno[crypto_sign_SEEDBYTES];
    unsigned char pubOdtworzony[crypto_sign_PUBLICKEYBYTES];
    unsigned char privOdtworzony[crypto_sign_SECRETKEYBYTES];
    crypto_sign_ed25519_sk_to_seed(ziarno, priv);
    crypto_sign_seed_keypair(pubOdtworzony, privOdtworzony, ziarno);
    const bool zgodne = sodium_memcmp(pub, pubOdtworzony, sizeof(pub)) == 0
                     && sodium_memcmp(priv, privOdtworzony, sizeof(priv)) == 0;
    sodium_memzero(ziarno, sizeof(ziarno));
    sodium_memzero(privOdtworzony, sizeof(privOdtworzony));

    if (!zgodne) {
        sodium_memzero(priv, sizeof(priv));
        return false;
    }

    memcpy(kluczPubliczny, pub, sizeof(pub));
    memcpy(kluczPrywatny, priv, sizeof(priv));
    tylkoKluczPubliczny = false;
    sodium_memzero(priv, sizeof(priv));
    return true;
}

WynikOdszyfrowania Portfel::odszyfrujZPliku(const string& nazwaPliku, const string& haslo) {
    string pubHex, linia;
    DaneSzyfru d;
    unsigned char pub[crypto_sign_PUBLICKEYBYTES];
    if (!wczytajDwieLinie(nazwaPliku, pubHex, linia) || !czyHexMaleDl(pubHex, sizeof(pub))
        || !zHexa(pubHex, pub, sizeof(pub)) || !rozbierzLinieSzyfru(linia, d)) {
        return WynikOdszyfrowania::Uszkodzony;
    }

    unsigned char klucz[crypto_aead_xchacha20poly1305_ietf_KEYBYTES];
    if (crypto_pwhash(klucz, sizeof(klucz), haslo.data(), haslo.size(), d.sol,
                      d.ops, d.mem, crypto_pwhash_ALG_ARGON2ID13) != 0) {
        return WynikOdszyfrowania::Uszkodzony; // np. brak pamieci na parametry z pliku
    }
    unsigned char ziarno[crypto_sign_SEEDBYTES];
    unsigned long long dlZiarna = 0;
    // Zle haslo i zmieniony szyfr daja TEN SAM wynik (szyfr nie zdradza, czemu sie nie otworzyl).
    const bool otwarty = crypto_aead_xchacha20poly1305_ietf_decrypt(ziarno, &dlZiarna, nullptr,
                             d.szyfr, sizeof(d.szyfr), pub, sizeof(pub), d.nonce, klucz) == 0
                         && dlZiarna == sizeof(ziarno);
    sodium_memzero(klucz, sizeof(klucz));
    if (!otwarty) {
        sodium_memzero(ziarno, sizeof(ziarno));
        return WynikOdszyfrowania::ZleHaslo;
    }

    unsigned char pubOdtworzony[crypto_sign_PUBLICKEYBYTES];
    unsigned char privOdtworzony[crypto_sign_SECRETKEYBYTES];
    crypto_sign_seed_keypair(pubOdtworzony, privOdtworzony, ziarno);
    sodium_memzero(ziarno, sizeof(ziarno));
    if (sodium_memcmp(pubOdtworzony, pub, sizeof(pub)) != 0) {
        sodium_memzero(privOdtworzony, sizeof(privOdtworzony));
        return WynikOdszyfrowania::Uszkodzony;
    }
    memcpy(kluczPubliczny, pub, sizeof(pub));
    memcpy(kluczPrywatny, privOdtworzony, sizeof(privOdtworzony));
    sodium_memzero(privOdtworzony, sizeof(privOdtworzony));
    tylkoKluczPubliczny = false;
    return WynikOdszyfrowania::Ok;
}

StanPlikuPortfela sprawdzPlikPortfela(const string& nazwaPliku) {
    {
        ifstream istnieje(nazwaPliku);
        if (!istnieje.is_open()) {
            // Plik jest, ale go nie otwarto (np. zablokowany) - NIE "brak": inaczej start
            // wygenerowalby po cichu losowy portfel (nagrody za kopanie na klucz bez frazy).
            struct stat st;
            return stat(nazwaPliku.c_str(), &st) == 0 ? StanPlikuPortfela::BrakDostepu : StanPlikuPortfela::Brak;
        }
    }
    Portfel p;
    if (!p.wczytajZPliku(nazwaPliku)) return StanPlikuPortfela::Uszkodzony;
    return p.tylkoKluczPubliczny ? StanPlikuPortfela::Zaszyfrowany : StanPlikuPortfela::Jawny;
}

bool czyPoprawnyKluczPubliczny(const string& kluczHex) {
    if (kluczHex.size() != crypto_sign_PUBLICKEYBYTES * 2) return false;
    for (char c : kluczHex) {
        if (!isxdigit((unsigned char)c)) return false;
    }
    return true;
}

void zabezpieczPlikPortfela(const string& nazwaPliku) {
#ifndef _WIN32
    // Linux/Mac: plik z kluczem prywatnym tylko dla wlasciciela (domyslnie 644 = kazde
    // konto na tym komputerze moglo go przeczytac).
    chmod(nazwaPliku.c_str(), S_IRUSR | S_IWUSR);
#else
    // Windows (od 0.27): lista dostepu tylko dla biezacego uzytkownika i systemu (SYSTEM - antywirus,
    // kopie zapasowe), bez dziedziczenia z folderu. Domyslnie plik w C:\EuroJackCoin dziedziczy
    // "Uzytkownicy: pelna kontrola", czyli kazde konto na tym komputerze moglo skopiowac portfel
    // (jawny klucz albo szyfrogram do zgadywania hasla offline). Zawodzi po cichu - brak uprawnien
    // do zmiany listy nie moze zablokowac zapisu portfela.
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return;
    DWORD dlugosc = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &dlugosc);
    vector<unsigned char> bufor(dlugosc ? dlugosc : 1);
    PSID sidUzytkownika = nullptr;
    if (dlugosc && GetTokenInformation(token, TokenUser, bufor.data(), dlugosc, &dlugosc)) {
        sidUzytkownika = ((TOKEN_USER*)bufor.data())->User.Sid;
    }
    CloseHandle(token);
    if (!sidUzytkownika) return;

    SID_IDENTIFIER_AUTHORITY autorytetNt = SECURITY_NT_AUTHORITY;
    PSID sidSystem = nullptr;
    if (!AllocateAndInitializeSid(&autorytetNt, 1, SECURITY_LOCAL_SYSTEM_RID, 0, 0, 0, 0, 0, 0, 0, &sidSystem)) return;

    EXPLICIT_ACCESSA wpisy[2];
    ZeroMemory(wpisy, sizeof(wpisy));
    wpisy[0].grfAccessPermissions = GENERIC_ALL;
    wpisy[0].grfAccessMode = SET_ACCESS;
    wpisy[0].grfInheritance = NO_INHERITANCE;
    wpisy[0].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    wpisy[0].Trustee.TrusteeType = TRUSTEE_IS_USER;
    wpisy[0].Trustee.ptstrName = (LPSTR)sidUzytkownika;
    wpisy[1].grfAccessPermissions = GENERIC_ALL;
    wpisy[1].grfAccessMode = SET_ACCESS;
    wpisy[1].grfInheritance = NO_INHERITANCE;
    wpisy[1].Trustee.TrusteeForm = TRUSTEE_IS_SID;
    wpisy[1].Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    wpisy[1].Trustee.ptstrName = (LPSTR)sidSystem;

    PACL lista = nullptr;
    if (SetEntriesInAclA(2, wpisy, nullptr, &lista) == ERROR_SUCCESS && lista) {
        SetNamedSecurityInfoA((LPSTR)nazwaPliku.c_str(), SE_FILE_OBJECT,
                              DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, lista, nullptr);
        LocalFree(lista);
    }
    FreeSid(sidSystem);
#endif
}

bool czyAdresNaKrzywej(const string& kluczHex) {
    if (!czyHexMaleDl(kluczHex, crypto_sign_PUBLICKEYBYTES)) return false;
    unsigned char bajty[crypto_sign_PUBLICKEYBYTES];
    if (!zHexa(kluczHex, bajty, sizeof(bajty))) return false;
    // Prawdziwy klucz publiczny Ed25519 lezy na krzywej, w jej glownej podgrupie. Losowy ciag 64 znakow hex jest
    // takim punktem tylko w ok. 5% przypadkow (zmierzone), wiec literowka w adresie jest wykrywana w ok. 95%
    // - to nie zastepuje sumy kontrolnej (ta wymagalaby zmiany formatu adresu), ale nie kosztuje nic.
    return crypto_core_ed25519_is_valid_point(bajty) == 1;
}
