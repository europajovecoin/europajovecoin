#pragma once
#include <string>
#include <vector>

struct Wezel {
    std::string ip;
    int port;
    std::string kluczPubliczny;      // puste = nieznany (np. stary wpis sprzed tej funkcji)
    std::string nazwaUzytkownika;    // puste = nieznana (nazwa moze zawierac spacje)
};

// Wczytuje liste znanych wezlow z pliku (jedna linia = "ip port klucz nazwa",
// gdzie klucz/nazwa to "-" jesli nieznane; starsze pliki z mniejsza liczba
// kolumn tez dzialaja - brakujace pola zostaja puste). Zwraca pusta liste
// jesli plik nie istnieje.
std::vector<Wezel> wczytajZnaneWezly(const std::string& nazwaPliku);

// Dopisuje nowy wezel do pliku - pomija, jesli dokladnie taki (ip, port) juz
// jest znany, zeby automatyczne wykrywanie/wymiana wezlow nie zapychala pliku
// powtorzeniami. Jesli wezel JUZ jest znany, ale bez klucza/nazwy, a teraz je
// podajemy - dopisuje brakujace pola do istniejacego wpisu (przydatne, gdy
// najpierw poznalismy sam adres, a reszte dopiero pozniej).
void dodajZnanyWezel(const std::string& nazwaPliku, const std::string& ip, int port,
                      const std::string& kluczPubliczny = "", const std::string& nazwaUzytkownika = "");

// Nadpisuje CALY plik podana lista wezlow (w przeciwienstwie do dodajZnanyWezel,
// ktore tylko dopisuje). Uzywane do czyszczenia listy (np. usuwania blednych wpisow).
void nadpiszZnaneWezly(const std::string& nazwaPliku, const std::vector<Wezel>& wezly);

// Usuwa z pliku pojedynczy wezel o podanym (ip, port) - np. na zyczenie
// uzytkownika z listy w GUI. Nic nie robi, jesli taki wpis nie istnieje.
void usunZnanyWezel(const std::string& nazwaPliku, const std::string& ip, int port);

// Zamienia liste wezlow na tekst do przeslania siecia (ten sam format co
// plik: jedna linia "ip port klucz nazwa") i z powrotem.
std::string serializujWezly(const std::vector<Wezel>& wezly);
std::vector<Wezel> deserializujWezly(const std::string& dane);

// --- Higiena listy wezlow (wymiana z innymi wezlami przez internet) ---

// Maksymalna liczba wpisow w pliku znanych wezlow - ochrona przed zasmieceniem
// listy (np. przez wezel zalewajacy nas tysiacami falszywych adresow). Po
// osiagnieciu limitu nowe wpisy sa ignorowane (wczesniejsze zostaja).
constexpr size_t MAKS_ZNANYCH_WEZLOW = 200;

// Ile wezlow wysylamy w jednej wymianie i ile najwyzej przyjmujemy z jednej wiadomosci.
constexpr size_t MAKS_WEZLOW_W_WYMIANIE = 100;

// Do ilu (najnowszych) znanych wezlow rozglaszamy nowy blok.
constexpr size_t MAKS_WEZLOW_ROZGLOSZENIA = 30;

// Limity pol wpisu (od 0.21) - bez nich jeden obcy wezel mogl podrzucic "nazwe" o
// rozmiarze setek MB, ktora rozchodzila sie po calej sieci. Wpis z za dlugim adresem
// albo kluczem w zlym formacie jest odrzucany/czyszczony, nazwa przycinana.
constexpr size_t MAKS_DLUGOSC_LINII_WEZLA = 300;
constexpr size_t MAKS_DLUGOSC_NAZWY_WEZLA = 32; // w znakach (UTF-8)

// Czy adres otrzymany OD INNEGO WEZLA ma sens zapamietac. Odrzuca: nazwy zamiast
// adresow IP, porty < 1024 (nie wolno nas uzywac do lacenia sie z uslugami typu
// SSH/HTTP na cudzych serwerach), adresy lokalne/zarezerwowane (127.x, 0.x,
// 169.254.x.x, multicast, ::1, fe80::, ff..), oraz adresy PRYWATNE (192.168.x.x,
// 10.x, 172.16-31.x, 100.64/10, fc00::/7), ktore nie leza w tej samej podsieci /24 co
// `mojAdresLokalny` - dla kogos z zewnatrz taki adres jest bezuzyteczny, a u nas
// wskazywalby na przypadkowe urzadzenie w CUDZEJ sieci domowej.
// (Wezly z naszej sieci lokalnej wykrywa osobny mechanizm - broadcast - bez tego filtru.)
bool czyAdresWezlaDoWymiany(const std::string& ip, int port, const std::string& mojAdresLokalny);

// Czy to adres z sieci lokalnej (prywatny IPv4: 10.x, 172.16-31.x, 192.168.x).
// Tylko takie wezly pokazujemy na liscie "Znany odbiorca" - ich klucz i nazwa przyszly
// z naszej sieci domowej, a nie od obcego wezla z internetu.
bool czyAdresSieciLokalnej(const std::string& ip);

// Ostatnie `ile` wpisow listy (najnowsze sa na koncu pliku) - do wysylania ograniczonej listy.
std::vector<Wezel> ostatnieWezly(const std::vector<Wezel>& wezly, size_t ile);

// Ile NOWYCH adresow przyjmujemy z jednej wiadomosci obcego wezla (od 0.27). Wymiana wysyla do
// MAKS_WEZLOW_W_WYMIANIE wpisow, ale przyjmowanie wszystkich pozwalalo dwiema wiadomosciami
// zapelnic cala liste (MAKS_ZNANYCH_WEZLOW) cudzymi, zatrutymi adresami.
constexpr size_t MAKS_NOWYCH_WEZLOW_Z_WIADOMOSCI = 10;

// Oczyszcza tekst podany przez uzytkownika/obcy wezel (pseudonim, nazwa) - od 0.27 jedno miejsce
// dla calej sieci. Poprawny UTF-8 (bledne bajty sa pomijane), bez znakow sterujacych, bez znakow
// niewidocznych i zmieniajacych kierunek tekstu (zero-width, RTL/LTR, BOM, tagi...), rozne spacje
// (NBSP, em space...) zamieniane na zwykla, wielokrotne spacje sklejane, bez spacji na brzegach.
// Najwyzej `maksZnakow` znakow ORAZ `maksBajtow` bajtow (bajty kontynuacji UTF-8 tez sa liczone -
// dawniej nie byly, co pozwalalo wyslac "pseudonim" o rozmiarze megabajtow).
std::string oczyscTekstUzytkownika(const std::string& tekst, size_t maksZnakow, size_t maksBajtow);

// "Szkielet" pseudonimu do wykrywania PODOBNYCH nazw (od 0.27): male litery, bez ogonkow i znakow
// diakrytycznych, litery cyrylicy/greckie wygladajace jak lacinskie ("Kamil" z cyrylicznym "a") i
// mylone znaki (I, l, 1, |, i oraz 0, o) sprowadzone do jednej postaci. Dwa pseudonimy o tym samym
// szkielecie wygladaja podobnie - pokazujemy ostrzezenie, ze ktos moze sie podszywac. To NIE jest
// pelna tablica "confusables" Unicode (tylko jezyki programu i najczestsze podmiany).
std::string szkieletPseudonimu(const std::string& pseudonimUtf8);

// Ostateczna (kanoniczna) postac adresu IP wezla: IPv4 bez zmian, IPv6 jako 8 grup hex malymi
// literami bez skracania ("::" rozwiniete) - ten sam adres zapisany roznie nie zajmuje wielu miejsc
// na liscie. Pusty wynik = to nie jest poprawny adres IP.
std::string kanonicznyAdresIp(const std::string& ip);
