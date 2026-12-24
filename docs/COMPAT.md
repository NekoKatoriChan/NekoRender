# NekoRender compatibility matrix

Target: GL 3.3 Core / GLSL 3.30 (Mesa crocus, Intel HD Graphics 3000).
Everything below is verified by `tests/test_gl45.c` on this machine unless
marked otherwise.

Legend: **PASS** = forwarded to real GL 3.3; **EMULATED** = implemented by the
shim on top of GL 3.3; **REJECTED** = explicit error / compile failure with a
NekoRender message; **SPOOF** = reported as 4.5 for app compatibility.

## Context, version, extensions

| Feature | Status | Notes |
| --- | --- | --- |
| `glXCreateContextAttribsARB` with 4.x core requested | EMULATED | fallback chain: requested → 3.3 core → 3.3 compat → 3.2 core → legacy attribs; logs `context fallback: ...` |
| `glXCreateContextAttribsARB` with ≤3.3 requested | PASS | untouched; definitely no spoof |
| `glGetString(GL_VERSION)` | SPOOF | `4.5 (Core Profile) NekoRender (GL 3.3 translated)` only when a >3.3 context was requested/downgraded (or `NEKO_GL45_FORCE_SPOOF=1`) |
| `glGetString(GL_SHADING_LANGUAGE_VERSION)` | SPOOF | `4.50` |
| `glGetIntegerv(GL_MAJOR_VERSION / GL_MINOR_VERSION)` | SPOOF | `4` / `5` |
| `glGetIntegerv(GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS / GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS / GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS)` | SPOOF | under spoof reports `8` (D3D11 minimum) so wined3d keeps `ARB_shader_atomic_counters` and selects shader model 5; real crocus raises `GL_INVALID_ENUM` and has no atomic counters |
| `glGetString(GL_RENDERER / GL_VENDOR)` | PASS | real strings (`Mesa Intel(R) HD Graphics 3000 ...`) |
| `glGetString(GL_EXTENSIONS)` | SPOOF | real list + extras, deduped |
| `glGetStringi(GL_EXTENSIONS, i)` / `GL_NUM_EXTENSIONS` | SPOOF | consistent with the above |
| Extras advertised by the shim | EMULATED | `GL_ARB_direct_state_access`, `GL_ARB_texture_storage`, `GL_ARB_clear_texture` (added only if missing from the real list) |
| `NEKO_GL45_DISABLE=1` | PASS | shim becomes passive (native 3.3) |

Note: Mesa crocus already advertises `GL_ARB_direct_state_access` and
`GL_ARB_texture_storage` natively on this stack, so in practice the extra list
adds 0 entries (`extension list: 176 real + 0 emulated`); `GL_ARB_clear_texture`
is the one the shim actually adds if missing. The DSA entry points are still
overridden through `glXGetProcAddress`/direct symbols.

## GLSL source translation

| Feature | Status | Notes |
| --- | --- | --- |
| `#version 450 ...` sources | EMULATED | rewritten to `#version 330 core`; `#version 330` and lower are left untouched |
| `layout(binding=N) uniform sampler2D/...` | EMULATED | qualifier stripped; `glUniform1i(loc, N)` applied at link |
| `layout(binding=N) uniform Block { ... }` (UBO) | EMULATED | qualifier stripped; `glUniformBlockBinding` applied at link |
| `layout(location=...) in/out` | PASS | kept as-is (core 330) |
| `layout(binding=N)` mixed with other qualifiers | EMULATED | binding removed, remaining qualifiers kept |
| Shader with multiple `layout(binding=...)` | EMULATED | all recorded per shader and applied per program |
| Program already linked then deleted shaders | EMULATED | binding table kept until `glDeleteProgram` |
| `layout(local_size_x=...)` / compute | REJECTED | `#error NekoRender: compute shaders (layout local_size) are not supported on GL 3.3` |
| readonly `buffer Name { ... }` (read-only SSBO) | EMULATED | `std430` stripped, `buffer` rewritten to `uniform`, `readonly`/`restrict` dropped, block binding remapped like a UBO |
| writable `buffer Name { ... }` (SSBO) | REJECTED | `#error NekoRender: writable shader storage buffer blocks are not supported on GL 3.3` |
| `precise` qualifier (GLSL 4.00) | EMULATED | token stripped when rewriting `#version` >330 to 330 (wined3d SM5 shaders emit `precise`) |
| `layout(depth_*)` qualifiers / `gl_FragDepth` redeclaration | EMULATED | `depth_*` qualifiers dropped; a `gl_FragDepth` redeclaration line is removed (GLSL 3.30 has it as a built-in) |
| `image2D` / `image3D` / `imageBuffer` / ... | REJECTED | `#error NekoRender: image load/store types ...` |
| Tessellation qualifiers (`vertices`, `equal_spacing`, `fractional_even/odd`, `point_mode`, `isolines`, `quads`, `cw`, `ccw`) | REJECTED | `#error NekoRender: tessellation shaders are not supported on GL 3.3` |
| Geometry shaders (`GL_GEOMETRY_SHADER`, `layout(triangles) in`) | PASS | part of GL 3.3 / GLSL 330; not flagged by the translator |
| Comments containing the above keywords | PASS | scan runs on a comment-blanked copy |

## Direct State Access (4.5) and 4.2–4.5 helpers

Entry points are installed in the shim's `glXGetProcAddress` table. Dispatch
is **native-first**: when the installed Mesa driver exposes the real GL 4.5
entry point (Mesa 25.0.7 crocus on this target does, even inside a 3.3 Core
context), the shim calls it directly and never touches the classic lowering.
The classic GL 3.3 emulation described below is only a fallback for a driver
whose proc pointer is null. Buffer/texture metadata shadows are still updated
so queries and the API surface stay consistent.

### Buffers

| Functions | Status |
| --- | --- |
| `glCreateBuffers`, `glNamedBufferData`, `glNamedBufferStorage`, `glNamedBufferSubData`, `glGetNamedBufferSubData`, `glGetNamedBufferParameteriv`, `glGetNamedBufferParameteri64v` | NATIVE via driver GL 4.5 proc (fallback: classic 3.3 lowering over `glBufferData`/`glBufferSubData`) |
| `glMapNamedBuffer`, `glMapNamedBufferRange`, `glUnmapNamedBuffer`, `glFlushMappedNamedBufferRange` | NATIVE (real persistent/coherent/flush-explicit mapping when the driver proc exists; fallback strips persistent/coherent bits and uses synchronous `glMapBufferRange`) |
| `glCopyNamedBufferSubData` | NATIVE (fallback: classic bind + `glCopyBufferSubData`) |
| `glBufferStorage` (classic), `glClearBufferData`, `glClearBufferSubData` | NATIVE (fallback: CPU pattern fill + `glBufferSubData`) |
| `glBindBufferBase`, `glBindBufferRange`, `glBindBuffersBase`, `glBindBuffersRange` | NATIVE (fallback: loop over 3.3 `glBindBufferBase/Range`) |

### Textures

| Functions | Status |
| --- | --- |
| `glCreateTextures` | NATIVE (fallback: `glGenTextures`) |
| `glTextureStorage1D`, `glTextureStorage2D`, `glTextureStorage3D`, `glTextureStorage2DMultisample` | NATIVE (fallback: `glTexStorage*`/`glTexImage*`) |
| `glTextureSubImage1D`, `glTextureSubImage2D`, `glTextureSubImage3D` | NATIVE (fallback: bind target + `glTexSubImage*`) |
| `glTextureParameteri/f/iv/fv/Iiv/Iuiv` | NATIVE (fallback: bind target + `glTexParameter*`) |
| `glGetTextureLevelParameteriv`, `glGetTextureParameteriv`, `glGetTextureImage` | NATIVE (fallback: classic bind + get; cube/cube-array `glGetTextureImage` always uses face-0 classic read because Mesa rejects cube targets) |
| `glGetTextureSubImage` | NATIVE (fallback: full-level read + CPU crop; 1D/2D/3D/array/cube) |
| `glCopyImageSubData` | NATIVE (fallback: CPU read/upload for RE/RGBA8/SRGB8_ALPHA8/RGBA32F/RGBA16F to 2D/3D/array/cube-face) |
| `glBindTextureUnit`, `glBindTextures` | NATIVE (fallback: bind through tracked target with save/restore) |
| `glGenerateTextureMipmap` | NATIVE (fallback: bind target + `glGenerateMipmap`) |
| `glClearTexImage`, `glClearTexSubImage` | NATIVE (fallback: temporary upload through a bound texture; 2D/3D/array layers) |
| `glTexStorage*` / target coverage | **Tracked per texture** from `glCreateTextures`/`glDeleteTextures`: 1D, 2D (default), 3D, 1D/2D array, rectangle, cube map, cube map array, 2D multisample/array |
| `glBindImageTextures` | REJECTED (logs "not supported on GL 3.3") |
| `glTextureView` | NATIVE via driver proc when present (same-format/sRGB/array-layer views work; the view name must be targetless, i.e. from `glGenTextures` — Mesa rejects `glCreateTextures` names; driver does not advertise `GL_ARB_texture_view`); fallback logs rejection |
| `glTextureBarrier` | NATIVE via driver proc when present; no-op fallback |

### Vertex arrays

| Functions | Status |
| --- | --- |
| `glCreateVertexArrays`, `glDeleteVertexArrays` | NATIVE (fallback: `glGenVertexArrays`/`glDeleteVertexArrays`) |
| `glVertexArrayAttribFormat`, `glVertexArrayAttribIFormat`, `glVertexArrayAttribLFormat` | NATIVE (fallback: per-VAO state table → classic vertex attrib pointers) |
| `glVertexArrayAttribBinding`, `glVertexArrayBindingDivisor`, `glEnableVertexArrayAttrib`, `glDisableVertexArrayAttrib` | NATIVE (fallback: emulated) |
| `glVertexArrayVertexBuffer`, `glVertexArrayVertexBuffers`, `glVertexArrayElementBuffer` | NATIVE (fallback: emulated) |
| `glVertexArrayAttribDivisor` | EMULATED via state table (no driver proc) |

### Framebuffers / renderbuffers

| Functions | Status |
| --- | --- |
| `glCreateFramebuffers`, `glNamedFramebufferTexture`, `glNamedFramebufferTextureLayer`, `glNamedFramebufferRenderbuffer` | NATIVE (fallback: bind + classic framebuffer calls) |
| `glNamedFramebufferDrawBuffer`, `glNamedFramebufferDrawBuffers`, `glNamedFramebufferReadBuffer` | NATIVE (fallback: emulated) |
| `glNamedFramebufferParameteri`, `glGetNamedFramebufferParameteriv`, `glGetNamedFramebufferAttachmentParameteriv` | NATIVE when the driver exposes `GL_ARB_framebuffer_no_attachments` / native GL 4.3+; `GL_FRAMEBUFFER_DEFAULT_{WIDTH,HEIGHT,LAYERS,SAMPLES,FIXED_SAMPLE_LOCATIONS}` otherwise use shim shadow state so they round-trip on crocus 3.3 (driver rejects the native call). Attachment-less FBO rendering still needs real driver support and is not emulated. `glGetNamedFramebufferAttachmentParameteriv` is NATIVE (fallback: bind + classic query) |
| `glFramebufferParameteri`, `glGetFramebufferParameteriv` (target-based) | EMULATED on drivers without `GL_ARB_framebuffer_no_attachments`: resolve the bound framebuffer and use the same `GL_FRAMEBUFFER_DEFAULT_*` shadow state; fixes wined3d's `GL_INVALID_ENUM in glFramebufferParameteri(pname=0x9310..0x9313)` |
| `glCheckNamedFramebufferStatus` | NATIVE (fallback: emulated) |
| `glClearNamedFramebufferfv/iv/uiv/fi` | NATIVE (fallback: emulated) |
| `glBlitNamedFramebuffer` | NATIVE (fallback: bind + `glBlitFramebuffer`) |

### Samplers

| Functions | Status |
| --- | --- |
| `glCreateSamplers` | NATIVE (fallback: `glGenSamplers`) |
| `glBindSampler`, `glBindSamplers` | NATIVE (fallback: loop over `glBindSampler`) |

## Not implemented (use classic GL 3.3 calls or expect failure)

- Extension advertising for `GL_ARB_texture_view` / image load/store stays
  off (Mesa 3.3 Core does not advertise them), even though Mesa's DSA/image
  proc pointers exist. `glBindImageTextures` is rejected.
- Sparse textures, bindless (NV/ARB_bindless_texture),
  `glDebugMessageCallback` extras are not implemented.
- Cube-map `glGetTextureImage` returns face 0 only (native Mesa rejects cube
  targets); `glGetTextureSubImage` / `glClearTexImage` / `glCopyImageSubData`
  use the native driver path including cube maps. `glCopyImageSubData` fallback
  supports a fixed format list.
- Compute, tessellation, writable SSBO, image load/store, `double`,
  `subroutine` shaders are rejected at compile time with `#error NekoRender`.
  Read-only SSBO blocks are mapped to uniform blocks as described above.
  Their API entry points (`glDispatchCompute`, `glDispatchComputeIndirect`,
  `glMemoryBarrier`, `glMemoryBarrierByRegion`, `glBindImageTexture`,
  `glShaderStorageBlockBinding`) are present as inert stubs that log a
  NekoRender rejection.
- Geometry shaders are plain GL 3.3 / GLSL 330 and pass through.
- Atomic counters on buffers are **not** emulated. Under spoof the shim
  reports the D3D11 minimum `8` for the three atomic-counter limits so
  wined3d keeps `ARB_shader_atomic_counters` and selects shader model 5; real
  atomic counter operations remain unsupported by crocus and shaders that use
  `atomic_uint`/atomic ops are not translated (they will fail to compile on
  GLSL 3.30). Indirect/multi-draw are available natively on Mesa 3.3 as
  extensions and the shim does not spoof or emulate them.
- `GL_ARB_shader_storage_buffer_object`, `GL_ARB_compute_shader`,
  `GL_ARB_shader_image_load_store`, `GL_ARB_tessellation_shader` are **not**
  advertised.

## d3d12 backend (Wine + vkd3d + lavapipe)

Not an OpenGL shim feature. `neko run --backend d3d12` sets
`VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json` so vkd3d runs on
lavapipe (software Vulkan on llvmpipe). Works for compatibility checks of
D3D12 apps, **not for frame rate**: the CPU does all rasterization.
`--backend wine-opengl` uses Wine's OpenGL (wined3d) path instead, which is
hardware-accelerated through the real GL 3.3 driver.

## Public shim API (`include/neko_gl45/neko_gl45.h`)

| Function | Returns |
| --- | --- |
| `neko_gl45_version()` | `"0.1.0"` |
| `neko_gl45_backend_info()` | `"OpenGL 4.5 subset translated to OpenGL 3.3 Core / GLSL 3.30 (NekoRender)"` |
| `neko_gl45_supports(feature)` | 1 for `dsa.buffers`, `dsa.textures`, `dsa.vao`, `dsa.framebuffers`, `dsa.samplers`, `glsl.450-subset`, `texture-storage-1d`, `texture-storage-2d`, `texture-storage-3d`, `dsa.texture-targets`, `clear-texture`, `texture-subimage`, `texture-copy`, `buffer-storage`, `multi-bind`; 0 otherwise |

See [LIMITATIONS.md](LIMITATIONS.md) for single-context/threading and libepoxy/Blender
caveats, and [WINED3D.md](WINED3D.md) for Wine rendering notes.
