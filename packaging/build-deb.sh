#!/bin/sh
# Build a reproducible Debian 13 (trixie) .deb for NekoRender without root
# and without debhelper/dpkg-dev.
#
# usage: packaging/build-deb.sh [--no-build]
# output: dist/nekorender_<version>_amd64.deb
#
# Everything lives under /opt/nekosdk inside the package:
#   /opt/nekosdk/bin/neko
#   /opt/nekosdk/lib/libneko_gl45.so*
#   /opt/nekosdk/lib/neko/bench_gl
#   /opt/nekosdk/share/neko/profiles/*.ini
#   /opt/nekosdk/share/doc/nekorender/*
#   /opt/nekosdk/include/neko_gl45/neko_gl45.h
# postinst may create /usr/local/bin/neko -> /opt/nekosdk/bin/neko; prerm
# removes that symlink. No system Mesa or loader configuration is modified.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
VERSION=$(sed -n 's/^nekorender (\([^)]*\)).*/\1/p' "$ROOT/packaging/debian/changelog" | head -1)
[ -n "$VERSION" ] || VERSION=0.1.0
ARCH=amd64
PKG=nekorender
PREFIX=/opt/nekosdk
DIST="$ROOT/dist"
STAGE="$ROOT/build/deb-root/$PKG"
OUT="$DIST/${PKG}_${VERSION}_${ARCH}.deb"

if [ "${1:-}" != "--no-build" ]; then
    (cd "$ROOT" && ./build.sh build >/dev/null)
fi

[ -x "$ROOT/build/bin/neko" ] || { printf 'error: build/bin/neko missing\n' >&2; exit 1; }
[ -f "$ROOT/build/lib/libneko_gl45.so.0.1.0" ] || { printf 'error: shim missing\n' >&2; exit 1; }
[ -x "$ROOT/build/tools/bench_gl" ] || { printf 'error: bench_gl missing\n' >&2; exit 1; }

rm -rf "$STAGE"
mkdir -p "$STAGE$PREFIX/lib/neko" "$STAGE$PREFIX/bin" \
         "$STAGE$PREFIX/share/neko/profiles" \
         "$STAGE$PREFIX/share/doc/nekorender" \
         "$STAGE$PREFIX/include/neko_gl45" \
         "$STAGE/DEBIAN" "$DIST"

install -m 0644 "$ROOT/build/lib/libneko_gl45.so.0.1.0" "$STAGE$PREFIX/lib/"
ln -sf libneko_gl45.so.0.1.0 "$STAGE$PREFIX/lib/libneko_gl45.so.0"
ln -sf libneko_gl45.so.0 "$STAGE$PREFIX/lib/libneko_gl45.so"
install -m 0755 "$ROOT/build/tools/bench_gl" "$STAGE$PREFIX/lib/neko/bench_gl"
install -m 0755 "$ROOT/build/bin/neko" "$STAGE$PREFIX/bin/neko"
install -m 0644 "$ROOT"/data/profiles/*.ini "$STAGE$PREFIX/share/neko/profiles/"
install -m 0644 "$ROOT/include/neko_gl45/neko_gl45.h" "$STAGE$PREFIX/include/neko_gl45/"
for doc in "$ROOT"/docs/*.md; do
    [ -f "$doc" ] && install -m 0644 "$doc" "$STAGE$PREFIX/share/doc/nekorender/"
done
install -m 0644 "$ROOT/LICENSE" "$STAGE$PREFIX/share/doc/nekorender/"
install -m 0644 "$ROOT/howitwork.md" "$STAGE$PREFIX/share/doc/nekorender/"
install -m 0644 "$ROOT/packaging/debian/copyright" "$STAGE$PREFIX/share/doc/nekorender/copyright"

SIZE=$(du -sk "$STAGE$PREFIX" | cut -f1)
MAINT=$(sed -n 's/^Maintainer: //p' "$ROOT/packaging/debian/control" | head -1)
# Binary control: the Package: stanza plus Version/Maintainer from the source stanza.
awk -v ver="$VERSION" -v maint="$MAINT" -v size="$SIZE" '
    /^Package:/ { on = 1; print; print "Version: " ver; print "Maintainer: " maint; next }
    on { gsub(/@INSTALLED_SIZE@/, size); print }
' "$ROOT/packaging/debian/control" > "$STAGE/DEBIAN/control"
install -m 0755 "$ROOT/packaging/debian/postinst" "$STAGE/DEBIAN/postinst"
install -m 0755 "$ROOT/packaging/debian/prerm" "$STAGE/DEBIAN/prerm"
( cd "$STAGE" && find opt -type f -exec md5sum {} + | LC_ALL=C sort -k2 > DEBIAN/md5sums )

# Reproducible build: fixed timestamp and deterministic ordering.
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-1766400000}
find "$STAGE" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
export TZ=UTC LC_ALL=C

dpkg-deb --root-owner-group -Zxz -z9 --build "$STAGE" "$OUT" >/dev/null

printf 'built: %s\n' "$OUT"
printf 'sha256: %s\n' "$(sha256sum "$OUT" | cut -d' ' -f1)"
printf 'size: %s bytes\n' "$(stat -c %s "$OUT")"
