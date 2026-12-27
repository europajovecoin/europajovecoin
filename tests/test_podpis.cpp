// Testy podpisow odpowiedzi seeda (podpis_seeda.cpp, od 0.37): numer zapytania (LOS), podpis, sprawdzanie.
// Budowa: g++ -std=c++17 -I<src> test_podpis.cpp <src>/podpis_seeda.cpp -lsodium -o test_podpis
#include <iostream>
#include <string>
#include <set>
#include "podpis_seeda.h"

using namespace std;
using namespace podpisSeeda;
static int bledy = 0, razem = 0;

#define SPRAWDZ(warunek, opis) do { razem++; if (!(warunek)) { bledy++; cout << "BLAD: " << opis << "\n"; } } while (0)

int main() {
    // --- numer zapytania ---
    set<string> uzyte;
    for (int i = 0; i < 200; i++) {
        string los = noweLos();
        SPRAWDZ(czyPoprawnyLos(los), "nowy numer ma poprawny format");
        uzyte.insert(los);
    }
    SPRAWDZ(uzyte.size() == 200, "numery sie nie powtarzaja");
    SPRAWDZ(!czyPoprawnyLos(""), "pusty numer zly");
    SPRAWDZ(!czyPoprawnyLos(string(31, 'a')), "za krotki numer zly");
    SPRAWDZ(!czyPoprawnyLos(string(33, 'a')), "za dlugi numer zly");
    SPRAWDZ(!czyPoprawnyLos(string(32, 'A')), "wielkie litery hex zle");
    SPRAWDZ(!czyPoprawnyLos(string(31, 'a') + "g"), "znak spoza hex zly");

    // --- wiersz LOS w zapytaniu ---
    const string los = "0123456789abcdef0123456789abcdef";
    {
        string z = dopiszLos("EJC4\nSTAN\n5\n", los);
        SPRAWDZ(z == "EJC4\nSTAN\n5\nLOS " + los + "\n", "LOS dopisany na koncu");
        string odczyt;
        SPRAWDZ(losZZapytania(z, odczyt) && odczyt == los, "LOS odczytany z konca zapytania");
        string bezNowej = dopiszLos("EJC4\nSTAN\nabc", los);
        SPRAWDZ(bezNowej == "EJC4\nSTAN\nabc\nLOS " + los + "\n", "brak '\\n' na koncu - dodany");
        SPRAWDZ(losZZapytania(bezNowej, odczyt) && odczyt == los, "LOS odczytany po dodaniu '\\n'");
        SPRAWDZ(!losZZapytania("EJC4\nSTAN\n5\n", odczyt), "zapytanie bez LOS");
        SPRAWDZ(!losZZapytania("", odczyt), "puste zapytanie");
        SPRAWDZ(!losZZapytania("LOS " + los + "\n", odczyt), "samo LOS bez poprzedniego wiersza");
        SPRAWDZ(!losZZapytania("EJC4\nSTAN\nxLOS " + los + "\n", odczyt), "LOS nie od poczatku wiersza");
        SPRAWDZ(!losZZapytania("EJC4\nSTAN\nLOS " + los + "\nktos jeszcze\n", odczyt), "LOS nie jest ostatnim wierszem");
        SPRAWDZ(!losZZapytania("EJC4\nSTAN\nLOS " + los, odczyt), "brak '\\n' po LOS");
        SPRAWDZ(!losZZapytania("EJC4\nSTAN\nLOS " + string(32, 'Z') + "\n", odczyt), "zly format numeru");
    }

    // --- klucze ---
    string ziarno, ziarno2, pub, pub2;
    SPRAWDZ(wygenerujZiarno(ziarno) && ziarno.size() == 64, "ziarno 64 znaki");
    SPRAWDZ(wygenerujZiarno(ziarno2) && ziarno2 != ziarno, "dwa ziarna sie roznia");
    SPRAWDZ(kluczPublicznyZZiarna(ziarno, pub) && pub.size() == 64, "klucz publiczny 64 znaki");
    SPRAWDZ(kluczPublicznyZZiarna(ziarno2, pub2) && pub2 != pub, "rozne ziarna - rozne klucze");
    string pubPonownie;
    SPRAWDZ(kluczPublicznyZZiarna(ziarno, pubPonownie) && pubPonownie == pub, "to samo ziarno - ten sam klucz");
    SPRAWDZ(!kluczPublicznyZZiarna("zle", pubPonownie), "zle ziarno odrzucone");
    SPRAWDZ(!ustawKluczPodpisu("zle"), "ustawKluczPodpisu: zle ziarno odrzucone");

    // --- bez klucza nie podpisujemy ---
    {
        SPRAWDZ(!czyMamKluczPodpisu(), "na starcie brak klucza podpisu");
        string o = "EJC4\nODP\nOK\n";
        SPRAWDZ(!dopiszPodpis(o, los) && o == "EJC4\nODP\nOK\n", "bez klucza odpowiedz nietknieta");
    }

    // --- podpis i sprawdzenie ---
    SPRAWDZ(ustawKluczPodpisu(ziarno) && czyMamKluczPodpisu(), "klucz ustawiony");
    const string odp = "EJC4\nODP\nOK\n5\n123\n4\n0 0\n85.255.1.210 1700 - -\n";
    string podpisana = odp;
    SPRAWDZ(dopiszPodpis(podpisana, los), "odpowiedz podpisana");
    SPRAWDZ(podpisana.size() == odp.size() + 136, "wiersz PODPIS ma 136 bajtow");
    SPRAWDZ(podpisana.compare(0, odp.size(), odp) == 0, "tresc odpowiedzi bez zmian");
    SPRAWDZ(podpisana.compare(odp.size(), 7, "PODPIS ") == 0 && podpisana.back() == '\n', "ksztalt wiersza PODPIS");
    {
        string tresc;
        SPRAWDZ(sprawdzOdpowiedz(podpisana, los, pub, &tresc) == WynikSprawdzenia::Dobry, "dobry podpis przechodzi");
        SPRAWDZ(tresc == odp, "tresc bez wiersza PODPIS");
        SPRAWDZ(sprawdzOdpowiedz(podpisana, los, pub) == WynikSprawdzenia::Dobry, "dobry podpis bez zwracania tresci");
    }
    SPRAWDZ(sprawdzOdpowiedz(podpisana, "fedcba9876543210fedcba9876543210", pub) == WynikSprawdzenia::ZlyPodpis,
            "inny numer zapytania (podstawiona stara odpowiedz) odrzucony");
    SPRAWDZ(sprawdzOdpowiedz(podpisana, los, pub2) == WynikSprawdzenia::ZlyPodpis, "inny klucz odrzucony");
    SPRAWDZ(sprawdzOdpowiedz(podpisana, los, "zly") == WynikSprawdzenia::ZlyPodpis, "zly klucz publiczny odrzucony");
    SPRAWDZ(sprawdzOdpowiedz(podpisana, "zly", pub) == WynikSprawdzenia::ZlyPodpis, "zly numer odrzucony");
    for (size_t i = 0; i < odp.size(); i++) { // zmiana KAZDEGO bajtu tresci psuje podpis
        string zmieniona = podpisana;
        zmieniona[i] = (char)(zmieniona[i] ^ 1);
        if (sprawdzOdpowiedz(zmieniona, los, pub) == WynikSprawdzenia::Dobry) { SPRAWDZ(false, "zmiana bajtu " + to_string(i) + " przeszla"); break; }
    }
    SPRAWDZ(true, "zmiana kazdego bajtu tresci wykryta");
    {
        string zmieniona = podpisana;
        zmieniona[zmieniona.size() - 5] = zmieniona[zmieniona.size() - 5] == '0' ? '1' : '0'; // bajt w podpisie
        SPRAWDZ(sprawdzOdpowiedz(zmieniona, los, pub) == WynikSprawdzenia::ZlyPodpis, "zmieniony podpis odrzucony");
    }
    SPRAWDZ(sprawdzOdpowiedz(odp, los, pub) == WynikSprawdzenia::BrakPodpisu, "odpowiedz bez wiersza PODPIS (stary seed)");
    SPRAWDZ(sprawdzOdpowiedz("", los, pub) == WynikSprawdzenia::BrakPodpisu, "pusta odpowiedz");
    SPRAWDZ(sprawdzOdpowiedz(podpisana.substr(0, podpisana.size() - 1), los, pub) == WynikSprawdzenia::BrakPodpisu,
            "obcieta odpowiedz (bez ostatniego '\\n')");
    SPRAWDZ(sprawdzOdpowiedz(podpisana + "dopisek\n", los, pub) == WynikSprawdzenia::BrakPodpisu,
            "cos dopisane PO podpisie (podpis nie jest juz ostatnim wierszem)");
    {
        string wielkie = podpisana;
        for (size_t i = odp.size() + 7; i < wielkie.size() - 1; i++) if (wielkie[i] >= 'a' && wielkie[i] <= 'f') wielkie[i] = (char)(wielkie[i] - 32);
        SPRAWDZ(sprawdzOdpowiedz(wielkie, los, pub) == WynikSprawdzenia::BrakPodpisu || wielkie == podpisana,
                "podpis wielkimi literami nie jest przyjmowany");
    }
    {
        // Podpis tej samej tresci pod innym numerem nie przechodzi pod pierwszym.
        string inny = odp;
        SPRAWDZ(dopiszPodpis(inny, "fedcba9876543210fedcba9876543210"), "podpis pod innym numerem");
        SPRAWDZ(sprawdzOdpowiedz(inny, los, pub) == WynikSprawdzenia::ZlyPodpis, "podpis z innego zapytania odrzucony");
    }
    {
        // Odpowiedz, ktora nie konczy sie '\n', dostaje go przed podpisem (wiersz PODPIS zawsze zaczyna sie od poczatku linii).
        string bez = "EJC4\nODP\nOK\n5\n123\n4\n2 3\nabc";
        string podp = bez;
        SPRAWDZ(dopiszPodpis(podp, los), "odpowiedz bez '\\n' na koncu podpisana");
        string tresc;
        SPRAWDZ(sprawdzOdpowiedz(podp, los, pub, &tresc) == WynikSprawdzenia::Dobry && tresc == bez + "\n",
                "'\\n' dodany przed podpisem, podpis dobry");
    }
    {
        // Duza odpowiedz (porcja blokow ~8 MB).
        string duza = "EJC4\nODP\nOK\n9\n9\n9\n1 8388608\n" + string(8 * 1024 * 1024, 'x') + "\n";
        string kopia = duza;
        SPRAWDZ(dopiszPodpis(kopia, los) && sprawdzOdpowiedz(kopia, los, pub) == WynikSprawdzenia::Dobry, "8 MB: podpis i sprawdzenie");
        kopia[1000] = 'y';
        SPRAWDZ(sprawdzOdpowiedz(kopia, los, pub) == WynikSprawdzenia::ZlyPodpis, "8 MB: zmiana jednego bajtu wykryta");
    }

    cout << "Testy podpisow: " << razem << ", bledy: " << bledy << "\n";
    return bledy == 0 ? 0 : 1;
}
