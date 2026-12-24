#!/bin/sh
# Build (if needed) and run gl45est through the NekoRender GL 4.5 -> 3.3 shim.
# Hardware only: the program itself refuses llvmpipe/softpipe/swrast/lavapipe.
set -eu

HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/.." && pwd)
BUILD=${NEKO_TEST_BUILD:-"$ROOT/build"}
BIN="$BUILD/tests/gl45est"
NEKO="$BUILD/bin/neko"
export DISPLAY=${DISPLAY:-:0}

if [ ! -x "$BIN" ]; then
    "$HERE/build.sh" "$BIN"
fi
if [ ! -x "$NEKO" ]; then
    printf 'error: launcher missing (%s); run ./build.sh build first\n' "$NEKO" >&2
    exit 2
fi
if [ ! -f "$BUILD/lib/libneko_gl45.so" ]; then
    printf 'error: shim missing (%s); run ./build.sh build first\n' "$BUILD/lib/libneko_gl45.so" >&2
    exit 2
fi

NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend gl45 --quiet -- "$BIN" "$@"
