#pragma once
#include <string>
#include <functional>

// Automatyczne otwieranie portu w routerze (UPnP IGD) - dzieki temu uzytkownik nie musi
// logowac sie do routera i recznie ustawiac przekierowania portu, zeby inni mogli sie z nim
// polaczyc. Dziala tylko tam, gdzie router ma UPnP wlaczone - w kazdym innym przypadku zwraca
// opis niepowodzenia i NICZEGO nie psuje (program dziala dalej, tylko "wychodzaco").
//
// Protokol zaimplementowany recznie na samym Winsock (SSDP po UDP -> opis urzadzenia po HTTP
// -> SOAP AddPortMapping/DeletePortMapping/GetExternalIPAddress), bez zadnej zewnetrznej
// biblioteki i bez natupnp.h - dzieki temu ten sam kod buduje sie i pod MSVC (Win10/11), i pod
// MinGW (Win7).
//
// Wszystkie funkcje BLOKUJA (kilka sekund) - wolac z watku w tle, nigdy z watku GUI.

struct WynikUpnp {
    bool znalezionoRouter = false;   // router odpowiedzial na wyszukiwanie UPnP
    bool sukces = false;             // port zostal otwarty
    std::string adresZewnetrzny;     // adres IP routera od strony internetu (moze byc pusty)
    bool adresZewnetrznyPrywatny = false; // router sam jest za CGNAT - z internetu nikt nie wejdzie
    int dzierzawaSekund = 0;         // 0 = wpis bezterminowy; >0 = trzeba odnawiac (odnowPortUpnp)
    std::string blad;                // krotki opis przyczyny, gdy !sukces
};

// Otwiera w routerze przekierowanie TCP `port` (zewnetrzny) -> ten komputer, `port` (wewnetrzny).
// `przerwij` jest sprawdzane miedzy krokami - gdy zwroci true, funkcja konczy sie szybko.
WynikUpnp otworzPortUpnp(int port, const std::string& opis, const std::function<bool()>& przerwij);

// Odnawia wpis o ograniczonej dzierzawie (po udanym otworzPortUpnp z dzierzawaSekund > 0).
bool odnowPortUpnp(int port, const std::string& opis);

// Usuwa wpis dodany przez otworzPortUpnp. Bezpieczne wywolywac zawsze - gdy nic nie otwarto, nic nie robi.
void zamknijPortUpnp(int port);

// Czy adres IPv4 jest prywatny/lokalny/CGNAT (10/8, 172.16/12, 192.168/16, 100.64/10, 169.254/16,
// 127/8, 0/8) - czyli niedostepny z internetu.
bool czyAdresPrywatnyIPv4(const std::string& ip);
