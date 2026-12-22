#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include "zapis.h"
#include "konfiguracja.h"
#include "kwoty.h"
#include "transakcja.h"
#include "wezly.h"
#include "synchronizacja.h"
#include "siec.h"
#include "upnp.h"
#include "ustawienia.h"
#include <QString>
#include <QStringList>
#include <QCheckBox>
#include <QApplication>
#include <QFileInfo>
#include <QDateTime>
#include <QClipboard>
#include <QTimer>
#include <QTime>
#include <QStatusBar>
#include <QMessageBox>
#include <QListWidgetItem>
#include <QInputDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QLabel>
#include <QVBoxLayout>
#include <QPushButton>
#include <QFile>
#include <QThread>
#include <sodium.h>
#include <chrono>
#include <set>
#include <algorithm>

namespace {
    const char* PLIK_LANCUCHA = "blockchain.dat";
    const char* PLIK_PORTFELA = "moj_portfel.dat";
    const char* PLIK_WEZLOW = "wezly.dat";
    const char* PLIK_SEEDOW = "seedy.dat";
    const char* PLIK_OCZEKUJACYCH = "przelewy_oczekujace.dat";
    // Po tylu blokach (licznie z blokiem przelewu) uznajemy przelew za potwierdzony i przestajemy go pilnowac.
    const int PRZELEW_POTWIERDZONY_PO = 6;

    // Ile ostatnich wpisow pokazuje zakladka "Lancuch" (patrz odswiezListeLancucha).
    const size_t MAKS_POZYCJI_LISTY_LANCUCHA = 500;
    // Podczas kopania lancuch zmienia sie co sekunde - widoku nie odswiezamy czesciej niz co tyle ms.
    const qint64 MIN_ODSTEP_ODSWIEZANIA_PODCZAS_KOPANIA_MS = 3000;

    // Tytul okna zawsze z numerem wersji, np. "EuroJackCoin 0.29 - pseudonim".
    QString tytulOkna(const QString& nazwa) {
        const QString tytul = QStringLiteral("EuropaJoveCoin " EJC_WERSJA_TEKST);
        return nazwa.isEmpty() ? tytul : tytul + QStringLiteral(" - ") + nazwa;
    }

    // Dopisuje kolorowa kropke statusu (czerwona/pomaranczowa/zielona) przed tekstem.
    QString zKropkaStatusu(const QString& kolorHex, const QString& tekst) {
        return QString("<span style='color:%1;'>&#9679;</span> %2").arg(kolorHex, tekst);
    }

    bool czyWbudowanySeed(const std::string& ip, int port) {
        for (const WbudowanySeed& s : WBUDOWANE_SEEDY) {
            if (ip == s.ip && port == s.port) return true;
        }
        return false;
    }

    // Wszystkie seedy: najpierw wbudowane (konfiguracja.h), potem dopisane przez
    // uzytkownika w seedy.dat - bez powtorzen.
    std::vector<Wezel> wszystkieSeedy() {
        std::vector<Wezel> seedy;
        for (const WbudowanySeed& s : WBUDOWANE_SEEDY) {
            Wezel w;
            w.ip = s.ip;
            w.port = s.port;
            seedy.push_back(w);
        }
        for (const Wezel& w : wczytajZnaneWezly(PLIK_SEEDOW)) {
            if (!czyWbudowanySeed(w.ip, w.port)) seedy.push_back(w);
        }
        return seedy;
    }

    // Rozglasza lancuch do znanych wezlow ORAZ do seedow. Same znane wezly nie
    // wystarczaja: uzytkownik za NAT/CGNAT czesto zna tylko seed (wezly.dat pusty),
    // a wtedy przelew/blok czekalby do najblizszej cyklicznej synchronizacji.
    // Seed, ktory jest juz na liscie znanych wezlow, nie dostaje lancucha drugi raz.
    WynikRozgloszenia rozglosDoWezlowISeedow(const Blockchain& lancuch, int mojPort, const std::string& klucz) {
        // Tylko wezly, do ktorych rozglosDoZnanychWezlow faktycznie wysle (najnowsze
        // MAKS_WEZLOW_ROZGLOSZENIA) - seed zapisany dawno na liscie znanych wezlow nie moze
        // wypasc z obu list naraz.
        std::set<std::string> znane;
        for (const Wezel& w : ostatnieWezly(wczytajZnaneWezly(PLIK_WEZLOW), MAKS_WEZLOW_ROZGLOSZENIA))
            znane.insert(w.ip + ":" + std::to_string(w.port));

        WynikRozgloszenia wynik = rozglosDoZnanychWezlow(lancuch, PLIK_WEZLOW, mojPort, PLIK_LANCUCHA, klucz);
        for (const Wezel& s : wszystkieSeedy()) {
            if (znane.count(s.ip + ":" + std::to_string(s.port))) continue;
            if (czyAdresToJaSam(s.ip, s.port, mojPort)) continue;
            wynik.wszystkie++;
            if (wyslijLancuchDoWezla(lancuch, s.ip, s.port, PLIK_WEZLOW, mojPort, PLIK_LANCUCHA, klucz)) {
                wynik.sukcesy++;
            }
        }
        return wynik;
    }
}

MainWindow::MainWindow(const QString& nazwaUzytkownika, QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    ui->labelStatusNasluchu->setText(zKropkaStatusu("#e74c3c", tr("Nieaktywny.")));

    mojaNazwaUzytkownika = nazwaUzytkownika;
    setWindowTitle(tytulOkna(nazwaUzytkownika));

    connect(ui->buttonKop, &QPushButton::clicked, this, &MainWindow::naKopBlok);
    connect(ui->buttonOdswiez, &QPushButton::clicked, this, &MainWindow::naOdswiez);
    connect(ui->buttonWyslij, &QPushButton::clicked, this, &MainWindow::naWyslij);
    connect(ui->buttonOdswiezLancuch, &QPushButton::clicked, this, &MainWindow::naOdswiezLancuch);
    connect(ui->buttonDodajWezel, &QPushButton::clicked, this, &MainWindow::naDodajWezel);
    connect(ui->buttonDodajSeed, &QPushButton::clicked, this, &MainWindow::naDodajSeed);
    connect(ui->buttonUsunWezel, &QPushButton::clicked, this, &MainWindow::naUsunWezel);
    connect(ui->buttonUsunSeed, &QPushButton::clicked, this, &MainWindow::naUsunSeed);
    connect(ui->buttonRozgloscTeraz, &QPushButton::clicked, this, &MainWindow::naRozgloscTeraz);
    connect(ui->buttonNasluchuj, &QPushButton::clicked, this, &MainWindow::naNasluchuj);
    connect(ui->buttonKopWPetli, &QPushButton::clicked, this, &MainWindow::naKopWPetli);
    connect(ui->buttonKopiujKlucz, &QPushButton::clicked, this, &MainWindow::naKopiujKlucz);
    connect(ui->buttonOdswiezOdebrane, &QPushButton::clicked, this, &MainWindow::naOdswiezOdebrane);
    connect(ui->comboZnaniOdbiorcy, QOverload<int>::of(&QComboBox::activated), this, &MainWindow::naWybranoZnanegoOdbiorce);
    connect(ui->buttonHasloPortfela, &QPushButton::clicked, this, &MainWindow::naHasloPortfela);
    connect(ui->buttonWylogujZSieci, &QPushButton::clicked, this, &MainWindow::naWylogujZSieci);
    ui->labelStatusSieci->setText(zKropkaStatusu("#27ae60", tr("Polaczony z siecia.")));
    labelTrybSieci = new QLabel(this);
    labelTrybSieci->setTextFormat(Qt::RichText);
    statusBar()->addPermanentWidget(labelTrybSieci);
    labelTrybSieci->hide();
    connect(this, &MainWindow::kontrolaLancuchaZakonczona, this, &MainWindow::naKontrolaLancuchaZakonczona);
    ui->editKwota->setPlaceholderText(tr("np. 12.5"));
    connect(this, &MainWindow::nasluchGotowy, this, &MainWindow::naNasluchGotowy);
    connect(this, &MainWindow::wezelWykryty, this, &MainWindow::naWezelWykryty);
    connect(this, &MainWindow::rozgloszonoWTle, this, &MainWindow::naRozgloszonoWTle);
    connect(this, &MainWindow::bootstrapZakonczony, this, &MainWindow::naBootstrapZakonczony);
    connect(this, &MainWindow::synchronizacjaTloZakonczona, this, &MainWindow::naSynchronizacjaTloZakonczona);
    connect(this, &MainWindow::lancuchWczytanyWTle, this, &MainWindow::naLancuchWczytanyWTle);
    connect(this, &MainWindow::upnpGotowy, this, &MainWindow::naUpnpGotowy);
    connect(this, &MainWindow::blokWykopanyWTle, this, &MainWindow::naBlokWykopanyWTle);

    idSesji = generujIdSesji();

    // Lista "Ludzie w sieci" (od 0.23).
    {
        unsigned char losowe[16];
        randombytes_buf(losowe, sizeof(losowe));
        static const char* HEX = "0123456789abcdef";
        for (unsigned char b : losowe) { idSesjiObecnosci += HEX[b >> 4]; idSesjiObecnosci += HEX[b & 15]; }
    }
    pokazMnieWSieci = wczytajWidocznoscWSieci() && !mojaNazwaUzytkownika.trimmed().isEmpty();
    ui->checkPokazMnie->setChecked(pokazMnieWSieci.load());
    ui->checkPokazMnie->setToolTip(tr("Inni zobacza Twoj pseudonim i adres portfela, zeby latwo wyslac Ci monety.\n"
                                      "Ta opcja nie pokazuje nikomu Twojego adresu IP."));
    connect(ui->checkPokazMnie, &QCheckBox::toggled, this, &MainWindow::naPokazMnieZmienione);
    ui->checkOglaszajAdres->setChecked(wczytajOglaszanieAdresu());
    ui->checkOglaszajAdres->setToolTip(tr("Inni uzytkownicy dostana Twoj publiczny adres IP i port, zeby mogli laczyc sie z Toba\n"
                                          "takze wtedy, gdy seed nie dziala. Wymaga nasluchu i portu otwartego przez UPnP."));
    connect(ui->checkOglaszajAdres, &QCheckBox::toggled, this, &MainWindow::naOglaszanieZmienione);
    connect(ui->buttonWyslijDoObecnego, &QPushButton::clicked, this, &MainWindow::naWyslijDoObecnego);
    connect(ui->listaObecnych, &QListWidget::itemDoubleClicked, this, &MainWindow::naWyslijDoObecnego);
    connect(this, &MainWindow::listaObecnychGotowa, this, &MainWindow::naListaObecnychGotowa);
    ui->buttonWyslijDoObecnego->setEnabled(false);

    // Plik portfela na pewno tu juz istnieje - main.cpp gwarantuje to (patrz
    // skonfigurujPortfelJesliBrak + sprawdzenie QFile::exists przed
    // utworzeniem tego okna), wiec NIE ma tu (celowo) fallbacku "jak sie nie
    // uda wczytac, wygeneruj losowy" - taki fallback tworzylby portfel bez
    // zadnej znanej uzytkownikowi frazy odzyskiwania.
    // Portfel zaszyfrowany haslem wczytuje sie bez klucza prywatnego (tylkoKluczPubliczny) -
    // haslo jest potrzebne dopiero do podpisania przelewu (naWyslij).
    // Kilka prob (od 0.27): plik bywa chwilowo zablokowany przez antywirus albo kopie zapasowa. Wynik
    // MUSI byc sprawdzony - dawniej byl ignorowany, a program dzialal dalej na przypadkowym kluczu
    // z konstruktora Portfel i kopal nagrody na adres, ktorego nikt nie mial.
    bool portfelWczytany = false;
    for (int proba = 0; proba < 5 && !portfelWczytany; proba++) {
        portfelWczytany = portfel.wczytajZPliku(PLIK_PORTFELA);
        if (!portfelWczytany) QThread::msleep(300);
    }
    if (!portfelWczytany) {
        portfelGotowy = false;
        portfel.wyczyscKluczPrywatny(); // przypadkowy klucz z konstruktora nie moze niczego podpisac
        pokazMnieWSieci = false;
        ui->checkPokazMnie->setChecked(false);
        ui->checkPokazMnie->setEnabled(false);
        ui->buttonKop->setEnabled(false);
        ui->buttonKopWPetli->setEnabled(false);
        ui->buttonWyslij->setEnabled(false);
        QTimer::singleShot(0, this, [this]() {
            QMessageBox::critical(this, tr("Portfel"),
                tr("Nie udalo sie wczytac pliku portfela (moze jest chwilowo zablokowany przez inny program).\n\n"
                   "Kopanie i wysylanie sa wylaczone. Zamknij program i uruchom go ponownie - "
                   "plik portfela nie zostal zmieniony."));
        });
    } else {
        zabezpieczPlikPortfela(PLIK_PORTFELA); // Windows: dostep tylko dla Twojego konta (portfele sprzed 0.27 tez)
    }
    odswiezPrzyciskHasla();
    // Tylko wlasne przelewy (plik moze pochodzic z innego portfela w tym samym folderze).
    for (const Transakcja& t : wczytajPrzelewyOczekujace(PLIK_OCZEKUJACYCH)) {
        if (t.nadawcaKluczPubliczny == portfel.kluczPublicznyHex()) oczekujacePrzelewy.push_back(t);
    }
    lancuch = *wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
    uruchomKontroleLancuchaWTle();

    odswiezPrzeglad();
    odswiezListeLancucha();
    odswiezListeWezlow();
    odswiezListeSeedow();
    odswiezListeOdebranych();

    ostatniaModyfikacjaPliku = QFileInfo(PLIK_LANCUCHA).lastModified().toMSecsSinceEpoch();

    timerOdswiezania = new QTimer(this);
    connect(timerOdswiezania, &QTimer::timeout, this, &MainWindow::naSprawdzZmianyPliku);

    // Synchronizacja z siecia w tle: pierwsza zaraz po starcie, potem co minute.
    timerSynchronizacji = new QTimer(this);
    connect(timerSynchronizacji, &QTimer::timeout, this, &MainWindow::naTimerSynchronizacji);
    timerSynchronizacji->start(60 * 1000);
    QTimer::singleShot(3000, this, &MainWindow::naTimerSynchronizacji);
}

// ===========================================================================
// WYLOGUJ Z SIECI (od 0.30) - jak "Disable network activity" w Bitcoin Core. Program zostaje
// otwarty (saldo i historia z zapisanego lancucha), ale z nikim sie nie laczy: staje nasluch
// (z UPnP), synchronizacja i zgloszenia do seedow, wiec znika tez z listy "Ludzie w sieci".
// Kopanie i wysylanie sa zablokowane - blok wykopany bez sieci zostalby na wlasnym,
// odlaczonym lancuchu. Stan nie jest zapamietywany: po ponownym uruchomieniu program laczy
// sie jak zwykle.
// ===========================================================================

bool MainWindow::czyWylogowanyZSieci()
{
    if (!wylogowanyZSieci) return false;
    statusBar()->showMessage(tr("Jestes wylogowany z sieci. Kliknij \"Zaloguj do sieci\" w zakladce Siec."), 6000);
    return true;
}

void MainWindow::naWylogujZSieci()
{
    if (wylogowanyZSieci) zalogujDoSieci();
    else wylogujZSieci();
}

void MainWindow::wylogujZSieci()
{
    if (kopanieAktywne || jedenBlokWToku) {
        QMessageBox::information(this, tr("Wyloguj z sieci"), tr("Najpierw zatrzymaj kopanie albo wysylanie."));
        return;
    }
    // Nasluch wlasnie sie uruchamia (pole portu wylaczone, a nasluch jeszcze nieaktywny) - poczekaj.
    if (!nasluchAktywny && !ui->editPortNasluchu->isEnabled()) {
        QMessageBox::information(this, tr("Wyloguj z sieci"),
            tr("Poczekaj, az nasluch sie uruchomi, i wyloguj sie dopiero wtedy."));
        return;
    }

    nasluchBylWlaczony = nasluchAktywny;
    if (nasluchAktywny) naNasluchuj(); // zatrzymuje nasluch, wykrywanie w sieci lokalnej, UPnP i adres publiczny

    wylogowanyZSieci = true;
    timerSynchronizacji->stop();
    zatrzymajSynchronizacje = true; // trwajaca synchronizacja konczy sie sama - okno na nia nie czeka

    ui->buttonWylogujZSieci->setText(tr("Zaloguj do sieci"));
    ui->labelStatusSieci->setText(zKropkaStatusu("#e74c3c",
        tr("Wylogowano z sieci. Program z nikim sie nie laczy, a saldo i historia pochodza z zapisanego lancucha.")));
    const QString powod = tr("Wylaczone, bo jestes wylogowany z sieci.");
    for (QPushButton* przycisk : { ui->buttonKop, ui->buttonKopWPetli, ui->buttonWyslij, ui->buttonRozgloscTeraz,
                                   ui->buttonNasluchuj, ui->buttonWyslijDoObecnego }) {
        przycisk->setEnabled(false);
        przycisk->setToolTip(powod);
    }
    ui->editPortNasluchu->setEnabled(false);
    ui->labelStatusWyslij->setText(tr("Wylogowano z sieci - wysylanie jest wylaczone."));
    ui->listaObecnych->clear();
    ui->labelObecni->setText(tr("Wylogowano z sieci - lista niedostepna."));
    labelTrybSieci->setText(zKropkaStatusu("#e74c3c", tr("Offline - wylogowano z sieci")));
    labelTrybSieci->show();
    statusBar()->showMessage(tr("Wylogowano z sieci."), 5000);
}

void MainWindow::zalogujDoSieci()
{
    wylogowanyZSieci = false;
    zatrzymajSynchronizacje = false;

    ui->buttonWylogujZSieci->setText(tr("Wyloguj z sieci"));
    ui->labelStatusSieci->setText(zKropkaStatusu("#27ae60", tr("Polaczony z siecia.")));
    for (QPushButton* przycisk : { ui->buttonKop, ui->buttonKopWPetli, ui->buttonWyslij, ui->buttonRozgloscTeraz,
                                   ui->buttonNasluchuj, ui->buttonWyslijDoObecnego }) {
        przycisk->setToolTip(QString());
    }
    // Kopanie i wysylanie tylko przy wczytanym portfelu (patrz portfelGotowy w konstruktorze).
    ui->buttonKop->setEnabled(portfelGotowy);
    ui->buttonKopWPetli->setEnabled(portfelGotowy);
    ui->buttonWyslij->setEnabled(portfelGotowy);
    ui->buttonRozgloscTeraz->setEnabled(true);
    ui->buttonNasluchuj->setEnabled(true);
    ui->editPortNasluchu->setEnabled(true);
    ui->buttonWyslijDoObecnego->setEnabled(false); // wlaczy sie po odswiezeniu listy "Ludzie w sieci"
    ui->labelStatusWyslij->clear();
    ui->labelObecni->setText(tr("Sprawdzam, kto jest w sieci..."));
    labelTrybSieci->hide();

    timerSynchronizacji->start(60 * 1000);
    QTimer::singleShot(1000, this, &MainWindow::naTimerSynchronizacji);
    statusBar()->showMessage(tr("Zalogowano do sieci."), 5000);

    if (nasluchBylWlaczony) {
        nasluchBylWlaczony = false;
        naNasluchuj(); // przywraca nasluch z portem z pola
    }
}

MainWindow::~MainWindow()
{
    zatrzymajUpnpIPoczekaj(); // usuwa wpis z routera
    zatrzymajKontroleLancucha = true;
    if (watekKontroliLancucha.joinable()) watekKontroliLancucha.join();
    zatrzymajSynchronizacje = true;
    if (watekSynchronizacji.joinable()) watekSynchronizacji.join();
    if (watekObecnosci.joinable()) watekObecnosci.join();
    if (watekOdswiezania.joinable()) watekOdswiezania.join();
    if (watekNasluchu.joinable()) {
        zatrzymajNasluch = true;
        watekNasluchu.join();
    }
    if (watekWykrywania.joinable()) {
        zatrzymajNasluch = true;
        watekWykrywania.join();
    }
    if (watekRozglaszania.joinable()) {
        zatrzymajNasluch = true;
        watekRozglaszania.join();
    }
    if (watekKopania.joinable()) {
        zatrzymajKopanie = true;
        watekKopania.join();
    }
    if (watekJednegoBloku.joinable()) {
        przerwijJedenBlok = true;
        watekJednegoBloku.join();
    }
    zatrzymajSzybkaSynchronizacje();
    for (std::thread& t : watkiTla) {
        if (t.joinable()) t.join();
    }
    delete ui;
}

void MainWindow::uruchomOdswiezanieWTle()
{
    if (!timerOdswiezania->isActive()) timerOdswiezania->start(1000);
}

void MainWindow::zatrzymajOdswiezanieWTleJesliNiepotrzebne()
{
    if (!nasluchAktywny && !kopanieAktywne && !jedenBlokWToku) timerOdswiezania->stop();
}

void MainWindow::odswiezPrzeglad()
{
    sprawdzOczekujacePrzelewy();
    QString kluczHex = QString::fromStdString(portfel.kluczPublicznyHex());
    QString kluczSkrot = kluczHex.left(8) + "..." + kluczHex.right(8);
    ui->labelKlucz->setText(tr("Twoj klucz publiczny:\n") + kluczSkrot);
    ui->labelKlucz->setToolTip(kluczHex + "\n\n" + tr("To klucz publiczny - mozna go bezpiecznie udostepniac."));

    long long saldo = lancuch.obliczSaldo(portfel.kluczPublicznyHex());
    ui->labelSaldo->setText(tr("Saldo: %1 %2")
        .arg(QString::fromStdString(kwotaNaTekst(saldo)))
        .arg(QString::fromStdString(SYMBOL_COINA)));

    ui->labelWysokoscLancucha->setText(tr("Wysokosc lancucha: %1 blokow (lokalnie)").arg(lancuch.iloscBlokow()));

    if (kopanieAktywne) {
        ui->labelStatusKopania->setText(tr("Aktywne kopanie w petli. Wykopano: %1 blokow w tej sesji.").arg(wykopaneWSesji.load()));
    }
}

void MainWindow::odswiezListeLancucha()
{
    ui->listaBlokow->clear();
    std::string mojKlucz = portfel.kluczPublicznyHex();

    const auto& bloki = lancuch.pobierzLancuch();

    // Lista pokazuje tylko OSTATNIE wpisy: jedna pozycja na kazda transakcje calego
    // lancucha (setki tysiecy) przebudowywala sie w watku okna przy kazdej zmianie
    // pliku (ponad 3 s przy 105 tys. pozycji) i okno nie reagowalo. Saldo i lista
    // "Odebrane" licza sie z CALEGO lancucha niezaleznie od tego limitu.
    size_t wszystkichWpisow = 0;
    for (const Blok& b : bloki) wszystkichWpisow += b.transakcje.size();
    if (wszystkichWpisow > MAKS_POZYCJI_LISTY_LANCUCHA) {
        ui->listaBlokow->addItem(tr("Pokazano ostatnie %1 z %2 wpisow lancucha (starsze pominieto)")
                                     .arg(MAKS_POZYCJI_LISTY_LANCUCHA).arg(wszystkichWpisow));
    }

    size_t pokazano = 0;
    for (auto it = bloki.rbegin(); it != bloki.rend() && pokazano < MAKS_POZYCJI_LISTY_LANCUCHA; ++it) {
        const Blok& b = *it;
        for (const Transakcja& t : b.transakcje) {
            if (pokazano++ >= MAKS_POZYCJI_LISTY_LANCUCHA) break;
            QString kwotaStr = QString("%1 %2")
                .arg(QString::fromStdString(kwotaNaTekst(t.kwota)))
                .arg(QString::fromStdString(SYMBOL_COINA));
            QString wpis;

            if (t.nadawcaKluczPubliczny.empty() && t.odbiorcaKluczPubliczny.empty()) {
                wpis = tr("Blok #%1: %2").arg(b.indeks).arg(QString::fromStdString(t.tresc));
            } else if (t.nadawcaKluczPubliczny.empty() && t.odbiorcaKluczPubliczny == mojKlucz) {
                wpis = tr("Blok #%1: NAGRODA ZA KOPANIE  +%2").arg(b.indeks).arg(kwotaStr);
            } else if (t.nadawcaKluczPubliczny.empty()) {
                QString odbiorcaSkrot = QString::fromStdString(t.odbiorcaKluczPubliczny).left(12) + "...";
                wpis = tr("Blok #%1: nagroda dla %2  +%3").arg(b.indeks).arg(odbiorcaSkrot).arg(kwotaStr);
            } else if (t.nadawcaKluczPubliczny == mojKlucz && t.odbiorcaKluczPubliczny == mojKlucz) {
                wpis = tr("Blok #%1: WYSLANO DO SIEBIE  %2").arg(b.indeks).arg(kwotaStr);
            } else if (t.nadawcaKluczPubliczny == mojKlucz) {
                QString odbiorcaSkrot = QString::fromStdString(t.odbiorcaKluczPubliczny).left(12) + "...";
                wpis = tr("Blok #%1: WYSLANO do %2  -%3").arg(b.indeks).arg(odbiorcaSkrot).arg(kwotaStr);
            } else if (t.odbiorcaKluczPubliczny == mojKlucz) {
                QString nadawcaSkrot = QString::fromStdString(t.nadawcaKluczPubliczny).left(12) + "...";
                wpis = tr("Blok #%1: OTRZYMANO od %2  +%3").arg(b.indeks).arg(nadawcaSkrot).arg(kwotaStr);
            } else {
                QString nadawcaSkrot = QString::fromStdString(t.nadawcaKluczPubliczny).left(12) + "...";
                QString odbiorcaSkrot = QString::fromStdString(t.odbiorcaKluczPubliczny).left(12) + "...";
                wpis = tr("Blok #%1: %2 -> %3  %4").arg(b.indeks).arg(nadawcaSkrot).arg(odbiorcaSkrot).arg(kwotaStr);
            }

            ui->listaBlokow->addItem(wpis);
        }
    }
}

void MainWindow::odswiezListeOdebranych()
{
    ui->listaOdebranych->clear();
    std::string mojKlucz = portfel.kluczPublicznyHex();

    const auto& bloki = lancuch.pobierzLancuch();
    for (auto it = bloki.rbegin(); it != bloki.rend(); ++it) {
        const Blok& b = *it;
        for (const Transakcja& t : b.transakcje) {
            // Tylko prawdziwe transakcje OD KOGOS INNEGO do mnie - bez nagrod
            // za kopanie i bez wyslanych do samego siebie.
            bool odKogosInnego = !t.nadawcaKluczPubliczny.empty() && t.nadawcaKluczPubliczny != mojKlucz;
            bool doMnie = t.odbiorcaKluczPubliczny == mojKlucz;

            if (odKogosInnego && doMnie) {
                QString kwotaStr = QString("%1 %2")
                .arg(QString::fromStdString(kwotaNaTekst(t.kwota)))
                .arg(QString::fromStdString(SYMBOL_COINA));
                QString nadawcaSkrot = QString::fromStdString(t.nadawcaKluczPubliczny).left(12) + "...";
                QString wpis = tr("Blok #%1: od %2  +%3").arg(b.indeks).arg(nadawcaSkrot).arg(kwotaStr);
                ui->listaOdebranych->addItem(wpis);
            }
        }
    }

    if (ui->listaOdebranych->count() == 0) {
        ui->listaOdebranych->addItem(tr("Jeszcze nikt Ci nic nie wyslal."));
    }
}

int MainWindow::mojWlasnyPort() const
{
    // Port podajemy innym tylko gdy naprawde nasluchujemy - samo wpisanie liczby
    // w polu nic nie znaczy i inni dodaliby nas jako martwy wezel.
    if (!nasluchAktywny) return -1;
    bool ok = false;
    int port = ui->editPortNasluchu->text().toInt(&ok);
    return ok ? port : -1;
}

void MainWindow::odswiezListeWezlow()
{
    ui->listaWezlow->clear();

    QString wybranyKlucz = ui->comboZnaniOdbiorcy->currentData().toString();
    ui->comboZnaniOdbiorcy->clear();
    ui->comboZnaniOdbiorcy->addItem(tr("-- wklej recznie ponizej --"), QString());

    for (const Wezel& w : wczytajZnaneWezly(PLIK_WEZLOW)) {
        QString adres = QString::fromStdString(w.ip) + ":" + QString::number(w.port);
        QString nazwa = QString::fromStdString(w.nazwaUzytkownika);
        QString opis = nazwa.isEmpty() ? adres : (nazwa + " - " + adres);

        QListWidgetItem* pozycja = new QListWidgetItem(opis);
        pozycja->setData(Qt::UserRole, QString::fromStdString(w.ip));
        pozycja->setData(Qt::UserRole + 1, w.port);
        ui->listaWezlow->addItem(pozycja);

        // Na liste odbiorcow tylko wezly z NASZEJ sieci lokalnej - klucz i nazwe wezla
        // z internetu mogl podac ktokolwiek (np. "Kumpel" z cudzym kluczem).
        if (w.kluczPubliczny.empty() || !czyAdresSieciLokalnej(w.ip)) continue;
        QString klucz = QString::fromStdString(w.kluczPubliczny);
        QString skrot = klucz.left(8) + "..." + klucz.right(8);
        ui->comboZnaniOdbiorcy->addItem(QString("%1 (%2)").arg(opis, skrot), klucz);
    }

    // Osoby widoczne w sieci (od 0.23) - same sie pokazaly; pseudonim z dopiskiem "(siec)".
    {
        std::lock_guard<std::mutex> z(mutexObecnych);
        const std::string mojKlucz = portfel.kluczPublicznyHex();
        for (const ObecnyWezel& w : obecni.widoczni) {
            if (w.kluczPubliczny == mojKlucz) continue;
            QString klucz = QString::fromStdString(w.kluczPubliczny);
            if (ui->comboZnaniOdbiorcy->findData(klucz) >= 0) continue;
            ui->comboZnaniOdbiorcy->addItem(QString("%1 - %2 (%3...)").arg(QString::fromStdString(w.nazwa), tr("siec"), klucz.left(8)), klucz);
        }
    }

    int indeks = ui->comboZnaniOdbiorcy->findData(wybranyKlucz);
    if (indeks >= 0) ui->comboZnaniOdbiorcy->setCurrentIndex(indeks);
}

void MainWindow::odswiezListeSeedow()
{
    ui->listaSeedow->clear();
    for (const Wezel& w : wszystkieSeedy()) {
        QString tekst = QString::fromStdString(w.ip) + ":" + QString::number(w.port);
        if (czyWbudowanySeed(w.ip, w.port)) tekst += " " + tr("(wbudowany)");
        QListWidgetItem* pozycja = new QListWidgetItem(tekst);
        pozycja->setData(Qt::UserRole, QString::fromStdString(w.ip));
        pozycja->setData(Qt::UserRole + 1, w.port);
        ui->listaSeedow->addItem(pozycja);
    }
}

void MainWindow::naUsunWezel()
{
    QListWidgetItem* pozycja = ui->listaWezlow->currentItem();
    if (!pozycja) return;

    std::string ip = pozycja->data(Qt::UserRole).toString().toStdString();
    int port = pozycja->data(Qt::UserRole + 1).toInt();
    usunZnanyWezel(PLIK_WEZLOW, ip, port);
    odswiezListeWezlow();
}

void MainWindow::naUsunSeed()
{
    QListWidgetItem* pozycja = ui->listaSeedow->currentItem();
    if (!pozycja) return;

    std::string ip = pozycja->data(Qt::UserRole).toString().toStdString();
    int port = pozycja->data(Qt::UserRole + 1).toInt();
    if (czyWbudowanySeed(ip, port)) {
        statusBar()->showMessage(
            tr("Wbudowanego seeda nie mozna usunac - to staly punkt wejscia do sieci."), 6000);
        return;
    }
    usunZnanyWezel(PLIK_SEEDOW, ip, port);
    odswiezListeSeedow();
}

void MainWindow::naWybranoZnanegoOdbiorce(int indeks)
{
    QString klucz = ui->comboZnaniOdbiorcy->itemData(indeks).toString();
    if (!klucz.isEmpty()) ui->editOdbiorca->setText(klucz);
}

void MainWindow::naKopBlok()
{
    if (!portfelGotowy) return; // portfel sie nie wczytal - nie kopiemy na przypadkowy adres
    if (jedenBlokWToku) {
        // W trakcie "Kop blok" ten przycisk dziala jako "Przerwij kopanie".
        if (kontekstJednegoBloku == KontekstKopBlok) {
            przerwijJedenBlok = true;
            ui->buttonKop->setEnabled(false);
            ui->buttonKop->setText(tr("Przerywanie..."));
        }
        return;
    }
    if (kopanieAktywne) return; // "Kop w petli" juz kopie
    if (czyWylogowanyZSieci()) return;
    uruchomJedenBlokWTle(KontekstKopBlok, {});
}

void MainWindow::uruchomJedenBlokWTle(int kontekst, const std::vector<Transakcja>& transakcje)
{
    if (watekJednegoBloku.joinable()) watekJednegoBloku.join(); // poprzedni juz sie skonczyl (sygnal przyszedl)
    przerwijJedenBlok = false;
    jedenBlokWToku = true;
    kontekstJednegoBloku = kontekst;

    ui->buttonKopWPetli->setEnabled(false);
    if (kontekst == KontekstKopBlok) {
        ui->buttonKop->setText(tr("Przerwij kopanie"));
        ui->buttonWyslij->setEnabled(false);
        ui->labelStatusKopania->setText(tr("Kopie blok (srednio ok. 1 minuty)..."));
    } else {
        ui->buttonKop->setEnabled(false);
        ui->buttonWyslij->setText(tr("Przerwij wysylanie"));
        ui->labelStatusWyslij->setText(tr("Kopie blok z przelewem (srednio ok. 1 minuty)..."));
    }

    przelewyJednegoBloku = (kontekst == KontekstWyslij) ? transakcje : std::vector<Transakcja>{};
    const std::string klucz = portfel.kluczPublicznyHex(); // kopia dla watku - nie siegamy do GUI z tla
    watekJednegoBloku = std::thread([this, klucz, transakcje, kontekst]() {
        // Do bloku dokladamy tez wlasne przelewy, ktore wypadly z lancucha (osierocony blok).
        std::vector<Transakcja> wszystkie = transakcje;
        for (const Transakcja& p : przelewyDoDolaczenia()) {
            if (wszystkie.size() + 1 >= MAKS_TRANSAKCJI_W_BLOKU) break; // miejsce na nagrode
            bool juzJest = false;
            for (const Transakcja& t : transakcje) {
                if (t.id == p.id && t.nadawcaKluczPubliczny == p.nadawcaKluczPubliczny) { juzJest = true; break; }
            }
            if (!juzJest) wszystkie.push_back(p);
        }
        WynikKopania wynik = wykopBlok(klucz, PLIK_LANCUCHA, wszystkie,
                                       [this]() { return przerwijJedenBlok.load(); });
        // Gdyby to dolozone przelewy psuly blok (saldo) - jeszcze raz tylko z tym, o co prosil uzytkownik.
        if (wynik == WynikKopania::TransakcjaNiemozliwa && wszystkie.size() != transakcje.size())
            wynik = wykopBlok(klucz, PLIK_LANCUCHA, transakcje, [this]() { return przerwijJedenBlok.load(); });
        emit blokWykopanyWTle((int)wynik, kontekst);
    });
    uruchomOdswiezanieWTle(); // bloki z sieci w trakcie kopania od razu widac w oknie
    uruchomSzybkaSynchronizacje();
}

void MainWindow::naBlokWykopanyWTle(int wynik, int kontekst)
{
    if (watekJednegoBloku.joinable()) watekJednegoBloku.join();
    jedenBlokWToku = false;
    if (!kopanieAktywne) zatrzymajSzybkaSynchronizacje();
    lancuch = *wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);

    // Od 0.32 nasz przelew leci tez do innych wezlow, wiec ktos moze zdazyc wlozyc go do swojego bloku, zanim
    // wykopiemy wlasny: kopanie konczy sie wtedy "przelew niemozliwy" (bo juz jest w lancuchu) - to NIE blad.
    bool wykopanyPrzezInnych = false;
    if (kontekst == KontekstWyslij && (WynikKopania)wynik == WynikKopania::TransakcjaNiemozliwa && !przelewyJednegoBloku.empty()) {
        wykopanyPrzezInnych = true;
        for (const Transakcja& p : przelewyJednegoBloku) {
            if (potwierdzeniaPrzelewu(lancuch, p) == 0) { wykopanyPrzezInnych = false; break; }
        }
    }

    // Przelew trafil do bloku - od teraz pilnujemy go, az bedzie potwierdzony.
    if (kontekst == KontekstWyslij && ((WynikKopania)wynik == WynikKopania::Wykopano || wykopanyPrzezInnych))
        zapamietajPrzelewy(przelewyJednegoBloku);
    przelewyJednegoBloku.clear();
    odswiezPrzeglad();
    odswiezListeLancucha();
    odswiezListeOdebranych();
    ui->buttonKopWPetli->setEnabled(true);

    const WynikKopania w = (WynikKopania)wynik;
    const bool wykopano = (w == WynikKopania::Wykopano);

    if (kontekst == KontekstKopBlok) {
        if (wykopano) {
            ui->labelStatusKopania->setText(tr("Wykopano blok #%1.").arg(lancuch.iloscBlokow() - 1));
            ui->buttonKop->setText(tr("Rozglaszanie..."));
            ui->buttonKop->setEnabled(false);
            ui->buttonWyslij->setEnabled(true);
            uruchomRozgloszenieWTle(KontekstKopBlok); // przycisk wraca do "Kop blok" po rozgloszeniu
        } else {
            ui->labelStatusKopania->setText(w == WynikKopania::Przerwano
                ? tr("Kopanie przerwane.")
                : tr("Nie udalo sie zapisac lancucha na dysk."));
            ui->buttonKop->setText(tr("Kop blok"));
            ui->buttonKop->setEnabled(true);
            ui->buttonWyslij->setEnabled(true);
        }
    } else {
        ui->buttonKop->setEnabled(true);
        ui->buttonWyslij->setText(tr("Wyslij"));
        if (wykopano) {
            ui->buttonWyslij->setEnabled(false); // wraca po rozgloszeniu (naRozgloszonoWTle)
            ui->labelStatusWyslij->setText(tr("Przelew zapisany w bloku. Rozglaszanie do sieci..."));
            uruchomRozgloszenieWTle(KontekstWyslij);
        } else {
            ui->buttonWyslij->setEnabled(true);
            if (wykopanyPrzezInnych) {
                ui->labelStatusWyslij->setText(tr("Przelew zapisany w lancuchu - blok z nim wykopal inny wezel."));
            } else if (w == WynikKopania::TransakcjaNiemozliwa) {
                ui->labelStatusWyslij->setText(
                    tr("Przelew NIE zostal wyslany - za malo srodkow (saldo zmienilo sie w miedzyczasie)."));
            } else if (w == WynikKopania::Przerwano) {
                ui->labelStatusWyslij->setText(tr("Przelew NIE zostal wyslany (przerwano)."));
            } else {
                ui->labelStatusWyslij->setText(tr("Nie udalo sie zapisac lancucha na dysk."));
            }
        }
    }
    zatrzymajOdswiezanieWTleJesliNiepotrzebne();
}

void MainWindow::naOdswiez()
{
    lancuch = *wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
    odswiezPrzeglad();
    odswiezListeLancucha();
    odswiezListeOdebranych();

    ui->buttonOdswiez->setText(tr("Odswiezono!"));
    QTimer::singleShot(1000, this, [this]() {
        ui->buttonOdswiez->setText(tr("Odswiez"));
    });
}

void MainWindow::naWyslij()
{
    if (!portfelGotowy) return; // portfel sie nie wczytal
    if (jedenBlokWToku) {
        // W trakcie wysylania ten przycisk dziala jako "Przerwij wysylanie".
        if (kontekstJednegoBloku == KontekstWyslij) {
            przerwijJedenBlok = true;
            ui->buttonWyslij->setEnabled(false);
        }
        return;
    }
    if (kopanieAktywne) return; // przycisk i tak jest wtedy wylaczony
    if (czyWylogowanyZSieci()) return;

    // Klucz zawsze malymi literami i bez spacji z kopiowania - ten sam klucz zapisany
    // WIELKIMI literami bylby dla sieci innym "adresem" (monety niewidoczne dla odbiorcy).
    std::string odbiorca = ui->editOdbiorca->text().trimmed().toLower().toStdString();

    if (!czyPoprawnyKluczPubliczny(odbiorca)) {
        ui->labelStatusWyslij->setText(tr("Niepoprawny format klucza publicznego odbiorcy."));
        return;
    }
    // Poprawny format to jeszcze nie prawdziwy adres: literowka w srodku daje ciag, ktory w ok. 95%
    // przypadkow nie jest kluczem zadnego portfela - monety wyslane na taki adres przepadlyby na zawsze.
    if (!czyAdresNaKrzywej(odbiorca)) {
        ui->labelStatusWyslij->setText(
            tr("To nie wyglada na prawdziwy adres portfela (zla literowka?). Skopiuj adres jeszcze raz od odbiorcy."));
        return;
    }

    bool ok = false;
    long long kwota = tekstNaKwote(ui->editKwota->text().toStdString(), ok);
    if (!ok || kwota <= 0) {
        ui->labelStatusWyslij->setText(tr("Niepoprawna kwota (np. 12.5, max 8 miejsc po przecinku)."));
        return;
    }
    if (kwota < MIN_KWOTA_PRZELEWU) {
        ui->labelStatusWyslij->setText(tr("Za mala kwota - minimalny przelew to %1 %2.")
            .arg(QString::fromStdString(kwotaNaTekst(MIN_KWOTA_PRZELEWU)))
            .arg(QString::fromStdString(SYMBOL_COINA)));
        return;
    }

    long long saldo = lancuch.obliczSaldo(portfel.kluczPublicznyHex());
    if (kwota > saldo) {
        ui->labelStatusWyslij->setText(
            tr("Za malo srodkow - masz %1 %2.")
                .arg(QString::fromStdString(kwotaNaTekst(saldo)))
                .arg(QString::fromStdString(SYMBOL_COINA)));
        return;
    }

    // PELNY adres w grupach po 8 znakow (od 0.27). Dawny skrot "8...8" nie pokazywal 48 srodkowych znakow,
    // wiec podmiana adresu w schowku, zgodna na poczatku i na koncu, przechodzila niezauwazona.
    QString odbiorcaPelny;
    for (int i = 0; i < 64; i += 8) {
        odbiorcaPelny += QString::fromStdString(odbiorca.substr((size_t)i, 8));
        if (i == 24) odbiorcaPelny += "\n";
        else if (i < 56) odbiorcaPelny += " ";
    }
    // Pseudonim odbiorcy, jesli ten adres jest na liscie "Ludzie w sieci" - zeby bylo widac, KOMU naprawde idzie przelew.
    QString kto;
    {
        std::lock_guard<std::mutex> z(mutexObecnych);
        for (const ObecnyWezel& w : obecni.widoczni) {
            if (w.kluczPubliczny == odbiorca) { kto = QString::fromStdString(w.nazwa); break; }
        }
    }
    const QString linijkaKto = kto.isEmpty()
        ? tr("(odbiorca spoza listy \"Ludzie w sieci\" - upewnij sie, ze ten adres jest od niego)")
        : tr("(na liscie \"Ludzie w sieci\" ten adres nalezy do: %1)").arg(kto);
    QMessageBox::StandardButton potwierdzenie = QMessageBox::question(this, tr("Potwierdz wyslanie"),
        tr("Na pewno wyslac %1 %2 na adres:\n\n%3\n\n%4\n\nPorownaj CALY adres z tym od odbiorcy. "
           "Transakcji w blockchainie NIE da sie cofnac.")
            .arg(QString::fromStdString(kwotaNaTekst(kwota)))
            .arg(QString::fromStdString(SYMBOL_COINA))
            .arg(odbiorcaPelny)
            .arg(linijkaKto),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (potwierdzenie != QMessageBox::Yes) return;

    // Portfel z haslem: klucz prywatny odszyfrowujemy TYLKO na czas podpisu, w kopii,
    // ktora kasuje go z pamieci przy wyjsciu z tej funkcji (~Portfel).
    Portfel podpisujacy = portfel;
    if (portfel.tylkoKluczPubliczny) {
        if (!odszyfrujPortfelHaslem(podpisujacy, tr("Podaj haslo portfela, zeby podpisac przelew:"))) return;
        if (podpisujacy.kluczPublicznyHex() != portfel.kluczPublicznyHex()) {
            ui->labelStatusWyslij->setText(tr("Plik portfela zmienil sie od uruchomienia programu - uruchom program ponownie."));
            return;
        }
    }
    Transakcja t(podpisujacy, odbiorca, kwota);

    ui->editOdbiorca->clear();
    ui->editKwota->clear();

    // Od 0.32: przelew od razu trafia tez do poczekalni tego programu i leci do znanych wezlow i seedow. Kopiacy
    // z nowszym programem (albo seed) wlozy go do swojego bloku, wiec nie czekamy tylko na wlasny blok. Starsze
    // wezly nie znaja tej wiadomosci - nic sie im nie dzieje.
    {
        std::vector<Wezel> cele = wszystkieSeedy();
        for (const Wezel& w : ostatnieWezly(wczytajZnaneWezly(PLIK_WEZLOW), MAKS_WEZLOW_ROZGLOSZENIA)) cele.push_back(w);
        const int mojPortDoPrzelewu = mojWlasnyPort();
        watkiTla.emplace_back([this, t, cele, mojPortDoPrzelewu]() {
            dodajDoLokalnejPoczekalni(t, PLIK_LANCUCHA);
            std::set<std::string> bylo;
            for (const Wezel& w : cele) {
                if (zatrzymajSynchronizacje.load()) break;
                if (!bylo.insert(w.ip + ":" + std::to_string(w.port)).second) continue;
                rozeslijPrzelew(t, { w }, mojPortDoPrzelewu);
            }
        });
    }

    // Przelew trafia do lancucha razem z nowym blokiem, ktory kopiemy w tle. Jesli w
    // trakcie siec dopisze cudzy blok, kopanie zaczyna sie od nowa - z tym samym przelewem.
    uruchomJedenBlokWTle(KontekstWyslij, { t });
}

void MainWindow::naOdswiezLancuch()
{
    lancuch = *wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
    odswiezListeLancucha();
    odswiezPrzeglad();
    odswiezListeOdebranych();

    ui->buttonOdswiezLancuch->setText(tr("Odswiezono!"));
    QTimer::singleShot(1000, this, [this]() {
        ui->buttonOdswiezLancuch->setText(tr("Odswiez"));
    });
}

void MainWindow::naDodajWezel()
{
    std::string ip = ui->editIpWezla->text().toStdString();
    bool ok = false;
    int port = ui->editPortWezla->text().toInt(&ok);
    if (ip.empty() || !ok || port <= 0 || port > 65535) return;

    dodajZnanyWezel(PLIK_WEZLOW, ip, port);
    ui->editIpWezla->clear();
    ui->editPortWezla->clear();
    odswiezListeWezlow();
}

void MainWindow::naDodajSeed()
{
    std::string ip = ui->editIpSeeda->text().toStdString();
    bool ok = false;
    int port = ui->editPortSeeda->text().toInt(&ok);
    if (ip.empty() || !ok || port <= 0 || port > 65535) return;

    dodajZnanyWezel(PLIK_SEEDOW, ip, port);
    ui->editIpSeeda->clear();
    ui->editPortSeeda->clear();
    odswiezListeSeedow();

    // Jesli akurat nie mamy zadnych znanych wezlow, od razu probuj dobootstrapowac
    // sie z tego nowo dodanego seeda, zamiast czekac az user sam zrestartuje nasluch.
    uruchomBootstrapZSeedowWTle();
}

void MainWindow::naRozgloscTeraz()
{
    if (czyWylogowanyZSieci()) return;
    ui->buttonRozgloscTeraz->setEnabled(false);
    ui->buttonRozgloscTeraz->setText(tr("Rozglaszanie..."));
    uruchomRozgloszenieWTle(KontekstRozgloscTeraz);
}

void MainWindow::naNasluchuj()
{
    if (!nasluchAktywny) {
        if (czyWylogowanyZSieci()) return;
        bool ok = false;
        int port = ui->editPortNasluchu->text().toInt(&ok);
        if (!ok || port <= 0 || port > 65535) {
            ui->labelStatusNasluchu->setText(zKropkaStatusu("#e74c3c", tr("Niepoprawny port.")));
            return;
        }

        ui->editPortNasluchu->setEnabled(false);
        ui->buttonNasluchuj->setEnabled(false);
        ui->labelStatusNasluchu->setText(zKropkaStatusu("#f39c12", tr("Uruchamianie nasluchu na porcie %1...").arg(port)));

        zatrzymajNasluch = false;
        std::string mojKluczDlaNasluchu = portfel.kluczPublicznyHex();
        watekNasluchu = std::thread([this, port, mojKluczDlaNasluchu]() {
            Blockchain lokalny;
            wczytajLancuch(lokalny, PLIK_LANCUCHA);
            nasluchujIPrzyjmujLancuchyWPetli(lokalny, port, PLIK_LANCUCHA, PLIK_WEZLOW,
                [this]() { return zatrzymajNasluch.load(); },
                [this, port](bool sukces) { emit nasluchGotowy(sukces, port); },
                mojKluczDlaNasluchu);
        });
    } else {
        ui->buttonNasluchuj->setEnabled(false);
        ui->buttonNasluchuj->setText(tr("Zatrzymywanie..."));
        QApplication::processEvents();

        zatrzymajNasluch = true;
        watekNasluchu.join();
        if (watekWykrywania.joinable()) watekWykrywania.join();
        if (watekRozglaszania.joinable()) watekRozglaszania.join();
        zatrzymajUpnpIPoczekaj();
        ui->labelStatusUpnp->clear();

        nasluchAktywny = false;
        adresZUpnp.clear();
        zaktualizujOglaszanie();
        zatrzymajOdswiezanieWTleJesliNiepotrzebne();

        ui->editPortNasluchu->setEnabled(true);
        ui->buttonNasluchuj->setText(tr("Nasluchuj"));
        ui->buttonNasluchuj->setEnabled(true);
        ui->labelStatusNasluchu->setText(zKropkaStatusu("#e74c3c", tr("Nieaktywny.")));
    }
}

void MainWindow::naNasluchGotowy(bool sukces, int port)
{
    if (sukces) {
        nasluchAktywny = true;
        ui->buttonNasluchuj->setText(tr("Zatrzymaj nasluch"));
        ui->buttonNasluchuj->setEnabled(true);
        ui->labelStatusNasluchu->setText(zKropkaStatusu("#27ae60", tr("Nasluch aktywny na porcie %1.").arg(port)));
        uruchomOdswiezanieWTle();

        if (wyczyscWlasneWezly(PLIK_WEZLOW, port) > 0) odswiezListeWezlow();
        uruchomBootstrapZSeedowWTle();
        uruchomUpnp(port);

        watekWykrywania = std::thread([this, port]() {
            nasluchujObecnosciWPetli(port, idSesji, PLIK_WEZLOW,
                [this]() { return zatrzymajNasluch.load(); },
                [this](const std::string& ip, int p) {
                    emit wezelWykryty(QString::fromStdString(ip), p);
                });
        });

        std::string mojKlucz = portfel.kluczPublicznyHex();
        std::string mojaNazwa = mojaNazwaUzytkownika.toStdString();
        watekRozglaszania = std::thread([this, port, mojKlucz, mojaNazwa]() {
            while (!zatrzymajNasluch.load()) {
                // Pseudonim i adres portfela rozglaszamy w sieci lokalnej TYLKO przy zaznaczonym "Pokaz mnie w sieci"
                // (od 0.27; dawniej zawsze, bez wzgledu na to ustawienie). Sam port nasluchu nadal jest rozglaszany,
                // zeby komputery w domu znajdowaly sie nawzajem.
                const bool pokaz = pokazMnieWSieci.load();
                rozgloszObecnoscWSieciLokalnej(port, idSesji, pokaz ? mojKlucz : std::string(), pokaz ? mojaNazwa : std::string());
                for (int i = 0; i < 50 && !zatrzymajNasluch.load(); i++) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }
        });
    } else {
        if (watekNasluchu.joinable()) watekNasluchu.join();
        nasluchAktywny = false;
        ui->editPortNasluchu->setEnabled(true);
        ui->buttonNasluchuj->setText(tr("Nasluchuj"));
        ui->buttonNasluchuj->setEnabled(true);
        ui->labelStatusNasluchu->setText(zKropkaStatusu("#e74c3c",
            tr("BLAD: nie udalo sie nasluchiwac na porcie %1 (port juz zajety?).").arg(port)));
    }
}

void MainWindow::zatrzymajUpnpIPoczekaj()
{
    zatrzymajUpnp = true;
    if (watekUpnp.joinable()) watekUpnp.join();
}

void MainWindow::uruchomUpnp(int port)
{
    zatrzymajUpnpIPoczekaj();
    zatrzymajUpnp = false;
    portUpnp = port;
    ui->labelStatusUpnp->setText(zKropkaStatusu("#f39c12", tr("UPnP: szukam routera...")));
    adresZUpnp.clear();
    zaktualizujOglaszanie();

    watekUpnp = std::thread([this, port]() {
        const std::string opis = "EuropaJoveCoin";
        WynikUpnp w = otworzPortUpnp(port, opis, [this]() { return zatrzymajUpnp.load(); });
        if (!zatrzymajUpnp.load()) {
            emit upnpGotowy(w.znalezionoRouter, w.sukces,
                            QString::fromStdString(w.adresZewnetrzny), w.adresZewnetrznyPrywatny);
        }
        if (!w.sukces) return;

        // Trzymamy wpis do zatrzymania nasluchu: odnawiamy go (tylko gdy router dal ograniczona
        // dzierzawe), a na koncu usuwamy, zeby nie zostawiac otwartego portu po zamknieciu programu.
        int sekundOdOdnowienia = 0;
        while (!zatrzymajUpnp.load()) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            if (w.dzierzawaSekund > 0 && ++sekundOdOdnowienia >= 1800) {
                odnowPortUpnp(port, opis);
                sekundOdOdnowienia = 0;
            }
        }
        zamknijPortUpnp(port);
    });
}

void MainWindow::naUpnpGotowy(bool znalezionoRouter, bool sukces, QString adresZewnetrzny, bool adresPrywatny)
{
    // Wynik mogl dojsc juz po zatrzymaniu nasluchu - wtedy nic nie pokazujemy.
    if (!nasluchAktywny) return;

    if (sukces && adresPrywatny) {
        ui->labelStatusUpnp->setText(zKropkaStatusu("#f39c12",
            tr("UPnP: port otwarty w routerze, ale router ma adres %1 (CGNAT operatora) - z internetu nikt sie nie polaczy.")
                .arg(adresZewnetrzny)));
    } else if (sukces && !adresZewnetrzny.isEmpty()) {
        ui->labelStatusUpnp->setText(zKropkaStatusu("#27ae60",
            tr("UPnP: port %1 otwarty w routerze automatycznie (adres z internetu: %2).")
                .arg(portUpnp).arg(adresZewnetrzny)));
    } else if (sukces) {
        ui->labelStatusUpnp->setText(zKropkaStatusu("#27ae60",
            tr("UPnP: port %1 otwarty w routerze automatycznie.").arg(portUpnp)));
    } else if (!znalezionoRouter) {
        ui->labelStatusUpnp->setText(zKropkaStatusu("#f39c12",
            tr("UPnP: router nie odpowiada na UPnP (wylaczony lub zablokowany) - port %1 trzeba otworzyc recznie w routerze.")
                .arg(portUpnp)));
    } else {
        ui->labelStatusUpnp->setText(zKropkaStatusu("#f39c12",
            tr("UPnP: router odmowil otwarcia portu %1.").arg(portUpnp)));
    }

    // Od 0.28: adres do ogloszenia tylko, gdy port jest otwarty, a adres naprawde publiczny.
    const std::string adres = adresZewnetrzny.toStdString();
    if (sukces && !adresPrywatny && czyAdresWezlaDoWymiany(adres, portUpnp, "")) {
        adresZUpnp = adres;
    } else {
        adresZUpnp.clear();
    }
    zaktualizujOglaszanie();
}

void MainWindow::zaktualizujOglaszanie()
{
    const bool zgoda = ui->checkOglaszajAdres->isChecked();
    const int port = mojWlasnyPort();
    const bool znamy = port > 0 && !adresZUpnp.empty();
    // Adres ustawiamy zawsze (program ma rozpoznawac sam siebie), a innym podajemy go tylko za zgoda.
    ustawMojAdresPubliczny(znamy ? adresZUpnp : std::string(), znamy ? port : 0, zgoda);
    if (znamy && wyczyscWlasneWezly(PLIK_WEZLOW, port) > 0) odswiezListeWezlow();

    if (!zgoda) {
        ui->labelStatusOglaszania->clear();
    } else if (znamy) {
        ui->labelStatusOglaszania->setText(zKropkaStatusu("#27ae60",
            tr("Oglaszam adres %1:%2 - inni dostaja go przy synchronizacji.")
                .arg(QString::fromStdString(adresZUpnp)).arg(port)));
        naTimerSynchronizacji(); // seed ma poznac adres od razu, nie dopiero za minute
    } else {
        ui->labelStatusOglaszania->setText(zKropkaStatusu("#f39c12",
            tr("Jeszcze nie oglaszam - potrzebny jest wlaczony nasluch i port otwarty przez UPnP.")));
    }
}

void MainWindow::naOglaszanieZmienione(bool zaznaczone)
{
    zapiszOglaszanieAdresu(zaznaczone);
    zaktualizujOglaszanie();
}

void MainWindow::naWezelWykryty(QString ip, int port)
{
    odswiezListeWezlow();
    ui->labelStatusNasluchu->setText(
        tr("Wykryto nowy wezel w sieci: %1:%2").arg(ip).arg(port));
}

void MainWindow::uruchomRozgloszenieWTle(int kontekst)
{
    Blockchain kopiaLancucha = lancuch;
    int mojPort = mojWlasnyPort();
    std::string mojKlucz = portfel.kluczPublicznyHex(); // kopia dla watku - nie siegamy do GUI z tla
    if (wylogowanyZSieci) { // offline: nic nie wysylamy, a przyciski maja wrocic do normy
        QTimer::singleShot(0, this, [this, kontekst]() { emit rozgloszonoWTle(0, 0, kontekst); });
        return;
    }
    watkiTla.emplace_back([this, kopiaLancucha, mojPort, mojKlucz, kontekst]() {
        WynikRozgloszenia wynik = rozglosDoWezlowISeedow(kopiaLancucha, mojPort, mojKlucz);
        emit rozgloszonoWTle(wynik.sukcesy, wynik.wszystkie, kontekst);
    });
}

void MainWindow::uruchomBootstrapZSeedowWTle()
{
    if (wylogowanyZSieci) return;
    // Seedy probujemy ZAWSZE przy starcie nasluchu - nie tylko gdy lista znanych
    // wezlow jest pusta. Znane wezly moga byc wszystkie nieaktywne (stary wezly.dat).
    std::vector<Wezel> seedy = wszystkieSeedy();
    if (seedy.empty()) return;

    Blockchain kopiaLancucha = lancuch;
    int mojPort = mojWlasnyPort();
    std::string mojKlucz = portfel.kluczPublicznyHex();
    watkiTla.emplace_back([this, kopiaLancucha, mojPort, mojKlucz, seedy]() {
        for (const auto& s : seedy) {
            wyslijLancuchDoWezla(kopiaLancucha, s.ip, s.port, PLIK_WEZLOW, mojPort, PLIK_LANCUCHA, mojKlucz);
        }
        emit bootstrapZakonczony();
    });
}

void MainWindow::naBootstrapZakonczony()
{
    odswiezListeWezlow();
}

void MainWindow::naRozgloszonoWTle(int sukcesy, int wszystkie, int kontekst)
{
    switch (kontekst) {
    case KontekstWyslij:
        // W czasie rozglaszania mozna bylo wlaczyc "Kop w petli" - wtedy przycisk zostaje wylaczony.
        ui->buttonWyslij->setEnabled(!kopanieAktywne && !jedenBlokWToku);
        if (wszystkie == 0) {
            ui->labelStatusWyslij->setText(
                tr("Transakcja zapisana lokalnie. Brak znanych wezlow - dodaj wezel w zakladce Siec, "
                   "zeby odbiorca ja zobaczyl."));
        } else if (sukcesy == 0) {
            ui->labelStatusWyslij->setText(
                tr("Transakcja zapisana lokalnie, ale rozgloszenie NIE powiodlo sie do zadnego "
                   "z %1 znanych wezlow (offline?). Sprobuj \"Rozglos teraz\" w zakladce Siec.")
                    .arg(wszystkie));
        } else {
            ui->labelStatusWyslij->setText(
                tr("Transakcja wyslana i zapisana. Rozgloszono do %1/%2 wezlow.")
                    .arg(sukcesy).arg(wszystkie) + " "
                + tr("Program pilnuje przelewu, az przykryje go %1 blokow - jesli jego blok przegra "
                     "z cudzym, przelew trafi do kolejnego wykopanego bloku.").arg(PRZELEW_POTWIERDZONY_PO));
        }
        break;
    case KontekstKopBlok:
        if (!jedenBlokWToku) {
            ui->buttonKop->setText(tr("Kop blok"));
            ui->buttonKop->setEnabled(!kopanieAktywne);
        }
        break;
    case KontekstRozgloscTeraz: {
        QString tekst = (wszystkie == 0)
            ? tr("Brak znanych wezlow!")
            : tr("Rozgloszono: %1/%2").arg(sukcesy).arg(wszystkie);
        ui->buttonRozgloscTeraz->setText(tekst);
        ui->buttonRozgloscTeraz->setEnabled(true);
        QTimer::singleShot(2000, this, [this]() {
            ui->buttonRozgloscTeraz->setText(tr("Rozglos teraz"));
        });
        break;
    }
    }
}

void MainWindow::naKopWPetli()
{
    if (!portfelGotowy) return; // portfel sie nie wczytal - nie kopiemy na przypadkowy adres
    if (!kopanieAktywne) {
        if (jedenBlokWToku) return; // trwa "Kop blok" albo przelew - przycisk i tak jest wtedy wylaczony
        zatrzymajKopanie = false;
        wykopaneWSesji = 0;
        int mojPort = mojWlasnyPort();
        const std::string klucz = portfel.kluczPublicznyHex(); // kopia dla watku
        watekKopania = std::thread([this, mojPort, klucz]() {
            while (!zatrzymajKopanie.load()) {
                Blockchain poBloku;
                // Wlasne przelewy, ktore wypadly z lancucha (osierocony blok), wracaja do bloku.
                const std::vector<Transakcja> dodatkowe = przelewyDoDolaczenia();
                WynikKopania wynik = wykopBlok(klucz, PLIK_LANCUCHA, dodatkowe,
                                               [this]() { return zatrzymajKopanie.load(); }, &poBloku);
                if (wynik == WynikKopania::TransakcjaNiemozliwa) // saldo zmienilo sie w miedzyczasie
                    wynik = wykopBlok(klucz, PLIK_LANCUCHA, {},
                                      [this]() { return zatrzymajKopanie.load(); }, &poBloku);
                if (wynik == WynikKopania::Wykopano) {
                    wykopaneWSesji++;
                    // Blok powstaje srednio co minute, wiec stac nas na rozeslanie go od razu
                    // do znanych wezlow I seedow - im szybciej siec go pozna, tym mniejsza
                    // szansa, ze ktos w tym czasie wykopie konkurencyjny blok.
                    rozglosDoWezlowISeedow(poBloku, mojPort, klucz);
                } else if (wynik == WynikKopania::BladZapisu) {
                    // Np. pelny dysk - nie mielimy procesora w kolko; sprobujemy za chwile.
                    for (int i = 0; i < 50 && !zatrzymajKopanie.load(); i++)
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            }
        });

        kopanieAktywne = true;
        uruchomSzybkaSynchronizacje();

        const QString powodBlokady =
            tr("Wylaczone podczas 'Kop w petli' - dwa watki nie moga naraz zapisywac\n"
               "lancucha, zeby nic nie zgubic. Zatrzymaj kopanie w petli, zeby odblokowac.");

        ui->buttonKop->setEnabled(false);
        ui->buttonKop->setToolTip(powodBlokady);
        ui->buttonWyslij->setEnabled(false);
        ui->buttonWyslij->setToolTip(powodBlokady);
        ui->labelStatusWyslij->setText(
            tr("Wysylanie wylaczone dopoki trwa 'Kop w petli' (zakladka Przeglad) - zatrzymaj je najpierw."));

        ui->buttonKopWPetli->setText(tr("Zatrzymaj kopanie"));
        ui->labelStatusKopania->setText(tr("Aktywne kopanie w petli. Wykopano: %1 blokow w tej sesji.").arg(0));
        uruchomOdswiezanieWTle();
    } else {
        ui->buttonKopWPetli->setEnabled(false);
        ui->buttonKopWPetli->setText(tr("Zatrzymywanie..."));
        QApplication::processEvents();

        zatrzymajKopanie = true;
        watekKopania.join();
        zatrzymajSzybkaSynchronizacje();

        kopanieAktywne = false;
        zatrzymajOdswiezanieWTleJesliNiepotrzebne();

        ui->buttonKop->setEnabled(true);
        ui->buttonKop->setToolTip("");
        ui->buttonWyslij->setEnabled(true);
        ui->buttonWyslij->setToolTip("");
        ui->labelStatusWyslij->setText("");

        ui->buttonKopWPetli->setText(tr("Kop w petli"));
        ui->buttonKopWPetli->setEnabled(true);
        ui->labelStatusKopania->setText(tr("Nieaktywne."));
        naOdswiezLancuch();
    }
}

std::vector<Transakcja> MainWindow::przelewyDoDolaczenia()
{
    std::vector<Transakcja> kopia;
    {
        std::lock_guard<std::mutex> z(mutexOczekujacych);
        kopia = oczekujacePrzelewy;
    }
    // Od 0.31: przelewy innych osob (np. z telefonu, ktory sam nie kopie) czekaja w poczekalni, a kopiacy wklada je
    // do swojego bloku. Od 0.32 poczekalnia jest u KAZDEGO wezla (nie tylko na seedach): ta tutaj dostaje przelewy,
    // ktore ktos wyslal wprost do nas, i te pobrane od znanych wezlow przy synchronizacji. Tuz przed kopaniem
    // dociagamy jeszcze od seedow (bez czekania na cykl). Wezel starszy (bez poczekalni) - po prostu nic od niego.
    // Kazdy przelew ma sprawdzony format i podpis, a przelewyDoPonownegoDolaczenia odrzuca te, na ktore brakuje
    // srodkow albo ktore juz sa w lancuchu.
    for (const Wezel& s : wszystkieSeedy()) pobierzPrzelewyOdWezla(s.ip, s.port, PLIK_LANCUCHA);
    for (const Transakcja& t : przelewyZLokalnejPoczekalni(PLIK_LANCUCHA)) {
        bool juzJest = false;
        for (const Transakcja& k : kopia) {
            if (k.id == t.id && k.nadawcaKluczPubliczny == t.nadawcaKluczPubliczny) { juzJest = true; break; }
        }
        if (!juzJest) kopia.push_back(t);
    }
    if (kopia.empty()) return {};
    return przelewyDoPonownegoDolaczenia(*wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA), kopia);
}

void MainWindow::zapamietajPrzelewy(const std::vector<Transakcja>& przelewy)
{
    if (przelewy.empty()) return;
    std::lock_guard<std::mutex> z(mutexOczekujacych);
    for (const Transakcja& t : przelewy) {
        bool juzJest = false;
        for (const Transakcja& o : oczekujacePrzelewy) {
            if (o.id == t.id && o.nadawcaKluczPubliczny == t.nadawcaKluczPubliczny) { juzJest = true; break; }
        }
        if (!juzJest) oczekujacePrzelewy.push_back(t);
    }
    zapiszPrzelewyOczekujace(oczekujacePrzelewy, PLIK_OCZEKUJACYCH);
}

// Watek okna, po kazdym odswiezeniu `lancuch`: potwierdzone przelewy zdejmujemy z listy, a o tych,
// ktore byly juz w lancuchu i z niego wypadly (osierocony blok), mowimy uzytkownikowi.
void MainWindow::sprawdzOczekujacePrzelewy()
{
    QStringList wypadly;
    {
        std::lock_guard<std::mutex> z(mutexOczekujacych);
        if (oczekujacePrzelewy.empty()) return;
        bool zmiana = false;
        for (auto it = oczekujacePrzelewy.begin(); it != oczekujacePrzelewy.end();) {
            const int potwierdzenia = potwierdzeniaPrzelewu(lancuch, *it);
            if (potwierdzenia >= PRZELEW_POTWIERDZONY_PO) {
                przelewyWidzianeWLancuchu.erase(it->id);
                it = oczekujacePrzelewy.erase(it);
                zmiana = true;
                continue;
            }
            if (potwierdzenia > 0) {
                przelewyWidzianeWLancuchu.insert(it->id);
            } else if (przelewyWidzianeWLancuchu.erase(it->id) > 0) {
                wypadly << QString::fromStdString(kwotaNaTekst(it->kwota));
            }
            ++it;
        }
        if (zmiana) zapiszPrzelewyOczekujace(oczekujacePrzelewy, PLIK_OCZEKUJACYCH);
    }
    if (!wypadly.isEmpty()) {
        const QString tekst =
            tr("Przelew (%1 %2) wypadl z lancucha - jego blok przegral z blokiem innego kopiacego. "
               "Program sam dolaczy go do nastepnego bloku, ktory wykopiesz (Kop blok, Kop w petli "
               "albo kolejny przelew).")
                .arg(wypadly.join(", "))
                .arg(QString::fromStdString(SYMBOL_COINA));
        ui->labelStatusWyslij->setText(tekst);
        statusBar()->showMessage(tekst, 60000);
    }
}

void MainWindow::uruchomSzybkaSynchronizacje()
{
    if (wylogowanyZSieci) return;
    if (watekSzybkiejSynchronizacji.joinable()) return; // juz dziala (np. "Wyslij" w trakcie kopania)
    koniecSzybkiejSynchronizacji = false;
    const std::vector<Wezel> seedy = wszystkieSeedy();
    const int mojPort = mojWlasnyPort();
    const std::string mojKlucz = portfel.kluczPublicznyHex(); // kopie dla watku - nie siegamy do GUI z tla
    watekSzybkiejSynchronizacji = std::thread([this, seedy, mojPort, mojKlucz]() {
        while (!koniecSzybkiejSynchronizacji.load()) {
            for (int i = 0; i < 100 && !koniecSzybkiejSynchronizacji.load(); i++)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (koniecSzybkiejSynchronizacji.load()) break;
            if (synchronizacjaWToku.load()) continue; // pelna synchronizacja i tak wlasnie trwa
            for (const Wezel& s : seedy) {
                if (koniecSzybkiejSynchronizacji.load()) break;
                if (czyAdresToJaSam(s.ip, s.port, mojPort)) continue;
                // Wyjatek w watku bez obslugi zamknalby caly program (std::terminate).
                try {
                    synchronizujZWezlem(s.ip, s.port, PLIK_LANCUCHA, PLIK_WEZLOW, mojPort, mojKlucz);
                } catch (...) {
                }
            }
        }
    });
}

void MainWindow::zatrzymajSzybkaSynchronizacje()
{
    if (!watekSzybkiejSynchronizacji.joinable()) return;
    koniecSzybkiejSynchronizacji = true;
    watekSzybkiejSynchronizacji.join();
}

void MainWindow::naKopiujKlucz()
{
    QApplication::clipboard()->setText(QString::fromStdString(portfel.kluczPublicznyHex()));

    ui->buttonKopiujKlucz->setText(tr("Skopiowano!"));
    QTimer::singleShot(1200, this, [this]() {
        ui->buttonKopiujKlucz->setText(tr("Kopiuj klucz"));
    });
}

void MainWindow::naOdswiezOdebrane()
{
    lancuch = *wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
    odswiezListeOdebranych();
    odswiezPrzeglad();

    ui->buttonOdswiezOdebrane->setText(tr("Odswiezono!"));
    QTimer::singleShot(1000, this, [this]() {
        ui->buttonOdswiezOdebrane->setText(tr("Odswiez"));
    });
}

void MainWindow::naSprawdzZmianyPliku()
{
    qint64 aktualna = QFileInfo(PLIK_LANCUCHA).lastModified().toMSecsSinceEpoch();
    if (aktualna == ostatniaModyfikacjaPliku) return;
    if (odswiezanieWToku.load()) return; // poprzednie wczytanie jeszcze trwa - zajmiemy sie zmiana przy kolejnym ticku

    // Podczas kopania plik zmienia sie co sekunde - nie odswiezamy widoku czesciej niz co kilka sekund.
    if (kopanieAktywne && ostatnieOdswiezenieMs > 0
        && QDateTime::currentMSecsSinceEpoch() - ostatnieOdswiezenieMs < MIN_ODSTEP_ODSWIEZANIA_PODCZAS_KOPANIA_MS) {
        return;
    }

    ostatniaModyfikacjaPliku = aktualna;
    if (watekOdswiezania.joinable()) watekOdswiezania.join(); // poprzednie sie skonczylo

    // Parsowanie pliku (30 MB) robi WATEK TLA - okno nie czeka na dysk. Gotowy lancuch
    // trafia do slotu naLancuchWczytanyWTle, ktory tylko odswieza widoki.
    odswiezanieWToku = true;
    watekOdswiezania = std::thread([this]() {
        std::shared_ptr<const Blockchain> wczytany = wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
        {
            std::lock_guard<std::mutex> zamek(mutexWczytanegoLancucha);
            wczytanyWTle = wczytany;
        }
        odswiezanieWToku = false;
        emit lancuchWczytanyWTle();
    });
}

void MainWindow::naLancuchWczytanyWTle()
{
    std::shared_ptr<const Blockchain> wczytany;
    {
        std::lock_guard<std::mutex> zamek(mutexWczytanegoLancucha);
        wczytany = wczytanyWTle;
        wczytanyWTle.reset();
    }
    if (!wczytany) return;

    lancuch = *wczytany; // kopia (ok. 0,06 s) - w watku okna tylko to i odswiezenie widokow
    ostatnieOdswiezenieMs = QDateTime::currentMSecsSinceEpoch();
    odswiezListeLancucha();
    odswiezPrzeglad();
    odswiezListeOdebranych();
}

void MainWindow::naTimerSynchronizacji()
{
    if (wylogowanyZSieci) return; // wylogowany z sieci - nic nie laczymy
    if (synchronizacjaWToku.load()) return; // poprzednia synchronizacja jeszcze trwa
    if (watekSynchronizacji.joinable()) watekSynchronizacji.join(); // poprzednia sie skonczyla - sprzatamy

    // Cele: seedy + znane wezly, bez duplikatow.
    std::vector<Wezel> cele = wszystkieSeedy();
    std::set<std::string> kluczeSeedow; // seedy probujemy ZAWSZE, znane wezly z przerwa po niepowodzeniach
    for (const Wezel& s : cele) kluczeSeedow.insert(s.ip + ":" + std::to_string(s.port));
    for (const Wezel& w : wczytajZnaneWezly(PLIK_WEZLOW)) {
        bool juzJest = false;
        for (const Wezel& c : cele) {
            if (c.ip == w.ip && c.port == w.port) { juzJest = true; break; }
        }
        if (!juzJest) cele.push_back(w);
    }
    if (cele.empty()) return;

    int mojPort = mojWlasnyPort();
    std::string mojKlucz = portfel.kluczPublicznyHex(); // kopia dla watku - nie siegamy do GUI z tla

    const std::vector<Wezel> seedy = wszystkieSeedy();
    const bool widoczny = pokazMnieWSieci.load();
    const std::string pseudonim = mojaNazwaUzytkownika.trimmed().toStdString();

    synchronizacjaWToku = true;
    watekSynchronizacji = std::thread([this, cele, kluczeSeedow, mojPort, mojKlucz, seedy, widoczny, pseudonim]() {
        int odpowiedzialo = 0, wszystkich = 0;
        for (const Wezel& w : cele) {
            if (zatrzymajSynchronizacje.load()) break;
            if (czyAdresToJaSam(w.ip, w.port, mojPort)) continue;

            // Martwy wezel (np. dawno wylaczony) kosztowalby kazdy cykl timeout laczenia
            // (5 s). Po kolejnych niepowodzeniach robimy mu coraz dluzsze przerwy
            // (1, 2, 4, ... do 30 cykli); sukces zeruje licznik. Seedow to nie dotyczy.
            const std::string klucz = w.ip + ":" + std::to_string(w.port);
            std::pair<int, int>& stan = stanSynchronizacjiWezlow[klucz]; // {niepowodzenia, cykle do pominiecia}
            const bool toSeed = kluczeSeedow.count(klucz) > 0;
            if (!toSeed && stan.second > 0) { stan.second--; continue; }

            wszystkich++;
            // Tylko tryb przyrostowy - starszych wezlow (bez EJC3) nie meczymy co minute
            // wysylaniem calego lancucha.
            WynikSynchronizacji wynik = synchronizujZWezlem(w.ip, w.port, PLIK_LANCUCHA, PLIK_WEZLOW, mojPort, mojKlucz);
            if (wynik == WynikSynchronizacji::Zsynchronizowano) {
                odpowiedzialo++;
                stan = { 0, 0 };
                // Od 0.32: przelewy czekajace u tego wezla trafiaja tez do naszej poczekalni (stad je kopiemy
                // i oddajemy dalej innym). Wezel bez poczekalni - wynik -1, bez skutku.
                pobierzPrzelewyOdWezla(w.ip, w.port, PLIK_LANCUCHA);
            } else if (wynik == WynikSynchronizacji::StaryProtokol) {
                stan = { 0, 0 }; // zyje, tylko starszy - bez kary
            } else {
                stan.first++;
                stan.second = std::min(30, 1 << std::min(stan.first - 1, 5));
                // Od 0.27: wezel poznany z cudzej wymiany (bez klucza i nazwy) i nieosiagalny przez ok. dobe
                // (40 kolejnych niepowodzen) znika z listy - inaczej zatrute lub martwe adresy zostawaly na
                // zawsze i zajmowaly miejsce na liscie. Seedy, wezly z LAN i wpisane recznie z nazwa zostaja.
                if (!toSeed && stan.first >= 40 && w.kluczPubliczny.empty() && w.nazwaUzytkownika.empty()) {
                    usunZnanyWezel(PLIK_WEZLOW, w.ip, w.port);
                    stan = { 0, 0 };
                }
            }
        }
        if (!zatrzymajSynchronizacje.load()) zglosObecnoscDoSeedow(seedy, widoczny, mojKlucz, pseudonim);
        synchronizacjaWToku = false;
        emit synchronizacjaTloZakonczona(odpowiedzialo, wszystkich);
    });
}

void MainWindow::naSynchronizacjaTloZakonczona(int odpowiedzialo, int wszystkich)
{
    if (wszystkich > 0 && !wylogowanyZSieci) {
        statusBar()->showMessage(
            tr("Synchronizacja z siecia: odpowiedzialo %1 z %2 wezlow (%3)")
                .arg(odpowiedzialo).arg(wszystkich).arg(QTime::currentTime().toString("HH:mm:ss")));
    }
    // Jesli synchronizacja przyjela nowe bloki, odswiez widok (saldo, lista lancucha).
    naSprawdzZmianyPliku();
    odswiezListeWezlow();
}

// ===========================================================================
// LUDZIE W SIECI (od 0.23) - lista obecnosci prowadzona przez seed. Kto wlaczyl
// "Pokaz mnie w sieci", jest widoczny z pseudonimem i adresem portfela; reszta
// liczy sie tylko do "online". Adresow IP nikt nie dostaje.
// ===========================================================================

void MainWindow::zglosObecnoscDoSeedow(const std::vector<Wezel>& seedy, bool widoczny, const std::string& klucz,
                                       const std::string& nazwa)
{
    bool odpowiedzial = false;
    for (const Wezel& s : seedy) {
        ListaObecnych wynik;
        if (zglosObecnosc(s.ip, s.port, idSesjiObecnosci, widoczny, klucz, nazwa, wynik)) {
            std::lock_guard<std::mutex> z(mutexObecnych);
            obecni = wynik;
            odpowiedzial = true;
            break;
        }
    }
    emit listaObecnychGotowa(odpowiedzial);
}

void MainWindow::uruchomZgloszenieObecnosciWTle()
{
    if (wylogowanyZSieci) return;
    if (obecnoscWToku.load()) return;
    if (watekObecnosci.joinable()) watekObecnosci.join();
    const std::vector<Wezel> seedy = wszystkieSeedy();
    const bool widoczny = pokazMnieWSieci.load();
    const std::string klucz = portfel.kluczPublicznyHex();
    const std::string pseudonim = mojaNazwaUzytkownika.trimmed().toStdString();
    obecnoscWToku = true;
    watekObecnosci = std::thread([this, seedy, widoczny, klucz, pseudonim]() {
        zglosObecnoscDoSeedow(seedy, widoczny, klucz, pseudonim);
        obecnoscWToku = false;
    });
}

void MainWindow::naPokazMnieZmienione(bool zaznaczone)
{
    if (zaznaczone && mojaNazwaUzytkownika.trimmed().isEmpty()) {
        bool ok = false;
        QString nazwa = QInputDialog::getText(this, tr("Pseudonim"),
            tr("Pod jakim pseudonimem maja Cie widziec inni?"), QLineEdit::Normal, QString(), &ok).trimmed();
        if (!ok || nazwa.isEmpty()) {
            ui->checkPokazMnie->blockSignals(true);
            ui->checkPokazMnie->setChecked(false);
            ui->checkPokazMnie->blockSignals(false);
            return;
        }
        nazwa = nazwa.left(32);
        mojaNazwaUzytkownika = nazwa;
        zapiszNazwe(nazwa);
        setWindowTitle(tytulOkna(nazwa));
    }
    pokazMnieWSieci = zaznaczone;
    zapiszWidocznoscWSieci(zaznaczone);
    if (wylogowanyZSieci) { // offline: nic nie wysylamy, ustawienie zacznie dzialac po zalogowaniu
        statusBar()->showMessage(tr("Ustawienie zapisane. Zadziala po zalogowaniu do sieci."), 6000);
        return;
    }
    statusBar()->showMessage(zaznaczone
        ? tr("Jestes widoczny w sieci jako \"%1\".").arg(mojaNazwaUzytkownika.trimmed())
        : tr("Nie jestes juz widoczny w sieci (zniknie z list innych w ciagu minuty)."), 6000);
    uruchomZgloszenieObecnosciWTle(); // od razu, nie czekamy na timer
}

void MainWindow::naListaObecnychGotowa(bool odpowiedzial)
{
    if (watekObecnosci.joinable() && !obecnoscWToku.load()) watekObecnosci.join();
    if (wylogowanyZSieci) return; // zalegla odpowiedz z chwili przed wylogowaniem - nie pokazujemy jej offline
    if (!odpowiedzial) {
        ui->labelObecni->setText(tr("Seed nie odpowiada na pytanie o liste osob (moze ma starsza wersje)."));
        return;
    }
    odswiezListeObecnych();
    odswiezListeWezlow(); // widoczni trafiaja tez na liste "Znany odbiorca"
}

void MainWindow::odswiezListeObecnych()
{
    ListaObecnych kopia;
    {
        std::lock_guard<std::mutex> z(mutexObecnych);
        kopia = obecni;
    }
    const std::string mojKlucz = portfel.kluczPublicznyHex();

    // Ten sam albo PODOBNY pseudonim u dwoch roznych portfeli = ostrzezenie (ktos moze sie podszywac).
    // Porownujemy "szkielety" (od 0.27): "Kamil" z cyrylicznym "a", "Michal" i "Michał", "Ilona" i "llona"
    // wygladaja prawie tak samo, a dawne porownanie samych malych liter ich nie lapalo.
    std::map<QString, int> ilePseudonimow;
    for (const ObecnyWezel& w : kopia.widoczni) ilePseudonimow[QString::fromStdString(szkieletPseudonimu(w.nazwa))]++;

    QString wybrany;
    if (ui->listaObecnych->currentItem()) wybrany = ui->listaObecnych->currentItem()->data(Qt::UserRole).toString();
    ui->listaObecnych->clear();
    int widocznychInnych = 0;
    for (const ObecnyWezel& w : kopia.widoczni) {
        const QString nazwa = QString::fromStdString(w.nazwa);
        const QString klucz = QString::fromStdString(w.kluczPubliczny);
        const bool toJa = w.kluczPubliczny == mojKlucz;
        QString kiedy = w.sekundTemu < 90 ? tr("teraz") : tr("%1 min temu").arg(w.sekundTemu / 60);
        QString tekst = QString("%1   (%2...)   %3").arg(nazwa, klucz.left(8), kiedy);
        if (toJa) tekst += "   " + tr("[to Ty]");
        else if (ilePseudonimow[QString::fromStdString(szkieletPseudonimu(w.nazwa))] > 1) tekst += "   " + tr("[uwaga: ten sam lub podobny pseudonim ma kilka portfeli]");
        QListWidgetItem* pozycja = new QListWidgetItem(tekst);
        pozycja->setData(Qt::UserRole, klucz);
        pozycja->setData(Qt::UserRole + 1, nazwa);
        pozycja->setToolTip(klucz);
        if (toJa) pozycja->setFlags(pozycja->flags() & ~Qt::ItemIsEnabled);
        else widocznychInnych++;
        ui->listaObecnych->addItem(pozycja);
        if (!toJa && klucz == wybrany) ui->listaObecnych->setCurrentItem(pozycja);
    }
    ui->labelObecni->setText(tr("W sieci: %1 komputerow. Widocznych osob: %2 (pozostali sa anonimowi).")
                                 .arg(kopia.online).arg(widocznychInnych));
    ui->buttonWyslijDoObecnego->setEnabled(widocznychInnych > 0);
}

void MainWindow::naWyslijDoObecnego()
{
    QListWidgetItem* pozycja = ui->listaObecnych->currentItem();
    if (!pozycja || !(pozycja->flags() & Qt::ItemIsEnabled)) {
        statusBar()->showMessage(tr("Najpierw wybierz osobe z listy."), 5000);
        return;
    }
    ui->editOdbiorca->setText(pozycja->data(Qt::UserRole).toString());
    ui->tabWidget->setCurrentWidget(ui->tabWyslij);
    ui->editKwota->setFocus();
    statusBar()->showMessage(tr("Odbiorca: %1 (%2...). Wpisz kwote i kliknij Wyslij.")
        .arg(pozycja->data(Qt::UserRole + 1).toString(), pozycja->data(Qt::UserRole).toString().left(8)), 8000);
}

// ===========================================================================
// HASLO PORTFELA (od 0.22) - opcjonalne. Klucz publiczny zostaje w pliku jawnie
// (saldo, kopanie dzialaja bez hasla), klucz prywatny jest zaszyfrowany i odszyfrowywany
// tylko na czas podpisania przelewu.
// ===========================================================================

namespace {
    // Haslo z okna (QString) jako bajty UTF-8; kopie kasujemy po uzyciu.
    std::string hasloJakoTekst(const QString& haslo) {
        QByteArray utf8 = haslo.toUtf8();
        std::string wynik(utf8.constData(), (size_t)utf8.size());
        utf8.fill('\0');
        return wynik;
    }
    void wyczyscTekst(std::string& s) {
        if (!s.empty()) sodium_memzero(&s[0], s.size());
        s.clear();
    }
}

void MainWindow::odswiezPrzyciskHasla()
{
    ui->buttonHasloPortfela->setText(portfel.tylkoKluczPubliczny
        ? tr("Zmien albo usun haslo portfela...")
        : tr("Ustaw haslo portfela..."));
}

QString MainWindow::zapytajONoweHaslo()
{
    QDialog okno(this);
    okno.setWindowTitle(tr("Nowe haslo portfela"));
    QVBoxLayout* uklad = new QVBoxLayout(&okno);
    QLabel* opis = new QLabel(tr("Haslo (co najmniej %1 znakow):").arg((int)MIN_DLUGOSC_HASLA));
    QLineEdit* pole1 = new QLineEdit();
    QLineEdit* pole2 = new QLineEdit();
    pole1->setEchoMode(QLineEdit::Password);
    pole2->setEchoMode(QLineEdit::Password);
    pole2->setPlaceholderText(tr("Powtorz haslo"));
    QLabel* status = new QLabel();
    status->setWordWrap(true);
    QDialogButtonBox* przyciski = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    uklad->addWidget(opis);
    uklad->addWidget(pole1);
    uklad->addWidget(pole2);
    uklad->addWidget(status);
    uklad->addWidget(przyciski);

    QString wynik;
    connect(przyciski, &QDialogButtonBox::rejected, &okno, &QDialog::reject);
    connect(przyciski, &QDialogButtonBox::accepted, &okno, [&]() {
        if (pole1->text().toUtf8().size() < (int)MIN_DLUGOSC_HASLA) {
            status->setText(tr("Haslo jest za krotkie."));
            return;
        }
        if (pole1->text() != pole2->text()) {
            status->setText(tr("Hasla nie sa takie same."));
            return;
        }
        wynik = pole1->text();
        okno.accept();
    });
    okno.exec();
    pole1->clear();
    pole2->clear();
    return wynik;
}

bool MainWindow::odszyfrujPortfelHaslem(Portfel& wynik, const QString& powod)
{
    bool ok = false;
    const QString haslo = QInputDialog::getText(this, tr("Haslo portfela"), powod, QLineEdit::Password, QString(), &ok);
    if (!ok) return false;

    std::string tekst = hasloJakoTekst(haslo);
    QApplication::setOverrideCursor(Qt::WaitCursor); // Argon2id celowo trwa chwile
    const WynikOdszyfrowania w = wynik.odszyfrujZPliku(PLIK_PORTFELA, tekst);
    QApplication::restoreOverrideCursor();
    wyczyscTekst(tekst);

    if (w == WynikOdszyfrowania::Ok) return true;
    if (w == WynikOdszyfrowania::ZleHaslo) {
        QMessageBox::warning(this, tr("Haslo portfela"),
            tr("Zle haslo albo plik portfela zostal zmieniony.\n\n"
               "Jesli nie pamietasz hasla, portfel mozna odtworzyc z 12 slow."));
    } else {
        QMessageBox::critical(this, tr("Haslo portfela"),
            tr("Plik portfela jest uszkodzony albo ma nieznany format. Plik NIE zostal zmieniony."));
    }
    return false;
}

void MainWindow::naHasloPortfela()
{
    if (jedenBlokWToku || kopanieAktywne) {
        QMessageBox::information(this, tr("Haslo portfela"), tr("Najpierw zatrzymaj kopanie albo wysylanie."));
        return;
    }
    const StanPlikuPortfela stan = sprawdzPlikPortfela(PLIK_PORTFELA);

    if (stan == StanPlikuPortfela::Jawny) {
        const QMessageBox::StandardButton dalej = QMessageBox::question(this, tr("Ustaw haslo portfela"),
            tr("Haslo zaszyfruje klucz prywatny w pliku portfela. Program bedzie o nie pytal tylko "
               "przed wyslaniem przelewu - kopanie i saldo dzialaja bez hasla.\n\n"
               "Jesli zapomnisz hasla, portfel odtworzysz tylko z 12 slow.\n\n"
               "Haslo chroni przed kradzieza samego pliku (kopia zapasowa, pendrive, skradziony "
               "komputer), ale NIE przed wirusem, ktory podglada klawiature.\n\nUstawic haslo?"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (dalej != QMessageBox::Yes) return;

        const QString noweHaslo = zapytajONoweHaslo();
        if (noweHaslo.isEmpty()) return;

        Portfel pelny;
        std::string tekst = hasloJakoTekst(noweHaslo);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool zapisano = pelny.wczytajZPliku(PLIK_PORTFELA) && !pelny.tylkoKluczPubliczny
                              && pelny.kluczPublicznyHex() == portfel.kluczPublicznyHex()
                              && pelny.zapiszZaszyfrowany(PLIK_PORTFELA, tekst);
        QApplication::restoreOverrideCursor();
        wyczyscTekst(tekst);
        if (!zapisano) {
            QMessageBox::critical(this, tr("Haslo portfela"), tr("Nie udalo sie zapisac portfela z haslem. Portfel zostal bez zmian."));
            return;
        }
        portfel.wyczyscKluczPrywatny();
        odswiezPrzyciskHasla();
        QMessageBox::information(this, tr("Haslo portfela"), tr("Haslo ustawione. Klucz prywatny jest teraz zaszyfrowany."));
        return;
    }

    if (stan == StanPlikuPortfela::Zaszyfrowany) {
        QMessageBox wybor(this);
        wybor.setWindowTitle(tr("Haslo portfela"));
        wybor.setText(tr("Portfel jest zabezpieczony haslem. Co chcesz zrobic?"));
        QPushButton* zmien = wybor.addButton(tr("Zmien haslo"), QMessageBox::AcceptRole);
        QPushButton* usun = wybor.addButton(tr("Usun haslo"), QMessageBox::DestructiveRole);
        wybor.addButton(QMessageBox::Cancel);
        wybor.exec();
        const bool czyZmiana = wybor.clickedButton() == zmien;
        if (!czyZmiana && wybor.clickedButton() != usun) return;

        Portfel pelny = portfel;
        if (!odszyfrujPortfelHaslem(pelny, tr("Podaj obecne haslo portfela:"))) return;

        bool zapisano = false;
        if (czyZmiana) {
            const QString noweHaslo = zapytajONoweHaslo();
            if (noweHaslo.isEmpty()) return;
            std::string tekst = hasloJakoTekst(noweHaslo);
            QApplication::setOverrideCursor(Qt::WaitCursor);
            zapisano = pelny.zapiszZaszyfrowany(PLIK_PORTFELA, tekst);
            QApplication::restoreOverrideCursor();
            wyczyscTekst(tekst);
        } else {
            if (QMessageBox::question(this, tr("Usun haslo"),
                    tr("Klucz prywatny bedzie znowu zapisany w pliku bez szyfrowania. Kontynuowac?"),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            zapisano = pelny.zapiszDoPliku(PLIK_PORTFELA);
        }
        if (!zapisano) {
            QMessageBox::critical(this, tr("Haslo portfela"), tr("Nie udalo sie zapisac portfela. Portfel zostal bez zmian."));
            return;
        }
        portfel.wczytajZPliku(PLIK_PORTFELA); // stan w pamieci zgodny z plikiem
        odswiezPrzyciskHasla();
        QMessageBox::information(this, tr("Haslo portfela"), czyZmiana ? tr("Haslo zmienione.") : tr("Haslo usuniete."));
        return;
    }

    QMessageBox::critical(this, tr("Haslo portfela"),
        tr("Plik portfela jest uszkodzony albo ma nieznany format. Plik NIE zostal zmieniony."));
}

// ===========================================================================
// KONTROLA LANCUCHA Z DYSKU W TLE (od 0.22)
// ===========================================================================

void MainWindow::uruchomKontroleLancuchaWTle()
{
    watekKontroliLancucha = std::thread([this]() {
        std::shared_ptr<const Blockchain> stan = wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
        const size_t ilosc = (size_t)stan->iloscBlokow();
        // Bez reguly "czas najwyzej 2 h od naszego zegara" - zle ustawiony zegar komputera
        // nie moze uniewaznic dobrych blokow we wlasnym pliku.
        size_t zly = stan->pierwszyNiepoprawnyBlok(0, false, &zatrzymajKontroleLancucha);
        if (zatrzymajKontroleLancucha) return;
        QString kopia;
        if (zly < ilosc) {
            std::lock_guard<std::mutex> zamek(mutexPlikuLancucha());
            Blockchain aktualny = *wczytajLancuchZPamieciPodrecznej(PLIK_LANCUCHA);
            const std::vector<Blok>& a = aktualny.pobierzLancuch();
            const std::vector<Blok>& s = stan->pobierzLancuch();
            // Odcinamy tylko, jesli plik nadal ma TEN SAM zly blok w tym miejscu (w miedzyczasie
            // mogl przyjsc inny lancuch z sieci - wtedy sprawdzimy przy nastepnym starcie).
            if (a.size() > zly && a[zly].aktualnyHash == s[zly].aktualnyHash) {
                // ORYGINAL zostaje jako kopia - nic nie jest kasowane.
                const QString nazwaKopii = QString("blockchain_uszkodzony_%1.dat")
                    .arg(QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss"));
                if (QFile::copy(PLIK_LANCUCHA, nazwaKopii)) {
                    if (zly == 0) aktualny = Blockchain(); // zly juz blok 0 = zostaje sama geneza
                    else aktualny.przytnijDo((int)zly);
                    if (zapiszLancuch(aktualny, PLIK_LANCUCHA)) kopia = nazwaKopii;
                }
            } else {
                zly = ilosc;
            }
        }
        emit kontrolaLancuchaZakonczona((int)zly, (int)ilosc, kopia);
    });
}

void MainWindow::naKontrolaLancuchaZakonczona(int pierwszyZly, int iloscBlokow, QString kopia)
{
    if (pierwszyZly >= iloscBlokow) return; // wszystko w porzadku
    if (kopia.isEmpty()) {
        QMessageBox::warning(this, tr("Lancuch blokow"),
            tr("Plik lancucha blokow ma blad od bloku #%1, ale nie udalo sie go naprawic "
               "(brak miejsca albo uprawnien?). Sprawdz dysk i uruchom program ponownie.").arg(pierwszyZly));
        return;
    }
    QMessageBox::warning(this, tr("Lancuch blokow"),
        tr("Plik lancucha blokow byl uszkodzony od bloku #%1 (z %2). Poprawna czesc zostala, "
           "brakujace bloki program pobierze z sieci.\n\nOryginalny plik zostal zachowany jako %3.")
            .arg(pierwszyZly).arg(iloscBlokow).arg(kopia));
    naOdswiez();
}
