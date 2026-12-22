#include "transakcja.h"
#include "hex_utils.h"
#include "konfiguracja.h"
#include <sodium.h>

using namespace std;

Transakcja::Transakcja() { kwota = 0; }

Transakcja::Transakcja(const Portfel& nadawca, const string& odbiorcaKluczPubliczny_, long long kwota_, const string& tresc_) {
    nadawcaKluczPubliczny = nadawca.kluczPublicznyHex();
    odbiorcaKluczPubliczny = odbiorcaKluczPubliczny_;
    kwota = kwota_;
    tresc = tresc_;
    // 16 losowych bajtow z generatora kryptograficznego libsodium - szansa na
    // przypadkowe powtorzenie jest praktycznie zerowa.
    unsigned char losowe[16];
    randombytes_buf(losowe, sizeof(losowe));
    id = bajtyNaHex(losowe, sizeof(losowe));
    podpis = nadawca.podpisz(daneDoPodpisu());
}

bool Transakcja::czyHexMale(const string& tekst, size_t dlugosc) {
    if (tekst.size() != dlugosc) return false;
    for (char c : tekst) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

bool Transakcja::czyPoprawneId(const string& id) {
    return czyHexMale(id, 32);
}

bool Transakcja::czyPoprawnaTresc(const string& tresc) {
    if (tresc.size() > MAKS_DLUGOSC_TRESCI) return false;
    for (char c : tresc) {
        const unsigned char u = (unsigned char)c;
        if (u < 0x20 || u == 0x7F || c == '|') return false;
    }
    return true;
}

bool Transakcja::czyPoprawnyFormat() const {
    if (!czyPoprawnaTresc(tresc)) return false;
    if (!czyHexMale(odbiorcaKluczPubliczny, crypto_sign_PUBLICKEYBYTES * 2)) return false;
    if (nadawcaKluczPubliczny.empty()) {
        // Nagroda za kopanie: nikt jej nie podpisuje i nie ma numeru przelewu.
        return id.empty() && podpis.empty();
    }
    return czyHexMale(nadawcaKluczPubliczny, crypto_sign_PUBLICKEYBYTES * 2)
        && czyHexMale(podpis, crypto_sign_BYTES * 2)
        && czyPoprawneId(id);
}

Transakcja Transakcja::nagrodaZaKopanie(const string& odbiorcaKluczPubliczny_, long long kwota_) {
    Transakcja t;
    t.odbiorcaKluczPubliczny = odbiorcaKluczPubliczny_;
    t.kwota = kwota_;
    t.tresc = TEKST_NAGRODY_ZA_KOPANIE;
    return t;
}

string Transakcja::daneDoPodpisu() const {
    string dane = nadawcaKluczPubliczny + "|" + odbiorcaKluczPubliczny + "|" + to_string(kwota) + "|" + tresc;
    if (!id.empty()) dane += "|" + id;
    return dane;
}

bool Transakcja::czyPodpisPoprawny() const {
    if (nadawcaKluczPubliczny.empty()) return true;
    return Portfel::zweryfikuj(daneDoPodpisu(), podpis, nadawcaKluczPubliczny);
}

string Transakcja::doTekstu() const {
    return daneDoPodpisu() + "|" + podpis;
}
