# Tests

`bash tests/run_all.sh` (Linux, WSL or MSYS2 with `g++` and `libsodium-dev`).

| File | What it checks |
|---|---|
| `test_jednostkowe.cpp` | Node-list filters (IPv4/IPv6 classification, canonical addresses), nickname sanitising and look-alike detection |
| `test_podpis.cpp` | Seed answer signatures (`podpis_seeda`): request number `LOS`, signing and verification, replay with another number, wrong key, altered or cut-off answer, 8 MB answer |
| `test_podpis_siec.cpp` | Network test (Linux/WSL, not part of `run_all.sh`): a program (client) against a seed with signatures, against an old seed, and against a "man in the middle" relay that alters the node list, strips the signature or replays an old answer |
| `test_portfel.cpp` | Wallet files: plain and encrypted, wrong password, damaged ciphertext, file permissions (ACL via `icacls` on Windows), curve-point check of addresses |
| `test_fork.cpp` | Activation rules (exactly one reward, fixed reward text, minimum transfer) and checkpoints on generated chains; the run script compares the results with the expected table (`przed_*` variants break the rules *before* the activation block and must stay valid; with the checkpoint they differ before block 50 and are rejected) |
| `chain_check.cpp` | Utility: validates a `blockchain.dat` with the current rules and prints height, work and a SHA-256 "fingerprint" of all balances (to compare two versions on the same file) |

Build of the utility:

```bash
g++ -std=c++17 -O2 -I core tests/chain_check.cpp core/{blockchain,blok,hex_utils,kwoty,portfel,sha256,transakcja,zapis}.cpp -lsodium -o chain_check
./chain_check path/to/blockchain.dat --bez-czasu
```

The graphical program was also exercised with automated UI tests (offscreen/real Windows platform; they drive the
real dialogs and the main window with a prepared wallet and a throw-away chain) during development; those tests need
a Qt build with test macros and are not part of this repository yet.
