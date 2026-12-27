#!/usr/bin/env bash
# Runs all automated tests (Linux/WSL/MSYS2; needs g++ and libsodium-dev):
#   1. unit tests of the node-list and nickname filters
#   2. wallet tests (plain/encrypted files, wrong password, damaged file, curve check)
#   3. activation rules (from 2027-01-01) and checkpoints on synthetic chains
# Usage: bash tests/run_all.sh
set -e
cd "$(dirname "$0")"
CORE=../core
CXX=${CXX:-g++}
FL="-std=c++17 -O2 -Wall -I$CORE"
CORE_SRC="$CORE/blockchain.cpp $CORE/blok.cpp $CORE/hex_utils.cpp $CORE/kwoty.cpp $CORE/portfel.cpp $CORE/sha256.cpp $CORE/transakcja.cpp $CORE/zapis.cpp"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT

echo "== 1/3 unit tests (node lists, nicknames)"
$CXX $FL test_jednostkowe.cpp $CORE/wezly.cpp -o "$T/unit"
"$T/unit"

echo "== 1b/3 seed signature tests (podpis_seeda)"
$CXX $FL test_podpis.cpp $CORE/podpis_seeda.cpp -lsodium -o "$T/podpis"
"$T/podpis"

echo "== 2/3 wallet tests"
$CXX $FL test_portfel.cpp $CORE/portfel.cpp $CORE/hex_utils.cpp -lsodium -o "$T/wallet"
( cd "$T" && ./wallet . | grep -v "^---\|icacls\|^$" )

echo "== 3/3 activation rules and checkpoints (synthetic chain, difficulty 1)"
# Activation date used by the test: CZAS_GENEZY + 3600 + 60*85  => the new rules apply from block 91.
ACT=1794018300
BASE="$FL -DEJC_TEST_TRUDNOSC_STARTOWA=1 -DEJC_TEST_CZAS_AKTYWACJI=${ACT}LL"
$CXX $BASE test_fork.cpp $CORE_SRC -lsodium -o "$T/fork_gen"
CP=$("$T/fork_gen" gen "$T" | sed -n 's/^CP50=//p')
[ -n "$CP" ] || { echo "FAIL: no checkpoint hash"; exit 1; }
$CXX $BASE test_fork.cpp $CORE_SRC -lsodium -o "$T/fork_rules"
$CXX $BASE -DEJC_TEST_CHECKPOINT_WYSOKOSC=50 "-DEJC_TEST_CHECKPOINT_HASH=\"$CP\"" test_fork.cpp $CORE_SRC -lsodium -o "$T/fork_cp"
R=$("$T/fork_rules" waliduj "$T")
C=$("$T/fork_cp" waliduj "$T")
check() { # name expected_without_checkpoint expected_with_checkpoint
  local a b
  a=$(echo "$R" | sed -n "s/^$1: //p"); b=$(echo "$C" | sed -n "s/^$1: //p")
  if [ "$a" = "$2" ] && [ "$b" = "$3" ]; then echo "   ok   $1: rules=$a  rules+checkpoint=$b"
  else echo "   FAIL $1: rules=$a (expected $2)  rules+checkpoint=$b (expected $3)"; FAILED=1; fi
}
FAILED=0
check dobry              OK               OK
check bez_nagrody        pierwszy_zly=100 pierwszy_zly=100
check obcy_tekst         pierwszy_zly=100 pierwszy_zly=100
check grosz              pierwszy_zly=100 pierwszy_zly=100
check przed_bez_nagrody  OK               pierwszy_zly=50
check przed_obcy_tekst   OK               pierwszy_zly=50
check przed_grosz        OK               pierwszy_zly=50
check inna_historia      OK               pierwszy_zly=50
[ "$FAILED" = 0 ] || { echo "TESTS FAILED"; exit 1; }
echo "ALL TESTS PASSED"
