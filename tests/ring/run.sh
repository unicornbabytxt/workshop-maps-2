#!/usr/bin/env bash
# Builds the ring shape with the compiler's memory and maths checkers switched on and runs its checks.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all \
    "$here/test.cpp" "$here/../../src/RingShape.cpp" -o "$work/ringtest"
cd "$work" && ./ringtest "$@"
