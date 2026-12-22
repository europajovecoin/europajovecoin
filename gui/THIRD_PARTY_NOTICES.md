# Third-party software

EuropaJoveCoin itself is released under the MIT License (see `LICENSE`). It uses the components below.
Each component keeps its own license; this file only lists them. When you distribute binaries
(installers, AppImage, ...), ship this file and `LICENSE` with them.

## libsodium (ISC License)

Cryptography: Ed25519 signatures, Argon2id password hashing, XChaCha20-Poly1305, random numbers.
Project: <https://libsodium.org> - copyright Frank Denis and contributors, ISC License.
The license text is part of every libsodium distribution (file `LICENSE`); keep it with any copy of
libsodium you redistribute. The source repository does **not** contain libsodium binaries - download the
official release (see `docs/BUILDING.md`) and verify its signature/checksum as described on libsodium.org.

## Qt (LGPL v3 / GPL v3 / commercial)

The graphical program is built with Qt (Qt 5.15 for the Windows 7 build, Qt 6 for the 64-bit build)
and uses it **as shared libraries (DLLs)** under the GNU LGPL v3. You may replace the Qt libraries
shipped next to the program with your own build of the same Qt version. Qt sources and license texts:
<https://www.qt.io/download-open-source> and <https://doc.qt.io/qt-6/lgpl.html>.

## MinGW-w64 runtime (Windows 7 / 32-bit build)

The 32-bit build is compiled with GCC from MinGW-w64. The runtime libraries it links or ships
(`libgcc`, `libstdc++`: GPL v3 with the GCC Runtime Library Exception; `libwinpthread`: MIT/BSD-style)
are part of the MinGW-w64 / GCC projects: <https://www.mingw-w64.org>, <https://gcc.gnu.org>.

## Microsoft Visual C++ Redistributable (64-bit build)

The 64-bit installer includes `vc_redist.x64.exe` distributed under Microsoft's redistribution terms.

## BIP-0039 English word list

The 2048-word list used for recovery phrases comes from BIP-0039
(<https://github.com/bitcoin/bips/blob/master/bip-0039/english.txt>); see the BIPs repository for its terms.
The recovery phrase derivation in EuropaJoveCoin is a simplified variant of BIP-0039 (no checksum word,
no PBKDF2) - see `docs/CONSENSUS.md`, section "Wallet".
