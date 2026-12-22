#pragma once
#include <string>

// Konwersja bajtow <-> hex (do wyswietlania i przechowywania kluczy/podpisow
// jako zwyklych stringow, tak jak reszta tego programu).
std::string bajtyNaHex(const unsigned char* dane, size_t dlugosc);
void hexNaBajty(const std::string& hexStr, unsigned char* wyjscie, size_t dlugosc);
