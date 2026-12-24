# NekoRender × NekoSDK

NekoSDK's Linux 3D runtime (`--linux3d`, `src/linux3druntime/scene3d`) is a
cgo Go + C program that creates an X11 window, a GLX **3.3 Core** context and
draws textured, shadowed scenes from a `.nk` script. It is the natural
consumer of the NekoRender launcher: it only needs 3.3, so the shim must stay
transparent, and NekoRender's job is to provide the isolated profile/cache
environment and the optional 4.5 compatibility surface when a scene or a
third-party tool asks for more.

No source in NekoSDK is modified and its pure-Go preview/build path
(`CGO_ENABLED=0`, no external libraries) is untouched: `--linux3d` already
uses cgo and its own embedded runtime bundle.

## Build and run a NekoSDK 3D app through NekoRender

`tests/nekosdk-demo/demo3d.nk` is the integration fixture (a spinning cube,
crystal and pillars rendered by the scene3d host):

```sh
# 1. build the standalone 3D binary with NekoSDK (needs gcc, pkg-config, GL/X11/ALSA headers)
cd NekoRender/tests/nekosdk-demo
/path/to/NekoSDK/nekosdk demo3d.nk --linux3d -o /tmp/demo3d

# 2. run with the NekoRender launcher (native GL 3.3, isolated cache env)
NEKO_RENDER_PREFIX=/opt/nekosdk neko run --profile performance --backend opengl -- /tmp/demo3d

# 3. same app with the 4.5 shim preloaded (passive for a 3.3 request)
NEKO_RENDER_PREFIX=/opt/nekosdk neko run --profile extreme --backend gl45 --verbose -- /tmp/demo3d

# 4. headless frame for comparison
/tmp/demo3d --screenshot native.png
neko run --backend gl45 -- /tmp/demo3d --screenshot gl45.png
cmp native.png gl45.png   # identical: shim is transparent for 3.3-only apps
```

Verified on the target machine (Intel HD 3000, Mesa 25.0.7 crocus):

- `nekosdk demo3d.nk --linux3d -o ...` builds and links cleanly.
- Under `--backend opengl` and under `--backend gl45`, `demo3d --screenshot`
  produces byte-identical PNGs (1280×720, 103624 bytes).
- With `--verbose`, the shim logs `context 3.3 created natively` and no spoof:
  requesting 3.3 keeps `glGetString(GL_VERSION)` at the real Mesa string.
- `tests/nekosdk-integration.sh` automates all of the above;
  `tests/run-tests.sh` calls it when `nekosdk` or `NEKOSDK_BIN` is available
  (skip with `SKIP_NEKOSDK=1`).

### NekoFPS `.nk` workload

`tools/nekofps/nekofps.nk` is a deterministic NekoSDK scene3d workload
(floor, dais, pillars, torus, crystal, spheres, cylinder, links, 3D HUD text,
`n3shadows 1`, `n3fps 0`) driven only by frame count so headless screenshots
are stable:

```sh
cd NekoRender/tools/nekofps
../../NekoSDK/nekosdk nekofps.nk --linux3d -o ../../build/tools/nekofps
NEKO_RENDER_PREFIX=build build/bin/neko run --profile faithful --backend opengl -- build/tools/nekofps --screenshot native.png
NEKO_RENDER_PREFIX=build build/bin/neko run --profile performance --backend gl45 -- build/tools/nekofps --screenshot gl45.png
cmp native.png gl45.png   # identical (verified, 114231 bytes at last run)
```

`tests/nekosdk-integration.sh` builds and compares both NekoSDK fixtures
(`demo3d.nk` and `nekofps.nk`), 9 integration checks in total. Numeric
benchmarking uses the native C harness via `neko bench` (the `.nk` app is the
visual/interactive workload, not the scoring harness).

### Running `.nk` scripts directly

`nekosdk game.nk --gui` builds a temporary binary and runs it as a child
process. Since `LD_PRELOAD` and the profile variables are inherited, wrapping
it works too:

```sh
neko run --profile performance --backend gl45 -- nekosdk game.nk --gui
neko run --profile performance --backend opengl -- nekosdk game.nk --gui
```

Prefer building once with `--linux3d` when you want the launcher to manage the
actual game process (no Go toolchain at run time, faster startup, clean signal
handling).

## What NekoRender adds for NekoSDK apps

| NekoSDK need | NekoRender behaviour |
| --- | --- |
| GL 3.3 Core context | passed through unchanged (`--backend opengl` without shim, or `--backend gl45` with shim passive) |
| GPU shader cache | `MESA_SHADER_CACHE_DIR` + `__GL_SHADER_DISK_CACHE_PATH` under `~/.cache/nekorender/shaders`, size capped by the profile |
| low latency / vsync choice | `performance` (`vblank_mode=0`), `workstation` (`vblank_mode=1`, no glthread) |
| no system modification | everything routed through env vars per process; `neko rollback -- <cmd>` restores a clean environment |
| diagnostic | `neko doctor` reports OS, sandybridge flags, GPU, GL string, meson/go/gcc/wine/glxinfo, lavapipe ICD, shim path |
| future GL 4.5 scenes/tools | `--backend gl45` downgrades 4.5 → 3.3, translates GLSL 450 subset, emulates DSA; rejects compute/tess/writable SSBO with explicit `#error NekoRender` (read-only SSBO blocks are lowered to uniform blocks) |

## Limits and fallbacks

- NekoSDK's `--gui` / `--linux3d` scenes written for the software 3D canvas
  (`engine/*.nk`, `games/*`) need no shim at all; they keep running through the
  pure-Go preview and studio presenters. NekoRender only touches the GL/GLX
  path used by `--linux3d`.
- If the scene3d host fails to get a context (`OpenGL 3.3 Core context
  unavailable`), NekoRender cannot raise the real Mesa ceiling; the fallback is
  NekoSDK's own presenters (`--backend x11|fb|tui` for 2D canvas apps, or
  `--frames` headless rendering).
- `--backend d3d12` is for Windows executables under Wine; NekoSDK `.nk` apps
  are Linux binaries and should use `opengl` or `gl45`.
- The launcher's Wine backends are only relevant when NekoSDK apps are
  packaged for Windows and run under Wine on this machine.

## Related files

- `tests/nekosdk-demo/demo3d.nk` — scene fixture (NekoSDK scene3d host API:
  `n3begin`, `n3camera`, `n3light`, `n3box`, `n3crystal`, `n3fps`, `gameloop`).
- `tools/nekofps/nekofps.nk` — deterministic NekoFPS scene3d workload.
- `tests/nekosdk-integration.sh` — automated build + run + screenshot compare.
- `NekoSDK/src/linux3dbuild.go`, `NekoSDK/src/linux3druntime/scene3d/` —
  upstream runtime (unchanged).
