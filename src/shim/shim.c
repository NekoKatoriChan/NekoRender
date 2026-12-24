/*
 * NekoRender GL 4.5 -> 3.3 shim: interposition, context downgrade, spoofing.
 *
 * Loaded with LD_PRELOAD. All "real" GL entry points are resolved without
 * going through our own hooks (RTLD_NEXT first, then the GLVND loader).
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES 1
#define GLX_GLXEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>

#include "shim_internal.h"
#include "neko_gl45/neko_gl45.h"

#define NK_SPOOF_VERSION "4.5 (Core Profile) NekoRender (GL 3.3 translated)"
#define NK_SPOOF_GLSL    "4.50"

static int g_spoof = 0;
static int g_disabled = -1;
static int g_verbose = -1;

static void *(*g_real_getproc)(const GLubyte *) = NULL;
static void *(*g_real_getproc_arb)(const GLubyte *) = NULL;

static void *(*p_real_getstring)(GLenum) = NULL;
static const GLubyte *(*p_real_getstringi)(GLenum, GLuint) = NULL;
static void (*p_real_getintegerv)(GLenum, GLint *) = NULL;
static void (*p_real_glshadersource)(GLuint, GLsizei, const GLchar *const *, const GLint *) = NULL;
static void (*p_real_attachshader)(GLuint, GLuint) = NULL;
static void (*p_real_linkprogram)(GLuint) = NULL;
static void (*p_real_deleteshader)(GLuint) = NULL;
static void (*p_real_deleteprogram)(GLuint) = NULL;

/* ------------------------------------------------------------------ */
/* real symbol resolution                                             */
/* ------------------------------------------------------------------ */

static void *open_handle(const char *name) {
    void *h = dlopen(name, RTLD_NOW | RTLD_LOCAL);
    if (!h)
        h = dlopen(name, RTLD_LAZY | RTLD_LOCAL);
    return h;
}

static void init_real_getproc(void) {
    if (g_real_getproc)
        return;
    g_real_getproc = (void *(*)(const GLubyte *))dlsym(RTLD_NEXT, "glXGetProcAddress");
    g_real_getproc_arb = (void *(*)(const GLubyte *))dlsym(RTLD_NEXT, "glXGetProcAddressARB");
    if (!g_real_getproc || !g_real_getproc_arb) {
        static void *h_glx = NULL;
        static void *h_gl = NULL;
        if (!h_glx)
            h_glx = open_handle("libGLX.so.0");
        if (!h_gl)
            h_gl = open_handle("libGL.so.1");
        if (!g_real_getproc && h_glx)
            g_real_getproc = (void *(*)(const GLubyte *))dlsym(h_glx, "glXGetProcAddress");
        if (!g_real_getproc && h_gl)
            g_real_getproc = (void *(*)(const GLubyte *))dlsym(h_gl, "glXGetProcAddress");
        if (!g_real_getproc_arb && h_glx)
            g_real_getproc_arb = (void *(*)(const GLubyte *))dlsym(h_glx, "glXGetProcAddressARB");
        if (!g_real_getproc_arb && h_gl)
            g_real_getproc_arb = (void *(*)(const GLubyte *))dlsym(h_gl, "glXGetProcAddressARB");
        if (!g_real_getproc)
            g_real_getproc = g_real_getproc_arb;
        if (!g_real_getproc_arb)
            g_real_getproc_arb = g_real_getproc;
    }
}

void *nk_real_proc(const char *name) {
    if (!name)
        return NULL;
    void *p = dlsym(RTLD_NEXT, name);
    if (p)
        return p;

    static void *h_gl = NULL, *h_glx = NULL;
    if (!h_gl)
        h_gl = open_handle("libGL.so.1");
    if (!h_glx)
        h_glx = open_handle("libGLX.so.0");
    if (h_gl) {
        p = dlsym(h_gl, name);
        if (p)
            return p;
    }
    if (h_glx) {
        p = dlsym(h_glx, name);
        if (p)
            return p;
    }

    init_real_getproc();
    if (g_real_getproc)
        p = g_real_getproc((const GLubyte *)name);
    if (!p && g_real_getproc_arb)
        p = g_real_getproc_arb((const GLubyte *)name);
    return p;
}

/* ------------------------------------------------------------------ */
/* logging / environment                                              */
/* ------------------------------------------------------------------ */

static int env_truthy(const char *name) {
    const char *v = getenv(name);
    if (!v || !*v || !strcmp(v, "0") || !strcmp(v, "false") || !strcmp(v, "no"))
        return 0;
    return 1;
}

static int verbose_on(void) {
    if (g_verbose < 0)
        g_verbose = env_truthy(NEKO_GL45_ENV_VERBOSE);
    return g_verbose;
}

static int disabled_on(void) {
    if (g_disabled < 0)
        g_disabled = env_truthy(NEKO_GL45_ENV_DISABLE);
    return g_disabled;
}

void nk_log(const char *fmt, ...) {
    if (!verbose_on())
        return;
    va_list ap;
    va_start(ap, fmt);
    fputs("[neko_gl45] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    fflush(stderr);
    va_end(ap);
}

int nk_spoof_enabled(void) {
    if (env_truthy(NEKO_GL45_ENV_FORCE_SPOOF))
        return 1;
    return g_spoof;
}

/* ------------------------------------------------------------------ */
/* extension spoofing                                                 */
/* ------------------------------------------------------------------ */

static const char *const k_extra_exts[] = {
    "GL_ARB_direct_state_access",
    "GL_ARB_texture_storage",
    "GL_ARB_clear_texture",
};
#define NK_NUM_EXTRA ((int)(sizeof(k_extra_exts) / sizeof(k_extra_exts[0])))

static char g_ext_string[32768];
static const char *g_ext_added[NK_NUM_EXTRA];
static int g_ext_added_count = 0;
static int g_real_ext_count = 0;
static int g_ext_built = 0;

static void ensure_ext_built(void) {
    if (g_ext_built)
        return;
    g_ext_built = 1;
    g_real_ext_count = 0;
    g_ext_added_count = 0;
    g_ext_string[0] = '\0';

    if (!p_real_getintegerv)
        p_real_getintegerv = (void (*)(GLenum, GLint *))nk_real_proc("glGetIntegerv");
    if (!p_real_getstringi)
        p_real_getstringi = (const GLubyte *(*)(GLenum, GLuint))nk_real_proc("glGetStringi");
    if (!p_real_getstring)
        p_real_getstring = (void *(*)(GLenum))nk_real_proc("glGetString");

    size_t used = 0;
    int realn = 0;
    if (p_real_getintegerv) {
        GLint v = 0;
        p_real_getintegerv(GL_NUM_EXTENSIONS, &v);
        if (v > 0)
            realn = (int)v;
    }
    if (realn > 0 && p_real_getstringi) {
        for (int i = 0; i < realn; i++) {
            const char *e = (const char *)p_real_getstringi(GL_EXTENSIONS, (GLuint)i);
            if (!e)
                continue;
            g_real_ext_count++;
            size_t n = strlen(e);
            if (used + n + 2 < sizeof(g_ext_string)) {
                memcpy(g_ext_string + used, e, n);
                used += n;
                g_ext_string[used++] = ' ';
                g_ext_string[used] = '\0';
            }
        }
    } else if (p_real_getstring) {
        /* Legacy context: GL_EXTENSIONS via glGetString. */
        GLenum saved_err = glGetError();
        (void)saved_err;
        const char *e = (const char *)p_real_getstring(GL_EXTENSIONS);
        if (e && *e) {
            size_t n = strlen(e);
            if (n + 2 < sizeof(g_ext_string)) {
                memcpy(g_ext_string, e, n);
                used = n;
                g_ext_string[used++] = ' ';
                g_ext_string[used] = '\0';
            }
        }
    }

    for (int i = 0; i < NK_NUM_EXTRA; i++) {
        const char *e = k_extra_exts[i];
        int dup = 0;
        if (p_real_getstringi && realn > 0) {
            for (int j = 0; j < realn; j++) {
                const char *r = (const char *)p_real_getstringi(GL_EXTENSIONS, (GLuint)j);
                if (r && !strcmp(r, e)) {
                    dup = 1;
                    break;
                }
            }
        } else {
            char pat[96];
            snprintf(pat, sizeof(pat), " %s ", e);
            char hay[sizeof(g_ext_string) + 2];
            snprintf(hay, sizeof(hay), " %s ", g_ext_string);
            if (strstr(hay, pat))
                dup = 1;
        }
        if (dup)
            continue;
        g_ext_added[g_ext_added_count++] = e;
        size_t n = strlen(e);
        if (used + n + 2 < sizeof(g_ext_string)) {
            memcpy(g_ext_string + used, e, n);
            used += n;
            g_ext_string[used++] = ' ';
            g_ext_string[used] = '\0';
        }
    }
    if (used > 0)
        g_ext_string[used - 1] = '\0';
    nk_log("extension list: %d real + %d emulated", g_real_ext_count, g_ext_added_count);
}

/* ------------------------------------------------------------------ */
/* context creation                                                   */
/* ------------------------------------------------------------------ */

typedef GLXContext (*PFN_create_attribs)(Display *, GLXFBConfig, GLXContext, Bool, const int *);

#ifndef GLX_CONTEXT_MAJOR_VERSION_ARB
#define GLX_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define GLX_CONTEXT_MINOR_VERSION_ARB 0x2092
#define GLX_CONTEXT_FLAGS_ARB 0x2094
#define GLX_CONTEXT_PROFILE_MASK_ARB 0x9126
#endif

static GLXContext try_attribs(PFN_create_attribs real, Display *dpy, GLXFBConfig cfg,
                              GLXContext share, Bool direct, int major, int minor,
                              int profile, int flags) {
    int a[11];
    int n = 0;
    a[n++] = GLX_CONTEXT_MAJOR_VERSION_ARB;
    a[n++] = major;
    a[n++] = GLX_CONTEXT_MINOR_VERSION_ARB;
    a[n++] = minor;
    if (profile) {
        a[n++] = GLX_CONTEXT_PROFILE_MASK_ARB;
        a[n++] = profile;
    }
    if (flags) {
        a[n++] = GLX_CONTEXT_FLAGS_ARB;
        a[n++] = flags;
    }
    a[n++] = 0;
    return real(dpy, cfg, share, direct, a);
}

GLXContext glXCreateContextAttribsARB(Display *dpy, GLXFBConfig config, GLXContext share_context,
                                      Bool direct, const int *attrib_list) {
    PFN_create_attribs real = (PFN_create_attribs)nk_real_proc("glXCreateContextAttribsARB");
    if (!real) {
        nk_log("real glXCreateContextAttribsARB unavailable");
        return NULL;
    }
    if (disabled_on() || !attrib_list)
        return real(dpy, config, share_context, direct, attrib_list);

    int major = 0, minor = 0, flags = 0, profile = 0;
    for (int i = 0; attrib_list[i] != 0; i += 2) {
        switch (attrib_list[i]) {
        case GLX_CONTEXT_MAJOR_VERSION_ARB:
            major = attrib_list[i + 1];
            break;
        case GLX_CONTEXT_MINOR_VERSION_ARB:
            minor = attrib_list[i + 1];
            break;
        case GLX_CONTEXT_FLAGS_ARB:
            flags = attrib_list[i + 1];
            break;
        case GLX_CONTEXT_PROFILE_MASK_ARB:
            profile = attrib_list[i + 1];
            break;
        default:
            break;
        }
    }

    int wants_high = (major > 3) || (major == 3 && minor > 3);
    if (!wants_high) {
        GLXContext ctx = real(dpy, config, share_context, direct, attrib_list);
        if (ctx) {
            nk_log("context %d.%d created natively", major, minor);
            g_spoof = env_truthy(NEKO_GL45_ENV_FORCE_SPOOF);
        }
        return ctx;
    }

    const int CORE = GLX_CONTEXT_CORE_PROFILE_BIT_ARB;
    const int COMPAT = GLX_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB;
    int want_profile = profile ? profile : CORE;
    struct {
        int major, minor, profile;
    } tries[6];
    int nt = 0;
    tries[nt++] = (typeof(tries[0])){3, 3, want_profile};
    tries[nt++] = (typeof(tries[0])){3, 3, COMPAT};
    tries[nt++] = (typeof(tries[0])){3, 3, CORE};
    tries[nt++] = (typeof(tries[0])){3, 2, CORE};
    tries[nt++] = (typeof(tries[0])){3, 1, 0};
    tries[nt++] = (typeof(tries[0])){0, 0, 0};

    nk_log("requested GL %d.%d (profile 0x%x); translating down", major, minor, profile);
    for (int i = 0; i < nt; i++) {
        if (tries[i].major == 0) {
            GLXContext ctx = real(dpy, config, share_context, direct, NULL);
            if (ctx) {
                g_spoof = 1;
                nk_log("context fallback: legacy attribs");
                return ctx;
            }
            continue;
        }
        GLXContext ctx = try_attribs(real, dpy, config, share_context, direct, tries[i].major,
                                     tries[i].minor, tries[i].profile, flags);
        if (ctx) {
            g_spoof = 1;
            nk_log("context fallback: %d.%d profile 0x%x (requested %d.%d)", tries[i].major,
                   tries[i].minor, tries[i].profile, major, minor);
            return ctx;
        }
    }
    nk_log("failed to create a context even with fallbacks");
    return NULL;
}

/* ------------------------------------------------------------------ */
/* entry point dispatch                                               */
/* ------------------------------------------------------------------ */

static void *lookup_override(const char *name) {
#define OV(fn)                              \
    if (!strcmp(name, #fn))                \
        return (void *)(fn)
    OV(glXCreateContextAttribsARB);
    OV(glXGetProcAddress);
    OV(glXGetProcAddressARB);
    OV(glGetString);
    OV(glGetStringi);
    OV(glGetIntegerv);
    OV(glShaderSource);
    OV(glAttachShader);
    OV(glLinkProgram);
    OV(glDeleteShader);
    OV(glDeleteProgram);
#undef OV
    return nk_dsa_proc(name);
}

__GLXextFuncPtr glXGetProcAddressARB(const GLubyte *name) {
    if (!name)
        return NULL;
    init_real_getproc();
    if (!disabled_on()) {
        void *ov = lookup_override((const char *)name);
        if (ov)
            return (__GLXextFuncPtr)ov;
    }
    if (g_real_getproc_arb)
        return g_real_getproc_arb(name);
    return g_real_getproc ? (__GLXextFuncPtr)g_real_getproc(name) : NULL;
}

void (*glXGetProcAddress(const GLubyte *name))(void) {
    if (!name)
        return NULL;
    init_real_getproc();
    if (!disabled_on()) {
        void *ov = lookup_override((const char *)name);
        if (ov)
            return (void (*)(void))ov;
    }
    if (g_real_getproc)
        return (void (*)(void))g_real_getproc(name);
    return g_real_getproc_arb ? (void (*)(void))g_real_getproc_arb(name) : NULL;
}

/* ------------------------------------------------------------------ */
/* glGetString / glGetStringi / glGetIntegerv spoofing                */
/* ------------------------------------------------------------------ */

const GLubyte *glGetString(GLenum name) {
    if (!p_real_getstring)
        p_real_getstring = (void *(*)(GLenum))nk_real_proc("glGetString");
    if (disabled_on())
        return p_real_getstring ? (const GLubyte *)p_real_getstring(name) : NULL;

    if (nk_spoof_enabled()) {
        if (name == GL_VERSION) {
            nk_log("glGetString(GL_VERSION) -> %s", NK_SPOOF_VERSION);
            return (const GLubyte *)NK_SPOOF_VERSION;
        }
        if (name == GL_SHADING_LANGUAGE_VERSION)
            return (const GLubyte *)NK_SPOOF_GLSL;
        if (name == GL_EXTENSIONS) {
            ensure_ext_built();
            return (const GLubyte *)g_ext_string;
        }
    }
    return p_real_getstring ? (const GLubyte *)p_real_getstring(name) : NULL;
}

const GLubyte *glGetStringi(GLenum name, GLuint index) {
    if (!p_real_getstringi)
        p_real_getstringi = (const GLubyte *(*)(GLenum, GLuint))nk_real_proc("glGetStringi");
    if (!p_real_getstringi)
        return NULL;
    if (!disabled_on() && name == GL_EXTENSIONS && nk_spoof_enabled()) {
        ensure_ext_built();
        if (index < (GLuint)g_real_ext_count)
            return p_real_getstringi(name, index);
        GLuint k = index - (GLuint)g_real_ext_count;
        if (k < (GLuint)g_ext_added_count)
            return (const GLubyte *)g_ext_added[k];
        /* Out of range: forward so the real implementation raises the error. */
        return p_real_getstringi(name, index);
    }
    return p_real_getstringi(name, index);
}

void glGetIntegerv(GLenum pname, GLint *data) {
    if (!p_real_getintegerv)
        p_real_getintegerv = (void (*)(GLenum, GLint *))nk_real_proc("glGetIntegerv");
    if (!disabled_on() && nk_spoof_enabled()) {
        if (pname == GL_NUM_EXTENSIONS) {
            ensure_ext_built();
            *data = g_real_ext_count + g_ext_added_count;
            return;
        }
        if (pname == GL_MAJOR_VERSION) {
            *data = 4;
            return;
        }
        if (pname == GL_MINOR_VERSION) {
            *data = 5;
            return;
        }
        /* GL 4.2 atomic counters: the real 3.3 driver rejects these queries
         * with GL_INVALID_ENUM, leaving callers (wined3d) with zeroed or
         * stale values and disabling ARB_shader_atomic_counters. Report the
         * D3D11 minimum of 8 UAV/slot bindings. */
        if (pname == GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS ||
            pname == GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS ||
            pname == GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS) {
            *data = 8;
            return;
        }
        if (getenv("NEKO_TEST_SSBO") &&
            (pname == GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS ||
             pname == GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS ||
             pname == GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS)) {
            *data = 12;
            return;
        }
    }
    if (p_real_getintegerv)
        p_real_getintegerv(pname, data);
}

/* ------------------------------------------------------------------ */
/* shader / program hooks                                             */
/* ------------------------------------------------------------------ */

void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
    if (!p_real_glshadersource)
        p_real_glshadersource =
            (void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *))nk_real_proc("glShaderSource");
    if (!p_real_glshadersource || disabled_on() || count <= 0 || !string) {
        if (p_real_glshadersource)
            p_real_glshadersource(shader, count, string, length);
        return;
    }

    size_t total = 0;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i])
            continue;
        if (length && length[i] >= 0)
            total += (size_t)length[i];
        else
            total += strlen(string[i]);
    }
    char *src = (char *)malloc(total + 1);
    if (!src) {
        p_real_glshadersource(shader, count, string, length);
        return;
    }
    size_t pos = 0;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i])
            continue;
        size_t n;
        if (length && length[i] >= 0)
            n = (size_t)length[i];
        else
            n = strlen(string[i]);
        memcpy(src + pos, string[i], n);
        pos += n;
    }
    src[pos] = '\0';

    if (getenv("NEKO_DUMP_SHADERS")) {
        static int dump_idx = 0;
        char path[256];
        snprintf(path, sizeof(path), "/tmp/opencode/shaders2/%04d.glsl", dump_idx++);
        FILE *fp = fopen(path, "w");
        if (fp) { fwrite(src, 1, strlen(src), fp); fclose(fp); }
    }
    char *out = NULL;
    NkBindList binds = {0};
    nk_glsl_translate(src, &out, &binds);
    free(src);
    nk_glsl_set_shader_bindings(shader, &binds);
    nk_glsl_free_list(&binds);

    const GLchar *p = out ? out : (const GLchar *)"";
    GLint len = (GLint)strlen(p);
    p_real_glshadersource(shader, 1, &p, &len);
    free(out);
}

void glAttachShader(GLuint program, GLuint shader) {
    if (!p_real_attachshader)
        p_real_attachshader = (void (*)(GLuint, GLuint))nk_real_proc("glAttachShader");
    if (p_real_attachshader)
        p_real_attachshader(program, shader);
    if (!disabled_on())
        nk_glsl_attach(program, shader);
}

void glLinkProgram(GLuint program) {
    if (!p_real_linkprogram)
        p_real_linkprogram = (void (*)(GLuint))nk_real_proc("glLinkProgram");
    if (p_real_linkprogram)
        p_real_linkprogram(program);
    if (!disabled_on())
        nk_glsl_link(program);
}

void glDeleteShader(GLuint shader) {
    if (!p_real_deleteshader)
        p_real_deleteshader = (void (*)(GLuint))nk_real_proc("glDeleteShader");
    nk_glsl_clear_shader(shader);
    if (p_real_deleteshader)
        p_real_deleteshader(shader);
}

void glDeleteProgram(GLuint program) {
    if (!p_real_deleteprogram)
        p_real_deleteprogram = (void (*)(GLuint))nk_real_proc("glDeleteProgram");
    nk_glsl_clear_program(program);
    if (p_real_deleteprogram)
        p_real_deleteprogram(program);
}

/* ------------------------------------------------------------------ */
/* public introspection API                                           */
/* ------------------------------------------------------------------ */

const char *neko_gl45_version(void) {
    return NEKO_GL45_VERSION_STRING;
}

const char *neko_gl45_backend_info(void) {
    return "OpenGL 4.5 subset translated to OpenGL 3.3 Core / GLSL 3.30 (NekoRender)";
}

int neko_gl45_supports(const char *feature) {
    if (!feature)
        return 0;
    static const char *const yes[] = {
        "dsa.buffers", "dsa.textures", "dsa.vao", "dsa.framebuffers", "dsa.samplers",
        "glsl.450-subset", "texture-storage-1d", "texture-storage-2d",
        "texture-storage-3d", "dsa.texture-targets", "clear-texture",
        "texture-subimage", "texture-copy", "buffer-storage", "multi-bind",
    };
    for (size_t i = 0; i < sizeof(yes) / sizeof(yes[0]); i++)
        if (!strcmp(feature, yes[i]))
            return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* libepoxy / Wine dlsym bridge                                       */
/*                                                                    */
/* libepoxy (used by Blender and others) and Wine's winex11.drv do not */
/* call GL/GLX through the PLT; they dlopen() libGL.so.1 and dlsym()   */
/* symbols into their own dispatch table. Intercept dlsym only for     */
/* callers that live in those modules so their lookups see the shim's  */
/* exported GL/GLX symbols (especially glXGetProcAddress, which then   */
/* routes every opengl32/wined3d proc lookup through the shim) while   */
/* the shim's own RTLD_NEXT/handle lookups keep reaching the real      */
/* driver.                                                            */
/* ------------------------------------------------------------------ */

typedef void *(*nk_dlsym_fn)(void *, const char *);

static int nk_dlsym_bridge_caller(const char *fname) {
    if (!fname)
        return 0;
    return strstr(fname, "libepoxy") != NULL || strstr(fname, "winex11") != NULL ||
           strstr(fname, "wine/opengl32") != NULL || strstr(fname, "winex11.drv") != NULL;
}

static nk_dlsym_fn nk_get_real_dlsym(void) {
    static nk_dlsym_fn real_dlsym;
    if (!real_dlsym) {
        real_dlsym = (nk_dlsym_fn)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.34");
        if (!real_dlsym)
            real_dlsym = (nk_dlsym_fn)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.2.5");
    }
    return real_dlsym;
}

/* libc's own dlopen/dlclose, bypassing interposers such as Steam's
 * gameoverlayrenderer.so (which exports its own unversioned dlopen). */
static void *nk_libc_dlopen(const char *name, int flags) {
    static void *(*fn)(const char *, int);
    if (!fn) {
        fn = (void *(*)(const char *, int))dlvsym(RTLD_DEFAULT, "dlopen", "GLIBC_2.34");
        if (!fn)
            fn = (void *(*)(const char *, int))dlvsym(RTLD_DEFAULT, "dlopen", "GLIBC_2.2.5");
    }
    return fn ? fn(name, flags) : NULL;
}

static int nk_libc_dlclose(void *handle) {
    static int (*fn)(void *);
    if (!fn) {
        fn = (int (*)(void *))dlvsym(RTLD_DEFAULT, "dlclose", "GLIBC_2.34");
        if (!fn)
            fn = (int (*)(void *))dlvsym(RTLD_DEFAULT, "dlclose", "GLIBC_2.2.5");
    }
    return fn ? fn(handle) : -1;
}

struct nk_next_search {
    void *caller_base;
    int seen_caller;
    const char *symbol;
    void *result;
};

static int nk_next_search_cb(struct dl_phdr_info *info, size_t size, void *data) {
    struct nk_next_search *s = data;
    nk_dlsym_fn real_dlsym = nk_get_real_dlsym();
    (void)size;
    if (!real_dlsym)
        return 0;
    if (!s->seen_caller) {
        if ((void *)info->dlpi_addr == s->caller_base)
            s->seen_caller = 1;
        return 0;
    }
    if (!info->dlpi_name || !info->dlpi_name[0])
        return 0;
    void *h = nk_libc_dlopen(info->dlpi_name, RTLD_LAZY | RTLD_NOLOAD);
    if (!h)
        return 0;
    void *p = real_dlsym(h, s->symbol);
    nk_libc_dlclose(h);
    if (p) {
        s->result = p;
        return 1;
    }
    return 0;
}

/* glibc's dlsym resolves RTLD_NEXT relative to the caller of dlsym. When
 * dlsym is interposed (us), the caller is always inside this shim, so
 * RTLD_NEXT would start after the shim instead of after the real caller.
 * That breaks libraries like Steam's gameoverlayrenderer.so which also
 * interpose process functions and resolve their real targets with
 * dlsym(RTLD_NEXT, ...): they would get themselves and hang. Walk the
 * loaded-object list from the original caller onwards instead. */
static void *nk_dlsym_next_for_caller(void *caller_base, const char *symbol) {
    struct nk_next_search s;
    s.caller_base = caller_base;
    s.seen_caller = 0;
    s.symbol = symbol;
    s.result = NULL;
    dl_iterate_phdr(nk_next_search_cb, &s);
    return s.result;
}

/* Steam's gameoverlayrenderer.so also exports dlsym and relies on its own
 * dlsym wrapper having run once to lazily resolve close/read/open/dlopen.
 * When the shim is earlier in LD_PRELOAD, the overlay's PLT calls land in
 * our dlsym instead, so that lazy state is never initialized and its close()
 * wrapper silently does nothing (which hangs dash command substitution in
 * Steam's runtime scripts). Invoke the overlay's own dlsym once to let it
 * initialize itself. */
static int g_overlay_init_done = 0;
static int g_overlay_init_busy = 0;

struct nk_find_obj {
    const char *needle;
    uintptr_t base;
    const ElfW(Dyn) *dyn;
    int found;
};

static int nk_find_obj_cb(struct dl_phdr_info *info, size_t size, void *data) {
    struct nk_find_obj *f = data;
    (void)size;
    if (info->dlpi_name && info->dlpi_name[0] && strstr(info->dlpi_name, f->needle)) {
        f->base = (uintptr_t)info->dlpi_addr;
        for (ElfW(Half) i = 0; i < info->dlpi_phnum; i++) {
            if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
                f->dyn = (const ElfW(Dyn) *)(f->base + info->dlpi_phdr[i].p_vaddr);
                break;
            }
        }
        f->found = 1;
        return 1;
    }
    return 0;
}

/* Look up a dynamic symbol in an already-mapped object using its GNU hash
 * table. Avoids calling dlopen(), which is not safe while the object's own
 * constructors are still running (where our dlsym is first called). */
static void *nk_elf_lookup_gnu_hash(uintptr_t base, const ElfW(Dyn) *dyn, const char *name) {
    const ElfW(Sym) *symtab = NULL;
    const char *strtab = NULL;
    const uint32_t *gnu_hash = NULL;
    /* glibc relocates these DT_* pointers in place in the mapped dynamic
     * section, so d_ptr is normally already absolute. Only add the load
     * base if it still looks like a link-time virtual address. */
    for (const ElfW(Dyn) *d = dyn; d && d->d_tag != DT_NULL; d++) {
        uintptr_t p = d->d_un.d_ptr;
        if (base && p < base)
            p += base;
        switch (d->d_tag) {
        case DT_SYMTAB: symtab = (const ElfW(Sym) *)p; break;
        case DT_STRTAB: strtab = (const char *)p; break;
        case DT_GNU_HASH: gnu_hash = (const uint32_t *)p; break;
        default: break;
        }
    }
    if (!symtab || !strtab || !gnu_hash || !name || !name[0])
        return NULL;

    uint32_t nbuckets = gnu_hash[0];
    uint32_t symoffset = gnu_hash[1];
    uint32_t bloom_size = gnu_hash[2];
    uint32_t bloom_shift = gnu_hash[3];
    if (nbuckets == 0 || bloom_size == 0)
        return NULL;

    uint32_t h = 5381;
    for (const unsigned char *s = (const unsigned char *)name; *s; s++)
        h = (h << 5) + h + *s;

    const uint64_t *bloom = (const uint64_t *)(gnu_hash + 4);
    const uint32_t *buckets = (const uint32_t *)(bloom + bloom_size);
    const uint32_t *chains = buckets + nbuckets;

    uint64_t word = bloom[(h / 64) % bloom_size];
    uint64_t mask = (1ULL << (h % 64)) | (1ULL << ((h >> bloom_shift) % 64));
    if ((word & mask) != mask)
        return NULL;

    uint32_t idx = buckets[h % nbuckets];
    if (idx == 0 || idx < symoffset)
        return NULL;

    const ElfW(Sym) *sym = &symtab[idx];
    const uint32_t *chain = &chains[idx - symoffset];
    for (uint32_t guard = 0; guard < 100000; guard++, chain++, sym++) {
        if ((*chain & ~1u) == (h & ~1u)) {
            if (sym->st_shndx != SHN_UNDEF && strtab[sym->st_name] &&
                strcmp(strtab + sym->st_name, name) == 0)
                return (void *)(base + sym->st_value);
        }
        if (*chain & 1)
            break;
    }
    return NULL;
}

static int nk_caller_is_overlay(const char *fname) {
    return fname && strstr(fname, "gameoverlayrenderer") != NULL;
}

static void nk_overlay_ensure_init(void) {
    if (g_overlay_init_done || g_overlay_init_busy)
        return;
    g_overlay_init_busy = 1;
    struct nk_find_obj f;
    memset(&f, 0, sizeof(f));
    f.needle = "gameoverlayrenderer";
    dl_iterate_phdr(nk_find_obj_cb, &f);
    if (f.found && f.dyn) {
        void *(*ov_dlsym)(void *, const char *) =
            (void *(*)(void *, const char *))nk_elf_lookup_gnu_hash(f.base, f.dyn, "dlsym");
        if (ov_dlsym) {
            (void)ov_dlsym(RTLD_NEXT, "close");
        }
    }
    g_overlay_init_busy = 0;
    g_overlay_init_done = 1;
}

void *dlsym(void *handle, const char *symbol) {
    nk_dlsym_fn real_dlsym = nk_get_real_dlsym();
    if (!real_dlsym)
        return NULL;
    void *ra = __builtin_return_address(0);
    Dl_info info;
    int have_info = dladdr(ra, &info) ? 1 : 0;
    if (have_info && nk_caller_is_overlay(info.dli_fname))
        nk_overlay_ensure_init();
    if (handle != RTLD_NEXT && handle != RTLD_DEFAULT) {
        if (have_info && nk_dlsym_bridge_caller(info.dli_fname)) {
            if (!strncmp(symbol, "gl", 2) || !strncmp(symbol, "egl", 3)) {
                void *p = real_dlsym(RTLD_DEFAULT, symbol);
                if (p)
                    return p;
            }
        }
    }
    if (handle == RTLD_NEXT && have_info && info.dli_fbase) {
        void *p = nk_dlsym_next_for_caller(info.dli_fbase, symbol);
        if (p)
            return p;
    }
    return real_dlsym(handle, symbol);
}
