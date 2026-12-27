# EuropaJoveCoin seed node (Linux)

A seed is a permanent entry point to the network: it listens on TCP port 1700, stores the chain, validates and
relays what it receives and synchronises with other nodes every 60 seconds. It **has no wallet** and, by default,
**does not mine**. It speaks the same protocol as the desktop program (see `../docs/PROTOCOL.md`) and uses the same
core code (`../core`).

New in seed 0.15 (does not change the chain rules): **signed answers.** If the data directory contains `klucz_podpisu.dat`
(created once with `./ejc_seed --generuj-klucz --katalog DIR`; it is secret, owner-only, never overwritten, never
commit or copy it), the seed signs its `ODP` and `OBECNI` answers when the request asks for it. The command prints the
**public** key; it goes into `kluczPodpisu` of that seed in `core/konfiguracja.h`. Without the file the seed works as
before and logs a warning; programs 0.37 then do not trust its node list. Details: `../docs/PROTOCOL.md`.

New in seed 0.10-0.14 (none of it changes the chain rules):

* **Transfer queue.** The seed accepts signed transfers (for example from a phone wallet that does not mine) and
  hands them to miners (`PRZELEW` / `OCZEKUJACE`, see `../docs/PROTOCOL.md`). The queue is kept in memory only.
* **Mining queued transfers.** If the data directory contains a file `adres_kopacza.txt` with one public address
  (64 lowercase hex characters) that should receive the reward, the seed mines a block **only while the queue is
  not empty**, so a transfer from a phone does not wait for someone with a mining program. Without the file the
  seed never mines. The seed has one core and keeps listening first; the unit limits its CPU (see below).
* **Automatic seal.** The seed seals a block about a day below its tip in `pieczatka.dat` (see
  `../docs/CONSENSUS.md`).

## Build and run

```bash
sudo apt install g++ make libsodium-dev
make                                        # in this directory -> ./ejc_seed
./ejc_seed --port 1700 --katalog ./data     # Ctrl+C stops it
```

* `--port N` - TCP port (default 1700); `--katalog DIR` - data directory (`blockchain.dat`, `wezly.dat`, `seedy.dat`, `pieczatka.dat`, optionally `adres_kopacza.txt`);
  `--seed IP:PORT` - another seed to synchronise with (repeatable, remembered in `seedy.dat`).
* To start from an existing chain, copy `blockchain.dat` to the data directory first.
* On start the seed checks its own file. A damaged file or a bad block does **not** stop it: a copy
  `blockchain.dat.uszkodzony.<time>` is kept, the chain is cut back to the last good block and the rest is downloaded.
  A wrong system clock does not invalidate good blocks.

## Install as a service (Debian/Ubuntu, run as root)

```bash
bash instaluj.sh
journalctl -u ejc-seed -f        # follow the log
ufw allow 1700/tcp               # if a firewall is active (the script does it for ufw)
```

`instaluj.sh` installs the build tools, builds, creates the `ejc` user, copies the binary to `/opt/ejc-seed`, keeps
the data in `/var/lib/ejc-seed` (an existing chain is never overwritten) and enables `systemd/ejc-seed.service`.
The unit is sandboxed (no new privileges, read-only system, private /tmp, restricted system calls) and limits
memory (`MemoryHigh=500M`, `MemoryMax=700M`, `MALLOC_ARENA_MAX=1` to keep the allocator from reserving extra memory) and CPU (`CPUQuota=80%`); adjust them to your server.

Plan for a small server: the whole chain is held in RAM (a chain of 15,000 blocks takes tens of megabytes; the
memory use grows with the chain), and a seed should have a public IPv4 address and a stable address, because the
desktop program contains the seed addresses as plain IPs (`core/konfiguracja.h`).

## Updating

Build the new version in a separate directory, test it on another port (`--port 17001 --katalog /tmp/x` with a copy
of `blockchain.dat`), keep the old binary and the chain file, then stop the service, replace the binary and the unit file,
`systemctl daemon-reload` and start again.
