#pragma once
#include <QString>
#include <optional>

// Ekran wyboru jezyka - tylko przy pierwszym uruchomieniu (brak zapisanego
// pliku jezyka). Etykiety przyciskow sa CELOWO nieprzetlumaczone (kazda we
// wlasnym jezyku) - nie da sie przetlumaczyc ekranu wyboru jezyka na jezyk,
// ktory dopiero zostanie wybrany. Zwraca wybrany kod (domyslnie "pl_PL",
// jesli okno zamkniete bez wyboru - nie ma tu co "anulowac").
QString pokazWyborJezyka();

// Proste okno wprowadzajace - logo tekstowe, wersja i pole do wpisania
// wlasnej nazwy uzytkownika (zapamietywane na dysku). Modalne - program
// czeka az user kliknie "Kontynuuj" zanim pokaze glowne okno.
// Zwraca std::nullopt, jesli user zamknal okno bez potwierdzenia (np.
// krzyzykiem) - wywolujacy powinien to odroznic od pustej nazwy (przycisk
// "Kontynuuj" jest zablokowany dopoki pole jest puste, wiec pusta nazwa po
// potwierdzeniu nigdy nie wystapi).
std::optional<QString> pokazOknoPowitalne();
