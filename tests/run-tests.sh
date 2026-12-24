#!/bin/sh
# NekoRender test driver.
#
# Expects ./build.sh build to have been run (or build/ to exist).
# Runs:
#   1. native baseline: glxinfo -B without shim must stay at real 3.3
#   2. conformance test_gl45 under LD_PRELOAD=libneko_gl45.so
#   3. launcher smoke: gl45 spoof vs native vs rollback
#   4. optional glxgears smoke (SKIP_GEARS=1 to skip)
#
# Exit code: 0 if every check passed, 1 otherwise.
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD=${NEKO_TEST_BUILD:-"$ROOT/build"}
LIB="$BUILD/lib/libneko_gl45.so"
TESTBIN="$BUILD/tests/test_gl45"
GL45EST="$BUILD/tests/gl45est"
NEKO="$BUILD/bin/neko"
DISPLAY=${DISPLAY:-:0}
export DISPLAY

PASS=0
FAIL=0
SKIP=0

ok()   { PASS=$((PASS + 1)); printf 'ok - %s\n' "$1"; }
bad()  { FAIL=$((FAIL + 1)); printf 'FAIL - %s\n' "$1"; }
skip() { SKIP=$((SKIP + 1)); printf 'skip - %s\n' "$1"; }

note() { printf '\n== %s ==\n' "$1"; }

have() { command -v "$1" >/dev/null 2>&1; }

if [ ! -f "$LIB" ] || [ ! -x "$TESTBIN" ]; then
    printf 'error: build artifacts missing (%s / %s); run ./build.sh build first\n' "$LIB" "$TESTBIN" >&2
    exit 2
fi

if [ -z "${DISPLAY:-}" ]; then
    printf 'error: no DISPLAY (set DISPLAY=:0 or run under X)\n' >&2
    exit 2
fi

if ! xdpyinfo >/dev/null 2>&1 && ! glxinfo -B >/dev/null 2>&1; then
    printf 'error: cannot talk to X display %s\n' "$DISPLAY" >&2
    exit 2
fi

# --- 1. baseline without shim ------------------------------------------------
note "baseline (no shim): native GL stays 3.3"
if have glxinfo; then
    VER=$(glxinfo -B 2>/dev/null | sed -n 's/^OpenGL core profile version string: //p' | head -1)
    printf '  native core version: %s\n' "$VER"
    case "$VER" in
        3.3*) ok "native core context is 3.3 (not polluted)" ;;
        "")   bad "native glxinfo gave no core version" ;;
        *)    bad "native core version changed unexpectedly: $VER" ;;
    esac
    if glxinfo 2>/dev/null | grep -q "NekoRender"; then
        bad "NekoRender string leaked into native glxinfo"
    else
        ok "no NekoRender spoof without shim"
    fi
else
    skip "glxinfo not installed"
fi

# --- 2. conformance test under shim -----------------------------------------
note "conformance test (libneko_gl45.so preloaded)"
OUT=$(LD_PRELOAD="$LIB" NEKO_GL45_VERBOSE=1 "$TESTBIN" 2>&1)
RC=$?
printf '%s\n' "$OUT" | sed 's/^/  /'
if [ "$RC" -eq 0 ] && printf '%s\n' "$OUT" | grep -q "ALL CHECKS PASSED"; then
    ok "test_gl45 passed under shim"
else
    bad "test_gl45 failed under shim (exit $RC)"
fi
for needle in \
    "GL_VERSION reports translated 4.5" \
    "GLSL 450 vertex shader compiles" \
    "SSBO shader is rejected" \
    "compute shader is rejected" \
    "tessellation shader is rejected" \
    "DSA 3D texture subimage/get round-trip" \
    "glGetTextureSubImage returns the requested 2D crop" \
    "glCopyImageSubData copies 2D RGBA8 content" \
    "glClearTexSubImage clears only the requested sub-rectangle" \
    "glTextureView exposes the original texture storage" \
    "glClearTexImage + glGetTextureImage round-trip" \
    "glTextureParameteri on 3D texture raises no error" \
    "glBindTextures binds consecutive texture units" \
    "glClearBufferData fills the buffer with the repeated pattern" \
    "buffer storage flags are queryable" \
    "glMapNamedBufferRange exposes buffer data" \
    "mapped write becomes visible after unmap" \
    "triangle rendered into DSA FBO" \
    "3.3 context request is not spoofed"
do
    if printf '%s\n' "$OUT" | grep -q "ok: .*$needle"; then
        ok "conformance check: $needle"
    else
        bad "conformance check missing: $needle"
    fi
done

# --- 2b. gl45est sample / conformance program under launcher (hardware) -----
note "gl45est OpenGL 4.5 sample (neko run --backend gl45)"
if [ -x "$GL45EST" ] && [ -x "$NEKO" ]; then
    EOUT=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend gl45 --quiet -- "$GL45EST" 2>&1)
    ERC=$?
    printf '%s\n' "$EOUT" | grep -E "^(FAIL|GL45EST|ok: hardware renderer|ok: no software)" | sed 's/^/  /'
    if [ "$ERC" -eq 0 ] && printf '%s\n' "$EOUT" | grep -q "GL45EST PASS" && \
       printf '%s\n' "$EOUT" | grep -q "ok: hardware renderer is Intel HD Graphics 3000" && \
       printf '%s\n' "$EOUT" | grep -q "ok: no software rasterizer"; then
        ok "gl45est sample passed through shim on HD 3000 (no software renderer)"
    else
        bad "gl45est sample failed under shim (exit $ERC)"
    fi
else
    skip "gl45est or launcher not built"
fi

# --- 3. glxinfo through shim -------------------------------------------------
note "glxinfo -B under shim"
if have glxinfo; then
    SHIM_OUT=$(LD_PRELOAD="$LIB" glxinfo -B 2>/dev/null)
    if printf '%s\n' "$SHIM_OUT" | grep -q "4.5 (Core Profile) NekoRender"; then
        ok "shim GL_VERSION reports 4.5 NekoRender"
    else
        bad "shim GL_VERSION did not report 4.5 NekoRender"
        printf '%s\n' "$SHIM_OUT" | grep -i "opengl" | sed 's/^/  /'
    fi
    if printf '%s\n' "$SHIM_OUT" | grep -q "shading language version string: 4.50"; then
        ok "shim GLSL reports 4.50"
    else
        bad "shim GLSL did not report 4.50"
    fi
    if printf '%s\n' "$SHIM_OUT" | grep -q "Mesa Intel(R) HD Graphics 3000"; then
        ok "real renderer string preserved"
    else
        bad "real renderer string missing"
    fi
    if NEKO_GL45_DISABLE=1 LD_PRELOAD="$LIB" glxinfo -B 2>/dev/null | grep -q "3.3 (Core Profile) Mesa"; then
        ok "NEKO_GL45_DISABLE=1 bypasses the shim"
    else
        bad "NEKO_GL45_DISABLE=1 did not bypass the shim"
    fi
    FORCE33=$(NEKO_GL45_FORCE_SPOOF=1 LD_PRELOAD="$LIB" "$TESTBIN" --33-only 2>/dev/null \
                | sed -n 's/^GL_VERSION: //p')
    case "$FORCE33" in
        *NekoRender*) ok "NEKO_GL45_FORCE_SPOOF=1 spoofs even a 3.3 request" ;;
        *) bad "NEKO_GL45_FORCE_SPOOF=1 did not spoof 3.3 request (got: ${FORCE33:-none})" ;;
    esac
else
    skip "glxinfo not installed"
fi

# --- 4. launcher smoke -------------------------------------------------------
note "launcher: neko run --backend gl45 vs opengl vs rollback"
if [ -x "$NEKO" ] && have glxinfo; then
    L45=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend gl45 --quiet -- glxinfo -B 2>/dev/null \
            | sed -n 's/^OpenGL core profile version string: //p' | head -1)
    case "$L45" in
        *NekoRender*) ok "neko run --backend gl45 spoofs 4.5" ;;
        *) bad "neko run --backend gl45 did not spoof (got: ${L45:-none})" ;;
    esac
    LOP=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend opengl --quiet -- glxinfo -B 2>/dev/null \
            | sed -n 's/^OpenGL core profile version string: //p' | head -1)
    case "$LOP" in
        3.3*Mesa*) ok "neko run --backend opengl stays native 3.3" ;;
        *) bad "neko run --backend opengl wrong version (got: ${LOP:-none})" ;;
    esac
    LDRY=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --profile extreme --backend gl45 --dry-run -- glxinfo -B 2>/dev/null)
    if printf '%s\n' "$LDRY" | grep -q "LD_PRELOAD=$LIB" && printf '%s\n' "$LDRY" | grep -q "NEKO_GL45_FORCE_SPOOF=1"; then
        ok "neko --dry-run prints preload and extreme profile env"
    else
        bad "neko --dry-run output missing expected env"
    fi
    LAUTO=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend auto --dry-run -- glxinfo -B 2>/dev/null)
    if printf '%s\n' "$LAUTO" | grep -q "LD_PRELOAD=$LIB"; then
        ok "auto backend uses profile backend (performance -> gl45)"
    else
        bad "auto backend did not use performance profile backend"
    fi
    LFTH=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --profile faithful --dry-run -- glxinfo -B 2>/dev/null)
    if printf '%s\n' "$LFTH" | grep -q "LD_PRELOAD=$LIB"; then
        bad "faithful auto backend preloaded shim"
    else
        ok "faithful auto backend stays native opengl"
    fi
    LLL=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend llvmpipe --dry-run -- glxinfo -B 2>/dev/null)
    if printf '%s\n' "$LLL" | grep -q "LIBGL_ALWAYS_SOFTWARE=1" &&
       ! printf '%s\n' "$LLL" | grep -q "LD_PRELOAD=$LIB"; then
        ok "llvmpipe backend forces software GL without shim"
    else
        bad "llvmpipe backend env wrong"
    fi
    LBLA=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --dry-run -- blender --factory-startup 2>/dev/null)
    if printf '%s\n' "$LBLA" | grep -q "LIBGL_ALWAYS_SOFTWARE=1" &&
       ! printf '%s\n' "$LBLA" | grep -q "LD_PRELOAD=$LIB"; then
        ok "auto backend selects llvmpipe for Blender"
    else
        bad "auto backend did not select llvmpipe for Blender"
    fi
    LRB=$(LD_PRELOAD="$LIB" NEKO_GL45_VERBOSE=1 NEKO_RENDER_PREFIX="$BUILD" \
            "$NEKO" rollback -- glxinfo -B 2>/dev/null \
            | sed -n 's/^OpenGL core profile version string: //p' | head -1)
    case "$LRB" in
        3.3*Mesa*) ok "neko rollback removes shim env" ;;
        *) bad "neko rollback leaked shim (got: ${LRB:-none})" ;;
    esac
    if NEKO_RENDER_PREFIX="$BUILD" "$NEKO" doctor >/dev/null 2>&1; then
        ok "neko doctor exits 0"
    else
        bad "neko doctor failed"
    fi
    if NEKO_RENDER_PREFIX="$BUILD" "$NEKO" profiles | grep -q '^\[performance\]'; then
        ok "neko profiles lists performance"
    else
        bad "neko profiles missing performance"
    fi
    LWRAP=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" PROTON_USE_WINED3D=1 --dry-run env FOO=bar 2>/dev/null)
    if printf '%s\n' "$LWRAP" | grep -q "PROTON_USE_WINED3D=1" &&
       printf '%s\n' "$LWRAP" | grep -q "vblank_mode=0" &&
       ! printf '%s\n' "$LWRAP" | grep -q "LD_PRELOAD=$LIB"; then
        ok "wrapper mode: Steam launch-option env without shim"
    else
        bad "wrapper mode dry-run output wrong"
    fi
    LWRAPENV=$(NEKO_RENDER_PREFIX="$BUILD" LD_PRELOAD=/tmp/neko-preserve.so \
        "$NEKO" PROTON_USE_WINED3D=1 sh -c 'printf "%s|%s|%s|%s" "$PROTON_USE_WINED3D" "$vblank_mode" "$LD_PRELOAD" "${WINEPREFIX:-unset}"' 2>/dev/null)
    if [ "$LWRAPENV" = "1|0|/tmp/neko-preserve.so|unset" ]; then
        ok "wrapper mode: keeps caller LD_PRELOAD and WINEPREFIX"
    else
        bad "wrapper mode env wrong (got: ${LWRAPENV:-none})"
    fi
    if NEKO_RENDER_PREFIX="$BUILD" "$NEKO" --backend wine-opengl true >/dev/null 2>&1; then
        bad "wrapper mode accepted wine-opengl backend"
    else
        ok "wrapper mode rejects wine-opengl backend"
    fi
else
    skip "launcher not built or glxinfo missing"
fi

# --- 5. shader cache ---------------------------------------------------------
note "shader cache isolation"
CACHE_TMP=$(mktemp -d "${TMPDIR:-/tmp}/nekorender-test.XXXXXX")
if [ -x "$NEKO" ]; then
    XDG_CACHE_HOME="$CACHE_TMP" NEKO_RENDER_PREFIX="$BUILD" "$NEKO" run --backend gl45 --quiet -- glxinfo -B >/dev/null 2>&1
    if [ -d "$CACHE_TMP/nekorender/shaders/mesa" ]; then
        ok "shader cache dir created under XDG_CACHE_HOME"
    else
        bad "shader cache dir was not created"
    fi
    XDG_CACHE_HOME="$CACHE_TMP" NEKO_RENDER_PREFIX="$BUILD" "$NEKO" shader-cache clean >/dev/null 2>&1
    if [ -d "$CACHE_TMP/nekorender/shaders/mesa" ]; then
        ok "shader-cache clean recreates empty dirs"
    else
        bad "shader-cache clean broke cache dirs"
    fi
else
    skip "launcher not built"
fi
rm -rf "$CACHE_TMP"

# --- 5b. NekoFPS bench smoke -------------------------------------------------
note "neko bench smoke"
if [ -x "$NEKO" ] && [ -x "$BUILD/tools/bench_gl" ]; then
    BOUT=$(NEKO_RENDER_PREFIX="$BUILD" "$NEKO" bench --profiles faithful,performance \
               --resolutions 640x360 --runs 1 --frames 30 --shaders 2 --contexts 1 2>&1)
    BRC=$?
    if [ "$BRC" -eq 0 ] && printf '%s\n' "$BOUT" | grep -q "faithful" && \
       printf '%s\n' "$BOUT" | grep -q "performance" && \
       printf '%s\n' "$BOUT" | grep -q "correct=true"; then
        ok "neko bench measures faithful + performance with correct pixels"
    else
        printf '%s\n' "$BOUT" | sed 's/^/  /'
        bad "neko bench smoke failed (exit $BRC)"
    fi
    if NEKO_RENDER_PREFIX="$BUILD" "$NEKO" bench --profiles nope --resolutions 640x360 >/dev/null 2>&1; then
        bad "neko bench accepted unknown profile"
    else
        ok "neko bench rejects unknown profile"
    fi
else
    skip "bench_gl or launcher missing"
fi

# --- 6. optional glxgears smoke ---------------------------------------------
note "glxgears smoke"
if [ "${SKIP_GEARS:-0}" = "1" ]; then
    skip "glxgears smoke disabled by SKIP_GEARS=1"
elif have glxgears && have timeout; then
    timeout 4 glxgears -geometry 200x200 -info >/dev/null 2>&1
    GRC=$?
    if [ "$GRC" -eq 0 ] || [ "$GRC" -eq 124 ]; then
        ok "glxgears runs natively (timeout exit $GRC)"
    else
        bad "glxgears failed natively (exit $GRC)"
    fi
    timeout 4 env LD_PRELOAD="$LIB" glxgears -geometry 200x200 -info >/dev/null 2>&1
    GRC2=$?
    if [ "$GRC2" -eq 0 ] || [ "$GRC2" -eq 124 ]; then
        ok "glxgears runs under shim (timeout exit $GRC2)"
    else
        bad "glxgears failed under shim (exit $GRC2)"
    fi
else
    skip "glxgears/timeout not installed"
fi

# --- 7. NekoSDK integration (optional) --------------------------------------
note "NekoSDK --linux3d integration"
if [ "${SKIP_NEKOSDK:-0}" = "1" ]; then
    skip "NekoSDK integration disabled by SKIP_NEKOSDK=1"
else
    NK_OUT=$(chmod +x "$ROOT/tests/nekosdk-integration.sh" 2>/dev/null; sh "$ROOT/tests/nekosdk-integration.sh" 2>&1)
    NK_RC=$?
    if printf '%s\n' "$NK_OUT" | grep -q '^skip - '; then
        skip "NekoSDK binary not found (set NEKOSDK_BIN to enable)"
    else
        printf '%s\n' "$NK_OUT" | sed 's/^/  /'
        if [ "$NK_RC" -eq 0 ]; then
            ok "NekoSDK scene3d app runs through neko (opengl + gl45)"
        else
            bad "NekoSDK integration failed (exit $NK_RC)"
        fi
    fi
fi

# --- summary -----------------------------------------------------------------
printf '\n========================================\n'
printf 'NekoRender tests: %d passed, %d failed, %d skipped\n' "$PASS" "$FAIL" "$SKIP"
if [ "$FAIL" -ne 0 ]; then
    printf 'RESULT: FAILED\n'
    exit 1
fi
printf 'RESULT: PASSED\n'
exit 0
