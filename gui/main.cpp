#include "mainwindow.h"
#include "ustawienia.h"
#include "oknoPowitalne.h"
#include "portfelSetup.h"
#include "portfel.h"
#include "siec.h"
#include "synchronizacja.h"
#include "konfiguracja.h"
#include <sodium.h>

#include <QApplication>
#include <QIcon>
#include <QTranslator>
#include <QMessageBox>
#include <QFile>
#include <QDir>
#include <QCoreApplication>
#include <QStandardPaths>
#include <QLockFile>
#include <optional>
#include <csignal>

#ifndef _WIN32
namespace {

// Do wersji 0.32 dane lezaly w folderze o starej nazwie (.../EuroJackCoin). Przy pierwszym starcie
// kopiujemy je do nowego; starego nie ruszamy (zostaje jako kopia) i niczego w nowym nie nadpisujemy.
// Pusty wynik = w porzadku (przeniesione albo nie bylo czego), inaczej tresc bledu. Komunikaty
// dwujezyczne bez tr(): tlumaczenie nie jest jeszcze wczytane (jezyk.txt wlasnie przenosimy).
QString przeniesDaneZeStaregoFolderu(const QString& stary, const QString& nowy)
{
    const QString portfel = "moj_portfel.dat";
    if (QFile::exists(nowy + "/" + portfel) || !QFile::exists(stary + "/" + portfel)) return QString();

    // Wlaczony stary program moglby wlasnie zapisywac pliki - najpierw trzeba go zamknac.
    QLockFile staraBlokada(stary + "/eurojackcoin.lock");
    staraBlokada.setStaleLockTime(0);
    if (!staraBlokada.tryLock(200)) {
        return QStringLiteral("Zamknij stary program EuroJackCoin i uruchom ponownie.\n"
                              "Close the old EuroJackCoin program and start again.");
    }

    QStringList pliki;
    for (const QString& nazwa : QDir(stary).entryList(QDir::Files)) {
        if (nazwa != portfel && (nazwa.endsWith(".dat") || nazwa.endsWith(".txt") || nazwa.contains("portfel"))) {
            pliki << nazwa;
        }
    }
    // Portfel na koncu: przerwane kopiowanie nie zostawi w nowym folderze portfela,
    // wiec przy nastepnym starcie przenosiny zostana dokonczone.
    pliki << portfel;

    QStringList skopiowane;
    for (const QString& nazwa : pliki) {
        const QString cel = nowy + "/" + nazwa;
        if (QFile::exists(cel)) continue;
        if (!QFile::copy(stary + "/" + nazwa, cel)) {
            for (const QString& plik : skopiowane) QFile::remove(plik);
            return QStringLiteral("Nie udalo sie skopiowac portfela z folderu:\n"
                                  "Could not copy the wallet from the folder:\n%1").arg(stary);
        }
        skopiowane << cel;
    }
    return QString();
}

}
#endif

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    a.setWindowIcon(QIcon(":/obrazy/ikona.png"));

    // Wszystkie pliki (portfel, lancuch, wezly, ustawienia) sa wzgledne - zakotwicz
    // je w jednym stalym folderze, niezaleznie od tego skad program uruchomiono
    // (skrot bez "Rozpocznij w", terminal, autostart), zeby nie "zgubic" portfela.
#ifdef _WIN32
    // Windows: folder programu (C:\EuroJackCoin - instalator daje tam prawo zapisu).
    const QString katalogDanych = QCoreApplication::applicationDirPath();
#else
    // Linux/Mac: folder programu bywa tylko do odczytu (AppImage, /usr/bin, pakiet .app),
    // wiec dane leza w katalogu uzytkownika, np. ~/.local/share/EuropaJoveCoin na Linuxie.
    const QString katalogUzytkownika = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString katalogDanych = katalogUzytkownika + "/EuropaJoveCoin";
#endif
    // Bez wlasciwego folderu danych NIE startujemy - program pracowalby w przypadkowym
    // folderze i mogl tam zalozyc nowy portfel (obok prawdziwego).
    if (!QDir().mkpath(katalogDanych) || !QDir::setCurrent(katalogDanych)) {
        QMessageBox::critical(nullptr, QObject::tr("Blad"),
            QObject::tr("Nie mozna uzyc folderu danych programu:\n%1\n\nSprawdz uprawnienia i miejsce na dysku.")
                .arg(QDir::toNativeSeparators(katalogDanych)));
        return 1;
    }

    // Jedna kopia programu na JEDEN folder danych: dwa okna na tym samym blockchain.dat
    // nadpisywalyby sobie nawzajem lancuch (i gubily wykopane bloki). Osobne foldery
    // (osobne instalacje) dalej moga dzialac rownolegle. Blokada po awarii programu
    // jest rozpoznawana (QLockFile sprawdza, czy proces jeszcze zyje) i przejmowana.
    QLockFile blokadaFolderu("eurojackcoin.lock");
    blokadaFolderu.setStaleLockTime(0);
    if (!blokadaFolderu.tryLock(200)) {
        QMessageBox::warning(nullptr, "EuropaJoveCoin",
            QObject::tr("EuropaJoveCoin jest juz uruchomiony z tego folderu:\n%1\n\n"
                        "Przelacz sie na otwarte okno programu.")
                .arg(QDir::toNativeSeparators(katalogDanych)));
        return 0;
    }

#ifndef _WIN32
    const QString bladPrzenosin = przeniesDaneZeStaregoFolderu(katalogUzytkownika + "/EuroJackCoin", katalogDanych);
    if (!bladPrzenosin.isEmpty()) {
        // Nie startujemy dalej: program zalozylby nowy, pusty portfel obok prawdziwego.
        QMessageBox::warning(nullptr, "EuropaJoveCoin", bladPrzenosin);
        return 1;
    }

    // Zapis do gniazda zamknietego przez druga strone wysyla SIGPIPE, ktory domyslnie
    // ZABIJA program - zamiast tego send() ma po prostu zwrocic blad.
    signal(SIGPIPE, SIG_IGN);
#endif

    QString kodJezyka = wczytajZapisanyJezyk();
    if (kodJezyka.isEmpty()) {
        kodJezyka = pokazWyborJezyka();
    }

    QTranslator translator;
    if (kodJezyka != "pl_PL") { // polski = jezyk zrodlowy kodu, nie potrzeba tlumaczenia
        if (translator.load(":/i18n/EuroJackCoin_GUI_" + kodJezyka)) {
            a.installTranslator(&translator);
        }
    }

    if (sodium_init() < 0) {
        QMessageBox::critical(nullptr, QObject::tr("Blad"), QObject::tr("Nie udalo sie zainicjalizowac libsodium."));
        return 1;
    }

    if (!inicjalizujSiec()) {
        QMessageBox::critical(nullptr, QObject::tr("Blad"), QObject::tr("Nie udalo sie zainicjalizowac sieci (WSAStartup)."));
        return 1;
    }

    std::optional<QString> nazwaUzytkownika = pokazOknoPowitalne();
    if (!nazwaUzytkownika) {
        return 0; // uzytkownik zamknal okno powitalne - rezygnuje ze startu
    }

    skonfigurujPortfelJesliBrak();

    // Jesli portfel nadal nie istnieje (uzytkownik anulowal oba okna w
    // skonfigurujPortfelJesliBrak) - NIE wpuszczamy do MainWindow, bo ono
    // po cichu wygenerowaloby losowy portfel bez zadnej frazy odzyskiwania
    // (nieodzyskiwalny, jesli cokolwiek stanie sie temu komputerowi).
    // Anuluj ma znaczyc "anuluj", a nie "dostaniesz portfel bez ostrzezenia".
    if (!QFile::exists("moj_portfel.dat")) {
        QMessageBox::warning(nullptr, QObject::tr("Portfel"),
            QObject::tr("Nie utworzono portfela - aplikacja zostanie zamknieta. "
                        "Uruchom ja ponownie, zeby sprobowac jeszcze raz."));
        return 0;
    }

    // Plik moze istniec, a mimo to byc pusty/uszkodzony (np. po awarii w trakcie
    // zapisu). MainWindow ignoruje wynik wczytania, a Portfel() losuje klucz w
    // konstruktorze - bez tego sprawdzenia program po cichu pracowalby na losowym,
    // nieodzyskiwalnym portfelu (saldo 0). Uszkodzonego pliku NIE ruszamy.
    // (Portfel zaszyfrowany haslem jest tu w porzadku - sprawdzana jest budowa pliku i klucz
    // publiczny, haslo program pyta dopiero przy wysylaniu przelewu.)
    {
        // Plik jest, ale go nie da sie otworzyc (blokada przez antywirus albo program do kopii, brak
        // uprawnien) - bez tego MainWindow wystartowalby z losowym portfelem.
        if (sprawdzPlikPortfela("moj_portfel.dat") == StanPlikuPortfela::BrakDostepu) {
            QMessageBox::critical(nullptr, QObject::tr("Portfel"),
                QObject::tr("Nie mozna otworzyc pliku portfela (moj_portfel.dat) - jest zablokowany przez inny program "
                            "albo brakuje uprawnien. Aplikacja zostanie zamknieta, zeby nie pracowac na pustym, nowym "
                            "portfelu. Plik NIE zostal zmieniony. Zamknij program, ktory go blokuje (antywirus, kopia "
                            "zapasowa), i uruchom aplikacje ponownie."));
            return 0;
        }
        if (sprawdzPlikPortfela("moj_portfel.dat") == StanPlikuPortfela::Uszkodzony) {
            QMessageBox::critical(nullptr, QObject::tr("Portfel"),
                QObject::tr("Plik portfela (moj_portfel.dat) jest uszkodzony albo ma zly format. "
                            "Aplikacja zostanie zamknieta, zeby nie utworzyc po cichu nowego, pustego portfela. "
                            "Plik NIE zostal zmieniony - przywroc go z kopii zapasowej albo przenies go w inne "
                            "miejsce i odtworz portfel z 12 slow."));
            return 0;
        }
    }
    // Linux/Mac: plik portfela tylko dla wlasciciela - takze portfele utworzone przez 0.20.
    zabezpieczPlikPortfela("moj_portfel.dat");

    // Lancuch z INNEJ sieci (np. z pierwszej sieci EuroJackCoin, do wersji 0.15) -
    // odkladamy go na bok pod inna nazwa (nie kasujemy) i zaczynamy od genezy
    // obecnej sieci. Bez tego program kopalby na lancuchu, ktorego nikt nie przyjmie.
    {
        std::shared_ptr<const Blockchain> zapisany = wczytajLancuchZPamieciPodrecznej("blockchain.dat");
        if (QFile::exists("blockchain.dat") && zapisany->iloscBlokow() > 0
            && zapisany->pobierzLancuch()[0].aktualnyHash != HASH_GENEZY) {
            QString nowaNazwa = "blockchain_stara_siec.dat";
            for (int i = 2; QFile::exists(nowaNazwa); i++) nowaNazwa = QString("blockchain_stara_siec_%1.dat").arg(i);
            if (QFile::rename("blockchain.dat", nowaNazwa)) {
                QMessageBox::information(nullptr, QObject::tr("Nowa siec"),
                    QObject::tr("Ta wersja programu dziala w nowej sieci EuropaJoveCoin (start 07.11.2026). "
                                "Stary lancuch blokow nie jest juz uzywany - zostal odlozony do pliku %1.\n\n"
                                "Twoj portfel (klucze i 12 slow) zostaje bez zmian.").arg(nowaNazwa));
            } else {
                // Bez odlozenia starego lancucha program pracowalby na lancuchu innej sieci.
                QMessageBox::critical(nullptr, QObject::tr("Nowa siec"),
                    QObject::tr("Nie udalo sie odlozyc lancucha starej sieci (blockchain.dat) do pliku %1. "
                                "Zamknij inne programy, ktore moga go uzywac, albo przenies ten plik recznie, "
                                "i uruchom EuropaJoveCoin ponownie.").arg(nowaNazwa));
                return 1;
            }
        }
    }

    MainWindow w(*nazwaUzytkownika);
    w.show();
    int wynik = QApplication::exec();

    zamknijSiec();
    return wynik;
}
