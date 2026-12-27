#pragma once
#include <string>

// PODPISY ODPOWIEDZI SEEDA (od programu 0.37 / seeda 0.15)
//
// Po co: rozmowa z seedem jest jawna i bez sprawdzania nadawcy, wiec ktos "po drodze" mogl podmienic liste
// wezlow, liste obecnych albo "potwierdzenie" seeda przy stawianiu pieczatki. Seed ma teraz wlasny klucz
// (Ed25519) i podpisuje odpowiedzi; klucz PUBLICZNY siedzi w konfiguracja.h (WBUDOWANE_SEEDY).
//
// Jak (zgodnie wstecz - stary program nie zauwazy zmiany):
//  - Nowy program dopisuje na KONCU zapytania wiersz "LOS <32 znaki hex>" (losowy numer, inny przy kazdym
//    zapytaniu). Robi to tylko wobec wbudowanego seeda, ktory ma klucz w konfiguracji.
//    Stary seed i stare wezly traktuja ten wiersz jak kazda smieciowa linie (lista wezlow go odrzuca).
//  - Seed z kluczem, gdy widzi LOS, dopisuje na koncu odpowiedzi (ODP albo OBECNI) wiersz
//    "PODPIS <128 znakow hex>" - podpis calej odpowiedzi razem z numerem LOS (nie da sie podstawic starej
//    odpowiedzi). Bez wiersza LOS seed odpowiada DOKLADNIE tak jak dawniej, wiec stare programy dostaja te
//    same bajty co przed zmiana.
//  - Nowy program: odpowiedz wbudowanego seeda bez waznego podpisu NIE jest wiarygodna - nie bierze z niej
//    listy wezlow ani listy obecnych i nie stawia na jej podstawie pieczatki. Same bloki przyjmuje nadal
//    (kazdy blok i tak sprawdza sam: dowod pracy, zasady, checkpointy), wiec awaria seeda albo utrata klucza
//    nie odcina programu od sieci.
namespace podpisSeeda {

    // Losowy numer zapytania: 32 male znaki hex (16 losowych bajtow).
    std::string noweLos();
    bool czyPoprawnyLos(const std::string& los);

    // `zapytanie` + wiersz "LOS <los>\n" (jesli zapytanie nie konczy sie '\n', najpierw dodaje '\n').
    std::string dopiszLos(const std::string& zapytanie, const std::string& los);
    // Czyta LOS z OSTATNIEGO wiersza zapytania. false = zapytanie nie konczy sie wierszem LOS.
    bool losZZapytania(const std::string& zapytanie, std::string& los);

    // --- Klucze (seed) ---
    // Ziarno klucza podpisu: 32 losowe bajty jako 64 znaki hex (to jest TAJNE - plik tylko dla seeda).
    bool wygenerujZiarno(std::string& ziarnoHex);
    // Klucz publiczny (64 znaki hex) wyliczony z ziarna.
    bool kluczPublicznyZZiarna(const std::string& ziarnoHex, std::string& publicznyHex);
    // Ustawia klucz, ktorym ten proces podpisuje (tylko seed; program na komputerze tego nie wola).
    // false = ziarno ma zly format.
    bool ustawKluczPodpisu(const std::string& ziarnoHex);
    bool czyMamKluczPodpisu();

    // Dopisuje do `odpowiedz` (w miejscu) wiersz "PODPIS <hex>\n" z podpisem odpowiedzi i numeru `los`.
    // Gdy odpowiedz nie konczy sie '\n', najpierw dodaje '\n'. false = brak klucza albo zly numer.
    bool dopiszPodpis(std::string& odpowiedz, const std::string& los);

    // --- Sprawdzanie (program) ---
    enum class WynikSprawdzenia {
        BrakPodpisu,   // odpowiedz nie konczy sie wierszem PODPIS (np. stary seed albo ktos go odcial)
        ZlyPodpis,     // wiersz jest, ale podpis nie pasuje (inna tresc, inny numer albo inny klucz)
        Dobry
    };
    // `surowa` = cala odebrana odpowiedz. Przy Dobry (jesli `tresc` != nullptr) wpisuje do niej odpowiedz
    // BEZ wiersza PODPIS (to ja nalezy dalej parsowac). `publicznyHex` = klucz seeda z konfiguracja.h.
    WynikSprawdzenia sprawdzOdpowiedz(const std::string& surowa, const std::string& los,
                                      const std::string& publicznyHex, std::string* tresc = nullptr);
}
