# NekoRender

yup, what did you expect?

> [!WARNING]
> NekoRender is NOT production-ready, and getting there will take a very, very, very, very, very, VERY long time.
>
> Please do not rush the cat. (ΦωΦ)

A graphics compatibility layer for ancient GPUs that refuse to retire.

See [howitwork.md](howitwork.md) if you want to know how the cat works inside.

## installation

Grab the `.deb` from Releases, then:

```sh
sudo apt install ./nekorender_0.1.0_amd64.deb
```

Or build from source and install it yourself:

```sh
./install.sh              # user-local
sudo ./install.sh --system # system-wide
```


Rollback = remove the package, or `neko rollback -- ./app`.

## build the cat

```sh
git clone "https://github.com/NekoKatoriChan/NekoRender.git"
cd NekoRender

./build.sh build
./build.sh test
./build.sh dist
```

Things the cat needs:

- Linux x86-64 (Debian 13/trixie tested)
- GCC
- Go ≥ 1.21
- `libGL`
- `libX11`

Meson files are there too, if that's your kind of cat litter.

## what's inside the cat

- `libneko_gl45.so` — `LD_PRELOAD` shim, GL context downgrading, GLSL rewriting, extension spoofing and native-first API emulation.
- `neko` — static Go launcher with profiles, backends, isolated shader caches, Wine prefixes and other cat utilities.
- `tests/` — things to poke the cat with.
- `gl45est/` — hardware-only OpenGL testing.
- `packaging/` — Debian package builder.

## how to cat

```sh
neko run --profile performance --backend gl45 -- ./app

neko run --backend gl45 -- glxinfo -B
neko run --backend opengl -- glxinfo -B
neko run --backend llvmpipe -- blender
neko run --profile extreme --backend d3d12 -- game.exe

neko doctor
neko profiles
neko shader-cache clean
neko bench --profiles faithful,performance --resolutions 1280x720
```

### backends

| backend | what the cat does |
| --- | --- |
| `auto` | Let the cat decide |
| `opengl` / `native` | Native OpenGL, no shim |
| `gl45` | GL 4.5 → 3.3 translation |
| `llvmpipe` | Mesa software rendering |
| `wine-opengl` | Isolated Wine prefix, WineD3D/OpenGL |
| `d3d12` | Wine + vkd3d + lavapipe, software-only |

### profiles

Pick your preferred flavour of catnip.

- `faithful`
- `balanced`
- `performance` (default)
- `extreme`
- `workstation`

Custom profiles live in `share/neko/profiles/<name>.ini` or wherever `NEKO_RENDER_PROFILES` points.

## poke the cat

```sh
./build.sh test
gl45est/run.sh
tests/wine-smoke.sh /path/to/app.exe
tests/nekosdk-integration.sh
```

## limits

who cares tho, this ancient device won't magically turn into an RTX 5090.

It's a translation layer, not cat magic.

## License

MIT — see [LICENSE](LICENSE).

## meow

gimme fish