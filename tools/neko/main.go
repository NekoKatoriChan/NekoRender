// neko — NekoRender launcher for Debian 13 on Intel HD 3000 (Sandy Bridge).
// Pure Go, CGO disabled. Launches apps with isolated GL / Wine environments.
package main

import (
	"bufio"
	"context"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"syscall"
	"time"
)

const nekoVersion = "0.1.0"

type Profile struct {
	Name        string
	Description string
	Values      map[string]string
	Source      string
}

func builtinProfiles() map[string]Profile {
	return map[string]Profile{
		"faithful": {
			Name:        "faithful",
			Description: "Native GL 3.3 Core baseline: vsync on, no shim, no glthread",
			Source:      "builtin",
			Values: map[string]string{
				"backend": "opengl", "vblank_mode": "1", "mesa_glthread": "false",
				"shader_cache": "true", "cache_max_mb": "64", "gl45_spoof": "false",
				"wine_renderer": "gl", "lp_threads": "1",
			},
		},
		"balanced": {
			Name:        "balanced",
			Description: "GL 4.5 translation with vsync and stable single-threaded GL",
			Source:      "builtin",
			Values: map[string]string{
				"backend": "gl45", "vblank_mode": "1", "mesa_glthread": "false",
				"shader_cache": "true", "cache_max_mb": "128", "gl45_spoof": "true",
				"wine_renderer": "gl", "lp_threads": "2",
			},
		},
		"performance": {
			Name:        "performance",
			Description: "Native GL 3.3 with low-latency frame pacing and shader cache",
			Source:      "builtin",
			Values: map[string]string{
				"backend": "gl45", "vblank_mode": "0", "mesa_glthread": "true",
				"shader_cache": "true", "cache_max_mb": "128", "gl45_spoof": "true",
				"wine_renderer": "gl", "lp_threads": "2",
			},
		},
		"extreme": {
			Name:        "extreme",
			Description: "GL 4.5 translation forced, larger cache, more software workers",
			Source:      "builtin",
			Values: map[string]string{
				"backend": "gl45", "vblank_mode": "0", "mesa_glthread": "true",
				"shader_cache": "true", "cache_max_mb": "256", "gl45_spoof": "true",
				"gl45_force_spoof": "true", "wine_renderer": "vulkan", "lp_threads": "4",
			},
		},
		"workstation": {
			Name:        "workstation",
			Description: "Stable vsync, no glthread, large shader cache",
			Source:      "builtin",
			Values: map[string]string{
				"backend": "gl45", "vblank_mode": "1", "mesa_glthread": "false",
				"shader_cache": "true", "cache_max_mb": "256", "gl45_spoof": "true",
				"wine_renderer": "gl", "lp_threads": "2",
			},
		},
	}
}

func homeDir() string {
	if h := os.Getenv("HOME"); h != "" {
		return h
	}
	h, _ := os.UserHomeDir()
	return h
}

func cacheRoot() string {
	if x := os.Getenv("XDG_CACHE_HOME"); x != "" {
		return filepath.Join(x, "nekorender")
	}
	return filepath.Join(homeDir(), ".cache", "nekorender")
}

func stateRoot() string {
	if x := os.Getenv("XDG_STATE_HOME"); x != "" {
		return filepath.Join(x, "nekorender")
	}
	return filepath.Join(homeDir(), ".local", "state", "nekorender")
}

func exeDir() string {
	exe, err := os.Executable()
	if err != nil {
		return ""
	}
	if r, err := filepath.EvalSymlinks(exe); err == nil {
		exe = r
	}
	return filepath.Dir(exe)
}

func candidatePrefixes() []string {
	var out []string
	if p := os.Getenv("NEKO_RENDER_PREFIX"); p != "" {
		out = append(out, p)
	}
	out = append(out, "/opt/nekosdk", filepath.Join(homeDir(), ".local", "share", "nekosdk"))
	if d := exeDir(); d != "" {
		out = append(out, filepath.Clean(filepath.Join(d, "..")))
	}
	return out
}

func findLib() string {
	names := []string{"libneko_gl45.so", "libneko_gl45.so.0", "libneko_gl45.so.0.1.0"}
	for _, p := range candidatePrefixes() {
		for _, n := range names {
			f := filepath.Join(p, "lib", n)
			if st, err := os.Stat(f); err == nil && !st.IsDir() {
				return f
			}
		}
	}
	return ""
}

func findProfilesDirs() []string {
	var dirs []string
	seen := map[string]bool{}
	add := func(d string) {
		if d == "" || seen[d] {
			return
		}
		if st, err := os.Stat(d); err == nil && st.IsDir() {
			seen[d] = true
			dirs = append(dirs, d)
		}
	}
	if d := os.Getenv("NEKO_RENDER_PROFILES"); d != "" {
		add(d)
	}
	for _, p := range candidatePrefixes() {
		add(filepath.Join(p, "share", "neko", "profiles"))
	}
	if d := exeDir(); d != "" {
		add(filepath.Clean(filepath.Join(d, "..", "..", "data", "profiles")))
	}
	return dirs
}

func parseProfileFile(path string) (Profile, error) {
	p := Profile{Values: map[string]string{}, Source: path}
	f, err := os.Open(path)
	if err != nil {
		return p, err
	}
	defer f.Close()
	base := strings.TrimSuffix(filepath.Base(path), filepath.Ext(path))
	p.Name = base
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if line == "" || strings.HasPrefix(line, "#") || strings.HasPrefix(line, ";") ||
			(strings.HasPrefix(line, "[") && strings.HasSuffix(line, "]")) {
			continue
		}
		i := strings.IndexByte(line, '=')
		if i < 0 {
			continue
		}
		k := strings.TrimSpace(line[:i])
		v := strings.TrimSpace(line[i+1:])
		v = strings.Trim(v, `"'`)
		switch k {
		case "name":
			if v != "" {
				p.Name = v
			}
		case "description":
			p.Description = v
		default:
			p.Values[k] = v
		}
	}
	return p, sc.Err()
}

func loadProfiles() map[string]Profile {
	profiles := builtinProfiles()
	for _, dir := range findProfilesDirs() {
		entries, err := os.ReadDir(dir)
		if err != nil {
			continue
		}
		for _, e := range entries {
			if e.IsDir() || !strings.HasSuffix(e.Name(), ".ini") {
				continue
			}
			p, err := parseProfileFile(filepath.Join(dir, e.Name()))
			if err != nil || p.Name == "" {
				continue
			}
			if base, ok := profiles[p.Name]; ok {
				// file overrides builtin but keeps missing keys
				merged := base
				merged.Source = p.Source
				if p.Description != "" {
					merged.Description = p.Description
				}
				merged.Values = map[string]string{}
				for k, v := range base.Values {
					merged.Values[k] = v
				}
				for k, v := range p.Values {
					merged.Values[k] = v
				}
				profiles[p.Name] = merged
			} else {
				profiles[p.Name] = p
			}
		}
	}
	return profiles
}

func envKey(e string) string {
	if i := strings.IndexByte(e, '='); i >= 0 {
		return e[:i]
	}
	return e
}

func splitPreload(v string) []string {
	return strings.FieldsFunc(v, func(r rune) bool { return r == ':' || r == ' ' || r == '\t' })
}

func stripShimPreload(v string) (string, bool) {
	parts := splitPreload(v)
	var kept []string
	removed := false
	for _, p := range parts {
		if strings.Contains(p, "libneko_gl45") {
			removed = true
			continue
		}
		kept = append(kept, p)
	}
	return strings.Join(kept, ":"), removed
}

func mergeEnv(set map[string]string, unset map[string]bool) []string {
	out := make([]string, 0, len(os.Environ())+len(set))
	for _, e := range os.Environ() {
		k := envKey(e)
		if unset[k] {
			continue
		}
		if _, ok := set[k]; ok {
			continue
		}
		out = append(out, e)
	}
	keys := make([]string, 0, len(set))
	for k := range set {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		out = append(out, k+"="+set[k])
	}
	return out
}

func boolValue(v string, def bool) bool {
	if v == "" {
		return def
	}
	switch strings.ToLower(v) {
	case "1", "true", "yes", "on":
		return true
	case "0", "false", "no", "off":
		return false
	}
	return def
}

type LaunchOptions struct {
	Profile  string
	Backend  string
	Verbose  bool
	DryRun   bool
	Quiet    bool
	NoExec   bool
	Wrapper  bool
	ExtraEnv map[string]string
}

type LaunchPlan struct {
	Set      map[string]string
	Unset    map[string]bool
	Warnings []string
	Command  []string
}

func buildPlan(opts LaunchOptions, command []string) (*LaunchPlan, error) {
	profiles := loadProfiles()
	profName := opts.Profile
	if profName == "" {
		profName = "performance"
	}
	prof, ok := profiles[profName]
	if !ok {
		keys := make([]string, 0, len(profiles))
		for k := range profiles {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		return nil, fmt.Errorf("unknown profile %q (available: %s)", profName, strings.Join(keys, ", "))
	}

	backend := opts.Backend
	if backend == "" || backend == "auto" {
		if opts.Wrapper {
			/* Steam/Proton wrapper: the host process tree (Steam Linux
			 * Runtime, Proton, Wine) already exists. Apply the profile
			 * environment only; do not preload the host-built gl45 shim
			 * into Steam's runtime container unless asked explicitly. */
			backend = "opengl"
		}
	}
	if backend == "" || backend == "auto" {
		base := ""
		if len(command) > 0 {
			base = strings.ToLower(filepath.Base(command[0]))
		}
		if strings.Contains(base, "blender") {
			/* Blender 4.3 requires real GL 4.3 SSBO/compute. HD 3000 crocus
			 * only exposes GL 3.3, so select Mesa's genuine GL 4.5 software
			 * rasterizer instead of faking capabilities through the shim. */
			backend = "llvmpipe"
		} else {
			backend = prof.Values["backend"]
			if backend == "" {
				backend = "opengl"
			}
		}
	}
	switch backend {
	case "native", "opengl", "gl45", "llvmpipe", "wine-opengl", "d3d12":
	default:
		return nil, fmt.Errorf("unknown backend %q (use auto, native, opengl, gl45, llvmpipe, wine-opengl, d3d12)", backend)
	}

	set := map[string]string{}
	unset := map[string]bool{}
	plan := &LaunchPlan{Set: set, Unset: unset}

	// Always clear stale shim switches first so profiles/backends are authoritative.
	for _, k := range []string{"NEKO_GL45_VERBOSE", "NEKO_GL45_DISABLE", "NEKO_GL45_FORCE_SPOOF"} {
		unset[k] = true
	}
	if backend != "llvmpipe" {
		unset["LIBGL_ALWAYS_SOFTWARE"] = true
	}

	shaderDir := filepath.Join(cacheRoot(), "shaders")
	_ = os.MkdirAll(filepath.Join(shaderDir, "mesa"), 0o755)
	_ = os.MkdirAll(filepath.Join(shaderDir, "glx"), 0o755)
	if boolValue(prof.Values["shader_cache"], true) {
		set["MESA_SHADER_CACHE_DIR"] = filepath.Join(shaderDir, "mesa")
		set["__GL_SHADER_DISK_CACHE_PATH"] = filepath.Join(shaderDir, "glx")
		if mb := prof.Values["cache_max_mb"]; mb != "" {
			set["MESA_SHADER_CACHE_MAX_SIZE"] = mb + "M"
		}
	}
	if v := prof.Values["vblank_mode"]; v != "" {
		set["vblank_mode"] = v
		if v == "0" {
			set["__GL_SYNC_TO_VBLANK"] = "0"
		} else {
			set["__GL_SYNC_TO_VBLANK"] = "1"
		}
	}
	if v := prof.Values["mesa_glthread"]; v != "" {
		set["mesa_glthread"] = v
	}
	if v := prof.Values["lp_threads"]; v != "" {
		set["LP_NUM_THREADS"] = v
	}

	switch backend {
	case "gl45":
		shim := findLib()
		if shim == "" {
			return nil, errors.New("libneko_gl45.so not found (looked in /opt/nekosdk/lib, ~/.local/share/nekosdk/lib, build tree); run ./build.sh or install the package")
		}
		abs, err := filepath.Abs(shim)
		if err == nil {
			shim = abs
		}
		rest, _ := stripShimPreload(os.Getenv("LD_PRELOAD"))
		if rest != "" {
			set["LD_PRELOAD"] = shim + ":" + rest
		} else {
			set["LD_PRELOAD"] = shim
		}
		if opts.Verbose {
			set["NEKO_GL45_VERBOSE"] = "1"
		}
		if boolValue(prof.Values["gl45_force_spoof"], false) {
			set["NEKO_GL45_FORCE_SPOOF"] = "1"
		}
	case "native", "opengl":
		if rest, removed := stripShimPreload(os.Getenv("LD_PRELOAD")); removed {
			if rest == "" {
				unset["LD_PRELOAD"] = true
			} else {
				set["LD_PRELOAD"] = rest
			}
		}
	case "llvmpipe":
		/* Genuine Mesa llvmpipe: software GL 4.5 Core with real SSBO and
		 * compute shaders. Required for Blender 4.x on HD 3000 (crocus 3.3). */
		if rest, removed := stripShimPreload(os.Getenv("LD_PRELOAD")); removed {
			if rest == "" {
				unset["LD_PRELOAD"] = true
			} else {
				set["LD_PRELOAD"] = rest
			}
		}
		set["LIBGL_ALWAYS_SOFTWARE"] = "1"
		plan.Warnings = append(plan.Warnings,
			"backend llvmpipe renders OpenGL 4.5 on CPU (software): compatibility for GL 4.x apps, not for FPS")
	case "wine-opengl", "d3d12":
		if opts.Wrapper {
			return nil, errors.New("wrapper mode does not use the wine-opengl/d3d12 backends (Steam/Proton runs its own Wine); use PROTON_USE_WINED3D=1 and --backend opengl|gl45|llvmpipe")
		}
		if rest, removed := stripShimPreload(os.Getenv("LD_PRELOAD")); removed {
			if rest == "" {
				unset["LD_PRELOAD"] = true
			} else {
				set["LD_PRELOAD"] = rest
			}
		}
		winePrefix := filepath.Join(stateRoot(), "wineprefix")
		_ = os.MkdirAll(winePrefix, 0o755)
		set["WINEPREFIX"] = winePrefix
		set["WINEFSYNC"] = "1"
		if backend == "d3d12" {
			set["VK_ICD_FILENAMES"] = "/usr/share/vulkan/icd.d/lvp_icd.json"
			plan.Warnings = append(plan.Warnings,
				"backend d3d12 uses software Vulkan (lavapipe) on HD 3000: compatibility only, not for FPS")
		}
		if !opts.Verbose && !opts.Quiet {
			set["WINEDEBUG"] = "-all"
		}
		if _, err := exec.LookPath("wine"); err != nil {
			plan.Warnings = append(plan.Warnings, "wine not found in PATH")
		}
	}

	for k, v := range opts.ExtraEnv {
		set[k] = v
	}

	if len(command) == 0 {
		return nil, errors.New("no command given (usage: neko run [flags] -- command [args...])")
	}
	cmd := append([]string{}, command...)
	if (backend == "wine-opengl" || backend == "d3d12") && !opts.Wrapper {
		wine, err := exec.LookPath("wine")
		if err != nil {
			return nil, errors.New("wine is required for this backend but was not found in PATH")
		}
		cmd = append([]string{wine}, cmd...)
	}
	plan.Command = cmd
	return plan, nil
}

func execCommand(plan *LaunchPlan, env []string) error {
	if len(plan.Command) == 0 {
		return errors.New("empty command")
	}
	bin, err := exec.LookPath(plan.Command[0])
	if err != nil {
		return fmt.Errorf("command not found: %s", plan.Command[0])
	}
	argv := append([]string{plan.Command[0]}, plan.Command[1:]...)
	return syscall.Exec(bin, argv, env)
}

func printPlan(plan *LaunchPlan) {
	fmt.Println("# environment overrides:")
	seen := map[string]bool{}
	for _, e := range os.Environ() {
		k := envKey(e)
		if _, ok := plan.Set[k]; ok && !seen[k] {
			seen[k] = true
		}
	}
	keys := make([]string, 0, len(plan.Set))
	for k := range plan.Set {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	for _, k := range keys {
		fmt.Printf("  %s=%s\n", k, plan.Set[k])
	}
	uk := make([]string, 0, len(plan.Unset))
	for k := range plan.Unset {
		uk = append(uk, k)
	}
	sort.Strings(uk)
	for _, k := range uk {
		fmt.Printf("  unset %s\n", k)
	}
	fmt.Printf("# command: %s\n", strings.Join(plan.Command, " "))
}

func cmdRun(args []string) int {
	opts := LaunchOptions{}
	var command []string
	i := 0
	for i < len(args) {
		a := args[i]
		if a == "--" {
			command = args[i+1:]
			break
		}
		if !strings.HasPrefix(a, "-") || a == "-" {
			command = args[i:]
			break
		}
		switch {
		case a == "--profile" || a == "-p":
			if i+1 >= len(args) {
				fmt.Fprintln(os.Stderr, "error: --profile needs a value")
				return 2
			}
			opts.Profile = args[i+1]
			i += 2
		case strings.HasPrefix(a, "--profile="):
			opts.Profile = strings.TrimPrefix(a, "--profile=")
			i++
		case a == "--backend" || a == "-b":
			if i+1 >= len(args) {
				fmt.Fprintln(os.Stderr, "error: --backend needs a value")
				return 2
			}
			opts.Backend = args[i+1]
			i += 2
		case strings.HasPrefix(a, "--backend="):
			opts.Backend = strings.TrimPrefix(a, "--backend=")
			i++
		case a == "--verbose" || a == "-v":
			opts.Verbose = true
			i++
		case a == "--dry-run" || a == "-n":
			opts.DryRun = true
			i++
		case a == "--quiet" || a == "-q":
			opts.Quiet = true
			i++
		case a == "--help" || a == "-h":
			usage()
			return 0
		default:
			fmt.Fprintf(os.Stderr, "error: unknown flag %q\n", a)
			usage()
			return 2
		}
	}

	plan, err := buildPlan(opts, command)
	if err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 1
	}
	for _, w := range plan.Warnings {
		fmt.Fprintf(os.Stderr, "warning: %s\n", w)
	}
	if opts.DryRun {
		printPlan(plan)
		return 0
	}
	env := mergeEnv(plan.Set, plan.Unset)
	if err := execCommand(plan, env); err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 1
	}
	return 0
}

func isEnvName(s string) bool {
	if s == "" {
		return false
	}
	for i, r := range s {
		if (r >= 'A' && r <= 'Z') || (r >= 'a' && r <= 'z') || r == '_' || (i > 0 && r >= '0' && r <= '9') {
			continue
		}
		return false
	}
	return true
}

func splitEnvAssign(a string) (string, string, bool) {
	i := strings.IndexByte(a, '=')
	if i <= 0 || !isEnvName(a[:i]) {
		return "", "", false
	}
	return a[:i], a[i+1:], true
}

/* cmdWrap is the Steam launch-options wrapper: apply NekoRender's profile
 * environment to an existing command (e.g. Proton's `%command%`) and exec it.
 * It never creates a wineprefix, never prepends `wine`, never sets WINEDEBUG,
 * and accepts leading VAR=VALUE tokens as extra environment.
 *
 *   Steam launch option:  /path/to/neko PROTON_USE_WINED3D=1 %command%
 */
func cmdWrap(args []string) int {
	opts := LaunchOptions{Wrapper: true, ExtraEnv: map[string]string{}}
	var command []string
	i := 0
	for i < len(args) {
		a := args[i]
		if a == "--" {
			command = args[i+1:]
			break
		}
		if k, v, ok := splitEnvAssign(a); ok {
			opts.ExtraEnv[k] = v
			i++
			continue
		}
		if !strings.HasPrefix(a, "-") || a == "-" {
			command = args[i:]
			break
		}
		switch {
		case a == "--profile" || a == "-p":
			if i+1 >= len(args) {
				fmt.Fprintln(os.Stderr, "error: --profile needs a value")
				return 2
			}
			opts.Profile = args[i+1]
			i += 2
		case strings.HasPrefix(a, "--profile="):
			opts.Profile = strings.TrimPrefix(a, "--profile=")
			i++
		case a == "--backend" || a == "-b":
			if i+1 >= len(args) {
				fmt.Fprintln(os.Stderr, "error: --backend needs a value")
				return 2
			}
			opts.Backend = args[i+1]
			i += 2
		case strings.HasPrefix(a, "--backend="):
			opts.Backend = strings.TrimPrefix(a, "--backend=")
			i++
		case a == "--verbose" || a == "-v":
			opts.Verbose = true
			i++
		case a == "--dry-run" || a == "-n":
			opts.DryRun = true
			i++
		case a == "--quiet" || a == "-q":
			opts.Quiet = true
			i++
		case a == "--help" || a == "-h":
			usage()
			return 0
		default:
			fmt.Fprintf(os.Stderr, "error: unknown flag %q\n", a)
			usage()
			return 2
		}
	}
	plan, err := buildPlan(opts, command)
	if err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 1
	}
	for _, w := range plan.Warnings {
		fmt.Fprintf(os.Stderr, "warning: %s\n", w)
	}
	if opts.DryRun {
		printPlan(plan)
		return 0
	}
	if err := execCommand(plan, mergeEnv(plan.Set, plan.Unset)); err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 1
	}
	return 0
}

func cmdRollback(args []string) int {
	cleanSet := map[string]string{}
	cleanUnset := map[string]bool{}
	for _, k := range []string{
		"NEKO_GL45_VERBOSE", "NEKO_GL45_DISABLE", "NEKO_GL45_FORCE_SPOOF",
		"MESA_SHADER_CACHE_DIR", "__GL_SHADER_DISK_CACHE_PATH", "MESA_SHADER_CACHE_MAX_SIZE",
		"vblank_mode", "__GL_SYNC_TO_VBLANK", "mesa_glthread", "LP_NUM_THREADS",
	} {
		cleanUnset[k] = true
	}
	if rest, removed := stripShimPreload(os.Getenv("LD_PRELOAD")); removed {
		if rest == "" {
			cleanUnset["LD_PRELOAD"] = true
		} else {
			cleanSet["LD_PRELOAD"] = rest
		}
	}
	plan := &LaunchPlan{Set: cleanSet, Unset: cleanUnset}
	var command []string
	if len(args) > 0 {
		if args[0] == "--" {
			command = args[1:]
		} else {
			command = args
		}
	}
	if len(command) == 0 {
		fmt.Println("NekoRender rollback: environment without shim/cache overrides")
		fmt.Println("  (LD_PRELOAD entry for libneko_gl45 removed, NekoRender env vars unset)")
		fmt.Println("Run `neko rollback -- <command> [args...]` to execute a process with this clean environment.")
		printPlan(plan)
		return 0
	}
	plan.Command = command
	if err := execCommand(plan, mergeEnv(cleanSet, cleanUnset)); err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 1
	}
	return 0
}

func cmdProfiles() int {
	profiles := loadProfiles()
	keys := make([]string, 0, len(profiles))
	for k := range profiles {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	dirs := findProfilesDirs()
	if len(dirs) > 0 {
		fmt.Printf("profile dirs: %s\n", strings.Join(dirs, ", "))
	} else {
		fmt.Println("profile dirs: (none found, using built-in defaults)")
	}
	for _, k := range keys {
		p := profiles[k]
		fmt.Printf("\n[%s] (%s)\n  %s\n", p.Name, p.Source, p.Description)
		vk := make([]string, 0, len(p.Values))
		for vk2 := range p.Values {
			vk = append(vk, vk2)
		}
		sort.Strings(vk)
		for _, v := range vk {
			fmt.Printf("  %s = %s\n", v, p.Values[v])
		}
	}
	return 0
}

func cmdShaderCache(args []string) int {
	if len(args) == 0 || args[0] != "clean" {
		fmt.Fprintln(os.Stderr, "usage: neko shader-cache clean")
		return 2
	}
	dir := filepath.Join(cacheRoot(), "shaders")
	var files int64
	var bytes int64
	_ = filepath.Walk(dir, func(p string, info os.FileInfo, err error) error {
		if err == nil && info != nil && !info.IsDir() {
			files++
			bytes += info.Size()
		}
		return nil
	})
	if err := os.RemoveAll(dir); err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 1
	}
	_ = os.MkdirAll(filepath.Join(dir, "mesa"), 0o755)
	_ = os.MkdirAll(filepath.Join(dir, "glx"), 0o755)
	fmt.Printf("shader cache cleaned: %s (%d files, %d bytes)\n", dir, files, bytes)
	return 0
}

func readFirstLine(path string) string {
	b, err := os.ReadFile(path)
	if err != nil {
		return ""
	}
	return strings.TrimSpace(strings.SplitN(string(b), "\n", 2)[0])
}

func cmdDoctor() int {
	fmt.Printf("NekoRender %s — doctor\n", nekoVersion)
	fmt.Printf("runtime: %s/%s, go %s\n", runtime.GOOS, runtime.GOARCH, runtime.Version())

	fmt.Println("\n[paths]")
	fmt.Printf("  lib shim     : %s\n", orNone(findLib()))
	dirs := findProfilesDirs()
	if len(dirs) > 0 {
		fmt.Printf("  profiles     : %s\n", strings.Join(dirs, ", "))
	} else {
		fmt.Println("  profiles     : (built-ins only)")
	}
	fmt.Printf("  shader cache : %s\n", filepath.Join(cacheRoot(), "shaders"))
	fmt.Printf("  wine prefix  : %s\n", filepath.Join(stateRoot(), "wineprefix"))

	fmt.Println("\n[system]")
	if osr := osRelease(); osr != "" {
		fmt.Printf("  os           : %s\n", osr)
	}
	if k := readFirstLine("/proc/sys/kernel/osrelease"); k != "" {
		fmt.Printf("  kernel       : %s\n", k)
	}
	cpuModel, flags := cpuInfo()
	fmt.Printf("  cpu          : %s\n", orNone(cpuModel))
	has := func(f string) bool {
		for _, x := range strings.Fields(flags) {
			if x == f {
				return true
			}
		}
		return false
	}
	fmt.Printf("  cpu flags    : avx=%v avx2=%v fma=%v (target sandybridge)\n", has("avx"), has("avx2"), has("fma"))
	for _, card := range globCards() {
		fmt.Printf("  gpu          : %s vendor=%s device=%s\n", card, orNone(readFirstLine("/sys/class/drm/"+card+"/device/vendor")),
			orNone(readFirstLine("/sys/class/drm/"+card+"/device/device")))
	}

	fmt.Println("\n[tools]")
	for _, tool := range []string{"gcc", "go", "meson", "ninja", "pkg-config", "wine", "glxinfo", "vulkaninfo", "glxgears", "dpkg-deb"} {
		if p, err := exec.LookPath(tool); err == nil {
			fmt.Printf("  %-12s : %s\n", tool, p)
		} else {
			fmt.Printf("  %-12s : MISSING\n", tool)
		}
	}
	if _, err := os.Stat("/usr/share/vulkan/icd.d/lvp_icd.json"); err == nil {
		fmt.Println("  lavapipe ICD : /usr/share/vulkan/icd.d/lvp_icd.json")
	} else {
		fmt.Println("  lavapipe ICD : MISSING (d3d12 backend unavailable)")
	}

	fmt.Println("\n[opengl]")
	if os.Getenv("DISPLAY") == "" {
		fmt.Println("  DISPLAY not set; skipping glxinfo")
	} else if out, ok := runCapture("glxinfo", "-B"); ok {
		for _, line := range strings.Split(out, "\n") {
			l := strings.TrimSpace(line)
			if strings.Contains(l, "OpenGL core profile version") ||
				strings.Contains(l, "OpenGL version string") ||
				strings.Contains(l, "OpenGL renderer") ||
				strings.Contains(l, "OpenGL vendor") {
				fmt.Printf("  %s\n", l)
			}
		}
	} else {
		fmt.Println("  glxinfo failed (is an X display available?)")
	}

	fmt.Println("\n[verdict]")
	if findLib() == "" {
		fmt.Println("  - shim missing: run ./build.sh or install nekorender .deb")
	} else {
		fmt.Println("  - shim present: --backend gl45 will load libneko_gl45.so")
	}
	fmt.Println("  - native GL 3.3 backend: --backend opengl")
	fmt.Println("  - gl45 shim: --backend gl45 (translates GL 4.5 subset to 3.3)")
	fmt.Println("  - software GL 4.5 backend: --backend llvmpipe (Blender 4.x GUI, CPU)")
	fmt.Println("  - d3d12 backend is software-only (lavapipe), not for FPS")
	return 0
}

func orNone(s string) string {
	if s == "" {
		return "(none)"
	}
	return s
}

func osRelease() string {
	b, err := os.ReadFile("/etc/os-release")
	if err != nil {
		return ""
	}
	for _, line := range strings.Split(string(b), "\n") {
		if strings.HasPrefix(line, "PRETTY_NAME=") {
			return strings.Trim(strings.TrimPrefix(line, "PRETTY_NAME="), `"`)
		}
	}
	return ""
}

func cpuInfo() (string, string) {
	f, err := os.Open("/proc/cpuinfo")
	if err != nil {
		return "", ""
	}
	defer f.Close()
	var model, flags string
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		line := sc.Text()
		if strings.HasPrefix(line, "model name") && model == "" {
			if i := strings.IndexByte(line, ':'); i >= 0 {
				model = strings.TrimSpace(line[i+1:])
			}
		}
		if strings.HasPrefix(line, "flags") && flags == "" {
			if i := strings.IndexByte(line, ':'); i >= 0 {
				flags = strings.TrimSpace(line[i+1:])
			}
		}
	}
	return model, flags
}

func globCards() []string {
	matches, _ := filepath.Glob("/sys/class/drm/card*")
	var out []string
	for _, m := range matches {
		base := filepath.Base(m)
		if strings.Contains(base, "-") {
			continue
		}
		if st, err := os.Stat(m); err == nil && st.IsDir() {
			out = append(out, base)
		}
	}
	return out
}

func runCapture(name string, args ...string) (string, bool) {
	ctx, cancel := context.WithTimeout(context.Background(), 4*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, name, args...)
	out, err := cmd.CombinedOutput()
	return string(out), err == nil
}

func cmdVersion() int {
	fmt.Printf("neko %s (NekoRender %s)\n", nekoVersion, nekoVersion)
	fmt.Println("OpenGL 4.5 subset -> 3.3 Core translation layer for Debian 13 / HD Graphics 3000")
	return 0
}

func usage() {
	fmt.Print(`neko — NekoRender launcher (Debian 13 / Intel HD 3000)

usage:
  neko run [--profile NAME] [--backend NAME] [--dry-run] [--verbose] [--quiet] -- CMD [ARGS...]
  neko bench [--profiles LIST] [--resolutions LIST] [--runs N] [--frames N]
             [--shaders N] [--contexts N] [--out FILE.md] [--json FILE.json]
  neko doctor
  neko profiles
  neko shader-cache clean
  neko rollback [-- CMD [ARGS...]]
  neko wrap [--profile NAME] [--backend NAME] [--dry-run] [VAR=VALUE ...] [--] CMD [ARGS...]
  neko [VAR=VALUE ...] CMD [ARGS...]        (same as wrap, for Steam launch options)
  neko version
  neko help

Steam launch option example (Proton / Steam Linux Runtime):
  /path/to/neko PROTON_USE_WINED3D=1 %command%
Wrapper mode only applies the profile environment (vblank/glthread/shader cache)
and any leading VAR=VALUE assignments, then execs CMD. It does not create a
wineprefix, set WINEPREFIX, or prepend wine. Default wrapper backend is
opengl (environment only, no shim); add --backend gl45 to preload the shim.

backends:
  auto            pick per app/profile (default): Blender -> llvmpipe, else profile backend
  opengl|native   native OpenGL 3.3 Core (no shim)
  gl45            LD_PRELOAD libneko_gl45.so: GL 4.5 subset translated to 3.3
  llvmpipe        Mesa software GL 4.5 Core (real SSBO/compute; CPU rendering)
  wine-opengl     Wine with wined3d/OpenGL, isolated WINEPREFIX
  d3d12           Wine + vkd3d + lavapipe (software Vulkan, compatibility only)

profiles: faithful, balanced, performance (default), extreme, workstation
          (INI files under share/neko/profiles; builtins for the five above)
`)
}

func main() {
	if len(os.Args) < 2 {
		usage()
		os.Exit(2)
	}
	cmd := os.Args[1]
	args := os.Args[2:]
	code := 0
	switch cmd {
	case "run":
		code = cmdRun(args)
	case "wrap":
		code = cmdWrap(args)
	case "bench":
		code = cmdBench(args)
	case "doctor":
		code = cmdDoctor()
	case "profiles":
		code = cmdProfiles()
	case "shader-cache":
		code = cmdShaderCache(args)
	case "rollback":
		code = cmdRollback(args)
	case "version", "--version", "-V":
		code = cmdVersion()
	case "help", "--help", "-h":
		usage()
	default:
		if _, _, ok := splitEnvAssign(cmd); ok || strings.HasPrefix(cmd, "-") {
			/* Steam launch-options style: neko VAR=VALUE ... %command% */
			code = cmdWrap(os.Args[1:])
			break
		}
		fmt.Fprintf(os.Stderr, "error: unknown command %q\n\n", cmd)
		usage()
		code = 2
	}
	os.Exit(code)
}
