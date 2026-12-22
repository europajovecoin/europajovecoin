#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include <QLabel>
#include <thread>
#include <vector>
#include <atomic>
#include <map>
#include <mutex>
#include <memory>
#include <set>
#include <utility>
#include <string>
#include "blockchain.h"
#include "portfel.h"
#include "transakcja.h"
#include "synchronizacja.h"
#include "wezly.h"

QT_BEGIN_NAMESPACE
namespace Ui {
class MainWindow;
}
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(const QString& nazwaUzytkownika = QString(), QWidget *parent = nullptr);
    ~MainWindow() override;

signals:
    void nasluchGotowy(bool sukces, int port);
    void wezelWykryty(QString ip, int port);
    void rozgloszonoWTle(int sukcesy, int wszystkie, int kontekst);
    void bootstrapZakonczony();
    void synchronizacjaTloZakonczona(int odpowiedzialo, int wszystkich);
    void lancuchWczytanyWTle();
    // Wynik automatycznego otwierania portu w routerze (UPnP) - patrz uruchomUpnp.
    void upnpGotowy(bool znalezionoRouter, bool sukces, QString adresZewnetrzny, bool adresPrywatny);
    // Koniec kopania jednego bloku w tle ("Kop blok" albo przelew) - wynik to (int)WynikKopania.
    void blokWykopanyWTle(int wynik, int kontekst);

private slots:
    void naBlokWykopanyWTle(int wynik, int kontekst);
    void naUpnpGotowy(bool znalezionoRouter, bool sukces, QString adresZewnetrzny, bool adresPrywatny);
    void naNasluchGotowy(bool sukces, int port);
    void naWezelWykryty(QString ip, int port);
    void naKopBlok();
    void naOdswiez();
    void naWyslij();
    void naOdswiezLancuch();
    void naDodajWezel();
    void naRozgloscTeraz();
    void naNasluchuj();
    void naKopWPetli();
    void naSprawdzZmianyPliku();
    void naKopiujKlucz();
    void naOdswiezOdebrane();
    void naWybranoZnanegoOdbiorce(int indeks);
    void naRozgloszonoWTle(int sukcesy, int wszystkie, int kontekst);
    void naDodajSeed();
    void naBootstrapZakonczony();
    void naTimerSynchronizacji();
    void naLancuchWczytanyWTle();
    void naSynchronizacjaTloZakonczona(int odpowiedzialo, int wszystkich);
    void naUsunWezel();
    void naUsunSeed();
    void naHasloPortfela();
    void naKontrolaLancuchaZakonczona(int pierwszyZly, int iloscBlokow, QString kopia);
    void naPokazMnieZmienione(bool zaznaczone);
    void naOglaszanieZmienione(bool zaznaczone);
    void naWyslijDoObecnego();
    void naListaObecnychGotowa(bool odpowiedzial);
    void naWylogujZSieci();

signals:
    // Wynik zgloszenia obecnosci do seeda (w tle) - lista lezy w `listaObecnych`.
    void listaObecnychGotowa(bool odpowiedzial);
    // Wynik sprawdzenia lancucha z dysku w tle po starcie (pierwszyZly == iloscBlokow = OK).
    void kontrolaLancuchaZakonczona(int pierwszyZly, int iloscBlokow, QString kopia);

private:
    // Haslo portfela (od 0.22): okno z dwoma polami nowego hasla; pusty wynik = anulowano.
    QString zapytajONoweHaslo();
    // Pyta o haslo i odszyfrowuje portfel do `wynik`. false = anulowano albo zle haslo
    // (komunikat juz pokazany).
    bool odszyfrujPortfelHaslem(Portfel& wynik, const QString& powod);
    void odswiezPrzyciskHasla();

    // Sprawdzenie CALEGO lancucha z dysku w tle po starcie (uszkodzenie pliku na dysku
    // nie bylo wykrywane - pliku ufamy, zeby kazdy nowy blok nie oznaczal sprawdzania
    // calej historii). Zly fragment jest odcinany (oryginal zostaje jako kopia).
    std::thread watekKontroliLancucha;
    std::atomic<bool> zatrzymajKontroleLancucha{false};
    void uruchomKontroleLancuchaWTle();

    // Lista "Ludzie w sieci" (od 0.23). Zgloszenie do seeda idzie w watku synchronizacji
    // (co minute) i dodatkowo od razu po zmianie "Pokaz mnie w sieci".
    std::string idSesjiObecnosci;        // losowy, 32 znaki hex, nowy przy kazdym uruchomieniu
    std::atomic<bool> pokazMnieWSieci{false};
    std::mutex mutexObecnych;
    ListaObecnych obecni;                // pod mutexObecnych
    std::thread watekObecnosci;
    std::atomic<bool> obecnoscWToku{false};
    // Zgloszenie do pierwszego seeda, ktory odpowie. Wolac z watku tla.
    void zglosObecnoscDoSeedow(const std::vector<Wezel>& seedy, bool widoczny, const std::string& klucz,
                               const std::string& nazwa);
    void uruchomZgloszenieObecnosciWTle();
    void odswiezListeObecnych();

    enum KontekstRozgloszenia { KontekstWyslij, KontekstKopBlok, KontekstRozgloscTeraz };

    Ui::MainWindow *ui;
    QString mojaNazwaUzytkownika;
    Blockchain lancuch;
    Portfel portfel;
    // false = plik portfela nie dal sie wczytac przy starcie (od 0.27). Klucz w pamieci jest wtedy
    // PRZYPADKOWY (konstruktor Portfel losuje go) - kopanie i wysylanie sa zablokowane, zeby nagrody
    // nie trafialy na adres, ktorego nikt nie odzyska.
    bool portfelGotowy = true;

    // "Wyloguj z sieci" (od 0.30) - jak "Disable network activity" w Bitcoin Core: program zostaje otwarty
    // (saldo i historia z zapisanego lancucha), ale z nikim sie nie laczy. Stan NIE jest zapamietywany na
    // dysku - po ponownym uruchomieniu program laczy sie jak zwykle. Tylko watek okna. Kopanie, wysylanie,
    // nasluch i synchronizacja sprawdzaja te flage (kopanie bez sieci tworzyloby wlasny, odlaczony lancuch).
    bool wylogowanyZSieci = false;
    bool nasluchBylWlaczony = false;   // czy po zalogowaniu przywrocic nasluch
    QLabel* labelTrybSieci = nullptr;  // pasek stanu: "Offline"
    void wylogujZSieci();
    void zalogujDoSieci();
    bool czyWylogowanyZSieci();        // true = jestesmy offline (pokazuje komunikat w pasku stanu)

    std::thread watekNasluchu;
    std::thread watekWykrywania;
    std::thread watekRozglaszania;
    std::atomic<bool> zatrzymajNasluch{false};
    bool nasluchAktywny = false;
    std::string idSesji;

    // UPnP: po wlaczeniu nasluchu prosimy router (w tle) o automatyczne otwarcie portu, zeby
    // inni mogli sie z nami polaczyc bez recznego przekierowania portu. Watek trzyma wpis
    // (odnawia go, jesli router dal tylko ograniczona dzierzawe) i usuwa go przy zatrzymaniu
    // nasluchu / zamknieciu programu. Brak UPnP w routerze niczego nie psuje.
    std::thread watekUpnp;
    std::atomic<bool> zatrzymajUpnp{false};
    int portUpnp = 0;
    void uruchomUpnp(int port);
    void zatrzymajUpnpIPoczekaj();

    // Od 0.28: publiczny adres z UPnP. Pusty = nieznany (brak nasluchu, brak UPnP albo CGNAT).
    // Innym wezlom podajemy go tylko przy zaznaczonym "Oglaszaj moj adres IP w sieci".
    std::string adresZUpnp;
    void zaktualizujOglaszanie();

    // Krotkie zadania w tle (rozglaszanie, bootstrap z seedow). Trzymamy je tu
    // zamiast detach(), zeby destruktor mogl je dolaczyc - inaczej po zamknieciu
    // okna watek robilby emit na juz zniszczonym obiekcie (use-after-free).
    // Dotykane tylko z watku GUI.
    std::vector<std::thread> watkiTla;

    // Cykliczna synchronizacja z siecia w tle (seedy + znane wezly), niezalezna od tego,
    // czy uzytkownik wlaczyl "Nasluchuj" - dzieki temu wezel za NAT/CGNAT, do ktorego
    // nikt sie nie polaczy, sam co minute pyta siec o nowe bloki (i wysyla swoje).
    // Jedno zadanie naraz; watek jest dolaczany w destruktorze.
    QTimer* timerSynchronizacji = nullptr;
    std::thread watekSynchronizacji;
    std::atomic<bool> synchronizacjaWToku{false};
    std::atomic<bool> zatrzymajSynchronizacje{false};

    // Wczytywanie lancucha z pliku w tle (okno nie czeka na dysk): watek wkladamy wynik do
    // `wczytanyWTle` i sygnalizuje; slot w watku okna tylko podmienia `lancuch` i odswieza widoki.
    std::thread watekOdswiezania;
    std::atomic<bool> odswiezanieWToku{false};
    std::mutex mutexWczytanegoLancucha;
    std::shared_ptr<const Blockchain> wczytanyWTle;
    qint64 ostatnieOdswiezenieMs = 0;
    // Stan kolejnych niepowodzen per wezel ("ip:port" -> {niepowodzenia, cykle do pominiecia}).
    // Dotykany WYLACZNIE z watku synchronizacji (jeden naraz) - bez blokad.
    std::map<std::string, std::pair<int, int>> stanSynchronizacjiWezlow;

    std::thread watekKopania;
    std::atomic<bool> zatrzymajKopanie{false};
    bool kopanieAktywne = false;
    // Bloki wykopane przez "Kop w petli" w tej sesji (licznik w watku kopania - roznica
    // wysokosci lancucha bylaby bledna, bo bloki dopisuja tez inni kopiacy).
    std::atomic<int> wykopaneWSesji{0};

    // Kopanie JEDNEGO bloku w tle: "Kop blok" albo przelew (blok z transakcja).
    // Przy trudnosci sieci trwa to ok. minuty - na watku okna zamroziloby program.
    // Ten sam przycisk ("Kop blok" / "Wyslij") w trakcie dziala jako "Przerwij".
    std::thread watekJednegoBloku;
    std::atomic<bool> przerwijJedenBlok{false};
    bool jedenBlokWToku = false;
    int kontekstJednegoBloku = 0;
    void uruchomJedenBlokWTle(int kontekst, const std::vector<Transakcja>& transakcje);

    // Przelewy wyslane, a jeszcze niepotwierdzone (od 0.26). Gdy blok z przelewem przegra z
    // cudzym (osierocenie), przelew wraca do kolejnego wykopanego bloku zamiast przepasc.
    // Lista w pliku przelewy_oczekujace.dat (same podpisane przelewy, bez klucza prywatnego).
    std::mutex mutexOczekujacych;
    std::vector<Transakcja> oczekujacePrzelewy;
    std::set<std::string> przelewyWidzianeWLancuchu; // tylko watek okna
    std::vector<Transakcja> przelewyJednegoBloku;    // przelew kopany przez "Wyslij"
    std::vector<Transakcja> przelewyDoDolaczenia();   // wolno wolac z watkow kopania
    void zapamietajPrzelewy(const std::vector<Transakcja>& przelewy);
    void sprawdzOczekujacePrzelewy();

    // Szybka synchronizacja z seedami co 10 s w trakcie kopania (od 0.26): o cudzym bloku
    // dowiadujemy sie szybciej niz przy zwyklej synchronizacji co minute, wiec rzadziej
    // kopiemy na starym szczycie (mniej osieroconych blokow).
    std::thread watekSzybkiejSynchronizacji;
    std::atomic<bool> koniecSzybkiejSynchronizacji{false};
    void uruchomSzybkaSynchronizacje();
    void zatrzymajSzybkaSynchronizacje();

    QTimer* timerOdswiezania = nullptr;
    qint64 ostatniaModyfikacjaPliku = 0;

    void uruchomOdswiezanieWTle();
    void zatrzymajOdswiezanieWTleJesliNiepotrzebne();

    void odswiezPrzeglad();
    void odswiezListeLancucha();
    void odswiezListeWezlow();
    void odswiezListeSeedow();
    void odswiezListeOdebranych();
    int mojWlasnyPort() const;
    // Odpala rozglaszanie lancucha do znanych wezlow NA OSOBNYM WATKU (polaczenia
    // sieciowe blokuja - przy niedostepnym/wolnym wezle potrafia wisiec dlugo,
    // co na watku GUI zamrazaloby cale okno - "Nie odpowiada"). Wynik wraca
    // przez sygnal rozgloszonoWTle do naRozgloszonoWTle, ktora aktualizuje UI
    // (bezpieczne, bo trafia z powrotem na watek GUI dzieki mechanizmowi Qt).
    void uruchomRozgloszenieWTle(int kontekst);
    // Jesli nie znamy jeszcze ZADNEGO wezla, probuje polaczyc sie (w tle, patrz
    // wyzej) z kazdym seedem z PLIK_SEEDOW - dzieki wymianie wezlow przy okazji
    // polaczenia poznajemy od seeda cala reszte sieci, ktora on juz zna.
    void uruchomBootstrapZSeedowWTle();
};
#endif // MAINWINDOW_H
