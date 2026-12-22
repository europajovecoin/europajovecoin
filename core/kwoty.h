#pragma once
#include <string>

// Zamiana miedzy czytelnym tekstem kwoty (np. "12.5", z kropka lub
// przecinkiem, do 8 miejsc po przecinku) a wewnetrzna reprezentacja w
// najmniejszych jednostkach (patrz konfiguracja.h::JEDNOSTEK_W_COINIE) -
// dokladnie tak jak satoshi w Bitcoinie.

// Parsuje tekst kwoty. Ustawia `ok` na false przy jakimkolwiek bledzie (zly
// format, wiecej niz 8 cyfr po przecinku, puste, nie-cyfry) - wtedy zwrocona
// wartosc jest nieokreslona i nie powinna byc uzyta.
long long tekstNaKwote(const std::string& tekst, bool& ok);

// Formatuje kwote (w najmniejszych jednostkach) jako czytelny tekst z
// przecinkiem - obcina zbedne koncowe zera (np. 1250000000 -> "12.5",
// 5000000000 -> "50").
std::string kwotaNaTekst(long long kwotaNajmniejszychJednostek);
