#include "fraza.h"
#include "fraza_slowa.h"
#include "sha256.h"
#include "hex_utils.h"
#include <sodium.h>
#include <sstream>

using namespace std;

namespace {
    const int ILOSC_SLOW_W_LISCIE = 2048;
    const int ILOSC_SLOW_W_FRAZIE = 12;
}

vector<string> wygenerujFraze() {
    vector<string> slowa;
    for (int i = 0; i < ILOSC_SLOW_W_FRAZIE; i++) {
        uint32_t indeks = randombytes_uniform(ILOSC_SLOW_W_LISCIE);
        slowa.push_back(LISTA_SLOW_BIP39[indeks]);
    }
    return slowa;
}

bool czySlowoNaListaBIP39(const string& slowo) {
    for (int i = 0; i < ILOSC_SLOW_W_LISCIE; i++) {
        if (slowo == LISTA_SLOW_BIP39[i]) return true;
    }
    return false;
}

string fraszaNaTekst(const vector<string>& slowa) {
    ostringstream wyjscie;
    for (size_t i = 0; i < slowa.size(); i++) {
        if (i > 0) wyjscie << " ";
        wyjscie << slowa[i];
    }
    return wyjscie.str();
}

vector<string> tekstNaFraze(const string& tekst) {
    vector<string> slowa;
    istringstream wejscie(tekst);
    string slowo;
    while (wejscie >> slowo) slowa.push_back(slowo);
    return slowa;
}

void fraszaNaSeed(const vector<string>& slowa, unsigned char seedWyjsciowy[32]) {
    string hashHex = SHA256().oblicz(fraszaNaTekst(slowa));
    hexNaBajty(hashHex, seedWyjsciowy, 32);
}
