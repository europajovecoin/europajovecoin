#pragma once
#include <vector>
#include <string>
#include <atomic>
#include "blok.h"

// Cel kopania dla trudnosci D: 2^240 / D zapisane jako 64 znaki hex (male litery).
// Blok jest poprawny, gdy jego hash (tez 64 znaki hex) jest od celu MNIEJSZY.
// D = 1 odpowiada dawnym "4 zerom na poczatku hasha".
std::string celDlaTrudnosci(unsigned long long trudnosc);

class Blockchain {
private:
    std::vector<Blok> lancuch;

public:
    Blockchain();

    // Kopie nowy blok: automatycznie dolacza nagrode za kopanie (nagrodaZaBlok)
    // dla kluczKopiacego, plus opcjonalne dodatkowe transakcje (np. Twoj przelew).
    // Kopie do skutku, bez przerywania - program okienkowy uzywa wykopBlok()
    // z synchronizacja.h (przerywane, odporne na nowe bloki z sieci).
    void dodajBlok(const std::string& kluczKopiacego, const std::vector<Transakcja>& dodatkoweTransakcje = {});

    // Trudnosc WYMAGANA od bloku o numerze `indeks` (1..iloscBlokow(); dla
    // indeks == iloscBlokow() - trudnosc nastepnego, jeszcze niewykopanego bloku).
    // Liczona z czasow blokow wczesniejszych - patrz OKNO_TRUDNOSCI w konfiguracja.h.
    unsigned long long trudnoscBloku(size_t indeks) const;

    // "Praca" lancucha = suma trudnosci wszystkich blokow (bez genezy). Przy wyborze
    // miedzy dwoma poprawnymi lancuchami wygrywa ten z WIEKSZA praca (jak w Bitcoinie),
    // a nie po prostu dluzszy - dlugiego lancucha z latwych blokow nie da sie
    // "nabic" taniej niz zrobila to cala siec.
    unsigned long long praca() const;

    // Najwczesniejszy dozwolony czas nastepnego bloku (mediana ostatnich + 1 s).
    long long minimalnyCzasNastepnego() const;

    // Czy czas bloku `indeks` jest dozwolony (od 0.27): wiekszy niz mediana czasow poprzednich blokow i,
    // gdy `sprawdzajCzasZPrzyszlosci`, nie dalej niz MAKS_CZAS_W_PRZYSZLOSCI od naszego zegara.
    // Ta sama regula co w pelnej kontroli lancucha - do TANIEJ kontroli pobieranych porcji.
    bool czyCzasBlokuPoprawny(size_t indeks, bool sprawdzajCzasZPrzyszlosci) const;

    // Sklada (jeszcze niewykopany) nastepny blok: nagroda + dodatkowe transakcje,
    // czas z zegara (nie wczesniejszy niz minimalnyCzasNastepnego()).
    Blok przygotujNastepnyBlok(const std::string& kluczKopiacego,
                               const std::vector<Transakcja>& dodatkoweTransakcje = {}) const;

    // Dopina WYKOPANY blok na koniec, jesli pasuje do obecnego szczytu (numer,
    // poprzedni hash, hash zgodny z trescia, dowod pracy). Zwraca false, gdy nie pasuje
    // (np. w miedzyczasie lancuch urosl o blok z sieci).
    bool dolaczWykopanyBlok(const Blok& blok);

    void pokazBlockchain();

    // Sprawdza czy caly lancuch jest spojny: czy kazdy blok wskazuje na
    // wlasciwego poprzednika, czy jego dane nie zostaly zmienione po fakcie
    // (przeliczony na nowo hash musi zgadzac sie z zapisanym), czy spelnia
    // wymagana trudnosc, czy ma dozwolony czas i nagrode, oraz czy podpisy
    // wszystkich transakcji faktycznie pasuja do zadeklarowanych nadawcow.
    // `zaufanyPrefiks` = ile poczatkowych blokow jest juz sprawdzonych (nasz wlasny,
    // przyjety wczesniej lancuch) - dla nich pomijane jest kosztowne sprawdzanie
    // hashy, dowodu pracy, czasow i podpisow; 0 = sprawdz wszystko.
    bool czyLancuchPoprawny(size_t zaufanyPrefiks = 0);

    // To samo sprawdzenie, ale zwraca NUMER PIERWSZEGO ZLEGO bloku (iloscBlokow() =
    // wszystko w porzadku). Bloki przed nim sa poprawne. `sprawdzajCzasZPrzyszlosci` = false
    // pomija regule "czas najwyzej 2 h od naszego zegara" (przy sprawdzaniu WLASNEGO pliku
    // po starcie - zle ustawiony zegar komputera nie moze uniewaznic dobrych blokow).
    // `przerwij` (opcjonalnie): ustawione na true przerywa sprawdzanie - wynik jest wtedy
    // bez znaczenia (wywolujacy sam wie, ze przerwal).
    size_t pierwszyNiepoprawnyBlok(size_t zaufanyPrefiks, bool sprawdzajCzasZPrzyszlosci,
                                   const std::atomic<bool>* przerwij = nullptr) const;

    // Liczy saldo danego klucza publicznego — przechodzi caly lancuch i sumuje
    // wszystkie transakcje gdzie ten klucz byl odbiorca (+) lub nadawca (-).
    // Nie ma osobnej "bazy sald" - saldo to zawsze wynik policzenia historii.
    long long obliczSaldo(const std::string& kluczPubliczny) const;

    // Tylko do testu: symuluje oszusta zmieniajacego kwote konkretnej transakcji
    // w juz istniejacym bloku BEZ przeliczenia hasha.
    void zepsujBlokDoTestu(int indeksBloku, int indeksTransakcji, long long nowaKwota);

    // Tylko do testu: oszust probuje "naprawic" falszerstwo, przekopujac
    // blok od nowa z jego (juz zmienionymi) danymi, zeby hash znowu pasowal.
    void przekopBlokDoTestu(int indeks);

    // Tylko do testu: aktualizuje "Poprzedni Hash" bloku tak, zeby wskazywal
    // na PRAWDZIWY, aktualny hash bloku przed nim, a potem przekopuje go od
    // nowa. Tak oszust musi "naprawiac" lancuch, blok po bloku, az do konca.
    void naprawIPrzekopDoTestu(int indeks);

    int iloscBlokow() const;

    // Pokazuje szczegoly jednego, konkretnego bloku (przydatne do demonstracji przed/po)
    void pokazBlok(int indeks) const;

    // Do zapisu na dysk — dostep do calego lancucha bez kopiowania
    const std::vector<Blok>& pobierzLancuch() const;

    // Do wczytania z dysku — podmienia caly lancuch na juz gotowe bloki
    // (bez ponownego kopania, zaklada ze bloki sa poprawne)
    void wczytajZBlokow(const std::vector<Blok>& bloki);

    // Do skladania lancucha-kandydata z WSPOLNEGO prefiksu (nasze pierwsze N blokow)
    // i nowych blokow od innego wezla (synchronizacja przyrostowa). Nie sprawdzaja
    // poprawnosci - kandydat musi przejsc czyLancuchPoprawny() przed przyjeciem.
    void przytnijDo(int dlugosc);
    void dolaczBloki(const std::vector<Blok>& bloki);
};
