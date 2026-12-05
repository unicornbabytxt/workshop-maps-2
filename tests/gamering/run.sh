#!/usr/bin/env bash
# Builds the game ring fix with the compiler's memory and maths checkers switched on and runs its checks
# against stand-ins for the game's objects.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all \
    "$here/test.cpp" "$here/../../src/GameRing.cpp" -o "$work/gameringtest"
"$work/gameringtest"
