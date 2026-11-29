#!/bin/bash
# Installs the newest relay build from GitHub if this server doesn't have it yet.
# Runs once at setup and then every hour. Does nothing while rooms are open, so nobody's game gets cut off.
set -euo pipefail

BASE="${WM2_RELAY_URL:-https://github.com/unicornbabytxt/workshop-maps-2/releases/download/relay}"
DIR="${WM2_RELAY_DIR:-/opt/wm2-relay}"
BIN="$DIR/wm2-relay"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

curl -fsSL --retry 3 -o "$tmp/sum" "$BASE/wm2-relay-linux-amd64.sha256"
want="$(cut -d' ' -f1 "$tmp/sum")"
if ! [[ "$want" =~ ^[0-9a-f]{64}$ ]]; then
	echo "The checksum file doesn't look right, leaving things alone."
	exit 1
fi

have=""
if [ -f "$BIN" ]; then
	have="$(sha256sum "$BIN" | cut -d' ' -f1)"
fi
if [ "$want" = "$have" ]; then
	exit 0
fi

running=no
if command -v systemctl >/dev/null 2>&1 && systemctl is-active --quiet wm2-relay 2>/dev/null; then
	running=yes
	open="$("$BIN" -rooms-open 2>/dev/null || echo 0)"
	if [ "$open" != "0" ]; then
		echo "A newer build is ready, waiting for $open open room(s) to finish."
		exit 0
	fi
fi

curl -fsSL --retry 3 -o "$tmp/bin" "$BASE/wm2-relay-linux-amd64"
got="$(sha256sum "$tmp/bin" | cut -d' ' -f1)"
if [ "$got" != "$want" ]; then
	echo "The download doesn't match its checksum, leaving things alone."
	exit 1
fi

install -m 755 "$tmp/bin" "$BIN.new"
mv -f "$BIN.new" "$BIN"
echo "Installed relay build ${want:0:12}."
if [ "$running" = yes ]; then
	systemctl restart wm2-relay
fi
