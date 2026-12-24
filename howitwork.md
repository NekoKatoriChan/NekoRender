# How NekoRender works

yup, what did you expect? a cat can't just `glGetString` its way to GL 4.5. :3

NekoRender makes applications that request an OpenGL 4.5 Core context run on
GPUs whose real ceiling is OpenGL 3.3 Core / GLSL 3.30 (specifically an Intel
HD Graphics 3000 on Debian 13 with Mesa 25 crocus). It is a **translation
layer**, not an emulator and not a full GL 4.5 implementation.

There are two main pieces:

1. `libneko_gl45.so` — an `LD_PRELOAD` shim loaded into the target process.
2. `neko` — a static Go launcher that picks profiles/backends, sets an
   isolated environment, and finds the shim.

Everything is optional at the system level: no system Mesa, loader or kernel
configuration is modified.

---

## 1. High-level flow

```
user
 └─ neko run [--profile P] [--backend B] -- app [args]
      ├─ load profile (built-in + share/neko/profiles/P.ini)
      ├─ choose backend (auto / opengl / gl45 / llvmpipe / wine-opengl / d3d12)
      ├─ build isolated env:
      │    LD_PRELOAD=<libneko_gl45.so>         (gl45 backend only)
      │    NEKO_GL45_*                          (verbose/spoof)
      │    MESA_SHADER_CACHE_DIR / __GL_SHADER_DISK_CACHE_PATH
      │    MESA_GLTHREAD / vblank_mode
      │    LIBGL_ALWAYS_SOFTWARE=1              (llvmpipe only)
      │    WINEPREFIX / VK_ICD_FILENAMES        (wine backends only)
      └─ exec(app) with that environment
           └─ app → GLX/GL calls
                └─ libneko_gl45.so interposes
                     ├─ context creation downgraded 4.5 → 3.3
                     ├─ version/GLSL/extension strings spoofed when needed
                     ├─ GLSL source rewritten 450 → 330
                     ├─ DSA/4.2–4.5 entry points dispatched
                     └─ unsupported features rejected with explicit errors
```

`neko rollback -- app` runs the inverse for a single process: it strips the
shim from `LD_PRELOAD` and removes all NekoRender environment variables.

---

## 2. Loading and symbol interposition (`src/shim/shim.c`)

The shim is a normal shared library loaded with `LD_PRELOAD`. Real driver
functions are never lost: they are resolved once through `dlsym(RTLD_NEXT)` /
the original `glXGetProcAddress` and cached in real function pointers.

What gets interposed:

- `glXGetProcAddress` / `glXGetProcAddressARB`: for every name requested by
  the app, the shim returns either its own wrapper (for translated/emulated
  entry points) or the real driver pointer.
- `glXCreateContextAttribsARB` (and `glXCreateContextAttribs` if present):
  context creation is downgraded when the app asks for a version above 3.3.
- Direct exported GL functions that need rewriting: `glGetString`,
  `glGetStringi`, `glGetIntegerv`, `glShaderSource`, `glAttachShader`,
  `glLinkProgram`, `glDeleteShader`, `glDeleteProgram`.
- `dlsym`: a scoped bridge for libraries that bypass `LD_PRELOAD` and look up
  GL/GLX symbols at runtime (libepoxy, Wine's `winex11`/`opengl32`). Lookups
  from those callers are routed to the shim's exported symbols, other callers
  pass through to the real `dlsym`. It resolves `RTLD_NEXT` relative to the
  original caller object using `dl_iterate_phdr`, not relative to the shim.
- Steam's `gameoverlayrenderer.so` compatibility: when Steam places the
  overlay after the shim in `LD_PRELOAD`, the shim resolves `RTLD_NEXT`
  correctly for the overlay and triggers the overlay's lazy resolver once
  (via an in-memory GNU-hash symbol lookup) so the overlay's `close`/`read`
  wrappers work and the Steam Linux Runtime entry point does not hang.

`NEKO_GL45_DISABLE=1` makes the shim passive: all hooks forward to the real
functions, no spoofing or translation happens.

---

## 3. Context downgrade and spoof gating

When `glXCreateContextAttribsARB` is called, the shim reads the requested
version and profile from the attribute list:

- If the app requests ≤ 3.3, the request is passed through untouched. Nothing
  is spoofed unless `NEKO_GL45_FORCE_SPOOF=1`.
- If the app requests > 3.3, the shim tries a fallback chain:
  requested → 3.3 Core → 3.3 compatibility → 3.2 Core → legacy attributes.
  Every attempt is logged when `NEKO_GL45_VERBOSE=1`.

When a downgrade succeeds, the shim records that a high context was requested
(`g_spoof = 1`). The spoof only applies in that case (or with
`NEKO_GL45_FORCE_SPOOF=1`), so a normal 3.3 application sees the real driver
strings and is unaffected.

### Spoofed strings and queries

When spoofing is active:

- `GL_VERSION` → `4.5 (Core Profile) NekoRender (GL 3.3 translated)`
- `GL_SHADING_LANGUAGE_VERSION` → `4.50`
- `GL_MAJOR_VERSION` / `GL_MINOR_VERSION` → `4` / `5`
- `GL_EXTENSIONS` (both `glGetString` and `glGetStringi` + `GL_NUM_EXTENSIONS`)
  = real driver list + emulated extensions (`GL_ARB_direct_state_access`,
  `GL_ARB_texture_storage`, `GL_ARB_clear_texture`), deduplicated and
  consistent across both query paths.
- The three atomic-counter limits (fragment/combined buffers, bindings) report
  8 so wined3d keeps `ARB_shader_atomic_counters` and selects shader model 5.
  The real driver has no atomic counters; NekoRender only spoofs the limits
  for D3D11 feature-level selection.

`GL_RENDERER` / `GL_VENDOR` are never changed: they still report the real
Mesa/Intel strings.

---

## 4. GLSL translation (`src/shim/glsl.c`)

`glShaderSource` is the entry point. Shader sources are rewritten before they
reach the driver:

1. **Comment blanking** — comments are blanked in a copy so keywords inside
   comments do not trigger rewrites or rejection.
2. **Unsupported-feature detection** — if the source uses compute shaders
   (`layout(local_size_...)`), tessellation qualifiers, writable `buffer`
   (SSBO) blocks, `image*` load/store types, `double`/`dvec`/`dmat`, or
   `subroutine`, the shim injects an `#error NekoRender: ...` line with a
   clear message. The driver then fails compilation loudly instead of
   silently producing wrong output.
3. **`#version` rewrite** — `#version 450` (and other >330 versions) is
   rewritten to `#version 330 core`. `#version 330` and lower are left alone.
4. **Read-only SSBO lowering** — read-only `buffer Block { ... }` blocks are
   rewritten to `uniform` blocks with `std430`/`readonly`/`restrict` removed,
   so simple read-only data blocks work on GL 3.3.
5. **`layout(binding=N)` extraction** — bindings on samplers and uniform
   blocks are removed from the source and recorded per shader; other
   `layout(...)` qualifiers (`location`, etc.) are preserved.
6. **4.x qualifier cleanup** — `precise`, `depth_*` qualifiers and
   `gl_FragDepth` redeclarations are removed when translating >330 shaders
   (GLSL 3.30 treats `gl_FragDepth` as built-in).

Shader and program lifetimes are tracked:

- `glAttachShader` copies the shader's recorded bindings into the program.
- `glLinkProgram` links the program, then applies the recorded bindings with
  `glUniform1i` for samplers/opaque uniforms and `glUniformBlockBinding` for
  uniform blocks.
- `glDeleteShader` / `glDeleteProgram` clean up the tracking entries.

---

## 5. DSA and GL 4.2–4.5 entry points (`src/shim/dsa.c`)

The Direct State Access subset is installed through the interposed
`glXGetProcAddress` table. Dispatch is **native-first**:

- If the installed driver exposes the real GL 4.5 entry point (Mesa 25 crocus
  does, even inside a 3.3 Core context), the shim calls it directly.
- Only when the real proc is unavailable does it fall back to classic GL 3.3
  lowering: bind the object, call the 3.3 function, restore the previous
  binding.

Covered areas:

- **Buffers**: create/storage/data/subdata, mapping (`glMapNamedBuffer*`,
  `glUnmapNamedBuffer`, flush), queries, `glCopyNamedBufferSubData`,
  `glClearBufferData`/`SubData`, `glBindBufferBase`/`Range` and multi-bind.
- **Textures**: create, storage 1D/2D/3D/multisample, subimage upload,
  parameters, queries, `glGetTextureImage`/`SubImage`,
  `glBindTextureUnit`/`glBindTextures`, mipmap generation,
  `glClearTexImage`/`SubImage`, `glCopyImageSubData`, `glTextureView`,
  `glTextureBarrier`. Per-texture target tracking lets the fallback path bind
  the right target.
- **Vertex arrays**: create/delete, attrib formats, binding/divisor,
  enable/disable, vertex buffers, element buffer.
- **Framebuffers / renderbuffers**: create, named texture/renderbuffer
  attachments, draw buffers, status check, clear, blit; shadow state for
  `GL_FRAMEBUFFER_DEFAULT_*` parameters.
- **Samplers**: create/delete, parameters, binding.

State tables are process-global. They assume a single context and are not
thread-safe; this matches the target single-GPU desktop use case.

---

## 6. Launcher (`tools/neko/`)

`neko` is a pure-Go static binary (`CGO_ENABLED=0`). It locates the shim in
`/opt/nekosdk/lib`, `~/.local/share/nekosdk/lib`, or the build tree
(`NEKO_RENDER_PREFIX` overrides the search).

Commands:

- `neko run [--profile P] [--backend B] [--dry-run] -- cmd`
  Builds the environment for the selected profile/backend and `exec`s the
  command. `--dry-run` prints the environment instead.
- `neko bench` — runs `bench_gl` across profiles and resolutions, reporting
  medians, 1% low, CPU submit time, shader/context cost, RSS and pixel
  correctness in Markdown/JSON.
- `neko doctor` — inspects OS, CPU flags, GPU, Mesa, Wine, lavapipe ICD and
  shim lookup.
- `neko profiles` — lists built-in and INI profiles.
- `neko shader-cache clean` — wipes `~/.cache/nekorender/shaders`.
- `neko rollback [-- cmd]` — constructs a clean environment without the shim
  and NekoRender variables.
- `neko wrap ...` / `neko VAR=VALUE ... %command%` — Steam/Proton wrapper
  mode: applies profile + extra env, keeps caller `LD_PRELOAD` except the
  shim, does not touch `WINEPREFIX`/Wine.
- `neko version`.

Profiles are merged from built-in defaults and
`share/neko/profiles/<name>.ini` (or `NEKO_RENDER_PROFILES`). Each profile
selects a backend and environment knobs such as `vblank_mode`,
`mesa_glthread`, shader cache size, spoof, lp_threads and Wine renderer.

Backends:

- `opengl` / `native`: plain native GL 3.3, no shim.
- `gl45`: preloads `libneko_gl45.so`.
- `llvmpipe`: sets `LIBGL_ALWAYS_SOFTWARE=1` for real Mesa software GL 4.5
  (needed by Blender 4.x; slow, CPU-only).
- `wine-opengl`: isolated `WINEPREFIX` under the user state directory, Wine
  with wined3d/OpenGL; strips the shim.
- `d3d12`: Wine + vkd3d + lavapipe (`VK_ICD_FILENAMES=.../lvp_icd.json`);
  software-only compatibility, not for FPS.
- `auto`: Blender executables → `llvmpipe`, otherwise the profile's backend.

Shader cache environment is isolated under `XDG_CACHE_HOME/nekorender/shaders`
so NekoRender runs do not pollute the normal Mesa cache.

---

## 7. Tests

Tests live in `tests/`, and the larger standalone sample lives in `gl45est/`:

- `tests/run-tests.sh` — baseline native GL 3.3 check (no spoof without
  shim), conformance test under the shim, `glxinfo` spoof checks, launcher
  smoke (backends, dry-run env, rollback, wrapper mode), shader cache
  isolation, `neko bench` smoke, optional `glxgears` and NekoSDK integration.
- `tests/test_gl45.c` — C conformance test: context creation, version/spoof
  checks, GLSL 450→330 translation with sampler/UBO bindings, DSA
  buffer/texture/VAO/FBO draws and readback, subimage/copy/clear/view checks,
  and explicit rejection checks for compute/tessellation/SSBO/image features.
- `gl45est/` — 67-check hardware-only GL 4.5 sample/conformance program
  (`gl45est/run.sh`), refuses software rasterizers.
- `tests/wine-smoke.sh` — opt-in Wine boot/window smoke test.
- `tests/nekosdk-integration.sh` — optional NekoSDK `--linux3d` integration.

Tests require an X display (`DISPLAY`, default `:0`).

---

## 8. Build, packaging, and rollback

- `./build.sh build` compiles the shim (GCC, `-march=sandybridge`,
  `-mtune=sandybridge`, `-O3`, no `-ffast-math`), the test binaries,
  `bench_gl`, and the Go launcher into `build/`. Optional `--lto`,
  `--pgo-gen`, `--pgo-use` are opt-in (benchmarks show no clear win).
- `meson.build` / `meson_options.txt` describe the same build for meson/ninja.
- `install.sh` installs into a user prefix (`~/.local/share/nekosdk` +
  `~/.local/bin/neko`), a custom `--prefix`, or `--system` (`/opt/nekosdk` +
  `/usr/local/bin/neko`), and supports `--uninstall`.
- `packaging/build-deb.sh` builds a reproducible `.deb`
  (`dist/nekorender_0.1.0_amd64.deb`) without root; everything goes under
  `/opt/nekosdk`, and `postinst`/`prerm` only manage the optional
  `/usr/local/bin/neko` symlink.
- Rollback: remove the package/prefix, run `neko rollback -- app`, run with
  `--backend opengl`, or set `NEKO_GL45_DISABLE=1`. No system files are
  touched.

---

## 9. Honest limits

- Real GPU ceiling is GL 3.3 Core / GLSL 3.30; "4.5" is a translated subset.
- Compute shaders, tessellation, writable SSBOs, image load/store,
  `double`/`dvec`/`dmat`, and `subroutine` are rejected with explicit errors.
- Read-only SSBO blocks are lowered to uniform blocks; atomic-counter limits
  are spoofed for wined3d but atomic operations are not emulated.
- `d3d12` is software Vulkan (lavapipe): compatibility, not performance.
- Shim state is process-global / single-context and not thread-safe.
- See [docs/COMPAT.md](docs/COMPAT.md) and
  [docs/LIMITATIONS.md](docs/LIMITATIONS.md) for the full matrix.
