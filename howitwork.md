# how the cat works

So, you decided to dissect the cat.

NekoRender makes applications asking for OpenGL 4.5 run on ancient GPUs whose actual ceiling is OpenGL 3.3 Core / GLSL 330.

The primary victim is an Intel HD Graphics 3000 running Debian 13 with Mesa 25 crocus.

It's a translation layer. Not an emulator. Not a new GPU.

The cat has two organs:

- `libneko_gl45.so` — a C shim that sneaks into applications through `LD_PRELOAD`.
- `neko` — a static Go launcher that prepares the environment before releasing the cat.

No system Mesa, loader or kernel configuration is modified.

The cat lives in its own cardboard box.

---

## 1. cat anatomy

```
human
 └─ neko run [--profile P] [--backend B] -- app [args]
      ├─ sniff the profile
      ├─ choose a backend
      ├─ prepare the cardboard box
      │    LD_PRELOAD
      │    NEKO_GL45_*
      │    MESA_SHADER_CACHE_DIR
      │    __GL_SHADER_DISK_CACHE_PATH
      │    MESA_GLTHREAD
      │    vblank_mode
      │    LIBGL_ALWAYS_SOFTWARE
      │    WINEPREFIX
      │    VK_ICD_FILENAMES
      └─ exec(app)
           └─ GLX/GL calls
                └─ libneko_gl45.so (if enabled)
                     ├─ downgrade context
                     ├─ disguise version strings
                     ├─ translate shaders
                     ├─ dispatch API calls
                     └─ hiss at unsupported features
```

Environment variables are selected according to the backend and profile. Not everything is enabled at once.

Want the cat out?

```sh
neko rollback -- app
```

This removes the shim and NekoRender environment variables for that process.

---

## 2. sneaking into applications

`src/shim/shim.c`

The cat enters through `LD_PRELOAD`.

Real driver functions are resolved using `dlsym(RTLD_NEXT)` or the original `glXGetProcAddress`, then cached.

The cat intercepts:

- `glXGetProcAddress` / `glXGetProcAddressARB` — redirects supported functions to its own wrappers.
- `glXCreateContextAttribsARB` / `glXCreateContextAttribs` — handles context creation.
- `glGetString`, `glGetStringi`, `glGetIntegerv` — handles version and capability queries.
- `glShaderSource` — feeds shaders to the translator.
- `glAttachShader`, `glLinkProgram` — tracks and applies shader bindings.
- `glDeleteShader`, `glDeleteProgram` — cleans up after itself. Occasionally a civilized cat.

### cats that refuse to use the front door

Some libraries resolve OpenGL symbols directly through `dlsym`, bypassing ordinary symbol interposition.

Looking at you, libepoxy and Wine.

NekoRender provides a scoped `dlsym` bridge for these callers. Other symbol lookups pass through normally.

`RTLD_NEXT` resolution uses `dl_iterate_phdr` to identify the original caller rather than treating the shim as the caller.

### Steam enters the cardboard box

Steam's `gameoverlayrenderer.so` can appear after the shim in `LD_PRELOAD`.

The cat handles its `RTLD_NEXT` lookups and triggers the overlay's lazy resolver using an in-memory GNU-hash symbol lookup.

This keeps the overlay's `close` and `read` wrappers functional and avoids hanging the Steam Linux Runtime entry point.

### sleepy cat mode

```sh
NEKO_GL45_DISABLE=1
```

The shim becomes passive. Everything forwards to the real driver without translation or spoofing.

The cat is present but refuses to work.

---

## 3. pretending to be a younger GPU

When an application requests a context through `glXCreateContextAttribsARB`, the cat examines the requested version and profile.

Requests for OpenGL 3.3 or lower pass through normally.

For newer contexts, the cat tries:

```
requested context
       ↓
    3.3 Core
       ↓
3.3 Compatibility
       ↓
    3.2 Core
       ↓
 legacy attributes
```

When a downgrade succeeds, `g_spoof` becomes active.

Ordinary OpenGL 3.3 applications continue seeing the real driver unless spoofing is explicitly forced.

```sh
NEKO_GL45_FORCE_SPOOF=1
NEKO_GL45_VERBOSE=1
```

The first makes the cat wear its disguise regardless.

The second makes it meow about every attempt.

### the disguise

| query | cat's answer |
| --- | --- |
| `GL_VERSION` | `4.5 (Core Profile) NekoRender (GL 3.3 translated)` |
| `GL_SHADING_LANGUAGE_VERSION` | `4.50` |
| `GL_MAJOR_VERSION` | `4` |
| `GL_MINOR_VERSION` | `5` |
| `GL_RENDERER` | Real renderer |
| `GL_VENDOR` | Real vendor |

Extension queries combine the real driver extensions with the emulated subset, including:

- `GL_ARB_direct_state_access`
- `GL_ARB_texture_storage`
- `GL_ARB_clear_texture`

The extension list is deduplicated and kept consistent across `glGetString`, `glGetStringi` and `GL_NUM_EXTENSIONS`.

Atomic-counter limits report 8 for WineD3D feature-level selection.

The actual GPU does not have atomic counters. The cat is convincing WineD3D to select shader model 5, not manufacturing silicon.

---

## 4. feeding shaders to the cat

`src/shim/glsl.c`

Modern GLSL goes in. Older GLSL comes out.

Hopefully.

```
GLSL 450
   ↓
[ hungry cat ]
   ↓
GLSL 330
```

The translation happens inside `glShaderSource`, before the shader reaches the real driver.

### step 1 — remove irrelevant cat noises

Comments are blanked in a working copy so keywords inside comments don't accidentally trigger translation or rejection.

### step 2 — sniff for indigestible food

The cat checks for unsupported features:

- Compute shaders.
- Tessellation qualifiers.
- Writable SSBOs.
- Image load/store types.
- Double-precision GLSL types.
- Subroutines.

When encountered, the translator injects:

```glsl
#error NekoRender: ...
```

The cat would rather complain than silently draw nonsense.

### step 3 — make the shader older

```glsl
#version 450 core
```

becomes:

```glsl
#version 330 core
```

Versions already at 330 or below are left alone.

### step 4 — questionable dietary choices

Simple read-only SSBO blocks are lowered into uniform blocks.

The translator removes qualifiers such as:

```glsl
std430
readonly
restrict
```

Writable SSBOs are not accepted.

### step 5 — remember where things belong

Modern shaders can contain explicit bindings:

```glsl
layout(binding = 2) uniform sampler2D tex;
```

The cat removes the binding qualifier and remembers the binding separately.

Other supported layout qualifiers are preserved.

After linking, the recorded bindings are restored using:

```c
glUniform1i(...);
glUniformBlockBinding(...);
```

### step 6 — remove modern decorations

When translating newer shaders, the cat cleans up unsupported qualifiers such as `precise`, `depth_*`, and redeclarations of `gl_FragDepth`.

### shader lifetime

```
glShaderSource   → translate and remember
glAttachShader   → associate bindings with program
glLinkProgram    → link and restore bindings
glDeleteShader   → forget shader
glDeleteProgram  → forget program
```

Even cats need garbage collection.

---

## 5. teaching an old GPU new tricks

`src/shim/dsa.c`

Direct State Access and selected GL 4.2–4.5 entry points are dispatched through the shim's function table.

The cat follows one principle:

**If the driver can already do it, let the driver do it.**

This is called native-first dispatch.

```
application requests modern GL function
                 ↓
       real function available?
           /             \
         yes              no
          ↓                ↓
    native call      GL 3.3 fallback
                           ↓
                    save old binding
                    bind target object
                    perform operation
                    restore binding
```

Mesa crocus exposes some newer entry points even inside a 3.3 Core context.

No reason to make the cat do unnecessary work.

### buffers

The cat handles buffer creation, storage, uploads, mapping, flushing, queries, copying, clearing and multi-bind operations.

Some examples:

- `glMapNamedBuffer*`
- `glUnmapNamedBuffer`
- `glCopyNamedBufferSubData`
- `glClearBufferData`
- `glClearBufferSubData`
- `glBindBufferBase`
- `glBindBufferRange`

### textures

Texture handling includes creation, storage, uploads, parameters, queries, readback, mipmaps, copying and clearing.

Some examples:

- `glGetTextureImage`
- `glGetTextureSubImage`
- `glBindTextureUnit`
- `glBindTextures`
- `glClearTexImage`
- `glClearTexSubImage`
- `glCopyImageSubData`
- `glTextureView`
- `glTextureBarrier`

Texture targets are tracked so fallback operations know which target to bind.

The cat remembers which bowl belongs to which texture.

### vertex arrays

Creation, deletion, attribute formats, bindings, divisors, vertex buffers, element buffers and attribute enable/disable operations.

### framebuffers and renderbuffers

Creation, named attachments, draw buffers, status queries, clearing and blitting.

Shadow state is maintained for `GL_FRAMEBUFFER_DEFAULT_*` parameters.

### samplers

Creation, deletion, parameters and binding.

### state management

State tables are currently process-global and assume a single context.

Thread safety?

The cat has not evolved that far yet.

---

## 6. operating the cat

`tools/neko/`

The launcher is written in Go and built with:

```sh
CGO_ENABLED=0
```

It searches for the shim in:

```
/opt/nekosdk/lib
~/.local/share/nekosdk/lib
the build tree
```

Or wherever `NEKO_RENDER_PREFIX` tells it to look.

### cat commands

| command | what happens |
| --- | --- |
| `neko run` | Prepare the environment and execute an application |
| `neko bench` | Make the cat run around and measure it |
| `neko doctor` | Check whether the cat is sick |
| `neko profiles` | Inspect available catnip |
| `neko shader-cache clean` | Clean the litter box |
| `neko rollback` | Remove the cat from the process environment |
| `neko wrap` | Put the cat inside another launcher |
| `neko version` | Ask the cat its age |

Use `--dry-run` to inspect the generated environment without executing the application.

```sh
neko run --backend gl45 --dry-run -- ./app
```

### Steam and Proton

The launcher also supports wrapper mode:

```sh
neko wrap ...
neko VAR=VALUE ... %command%
```

Wrapper mode applies profiles and extra environment variables while preserving unrelated preload libraries.

It leaves Wine and `WINEPREFIX` alone.

The cat knows when something isn't its business.

---

## 7. different flavours of catnip

Profiles control the backend and environment settings, including:

- `vblank_mode`
- `mesa_glthread`
- Shader cache size.
- Version spoofing.
- `lp_threads`.
- Wine renderer selection.

Available flavours:

| profile | catnip |
| --- | --- |
| `faithful` | faithful catnip |
| `balanced` | balanced catnip |
| `performance` | default catnip |
| `extreme` | extreme catnip |
| `workstation` | professional-looking catnip |

Custom profiles are merged with built-in defaults from:

```
share/neko/profiles/<name>.ini
```

Or through `NEKO_RENDER_PROFILES`.

---

## 8. different cats for different problems

### `opengl` / `native`

Native OpenGL. No shim.

The GPU does whatever it normally does.

### `gl45`

Preloads `libneko_gl45.so`.

This is where the actual OpenGL translation happens.

### `llvmpipe`

```sh
LIBGL_ALWAYS_SOFTWARE=1
```

Mesa software rendering.

Your CPU becomes the GPU.

Your GPU gets a holiday.

### `wine-opengl`

An isolated Wine prefix using WineD3D/OpenGL.

This backend strips the NekoRender shim.

### `d3d12`

Wine + vkd3d + lavapipe.

Software-only compatibility.

If you're expecting glorious gaming performance from Sandy Bridge software rendering, congratulations on your optimism.

### `auto`

Blender goes to `llvmpipe`.

Everything else follows the selected profile's backend.

### shader cache

NekoRender keeps its shader cache under:

```
$XDG_CACHE_HOME/nekorender/shaders
```

The normal Mesa cache is left alone.

Separate litter boxes.

---

## 9. poke the cat

For curious creatures who want to run tests themselves:

```sh
./build.sh build
./tests/run-tests.sh

gl45est/run.sh

tests/wine-smoke.sh /path/to/app.exe
tests/nekosdk-integration.sh
```

The test directory covers context creation, shader translation, DSA operations, launcher behaviour, cache isolation and unsupported-feature rejection.

`gl45est` refuses software rasterizers.

No sneaking a CPU into a GPU test.

An X display is required:

```sh
DISPLAY=:0
```

---

## 10. assembling the cat

```sh
./build.sh build
./build.sh test
./build.sh dist
```

The build produces the shim, launcher, benchmark utility and test binaries.

The C portion uses GCC with:

```sh
-march=sandybridge
-mtune=sandybridge
-O3
```

No `-ffast-math`.

Optional experimental catnip:

```sh
--lto
--pgo-gen
--pgo-use
```

Meson/Ninja support exists too, if that's your kind of cat litter.

### putting the cat somewhere

```sh
./install.sh
sudo ./install.sh --system
```

User-local installation:

```
~/.local/share/nekosdk
~/.local/bin/neko
```

System-wide installation:

```
/opt/nekosdk
/usr/local/bin/neko
```

Custom prefixes and `--uninstall` are supported.

### putting the cat in a Debian box

```sh
./build.sh dist
```

Produces:

```
dist/nekorender_0.1.0_amd64.deb
```

The package builder doesn't need root.

Package installation scripts only manage the optional launcher symlink outside the installation prefix.

### removing the cat

```sh
neko rollback -- app
neko run --backend opengl -- app
NEKO_GL45_DISABLE=1
```

Or uninstall the package.

No system Mesa files need to be restored.

The cat was never living there.

---

## 11. honest cat limits

no.

---

## 12. frequently asked meows

**Will this turn my HD 3000 into an RTX 5090?**

no.

**When will it be production-ready?**
 eh, until my hd3000 work like rtx6000 pro blackwell
**Why C and Go?**

yes

**Why does this exist?**

Because buying a new GPU was apparently too reasonable.

**meow?**

meow.

(ΦωΦ) gimme fish