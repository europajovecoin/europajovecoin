#!/bin/bash
# Install the EuropaJoveCoin seed on a server (Ubuntu/Debian). Run as root, from the seed/ directory of a
# full checkout (the build needs ../core):   bash instaluj.sh
# Safe to run again (e.g. after updating the code): rebuilds and restarts the service,
# NEVER overwrites an existing chain in /var/lib/ejc-seed.
set -e
cd "$(dirname "$0")"

echo "=== 1/5 Compiler and libsodium ==="
apt-get update -q
DEBIAN_FRONTEND=noninteractive apt-get install -y -q g++ make libsodium-dev

echo "=== 2/5 Build ==="
make clean >/dev/null
make

echo "=== 3/5 User and directories ==="
id ejc >/dev/null 2>&1 || useradd --system --home /var/lib/ejc-seed --create-home --shell /usr/sbin/nologin ejc
mkdir -p /opt/ejc-seed /var/lib/ejc-seed
systemctl stop ejc-seed 2>/dev/null || true
cp ejc_seed /opt/ejc-seed/
if [ -f blockchain.dat ] && [ ! -f /var/lib/ejc-seed/blockchain.dat ]; then
    cp blockchain.dat /var/lib/ejc-seed/
    echo "Copied the initial chain (blockchain.dat)."
fi
chown -R ejc:ejc /var/lib/ejc-seed

echo "=== 4/5 systemd service ==="
cp systemd/ejc-seed.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable --now ejc-seed

echo "=== 5/5 Firewall ==="
if command -v ufw >/dev/null && ufw status | grep -q "Status: active"; then
    ufw allow 1700/tcp
else
    echo "ufw is not active - nothing to do."
fi

sleep 3
echo
systemctl --no-pager status ejc-seed | head -5
echo
journalctl -u ejc-seed --no-pager -n 10
echo
echo "DONE. Follow the log with:  journalctl -u ejc-seed -f   (Ctrl+C to leave)"
