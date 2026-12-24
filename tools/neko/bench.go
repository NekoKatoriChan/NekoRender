// NekoFPS benchmark orchestration for the `neko bench` command.
// Runs the native benchmark harness (tools/bench/bench_gl.c) across profiles
// and resolutions, aggregates medians over repeated runs, and reports honest
// frame timing (mean / p50 / p95 / p99 / 1% low), CPU submit time, shader
// compile time, context creation time, shader latency, RSS and pixel
// correctness. Results are measured, never synthesized.

package main

import (
	"bufio"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"time"
)

type benchResolution struct {
	Width  int
	Height int
}

func (r benchResolution) String() string {
	return fmt.Sprintf("%dx%d", r.Width, r.Height)
}

type benchSample struct {
	Version    string
	ContextMs  float64
	ShaderMs   float64
	CPUMs      float64
	FrameMs    float64
	MedianMs   float64
	P95Ms      float64
	P99Ms      float64
	MinMs      float64
	MaxMs      float64
	FPS        float64
	FPS1pctLow float64
	RSSKB      int64
	Correct    bool
	Pixel      string
}

type benchResult struct {
	Profile     string  `json:"profile"`
	Backend     string  `json:"backend"`
	Resolution  string  `json:"resolution"`
	Runs        int     `json:"runs"`
	Frames      int     `json:"frames"`
	Version     string  `json:"version"`
	ContextMs   float64 `json:"context_ms"`
	ShaderMs    float64 `json:"shader_ms"`
	CPUMs       float64 `json:"cpu_ms"`
	FrameMs     float64 `json:"frame_ms_mean"`
	MedianMs    float64 `json:"frame_ms_median"`
	P95Ms       float64 `json:"frame_ms_p95"`
	P99Ms       float64 `json:"frame_ms_p99"`
	MinMs       float64 `json:"frame_ms_min"`
	MaxMs       float64 `json:"frame_ms_max"`
	FPS         float64 `json:"fps"`
	FPS1pctLow  float64 `json:"fps_1pct_low"`
	RSSKB       int64   `json:"rss_kb"`
	Correct     bool    `json:"correct"`
	Pixel       string  `json:"pixel"`
	AllCorrect  bool    `json:"all_runs_correct"`
	FailedRuns  int     `json:"failed_runs"`
	ErrorDetail string  `json:"error,omitempty"`
}

type benchReport struct {
	GeneratedAt string        `json:"generated_at"`
	Host        string        `json:"host"`
	OS          string        `json:"os"`
	Kernel      string        `json:"kernel"`
	CPU         string        `json:"cpu"`
	Driver      string        `json:"gl_driver"`
	Profiles    []string      `json:"profiles"`
	Resolutions []string      `json:"resolutions"`
	Frames      int           `json:"frames"`
	Runs        int           `json:"runs"`
	Shaders     int           `json:"shaders"`
	Contexts    int           `json:"contexts"`
	Results     []benchResult `json:"results"`
}

func findBenchBin() string {
	if p := os.Getenv("NEKO_BENCH_BIN"); p != "" {
		if st, err := os.Stat(p); err == nil && !st.IsDir() {
			return p
		}
	}
	var candidates []string
	for _, prefix := range candidatePrefixes() {
		candidates = append(candidates, filepath.Join(prefix, "lib", "neko", "bench_gl"))
		// build-tree layout: <root>/build/bin/neko -> <root>/build/tools/bench_gl
		candidates = append(candidates, filepath.Join(prefix, "tools", "bench_gl"))
		candidates = append(candidates, filepath.Join(prefix, "build", "tools", "bench_gl"))
	}
	if d := exeDir(); d != "" {
		candidates = append(candidates,
			filepath.Join(d, "bench_gl"),
			filepath.Clean(filepath.Join(d, "..", "tools", "bench_gl")),
			filepath.Clean(filepath.Join(d, "..", "lib", "neko", "bench_gl")),
		)
	}
	if p, err := exec.LookPath("bench_gl"); err == nil {
		candidates = append(candidates, p)
	}
	for _, c := range candidates {
		if st, err := os.Stat(c); err == nil && !st.IsDir() {
			if abs, err := filepath.Abs(c); err == nil {
				return abs
			}
			return c
		}
	}
	return ""
}

var benchTokenRe = regexp.MustCompile(`([A-Za-z0-9_]+)=("([^"]*)"|[^\s]+)`)

func parseBenchOutput(out string) (benchSample, error) {
	s := benchSample{}
	found := map[string]string{}
	sc := bufio.NewScanner(strings.NewReader(out))
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if line == "" {
			continue
		}
		for _, m := range benchTokenRe.FindAllStringSubmatch(line, -1) {
			k := m[1]
			v := m[2]
			if strings.HasPrefix(v, `"`) && strings.HasSuffix(v, `"`) && len(v) >= 2 {
				v = v[1 : len(v)-1]
			}
			found[k] = v
		}
	}
	if _, ok := found["fps"]; !ok {
		return s, errors.New("bench output missing fps metric")
	}
	s.Version = found["version"]
	getFloat := func(k string) float64 {
		v, _ := strconv.ParseFloat(found[k], 64)
		return v
	}
	s.ContextMs = getFloat("context_ms")
	s.ShaderMs = getFloat("shader_ms")
	s.CPUMs = getFloat("cpu_ms")
	s.FrameMs = getFloat("frame_ms_mean")
	s.MedianMs = getFloat("median")
	s.P95Ms = getFloat("p95")
	s.P99Ms = getFloat("p99")
	s.MinMs = getFloat("min")
	s.MaxMs = getFloat("max")
	s.FPS = getFloat("fps")
	s.FPS1pctLow = getFloat("fps_1pct_low")
	if v, err := strconv.ParseInt(found["rss_kb"], 10, 64); err == nil {
		s.RSSKB = v
	}
	s.Correct = found["correct"] == "1"
	s.Pixel = found["pixel"]
	return s, nil
}

func medianFloat(v []float64) float64 {
	if len(v) == 0 {
		return 0
	}
	c := append([]float64{}, v...)
	sort.Float64s(c)
	n := len(c)
	if n%2 == 1 {
		return c[n/2]
	}
	return (c[n/2-1] + c[n/2]) / 2
}

func medianInt64(v []int64) int64 {
	if len(v) == 0 {
		return 0
	}
	c := append([]int64{}, v...)
	sort.Slice(c, func(i, j int) bool { return c[i] < c[j] })
	n := len(c)
	if n%2 == 1 {
		return c[n/2]
	}
	return (c[n/2-1] + c[n/2]) / 2
}

func splitList(s string) []string {
	var out []string
	for _, part := range strings.Split(s, ",") {
		p := strings.TrimSpace(part)
		if p != "" {
			out = append(out, p)
		}
	}
	return out
}

func parseResolutions(s string) ([]benchResolution, error) {
	var out []benchResolution
	for _, item := range splitList(s) {
		low := strings.ToLower(item)
		low = strings.ReplaceAll(low, "×", "x")
		parts := strings.Split(low, "x")
		if len(parts) != 2 {
			return nil, fmt.Errorf("invalid resolution %q (expected WIDTHxHEIGHT)", item)
		}
		w, err1 := strconv.Atoi(parts[0])
		h, err2 := strconv.Atoi(parts[1])
		if err1 != nil || err2 != nil || w <= 0 || h <= 0 || w > 16384 || h > 16384 {
			return nil, fmt.Errorf("invalid resolution %q (expected WIDTHxHEIGHT)", item)
		}
		out = append(out, benchResolution{Width: w, Height: h})
	}
	if len(out) == 0 {
		return nil, errors.New("no resolutions given")
	}
	return out, nil
}

var defaultProfileOrder = []string{"faithful", "balanced", "performance", "extreme", "workstation"}

func runBenchOne(benchBin, profile, backend string, res benchResolution, frames, shaders, contexts int) (string, []string, error) {
	major, minor, glsl := 4, 5, 450
	if backend == "opengl" || backend == "native" {
		major, minor, glsl = 3, 3, 330
	}
	args := []string{
		"--label", profile,
		"--major", strconv.Itoa(major),
		"--minor", strconv.Itoa(minor),
		"--glsl", strconv.Itoa(glsl),
		"--width", strconv.Itoa(res.Width),
		"--height", strconv.Itoa(res.Height),
		"--frames", strconv.Itoa(frames),
		"--shaders", strconv.Itoa(shaders),
		"--contexts", strconv.Itoa(contexts),
	}
	if _, err := os.Stat(benchBin); err != nil {
		return "", nil, fmt.Errorf("bench binary not found: %s", benchBin)
	}
	plan, err := buildPlan(LaunchOptions{
		Profile: profile,
		Backend: backend,
		Quiet:   true,
	}, append([]string{benchBin}, args...))
	if err != nil {
		return "", nil, err
	}
	env := mergeEnv(plan.Set, plan.Unset)
	cmd := exec.Command(plan.Command[0], plan.Command[1:]...)
	cmd.Env = env
	out, err := cmd.CombinedOutput()
	if err != nil {
		return string(out), plan.Warnings, fmt.Errorf("%v: %s", err, strings.TrimSpace(string(out)))
	}
	return string(out), plan.Warnings, nil
}

func cmdBench(args []string) int {
	profilesArg := strings.Join(defaultProfileOrder, ",")
	resArg := "640x360,854x480,1280x720,1366x768,1920x1080"
	runs := 2
	frames := 180
	shaders := 10
	contexts := 5
	outMD := ""
	outJSON := ""

	for i := 0; i < len(args); i++ {
		a := args[i]
		if a == "--help" || a == "-h" {
			fmt.Println("usage: neko bench [--profiles LIST] [--resolutions LIST] [--runs N] [--frames N]")
			fmt.Println("                  [--shaders N] [--contexts N] [--out FILE.md] [--json FILE.json]")
			return 0
		}
		need := func() (string, bool) {
			if i+1 >= len(args) {
				fmt.Fprintf(os.Stderr, "error: %s needs a value\n", a)
				return "", false
			}
			i++
			return args[i], true
		}
		var v string
		var ok bool
		switch {
		case a == "--profiles":
			if v, ok = need(); !ok {
				return 2
			}
			profilesArg = v
		case strings.HasPrefix(a, "--profiles="):
			profilesArg = strings.TrimPrefix(a, "--profiles=")
		case a == "--resolutions":
			if v, ok = need(); !ok {
				return 2
			}
			resArg = v
		case strings.HasPrefix(a, "--resolutions="):
			resArg = strings.TrimPrefix(a, "--resolutions=")
		case a == "--runs":
			if v, ok = need(); !ok {
				return 2
			}
			n, err := strconv.Atoi(v)
			if err != nil || n < 1 {
				fmt.Fprintln(os.Stderr, "error: --runs must be a positive integer")
				return 2
			}
			runs = n
		case a == "--frames":
			if v, ok = need(); !ok {
				return 2
			}
			n, err := strconv.Atoi(v)
			if err != nil || n < 1 {
				fmt.Fprintln(os.Stderr, "error: --frames must be a positive integer")
				return 2
			}
			frames = n
		case a == "--shaders":
			if v, ok = need(); !ok {
				return 2
			}
			n, err := strconv.Atoi(v)
			if err != nil || n < 1 {
				fmt.Fprintln(os.Stderr, "error: --shaders must be a positive integer")
				return 2
			}
			shaders = n
		case a == "--contexts":
			if v, ok = need(); !ok {
				return 2
			}
			n, err := strconv.Atoi(v)
			if err != nil || n < 1 {
				fmt.Fprintln(os.Stderr, "error: --contexts must be a positive integer")
				return 2
			}
			contexts = n
		case a == "--out":
			if v, ok = need(); !ok {
				return 2
			}
			outMD = v
		case strings.HasPrefix(a, "--out="):
			outMD = strings.TrimPrefix(a, "--out=")
		case a == "--json":
			if v, ok = need(); !ok {
				return 2
			}
			outJSON = v
		case strings.HasPrefix(a, "--json="):
			outJSON = strings.TrimPrefix(a, "--json=")
		default:
			fmt.Fprintf(os.Stderr, "error: unknown flag %q for bench\n", a)
			return 2
		}
	}

	profiles := loadProfiles()
	profList := splitList(profilesArg)
	if len(profList) == 0 {
		fmt.Fprintln(os.Stderr, "error: --profiles is empty")
		return 2
	}
	for _, p := range profList {
		if _, ok := profiles[p]; !ok {
			known := make([]string, 0, len(profiles))
			for k := range profiles {
				known = append(known, k)
			}
			sort.Strings(known)
			fmt.Fprintf(os.Stderr, "error: unknown profile %q (available: %s)\n", p, strings.Join(known, ", "))
			return 2
		}
	}
	resList, err := parseResolutions(resArg)
	if err != nil {
		fmt.Fprintf(os.Stderr, "error: %v\n", err)
		return 2
	}
	benchBin := findBenchBin()
	if benchBin == "" {
		fmt.Fprintln(os.Stderr, "error: bench_gl not found (build with ./build.sh build, install nekorender, or set NEKO_BENCH_BIN)")
		return 1
	}
	if os.Getenv("DISPLAY") == "" {
		fmt.Fprintln(os.Stderr, "error: DISPLAY is not set; GL benchmark needs an X display")
		return 1
	}

	hostname, _ := os.Hostname()
	cpuModel, _ := cpuInfo()
	glDriver := ""
	if os.Getenv("DISPLAY") != "" {
		if out, ok := runCapture("glxinfo", "-B"); ok {
			for _, line := range strings.Split(out, "\n") {
				if strings.HasPrefix(strings.TrimSpace(line), "OpenGL renderer string:") {
					glDriver = strings.TrimSpace(strings.TrimPrefix(strings.TrimSpace(line), "OpenGL renderer string:"))
				}
			}
		}
	}
	report := benchReport{
		GeneratedAt: time.Now().UTC().Format(time.RFC3339),
		Host:        hostname,
		OS:          osRelease(),
		Kernel:      readFirstLine("/proc/sys/kernel/osrelease"),
		CPU:         cpuModel,
		Driver:      glDriver,
		Profiles:    profList,
		Resolutions: func() []string {
			o := make([]string, 0, len(resList))
			for _, r := range resList {
				o = append(o, r.String())
			}
			return o
		}(),
		Frames:   frames,
		Runs:     runs,
		Shaders:  shaders,
		Contexts: contexts,
	}

	fmt.Printf("NekoFPS benchmark: profiles=%s resolutions=%s runs=%d frames=%d shaders=%d contexts=%d\n",
		strings.Join(profList, ","), resArg, runs, frames, shaders, contexts)
	fmt.Printf("  bench=%s\n", benchBin)
	if report.Driver != "" {
		fmt.Printf("  gl_driver=%s\n", report.Driver)
	}

	anyFailed := false
	anyIncorrect := false
	for _, profName := range profList {
		prof := profiles[profName]
		backend := prof.Values["backend"]
		if backend == "" {
			backend = "opengl"
		}
		for _, res := range resList {
			var samples []benchSample
			var warnings []string
			failed := 0
			lastErr := ""
			for r := 0; r < runs; r++ {
				out, warns, err := runBenchOne(benchBin, profName, backend, res, frames, shaders, contexts)
				warnings = warns
				if err != nil {
					failed++
					lastErr = err.Error()
					fmt.Fprintf(os.Stderr, "  FAIL %s %s run %d: %s\n", profName, res, r+1, err)
					continue
				}
				s, perr := parseBenchOutput(out)
				if perr != nil {
					failed++
					lastErr = perr.Error()
					fmt.Fprintf(os.Stderr, "  FAIL %s %s run %d: %s\n", profName, res, r+1, perr)
					continue
				}
				samples = append(samples, s)
			}
			_ = warnings
			res2 := benchResult{
				Profile:     profName,
				Backend:     backend,
				Resolution:  res.String(),
				Runs:        runs,
				Frames:      frames,
				FailedRuns:  failed,
				ErrorDetail: lastErr,
			}
			if len(samples) == 0 {
				anyFailed = true
				report.Results = append(report.Results, res2)
				continue
			}
			ctx := make([]float64, 0, len(samples))
			shd := make([]float64, 0, len(samples))
			cpu := make([]float64, 0, len(samples))
			mean := make([]float64, 0, len(samples))
			med := make([]float64, 0, len(samples))
			p95 := make([]float64, 0, len(samples))
			p99 := make([]float64, 0, len(samples))
			minv := make([]float64, 0, len(samples))
			maxv := make([]float64, 0, len(samples))
			fps := make([]float64, 0, len(samples))
			low := make([]float64, 0, len(samples))
			rss := make([]int64, 0, len(samples))
			allCorrect := true
			for _, s := range samples {
				ctx = append(ctx, s.ContextMs)
				shd = append(shd, s.ShaderMs)
				cpu = append(cpu, s.CPUMs)
				mean = append(mean, s.FrameMs)
				med = append(med, s.MedianMs)
				p95 = append(p95, s.P95Ms)
				p99 = append(p99, s.P99Ms)
				minv = append(minv, s.MinMs)
				maxv = append(maxv, s.MaxMs)
				fps = append(fps, s.FPS)
				low = append(low, s.FPS1pctLow)
				rss = append(rss, s.RSSKB)
				if !s.Correct {
					allCorrect = false
				}
			}
			last := samples[len(samples)-1]
			res2.Version = last.Version
			res2.ContextMs = medianFloat(ctx)
			res2.ShaderMs = medianFloat(shd)
			res2.CPUMs = medianFloat(cpu)
			res2.FrameMs = medianFloat(mean)
			res2.MedianMs = medianFloat(med)
			res2.P95Ms = medianFloat(p95)
			res2.P99Ms = medianFloat(p99)
			res2.MinMs = medianFloat(minv)
			res2.MaxMs = medianFloat(maxv)
			res2.FPS = medianFloat(fps)
			res2.FPS1pctLow = medianFloat(low)
			res2.RSSKB = medianInt64(rss)
			res2.Correct = last.Correct
			res2.Pixel = last.Pixel
			res2.AllCorrect = allCorrect
			if failed > 0 {
				anyFailed = true
			}
			if !allCorrect {
				anyIncorrect = true
			}
			report.Results = append(report.Results, res2)
			fmt.Printf("  %-12s %-9s fps=%7.2f 1%%low=%7.2f mean=%6.3fms p95=%6.3fms p99=%6.3fms shader=%5.2fms correct=%v runs=%d/%d\n",
				profName, res, res2.FPS, res2.FPS1pctLow, res2.FrameMs, res2.P95Ms, res2.P99Ms,
				res2.ShaderMs, res2.AllCorrect, len(samples), runs)
		}
	}

	fmt.Println("\nNekoFPS summary (median across runs):")
	printBenchTable(report.Results, false)

	if outMD != "" {
		if err := os.WriteFile(outMD, []byte(renderBenchMarkdown(report)), 0o644); err != nil {
			fmt.Fprintf(os.Stderr, "error: writing %s: %v\n", outMD, err)
			return 1
		}
		fmt.Printf("\nwrote markdown report: %s\n", outMD)
	}
	if outJSON != "" {
		b, err := json.MarshalIndent(report, "", "  ")
		if err != nil {
			fmt.Fprintf(os.Stderr, "error: encoding json: %v\n", err)
			return 1
		}
		if err := os.WriteFile(outJSON, append(b, '\n'), 0o644); err != nil {
			fmt.Fprintf(os.Stderr, "error: writing %s: %v\n", outJSON, err)
			return 1
		}
		fmt.Printf("wrote json report: %s\n", outJSON)
	}
	if anyFailed {
		fmt.Fprintln(os.Stderr, "error: one or more benchmark runs failed")
		return 1
	}
	if anyIncorrect {
		fmt.Fprintln(os.Stderr, "error: one or more benchmark runs produced incorrect pixels")
		return 1
	}
	return 0
}

func printBenchTable(results []benchResult, markdown bool) {
	if markdown {
		fmt.Println("| profile | resolution | fps | 1% low | mean ms | p50 ms | p95 ms | p99 ms | cpu ms | shader ms | ctx ms | rss KB | correct | runs |")
		fmt.Println("| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: |")
	} else {
		fmt.Printf("  %-12s %-9s %9s %9s %9s %9s %9s %9s %8s %8s %7s %8s %-7s %s\n",
			"profile", "res", "fps", "1%low", "mean_ms", "p50_ms", "p95_ms", "p99_ms", "cpu_ms", "shader", "ctx_ms", "rss_kb", "correct", "runs")
	}
	for _, r := range results {
		ok := "FAIL"
		if r.AllCorrect && r.FailedRuns == 0 {
			ok = "yes"
		} else if r.FailedRuns > 0 && r.Runs == r.FailedRuns {
			ok = "ERROR"
		}
		runStr := fmt.Sprintf("%d/%d", r.Runs-r.FailedRuns, r.Runs)
		if markdown {
			fmt.Printf("| %s | %s | %.2f | %.2f | %.3f | %.3f | %.3f | %.3f | %.4f | %.2f | %.2f | %d | %s | %s |\n",
				r.Profile, r.Resolution, r.FPS, r.FPS1pctLow, r.FrameMs, r.MedianMs, r.P95Ms, r.P99Ms,
				r.CPUMs, r.ShaderMs, r.ContextMs, r.RSSKB, ok, runStr)
		} else {
			fmt.Printf("  %-12s %-9s %9.2f %9.2f %9.3f %9.3f %9.3f %9.3f %8.4f %8.2f %7.2f %8d %-7s %s\n",
				r.Profile, r.Resolution, r.FPS, r.FPS1pctLow, r.FrameMs, r.MedianMs, r.P95Ms, r.P99Ms,
				r.CPUMs, r.ShaderMs, r.ContextMs, r.RSSKB, ok, runStr)
		}
	}
}

func renderBenchMarkdown(rep benchReport) string {
	var b strings.Builder
	fmt.Fprintf(&b, "# NekoFPS benchmark report\n\n")
	fmt.Fprintf(&b, "- generated: %s\n", rep.GeneratedAt)
	fmt.Fprintf(&b, "- host: %s\n", rep.Host)
	fmt.Fprintf(&b, "- os: %s\n", rep.OS)
	fmt.Fprintf(&b, "- kernel: %s\n", rep.Kernel)
	fmt.Fprintf(&b, "- cpu: %s\n", rep.CPU)
	fmt.Fprintf(&b, "- gl driver: %s\n", rep.Driver)
	fmt.Fprintf(&b, "- profiles: %s\n", strings.Join(rep.Profiles, ", "))
	fmt.Fprintf(&b, "- resolutions: %s\n", strings.Join(rep.Resolutions, ", "))
	fmt.Fprintf(&b, "- runs per cell: %d, frames per run: %d, shaders: %d, contexts: %d\n\n",
		rep.Runs, rep.Frames, rep.Shaders, rep.Contexts)
	fmt.Fprintf(&b, "Values are medians across runs of the benchmark harness. `fps` is computed from\n")
	fmt.Fprintf(&b, "mean frame time, `1%% low` from p99 frame time, and `correct` verifies a\n")
	fmt.Fprintf(&b, "centre-pixel read-back against the expected shader output.\n\n")
	fmt.Fprintf(&b, "| profile | resolution | fps | 1%% low | mean ms | p50 ms | p95 ms | p99 ms | cpu ms | shader ms | ctx ms | rss KB | correct | runs |\n")
	fmt.Fprintf(&b, "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: |\n")
	for _, r := range rep.Results {
		ok := "FAIL"
		if r.AllCorrect && r.FailedRuns == 0 {
			ok = "yes"
		} else if r.FailedRuns > 0 && r.Runs == r.FailedRuns {
			ok = "ERROR"
		}
		runStr := fmt.Sprintf("%d/%d", r.Runs-r.FailedRuns, r.Runs)
		fmt.Fprintf(&b, "| %s | %s | %.2f | %.2f | %.3f | %.3f | %.3f | %.3f | %.4f | %.2f | %.2f | %d | %s | %s |\n",
			r.Profile, r.Resolution, r.FPS, r.FPS1pctLow, r.FrameMs, r.MedianMs, r.P95Ms, r.P99Ms,
			r.CPUMs, r.ShaderMs, r.ContextMs, r.RSSKB, ok, runStr)
	}
	fmt.Fprintf(&b, "\nNotes:\n")
	fmt.Fprintf(&b, "- Measured locally; numbers vary with CPU frequency scaling, desktop compositor and background load.\n")
	fmt.Fprintf(&b, "- `faithful` runs native GL 3.3 Core without the shim. The other profiles run GL 4.5 requests translated by libneko_gl45.so.\n")
	fmt.Fprintf(&b, "- HD Graphic 3000 is fill-rate bound at higher resolutions; 1920x1080 is expected to drop sharply versus 640x360.\n")
	fmt.Fprintf(&b, "- Single-frame p99 spikes at low frame counts can distort 1%% low; use more frames for stability.\n")
	return b.String()
}
