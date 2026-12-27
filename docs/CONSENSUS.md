# Consensus rules, wallet and known limitations

This document describes what a node accepts as a valid chain ("network no. 2"). The source of truth is the code:
`core/blockchain.cpp` (validation), `core/konfiguracja.h` (constants), `core/transakcja.cpp`, `core/blok.cpp`.

## Units and constants

| Constant | Value |
|---|---|
| Unit | 1 EJC = 100,000,000 smallest units; amounts are signed 64-bit integers |
| Genesis | time 1794009600 (2026-11-07 00:00:00 UTC), text `Blok Genezy - Start sieci EuroJackCoin (EJC) nr 2 - 07.11.2026` (the program was renamed to EuropaJoveCoin in 0.33, but this text is part of the genesis hash and cannot change), hash `c78f7f71f53c2f780135e513173b6e958e594daa33dff455f6614d17702a27c9`; one empty transaction, no coins are created |
| Block reward | 50 EJC for block index `i`, halved every 2,102,400 blocks (`50 EJC >> (i / 2102400)`), about 210.24 million EJC in total |
| Target block time | 60 s |
| Transactions per block | at most 100 |
| Transaction text | at most 200 bytes, no control characters, no `|` |
| Amount limits | a transfer must be > 0 and at most 4 x 10^18 units; a balance may not exceed 4 x 10^18 units |

## Transactions

A transaction has: `sender` (public key, 64 lowercase hex characters, empty for a block reward), `recipient`
(64 lowercase hex), `amount`, `text`, `id` (32 lowercase hex characters, 16 random bytes, empty for a reward) and
`signature` (128 lowercase hex characters, empty for a reward).

* Signed data (Ed25519, detached signature): `sender|recipient|amount|text|id` (amount in decimal).
* A transfer's pair `sender:id` must be unique in the whole chain (replay protection inside the chain).
* A reward has no sender, no id and no signature; its amount must equal the reward schedule for that block.
* The signed data contains no network identifier. A transaction signed for this network could therefore be
  replayed on any other chain that has the same keys and accepts it (see limitations).

## Blocks

* `index`: equals the position in the chain (genesis = 0).
* `hash`: SHA-256 (lowercase hex) of the concatenation, without separators, of the decimal `index`, the previous
  block's hash, for each transaction the text `sender|recipient|amount|text[|id]|signature`, the decimal `nonce`
  and the decimal `time`.
* `previous hash` must equal the hash of block `index - 1`.
* Proof of work: the hash, compared as a 64-character lowercase hex string, must be smaller than the target
  `floor(2^240 / D)` written as 64 hex characters, where `D` is the difficulty required at that height.
  Expected work per block: about `65536 x D` hashes.
* Time: strictly greater than the median of the previous (up to) 11 blocks' times; a received chain is also
  rejected when a block is more than 2 hours ahead of the receiving node's clock. A node does not apply the
  "future" rule to its own file at start-up, so a wrong clock cannot invalidate good blocks.
* Every transaction must be well-formed and correctly signed; no balance may become negative while the chain is
  replayed in order.

## Difficulty

* `D = 128` for blocks 1-59. At every multiple of 60 blocks the difficulty is recalculated:
  `D_new = D_old x expected / actual`, with `actual` clamped to `[expected/4, 4 x expected]`, `D` limited to
  `[1, 2^32 - 1]`.
* Below height 3000, `actual` is the time between the first and last block of the previous window
  (`expected` = number of intervals x 60 s). From height 3000, `actual` is the difference between the
  *median* times (11 blocks) at the end of this and of the previous window and `expected` = 60 x 60 s; this
  prevents one block with a false timestamp from skewing the retarget.

## Choosing a chain

The valid chain with the largest **total work** (sum of the blocks' difficulties) wins; on a tie a node keeps its
own chain. There is no limit on reorganisation depth, except through checkpoints.

## Rules active from 2027-01-01 00:00:00 UTC

These rules only *tighten* validity: a block that satisfies them is also valid under the older rules, so
programs from before 0.27 keep following the chain. A block `i` is subject to them when the median time of the
11 blocks before it is >= 1798761600 (2027-01-01 00:00:00 UTC); older blocks are judged by the old rules.

1. Exactly one reward transaction per block (before: at most one).
2. The reward's text is exactly `Nagroda za kopanie bloku` (before: any text allowed by the text rules).
3. Every transfer is at least 10,000 units (0.0001 EJC).

## Checkpoints

`core/konfiguracja.h` contains a list of `(height, hash)` pairs. A chain whose block at that height has a different
hash is invalid. Checkpoints are added with each release (a block a few hundred blocks below the tip) and
never removed. Current list:

| Block | Hash |
|---|---|
| 15500 | `0000004190a9a611fbf123a30551fb6595a66647b9b5032e9ee79a75586ab97f` |
| 45600 | `00000038a4696966767871d1d35c7b3aca890c1d792ecd16c0ab1f41ff8e8e27` |

A node whose own chain file contradicts a checkpoint keeps a copy of the file, cuts the chain back to the last good
block and downloads the rest.

## Automatic local seal (since 0.35)

Besides the built-in checkpoints, a program remembers by itself the hash of a block that lies 1440 blocks (about
one day) below the tip of its own chain, in the file `pieczatka.dat` next to the chain, and from then on rejects
any chain that has a different block at that height. A new seal is set at most once per 60 blocks, and never when
the chain contradicts the previous seal.

* A desktop program sets the seal only after the **built-in seed has confirmed that it has the same block**
  (an ordinary `STAN` exchange, no new message), so a computer that mined alone for a long time without internet
  does not seal its own branch. The seed seals its own chain.
* It is a **local protection, not a consensus rule**: two nodes may hold different seals, a new computer knows only
  the checkpoints, and deleting `pieczatka.dat` removes the seal. A seal never makes a chain invalid for anyone else.
* The depth and spacing are `GLEBOKOSC_PIECZATKI` and `ODSTEP_PIECZATKI` in `core/konfiguracja.h`.

## Wallet

* Key pair: Ed25519 (libsodium). The address is the 64-hex public key.
* Recovery phrase: 12 words from the BIP-39 English list (132 bits of entropy), chosen with libsodium's random
  generator. Seed = SHA-256 of the 12 words joined with single spaces; this seed feeds
  `crypto_sign_seed_keypair`. **No checksum word, no PBKDF2** - a different, valid word silently gives a
  different wallet. The program asks for three random words after the phrase is shown.
* File `moj_portfel.dat`, two lines. Plain: public key (hex), secret key (hex, 64 bytes). Encrypted:
  public key (hex), then `EJC-SZYFR-1 <ops> <mem> <salt hex> <nonce hex> <ciphertext hex>` - Argon2id
  (3 passes, 64 MiB) derives the key, XChaCha20-Poly1305 encrypts the 32-byte seed with the public key as
  associated data. The program can sign only after the password has been entered. Passwords are at least 8 bytes.
* The file is written atomically (temporary file, flush to disk, replace); on Windows only the current user and
  SYSTEM may access it, on Linux the mode is 600.

## Known limitations

* **Small network, CPU mining.** SHA-256 on a CPU: modest hardware can out-mine the whole network and rewrite
  history after the last checkpoint. Checkpoints (added by the maintainers) and the local seal (which protects
  only the computer that set it) are the only protection.
* **No fees, no full memory pool.** Since 0.31 nodes keep a small in-memory queue of signed transfers (at most 200,
  5 per sender, 24 hours, see `PROTOCOL.md`), so a transfer no longer has to be mined by its sender. The queue is not
  a consensus rule, is lost when a node restarts, and nothing is replaced or prioritised; a miner chooses freely
  what goes into its block. Without fees, a miner can fill its own blocks with up to 99 minimal transfers (tens of
  kilobytes per block); the 0.0001 EJC minimum only limits dust.
* **No reward maturity.** Rewards can be spent immediately, so a reorganisation can invalidate spent rewards.
* **No transaction expiry.** A signed transaction that was never mined stays valid forever.
* **No network identifier in signatures** (see above).
* **Unencrypted transport, authenticated only for the built-in seed.** Everything except the chain (node lists, the
  "who is online" list, LAN announcements) can be forged by a man-in-the-middle or by any peer. Since 0.37 the answers
  of a built-in seed that has a signing key are signed and a program 0.37 rejects forged ones (docs/PROTOCOL.md);
  older programs, other nodes and seeds added by the user are not covered. Nicknames are
  not proof of identity: always compare the full address before sending.
* **One built-in seed**, no DNS seeds; a new node that can reach only an attacker's seed sees only that
  attacker's chain until checkpoints say otherwise.
* **The whole chain is kept in RAM** and rewritten to disk on every block; plan for trouble after a few hundred
  thousand blocks.
* **Block hash input is a plain concatenation** (for example the decimal nonce and the decimal time are written
  back to back). The time-range rules make this unambiguous in practice, but it is not a design to copy.
* **Recovery phrase** without checksum and without key stretching (see Wallet).
* Not audited.
