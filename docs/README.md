# NekoRender

Translation layer OpenGL 4.5 (subset) → OpenGL 3.3 Core / GLSL 3.30, plus the
`neko` launcher, for Debian 13 (trixie) on the measured target machine:

| | |
| --- | --- |
| CPU | Intel Core i5-2520M (Sandy Bridge: AVX, no AVX2/FMA) |
| GPU | Intel HD Graphics 3000 (Gen6 / SNB GT2), i915, Mesa 25.0.7 crocus |
| Real GL ceiling | 3.3 Core, GLSL 3.30, GLES 3.0 (compat 3.3) |
| Vulkan | no hardware Vulkan; only lavapipe (software) |
| OS | Debian 13 trixie, X11 + i3wm |

NekoRender is **not** a full OpenGL 4.5 implementation. It translates the
subset listed in [COMPAT.md](COMPAT.md) and rejects the rest with a clear
error. See "Honest limits" below.

## Components

- `libneko_gl45.so` — `LD_PRELOAD` shim (C, no link-time dependency):
  - downgrades GLX context creation (4.5 requested → 3.3 core → 3.3 compat →
    3.2 core → legacy) and remembers when a downgrade happened;
  - spoofs `GL_VERSION` / `GL_SHADING_LANGUAGE_VERSION` /
    `GL_MAJOR_VERSION` / `GL_MINOR_VERSION` / extension list consistently when
    a >3.3 context was requested;
  - rewrites shader sources: `#version 450` → `#version 330 core`, strips
    `layout(binding=N)` from samplers/UBO blocks, remaps bindings after link
    with `glUniform1i` / `glUniformBlockBinding`;
  - strips GLSL 4.x-only qualifiers (`precise`, `depth_*`, `gl_FragDepth`
    redeclaration) when rewriting >330 shaders; read-only SSBO blocks are
    lowered to uniform blocks (`std430` stripped, binding remapped);
  - injects `#error NekoRender: ...` for compute, tessellation, writable
    SSBO/std430 storage blocks, image types, `double`/`dvec`/`dmat`, and
    `subroutine` instead of silently breaking; compute/image/SSBO API calls
    are inert stubs that log the same rejection;
  - scoped `dlsym` bridge for `libepoxy` and Wine `winex11`/`opengl32`
    callers, so their GL/GLX lookups go through the shim;
  - translates DSA and GL 4.2–4.5 subset (buffers, textures, VAOs,
    framebuffers, samplers, `glClearTexImage`/`glClearTexSubImage`,
    `glGetTextureImage`, `glGetTextureSubImage`, `glCopyImageSubData`,
    `glClearBufferData`/`glClearBufferSubData`, `glBindTextures`/
    `glBindBuffersBase`/`glBindBuffersRange`, mapped-range flush, buffer
    storage, `glTextureView`/`glTextureBarrier`) **native-first**: calls the
    driver's real GL 4.5 proc when present (Mesa 25.0.7 crocus exposes them),
    with classic GL 3.3 lowering only as a fallback; still tracks each DSA
    texture's target for the fallback path.
- `neko` — static Go launcher (CGO disabled): profiles, backends, isolated
  shader cache, Wine prefixes, `doctor`, `rollback`, and `neko bench`
  (NekoFPS: profiles × resolutions, medians, Markdown/JSON reports).
- `data/profiles/{faithful,balanced,performance,extreme,workstation}.ini` —
  profile defaults.
- `tools/bench/` — NekoFPS C benchmark harness (`bench_gl`, with 1% low,
  percentiles, CPU submit, pixel correctness) and legacy `bench.sh` driver;
  see [BENCH.md](BENCH.md) and measured [BENCHMARKS.md](BENCHMARKS.md).
- `tools/nekofps/nekofps.nk` — NekoSDK `.nk` scene3d workload (built with
  `nekosdk --linux3d`, verified byte-identical native vs gl45 screenshots).
- `gl45est/` — standalone OpenGL 4.5 sample/conformance program (67 checks,
  hardware-only): DSA pipeline + GLSL 450 binding remap render check, texture
  view/subimage/copy/clear, buffers, VAOs, renderbuffers, integer targets,
  spoofed atomic-counter limits, and explicit rejection of compute/tess/
  writable SSBO/image/double/subroutine. Build
  with `gl45est/build.sh`, run through the shim with `gl45est/run.sh`; see
  `gl45est/README.md` in the source tree.
- `packaging/` — Debian 13 `.deb` builder (`/opt/nekosdk`, no system Mesa or
  loader changes).

Nothing is installed into `/usr/lib`, `/etc/ld.so.conf.d`, or Mesa config.
Rollback is per-app: drop the env (`neko rollback`) or run a different backend.

## Build

Primary path (gcc + Go only, no meson needed):

```sh
./build.sh build         # -> build/lib/libneko_gl45.so, build/tests/test_gl45, build/tests/gl45est, build/bin/neko
./build.sh test          # build + tests/run-tests.sh (48 outer checks)
gl45est/run.sh           # run the 67-check GL 4.5 sample through the shim (hardware)
tests/wine-smoke.sh /path/to/app.exe   # opt-in Wine boot/window smoke (exit 77 if unavailable)
./build.sh install       # into $PREFIX (default /opt/nekosdk)
./build.sh clean
./build.sh dist          # reproducible .deb into dist/
```

Options (anywhere on the command line): `--lto`, `--pgo-gen`, `--pgo-use`.
Native flags are fixed to `-march=sandybridge -mtune=sandybridge -O3`; no
`-ffast-math`. LTO/PGO are opt-in and off by default because measurements did
not show a clear win (see [BENCH.md](BENCH.md)).

Meson is kept in sync and validated (`meson.build`, `meson_options.txt`) with
meson 1.13.1 + ninja 1.13.2:

```sh
meson setup builddir -Dlto=false
ninja -C builddir
meson test -C builddir --print-errorlogs
DESTDIR=/tmp/stage meson install -C builddir
```

It builds the same sources/library (`gl` dependency linked for the shim) and
installs the shim, profiles and public header with the usual `libdir` layout.
The `.deb` builder still uses `build.sh`.

Without root, install into a writable prefix and point the launcher at it:

```sh
PREFIX=~/.local/share/nekosdk ./build.sh install
# or simply use the build tree:
NEKO_RENDER_PREFIX=build build/bin/neko doctor
```

## Install / upgrade / remove / rollback

### Quick install script

`install.sh` builds and installs the same layout as the `.deb` without
modifying Mesa or loader configuration:

```sh
./install.sh                 # user-local: ~/.local/share/nekosdk (+ ~/.local/bin/neko)
sudo ./install.sh --system   # system: /opt/nekosdk (+ /usr/local/bin/neko)
./install.sh --prefix DIR    # custom prefix
./install.sh --uninstall     # remove installed files (prompts; -y to skip)
```

Options: `--user`/`--system`, `--prefix DIR`, `--no-build`, `--no-link`,
`--uninstall`, `-y`/`--yes`, `--help`. For `--system` as a normal user, the
script builds as the invoking user first and then runs only the install step
via `sudo`, so build artifacts are not left root-owned. The default user-local
prefix `~/.local/share/nekosdk` is in `neko`'s prefix search order, so the
installed launcher finds its shim without setting `NEKO_RENDER_PREFIX`.
Uninstall removes only NekoRender's known files and the `neko` symlink if it
points to that prefix.

### From the .deb

The package puts everything under `/opt/nekosdk`:

```
/opt/nekosdk/bin/neko
/opt/nekosdk/lib/libneko_gl45.so{,.0,.0.1.0}
/opt/nekosdk/lib/neko/bench_gl
/opt/nekosdk/share/neko/profiles/{faithful,balanced,performance,extreme,workstation}.ini
/opt/nekosdk/share/doc/nekorender/{README,COMPAT,NECOSDK,BENCH,BENCHMARKS,PROGRESS,TASKS,LIMITATIONS,WINED3D}.md, howitwork.md, LICENSE, copyright
/opt/nekosdk/include/neko_gl45/neko_gl45.h
```

`postinst` optionally adds a `/usr/local/bin/neko` symlink; `prerm` removes
only that symlink. No Mesa, loader, kernel or sysctl file is touched.

```sh
# install
sudo apt install ./dist/nekorender_0.1.0_amd64.deb
# or: sudo dpkg -i ./dist/nekorender_0.1.0_amd64.deb

# upgrade
sudo apt install ./dist/nekorender_<new>_amd64.deb

# remove (keeps user shader cache / wine prefix in ~/.cache, ~/.local/state)
sudo apt remove nekorender
# purge (same: all package files live in /opt/nekosdk)
sudo apt purge nekorender

# optional: clear per-user state
neko shader-cache clean
rm -rf ~/.local/state/nekorender
```

Unpacking into a temporary root without root (tested):

```sh
dpkg-deb -x dist/nekorender_0.1.0_amd64.deb /tmp/nekorender-root
/tmp/nekorender-root/opt/nekosdk/bin/neko doctor
```

### Rollback

- Whole package: `sudo apt remove nekorender` (or `dpkg -r nekorender`) —
  everything was isolated under `/opt/nekosdk`; the system already works
  without it.
- One app only: never export the shim globally; run the app without `neko` or
  use the clean environment helper:

  ```sh
  neko rollback -- ./game            # strips libneko_gl45 from LD_PRELOAD and all NekoRender env vars
  neko run --backend opengl -- ./game  # native GL 3.3, no shim
  ```

- The shim itself can also be bypassed for one process with
  `NEKO_GL45_DISABLE=1` (already preloaded but passive).

## Usage

```sh
neko run --profile extreme --backend d3d12 game.exe
neko run -- blender --factory-startup          # auto -> llvmpipe (software GL 4.5)
neko run --profile performance --backend opengl -- ./app
neko run --profile performance --backend gl45 -- ./app
neko run --backend gl45 -- glxinfo -B        # shows "4.5 (Core Profile) NekoRender (GL 3.3 translated)"
neko run --backend opengl -- glxinfo -B      # real 3.3 Core
neko run --backend llvmpipe -- glxinfo -B    # real 4.5 Core on Mesa llvmpipe (CPU)
neko run --profile performance --backend wine-opengl -- game.exe   # Wine + wined3d/OpenGL 3.3

neko PROTON_USE_WINED3D=1 %command%        # Steam launch option: wrapper mode (env only)
neko --backend gl45 PROTON_USE_WINED3D=1 %command%   # + GL 4.5 shim in front of wined3d
neko wrap PROTON_USE_WINED3D=1 -- ./cmd    # same as above, explicit
neko --backend gl45 ./app                  # wrapper mode with the GL 4.5 shim preloaded

neko bench [--profiles LIST] [--resolutions LIST] [--runs N] [--frames N] \
          [--shaders N] [--contexts N] [--out FILE.md] [--json FILE.json]
                         # NekoFPS benchmark across profiles/resolutions
neko doctor              # OS, CPU flags, GPU, tools, lavapipe ICD, native GL info, shim lookup
neko profiles            # list profiles (built-ins + INI files found)
neko shader-cache clean  # wipe ~/.cache/nekorender/shaders and recreate
neko rollback [-- CMD]   # clean env, optionally exec CMD
neko version
```

### Backends

| backend | what it does |
| --- | --- |
| `auto` (default) | command named `blender*` → `llvmpipe`; otherwise the selected profile's `backend` (`performance` → `gl45`, `faithful` → `opengl`) |
| `opengl` (alias `native`) | native GL 3.3 Core, no shim, profile env only |
| `gl45` | `LD_PRELOAD=libneko_gl45.so` (+ `NEKO_GL45_VERBOSE` with `--verbose`, force spoof on `extreme`) |
| `llvmpipe` | `LIBGL_ALWAYS_SOFTWARE=1`: genuine Mesa software GL 4.5 Core (real SSBO/compute, CPU rendering) — required for Blender 4.x GUI on HD 3000, **not for FPS** |
| `wine-opengl` | Wine (wined3d/OpenGL) with isolated `WINEPREFIX` |
| `d3d12` | Wine + vkd3d + lavapipe (`VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json`) — **software only, not for FPS** |

The `wine-opengl` and `d3d12` backends strip `LD_PRELOAD` (including the gl45
shim) before launching Wine, so `wine-opengl` exercises Wine/wined3d without
the GL 4.5→3.3 translation layer. Verified smoke scope (PopCap DDraw/D3D8
menus, a MonoGame DesktopGL title) and the Japanese-locale note are in
[WINED3D.md](WINED3D.md); `tests/wine-smoke.sh` is the opt-in boot/window
check. Wrapper mode with `--backend gl45` preloads the shim into the Proton
chain; the scoped `dlsym` bridge makes wined3d's GL lookups go through it.

### Steam / Proton wrapper mode

For games started from the Steam client, put `neko` in front of Steam's
`%command%` in the game's Launch Options:

```
neko PROTON_USE_WINED3D=1 %command%
```

or, to put the GL 4.5 shim in front of wined3d:

```
neko --backend gl45 PROTON_USE_WINED3D=1 %command%
```

Use the absolute path (e.g. `/opt/nekosdk/bin/neko`) if `neko` is not in
`PATH`. `%command%` is required: Steam expands it to the full Steam Linux
Runtime → Proton → game command line. Without it Steam passes the text as a
game argument rather than an environment variable. Wrapper mode only applies
the profile environment (default `performance`: `vblank_mode=0`,
`mesa_glthread=true`, shader cache) plus leading `VAR=VALUE` assignments,
then execs the command unchanged: no wineprefix, no `WINEPREFIX`, no `wine`
prefix, no `WINEDEBUG`. The caller's `LD_PRELOAD` entries are kept except the
NekoRender shim. Default wrapper backend is `opengl` (no shim); add
`--backend gl45` before `%command%` to preload it. `wine-opengl`/`d3d12` are
rejected in wrapper mode. After editing a launch option in
`localconfig.vdf`, restart Steam; editing the file while Steam runs is
overwritten by Steam's in-memory config. See [WINED3D.md](WINED3D.md) for the
BloodStrike results: with the default `opengl` backend the game refuses plain
GL 3.3 with an "update your graphics driver" dialog; with `--backend gl45`
and Proton Experimental (Wine 11.0), wined3d reaches shader model 5/feature
level 11_1 and renders the title screen, Notice popup, XTest clicks and
loading spinner on HD 3000 hardware; pressing Play in the Steam client
(`steam -applaunch 3199170`) also reaches the rendered splash/loading screen.
Steam's `gameoverlayrenderer.so` coexists with the shim in `LD_PRELOAD`: the
shim resolves `RTLD_NEXT` relative to the original caller and triggers the
overlay's lazy `dlsym` init once so Steam's runtime scripts do not hang.
Login/lobby and in-match are not verified.

### Profiles

Built-in defaults live in the binary and are merged with
`share/neko/profiles/<name>.ini` from the prefix.

| profile | backend | intent |
| --- | --- | --- |
| `faithful` | `opengl` | native GL 3.3 Core baseline: vsync on, no shim, no glthread, 64 MB cache |
| `balanced` | `gl45` | GL 4.5 translation with vsync on, single-threaded GL, 128 MB cache |
| `performance` (default) | `gl45` | `vblank_mode=0`, `mesa_glthread=true`, 128 MB cache |
| `extreme` | `gl45` | same plus `gl45_force_spoof=true`, 256 MB cache, `lp_threads=4`, `wine_renderer=vulkan` |
| `workstation` | `gl45` | `vblank_mode=1`, `mesa_glthread=false`, 256 MB cache (stable editors) |

For `neko bench` and `neko run`, the profile's `backend` key selects native
vs shim. `neko run` defaults to `auto`: Blender executables use `llvmpipe`
because Blender 4.x needs real GL 4.3 SSBO/compute (HD 3000 crocus is GL 3.3);
other commands use the profile backend (`performance` → `gl45`, `faithful` →
`opengl`). Passing `--backend` explicitly always overrides `auto`.

Custom profile: create `~/.local/share/nekosdk/share/neko/profiles/mine.ini`
with the same keys (`name = mine`), or set `NEKO_RENDER_PROFILES=/path/to/dir`.
`NEKO_RENDER_PREFIX` overrides the prefix search order
(`/opt/nekosdk` → `~/.local/share/nekosdk` → exe-relative prefix).

### Environment variables (shim)

| variable | effect |
| --- | --- |
| `NEKO_GL45_VERBOSE=1` | log context fallback, spoof, shader rewrites, DSA calls, rejects to stderr |
| `NEKO_GL45_DISABLE=1` | shim loaded but completely passive |
| `NEKO_GL45_FORCE_SPOOF=1` | spoof 4.5 even when the app only asked for ≤3.3 |
| `NEKO_GL45_PREFIX` | accepted by the public API header |

## Honest limits

- HD 3000 hardware is GL 3.3 Core / GLSL 3.30. The "4.5" string is a
  translated subset, not real 4.5.
- Rejected with an explicit error: compute shaders, tessellation control/eval,
  writable SSBO / `std430` storage blocks, image load-store types, and anything
  not listed in [COMPAT.md](COMPAT.md). Read-only SSBO blocks are lowered to
  uniform blocks. Under spoof the shim reports 8 for the three atomic-counter
  limits so wined3d selects shader model 5, but real atomic-counter operations
  are not supported or emulated on crocus. No silent lies.
- DSA/4.2–4.5 entry points dispatch native-first to Mesa's real GL 4.5
  procs when present; classic GL 3.3 lowering (saved/restored bindings, CPU
  read-back/upload, synchronous buffer mapping) is only a fallback when the
  proc is null. Cube-map `glGetTextureImage` returns face 0 (Mesa rejects
  cube targets natively); `glTextureView` works natively for compatible
  views with a targetless (`glGenTextures`) view name; sparse/bindless
  textures and image load/store are not supported.
- Shim state tables are process-global: assumed single-context and not
  thread-safe.
- Blender 4.3.2 GUI boots and renders with `--backend llvmpipe` (or plain
  `neko run -- blender` via `auto`): Mesa llvmpipe provides real GL 4.5 Core
  with SSBO/compute on the CPU. It is software rendering (slow), not hardware
  acceleration. Through the `gl45` shim, Blender 4.3.2 passes the OpenGL 4.3
  version check via the libepoxy bridge but still stops at its platform check
  requiring `GL_MAX_*_SHADER_STORAGE_BLOCKS >= 12`, because HD 3000 GL 3.3
  reports 0; the query is not faked. Background mode works under both. See
  [LIMITATIONS.md](LIMITATIONS.md).
- `d3d12` runs through software Vulkan (lavapipe): compatibility, not speed.
  WineD3D notes are in [WINED3D.md](WINED3D.md).
- `glXCreateContextAttribsARB` results are only as good as Mesa crocus on this
  machine; the fallback chain is logged under `NEKO_GL45_VERBOSE=1`.

See also: [COMPAT.md](COMPAT.md), [NECOSDK.md](NECOSDK.md), [BENCH.md](BENCH.md),
[BENCHMARKS.md](BENCHMARKS.md), [PROGRESS.md](PROGRESS.md), [TASKS.md](TASKS.md),
[LIMITATIONS.md](LIMITATIONS.md), [WINED3D.md](WINED3D.md).
