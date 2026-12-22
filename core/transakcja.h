#pragma once
#include <string>
#include "portfel.h"

// Transakcja — nadawca (klucz publiczny) + odbiorca (klucz publiczny) + kwota +
// podpis. Nadawca pusty oznacza transakcje bez prawdziwego nadawcy (blok
// genezyjski albo nagroda za kopanie) — takie transakcje nie maja podpisu,
// bo nikt nie "wysyla" tych monet, powstaja z niczego.
struct Transakcja {
    std::string nadawcaKluczPubliczny;
    std::string odbiorcaKluczPubliczny;
    long long kwota;
    std::string tresc;
    // Unikalny, losowy numer przelewu (32 znaki hex) - czesc podpisanych danych.
    // Dzieki niemu dwa przelewy o tej samej kwocie do tej samej osoby sa rozne,
    // a walidacja lancucha odrzuca POWTORZENIE tego samego przelewu (ktos moglby
    // inaczej wkleic cudzy podpisany przelew do kolejnych blokow i wielokrotnie
    // sciagac pieniadze z konta nadawcy). Pusty w nagrodzie za kopanie i w genezie.
    std::string id;
    std::string podpis;

    Transakcja(); // pusta - do genezy albo jako baza pod nagrode
    Transakcja(const Portfel& nadawca, const std::string& odbiorcaKluczPubliczny_, long long kwota_, const std::string& tresc_ = "");

    // Nagroda za kopanie bloku — bez nadawcy, bez podpisu
    static Transakcja nagrodaZaKopanie(const std::string& odbiorcaKluczPubliczny_, long long kwota_);

    // To co faktycznie jest podpisywane — nadawca+odbiorca+kwota+tresc(+id) razem,
    // zeby nie dalo sie zmienic zadnego z tych pol bez uniewaznienia podpisu.
    // Puste id (nagroda, geneza) nie jest doklejane - tresc genezy i jej hash bez zmian.
    std::string daneDoPodpisu() const;

    // Transakcje bez nadawcy (geneza/nagroda) sa zawsze uznawane za poprawne —
    // nie ma czego weryfikowac, bo nikt ich nie podpisywal
    bool czyPodpisPoprawny() const;

    // Do sklejenia w hash bloku (Blok::generujHash) — jedna, spojna reprezentacja tekstowa
    std::string doTekstu() const;

    // Czy `id` ma wymagany format: dokladnie 32 znaki hex (male litery).
    static bool czyPoprawneId(const std::string& id);

    // Czy tekst to dokladnie `dlugosc` znakow hex MALYMI literami (klucze, podpisy, hashe).
    // Jeden klucz ma wtedy dokladnie jeden zapis - "ABC..." i "abc..." nie sa dwoma
    // roznymi "adresami" dla salda.
    static bool czyHexMale(const std::string& tekst, size_t dlugosc);

    // Czy tresc przelewu/nagrody jest dozwolona: najwyzej MAKS_DLUGOSC_TRESCI bajtow,
    // bez znakow sterujacych i bez '|' (patrz konfiguracja.h).
    static bool czyPoprawnaTresc(const std::string& tresc);

    // Czy transakcja (w bloku o numerze > 0) ma poprawny FORMAT wszystkich pol: nagroda -
    // odbiorca to klucz, brak nadawcy, podpisu i numeru; przelew - nadawca i odbiorca to
    // klucze, podpis 128 znakow hex, numer 32 znaki hex. Do tego dozwolona tresc.
    bool czyPoprawnyFormat() const;
};
