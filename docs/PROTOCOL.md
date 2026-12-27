# Wire protocol "EJC4" (network no. 2)

Source of truth: `core/siec.cpp` (transport), `core/synchronizacja.cpp` (messages), `core/zapis.cpp`
(block text format), `core/wezly.cpp` (node lists). Everything is text; there is no encryption and no peer
authentication (the only exception: the signed answers of a seed that has a signing key, see "Seed signatures" below). The protocol marker `EJC4` and the message names (Polish words) did not change with the
rename to EuropaJoveCoin; a node that does not know a message simply gives an empty answer.

## Transport

* TCP, default port **1700**. A node listens on IPv6 and IPv4 (dual stack).
* One connection = **one request frame and one response frame**, then the connection is closed.
* A frame is `NNNNNNNNNN` (10 ASCII digits, zero-padded decimal length of the payload) followed by the payload.
* A payload starts with `EJC4\n<TYPE>\n`. Anything else is ignored (no reply).

### Limits applied by a listening node (version 0.36 / seed 0.14)

| What | Limit |
|---|---|
| `STAN`, `OBECNOSC` frames | 64 KiB |
| `OBECNI` response | 256 KiB |
| `PRZELEW`, `PRZELEWODP` frames | 4 KiB |
| `OCZEKUJACE` frame | 1 KiB |
| `PRZELEWY` response | 256 KiB |
| `BLOKI`, `ODP` frames | 16 MiB (legitimate portions are at most about 8 MiB) |
| Unknown frame type | 64 KiB; absolute maximum for anything 32 MiB |
| Memory budget for frames being handled | 256 MiB (each frame counts four times its size) |
| Concurrent connections | 16 in total, 3 per address (IPv6: per /64) |
| Connection rate | burst of 40, then 1 per second per address (IPv6: per /64) |
| Timeouts | 10 s for the length header, 15 s of silence, 120 s per frame; after 20 s at least 8 KiB/s |

## Messages

`<n>` = decimal integer, `<hash>` / `<key>` = 64 lowercase hex characters, `<peers>` = node list (below).

### STAN - "here is my state, what do you have?"

```
EJC4\nSTAN\n<my block count>\n<my total work>\n<L>\n
<index> <hash>\n          (L lines, L <= 64: "locator" - the tip, 3 blocks below it, then exponentially sparser, down to index 0)
<peers>
```

### ODP - response

```
EJC4\nODP\n<status>\n<block count>\n<total work>\n<common index>\n<count> <bytes>\n<blocks: exactly <bytes> bytes><peers>
```

`status`: `OK` (the highest locator entry found in the responder's chain is `common index`),
`INNASIEC` (no common block - another network / genesis), `PRZYJETO` or `ODRZUCONO` (answers to `BLOKI`).
For `STAN`, blocks after the common index are included only when the responder's total work is larger than the
requester's; at most 2000 blocks and about 8 MiB per response (always at least one block). A client keeps asking
until it has caught up.

### BLOKI - "take these blocks" (push)

```
EJC4\nBLOKI\n<from index>\n<hash of block from-1>\n<count> <bytes>\n<blocks: <bytes> bytes><peers>
```

`from index` must be >= 1 and the hash must be a block the receiver has. The receiver parses the blocks strictly
(consecutive indexes, linked hashes, well-formed transactions), checks the proof of work of the first block
against the difficulty its own chain requires, builds the candidate chain (its own chain up to `from-1` plus the
blocks), validates it completely and accepts it only if it has more total work. Answer: `ODP` with `PRZYJETO` or
`ODRZUCONO`. Normal pushes are portions of the same size as pull portions; a fork shorter than 20000 blocks may
be sent in one frame.

### OBECNOSC / OBECNI - optional "who is online" list (seed nodes)

```
EJC4\nOBECNOSC\n<session id: 16-64 hex>\n<0|1>\n<key|->\n<nickname|->\n
EJC4\nOBECNI\n<online sessions>\n<n>\n<n lines: "<key> <seconds ago> <nickname>">
```

A node that opted in ("show me") sends its key and nickname (at most 32 characters / 128 bytes of valid UTF-8,
invisible and direction-changing characters removed). Entries expire after 10 minutes; the list holds at most 500
sessions (4 per address) and answers with at most 200 visible entries. Addresses are never published. **Nicknames
are not authenticated.**

### Seed signatures (since program 0.37 / seed 0.15)

A seed that has a signing key (Ed25519; the public key is compiled into the program next to the seed address,
`kluczPodpisu` in `core/konfiguracja.h`) signs its `ODP` and `OBECNI` answers **when the request asks for it**:

```
<request ...>
LOS <32 lowercase hex>\n                  last line of the request: a random number chosen by the client
<answer ...>
PODPIS <128 lowercase hex>\n              last line of the answer: Ed25519 signature
```

The signed message is `"EJC4-PODPIS-SEEDA-1\n" + <LOS> + "\n" + SHA-256(<answer without the PODPIS line>)`. The `LOS`
line binds the answer to this one request, so an old answer cannot be replayed. Without a `LOS` line the seed answers
exactly as before (byte for byte), so programs before 0.37 notice nothing; a node that does not know `LOS` treats it as
an unparseable node-list line and ignores it.

A program 0.37 sends `LOS` only to a built-in seed that has a key in `core/konfiguracja.h`. If the answer has no valid
signature (old seed, wrong key, answer altered or replayed on the way, signature cut off) the program does **not**
use that answer's node list, does not show its "who is online" list and does not place a local seal on its basis. It
still accepts blocks from it, because every block is validated by the program itself (proof of work, rules,
checkpoints, seal) - so a seed outage or a lost key does not cut the program off from the network. Other nodes and
seeds added by the user are not signed and are treated as before. Not covered: `PRZELEWODP`/`PRZELEWY` answers
(transfers are signed by their senders), traffic between ordinary nodes, and the privacy of the connection.

### PRZELEW / OCZEKUJACE - transfer queue (since 0.31)

A program that does not mine (for example a phone wallet) only signs a transfer and hands it to a node; a mining
program takes queued transfers and puts them into **its own** block. The queue is not part of the chain rules: in
a block it is the same signed transfer as always, and nodes that do not know these messages keep working.

```
EJC4\nPRZELEW\n<sender|recipient|amount|text|id|signature>\n
EJC4\nPRZELEWODP\n<status>\n

EJC4\nOCZEKUJACE\n
EJC4\nPRZELEWY\n<n>\n<n lines: "<sender|recipient|amount|text|id|signature>">
```

`status` of `PRZELEWODP`: `PRZYJETO` (accepted, waits for a miner), `JUZJEST` (the same transfer is already
queued), `JUZWLANCUCHU` (already in the chain), `ZAMALOSRODKOW` (the sender lacks funds, counting the sender's
other queued transfers), `PELNA` (queue full or too many transfers from this sender), `ODRZUCONO` (bad format,
signature or amount).

A node accepts only a transfer that would be valid in a block today (format, signature, amount, new id, enough
funds). The queue lives **in memory only** (a restart empties it; the sender can send again), holds at most 200
transfers and at most 5 per sender, and each entry expires after 24 hours or as soon as it is in the chain.
Nodes also exchange queues: after a synchronisation a node fetches the other node's queue, and a sender sends a
new transfer to the seed and to known nodes right away. There are no fees and no ordering rule; a miner decides
what goes into its block (at most 100 transactions, including the reward).

## Text format of blocks

```
=== BLOK ===
<index>
<previous hash>
<hash>
<nonce>
<time>
<number of transactions>
<sender>        |
<recipient>     |  repeated for each transaction,
<amount>        |  six lines each (empty line for an empty field)
<text>          |
<id>            |
<signature>     |
```

The same format is used in the chain file `blockchain.dat` (Windows line endings are accepted).

## Node lists ("peers")

Lines `ip port key name` where `key` and `name` are `-` (only addresses are exchanged). A receiver accepts
at most 10 *new* addresses per message and only public addresses: IPv4 outside private/reserved ranges
(private addresses only from its own /24), IPv6 only global unicast (2000::/3, excluding transition and
documentation ranges), port 1024-65535. Entries never answered for about a day are dropped.

Since 0.28 a program may (opt-in, off by default) put its own `ip:port` first in the list it sends, after UPnP has
given it a public address; receivers treat it like any other new address.

## LAN discovery (UDP, port 1699)

Broadcast about every 5 seconds: `EJC1 <8 hex session> <tcp port> <key|-> <nickname|->`. Key and nickname are sent only
when the user chose "show me". Receivers accept announcements only from RFC 1918 addresses, at most one per
sender every 3 seconds.

## Local files

`blockchain.dat` (chain), `moj_portfel.dat` (wallet), `wezly.dat` (known nodes), `seedy.dat` (user-added seeds),
`przelewy_oczekujace.dat` (own sent transfers waiting for confirmation), `nazwa_uzytkownika.txt`, `jezyk.txt`,
`pieczatka.dat` (automatic local seal, one line `<block index> <hash> <genesis hash>`; see `CONSENSUS.md`).
The seed additionally reads `adres_kopacza.txt` (public address that receives the reward when the seed mines
queued transfers).
