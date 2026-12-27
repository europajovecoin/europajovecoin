# EuropaJoveCoin (EJC)

An experimental cryptocurrency written from scratch in C++: its own proof-of-work blockchain,
peer-to-peer network, wallet and miner with a Qt desktop interface, and a headless seed node for Linux.
It is a hobby / learning project. It was called EuroJackCoin before, so some file names, folders and
identifiers in the code still use the old name. [Polski opis](README.pl.md)

> **Please read first**
>
> * This is experimental software running on a small test network. **EJC has no monetary value.**
>   It is not sold, there was no ICO, pre-sale or premine, and nothing in this repository is an investment
>   offer or financial advice.
> * The code has **not been independently audited**. Do not use it to protect anything of value.
> * The program (miner and wallet) was created using artificial intelligence.
> * The project is **not affiliated with the Eurojackpot lottery** (an earlier working name contained "Eurojack"),
>   any lottery operator, or any other trademark holder.

## News

* **2026-12-27 - version 0.37:** the built-in seed now signs its answers, so a man in the middle can no longer swap the
  node list or fake the seal confirmation. Fully backward compatible: older programs keep working as before.
  See the [release notes and downloads](https://github.com/europajovecoin/europajovecoin/releases/tag/v0.37)
  and the [changelog](CHANGELOG.md).

## What is in here

* **Own blockchain** - SHA-256 proof of work, 60-second target block time, difficulty retargeting every
  60 blocks, heaviest-chain rule, halving of the block reward (50 EJC initially, halving every 2,102,400 blocks,
  about 210.24 million EJC in total).
* **Ed25519 signatures** (libsodium); an address is simply the 64-hex-character public key.
* **Wallet** with a 12-word recovery phrase and an optional password
  (Argon2id + XChaCha20-Poly1305).
* **Peer-to-peer protocol** over TCP (default port 1700): incremental chain synchronisation, node exchange,
  optional UPnP port mapping, LAN discovery, an optional "who is online" list served by seed nodes.
* **Qt desktop program** (Qt 5.15 / Qt 6) with wallet, miner, chain browser, network tab; translations:
  Polish, English, German, Spanish, French, Ukrainian.
* **Transfer queue**: a transfer is relayed to seeds and other nodes and picked up by whichever node mines next,
  so a wallet that does not mine itself (for example on a phone) can still send.
* **Seed node** for Linux (`seed/`): a small daemon that stores the chain, relays data and lets new nodes find
  the network.

## Repository layout

| Directory | Contents |
|---|---|
| `core/` | Shared C++ code: blocks, transactions, wallet, chain validation, network and synchronisation (used by the GUI and the seed) |
| `gui/` | Qt desktop program, installers (Inno Setup scripts), translations |
| `seed/` | Linux seed node (`main.cpp`, `Makefile`, `systemd` unit, install script) |
| `tests/` | Automated tests (unit, wallet, activation rules and checkpoints) |
| `docs/` | `BUILDING.md`, `PROTOCOL.md` (wire protocol), `CONSENSUS.md` (rules, wallet format, limitations) |

## Quick start

Seed node on Debian/Ubuntu:

```bash
sudo apt install g++ make libsodium-dev
make -C seed
./seed/ejc_seed --port 1700 --katalog ./data      # --katalog = data directory
```

Desktop program: see [docs/BUILDING.md](docs/BUILDING.md) (Windows 7+ with MinGW and Qt 5.15, Windows 10+ with MSVC
and Qt 6, Linux with Qt and libsodium). libsodium binaries are **not** part of this repository - the build
guide explains where to get them.

Pre-built installers (Windows 10/11, Windows 7, Linux AppImage) are attached to the releases of this repository
when available. They are **not code-signed**, so Windows SmartScreen shows an "unknown publisher" warning; compare
the SHA-256 checksum with the one in the release notes before you run a file.

Run the tests (Linux, needs `g++` and `libsodium-dev`):

```bash
bash tests/run_all.sh
```

## Network at a glance

| | |
|---|---|
| Network | "network no. 2", genesis 2026-11-07 00:00:00 UTC |
| Block time / retarget | 60 s target, every 60 blocks, clamped to x4 / :4 per step |
| Reward | 50 EJC, halving every 2,102,400 blocks; 1 EJC = 10^8 smallest units |
| Block size | at most 100 transactions per block; transaction text at most 200 bytes |
| Fees | none; minimum transfer 0.0001 EJC (enforced from 2027-01-01 00:00 UTC, see docs) |
| Transport | plain TCP, text protocol "EJC4" (no encryption or peer authentication) |

Details: [docs/CONSENSUS.md](docs/CONSENSUS.md) and [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Known limitations (honest list)

* Tiny network, CPU-only SHA-256 mining: a single machine with modest hashing power can dominate it, so
  chain history is protected only by **checkpoints** added with each release and, since version 0.35, by an
  automatic local "seal": a node remembers the block about 1,440 blocks (roughly a day) below the tip, sets it only
  when the built-in seed has the same block, and rejects chains that differ there. The seal is local protection,
  not a network rule; a new node has only the checkpoints.
* No fees and no full memory pool: pending transfers wait in a small queue relayed between seeds and nodes, with no
  prioritisation, and until a transfer is buried under several blocks a chain reorganisation can still undo it.
* The wire protocol is not encrypted, and between ordinary nodes not authenticated; a man-in-the-middle can drop or alter
  non-chain data (the "who is online" list, node addresses). Since 0.37 the answers of the built-in seed are signed
  (see docs/PROTOCOL.md), so a program 0.37 does not trust a forged node list or "who is online" list from it. The chain
  itself is always fully validated.
* One built-in seed node; no DNS seeds.
* The whole chain is kept in memory; this will become a problem after several hundred thousand blocks.
* The recovery phrase is a simplified BIP-39 variant (no checksum word, no PBKDF2).
* Not audited, not formally specified beyond the documents in `docs/`.

The full list is in [docs/CONSENSUS.md](docs/CONSENSUS.md#known-limitations).

## Security

Please do **not** open public issues for vulnerabilities - see [SECURITY.md](SECURITY.md).

## Contributing

Issues and pull requests are welcome. Please keep changes focused and run `bash tests/run_all.sh` first.
Most comments and identifiers in the source code are in Polish.
Changes to consensus rules (anything in `core/blockchain.cpp`, `core/konfiguracja.h`, `core/transakcja.cpp`,
`core/blok.cpp`) change what the network accepts and need a discussion before a pull request.

## License

MIT - see [LICENSE](LICENSE). Third-party components: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
