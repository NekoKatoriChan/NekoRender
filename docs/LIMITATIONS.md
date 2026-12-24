# NekoRender limitations (honest list)

Target hardware: Debian 13 / Intel i5-2520M / Intel HD Graphics 3000 (SNI
GT2, Mesa 25.0.7 crocus) / GL 3.3 Core / GLSL 3.30 / X11.

## Hardware ceiling

- Real hardware is **OpenGL 3.3 Core / GLSL 3.30**. The "OpenGL 4.5" version
  string reported when an app requests >3.3 is a translated surface, not real
  4.5 hardware capability.
- No hardware Vulkan. `lvp_icd.json` (lavapipe) is software rasterization: use
  it for compatibility only, never for FPS.
- Sandy Bridge has AVX1 but no AVX2/FMA. Binary flags are fixed to
  `-march=sandybridge -mtune=sandybridge -O3`; no `-ffast-math`.

## Shader translation

- Translation is source-level (`#version` rewrite, `layout(binding=...)`
  scanner + explicit `#error` rejection injection), not an AST/IR compiler.
  It handles the documented subset; exotic preprocessor tricks (macros that
  build `layout(...)` or `#version` tokens) are not guaranteed.
- Read-only `buffer` (SSBO) blocks are lowered to uniform blocks (`std430`
  stripped, `buffer` → `uniform`, binding remapped like a UBO); writable
  storage blocks are rejected.
- Rejected with explicit `#error NekoRender`: compute shaders, tessellation
  control/eval, writable SSBO / `std430` storage blocks, image load/store
  types, `double`/`dvec*`/`dmat*`, `subroutine`.
- GLSL >330 compatibility rewrites also strip the `precise` qualifier and
  `layout(depth_*)` qualifiers and drop duplicate `gl_FragDepth`
  redeclarations (wined3d shader model 5 shaders rely on this).
- Geometry shaders are real GL 3.3 and pass through.
- Rejected API entry points are inert stubs that log a rejection
  (`glDispatchCompute`, `glDispatchComputeIndirect`, `glMemoryBarrier`,
  `glMemoryBarrierByRegion`, `glBindImageTexture`, `glShaderStorageBlockBinding`,
  `glBindImageTextures`). Calling them on an app that then checks rendering
  results can still produce wrong images; the shim does not emulate them.
  `glTextureView` is the exception: it calls the driver's native proc when
  present (works on crocus with a targetless `glGenTextures` view name) and
  only logs rejection if the proc is unavailable.

## GL 4.2–4.5 API translation

- The shim dispatches **native-first**: if Mesa exposes the real GL 4.5
  function pointer, the shim calls it directly. On this target Mesa 25.0.7
  crocus does expose DSA buffers/textures/VAOs/FBOs/samplers, texture views
  (targetless `glGenTextures` view names only), buffer/texture clears,
  `glCopyImageSubData`, `glGetTextureSubImage`, and persistent buffer
  storage, so those run on the driver rather than CPU. Classic GL 3.3
  lowering (including CPU read-back/upload and synchronous
  `glBufferData`/`glMapBufferRange`) is only a fallback when a driver's proc
  pointer is null.
- Crocus (GL 3.3) lacks `GL_ARB_framebuffer_no_attachments`, so
  `glNamedFramebufferParameteri` / `glGetNamedFramebufferParameteriv` (and the
  target-based `glFramebufferParameteri` / `glGetFramebufferParameteriv`) for
  `GL_FRAMEBUFFER_DEFAULT_{WIDTH,HEIGHT,LAYERS,SAMPLES,FIXED_SAMPLE_LOCATIONS}`
  are stored in shim shadow state and round-trip on query. Rendering to a
  framebuffer with no attachments is still not supported on this hardware.
- Under spoof, `glGetIntegerv` reports `8` for
  `GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS`,
  `GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS` and
  `GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS` (real crocus raises
  `GL_INVALID_ENUM`). This is a compatibility spoof so wined3d keeps
  `ARB_shader_atomic_counters` and selects shader model 5 / feature level
  11_1; real atomic counter operations are not supported by crocus and are
  not emulated.
- Native persistent/coherent mapping has the normal GL rules: storage flags
  must include `GL_MAP_READ_BIT`/`GL_MAP_WRITE_BIT` matching the map, and
  `glFlushMappedNamedBufferRange` requires a `GL_MAP_FLUSH_EXPLICIT_BIT` map.
  Invalid combinations return the driver's standard error instead of being
  silently hidden.
- `glGetTextureImage` on cube maps returns face 0 via the classic fallback
  (Mesa rejects cube targets in the native call). `glTextureView` works
  natively for same-format/sRGB/array-layer views, but Mesa requires the view
  object to be targetless (from `glGenTextures`), rejects
  `glCreateTextures` names, and rejects incompatible-format views.
- `GL_ARB_texture_view` / `GL_ARB_shader_image_load_store` are not in the
  advertised extension list; image load/store and compute remain rejected.
- Opaque DSA bindings (samplers, VAOs, FBOs, texture units) use small
  process-global lookup tables. They are **not thread-safe and not
  multi-context aware**: the shim assumes one GL context per process. Apps
  that create/destroy contexts on multiple threads or render with several
  contexts simultaneously are not supported.

## Context interception

- The shim interposes GLX/GL symbols through `LD_PRELOAD` and
  `glXGetProcAddress`/`glXGetProcAddressARB`.
- **libepoxy / Wine bridge**: libepoxy (used by Blender and others) and
  Wine's `winex11.drv`/opengl32 `dlopen` `libGL.so.1`/`libGLX.so.0` and
  `dlsym` GL/GLX symbols into their own dispatch tables. NekoRender exports a
  scoped `dlsym` bridge for callers whose return address is inside
  `libepoxy`, `winex11`, `winex11.drv` or `wine/opengl32`, and overrides
  `glXGetProcAddress`/`glXGetProcAddressARB` as well as
  `glXCreateContextAttribsARB`. Blender 4.3.2 therefore creates a translated
  3.3 Core context and passes the initial "OpenGL 4.3 required" check
  (`glGetString(GL_VERSION)` reports `4.5 (Core Profile) NekoRender (GL 3.3
  translated)`); wined3d under Proton calls OpenGL through the shim.
- **Blender 4.3.2 still blocks on real GL 4.3 features**: after context
  creation, Blender 4.3's `GLBackend::platform_init()` queries
  `GL_MAX_VERTEX/FRAGMENT/COMPUTE_SHADER_STORAGE_BLOCKS` and marks the
  platform `UNSUPPORTED` unless all three are >= 12. HD 3000 on Mesa crocus
  is GL 3.3 with SSBO binding count 0, so Blender shows "Your graphics card or
  driver is not supported" and exits (even "Continue Anyway" returns to
  `WM_exit` in 4.3.2). Passing this check would require real GLSL 4.3
  SSBO/compute support; NekoRender deliberately does not fake those queries or
  claim unsupported capabilities. Blender 3.6 LTS only requires GL 3.3 for
  its platform check and has a `--debug-gpu-force-disable-ssbo` switch, so it
  is the realistic GL 3.3 GPU target; Blender 4.3 background mode still works
  (`blender -b --factory-startup` reports 4.3.2, no `import gpu`).
- **Blender 4.x GUI works via Mesa llvmpipe**: the launcher's `llvmpipe`
  backend sets `LIBGL_ALWAYS_SOFTWARE=1`, where Mesa exposes a genuine GL 4.5
  Core context with real SSBO/compute (no spoof). Blender 4.3.2 then boots its
  GUI and renders the default scene on the CPU (verified); `neko run -- blender`
  selects this automatically through `auto`. It is slow software rendering and
  not hardware acceleration; HD 3000 crocus itself remains GL 3.3, so the
  `gl45` shim cannot run Blender 4.3's SSBO-dependent GUI without faking
  capabilities.
- Apps that link `libGL` directly (bypassing the loader's `LD_PRELOAD` symbol
  resolution via `dlopen`/`dlsym` from non-epoxy modules) have the same
  limitation.
- **Steam overlay coexistence**: Steam also puts its
  `gameoverlayrenderer.so` into `LD_PRELOAD` after the shim. The shim
  preserves caller `LD_PRELOAD` entries and keeps itself first; its `dlsym`
  interposer resolves `RTLD_NEXT` relative to the original caller object and
  triggers the overlay's lazy `dlsym` initialization once (looking up the
  overlay's own `dlsym` via an in-memory ELF GNU-hash lookup) so overlay
  functions such as `close()` keep working and `dash` scripts in Steam's
  runtime do not hang.

## Launcher / packaging

- The launcher is CGO-free Go; it orchestrates env vars and `exec`, it does
  not inject libraries into an already-running process.
- Wine backend (`wine-opengl`) was verified end-to-end for booting and
  rendering first screens of legal test titles: PopCap DDraw/D3D8 games
  (Plants vs. Zombies, Bejeweled Twist) and a MonoGame DesktopGL title render
  on HD 3000 GL 3.3 via wined3d/native OpenGL. `wine-opengl` strips
  `LD_PRELOAD`, so these runs test Wine/wined3d/OpenGL and launcher/prefix
  wiring, **not** the `libneko_gl45.so` translation shim. Full gameplay/FPS
  and D3D9/D3D11 3D titles are not broadly verified; `tests/wine-smoke.sh`
  is the opt-in boot/window check. No anti-cheat work is attempted or
  supported. BloodStrike (Steam appid 3199170) was tried directly through
  `wine-opengl` (stalls at Steamworks init because the isolated prefix has no
  Steam client) and through the Steam client wrapper (wrapper env delivered,
  Proton loads wined3d, but on plain GL 3.3 the game stops at "Please update
  your graphics driver ... not supported"). With `--backend gl45` +
  `PROTON_USE_WINED3D=1` in front of Proton Experimental (Wine 11.0), the
  Wine `dlsym` bridge, the atomic-counter limit spoof and the `precise` GLSL
  strip let wined3d reach shader model 5/feature level 11_1 and render the
  BloodStrike title screen and Notice popup on HD 3000 hardware; clicking
  ENTER GAME shows a loading spinner. Launching from the Steam client UI
  (`steam -applaunch 3199170` / Play, with the shim coexisting with Steam's
  overlay in `LD_PRELOAD`) also reaches the rendered splash/loading screen.
  Login/lobby, in-match gameplay and FPS are not verified. No DRM/anti-cheat
  bypass or reuse of Steam credentials was attempted. See
  [WINED3D.md](WINED3D.md). Wrapper mode with the default `opengl` backend
  applies environment only; the shim reaches wined3d only with
  `--backend gl45`.
- `d3d12` is lavapipe software-only and not for FPS. See
  [WINED3D.md](WINED3D.md).
- `/opt/nekosdk` needs root to install; tests use the build tree or a
  temporary prefix via `NEKO_RENDER_PREFIX`.
- Default profile is `performance`; `neko run` defaults to `--backend auto`:
  Blender commands use `llvmpipe`, all other commands use the profile's
  `backend` key (`performance` → `gl45`, `faithful` → `opengl`). `neko bench`
  also uses the profile `backend` key.

## Benchmark scope

- `neko bench` measures a synthetic fullscreen textured-quad workload with
  UBO, context/shader creation latency, pixel correctness and RSS. It is not
  a game benchmark; real games (Wine/BloodStrike, Blender viewport) are not
  covered. See [BENCHMARKS.md](BENCHMARKS.md) and [BENCH.md](BENCH.md).
- On the shared target machine, run-to-run variance is large: p99 and `1% low`
  at 180 frames can be dominated by a single scheduler/IRQ spike. Medians over
  multiple runs are reported; do not over-interpret small differences.
