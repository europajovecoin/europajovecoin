#include "siec.h"
#include <iostream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    typedef SOCKET Gniazdo;
    #define GNIAZDO_NIEPOPRAWNE INVALID_SOCKET
    #define zamknijGniazdo closesocket
#else
    #include <sys/socket.h>
    #include <sys/select.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <cerrno>
    typedef int Gniazdo;
    #define GNIAZDO_NIEPOPRAWNE (-1)
    #define zamknijGniazdo close
#endif

using namespace std;

namespace {
    const int DLUGOSC_NAGLOWKA = 10; // stala liczba cyfr na dlugosc danych w ramce
    const int TIMEOUT_POLACZENIA_SEKUNDY = 5; // jak dlugo czekamy zeby polaczyc sie z wezlem, zanim uznamy ze jest offline

    // Limit BEZCZYNNOSCI pojedynczego send()/recv() na polaczonym gniazdzie. Bez niego
    // jedno polaczenie, ktore sie nawiazalo i milczy, blokuje na stale caly (jednowatkowy)
    // nasluch - a dwa wezly przekazujace sobie lancuch nawzajem moglyby sie zakleszczyc.
    // Dotyczy CISZY, nie calkowitego czasu - duzy lancuch plynacy bez przerw nie jest przerywany.
    const int TIMEOUT_BEZCZYNNOSCI_SEKUNDY = 15;

    // Limit CALKOWITEGO czasu odbioru/wyslania jednej ramki (od 0.21). Sam limit ciszy
    // nie wystarczal: ktos mogl wysylac po 1 bajcie co 29 s i trzymac polaczenie bez konca.
    const int MAKS_CZAS_RAMKI_SEKUNDY = 120;

    // Ile polaczen przychodzacych obslugujemy naraz (kazde w osobnym watku) i ile
    // z jednego adresu IP - jedno wiszace polaczenie nie blokuje juz calego nasluchu.
    const int MAKS_POLACZEN_NARAZ = 16;
    const int MAKS_POLACZEN_Z_JEDNEGO_IP = 3;
    // Ile czasu klient ma na wyslanie naglowka ramki (10 cyfr) zaraz po polaczeniu.
    const int NAGLOWEK_OD_KLIENTA_SEKUNDY = 10;
    // Kolejka oczekujacych polaczen systemu (backlog). Przy 1 chwilowe zwiekszenie ruchu gubilo
    // legalne polaczenia.
    const int BACKLOG_NASLUCHU = 64;

    // Maksymalny dozwolony rozmiar jednej ramki. Od EJC4 przesylamy tylko brakujace bloki
    // porcjami (do ok. 8 MB), wiec 32 MB to duzy zapas - a 16 polaczen naraz po 32 MB
    // miesci sie w pamieci takze 32-bitowego procesu (Win7).
    const long long MAKS_ROZMIAR_RAMKI = 32LL * 1024 * 1024;

    // LIMITY ROZMIARU RAMKI WG TYPU (od 0.27). Jeden limit 32 MB dla wszystkiego pozwalal dwoma-trzema
    // polaczeniami zjesc cala pamiec seeda ramka "STAN" czy "OBECNOSC", ktora w uczciwej wersji ma
    // kilka KB. Typ widac w pierwszych bajtach ramki ("EJC4\nTYP\n"), wiec limit sprawdzamy ZANIM
    // przyjmiemy reszte. Uczciwe maksima: porcja blokow <= 8 MB (LIMIT_BAJTOW_PORCJI), STAN/OBECNOSC
    // ~kilka KB, lista OBECNI < 100 KB.
    struct LimitTypuRamki { const char* prefiks; long long limit; };
    const LimitTypuRamki LIMITY_TYPOW_RAMEK[] = {
        { "EJC4\nSTAN\n",     64LL * 1024 },
        { "EJC4\nOBECNOSC\n", 64LL * 1024 },
        { "EJC4\nOBECNI\n",   256LL * 1024 },
        // Poczekalnia przelewow (od 0.31): jeden przelew to ok. 0,5 KB, zapytanie o liste - kilkanascie bajtow.
        { "EJC4\nPRZELEW\n",    4LL * 1024 },
        { "EJC4\nOCZEKUJACE\n", 1LL * 1024 },
        { "EJC4\nPRZELEWY\n",   256LL * 1024 },
        { "EJC4\nPRZELEWODP\n", 4LL * 1024 },
        { "EJC4\nBLOKI\n",    16LL * 1024 * 1024 },
        { "EJC4\nODP\n",      16LL * 1024 * 1024 },
    };
    const long long LIMIT_NIEZNANEGO_TYPU_RAMKI = 64LL * 1024;
    const int DLUGOSC_ROZPOZNANIA_TYPU = 16; // tyle pierwszych bajtow czytamy, zeby poznac typ

    long long limitRamkiDlaPoczatku(const string& poczatek) {
        for (const LimitTypuRamki& w : LIMITY_TYPOW_RAMEK) {
            const size_t dl = strlen(w.prefiks);
            if (poczatek.size() >= dl && poczatek.compare(0, dl, w.prefiks) == 0) return w.limit;
        }
        return LIMIT_NIEZNANEGO_TYPU_RAMKI;
    }

    // Wspolny budzet pamieci na ramki przychodzace jednoczesnie (od 0.27). Obsluga ramki trzyma ja
    // kilkakrotnie (surowa + sparsowana + kandydat), wiec liczymy MNOZNIK_PAMIECI_RAMKI x rozmiar.
    // Bez tego 16 polaczen x duza ramka przekraczalo pamiec seeda (MemoryMax=700M na VPS).
    const long long BUDZET_PAMIECI_RAMEK = 256LL * 1024 * 1024;
    const long long MNOZNIK_PAMIECI_RAMKI = 4;
    atomic<long long> zarezerwowanaPamiecRamek{0};

    // Rezerwacja zwalnia sie sama przy wyjsciu z zakresu (po obsludze ramki i wyslaniu odpowiedzi).
    struct RezerwacjaPamieci {
        long long bajty = 0;
        RezerwacjaPamieci() = default;
        RezerwacjaPamieci(const RezerwacjaPamieci&) = delete;
        RezerwacjaPamieci& operator=(const RezerwacjaPamieci&) = delete;
        ~RezerwacjaPamieci() { if (bajty) zarezerwowanaPamiecRamek -= bajty; }
        bool rezerwuj(long long rozmiarRamki) {
            const long long potrzeba = rozmiarRamki * MNOZNIK_PAMIECI_RAMKI;
            if (zarezerwowanaPamiecRamek.fetch_add(potrzeba) + potrzeba > BUDZET_PAMIECI_RAMEK) {
                zarezerwowanaPamiecRamek -= potrzeba;
                return false;
            }
            bajty = potrzeba;
            return true;
        }
    };

    // Minimalna przepustowosc odbioru: po MIN_PRZEPUSTOWOSC_ODSTEP_S sekundach srednio co najmniej
    // MIN_PRZEPUSTOWOSC_B_NA_S bajtow/s. Sama cisza (15 s) nie lapala kogos, kto "kapie" po bajcie
    // co kilka sekund i trzyma miejsce przez cale 120 s.
    const long long MIN_PRZEPUSTOWOSC_ODSTEP_S = 20;
    const long long MIN_PRZEPUSTOWOSC_B_NA_S = 8192;

    // Ograniczanie szybkosci polaczen z jednego adresu (od 0.27): kubelek na token -
    // do LIMIT_SERII_POLACZEN naraz, potem jedno na 1/ODNOWA_POLACZEN_NA_S sekund.
    // Uczciwy klient laczy sie raz na minute (plus kilka-kilkanascie polaczen przy pierwszym
    // pobieraniu lancucha), wiec limit go nie dotyka.
    const double LIMIT_SERII_POLACZEN = 40.0;
    const double ODNOWA_POLACZEN_NA_S = 1.0;
    const size_t MAKS_WPISOW_KUBELKOW = 4096;

    using Zegar = chrono::steady_clock;
    bool poTerminie(const Zegar::time_point& termin) { return Zegar::now() > termin; }

    void ustawGniazdoNieblokujace(Gniazdo gniazdo, bool nieblokujace) {
#ifdef _WIN32
        u_long tryb = nieblokujace ? 1 : 0;
        ioctlsocket(gniazdo, FIONBIO, &tryb);
#else
        int flagi = fcntl(gniazdo, F_GETFL, 0);
        if (nieblokujace) fcntl(gniazdo, F_SETFL, flagi | O_NONBLOCK);
        else fcntl(gniazdo, F_SETFL, flagi & ~O_NONBLOCK);
#endif
    }

    void ustawLimitBezczynnosci(Gniazdo gniazdo) {
#ifdef _WIN32
        DWORD ms = TIMEOUT_BEZCZYNNOSCI_SEKUNDY * 1000;
        setsockopt(gniazdo, SOL_SOCKET, SO_RCVTIMEO, (const char*)&ms, sizeof(ms));
        setsockopt(gniazdo, SOL_SOCKET, SO_SNDTIMEO, (const char*)&ms, sizeof(ms));
#else
        timeval tv{};
        tv.tv_sec = TIMEOUT_BEZCZYNNOSCI_SEKUNDY;
        tv.tv_usec = 0;
        setsockopt(gniazdo, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(gniazdo, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
    }

    // Linux/Mac: bez SO_REUSEADDR ponowne uruchomienie nasluchu nie udaje sie, dopoki
    // na porcie wisza zakonczone polaczenia w stanie TIME_WAIT (do ~60 s po kazdym
    // polaczeniu) - seed, z ktorym ktos laczy sie co minute, moglby nie wstac wcale.
    // Na Windows CELOWO bez tej opcji (tam SO_REUSEADDR pozwalaloby innemu programowi
    // przejac zajety port), a Windows i tak nie blokuje portu przez TIME_WAIT.
    void pozwolNaPonowneUzyciePortu(Gniazdo gniazdo) {
#ifndef _WIN32
        int wlacz = 1;
        setsockopt(gniazdo, SOL_SOCKET, SO_REUSEADDR, &wlacz, sizeof(wlacz));
#else
        (void)gniazdo;
#endif
    }

    // Gniazdo IPv4-only (stare zachowanie) - uzywane jako fallback, gdyby
    // dual-stack IPv6 z jakiegos powodu nie zadzialalo na danym systemie.
    Gniazdo utworzGniazdoNasluchujaceIPv4(int port) {
        Gniazdo gniazdoNasluchujace = socket(AF_INET, SOCK_STREAM, 0);
        if (gniazdoNasluchujace == GNIAZDO_NIEPOPRAWNE) return GNIAZDO_NIEPOPRAWNE;
        pozwolNaPonowneUzyciePortu(gniazdoNasluchujace);

        sockaddr_in adres{};
        adres.sin_family = AF_INET;
        adres.sin_addr.s_addr = INADDR_ANY;
        adres.sin_port = htons((unsigned short)port);

        if (::bind(gniazdoNasluchujace, (sockaddr*)&adres, sizeof(adres)) != 0) {
            zamknijGniazdo(gniazdoNasluchujace);
            return GNIAZDO_NIEPOPRAWNE;
        }
        return gniazdoNasluchujace;
    }

    // Gniazdo "dual-stack": jeden socket IPv6 zbindowany do "::" z wylaczonym
    // IPV6_V6ONLY przyjmuje POLACZENIA Z OBU protokolow, IPv6 i IPv4 naraz -
    // nie trzeba dwoch osobnych gniazd/portow. Jesli z jakiegos powodu sie nie
    // uda (np. system bez wlaczonego IPv6), wracamy do zwyklego gniazda IPv4.
    Gniazdo utworzGniazdoNasluchujace(int port) {
        Gniazdo gniazdoNasluchujace = socket(AF_INET6, SOCK_STREAM, 0);
        if (gniazdoNasluchujace != GNIAZDO_NIEPOPRAWNE) {
            int wylaczV6Only = 0;
            setsockopt(gniazdoNasluchujace, IPPROTO_IPV6, IPV6_V6ONLY,
                       (const char*)&wylaczV6Only, sizeof(wylaczV6Only));
            pozwolNaPonowneUzyciePortu(gniazdoNasluchujace);

            sockaddr_in6 adres{};
            adres.sin6_family = AF_INET6;
            adres.sin6_addr = in6addr_any;
            adres.sin6_port = htons((unsigned short)port);

            if (::bind(gniazdoNasluchujace, (sockaddr*)&adres, sizeof(adres)) == 0) {
                if (listen(gniazdoNasluchujace, BACKLOG_NASLUCHU) == 0) return gniazdoNasluchujace;
            }
            zamknijGniazdo(gniazdoNasluchujace);
        }

        // Fallback: samo IPv4 (stare zachowanie).
        gniazdoNasluchujace = utworzGniazdoNasluchujaceIPv4(port);
        if (gniazdoNasluchujace == GNIAZDO_NIEPOPRAWNE) {
            cout << "BLAD: nie udalo sie utworzyc/zbindowac gniazda na porcie " << port << " (moze jest juz zajety?).\n";
            return GNIAZDO_NIEPOPRAWNE;
        }
        if (listen(gniazdoNasluchujace, BACKLOG_NASLUCHU) != 0) {
            cout << "BLAD: nie udalo sie nasluchiwac.\n";
            zamknijGniazdo(gniazdoNasluchujace);
            return GNIAZDO_NIEPOPRAWNE;
        }
        return gniazdoNasluchujace;
    }

    Gniazdo nasluchujIPrzyjmij(int port) {
        Gniazdo gniazdoNasluchujace = utworzGniazdoNasluchujace(port);
        if (gniazdoNasluchujace == GNIAZDO_NIEPOPRAWNE) return GNIAZDO_NIEPOPRAWNE;

        cout << "Nasluchuje na porcie " << port << "... czekam na polaczenie.\n";

        Gniazdo gniazdoKlienta = accept(gniazdoNasluchujace, nullptr, nullptr);
        zamknijGniazdo(gniazdoNasluchujace);

        if (gniazdoKlienta == GNIAZDO_NIEPOPRAWNE) {
            cout << "BLAD: nie udalo sie przyjac polaczenia.\n";
        } else {
            ustawLimitBezczynnosci(gniazdoKlienta);
        }

        return gniazdoKlienta;
    }

    // Adres z dwukropkiem to IPv6 (np. "2a02:2a40:a8ef:f300::1") - IPv4 nigdy
    // nie zawiera dwukropka, wiec to wystarczajacy i prosty test.
    bool czyAdresIPv6(const string& adres) {
        return adres.find(':') != string::npos;
    }

    // Laczy sie z timeoutem (TIMEOUT_POLACZENIA_SEKUNDY) — bez tego connect()
    // na nieosiagalny/offline adres potrafi "wisiec" bardzo dlugo (system sam
    // probuje przez minuty, zanim odda kontrole). Gniazdo na chwile przelaczane
    // w tryb nieblokujacy, zeby select() mogl pilnowac czasu. Obsluguje zarowno
    // IPv4 jak i IPv6 - rodzina gniazda dobierana na podstawie formatu adresu.
    Gniazdo polacz(const string& adresIp, int port) {
        bool ipv6 = czyAdresIPv6(adresIp);
        Gniazdo gniazdo = socket(ipv6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
        if (gniazdo == GNIAZDO_NIEPOPRAWNE) {
            cout << "BLAD: nie udalo sie utworzyc gniazda.\n";
            return GNIAZDO_NIEPOPRAWNE;
        }

        sockaddr_in6 adres6{};
        sockaddr_in adres4{};
        sockaddr* adresWskaznik;
        socklen_t dlugoscAdresu;

        if (ipv6) {
            adres6.sin6_family = AF_INET6;
            adres6.sin6_port = htons((unsigned short)port);
            if (inet_pton(AF_INET6, adresIp.c_str(), &adres6.sin6_addr) != 1) {
                cout << "BLAD: niepoprawny adres IP.\n";
                zamknijGniazdo(gniazdo);
                return GNIAZDO_NIEPOPRAWNE;
            }
            adresWskaznik = (sockaddr*)&adres6;
            dlugoscAdresu = sizeof(adres6);
        } else {
            adres4.sin_family = AF_INET;
            adres4.sin_port = htons((unsigned short)port);
            if (inet_pton(AF_INET, adresIp.c_str(), &adres4.sin_addr) != 1) {
                cout << "BLAD: niepoprawny adres IP.\n";
                zamknijGniazdo(gniazdo);
                return GNIAZDO_NIEPOPRAWNE;
            }
            adresWskaznik = (sockaddr*)&adres4;
            dlugoscAdresu = sizeof(adres4);
        }

        ustawGniazdoNieblokujace(gniazdo, true);
        int wynikConnect = connect(gniazdo, adresWskaznik, dlugoscAdresu);

        bool trwaLaczenie;
#ifdef _WIN32
        trwaLaczenie = (wynikConnect != 0) && (WSAGetLastError() == WSAEWOULDBLOCK);
#else
        trwaLaczenie = (wynikConnect != 0) && (errno == EINPROGRESS);
#endif

        if (wynikConnect != 0 && !trwaLaczenie) {
            cout << "BLAD: nie udalo sie polaczyc z " << adresIp << ":" << port << "\n";
            zamknijGniazdo(gniazdo);
            return GNIAZDO_NIEPOPRAWNE;
        }

        if (trwaLaczenie) {
            fd_set zbior;
            FD_ZERO(&zbior);
            FD_SET(gniazdo, &zbior);

            timeval limitCzasu{};
            limitCzasu.tv_sec = TIMEOUT_POLACZENIA_SEKUNDY;
            limitCzasu.tv_usec = 0;

            int wynikSelect = select((int)gniazdo + 1, nullptr, &zbior, nullptr, &limitCzasu);
            if (wynikSelect <= 0) {
                cout << "BLAD: przekroczono czas oczekiwania na polaczenie z " << adresIp << ":" << port
                     << " (wezel offline?)\n";
                zamknijGniazdo(gniazdo);
                return GNIAZDO_NIEPOPRAWNE;
            }

            int bladGniazda = 0;
            socklen_t dlugoscBledu = sizeof(bladGniazda);
            getsockopt(gniazdo, SOL_SOCKET, SO_ERROR, (char*)&bladGniazda, &dlugoscBledu);
            if (bladGniazda != 0) {
                cout << "BLAD: nie udalo sie polaczyc z " << adresIp << ":" << port << "\n";
                zamknijGniazdo(gniazdo);
                return GNIAZDO_NIEPOPRAWNE;
            }
        }

        ustawGniazdoNieblokujace(gniazdo, false); // dalsza komunikacja (send/recv) zaklada gniazdo blokujace
        ustawLimitBezczynnosci(gniazdo);
        return gniazdo;
    }

    // Pojedyncze wywolanie send() moze wyslac mniej bajtow niz poprosimy - trzeba
    // w petli dosylac reszte, az wszystko pojdzie.
    bool wyslijWszystko(Gniazdo gniazdo, const char* dane, int dlugosc, const Zegar::time_point& termin) {
        int wyslanoLacznie = 0;
        while (wyslanoLacznie < dlugosc) {
            if (poTerminie(termin)) return false;
            int wyslano = send(gniazdo, dane + wyslanoLacznie, min(dlugosc - wyslanoLacznie, 65536), 0);
            if (wyslano <= 0) return false;
            wyslanoLacznie += wyslano;
        }
        return true;
    }

    // Analogicznie recv() moze zwrocic mniej bajtow niz chcemy - czekamy az
    // uzbieramy dokladnie tyle, ile mowi naglowek dlugosci (ale nie dluzej niz do terminu).
    bool odbierzWszystko(Gniazdo gniazdo, string& wyjscie, int dlugosc, const Zegar::time_point& termin) {
        wyjscie.clear();
        char bufor[4096];
        while ((int)wyjscie.size() < dlugosc) {
            if (poTerminie(termin)) return false;
            int doOdebrania = min((int)sizeof(bufor), dlugosc - (int)wyjscie.size());
            int odebrano = recv(gniazdo, bufor, doOdebrania, 0);
            if (odebrano <= 0) return false;
            wyjscie.append(bufor, odebrano);
        }
        return true;
    }

    // Ramka = naglowek (stala liczba cyfr = dlugosc danych) + same dane. Dzieki
    // temu dane moga zawierac dowolna liczbe linii/znakow - TCP samo w sobie nie
    // zna granic wiadomosci, wiec musimy je oznaczyc sami.
    bool wyslijRamkowane(Gniazdo gniazdo, const string& dane) {
        const Zegar::time_point termin = Zegar::now() + chrono::seconds(MAKS_CZAS_RAMKI_SEKUNDY);
        ostringstream naglowek;
        naglowek << setw(DLUGOSC_NAGLOWKA) << setfill('0') << dane.size();
        string naglowekStr = naglowek.str();

        if (!wyslijWszystko(gniazdo, naglowekStr.c_str(), (int)naglowekStr.size(), termin)) return false;
        return wyslijWszystko(gniazdo, dane.c_str(), (int)dane.size(), termin);
    }

    // sekundyNaNaglowek: po stronie nasluchu krotki termin na SAM naglowek (10 cyfr) - slowloris,
    // ktory sacza bajty co kilkanascie sekund, nie moze trzymac slotu przez cale 120 s.
    // Dolacza do `wyjscie` kolejne bajty, az bedzie ich `dlugosc` LACZNIE (albo blad/termin/zbyt
    // wolny odbior). `poczatek` = chwila rozpoczecia odbioru ramki - do kontroli przepustowosci.
    bool odbierzDoDlugosci(Gniazdo gniazdo, string& wyjscie, int dlugosc, const Zegar::time_point& termin,
                           const Zegar::time_point& poczatek) {
        char bufor[16384];
        while ((int)wyjscie.size() < dlugosc) {
            if (poTerminie(termin)) return false;
            const long long uplynelo = chrono::duration_cast<chrono::seconds>(Zegar::now() - poczatek).count();
            if (uplynelo > MIN_PRZEPUSTOWOSC_ODSTEP_S
                && (long long)wyjscie.size() < (uplynelo - MIN_PRZEPUSTOWOSC_ODSTEP_S) * MIN_PRZEPUSTOWOSC_B_NA_S) {
                return false; // za wolno - zwalniamy miejsce
            }
            int doOdebrania = min((int)sizeof(bufor), dlugosc - (int)wyjscie.size());
            int odebrano = recv(gniazdo, bufor, doOdebrania, 0);
            if (odebrano <= 0) return false;
            wyjscie.append(bufor, odebrano);
        }
        return true;
    }

    // `rezerwacja` (opcjonalna, tylko po stronie nasluchu): wspolny budzet pamieci ramek przychodzacych;
    // wolajacy trzyma obiekt do konca obslugi ramki. Bez niego (klient odbierajacy odpowiedz) tylko limity rozmiaru.
    string odbierzRamkowane(Gniazdo gniazdo, int sekundyNaNaglowek = MAKS_CZAS_RAMKI_SEKUNDY,
                            RezerwacjaPamieci* rezerwacja = nullptr) {
        const Zegar::time_point poczatek = Zegar::now();
        const Zegar::time_point termin = poczatek + chrono::seconds(MAKS_CZAS_RAMKI_SEKUNDY);
        const Zegar::time_point terminNaglowka = min(termin, poczatek + chrono::seconds(sekundyNaNaglowek));
        string naglowek;
        if (!odbierzWszystko(gniazdo, naglowek, DLUGOSC_NAGLOWKA, terminNaglowka)) return "";

        int dlugosc;
        try {
            dlugosc = stoi(naglowek);
        } catch (...) {
            return "";
        }

        // Ujemna albo absurdalnie duza deklarowana dlugosc = blad/atak - nie czekamy na takie dane.
        if (dlugosc < 0 || dlugosc > MAKS_ROZMIAR_RAMKI) {
            cout << "BLAD: odrzucono ramke o niedozwolonym rozmiarze (" << naglowek << ").\n";
            return "";
        }

        // Najpierw tylko poczatek ramki, zeby poznac jej typ i sprawdzic limit tego typu.
        string dane;
        const int naTyp = (int)min<long long>(dlugosc, DLUGOSC_ROZPOZNANIA_TYPU);
        if (!odbierzDoDlugosci(gniazdo, dane, naTyp, termin, poczatek)) return "";
        const long long limitTypu = limitRamkiDlaPoczatku(dane);
        if (dlugosc > limitTypu) {
            cout << "BLAD: ramka (" << dlugosc << " B) przekracza limit dla swojego typu (" << limitTypu << " B) - odrzucona.\n";
            return "";
        }
        if (rezerwacja && !rezerwacja->rezerwuj(dlugosc)) {
            cout << "UWAGA: brak wolnego budzetu pamieci na ramke " << dlugosc << " B - polaczenie odrzucone.\n";
            return "";
        }
        // Bufor na deklarowana (juz ograniczona) dlugosc od razu: bez tego dopisywanie bajtow podwajalo bufor
        // (chwilowo 2-3x rozmiar ramki). Pamiec fizyczna i tak przybywa dopiero w miare odbioru danych.
        dane.reserve((size_t)dlugosc);
        if (!odbierzDoDlugosci(gniazdo, dane, dlugosc, termin, poczatek)) return "";
        return dane;
    }

    // Adres IP drugiej strony polaczenia jako tekst (IPv4 z gniazda dual-stack jako
    // zwykle "a.b.c.d") - do limitu polaczen z jednego adresu.
    // (Kopia adresu, bo stary MinGW dla Win7 deklaruje inet_ntop z PVOID zamiast const void*.)
    string adresDrugiejStrony(sockaddr_storage adres) {
        char tekst[INET6_ADDRSTRLEN] = "";
        if (adres.ss_family == AF_INET) {
            inet_ntop(AF_INET, (void*)&((sockaddr_in*)&adres)->sin_addr, tekst, sizeof(tekst));
        } else if (adres.ss_family == AF_INET6) {
            sockaddr_in6* a6 = (sockaddr_in6*)&adres;
            unsigned char* b = a6->sin6_addr.s6_addr;
            static const unsigned char prefiksV4[12] = { 0,0,0,0,0,0,0,0,0,0,0xff,0xff };
            if (memcmp(b, prefiksV4, 12) == 0) inet_ntop(AF_INET, (void*)(b + 12), tekst, sizeof(tekst));
            else inet_ntop(AF_INET6, (void*)&a6->sin6_addr, tekst, sizeof(tekst));
        }
        return tekst;
    }

    // Klucz do limitu polaczen z "jednego adresu": IPv4 bez zmian, IPv6 liczony po prefiksie /64
    // (jeden host dostaje od dostawcy cala siec /64, wiec limit po pelnym adresie nic nie dawal).
    // Sluzy tylko do liczenia limitu - sam adres polaczenia zostaje taki, jaki byl.
    string kluczLimituAdresu(const string& ip) {
        if (ip.find(':') == string::npos) return ip;
        in6_addr a6{};
        if (inet_pton(AF_INET6, ip.c_str(), &a6) != 1) return ip;
        static const char* cyfry = "0123456789abcdef";
        string klucz = "v6/";
        for (int i = 0; i < 8; i++) {
            const unsigned char b = a6.s6_addr[i];
            klucz += cyfry[b >> 4];
            klucz += cyfry[b & 15];
        }
        return klucz;
    }

    // Stan polaczen obslugiwanych w tle przez nasluchujWPetli.
    struct StanPolaczen {
        mutex zamek;
        condition_variable zmiana;
        int aktywne = 0;
        map<string, int> zAdresu;
        set<Gniazdo> gniazda;
        // Kubelki tokenow do ograniczania szybkosci polaczen (patrz LIMIT_SERII_POLACZEN).
        struct Kubelek {
            double tokeny = LIMIT_SERII_POLACZEN;
            Zegar::time_point ostatnio = Zegar::now();
        };
        map<string, Kubelek> kubelki;

        // Wolac pod `zamek`. true = polaczenie dozwolone (zuzywa 1 token).
        bool pobierzToken(const string& klucz) {
            const Zegar::time_point teraz = Zegar::now();
            if (kubelki.size() >= MAKS_WPISOW_KUBELKOW && !kubelki.count(klucz)) {
                // Za duzo roznych adresow naraz (np. zalew z wielu sieci /64) - sprzatamy nieuzywane.
                for (auto it = kubelki.begin(); it != kubelki.end();) {
                    if (chrono::duration_cast<chrono::seconds>(teraz - it->second.ostatnio).count() > 120) it = kubelki.erase(it);
                    else ++it;
                }
                if (kubelki.size() >= MAKS_WPISOW_KUBELKOW) kubelki.clear();
            }
            Kubelek& k = kubelki[klucz];
            const double uplynelo = chrono::duration<double>(teraz - k.ostatnio).count();
            k.tokeny = min(LIMIT_SERII_POLACZEN, k.tokeny + uplynelo * ODNOWA_POLACZEN_NA_S);
            k.ostatnio = teraz;
            if (k.tokeny < 1.0) return false;
            k.tokeny -= 1.0;
            return true;
        }
    };
}

bool inicjalizujSiec() {
#ifdef _WIN32
    WSADATA daneWsa;
    return WSAStartup(MAKEWORD(2, 2), &daneWsa) == 0;
#else
    return true;
#endif
}

void zamknijSiec() {
#ifdef _WIN32
    WSACleanup();
#endif
}

bool nasluchujIWyslijDane(int port, const string& dane) {
    Gniazdo gniazdo = nasluchujIPrzyjmij(port);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return false;

    bool sukces = wyslijRamkowane(gniazdo, dane);
    zamknijGniazdo(gniazdo);
    return sukces;
}

bool polaczIWyslijDane(const string& adresIp, int port, const string& dane) {
    Gniazdo gniazdo = polacz(adresIp, port);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return false;

    bool sukces = wyslijRamkowane(gniazdo, dane);
    zamknijGniazdo(gniazdo);
    return sukces;
}

string polaczIOdbierzDane(const string& adresIp, int port) {
    Gniazdo gniazdo = polacz(adresIp, port);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return "";

    string dane = odbierzRamkowane(gniazdo);
    zamknijGniazdo(gniazdo);
    return dane;
}

namespace {
    thread_local string adresObslugiwanegoPolaczenia;
}

string adresBiezacegoPolaczenia() {
    return adresObslugiwanegoPolaczenia;
}

void nasluchujWPetli(int port, const function<bool()>& czyPrzerwac,
                      const function<string(const string&)>& obsluzDane,
                      const function<void(bool)>& naGotowosc) {
    Gniazdo gniazdoNasluchujace = utworzGniazdoNasluchujace(port);
    if (gniazdoNasluchujace == GNIAZDO_NIEPOPRAWNE) {
        if (naGotowosc) naGotowosc(false);
        return;
    }

    if (naGotowosc) naGotowosc(true);
    cout << "Nasluchuje na porcie " << port << " w petli...\n";
    shared_ptr<StanPolaczen> stan = make_shared<StanPolaczen>();

    while (!czyPrzerwac()) {
        fd_set zbior;
        FD_ZERO(&zbior);
        FD_SET(gniazdoNasluchujace, &zbior);

        timeval limitCzasu{};
        limitCzasu.tv_sec = 0;
        limitCzasu.tv_usec = 500000; // 500ms - na tyle czesto sprawdzamy czyPrzerwac()

        int wynik = select((int)gniazdoNasluchujace + 1, &zbior, nullptr, nullptr, &limitCzasu);
        if (wynik <= 0) continue; // timeout albo blad - wracamy sprawdzic czyPrzerwac()

        sockaddr_storage adresKlienta{};
        socklen_t dlugoscAdresu = sizeof(adresKlienta);
        Gniazdo gniazdoKlienta = accept(gniazdoNasluchujace, (sockaddr*)&adresKlienta, &dlugoscAdresu);
        if (gniazdoKlienta == GNIAZDO_NIEPOPRAWNE) continue;
        const string ip = adresDrugiejStrony(adresKlienta);

        // Kazde polaczenie w osobnym watku (od 0.21) - z limitem lacznej liczby i liczby
        // z jednego adresu. Wczesniej jedno wolne/wiszace polaczenie blokowalo caly nasluch.
        {
            lock_guard<mutex> z(stan->zamek);
            const string kluczIp = kluczLimituAdresu(ip);
            if (stan->aktywne >= MAKS_POLACZEN_NARAZ || stan->zAdresu[kluczIp] >= MAKS_POLACZEN_Z_JEDNEGO_IP) {
                zamknijGniazdo(gniazdoKlienta);
                continue;
            }
            // Ograniczenie szybkosci (od 0.27): polaczenia ponad limit z jednego adresu zamykamy od razu.
            if (!stan->pobierzToken(kluczIp)) {
                zamknijGniazdo(gniazdoKlienta);
                continue;
            }
            stan->aktywne++;
            stan->zAdresu[kluczIp]++;
            stan->gniazda.insert(gniazdoKlienta);
        }
        ustawLimitBezczynnosci(gniazdoKlienta);

        // Sprzatanie po polaczeniu (zamkniecie gniazda, liczniki) - takze gdy watku nie udalo
        // sie utworzyc albo obsluga rzucila wyjatek.
        auto zakoncz = [stan](Gniazdo g, const string& adres) {
            lock_guard<mutex> z(stan->zamek);
            stan->gniazda.erase(g);
            zamknijGniazdo(g);
            const string kluczIp = kluczLimituAdresu(adres);
            if (--stan->zAdresu[kluczIp] <= 0) stan->zAdresu.erase(kluczIp);
            stan->aktywne--;
            stan->zmiana.notify_all();
        };
        try {
            thread([gniazdoKlienta, ip, &obsluzDane, zakoncz]() {
                // Wyjatek w watku bez obslugi = natychmiastowe zamkniecie CALEGO programu
                // (std::terminate) - jedno zlosliwe/uszkodzone polaczenie nie moze tego zrobic.
                adresObslugiwanegoPolaczenia = ip;
                RezerwacjaPamieci rezerwacja; // zwalnia sie sama po obsludze ramki i wyslaniu odpowiedzi
                try {
                    string dane = odbierzRamkowane(gniazdoKlienta, NAGLOWEK_OD_KLIENTA_SEKUNDY, &rezerwacja);
                    if (!dane.empty()) {
                        string odpowiedz = obsluzDane(dane);
                        if (!odpowiedz.empty()) wyslijRamkowane(gniazdoKlienta, odpowiedz);
                    }
                } catch (...) {
                    cout << "BLAD: wyjatek podczas obslugi polaczenia od " << ip << " - polaczenie zamkniete.\n";
                }
                zakoncz(gniazdoKlienta, ip);
            }).detach();
        } catch (...) {
            // Brak zasobow na nowy watek - odrzucamy to polaczenie, nasluch dziala dalej.
            zakoncz(gniazdoKlienta, ip);
        }
    }

    zamknijGniazdo(gniazdoNasluchujace);

    // Koniec nasluchu: przerywamy trwajace polaczenia (shutdown budzi czekajace recv/send)
    // i CZEKAMY, az wszystkie watki obslugi skoncza - korzystaja z `obsluzDane`, ktore
    // odwoluje sie do danych wywolujacego, wiec nie moga go przezyc.
    unique_lock<mutex> z(stan->zamek);
    for (Gniazdo g : stan->gniazda) shutdown(g, 2);
    stan->zmiana.wait(z, [&]() { return stan->aktywne == 0; });
}

bool polaczWymienDane(const string& adresIp, int port, const string& wysylaneDane, string& odebraneDane) {
    Gniazdo gniazdo = polacz(adresIp, port);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return false;

    bool sukces = wyslijRamkowane(gniazdo, wysylaneDane);
    if (sukces) odebraneDane = odbierzRamkowane(gniazdo);

    zamknijGniazdo(gniazdo);
    return sukces;
}

bool rozgloszObecnosc(int portWykrywania, const string& komunikat) {
    Gniazdo gniazdo = socket(AF_INET, SOCK_DGRAM, 0);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return false;

    int wlaczBroadcast = 1;
    setsockopt(gniazdo, SOL_SOCKET, SO_BROADCAST, (const char*)&wlaczBroadcast, sizeof(wlaczBroadcast));

    sockaddr_in adres{};
    adres.sin_family = AF_INET;
    adres.sin_port = htons((unsigned short)portWykrywania);
    adres.sin_addr.s_addr = INADDR_BROADCAST;

    int wyslano = sendto(gniazdo, komunikat.c_str(), (int)komunikat.size(), 0, (sockaddr*)&adres, sizeof(adres));
    zamknijGniazdo(gniazdo);
    return wyslano == (int)komunikat.size();
}

void nasluchujOgloszenWPetli(int portWykrywania, const function<bool()>& czyPrzerwac,
                              const function<void(const string&, const string&)>& obsluzOgloszenie) {
    Gniazdo gniazdo = socket(AF_INET, SOCK_DGRAM, 0);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return;

    int wlaczReuseAddr = 1;
    setsockopt(gniazdo, SOL_SOCKET, SO_REUSEADDR, (const char*)&wlaczReuseAddr, sizeof(wlaczReuseAddr));

    sockaddr_in adres{};
    adres.sin_family = AF_INET;
    adres.sin_addr.s_addr = INADDR_ANY;
    adres.sin_port = htons((unsigned short)portWykrywania);

    if (::bind(gniazdo, (sockaddr*)&adres, sizeof(adres)) != 0) {
        cout << "BLAD: nie udalo sie zbindowac portu wykrywania " << portWykrywania << ".\n";
        zamknijGniazdo(gniazdo);
        return;
    }

    while (!czyPrzerwac()) {
        fd_set zbior;
        FD_ZERO(&zbior);
        FD_SET(gniazdo, &zbior);

        timeval limitCzasu{};
        limitCzasu.tv_sec = 0;
        limitCzasu.tv_usec = 500000;

        int wynik = select((int)gniazdo + 1, &zbior, nullptr, nullptr, &limitCzasu);
        if (wynik <= 0) continue;

        char bufor[512];
        sockaddr_in adresNadawcy{};
        socklen_t dlugoscAdresu = sizeof(adresNadawcy);
        int odebrano = recvfrom(gniazdo, bufor, sizeof(bufor) - 1, 0, (sockaddr*)&adresNadawcy, &dlugoscAdresu);
        if (odebrano <= 0) continue;

        bufor[odebrano] = '\0';
        char adresTekst[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &adresNadawcy.sin_addr, adresTekst, sizeof(adresTekst));

        obsluzOgloszenie(string(bufor), string(adresTekst));
    }

    zamknijGniazdo(gniazdo);
}

string mojAdresIpLokalny() {
    Gniazdo gniazdo = socket(AF_INET, SOCK_DGRAM, 0);
    if (gniazdo == GNIAZDO_NIEPOPRAWNE) return "";

    sockaddr_in adres{};
    adres.sin_family = AF_INET;
    adres.sin_port = htons(80);
    inet_pton(AF_INET, "8.8.8.8", &adres.sin_addr); // nie musi byc osiagalny - UDP "connect" tylko wybiera interfejs

    if (connect(gniazdo, (sockaddr*)&adres, sizeof(adres)) != 0) {
        zamknijGniazdo(gniazdo);
        return "";
    }

    sockaddr_in lokalny{};
    socklen_t dlugosc = sizeof(lokalny);
    if (getsockname(gniazdo, (sockaddr*)&lokalny, &dlugosc) != 0) {
        zamknijGniazdo(gniazdo);
        return "";
    }

    char tekst[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &lokalny.sin_addr, tekst, sizeof(tekst));
    zamknijGniazdo(gniazdo);
    return string(tekst);
}

namespace {
    // Publiczny adres tego komputera (patrz ustawMojAdresPubliczny). Czytany z watkow sieciowych.
    mutex mutexAdresuPublicznego;
    string adresPubliczny;
    int portPubliczny = 0;
    bool oglaszacAdresPubliczny = false;
}

void ustawMojAdresPubliczny(const string& ip, int port, bool oglaszac) {
    lock_guard<mutex> z(mutexAdresuPublicznego);
    adresPubliczny = ip;
    portPubliczny = port;
    oglaszacAdresPubliczny = oglaszac;
}

bool adresDoOgloszenia(string& ip, int& port) {
    lock_guard<mutex> z(mutexAdresuPublicznego);
    if (!oglaszacAdresPubliczny || adresPubliczny.empty()) return false;
    ip = adresPubliczny;
    port = portPubliczny;
    return true;
}

bool czyAdresToJaSam(const string& ip, int port, int mojPort) {
    if (mojPort < 0 || port != mojPort) return false;
    if (ip == "127.0.0.1" || ip == "localhost") return true;
    {
        lock_guard<mutex> z(mutexAdresuPublicznego);
        if (!adresPubliczny.empty() && ip == adresPubliczny) return true;
    }
    static const string mojIp = mojAdresIpLokalny();
    return !mojIp.empty() && ip == mojIp;
}
