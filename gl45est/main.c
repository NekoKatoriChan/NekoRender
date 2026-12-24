/*
 * NekoRender gl45est — OpenGL 4.5 sample / conformance demo.
 *
 * Requests a 4.5 Core context (translated by libneko_gl45.so on GL 3.3
 * hardware), renders a textured quad through a pure GL 4.5 DSA pipeline
 * (immutable buffers, DSA VAO/EBO, DSA textures, sampler objects, named
 * framebuffer, GLSL 450 with layout(binding)), verifies rendered pixels,
 * then exercises the rest of the documented 4.2–4.5 subset and the explicit
 * rejection of compute/tessellation/writable-SSBO/image shaders.
 *
 * Hardware only: refuses llvmpipe/softpipe/swrast/lavapipe renderers.
 * Prints "GL45EST PASS" and exits 0 only if every check succeeds.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define GL_GLEXT_PROTOTYPES 1
#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>

static int g_fail = 0;
static int g_checks = 0;

#define CHECK(cond, msg)                                        \
    do {                                                        \
        g_checks++;                                             \
        if (!(cond)) {                                          \
            fprintf(stderr, "FAIL: %s\n", msg);                 \
            g_fail++;                                           \
        } else {                                                \
            printf("ok: %s\n", msg);                            \
        }                                                       \
    } while (0)

#define GETPROC(var, type, name)                                            \
    type var = (type)glXGetProcAddressARB((const GLubyte *)(name));         \
    do {                                                                    \
        if (!var) {                                                         \
            fprintf(stderr, "FAIL: missing entry point %s\n", name);        \
            g_fail++;                                                       \
            return 1;                                                       \
        }                                                                   \
    } while (0)

/* ---- local function pointer types (GL 4.2–4.5 DSA + classics) ---------- */
typedef void (*PFN_VIEWPORT)(GLint, GLint, GLsizei, GLsizei);
typedef void (*PFN_FINISH)(void);
typedef GLenum (*PFN_GETERROR)(void);
typedef const GLubyte *(*PFN_GETSTRING)(GLenum);
typedef const GLubyte *(*PFN_GETSTRINGI)(GLenum, GLuint);
typedef void (*PFN_GETINTEGERV)(GLenum, GLint *);
typedef void (*PFN_GETINTEGERIV)(GLenum, GLuint, GLint *);
typedef void (*PFN_GETINTEGER64V)(GLenum, GLint64 *);
typedef void (*PFN_PIXELSTOREI)(GLenum, GLint);
typedef void (*PFN_VIEWPORT)(GLint, GLint, GLsizei, GLsizei);
typedef void (*PFN_ACTIVETEXTURE)(GLenum);
typedef void (*PFN_BINDTEXTURE)(GLenum, GLuint);
typedef void (*PFN_BINDSAMPLER)(GLuint, GLuint);
typedef void (*PFN_SAMPLERPARAMETERI)(GLuint, GLenum, GLint);
typedef void (*PFN_BINDFRAMEBUFFER)(GLenum, GLuint);
typedef void (*PFN_BINDVAO)(GLuint);
typedef void (*PFN_USEPROGRAM)(GLuint);
typedef void (*PFN_BLENDFUNC)(GLenum, GLenum);
typedef void (*PFN_ENABLE)(GLenum);
typedef void (*PFN_DISABLE)(GLenum);
typedef void (*PFN_DRAWELEMENTS)(GLenum, GLsizei, GLenum, const void *);
typedef void (*PFN_DRAWARRAYS)(GLenum, GLint, GLsizei);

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

typedef void (*PFN_CREATEBUFFERS)(GLsizei, GLuint *);
typedef void (*PFN_NAMEDBUFFERDATA)(GLuint, GLsizeiptr, const void *, GLenum);
typedef void (*PFN_NAMEDBUFFERSTORAGE)(GLuint, GLsizeiptr, const void *, GLbitfield);
typedef void (*PFN_NAMEDBUFFERSUBDATA)(GLuint, GLintptr, GLsizeiptr, const void *);
typedef void (*PFN_GETNAMEDBUFFERSUBDATA)(GLuint, GLintptr, GLsizeiptr, void *);
typedef void (*PFN_GETNAMEDBUFFERPARAMIV)(GLuint, GLenum, GLint *);
typedef void (*PFN_GETNAMEDBUFFERPARAMI64V)(GLuint, GLenum, GLint64 *);
typedef void *(*PFN_MAPNAMEDBUFFER)(GLuint, GLenum);
typedef void *(*PFN_MAPNAMEDBUFFERRANGE)(GLuint, GLintptr, GLsizeiptr, GLbitfield);
typedef GLboolean (*PFN_UNMAPNAMEDBUFFER)(GLuint);
typedef void (*PFN_FLUSHNAMEDBUFFERRANGE)(GLuint, GLintptr, GLsizeiptr);
typedef void (*PFN_COPYNAMEDBUFFERSUBDATA)(GLuint, GLuint, GLintptr, GLintptr, GLsizeiptr);
typedef void (*PFN_BINDBUFFER)(GLenum, GLuint);
typedef void (*PFN_BINDBUFFERBASE)(GLenum, GLuint, GLuint);
typedef void (*PFN_BINDBUFFERRANGE)(GLenum, GLuint, GLuint, GLintptr, GLsizeiptr);
typedef void (*PFN_BINDBUFFERSBASE)(GLenum, GLuint, GLsizei, const GLuint *);
typedef void (*PFN_BINDBUFFERSRANGE)(GLenum, GLuint, GLsizei, const GLuint *, const GLintptr *,
                                     const GLsizeiptr *);
typedef void (*PFN_CLEARBUFFERDATA)(GLenum, GLenum, GLenum, GLenum, const void *);
typedef void (*PFN_CLEARBUFFERSUBDATA)(GLenum, GLenum, GLintptr, GLsizeiptr, GLenum, GLenum,
                                       const void *);
typedef void (*PFN_GETBUFFERSUBDATA)(GLenum, GLintptr, GLsizeiptr, void *);

typedef void (*PFN_CREATETEXTURES)(GLenum, GLsizei, GLuint *);
typedef void (*PFN_GENTEXTURES)(GLsizei, GLuint *);
typedef void (*PFN_BINDTEXTURES)(GLuint, GLsizei, const GLuint *);
typedef void (*PFN_BINDTEXTUREUNIT)(GLuint, GLuint);
typedef void (*PFN_TEXTURESTORAGE1D)(GLuint, GLsizei, GLenum, GLsizei);
typedef void (*PFN_TEXTURESTORAGE2D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei);
typedef void (*PFN_TEXTURESTORAGE3D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei, GLsizei);
typedef void (*PFN_TEXTURESTORAGE2DMS)(GLuint, GLsizei, GLenum, GLsizei, GLsizei, GLboolean);
typedef void (*PFN_TEXTURESUBIMAGE1D)(GLuint, GLint, GLint, GLsizei, GLenum, GLenum, const void *);
typedef void (*PFN_TEXTURESUBIMAGE2D)(GLuint, GLint, GLint, GLint, GLsizei, GLsizei, GLenum,
                                      GLenum, const void *);
typedef void (*PFN_TEXTURESUBIMAGE3D)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei,
                                      GLsizei, GLenum, GLenum, const void *);
typedef void (*PFN_TEXTUREPARAMETERI)(GLuint, GLenum, GLint);
typedef void (*PFN_TEXTUREPARAMETERF)(GLuint, GLenum, GLfloat);
typedef void (*PFN_TEXTUREPARAMETERIV)(GLuint, GLenum, const GLint *);
typedef void (*PFN_TEXTUREPARAMETERFV)(GLuint, GLenum, const GLfloat *);
typedef void (*PFN_TEXTUREPARAMETERIIV)(GLuint, GLenum, const GLint *);
typedef void (*PFN_TEXTUREPARAMETERIUIV)(GLuint, GLenum, const GLuint *);
typedef void (*PFN_GETTEXTURELEVELPARAMIV)(GLuint, GLint, GLenum, GLint *);
typedef void (*PFN_GETTEXTUREPARAMIV)(GLuint, GLenum, GLint *);
typedef void (*PFN_GENERATETEXTUREMIPMAP)(GLuint);
typedef void (*PFN_GETTEXTUREIMAGE)(GLuint, GLint, GLenum, GLenum, GLsizei, void *);
typedef void (*PFN_GETTEXTURESUBIMAGE)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei,
                                       GLsizei, GLenum, GLenum, GLsizei, void *);
typedef void (*PFN_COPYIMAGESUBDATA)(GLuint, GLenum, GLint, GLint, GLint, GLint, GLuint, GLenum,
                                     GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei);
typedef void (*PFN_CLEARTEXIMAGE)(GLuint, GLint, GLenum, GLenum, const void *);
typedef void (*PFN_CLEARTEXSUBIMAGE)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei,
                                     GLsizei, GLenum, GLenum, const void *);
typedef void (*PFN_TEXTUREVIEW)(GLuint, GLenum, GLuint, GLenum, GLuint, GLuint, GLuint, GLuint);
typedef void (*PFN_TEXTUREBARRIER)(void);
typedef void (*PFN_BINDIMAGETEXTURES)(GLuint, GLsizei, const GLuint *);
typedef void (*PFN_BINDIMAGETEXTURE)(GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum);

typedef void (*PFN_CREATEVERTEXARRAYS)(GLsizei, GLuint *);
typedef void (*PFN_VERTEXARRAYATTRIBFORMAT)(GLuint, GLuint, GLint, GLenum, GLboolean, GLuint);
typedef void (*PFN_VERTEXARRAYATTRIBIFORMAT)(GLuint, GLuint, GLint, GLenum, GLuint);
typedef void (*PFN_VERTEXARRAYATTRIBLFORMAT)(GLuint, GLuint, GLint, GLenum, GLuint);
typedef void (*PFN_VERTEXARRAYATTRIBBINDING)(GLuint, GLuint, GLuint);
typedef void (*PFN_VERTEXARRAYBINDINGDIVISOR)(GLuint, GLuint, GLuint);
typedef void (*PFN_VERTEXARRAYVERTEXBUFFER)(GLuint, GLuint, GLuint, GLintptr, GLsizei);
typedef void (*PFN_VERTEXARRAYVERTEXBUFFERS)(GLuint, GLuint, GLsizei, const GLuint *,
                                             const GLintptr *, const GLsizei *);
typedef void (*PFN_VERTEXARRAYELEMENTBUFFER)(GLuint, GLuint);
typedef void (*PFN_ENABLEVERTEXARRAYATTRIB)(GLuint, GLuint);
typedef void (*PFN_DISABLEVERTEXARRAYATTRIB)(GLuint, GLuint);

typedef void (*PFN_CREATEFRAMEBUFFERS)(GLsizei, GLuint *);
typedef void (*PFN_DELETEFRAMEBUFFERS)(GLsizei, const GLuint *);
typedef void (*PFN_NAMEDFRAMEBUFFERTEXTURE)(GLuint, GLenum, GLuint, GLint);
typedef void (*PFN_NAMEDFRAMEBUFFERTEXTURELAYER)(GLuint, GLenum, GLuint, GLint, GLint);
typedef void (*PFN_NAMEDFRAMEBUFFERRENDERBUFFER)(GLuint, GLenum, GLenum, GLuint);
typedef void (*PFN_NAMEDFRAMEBUFFERDRAWBUFFER)(GLuint, GLenum);
typedef void (*PFN_NAMEDFRAMEBUFFERDRAWBUFFERS)(GLuint, GLsizei, const GLenum *);
typedef void (*PFN_NAMEDFRAMEBUFFERREADBUFFER)(GLuint, GLenum);
typedef void (*PFN_NAMEDFRAMEBUFFERPARAMETERI)(GLuint, GLenum, GLint);
typedef void (*PFN_GETNAMEDFRAMEBUFFERPARAMETERIV)(GLuint, GLenum, GLint *);
typedef void (*PFN_GETNAMEDFRAMEBUFFERATTACHMENTPARAMETERIV)(GLuint, GLenum, GLenum, GLint *);
typedef GLenum (*PFN_CHECKNAMEDFRAMEBUFFERSTATUS)(GLuint, GLenum);
typedef void (*PFN_CLEARNAMEDFRAMEBUFFERFV)(GLuint, GLenum, GLint, const GLfloat *);
typedef void (*PFN_CLEARNAMEDFRAMEBUFFERIV)(GLuint, GLenum, GLint, const GLint *);
typedef void (*PFN_CLEARNAMEDFRAMEBUFFERUIV)(GLuint, GLenum, GLint, const GLuint *);
typedef void (*PFN_CLEARNAMEDFRAMEBUFFERFI)(GLuint, GLenum, GLint, GLfloat, GLint);
typedef void (*PFN_BLITNAMEDFRAMEBUFFER)(GLuint, GLuint, GLint, GLint, GLint, GLint,
                                         GLint, GLint, GLint, GLint, GLbitfield, GLenum);

typedef void (*PFN_CREATESAMPLERS)(GLsizei, GLuint *);
typedef void (*PFN_BINDSAMPLERS)(GLuint, GLsizei, const GLuint *);

typedef void (*PFN_DISPATCHCOMPUTE)(GLuint, GLuint, GLuint);
typedef void (*PFN_DISPATCHCOMPUTEINDIRECT)(GLintptr);
typedef void (*PFN_MEMORYBARRIER)(GLbitfield);
typedef void (*PFN_MEMORYBARRIERBYREGION)(GLbitfield);
typedef void (*PFN_SHADERSTORAGEBLOCKBINDING)(GLuint, GLuint, GLuint);

typedef GLXContext (*PFN_CREATE_CONTEXT_ATTRIBS)(Display *, GLXFBConfig, GLXContext, Bool,
                                                 const int *);

/* ---- GLSL 450 shaders --------------------------------------------------- */
static const char *k_vs =
    "#version 450 core\n"
    "layout(binding = 0) uniform Transform {\n"
    "    vec4 scale;\n"
    "} xf;\n"
    "layout(location = 0) in vec2 aPos;\n"
    "layout(location = 1) in vec2 aUV;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "    vUV = aUV;\n"
    "    gl_Position = vec4(aPos * xf.scale.xy, 0.0, 1.0);\n"
    "}\n";

static const char *k_fs =
    "#version 450 core\n"
    "layout(binding = 1) uniform Tint {\n"
    "    vec4 tint;\n"
    "} tn;\n"
    "layout(binding = 3) uniform sampler2D uTex;\n"
    "in vec2 vUV;\n"
    "layout(location = 0) out vec4 outColor;\n"
    "void main() {\n"
    "    outColor = texture(uTex, vUV) * tn.tint;\n"
    "}\n";

static const char *k_flat_vs =
    "#version 450 core\n"
    "layout(location = 0) in ivec2 aPos;\n"
    "void main() {\n"
    "    gl_Position = vec4(vec2(aPos) / 8.0, 0.0, 1.0);\n"
    "}\n";

static const char *k_flat_fs =
    "#version 450 core\n"
    "layout(binding = 2) uniform FlatColor {\n"
    "    vec4 color;\n"
    "} fc;\n"
    "layout(location = 0) out vec4 outColor;\n"
    "void main() {\n"
    "    outColor = fc.color;\n"
    "}\n";

static const char *k_reject_compute =
    "#version 450 core\n"
    "layout(local_size_x = 1) in;\n"
    "void main() {}\n";
static const char *k_reject_ssbo =
    "#version 450 core\n"
    "layout(std430, binding = 0) buffer Data { float values[]; };\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(values[0]); }\n";
static const char *k_reject_image =
    "#version 450 core\n"
    "layout(binding = 0, rgba8) uniform image2D img;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = imageLoad(img, ivec2(0)); }\n";
static const char *k_reject_tess =
    "#version 450 core\n"
    "layout(vertices = 3) out;\n"
    "void main() { gl_out[gl_InvocationID].gl_Position = vec4(1.0); }\n";
static const char *k_reject_double =
    "#version 450 core\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { double d = 1.0; o = vec4(d); }\n";
static const char *k_reject_subroutine =
    "#version 450 core\n"
    "subroutine vec4 foo();\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(1.0); }\n";

/* ---- helpers ------------------------------------------------------------ */
static GLuint compile_shader(PFN_CREATESHADER p_create, PFN_SHADERSOURCE p_source,
                             PFN_COMPILESHADER p_compile, PFN_GETSHADERIV p_getiv,
                             PFN_GETSHADERINFOLOG p_log, PFN_DELETESHADER p_delete,
                             GLenum stage, const char *src, const char *label)
{
    GLuint sh = p_create(stage);
    const GLchar *s = src;
    p_source(sh, 1, &s, NULL);
    p_compile(sh);
    GLint ok = 0;
    p_getiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096] = "";
        p_log(sh, sizeof(log), NULL, log);
        fprintf(stderr, "FAIL: %s shader compile: %s\n", label, log);
        g_fail++;
        p_delete(sh);
        return 0;
    }
    return sh;
}

static GLuint link_program(PFN_CREATEPROGRAM p_create, PFN_ATTACHSHADER p_attach,
                           PFN_LINKPROGRAM p_link, PFN_GETPROGRAMIV p_getiv,
                           PFN_GETPROGRAMINFOLOG p_log, PFN_DELETESHADER p_delsh,
                           GLuint vs, GLuint fs, const char *label)
{
    GLuint prog = p_create();
    p_attach(prog, vs);
    p_attach(prog, fs);
    p_link(prog);
    GLint ok = 0;
    p_getiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096] = "";
        p_log(prog, sizeof(log), NULL, log);
        fprintf(stderr, "FAIL: %s link: %s\n", label, log);
        g_fail++;
        p_delsh(vs);
        p_delsh(fs);
        return 0;
    }
    p_delsh(vs);
    p_delsh(fs);
    return prog;
}

static int near8(unsigned char v, int want, int tol)
{
    return abs((int)v - want) <= tol;
}

static int check_rgba(const unsigned char *p, int r, int g, int b, int a, int tol)
{
    return near8(p[0], r, tol) && near8(p[1], g, tol) && near8(p[2], b, tol) &&
           near8(p[3], a, tol);
}

static GLuint make_rgba8_tex2d(PFN_CREATETEXTURES p_create_tex, PFN_TEXTURESTORAGE2D p_storage2d,
                               PFN_TEXTUREPARAMETERI p_parami, int w, int h)
{
    GLuint t = 0;
    p_create_tex(GL_TEXTURE_2D, 1, &t);
    p_storage2d(t, 1, GL_RGBA8, w, h);
    p_parami(t, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_parami(t, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return t;
}

static GLuint make_fbo(PFN_CREATEFRAMEBUFFERS p_create_fbo,
                       PFN_NAMEDFRAMEBUFFERTEXTURE p_fbo_tex,
                       PFN_CHECKNAMEDFRAMEBUFFERSTATUS p_check, GLuint tex, int w, int h,
                       GLenum *status)
{
    (void)w;
    (void)h;
    GLuint f = 0;
    p_create_fbo(1, &f);
    p_fbo_tex(f, GL_COLOR_ATTACHMENT0, tex, 0);
    *status = p_check(f, GL_FRAMEBUFFER);
    return f;
}

int main(void)
{
    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "FAIL: cannot open X display\n");
        return 1;
    }

    int fb_attribs[] = {
        GLX_X_RENDERABLE,  True,
        GLX_DRAWABLE_TYPE, GLX_PBUFFER_BIT,
        GLX_RENDER_TYPE,   GLX_RGBA_BIT,
        GLX_RED_SIZE,      8,
        GLX_GREEN_SIZE,    8,
        GLX_BLUE_SIZE,     8,
        GLX_ALPHA_SIZE,    8,
        None,
    };
    int ncfg = 0;
    GLXFBConfig *cfgs = glXChooseFBConfig(dpy, DefaultScreen(dpy), fb_attribs, &ncfg);
    if (!cfgs || ncfg == 0) {
        fprintf(stderr, "FAIL: no GLX FBConfig\n");
        return 1;
    }
    GLXFBConfig cfg = cfgs[0];
    XFree(cfgs);

    int pb_attribs[] = {GLX_PBUFFER_WIDTH, 64, GLX_PBUFFER_HEIGHT, 64, None};
    GLXPbuffer pbuf = glXCreatePbuffer(dpy, cfg, pb_attribs);
    if (!pbuf) {
        fprintf(stderr, "FAIL: cannot create pbuffer\n");
        return 1;
    }

    GETPROC(create_ctx, PFN_CREATE_CONTEXT_ATTRIBS, "glXCreateContextAttribsARB");
    int ctx_attribs[] = {
        GLX_CONTEXT_MAJOR_VERSION_ARB, 4,
        GLX_CONTEXT_MINOR_VERSION_ARB, 5,
        GLX_CONTEXT_PROFILE_MASK_ARB,  GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
        None,
    };
    GLXContext ctx = create_ctx(dpy, cfg, NULL, True, ctx_attribs);
    if (!ctx) {
        fprintf(stderr, "FAIL: cannot create 4.5 core context\n");
        return 1;
    }
    if (!glXMakeContextCurrent(dpy, pbuf, pbuf, ctx)) {
        fprintf(stderr, "FAIL: cannot make context current\n");
        return 1;
    }

    /* ---- classic + DSA entry points ---------------------------------- */
    GETPROC(p_getstring, PFN_GETSTRING, "glGetString");
    GETPROC(p_getstringi, PFN_GETSTRINGI, "glGetStringi");
    GETPROC(p_getintegerv, PFN_GETINTEGERV, "glGetIntegerv");
    GETPROC(p_getintegeriv, PFN_GETINTEGERIV, "glGetIntegeri_v");
    GETPROC(p_geterror, PFN_GETERROR, "glGetError");
    GETPROC(p_finish, PFN_FINISH, "glFinish");
    GETPROC(p_viewport, PFN_VIEWPORT, "glViewport");
    GETPROC(p_activetex, PFN_ACTIVETEXTURE, "glActiveTexture");
    GETPROC(p_bindtex, PFN_BINDTEXTURE, "glBindTexture");
    GETPROC(p_bindsampler, PFN_BINDSAMPLER, "glBindSampler");
    GETPROC(p_samplerparami, PFN_SAMPLERPARAMETERI, "glSamplerParameteri");
    GETPROC(p_bindfbo, PFN_BINDFRAMEBUFFER, "glBindFramebuffer");
    GETPROC(p_bindvao, PFN_BINDVAO, "glBindVertexArray");
    GETPROC(p_useprogram, PFN_USEPROGRAM, "glUseProgram");
    GETPROC(p_drawarrays, PFN_DRAWARRAYS, "glDrawArrays");
    GETPROC(p_drawelements, PFN_DRAWELEMENTS, "glDrawElements");
    GETPROC(p_bindbuf, PFN_BINDBUFFER, "glBindBuffer");
    GETPROC(p_bindbufbase, PFN_BINDBUFFERBASE, "glBindBufferBase");
    GETPROC(p_bindbufrange, PFN_BINDBUFFERRANGE, "glBindBufferRange");
    GETPROC(p_bindbufsbase, PFN_BINDBUFFERSBASE, "glBindBuffersBase");
    GETPROC(p_bindbufsrange, PFN_BINDBUFFERSRANGE, "glBindBuffersRange");
    GETPROC(p_getbufsubdata, PFN_GETBUFFERSUBDATA, "glGetBufferSubData");

    GETPROC(p_createshader, PFN_CREATESHADER, "glCreateShader");
    GETPROC(p_shadersource, PFN_SHADERSOURCE, "glShaderSource");
    GETPROC(p_compileshader, PFN_COMPILESHADER, "glCompileShader");
    GETPROC(p_getshaderiv, PFN_GETSHADERIV, "glGetShaderiv");
    GETPROC(p_getshaderinfolog, PFN_GETSHADERINFOLOG, "glGetShaderInfoLog");
    GETPROC(p_deleteshader, PFN_DELETESHADER, "glDeleteShader");
    GETPROC(p_createprogram, PFN_CREATEPROGRAM, "glCreateProgram");
    GETPROC(p_attachshader, PFN_ATTACHSHADER, "glAttachShader");
    GETPROC(p_linkprogram, PFN_LINKPROGRAM, "glLinkProgram");
    GETPROC(p_getprogramiv, PFN_GETPROGRAMIV, "glGetProgramiv");
    GETPROC(p_getprograminfolog, PFN_GETPROGRAMINFOLOG, "glGetProgramInfoLog");
    GETPROC(p_deleteprogram, PFN_DELETEPROGRAM, "glDeleteProgram");

    GETPROC(p_createbuffers, PFN_CREATEBUFFERS, "glCreateBuffers");
    GETPROC(p_namedbufdata, PFN_NAMEDBUFFERDATA, "glNamedBufferData");
    GETPROC(p_namedbufstorage, PFN_NAMEDBUFFERSTORAGE, "glNamedBufferStorage");
    GETPROC(p_namedbufsubdata, PFN_NAMEDBUFFERSUBDATA, "glNamedBufferSubData");
    GETPROC(p_getnamedbufsubdata, PFN_GETNAMEDBUFFERSUBDATA, "glGetNamedBufferSubData");
    GETPROC(p_getnamedbufparam, PFN_GETNAMEDBUFFERPARAMIV, "glGetNamedBufferParameteriv");
    GETPROC(p_getnamedbufparam64, PFN_GETNAMEDBUFFERPARAMI64V, "glGetNamedBufferParameteri64v");
    GETPROC(p_mapnamedbuf, PFN_MAPNAMEDBUFFER, "glMapNamedBuffer");
    GETPROC(p_mapnamedbufrange, PFN_MAPNAMEDBUFFERRANGE, "glMapNamedBufferRange");
    GETPROC(p_unmapnamedbuf, PFN_UNMAPNAMEDBUFFER, "glUnmapNamedBuffer");
    GETPROC(p_flushnamedbuf, PFN_FLUSHNAMEDBUFFERRANGE, "glFlushMappedNamedBufferRange");
    GETPROC(p_copynamedbuf, PFN_COPYNAMEDBUFFERSUBDATA, "glCopyNamedBufferSubData");
    GETPROC(p_clearbufdata, PFN_CLEARBUFFERDATA, "glClearBufferData");
    GETPROC(p_clearbufsubdata, PFN_CLEARBUFFERSUBDATA, "glClearBufferSubData");

    GETPROC(p_createtextures, PFN_CREATETEXTURES, "glCreateTextures");
    GETPROC(p_gentextures, PFN_GENTEXTURES, "glGenTextures");
    GETPROC(p_bindtextures, PFN_BINDTEXTURES, "glBindTextures");
    GETPROC(p_bindtexunit, PFN_BINDTEXTUREUNIT, "glBindTextureUnit");
    GETPROC(p_texstorage1d, PFN_TEXTURESTORAGE1D, "glTextureStorage1D");
    GETPROC(p_texstorage2d, PFN_TEXTURESTORAGE2D, "glTextureStorage2D");
    GETPROC(p_texstorage3d, PFN_TEXTURESTORAGE3D, "glTextureStorage3D");
    GETPROC(p_texstorage2dms, PFN_TEXTURESTORAGE2DMS, "glTextureStorage2DMultisample");
    GETPROC(p_texsubimage1d, PFN_TEXTURESUBIMAGE1D, "glTextureSubImage1D");
    GETPROC(p_texsubimage2d, PFN_TEXTURESUBIMAGE2D, "glTextureSubImage2D");
    GETPROC(p_texsubimage3d, PFN_TEXTURESUBIMAGE3D, "glTextureSubImage3D");
    GETPROC(p_texparami, PFN_TEXTUREPARAMETERI, "glTextureParameteri");
    GETPROC(p_texparamf, PFN_TEXTUREPARAMETERF, "glTextureParameterf");
    GETPROC(p_texparamiv, PFN_TEXTUREPARAMETERIV, "glTextureParameteriv");
    GETPROC(p_texparamfv, PFN_TEXTUREPARAMETERFV, "glTextureParameterfv");
    GETPROC(p_texparamIiv, PFN_TEXTUREPARAMETERIIV, "glTextureParameterIiv");
    GETPROC(p_texparamIuiv, PFN_TEXTUREPARAMETERIUIV, "glTextureParameterIuiv");
    GETPROC(p_gettexlevelparam, PFN_GETTEXTURELEVELPARAMIV, "glGetTextureLevelParameteriv");
    GETPROC(p_gettexparam, PFN_GETTEXTUREPARAMIV, "glGetTextureParameteriv");
    GETPROC(p_gentexmipmap, PFN_GENERATETEXTUREMIPMAP, "glGenerateTextureMipmap");
    GETPROC(p_getteximage, PFN_GETTEXTUREIMAGE, "glGetTextureImage");
    GETPROC(p_gettexsubimage, PFN_GETTEXTURESUBIMAGE, "glGetTextureSubImage");
    GETPROC(p_copyimg, PFN_COPYIMAGESUBDATA, "glCopyImageSubData");
    GETPROC(p_cleartex, PFN_CLEARTEXIMAGE, "glClearTexImage");
    GETPROC(p_cleartexsub, PFN_CLEARTEXSUBIMAGE, "glClearTexSubImage");
    GETPROC(p_texview, PFN_TEXTUREVIEW, "glTextureView");
    GETPROC(p_texbarrier, PFN_TEXTUREBARRIER, "glTextureBarrier");

    GETPROC(p_createvaos, PFN_CREATEVERTEXARRAYS, "glCreateVertexArrays");
    GETPROC(p_vaoattribformat, PFN_VERTEXARRAYATTRIBFORMAT, "glVertexArrayAttribFormat");
    GETPROC(p_vaoattribiformat, PFN_VERTEXARRAYATTRIBIFORMAT, "glVertexArrayAttribIFormat");
    GETPROC(p_vaoattriblformat, PFN_VERTEXARRAYATTRIBLFORMAT, "glVertexArrayAttribLFormat");
    GETPROC(p_vaoattribbinding, PFN_VERTEXARRAYATTRIBBINDING, "glVertexArrayAttribBinding");
    GETPROC(p_vaobindingdivisor, PFN_VERTEXARRAYBINDINGDIVISOR, "glVertexArrayBindingDivisor");
    GETPROC(p_vaovertexbuffer, PFN_VERTEXARRAYVERTEXBUFFER, "glVertexArrayVertexBuffer");
    GETPROC(p_vaovertexbuffers, PFN_VERTEXARRAYVERTEXBUFFERS, "glVertexArrayVertexBuffers");
    GETPROC(p_vaoelementbuffer, PFN_VERTEXARRAYELEMENTBUFFER, "glVertexArrayElementBuffer");
    GETPROC(p_enablevaoattrib, PFN_ENABLEVERTEXARRAYATTRIB, "glEnableVertexArrayAttrib");
    GETPROC(p_disablevaoattrib, PFN_DISABLEVERTEXARRAYATTRIB, "glDisableVertexArrayAttrib");

    GETPROC(p_createfbos, PFN_CREATEFRAMEBUFFERS, "glCreateFramebuffers");
    GETPROC(p_deletefbos, PFN_DELETEFRAMEBUFFERS, "glDeleteFramebuffers");
    GETPROC(p_fbotexture, PFN_NAMEDFRAMEBUFFERTEXTURE, "glNamedFramebufferTexture");
    GETPROC(p_fbotexlayer, PFN_NAMEDFRAMEBUFFERTEXTURELAYER, "glNamedFramebufferTextureLayer");
    GETPROC(p_fbordrenderbuffer, PFN_NAMEDFRAMEBUFFERRENDERBUFFER,
            "glNamedFramebufferRenderbuffer");
    GETPROC(p_fbodrawbuffer, PFN_NAMEDFRAMEBUFFERDRAWBUFFER, "glNamedFramebufferDrawBuffer");
    GETPROC(p_fbodrawbuffers, PFN_NAMEDFRAMEBUFFERDRAWBUFFERS, "glNamedFramebufferDrawBuffers");
    GETPROC(p_fboreadbuffer, PFN_NAMEDFRAMEBUFFERREADBUFFER, "glNamedFramebufferReadBuffer");
    GETPROC(p_fboparami, PFN_NAMEDFRAMEBUFFERPARAMETERI, "glNamedFramebufferParameteri");
    GETPROC(p_getfboparam, PFN_GETNAMEDFRAMEBUFFERPARAMETERIV,
            "glGetNamedFramebufferParameteriv");
    GETPROC(p_getfboattach, PFN_GETNAMEDFRAMEBUFFERATTACHMENTPARAMETERIV,
            "glGetNamedFramebufferAttachmentParameteriv");
    GETPROC(p_checkfbo, PFN_CHECKNAMEDFRAMEBUFFERSTATUS, "glCheckNamedFramebufferStatus");
    GETPROC(p_clearnamedfbofv, PFN_CLEARNAMEDFRAMEBUFFERFV, "glClearNamedFramebufferfv");
    GETPROC(p_clearnamedfboiv, PFN_CLEARNAMEDFRAMEBUFFERIV, "glClearNamedFramebufferiv");
    GETPROC(p_clearnamedfbouiv, PFN_CLEARNAMEDFRAMEBUFFERUIV, "glClearNamedFramebufferuiv");
    GETPROC(p_clearnamedfbofi, PFN_CLEARNAMEDFRAMEBUFFERFI, "glClearNamedFramebufferfi");
    GETPROC(p_blitnamedfbo, PFN_BLITNAMEDFRAMEBUFFER, "glBlitNamedFramebuffer");

    GETPROC(p_createsamplers, PFN_CREATESAMPLERS, "glCreateSamplers");
    GETPROC(p_bindsamplers, PFN_BINDSAMPLERS, "glBindSamplers");

    GETPROC(p_dispatch, PFN_DISPATCHCOMPUTE, "glDispatchCompute");
    GETPROC(p_dispatchindirect, PFN_DISPATCHCOMPUTEINDIRECT, "glDispatchComputeIndirect");
    GETPROC(p_barrier, PFN_MEMORYBARRIER, "glMemoryBarrier");
    GETPROC(p_barrierregion, PFN_MEMORYBARRIERBYREGION, "glMemoryBarrierByRegion");
    GETPROC(p_ssbobind, PFN_SHADERSTORAGEBLOCKBINDING, "glShaderStorageBlockBinding");
    GETPROC(p_bindimagetexture, PFN_BINDIMAGETEXTURE, "glBindImageTexture");
    GETPROC(p_bindimagetextures, PFN_BINDIMAGETEXTURES, "glBindImageTextures");

    while (p_geterror() != GL_NO_ERROR) {
    }

    /* ================= 1. context / version / hardware ================ */
    {
        const char *ver = (const char *)p_getstring(GL_VERSION);
        const char *sl = (const char *)p_getstring(GL_SHADING_LANGUAGE_VERSION);
        const char *ren = (const char *)p_getstring(GL_RENDERER);
        const char *ven = (const char *)p_getstring(GL_VENDOR);
        printf("GL_VERSION : %s\nGLSL       : %s\nGL_RENDERER: %s\nGL_VENDOR  : %s\n",
               ver ? ver : "(null)", sl ? sl : "(null)", ren ? ren : "(null)",
               ven ? ven : "(null)");
        CHECK(ver && strstr(ver, "4.5") && strstr(ver, "NekoRender"),
              "context reports translated GL 4.5");
        CHECK(sl && !strcmp(sl, "4.50"), "GLSL reports 4.50");
        CHECK(ren && strstr(ren, "HD Graphics 3000"),
              "hardware renderer is Intel HD Graphics 3000");
        CHECK(ren && !strstr(ren, "llvmpipe") && !strstr(ren, "softpipe") &&
                  !strstr(ren, "swrast") && !strstr(ren, "lavapipe"),
              "no software rasterizer (llvmpipe/softpipe/swrast/lavapipe)");

        GLint major = 0, minor = 0, next = 0;
        p_getintegerv(GL_MAJOR_VERSION, &major);
        p_getintegerv(GL_MINOR_VERSION, &minor);
        p_getintegerv(GL_NUM_EXTENSIONS, &next);
        CHECK(major == 4 && minor == 5, "glGetIntegerv reports 4.5");
        int found_dsa = 0, found_storage = 0;
        for (GLint i = 0; i < next; i++) {
            const char *e = (const char *)p_getstringi(GL_EXTENSIONS, (GLuint)i);
            if (!e)
                continue;
            if (!strcmp(e, "GL_ARB_direct_state_access"))
                found_dsa = 1;
            if (!strcmp(e, "GL_ARB_texture_storage"))
                found_storage = 1;
        }
        CHECK(found_dsa && found_storage,
              "extension list advertises ARB_direct_state_access + ARB_texture_storage");

        GLint atomic_frag = 0, atomic_combined = 0, atomic_bind = 0;
        p_getintegerv(GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS, &atomic_frag);
        p_getintegerv(GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS, &atomic_combined);
        p_getintegerv(GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS, &atomic_bind);
        CHECK(atomic_frag >= 8 && atomic_combined >= 8 && atomic_bind >= 8,
              "atomic counter limits >= 8 (wined3d shader model 5)");
    }

    /* ================= 2. GLSL 450 program (binding remap) ============ */
    GLuint vs = compile_shader(p_createshader, p_shadersource, p_compileshader, p_getshaderiv,
                               p_getshaderinfolog, p_deleteshader, GL_VERTEX_SHADER, k_vs,
                               "quad vs450");
    GLuint fs = compile_shader(p_createshader, p_shadersource, p_compileshader, p_getshaderiv,
                               p_getshaderinfolog, p_deleteshader, GL_FRAGMENT_SHADER, k_fs,
                               "quad fs450");
    if (!vs || !fs)
        return 1;
    GLuint prog = link_program(p_createprogram, p_attachshader, p_linkprogram, p_getprogramiv,
                               p_getprograminfolog, p_deleteshader, vs, fs, "quad program");
    if (!prog)
        return 1;
    CHECK(prog != 0, "GLSL 450 program with 2 layout(binding) UBOs + sampler compiles/links");

    /* ================= 3. DSA geometry (buffers, VAO, EBO) =========== */
    /* two triangles forming a full-screen quad, indexed via EBO */
    const GLfloat quad[] = {
        /* pos x,y   uv u,v */
        -1.0f, -1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 1.0f, 0.0f,
         1.0f,  1.0f, 1.0f, 1.0f,
        -1.0f,  1.0f, 0.0f, 1.0f,
    };
    const GLuint idx[6] = {0, 1, 2, 0, 2, 3};
    GLuint vbo = 0, ebo = 0, vao = 0;
    p_createbuffers(1, &vbo);
    p_namedbufstorage(vbo, sizeof(quad), quad, GL_DYNAMIC_STORAGE_BIT);
    p_createbuffers(1, &ebo);
    p_namedbufstorage(ebo, sizeof(idx), idx, GL_DYNAMIC_STORAGE_BIT);
    p_createvaos(1, &vao);
    p_vaovertexbuffer(vao, 0, vbo, 0, 4 * sizeof(GLfloat));
    p_vaoattribformat(vao, 0, 2, GL_FLOAT, GL_FALSE, 0);
    p_vaoattribbinding(vao, 0, 0);
    p_enablevaoattrib(vao, 0);
    p_vaoattribformat(vao, 1, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(GLfloat));
    p_vaoattribbinding(vao, 1, 0);
    p_enablevaoattrib(vao, 1);
    p_vaoelementbuffer(vao, ebo);
    {
        GLint64 size64 = 0;
        p_getnamedbufparam64(vbo, GL_BUFFER_SIZE, &size64);
        GLint imm = 0;
        p_getnamedbufparam(vbo, GL_BUFFER_IMMUTABLE_STORAGE, &imm);
        CHECK(size64 == (GLint64)sizeof(quad) && imm == 1,
              "DSA immutable VBO size/immutable flags are queryable");
    }

    /* ================= 4. DSA textures + sampler object ============== */
    /* 4x4 RGBA8 quadrant texture, rows bottom-to-top:
       bottom-left blue, bottom-right yellow, top-left red, top-right green */
    unsigned char texels[4 * 4 * 4];
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            unsigned char *p = &texels[(y * 4 + x) * 4];
            if (y < 2 && x < 2) { p[0] = 0;   p[1] = 0;   p[2] = 255; p[3] = 255; }
            else if (y < 2)     { p[0] = 255; p[1] = 255; p[2] = 0;   p[3] = 255; }
            else if (x < 2)     { p[0] = 255; p[1] = 0;   p[2] = 0;   p[3] = 255; }
            else                { p[0] = 0;   p[1] = 255; p[2] = 0;   p[3] = 255; }
        }
    }
    GLuint tex = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 4, 4);
    p_texsubimage2d(tex, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    p_bindtexunit(3, tex);
    {
        GLuint sampler = 0;
        p_createsamplers(1, &sampler);
        p_samplerparami(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p_samplerparami(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        p_samplerparami(sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        p_samplerparami(sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        p_bindsampler(3, sampler);
        GLint bound = 0;
        p_getintegeriv(GL_SAMPLER_BINDING, 3, &bound);
        CHECK((GLuint)bound == sampler, "glBindSampler binds sampler on unit 3");
        p_bindsamplers(4, 1, &sampler);
        p_getintegeriv(GL_SAMPLER_BINDING, 4, &bound);
        CHECK((GLuint)bound == sampler, "glBindSamplers binds a range of samplers");
        GLuint none = 0;
        p_bindsampler(3, none);
        p_bindsampler(4, none);
        p_bindsampler(3, sampler);
    }

    /* ================= 5. DSA UBOs (GLSL layout binding) ============= */
    /* Transform.scale at offset 0, Tint.tint at offset 256 in one buffer
       (uniform buffer range offsets must respect GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT),
       bound to binding points 0 and 1 with glBindBuffersRange. */
    const GLfloat ubodata[128] = {1.0f, 1.0f, 0.0f, 0.0f, /* scale */
                                  [64] = 1.0f, [65] = 0.5f, [66] = 1.0f, [67] = 1.0f};
    GLuint ubo = 0;
    p_createbuffers(1, &ubo);
    p_namedbufstorage(ubo, sizeof(ubodata), ubodata, GL_DYNAMIC_STORAGE_BIT);
    {
        GLuint bufs[2] = {ubo, ubo};
        GLintptr offs[2] = {0, 256};
        GLsizeiptr sizes[2] = {16, 16};
        p_bindbufsrange(GL_UNIFORM_BUFFER, 0, 2, bufs, offs, sizes);
        GLint b0 = 0, b1 = 0;
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 0, &b0);
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 1, &b1);
        CHECK((GLuint)b0 == ubo && (GLuint)b1 == ubo,
              "glBindBuffersRange binds UBO binding points 0 and 1");
    }

    /* ================= 6. DSA FBO + draw + verify pixels ============= */
    GLuint rt = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 64, 64);
    GLenum fbo_status = 0;
    GLuint fbo = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, rt, 64, 64, &fbo_status);
    CHECK(fbo_status == GL_FRAMEBUFFER_COMPLETE, "DSA color FBO is complete");
    {
        GLenum drawbuf = GL_COLOR_ATTACHMENT0;
        p_fbodrawbuffers(fbo, 1, &drawbuf);
        p_fboreadbuffer(fbo, GL_COLOR_ATTACHMENT0);
        GLint attach_type = 0, attach_name = 0;
        p_getfboattach(fbo, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE,
                       &attach_type);
        p_getfboattach(fbo, GL_COLOR_ATTACHMENT0, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME,
                       &attach_name);
        CHECK(attach_type == GL_TEXTURE && (GLuint)attach_name == rt,
              "glGetNamedFramebufferAttachmentParameteriv reports texture attachment");
        p_fboparami(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, 64);
        GLint defw = 0;
        p_getfboparam(fbo, GL_FRAMEBUFFER_DEFAULT_WIDTH, &defw);
        CHECK(defw == 64, "named framebuffer default width parameter round-trips");
    }
    const GLfloat bg[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    p_clearnamedfbofv(fbo, GL_COLOR, 0, bg);
    p_bindfbo(GL_FRAMEBUFFER, fbo);
    p_viewport(0, 0, 64, 64);
    p_useprogram(prog);
    p_bindvao(vao);
    p_drawelements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, (const void *)0);
    p_texbarrier();
    p_finish();
    CHECK(p_geterror() == GL_NO_ERROR, "DSA pipeline draw raises no GL error");

    unsigned char fb[64 * 64 * 4];
    memset(fb, 0, sizeof(fb));
    p_getteximage(rt, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(fb), fb);
    const unsigned char *BL = &fb[(16 * 64 + 16) * 4];
    const unsigned char *BR = &fb[(16 * 64 + 48) * 4];
    const unsigned char *TL = &fb[(48 * 64 + 16) * 4];
    const unsigned char *TR = &fb[(48 * 64 + 48) * 4];
    printf("quad pixels BL=%d,%d,%d BR=%d,%d,%d TL=%d,%d,%d TR=%d,%d,%d\n",
           BL[0], BL[1], BL[2], BR[0], BR[1], BR[2], TL[0], TL[1], TL[2], TR[0], TR[1], TR[2]);
    CHECK(check_rgba(BL, 0, 0, 255, 255, 12), "bottom-left quadrant = blue * tint");
    CHECK(check_rgba(BR, 255, 128, 0, 255, 12), "bottom-right quadrant = yellow * tint");
    CHECK(check_rgba(TL, 255, 0, 0, 255, 12), "top-left quadrant = red * tint");
    CHECK(check_rgba(TR, 0, 128, 0, 255, 12), "top-right quadrant = green * tint");
    CHECK(check_rgba(&fb[0], 0, 0, 255, 255, 12),
          "texture readback is populated");

    /* glGetTextureSubImage: crop the top-right quadrant (x=32..63, y=32..63) */
    {
        unsigned char crop[32 * 32 * 4];
        memset(crop, 0, sizeof(crop));
        p_gettexsubimage(rt, 0, 32, 32, 0, 32, 32, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                         (GLsizei)sizeof(crop), crop);
        CHECK(check_rgba(&crop[(16 * 32 + 16) * 4], 0, 128, 0, 255, 12),
              "glGetTextureSubImage crops the rendered quadrant");
    }

    /* ================= 7. glTextureView of the render target ========= */
    {
        GLuint viewtex = 0;
        p_gentextures(1, &viewtex);
        p_texview(viewtex, GL_TEXTURE_2D, rt, GL_RGBA8, 0, 1, 0, 1);
        GLenum err = p_geterror();
        unsigned char vpx[64 * 64 * 4];
        memset(vpx, 0, sizeof(vpx));
        if (err == GL_NO_ERROR)
            p_getteximage(viewtex, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(vpx), vpx);
        printf("view texel (0,0): %d,%d,%d,%d err=0x%x\n", vpx[0], vpx[1], vpx[2], vpx[3], err);
        CHECK(err == GL_NO_ERROR, "glTextureView with targetless name raises no error");
        /* (0,0) is bottom-left => blue*tint = 0,0,128 */
        CHECK(check_rgba(vpx, 0, 0, 255, 255, 16),
              "glTextureView exposes the rendered texture storage");
        GLuint del = viewtex;
        glDeleteTextures(1, &del);
    }

    /* ================= 8. glBlitNamedFramebuffer + read/draw buffer == */
    {
        GLuint rt2 = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 32, 32);
        GLenum st = 0;
        GLuint fbo2 = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, rt2, 32, 32, &st);
        CHECK(st == GL_FRAMEBUFFER_COMPLETE, "second DSA FBO is complete");
        const GLfloat magenta[4] = {1.0f, 0.0f, 1.0f, 1.0f};
        p_clearnamedfbofv(fbo2, GL_COLOR, 0, magenta);
        p_blitnamedfbo(fbo, fbo2, 0, 0, 64, 64, 0, 0, 32, 32,
                       GL_COLOR_BUFFER_BIT, GL_NEAREST);
        unsigned char px[32 * 32 * 4];
        memset(px, 0, sizeof(px));
        p_getteximage(rt2, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(px), px);
        printf("blit dst pixel: %d,%d,%d,%d\n", px[0], px[1], px[2], px[3]);
        CHECK(check_rgba(px, 0, 0, 255, 255, 16),
              "glBlitNamedFramebuffer scales the rendered image into fbo2");
        const GLfloat yellow[4] = {1.0f, 1.0f, 0.0f, 1.0f};
        p_clearnamedfbofv(fbo2, GL_COLOR, 0, yellow);
        memset(px, 0, sizeof(px));
        p_getteximage(rt2, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(px), px);
        CHECK(check_rgba(px, 255, 255, 0, 255, 12),
              "glClearNamedFramebufferfv clears the attached target");
        GLuint del = rt2;
        glDeleteTextures(1, &del);
        p_deletefbos(1, &fbo2);
    }

    /* ================= 9. glClearTexImage / SubImage + copy ========== */
    {
        GLuint t = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 8, 8);
        const GLfloat green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
        const GLfloat red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
        p_cleartex(t, 0, GL_RGBA, GL_FLOAT, green);
        p_cleartexsub(t, 0, 2, 2, 0, 4, 4, 1, GL_RGBA, GL_FLOAT, red);
        unsigned char data[8 * 8 * 4];
        memset(data, 0, sizeof(data));
        p_getteximage(t, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(data), data);
        int ok = 1;
        for (int y = 0; y < 8; y++) {
            for (int x = 0; x < 8; x++) {
                const unsigned char *p = &data[(y * 8 + x) * 4];
                int in = (x >= 2 && x < 6 && y >= 2 && y < 6);
                if (in ? !check_rgba(p, 255, 0, 0, 255, 4)
                       : !check_rgba(p, 0, 255, 0, 255, 4))
                    ok = 0;
            }
        }
        CHECK(ok, "glClearTexImage + glClearTexSubImage clear the exact sub-rectangle");

        GLuint dst = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 8, 8);
        const GLfloat blue[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        p_cleartex(dst, 0, GL_RGBA, GL_FLOAT, blue);
        p_copyimg(t, GL_TEXTURE_2D, 0, 2, 2, 0, dst, GL_TEXTURE_2D, 0, 1, 1, 0, 4, 4, 1);
        unsigned char dpx[8 * 8 * 4];
        memset(dpx, 0, sizeof(dpx));
        p_getteximage(dst, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(dpx), dpx);
        CHECK(check_rgba(&dpx[(2 * 8 + 2) * 4], 255, 0, 0, 255, 4) &&
                  check_rgba(&dpx[0], 0, 0, 255, 255, 4) &&
                  check_rgba(&dpx[(6 * 8 + 6) * 4], 0, 0, 255, 255, 4),
              "glCopyImageSubData copies a sub-rectangle into the destination");

        /* 3D -> 2D copy from layer 1 */
        GLuint t3d = 0;
        p_createtextures(GL_TEXTURE_3D, 1, &t3d);
        p_texstorage3d(t3d, 1, GL_RGBA8, 4, 4, 2);
        unsigned char layers[4 * 4 * 2 * 4];
        for (int i = 0; i < 4 * 4; i++) {
            /* layer 0: red, layer 1: blue */
            layers[(i + 0) * 4 + 0] = 255; layers[(i + 0) * 4 + 1] = 0;
            layers[(i + 0) * 4 + 2] = 0;   layers[(i + 0) * 4 + 3] = 255;
            layers[(i + 16) * 4 + 0] = 0;  layers[(i + 16) * 4 + 1] = 0;
            layers[(i + 16) * 4 + 2] = 255; layers[(i + 16) * 4 + 3] = 255;
        }
        p_texsubimage3d(t3d, 0, 0, 0, 0, 4, 4, 2, GL_RGBA, GL_UNSIGNED_BYTE, layers);
        GLint depth = 0;
        p_gettexlevelparam(t3d, 0, GL_TEXTURE_DEPTH, &depth);
        CHECK(depth == 2, "DSA 3D texture reports depth 2");
        GLuint dst2 = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 4, 4);
        p_copyimg(t3d, GL_TEXTURE_3D, 0, 0, 0, 1, dst2, GL_TEXTURE_2D, 0, 0, 0, 0, 4, 4, 1);
        unsigned char cpx[4 * 4 * 4];
        memset(cpx, 0, sizeof(cpx));
        p_getteximage(dst2, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(cpx), cpx);
        CHECK(check_rgba(cpx, 0, 0, 255, 255, 4),
              "glCopyImageSubData copies 3D layer 1 to a 2D texture");
        p_cleartex(t3d, 0, GL_RGBA, GL_FLOAT, green);
        unsigned char t3back[4 * 4 * 2 * 4];
        memset(t3back, 0, sizeof(t3back));
        p_getteximage(t3d, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(t3back), t3back);
        CHECK(check_rgba(&t3back[0], 0, 255, 0, 255, 4) &&
                  check_rgba(&t3back[16 * 4], 0, 255, 0, 255, 4),
              "glClearTexImage clears every layer of the 3D texture");
        GLuint del[3] = {t, dst, dst2};
        glDeleteTextures(3, del);
        glDeleteTextures(1, &t3d);
    }

    /* ================= 10. 1D texture / parameters / mipmap =========== */
    {
        GLuint t1 = 0;
        p_createtextures(GL_TEXTURE_1D, 1, &t1);
        p_texstorage1d(t1, 3, GL_RGBA8, 4);
        unsigned char px[4 * 4] = {255, 0, 0, 255, 0, 255, 0, 255,
                                   0, 0, 255, 255, 255, 255, 0, 255};
        p_texsubimage1d(t1, 0, 0, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
        p_texparamf(t1, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_NEAREST);
        p_texparamf(t1, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        GLint pv = 0;
        p_gettexparam(t1, GL_TEXTURE_MIN_FILTER, &pv);
        CHECK(pv == GL_NEAREST_MIPMAP_NEAREST, "glTextureParameterf + glGetTextureParameteriv");
        GLint mip = 0;
        p_gettexlevelparam(t1, 2, GL_TEXTURE_WIDTH, &mip);
        CHECK(mip == 1, "1D texture mip level 2 width is 1");
        p_gentexmipmap(t1);
        unsigned char out[4 * 4] = {0};
        p_getteximage(t1, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(out), out);
        CHECK(check_rgba(out, 255, 0, 0, 255, 4), "1D texture subimage/get round-trip");
        const GLint iv[4] = {GL_ONE, GL_ZERO, GL_ZERO, GL_ZERO};
        const GLfloat fv[4] = {0.25f, 0.5f, 0.75f, 1.0f};
        const GLint srgb_iv[4] = {GL_RED, GL_ZERO, GL_ZERO, GL_ONE};
        const GLuint uiv[4] = {GL_ZERO, GL_ONE, GL_ONE, GL_ONE};
        p_texparamiv(t1, GL_TEXTURE_SWIZZLE_RGBA, iv);
        p_texparamfv(t1, GL_TEXTURE_BORDER_COLOR, fv);
        p_texparamIiv(t1, GL_TEXTURE_SWIZZLE_RGBA, srgb_iv);
        p_texparamIuiv(t1, GL_TEXTURE_SWIZZLE_RGBA, uiv);
        CHECK(p_geterror() == GL_NO_ERROR, "glTextureParameter{i,f,iv,fv,Iiv,Iuiv} raise no error");
        glDeleteTextures(1, &t1);
    }

    /* ================= 11. 2D array + multisample + named renderbuffer = */
    {
        GLuint tarr = 0;
        p_createtextures(GL_TEXTURE_2D_ARRAY, 1, &tarr);
        p_texstorage3d(tarr, 1, GL_RGBA8, 2, 2, 3);
        unsigned char arr[2 * 2 * 3 * 4];
        memset(arr, 0, sizeof(arr));
        for (int i = 0; i < 2 * 2 * 3; i++)
            arr[i * 4 + 3] = 255;
        arr[(2 * 2 * 2) * 4 + 0] = 255; /* layer 2, texel 0 red */
        p_texsubimage3d(tarr, 0, 0, 0, 0, 2, 2, 3, GL_RGBA, GL_UNSIGNED_BYTE, arr);
        unsigned char back[2 * 2 * 3 * 4];
        memset(back, 0, sizeof(back));
        p_getteximage(tarr, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(back), back);
        CHECK(check_rgba(&back[(2 * 2 * 2) * 4], 255, 0, 0, 255, 4) &&
                  check_rgba(&back[0], 0, 0, 0, 255, 4),
              "2D array texture subimage/get keeps layer 2 isolated");
        glDeleteTextures(1, &tarr);

        /* multisampled render target + resolve via glBlitNamedFramebuffer */
        GLuint ms = 0, rs = 0;
        p_createtextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &ms);
        p_texstorage2dms(ms, 4, GL_RGBA8, 16, 16, GL_TRUE);
        GLenum st = 0;
        GLuint fms = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, ms, 16, 16, &st);
        CHECK(st == GL_FRAMEBUFFER_COMPLETE, "multisample DSA FBO is complete");
        const GLfloat cyan[4] = {0.0f, 1.0f, 1.0f, 1.0f};
        p_clearnamedfbofv(fms, GL_COLOR, 0, cyan);
        rs = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 16, 16);
        GLenum st2 = 0;
        GLuint frs = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, rs, 16, 16, &st2);
        CHECK(st2 == GL_FRAMEBUFFER_COMPLETE, "resolve DSA FBO is complete");
        p_blitnamedfbo(fms, frs, 0, 0, 16, 16, 0, 0, 16, 16, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        unsigned char px[16 * 16 * 4];
        memset(px, 0, sizeof(px));
        p_getteximage(rs, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)sizeof(px), px);
        CHECK(check_rgba(px, 0, 255, 255, 255, 8), "multisample resolve blit keeps the clear color");
        glDeleteTextures(1, &ms);
        glDeleteTextures(1, &rs);
        p_deletefbos(1, &fms);
        p_deletefbos(1, &frs);

        /* depth/stencil renderbuffer via glNamedFramebufferRenderbuffer + fi clear */
        GLuint rbo = 0;
        glGenRenderbuffers(1, &rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, rbo);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, 16, 16);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        GLuint rt3 = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 16, 16);
        GLenum st3 = 0;
        GLuint f3 = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, rt3, 16, 16, &st3);
        p_fbordrenderbuffer(f3, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rbo);
        GLenum st4 = p_checkfbo(f3, GL_FRAMEBUFFER);
        p_clearnamedfbofi(f3, GL_DEPTH_STENCIL, 0, 1.0f, 0);
        CHECK(st4 == GL_FRAMEBUFFER_COMPLETE && p_geterror() == GL_NO_ERROR,
              "named depth/stencil renderbuffer attach + glClearNamedFramebufferfi");
        glDeleteRenderbuffers(1, &rbo);
        glDeleteTextures(1, &rt3);
        p_deletefbos(1, &f3);
    }

    /* ================= 12. integer RT clears (iv / uiv) =============== */
    {
        GLuint ti = 0, tu = 0;
        p_createtextures(GL_TEXTURE_2D, 1, &ti);
        p_texstorage2d(ti, 1, GL_RGBA8I, 4, 4);
        p_texparami(ti, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p_texparami(ti, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        GLenum st = 0;
        GLuint fi = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, ti, 4, 4, &st);
        const GLint ival[4] = {7, -3, 12, 100};
        p_clearnamedfboiv(fi, GL_COLOR, 0, ival);
        GLint out[4 * 4 * 4] = {0};
        p_getteximage(ti, 0, GL_RGBA_INTEGER, GL_INT, (GLsizei)sizeof(out), out);
        CHECK(st == GL_FRAMEBUFFER_COMPLETE && out[0] == 7 && out[1] == -3 && out[2] == 12,
              "glClearNamedFramebufferiv clears an RGBA8I target");

        p_createtextures(GL_TEXTURE_2D, 1, &tu);
        p_texstorage2d(tu, 1, GL_RGBA8UI, 4, 4);
        p_texparami(tu, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p_texparami(tu, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        GLenum st2 = 0;
        GLuint fu = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, tu, 4, 4, &st2);
        const GLuint uval[4] = {200, 3, 4, 5};
        p_clearnamedfbouiv(fu, GL_COLOR, 0, uval);
        GLuint uout[4 * 4 * 4] = {0};
        p_getteximage(tu, 0, GL_RGBA_INTEGER, GL_UNSIGNED_INT, (GLsizei)sizeof(uout), uout);
        CHECK(st2 == GL_FRAMEBUFFER_COMPLETE && uout[0] == 200 && uout[3] == 5,
              "glClearNamedFramebufferuiv clears an RGBA8UI target");
        glDeleteTextures(1, &ti);
        glDeleteTextures(1, &tu);
        p_deletefbos(1, &fi);
        p_deletefbos(1, &fu);
    }

    /* ================= 13. DSA buffers: map/copy/clear/bind =========== */
    {
        float initial[8];
        for (int i = 0; i < 8; i++)
            initial[i] = (float)i;
        GLuint b1 = 0, b2 = 0;
        p_createbuffers(1, &b1);
        p_namedbufstorage(b1, sizeof(initial), initial,
                          GL_DYNAMIC_STORAGE_BIT | GL_MAP_READ_BIT | GL_MAP_WRITE_BIT |
                              GL_MAP_PERSISTENT_BIT);
        GLint imm = 0, flags = 0;
        p_getnamedbufparam(b1, GL_BUFFER_IMMUTABLE_STORAGE, &imm);
        p_getnamedbufparam(b1, GL_BUFFER_STORAGE_FLAGS, &flags);
        CHECK(imm == 1 && (flags & GL_MAP_PERSISTENT_BIT),
              "glNamedBufferStorage flags are queryable");
        float *m = (float *)p_mapnamedbufrange(b1, 0, sizeof(initial),
                                               GL_MAP_WRITE_BIT | GL_MAP_READ_BIT |
                                                   GL_MAP_PERSISTENT_BIT |
                                                   GL_MAP_FLUSH_EXPLICIT_BIT);
        CHECK(m != NULL && m[3] == 3.0f, "glMapNamedBufferRange exposes buffer data");
        GLint moff = -1, mlen = -1;
        p_getnamedbufparam(b1, GL_BUFFER_MAP_OFFSET, &moff);
        p_getnamedbufparam(b1, GL_BUFFER_MAP_LENGTH, &mlen);
        CHECK(moff == 0 && mlen == (GLint)sizeof(initial),
              "mapped range offset/length are reported");
        if (m) {
            m[3] = 42.0f;
            p_flushnamedbuf(b1, 0, sizeof(initial));
            p_unmapnamedbuf(b1);
        }
        float after[8] = {0};
        p_getnamedbufsubdata(b1, 0, sizeof(after), after);
        CHECK(after[3] == 42.0f, "glFlushMappedNamedBufferRange + unmap persist the write");

        /* map whole buffer with glMapNamedBuffer */
        float *whole = (float *)p_mapnamedbuf(b1, GL_READ_ONLY);
        CHECK(whole != NULL && whole[4] == 4.0f, "glMapNamedBuffer maps the whole buffer");
        if (whole)
            p_unmapnamedbuf(b1);

        p_namedbufsubdata(b1, 0, sizeof(float), &(float){99.0f});
        p_getnamedbufsubdata(b1, 0, sizeof(float), after);
        CHECK(after[0] == 99.0f, "glNamedBufferSubData + glGetNamedBufferSubData round-trip");

        /* glCopyNamedBufferSubData */
        p_createbuffers(1, &b2);
        p_namedbufdata(b2, sizeof(initial), NULL, GL_DYNAMIC_COPY);
        p_copynamedbuf(b1, b2, 0, 0, sizeof(initial));
        memset(after, 0, sizeof(after));
        p_getnamedbufsubdata(b2, 0, sizeof(after), after);
        CHECK(after[0] == 99.0f && after[3] == 42.0f,
              "glCopyNamedBufferSubData copies buffer contents");

        /* glClearBufferData / glClearBufferSubData on bound buffer */
        p_bindbuf(GL_ARRAY_BUFFER, b2);
        const unsigned char fill[4] = {1, 2, 3, 4};
        p_clearbufdata(GL_ARRAY_BUFFER, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, fill);
        unsigned char cleared[sizeof(initial)];
        memset(cleared, 0, sizeof(cleared));
        p_getbufsubdata(GL_ARRAY_BUFFER, 0, sizeof(cleared), cleared);
        CHECK(cleared[0] == 1 && cleared[3] == 4 && cleared[7] == 4,
              "glClearBufferData fills the buffer with the repeated pattern");
        p_clearbufsubdata(GL_ARRAY_BUFFER, GL_RGBA8, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        memset(cleared, 0xff, sizeof(cleared));
        p_getbufsubdata(GL_ARRAY_BUFFER, 0, sizeof(cleared), cleared);
        CHECK(cleared[0] == 1 && cleared[4] == 0 && cleared[8] == 1,
              "glClearBufferSubData clears a byte range");
        p_bindbuf(GL_ARRAY_BUFFER, 0);

        /* glBindBuffersBase / glBindBufferBase / glBindBufferRange */
        GLuint pair[2] = {b1, b2};
        p_bindbufsbase(GL_UNIFORM_BUFFER, 6, 2, pair);
        GLint bb6 = 0, bb7 = 0;
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 6, &bb6);
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 7, &bb7);
        CHECK((GLuint)bb6 == b1 && (GLuint)bb7 == b2,
              "glBindBuffersBase binds consecutive indexed targets");
        p_bindbufrange(GL_TRANSFORM_FEEDBACK_BUFFER, 2, b1, 16, 16);
        GLint bb8 = 0, bs8 = 0, bo8 = 0;
        p_getintegeriv(GL_TRANSFORM_FEEDBACK_BUFFER_BINDING, 2, &bb8);
        p_getintegeriv(GL_TRANSFORM_FEEDBACK_BUFFER_SIZE, 2, &bs8);
        p_getintegeriv(GL_TRANSFORM_FEEDBACK_BUFFER_START, 2, &bo8);
        CHECK((GLuint)bb8 == b1 && bo8 == 16 && bs8 == 16,
              "glBindBufferRange binds offset/size at index 2");
        p_bindbufbase(GL_UNIFORM_BUFFER, 9, b2);
        GLint bb9 = 0;
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 9, &bb9);
        CHECK((GLuint)bb9 == b2, "glBindBufferBase binds index 9");

        while (p_geterror() != GL_NO_ERROR) {
        }
    }

    /* ================= 14. VAO multi-buffer + integer attrib ========= */
    {
        /* Separate position / uv buffers bound with glVertexArrayVertexBuffers */
        GLuint posb = 0, uvb = 0, vb[2] = {0, 0};
        static const GLfloat pos[4 * 2] = {-1, -1, 1, -1, 1, 1, -1, 1};
        static const GLfloat uv[4 * 2] = {0, 0, 1, 0, 1, 1, 0, 1};
        p_createbuffers(2, vb);
        posb = vb[0];
        uvb = vb[1];
        p_namedbufstorage(posb, sizeof(pos), pos, GL_DYNAMIC_STORAGE_BIT);
        p_namedbufstorage(uvb, sizeof(uv), uv, GL_DYNAMIC_STORAGE_BIT);
        GLuint vao2 = 0;
        p_createvaos(1, &vao2);
        {
            GLuint bufs[2] = {posb, uvb};
            GLintptr offs[2] = {0, 0};
            GLsizei strides[2] = {2 * sizeof(GLfloat), 2 * sizeof(GLfloat)};
            p_vaovertexbuffers(vao2, 0, 2, bufs, offs, strides);
        }
        p_vaoattribformat(vao2, 0, 2, GL_FLOAT, GL_FALSE, 0);
        p_vaoattribbinding(vao2, 0, 0);
        p_enablevaoattrib(vao2, 0);
        p_vaoattribformat(vao2, 1, 2, GL_FLOAT, GL_FALSE, 0);
        p_vaoattribbinding(vao2, 1, 1);
        p_enablevaoattrib(vao2, 1);
        p_vaoelementbuffer(vao2, ebo);

        GLuint rt_two = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 16, 16);
        GLenum st = 0;
        GLuint fbo_two = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, rt_two, 16, 16, &st);
        p_bindfbo(GL_FRAMEBUFFER, fbo_two);
        p_viewport(0, 0, 16, 16);
        p_useprogram(prog);
        p_bindvao(vao2);
        p_drawelements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, (const void *)0);
        p_finish();
        unsigned char px[4] = {0, 0, 0, 0};
        p_gettexsubimage(rt_two, 0, 4, 4, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, px);
        printf("multi-buffer VAO pixel: %d,%d,%d,%d\n", px[0], px[1], px[2], px[3]);
        CHECK(st == GL_FRAMEBUFFER_COMPLETE && check_rgba(px, 0, 0, 255, 255, 12),
              "glVertexArrayVertexBuffers + element buffer renders correctly");
        glDeleteTextures(1, &rt_two);
        p_deletefbos(1, &fbo_two);

        /* Integer attribute program: positions as ivec2 in [-8, 8] */
        static const GLint ipos[3 * 2] = {-8, -8, 8, -8, 0, 8};
        GLuint ibuf = 0;
        p_createbuffers(1, &ibuf);
        p_namedbufstorage(ibuf, sizeof(ipos), ipos, GL_DYNAMIC_STORAGE_BIT);
        GLuint iva = 0;
        p_createvaos(1, &iva);
        p_vaovertexbuffer(iva, 0, ibuf, 0, 2 * sizeof(GLint));
        p_vaoattribiformat(iva, 0, 2, GL_INT, 0);
        p_vaoattribbinding(iva, 0, 0);
        p_enablevaoattrib(iva, 0);
        p_vaoattribbinding(iva, 1, 0);

        GLfloat fcolor[4] = {1.0f, 1.0f, 0.0f, 1.0f};
        GLuint fubo = 0;
        p_createbuffers(1, &fubo);
        p_namedbufstorage(fubo, sizeof(fcolor), fcolor, GL_DYNAMIC_STORAGE_BIT);
        p_bindbufbase(GL_UNIFORM_BUFFER, 2, fubo);

        GLuint fvs = compile_shader(p_createshader, p_shadersource, p_compileshader,
                                    p_getshaderiv, p_getshaderinfolog, p_deleteshader,
                                    GL_VERTEX_SHADER, k_flat_vs, "flat vs450");
        GLuint ffs = compile_shader(p_createshader, p_shadersource, p_compileshader,
                                    p_getshaderiv, p_getshaderinfolog, p_deleteshader,
                                    GL_FRAGMENT_SHADER, k_flat_fs, "flat fs450");
        if (!fvs || !ffs)
            return 1;
        GLuint flatprog = link_program(p_createprogram, p_attachshader, p_linkprogram,
                                       p_getprogramiv, p_getprograminfolog, p_deleteshader,
                                       fvs, ffs, "flat program");
        if (!flatprog)
            return 1;

        GLuint rt_flat = make_rgba8_tex2d(p_createtextures, p_texstorage2d, p_texparami, 16, 16);
        GLenum st2 = 0;
        GLuint fbo_flat = make_fbo(p_createfbos, p_fbotexture, p_checkfbo, rt_flat, 16, 16, &st2);
        p_bindfbo(GL_FRAMEBUFFER, fbo_flat);
        p_viewport(0, 0, 16, 16);
        p_useprogram(flatprog);
        p_bindvao(iva);
        p_drawarrays(GL_TRIANGLES, 0, 3);
        p_finish();
        unsigned char fpx[4] = {0, 0, 0, 0};
        p_gettexsubimage(rt_flat, 0, 8, 2, 0, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, fpx);
        printf("integer-attrib pixel: %d,%d,%d,%d\n", fpx[0], fpx[1], fpx[2], fpx[3]);
        CHECK(st2 == GL_FRAMEBUFFER_COMPLETE && check_rgba(fpx, 255, 255, 0, 255, 12),
              "glVertexArrayAttribIFormat (ivec2) renders correctly");
        glDeleteTextures(1, &rt_flat);
        p_deletefbos(1, &fbo_flat);
        p_deleteprogram(flatprog);
        glDeleteVertexArrays(1, &iva);
        glDeleteBuffers(1, &ibuf);
        glDeleteBuffers(1, &fubo);
        glDeleteVertexArrays(1, &vao2);
        glDeleteBuffers(2, vb);
    }

    /* ================= 15. vertex-array L-format / divisor API ======= */
    {
        /* L-format is accepted at the API level even though GLSL double is
           rejected by the shim; divisor APIs are part of GL 4.3/4.5 DSA. */
        GLuint va = 0;
        p_createvaos(1, &va);
        p_vaoattriblformat(va, 2, 4, GL_DOUBLE, 0);
        p_vaobindingdivisor(va, 0, 1);
        p_disablevaoattrib(va, 0);
        p_vaoattribbinding(va, 2, 0);
        CHECK(p_geterror() == GL_NO_ERROR,
              "glVertexArrayAttribLFormat / BindingDivisor / Disable raise no error");
        glDeleteVertexArrays(1, &va);
    }

    /* ================= 16. unsupported features are rejected ========= */
    {
        struct {
            const char *name;
            const char *src;
        } bads[] = {
            {"compute", k_reject_compute},      {"SSBO", k_reject_ssbo},
            {"image load/store", k_reject_image}, {"tessellation", k_reject_tess},
            {"double", k_reject_double},        {"subroutine", k_reject_subroutine},
        };
        for (size_t k = 0; k < sizeof(bads) / sizeof(bads[0]); k++) {
            GLuint sh = p_createshader(GL_FRAGMENT_SHADER);
            const GLchar *s = bads[k].src;
            p_shadersource(sh, 1, &s, NULL);
            p_compileshader(sh);
            GLint ok = 1;
            p_getshaderiv(sh, GL_COMPILE_STATUS, &ok);
            char log[2048] = "";
            p_getshaderinfolog(sh, sizeof(log), NULL, log);
            char msg[128];
            snprintf(msg, sizeof(msg), "%s shader rejected with NekoRender error", bads[k].name);
            CHECK(!ok && strstr(log, "NekoRender") != NULL, msg);
            p_deleteshader(sh);
        }

        while (p_geterror() != GL_NO_ERROR) {
        }
        p_dispatch(1, 1, 1);
        p_dispatchindirect(0);
        p_barrier(GL_ALL_BARRIER_BITS);
        p_barrierregion(GL_ALL_BARRIER_BITS);
        p_ssbobind(prog, 0, 0);
        p_bindimagetexture(0, tex, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
        GLuint imgtex[1] = {tex};
        p_bindimagetextures(0, 1, imgtex);
        CHECK(p_geterror() == GL_NO_ERROR,
              "compute/image/SSBO entry points stay inert stubs without GL errors");
    }

    /* ================= 17. texture binding queries =================== */
    {
        GLuint pair[2] = {tex, rt};
        p_bindtextures(5, 2, pair);
        GLint b5 = 0, b6 = 0;
        p_activetex(GL_TEXTURE5);
        p_getintegerv(GL_TEXTURE_BINDING_2D, &b5);
        p_activetex(GL_TEXTURE6);
        p_getintegerv(GL_TEXTURE_BINDING_2D, &b6);
        p_activetex(GL_TEXTURE0);
        CHECK((GLuint)b5 == tex && (GLuint)b6 == rt,
              "glBindTextures binds consecutive texture units");
        (void)p_bindtex;
    }
    CHECK(p_geterror() == GL_NO_ERROR, "no GL error before cleanup");

    /* ================= 18. cleanup ==================================== */
    p_bindfbo(GL_FRAMEBUFFER, 0);
    p_bindvao(0);
    p_useprogram(0);
    p_deleteprogram(prog);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
    glDeleteBuffers(1, &ebo);
    glDeleteBuffers(1, &ubo);
    glDeleteTextures(1, &tex);
    glDeleteTextures(1, &rt);
    p_deletefbos(1, &fbo);
    glXMakeContextCurrent(dpy, None, None, NULL);
    glXDestroyContext(dpy, ctx);
    glXDestroyPbuffer(dpy, pbuf);
    XCloseDisplay(dpy);

    if (g_fail) {
        fprintf(stderr, "GL45EST FAIL: %d of %d checks failed\n", g_fail, g_checks);
        return 1;
    }
    printf("GL45EST PASS: %d checks\n", g_checks);
    return 0;
}
