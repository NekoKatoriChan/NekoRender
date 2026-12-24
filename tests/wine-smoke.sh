#!/bin/sh
# NekoRender opt-in Wine smoke test.
#
# Launches a legal Windows .exe through `neko run --backend wine-opengl` in the
# isolated NekoRender wineprefix, waits until an X11 window owned by the exe is
# mapped/viewable, saves a screenshot if xwd/ffmpeg are available, then stops
# the run. This is a "does it boot and present a window" smoke check for the
# Wine/wined3d backend, not a gameplay or performance certification. The
# wine-opengl backend does not preload libneko_gl45.so, so this does NOT test
# the GL 4.5->3.3 translation shim (tests/run-tests.sh covers that).
#
# Usage:
#   tests/wine-smoke.sh /path/to/app.exe [wait-seconds] [title-substring]
#   NEKO_WINE_TEST_EXE=/path/to/app.exe tests/wine-smoke.sh
#
# Environment:
#   NEKO_WINE_TEST_TITLE  window title substring to look for (optional)
#   NEKO_WINE_SMOKE_OUT   output dir (default: build/wine-smoke)
#   NEKO_TEST_BUILD       build dir (default: <repo>/build)
#   LANG / LC_ALL         e.g. LANG=ja_JP.UTF-8 for Japanese-locale games
#
# Exit codes: 0 pass, 1 fail, 77 skip (missing exe / wine / X11 tooling).
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD=${NEKO_TEST_BUILD:-"$ROOT/build"}
NEKO="$BUILD/bin/neko"

EXE=${1:-${NEKO_WINE_TEST_EXE:-}}
WAIT=${2:-15}
TITLE=${3:-${NEKO_WINE_TEST_TITLE:-}}
OUT=${NEKO_WINE_SMOKE_OUT:-"$BUILD/wine-smoke"}

skip() { printf 'skip - %s\n' "$1"; exit 77; }
bad()  { printf 'FAIL - %s\n' "$1"; exit 1; }
ok()   { printf 'ok - %s\n' "$1"; }

[ -n "$EXE" ] || skip "no test exe given (pass an .exe path or set NEKO_WINE_TEST_EXE)"
[ -f "$EXE" ] || skip "test exe not found: $EXE"
[ -x "$NEKO" ] || bad "launcher not built: $NEKO (run ./build.sh build)"
command -v wine >/dev/null 2>&1 || skip "wine not installed"
command -v xwininfo >/dev/null 2>&1 || skip "xwininfo not installed (x11-utils)"
[ -n "${DISPLAY:-}" ] || skip "no DISPLAY"
xwininfo -root >/dev/null 2>&1 || skip "cannot talk to X display ${DISPLAY:-?}"

mkdir -p "$OUT" || bad "cannot create output dir $OUT"

# Remember the current X mode: Wine/wined3d can switch the RandR mode to the
# game's resolution and leave it there after exit. cleanup restores it.
XR_OUT=$(xrandr --query 2>/dev/null | awk '/ connected/{print $1; exit}')
XR_MODE=$(xrandr --query 2>/dev/null | awk -v o="$XR_OUT" '$1==o { for(i=1;i<=NF;i++) if ($i ~ /^[0-9]+x[0-9]+\+/) { sub(/\+.*/,"",$i); print $i; exit } }')
if [ -n "$XR_OUT" ] && [ -n "$XR_MODE" ]; then
    printf 'x mode  : %s %s (will be restored on exit)\n' "$XR_OUT" "$XR_MODE"
fi

LOG="$OUT/launch.log"
TREE="$OUT/tree.txt"
EXE_ABS=$(CDPATH= cd -- "$(dirname -- "$EXE")" && pwd)/$(basename -- "$EXE")
EXE_BASE=$(basename -- "$EXE" | tr 'A-Z' 'a-z')
EXE_DIR=$(dirname -- "$EXE_ABS")

# NekoRender wineprefix (from the launcher's own dry-run plan).
PREFIX=$("$NEKO" run --profile performance --backend wine-opengl --dry-run -- "$EXE_ABS" 2>/dev/null | sed -n 's/^  WINEPREFIX=//p' | head -1)
[ -n "$PREFIX" ] || PREFIX="$HOME/.local/state/nekorender/wineprefix"

cleanup() {
    [ -n "${PID:-}" ] && kill "$PID" 2>/dev/null
    WINEPREFIX="$PREFIX" wineserver -k >/dev/null 2>&1
    # A stale/hung wineserver may survive `wineserver -k`; reap matching pids.
    for p in $(pgrep -f '\\.exe' 2>/dev/null); do
        if tr '\0' '\n' < "/proc/$p/environ" 2>/dev/null | grep -qx "WINEPREFIX=$PREFIX"; then
            kill -9 "$p" 2>/dev/null
        fi
    done
    if [ -n "${XR_OUT:-}" ] && [ -n "${XR_MODE:-}" ] && command -v xrandr >/dev/null 2>&1; then
        CUR=$(xrandr --query 2>/dev/null | awk -v o="$XR_OUT" '$1==o { for(i=1;i<=NF;i++) if ($i ~ /^[0-9]+x[0-9]+\+/) { sub(/\+.*/,"",$i); print $i; exit } }')
        if [ -n "$CUR" ] && [ "$CUR" != "$XR_MODE" ]; then
            xrandr --output "$XR_OUT" --mode "$XR_MODE" >/dev/null 2>&1 && \
                printf 'note - restored X mode to %s %s\n' "$XR_OUT" "$XR_MODE"
        fi
    fi
}
trap cleanup EXIT INT TERM

printf 'exe     : %s\n' "$EXE_ABS"
printf 'prefix  : %s\n' "$PREFIX"
printf 'log     : %s\n' "$LOG"

(
    cd "$EXE_DIR" || exit 1
    NEKO_RENDER_PREFIX="$BUILD" timeout -k 3 "$((WAIT + 15))" \
        "$NEKO" run --profile performance --backend wine-opengl -- "$EXE_ABS" > "$LOG" 2>&1
) &
PID=$!

find_window() {
    xwininfo -root -tree > "$TREE" 2>&1 || return 1
    # Prefer a title match when given, otherwise match by exe class name.
    if [ -n "$TITLE" ]; then
        grep "\"$TITLE" "$TREE" | grep -E '[0-9]+x[0-9]+\+' | \
            awk '{ for (i=1;i<=NF;i++) if ($i ~ /^[0-9]+x[0-9]+\+/) { split($i,a,"x"); if (a[1]*a[2] > best) { best=a[1]*a[2]; id=$1 } } } END { print id }'
    else
        grep "(\"$EXE_BASE\"" "$TREE" | grep -E '[0-9]+x[0-9]+\+' | \
            awk '{ for (i=1;i<=NF;i++) if ($i ~ /^[0-9]+x[0-9]+\+/) { split($i,a,"x"); if (a[1]*a[2] > best) { best=a[1]*a[2]; id=$1 } } } END { print id }'
    fi
}

WID=""
STATE=""
elapsed=0
while [ "$elapsed" -lt "$WAIT" ]; do
    sleep 1
    elapsed=$((elapsed + 1))
    kill -0 "$PID" 2>/dev/null || break
    WID=$(find_window)
    [ -n "$WID" ] || continue
    STATE=$(xwininfo -id "$WID" 2>/dev/null | sed -n 's/^  Map State: //p')
    if [ "$STATE" = "IsViewable" ]; then
        break
    fi
    WID=""
done

if [ -z "$WID" ] || [ "$STATE" != "IsViewable" ]; then
    printf '%s\n' "--- launch.log (tail) ---"
    tail -20 "$LOG" 2>/dev/null | sed 's/^/  /'
    bad "$EXE_BASE did not present a viewable X11 window within ${WAIT}s"
fi

ok "$EXE_BASE presented a viewable window (id $WID, ${elapsed}s)"
cp "$TREE" "$OUT/tree.txt" 2>/dev/null
xwininfo -id "$WID" > "$OUT/window.txt" 2>&1

if command -v xwd >/dev/null 2>&1 && command -v ffmpeg >/dev/null 2>&1; then
    sleep 1
    if xwd -silent -id "$WID" -out "$OUT/window.xwd" 2>/dev/null && \
       ffmpeg -loglevel error -y -f xwd_pipe -i "$OUT/window.xwd" -frames:v 1 "$OUT/window.png" 2>/dev/null; then
        rm -f "$OUT/window.xwd"
        ok "screenshot saved: $OUT/window.png"
    else
        rm -f "$OUT/window.xwd"
        printf 'note - screenshot capture failed (window may use GLX direct rendering)\n'
    fi
else
    printf 'note - xwd/ffmpeg not installed; screenshot skipped\n'
fi

exit 0
