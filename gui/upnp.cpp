#include "upnp.h"
#include "siec.h"
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    // Linux/Mac: te same funkcje gniazd (BSD sockets) pod innymi naglowkami i nazwami.
    #include <sys/socket.h>
    #include <sys/select.h>
    #include <sys/time.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <netdb.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <cerrno>
    typedef int SOCKET;
    #define INVALID_SOCKET (-1)
    #define SOCKET_ERROR (-1)
    #define closesocket close
#endif
#include <string>
#include <vector>
#include <mutex>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <algorithm>
#include <chrono>
#include <functional>

using namespace std;

namespace {

    const int TIMEOUT_SSDP_MS = 2500;      // jak dlugo zbieramy odpowiedzi routerow
    const int TIMEOUT_HTTP_MS = 3000;      // polaczenie / odpowiedz routera
    const int MAKS_ADRESOW_OPISU = 4;      // tylu roznych "LOCATION" probujemy
    const size_t MAKS_ODPOWIEDZI = 256 * 1024; // router nie ma prawa wyslac wiecej

    // Wpis, ktory juz mamy otwarty w routerze (potrzebny do odnowienia i usuniecia).
    struct Brama {
        bool ustawiona = false;
        string host;
        int port = 0;
        string sciezkaSterowania;
        string typUslugi;      // np. urn:schemas-upnp-org:service:WANIPConnection:1
        string lokalnyIp;
    };
    mutex mutexBramy;
    Brama zapamietanaBrama;

#ifdef _WIN32
    // WSAStartup jest zliczany - dodatkowe wywolanie nie psuje inicjalizacji z main.cpp.
    struct SieciWinsock {
        bool ok;
        SieciWinsock() {
            WSADATA d;
            ok = WSAStartup(MAKEWORD(2, 2), &d) == 0;
        }
        ~SieciWinsock() { if (ok) WSACleanup(); }
    };
#else
    struct SieciWinsock { bool ok = true; }; // Linux/Mac: gniazda nie wymagaja inicjalizacji
#endif

    void ustawNieblokujace(SOCKET s, bool nieblokujace) {
#ifdef _WIN32
        u_long tryb = nieblokujace ? 1 : 0;
        ioctlsocket(s, FIONBIO, &tryb);
#else
        int flagi = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, nieblokujace ? (flagi | O_NONBLOCK) : (flagi & ~O_NONBLOCK));
#endif
    }

    // Po connect() na nieblokujacym gniezdzie: czy to tylko "polaczenie w toku" (a nie blad).
    bool polaczenieWToku() {
#ifdef _WIN32
        return WSAGetLastError() == WSAEWOULDBLOCK;
#else
        return errno == EINPROGRESS;
#endif
    }

    void ustawLimityCzasu(SOCKET s, int ms) {
#ifdef _WIN32
        DWORD limit = (DWORD)ms;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&limit, sizeof(limit));
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&limit, sizeof(limit));
#else
        timeval tv{};
        tv.tv_sec = ms / 1000;
        tv.tv_usec = (ms % 1000) * 1000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
    }

    string male(string s) {
        for (char& c : s) c = (char)tolower((unsigned char)c);
        return s;
    }

    // Tresc pierwszego elementu <tag>...</tag> w `xml`, zaczynajac szukanie od `od`.
    // Zwraca false, gdy brak. `koniec` (opcjonalnie) dostaje pozycje za </tag>.
    bool wytnijTag(const string& xml, const string& tag, size_t od, string& wynik, size_t* koniec = nullptr) {
        const string otwarcie = "<" + tag + ">";
        const string zamkniecie = "</" + tag + ">";
        size_t a = xml.find(otwarcie, od);
        if (a == string::npos) return false;
        a += otwarcie.size();
        size_t b = xml.find(zamkniecie, a);
        if (b == string::npos) return false;
        wynik = xml.substr(a, b - a);
        if (koniec) *koniec = b + zamkniecie.size();
        return true;
    }

    struct Url {
        string host;
        int port = 80;
        string sciezka = "/";
    };

    // Zwykly znak ASCII bez spacji i znakow sterujacych - nic, co moglo by "przeskoczyc" do nastepnej linii
    // zadania HTTP (CR/LF), zmienic jego strukture (spacja) albo zawierac cos poza ASCII.
    bool czyBezpiecznyZnakUrl(char c) {
        const unsigned char u = (unsigned char)c;
        return u > 0x20 && u < 0x7F && c != '"' && c != '<' && c != '>';
    }

    // Tylko "http://host[:port][/sciezka]" - tyle uzywa UPnP w sieci lokalnej.
    // (od 0.27: odrzuca znaki, ktore pozwalalyby wstrzyknac naglowki/linie do zadania HTTP)
    bool rozbierzUrl(const string& url, Url& wynik) {
        const string prefiks = "http://";
        if (url.size() <= prefiks.size() || male(url.substr(0, prefiks.size())) != prefiks) return false;
        if (url.size() > 512 || !all_of(url.begin(), url.end(), czyBezpiecznyZnakUrl)) return false;
        string reszta = url.substr(prefiks.size());
        size_t ukosnik = reszta.find('/');
        string hostPort = reszta.substr(0, ukosnik);
        wynik.sciezka = (ukosnik == string::npos) ? "/" : reszta.substr(ukosnik);
        size_t dwukropek = hostPort.rfind(':');
        if (dwukropek != string::npos) {
            wynik.host = hostPort.substr(0, dwukropek);
            wynik.port = atoi(hostPort.substr(dwukropek + 1).c_str());
        } else {
            wynik.host = hostPort;
            wynik.port = 80;
        }
        return !wynik.host.empty() && wynik.port > 0 && wynik.port < 65536;
    }

    // Rozpakowuje "Transfer-Encoding: chunked", jesli router tak odpowie.
    string rozpakujChunked(const string& dane) {
        string wynik;
        size_t poz = 0;
        while (poz < dane.size()) {
            size_t koniecLinii = dane.find("\r\n", poz);
            if (koniecLinii == string::npos) break;
            long rozmiar = strtol(dane.substr(poz, koniecLinii - poz).c_str(), nullptr, 16);
            if (rozmiar <= 0) break;
            poz = koniecLinii + 2;
            if (poz + (size_t)rozmiar > dane.size()) { wynik += dane.substr(poz); break; }
            wynik += dane.substr(poz, (size_t)rozmiar);
            poz += (size_t)rozmiar + 2;
        }
        return wynik;
    }

    // Wspolne dla calej obslugi UPnP w danym watku: czy uzytkownik kazal przerwac (zamykanie programu,
    // zatrzymanie nasluchu) - sprawdzane w trakcie dlugich oczekiwan, zeby okno nie wisialo na routerze.
    thread_local const function<bool()>* biezacePrzerwanie = nullptr;
    bool przerwanoUpnp() { return biezacePrzerwanie && *biezacePrzerwanie && (*biezacePrzerwanie)(); }

    // Calkowity czas jednego zapytania HTTP (od 0.27): sama cisza (SO_RCVTIMEO) nie lapala routera, ktory
    // "kapie" po bajcie co 2,9 s i trzymal watek (a przy zamykaniu - okno) bez konca.
    const int CALKOWITY_CZAS_HTTP_MS = 6000;

    // Jedno zapytanie HTTP. Zwraca kod statusu (np. 200) albo -1 przy bledzie sieci;
    // `tresc` dostaje CIALO odpowiedzi.
    int zapytanieHttp(const string& host, int port, const string& zadanie, string& tresc) {
        tresc.clear();
        const auto koniecCzasu = chrono::steady_clock::now() + chrono::milliseconds(CALKOWITY_CZAS_HTTP_MS);

        addrinfo wskazowka{};
        wskazowka.ai_family = AF_INET;
        wskazowka.ai_socktype = SOCK_STREAM;
        addrinfo* adres = nullptr;
        if (getaddrinfo(host.c_str(), to_string(port).c_str(), &wskazowka, &adres) != 0 || !adres) return -1;

        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) { freeaddrinfo(adres); return -1; }

        // Polaczenie z limitem czasu (zwykly connect na niedostepnym adresie wisi ~20 s).
        ustawNieblokujace(s, true);
        int r = connect(s, adres->ai_addr, (int)adres->ai_addrlen);
        freeaddrinfo(adres);
        if (r == SOCKET_ERROR && !polaczenieWToku()) { closesocket(s); return -1; }
        if (r == SOCKET_ERROR) {
            // Czekamy na polaczenie kawalkami po 100 ms, zeby moc od razu zareagowac na przerwanie.
            bool polaczono = false;
            for (int czekano = 0; czekano < TIMEOUT_HTTP_MS && !przerwanoUpnp(); czekano += 100) {
                fd_set zapis, bledy;
                FD_ZERO(&zapis); FD_ZERO(&bledy);
                FD_SET(s, &zapis); FD_SET(s, &bledy);
                timeval tv{0, 100 * 1000};
                const int gotowe = select((int)s + 1, nullptr, &zapis, &bledy, &tv);
                if (gotowe < 0 || (gotowe > 0 && FD_ISSET(s, &bledy))) break;
                if (gotowe > 0 && FD_ISSET(s, &zapis)) { polaczono = true; break; }
            }
            if (!polaczono) {
                closesocket(s);
                return -1;
            }
#ifndef _WIN32
            // Na Linuxie/Macu nieudane polaczenie tez zglasza "gotowe do zapisu" - blad trzeba odczytac.
            int bladPolaczenia = 0;
            socklen_t dlugosc = sizeof(bladPolaczenia);
            if (getsockopt(s, SOL_SOCKET, SO_ERROR, &bladPolaczenia, &dlugosc) != 0 || bladPolaczenia != 0) {
                closesocket(s);
                return -1;
            }
#endif
        }
        ustawNieblokujace(s, false);
        ustawLimityCzasu(s, 1000); // krotkie pojedyncze odczyty - miedzy nimi sprawdzamy przerwanie i calkowity czas

        size_t wyslano = 0;
        while (wyslano < zadanie.size()) {
            if (przerwanoUpnp() || chrono::steady_clock::now() > koniecCzasu) { closesocket(s); return -1; }
            int n = send(s, zadanie.data() + wyslano, (int)(zadanie.size() - wyslano), 0);
            if (n <= 0) { closesocket(s); return -1; }
            wyslano += (size_t)n;
        }

        string odpowiedz;
        char bufor[4096];
        while (odpowiedz.size() < MAKS_ODPOWIEDZI) {
            if (przerwanoUpnp() || chrono::steady_clock::now() > koniecCzasu) break;
            int n = recv(s, bufor, sizeof(bufor), 0);
            if (n > 0) { odpowiedz.append(bufor, (size_t)n); continue; }
            if (n == 0) break; // koniec (Connection: close)
#ifdef _WIN32
            if (WSAGetLastError() == WSAETIMEDOUT) continue; // 1 s ciszy - petla sprawdzi przerwanie i calkowity czas
#else
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
#endif
            break; // inny blad
        }
        closesocket(s);

        // "HTTP/1.1 200 OK"
        if (odpowiedz.size() < 12 || odpowiedz.compare(0, 5, "HTTP/") != 0) return -1;
        size_t spacja = odpowiedz.find(' ');
        if (spacja == string::npos) return -1;
        int status = atoi(odpowiedz.c_str() + spacja + 1);

        size_t koniecNaglowka = odpowiedz.find("\r\n\r\n");
        if (koniecNaglowka == string::npos) return status;
        string naglowek = male(odpowiedz.substr(0, koniecNaglowka));
        tresc = odpowiedz.substr(koniecNaglowka + 4);
        if (naglowek.find("transfer-encoding: chunked") != string::npos) tresc = rozpakujChunked(tresc);
        return status;
    }

    string pobierzOpisUrzadzenia(const Url& url, string& tresc) {
        string zadanie = "GET " + url.sciezka + " HTTP/1.0\r\nHost: " + url.host + ":" + to_string(url.port) +
                         "\r\nConnection: close\r\n\r\n";
        int status = zapytanieHttp(url.host, url.port, zadanie, tresc);
        return status == 200 ? "" : "opis urzadzenia: HTTP " + to_string(status);
    }

    // Wynik SOAP: kod HTTP (-1 = siec) i ewentualny kod bledu UPnP (np. 718), 0 = brak.
    struct OdpowiedzSoap {
        int http = -1;
        int kodUpnp = 0;
        string tresc;
    };

    OdpowiedzSoap wyslijSoap(const Brama& b, const string& akcja, const string& argumenty) {
        string koperta =
            "<?xml version=\"1.0\"?>"
            "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
            "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
            "<u:" + akcja + " xmlns:u=\"" + b.typUslugi + "\">" + argumenty + "</u:" + akcja + ">"
            "</s:Body></s:Envelope>";
        string zadanie =
            "POST " + b.sciezkaSterowania + " HTTP/1.1\r\n"
            "Host: " + b.host + ":" + to_string(b.port) + "\r\n"
            "Content-Type: text/xml; charset=\"utf-8\"\r\n"
            "SOAPAction: \"" + b.typUslugi + "#" + akcja + "\"\r\n"
            "Content-Length: " + to_string(koperta.size()) + "\r\n"
            "Connection: close\r\n\r\n" + koperta;

        OdpowiedzSoap wynik;
        wynik.http = zapytanieHttp(b.host, b.port, zadanie, wynik.tresc);
        string kod;
        if (wytnijTag(wynik.tresc, "errorCode", 0, kod)) wynik.kodUpnp = atoi(kod.c_str());
        return wynik;
    }

    string argumentyDodania(int port, const string& lokalnyIp, const string& opis, int dzierzawa) {
        return "<NewRemoteHost></NewRemoteHost>"
               "<NewExternalPort>" + to_string(port) + "</NewExternalPort>"
               "<NewProtocol>TCP</NewProtocol>"
               "<NewInternalPort>" + to_string(port) + "</NewInternalPort>"
               "<NewInternalClient>" + lokalnyIp + "</NewInternalClient>"
               "<NewEnabled>1</NewEnabled>"
               "<NewPortMappingDescription>" + opis + "</NewPortMappingDescription>"
               "<NewLeaseDuration>" + to_string(dzierzawa) + "</NewLeaseDuration>";
    }

    string argumentyUsuniecia(int port) {
        return "<NewRemoteHost></NewRemoteHost>"
               "<NewExternalPort>" + to_string(port) + "</NewExternalPort>"
               "<NewProtocol>TCP</NewProtocol>";
    }

    // SSDP: rozsylamy zapytanie multicast i zbieramy adresy opisow urzadzen ("LOCATION").
    vector<string> wyszukajRoutery(const string& lokalnyIp, const function<bool()>& przerwij) {
        vector<string> adresy;

        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return adresy;

        // Wysylamy z interfejsu, ktory prowadzi do internetu - inaczej (przy kilku kartach, np.
        // wirtualnych) zapytanie moze wyjsc nie tamtedy i router go nie zobaczy.
        sockaddr_in lokalny{};
        lokalny.sin_family = AF_INET;
        lokalny.sin_port = 0;
        if (lokalnyIp.empty() || inet_pton(AF_INET, lokalnyIp.c_str(), &lokalny.sin_addr) != 1) {
            lokalny.sin_addr.s_addr = htonl(INADDR_ANY);
        } else {
            in_addr interfejs = lokalny.sin_addr;
            setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, (const char*)&interfejs, sizeof(interfejs));
        }
        if (::bind(s, (sockaddr*)&lokalny, (int)sizeof(lokalny)) != 0) {
            // Nieudane bind nie jest tu fatalne - sendto() zwiaze gniazdo samo, a odpowiedzi i tak dojda.
        }
        int ttl = 4;
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, (const char*)&ttl, sizeof(ttl));

        sockaddr_in cel{};
        cel.sin_family = AF_INET;
        cel.sin_port = htons(1900);
        inet_pton(AF_INET, "239.255.255.250", &cel.sin_addr);

        const char* cele[] = {
            "urn:schemas-upnp-org:device:InternetGatewayDevice:1",
            "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
            "urn:schemas-upnp-org:service:WANIPConnection:1",
        };
        for (int powtorzenie = 0; powtorzenie < 2; powtorzenie++) {
            for (const char* st : cele) {
                string zapytanie = string("M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
                                          "MAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ") + st + "\r\n\r\n";
                sendto(s, zapytanie.c_str(), (int)zapytanie.size(), 0, (sockaddr*)&cel, sizeof(cel));
            }
        }

        // Zbieramy odpowiedzi w kawalkach po 100 ms, zeby moc szybko zareagowac na `przerwij`.
        int uplynelo = 0;
        while (uplynelo < TIMEOUT_SSDP_MS && (int)adresy.size() < MAKS_ADRESOW_OPISU) {
            if (przerwij && przerwij()) break;
            fd_set czytaj;
            FD_ZERO(&czytaj);
            FD_SET(s, &czytaj);
            timeval tv{0, 100 * 1000};
            int gotowe = select((int)s + 1, &czytaj, nullptr, nullptr, &tv);
            uplynelo += 100;
            if (gotowe <= 0) continue;

            char bufor[2048];
            int n = recvfrom(s, bufor, sizeof(bufor) - 1, 0, nullptr, nullptr);
            if (n <= 0) continue;
            bufor[n] = '\0';

            string odpowiedz(bufor);
            string odpMale = male(odpowiedz);
            size_t poz = odpMale.find("\r\nlocation:");
            if (poz == string::npos) continue;
            poz += 11;
            size_t koniec = odpowiedz.find("\r\n", poz);
            string location = odpowiedz.substr(poz, koniec == string::npos ? string::npos : koniec - poz);
            while (!location.empty() && isspace((unsigned char)location.front())) location.erase(location.begin());
            while (!location.empty() && isspace((unsigned char)location.back())) location.pop_back();
            if (!location.empty() && find(adresy.begin(), adresy.end(), location) == adresy.end()) {
                adresy.push_back(location);
            }
        }
        closesocket(s);
        return adresy;
    }

    // Z opisu urzadzenia wyciaga usluge WANIPConnection/WANPPPConnection i jej adres sterowania.
    bool znajdzUslugeSterowania(const string& xml, const Url& baza, Brama& brama) {
        string urlBase;
        Url podstawa = baza;
        if (wytnijTag(xml, "URLBase", 0, urlBase)) {
            Url u;
            if (rozbierzUrl(urlBase, u)) podstawa = u;
        }

        string typPreferowany;
        size_t poz = 0;
        bool znaleziono = false;
        while (true) {
            size_t a = xml.find("<service>", poz);
            if (a == string::npos) break;
            size_t b = xml.find("</service>", a);
            if (b == string::npos) break;
            string blok = xml.substr(a, b - a);
            poz = b + 10;

            string typ, sterowanie;
            if (!wytnijTag(blok, "serviceType", 0, typ)) continue;
            if (!wytnijTag(blok, "controlURL", 0, sterowanie)) continue;
            if (typ.find("WANIPConnection") == string::npos && typ.find("WANPPPConnection") == string::npos) continue;

            // WANIPConnection jest lepsze niz WANPPPConnection - jesli sa oba, bierzemy pierwsze.
            if (znaleziono && typ.find("WANIPConnection") == string::npos) continue;

            Url cel = podstawa;
            if (male(sterowanie).rfind("http://", 0) == 0) {
                if (!rozbierzUrl(sterowanie, cel)) continue;
                // Adres sterowania musi lezec na TYM SAMYM urzadzeniu co opis (od 0.27) - inaczej zlosliwy
                // opis mogl skierowac nasze zadania SOAP na dowolna usluge w sieci lokalnej albo na loopback.
                if (cel.host != baza.host) continue;
            } else if (!sterowanie.empty() && sterowanie[0] == '/') {
                cel.sciezka = sterowanie;
            } else {
                // sciezka wzgledna wobec katalogu bazowego
                string katalog = podstawa.sciezka.substr(0, podstawa.sciezka.rfind('/') + 1);
                cel.sciezka = katalog + sterowanie;
            }
            // Sciezka sterowania trafia do linii zadania HTTP - tylko bezpieczne znaki (bez CR/LF i spacji).
            if (cel.sciezka.empty() || cel.sciezka[0] != '/' || cel.sciezka.size() > 512
                || !all_of(cel.sciezka.begin(), cel.sciezka.end(), czyBezpiecznyZnakUrl)) continue;
            if (cel.host != baza.host) continue; // takze gdy opis ma <URLBase> z innego hosta

            brama.host = cel.host;
            brama.port = cel.port;
            brama.sciezkaSterowania = cel.sciezka;
            brama.typUslugi = typ;
            znaleziono = true;
            if (typ.find("WANIPConnection") != string::npos) break;
        }
        return znaleziono;
    }
}

namespace {
    // Adres z sieci LOKALNEJ (RFC 1918: 10/8, 172.16/12, 192.168/16) zapisany jako literal IPv4. Router
    // z opisu UPnP musi byc takim adresem - bez nazw hostow (DNS), bez loopbacka (127.x), link-local,
    // CGNAT i adresow publicznych (od 0.27; dawniej sprawdzane dopiero PO pobraniu opisu z adresu z "LOCATION").
    bool czyLokalnyLiteralIPv4(const string& host) {
        in_addr a;
        if (inet_pton(AF_INET, host.c_str(), &a) != 1) return false;
        const unsigned long v = ntohl(a.s_addr);
        const unsigned b1 = (v >> 24) & 0xFF, b2 = (v >> 16) & 0xFF;
        return b1 == 10 || (b1 == 172 && b2 >= 16 && b2 <= 31) || (b1 == 192 && b2 == 168);
    }

    // Adres zewnetrzny od routera trafia do tekstu w oknie - tylko poprawny literal IPv4.
    bool czyLiteralIPv4(const string& tekst) {
        in_addr a;
        return tekst.size() <= 15 && inet_pton(AF_INET, tekst.c_str(), &a) == 1;
    }
}

bool czyAdresPrywatnyIPv4(const string& ip) {
    in_addr a;
    if (inet_pton(AF_INET, ip.c_str(), &a) != 1) return false;
    unsigned long v = ntohl(a.s_addr);
    unsigned b1 = (v >> 24) & 0xFF, b2 = (v >> 16) & 0xFF;
    if (b1 == 0 || b1 == 10 || b1 == 127) return true;
    if (b1 == 172 && b2 >= 16 && b2 <= 31) return true;
    if (b1 == 192 && b2 == 168) return true;
    if (b1 == 100 && b2 >= 64 && b2 <= 127) return true;
    if (b1 == 169 && b2 == 254) return true;
    return false;
}

WynikUpnp otworzPortUpnp(int port, const string& opis, const function<bool()>& przerwij) {
    WynikUpnp wynik;
    SieciWinsock sieci;
    if (!sieci.ok) { wynik.blad = "brak biblioteki sieciowej"; return wynik; }

    // Zadania HTTP w tym watku sprawdzaja `przerwij` (patrz zapytanieHttp) - wskaznik na funkcje wywolujacego
    // jest wazny przez cale to wywolanie; po wyjsciu czyscimy go.
    struct StrazPrzerwania {
        explicit StrazPrzerwania(const function<bool()>* p) { biezacePrzerwanie = p; }
        ~StrazPrzerwania() { biezacePrzerwanie = nullptr; }
    } strazPrzerwania(&przerwij);

    const string lokalnyIp = mojAdresIpLokalny();
    if (lokalnyIp.empty()) { wynik.blad = "nie udalo sie ustalic adresu w sieci lokalnej"; return wynik; }

    vector<string> adresyOpisow = wyszukajRoutery(lokalnyIp, przerwij);
    if (adresyOpisow.empty()) { wynik.blad = "brak odpowiedzi routera na wyszukiwanie UPnP"; return wynik; }

    Brama brama;
    brama.lokalnyIp = lokalnyIp;
    string ostatniBlad = "router nie udostepnia uslugi przekierowania portow";
    for (const string& location : adresyOpisow) {
        if (przerwij && przerwij()) { wynik.blad = "przerwano"; return wynik; }
        Url url;
        if (!rozbierzUrl(location, url)) continue;
        if (!czyLokalnyLiteralIPv4(url.host)) { ostatniBlad = "adres opisu routera spoza sieci lokalnej"; continue; }
        string xml;
        string blad = pobierzOpisUrzadzenia(url, xml);
        if (!blad.empty()) { ostatniBlad = blad; continue; }
        if (znajdzUslugeSterowania(xml, url, brama)) { wynik.znalezionoRouter = true; break; }
    }
    if (!wynik.znalezionoRouter) { wynik.blad = ostatniBlad; return wynik; }

    // Zabezpieczenie przed obcym adresem sterowania: bramka ma lezec w sieci lokalnej.
    if (!czyAdresPrywatnyIPv4(brama.host)) { wynik.blad = "adres routera spoza sieci lokalnej"; wynik.znalezionoRouter = false; return wynik; }

    // Najpierw usuwamy ewentualny stary wpis na ten port (np. po awarii programu albo po zmianie
    // adresu komputera w sieci) - inaczej router zwraca 718 "ConflictInMappingEntry".
    wyslijSoap(brama, "DeletePortMapping", argumentyUsuniecia(port));
    if (przerwij && przerwij()) { wynik.blad = "przerwano"; return wynik; }

    // Wpis bezterminowy (0); czesc routerow go odrzuca - wtedy prosimy o godzine i odnawiamy.
    int dzierzawa = 0;
    OdpowiedzSoap odp = wyslijSoap(brama, "AddPortMapping", argumentyDodania(port, lokalnyIp, opis, 0));
    if (odp.http != 200) {
        dzierzawa = 3600;
        odp = wyslijSoap(brama, "AddPortMapping", argumentyDodania(port, lokalnyIp, opis, dzierzawa));
    }
    if (odp.http != 200) {
        wynik.blad = odp.http < 0 ? "router nie odpowiada"
                                  : "router odmowil (HTTP " + to_string(odp.http) +
                                    (odp.kodUpnp ? ", kod UPnP " + to_string(odp.kodUpnp) : "") + ")";
        return wynik;
    }

    wynik.sukces = true;
    wynik.dzierzawaSekund = dzierzawa;

    OdpowiedzSoap ip = wyslijSoap(brama, "GetExternalIPAddress", "");
    string adres;
    if (ip.http == 200 && wytnijTag(ip.tresc, "NewExternalIPAddress", 0, adres) && adres != "0.0.0.0" && czyLiteralIPv4(adres)) {
        wynik.adresZewnetrzny = adres;
        wynik.adresZewnetrznyPrywatny = czyAdresPrywatnyIPv4(adres);
    }

    {
        lock_guard<mutex> blokada(mutexBramy);
        brama.ustawiona = true;
        zapamietanaBrama = brama;
    }
    return wynik;
}

bool odnowPortUpnp(int port, const string& opis) {
    SieciWinsock sieci;
    if (!sieci.ok) return false;
    Brama brama;
    {
        lock_guard<mutex> blokada(mutexBramy);
        if (!zapamietanaBrama.ustawiona) return false;
        brama = zapamietanaBrama;
    }
    OdpowiedzSoap odp = wyslijSoap(brama, "AddPortMapping", argumentyDodania(port, brama.lokalnyIp, opis, 3600));
    return odp.http == 200;
}

void zamknijPortUpnp(int port) {
    SieciWinsock sieci;
    if (!sieci.ok) return;
    Brama brama;
    {
        lock_guard<mutex> blokada(mutexBramy);
        if (!zapamietanaBrama.ustawiona) return;
        brama = zapamietanaBrama;
        zapamietanaBrama.ustawiona = false;
    }
    wyslijSoap(brama, "DeletePortMapping", argumentyUsuniecia(port));
}
