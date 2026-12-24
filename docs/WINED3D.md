# WineD3D / Wine on Intel HD 3000 (research notes)

Scope: running Windows D3D9/10/11/12 applications through Wine + NekoRender
on Debian 13 / HD 3000 (GL 3.3 Core, no hardware Vulkan). Target example cited
by the project: BloodStrike (a Windows D3D game). No anti-cheat bypass or DRM
work is in scope; if a game requires kernel anti-cheat or refuses Wine, it is
out of scope.

## How Wine renders Direct3D on this machine (Wine 10.0 / Proton Experimental Wine 11.0)

| API | Path | Status on HD 3000 |
| --- | --- | --- |
| D3D9 | wined3d → OpenGL 3.3 / GLSL 330 | Hardware-accelerated via Mesa crocus; best candidate |
| D3D10 / D3D11 | wined3d → OpenGL (feature-level capped by GL 3.3 + extensions) | Runs many titles; some FL11_0/SM5 features require extensions or fallback; expect gaps |
| D3D12 | vkd3d-proton/vkd3d → Vulkan | Only lavapipe (software) on this machine → compatibility only, not playable FPS |
| DXGI / D3D12 on real GPU | needs hardware Vulkan | unavailable on Sandy Bridge |

- Wine's default renderer for D3D is wined3d over OpenGL. `WINEDLLOVERRIDES`
  can select builtin `d3d9/d3d11/dxgi`; `wine-opengl` backend in `neko` sets
  `WINEPREFIX` under `~/.local/state/nekorender/wineprefix` (or
  `$XDG_STATE_HOME/nekorender/wineprefix` when that variable is set) and
  `WINEFSYNC=1`, with `WINEDEBUG=-all` unless `--verbose`.
- On this GPU, GL 3.3 Core is enough for wined3d D3D9 shader model 3 and a
  good subset of D3D11 feature level 10/11; missing GL 4.x features cause
  wined3d to log fallbacks or fail specific shaders. There is no way for
  NekoRender's 4.5 translation shim to add real shader features wined3d
  needs beyond what the shim emulates (DSA, texture storage, subimage/copy,
  buffer storage metadata; no compute/tessellation/writable SSBO/images, and
  no real atomic-counter operations).
- `neko run --backend wine-opengl -- game.exe` sets the isolated prefix and
  launches `wine game.exe`. The NekoRender GL 4.5 shim is **not** preloaded
  for the `wine-opengl`/`d3d12` backends (they strip it), so those runs
  exercise Wine/wined3d on the real GPU without the translation layer.
- Wrapper mode with `--backend gl45` (for example
  `neko --backend gl45 PROTON_USE_WINED3D=1 %command%`) **does** preload
  `libneko_gl45.so` into the Steam Linux Runtime → Proton chain. Wine's
  `winex11.drv` dlopens `libGL.so.1` and dlsyms GL/GLX into its own dispatch
  table; the shim's scoped `dlsym` bridge routes GL/GLX lookups from
  `winex11`/`wine/opengl32` callers through the shim, so wined3d's OpenGL
  calls are translated. That path was verified with BloodStrike (below):
  wined3d logs `Shader model 5.` and creates a D3D11 device on the HD 3000.
  The shim still does not provide real compute/tessellation/writable SSBO/
  image/atomic-counter functionality; see the caveats in the BloodStrike
  section.
- Performance expectations: HD 3000 is fill-rate bound (see
  [BENCHMARKS.md](BENCHMARKS.md): 1920×1080 is ~2× slower than 1280×720).
  For real games on this machine, run at 1280×720 or lower, `performance`
  profile (`vblank_mode=0`, `mesa_glthread=true`), and expect CPU-bound
  results on the 2C/4T i5-2520M. The `extreme` profile's `lp_threads=4` only
  affects llvmpipe/lavapipe software paths, not crocus.
- D3D12 via `--backend d3d12` forces `VK_ICD_FILENAMES=lvp_icd.json`
  (lavapipe). It exists to prove compatibility/run tests, not for FPS.

## Verification status (honest)

Verified end-to-end on 2026-12-24 through the launcher in the isolated
NekoRender wineprefix (`neko run --profile performance --backend
wine-opengl -- <exe>`, Wine 10.0):

| test app | API path | observed result |
| --- | --- | --- |
| Plants vs. Zombies (PopCap) | ddraw + d3d8 → wined3d → native OpenGL 3.3 | boots to the "CLICK TO START!" main menu, 800×600 window, rendered correctly |
| Bejeweled Twist 1.0 (PopCap) | ddraw + d3d8 → wined3d → native OpenGL 3.3 | boots to the new-user/title screen, 800×600 window, rendered correctly |
| Plant Girls vs. Zombies HD 1.4.3 (MonoGame DesktopGL / .NET) | native OpenGL through SDL2 under Wine (not wined3d) | boots to its loading/title window, rendered |

- **Scope of these checks**: launcher wiring, isolated prefix, Wine/wined3d
  and native OpenGL presentation. None of them loads `libneko_gl45.so`, so
  they do not validate the GL 4.5→3.3 translation shim; the shim is covered
  by the conformance test and NekoSDK byte-identical `gl45` screenshots in
  `tests/run-tests.sh`.
- wined3d trace for the D3D8 titles shows `GL_RENDERER: "Mesa Intel(R) HD
  Graphics 3000 (SNB GT2)"`, `GL_VERSION: "3.3 (Core Profile) Mesa
  25.0.7-2+deb13u1"`. wined3d first asks for an OpenGL 4.4 context, gets
  `wglCreateContextAttribsARB` error 0x578 on HD 3000, logs "Couldn't create
  an OpenGL 4.4 context, trying fallback to a lower version", falls back to
  the real 3.3 Core context and continues. That warning is expected on this
  GPU, not a failure.
- These are boot + window + first-frame checks (title/menu/loading screens).
  Full gameplay sessions and FPS were not measured. Expect fill-rate/CPU
  limits from [BENCHMARKS.md](BENCHMARKS.md); 720p or lower is recommended.
- Opt-in smoke script: `tests/wine-smoke.sh /path/to/app.exe [wait-seconds]
  [title-substring]` (or `NEKO_WINE_TEST_EXE=...`). It runs the exe through
  `neko run --backend wine-opengl`, passes when an X11 window owned by the exe
  is mapped and viewable, saves a screenshot under `build/wine-smoke/` when
  xwd+ffmpeg exist, then stops the run. Exit 0 = pass, 1 = fail, 77 = skip
  (no exe/wine/X11). It is not part of `tests/run-tests.sh` because it needs
  a legal third-party `.exe`.
- Display mode caveat: wined3d can switch the X RandR mode to the game's
  resolution (e.g. 800×600) and leave it there after the game exits. Restore
  the original mode with `xrandr --output <output> --mode 1366x768` (the
  target panel's native mode). `tests/wine-smoke.sh` records the current
  output mode before launching and restores it on exit.
- Stale wineserver caveat: if a prefix's wineserver/explorer from an older
  session is left behind, a launch can fail before rendering with
  `err:system:lock_display_devices Failed to read display config`,
  `wined3d_adapter_init Initialised 0 outputs`, `ddraw_init Failed to get the
  default wined3d output` and a DirectDrawCreateEx error dialog. Killing the
  stale prefix processes (`WINEPREFIX=<prefix> wineserver -k`, or `kill` the
  leftover services/explorer pids) and relaunching fixed it in testing; the
  next launch re-created the prefix services and rendered normally.

### Steam/Proton wrapper mode (`neko ... %command%`)

For games launched from the Steam client, `neko` also works as a thin
environment wrapper in front of Steam's own command line. Steam replaces
`%command%` with the full launcher chain (Steam Linux Runtime → Proton →
game), so the launch option is:

```
neko PROTON_USE_WINED3D=1 %command%
```

(use an absolute path such as `/opt/nekosdk/bin/neko` if `neko` is not in
`PATH`). Equivalent explicit form: `neko wrap PROTON_USE_WINED3D=1 --
<cmd...>`.

To run wined3d **through the GL 4.5→3.3 shim** instead of plain GL 3.3, add
`--backend gl45`:

```
neko --backend gl45 PROTON_USE_WINED3D=1 %command%
```

What wrapper mode does:

- Applies the selected profile environment (default `performance`:
  `vblank_mode=0`, `mesa_glthread=true`, shader cache under
  `$XDG_CACHE_HOME/nekorender/shaders`), plus any leading `VAR=VALUE`
  arguments as extra env.
- Then `exec`s the command unchanged. It does **not** create a wineprefix,
  set `WINEPREFIX`, prepend `wine`, or set `WINEDEBUG`; Steam/Proton manages
  its own prefix.
- Default wrapper backend is `opengl` (environment only, no shim).
  `--backend gl45` preloads `libneko_gl45.so`; `wine-opengl`/`d3d12` are
  rejected in wrapper mode. Only the shim is stripped from a caller's
  `LD_PRELOAD`; other entries (e.g. Steam's `gameoverlayrenderer.so`) are
  preserved.
- The `%command%` token must be present in the Steam launch option. Without
  it Steam appends the text as an argument to the game instead of expanding
  the launch chain; a bare `PROTON_USE_WINED3D=1` in the launch option box is
  passed to the game as an argument, not set as an environment variable.
- Editing `localconfig.vdf` while Steam is running has no effect: Steam keeps
  its config in memory and rewrites the file. Shut Steam down, edit, then
  start it again.

### BloodStrike (Steam appid 3199170) — title screen verified through shim + wined3d

Tested 2026-12-24. The title is a 64-bit Messiah-engine game bundling
`steam_api64.dll` and NetEase UniSDK DLLs (`NtUniSdkSteam.dll`, `pharos.dll`,
`NtUniSdkPharos.dll`, `NtUniSdkNgBillingAssistant.dll`, …). Its executable
imports D3D11/DXGI and contains D3D12 device/encoder code paths. No kernel
anti-cheat driver was found in the shipped files.

1. Direct through `neko run --profile performance --backend wine-opengl --
   BloodStrike.exe` (and via the top-level `launcher.exe`, which just spawns
   `Engine/Binaries/Win64/BloodStrike.exe` and exits):

   - Wine/wined3d initialises normally (requests GL 4.4, falls back to the
     real GL 3.3 Core context). The engine creates a 1016×734 Win32 window
     and writes `LocalData/Splash.bmp`, but the window never becomes
     mapped/viewable. A `+seh,+loaddll` trace shows
     `[S_API] SteamAPI_Init(): Could not determine Steam client install
     directory.` — NekoRender's isolated `wine-opengl` prefix has no Steam
     client, so the game stalls in startup. No frame reached.

2. Through the Steam client with the wrapper launch option
   `<abs-path>/neko PROTON_USE_WINED3D=1 %command%` (wrapper default backend
   `opengl`, no shim): the wrapper env reached the game inside Proton,
   Proton loaded its bundled `wined3d.dll` / `d3d11.dll`, and the game showed
   the error dialog "Please update your graphics driver on the official
   website ... not supported". Proton's log shows `D3D11CreateDevice`
   requesting feature levels 12_1, 12_0, 11_1, 11_0 and wined3d answering
   `None of the requested D3D feature levels is supported on this GPU with the
   current shader backend` (`Feature level 0xa100`, i.e. 10_1). On a plain
   GL 3.3 context wined3d only reaches shader model 4. For comparison, the
   pre-existing launch option `PROTON_USE_WINED3D=1` without `%command%` was
   passed as a game argument, so Proton used its default DXVK path on
   lavapipe software Vulkan and rendered a 655×728 splash/login panel
   (`BloodStrike NotLoggedInYet`). That was DXVK+lavapipe, not wined3d and
   not NekoRender.

3. **Verified through the GL 4.5 shim + wined3d on real HD 3000 hardware**
   (Mesa crocus, no lavapipe/llvmpipe). Proton Experimental was Wine 11.0
   (`experimental-11.0-20261221-x86_64`). The installed Proton chain was
   invoked directly with the same chain Steam builds for the launch option
   `neko --backend gl45 PROTON_USE_WINED3D=1 %command%`:
   `neko --backend gl45 PROTON_USE_WINED3D=1 -- .../SteamLinuxRuntime_4/
   _v2-entry-point --verb=waitforexitandrun -- ".../Proton - Experimental/
   proton" waitforexitandrun ".../launcher.exe"` with
   `STEAM_COMPAT_DATA_PATH`, `STEAM_COMPAT_CLIENT_INSTALL_PATH`,
   `SteamAppId=3199170`, `SteamGameId=3199170`, `SteamClientLaunch=1` and
   `PROTON_LOG=1`. `localconfig.vdf` was not edited while Steam was running
   and no Steam credentials were touched. Three shim changes made wined3d
   reach a D3D11 device on this GPU:

   - **Wine `dlsym` bridge** (`src/shim/shim.c`): `winex11.drv` dlopens
     `libGL.so.1` and dlsyms GL/GLX entry points into its own dispatch table,
     bypassing `LD_PRELOAD`. The shim's `dlsym` interposer now routes GL/GLX
     lookups from `winex11`/`wine/opengl32` callers through the shim's
     exported symbols, so wined3d's OpenGL calls actually go through
     `libneko_gl45.so`.
   - **Atomic counter limit spoof** (`glGetIntegerv`): on real crocus the
     queries for `GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS`,
     `GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS` and
     `GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS` raise `GL_INVALID_ENUM`; wined3d
     then logs `Disabling ARB_shader_atomic_counters.` and stays at shader
     model 4. Under spoof the shim now reports the D3D11 minimum of 8 for
     those three limits (matching wined3d's `MAX_UNORDERED_ACCESS_VIEWS`), so
     wined3d keeps the extension, logs `Shader model 5.`, selects feature
     level 11_1 and creates the D3D11 device. This is a compatibility spoof
     in the same spoof mode as the GL 4.5 version/extension surface: crocus
     does **not** implement real atomic counters, and NekoRender does not
     emulate them.
   - **GLSL `precise` strip + framebuffer parameter fallback**: SM5 shaders
     from wined3d use the GLSL 4.00 `precise` qualifier
     (`precise vec4 tmp_precise[2];`), which is invalid in GLSL 3.30; the
     shim strips `precise` while rewriting >330 shaders. The target-based
     `glFramebufferParameteri` / `glGetFramebufferParameteriv` calls now use
     the shim's `GL_FRAMEBUFFER_DEFAULT_*` shadow state too, removing
     `GL_INVALID_ENUM in glFramebufferParameteri(pname=0x9310..0x9313)`.

   Observed result: window `BloodStrike` / `BloodStrike NK-47` (655×728 at
   root (693,22)), 70–95 % CPU, ~0.86–1.06 GB RSS, stable for >100 s with no
   shader compile/link errors. The title screen renders on hardware ("ENTER
   GAME" artwork), the Version Update Notice popup renders, synthetic XTest
   mouse clicks are received (closing the popup, pressing ENTER GAME), and
   ENTER GAME moves to a black loading screen with a spinner. Remaining log
   messages are non-fatal fixmes (`wglSetPixelFormatWINE failed`,
   `Unimplemented swap effect 0x2`, missing `webview_support_helper.dll`,
   `winebth`, `mshtml:on_stop_nsrequest`, `uiautomation`).

   **Not verified:** reaching login/lobby or entering a match (the loading
   screen was observed for ~70 s without reaching a lobby in these test
   windows), FPS in game, and long sessions. The shim still rejects compute,
   tessellation, writable SSBO and image shaders, and atomic-counter shaders
   are not translated, so if the game needs those in a match it will fail at
   compile time. HD 3000 in-match performance is unknown. No anti-cheat,
   DRM or driver-check bypass was attempted, and the Steam client's own
   launch option was not modified during these tests.

   Note: `localconfig.vdf` for 3199170 now contains the correct launch
   option `neko --backend gl45 PROTON_USE_WINED3D=1 %command%` (confirmed in
   `gameprocess_log.txt` and used by the launch below). It was not edited
   while Steam was running.

4. **Launched from the Steam client UI (Play / `steam -applaunch 3199170`)**
   — verified 2026-12-24: window `nyannyan BloodStrike NotLoggedInYet`
   (435×728 at root (468,22)) appeared ~76 s after `steam -applaunch
   3199170`, `BloodStrike.exe` ran at ~31 % CPU / ~780 MB RSS, and the
   splash screen (BLOODSTRIKE logo + "Loading the game..." bar) rendered on
   HD 3000 hardware. The game was then stopped (process groups +
   `wineserver -k`) and the display verified back at 1366x768 @ 60.07 Hz on
   LVDS-1 with no game window or Wine process left.

   Root cause of the earlier Steam Play hang (shim + overlay `LD_PRELOAD`
   conflict) and fix in `src/shim/shim.c`:

   - Steam puts `steamrt64/gameoverlayrenderer.so` into `LD_PRELOAD` after
     the shim. That overlay also exports unversioned `dlsym`, `dlopen`,
     `close`, `read`, `open`, … and relies on its own `dlsym` wrapper having
     run once to lazily resolve the real libc functions (via `dlvsym`)
     before its `close`/`read` wrappers work.
   - With the shim before the overlay, the overlay's PLT calls to `dlsym`
     bound to the shim's `dlsym`, so the overlay's lazy resolver never ran:
     its `close()` returned 0 without closing the fd. `dash` in
     `SteamLinuxRuntime_4/_v2-entry-point` then hung forever in command
     substitution `me="$(readlink -f "$0")"` (parent stuck in `pipe_read`,
     child zombie), so Play never reached Proton.
   - In addition, glibc resolves `dlsym(RTLD_NEXT, sym)` relative to the
     caller of `dlsym`; with the shim interposed, `RTLD_NEXT` lookups from
     other libraries started after the shim instead of after their own
     object (e.g. overlay's `dlsym(RTLD_NEXT, "dlopen")` got the overlay's
     own wrapper, not libc). The shim now walks `dl_iterate_phdr` from the
     original caller object onward (matching `dlpi_addr` against
     `dladdr(__builtin_return_address(0))`) and looks up the symbol in each
     following object through libc's versioned `dlopen`/`dlclose`/`dlsym`
     obtained with `dlvsym` (GLIBC_2.34 / 2.2.5), so overlay, GLVND and
     others get the correct libc or later-object symbol.
   - To trigger the overlay's lazy init without re-entering `dlopen` (which
     crashed when called from the shim during overlay startup), the shim
     parses the already-mapped overlay ELF (`dl_iterate_phdr` → PT_DYNAMIC;
     `DT_SYMTAB`/`DT_STRTAB`/`DT_GNU_HASH`, whose pointers glibc has already
     relocated in place), looks up the overlay's own `dlsym` export with a
     GNU hash lookup, and calls it once with `(RTLD_NEXT, "close")` (guarded
     by a busy flag). The overlay then resolves its real `dlsym`/`close`
     pointers and its `close` wrapper actually closes fds.
   - Verified in isolation: `LD_PRELOAD="shim:overlay" /bin/sh -c 'x=$(echo
     hi)'` and `_v2-entry-point` `readlink -f "$0"` now complete (previously
     hung); `close()` under `shim:overlay` leaves `fcntl(fd, F_GETFD) == -1`;
     `dlsym(RTLD_NEXT, "dlopen"/"read")` from main returns libc;
     `glxinfo -B` still reports `4.5 (Core Profile) NekoRender (GL 3.3
     translated)`; `gl45est` 67 checks PASS; `tests/run-tests.sh` = 48
     passed, 0 failed, 0 skipped. The `pv-adverb` command line shows
     `--ld-preload=.../libneko_gl45.so` before
     `--ld-preload=.../gameoverlayrenderer.so`.

Not verified / out of scope:

- Full play-through of any game, FPS numbers, or long-session stability.
- BloodStrike beyond its title screen, Notice popup, splash/loading screen:
  login/lobby, entering a match, in-game FPS and longer sessions are still
  not verified.
- D3D9/D3D11 3D titles other than the BloodStrike title/UI/loading checks
  and D3D12/vkd3d (D3D12 remains lavapipe software-only; see above).
- Japanese-locale titles: the launcher passes the host locale to Wine; if a
  title needs CP932 text parsing, launch it with a Japanese locale in the
  environment (e.g. `LANG=ja_JP.UTF-8 LC_ALL=ja_JP.UTF-8 neko run ...`).
- Anti-cheat: many online titles bundle kernel anti-cheat that rejects Wine
  or forbids virtualization. NekoRender does not bypass, spoof or patch
  anti-cheat; such titles should not be expected to work.
