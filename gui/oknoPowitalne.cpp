#include "oknoPowitalne.h"
#include "ustawienia.h"

#include <QDialog>
#include <QLabel>
#include <QVBoxLayout>
#include <QPushButton>
#include <QPixmap>
#include <QLineEdit>

QString pokazWyborJezyka()
{
    QDialog okno;
    okno.setWindowTitle("Wybierz jezyk / Choose language");

    QVBoxLayout* uklad = new QVBoxLayout(&okno);
    uklad->addWidget(new QLabel("Wybierz jezyk / Choose language:"));

    QString wybrany = DOSTEPNE_JEZYKI[0].kod; // domyslnie polski

    for (const auto& j : DOSTEPNE_JEZYKI) {
        QPushButton* przycisk = new QPushButton(QString::fromUtf8(j.etykieta));
        uklad->addWidget(przycisk);
        const char* kod = j.kod;
        QObject::connect(przycisk, &QPushButton::clicked, &okno, [&okno, &wybrany, kod]() {
            wybrany = kod;
            okno.accept();
        });
    }

    okno.exec();
    zapiszJezyk(wybrany);
    return wybrany;
}

std::optional<QString> pokazOknoPowitalne()
{
    QDialog powitanie;
    powitanie.setWindowTitle("EuropaJoveCoin");
    powitanie.setObjectName("powitanie");
    // Ciemne tlo pod obrazem (ten sam kolor, w ktory przechodza brzegi obrazy/byk.png).
    powitanie.setStyleSheet(
        "QDialog#powitanie { background: #0E1420; }"
        "QLabel { color: #FFFFFF; }"
        "QLineEdit { background: #FFFFFF; color: #1D1630; border: 1px solid #D9D0E8; border-radius: 6px; padding: 6px; }"
        "QPushButton { background: #5B2A9E; color: #FFFFFF; border: none; border-radius: 6px; padding: 9px; font-weight: bold; }"
        "QPushButton:disabled { background: #2A2440; color: #8A85A0; }");

    QVBoxLayout* calosc = new QVBoxLayout(&powitanie);
    calosc->setContentsMargins(0, 0, 0, 0);
    calosc->setSpacing(0);

    // Caly obraz z bykiem u gory, 420 x 420 (przy skalowaniu ekranu rysowany w pelnej rozdzielczosci).
    const int bok = 420;
    const qreal skala = powitanie.devicePixelRatioF();
    QPixmap byk = QPixmap(":/obrazy/byk.png").scaled(qRound(bok * skala), qRound(bok * skala),
                                                     Qt::KeepAspectRatio, Qt::SmoothTransformation);
    byk.setDevicePixelRatio(skala);
    QLabel* obraz = new QLabel();
    obraz->setPixmap(byk);
    obraz->setAlignment(Qt::AlignCenter);
    calosc->addWidget(obraz);

    QVBoxLayout* uklad = new QVBoxLayout();
    uklad->setContentsMargins(24, 4, 24, 20);
    uklad->setSpacing(8);
    calosc->addLayout(uklad);

    QLabel* wersja = new QLabel(QObject::tr("Wersja %1").arg(QStringLiteral(EJC_WERSJA_TEKST)));
    wersja->setAlignment(Qt::AlignCenter);
    uklad->addWidget(wersja);

    QLabel* etykietaNazwy = new QLabel(QObject::tr("Twoja nazwa:"));
    uklad->addWidget(etykietaNazwy);

    QLineEdit* poleNazwy = new QLineEdit();
    poleNazwy->setText(wczytajZapisanaNazwe());
    poleNazwy->setPlaceholderText(QObject::tr("Wpisz jak mamy Cie nazywac"));
    uklad->addWidget(poleNazwy);

    QPushButton* przycisk = new QPushButton(QObject::tr("Kontynuuj"));
    przycisk->setEnabled(!poleNazwy->text().trimmed().isEmpty());
    uklad->addWidget(przycisk);

    QObject::connect(poleNazwy, &QLineEdit::textChanged, &powitanie, [przycisk](const QString& tekst) {
        przycisk->setEnabled(!tekst.trimmed().isEmpty());
    });
    QObject::connect(przycisk, &QPushButton::clicked, &powitanie, &QDialog::accept);

    powitanie.adjustSize();
    powitanie.setFixedSize(powitanie.sizeHint());
    if (powitanie.exec() != QDialog::Accepted) {
        return std::nullopt; // zamkniete krzyzykiem/Esc - nie mylic z pusta nazwa
    }

    QString nazwa = poleNazwy->text().trimmed();
    zapiszNazwe(nazwa);
    return nazwa;
}
