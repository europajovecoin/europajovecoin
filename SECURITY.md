# Security policy

## Reporting a vulnerability

Please report security problems **privately** using GitHub's *Report a vulnerability* button
(repository tab **Security**, then **Advisories**). Do not open a public issue, pull request or discussion
for a vulnerability before it has been fixed.

Useful details: affected version (program and seed), what an attacker needs (network position,
a mined block, a crafted message...), steps or a small proof of concept against **your own local node**,
and the impact you observed (crash, memory growth, wrong balance, invalid block accepted, ...).

Please do not test against other people's nodes or against the public seed.

## What to expect

This is a volunteer hobby project. There is no bounty and no fixed response time; reports are read and
fixed on a best-effort basis, and the reporter is credited in the release notes unless they prefer not to be.

## Supported versions

Only the latest release (and the seed version that goes with it) receives fixes. Consensus-level problems
are fixed together with a new checkpoint and, if necessary, a rule activated at a future date, so that
older programs keep following the chain (see `docs/CONSENSUS.md`).

## Scope and known limitations

The protocol is unencrypted and unauthenticated by design at this stage, there are no fees and no full memory pool (only a small in-memory transfer queue),
mining is CPU-only, and the network is tiny. These and other **known limitations** are listed in
[docs/CONSENSUS.md](docs/CONSENSUS.md#known-limitations); reports that only restate them are welcome as
feature discussions but are not treated as vulnerabilities.

In scope: memory-safety bugs, crashes or resource exhaustion reachable from the network, ways to make
a node accept an invalid block or transaction, forging or replaying transactions, wallet-file handling that
exposes keys, and mistakes in the cryptographic usage.
