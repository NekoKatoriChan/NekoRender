/*
 * NekoRender conformance test: request a GL 4.5 Core context through the
 * shim on a machine that only offers 3.3, then exercise GLSL 450.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <X11/Xlib.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>
#include <GL/glxext.h>

static int g_fail = 0;

#define CHECK(cond, msg)                            \
    do {                                            \
        if (!(cond)) {                              \
            fprintf(stderr, "FAIL: %s\n", msg);     \
            g_fail++;                               \
        } else {                                    \
            printf("ok: %s\n", msg);                \
        }                                           \
    } while (0)

#define GETPROC(var, type, name)                                                  \
    type var = (type)glXGetProcAddressARB((const GLubyte *)(name));               \
    do {                                                                          \
        if (!var) {                                                               \
            fprintf(stderr, "FAIL: missing entry point %s\n", name);              \
            g_fail++;                                                             \
            return 1;                                                             \
        }                                                                         \
    } while (0)

/* Old / simple function pointer types (kept local to the test). */
typedef void (*PFN_VIEWPORT)(GLint, GLint, GLsizei, GLsizei);
typedef void (*PFN_CLEARCOLOR)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (*PFN_CLEAR)(GLbitfield);
typedef void (*PFN_FINISH)(void);
typedef void (*PFN_READPIXELS)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
typedef GLenum (*PFN_GETERROR)(void);
typedef const GLubyte *(*PFN_GETSTRING)(GLenum);
typedef const GLubyte *(*PFN_GETSTRINGI)(GLenum, GLuint);
typedef void (*PFN_GETINTEGERV)(GLenum, GLint *);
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
typedef void (*PFN_CREATEBUFFERS)(GLsizei, GLuint *);
typedef void (*PFN_NAMEDBUFFERDATA)(GLuint, GLsizeiptr, const void *, GLenum);
typedef void (*PFN_BINDBUFFERBASE)(GLenum, GLuint, GLuint);
typedef void (*PFN_CREATEVERTEXARRAYS)(GLsizei, GLuint *);
typedef void (*PFN_VERTEXARRAYVERTEXBUFFER)(GLuint, GLuint, GLuint, GLintptr, GLsizei);
typedef void (*PFN_VERTEXARRAYATTRIBFORMAT)(GLuint, GLuint, GLint, GLenum, GLboolean, GLuint);
typedef void (*PFN_VERTEXARRAYATTRIBBINDING)(GLuint, GLuint, GLuint);
typedef void (*PFN_ENABLEVERTEXARRAYATTRIB)(GLuint, GLuint);
typedef void (*PFN_BINDVERTEXARRAY)(GLuint);
typedef void (*PFN_DRAWARRAYS)(GLenum, GLint, GLsizei);
typedef void (*PFN_CREATETEXTURES)(GLenum, GLsizei, GLuint *);
typedef void (*PFN_DELETETEXTURES)(GLsizei, const GLuint *);
typedef void (*PFN_GENTEXTURES)(GLsizei, GLuint *);
typedef void (*PFN_TEXTURESTORAGE2D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei);
typedef void (*PFN_TEXTURESUBIMAGE2D)(GLuint, GLint, GLint, GLint, GLsizei, GLsizei, GLenum,
                                      GLenum, const void *);
typedef void (*PFN_TEXTUREPARAMETERI)(GLuint, GLenum, GLint);
typedef void (*PFN_BINDTEXTUREUNIT)(GLuint, GLuint);
typedef void (*PFN_CREATEFRAMEBUFFERS)(GLsizei, GLuint *);
typedef void (*PFN_NAMEDFRAMEBUFFERTEXTURE)(GLuint, GLenum, GLuint, GLint);
typedef GLenum (*PFN_CHECKNAMEDFRAMEBUFFERSTATUS)(GLuint, GLenum);
typedef void (*PFN_BINDFRAMEBUFFER)(GLenum, GLuint);
typedef void (*PFN_CLEARTEXIMAGE)(GLuint, GLint, GLenum, GLenum, const void *);
typedef void (*PFN_CLEARTEXSUBIMAGE)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei,
                                     GLsizei, GLenum, GLenum, const void *);
typedef void (*PFN_TEXTUREVIEW)(GLuint, GLenum, GLuint, GLenum, GLuint, GLuint, GLuint, GLuint);
typedef void (*PFN_GETTEXTUREIMAGE)(GLuint, GLint, GLenum, GLenum, GLsizei, void *);
typedef void (*PFN_TEXTURESTORAGE3D)(GLuint, GLsizei, GLenum, GLsizei, GLsizei, GLsizei);
typedef void (*PFN_TEXTURESUBIMAGE3D)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei,
                                      GLenum, GLenum, const void *);
typedef void (*PFN_GETTEXLEVELPARAMIV)(GLuint, GLint, GLenum, GLint *);
typedef void (*PFN_ACTIVETEXTURE)(GLenum);
typedef void (*PFN_DISPATCHCOMPUTE)(GLuint, GLuint, GLuint);
typedef void (*PFN_MEMORYBARRIER)(GLbitfield);
typedef void (*PFN_BINDIMAGETEXTURE)(GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum);
typedef void (*PFN_SHADERSTORAGEBLOCKBINDING)(GLuint, GLuint, GLuint);
typedef void (*PFN_GETTEXTURESUBIMAGE)(GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei,
                                       GLenum, GLenum, GLsizei, void *);
typedef void (*PFN_COPYIMAGESUBDATA)(GLuint, GLenum, GLint, GLint, GLint, GLint, GLuint, GLenum,
                                     GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei);
typedef void (*PFN_BINDTEXTURES)(GLuint, GLsizei, const GLuint *);
typedef void (*PFN_BINDBUFFERSBASE)(GLenum, GLuint, GLsizei, const GLuint *);
typedef void (*PFN_BINDBUFFERSRANGE)(GLenum, GLuint, GLsizei, const GLuint *, const GLintptr *,
                                     const GLsizeiptr *);
typedef void (*PFN_NAMEDBUFFERSTORAGE)(GLuint, GLsizeiptr, const void *, GLbitfield);
typedef void (*PFN_GETNAMEDBUFFERPARAMIV)(GLuint, GLenum, GLint *);
typedef void *(*PFN_MAPNAMEDBUFFERRANGE)(GLuint, GLintptr, GLsizeiptr, GLbitfield);
typedef GLboolean (*PFN_UNMAPNAMEDBUFFER)(GLuint);
typedef void (*PFN_FLUSHNAMEDBUFFERRANGE)(GLuint, GLintptr, GLsizeiptr);
typedef void (*PFN_CLEARBUFFERDATA)(GLenum, GLenum, GLenum, GLenum, const void *);
typedef void (*PFN_CLEARBUFFERSUBDATA)(GLenum, GLenum, GLintptr, GLsizeiptr, GLenum, GLenum,
                                       const void *);
typedef void (*PFN_GETINTEGERIV)(GLenum, GLuint, GLint *);
typedef void (*PFN_BINDBUFFER)(GLenum, GLuint);
typedef void (*PFN_GETBUFFERSUBDATA)(GLenum, GLintptr, GLsizeiptr, void *);

typedef GLXContext (*PFN_CREATE_CONTEXT_ATTRIBS)(Display *, GLXFBConfig, GLXContext, Bool,
                                                 const int *);

static const char *k_vs450 =
    "#version 450 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "layout(location = 1) in vec3 col;\n"
    "out vec3 vcol;\n"
    "void main() {\n"
    "    vcol = col;\n"
    "    gl_Position = vec4(pos, 0.0, 1.0);\n"
    "}\n";

static const char *k_fs450 =
    "#version 450 core\n"
    "layout(binding = 1) uniform Params {\n"
    "    vec4 tint;\n"
    "} params;\n"
    "layout(binding = 2) uniform sampler2D tex;\n"
    "in vec3 vcol;\n"
    "layout(location = 0) out vec4 outColor;\n"
    "void main() {\n"
    "    outColor = texture(tex, vec2(0.5, 0.5)) * params.tint * vec4(vcol, 1.0);\n"
    "}\n";

static const char *k_bad_fs =
    "#version 450 core\n"
    "layout(std430, binding = 0) buffer Data { float values[]; };\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(values[0]); }\n";

static const char *k_bad_compute =
    "#version 450 core\n"
    "layout(local_size_x = 1) in;\n"
    "void main() {}\n";
static const char *k_bad_image =
    "#version 450 core\n"
    "layout(binding = 0, rgba8) uniform image2D img;\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = imageLoad(img, ivec2(0)); }\n";
static const char *k_bad_tess =
    "#version 450 core\n"
    "layout(vertices = 3) out;\n"
    "void main() { gl_out[gl_InvocationID].gl_Position = vec4(1.0); }\n";
static const char *k_bad_double =
    "#version 450 core\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { double d = 1.0; o = vec4(d); }\n";
static const char *k_bad_subroutine =
    "#version 450 core\n"
    "subroutine vec4 foo();\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = vec4(1.0); }\n";

static const char *k_fs_sampler_array =
    "#version 450 core\n"
    "layout(binding = 5) uniform sampler2D texs[2];\n"
    "layout(location = 0) out vec4 o;\n"
    "void main() { o = texture(texs[0], vec2(0.5)) + texture(texs[1], vec2(0.5)); }\n";

int main(int argc, char **argv) {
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
        GLX_DEPTH_SIZE,    24,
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

    int pb_attribs[] = {
        GLX_PBUFFER_WIDTH,  64,
        GLX_PBUFFER_HEIGHT, 64,
        None,
    };
    GLXPbuffer pbuf = glXCreatePbuffer(dpy, cfg, pb_attribs);
    if (!pbuf) {
        fprintf(stderr, "FAIL: cannot create pbuffer\n");
        return 1;
    }

    GETPROC(create_ctx, PFN_CREATE_CONTEXT_ATTRIBS, "glXCreateContextAttribsARB");
    if (argc > 1 && !strcmp(argv[1], "--33-only")) {
        int a33[] = {
            GLX_CONTEXT_MAJOR_VERSION_ARB, 3,
            GLX_CONTEXT_MINOR_VERSION_ARB, 3,
            GLX_CONTEXT_PROFILE_MASK_ARB,  GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
            None,
        };
        GLXContext c33 = create_ctx(dpy, cfg, NULL, True, a33);
        if (!c33) {
            fprintf(stderr, "FAIL: cannot create 3.3 context\n");
            return 1;
        }
        glXMakeContextCurrent(dpy, pbuf, pbuf, c33);
        GETPROC(p_gs33, PFN_GETSTRING, "glGetString");
        printf("GL_VERSION: %s\n", (const char *)p_gs33(GL_VERSION));
        glXMakeContextCurrent(dpy, None, None, NULL);
        glXDestroyContext(dpy, c33);
        glXDestroyPbuffer(dpy, pbuf);
        XCloseDisplay(dpy);
        return 0;
    }
    int ctx_attribs[] = {
        GLX_CONTEXT_MAJOR_VERSION_ARB, 4,
        GLX_CONTEXT_MINOR_VERSION_ARB, 5,
        GLX_CONTEXT_PROFILE_MASK_ARB,  GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
        None,
    };
    GLXContext ctx = create_ctx(dpy, cfg, NULL, True, ctx_attribs);
    CHECK(ctx != NULL, "context requested as 4.5 core was created");
    if (!ctx)
        return 1;
    CHECK(glXMakeContextCurrent(dpy, pbuf, pbuf, ctx), "context made current");

    /* ---- version / extension spoofing -------------------------------- */
    GETPROC(p_getstring, PFN_GETSTRING, "glGetString");
    GETPROC(p_getstringi, PFN_GETSTRINGI, "glGetStringi");
    GETPROC(p_getintegerv, PFN_GETINTEGERV, "glGetIntegerv");
    GETPROC(p_geterror, PFN_GETERROR, "glGetError");

    const char *ver = (const char *)p_getstring(GL_VERSION);
    const char *sl = (const char *)p_getstring(GL_SHADING_LANGUAGE_VERSION);
    printf("GL_VERSION: %s\nGLSL: %s\n", ver ? ver : "(null)", sl ? sl : "(null)");
    CHECK(ver && strstr(ver, "4.5") && strstr(ver, "NekoRender"),
          "GL_VERSION reports translated 4.5");
    CHECK(sl && !strcmp(sl, "4.50"), "GLSL version reports 4.50");

    GLint major = 0, minor = 0, next = 0;
    p_getintegerv(GL_MAJOR_VERSION, &major);
    p_getintegerv(GL_MINOR_VERSION, &minor);
    p_getintegerv(GL_NUM_EXTENSIONS, &next);
    CHECK(major == 4 && minor == 5, "glGetIntegerv major/minor reports 4.5");
    int found_dsa = 0;
    for (GLint i = 0; i < next; i++) {
        const char *e = (const char *)p_getstringi(GL_EXTENSIONS, (GLuint)i);
        if (e && !strcmp(e, "GL_ARB_direct_state_access")) {
            found_dsa = 1;
            break;
        }
    }
    CHECK(found_dsa, "extension list advertises GL_ARB_direct_state_access");
    const char *legacy_exts = (const char *)p_getstring(GL_EXTENSIONS);
    CHECK(legacy_exts && strstr(legacy_exts, "GL_ARB_direct_state_access"),
          "glGetString(GL_EXTENSIONS) includes emulated extensions");

    /* ---- shader compilation with layout(binding) --------------------- */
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
    GETPROC(p_deletprogram, PFN_DELETEPROGRAM, "glDeleteProgram");
    GETPROC(p_useprogram, PFN_USEPROGRAM, "glUseProgram");

    GLuint vs = p_createshader(GL_VERTEX_SHADER);
    const GLchar *vsrc = k_vs450;
    p_shadersource(vs, 1, &vsrc, NULL);
    p_compileshader(vs);
    GLint ok = 0;
    p_getshaderiv(vs, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        p_getshaderinfolog(vs, sizeof(log), NULL, log);
        fprintf(stderr, "vertex shader log: %s\n", log);
    }
    CHECK(ok, "GLSL 450 vertex shader compiles");

    GLuint fs = p_createshader(GL_FRAGMENT_SHADER);
    const GLchar *fsrc = k_fs450;
    p_shadersource(fs, 1, &fsrc, NULL);
    p_compileshader(fs);
    ok = 0;
    p_getshaderiv(fs, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        p_getshaderinfolog(fs, sizeof(log), NULL, log);
        fprintf(stderr, "fragment shader log: %s\n", log);
    }
    CHECK(ok, "GLSL 450 fragment shader with layout(binding) compiles");

    GLuint prog = p_createprogram();
    p_attachshader(prog, vs);
    p_attachshader(prog, fs);
    p_linkprogram(prog);
    ok = 0;
    p_getprogramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        p_getprograminfolog(prog, sizeof(log), NULL, log);
        fprintf(stderr, "link log: %s\n", log);
    }
    CHECK(ok, "program with binding-mapped UBO and sampler links");

    /* ---- unsupported feature must be rejected ------------------------ */
    GLuint bad = p_createshader(GL_FRAGMENT_SHADER);
    const GLchar *bsrc = k_bad_fs;
    p_shadersource(bad, 1, &bsrc, NULL);
    p_compileshader(bad);
    GLint bad_ok = 1;
    p_getshaderiv(bad, GL_COMPILE_STATUS, &bad_ok);
    char badlog[2048] = "";
    p_getshaderinfolog(bad, sizeof(badlog), NULL, badlog);
    CHECK(!bad_ok && strstr(badlog, "NekoRender") != NULL,
          "SSBO shader is rejected with a clear NekoRender error");
    p_deleteshader(bad);

    {
        struct {
            const char *name;
            const char *src;
        } bads[] = {
            {"compute", k_bad_compute},
            {"image load/store", k_bad_image},
            {"tessellation", k_bad_tess},
            {"double precision", k_bad_double},
            {"subroutine", k_bad_subroutine},
        };
        for (size_t k = 0; k < sizeof(bads) / sizeof(bads[0]); k++) {
            GLuint sh = p_createshader(GL_FRAGMENT_SHADER);
            const GLchar *ssrc = bads[k].src;
            p_shadersource(sh, 1, &ssrc, NULL);
            p_compileshader(sh);
            GLint cok = 1;
            p_getshaderiv(sh, GL_COMPILE_STATUS, &cok);
            char clog[2048] = "";
            p_getshaderinfolog(sh, sizeof(clog), NULL, clog);
            char msg[160];
            snprintf(msg, sizeof(msg), "%s shader is rejected with a NekoRender error",
                     bads[k].name);
            CHECK(!cok && strstr(clog, "NekoRender") != NULL, msg);
            p_deleteshader(sh);
        }
    }

    /* sampler array with layout(binding) still translates cleanly */
    {
        GLuint sfs = p_createshader(GL_FRAGMENT_SHADER);
        const GLchar *ssrc = k_fs_sampler_array;
        p_shadersource(sfs, 1, &ssrc, NULL);
        p_compileshader(sfs);
        GLint s_ok = 0;
        p_getshaderiv(sfs, GL_COMPILE_STATUS, &s_ok);
        if (!s_ok) {
            char slog[2048];
            p_getshaderinfolog(sfs, sizeof(slog), NULL, slog);
            fprintf(stderr, "sampler array shader log: %s\n", slog);
        }
        GLuint sprog = p_createprogram();
        p_attachshader(sprog, vs);
        p_attachshader(sprog, sfs);
        p_linkprogram(sprog);
        GLint l_ok = 0;
        p_getprogramiv(sprog, GL_LINK_STATUS, &l_ok);
        CHECK(s_ok && l_ok, "sampler array with layout(binding=5) compiles and links");
        p_deleteshader(sfs);
        p_deletprogram(sprog);
    }

    /* ---- DSA: buffers, textures, VAO, FBO ----------------------------- */
    GETPROC(p_createbuffers, PFN_CREATEBUFFERS, "glCreateBuffers");
    GETPROC(p_namedbufferdata, PFN_NAMEDBUFFERDATA, "glNamedBufferData");
    GETPROC(p_bindbufferbase, PFN_BINDBUFFERBASE, "glBindBufferBase");
    GETPROC(p_createvaos, PFN_CREATEVERTEXARRAYS, "glCreateVertexArrays");
    GETPROC(p_vaobuffer, PFN_VERTEXARRAYVERTEXBUFFER, "glVertexArrayVertexBuffer");
    GETPROC(p_vaoformat, PFN_VERTEXARRAYATTRIBFORMAT, "glVertexArrayAttribFormat");
    GETPROC(p_vaobinding, PFN_VERTEXARRAYATTRIBBINDING, "glVertexArrayAttribBinding");
    GETPROC(p_enablevaoattr, PFN_ENABLEVERTEXARRAYATTRIB, "glEnableVertexArrayAttrib");
    GETPROC(p_bindvao, PFN_BINDVERTEXARRAY, "glBindVertexArray");
    GETPROC(p_drawarrays, PFN_DRAWARRAYS, "glDrawArrays");
    GETPROC(p_createtextures, PFN_CREATETEXTURES, "glCreateTextures");
    GETPROC(p_texstorage2d, PFN_TEXTURESTORAGE2D, "glTextureStorage2D");
    GETPROC(p_texsubimage2d, PFN_TEXTURESUBIMAGE2D, "glTextureSubImage2D");
    GETPROC(p_texparami, PFN_TEXTUREPARAMETERI, "glTextureParameteri");
    GETPROC(p_bindtexunit, PFN_BINDTEXTUREUNIT, "glBindTextureUnit");
    GETPROC(p_createfbos, PFN_CREATEFRAMEBUFFERS, "glCreateFramebuffers");
    GETPROC(p_fbotexture, PFN_NAMEDFRAMEBUFFERTEXTURE, "glNamedFramebufferTexture");
    GETPROC(p_checkfbostatus, PFN_CHECKNAMEDFRAMEBUFFERSTATUS, "glCheckNamedFramebufferStatus");
    GETPROC(p_bindfbo, PFN_BINDFRAMEBUFFER, "glBindFramebuffer");
    GETPROC(p_cleartex, PFN_CLEARTEXIMAGE, "glClearTexImage");
    GETPROC(p_getteximage, PFN_GETTEXTUREIMAGE, "glGetTextureImage");

    /* geometry: position vec2 + color vec3 */
    const GLfloat verts[] = {
        -1.0f, -1.0f, 1.0f, 0.0f, 0.0f,
         1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
         0.0f,  1.0f, 0.0f, 0.0f, 1.0f,
    };
    GLuint vbo = 0;
    p_createbuffers(1, &vbo);
    p_namedbufferdata(vbo, sizeof(verts), verts, GL_STATIC_DRAW);

    GLuint vao = 0;
    p_createvaos(1, &vao);
    p_vaobuffer(vao, 0, vbo, 0, 5 * sizeof(GLfloat));
    p_vaoformat(vao, 0, 2, GL_FLOAT, GL_FALSE, 0);
    p_vaobinding(vao, 0, 0);
    p_enablevaoattr(vao, 0);
    p_vaoformat(vao, 1, 3, GL_FLOAT, GL_FALSE, 2 * sizeof(GLfloat));
    p_vaobinding(vao, 1, 0);
    p_enablevaoattr(vao, 1);

    /* 2x2 white texture, bound to unit 2 by the shader's binding remap */
    GLuint tex = 0;
    p_createtextures(GL_TEXTURE_2D, 1, &tex);
    p_texstorage2d(tex, 1, GL_RGBA8, 2, 2);
    const unsigned char white[4 * 4] = {255, 255, 255, 255, 255, 255, 255, 255,
                                        255, 255, 255, 255, 255, 255, 255, 255};
    p_texsubimage2d(tex, 0, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, white);
    p_texparami(tex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_texparami(tex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_bindtexunit(2, tex);

    /* UBO bound to binding point 1 after shim remapped the block */
    const GLfloat tint[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    GLuint ubo = 0;
    p_createbuffers(1, &ubo);
    p_namedbufferdata(ubo, sizeof(tint), tint, GL_STATIC_DRAW);
    p_bindbufferbase(GL_UNIFORM_BUFFER, 1, ubo);

    /* offscreen color target + FBO */
    GLuint ctex = 0;
    p_createtextures(GL_TEXTURE_2D, 1, &ctex);
    p_texstorage2d(ctex, 1, GL_RGBA8, 64, 64);
    p_texparami(ctex, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_texparami(ctex, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    GLuint fbo = 0;
    p_createfbos(1, &fbo);
    p_fbotexture(fbo, GL_COLOR_ATTACHMENT0, ctex, 0);
    GLenum status = p_checkfbostatus(fbo, GL_FRAMEBUFFER);
    CHECK(status == GL_FRAMEBUFFER_COMPLETE, "DSA FBO is complete");

    GETPROC(p_viewport, PFN_VIEWPORT, "glViewport");
    GETPROC(p_clearcolor, PFN_CLEARCOLOR, "glClearColor");
    GETPROC(p_clear, PFN_CLEAR, "glClear");
    GETPROC(p_finish, PFN_FINISH, "glFinish");
    GETPROC(p_readpixels, PFN_READPIXELS, "glReadPixels");

    p_bindfbo(GL_FRAMEBUFFER, fbo);
    p_viewport(0, 0, 64, 64);
    p_clearcolor(0.0f, 0.0f, 0.0f, 1.0f);
    p_clear(GL_COLOR_BUFFER_BIT);
    p_useprogram(prog);
    p_bindvao(vao);
    p_drawarrays(GL_TRIANGLES, 0, 3);
    p_finish();

    unsigned char px[4] = {0, 0, 0, 0};
    p_readpixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    printf("center pixel: %d %d %d %d (glError=0x%x)\n", px[0], px[1], px[2], px[3],
           p_geterror());
    CHECK(px[0] > 10 && px[1] > 10 && px[2] > 10, "triangle rendered into DSA FBO");

    /* corner pixel must stay cleared */
    unsigned char corner[4] = {9, 9, 9, 9};
    p_readpixels(62, 62, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, corner);
    printf("corner pixel: %d %d %d %d\n", corner[0], corner[1], corner[2], corner[3]);
    CHECK(corner[0] < 10 && corner[1] < 10 && corner[2] < 10, "background stays cleared");

    /* glClearTexImage + glGetTextureImage */
    GLuint tex2 = 0;
    p_createtextures(GL_TEXTURE_2D, 1, &tex2);
    p_texstorage2d(tex2, 1, GL_RGBA8, 4, 4);
    const GLfloat red[4] = {1.0f, 0.0f, 0.0f, 1.0f};
    p_cleartex(tex2, 0, GL_RGBA, GL_FLOAT, red);
    GLfloat out[4 * 4 * 4];
    memset(out, 0, sizeof(out));
    p_getteximage(tex2, 0, GL_RGBA, GL_FLOAT, (GLsizei)sizeof(out), out);
    printf("cleared texel: %.2f %.2f %.2f %.2f\n", out[0], out[1], out[2], out[3]);
    CHECK(out[0] > 0.9f && out[1] < 0.1f && out[2] < 0.1f && out[3] > 0.9f,
          "glClearTexImage + glGetTextureImage round-trip");

    /* ---- DSA texture target tracking: 3D and 2D array ---------------- */
    GETPROC(p_texstorage3d, PFN_TEXTURESTORAGE3D, "glTextureStorage3D");
    GETPROC(p_texsubimage3d, PFN_TEXTURESUBIMAGE3D, "glTextureSubImage3D");
    GETPROC(p_gettexlevelparam, PFN_GETTEXLEVELPARAMIV, "glGetTextureLevelParameteriv");
    GETPROC(p_activetex, PFN_ACTIVETEXTURE, "glActiveTexture");

    GLuint tex3d = 0;
    p_createtextures(GL_TEXTURE_3D, 1, &tex3d);
    p_texstorage3d(tex3d, 1, GL_RGBA8, 4, 4, 2);
    GLint depth = 0;
    p_gettexlevelparam(tex3d, 0, GL_TEXTURE_DEPTH, &depth);
    CHECK(depth == 2, "DSA 3D texture reports depth 2");

    GLfloat layers[4 * 4 * 2 * 4];
    for (size_t i = 0; i < 4 * 4 * 2; i++) {
        int layer = (int)(i / 16);
        layers[i * 4 + 0] = layer ? 0.0f : 1.0f;
        layers[i * 4 + 1] = 0.0f;
        layers[i * 4 + 2] = layer ? 1.0f : 0.0f;
        layers[i * 4 + 3] = 1.0f;
    }
    p_texsubimage3d(tex3d, 0, 0, 0, 0, 4, 4, 2, GL_RGBA, GL_FLOAT, layers);
    GLfloat back[4 * 4 * 2 * 4];
    memset(back, 0, sizeof(back));
    p_getteximage(tex3d, 0, GL_RGBA, GL_FLOAT, sizeof(back), back);
    printf("3D layer0: %.2f %.2f %.2f %.2f  layer1: %.2f %.2f %.2f %.2f\n",
           back[0], back[1], back[2], back[3], back[64], back[65], back[66], back[67]);
    CHECK(back[0] > 0.9f && back[1] < 0.1f && back[2] < 0.1f && back[3] > 0.9f &&
              back[64] < 0.1f && back[65] < 0.1f && back[66] > 0.9f && back[67] > 0.9f,
          "DSA 3D texture subimage/get round-trip keeps both layers");

    p_texparami(tex3d, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    CHECK(p_geterror() == GL_NO_ERROR, "glTextureParameteri on 3D texture raises no error");

    p_bindtexunit(3, tex3d);
    p_activetex(GL_TEXTURE3);
    GLint bound3d = 0, bound2d = 0;
    p_getintegerv(GL_TEXTURE_BINDING_3D, &bound3d);
    p_getintegerv(GL_TEXTURE_BINDING_2D, &bound2d);
    p_activetex(GL_TEXTURE0);
    CHECK((GLuint)bound3d == tex3d && bound2d == 0,
          "glBindTextureUnit binds a 3D texture on GL_TEXTURE_3D");

    const GLfloat green[4] = {0.0f, 1.0f, 0.0f, 1.0f};
    p_cleartex(tex3d, 0, GL_RGBA, GL_FLOAT, green);
    memset(back, 0, sizeof(back));
    p_getteximage(tex3d, 0, GL_RGBA, GL_FLOAT, sizeof(back), back);
    int green_ok = 1;
    for (size_t i = 0; i < 4 * 4 * 2; i++) {
        if (back[i * 4 + 0] > 0.01f || back[i * 4 + 1] < 0.99f || back[i * 4 + 2] > 0.01f ||
            back[i * 4 + 3] < 0.99f)
            green_ok = 0;
    }
    CHECK(green_ok, "glClearTexImage clears all layers of a DSA 3D texture");

    GLuint texarr = 0;
    p_createtextures(GL_TEXTURE_2D_ARRAY, 1, &texarr);
    p_texstorage3d(texarr, 1, GL_RGBA8, 2, 2, 3);
    GLfloat arrdata[2 * 2 * 3 * 4];
    memset(arrdata, 0, sizeof(arrdata));
    for (size_t i = 0; i < 2 * 2 * 3; i++)
        arrdata[i * 4 + 3] = 1.0f;
    arrdata[(2 * 2 * 2) * 4 + 0] = 1.0f; /* layer 2, first texel red */
    p_texsubimage3d(texarr, 0, 0, 0, 0, 2, 2, 3, GL_RGBA, GL_FLOAT, arrdata);
    GLfloat arrback[2 * 2 * 3 * 4];
    memset(arrback, 0, sizeof(arrback));
    p_getteximage(texarr, 0, GL_RGBA, GL_FLOAT, sizeof(arrback), arrback);
    CHECK(arrback[(2 * 2 * 2) * 4 + 0] > 0.9f && arrback[3] > 0.9f && arrback[1] < 0.1f,
          "DSA 2D array texture subimage/get round-trip");

    /* ---- GL 4.x emulation: subimage, copy, multi-bind, buffer API ---- */
    {
        GETPROC(p_getsubimage, PFN_GETTEXTURESUBIMAGE, "glGetTextureSubImage");
        GETPROC(p_copyimg, PFN_COPYIMAGESUBDATA, "glCopyImageSubData");
        GLfloat sub[2 * 2 * 4];
        memset(sub, 0, sizeof(sub));
        p_getsubimage(tex2, 0, 1, 1, 0, 2, 2, 1, GL_RGBA, GL_FLOAT, (GLsizei)sizeof(sub), sub);
        CHECK(sub[0] > 0.9f && sub[1] < 0.1f && sub[2] < 0.1f && sub[3] > 0.9f,
              "glGetTextureSubImage returns the requested 2D crop");

        GLuint dsttex = 0;
        p_createtextures(GL_TEXTURE_2D, 1, &dsttex);
        p_texstorage2d(dsttex, 1, GL_RGBA8, 4, 4);
        p_copyimg(tex2, GL_TEXTURE_2D, 0, 0, 0, 0, dsttex, GL_TEXTURE_2D, 0, 0, 0, 0, 4, 4, 1);
        GLfloat copied[4 * 4 * 4];
        memset(copied, 0, sizeof(copied));
        p_getteximage(dsttex, 0, GL_RGBA, GL_FLOAT, (GLsizei)sizeof(copied), copied);
        CHECK(copied[0] > 0.9f && copied[1] < 0.1f && copied[2] < 0.1f && copied[3] > 0.9f,
              "glCopyImageSubData copies 2D RGBA8 content");
        p_cleartex(dsttex, 0, GL_RGBA, GL_FLOAT, green);
        p_copyimg(tex3d, GL_TEXTURE_3D, 0, 0, 0, 0, dsttex, GL_TEXTURE_2D, 0, 0, 0, 0, 2, 2, 1);
        memset(copied, 0, sizeof(copied));
        p_getteximage(dsttex, 0, GL_RGBA, GL_FLOAT, (GLsizei)sizeof(copied), copied);
        CHECK(copied[1] > 0.9f && copied[0] < 0.1f,
              "glCopyImageSubData copies from 3D texture layer to 2D target");

        GETPROC(p_cleartexsub, PFN_CLEARTEXSUBIMAGE, "glClearTexSubImage");
        const GLfloat blue[4] = {0.0f, 0.0f, 1.0f, 1.0f};
        p_cleartexsub(dsttex, 0, 1, 1, 0, 2, 2, 1, GL_RGBA, GL_FLOAT, blue);
        memset(copied, 0, sizeof(copied));
        p_getteximage(dsttex, 0, GL_RGBA, GL_FLOAT, (GLsizei)sizeof(copied), copied);
        /* (0,0) stays green, (1,1) becomes blue, (3,3) stays green */
        CHECK(copied[1] > 0.9f && copied[0] < 0.1f &&
                  copied[(1 * 4 + 1) * 4 + 2] > 0.9f && copied[(1 * 4 + 1) * 4 + 1] < 0.1f &&
                  copied[(3 * 4 + 3) * 4 + 1] > 0.9f && copied[(3 * 4 + 3) * 4 + 2] < 0.1f,
              "glClearTexSubImage clears only the requested sub-rectangle");

        GETPROC(p_texview_native, PFN_TEXTUREVIEW, "glTextureView");
        GETPROC(p_gentex, PFN_GENTEXTURES, "glGenTextures");
        GLuint viewtex = 0;
        /* Mesa requires a targetless glGenTextures name for the view object;
           glCreateTextures(GL_TEXTURE_2D) already carries a target and is rejected. */
        p_gentex(1, &viewtex);
        p_texview_native(viewtex, GL_TEXTURE_2D, tex2, GL_RGBA8, 0, 1, 0, 1);
        GLfloat viewpx[4 * 4 * 4];
        memset(viewpx, 0, sizeof(viewpx));
        p_getteximage(viewtex, 0, GL_RGBA, GL_FLOAT, (GLsizei)sizeof(viewpx), viewpx);
        CHECK(viewpx[0] > 0.9f && viewpx[1] < 0.1f && viewpx[2] < 0.1f && viewpx[3] > 0.9f,
              "glTextureView exposes the original texture storage");
        GETPROC(p_deletetex, PFN_DELETETEXTURES, "glDeleteTextures");
        p_deletetex(1, &viewtex);

        /* keep GL error state clean before the next section */
        while (p_geterror() != GL_NO_ERROR) {
        }

        GETPROC(p_bindtextures, PFN_BINDTEXTURES, "glBindTextures");
        GLuint pair[2] = {tex2, dsttex};
        p_bindtextures(4, 2, pair);
        GLint b4 = 0, b5 = 0;
        p_activetex(GL_TEXTURE4);
        p_getintegerv(GL_TEXTURE_BINDING_2D, &b4);
        p_activetex(GL_TEXTURE5);
        p_getintegerv(GL_TEXTURE_BINDING_2D, &b5);
        p_activetex(GL_TEXTURE0);
        CHECK((GLuint)b4 == tex2 && (GLuint)b5 == dsttex,
              "glBindTextures binds consecutive texture units");

        GETPROC(p_namedstorage, PFN_NAMEDBUFFERSTORAGE, "glNamedBufferStorage");
        GETPROC(p_getnamedparam, PFN_GETNAMEDBUFFERPARAMIV, "glGetNamedBufferParameteriv");
        GETPROC(p_maprange, PFN_MAPNAMEDBUFFERRANGE, "glMapNamedBufferRange");
        GETPROC(p_unmapnamed, PFN_UNMAPNAMEDBUFFER, "glUnmapNamedBuffer");
        GETPROC(p_flushnamed, PFN_FLUSHNAMEDBUFFERRANGE, "glFlushMappedNamedBufferRange");
        GLuint sbuf = 0;
        p_createbuffers(1, &sbuf);
        float initial[8];
        for (int i = 0; i < 8; i++)
            initial[i] = (float)i;
        p_namedstorage(sbuf, sizeof(initial), initial,
                       GL_DYNAMIC_STORAGE_BIT | GL_MAP_READ_BIT | GL_MAP_WRITE_BIT |
                           GL_MAP_PERSISTENT_BIT);
        GLint imm = 0, flags = 0;
        p_getnamedparam(sbuf, GL_BUFFER_IMMUTABLE_STORAGE, &imm);
        p_getnamedparam(sbuf, GL_BUFFER_STORAGE_FLAGS, &flags);
        CHECK(imm == 1 && (flags & GL_MAP_PERSISTENT_BIT), "buffer storage flags are queryable");
        float *mapped = (float *)p_maprange(sbuf, 0, sizeof(initial), GL_MAP_WRITE_BIT |
                                                                       GL_MAP_READ_BIT |
                                                                       GL_MAP_PERSISTENT_BIT |
                                                                       GL_MAP_FLUSH_EXPLICIT_BIT);
        CHECK(mapped != NULL && mapped[3] == 3.0f, "glMapNamedBufferRange exposes buffer data");
        GLint moff = -1, mlen = -1;
        p_getnamedparam(sbuf, GL_BUFFER_MAP_OFFSET, &moff);
        p_getnamedparam(sbuf, GL_BUFFER_MAP_LENGTH, &mlen);
        CHECK(moff == 0 && mlen == (GLint)sizeof(initial),
              "mapped range offset/length are reported");
        if (mapped) {
            mapped[3] = 42.0f;
            p_flushnamed(sbuf, 0, sizeof(initial));
            p_unmapnamed(sbuf);
        }
        float after[8] = {0};
        GETPROC(p_getbufsubdat, PFN_GETBUFFERSUBDATA, "glGetBufferSubData");
        GETPROC(p_bindbuf, PFN_BINDBUFFER, "glBindBuffer");
        p_bindbuf(GL_ARRAY_BUFFER, sbuf);
        p_getbufsubdat(GL_ARRAY_BUFFER, 0, sizeof(after), after);
        CHECK(after[3] == 42.0f, "mapped write becomes visible after unmap");

        GETPROC(p_clearbufdata, PFN_CLEARBUFFERDATA, "glClearBufferData");
        GETPROC(p_clearbufsub, PFN_CLEARBUFFERSUBDATA, "glClearBufferSubData");
        const unsigned char fill[4] = {1, 2, 3, 4};
        p_clearbufdata(GL_ARRAY_BUFFER, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, fill);
        unsigned char cleared[sizeof(initial)];
        memset(cleared, 0, sizeof(cleared));
        p_getbufsubdat(GL_ARRAY_BUFFER, 0, sizeof(cleared), cleared);
        CHECK(cleared[0] == 1 && cleared[3] == 4 && cleared[7] == 4,
              "glClearBufferData fills the buffer with the repeated pattern");
        p_clearbufsub(GL_ARRAY_BUFFER, GL_RGBA8, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        memset(cleared, 0xff, sizeof(cleared));
        p_getbufsubdat(GL_ARRAY_BUFFER, 0, sizeof(cleared), cleared);
        CHECK(cleared[0] == 1 && cleared[4] == 0 && cleared[8] == 1,
              "glClearBufferSubData clears a byte range");

        GETPROC(p_bindbufbase, PFN_BINDBUFFERSBASE, "glBindBuffersBase");
        GETPROC(p_bindbufrange, PFN_BINDBUFFERSRANGE, "glBindBuffersRange");
        GETPROC(p_getintegeriv, PFN_GETINTEGERIV, "glGetIntegeri_v");
        GLuint bpair[2] = {sbuf, vbo};
        p_bindbufbase(GL_UNIFORM_BUFFER, 6, 2, bpair);
        GLint bb6 = 0, bb7 = 0;
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 6, &bb6);
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 7, &bb7);
        CHECK((GLuint)bb6 == sbuf && (GLuint)bb7 == vbo,
              "glBindBuffersBase binds consecutive indexed targets");
        GLintptr offs[2] = {0, 0};
        GLsizeiptr sizes[2] = {16, 16};
        GLuint rpair[2] = {sbuf, ubo};
        p_bindbufrange(GL_UNIFORM_BUFFER, 4, 2, rpair, offs, sizes);
        GLint rb4 = 0, rb5 = 0;
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 4, &rb4);
        p_getintegeriv(GL_UNIFORM_BUFFER_BINDING, 5, &rb5);
        CHECK((GLuint)rb4 == sbuf && (GLuint)rb5 == ubo,
              "glBindBuffersRange binds consecutive indexed ranges");
        while (p_geterror() != GL_NO_ERROR) {
        }
    }

    /* ---- unsupported compute/image/SSBO entry points are rejected ---- */
    GETPROC(p_dispatch, PFN_DISPATCHCOMPUTE, "glDispatchCompute");
    GETPROC(p_barrier, PFN_MEMORYBARRIER, "glMemoryBarrier");
    GETPROC(p_bindimage, PFN_BINDIMAGETEXTURE, "glBindImageTexture");
    GETPROC(p_ssbo_bind, PFN_SHADERSTORAGEBLOCKBINDING, "glShaderStorageBlockBinding");
    GETPROC(p_texview, PFN_TEXTUREPARAMETERI, "glTextureView");
    GETPROC(p_texbarrier, PFN_FINISH, "glTextureBarrier");
    while (p_geterror() != GL_NO_ERROR) {
    }
    p_dispatch(1, 1, 1);
    p_barrier(GL_ALL_BARRIER_BITS);
    p_bindimage(0, tex2, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    p_ssbo_bind(prog, 0, 0);
    p_texbarrier();
    CHECK(p_geterror() == GL_NO_ERROR,
          "compute/image/SSBO entry points stay inert stubs; glTextureBarrier succeeds");
    (void)p_texview;

    p_bindfbo(GL_FRAMEBUFFER, 0);
    p_deletprogram(prog);
    p_deleteshader(vs);
    p_deleteshader(fs);
    glXMakeContextCurrent(dpy, None, None, NULL);
    glXDestroyContext(dpy, ctx);

    /* ---- a 3.3 context request is left untouched --------------------- */
    int ctx33_attribs[] = {
        GLX_CONTEXT_MAJOR_VERSION_ARB, 3,
        GLX_CONTEXT_MINOR_VERSION_ARB, 3,
        GLX_CONTEXT_PROFILE_MASK_ARB,  GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
        None,
    };
    GLXContext ctx33 = create_ctx(dpy, cfg, NULL, True, ctx33_attribs);
    CHECK(ctx33 != NULL, "3.3 core context created");
    if (ctx33) {
        glXMakeContextCurrent(dpy, pbuf, pbuf, ctx33);
        const char *ver33 = (const char *)p_getstring(GL_VERSION);
        printf("GL_VERSION (3.3 request): %s\n", ver33 ? ver33 : "(null)");
        CHECK(ver33 && strstr(ver33, "3.3") && !strstr(ver33, "NekoRender"),
              "3.3 context request is not spoofed as 4.5");
        glXMakeContextCurrent(dpy, None, None, NULL);
        glXDestroyContext(dpy, ctx33);
    }

    glXDestroyPbuffer(dpy, pbuf);
    XCloseDisplay(dpy);

    if (g_fail) {
        fprintf(stderr, "%d check(s) failed\n", g_fail);
        return 1;
    }
    printf("ALL CHECKS PASSED\n");
    return 0;
}
