#!/bin/sh
# NekoRender installer: build and install the shim, launcher, profiles,
# bench_gl, header and docs.
#
#   ./install.sh                 user install (default, no root)
#                                -> ${XDG_DATA_HOME:-$HOME/.local/share}/nekosdk
#   sudo ./install.sh --system   system install -> /opt/nekosdk
#                                (+ /usr/local/bin/neko symlink)
#   ./install.sh --prefix DIR    custom prefix
#   ./install.sh --uninstall     remove installed files (same mode/prefix flags)
#
# options:
#   --user | --system   install mode (default: user; --system needs root/sudo)
#   --prefix DIR        installation prefix (absolute path)
#   --no-build          use existing build/ outputs (do not run build.sh)
#   --no-link           do not create the `neko` symlink
#   --uninstall         remove files installed under the prefix
#   -y, --yes           do not ask for confirmation on --uninstall
#   -h, --help          show this help
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BUILD="$ROOT/build"
VERSION=$(sed -n 's/^nekorender (\([^)]*\)).*/\1/p' "$ROOT/packaging/debian/changelog" 2>/dev/null | head -1)
[ -n "$VERSION" ] || VERSION=0.1.0

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
usage() {
    sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'
}

MODE=user
PREFIX_ARG=
DO_BUILD=1
DO_LINK=1
ACTION=install
ASSUME_YES=0

while [ $# -gt 0 ]; do
    case "$1" in
        --user) MODE=user ;;
        --system) MODE=system ;;
        --prefix)
            [ $# -ge 2 ] || die "--prefix needs a directory"
            PREFIX_ARG=$2
            shift
            ;;
        --prefix=*) PREFIX_ARG=${1#--prefix=} ;;
        --no-build) DO_BUILD=0 ;;
        --no-link) DO_LINK=0 ;;
        --uninstall|--remove) ACTION=uninstall ;;
        -y|--yes) ASSUME_YES=1 ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown option: $1 (try --help)" ;;
    esac
    shift
done

if [ -n "$PREFIX_ARG" ]; then
    PREFIX=$PREFIX_ARG
elif [ "$MODE" = system ]; then
    PREFIX=/opt/nekosdk
else
    PREFIX=${XDG_DATA_HOME:-$HOME/.local/share}/nekosdk
fi
case "$PREFIX" in
    /*) ;;
    *) die "prefix must be an absolute path: $PREFIX" ;;
esac
PREFIX=${PREFIX%/}
[ -n "$PREFIX" ] || die "refusing empty install prefix"

if [ "$MODE" = system ]; then
    LINK=/usr/local/bin/neko
else
    LINK=${XDG_BIN_HOME:-$HOME/.local/bin}/neko
fi

# For a system install as a normal user, build as that user first (so build
# artifacts are not left root-owned), then re-exec the install step via sudo.
if [ "$MODE" = system ] && [ "$(id -u)" -ne 0 ]; then
    command -v sudo >/dev/null 2>&1 || die "system install needs root (sudo not found); try ./install.sh --user or --prefix DIR"
    if [ "$ACTION" = install ] && [ "$DO_BUILD" = 1 ]; then
        "$ROOT/build.sh" build
        DO_BUILD=0
    fi
    set -- --system --no-build
    [ -n "$PREFIX_ARG" ] && set -- "$@" --prefix "$PREFIX_ARG"
    [ "$DO_LINK" = 0 ] && set -- "$@" --no-link
    [ "$ASSUME_YES" = 1 ] && set -- "$@" --yes
    [ "$ACTION" = uninstall ] && set -- "$@" --uninstall
    exec sudo sh "$ROOT/install.sh" "$@"
fi

can_write_prefix() {
    if [ -d "$PREFIX" ]; then
        [ -w "$PREFIX" ]
    else
        parent=$PREFIX
        while [ ! -d "$parent" ]; do
            parent=$(dirname "$parent")
        done
        [ -w "$parent" ]
    fi
}

if [ "$(id -u)" -ne 0 ] && ! can_write_prefix; then
    die "cannot write $PREFIX (use --system with sudo, or a writable --prefix DIR)"
fi

link_launcher() {
    linkdir=$(dirname "$LINK")
    if [ ! -d "$linkdir" ]; then
        mkdir -p "$linkdir" 2>/dev/null || true
    fi
    if [ ! -d "$linkdir" ]; then
        say "warning: cannot create $linkdir; launcher link skipped"
        return 0
    fi
    if [ -L "$LINK" ]; then
        ln -sfn "$PREFIX/bin/neko" "$LINK" || say "warning: cannot update $LINK"
    elif [ -e "$LINK" ]; then
        say "warning: $LINK exists and is not a symlink; leaving it alone"
    else
        ln -s "$PREFIX/bin/neko" "$LINK" 2>/dev/null || say "warning: cannot create $LINK"
    fi
}

uninstall() {
    target="$PREFIX/bin/neko"
    say "Removing NekoRender from $PREFIX"
    if [ "$DO_LINK" = 1 ]; then
        say "and symlink $LINK (only if it points to $target)"
    fi
    if [ "$ASSUME_YES" != 1 ]; then
        printf 'Continue? [y/N] '
        IFS= read -r ans || ans=
        case "$ans" in
            y|Y|yes|YES) ;;
            *) say "cancelled"; exit 0 ;;
        esac
    fi

    rm -f "$PREFIX/bin/neko" \
          "$PREFIX/lib/libneko_gl45.so" \
          "$PREFIX/lib/libneko_gl45.so.0" \
          "$PREFIX/lib/libneko_gl45.so.0.1.0" \
          "$PREFIX/lib/neko/bench_gl" \
          "$PREFIX/include/neko_gl45/neko_gl45.h" \
          "$PREFIX/share/doc/nekorender/LICENSE" \
          "$PREFIX/share/doc/nekorender/copyright" \
          "$PREFIX/share/doc/nekorender/howitwork.md"
    for f in "$ROOT"/data/profiles/*.ini; do
        [ -f "$f" ] && rm -f "$PREFIX/share/neko/profiles/$(basename "$f")"
    done
    for f in "$ROOT"/docs/*.md; do
        [ -f "$f" ] && rm -f "$PREFIX/share/doc/nekorender/$(basename "$f")"
    done
    if [ "$DO_LINK" = 1 ] && [ -L "$LINK" ] && [ "$(readlink "$LINK")" = "$target" ]; then
        rm -f "$LINK"
    fi
    rmdir "$PREFIX/lib/neko" "$PREFIX/lib" "$PREFIX/bin" \
          "$PREFIX/share/neko/profiles" "$PREFIX/share/neko" \
          "$PREFIX/share/doc/nekorender" "$PREFIX/share/doc" "$PREFIX/share" \
          "$PREFIX/include/neko_gl45" "$PREFIX/include" "$PREFIX" 2>/dev/null || true
    say "removed NekoRender files from $PREFIX"
}

if [ "$ACTION" = uninstall ]; then
    uninstall
    exit 0
fi

if [ "$DO_BUILD" = 1 ]; then
    [ -x "$ROOT/build.sh" ] || die "build.sh not found in $ROOT"
    (cd "$ROOT" && ./build.sh build)
fi

[ -x "$BUILD/bin/neko" ] || die "missing $BUILD/bin/neko (run without --no-build)"
[ -f "$BUILD/lib/libneko_gl45.so.0.1.0" ] || die "missing $BUILD/lib/libneko_gl45.so.0.1.0"
[ -x "$BUILD/tools/bench_gl" ] || die "missing $BUILD/tools/bench_gl"

install -d "$PREFIX/bin" "$PREFIX/lib/neko" \
           "$PREFIX/share/neko/profiles" "$PREFIX/share/doc/nekorender" \
           "$PREFIX/include/neko_gl45"

install -m 0644 "$BUILD/lib/libneko_gl45.so.0.1.0" "$PREFIX/lib/"
ln -sfn libneko_gl45.so.0.1.0 "$PREFIX/lib/libneko_gl45.so.0"
ln -sfn libneko_gl45.so.0 "$PREFIX/lib/libneko_gl45.so"
install -m 0755 "$BUILD/tools/bench_gl" "$PREFIX/lib/neko/bench_gl"
install -m 0755 "$BUILD/bin/neko" "$PREFIX/bin/neko"
install -m 0644 "$ROOT"/data/profiles/*.ini "$PREFIX/share/neko/profiles/"
install -m 0644 "$ROOT/include/neko_gl45/neko_gl45.h" "$PREFIX/include/neko_gl45/"
for doc in "$ROOT"/docs/*.md; do
    [ -f "$doc" ] && install -m 0644 "$doc" "$PREFIX/share/doc/nekorender/"
done
install -m 0644 "$ROOT/LICENSE" "$PREFIX/share/doc/nekorender/"
install -m 0644 "$ROOT/howitwork.md" "$PREFIX/share/doc/nekorender/"
[ -f "$ROOT/packaging/debian/copyright" ] && \
    install -m 0644 "$ROOT/packaging/debian/copyright" "$PREFIX/share/doc/nekorender/copyright"

if [ "$DO_LINK" = 1 ]; then
    link_launcher
fi

say "installed NekoRender $VERSION into $PREFIX"
if [ "$DO_LINK" = 1 ] && [ -L "$LINK" ]; then
    say "launcher: $LINK -> $PREFIX/bin/neko"
    case ":${PATH:-}:" in
        *":$(dirname "$LINK"):"*) ;;
        *) say "note: $(dirname "$LINK") is not in PATH; run $PREFIX/bin/neko or add it" ;;
    esac
fi
