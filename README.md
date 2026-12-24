# NekoRender

OpenGL 4.5 (subset) → OpenGL 3.3 Core / GLSL 3.30 translation shim and
launcher for old GPUs — built and verified for an Intel HD Graphics 3000
(Sandy Bridge, Mesa crocus) on Debian 13 (trixie).

NekoRender is **not** a complete OpenGL 4.5 implementation. It translates the
subset that older applications actually need onto real GL 3.3 Core and rejects
unsupported features (compute, tessellation, writable SSBO, image types, ...)
with explicit errors instead of faking success.

See [howitwork.md](howitwork.md) for the architecture and internals, and
[docs/README.md](docs/README.md) for the full reference.

## Components

- `libneko_gl45.so` (`src/shim/`) — `LD_PRELOAD` shim:
  - downgrades GLX context creation (4.5 → 3.3 Core → 3.3 compat → 3.2 → legacy)
  - reports a consistent GL 4.5 / GLSL 4.50 / extension surface when a >3.3
    context was requested
  - rewrites GLSL 4.50 shaders to GLSL 3.30 and remaps `layout(binding=N)`
  - emulates the GL 4.2–4.5 DSA subset (native-first, classic 3.3 fallback)
  - rejects unsupported features loudly
- `neko` (`tools/neko/`) — static Go launcher with profiles, backends,
  isolated shader cache, Wine prefixes, `doctor`, `rollback` and `bench`.
- `gl45est/` — standalone hardware-only OpenGL 4.5 conformance/sample program.
- `tests/` — self-contained test suite (`tests/run-tests.sh`, conformance
  test, Wine smoke, NekoSDK integration).
- `packaging/` — Debian 13 `.deb` builder (installs only under `/opt/nekosdk`).
- `docs/` — compatibility matrix, benchmarks, limitations, Wine/NekoSDK notes.

## Requirements

- Linux x86-64 (Debian 13/trixie tested), GCC, Go ≥ 1.21 (only for `neko`)
- `libGL`, `libX11`; `mesa-utils` for smoke tests
- Optional: Wine + `mesa-vulkan-drivers` (lavapipe) for the Wine backends

## Quick start

```sh
./build.sh build          # build shim, tests, bench_gl and neko into build/
./build.sh test           # build + run tests/run-tests.sh (needs X display)
./build.sh dist           # build reproducible dist/nekorender_0.1.0_amd64.deb
```

Install without root into a user prefix:

```sh
./install.sh              # ~/.local/share/nekosdk + ~/.local/bin/neko
```

Or system-wide (installs under `/opt/nekosdk` and `/usr/local/bin/neko`):

```sh
sudo ./install.sh --system
sudo apt install ./dist/nekorender_0.1.0_amd64.deb
```

Remove / rollback:

```sh
./install.sh --uninstall
sudo apt remove nekorender
neko rollback -- ./app    # one-off clean env, strips shim and NekoRender vars
```

Nothing is written to `/usr/lib`, `/etc/ld.so.conf.d` or Mesa configuration.

## Usage

```sh
neko run --profile performance --backend gl45 -- ./app
neko run --backend gl45 -- glxinfo -B        # reports "4.5 ... NekoRender"
neko run --backend opengl -- glxinfo -B      # real native 3.3 Core
neko run --backend llvmpipe -- blender       # software GL 4.5 for Blender 4.x
neko run --profile extreme --backend d3d12 -- game.exe   # Wine + lavapipe
neko doctor
neko profiles
neko shader-cache clean
neko bench --profiles faithful,performance --resolutions 1280x720
```

### Backends

| backend | purpose |
| --- | --- |
| `auto` | Blender → `llvmpipe`; otherwise the profile's backend |
| `opengl` / `native` | native GL 3.3 Core, no shim |
| `gl45` | preload `libneko_gl45.so` (GL 4.5 → 3.3 translation) |
| `llvmpipe` | Mesa software GL 4.5 (`LIBGL_ALWAYS_SOFTWARE=1`) |
| `wine-opengl` | isolated Wine prefix, wined3d/OpenGL |
| `d3d12` | Wine + vkd3d + lavapipe — software-only, not for FPS |

### Profiles

`faithful`, `balanced`, `performance` (default), `extreme`, `workstation`.
Built-in defaults are merged with `share/neko/profiles/<name>.ini` from the
prefix (or `NEKO_RENDER_PROFILES`).

## Tests

`tests/` is a separate directory with its own driver:

```sh
./tests/run-tests.sh                    # after ./build.sh build
gl45est/run.sh                          # 67-check hardware GL 4.5 sample
tests/wine-smoke.sh /path/to/app.exe    # opt-in Wine boot/window smoke
tests/nekosdk-integration.sh            # optional NekoSDK integration
```

See [docs/README.md](docs/README.md#build) for the exact test matrix and
[docs/COMPAT.md](docs/COMPAT.md) for what is translated vs rejected.

## Documentation

- [howitwork.md](howitwork.md) — how the shim, translator and launcher work
- [docs/README.md](docs/README.md) — usage, install, rollback, env vars
- [docs/COMPAT.md](docs/COMPAT.md) — compatibility matrix (pass/emulated/reject)
- [docs/LIMITATIONS.md](docs/LIMITATIONS.md) — honest limits
- [docs/BENCH.md](docs/BENCH.md) / [docs/BENCHMARKS.md](docs/BENCHMARKS.md)
- [docs/WINED3D.md](docs/WINED3D.md) — Wine/D3D notes and verification scope
- [docs/NECOSDK.md](docs/NECOSDK.md) — NekoSDK integration

## Limitations

- Real hardware ceiling is GL 3.3 Core / GLSL 3.30; "4.5" is a translated
  subset, not real GL 4.5.
- Compute shaders, tessellation, writable SSBOs and image load/store are
  rejected with explicit errors.
- `d3d12` runs on software Vulkan (lavapipe): compatibility, not performance.
- Shim state is process-global and assumes a single context.

## License

MIT — see [LICENSE](LICENSE).
