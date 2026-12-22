#include "hex_utils.h"
#include <sstream>
#include <iomanip>
#include <stdexcept>

using namespace std;

string bajtyNaHex(const unsigned char* dane, size_t dlugosc) {
    stringstream ss;
    for (size_t i = 0; i < dlugosc; i++)
        ss << hex << setw(2) << setfill('0') << (int)dane[i];
    return ss.str();
}

namespace {
    int wartoscHex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }
}

// Scisle: tylko cyfry hex (stoi przepuszczalo spacje, '+', '-' i prefiks "0x"). Przy zlym znaku albo
// za krotkim tekscie rzuca std::invalid_argument - tak samo jak wczesniej stoi na smieciach.
void hexNaBajty(const string& hexStr, unsigned char* wyjscie, size_t dlugosc) {
    if (hexStr.size() < dlugosc * 2) throw invalid_argument("hexNaBajty: za krotki tekst");
    for (size_t i = 0; i < dlugosc; i++) {
        int a = wartoscHex(hexStr[i * 2]), b = wartoscHex(hexStr[i * 2 + 1]);
        if (a < 0 || b < 0) throw invalid_argument("hexNaBajty: nie-hex znak");
        wyjscie[i] = (unsigned char)(a * 16 + b);
    }
}
