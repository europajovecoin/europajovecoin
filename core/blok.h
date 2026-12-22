#pragma once
#include <string>
#include <vector>
#include <functional>
#include "transakcja.h"

struct Blok {
    int indeks;
    std::string poprzedniHash;
    std::vector<Transakcja> transakcje;
    long long nonce;
    std::string aktualnyHash;
    long long czas;

    Blok(int idx, std::vector<Transakcja> transakcje_, std::string poprzHash);

    // Odtwarza blok z GOTOWYCH danych (z dysku / z sieci) bez liczenia hasha i bez
    // brania czasu z zegara - hash i dowod pracy sprawdza dopiero walidacja
    // lancucha (czyLancuchPoprawny). Wielokrotnie szybsze niz zwykly konstruktor
    // przy wczytywaniu setek tysiecy blokow.
    struct BezHasha {};
    Blok(BezHasha, int idx, std::vector<Transakcja>&& transakcje_, std::string&& poprzHash,
         std::string&& hash, long long nonce_, long long czas_);

    std::string generujHash() const;

    // Szuka nonce, przy ktorym hash bloku jest MNIEJSZY niz `cel` (64 znaki hex,
    // patrz celDlaTrudnosci w blockchain.h). Co kilka tysiecy prob pyta `przerwij`
    // - gdy zwroci true (uzytkownik zatrzymal kopanie albo siec dopisala nowy blok),
    // konczy bez wyniku. Zwraca true, gdy blok zostal wykopany.
    bool kopBlok(const std::string& cel, const std::function<bool()>& przerwij = {});
};
