# gl45est — OpenGL 4.5 sample / conformance program

`gl45est` is a standalone C program that asks for an **OpenGL 4.5 Core**
context and runs a self-checking 67-check tour of the GL 4.2–4.5 subset that
NekoRender's `libneko_gl45.so` translates onto real OpenGL 3.3 Core hardware.
It prints `ok: ...` per check, `GL45EST PASS: 67 checks` on success, and exits
non-zero if any check fails.

It is a **hardware-only** test: it requires a renderer string containing
`HD Graphics 3000` and explicitly fails on `llvmpipe`, `softpipe`, `swrast`
and `lavapipe`. It never sets `LIBGL_ALWAYS_SOFTWARE`.

## What it exercises

1. Context/version reporting: translated GL `4.5`, GLSL `4.50`, extension list
   advertising `GL_ARB_direct_state_access` + `GL_ARB_texture_storage`, real
   Intel HD Graphics 3000 renderer, and spoofed atomic-counter limits
   (`>= 8`, needed for wined3d shader model 5).
2. GLSL 450 vertex/fragment shaders with two `layout(binding = N)` UBOs and a
   sampler binding (binding remap in the shim).
3. DSA geometry: `glCreateBuffers`, `glNamedBufferStorage`, DSA VAO/EBO,
   immutable storage and size queries.
4. DSA texture + sampler object: `glCreateTextures`, `glTextureStorage2D`,
   `glTextureSubImage2D`, `glBindTextureUnit`, `glCreateSamplers`,
   `glBindSampler`, `glBindSamplers`.
5. Two UBO binding points via `glBindBuffersRange` (256-byte-aligned range
   offsets, matching `GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT`).
6. DSA framebuffer, full-screen indexed draw, then pixel readback verifying
   all four texture quadrants are tinted by the second UBO.
7. `glGetTextureSubImage` crop, `glTextureView` (targetless `glGenTextures`
   name), `glBlitNamedFramebuffer` scale + `glClearNamedFramebufferfv`.
8. `glClearTexImage` / `glClearTexSubImage`, 2D copy and 3D-layer-1 → 2D
   `glCopyImageSubData`.
9. 1D texture storage, subimage/get round-trip, mip level query, parameter
   entry points (`glTextureParameter{f,iv,fv,Iiv,Iuiv}`).
10. 2D array texture, multisample DSA texture + resolve blit, named
    depth/stencil renderbuffer + `glClearNamedFramebufferfi`.
11. Integer color targets (`RGBA8I`, `RGBA8UI`) cleared with
    `glClearNamedFramebufferiv/uiv` and read back.
12. DSA buffer mapping/copy/clear/bind: persistent map, flush-explicit,
    map offset/length queries, `glCopyNamedBufferSubData`,
    `glClearBufferData/SubData`, `glBindBuffersBase`, `glBindBufferBase`,
    `glBindBufferRange` (transform-feedback index 2).
13. `glVertexArrayVertexBuffers`, `glVertexArrayAttribIFormat` / flat integer
    vertex shader, `glVertexArrayAttribLFormat`, divisor and disable calls.
14. Explicit rejection checks: compute, writable SSBO, image load/store,
    tessellation, `double` and `subroutine` shaders fail at compile time with
    a NekoRender error; compute/image/SSBO dispatch entry points are inert
    stubs without GL errors.
15. `glBindTextures` consecutive binding and final `GL_NO_ERROR` check.

## Build and run

From anywhere:

```sh
gl45est/build.sh          # -> build/tests/gl45est
gl45est/run.sh            # runs through `neko run --backend gl45`
```

`run.sh` uses `NEKO_RENDER_PREFIX=build build/bin/neko run --backend gl45`,
i.e. the `LD_PRELOAD` shim on the real Mesa crocus driver. Running the binary
directly without the shim on HD 3000 will fail context creation because the
real hardware only offers GL 3.3.

## Honest notes on this hardware (Mesa 25.0.7 crocus, HD 3000)

- The shim's "4.5" is a translated surface over real GL 3.3 Core. Native Mesa
  on a 3.3 context implements much of the DSA API, `glClearTex*`,
  `glCopyImageSubData`, `glGetTextureSubImage` and `glTextureView`, but not
  `GL_ARB_framebuffer_no_attachments`. `glNamedFramebufferParameteri` /
  `glGetNamedFramebufferParameteriv` for `GL_FRAMEBUFFER_DEFAULT_*` therefore
  use the shim's shadow state on this driver: values round-trip, while actual
  attachment-less framebuffer rendering is still not available on 3.3
  hardware.
- `glTextureView` requires the view texture name to come from `glGenTextures`
  (targetless); Mesa rejects names created by `glCreateTextures` on this
  driver.
- Uniform buffer ranges must respect `GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT`, and
  `glBindBufferRange` on `GL_TRANSFORM_FEEDBACK_BUFFER` is limited to the
  driver's `GL_MAX_TRANSFORM_FEEDBACK_BUFFERS` (4 on this machine), hence
  index 2 in the buffer-range check.
- Compute, tessellation, writable SSBO, image load/store, `double` and
  `subroutine` shaders are rejected by design; this sample tests that
  rejection rather than pretending those features work. Read-only SSBO blocks
  are lowered to uniform blocks. The atomic-counter limits are spoofed for
  wined3d compatibility, not because crocus supports real atomic counters.
- `glTextureView` is implemented natively when the driver proc works; there
  is no CPU-emulated fallback. The test uses the targetless-name path that
  works on crocus.

See [../docs/COMPAT.md](../docs/COMPAT.md) and
[../docs/LIMITATIONS.md](../docs/LIMITATIONS.md) for the supported subset and
limits.
