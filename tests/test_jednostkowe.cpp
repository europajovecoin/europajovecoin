// Testy jednostkowe filtrow z wezly.cpp (0.27): oczyscTekstUzytkownika, kanonicznyAdresIp, czyAdresWezlaDoWymiany.
// Budowa: g++ -std=c++17 -I<src> test_jednostkowe.cpp <src>/wezly.cpp -o test_jednostkowe
#include <iostream>
#include <string>
#include "wezly.h"

using namespace std;
static int bledy = 0, razem = 0;

#define SPRAWDZ(warunek, opis) do { razem++; if (!(warunek)) { bledy++; cout << "BLAD: " << opis << "\n"; } } while (0)

static string o(const string& t) { return oczyscTekstUzytkownika(t, 32, 128); }

int main() {
    // --- pseudonimy ---
    SPRAWDZ(o("Kamil") == "Kamil", "zwykly pseudonim");
    SPRAWDZ(o("  Ka   mil  ") == "Ka mil", "spacje brzegowe i wielokrotne");
    SPRAWDZ(o(string("a") + string(5000000, '\x80')) == "a", "5 MB bajtow kontynuacji UTF-8 -> tylko 'a'");
    SPRAWDZ(o("Ka\xE2\x80\x8Bmil") == "Kamil", "zero-width space usuniete");
    SPRAWDZ(o("\xE2\x80\xAE" "liman") == "liman", "RLO (zmiana kierunku) usuniete");
    SPRAWDZ(o("Ka\xC2\xA0mil") == "Ka mil", "NBSP -> zwykla spacja");
    SPRAWDZ(o("Ka\xE3\x80\x80mil") == "Ka mil", "spacja ideograficzna -> zwykla spacja");
    SPRAWDZ(o("Zażółć gęślą") == "Zażółć gęślą", "polskie litery zostaja");
    SPRAWDZ(o("A\xF0\x9F\x98\x80" "B") == "A\xF0\x9F\x98\x80" "B", "emoji (4 bajty) zostaje");
    SPRAWDZ(o("\xC0\x80") == "", "overlong NUL odrzucony");
    SPRAWDZ(o("\xED\xA0\x80") == "", "surogat odrzucony");
    SPRAWDZ(o("\xF4\x90\x80\x80") == "", "powyzej U+10FFFF odrzucony");
    SPRAWDZ(o(string("a\nb\0c", 5)) == "abc", "znaki sterujace i NUL usuniete");
    SPRAWDZ(o("\xEF\xBB\xBF" "Ala") == "Ala", "BOM usuniety");
    SPRAWDZ(o(string(40, 'a')) == string(32, 'a'), "limit 32 znakow");
    { string wej; for (int i = 0; i < 40; i++) wej += "\xF0\x9F\x98\x80"; string w = o(wej);
      SPRAWDZ(w.size() == 128, "40 emoji -> 32 znaki = 128 bajtow (jest " + to_string(w.size()) + ")"); }
    { string wej; for (int i = 0; i < 100; i++) wej += "\xC5\xBC"; string w = o(wej);
      SPRAWDZ(w.size() == 64, "100 x 'z' z kropka -> 32 znaki = 64 bajty"); }
    SPRAWDZ(o("") == "" && o("   ") == "", "puste");
    SPRAWDZ(oczyscTekstUzytkownika(string(2000000, 'x'), 32, 128) == string(32, 'x'), "2 MB zwyklych znakow -> 32");

    // --- szkielety pseudonimow (wykrywanie podobnych nazw) ---
    SPRAWDZ(szkieletPseudonimu("Kamil") == szkieletPseudonimu("K\xD0\xB0mil"), "Kamil == K(cyrylica a)mil");
    SPRAWDZ(szkieletPseudonimu("Michal") == szkieletPseudonimu("Micha\xC5\x82"), "Michal == Michal(l z kreska)");
    SPRAWDZ(szkieletPseudonimu("Ilona") == szkieletPseudonimu("llona") && szkieletPseudonimu("Ilona") == szkieletPseudonimu("1lona"), "Ilona == llona == 1lona");
    SPRAWDZ(szkieletPseudonimu("Rob0t") == szkieletPseudonimu("Robot"), "0 == o");
    SPRAWDZ(szkieletPseudonimu("\xEF\xBC\xAB" "amil") == szkieletPseudonimu("Kamil"), "pelnoszerokie K");
    SPRAWDZ(szkieletPseudonimu("\xCE\x9F" "lek") == szkieletPseudonimu("Olek"), "grecka Omikron == O");
    SPRAWDZ(szkieletPseudonimu("Zażółć") == szkieletPseudonimu("Zazolc"), "polskie ogonki");
    SPRAWDZ(szkieletPseudonimu("Jan") != szkieletPseudonimu("Jon"), "rozne imiona sie roznia");
    SPRAWDZ(szkieletPseudonimu("Ala") != szkieletPseudonimu("Alan"), "dluzsza nazwa sie roznia");
    SPRAWDZ(szkieletPseudonimu("").empty(), "pusty");

    // --- adresy: postac kanoniczna ---
    SPRAWDZ(kanonicznyAdresIp("010.0.0.1") == "10.0.0.1", "IPv4 z zerem wiodacym");
    SPRAWDZ(kanonicznyAdresIp("2001:DB8::1") == "2001:db8:0:0:0:0:0:1", "IPv6 skrot + wielkie litery");
    SPRAWDZ(kanonicznyAdresIp("::1") == "0:0:0:0:0:0:0:1", "::1");
    SPRAWDZ(kanonicznyAdresIp("::") == "0:0:0:0:0:0:0:0", "::");
    SPRAWDZ(kanonicznyAdresIp("1::") == "1:0:0:0:0:0:0:0", "1::");
    SPRAWDZ(kanonicznyAdresIp("1:2:3:4:5:6:7:8") == "1:2:3:4:5:6:7:8", "pelny zapis");
    SPRAWDZ(kanonicznyAdresIp("::ffff:1.2.3.4") == "0:0:0:0:0:ffff:102:304", "v4-mapped z kropkami");
    SPRAWDZ(kanonicznyAdresIp(kanonicznyAdresIp("2a02:1234::abcd")) == kanonicznyAdresIp("2a02:1234::abcd"), "idempotentne");
    for (const char* zly : { "", "1:2:3", "1::2::3", "12345::1", ":1", "1:", "::g", "gggg::", ":::", "1:2:3:4:5:6:7:8:9", "1.2.3", "fe80::1%eth0", "host.example" })
        SPRAWDZ(kanonicznyAdresIp(zly).empty(), string("niepoprawny adres odrzucony: '") + zly + "'");

    // --- adresy: ktore nadaja sie do wymiany ---
    // (obejscia IPv6 z przegladu 27.11: v4-mapped, metadane chmury, ::0001, NAT64, 6to4)
    for (const char* zly : { "0:0:0:0:0:ffff:7f00:1", "::ffff:a9fe:a9fe", "::0001", "64:ff9b::7f00:1", "2002:7f00:1::1",
                             "::1", "::", "fe80::1", "fc00::1", "fd12:3456::1", "ff02::1", "2001:db8::1", "2001::1", "2001:1::1",
                             "3fff::1", "100::1", "192.0.2.1", "198.18.0.1", "198.19.1.1", "203.0.113.5", "198.51.100.7", "127.0.0.1",
                             "10.1.2.3", "169.254.169.254", "0.0.0.0", "224.0.0.1", "255.255.255.255", "nazwa-hosta" })
        SPRAWDZ(!czyAdresWezlaDoWymiany(zly, 1700, ""), string("adres odrzucony: ") + zly);
    for (const char* dobry : { "2a02:1234::1", "2606:4700::1111", "2001:4860:4860::8888", "85.255.1.210", "8.8.8.8" })
        SPRAWDZ(czyAdresWezlaDoWymiany(dobry, 1700, ""), string("adres przyjety: ") + dobry);
    SPRAWDZ(!czyAdresWezlaDoWymiany("8.8.8.8", 80, ""), "port < 1024 odrzucony");
    SPRAWDZ(!czyAdresWezlaDoWymiany("8.8.8.8", 70000, ""), "port > 65535 odrzucony");
    SPRAWDZ(czyAdresWezlaDoWymiany("192.168.1.5", 1700, "192.168.1.9"), "prywatny w naszej podsieci /24 - przyjety (jak dotad)");
    SPRAWDZ(!czyAdresWezlaDoWymiany("192.168.2.5", 1700, "192.168.1.9"), "prywatny z innej podsieci - odrzucony");

    cout << "Testy jednostkowe: " << razem << ", bledy: " << bledy << "\n";
    return bledy == 0 ? 0 : 1;
}
