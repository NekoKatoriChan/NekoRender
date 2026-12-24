/*
 * NekoRender — OpenGL 4.5 -> 3.3 translation layer (public API).
 *
 * Loaded into a process with LD_PRELOAD. There is no link-time dependency.
 * The shim intercepts glX/GL entry points used by the application and maps
 * the OpenGL 4.5 subset it understands onto OpenGL 3.3 Core. Anything it
 * cannot map is reported with a clear error instead of being silently faked.
 */
#ifndef NEKO_GL45_H
#define NEKO_GL45_H

#ifdef __cplusplus
extern "C" {
#endif

#define NEKO_GL45_VERSION_MAJOR 0
#define NEKO_GL45_VERSION_MINOR 1
#define NEKO_GL45_VERSION_STRING "0.1.0"

/* Environment switches understood by the shim. */
#define NEKO_GL45_ENV_VERBOSE     "NEKO_GL45_VERBOSE"
#define NEKO_GL45_ENV_DISABLE     "NEKO_GL45_DISABLE"
#define NEKO_GL45_ENV_FORCE_SPOOF "NEKO_GL45_FORCE_SPOOF"
#define NEKO_GL45_ENV_PREFIX      "NEKO_GL45_PREFIX"

/* Version string of the loaded shim (always safe to call). */
const char *neko_gl45_version(void);

/* Human readable description of the translation target. */
const char *neko_gl45_backend_info(void);

/*
 * Feature classification reported by the shim:
 *   1  = implemented by the shim
 *   0  = rejected / unsupported (callers get an error)
 */
int neko_gl45_supports(const char *feature);

#ifdef __cplusplus
}
#endif

#endif
