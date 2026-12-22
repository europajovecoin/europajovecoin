#pragma once
#include <string>
#include <vector>

// Fraza odzyskiwania portfela - 12 slow z listy BIP39, z ktorych mozna
// deterministycznie odtworzyc dokladnie ten sam portfel (klucz publiczny +
// prywatny) w dowolnym miejscu - nowa instalacja, inny komputer - bez
// kopiowania zadnego pliku. Wystarczy zapisac 12 slow na kartce.
//
// Uproszczona wersja prawdziwego BIP39 (bez wbudowanej sumy kontrolnej w
// ostatnim slowie) - jesli fraza jest spisana poprawnie, dziala tak samo jak
// prawdziwy seed phrase w Bitcoinie/Ethereum.

// Losuje 12 slow z listy BIP39 (generator kryptograficzny z libsodium).
std::vector<std::string> wygenerujFraze();

// Sprawdza czy podane slowo jest na liscie BIP39 - do walidacji wpisywanej
// recznie frazy, zeby zlapac literowke zanim uzytkownik zacznie liczyc na
// zlym (innym niz oczekiwany) portfelu.
bool czySlowoNaListaBIP39(const std::string& slowo);

// Liczy 32-bajtowy seed z 12 slow (SHA-256 polaczonej frazy). Ten seed
// zasila crypto_sign_seed_keypair - ta sama fraza zawsze daje ta sama pare
// kluczy.
void fraszaNaSeed(const std::vector<std::string>& slowa, unsigned char seedWyjsciowy[32]);

// Fraza <-> pojedynczy string (slowa oddzielone spacja), do wyswietlania i
// wpisywania w GUI.
std::string fraszaNaTekst(const std::vector<std::string>& slowa);
std::vector<std::string> tekstNaFraze(const std::string& tekst);
