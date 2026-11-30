#!/bin/bash
# Builds the relay and the room client test, then runs them against each other on this machine.
# Usage: tests/roomclient/run.sh            (from the repo root, needs go, g++ and python3)
set -euo pipefail
cd "$(dirname "$0")/../.."
work="$(mktemp -d)"
trap 'kill $(jobs -p) 2>/dev/null || true; rm -rf "$work"' EXIT

(cd relay && go build -o "$work/relay" .)
g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined -pthread -Isrc tests/roomclient/test.cpp src/RoomClient.cpp -o "$work/test"

"$work/relay" -bind 127.0.0.1 -control 38700 -ports 38701-38720 2>/dev/null &
python3 tests/roomclient/game.py 38777 &
sleep 1
"$work/test" 38700 38777
