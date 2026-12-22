#include "blok.h"
#include "sha256.h"
#include <sstream>
#include <ctime>
#include <iostream>

using namespace std;

Blok::Blok(int idx, vector<Transakcja> transakcje_, string poprzHash) {
    indeks = idx;
    transakcje = transakcje_;
    poprzedniHash = poprzHash;
    nonce = 0;
    czas = time(nullptr);
    aktualnyHash = generujHash();
}

string Blok::generujHash() const {
    stringstream ss;
    ss << indeks << poprzedniHash;
    for (const auto& t : transakcje) ss << t.doTekstu();
    ss << nonce << czas;
    SHA256 sha;
    return sha.oblicz(ss.str());
}

bool Blok::kopBlok(const string& cel, const function<bool()>& przerwij) {
    // Ta sama tresc co w generujHash(), ale stala czesc (numer, poprzedni hash,
    // transakcje) skladamy RAZ - przy kazdej probie dokladamy tylko nonce i czas.
    stringstream ss;
    ss << indeks << poprzedniHash;
    for (const auto& t : transakcje) ss << t.doTekstu();
    const string staly = ss.str();
    const string czasTekst = to_string(czas);

    string tresc;
    tresc.reserve(staly.size() + 40);
    for (;;) {
        tresc.assign(staly);
        tresc += to_string(nonce);
        tresc += czasTekst;
        SHA256 sha;
        string hash = sha.oblicz(tresc);
        if (hash < cel) { // oba to 64 znaki hex malymi literami - porownanie tekstu = porownanie liczb
            aktualnyHash = hash;
            return true;
        }
        nonce++;
        if ((nonce & 0xFFF) == 0 && przerwij && przerwij()) return false;
    }
}

Blok::Blok(BezHasha, int idx, vector<Transakcja>&& transakcje_, string&& poprzHash,
           string&& hash, long long nonce_, long long czas_)
    : indeks(idx),
      poprzedniHash(std::move(poprzHash)),
      transakcje(std::move(transakcje_)),
      nonce(nonce_),
      aktualnyHash(std::move(hash)),
      czas(czas_) {}
