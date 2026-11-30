#!/bin/bash
# Installs the newest relay build from GitHub if this server doesn't have it yet.
# Runs once at setup and then every hour, as root, because it replaces the program and restarts the service.
# It never runs the downloaded program as root: the one question it asks the relay goes through the
# unprivileged wm2relay user.
#
# It does nothing while rooms are open, so nobody's game gets cut off. A new build that won't start is
# rolled back and not tried again.
set -euo pipefail

BASE="${WM2_RELAY_URL:-https://github.com/unicornbabytxt/workshop-maps-2/releases/download/relay}"
DIR="${WM2_RELAY_DIR:-/opt/wm2-relay}"
RUN_AS="${WM2_RELAY_USER:-wm2relay}"
BIN="$DIR/wm2-relay"

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

# Asks the running relay how many rooms are open. Prints the number, or fails.
rooms_open() {
	local n
	if [ "$(id -u)" = 0 ] && id -u "$RUN_AS" >/dev/null 2>&1; then
		n="$(runuser -u "$RUN_AS" -- "$BIN" -rooms-open 2>/dev/null)" || return 1
	elif [ "$(id -u)" != 0 ]; then
		n="$("$BIN" -rooms-open 2>/dev/null)" || return 1
	else
		return 1
	fi
	[[ "$n" =~ ^[0-9]+$ ]] || return 1
	echo "$n"
}

have_service() {
	command -v systemctl >/dev/null 2>&1 && systemctl is-enabled --quiet wm2-relay 2>/dev/null
}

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
if [ -f "$DIR/bad-build" ] && [ "$(cat "$DIR/bad-build")" = "$want" ]; then
	echo "The newest build already failed to start here once. Waiting for the next one."
	exit 0
fi

if [ -n "$have" ] && have_service && systemctl is-active --quiet wm2-relay; then
	if open="$(rooms_open)"; then
		rm -f "$DIR/no-answer"
		if [ "$open" != "0" ]; then
			echo "A newer build is ready, waiting for $open open room(s) to finish."
			exit 0
		fi
	else
		# Not knowing isn't the same as empty. Wait, but not forever: a relay that hasn't answered for
		# six hours in a row is broken, and the update may be the fix.
		tries=$(( $(cat "$DIR/no-answer" 2>/dev/null || echo 0) + 1 ))
		if [ "$tries" -lt 6 ]; then
			echo "$tries" > "$DIR/no-answer"
			echo "Couldn't ask the relay how many rooms are open. Waiting (check $tries of 6)."
			exit 0
		fi
		rm -f "$DIR/no-answer"
		echo "The relay hasn't answered for hours. Updating anyway."
	fi
fi

curl -fsSL --retry 3 -o "$tmp/bin" "$BASE/wm2-relay-linux-amd64"
got="$(sha256sum "$tmp/bin" | cut -d' ' -f1)"
if [ "$got" != "$want" ]; then
	echo "The download doesn't match its checksum, leaving things alone."
	exit 1
fi

if [ -n "$have" ]; then
	cp -f "$BIN" "$BIN.previous"
fi
install -m 755 "$tmp/bin" "$BIN.new"
mv -f "$BIN.new" "$BIN"
echo "Installed relay build ${want:0:12}."

if have_service; then
	# Restart, or start for the first time if the very first download had failed.
	systemctl restart wm2-relay
	sleep 3
	if ! rooms_open >/dev/null; then
		echo "$want" > "$DIR/bad-build"
		if [ -f "$BIN.previous" ]; then
			mv -f "$BIN.previous" "$BIN"
			systemctl restart wm2-relay
			echo "The new build didn't come up, so the previous one is running again."
		else
			echo "The new build didn't come up, and there's no earlier one to go back to."
		fi
		exit 1
	fi
fi
