#pragma once
#include <string>
#include <functional>

// Inicjalizuje biblioteke sieciowa (WSAStartup na Windows, no-op na Linux).
// Wywolac raz na starcie programu, przed jakimkolwiek uzyciem gniazd.
bool inicjalizujSiec();

// Zamyka biblioteke sieciowa (WSACleanup na Windows). Wywolac raz przed koncem programu.
void zamknijSiec();

// Nasluchuje na podanym porcie, czeka na JEDNO polaczenie (blokujace) i wysyla
// mu podane dane. Zwraca false w razie bledu.
bool nasluchujIWyslijDane(int port, const std::string& dane);

// Laczy sie z podanym adresem IP i portem, wysyla dane. Zwraca false w razie bledu.
bool polaczIWyslijDane(const std::string& adresIp, int port, const std::string& dane);

// Laczy sie z podanym adresem IP i portem, odbiera dane i je zwraca.
// Pusty string = blad.
std::string polaczIOdbierzDane(const std::string& adresIp, int port);

// Nasluchuje na porcie W PETLI, obslugujac wiele polaczen po kolei (jedno na
// raz). Dla kazdego polaczenia odbiera dane (dowolnej dlugosci) i przekazuje
// je do `obsluzDane`, ktora zwraca ODPOWIEDZ do odeslania nadawcy przed
// zamknieciem polaczenia (pusty string = brak odpowiedzi). Dzieki temu jedno
// polaczenie moze wymienic dane w obie strony (np. push lancucha + w
// odpowiedzi lista znanych wezlow). Sprawdza `czyPrzerwac()` co ok. 500ms -
// rowniez miedzy polaczeniami, gdy nikt sie nie laczy - dzieki czemu petla da
// sie bezpiecznie zatrzymac (np. z obslugi Ctrl+C) nawet bez zadnego ruchu
// sieciowego.
//
// `naGotowosc` (opcjonalny) jest wywolywany RAZ, zaraz po probie zbindowania
// portu - z `true` jesli nasluch faktycznie ruszyl, `false` w razie bledu
// (np. port juz zajety). Dzieki temu wolajacy (np. GUI) moze pokazac
// prawdziwy wynik zamiast zakladac sukces od razu po odpaleniu watku.
void nasluchujWPetli(int port, const std::function<bool()>& czyPrzerwac,
                      const std::function<std::string(const std::string&)>& obsluzDane,
                      const std::function<void(bool)>& naGotowosc = nullptr);

// Adres IP drugiej strony polaczenia, ktore BIEZACY watek wlasnie obsluguje w
// nasluchujWPetli (wolac z wnetrza `obsluzDane`). Poza obsluga polaczenia - pusty.
// Uzywane do limitu wpisow z jednego adresu na liscie obecnosci (od 0.23).
std::string adresBiezacegoPolaczenia();

// Laczy sie z adresIp:port, wysyla `wysylaneDane`, POTEM odbiera JEDNA ramke
// odpowiedzi i zwraca ja w `odebraneDane` (pusty string = druga strona nie
// odeslala nic - to nie jest traktowane jako blad, o ile samo wyslanie sie
// udalo). Zwraca false tylko jesli polaczenie/wyslanie sie nie udalo.
bool polaczWymienDane(const std::string& adresIp, int port, const std::string& wysylaneDane,
                       std::string& odebraneDane);

// --- Wykrywanie obecnosci w sieci lokalnej (UDP broadcast) ---
// Uzywane do automatycznego znajdowania innych wezlow w tej samej sieci LAN,
// bez recznego wpisywania adresow. Broadcast nie dziala przez internet -
// tam trzeba znac adres chociaz jednego wezla (patrz wymiana wezlow w
// synchronizacja.h).

// Rozglasza `komunikat` jako UDP broadcast na `portWykrywania` do calej sieci
// lokalnej. Zwraca false w razie bledu.
bool rozgloszObecnosc(int portWykrywania, const std::string& komunikat);

// Nasluchuje rozgloszen UDP na `portWykrywania` W PETLI, az `czyPrzerwac()`
// zwroci true. Dla kazdego odebranego komunikatu wywoluje `obsluzOgloszenie`
// z tresc i adresem IP nadawcy.
void nasluchujOgloszenWPetli(int portWykrywania, const std::function<bool()>& czyPrzerwac,
                              const std::function<void(const std::string& dane, const std::string& adresNadawcy)>& obsluzOgloszenie);

// Zwraca lokalny adres IP tej maszyny, taki jaki widzialby zdalny wezel w
// tej samej sieci (ustalany przez "polaczenie" UDP do adresu zewnetrznego -
// bez faktycznego wysylania danych, tylko po to zeby system wybral wlasciwy
// interfejs sieciowy). Pusty string = nie udalo sie ustalic.
std::string mojAdresIpLokalny();

// Sprawdza, czy podany adres ip:port to MY SAMI (nasz wlasny wezel) - do
// odfiltrowania/wyczyszczenia samo-referencyjnych wpisow z listy znanych
// wezlow. mojPort < 0 = port wywolujacego nieznany, zawsze zwraca false
// (nie da sie stwierdzic).
bool czyAdresToJaSam(const std::string& ip, int port, int mojPort);

// Publiczny adres tego komputera (od 0.28) - GUI ustawia go po udanym UPnP, zeby program rozpoznawal
// sam siebie takze pod adresem z internetu. `oglaszac` = uzytkownik zgodzil sie, zeby podawac ten adres
// innym wezlom. Pusty `ip` = adres nieznany. Seed tego nie ustawia.
void ustawMojAdresPubliczny(const std::string& ip, int port, bool oglaszac);

// Adres do ogloszenia innym wezlom. true (i wypelnione `ip`/`port`) tylko, gdy adres jest znany
// i uzytkownik zgodzil sie go oglaszac.
bool adresDoOgloszenia(std::string& ip, int& port);
