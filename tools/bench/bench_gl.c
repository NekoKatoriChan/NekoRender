/*
 * NekoRender micro-benchmark (X11/GLX, headless pbuffer).
 *
 * Measures:
 *   context_ms  - average time to create + make current + destroy a GLX context
 *   shader_ms   - average time to compile + link a shader pair
 *   frame_ms    - per-frame CPU+GPU wall time (glFinish each frame) drawing a
 *                 fullscreen textured quad with a UBO; reports mean/median/p95
 *   fps         - derived from mean frame_ms
 *   rss_kb      - peak RSS (VmHWM) at exit
 *
 * The same binary works natively (request 3.3) and under the shim
 * (request 4.5, GLSL 450) so bench.sh can compare both.
 *
 * usage:
 *   bench_gl [--major N] [--minor N] [--glsl V] [--frames N]
 *            [--shaders N] [--contexts N] [--width W] [--height H] [--label NAME]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>

typedef void (*PFN_VIEWPORT)(GLint, GLint, GLsizei, GLsizei);
typedef void (*PFN_CLEARCOLOR)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (*PFN_CLEAR)(GLbitfield);
typedef void (*PFN_FINISH)(void);
typedef GLenum (*PFN_GETERROR)(void);
typedef GLuint (*PFN_CREATESHADER)(GLenum);
typedef void (*PFN_SHADERSOURCE)(GLuint, GLsizei, const GLchar *const *, const GLint *);
typedef void (*PFN_COMPILESHADER)(GLuint);
typedef void (*PFN_GETSHADERIV)(GLuint, GLenum, GLint *);
typedef void (*PFN_GETSHADERINFOLOG)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void (*PFN_DELETESHADER)(GLuint);
typedef GLuint (*PFN_CREATEPROGRAM)(void);
typedef void (*PFN_ATTACHSHADER)(GLuint, GLuint);
typedef void (*PFN_LINKPROGRAM)(GLuint);
typedef void (*PFN_GETPROGRAMIV)(GLuint, GLenum, GLint *);
typedef void (*PFN_GETPROGRAMINFOLOG)(GLuint, GLsizei, GLsizei *, GLchar *);
typedef void (*PFN_DELETEPROGRAM)(GLuint);
typedef void (*PFN_USEPROGRAM)(GLuint);
typedef void (*PFN_GENBUFFERS)(GLsizei, GLuint *);
typedef void (*PFN_BINDBUFFER)(GLenum, GLuint);
typedef void (*PFN_BUFFERDATA)(GLenum, GLsizeiptr, const void *, GLenum);
typedef void (*PFN_BINDBUFFERBASE)(GLenum, GLuint, GLuint);
typedef void (*PFN_GENVERTEXARRAYS)(GLsizei, GLuint *);
typedef void (*PFN_BINDVERTEXARRAY)(GLuint);
typedef void (*PFN_ENABLEVERTEXATTRIBARRAY)(GLuint);
typedef void (*PFN_VERTEXATTRIBPOINTER)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *);
typedef void (*PFN_DRAWARRAYS)(GLenum, GLint, GLsizei);
typedef void (*PFN_GENTEXTURES)(GLsizei, GLuint *);
typedef void (*PFN_BINDTEXTURE)(GLenum, GLuint);
typedef void (*PFN_ACTIVETEXTURE)(GLenum);
typedef void (*PFN_TEXIMAGE2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum,
                               const void *);
typedef void (*PFN_TEXPARAMETERI)(GLenum, GLenum, GLint);
typedef void (*PFN_UNIFORMBLOCKBINDING)(GLuint, GLuint, GLuint);
typedef void (*PFN_DELETEBUFFERS)(GLsizei, const GLuint *);
typedef void (*PFN_GENFRAMEBUFFERS)(GLsizei, GLuint *);
typedef void (*PFN_BINDFRAMEBUFFER)(GLenum, GLuint);
typedef void (*PFN_FRAMEBUFFERTEXTURE2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef const GLubyte *(*PFN_GETSTRING)(GLenum);
typedef int (*PFN_XSWAPINTERVAL)(Display *, GLXDrawable, int);
typedef void (*PFN_READPIXELS)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
typedef void (*PFN_READBUFFER)(GLenum);

typedef GLXContext (*PFN_CREATE_CONTEXT_ATTRIBS)(Display *, GLXFBConfig, GLXContext, Bool,
                                                 const int *);
typedef void (*PFN_DESTROY_CONTEXT)(Display *, GLXContext);
typedef Bool (*PFN_MAKE_CONTEXT_CURRENT)(Display *, GLXDrawable, GLXDrawable, GLXContext);

#define DEFFN(var, type, name) \
    static type var; \
    if (!var) { var = (type)glXGetProcAddressARB((const GLubyte *)(name)); }

static double now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1e6;
}

static int cmp_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static long peak_rss_kb(void) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f)
        return -1;
    char line[256];
    long kb = -1;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "VmHWM:", 6) == 0) {
            sscanf(line + 6, "%ld", &kb);
            break;
        }
    }
    fclose(f);
    return kb;
}

static char *make_vs(int glsl, int *len) {
    char *s = malloc(512);
    *len = snprintf(s, 512,
        "#version %d core\n"
        "layout(location = 0) in vec2 pos;\n"
        "layout(location = 1) in vec2 uv;\n"
        "out vec2 vuv;\n"
        "void main() {\n"
        "    vuv = uv;\n"
        "    gl_Position = vec4(pos, 0.0, 1.0);\n"
        "}\n", glsl);
    return s;
}

static char *make_fs(int glsl, int *len) {
    char *s = malloc(1024);
    const char *block = glsl >= 450
        ? "layout(binding = 0) uniform Params { vec4 tint; } params;\n"
        : "uniform Params { vec4 tint; } params;\n";
    *len = snprintf(s, 1024,
        "#version %d core\n"
        "%s"
        "uniform sampler2D tex;\n"
        "in vec2 vuv;\n"
        "layout(location = 0) out vec4 outColor;\n"
        "void main() {\n"
        "    vec4 c = texture(tex, vuv);\n"
        "    c.rgb = c.rgb * params.tint.rgb + vec3(0.01);\n"
        "    c.a = 1.0;\n"
        "    outColor = c;\n"
        "}\n", glsl, block);
    return s;
}

int main(int argc, char **argv) {
    int major = 3, minor = 3, glsl = 330;
    int frames = 300, shaders = 20, contexts = 10;
    int width = 640, height = 480;
    const char *label = "bench";

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--major") && i + 1 < argc) major = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--minor") && i + 1 < argc) minor = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--glsl") && i + 1 < argc) glsl = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--shaders") && i + 1 < argc) shaders = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--contexts") && i + 1 < argc) contexts = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--width") && i + 1 < argc) width = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--height") && i + 1 < argc) height = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--label") && i + 1 < argc) label = argv[++i];
    }
    if (frames < 1) frames = 1;
    if (shaders < 1) shaders = 1;
    if (contexts < 1) contexts = 1;

    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "bench: cannot open X display\n");
        return 1;
    }

    int fb_attribs[] = {
        GLX_X_RENDERABLE, True,
        GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT,
        GLX_RENDER_TYPE, GLX_RGBA_BIT,
        GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_ALPHA_SIZE, 8,
        GLX_DEPTH_SIZE, 24,
        None,
    };
    int ncfg = 0;
    GLXFBConfig *cfgs = glXChooseFBConfig(dpy, DefaultScreen(dpy), fb_attribs, &ncfg);
    if (!cfgs || ncfg == 0) {
        fprintf(stderr, "bench: no GLX FBConfig\n");
        return 1;
    }
    GLXFBConfig cfg = cfgs[0];
    XFree(cfgs);

    int pb_attribs[] = {
        GLX_PBUFFER_WIDTH, width,
        GLX_PBUFFER_HEIGHT, height,
        None,
    };
    GLXPbuffer pbuf = glXCreatePbuffer(dpy, cfg, pb_attribs);
    if (!pbuf) {
        fprintf(stderr, "bench: cannot create pbuffer\n");
        return 1;
    }

    DEFFN(create_ctx, PFN_CREATE_CONTEXT_ATTRIBS, "glXCreateContextAttribsARB");
    DEFFN(destroy_ctx, PFN_DESTROY_CONTEXT, "glXDestroyContext");
    DEFFN(make_current, PFN_MAKE_CONTEXT_CURRENT, "glXMakeContextCurrent");
    if (!create_ctx || !destroy_ctx || !make_current) {
        fprintf(stderr, "bench: missing GLX context entry points\n");
        return 1;
    }

    int ctx_attribs[] = {
        GLX_CONTEXT_MAJOR_VERSION_ARB, major,
        GLX_CONTEXT_MINOR_VERSION_ARB, minor,
        GLX_CONTEXT_PROFILE_MASK_ARB, GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
        None,
    };

    /* ---- context creation ---- */
    double ctx_sum = 0.0;
    GLXContext ctx = NULL;
    for (int i = 0; i < contexts; i++) {
        double t0 = now_ms();
        ctx = create_ctx(dpy, cfg, NULL, True, ctx_attribs);
        if (!ctx) {
            fprintf(stderr, "bench: context creation failed (%d.%d)\n", major, minor);
            return 1;
        }
        if (!make_current(dpy, pbuf, pbuf, ctx)) {
            fprintf(stderr, "bench: make current failed\n");
            return 1;
        }
        if (i != contexts - 1) {
            make_current(dpy, None, None, NULL);
            destroy_ctx(dpy, ctx);
        }
        ctx_sum += now_ms() - t0;
    }
    double context_ms = ctx_sum / contexts;

    DEFFN(p_getstring, PFN_GETSTRING, "glGetString");
    DEFFN(p_createshader, PFN_CREATESHADER, "glCreateShader");
    DEFFN(p_shadersource, PFN_SHADERSOURCE, "glShaderSource");
    DEFFN(p_compileshader, PFN_COMPILESHADER, "glCompileShader");
    DEFFN(p_getshaderiv, PFN_GETSHADERIV, "glGetShaderiv");
    DEFFN(p_getshaderinfolog, PFN_GETSHADERINFOLOG, "glGetShaderInfoLog");
    DEFFN(p_deleteshader, PFN_DELETESHADER, "glDeleteShader");
    DEFFN(p_createprogram, PFN_CREATEPROGRAM, "glCreateProgram");
    DEFFN(p_attachshader, PFN_ATTACHSHADER, "glAttachShader");
    DEFFN(p_linkprogram, PFN_LINKPROGRAM, "glLinkProgram");
    DEFFN(p_getprogramiv, PFN_GETPROGRAMIV, "glGetProgramiv");
    DEFFN(p_getprograminfolog, PFN_GETPROGRAMINFOLOG, "glGetProgramInfoLog");
    DEFFN(p_deletprogram, PFN_DELETEPROGRAM, "glDeleteProgram");
    DEFFN(p_useprogram, PFN_USEPROGRAM, "glUseProgram");
    DEFFN(p_genbuffers, PFN_GENBUFFERS, "glGenBuffers");
    DEFFN(p_bindbuffer, PFN_BINDBUFFER, "glBindBuffer");
    DEFFN(p_bufferdata, PFN_BUFFERDATA, "glBufferData");
    DEFFN(p_bindbufferbase, PFN_BINDBUFFERBASE, "glBindBufferBase");
    DEFFN(p_genvaos, PFN_GENVERTEXARRAYS, "glGenVertexArrays");
    DEFFN(p_bindvao, PFN_BINDVERTEXARRAY, "glBindVertexArray");
    DEFFN(p_enableattr, PFN_ENABLEVERTEXATTRIBARRAY, "glEnableVertexAttribArray");
    DEFFN(p_attribptr, PFN_VERTEXATTRIBPOINTER, "glVertexAttribPointer");
    DEFFN(p_drawarrays, PFN_DRAWARRAYS, "glDrawArrays");
    DEFFN(p_gentextures, PFN_GENTEXTURES, "glGenTextures");
    DEFFN(p_bindtexture, PFN_BINDTEXTURE, "glBindTexture");
    DEFFN(p_activetexture, PFN_ACTIVETEXTURE, "glActiveTexture");
    DEFFN(p_teximage2d, PFN_TEXIMAGE2D, "glTexImage2D");
    DEFFN(p_texparami, PFN_TEXPARAMETERI, "glTexParameteri");
    DEFFN(p_uniblock, PFN_UNIFORMBLOCKBINDING, "glUniformBlockBinding");
    DEFFN(p_viewport, PFN_VIEWPORT, "glViewport");
    DEFFN(p_clearcolor, PFN_CLEARCOLOR, "glClearColor");
    DEFFN(p_clear, PFN_CLEAR, "glClear");
    DEFFN(p_finish, PFN_FINISH, "glFinish");
    DEFFN(p_geterror, PFN_GETERROR, "glGetError");
    if (!p_createshader || !p_useprogram || !p_drawarrays || !p_finish) {
        fprintf(stderr, "bench: missing GL entry points\n");
        return 1;
    }

    const char *ver = p_getstring ? (const char *)p_getstring(GL_VERSION) : "(null)";

    /* ---- shader compile/link ---- */
    int vslen = 0, fslen = 0;
    char *vssrc = make_vs(glsl, &vslen);
    char *fssrc = make_fs(glsl, &fslen);
    double sh_sum = 0.0;
    GLuint prog = 0;
    for (int i = 0; i < shaders; i++) {
        double t0 = now_ms();
        GLuint vs = p_createshader(GL_VERTEX_SHADER);
        const GLchar *v = vssrc;
        p_shadersource(vs, 1, &v, NULL);
        p_compileshader(vs);
        GLint ok = 0;
        p_getshaderiv(vs, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048] = "";
            p_getshaderinfolog(vs, sizeof(log), NULL, log);
            fprintf(stderr, "bench: vertex shader failed: %s\n", log);
            return 1;
        }
        GLuint fs = p_createshader(GL_FRAGMENT_SHADER);
        const GLchar *f = fssrc;
        p_shadersource(fs, 1, &f, NULL);
        p_compileshader(fs);
        p_getshaderiv(fs, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048] = "";
            p_getshaderinfolog(fs, sizeof(log), NULL, log);
            fprintf(stderr, "bench: fragment shader failed: %s\n", log);
            return 1;
        }
        GLuint p = p_createprogram();
        p_attachshader(p, vs);
        p_attachshader(p, fs);
        p_linkprogram(p);
        p_getprogramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[2048] = "";
            p_getprograminfolog(p, sizeof(log), NULL, log);
            fprintf(stderr, "bench: link failed: %s\n", log);
            return 1;
        }
        p_deleteshader(vs);
        p_deleteshader(fs);
        if (prog)
            p_deletprogram(prog);
        prog = p;
        sh_sum += now_ms() - t0;
    }
    double shader_ms = sh_sum / shaders;
    free(vssrc);
    free(fssrc);

    /* ---- scene setup ---- */
    const GLfloat quad[] = {
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
    };
    GLuint vbo = 0, vao = 0, ubo = 0, tex = 0;
    p_genbuffers(1, &vbo);
    p_bindbuffer(GL_ARRAY_BUFFER, vbo);
    p_bufferdata(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);

    p_genvaos(1, &vao);
    p_bindvao(vao);
    p_bindbuffer(GL_ARRAY_BUFFER, vbo);
    p_enableattr(0);
    p_attribptr(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), (const void *)0);
    p_enableattr(1);
    p_attribptr(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat),
                (const void *)(2 * sizeof(GLfloat)));

    GLuint vs = p_createshader(GL_VERTEX_SHADER);
    const GLchar *vsrc = NULL;
    {
        int l;
        char *s = make_vs(glsl, &l);
        vsrc = s;
        p_shadersource(vs, 1, &vsrc, NULL);
        p_compileshader(vs);
        free(s);
    }
    GLuint fs = p_createshader(GL_FRAGMENT_SHADER);
    {
        int l;
        char *s = make_fs(glsl, &l);
        const GLchar *fsrc = s;
        p_shadersource(fs, 1, &fsrc, NULL);
        p_compileshader(fs);
        free(s);
    }
    GLuint scene_prog = p_createprogram();
    p_attachshader(scene_prog, vs);
    p_attachshader(scene_prog, fs);
    p_linkprogram(scene_prog);
    p_deleteshader(vs);
    p_deleteshader(fs);
    if (prog)
        p_deletprogram(prog);

    const GLfloat tint[4] = {0.9f, 0.8f, 0.7f, 1.0f};
    p_genbuffers(1, &ubo);
    p_bindbuffer(GL_UNIFORM_BUFFER, ubo);
    p_bufferdata(GL_UNIFORM_BUFFER, sizeof(tint), tint, GL_STATIC_DRAW);
    if (p_uniblock)
        p_uniblock(scene_prog, 0, 0); /* Params block -> binding 0 */
    p_bindbufferbase(GL_UNIFORM_BUFFER, 0, ubo);

    const unsigned char checker[2 * 2 * 4] = {
        255, 80, 40, 255, 20, 200, 120, 255,
        20, 90, 240, 255, 250, 250, 250, 255,
    };
    p_gentextures(1, &tex);
    p_activetexture(GL_TEXTURE0);
    p_bindtexture(GL_TEXTURE_2D, tex);
    p_teximage2d(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, checker);
    p_texparami(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_texparami(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_texparami(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    p_texparami(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);

    p_viewport(0, 0, width, height);
    p_useprogram(scene_prog);
    p_bindvao(vao);

    /* warm-up frames */
    for (int i = 0; i < 5; i++) {
        p_clearcolor(0.05f, 0.05f, 0.08f, 1.0f);
        p_clear(GL_COLOR_BUFFER_BIT);
        p_drawarrays(GL_TRIANGLE_STRIP, 0, 4);
        p_finish();
    }
    (void)p_geterror();

    double *ft = malloc((size_t)frames * sizeof(double));
    double *ct = malloc((size_t)frames * sizeof(double));
    double frame_sum = 0.0, cpu_sum = 0.0;
    for (int i = 0; i < frames; i++) {
        double t0 = now_ms();
        p_clearcolor(0.05f, 0.05f, 0.08f, 1.0f);
        p_clear(GL_COLOR_BUFFER_BIT);
        p_drawarrays(GL_TRIANGLE_STRIP, 0, 4);
        double t1 = now_ms();
        p_finish();
        double t2 = now_ms();
        ft[i] = t2 - t0;
        ct[i] = t1 - t0; /* CPU submit time (GL calls up to glFinish entry) */
        frame_sum += ft[i];
        cpu_sum += ct[i];
    }
    qsort(ft, (size_t)frames, sizeof(double), cmp_double);
    qsort(ct, (size_t)frames, sizeof(double), cmp_double);
    double frame_mean = frame_sum / frames;
    double cpu_mean = cpu_sum / frames;
    double frame_p50 = ft[frames / 2];
    double frame_p95 = ft[(int)((double)frames * 0.95) >= frames ? frames - 1 : (int)((double)frames * 0.95)];
    double frame_p99 = ft[(int)((double)frames * 0.99) >= frames ? frames - 1 : (int)((double)frames * 0.99)];
    double frame_min = ft[0];
    double frame_max = ft[frames - 1];
    double fps = frame_mean > 0.0 ? 1000.0 / frame_mean : 0.0;
    double fps_1pct_low = frame_p99 > 0.0 ? 1000.0 / frame_p99 : 0.0;

    /* ---- correctness: read back the centre pixel and verify the shader
       output matches tint * white texel + 0.01 within 8-bit tolerance. ---- */
    DEFFN(p_readpixels, PFN_READPIXELS, "glReadPixels");
    DEFFN(p_readbuffer, PFN_READBUFFER, "glReadBuffer");
    int correct = 0;
    unsigned char pix[4] = {0, 0, 0, 0};
    if (p_readpixels) {
        while (p_geterror() != GL_NO_ERROR) {
        }
        p_readpixels(width / 2, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pix);
        int ok = pix[0] > 200 && pix[0] < 250 && pix[1] > 175 && pix[1] < 225 &&
                 pix[2] > 150 && pix[2] < 205 && pix[3] > 250;
        if (!ok && p_readbuffer) {
            p_readbuffer(GL_BACK);
            while (p_geterror() != GL_NO_ERROR) {
            }
            p_readpixels(width / 2, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pix);
            ok = pix[0] > 200 && pix[0] < 250 && pix[1] > 175 && pix[1] < 225 &&
                 pix[2] > 150 && pix[2] < 205 && pix[3] > 250;
        }
        correct = ok ? 1 : 0;
    }

    printf("label=%s version=\"%s\" requested=%d.%d glsl=%d\n", label,
           ver ? ver : "(null)", major, minor, glsl);
    printf("context_ms=%.4f shader_ms=%.4f cpu_ms=%.4f\n", context_ms, shader_ms, cpu_mean);
    printf("frames=%d size=%dx%d frame_ms_mean=%.4f median=%.4f p95=%.4f p99=%.4f min=%.4f max=%.4f fps=%.2f fps_1pct_low=%.2f\n",
           frames, width, height, frame_mean, frame_p50, frame_p95, frame_p99, frame_min,
           frame_max, fps, fps_1pct_low);
    printf("correct=%d pixel=%u,%u,%u,%u rss_kb=%ld\n", correct, pix[0], pix[1], pix[2], pix[3],
           peak_rss_kb());

    free(ft);
    free(ct);
    p_bindvao(0);
    p_useprogram(0);
    make_current(dpy, None, None, NULL);
    destroy_ctx(dpy, ctx);
    glXDestroyPbuffer(dpy, pbuf);
    XCloseDisplay(dpy);
    return 0;
}
