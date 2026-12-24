#!/bin/sh
# NekoRender x NekoSDK integration check.
#
# Builds tests/nekosdk-demo/demo3d.nk with NekoSDK's `--linux3d` pipeline
# (cgo X11/GLX/GL 3.3 Core scene3d runtime) and runs the resulting binary
# through the `neko` launcher:
#   * --backend opengl  (native GL 3.3, no shim)
#   * --backend gl45    (LD_PRELOAD libneko_gl45.so, verbose)
# Both render the same headless frames to a PNG; the images must match byte
# for byte and the shim must stay transparent for a 3.3-only app.
#
# usage: tests/nekosdk-integration.sh
# env:   NEKOSDK_BIN=/path/to/nekosdk (default: ../NekoSDK/nekosdk or PATH)
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD=${NEKO_TEST_BUILD:-"$ROOT/build"}
NEKO="$BUILD/bin/neko"
NEKOSDK=${NEKOSDK_BIN:-}
if [ -z "$NEKOSDK" ]; then
    for cand in "$ROOT/../NekoSDK/nekosdk" "$ROOT/../nekosdk/nekosdk"; do
        if [ -x "$cand" ]; then NEKOSDK=$cand; break; fi
    done
fi
if [ -z "$NEKOSDK" ]; then
    NEKOSDK=$(command -v nekosdk 2>/dev/null || true)
fi

if [ -z "$NEKOSDK" ] || [ ! -x "$NEKOSDK" ]; then
    printf 'skip - nekosdk binary not found (set NEKOSDK_BIN)\n'
    exit 0
fi
if [ ! -x "$NEKO" ]; then
    printf 'error: %s missing, run ./build.sh build first\n' "$NEKO" >&2
    exit 2
fi
if [ -z "${DISPLAY:-}" ]; then
    printf 'error: DISPLAY not set\n' >&2
    exit 2
fi

TMP=$(mktemp -d "${TMPDIR:-/tmp}/nekorender-nekosdk.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM

PASS=0
FAIL=0
ok()  { PASS=$((PASS + 1)); printf 'ok - %s\n' "$1"; }
bad() { FAIL=$((FAIL + 1)); printf 'FAIL - %s\n' "$1"; }

printf '== building NekoSDK --linux3d demo with %s ==\n' "$NEKOSDK"
if ! (cd "$ROOT/tests/nekosdk-demo" && "$NEKOSDK" demo3d.nk --linux3d -o "$TMP/demo3d") >"$TMP/build.log" 2>&1; then
    cat "$TMP/build.log" >&2
    bad "nekosdk --linux3d build failed"
    printf 'RESULT: FAILED (%d passed, %d failed)\n' "$PASS" "$FAIL"
    exit 1
fi
ok "nekosdk --linux3d built demo3d"

export NEKO_RENDER_PREFIX="$BUILD"
if "$NEKO" run --profile performance --backend opengl --quiet -- "$TMP/demo3d" --screenshot "$TMP/native.png" >"$TMP/native.log" 2>&1; then
    ok "demo3d runs with --backend opengl"
else
    cat "$TMP/native.log" >&2
    bad "demo3d failed with --backend opengl"
fi

if "$NEKO" run --profile extreme --backend gl45 --verbose -- "$TMP/demo3d" --screenshot "$TMP/gl45.png" >"$TMP/gl45.log" 2>&1; then
    ok "demo3d runs with --backend gl45 (shim preloaded)"
else
    cat "$TMP/gl45.log" >&2
    bad "demo3d failed with --backend gl45"
fi

if grep -q '\[neko_gl45\]' "$TMP/gl45.log"; then
    ok "shim log shows it was loaded by the NekoSDK scene3d app"
else
    bad "shim was not active under --backend gl45"
fi
if grep -q 'context 3.3 created natively' "$TMP/gl45.log"; then
    ok "3.3 Core request passes through without spoof"
else
    bad "unexpected context handling for the 3.3 scene3d app"
fi

if [ -s "$TMP/native.png" ] && [ -s "$TMP/gl45.png" ]; then
    if cmp -s "$TMP/native.png" "$TMP/gl45.png"; then
        ok "native and gl45 screenshot identical ($(stat -c %s "$TMP/native.png") bytes)"
    else
        bad "screenshot differs between native and gl45 backends"
    fi
else
    bad "screenshot was not produced"
fi

# --- NekoFPS .nk workload ------------------------------------------------
printf '== building NekoFPS .nk scene3d workload ==\n'
if ! (cd "$ROOT/tools/nekofps" && "$NEKOSDK" nekofps.nk --linux3d -o "$TMP/nekofps") >"$TMP/nekofps-build.log" 2>&1; then
    cat "$TMP/nekofps-build.log" >&2
    bad "nekosdk --linux3d build failed for nekofps.nk"
else
    ok "nekosdk --linux3d built nekofps.nk"
    if "$NEKO" run --profile faithful --backend opengl --quiet -- "$TMP/nekofps" --screenshot "$TMP/nfps-native.png" >"$TMP/nfps-native.log" 2>&1 &&
       "$NEKO" run --profile performance --backend gl45 --quiet -- "$TMP/nekofps" --screenshot "$TMP/nfps-gl45.png" >"$TMP/nfps-gl45.log" 2>&1; then
        ok "nekofps runs with opengl and gl45 backends"
    else
        cat "$TMP/nfps-native.log" "$TMP/nfps-gl45.log" >&2
        bad "nekofps failed to run"
    fi
    if [ -s "$TMP/nfps-native.png" ] && [ -s "$TMP/nfps-gl45.png" ] && cmp -s "$TMP/nfps-native.png" "$TMP/nfps-gl45.png"; then
        ok "nekofps native and gl45 screenshots identical ($(stat -c %s "$TMP/nfps-native.png") bytes)"
    else
        bad "nekofps screenshot missing or differs between backends"
    fi
fi

printf 'NekoSDK integration: %d passed, %d failed\n' "$PASS" "$FAIL"
if [ "$FAIL" -ne 0 ]; then
    printf 'RESULT: FAILED\n'
    exit 1
fi
printf 'RESULT: PASSED\n'
exit 0
