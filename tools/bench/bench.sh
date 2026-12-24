#!/bin/sh
# NekoRender benchmark driver.
#
# Compares, on the same machine / display:
#   native  - GL 3.3 Core, GLSL 330 (no shim)
#   gl45    - GL 4.5 requested, GLSL 450 translated by libneko_gl45.so (-O3)
#   lto     - gl45 with shim built using -flto          (optional)
#   pgo     - gl45 with shim built using -fprofile-generate/-use (optional)
#
# usage: tools/bench/bench.sh [options]
#   --runs N         repetitions per mode (default 3)
#   --frames N       frames per repetition (default 300)
#   --modes LIST     comma list from native,gl45,lto,pgo (default native,gl45)
#   --out FILE       append a markdown table of medians to FILE
#   --no-build       do not rebuild bench_gl
#
# Each mode prints raw lines and a final "SUMMARY mode=... " line with medians
# across runs (context_ms, shader_ms, frame_ms, fps, rss_kb).
set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BUILD=${NEKO_BENCH_BUILD:-"$ROOT/build"}
BENCHBIN="$BUILD/tools/bench_gl"
LIB="$BUILD/lib/libneko_gl45.so"
DISPLAY=${DISPLAY:-:0}
export DISPLAY

RUNS=3
FRAMES=300
MODES="native,gl45"
OUT=""
DO_BUILD=1

while [ $# -gt 0 ]; do
    case "$1" in
        --runs) RUNS=$2; shift 2 ;;
        --frames) FRAMES=$2; shift 2 ;;
        --modes) MODES=$2; shift 2 ;;
        --out) OUT=$2; shift 2 ;;
        --no-build) DO_BUILD=0; shift ;;
        -h|--help) sed -n '2,18p' "$0"; exit 0 ;;
        *) printf 'error: unknown option %s\n' "$1" >&2; exit 2 ;;
    esac
done

have() { command -v "$1" >/dev/null 2>&1; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
say() { printf '%s\n' "$*"; }

have gcc || die "gcc not found"
mkdir -p "$BUILD/tools"

build_bench() {
    gcc -std=gnu17 -Wall -Wextra -O2 -o "$BENCHBIN" "$ROOT/tools/bench/bench_gl.c" -lGL -lX11 || exit 1
}

median_of() {
    # median of args (numbers), sorted numerically
    printf '%s\n' "$@" | sort -g | awk '{a[NR]=$1} END { if (NR==0) print 0; else if (NR%2) print a[(NR+1)/2]; else printf "%.4f\n", (a[NR/2]+a[NR/2+1])/2 }'
}

# run_one <mode> <label> -> prints raw bench output, echoes nothing
# metrics collected into temp files per mode
TMP=$(mktemp -d "${TMPDIR:-/tmp}/nekorender-bench.XXXXXX")
cleanup() {
    rm -rf "$TMP"
    # always restore the default -O3 build if we touched the shim
    if [ "${TOUCHED_SHIM:-0}" = "1" ]; then
        (cd "$ROOT" && ./build.sh build >/dev/null 2>&1) || true
    fi
}
trap cleanup EXIT INT TERM

if [ "$DO_BUILD" = "1" ]; then
    (cd "$ROOT" && ./build.sh build >/dev/null) || die "build.sh build failed"
    build_bench
elif [ ! -x "$BENCHBIN" ]; then
    build_bench
fi
[ -f "$LIB" ] || die "missing $LIB"

run_bench_native() {
    "$BENCHBIN" --label native --major 3 --minor 3 --glsl 330 --frames "$FRAMES"
}

run_bench_shim() {
    local label=$1
    LD_PRELOAD="$LIB" NEKO_GL45_DISABLE= "$BENCHBIN" --label "$label" --major 4 --minor 5 --glsl 450 --frames "$FRAMES"
}

collect_mode() {
    local mode=$1
    local cfile="$TMP/$mode.context" sfile="$TMP/$mode.shader"
    local ffile="$TMP/$mode.frame" pfile="$TMP/$mode.fps" rfile="$TMP/$mode.rss"
    local raw="$TMP/$mode.log"
    : > "$raw"; : > "$cfile"; : > "$sfile"; : > "$ffile"; : > "$pfile"; : > "$rfile"

    case "$mode" in
        lto)
            TOUCHED_SHIM=1
            (cd "$ROOT" && ./build.sh --lto build >/dev/null) || die "lto build failed"
            ;;
        pgo)
            TOUCHED_SHIM=1
            (cd "$ROOT" && rm -rf "$BUILD/pgo" && ./build.sh --pgo-gen build >/dev/null) || die "pgo-gen build failed"
            # collect profile with a short warm run
            LD_PRELOAD="$LIB" "$BENCHBIN" --label pgo-train --major 4 --minor 5 --glsl 450 --frames 60 --shaders 10 >/dev/null 2>&1 || die "pgo training run failed"
            (cd "$ROOT" && ./build.sh --pgo-use build >/dev/null) || die "pgo-use build failed"
            ;;
    esac
    case "$mode" in
        lto|pgo) build_bench ;;
    esac

    local i=1
    while [ "$i" -le "$RUNS" ]; do
        local out
        if [ "$mode" = "native" ]; then
            out=$(run_bench_native 2>&1) || { printf '%s\n' "$out" >&2; die "native bench failed"; }
        else
            out=$(run_bench_shim "$mode" 2>&1) || { printf '%s\n' "$out" >&2; die "$mode bench failed"; }
        fi
        printf '%s\n' "$out" >> "$raw"
        printf '%s\n' "$out" | sed -n 's/.*context_ms=\([0-9.]*\).*/\1/p' | head -1 >> "$cfile"
        printf '%s\n' "$out" | sed -n 's/.*shader_ms=\([0-9.]*\).*/\1/p' | head -1 >> "$sfile"
        printf '%s\n' "$out" | sed -n 's/.*frame_ms_mean=\([0-9.]*\).*/\1/p' | head -1 >> "$ffile"
        printf '%s\n' "$out" | sed -n 's/.*fps=\([0-9.]*\).*/\1/p' | head -1 >> "$pfile"
        printf '%s\n' "$out" | sed -n 's/.*rss_kb=\([0-9-]*\).*/\1/p' | head -1 >> "$rfile"
        i=$((i + 1))
    done

    # shellcheck disable=SC2046
    local c s f p r
    c=$(median_of $(cat "$cfile"))
    s=$(median_of $(cat "$sfile"))
    f=$(median_of $(cat "$ffile"))
    p=$(median_of $(cat "$pfile"))
    r=$(median_of $(cat "$rfile"))
    say "  $mode: context_ms=$c shader_ms=$s frame_ms=$f fps=$p rss_kb=$r (median of $RUNS runs)"
    printf '%s\t%s\t%s\t%s\t%s\t%s\n' "$mode" "$c" "$s" "$f" "$p" "$r" >> "$TMP/summary.tsv"
}

say "NekoRender benchmark: runs=$RUNS frames=$FRAMES display=$DISPLAY"
say "  shim: $LIB"
: > "$TMP/summary.tsv"

OLD_IFS=$IFS
IFS=,
for mode in $MODES; do
    IFS=$OLD_IFS
    case "$mode" in
        native|gl45|lto|pgo) collect_mode "$mode" ;;
        "") ;;
        *) die "unknown mode in --modes: $mode" ;;
    esac
    IFS=,
done
IFS=$OLD_IFS

say ""
say "SUMMARY"
if [ -n "$OUT" ]; then
    {
        printf '\n### Benchmark run %s (runs=%s, frames=%s)\n\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)" "$RUNS" "$FRAMES"
        printf '| mode | context_ms | shader_ms | frame_ms | fps | rss_kb |\n'
        printf '| --- | ---: | ---: | ---: | ---: | ---: |\n'
        while IFS='	' read -r m c s f p r; do
            printf '| %s | %s | %s | %s | %s | %s |\n' "$m" "$c" "$s" "$f" "$p" "$r"
        done < "$TMP/summary.tsv"
    } >> "$OUT"
    say "wrote markdown table to $OUT"
fi
cat "$TMP/summary.tsv" | while IFS='	' read -r m c s f p r; do
    printf '  %-7s context_ms=%-8s shader_ms=%-8s frame_ms=%-8s fps=%-7s rss_kb=%s\n' "$m" "$c" "$s" "$f" "$p" "$r"
done
exit 0
