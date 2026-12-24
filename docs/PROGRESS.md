# NekoRender progress

Last updated: 2026-12-24.

## Phase I — baseline (done)

- `LD_PRELOAD` shim (`libneko_gl45.so`) interposing GLX/GL; context downgrade
  chain 4.5 → 3.3 core → 3.3 compat → 3.2 core → legacy; spoof only for >3.3
  requests (or `NEKO_GL45_FORCE_SPOOF=1`); 3.3 requests stay native.
- GLSL 450 subset translation: `#version` rewrite, `layout(binding=N)` strip +
  rebinding for samplers/UBO blocks, explicit `#error NekoRender` for
  compute/tessellation/writable SSBO/images/double/subroutine (read-only SSBO
  blocks are lowered to uniform blocks).
- DSA emulation for buffers, textures, VAOs, framebuffers, samplers;
  `glClearTexImage`/`glClearTexSubImage`; per-texture target tracking.
- Pure-Go, CGO-free `neko` launcher: `run`, `doctor`, `profiles`,
  `shader-cache clean`, `rollback`, `version`; isolated shader cache; Wine
  backends; `.deb` builder under `/opt/nekosdk` with reproducible packaging.
- Meson build validated; test suite (27 outer checks at the time) passing,
  including NekoSDK `--linux3d` byte-identical screenshot test.

## Phase II — "ALL IN FPS. ALL IN GAMING." (current)

### Shim / API (done)

- **Native-first dispatch** in `src/shim/dsa.c`: all DSA buffer/texture/VAO/
  FBO/sampler entry points and GL 4.2–4.5 helpers resolve the driver's real
  GL 4.5 proc via `nk_real_proc` and call it directly when present (Mesa
  25.0.7 crocus provides DSA, `glCopyImageSubData`, `glClearTex(Sub)Image`,
  `glGetTextureSubImage`, `glClearBufferData/SubData`, multi-bind,
  `glTextureView`, `glTextureBarrier`, persistent buffer mapping). Classic
  GL 3.3 lowering and CPU paths are fallback-only for null procs. Shadow
  metadata is still maintained for queries and fallback paths.
- Extended DSA/4.2–4.5 translation in `src/shim/dsa.c`:
  - buffer storage metadata (`glNamedBufferStorage`, `glBufferStorage`),
    immutable/storage-flag/map offset/map length queries,
    `glBindBuffersBase`/`glBindBuffersRange`,
    `glClearBufferData`/`glClearBufferSubData` (fallback only: synchronous
    map/unmap/flush lowering and CPU pattern fill);
  - `glGetTextureSubImage` (fallback CPU crop for 1D/2D/3D/array), 2D/3D→2D
    `glCopyImageSubData` (fallback CPU path for RE/RGBA8/SRGB8_ALPHA8/RGBA32F/RGBA16F);
    `glBindTextures`; `glBindImageTextures` explicit rejection;
  - `glDeleteTextures` added to the `glXGetProcAddress` dispatch table;
  - `neko_gl45_supports` reports new features: `texture-subimage`,
    `texture-copy`, `buffer-storage`, `multi-bind`.
- Tests: `tests/test_gl45.c` extended for native paths too
  (`glClearTexSubImage` sub-rect, `glTextureView`, native buffer mapping
  flags/offset/length, `glClearTexImage` + `glGetTextureImage` with full
  buffer size). Current full suite: **48 passed, 0 failed, 0 skipped**
  (including NekoSDK integration).
- **`gl45est` complete OpenGL 4.5 sample/conformance program** in
  `gl45est/main.c` (67 internal checks, built to `build/tests/gl45est`):
  requests a 4.5 Core context, renders a textured quad through a pure DSA
  pipeline (immutable buffers, DSA VAO/EBO/textures/sampler/UBO/FBO, GLSL
  450 `layout(binding)` remap), verifies pixels, and exercises
  `glGetTextureSubImage`, `glTextureView` (targetless name), blits, clears,
  copy-image, 1D/3D/array/multisample/integer textures, named renderbuffers,
  buffer mapping/copy/clear, multi-buffer VAOs and `glVertexArrayAttribIFormat`,
  plus explicit rejection of compute/writable-SSBO/image/tess/double/
  subroutine (read-only SSBO blocks are lowered to uniform blocks).
  Hardware-only (rejects llvmpipe/softpipe/swrast/lavapipe), wired into
  `./build.sh build`, `tests/run-tests.sh` (48th check) and runnable via
  `gl45est/run.sh` (uses `neko run --backend gl45`).
- Shim fix found by `gl45est`: on drivers without
  `GL_ARB_framebuffer_no_attachments` (crocus 3.3), the native
  `glNamedFramebufferParameteri`/`glGetNamedFramebufferParameteriv` procs
  exist but raise `GL_INVALID_OPERATION`. The shim now keeps shadow state for
  `GL_FRAMEBUFFER_DEFAULT_{WIDTH,HEIGHT,LAYERS,SAMPLES,FIXED_SAMPLE_LOCATIONS}`
  so these values round-trip (documented; attachment-less FBO rendering is
  still not supported on 3.3 hardware). The target-based
  `glFramebufferParameteri`/`glGetFramebufferParameteriv` entry points reuse
  the same shadow state; `gl45est` also checks the spoofed atomic-counter
  limits (`>= 8`).

### NekoFPS benchmark and profiles (done)

- `tools/bench/bench_gl.c`: added CPU submit time, p50/p95/p99, 1% low
  (`1000/p99`), pixel correctness read-back, RSS; fixed `glGetError` return
  type bug.
- `neko bench`: runs profiles × resolutions, median aggregation, Markdown +
  JSON report export, console table; discovers `bench_gl` in build/tree or
  installed prefix. Smoke-tested in `tests/run-tests.sh`.
- Five profiles: `faithful` (native baseline), `balanced`, `performance`,
  `extreme`, `workstation`, each with a `backend` key used by `neko bench`.
- `build.sh` and `.deb` packaging build/install `lib/neko/bench_gl`.
- Real measured tables recorded in [BENCHMARKS.md](BENCHMARKS.md). All cells
  report `correct=yes`; 640×360 native median ~2970 fps, 1920×1080 ~635 fps
  under this synthetic workload; shim profiles track native within noise and
  are fill-rate bound at 1080p. No fabricated numbers.

### NekoSDK `.nk` integration (done)

- `tools/nekofps/nekofps.nk`: NekoFPS scene3d workload (`n3begin`,
  `n3camera`, `n3light`, `n3shadows`, `n3box`, `n3torus`, `n3crystal`,
  `n3sphere`, `n3cylinder`, `n3link`, `n3text`, `n3fps 0`), deterministic
  frame-driven animation.
- Built with NekoSDK `--linux3d` and run through `neko run` with `opengl` and
  `gl45`; screenshots byte-identical (114231 bytes at time of test).
- Added to `tests/nekosdk-integration.sh` (9 integration checks pass).

### Wine backend smoke (done, backend-only)

- Real `.exe` runs through `neko run --profile performance --backend
  wine-opengl` in the isolated NekoRender wineprefix (Wine 10.0, prefix
  under `$XDG_STATE_HOME/nekorender/wineprefix`):
  - PopCap DDraw/D3D8 titles (Plants vs. Zombies → main menu; Bejeweled
    Twist → new-user/title screen) render at 800×600. wined3d trace shows
    `GL_RENDERER: Mesa Intel(R) HD Graphics 3000 (SNB GT2)` / `GL_VERSION:
    3.3 (Core Profile) Mesa 25.0.7-2+deb13u1`; wined3d's GL 4.4 context
    request fails and falls back to real 3.3 Core as expected.
  - MonoGame DesktopGL `.NET` title (Plant Girls vs. Zombies HD 1.4.3) boots
    to its loading/title window using native OpenGL via SDL2 under Wine.
- Added opt-in `tests/wine-smoke.sh <exe> [wait] [title]` (exit 0/1/77;
  screenshot to `build/wine-smoke/`), verified on both PopCap titles.
- Scope is honest: `wine-opengl` strips `LD_PRELOAD`, so these runs exercise
  Wine/wined3d/OpenGL 3.3 and launcher env/prefix wiring, **not** the
  `libneko_gl45.so` GL 4.5→3.3 translation shim. Translation-layer coverage
  stays with `tests/run-tests.sh` (48 checks), `gl45est` (67 checks on
  hardware) and the NekoSDK `gl45` byte-identical screenshots. Full gameplay/FPS and D3D9/D3D11 3D titles
  were not broadly tested; details and the stale-wineserver caveat are in
  [WINED3D.md](WINED3D.md). Exception: BloodStrike was additionally launched
  through the gl45 shim + wined3d (below).
- BloodStrike (Steam appid 3199170) attempted through the same backend: the
  Messiah-engine exe starts under wined3d (GL 4.4 → real 3.3 fallback), creates
  its 1016×734 window and writes `LocalData/Splash.bmp`, but the window stays
  unmapped; the SEH trace shows `[S_API] SteamAPI_Init(): Could not determine
  Steam client install directory.` in NekoRender's isolated wineprefix. No
  frame reached; blocked on the Steam-client dependency, not bypassed.
- Added launcher wrapper mode for Steam launch options: `neko [--profile P]
  [--backend opengl|gl45|llvmpipe] [VAR=VALUE ...] CMD...` (also `neko wrap
  ...`; Steam form `neko PROTON_USE_WINED3D=1 %command%`). It applies the
  profile env plus leading assignments, preserves a caller's non-shim
  `LD_PRELOAD`, leaves `WINEPREFIX`/Wine untouched, and rejects the
  `wine-opengl`/`d3d12` backends. Tested through the Steam client on
  BloodStrike: the env reached `BloodStrike.exe` inside Proton
  (`/proc/<pid>/environ`), Proton loaded `wined3d.dll`, the engine opened a
  1334×750 window, then showed "Please update your graphics driver ...
  not supported" (no frame). For comparison, a launch option `PROTON_USE_WINED3D=1`
  without `%command%` was passed as a game argument (not env), so Proton used
  DXVK on lavapipe and rendered a 655×728 splash/login panel. Neither path
  used the GL 4.5 shim (wrapper default backend `opengl`). Not bypassed;
  details in [WINED3D.md](WINED3D.md).

### BloodStrike via GL 4.5 shim + wined3d on HD 3000 (title screen verified)

- Launched the Steam Linux Runtime → Proton Experimental (Wine 11.0) chain
  directly through `neko --backend gl45 PROTON_USE_WINED3D=1 -- ...` with the
  existing compatdata prefix, `PROTON_LOG=1` and no edits to Steam config
  while Steam was running (no credentials touched, no anti-cheat/DRM bypass).
- Shim additions required for wined3d on crocus:
  - scoped `dlsym` bridge covers `winex11`/`winex11.drv`/`wine/opengl32`
    callers, so `opengl32`/wined3d OpenGL lookups go through `libneko_gl45.so`;
  - under spoof, `glGetIntegerv` reports 8 for the fragment/combined atomic
    counter buffer limits and `GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS`
    (real crocus raises `GL_INVALID_ENUM`); wined3d now logs `Shader model 5.`
    and creates the D3D11 device;
  - GLSL >330 rewrites strip the `precise` qualifier, and target-based
    `glFramebufferParameteri`/`glGetFramebufferParameteriv` use the
    `GL_FRAMEBUFFER_DEFAULT_*` shadow state (no more `GL_INVALID_ENUM` spam).
- Observed: `BloodStrike` / `BloodStrike NK-47` window 655×728 at (693,22),
  70–95 % CPU, ~0.86–1.06 GB RSS, stable >100 s, zero shader compile/link
  errors and zero `glFramebufferParameteri` errors. Renders the title screen
  ("ENTER GAME") and Version Update Notice popup on hardware; XTest mouse
  clicks work (close popup, press ENTER GAME); ENTER GAME enters a black
  loading screen with a spinner.
- Not verified: login/lobby, entering a match, in-game FPS, long sessions.
  The shim still rejects compute/tessellation/writable SSBO/image shaders and
  does not translate atomic-counter shaders; HD 3000 in-match performance is
  unknown. Details in [WINED3D.md](WINED3D.md).

### BloodStrike launched from the Steam client UI (Play button) — splash verified

- Fixed an `LD_PRELOAD` conflict between the shim and Steam's
  `gameoverlayrenderer.so` that made pressing Play hang in
  `SteamLinuxRuntime_4/_v2-entry-point` (`dash` stuck in command
  substitution `me="$(readlink -f "$0")"` because the overlay's `close()`
  stopped closing fds):
  - `dlsym(RTLD_NEXT, ...)` now resolves relative to the original caller
    object (walking `dl_iterate_phdr` from the caller, using libc's
    versioned `dlopen`/`dlclose`/`dlsym`) instead of the shim;
  - when `dlsym` is first called from `gameoverlayrenderer.so`, the shim
    finds the overlay's own `dlsym` export by parsing its mapped ELF
    (`PT_DYNAMIC` + GNU hash lookup, accounting for glibc's in-place
    relocation of the `DT_*` pointers) and calls it once to trigger the
    overlay's lazy resolver (no `dlopen` from the shim during startup).
- Verified: `LD_PRELOAD="shim:overlay"` dash command substitution and
  `_v2-entry-point` `readlink -f "$0"` complete; isolated close test leaves
  `fcntl(fd, F_GETFD) == -1`; `dlsym(RTLD_NEXT, "dlopen"/"read")` from main
  returns libc; `tests/run-tests.sh` = 48 passed, 0 failed, 0 skipped;
  `gl45est` 67 PASS; `glxinfo` still reports 4.5 translated.
- Verified from Steam: `localconfig.vdf` has the correct launch option
  `neko --backend gl45 PROTON_USE_WINED3D=1 %command%` (not edited while
  Steam was running). `steam -applaunch 3199170` produced window
  `nyannyan BloodStrike NotLoggedInYet` 435×728 at (468,22) ~76 s after
  launch, `BloodStrike.exe` at ~31 % CPU / ~780 MB RSS, and the splash
  screen (BLOODSTRIKE logo + "Loading the game..." bar) rendered on HD 3000
  hardware; the `pv-adverb` line shows `--ld-preload=...libneko_gl45.so`
  before `--ld-preload=...gameoverlayrenderer.so`. Stopped afterwards
  (process groups + `wineserver -k`); no game/Wine processes or game window
  left, display verified at 1366x768 @ 60.07 Hz on LVDS-1. Screenshot from
  that run: `/tmp/opencode/applaunch-1.png`.
- Still not verified: login/lobby, entering a match, in-game FPS and long
  sessions. No anti-cheat/DRM bypass.

### Known gaps (not done / blocked)

- Blender 4.3.2 via the `gl45` shim: libepoxy bridge is implemented (`dlsym`
  bridge scoped to libepoxy callers, `glXGetProcAddress`/`glXGetProcAddressARB`
  overrides), so it creates a 3.3 Core context and passes the OpenGL 4.3
  version check. It still refuses the shim's GUI path at the platform check
  because `GL_MAX_VERTEX/FRAGMENT/COMPUTE_SHADER_STORAGE_BLOCKS` are 0 on
  HD 3000 (Blender requires >= 12 / real GL 4.3 SSBO). Query is not faked.
  GLSL >330 translation also gained conservative-depth layout stripping,
  `gl_FragDepth` redeclaration removal, uint/`uvec`/`usampler` lowering, and
  duplicate-overload cleanup, but that does not replace real SSBO/compute.
- **Blender 4.3.2 GUI solved honestly with Mesa llvmpipe**: new launcher
  backend `llvmpipe` (`LIBGL_ALWAYS_SOFTWARE=1`) gives a real GL 4.5 Core
  software context with SSBO/compute. `neko run -- blender --factory-startup`
  now auto-selects it (or pass `--backend llvmpipe`); verified Blender 4.3.2
  boots through Quick Setup and renders its default scene on CPU. Slow
  software rendering, not hardware acceleration.
- `neko run` now defaults to `--backend auto`: Blender commands → `llvmpipe`,
  other commands → profile backend (`performance` → `gl45`, `faithful` →
  `opengl`); explicit `--backend` still overrides.
- Shader translation remains a structured source scanner rather than a full
  GLSL parser/AST.
- Global shim state tables are single-context and not thread-safe.
- Wine full gameplay/FPS and D3D9/D3D11 3D titles beyond BloodStrike's
  title/Notice/splash/loading checks are not verified. The `wine-opengl`
  smoke runs cover the Wine/wined3d backend without the shim; the
  BloodStrike runs used `--backend gl45` with `PROTON_USE_WINED3D=1`. No
  anti-cheat work. The BloodStrike `LaunchOptions` in the user's
  `localconfig.vdf` is `neko --backend gl45 PROTON_USE_WINED3D=1 %command%`
  and launches from the Steam client UI (see above). See
  [WINED3D.md](WINED3D.md).
- Meson build/test re-verified after latest changes (1/1 pass, `bench_gl`
  staged under `libdir/neko`). `.deb` rebuilt twice with identical sha256,
  extracted and smoke-tested (`neko doctor`, `neko bench`, llvmpipe/auto
  dry-run).
- Added `install.sh` at the repo root: default user-local install
  (`${XDG_DATA_HOME:-~/.local/share}/nekosdk` + `~/.local/bin/neko`),
  `--system` (builds as the invoking user, then installs to `/opt/nekosdk`
  via sudo), `--prefix DIR`, `--no-build`, `--no-link`, `--uninstall`
  (confirmation or `-y`). Verified with temp prefixes and a fake HOME:
  layout matches the `.deb`, installed `neko doctor` finds the prefix's shim,
  uninstall cancels on `n` and removes known files + symlink on `y`.
