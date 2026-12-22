#include "blockchain.h"
#include "konfiguracja.h"
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cstdio>
#include <ctime>

using namespace std;

namespace {
    // Mediana czasow ostatnich (do MEDIANA_CZASU_BLOKOW) blokow przed pozycja `koniec`.
    long long medianaCzasu(const vector<Blok>& l, size_t koniec) {
        vector<long long> czasy;
        for (size_t i = koniec; i > 0 && czasy.size() < (size_t)MEDIANA_CZASU_BLOKOW; i--) czasy.push_back(l[i - 1].czas);
        if (czasy.empty()) return 0;
        sort(czasy.begin(), czasy.end());
        return czasy[czasy.size() / 2];
    }

    // Czy dla bloku `i` obowiazuja zasady 0.27 (patrz konfiguracja.h, "ZASADY OD DATY"): mediana czasow
    // 11 poprzednich blokow >= CZAS_AKTYWACJI_ZASAD_027. Mediana czasow w lancuchu nie maleje, wiec po
    // wlaczeniu zasady nie "wylaczaja sie" (takze po reorganizacji w obrebie kilku blokow).
    bool noweZasady(const vector<Blok>& l, size_t i) {
        return i > 0 && medianaCzasu(l, i) >= CZAS_AKTYWACJI_ZASAD_027;
    }

    // nullptr = blok spelnia zasady 0.27; w przeciwnym razie krotki opis naruszenia.
    const char* naruszenieNowychZasad(const Blok& b) {
        int nagrody = 0;
        for (const Transakcja& t : b.transakcje) {
            if (t.nadawcaKluczPubliczny.empty()) {
                if (t.odbiorcaKluczPubliczny.empty()) continue; // wiadomosc genezy - poza blokiem 0 odrzuca ja inna regula
                nagrody++;
                if (t.tresc != TEKST_NAGRODY_ZA_KOPANIE) return "nagroda z innym tekstem niz dozwolony";
            } else if (t.kwota < MIN_KWOTA_PRZELEWU) {
                return "przelew ponizej minimalnej kwoty";
            }
        }
        if (nagrody != 1) return "blok musi zawierac dokladnie jedna nagrode za kopanie";
        return nullptr;
    }

    // Trudnosc obowiazujaca od bloku `granica` (wielokrotnosc OKNO_TRUDNOSCI),
    // liczona z poprzedniej trudnosci i faktycznego czasu kopania okna przed granica.
    unsigned long long przeliczTrudnosc(const vector<Blok>& l, size_t granica, unsigned long long poprzednia) {
        long long oczekiwany, faktyczny;
        if ((long long)granica >= WYSOKOSC_TRUDNOSCI_Z_MEDIANY) {
            // Od 0.21: roznica median na koncu tego i poprzedniego okna (okna zazebione -
            // suma czasow wszystkich okien = faktyczny uplyw czasu, a mediany nie przesunie
            // pojedynczy blok z falszywym czasem). Patrz WYSOKOSC_TRUDNOSCI_Z_MEDIANY.
            oczekiwany = OKNO_TRUDNOSCI * CZAS_BLOKU_CEL;
            faktyczny = medianaCzasu(l, granica) - medianaCzasu(l, granica - (size_t)OKNO_TRUDNOSCI);
        } else {
            // Do 0.20 (bloki przed WYSOKOSC_TRUDNOSCI_Z_MEDIANY): od pierwszego do ostatniego
            // bloku okna. Pierwsze okno pomija geneze (ma staly, dawny czas).
            const size_t poczatek = (granica > (size_t)OKNO_TRUDNOSCI) ? granica - (size_t)OKNO_TRUDNOSCI : 1;
            const long long odstepy = (long long)(granica - 1 - poczatek);
            if (odstepy <= 0) return poprzednia;
            oczekiwany = odstepy * CZAS_BLOKU_CEL;
            faktyczny = l[granica - 1].czas - l[poczatek].czas;
        }
        // Zmiana najwyzej x4 / :4 na okno - bez tego jeden falszywy czas moglby
        // skrajnie przestawic trudnosc.
        if (faktyczny < oczekiwany / 4) faktyczny = oczekiwany / 4;
        if (faktyczny > oczekiwany * 4) faktyczny = oczekiwany * 4;
        if (faktyczny < 1) faktyczny = 1;
        // poprzednia <= 2^32, oczekiwany < 2^12 - iloczyn miesci sie w 64 bitach.
        unsigned long long nowa = poprzednia * (unsigned long long)oczekiwany / (unsigned long long)faktyczny;
        if (nowa < TRUDNOSC_MIN) nowa = TRUDNOSC_MIN;
        if (nowa > TRUDNOSC_MAX) nowa = TRUDNOSC_MAX;
        return nowa;
    }

    // Gorne ograniczenie salda i pojedynczej kwoty - TYLKO ochrona walidatora
    // przed przepelnieniem long long (max ~9,2e18) przy spreparowanym lancuchu.
    // Nie jest to limit "biznesowy": uczciwa transakcja moze byc dowolnie duza,
    // byle nadawca mial tyle na koncie (to sprawdza kontrola salda ponizej).
    // 4e18 + 4e18 = 8e18 < 9,2e18, wiec zadne dodawanie nie przepelnia sie
    // przed sprawdzeniem.
    const long long LIMIT_SALDA = 4000000000000000000LL;
    const long long MAKS_KWOTA_TRANSAKCJI = LIMIT_SALDA;

    void wypiszTransakcje(const vector<Transakcja>& transakcje) {
        for (const auto& t : transakcje) {
            if (t.nadawcaKluczPubliczny.empty() && t.odbiorcaKluczPubliczny.empty()) {
                cout << "    " << t.tresc << "\n";
            } else if (t.nadawcaKluczPubliczny.empty()) {
                cout << "    [Nagroda za kopanie] -> " << t.odbiorcaKluczPubliczny.substr(0, 16)
                     << "... : " << t.kwota << " " << SYMBOL_COINA << "\n";
            } else {
                cout << "    " << t.nadawcaKluczPubliczny.substr(0, 16) << "... -> "
                     << t.odbiorcaKluczPubliczny.substr(0, 16) << "... : " << t.kwota << " " << SYMBOL_COINA;
                if (!t.tresc.empty()) cout << " (" << t.tresc << ")";
                cout << "\n";
            }
        }
    }
}

string celDlaTrudnosci(unsigned long long trudnosc) {
    if (trudnosc < 1) trudnosc = 1;
    if (trudnosc > TRUDNOSC_MAX) trudnosc = TRUDNOSC_MAX;
    // 2^240 jako 8 slow 32-bitowych (od najstarszego): bit 240 = bit 16 slowa 0.
    unsigned int slowa[8] = { 0x00010000u, 0, 0, 0, 0, 0, 0, 0 };
    // Dzielenie pisemne przez trudnosc (< 2^32): reszta < 2^32, wiec (reszta << 32 | slowo) < 2^64.
    unsigned long long reszta = 0;
    for (int i = 0; i < 8; i++) {
        unsigned long long biezaca = (reszta << 32) | slowa[i];
        slowa[i] = (unsigned int)(biezaca / trudnosc);
        reszta = biezaca % trudnosc;
    }
    char tekst[65];
    for (int i = 0; i < 8; i++) snprintf(tekst + 8 * i, 9, "%08x", slowa[i]);
    return string(tekst, 64);
}

Blockchain::Blockchain() {
    Transakcja geneza; // pusta - blok genezyjski nie ma prawdziwego nadawcy ani odbiorcy
    geneza.tresc = TRESC_GENEZY;
    // Staly czas (nie zegar komputera), zeby KAZDY wezel mial identyczny blok 0
    // - patrz komentarz przy CZAS_GENEZY/HASH_GENEZY w konfiguracja.h.
    Blok blokGenezy(0, { geneza }, "0");
    blokGenezy.czas = CZAS_GENEZY;
    blokGenezy.aktualnyHash = blokGenezy.generujHash();
    lancuch.push_back(blokGenezy);
}

unsigned long long Blockchain::trudnoscBloku(size_t indeks) const {
    if (indeks > lancuch.size()) indeks = lancuch.size();
    unsigned long long trudnosc = TRUDNOSC_STARTOWA;
    for (size_t granica = (size_t)OKNO_TRUDNOSCI; granica <= indeks; granica += (size_t)OKNO_TRUDNOSCI) {
        trudnosc = przeliczTrudnosc(lancuch, granica, trudnosc);
    }
    return trudnosc;
}

unsigned long long Blockchain::praca() const {
    unsigned long long suma = 0;
    unsigned long long trudnosc = TRUDNOSC_STARTOWA;
    for (size_t i = 1; i < lancuch.size(); i++) {
        if (i % (size_t)OKNO_TRUDNOSCI == 0) trudnosc = przeliczTrudnosc(lancuch, i, trudnosc);
        suma += trudnosc;
    }
    return suma;
}

long long Blockchain::minimalnyCzasNastepnego() const {
    return medianaCzasu(lancuch, lancuch.size()) + 1;
}

bool Blockchain::czyCzasBlokuPoprawny(size_t indeks, bool sprawdzajCzasZPrzyszlosci) const {
    if (indeks == 0 || indeks >= lancuch.size()) return true; // geneza ma staly czas; poza lancuchem nic do sprawdzenia
    const long long czas = lancuch[indeks].czas;
    if (czas <= medianaCzasu(lancuch, indeks)) return false;
    if (sprawdzajCzasZPrzyszlosci && czas > (long long)time(nullptr) + MAKS_CZAS_W_PRZYSZLOSCI) return false;
    return true;
}

Blok Blockchain::przygotujNastepnyBlok(const string& kluczKopiacego, const vector<Transakcja>& dodatkoweTransakcje) const {
    vector<Transakcja> wszystkie;
    wszystkie.push_back(Transakcja::nagrodaZaKopanie(kluczKopiacego, nagrodaZaBlok((long long)lancuch.size())));
    for (const auto& t : dodatkoweTransakcje) wszystkie.push_back(t);

    Blok nowy((int)lancuch.size(), wszystkie, lancuch.back().aktualnyHash);
    long long minimalny = minimalnyCzasNastepnego();
    if (nowy.czas < minimalny) nowy.czas = minimalny;
    nowy.nonce = 0;
    nowy.aktualnyHash = nowy.generujHash();
    return nowy;
}

bool Blockchain::dolaczWykopanyBlok(const Blok& blok) {
    if (blok.indeks != (int)lancuch.size()) return false;
    if (blok.poprzedniHash != lancuch.back().aktualnyHash) return false;
    if (blok.aktualnyHash != blok.generujHash()) return false;
    if (!(blok.aktualnyHash < celDlaTrudnosci(trudnoscBloku(lancuch.size())))) return false;
    // Te same zasady formatu co w czyLancuchPoprawny() - nie dopisujemy bloku, ktory
    // siec i tak by odrzucila.
    if (blok.transakcje.size() > MAKS_TRANSAKCJI_W_BLOKU) return false;
    for (const auto& t : blok.transakcje) {
        if (!t.czyPoprawnyFormat()) return false;
    }
    if (blok.czas <= medianaCzasu(lancuch, lancuch.size())) return false;
    // Zasady 0.27 (od CZAS_AKTYWACJI_ZASAD_027): nie dopisujemy bloku, ktory nowe wersje odrzucilyby.
    if (noweZasady(lancuch, lancuch.size()) && naruszenieNowychZasad(blok)) return false;
    lancuch.push_back(blok);
    return true;
}

void Blockchain::dodajBlok(const string& kluczKopiacego, const vector<Transakcja>& dodatkoweTransakcje) {
    Blok nowyBlok = przygotujNastepnyBlok(kluczKopiacego, dodatkoweTransakcje);
    nowyBlok.kopBlok(celDlaTrudnosci(trudnoscBloku(lancuch.size())));
    lancuch.push_back(nowyBlok);
}

void Blockchain::pokazBlockchain() {
    cout << "\n=== AKTUALNY STAN BLOCKCHAINA (" << NAZWA_COINA << " / " << SYMBOL_COINA << ") ===\n";
    for (const auto& blok : lancuch) {
        cout << "Blok #" << blok.indeks << "\n";
        wypiszTransakcje(blok.transakcje);
        cout << "  Poprzedni Hash: " << blok.poprzedniHash << "\n";
        cout << "  Aktualny Hash:   " << blok.aktualnyHash << "\n";
        cout << "---------------------------------\n";
    }
}

size_t Blockchain::pierwszyNiepoprawnyBlok(size_t zaufanyPrefiks, bool sprawdzajCzasZPrzyszlosci,
                                            const atomic<bool>* przerwij) const {
    // Bloki 0..zaufanyPrefiks-1 sa juz sprawdzone (to nasz wlasny, wczesniej przyjety
    // lancuch) - dla nich pomijamy kosztowne sprawdzanie hasha, dowodu pracy, czasu
    // i podpisow, ale salda, numery przelewow i trudnosc i tak liczymy od poczatku
    // (sa potrzebne do sprawdzenia nowych blokow). Bez tego KAZDY odebrany blok
    // oznaczal sprawdzanie podpisow calej historii od zera.
    // Saldo kazdego klucza, przeliczane na biezaco w miare przechodzenia
    // calego lancucha od poczatku - do wykrywania dwoch rzeczy, ktorych same
    // hashe/podpisy NIE wykrywaja:
    //   1) wydania wiecej niz nadawca faktycznie mial w danym momencie,
    //   2) falszywych "nagrod" (transakcje bez nadawcy nie maja podpisu do
    //      zweryfikowania, wiec bez tego ograniczenia ktokolwiek mogloby
    //      dopisac sobie dowolna ilosc monet "znikad").
    unordered_map<string, long long> salda;
    // Numery (id) przelewow juz widzianych w lancuchu - "nadawca:id". Ten sam
    // podpisany przelew drugi raz = proba ponownego sciagniecia pieniedzy.
    unordered_set<string> uzyteId;

    const long long teraz = (long long)time(nullptr);
    unsigned long long trudnosc = TRUDNOSC_STARTOWA;
    string cel = celDlaTrudnosci(trudnosc);

    for (size_t i = 0; i < lancuch.size(); i++) {
        const Blok& obecny = lancuch[i];
        const bool pelne = i >= zaufanyPrefiks;
        // Przerwanie (np. zamykanie programu w trakcie dlugiego sprawdzania w tle).
        if (przerwij && (i & 1023) == 0 && przerwij->load()) return lancuch.size();

        // Numer bloku musi odpowiadac jego pozycji w lancuchu.
        if (obecny.indeks != (int)i) {
            cout << "  [BLAD] Blok na pozycji " << i << " ma numer #" << obecny.indeks
                 << " (numeracja blokow nie zgadza sie z pozycja w lancuchu)!\n";
            return i;
        }

        // Limit liczby przelewow w bloku (patrz MAKS_TRANSAKCJI_W_BLOKU).
        if (obecny.transakcje.size() > MAKS_TRANSAKCJI_W_BLOKU) {
            cout << "  [BLAD] Blok #" << obecny.indeks << " ma za duzo transakcji!\n";
            return i;
        }

        // Hash musi zgadzac sie z trescia - takze dla bloku genezy (nie jest
        // kopany, ale jego hash tez nie moze byc dowolny).
        if (pelne && obecny.aktualnyHash != obecny.generujHash()) {
            cout << "  [BLAD] Blok #" << obecny.indeks
                 << " ma dane niezgodne z jego hashem (ktos je zmienil po fakcie)!\n";
            return i;
        }

        // CHECKPOINT (od 0.27): blok o numerze z konfiguracja.h CHECKPOINTY ma dokladnie ten hash. Sprawdzane takze
        // dla zaufanego prefiksu (porownanie tekstu - tanie), a przy pelnej kontroli PO sprawdzeniu hasha z trescia.
        for (const Checkpoint& cp : CHECKPOINTY) {
            if ((long long)i == cp.wysokosc && obecny.aktualnyHash != cp.hash) {
                cout << "  [BLAD] Blok #" << obecny.indeks << " nie zgadza sie z checkpointem sieci"
                        " (lancuch z inna historia niz ta, ktora siec uznaje za nieodwracalna)!\n";
                return i;
            }
        }

        // ZASADY OD DATY (od 0.27, konfiguracja.h): dokladnie jedna nagroda, staly tekst nagrody, minimalna kwota przelewu.
        if (i > 0 && noweZasady(lancuch, i)) {
            if (const char* naruszenie = naruszenieNowychZasad(obecny)) {
                cout << "  [BLAD] Blok #" << obecny.indeks << ": " << naruszenie
                     << " (zasady obowiazujace od 01.01.2027).\n";
                return i;
            }
        }

        // Blok 0 musi byc dokladnie OFICJALNA geneza sieci. Bez tego dowolny
        // wezel moglby podsunac lancuch z wlasnym blokiem 0 (inna historia).
        if (i == 0 && obecny.aktualnyHash != HASH_GENEZY) {
            cout << "  [BLAD] Blok 0 nie jest oficjalna geneza tej sieci"
                    " (lancuch z innej, niezgodnej sieci)!\n";
            return i;
        }

        if (i > 0) {
            const Blok& poprzedni = lancuch[i - 1];

            if (obecny.poprzedniHash != poprzedni.aktualnyHash) {
                cout << "  [BLAD] Blok #" << obecny.indeks
                     << " nie jest poprawnie polaczony z poprzednim blokiem!\n";
                return i;
            }

            // Dowod pracy: hash musi byc mniejszy niz cel dla trudnosci wymaganej
            // od TEGO bloku (wyliczonej z historii). Bez tego dowolny lancuch dalo
            // by sie "wyprodukowac" bez kopania albo na zanizonej trudnosci.
            if (i % (size_t)OKNO_TRUDNOSCI == 0) {
                unsigned long long nowa = przeliczTrudnosc(lancuch, i, trudnosc);
                if (nowa != trudnosc) { trudnosc = nowa; cel = celDlaTrudnosci(trudnosc); }
            }
            if (pelne && !(obecny.aktualnyHash < cel)) {
                cout << "  [BLAD] Blok #" << obecny.indeks
                     << " nie ma dowodu pracy (hash nie spelnia wymaganej trudnosci)!\n";
                return i;
            }

            // Czas bloku: nie wczesniej niz mediana ostatnich blokow i nie dalej
            // w przyszlosc niz MAKS_CZAS_W_PRZYSZLOSCI od naszego zegara.
            if (pelne && obecny.czas <= medianaCzasu(lancuch, i)) {
                cout << "  [BLAD] Blok #" << obecny.indeks
                     << " ma czas wczesniejszy niz dozwolony (cofniety zegar?)!\n";
                return i;
            }
            if (pelne && sprawdzajCzasZPrzyszlosci && obecny.czas > teraz + MAKS_CZAS_W_PRZYSZLOSCI) {
                cout << "  [BLAD] Blok #" << obecny.indeks
                     << " ma czas z przyszlosci (zle ustawiony zegar u kopiacego?)!\n";
                return i;
            }
        }

        int liczbaNagrodWTymBloku = 0;

        for (const auto& t : obecny.transakcje) {
            // Format pol (klucze i podpisy hex malymi literami, tresc bez znakow
            // sterujacych i '|', nagroda bez podpisu) - blok genezy ma wlasne zasady.
            if (i > 0 && !t.czyPoprawnyFormat()) {
                cout << "  [BLAD] Blok #" << obecny.indeks
                     << " zawiera transakcje o niedozwolonym formacie (klucz, podpis albo tresc)!\n";
                return i;
            }
            if (pelne && !t.czyPodpisPoprawny()) {
                cout << "  [BLAD] Blok #" << obecny.indeks
                     << " ma transakcje z NIEPRAWIDLOWYM podpisem (ktos podszywa sie pod nadawce)!\n";
                return i;
            }

            if (t.nadawcaKluczPubliczny.empty()) {
                // Nagroda i geneza nie maja numeru przelewu.
                if (!t.id.empty()) {
                    cout << "  [BLAD] Blok #" << obecny.indeks
                         << " zawiera nagrode/wiadomosc z numerem przelewu (niedozwolone)!\n";
                    return i;
                }
                if (t.odbiorcaKluczPubliczny.empty()) {
                    // Wiadomosc genezy (brak nadawcy i odbiorcy) - legalna WYLACZNIE
                    // w bloku 0 i bez zadnej wartosci; gdzie indziej to spam/podszywka.
                    if (i != 0 || t.kwota != 0) {
                        cout << "  [BLAD] Blok #" << obecny.indeks
                             << " zawiera transakcje bez nadawcy i odbiorcy poza blokiem genezy!\n";
                        return i;
                    }
                    continue;
                }

                // Transakcja bez nadawcy = nagroda za kopanie - nie ma podpisu
                // (nikt jej nie "wysyla"), wiec to JEDYNE miejsce gdzie mozemy
                // przypilnowac, zeby ktos nie "wydrukowal" sobie wiecej niz
                // faktyczna nagroda za jeden blok.
                liczbaNagrodWTymBloku++;
                if (liczbaNagrodWTymBloku > 1 || t.kwota != nagrodaZaBlok((long long)i)) {
                    cout << "  [BLAD] Blok #" << obecny.indeks
                         << " zawiera niepoprawna nagrode za kopanie (falszywe 'drukowanie' monet znikad)!\n";
                    return i;
                }
                salda[t.odbiorcaKluczPubliczny] += t.kwota;
            } else {
                // Kazdy przelew musi miec unikalny numer i nie moze sie powtorzyc
                // (patrz Transakcja::id) - bez tego cudzy podpisany przelew dalo sie
                // wkleic do kolejnych blokow i wielokrotnie sciagac pieniadze nadawcy.
                if (!Transakcja::czyPoprawneId(t.id)) {
                    cout << "  [BLAD] Blok #" << obecny.indeks
                         << " zawiera przelew bez poprawnego numeru (id)!\n";
                    return i;
                }
                if (!uzyteId.insert(t.nadawcaKluczPubliczny + ":" + t.id).second) {
                    cout << "  [BLAD] Blok #" << obecny.indeks
                         << " zawiera POWTORZONY przelew (ten sam przelew juz jest w lancuchu)!\n";
                    return i;
                }
                // Kwota musi byc dodatnia i rozsadna. Ujemna kwota (podpisana przez
                // nadawce) DODAWALABY mu monety, a odbiorcy odejmowala; gigantyczna
                // mogla by przepelnic long long.
                if (t.kwota <= 0 || t.kwota > MAKS_KWOTA_TRANSAKCJI) {
                    cout << "  [BLAD] Blok #" << obecny.indeks
                         << " zawiera transakcje z niepoprawna kwota (ujemna, zero lub zbyt duza)!\n";
                    return i;
                }
                salda[t.nadawcaKluczPubliczny] -= t.kwota;
                if (salda[t.nadawcaKluczPubliczny] < 0) {
                    cout << "  [BLAD] Blok #" << obecny.indeks
                         << " zawiera transakcje wydajaca wiecej niz nadawca faktycznie mial"
                            " (falszywe saldo / podwojne wydanie)!\n";
                    return i;
                }
                if (!t.odbiorcaKluczPubliczny.empty()) {
                    salda[t.odbiorcaKluczPubliczny] += t.kwota;
                    if (salda[t.odbiorcaKluczPubliczny] > LIMIT_SALDA) {
                        cout << "  [BLAD] Blok #" << obecny.indeks
                             << " prowadzi do nierealnie wysokiego salda (przepelnienie)!\n";
                        return i;
                    }
                }
            }
        }
    }
    return lancuch.size();
}

bool Blockchain::czyLancuchPoprawny(size_t zaufanyPrefiks) {
    return pierwszyNiepoprawnyBlok(zaufanyPrefiks, true, nullptr) == lancuch.size();
}

long long Blockchain::obliczSaldo(const string& kluczPubliczny) const {
    long long saldo = 0;
    for (const auto& blok : lancuch) {
        for (const auto& t : blok.transakcje) {
            if (t.odbiorcaKluczPubliczny == kluczPubliczny) saldo += t.kwota;
            if (t.nadawcaKluczPubliczny == kluczPubliczny) saldo -= t.kwota;
        }
    }
    return saldo;
}

void Blockchain::zepsujBlokDoTestu(int indeksBloku, int indeksTransakcji, long long nowaKwota) {
    if (indeksBloku < 0 || indeksBloku >= (int)lancuch.size()) return;
    Blok& b = lancuch[indeksBloku];
    if (indeksTransakcji < 0 || indeksTransakcji >= (int)b.transakcje.size()) return;
    b.transakcje[indeksTransakcji].kwota = nowaKwota;
}

void Blockchain::przekopBlokDoTestu(int indeks) {
    if (indeks < 0 || indeks >= (int)lancuch.size()) return;
    Blok& b = lancuch[indeks];
    b.nonce = 0;
    b.aktualnyHash = b.generujHash();
    b.kopBlok(celDlaTrudnosci(trudnoscBloku((size_t)indeks)));
}

void Blockchain::naprawIPrzekopDoTestu(int indeks) {
    if (indeks <= 0 || indeks >= (int)lancuch.size()) return;
    lancuch[indeks].poprzedniHash = lancuch[indeks - 1].aktualnyHash;
    przekopBlokDoTestu(indeks);
}

int Blockchain::iloscBlokow() const { return (int)lancuch.size(); }

void Blockchain::pokazBlok(int indeks) const {
    if (indeks < 0 || indeks >= (int)lancuch.size()) return;
    const Blok& b = lancuch[indeks];
    cout << "  Blok #" << b.indeks << "\n";
    wypiszTransakcje(b.transakcje);
    cout << "    Poprzedni Hash: " << b.poprzedniHash << "\n";
    cout << "    Aktualny Hash:   " << b.aktualnyHash << "\n";
}

const vector<Blok>& Blockchain::pobierzLancuch() const { return lancuch; }

void Blockchain::wczytajZBlokow(const vector<Blok>& bloki) { lancuch = bloki; }

void Blockchain::przytnijDo(int dlugosc) {
    if (dlugosc < 0) dlugosc = 0;
    if ((size_t)dlugosc < lancuch.size()) lancuch.erase(lancuch.begin() + dlugosc, lancuch.end());
}

void Blockchain::dolaczBloki(const vector<Blok>& bloki) {
    lancuch.insert(lancuch.end(), bloki.begin(), bloki.end());
}
