# EuropaJoveCoin (EJC)

Eksperymentalna kryptowaluta napisana od zera w C++: własny łańcuch bloków z dowodem pracy, sieć
peer-to-peer, portfel i koparka z graficznym interfejsem Qt oraz bezokienkowy węzeł „seed" dla Linuksa.
To projekt hobbystyczny i edukacyjny. Dawniej nazywał się EuroJackCoin, dlatego część nazw plików, folderów
i identyfikatorów w kodzie nadal go używa. [English version](README.md)

> **Przeczytaj najpierw**
>
> * To oprogramowanie eksperymentalne, działające w małej sieci testowej. **EJC nie ma żadnej wartości pieniężnej**:
>   nie jest sprzedawany, nie było ICO, przedsprzedaży ani premine, a nic w tym repozytorium nie jest ofertą
>   inwestycyjną ani poradą finansową.
> * Kod **nie przeszedł niezależnego audytu**. Nie używaj go do ochrony czegokolwiek wartościowego.
> * Program (koparka i portfel) powstał przy użyciu sztucznej inteligencji.
> * Projekt **nie ma żadnego związku z loterią Eurojackpot** (wcześniejsza robocza nazwa zawierała „Eurojack"),
>   jej organizatorami ani innymi właścicielami znaków towarowych.

## Aktualności

* **27.12.2026 - wersja 0.37:** wbudowany seed podpisuje teraz swoje odpowiedzi, więc nikt „po drodze" nie podmieni
  listy węzłów ani nie sfałszuje potwierdzenia pieczątki. Zmiana jest w pełni wstecznie zgodna: starsze programy
  działają jak dotąd. Zobacz [opis wydania i pliki do pobrania](https://github.com/europajovecoin/europajovecoin/releases/tag/v0.37)
  oraz [historię zmian](CHANGELOG.md).

## Co tu jest

* **Własny łańcuch bloków**: dowód pracy SHA-256, docelowo 1 blok na 60 s, korekta trudności co 60 bloków,
  wygrywa łańcuch z największą sumą pracy, nagroda za blok 50 EJC połowiona co 2 102 400 bloków
  (łącznie ok. 210,24 mln EJC).
* **Podpisy Ed25519** (libsodium); adres to po prostu klucz publiczny zapisany jako 64 znaki hex.
* **Portfel** z 12-wyrazową frazą odzyskiwania i opcjonalnym hasłem (Argon2id + XChaCha20-Poly1305).
* **Protokół P2P** przez TCP (domyślnie port 1700): synchronizacja przyrostowa, wymiana węzłów, opcjonalne
  UPnP, wykrywanie w sieci lokalnej, opcjonalna lista „kto jest w sieci" z seedów.
* **Program okienkowy Qt** (Qt 5.15 / Qt 6): portfel, koparka, przeglądarka łańcucha, zakładka sieci;
  języki: polski, angielski, niemiecki, hiszpański, francuski, ukraiński.
* **Poczekalnia przelewów**: przelew jest rozsyłany do seedów i innych węzłów, a wkłada go do bloku ten węzeł,
  który kopie jako następny, więc portfel, który sam nie kopie (np. na telefonie), też może wysyłać.
* **Seed** dla Linuksa (`seed/`): mały demon, który przechowuje łańcuch, przekazuje dane dalej i pozwala nowym
  węzłom znaleźć sieć.

## Układ repozytorium

| Katalog | Zawartość |
|---|---|
| `core/` | Wspólny kod C++: bloki, transakcje, portfel, walidacja łańcucha, sieć i synchronizacja (używany przez GUI i seed) |
| `gui/` | Program okienkowy Qt, skrypty instalatorów (Inno Setup), tłumaczenia |
| `seed/` | Seed dla Linuksa (`main.cpp`, `Makefile`, usługa `systemd`, skrypt instalacji) |
| `tests/` | Testy automatyczne (jednostkowe, portfel, zasady od daty i checkpointy) |
| `docs/` | `BUILDING.md`, `PROTOCOL.md` (protokół sieciowy), `CONSENSUS.md` (zasady, format portfela, ograniczenia) |

## Szybki start

Seed na Debianie/Ubuntu:

```bash
sudo apt install g++ make libsodium-dev
make -C seed
./seed/ejc_seed --port 1700 --katalog ./dane      # --katalog = katalog z danymi
```

Program okienkowy: [docs/BUILDING.md](docs/BUILDING.md) (Windows 7+ z MinGW i Qt 5.15, Windows 10+ z MSVC i Qt 6,
Linux z Qt i libsodium). Binaria libsodium **nie** są częścią repozytorium - instrukcja budowania mówi, skąd je wziąć.

Gotowe instalatory (Windows 10/11, Windows 7, AppImage dla Linuksa) są dołączane do wydań (Releases) tego
repozytorium, gdy są dostępne. **Nie są podpisane cyfrowo**, więc Windows SmartScreen pokaże ostrzeżenie o nieznanym
wydawcy; przed uruchomieniem porównaj sumę SHA-256 pliku z podaną w opisie wydania.

Testy (Linux, wymaga `g++` i `libsodium-dev`):

```bash
bash tests/run_all.sh
```

## Ograniczenia (uczciwa lista)

* Maleńka sieć i kopanie samym procesorem: jeden komputer o skromnej mocy może ją zdominować, dlatego historię
  chronią tylko **checkpointy** dopisywane w kolejnych wydaniach i, od wersji 0.35, automatyczna lokalna „pieczątka":
  węzeł zapamiętuje blok leżący ok. 1440 bloków (mniej więcej dobę) pod szczytem, stawia ją tylko wtedy, gdy wbudowany
  seed ma ten sam blok, i odrzuca łańcuchy, które się tam różnią. Pieczątka to ochrona lokalna, nie zasada sieci;
  nowy węzeł ma tylko checkpointy.
* Brak opłat i pełnej puli transakcji: oczekujące przelewy czekają w małej poczekalni przekazywanej między seedami
  i węzłami, bez kolejności ważności, a dopóki przelew nie jest przykryty kilkoma blokami, reorganizacja łańcucha
  może go jeszcze cofnąć.
* Protokół nie jest szyfrowany, a między zwykłymi węzłami nie jest uwierzytelniany; ktoś w środku połączenia może
  gubić lub zmieniać dane poza łańcuchem (lista „kto jest w sieci", adresy węzłów). Od 0.37 odpowiedzi wbudowanego
  seeda są podpisane (docs/PROTOCOL.md), więc program 0.37 nie ufa od niego sfałszowanej liście węzłów ani liście
  obecnych. Sam łańcuch jest zawsze w pełni sprawdzany.
* Jeden wbudowany seed, brak seedów DNS.
* Cały łańcuch leży w pamięci - problem po kilkuset tysiącach bloków.
* Fraza odzyskiwania to uproszczona wersja BIP-39 (bez słowa kontrolnego i bez PBKDF2).
* Brak audytu; specyfikacja tylko w dokumentach z `docs/`.

## Bezpieczeństwo

Luk **nie** zgłaszaj w publicznych zgłoszeniach (issues) - zobacz [SECURITY.md](SECURITY.md).

## Licencja

MIT - plik [LICENSE](LICENSE). Składniki zewnętrzne: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
