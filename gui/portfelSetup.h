#pragma once

// Jesli nie ma jeszcze pliku portfela (pierwsze uruchomienie w tym
// folderze), pyta uzytkownika: nowy portfel, czy odtworzenie z frazy.
// Tworzy plik portfela PRZED utworzeniem MainWindow, ktore go potem
// normalnie wczyta. Jesli uzytkownik anuluje oba okna (albo zapis na dysk
// sie nie uda), portfel NIE zostaje utworzony - main.cpp sprawdza to po
// powrocie z tej funkcji i zamyka aplikacje zamiast wpuszczac do MainWindow
// (patrz main.cpp: sprawdzenie QFile::exists PLIK_PORTFELA). Dzieki temu
// user nigdy nie dostaje portfela bez znanej mu frazy odzyskiwania.
void skonfigurujPortfelJesliBrak();
