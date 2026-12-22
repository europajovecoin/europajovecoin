#include "ustawienia.h"
#include <QFile>
#include <QTextStream>

namespace {
    const char* PLIK_NAZWY_UZYTKOWNIKA = "nazwa_uzytkownika.txt";
    const char* PLIK_JEZYKA = "jezyk.txt";
    const char* PLIK_WIDOCZNOSCI = "widocznosc_w_sieci.txt";
    const char* PLIK_OGLASZANIA = "oglaszaj_adres.txt";
}

const Jezyk DOSTEPNE_JEZYKI[6] = {
    {"pl_PL", "\xF0\x9F\x87\xB5\xF0\x9F\x87\xB1 Polski"},
    {"en_US", "\xF0\x9F\x87\xAC\xF0\x9F\x87\xA7 English"},
    {"de_DE", "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA Deutsch"},
    {"es_ES", "\xF0\x9F\x87\xAA\xF0\x9F\x87\xB8 Espa\xC3\xB1ol"},
    {"fr_FR", "\xF0\x9F\x87\xAB\xF0\x9F\x87\xB7 Fran\xC3\xA7" "ais"},
    {"uk_UA", "\xF0\x9F\x87\xBA\xF0\x9F\x87\xA6 \xD0\xA3\xD0\xBA\xD1\x80\xD0\xB0\xD1\x97\xD0\xBD\xD1\x81\xD1\x8C\xD0\xBA\xD0\xB0"},
};

QString wczytajZapisanyJezyk()
{
    QFile plik(PLIK_JEZYKA);
    if (!plik.open(QIODevice::ReadOnly | QIODevice::Text)) return "";
    return QString::fromUtf8(plik.readAll()).trimmed();
}

void zapiszJezyk(const QString& kod)
{
    QFile plik(PLIK_JEZYKA);
    if (!plik.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream(&plik) << kod;
}

QString wczytajZapisanaNazwe()
{
    QFile plik(PLIK_NAZWY_UZYTKOWNIKA);
    if (!plik.open(QIODevice::ReadOnly | QIODevice::Text)) return "";
    return QString::fromUtf8(plik.readAll()).trimmed();
}

void zapiszNazwe(const QString& nazwa)
{
    QFile plik(PLIK_NAZWY_UZYTKOWNIKA);
    if (!plik.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream(&plik) << nazwa;
}

bool wczytajWidocznoscWSieci()
{
    QFile plik(PLIK_WIDOCZNOSCI);
    if (!plik.open(QIODevice::ReadOnly | QIODevice::Text)) return false; // domyslnie NIEWIDOCZNY
    return QString::fromUtf8(plik.readAll()).trimmed() == "1";
}

void zapiszWidocznoscWSieci(bool widoczny)
{
    QFile plik(PLIK_WIDOCZNOSCI);
    if (!plik.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream(&plik) << (widoczny ? "1" : "0");
}

bool wczytajOglaszanieAdresu()
{
    QFile plik(PLIK_OGLASZANIA);
    if (!plik.open(QIODevice::ReadOnly | QIODevice::Text)) return false; // domyslnie NIE oglaszamy adresu IP
    return QString::fromUtf8(plik.readAll()).trimmed() == "1";
}

void zapiszOglaszanieAdresu(bool oglaszac)
{
    QFile plik(PLIK_OGLASZANIA);
    if (!plik.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream(&plik) << (oglaszac ? "1" : "0");
}
