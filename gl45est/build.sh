#!/bin/sh
# Build the gl45est OpenGL 4.5 sample/conformance program.
# usage: gl45est/build.sh [output-path]   (default: build/tests/gl45est)
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
OUT=${1:-"$ROOT/build/tests/gl45est"}

command -v gcc >/dev/null 2>&1 || { printf 'error: gcc not found\n' >&2; exit 1; }
mkdir -p "$(dirname -- "$OUT")"
gcc -std=gnu17 -Wall -Wextra -O2 -o "$OUT" "$HERE/main.c" -lGL -lX11
printf 'built: %s\n' "$OUT"
