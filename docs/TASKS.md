# NekoRender tasks

Status as of 2026-12-24.

## Done

- [x] GLX context downgrade chain + spoof gating for >3.3 requests.
- [x] GLSL 450 subset rewrite, binding remap, explicit rejection errors.
- [x] DSA buffers/textures/VAOs/FBOs/samplers; clear-texture; target tracking.
- [x] GL 4.2–4.5 additions: texture subimage/copy, multi-bind textures and
      buffers, buffer storage metadata, clear buffer data, mapped-range flush.
- [x] `neko` launcher: profiles (5), backends, cache isolation, rollback,
      doctor, version.
- [x] NekoFPS benchmark harness (`bench_gl`): mean/median/p95/p99, 1% low,
      CPU submit, shader/context latency, correctness readback, RSS.
- [x] `neko bench` command with Markdown/JSON reports and profile backends.
- [x] `.nk` NekoFPS scene workload built by NekoSDK `--linux3d` and verified
      byte-identical native vs gl45 screenshots.
- [x] Packaging: `bench_gl` and docs included under `/opt/nekosdk`.
- [x] `install.sh` installer: user-local default (`~/.local/share/nekosdk` +
      `~/.local/bin/neko`), `--system` (build as user, then sudo install to
      `/opt/nekosdk`), `--prefix DIR`, `--no-build`, `--no-link`,
      `--uninstall` with confirmation / `-y`. Installs the same layout as the
      `.deb`; verified in temp prefixes and a fake HOME (install, doctor,
      cancel/confirm uninstall, non-writable prefix error).
- [x] Real benchmark report in `docs/BENCHMARKS.md`.
- [x] Honest docs: COMPAT, LIMITATIONS, WINED3D, PROGRESS, TASKS, NECOSDK,
      BENCH, README.
- [x] Complete OpenGL 4.5 sample/conformance program `gl45est` (67 checks,
      hardware-only, `gl45est/{main.c,build.sh,run.sh,README.md}`): DSA
      pipeline + GLSL 450 render check, texture view/subimage/copy/clear,
      buffers, VAOs, renderbuffers, integer targets, spoofed atomic-counter
      limits, explicit rejection of compute/tess/writable SSBO/image/double/
      subroutine. Built by `./build.sh build` into `build/tests/gl45est`,
      run as the 48th check in `tests/run-tests.sh` and standalone via
      `gl45est/run.sh`.
- [x] Shim fix from `gl45est`: shadow `GL_FRAMEBUFFER_DEFAULT_*` parameters
      on drivers without `GL_ARB_framebuffer_no_attachments` (crocus 3.3
      rejects the native call); values round-trip through
      `glNamedFramebufferParameteri`/`glGetNamedFramebufferParameteriv`.
      Target-based `glFramebufferParameteri`/`glGetFramebufferParameteriv`
      use the same shadow state.
- [x] wined3d compatibility for the GL 4.5 shim (found with BloodStrike):
      scoped `dlsym` bridge extended to Wine's `winex11`/`opengl32` callers;
      spoofed atomic-counter limits (8) so wined3d selects shader model 5
      and creates a D3D11 device; GLSL >330 rewrite strips `precise`;
      target-based `glFramebufferParameteri` shadow state removes the
      `GL_INVALID_ENUM` spam.
- [x] BloodStrike (Steam appid 3199170) title screen rendered on HD 3000
      hardware through `--backend gl45` + `PROTON_USE_WINED3D=1` + Proton
      Experimental (Wine 11.0): title artwork, Notice popup, XTest clicks and
      loading spinner verified; zero shader compile/link errors. Login/lobby,
      in-match and FPS not verified.
- [x] Steam overlay compatibility fix in `src/shim/shim.c`: `dlsym` now
      resolves `RTLD_NEXT` relative to the original caller object (walks
      `dl_iterate_phdr` from the caller, uses libc's versioned
      `dlopen`/`dlclose`/`dlsym`), and triggers Steam
      `gameoverlayrenderer.so`'s lazy resolver once by locating its own
      `dlsym` through an in-memory ELF GNU-hash lookup. Fixes the dash hang
      in `SteamLinuxRuntime_4/_v2-entry-point` when both are in `LD_PRELOAD`.
      Verified `LD_PRELOAD="shim:overlay"` dash command substitution, close
      test, `glxinfo` 4.5 translated, `gl45est` 67 PASS,
      `tests/run-tests.sh` 48 passed / 0 failed / 0 skipped.
- [x] BloodStrike launched from the Steam client UI (`steam -applaunch
      3199170`, equivalent to pressing Play): window `BloodStrike
      NotLoggedInYet` 435×728 appeared ~76 s after launch, `BloodStrike.exe`
      at ~31 % CPU / ~780 MB RSS, splash/loading screen rendered on HD 3000
      hardware; cleanup left no game/Wine processes or window and LVDS-1 at
      1366x768 @ 60.07 Hz. Correct launch option confirmed in
      `localconfig.vdf`: `neko --backend gl45 PROTON_USE_WINED3D=1 %command%`.

## Verification pending / follow-up

- [x] Re-run meson `ninja` + `meson test` after new shim/tests and confirm
      install staging includes `bench_gl` (meson now builds/installs it under
      `libdir/neko`; 1/1 test passed).
- [x] Rebuild `.deb` twice after Phase II changes: identical sha256 across
      consecutive builds; extracted and ran `neko doctor` + `neko bench`
      smoke. Rebuilt again after the Wine smoke docs/script update (two
      builds identical, extracted docs verified). Rebuilt again after
      `gl45est` + framebuffer-parameter shadow fix (two builds identical,
      `tests/run-tests.sh` = 48 passed, 0 failed, 0 skipped).
- [x] Scoped libepoxy `dlsym` bridge + `glXGetProcAddress` overrides so
      Blender 4.3.2 creates a translated context and passes the "OpenGL 4.3
      required" check.
- [ ] Blender 4.3.2 platform check (`GL_MAX_*_SHADER_STORAGE_BLOCKS >= 12`)
      cannot pass honestly on HD 3000 GL 3.3 without real SSBO/compute support;
      do not fake the query.
- [x] Blender 4.3.2 GUI runs via new `llvmpipe` backend (Mesa software GL 4.5
      Core with real SSBO/compute, CPU rendering); `neko run -- blender` auto
      selects it. Verified boot through Quick Setup and default scene render.
- [x] `neko run` auto backend selection: Blender → `llvmpipe`, otherwise
      profile `backend` (`performance` → `gl45`, `faithful` → `opengl`).
- [x] Persistent/coherent buffer mapping: now native via Mesa's real
      `glMapNamedBufferRange`/`glFlushMappedNamedBufferRange` when the driver
      exposes them; synchronous GL 3.3 lowering remains only as fallback.
- [ ] Optional: structured GLSL parser upgrade (AST-based rewrite) for
      macro-generated declarations.
- [x] Real Wine `.exe` smoke test via `neko run --backend wine-opengl`:
      PopCap DDraw/D3D8 titles (Plants vs. Zombies, Bejeweled Twist) boot and
      render their menus on HD 3000 GL 3.3 (wined3d 4.4 → 3.3 fallback);
      MonoGame DesktopGL title boots and renders. Added opt-in
      `tests/wine-smoke.sh`. Scope is the Wine/wined3d backend only — the
      backend strips `LD_PRELOAD`, so this does not test the GL 4.5→3.3
      translation shim. Full gameplay/FPS and D3D9/D3D11 3D titles remain
      unverified (no anti-cheat bypass).
- [ ] BloodStrike (Steam appid 3199170) beyond title/Notice/splash/loading:
      `wine-opengl` alone still stalls at `SteamAPI_Init` (isolated prefix,
      no Steam client) and the wrapper default `opengl` backend still hits
      the "update your graphics driver" dialog on plain GL 3.3. With
      `--backend gl45 PROTON_USE_WINED3D=1 %command%` the title screen,
      Notice popup and loading spinner render on HD 3000 hardware (see Done),
      and pressing Play in the Steam client (`steam -applaunch 3199170`,
      same launch option) now reaches the rendered splash/loading screen (see
      Done). Still unverified: login/lobby, entering a match, in-game FPS and
      long sessions. No anti-cheat/DRM/driver-check bypass is in scope.
      Details in [WINED3D.md](WINED3D.md).
- [x] Launcher wrapper mode for Steam launch options (`neko [VAR=VALUE ...]
      %command%` / `neko wrap ...`): applies profile env + extra env, keeps
      caller `LD_PRELOAD` except the shim, does not touch `WINEPREFIX`/Wine,
      rejects `wine-opengl`/`d3d12`; covered by `tests/run-tests.sh`. This
      does not validate the GL 4.5→3.3 shim unless `--backend gl45` is used.

## Explicit non-goals

- Emulating compute/tessellation/writable SSBO/images on GL 3.3 by CPU hacks
  (read-only SSBO blocks are lowered to uniform blocks).
- Real Vulkan on HD 3000; lavapipe stays compatibility-only.
- Anti-cheat bypass or DRM circumvention.
- Modifying system Mesa, loader config, or NekoSDK source.
