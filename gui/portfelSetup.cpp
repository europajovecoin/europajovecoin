#include "portfelSetup.h"
#include "fraza.h"
#include "portfel.h"

#include <QDialog>
#include <QLabel>
#include <QVBoxLayout>
#include <QPushButton>
#include <QFont>
#include <QLineEdit>
#include <QFile>
#include <QMessageBox>
#include <algorithm>
#include <vector>

namespace {
    const char* PLIK_PORTFELA = "moj_portfel.dat";

    // Liczy portfel z 12 slow i zapisuje go do pliku. Zwraca true w razie sukcesu.
    bool utworzPortfelZFrazy(const std::vector<std::string>& slowa)
    {
        unsigned char seed[32];
        fraszaNaSeed(slowa, seed);
        Portfel p;
        p.ustawZSeeda(seed);
        return p.zapiszDoPliku(PLIK_PORTFELA);
    }

    // Pokazuje nowo wygenerowana fraze odzyskiwania - wymaga potwierdzenia,
    // ze uzytkownik ja zapisal, zanim pozwoli isc dalej. Zwraca true tylko
    // jesli user faktycznie kliknal przycisk potwierdzenia (nie samo
    // zamkniecie okna krzyzykiem/Esc, co jest teraz brakiem potwierdzenia).
    bool pokazNowaFraze(const std::vector<std::string>& slowa)
    {
        QDialog okno;
        okno.setWindowTitle(QObject::tr("Zapisz fraze odzyskiwania"));
        okno.setMinimumWidth(440);

        QVBoxLayout* uklad = new QVBoxLayout(&okno);

        QLabel* ostrzezenie = new QLabel(
            QObject::tr("To jest JEDYNY sposob odzyskania portfela, jesli stracisz ten komputer.\n"
                        "Zapisz te 12 slow w bezpiecznym miejscu (np. na kartce). Nikomu ich nie pokazuj."));
        ostrzezenie->setWordWrap(true);
        uklad->addWidget(ostrzezenie);

        QLabel* fraza = new QLabel(QString::fromStdString(fraszaNaTekst(slowa)));
        QFont czcionkaFrazy = fraza->font();
        czcionkaFrazy.setPointSize(12);
        czcionkaFrazy.setBold(true);
        fraza->setFont(czcionkaFrazy);
        fraza->setWordWrap(true);
        fraza->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        fraza->setStyleSheet("padding: 10px; border: 1px solid gray;");
        uklad->addWidget(fraza);

        QPushButton* potwierdz = new QPushButton(QObject::tr("Zapisalem te slowa - kontynuuj"));
        uklad->addWidget(potwierdz);

        QObject::connect(potwierdz, &QPushButton::clicked, &okno, &QDialog::accept);
        return okno.exec() == QDialog::Accepted;
    }

    // Sprawdzenie, ze uzytkownik FAKTYCZNIE zapisal fraze (od 0.27): prosimy o wpisanie trzech losowo
    // wybranych slow wg numeru. Samo klikniecie "Zapisalem" nie dowodzilo niczego, a fraza jest jedynym
    // sposobem odzyskania portfela. Zwraca true tylko gdy wszystkie trzy slowa sie zgadzaja.
    bool potwierdzSlowaFrazy(const std::vector<std::string>& slowa)
    {
        // trzy ROZNE pozycje, rosnaco (losowanie bez zwracania)
        std::vector<int> pozycje;
        while (pozycje.size() < 3) {
            const int p = (int)randombytes_uniform((uint32_t)slowa.size());
            bool jest = false;
            for (int x : pozycje) if (x == p) jest = true;
            if (!jest) pozycje.push_back(p);
        }
        std::sort(pozycje.begin(), pozycje.end());

        QDialog okno;
        okno.setWindowTitle(QObject::tr("Sprawdz, czy zapisales fraze"));
        okno.setMinimumWidth(420);
        QVBoxLayout* uklad = new QVBoxLayout(&okno);
        QLabel* opis = new QLabel(QObject::tr("Wpisz trzy slowa z zapisanej frazy (podaj je wedlug numeru). "
                                              "Jesli nie masz ich jeszcze zapisanych, zamknij to okno - fraza pokaze sie ponownie."));
        opis->setWordWrap(true);
        uklad->addWidget(opis);

        std::vector<QLineEdit*> pola;
        for (int p : pozycje) {
            uklad->addWidget(new QLabel(QObject::tr("Slowo numer %1:").arg(p + 1)));
            QLineEdit* pole = new QLineEdit();
            uklad->addWidget(pole);
            pola.push_back(pole);
        }
        QLabel* status = new QLabel();
        status->setWordWrap(true);
        uklad->addWidget(status);
        QPushButton* sprawdz = new QPushButton(QObject::tr("Sprawdz"));
        uklad->addWidget(sprawdz);

        QObject::connect(sprawdz, &QPushButton::clicked, &okno, [&]() {
            for (size_t i = 0; i < pozycje.size(); i++) {
                const std::string wpisane = pola[i]->text().trimmed().toLower().toStdString();
                if (wpisane != slowa[(size_t)pozycje[i]]) {
                    status->setText(QObject::tr("Slowo numer %1 sie nie zgadza. Sprawdz zapisana fraze i sprobuj jeszcze raz.")
                        .arg(pozycje[i] + 1));
                    return;
                }
            }
            okno.accept();
        });
        return okno.exec() == QDialog::Accepted;
    }

    // Okno do recznego wpisania 12 slow przy odtwarzaniu portfela. Zwraca
    // pusty wektor, jesli uzytkownik anulowal (zamknal okno).
    std::vector<std::string> pokazOknoOdtworzeniaFrazy()
    {
        QDialog okno;
        okno.setWindowTitle(QObject::tr("Wpisz fraze odzyskiwania"));
        okno.setMinimumWidth(440);

        QVBoxLayout* uklad = new QVBoxLayout(&okno);
        uklad->addWidget(new QLabel(QObject::tr("Wpisz 12 slow oddzielonych spacja, w tej samej kolejnosci co przy tworzeniu:")));

        QLineEdit* pole = new QLineEdit();
        uklad->addWidget(pole);

        QLabel* status = new QLabel();
        status->setWordWrap(true);
        uklad->addWidget(status);

        QPushButton* przycisk = new QPushButton(QObject::tr("Odtworz portfel"));
        uklad->addWidget(przycisk);

        std::vector<std::string> wynik;

        QObject::connect(przycisk, &QPushButton::clicked, &okno, [&]() {
            std::vector<std::string> slowa = tekstNaFraze(pole->text().toLower().toStdString());
            if (slowa.size() != 12) {
                status->setText(QObject::tr("Fraza musi miec dokladnie 12 slow (masz %1).").arg(slowa.size()));
                return;
            }
            for (const auto& s : slowa) {
                if (!czySlowoNaListaBIP39(s)) {
                    status->setText(QObject::tr("Slowo \"%1\" nie znajduje sie na liscie dozwolonych slow - sprawdz literowki.")
                        .arg(QString::fromStdString(s)));
                    return;
                }
            }
            wynik = slowa;
            okno.accept();
        });

        okno.exec();
        return wynik;
    }

    // Wspolny blad zapisu portfela (dysk pelny/brak uprawnien/etc.) -
    // pokazujemy uzytkownikowi zamiast po cichu isc dalej z brakiem portfela.
    void pokazBladZapisuPortfela()
    {
        QMessageBox::critical(nullptr, QObject::tr("Blad"),
            QObject::tr("Nie udalo sie zapisac portfela na dysku. Sprawdz miejsce na dysku i uprawnienia."));
    }
}

void skonfigurujPortfelJesliBrak()
{
    if (QFile::exists(PLIK_PORTFELA)) return;

    QDialog wybor;
    wybor.setWindowTitle(QObject::tr("Portfel"));
    QVBoxLayout* uklad = new QVBoxLayout(&wybor);
    uklad->addWidget(new QLabel(QObject::tr("Nie znaleziono portfela w tym folderze. Co chcesz zrobic?")));

    QPushButton* nowy = new QPushButton(QObject::tr("Utworz nowy portfel"));
    QPushButton* odtworz = new QPushButton(QObject::tr("Mam fraze odzyskiwania (12 slow)"));
    uklad->addWidget(nowy);
    uklad->addWidget(odtworz);

    int wybrano = 0; // 1 = nowy, 2 = odtworz z frazy
    QObject::connect(nowy, &QPushButton::clicked, &wybor, [&]() { wybrano = 1; wybor.accept(); });
    QObject::connect(odtworz, &QPushButton::clicked, &wybor, [&]() { wybrano = 2; wybor.accept(); });

    wybor.exec();

    if (wybrano == 1) {
        // Kolejnosc CELOWA: najpierw pokazujemy fraze i czekamy na
        // potwierdzenie, DOPIERO POTEM zapisujemy portfel na dysk - jesli
        // uzytkownik zamknalby program w trakcie ekranu z fraza (nie zdazyl
        // jej jeszcze zapisac na kartce), nie zostaje po nim "osierocony"
        // plik portfela bez zadnej znanej frazy do niego.
        std::vector<std::string> slowa = wygenerujFraze();
        // Jesli user zamknal okno z fraza krzyzykiem (NIE kliknal "Zapisalem
        // te slowa") - celowo NIE tworzymy portfela. main() wykryje brak pliku
        // i zakonczy program z komunikatem (bez fallbacku na losowy portfel -
        // taki nie mialby zadnej znanej uzytkownikowi frazy odzyskiwania).
        // Od 0.27: po pokazaniu frazy trzeba wpisac 3 losowe slowa z niej. Zle slowa albo zamkniecie okna
        // sprawdzenia = fraza pokazuje sie ponownie; dopiero zamkniecie okna Z FRAZA (bez potwierdzenia)
        // anuluje tworzenie portfela.
        bool zapisana = false;
        while (pokazNowaFraze(slowa)) {
            if (potwierdzSlowaFrazy(slowa)) { zapisana = true; break; }
        }
        if (zapisana && !utworzPortfelZFrazy(slowa)) {
            pokazBladZapisuPortfela();
        }
    } else if (wybrano == 2) {
        for (;;) {
            std::vector<std::string> slowa = pokazOknoOdtworzeniaFrazy();
            if (slowa.empty()) break; // anulowano
            if (!utworzPortfelZFrazy(slowa)) {
                pokazBladZapisuPortfela();
                continue;
            }
            // 12 slow nie ma sumy kontrolnej: pomylka na INNE poprawne slowo z listy daje
            // inny (pusty) portfel bez zadnego bledu. Dlatego pokazujemy poczatek klucza
            // do porownania z tym, ktory uzytkownik mial wczesniej.
            Portfel odtworzony;
            if (odtworzony.wczytajZPliku(PLIK_PORTFELA)) {
                const QString klucz = QString::fromStdString(odtworzony.kluczPublicznyHex());
                const QMessageBox::StandardButton zgodny = QMessageBox::question(nullptr,
                    QObject::tr("Sprawdz portfel"),
                    QObject::tr("Twoj klucz publiczny (adres) zaczyna sie od:\n\n%1...\n\n"
                                "Czy zgadza sie z kluczem, ktory miales wczesniej? Jesli nie, "
                                "ktores z 12 slow jest wpisane inaczej niz przy tworzeniu portfela.")
                        .arg(klucz.left(16)),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No); // domyslnie "Nie": Enter nie zatwierdza w ciemno
                if (zgodny == QMessageBox::No) {
                    QFile::remove(PLIK_PORTFELA);
                    continue; // wpisz slowa jeszcze raz
                }
            }
            break;
        }
    }
}
