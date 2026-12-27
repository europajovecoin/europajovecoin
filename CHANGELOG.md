# Changelog

The program was called EuroJackCoin until 0.32 and is called EuropaJoveCoin since 0.33. File names, the program's
executable name and the genesis block text keep the old name (the genesis text is part of the consensus rules).

## 0.37 (desktop) / seed 0.15 - 2026-12-27

* Signed seed answers: a seed with a signing key signs its `ODP` and `OBECNI` answers when the request ends with a
  random `LOS` line; a program 0.37 does not trust the node list, the "who is online" list or a seal confirmation of a
  built-in seed whose answer has no valid signature (blocks are still accepted after the program's own validation).
  Fully backward compatible: without `LOS` a seed answers byte for byte as before, and older programs ignore the extra
  request line. New seed option `--generuj-klucz` creates the key file (`klucz_podpisu.dat`, owner-only).
  Details: docs/PROTOCOL.md, "Seed signatures".

## 0.36 (desktop) / seed 0.14 - 2026-12-20

* Installers (Windows 10/11 and Windows 7): the installer looks for leftovers of earlier versions (program files,
  shortcuts, dead "installed applications" entries) and offers to remove them. Wallets, chain files and settings
  (`*.dat`, `*.txt`) are never removed. A silent installation removes nothing unless `/PORZADKI=1` is given.
* The Linux program is shipped as an AppImage attached to the release.

## 0.35 (desktop) / seed 0.14 - 2026-12-20

* Automatic local seal ("pieczatka"): the program remembers (file `pieczatka.dat` next to the chain) the hash of a
  block lying about 1440 blocks (roughly a day) below the tip, at most once per 60 blocks, and from then on rejects
  any chain that has a different block at that height. A desktop program seals only after the built-in seed has
  confirmed that it has the same block, so a computer that mined alone for a long time without internet does not
  seal its own branch. The seed seals its own chain. This is a local protection, **not** a network rule: a new
  computer knows only the checkpoints, and deleting `pieczatka.dat` removes the seal.
* The guard that stops a release build from compiling with test macros now also covers the seal settings and the
  test seed.

## 0.34 (desktop) / seed 0.13 - 2026-12-20

* Checkpoint at block 45600.

## 0.33 (desktop) - 2026-12-20

* Renamed to EuropaJoveCoin (abbreviation EJC unchanged); new icon and welcome window.
* Installers use a new folder and shortcuts and copy the wallet and data from the old folder (the old folder is
  left in place). Linux: data in `~/.local/share/EuropaJoveCoin`, copied from the old folder on first start.
* Unchanged: block contents, network rules, data file names.

## 0.32 (desktop) / seed 0.12 - 2026-12-16

* Transfer queue between nodes: "Send" puts the transfer into the node's own queue and sends it to the seed and to
  known nodes; a mining program takes transfers from the queue of its own process and, after each synchronisation,
  fetches the queue of the node it talked to. A message tells the sender when another node mined the transfer.
* The seed downloads queues from other nodes and, when an address for the reward is configured, mines blocks that
  contain queued transfers (see `seed/README.md`).

## 0.31 (desktop) / seed 0.10 - 2026-12-15

* Transfer queue (messages `PRZELEW` and `OCZEKUJACE`, see `docs/PROTOCOL.md`): a program that does not mine (for
  example a phone wallet) only signs a transfer and hands it to a node; a mining program puts queued transfers into
  its own block. Chain rules are unchanged, older versions keep working (they do not know the new messages).
* 0.30: "Log out of the network" (like "Disable network activity" in Bitcoin Core).

## 0.29 (desktop) - 2026-12-12

* The program version is always shown in the window title; missing translations added.

## 0.28 (desktop) - 2026-12-12

* Optional "announce my IP address in the network" (off by default): after a successful UPnP port mapping with a
  public address the program puts its own `ip:port` first in the node list it sends, so others can connect without
  a seed. The program also recognises itself under its public address.

## 0.27 (desktop) / seed 0.9 - 2026-11-28

First public version of the source tree (earlier history is not published).

Network and core
* Frame size limits per message type, a shared memory budget for frames being handled, minimum receive throughput,
  per-address connection rate limit.
* Strict parser for blocks received from the network (a bad transaction rejects the whole frame immediately);
  proof-of-work check of the first pushed block before anything is copied; one heavy block import at a time.
* Download from a peer: time rule, hash linking and declared-work checks per portion; out-of-memory handled.
* Nicknames and node names: valid UTF-8, limits in bytes and characters, invisible/direction-changing characters
  removed; "look-alike" detection for similar nicknames.
* Node lists: IPv6 classified by bytes (global unicast only), canonical addresses, at most 10 new addresses per
  message, dead entries dropped, silent peers get back-off.
* UPnP: only RFC 1918 router addresses, control URL on the same device, safe URL characters, total time limit and
  cancellation. LAN discovery: sender filter and rate limit; nickname and key broadcast only with "show me".
* Seed: starts after a wrong clock or a damaged chain file (keeps a copy, cuts the chain, downloads the rest),
  `fsync` of the chain file, hardened build flags and service unit.
* Windows 7 build: ASLR and DEP enabled.

Wallet
* If the wallet file cannot be read, mining and sending are disabled instead of silently using a random key.
* Windows: wallet file readable only by the current user and SYSTEM; contents flushed to disk before the file is replaced.
* Send confirmation shows the full address and the nickname from the online list; addresses must be valid curve
  points; minimum transfer.
* New wallet: three words of the recovery phrase must be re-entered.

Rules
* From 2027-01-01 00:00:00 UTC: exactly one reward per block, fixed reward text, minimum transfer 0.0001 EJC
  (tightening only; older programs keep following the chain).
* Checkpoint at block 15500.
