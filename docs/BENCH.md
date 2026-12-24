# NekoRender benchmarks

Measured on the target machine:

- Debian 13 trixie, kernel 6.12.121+deb13-amd64
- Intel Core i5-2520M @ 2.50 GHz (Sandy Bridge, 2C/4T), 8 GB RAM
- Intel HD Graphics 3000 (SNB GT2), Mesa 25.0.7-2+deb13u1 (crocus), X11 :0
- gcc 14.2.0, Go 1.24.4

## NekoFPS (`neko bench`)

`neko bench` drives `tools/bench/bench_gl` through the launcher so each
profile's backend (`faithful` = native 3.3, others = gl45) and env
(vsync/glthread/cache) are applied exactly as in `neko run`. Defaults: all 5
profiles × `640x360,854x480,1280x720,1366x768,1920x1080`, 2 runs, 180 frames,
10 shaders, 5 contexts.

```sh
DISPLAY=:0 build/bin/neko bench                       # console summary
DISPLAY=:0 build/bin/neko bench --profiles faithful,performance \
    --resolutions 640x360,1280x720 --runs 2 --frames 240 \
    --out bench.md --json bench.json
```

Harness metrics per run: context create/destroy ms, shader compile+link ms,
CPU submit ms, frame ms mean/median/p95/p99/min/max, FPS (`1000/mean`),
1% low (`1000/p99`), RSS, and `correct` from a centre-pixel `glReadPixels`
check against the expected shader tint. `neko bench` reports medians across
runs, a Markdown table, and optional JSON. Latest measured table:
[BENCHMARKS.md](BENCHMARKS.md). All 25 cells passed `correct=yes`; 640×360
native median ~2970 fps, 1920×1080 ~635 fps. The workload is a tiny clear +
fullscreen quad: frame results are dominated by iGPU fill rate/scheduling and
variance, not by the shim (which wraps no draw calls).

## Legacy micro-benchmark (`tools/bench/bench.sh`)

Tool: `tools/bench/bench_gl.c` driven by `tools/bench/bench.sh`. It creates a
headless GLX pbuffer and measures:

- `context_ms` — average create + make-current + destroy of a GLX context
- `shader_ms` — average compile + link of a VA/FS pair (GLSL 330 for native,
  GLSL 450 with `layout(binding=0)` UBO for the shimmed modes, so the cost of
  translation is included)
- `frame_ms` — wall-clock per frame of a fullscreen textured quad with a UBO,
  `glFinish()` every frame (uncapped, no swap)
- `fps` — `1000 / frame_ms_mean`
- `rss_kb` — `VmHWM` of the process

`bench_gl` now also prints `cpu_ms`, `median`, `p99`, `fps_1pct_low`,
`correct`, and `pixel`; `bench.sh` still parses its original fields
(`context_ms`, `shader_ms`, `frame_ms_mean`, `fps`, `rss_kb`).

Reproduce:

```sh
DISPLAY=:0 tools/bench/bench.sh --runs 5 --frames 1000 --modes native,gl45
DISPLAY=:0 tools/bench/bench.sh --runs 5 --frames 1000 --modes gl45,lto,pgo
```

Each repetition prints raw values; the driver reports the **median across
repetitions**. `lto`/`pgo` rebuild the shim with `./build.sh --lto build` or
`./build.sh --pgo-gen build` → short training run → `./build.sh --pgo-use build`
and restore the default `-O3` build afterwards (trap).

## Result: native vs gl45 vs LTO vs PGO

Run: `tools/bench/bench.sh --runs 5 --frames 1000 --modes native,gl45,lto,pgo`
(median of 5 runs, 1000 frames each, 640×480 pbuffer).

| mode | context_ms | shader_ms | frame_ms | fps | rss_kb |
| --- | ---: | ---: | ---: | ---: | ---: |
| native (`-O3`, GL 3.3 / GLSL 330) | 2.58 | 0.94 | 0.38 | 2613 | 75676 |
| gl45 (`-O3`, GL 4.5→3.3 translation) | 2.77 | 1.13 | 0.30 | 3324 | 75844 |
| lto (`-flto`) | 2.67 | 1.10 | 0.64 | 1574 | 75816 |
| pgo (`-fprofile-generate/-use`) | 2.75 | 1.17 | 0.35 | 2837 | 75828 |

Earlier independent repetitions on the same machine (to show the noise):

| run | mode | context_ms | shader_ms | frame_ms | fps | rss_kb |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| runs=3, frames=300 | native | 2.41 | 0.91 | 0.85 | 1179 | 75708 |
| runs=3, frames=300 | gl45 | 2.51 | 1.12 | 0.49 | 2049 | 75968 |
| runs=5, frames=1200 | native | 2.74 | 0.95 | 0.58 | 1710 | 75648 |
| runs=5, frames=1200 | gl45 | 2.79 | 1.08 | 0.52 | 1905 | 75836 |
| runs=3, frames=600 | gl45 | 2.83 | 1.08 | 0.69 | 1448 | 75828 |
| runs=3, frames=600 | lto | 2.64 | 1.12 | 0.46 | 2191 | 75880 |
| runs=3, frames=600 | pgo | 2.58 | 1.15 | 0.73 | 1372 | 75832 |

## Conclusions (honest)

- **Translation overhead is small and measurable where it should be:**
  ~0.1–0.2 ms extra per shader pair compile (GLSL 450 → 330 rewrite +
  `layout(binding)` scan). Context creation is +0.0–0.2 ms (one extra
  attribute probe + spoof bookkeeping).
- **Frame-time differences are noise.** The pbuffer scene is a tiny quad and
  `glFinish()` is dominated by iGPU/CPU scheduling and frequency scaling on
  this shared machine; fps numbers bounce between ~1200 and ~3300 for every
  mode. The shim does not wrap draw calls, so no per-frame translation cost is
  expected — and none is visible beyond noise.
- **LTO/PGO show no clear win** (frame-time deltas are inside the run-to-run
  noise; shader compile is even slightly slower). Per the plan they stay
  **opt-in** (`--lto`, `--pgo-gen`/`--pgo-use`); the default build is
  `-O3 -march=sandybridge -mtune=sandybridge` with no `-ffast-math`.
- Peak RSS is ~75 MB for the whole process in all modes (~0.2 MB difference
  from loading the shim); the shim keeps no per-draw state.

## Not benchmarked here

- Real games / Wine: not part of the automated fixture; use
  `neko run --profile performance --backend wine-opengl -- game.exe` and watch
  `MANGOHUD`/frame timing externally. `--backend d3d12` (lavapipe) is
  software-only and not meaningful for fps comparisons.
- `glxgears` is used only as a smoke test in `tests/run-tests.sh`.
