#include "kwoty.h"
#include "konfiguracja.h"
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cctype>
#include <limits>

using namespace std;

long long tekstNaKwote(const string& tekst, bool& ok) {
    ok = false;
    if (tekst.empty()) return 0;

    string oczyszczony = tekst;
    replace(oczyszczony.begin(), oczyszczony.end(), ',', '.'); // pozwol tez na przecinek

    size_t pozycjaKropki = oczyszczony.find('.');
    string czescCalkowita = pozycjaKropki == string::npos ? oczyszczony : oczyszczony.substr(0, pozycjaKropki);
    string czescUlamkowa = pozycjaKropki == string::npos ? "" : oczyszczony.substr(pozycjaKropki + 1);

    // druga kropka/przecinek w tekscie = niepoprawny format
    if (czescUlamkowa.find('.') != string::npos) return 0;

    if (czescCalkowita.empty() || czescUlamkowa.size() > 8) return 0;

    for (char c : czescCalkowita) if (!isdigit((unsigned char)c)) return 0;
    for (char c : czescUlamkowa) if (!isdigit((unsigned char)c)) return 0;

    while (czescUlamkowa.size() < 8) czescUlamkowa += '0';

    long long calkowita, ulamkowa;
    try {
        calkowita = stoll(czescCalkowita);
        ulamkowa = stoll(czescUlamkowa);
    } catch (...) {
        return 0;
    }

    // calkowita * JEDNOSTEK_W_COINIE moze przepelnic long long nawet jesli
    // sama calkowita miesci sie w long long (np. wpisanie "999999999999" EJC)
    // - stoll tego nie wylapie, bo sprawdza tylko czy SAMA liczba sie miesci,
    // nie wynik mnozenia. Odrzucamy takie kwoty zamiast ryzykowac cichy,
    // niezdefiniowany blad przepelnienia.
    if (calkowita > (numeric_limits<long long>::max() - ulamkowa) / JEDNOSTEK_W_COINIE) return 0;

    ok = true;
    return calkowita * JEDNOSTEK_W_COINIE + ulamkowa;
}

string kwotaNaTekst(long long kwotaNajmniejszychJednostek) {
    // Ujemna kwota nie powinna sie normalnie zdarzyc (saldo/kwoty transakcji
    // sa pilnowane gdzie indziej), ale gdyby jednak - lepiej pokazac poprawnie
    // sformatowany minus, niz polamany tekst z dzielenia/modulo ujemnej liczby.
    bool ujemna = kwotaNajmniejszychJednostek < 0;
    long long wartoscBezwzgledna = ujemna ? -kwotaNajmniejszychJednostek : kwotaNajmniejszychJednostek;

    long long calkowita = wartoscBezwzgledna / JEDNOSTEK_W_COINIE;
    long long ulamkowa = wartoscBezwzgledna % JEDNOSTEK_W_COINIE;

    ostringstream ulamkowaStrumien;
    ulamkowaStrumien << setw(8) << setfill('0') << ulamkowa;
    string tekstUlamkowej = ulamkowaStrumien.str();

    while (!tekstUlamkowej.empty() && tekstUlamkowej.back() == '0') tekstUlamkowej.pop_back();

    string znak = ujemna ? "-" : "";
    if (tekstUlamkowej.empty()) return znak + to_string(calkowita);
    return znak + to_string(calkowita) + "." + tekstUlamkowej;
}
