# NekoRender

yup, what did you expect? :3

A little OpenGL 4.5 → 3.3 translation layer for old GPUs — the kind with an
Intel HD Graphics 3000 and a dream. It fakes the GL 4.5 subset cats actually
need on top of real GL 3.3 Core / GLSL 3.30, plus a launcher and a `.deb`.

Not a full GL 4.5 implementation. Shiny features it can't do (compute,
tessellation, writable SSBOs, image load/store, ...) get rejected loudly with
an explicit error instead of pretending.

See [howitwork.md](howitwork.md) if you want to know how the cat works inside,
or [docs/README.md](docs/README.md) for the full reference.

## Installation

in release sections, then:

```sh
sudo apt install ./nekorender_0.1.0_amd64.deb
```

or build from source and install it yourself:

```sh
./install.sh              # user-local: ~/.local/share/nekosdk + ~/.local/bin/neko
sudo ./install.sh --system # system: /opt/nekosdk + /usr/local/bin/neko
```

Nothing is written to `/usr/lib`, `/etc/ld.so.conf.d` or Mesa config.
Rollback = remove the package, or `neko rollback -- ./app`.

## Build

```sh
git clone "https://github.com/NekoKatoriChan/NekoRender.git"
cd NekoRender
./build.sh build    # shim + tests + bench_gl + neko -> build/
./build.sh test     # build + tests/run-tests.sh
./build.sh dist     # reproducible .deb -> dist/
```

Requirements: Linux x86-64 (Debian 13/trixie tested), GCC, Go ≥ 1.21,
`libGL`, `libX11`. Meson files are there too if that's your kind of cat litter.

## What's inside

- `libneko_gl45.so` — `LD_PRELOAD` shim: downgrades 4.5 contexts to 3.3,
  spoofs version/GLSL/extensions consistently, rewrites GLSL 450 → 330,
  remaps `layout(binding=N)`, emulates the DSA subset native-first, and
  rejects unsupported stuff loudly.
- `neko` — static Go launcher: profiles, backends, isolated shader cache,
  Wine prefixes, `doctor`, `rollback`, `bench`.
- `tests/` — separate test folder (`run-tests.sh`, conformance test, Wine
  smoke, NekoSDK integration).
- `gl45est/` — 67-check hardware-only GL 4.5 sample/conformance program.
- `packaging/` — Debian 13 `.deb` builder (`/opt/nekosdk`, no root needed).
- `docs/` — compatibility matrix, benchmarks, limitations, Wine/NekoSDK notes.

## Usage

```sh
neko run --profile performance --backend gl45 -- ./app
neko run --backend gl45 -- glxinfo -B        # "4.5 ... NekoRender (GL 3.3 translated)"
neko run --backend opengl -- glxinfo -B      # real native 3.3 Core
neko run --backend llvmpipe -- blender       # software GL 4.5 for Blender 4.x
neko run --profile extreme --backend d3d12 -- game.exe
neko doctor
neko profiles
neko shader-cache clean
neko bench --profiles faithful,performance --resolutions 1280x720
```

### Backends

| backend | what it does |
| --- | --- |
| `auto` | Blender → `llvmpipe`; otherwise the profile's backend |
| `opengl` / `native` | native GL 3.3 Core, no shim |
| `gl45` | preload `libneko_gl45.so` (GL 4.5 → 3.3 translation) |
| `llvmpipe` | Mesa software GL 4.5 (`LIBGL_ALWAYS_SOFTWARE=1`) |
| `wine-opengl` | isolated Wine prefix, wined3d/OpenGL |
| `d3d12` | Wine + vkd3d + lavapipe — software-only, not for FPS |

### Profiles

`faithful`, `balanced`, `performance` (default), `extreme`, `workstation`.
Profiles are merged with `share/neko/profiles/<name>.ini` from the prefix
(or `NEKO_RENDER_PROFILES`).

## Tests

`tests/` is a separate directory with its own driver:

```sh
./tests/run-tests.sh                    # after ./build.sh build
gl45est/run.sh                          # 67-check hardware GL 4.5 sample
tests/wine-smoke.sh /path/to/app.exe    # opt-in Wine smoke
tests/nekosdk-integration.sh            # optional NekoSDK integration
```

Latest run on HD 3000: **48 passed, 0 failed**, `gl45est` **67 checks PASS**.

## Documentation

- [howitwork.md](howitwork.md) — how the shim, translator and launcher work
- [docs/README.md](docs/README.md) — usage, install, rollback, env vars
- [docs/COMPAT.md](docs/COMPAT.md) — compatibility matrix (pass/emulated/reject)
- [docs/LIMITATIONS.md](docs/LIMITATIONS.md) — honest cat limits
- [docs/BENCH.md](docs/BENCH.md) / [docs/BENCHMARKS.md](docs/BENCHMARKS.md)
- [docs/WINED3D.md](docs/WINED3D.md) — Wine/D3D notes and verification scope
- [docs/NECOSDK.md](docs/NECOSDK.md) — NekoSDK integration

## Honest limits

- Real hardware ceiling is GL 3.3 Core / GLSL 3.30; "4.5" is a translated
  subset, not real GL 4.5.
- Compute shaders, tessellation, writable SSBOs and image load/store are
  rejected with explicit errors.
- `d3d12` runs on software Vulkan (lavapipe): compatibility, not performance.
- Shim state is process-global and assumes a single context.

## License

MIT — see [LICENSE](LICENSE).
