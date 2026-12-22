# Building

The repository contains no third-party binaries. You need a C++17 compiler and **libsodium** (the program was
developed against 1.0.18 on Linux and 1.0.22 on Windows; any recent 1.0.x release should work). Download libsodium
only from the official site, <https://libsodium.org> (release tarballs and prebuilt Windows packages are listed in its
"Installation" documentation), and verify the signature or checksum published there before use.

## Seed node (Linux)

```bash
sudo apt install g++ make libsodium-dev
make -C seed                       # produces seed/ejc_seed
./seed/ejc_seed --port 1700 --katalog ./data
```

Options: `--port N` (TCP port, default 1700), `--katalog DIR` (data directory: `blockchain.dat`, `wezly.dat`,
`seedy.dat`), `--seed IP:PORT` (another seed to synchronise with; may be repeated). Installing as a systemd
service: `seed/README.md`.

## Tests (Linux)

```bash
bash tests/run_all.sh
```

Needs `g++` and `libsodium-dev`. It builds and runs the unit tests, the wallet tests and the activation-rule /
checkpoint test on synthetic chains.

## Desktop program

The CMake project is `gui/CMakeLists.txt`; it takes the shared sources from `core/`. The program version is
read from `gui/wersja.iss`.

libsodium for Windows builds goes under `third_party/` (ignored by git); paths can be overridden with
`-DLIBSODIUM_MINGW32_DIR=...`, `-DLIBSODIUM_X64_DIR=...`, `-DLIBSODIUM_32BIT_DIR=...`:

| Build | Compiler / Qt | libsodium layout |
|---|---|---|
| Windows 7 or newer, 32-bit | MinGW 8.1 (32-bit) + Qt 5.15 | `third_party/libsodium_mingw32/include`, `third_party/libsodium_mingw32/lib/libsodium.a` (static) |
| Windows 10 or newer, 64-bit | MSVC + Qt 6 | `third_party/libsodium_x64/include`, `lib/Debug/libsodium.lib`, `lib/Release/libsodium.lib`, `dll/Debug/libsodium.dll`, `dll/Release/libsodium.dll` |
| Windows 32-bit MSVC (static) | MSVC + Qt 5 | `third_party/libsodium/include`, `lib/libsodium.lib` |

Windows 7 build (from a Qt/MinGW command prompt):

```bat
cd gui
mkdir build\win7 && cd build\win7
cmake -G "MinGW Makefiles" -DCMAKE_PREFIX_PATH=C:\Qt\5.15.2\mingw81_32 -DCMAKE_BUILD_TYPE=Release ..\..
cmake --build .
```

Windows 64-bit build (Visual Studio developer prompt, Qt 6):

```bat
cd gui
mkdir build\win64 && cd build\win64
cmake -G "NMake Makefiles" -DCMAKE_PREFIX_PATH=C:\Qt\6.11.1\msvc2022_64 -DCMAKE_BUILD_TYPE=Release ..\..
cmake --build .
```

Linux: the CMake file finds libsodium through `pkg-config` (`libsodium-dev`) and Qt through the usual packages
(`qtbase5-dev` + `qttools5-dev`, or Qt 6). The Linux desktop build (AppImage) is not covered by the automated tests.

### Release builds and test macros

CMake defines `EJC_WYDANIE` for every build unless `-DEJC_TESTOWY=ON` is given. A release build refuses to
compile (`#error` in `core/konfiguracja.h`) if any `EJC_TEST_*` macro (accelerated clock, different activation date,
different checkpoints, ...) changes the consensus constants.

### Installers (Windows)

`gui/zbuduj_instalator_win7.bat` and `gui/zbuduj_instalator.bat` build a Release version, collect the Qt libraries
with `windeployqt` and run Inno Setup (`instalator_win7.iss`, `instalator.iss`). Adjust the tool paths at the top
of the scripts to your machine. The installers are unsigned (Windows SmartScreen will warn). The version number
comes from `gui/wersja.iss`; an installer for an existing version number is not overwritten.
Ship `LICENSE` and `THIRD_PARTY_NOTICES.md` with every binary distribution (the Inno scripts do).
