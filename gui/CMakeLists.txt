cmake_minimum_required(VERSION 3.16)

# Numer wersji pochodzi z JEDNEGO miejsca: wersja.iss (#define MyAppVersion "0.27") - to samo czytaja instalatory.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/wersja.iss" EJC_WERSJA_LINIA REGEX "^#define MyAppVersion")
string(REGEX REPLACE ".*\"([0-9][0-9.]*)\".*" "\\1" EJC_WERSJA "${EJC_WERSJA_LINIA}")
if(NOT EJC_WERSJA MATCHES "^[0-9]+\\.[0-9]+")
    message(FATAL_ERROR "Nie mozna odczytac wersji z wersja.iss (znaleziono: '${EJC_WERSJA_LINIA}')")
endif()
# Bez tego sama zmiana numeru w wersja.iss nie wymuszala ponownej konfiguracji i program zostawal ze starym numerem.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/wersja.iss")
project(EuroJackCoin_GUI VERSION ${EJC_WERSJA} LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets LinguistTools)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets LinguistTools)

set(TS_FILES
    EuroJackCoin_GUI_pl_PL.ts
    EuroJackCoin_GUI_en_US.ts
    EuroJackCoin_GUI_de_DE.ts
    EuroJackCoin_GUI_es_ES.ts
    EuroJackCoin_GUI_fr_FR.ts
    EuroJackCoin_GUI_uk_UA.ts
)

set(CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../core)

set(PROJECT_SOURCES
        main.cpp
        mainwindow.cpp
        mainwindow.h
        mainwindow.ui
        ustawienia.cpp
        ustawienia.h
        oknoPowitalne.cpp
        oknoPowitalne.h
        portfelSetup.cpp
        portfelSetup.h
        ${TS_FILES}
        ${CORE_DIR}/portfel.cpp

        ${CORE_DIR}/portfel.h

        ${CORE_DIR}/hex_utils.cpp

        ${CORE_DIR}/hex_utils.h

        ${CORE_DIR}/sha256.cpp

        ${CORE_DIR}/sha256.h

        ${CORE_DIR}/podpis_seeda.cpp

        ${CORE_DIR}/podpis_seeda.h

        ${CORE_DIR}/transakcja.cpp

        ${CORE_DIR}/transakcja.h

        ${CORE_DIR}/blok.cpp

        ${CORE_DIR}/blok.h

        ${CORE_DIR}/blockchain.cpp

        ${CORE_DIR}/blockchain.h

        ${CORE_DIR}/zapis.cpp

        ${CORE_DIR}/zapis.h

        ${CORE_DIR}/konfiguracja.h

        ${CORE_DIR}/siec.cpp

        ${CORE_DIR}/siec.h

        ${CORE_DIR}/synchronizacja.cpp

        ${CORE_DIR}/synchronizacja.h

        ${CORE_DIR}/wezly.cpp

        ${CORE_DIR}/wezly.h

        upnp.cpp
        upnp.h
        ${CORE_DIR}/fraza.cpp

        ${CORE_DIR}/fraza.h

        ${CORE_DIR}/fraza_slowa.h

        ${CORE_DIR}/kwoty.cpp

        ${CORE_DIR}/kwoty.h

        obrazy.qrc
)

# UWAGA: pliki rdzenia (blockchain, blok, transakcja, kwoty, sha256, hex_utils, portfel, fraza, zapis, wezly, siec,
# synchronizacja, konfiguracja.h) sa wspolne z seedem (osobne repozytorium "seed" ma ich kopie - w repozytorium
# publicznym lezy jeden katalog core/ uzywany przez oba). Poprawki w logice rdzenia trzeba zastosowac w obu miejscach.

# 32-bit (np. Qt5/MSVC2019 32-bit dla wsparcia Windows 7) uzywa tego samego
# statycznego libsodium co konsola - 64-bit (Qt6) uzywa osobnej, dynamicznej
# (DLL) wersji zbudowanej wczesniej specjalnie dla tego GUI.
set(LIBSODIUM_32BIT_DIR ${CMAKE_SOURCE_DIR}/../third_party/libsodium CACHE PATH "libsodium (MSVC 32-bit, static)")
set(LIBSODIUM_X64_DIR ${CMAKE_SOURCE_DIR}/../third_party/libsodium_x64 CACHE PATH "libsodium (MSVC 64-bit, DLL)")

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(EuroJackCoin_GUI
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )
# Define target properties for Android with Qt 6 as:
#    set_property(TARGET EuroJackCoin_GUI APPEND PROPERTY QT_ANDROID_PACKAGE_SOURCE_DIR
#                 ${CMAKE_CURRENT_SOURCE_DIR}/android)
# For more information, see https://doc.qt.io/qt-6/qt-add-executable.html#target-creation

    qt_add_translations(EuroJackCoin_GUI
        TS_FILES ${TS_FILES}
        RESOURCE_PREFIX "/i18n"
    )
else()
    if(ANDROID)
        add_library(EuroJackCoin_GUI SHARED
            ${PROJECT_SOURCES}
        )
# Define properties for Android with Qt 5 after find_package() calls as:
#    set(ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
    else()
        add_executable(EuroJackCoin_GUI
            ${PROJECT_SOURCES}
        )
    endif()

    qt5_create_translation(QM_FILES ${CMAKE_SOURCE_DIR} ${TS_FILES})

    # W przeciwienstwie do qt_add_translations (Qt6), Qt5 nie osadza .qm
    # automatycznie jako zasobu - trzeba recznie zbudowac .qrc wskazujacy na
    # skompilowane .qm pod ta sama sciezka ":/i18n/..." ktorej oczekuje main.cpp.
    set(QT5_TRANSLATIONS_QRC "${CMAKE_CURRENT_BINARY_DIR}/translations_qt5.qrc")
    set(QRC_CONTENT "<RCC>\n  <qresource prefix=\"/i18n\">\n")
    foreach(ts_file ${TS_FILES})
        get_filename_component(qm_name ${ts_file} NAME_WE)
        string(APPEND QRC_CONTENT "    <file alias=\"${qm_name}.qm\">${qm_name}.qm</file>\n")
    endforeach()
    string(APPEND QRC_CONTENT "  </qresource>\n</RCC>\n")
    file(WRITE ${QT5_TRANSLATIONS_QRC} "${QRC_CONTENT}")

    qt5_add_resources(QT5_TRANSLATIONS_RCC ${QT5_TRANSLATIONS_QRC})
    target_sources(EuroJackCoin_GUI PRIVATE ${QT5_TRANSLATIONS_RCC})
endif()

target_link_libraries(EuroJackCoin_GUI PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)
target_include_directories(EuroJackCoin_GUI PRIVATE ${CORE_DIR})

# Numer wersji widoczny w tytule okna (ten sam co w instalatorze).
target_compile_definitions(EuroJackCoin_GUI PRIVATE EJC_WERSJA_TEKST="${EJC_WERSJA}")

# Wydanie nie moze zawierac testowych makr EJC_TEST_* (zmieniaja zasady sieci - patrz konfiguracja.h, kontrola #error).
# Budowa testowa: cmake -DEJC_TESTOWY=ON ...
if(NOT EJC_TESTOWY)
    target_compile_definitions(EuroJackCoin_GUI PRIVATE EJC_WYDANIE)
endif()
if(WIN32)
    target_link_libraries(EuroJackCoin_GUI PRIVATE ws2_32)
endif()

if(NOT WIN32)
    # Linux (i w przyszlosci Mac): libsodium z systemu (pakiet libsodium-dev /
    # brew install libsodium), wyszukiwane przez pkg-config.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium)
    find_package(Threads REQUIRED)
    target_link_libraries(EuroJackCoin_GUI PRIVATE PkgConfig::SODIUM Threads::Threads)
elseif(MINGW)
    # Build dla Windows 7 przez MinGW/GCC zamiast MSVC - lokalny MSVC
    # ("Visual Studio 18") jest zbyt nowy i produkuje pliki ktore w ogole
    # nie odpaluja sie na Windows 7 (ani statyczne, ani dynamiczne linkowanie
    # CRT nie pomaga - patrz historia zmian w git). GCC/MinGW nie ma tego
    # problemu w ogole (brak "obslugiwanych wersji Windows" w jego runtime).
    set(LIBSODIUM_MINGW32_DIR ${CMAKE_SOURCE_DIR}/../third_party/libsodium_mingw32 CACHE PATH "libsodium (MinGW 32-bit, static)")
    # _WIN32_WINNT musi byc ustawione (Windows 7 = 0x0601), inaczej naglowki
    # MinGW nie deklaruja inet_pton/inet_ntop (schowane za feature-test macro).
    target_compile_definitions(EuroJackCoin_GUI PRIVATE SODIUM_STATIC _WIN32_WINNT=0x0601 WINVER=0x0601)
    target_include_directories(EuroJackCoin_GUI PRIVATE ${LIBSODIUM_MINGW32_DIR}/include)
    target_link_libraries(EuroJackCoin_GUI PRIVATE ${LIBSODIUM_MINGW32_DIR}/lib/libsodium.a)
    # Statyczne linkowanie libgcc/libstdc++ - .exe nie zalezy od DLL-i MinGW
    # (libgcc_s_dw2-1.dll/libstdc++-6.dll), dziala "od razu" na dowolnym
    # Windows bez dodatkowego redystrybutora. (CELOWO bez samego "-static" -
    # to zmuszaloby linker do statycznego linkowania WSZYSTKIEGO, co
    # kolidowaloby z DLL-ami Qt. "-static-libwinpthread" nie jest rozpoznawane
    # przez ten konkretny driver GCC, wiec libwinpthread-1.dll zostaje
    # dolaczane jako zwykly plik obok .exe zamiast statycznie.)
    target_link_options(EuroJackCoin_GUI PRIVATE -static-libgcc -static-libstdc++)
    # Od 0.27: ASLR i DEP (domyslnie MinGW 8.1 daje naglowek PE bez tych flag, wiec program mial stale adresy
    # i wykonywalny stos - utrudnialo to ochrone przed bledami pamieci). Obslugiwane przez Windows 7.
    target_link_options(EuroJackCoin_GUI PRIVATE -Wl,--dynamicbase -Wl,--nxcompat -Wl,--pic-executable,-e,_WinMainCRTStartup)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    target_compile_definitions(EuroJackCoin_GUI PRIVATE SODIUM_STATIC)
    target_include_directories(EuroJackCoin_GUI PRIVATE ${LIBSODIUM_32BIT_DIR}/include)
    target_link_libraries(EuroJackCoin_GUI PRIVATE ${LIBSODIUM_32BIT_DIR}/lib/libsodium.lib)
else()
    target_include_directories(EuroJackCoin_GUI PRIVATE ${LIBSODIUM_X64_DIR}/include)
    target_link_libraries(EuroJackCoin_GUI PRIVATE
        debug ${LIBSODIUM_X64_DIR}/lib/Debug/libsodium.lib
        optimized ${LIBSODIUM_X64_DIR}/lib/Release/libsodium.lib
    )
    # libsodium jest zlinkowane dynamicznie (DLL) - musi byc obok .exe zeby program wystartowal
    add_custom_command(TARGET EuroJackCoin_GUI POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<IF:$<CONFIG:Debug>,${LIBSODIUM_X64_DIR}/dll/Debug/libsodium.dll,${LIBSODIUM_X64_DIR}/dll/Release/libsodium.dll>"
            "$<TARGET_FILE_DIR:EuroJackCoin_GUI>"
    )
endif()

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.EuroJackCoin_GUI)
endif()
# Ikona pliku .exe.
if(WIN32)
    enable_language(RC)
    target_sources(EuroJackCoin_GUI PRIVATE obrazy/ikona.rc)
    target_include_directories(EuroJackCoin_GUI PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/obrazy)
endif()

set_target_properties(EuroJackCoin_GUI PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS EuroJackCoin_GUI
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(EuroJackCoin_GUI)
endif()
