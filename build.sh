#!/bin/sh
# NekoRender build script — no meson required (meson.build is kept in sync).
#
# usage: ./build.sh [command] [--lto] [--pgo-gen] [--pgo-use]
#   build     build shim + test + launcher into build/       (default)
#   test      build then run tests/run-tests.sh
#   install   install into $PREFIX (default /opt/nekosdk)
#   clean     remove build/
#   dist      build a .deb into dist/ via packaging/build-deb.sh
#   deb       alias for dist
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
PREFIX=${PREFIX:-/opt/nekosdk}
GO=${GO:-go}
BUILD="$ROOT/build"
CFLAGS_BASE="-std=gnu17 -Wall -Wextra -fPIC -march=sandybridge -mtune=sandybridge -O3"
LDEXTRA=""
PGO_MODE="none"

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

CMD=build
while [ $# -gt 0 ]; do
    case "$1" in
        --lto) LDEXTRA="$LDEXTRA -flto" ;;
        --pgo-gen) PGO_MODE="generate" ;;
        --pgo-use) PGO_MODE="use" ;;
        -*) die "unknown option: $1 (use --lto|--pgo-gen|--pgo-use)" ;;
        *) CMD="$1" ;;
    esac
    shift
done

if [ "$PGO_MODE" = "generate" ]; then
    mkdir -p "$BUILD/pgo"
    CFLAGS_BASE="$CFLAGS_BASE -fprofile-generate=$BUILD/pgo"
    LDEXTRA="$LDEXTRA -fprofile-generate=$BUILD/pgo"
elif [ "$PGO_MODE" = "use" ]; then
    CFLAGS_BASE="$CFLAGS_BASE -fprofile-use=$BUILD/pgo -fprofile-correction"
    LDEXTRA="$LDEXTRA -fprofile-use=$BUILD/pgo"
fi

need_cc() { command -v gcc >/dev/null 2>&1 || die "gcc not found"; }
need_go() { command -v "$GO" >/dev/null 2>&1 || die "go not found: $GO"; }

cmd_build() {
    need_cc
    mkdir -p "$BUILD/lib" "$BUILD/bin" "$BUILD/tests" "$BUILD/tools" "$BUILD/share/neko/profiles" "$BUILD/include/neko_gl45"
    # shellcheck disable=SC2086
    gcc $CFLAGS_BASE $LDEXTRA -I"$ROOT/include" -I"$ROOT/src/shim" \
        -shared -Wl,-soname,libneko_gl45.so.0 \
        -o "$BUILD/lib/libneko_gl45.so.0.1.0" \
        "$ROOT/src/shim/shim.c" "$ROOT/src/shim/glsl.c" "$ROOT/src/shim/dsa.c" -ldl
    ln -sf libneko_gl45.so.0.1.0 "$BUILD/lib/libneko_gl45.so.0"
    ln -sf libneko_gl45.so.0 "$BUILD/lib/libneko_gl45.so"
    # shellcheck disable=SC2086
    gcc -std=gnu17 -Wall -Wextra -O2 -o "$BUILD/tests/test_gl45" \
        "$ROOT/tests/test_gl45.c" -lGL -lX11
    gcc -std=gnu17 -Wall -Wextra -O2 -o "$BUILD/tests/gl45est" \
        "$ROOT/gl45est/main.c" -lGL -lX11
    gcc -std=gnu17 -Wall -Wextra -O2 -o "$BUILD/tools/bench_gl" \
        "$ROOT/tools/bench/bench_gl.c" -lGL -lX11
    cp -f "$ROOT"/data/profiles/*.ini "$BUILD/share/neko/profiles/"
    cp -f "$ROOT/include/neko_gl45/neko_gl45.h" "$BUILD/include/neko_gl45/"
    if command -v "$GO" >/dev/null 2>&1; then
        (cd "$ROOT/tools/neko" && CGO_ENABLED=0 GOOS=linux "$GO" build -buildvcs=false -trimpath \
            -ldflags "-s -w" -o "$BUILD/bin/neko" .)
    else
        say "warning: go not found; launcher not built"
    fi
    say "built: $BUILD/lib/libneko_gl45.so"
    say "built: $BUILD/tests/test_gl45"
    say "built: $BUILD/tests/gl45est"
    say "built: $BUILD/tools/bench_gl"
    [ -x "$BUILD/bin/neko" ] && say "built: $BUILD/bin/neko"
}

cmd_test() {
    cmd_build
    "$ROOT/tests/run-tests.sh"
}

cmd_install() {
    cmd_build
    mkdir -p "$PREFIX/lib/neko" "$PREFIX/bin" "$PREFIX/share/neko/profiles" "$PREFIX/include/neko_gl45"
    install -m 0644 "$BUILD/lib/libneko_gl45.so.0.1.0" "$PREFIX/lib/"
    ln -sf libneko_gl45.so.0.1.0 "$PREFIX/lib/libneko_gl45.so.0"
    ln -sf libneko_gl45.so.0 "$PREFIX/lib/libneko_gl45.so"
    [ -x "$BUILD/tools/bench_gl" ] && install -m 0755 "$BUILD/tools/bench_gl" "$PREFIX/lib/neko/bench_gl"
    [ -x "$BUILD/bin/neko" ] && install -m 0755 "$BUILD/bin/neko" "$PREFIX/bin/neko"
    install -m 0644 "$ROOT"/data/profiles/*.ini "$PREFIX/share/neko/profiles/"
    install -m 0644 "$ROOT/include/neko_gl45/neko_gl45.h" "$PREFIX/include/neko_gl45/"
    say "installed into $PREFIX"
}

cmd_clean() {
    rm -rf "$BUILD"
    say "cleaned $BUILD"
}

cmd_dist() {
    "$ROOT/packaging/build-deb.sh"
}

case "$CMD" in
    build) cmd_build ;;
    test) cmd_test ;;
    install) cmd_install ;;
    clean) cmd_clean ;;
    dist|deb) cmd_dist ;;
    *) die "unknown command: $CMD (use build|test|install|clean|dist)" ;;
esac
