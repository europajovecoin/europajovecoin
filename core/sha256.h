#pragma once
#include <string>

// Prosta i uniwersalna implementacja SHA-256 w czystym C++ (bez bibliotek zewnętrznych)
class SHA256 {
private:
    unsigned int hash[8];
    unsigned char bufor[64];
    unsigned int dlugosc_bufora;
    unsigned long long calkowita_dlugosc;

    void transformuj();

public:
    std::string oblicz(const std::string& dane);
};
