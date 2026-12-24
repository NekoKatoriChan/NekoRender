/*
 * NekoRender DSA / GL 4.2-4.5 emulation on top of OpenGL 3.3 Core.
 *
 * Every function saves and restores the classic binding state it touches.
 * Texture DSA entry points track each texture's target (2D/3D/cube/array/...)
 * so the classic calls underneath use the matching target.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>

#include "shim_internal.h"

typedef void (*NK_GETINTEGERVPROC)(GLenum, GLint *);

/* GL 1.x function pointer typedefs not emitted by Mesa's glext.h. */
typedef void (APIENTRYP NK_PFN_BINDTEXTURE)(GLenum, GLuint);
typedef void (APIENTRYP NK_PFN_DRAWBUFFER)(GLenum);
typedef void (APIENTRYP NK_PFN_GENTEXTURES)(GLsizei, GLuint *);
typedef void (APIENTRYP NK_PFN_GETTEXIMAGE)(GLenum, GLint, GLenum, GLenum, void *);
typedef void (APIENTRYP NK_PFN_GETTEXLEVELPARAMETERIV)(GLenum, GLint, GLenum, GLint *);
typedef void (APIENTRYP NK_PFN_GETTEXPARAMETERIV)(GLenum, GLenum, GLint *);
typedef void (APIENTRYP NK_PFN_READBUFFER)(GLenum);
typedef void (APIENTRYP NK_PFN_TEXIMAGE2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void (APIENTRYP NK_PFN_TEXPARAMETERF)(GLenum, GLenum, GLfloat);
typedef void (APIENTRYP NK_PFN_TEXPARAMETERFV)(GLenum, GLenum, const GLfloat *);
typedef void (APIENTRYP NK_PFN_TEXPARAMETERI)(GLenum, GLenum, GLint);
typedef void (APIENTRYP NK_PFN_TEXPARAMETERIV)(GLenum, GLenum, const GLint *);
typedef void (APIENTRYP NK_PFN_TEXSUBIMAGE2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);

#define PFNGLBINDTEXTUREPROC NK_PFN_BINDTEXTURE
#define PFNGLDRAWBUFFERPROC NK_PFN_DRAWBUFFER
#define PFNGLGENTEXTURESPROC NK_PFN_GENTEXTURES
#define PFNGLGETTEXIMAGEPROC NK_PFN_GETTEXIMAGE
#define PFNGLGETTEXLEVELPARAMETERIVPROC NK_PFN_GETTEXLEVELPARAMETERIV
#define PFNGLGETTEXPARAMETERIVPROC NK_PFN_GETTEXPARAMETERIV
#define PFNGLREADBUFFERPROC NK_PFN_READBUFFER
#define PFNGLTEXIMAGE2DPROC NK_PFN_TEXIMAGE2D
#define PFNGLTEXPARAMETERFPROC NK_PFN_TEXPARAMETERF
#define PFNGLTEXPARAMETERFVPROC NK_PFN_TEXPARAMETERFV
#define PFNGLTEXPARAMETERIPROC NK_PFN_TEXPARAMETERI
#define PFNGLTEXPARAMETERIVPROC NK_PFN_TEXPARAMETERIV
#define PFNGLTEXSUBIMAGE2DPROC NK_PFN_TEXSUBIMAGE2D

/* Extra classic / storage entry points resolved lazily. */
typedef void (APIENTRYP NK_PFN_TEXSTORAGE1D)(GLenum, GLsizei, GLenum, GLsizei);
typedef void (APIENTRYP NK_PFN_TEXSTORAGE2D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
typedef void (APIENTRYP NK_PFN_TEXSTORAGE3D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLsizei);
typedef void (APIENTRYP NK_PFN_TEXSTORAGE2DMS)(GLenum, GLsizei, GLenum, GLsizei, GLsizei, GLboolean);
typedef void (APIENTRYP NK_PFN_TEXIMAGE1D)(GLenum, GLint, GLint, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void (APIENTRYP NK_PFN_TEXIMAGE3D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
typedef void (APIENTRYP NK_PFN_TEXSUBIMAGE1D)(GLenum, GLint, GLint, GLsizei, GLenum, GLenum, const void *);
typedef void (APIENTRYP NK_PFN_TEXSUBIMAGE3D)(GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void *);

static int format_type_size(GLenum format, GLenum type, size_t *bpp);

/* ------------------------------------------------------------------ */
/* lazy real-function getters                                         */
/* ------------------------------------------------------------------ */

static NK_GETINTEGERVPROC p_geti(void) {
    static NK_GETINTEGERVPROC p;
    if (!p)
        p = (NK_GETINTEGERVPROC)nk_real_proc("glGetIntegerv");
    return p;
}
static PFNGLBINDBUFFERPROC p_bindbuf(void) {
    static PFNGLBINDBUFFERPROC p;
    if (!p)
        p = (PFNGLBINDBUFFERPROC)nk_real_proc("glBindBuffer");
    return p;
}
static PFNGLGENBUFFERSPROC p_genbuf(void) {
    static PFNGLGENBUFFERSPROC p;
    if (!p)
        p = (PFNGLGENBUFFERSPROC)nk_real_proc("glGenBuffers");
    return p;
}
static PFNGLBUFFERDATAPROC p_bufdata(void) {
    static PFNGLBUFFERDATAPROC p;
    if (!p)
        p = (PFNGLBUFFERDATAPROC)nk_real_proc("glBufferData");
    return p;
}
static PFNGLBUFFERSUBDATAPROC p_bufsub(void) {
    static PFNGLBUFFERSUBDATAPROC p;
    if (!p)
        p = (PFNGLBUFFERSUBDATAPROC)nk_real_proc("glBufferSubData");
    return p;
}
static PFNGLGETBUFFERSUBDATAPROC p_getbufsub(void) {
    static PFNGLGETBUFFERSUBDATAPROC p;
    if (!p)
        p = (PFNGLGETBUFFERSUBDATAPROC)nk_real_proc("glGetBufferSubData");
    return p;
}
static PFNGLGETBUFFERPARAMETERIVPROC p_getbufparam(void) {
    static PFNGLGETBUFFERPARAMETERIVPROC p;
    if (!p)
        p = (PFNGLGETBUFFERPARAMETERIVPROC)nk_real_proc("glGetBufferParameteriv");
    return p;
}
static PFNGLMAPBUFFERPROC p_mapbuf(void) {
    static PFNGLMAPBUFFERPROC p;
    if (!p)
        p = (PFNGLMAPBUFFERPROC)nk_real_proc("glMapBuffer");
    return p;
}
static PFNGLMAPBUFFERRANGEPROC p_mapbufrange(void) {
    static PFNGLMAPBUFFERRANGEPROC p;
    if (!p)
        p = (PFNGLMAPBUFFERRANGEPROC)nk_real_proc("glMapBufferRange");
    return p;
}
static PFNGLUNMAPBUFFERPROC p_unmapbuf(void) {
    static PFNGLUNMAPBUFFERPROC p;
    if (!p)
        p = (PFNGLUNMAPBUFFERPROC)nk_real_proc("glUnmapBuffer");
    return p;
}
static PFNGLCOPYBUFFERSUBDATAPROC p_copybufsub(void) {
    static PFNGLCOPYBUFFERSUBDATAPROC p;
    if (!p)
        p = (PFNGLCOPYBUFFERSUBDATAPROC)nk_real_proc("glCopyBufferSubData");
    return p;
}

static PFNGLGENTEXTURESPROC p_gentex(void) {
    static PFNGLGENTEXTURESPROC p;
    if (!p)
        p = (PFNGLGENTEXTURESPROC)nk_real_proc("glGenTextures");
    return p;
}
static PFNGLBINDTEXTUREPROC p_bindtex(void) {
    static PFNGLBINDTEXTUREPROC p;
    if (!p)
        p = (PFNGLBINDTEXTUREPROC)nk_real_proc("glBindTexture");
    return p;
}
static PFNGLTEXIMAGE2DPROC p_teximage2d(void) {
    static PFNGLTEXIMAGE2DPROC p;
    if (!p)
        p = (PFNGLTEXIMAGE2DPROC)nk_real_proc("glTexImage2D");
    return p;
}
static PFNGLTEXIMAGE2DMULTISAMPLEPROC p_teximage2dms(void) {
    static PFNGLTEXIMAGE2DMULTISAMPLEPROC p;
    if (!p)
        p = (PFNGLTEXIMAGE2DMULTISAMPLEPROC)nk_real_proc("glTexImage2DMultisample");
    return p;
}
static PFNGLTEXSUBIMAGE2DPROC p_texsubimage2d(void) {
    static PFNGLTEXSUBIMAGE2DPROC p;
    if (!p)
        p = (PFNGLTEXSUBIMAGE2DPROC)nk_real_proc("glTexSubImage2D");
    return p;
}
static PFNGLTEXPARAMETERIPROC p_texparami(void) {
    static PFNGLTEXPARAMETERIPROC p;
    if (!p)
        p = (PFNGLTEXPARAMETERIPROC)nk_real_proc("glTexParameteri");
    return p;
}
static PFNGLTEXPARAMETERFPROC p_texparamf(void) {
    static PFNGLTEXPARAMETERFPROC p;
    if (!p)
        p = (PFNGLTEXPARAMETERFPROC)nk_real_proc("glTexParameterf");
    return p;
}
static PFNGLTEXPARAMETERIVPROC p_texparamiv(void) {
    static PFNGLTEXPARAMETERIVPROC p;
    if (!p)
        p = (PFNGLTEXPARAMETERIVPROC)nk_real_proc("glTexParameteriv");
    return p;
}
static PFNGLTEXPARAMETERFVPROC p_texparamfv(void) {
    static PFNGLTEXPARAMETERFVPROC p;
    if (!p)
        p = (PFNGLTEXPARAMETERFVPROC)nk_real_proc("glTexParameterfv");
    return p;
}
static PFNGLGETTEXLEVELPARAMETERIVPROC p_gettexlevelparam(void) {
    static PFNGLGETTEXLEVELPARAMETERIVPROC p;
    if (!p)
        p = (PFNGLGETTEXLEVELPARAMETERIVPROC)nk_real_proc("glGetTexLevelParameteriv");
    return p;
}
static PFNGLGETTEXPARAMETERIVPROC p_gettexparam(void) {
    static PFNGLGETTEXPARAMETERIVPROC p;
    if (!p)
        p = (PFNGLGETTEXPARAMETERIVPROC)nk_real_proc("glGetTexParameteriv");
    return p;
}
static PFNGLGENERATEMIPMAPPROC p_genmipmap(void) {
    static PFNGLGENERATEMIPMAPPROC p;
    if (!p)
        p = (PFNGLGENERATEMIPMAPPROC)nk_real_proc("glGenerateMipmap");
    return p;
}
static PFNGLGETTEXIMAGEPROC p_getteximage(void) {
    static PFNGLGETTEXIMAGEPROC p;
    if (!p)
        p = (PFNGLGETTEXIMAGEPROC)nk_real_proc("glGetTexImage");
    return p;
}
static PFNGLACTIVETEXTUREPROC p_activetex(void) {
    static PFNGLACTIVETEXTUREPROC p;
    if (!p)
        p = (PFNGLACTIVETEXTUREPROC)nk_real_proc("glActiveTexture");
    return p;
}

/* ------------------------------------------------------------------ */
/* native-first getters: call the driver's real GL 4.5 entry points   */
/* when present, fall back to the classic 3.3 lowering only if null.  */
/* ------------------------------------------------------------------ */

#define NK_NATIVE_GETTER(fn, type)                \
    static type nk_native_##fn(void) {            \
        static type p;                            \
        if (!p)                                   \
            p = (type)nk_real_proc(#fn);          \
        return p;                                 \
    }

NK_NATIVE_GETTER(glCreateBuffers, PFNGLCREATEBUFFERSPROC)
NK_NATIVE_GETTER(glNamedBufferData, PFNGLNAMEDBUFFERDATAPROC)
NK_NATIVE_GETTER(glNamedBufferStorage, PFNGLNAMEDBUFFERSTORAGEPROC)
NK_NATIVE_GETTER(glNamedBufferSubData, PFNGLNAMEDBUFFERSUBDATAPROC)
NK_NATIVE_GETTER(glGetNamedBufferSubData, PFNGLGETNAMEDBUFFERSUBDATAPROC)
NK_NATIVE_GETTER(glGetNamedBufferParameteriv, PFNGLGETNAMEDBUFFERPARAMETERIVPROC)
NK_NATIVE_GETTER(glGetNamedBufferParameteri64v, PFNGLGETNAMEDBUFFERPARAMETERI64VPROC)
NK_NATIVE_GETTER(glMapNamedBuffer, PFNGLMAPNAMEDBUFFERPROC)
NK_NATIVE_GETTER(glMapNamedBufferRange, PFNGLMAPNAMEDBUFFERRANGEPROC)
NK_NATIVE_GETTER(glUnmapNamedBuffer, PFNGLUNMAPNAMEDBUFFERPROC)
NK_NATIVE_GETTER(glFlushMappedNamedBufferRange, PFNGLFLUSHMAPPEDNAMEDBUFFERRANGEPROC)
NK_NATIVE_GETTER(glCopyNamedBufferSubData, PFNGLCOPYNAMEDBUFFERSUBDATAPROC)
NK_NATIVE_GETTER(glBufferStorage, PFNGLBUFFERSTORAGEPROC)
NK_NATIVE_GETTER(glBindBuffersBase, PFNGLBINDBUFFERSBASEPROC)
NK_NATIVE_GETTER(glBindBuffersRange, PFNGLBINDBUFFERSRANGEPROC)
NK_NATIVE_GETTER(glClearBufferData, PFNGLCLEARBUFFERDATAPROC)
NK_NATIVE_GETTER(glClearBufferSubData, PFNGLCLEARBUFFERSUBDATAPROC)

NK_NATIVE_GETTER(glCreateTextures, PFNGLCREATETEXTURESPROC)
NK_NATIVE_GETTER(glTextureStorage1D, PFNGLTEXTURESTORAGE1DPROC)
NK_NATIVE_GETTER(glTextureStorage2D, PFNGLTEXTURESTORAGE2DPROC)
NK_NATIVE_GETTER(glTextureStorage2DMultisample, PFNGLTEXTURESTORAGE2DMULTISAMPLEPROC)
NK_NATIVE_GETTER(glTextureStorage3D, PFNGLTEXTURESTORAGE3DPROC)
NK_NATIVE_GETTER(glTextureSubImage1D, PFNGLTEXTURESUBIMAGE1DPROC)
NK_NATIVE_GETTER(glTextureSubImage2D, PFNGLTEXTURESUBIMAGE2DPROC)
NK_NATIVE_GETTER(glTextureSubImage3D, PFNGLTEXTURESUBIMAGE3DPROC)
NK_NATIVE_GETTER(glTextureParameteri, PFNGLTEXTUREPARAMETERIPROC)
NK_NATIVE_GETTER(glTextureParameterf, PFNGLTEXTUREPARAMETERFPROC)
NK_NATIVE_GETTER(glTextureParameteriv, PFNGLTEXTUREPARAMETERIVPROC)
NK_NATIVE_GETTER(glTextureParameterfv, PFNGLTEXTUREPARAMETERFVPROC)
NK_NATIVE_GETTER(glTextureParameterIiv, PFNGLTEXTUREPARAMETERIIVPROC)
NK_NATIVE_GETTER(glTextureParameterIuiv, PFNGLTEXTUREPARAMETERIUIVPROC)
NK_NATIVE_GETTER(glGetTextureLevelParameteriv, PFNGLGETTEXTURELEVELPARAMETERIVPROC)
NK_NATIVE_GETTER(glGetTextureParameteriv, PFNGLGETTEXTUREPARAMETERIVPROC)
NK_NATIVE_GETTER(glGenerateTextureMipmap, PFNGLGENERATETEXTUREMIPMAPPROC)
NK_NATIVE_GETTER(glGetTextureImage, PFNGLGETTEXTUREIMAGEPROC)
NK_NATIVE_GETTER(glGetTextureSubImage, PFNGLGETTEXTURESUBIMAGEPROC)
NK_NATIVE_GETTER(glCopyImageSubData, PFNGLCOPYIMAGESUBDATAPROC)
NK_NATIVE_GETTER(glBindTextureUnit, PFNGLBINDTEXTUREUNITPROC)
NK_NATIVE_GETTER(glBindTextures, PFNGLBINDTEXTURESPROC)
NK_NATIVE_GETTER(glClearTexImage, PFNGLCLEARTEXIMAGEPROC)
NK_NATIVE_GETTER(glClearTexSubImage, PFNGLCLEARTEXSUBIMAGEPROC)

NK_NATIVE_GETTER(glCreateVertexArrays, PFNGLCREATEVERTEXARRAYSPROC)
NK_NATIVE_GETTER(glDeleteVertexArrays, PFNGLDELETEVERTEXARRAYSPROC)
NK_NATIVE_GETTER(glVertexArrayAttribFormat, PFNGLVERTEXARRAYATTRIBFORMATPROC)
NK_NATIVE_GETTER(glVertexArrayAttribIFormat, PFNGLVERTEXARRAYATTRIBIFORMATPROC)
NK_NATIVE_GETTER(glVertexArrayAttribLFormat, PFNGLVERTEXARRAYATTRIBLFORMATPROC)
NK_NATIVE_GETTER(glVertexArrayAttribBinding, PFNGLVERTEXARRAYATTRIBBINDINGPROC)
NK_NATIVE_GETTER(glVertexArrayBindingDivisor, PFNGLVERTEXARRAYBINDINGDIVISORPROC)
NK_NATIVE_GETTER(glVertexArrayVertexBuffer, PFNGLVERTEXARRAYVERTEXBUFFERPROC)
NK_NATIVE_GETTER(glVertexArrayVertexBuffers, PFNGLVERTEXARRAYVERTEXBUFFERSPROC)
NK_NATIVE_GETTER(glVertexArrayElementBuffer, PFNGLVERTEXARRAYELEMENTBUFFERPROC)
NK_NATIVE_GETTER(glEnableVertexArrayAttrib, PFNGLENABLEVERTEXARRAYATTRIBPROC)
NK_NATIVE_GETTER(glDisableVertexArrayAttrib, PFNGLDISABLEVERTEXARRAYATTRIBPROC)

NK_NATIVE_GETTER(glCreateFramebuffers, PFNGLCREATEFRAMEBUFFERSPROC)
NK_NATIVE_GETTER(glNamedFramebufferTexture, PFNGLNAMEDFRAMEBUFFERTEXTUREPROC)
NK_NATIVE_GETTER(glNamedFramebufferTextureLayer, PFNGLNAMEDFRAMEBUFFERTEXTURELAYERPROC)
NK_NATIVE_GETTER(glNamedFramebufferRenderbuffer, PFNGLNAMEDFRAMEBUFFERRENDERBUFFERPROC)
NK_NATIVE_GETTER(glNamedFramebufferDrawBuffers, PFNGLNAMEDFRAMEBUFFERDRAWBUFFERSPROC)
NK_NATIVE_GETTER(glNamedFramebufferReadBuffer, PFNGLNAMEDFRAMEBUFFERREADBUFFERPROC)
NK_NATIVE_GETTER(glNamedFramebufferDrawBuffer, PFNGLNAMEDFRAMEBUFFERDRAWBUFFERPROC)
NK_NATIVE_GETTER(glCheckNamedFramebufferStatus, PFNGLCHECKNAMEDFRAMEBUFFERSTATUSPROC)
NK_NATIVE_GETTER(glNamedFramebufferParameteri, PFNGLNAMEDFRAMEBUFFERPARAMETERIPROC)
NK_NATIVE_GETTER(glGetNamedFramebufferParameteriv, PFNGLGETNAMEDFRAMEBUFFERPARAMETERIVPROC)
NK_NATIVE_GETTER(glGetNamedFramebufferAttachmentParameteriv, PFNGLGETNAMEDFRAMEBUFFERATTACHMENTPARAMETERIVPROC)
NK_NATIVE_GETTER(glClearNamedFramebufferfv, PFNGLCLEARNAMEDFRAMEBUFFERFVPROC)
NK_NATIVE_GETTER(glClearNamedFramebufferfi, PFNGLCLEARNAMEDFRAMEBUFFERFIPROC)
NK_NATIVE_GETTER(glClearNamedFramebufferiv, PFNGLCLEARNAMEDFRAMEBUFFERIVPROC)
NK_NATIVE_GETTER(glClearNamedFramebufferuiv, PFNGLCLEARNAMEDFRAMEBUFFERUIVPROC)
NK_NATIVE_GETTER(glBlitNamedFramebuffer, PFNGLBLITNAMEDFRAMEBUFFERPROC)

NK_NATIVE_GETTER(glCreateSamplers, PFNGLCREATESAMPLERSPROC)
NK_NATIVE_GETTER(glBindSamplers, PFNGLBINDSAMPLERSPROC)

NK_NATIVE_GETTER(glTextureView, PFNGLTEXTUREVIEWPROC)
NK_NATIVE_GETTER(glTextureBarrier, PFNGLTEXTUREBARRIERPROC)

/* ------------------------------------------------------------------ */
/* helpers                                                            */
/* ------------------------------------------------------------------ */

static GLuint save_bind(GLenum binding_enum) {
    GLint v = 0;
    NK_GETINTEGERVPROC g = p_geti();
    if (g)
        g(binding_enum, &v);
    return (GLuint)v;
}

static void buf_begin(GLenum target, GLuint buf, GLuint *prev) {
    GLenum binding_enum = GL_ARRAY_BUFFER_BINDING;
    switch (target) {
    case GL_ELEMENT_ARRAY_BUFFER:
        binding_enum = GL_ELEMENT_ARRAY_BUFFER_BINDING;
        break;
    case GL_UNIFORM_BUFFER:
        binding_enum = GL_UNIFORM_BUFFER_BINDING;
        break;
    case GL_COPY_READ_BUFFER:
        binding_enum = GL_COPY_READ_BUFFER_BINDING;
        break;
    case GL_COPY_WRITE_BUFFER:
        binding_enum = GL_COPY_WRITE_BUFFER_BINDING;
        break;
    case GL_PIXEL_PACK_BUFFER:
        binding_enum = GL_PIXEL_PACK_BUFFER_BINDING;
        break;
    case GL_PIXEL_UNPACK_BUFFER:
        binding_enum = GL_PIXEL_UNPACK_BUFFER_BINDING;
        break;
    default:
        break;
    }
    *prev = save_bind(binding_enum);
    PFNGLBINDBUFFERPROC b = p_bindbuf();
    if (b && *prev != buf)
        b(target, buf);
}

static void buf_end(GLenum target, GLuint prev) {
    PFNGLBINDBUFFERPROC b = p_bindbuf();
    if (b)
        b(target, prev);
}

/* ---- per-texture target tracking ---------------------------------- */

typedef struct NkTexTarget {
    GLuint tex;
    GLenum target;
    struct NkTexTarget *next;
} NkTexTarget;

static NkTexTarget *g_tex_targets = NULL;
static GLuint g_unit_tex[128];

static GLenum target_binding_enum(GLenum target) {
    switch (target) {
    case GL_TEXTURE_1D:
        return GL_TEXTURE_BINDING_1D;
    case GL_TEXTURE_2D:
        return GL_TEXTURE_BINDING_2D;
    case GL_TEXTURE_3D:
        return GL_TEXTURE_BINDING_3D;
    case GL_TEXTURE_1D_ARRAY:
        return GL_TEXTURE_BINDING_1D_ARRAY;
    case GL_TEXTURE_2D_ARRAY:
        return GL_TEXTURE_BINDING_2D_ARRAY;
    case GL_TEXTURE_RECTANGLE:
        return GL_TEXTURE_BINDING_RECTANGLE;
    case GL_TEXTURE_CUBE_MAP:
        return GL_TEXTURE_BINDING_CUBE_MAP;
    case GL_TEXTURE_CUBE_MAP_ARRAY:
        return GL_TEXTURE_BINDING_CUBE_MAP_ARRAY;
    case GL_TEXTURE_2D_MULTISAMPLE:
        return GL_TEXTURE_BINDING_2D_MULTISAMPLE;
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY:
        return GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY;
    default:
        return GL_TEXTURE_BINDING_2D;
    }
}

static void tex_record(GLuint tex, GLenum target) {
    if (!tex)
        return;
    for (NkTexTarget *t = g_tex_targets; t; t = t->next) {
        if (t->tex == tex) {
            t->target = target;
            return;
        }
    }
    NkTexTarget *t = (NkTexTarget *)calloc(1, sizeof(*t));
    if (!t)
        return;
    t->tex = tex;
    t->target = target;
    t->next = g_tex_targets;
    g_tex_targets = t;
}

static GLenum tex_target_of(GLuint tex, GLenum fallback) {
    for (NkTexTarget *t = g_tex_targets; t; t = t->next)
        if (t->tex == tex)
            return t->target;
    return fallback;
}

static void tex_forget(GLuint tex) {
    NkTexTarget **pp = &g_tex_targets;
    while (*pp) {
        if ((*pp)->tex == tex) {
            NkTexTarget *t = *pp;
            *pp = t->next;
            free(t);
        } else {
            pp = &(*pp)->next;
        }
    }
}

void glDeleteTextures(GLsizei n, const GLuint *textures) {
    typedef void (*PFN_deltex)(GLsizei, const GLuint *);
    static PFN_deltex real_del = NULL;
    if (!real_del)
        real_del = (PFN_deltex)nk_real_proc("glDeleteTextures");
    if (textures)
        for (GLsizei i = 0; i < n; i++)
            tex_forget(textures[i]);
    if (real_del)
        real_del(n, textures);
}

static void tex_begin(GLuint tex, GLenum target, GLuint *prev) {
    *prev = save_bind(target_binding_enum(target));
    PFNGLBINDTEXTUREPROC b = p_bindtex();
    if (b && *prev != tex)
        b(target, tex);
}

static void tex_end(GLenum target, GLuint prev) {
    PFNGLBINDTEXTUREPROC b = p_bindtex();
    if (b)
        b(target, prev);
}

static void map_internal_format(GLenum ifmt, GLenum *fmt, GLenum *type) {
    *fmt = GL_RGBA;
    *type = GL_UNSIGNED_BYTE;
    switch (ifmt) {
    case GL_R8:
    case GL_RED:
        *fmt = GL_RED;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_R8_SNORM:
        *fmt = GL_RED;
        *type = GL_BYTE;
        break;
    case GL_R16:
        *fmt = GL_RED;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_R16_SNORM:
        *fmt = GL_RED;
        *type = GL_SHORT;
        break;
    case GL_R16F:
        *fmt = GL_RED;
        *type = GL_HALF_FLOAT;
        break;
    case GL_R32F:
        *fmt = GL_RED;
        *type = GL_FLOAT;
        break;
    case GL_R8UI:
        *fmt = GL_RED_INTEGER;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_R8I:
        *fmt = GL_RED_INTEGER;
        *type = GL_BYTE;
        break;
    case GL_R16UI:
        *fmt = GL_RED_INTEGER;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_R16I:
        *fmt = GL_RED_INTEGER;
        *type = GL_SHORT;
        break;
    case GL_R32UI:
        *fmt = GL_RED_INTEGER;
        *type = GL_UNSIGNED_INT;
        break;
    case GL_R32I:
        *fmt = GL_RED_INTEGER;
        *type = GL_INT;
        break;
    case GL_RG8:
    case GL_RG:
        *fmt = GL_RG;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_RG8_SNORM:
        *fmt = GL_RG;
        *type = GL_BYTE;
        break;
    case GL_RG16:
        *fmt = GL_RG;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_RG16F:
        *fmt = GL_RG;
        *type = GL_HALF_FLOAT;
        break;
    case GL_RG32F:
        *fmt = GL_RG;
        *type = GL_FLOAT;
        break;
    case GL_RG8UI:
        *fmt = GL_RG_INTEGER;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_RG8I:
        *fmt = GL_RG_INTEGER;
        *type = GL_BYTE;
        break;
    case GL_RG16UI:
        *fmt = GL_RG_INTEGER;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_RG16I:
        *fmt = GL_RG_INTEGER;
        *type = GL_SHORT;
        break;
    case GL_RG32UI:
        *fmt = GL_RG_INTEGER;
        *type = GL_UNSIGNED_INT;
        break;
    case GL_RG32I:
        *fmt = GL_RG_INTEGER;
        *type = GL_INT;
        break;
    case GL_RGB8:
    case GL_RGB:
    case GL_SRGB8:
        *fmt = GL_RGB;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_RGB8_SNORM:
        *fmt = GL_RGB;
        *type = GL_BYTE;
        break;
    case GL_RGB16:
        *fmt = GL_RGB;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_RGB16F:
        *fmt = GL_RGB;
        *type = GL_HALF_FLOAT;
        break;
    case GL_RGB32F:
        *fmt = GL_RGB;
        *type = GL_FLOAT;
        break;
    case GL_RGB8UI:
        *fmt = GL_RGB_INTEGER;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_RGB8I:
        *fmt = GL_RGB_INTEGER;
        *type = GL_BYTE;
        break;
    case GL_RGB16UI:
        *fmt = GL_RGB_INTEGER;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_RGB16I:
        *fmt = GL_RGB_INTEGER;
        *type = GL_SHORT;
        break;
    case GL_RGB32UI:
        *fmt = GL_RGB_INTEGER;
        *type = GL_UNSIGNED_INT;
        break;
    case GL_RGB32I:
        *fmt = GL_RGB_INTEGER;
        *type = GL_INT;
        break;
    case GL_RGBA8:
    case GL_RGBA:
    case GL_SRGB8_ALPHA8:
        *fmt = GL_RGBA;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_RGBA8_SNORM:
        *fmt = GL_RGBA;
        *type = GL_BYTE;
        break;
    case GL_RGBA16:
        *fmt = GL_RGBA;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_RGBA16F:
        *fmt = GL_RGBA;
        *type = GL_HALF_FLOAT;
        break;
    case GL_RGBA32F:
        *fmt = GL_RGBA;
        *type = GL_FLOAT;
        break;
    case GL_RGBA8UI:
        *fmt = GL_RGBA_INTEGER;
        *type = GL_UNSIGNED_BYTE;
        break;
    case GL_RGBA8I:
        *fmt = GL_RGBA_INTEGER;
        *type = GL_BYTE;
        break;
    case GL_RGBA16UI:
        *fmt = GL_RGBA_INTEGER;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_RGBA16I:
        *fmt = GL_RGBA_INTEGER;
        *type = GL_SHORT;
        break;
    case GL_RGBA32UI:
        *fmt = GL_RGBA_INTEGER;
        *type = GL_UNSIGNED_INT;
        break;
    case GL_RGBA32I:
        *fmt = GL_RGBA_INTEGER;
        *type = GL_INT;
        break;
    case GL_DEPTH_COMPONENT16:
        *fmt = GL_DEPTH_COMPONENT;
        *type = GL_UNSIGNED_SHORT;
        break;
    case GL_DEPTH_COMPONENT24:
        *fmt = GL_DEPTH_COMPONENT;
        *type = GL_UNSIGNED_INT;
        break;
    case GL_DEPTH_COMPONENT32F:
        *fmt = GL_DEPTH_COMPONENT;
        *type = GL_FLOAT;
        break;
    case GL_DEPTH_STENCIL:
    case GL_DEPTH24_STENCIL8:
        *fmt = GL_DEPTH_STENCIL;
        *type = GL_UNSIGNED_INT_24_8;
        break;
    case GL_DEPTH32F_STENCIL8:
        *fmt = GL_DEPTH_STENCIL;
        *type = GL_FLOAT_32_UNSIGNED_INT_24_8_REV;
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* buffer storage metadata (immutable/storage flags, map range)       */
/* ------------------------------------------------------------------ */

typedef struct NkBufMeta {
    GLuint buf;
    GLbitfield storage_flags;
    GLboolean immutable;
    GLboolean mapped;
    GLintptr map_offset;
    GLsizeiptr map_length;
    struct NkBufMeta *next;
} NkBufMeta;

static NkBufMeta *g_buf_meta = NULL;

static NkBufMeta *buf_meta(GLuint buf, int create) {
    for (NkBufMeta *m = g_buf_meta; m; m = m->next)
        if (m->buf == buf)
            return m;
    if (!create || !buf)
        return NULL;
    NkBufMeta *m = (NkBufMeta *)calloc(1, sizeof(*m));
    if (!m)
        return NULL;
    m->buf = buf;
    m->next = g_buf_meta;
    g_buf_meta = m;
    return m;
}

static GLenum buf_binding_enum(GLenum target) {
    switch (target) {
    case GL_ELEMENT_ARRAY_BUFFER:
        return GL_ELEMENT_ARRAY_BUFFER_BINDING;
    case GL_UNIFORM_BUFFER:
        return GL_UNIFORM_BUFFER_BINDING;
    case GL_COPY_READ_BUFFER:
        return GL_COPY_READ_BUFFER_BINDING;
    case GL_COPY_WRITE_BUFFER:
        return GL_COPY_WRITE_BUFFER_BINDING;
    case GL_PIXEL_PACK_BUFFER:
        return GL_PIXEL_PACK_BUFFER_BINDING;
    case GL_PIXEL_UNPACK_BUFFER:
        return GL_PIXEL_UNPACK_BUFFER_BINDING;
    case GL_TRANSFORM_FEEDBACK_BUFFER:
        return GL_TRANSFORM_FEEDBACK_BUFFER_BINDING;
    case GL_DRAW_INDIRECT_BUFFER:
        return GL_DRAW_INDIRECT_BUFFER_BINDING;
    case GL_DISPATCH_INDIRECT_BUFFER:
        return GL_DISPATCH_INDIRECT_BUFFER_BINDING;
    default:
        return GL_ARRAY_BUFFER_BINDING;
    }
}

/* ------------------------------------------------------------------ */
/* buffer DSA                                                         */
/* ------------------------------------------------------------------ */

void glCreateBuffers(GLsizei n, GLuint *buffers) {
    PFNGLCREATEBUFFERSPROC nf = nk_native_glCreateBuffers();
    if (nf) {
        nf(n, buffers);
        return;
    }
    PFNGLGENBUFFERSPROC f = p_genbuf();
    if (f)
        f(n, buffers);
}

void glNamedBufferData(GLuint buffer, GLsizeiptr size, const void *data, GLenum usage) {
    PFNGLNAMEDBUFFERDATAPROC nf = nk_native_glNamedBufferData();
    if (nf) {
        nf(buffer, size, data, usage);
        NkBufMeta *m = buf_meta(buffer, 1);
        if (m) {
            m->storage_flags = 0;
            m->immutable = GL_FALSE;
            m->mapped = GL_FALSE;
            m->map_offset = 0;
            m->map_length = 0;
        }
        return;
    }
    PFNGLBUFFERDATAPROC f = p_bufdata();
    if (!f)
        return;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    f(GL_ARRAY_BUFFER, size, data, usage);
    buf_end(GL_ARRAY_BUFFER, prev);
    NkBufMeta *m = buf_meta(buffer, 1);
    if (m) {
        m->storage_flags = 0;
        m->immutable = GL_FALSE;
        m->mapped = GL_FALSE;
        m->map_offset = 0;
        m->map_length = 0;
    }
}

void glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void *data, GLbitfield flags) {
    PFNGLNAMEDBUFFERSTORAGEPROC nf = nk_native_glNamedBufferStorage();
    if (nf) {
        nf(buffer, size, data, flags);
        NkBufMeta *m = buf_meta(buffer, 1);
        if (m) {
            m->storage_flags = flags;
            m->immutable = GL_TRUE;
        }
        return;
    }
    PFNGLBUFFERDATAPROC f = p_bufdata();
    if (!f)
        return;
    if (flags & (GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT))
        nk_log("glNamedBufferStorage: persistent/coherent storage is emulated with synchronous "
               "glBufferData; flags are recorded for queries only");
    GLenum usage = (flags & GL_DYNAMIC_STORAGE_BIT) ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    f(GL_ARRAY_BUFFER, size, data, usage);
    buf_end(GL_ARRAY_BUFFER, prev);
    NkBufMeta *m = buf_meta(buffer, 1);
    if (m) {
        m->storage_flags = flags;
        m->immutable = GL_TRUE;
    }
}

void glBufferStorage(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags) {
    PFNGLBUFFERSTORAGEPROC nf = nk_native_glBufferStorage();
    if (nf) {
        nf(target, size, data, flags);
        GLuint buf = save_bind(buf_binding_enum(target));
        NkBufMeta *m = buf_meta(buf, 1);
        if (m) {
            m->storage_flags = flags;
            m->immutable = GL_TRUE;
        }
        return;
    }
    PFNGLBUFFERDATAPROC f = p_bufdata();
    if (!f)
        return;
    if (flags & (GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT))
        nk_log("glBufferStorage: persistent/coherent storage is emulated with synchronous "
               "glBufferData; flags are recorded for queries only");
    GLenum usage = (flags & GL_DYNAMIC_STORAGE_BIT) ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW;
    f(target, size, data, usage);
    GLuint buf = save_bind(buf_binding_enum(target));
    NkBufMeta *m = buf_meta(buf, 1);
    if (m) {
        m->storage_flags = flags;
        m->immutable = GL_TRUE;
    }
}

void glNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, const void *data) {
    PFNGLNAMEDBUFFERSUBDATAPROC nf = nk_native_glNamedBufferSubData();
    if (nf) {
        nf(buffer, offset, size, data);
        return;
    }
    PFNGLBUFFERSUBDATAPROC f = p_bufsub();
    if (!f)
        return;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    f(GL_ARRAY_BUFFER, offset, size, data);
    buf_end(GL_ARRAY_BUFFER, prev);
}

void glGetNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, void *data) {
    PFNGLGETNAMEDBUFFERSUBDATAPROC nf = nk_native_glGetNamedBufferSubData();
    if (nf) {
        nf(buffer, offset, size, data);
        return;
    }
    PFNGLGETBUFFERSUBDATAPROC f = p_getbufsub();
    if (!f)
        return;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    f(GL_ARRAY_BUFFER, offset, size, data);
    buf_end(GL_ARRAY_BUFFER, prev);
}

void glGetNamedBufferParameteriv(GLuint buffer, GLenum pname, GLint *params) {
    PFNGLGETNAMEDBUFFERPARAMETERIVPROC nf = nk_native_glGetNamedBufferParameteriv();
    if (nf) {
        nf(buffer, pname, params);
        return;
    }
    PFNGLGETBUFFERPARAMETERIVPROC f = p_getbufparam();
    if (!f || !params)
        return;
    NkBufMeta *m = buf_meta(buffer, 0);
    if (pname == GL_BUFFER_MAP_OFFSET) {
        *params = (m && m->mapped) ? (GLint)m->map_offset : 0;
        return;
    }
    if (pname == GL_BUFFER_MAP_LENGTH) {
        *params = (m && m->mapped) ? (GLint)m->map_length : 0;
        return;
    }
    if (pname == GL_BUFFER_IMMUTABLE_STORAGE) {
        *params = (m && m->immutable) ? 1 : 0;
        return;
    }
    if (pname == GL_BUFFER_STORAGE_FLAGS) {
        *params = m ? (GLint)m->storage_flags : 0;
        return;
    }
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    f(GL_ARRAY_BUFFER, pname, params);
    buf_end(GL_ARRAY_BUFFER, prev);
}

void glGetNamedBufferParameteri64v(GLuint buffer, GLenum pname, GLint64 *params) {
    PFNGLGETNAMEDBUFFERPARAMETERI64VPROC nf = nk_native_glGetNamedBufferParameteri64v();
    if (nf) {
        nf(buffer, pname, params);
        return;
    }
    if (!params)
        return;
    if (pname == GL_BUFFER_MAP_OFFSET || pname == GL_BUFFER_MAP_LENGTH) {
        NkBufMeta *m = buf_meta(buffer, 0);
        if (pname == GL_BUFFER_MAP_OFFSET)
            *params = (m && m->mapped) ? (GLint64)m->map_offset : 0;
        else
            *params = (m && m->mapped) ? (GLint64)m->map_length : 0;
        return;
    }
    if (pname == GL_BUFFER_IMMUTABLE_STORAGE || pname == GL_BUFFER_STORAGE_FLAGS) {
        GLint v = 0;
        glGetNamedBufferParameteriv(buffer, pname, &v);
        *params = (GLint64)v;
        return;
    }
    typedef void (*PFN_getbufparam64)(GLenum, GLenum, GLint64 *);
    static PFN_getbufparam64 f64 = NULL;
    if (!f64)
        f64 = (PFN_getbufparam64)nk_real_proc("glGetBufferParameteri64v");
    if (f64) {
        GLuint prev;
        buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
        f64(GL_ARRAY_BUFFER, pname, params);
        buf_end(GL_ARRAY_BUFFER, prev);
        return;
    }
    GLint v = 0;
    glGetNamedBufferParameteriv(buffer, pname, &v);
    *params = (GLint64)v;
}

void *glMapNamedBuffer(GLuint buffer, GLenum access) {
    PFNGLMAPNAMEDBUFFERPROC nf = nk_native_glMapNamedBuffer();
    if (nf) {
        void *p = nf(buffer, access);
        if (p) {
            GLint size = 0;
            PFNGLGETBUFFERPARAMETERIVPROC gp = p_getbufparam();
            if (gp) {
                GLuint prev;
                buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
                gp(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
                buf_end(GL_ARRAY_BUFFER, prev);
            }
            NkBufMeta *m = buf_meta(buffer, 1);
            if (m) {
                m->mapped = GL_TRUE;
                m->map_offset = 0;
                m->map_length = size;
            }
        }
        return p;
    }
    PFNGLMAPBUFFERPROC f = p_mapbuf();
    if (!f)
        return NULL;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    void *p = f(GL_ARRAY_BUFFER, access);
    buf_end(GL_ARRAY_BUFFER, prev);
    if (p) {
        GLint size = 0;
        PFNGLGETBUFFERPARAMETERIVPROC gp = p_getbufparam();
        if (gp) {
            buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
            gp(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &size);
            buf_end(GL_ARRAY_BUFFER, prev);
        }
        NkBufMeta *m = buf_meta(buffer, 1);
        if (m) {
            m->mapped = GL_TRUE;
            m->map_offset = 0;
            m->map_length = size;
        }
    }
    return p;
}

void *glMapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    PFNGLMAPNAMEDBUFFERRANGEPROC nf = nk_native_glMapNamedBufferRange();
    if (nf) {
        void *p = nf(buffer, offset, length, access);
        if (p) {
            NkBufMeta *m = buf_meta(buffer, 1);
            if (m) {
                m->mapped = GL_TRUE;
                m->map_offset = offset;
                m->map_length = length;
            }
        }
        return p;
    }
    PFNGLMAPBUFFERRANGEPROC f = p_mapbufrange();
    if (!f)
        return NULL;
    /* Persistent/coherent mapping is not available in 3.3; drop those bits. */
    if (access & (GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT))
        nk_log("glMapNamedBufferRange: persistent/coherent map requested; lowered to a "
               "synchronous GL 3.3 mapping");
    access &= ~(GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    void *p = f(GL_ARRAY_BUFFER, offset, length, access);
    buf_end(GL_ARRAY_BUFFER, prev);
    if (p) {
        NkBufMeta *m = buf_meta(buffer, 1);
        if (m) {
            m->mapped = GL_TRUE;
            m->map_offset = offset;
            m->map_length = length;
        }
    }
    return p;
}

GLboolean glUnmapNamedBuffer(GLuint buffer) {
    PFNGLUNMAPNAMEDBUFFERPROC nf = nk_native_glUnmapNamedBuffer();
    if (nf) {
        GLboolean ok = nf(buffer);
        NkBufMeta *m = buf_meta(buffer, 0);
        if (m) {
            m->mapped = GL_FALSE;
            m->map_offset = 0;
            m->map_length = 0;
        }
        return ok;
    }
    PFNGLUNMAPBUFFERPROC f = p_unmapbuf();
    if (!f)
        return GL_FALSE;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    GLboolean ok = f(GL_ARRAY_BUFFER);
    buf_end(GL_ARRAY_BUFFER, prev);
    NkBufMeta *m = buf_meta(buffer, 0);
    if (m) {
        m->mapped = GL_FALSE;
        m->map_offset = 0;
        m->map_length = 0;
    }
    return ok;
}

void glFlushMappedNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr length) {
    PFNGLFLUSHMAPPEDNAMEDBUFFERRANGEPROC nf = nk_native_glFlushMappedNamedBufferRange();
    if (nf) {
        nf(buffer, offset, length);
        return;
    }
    typedef void (*PFN_flushrange)(GLenum, GLintptr, GLsizeiptr);
    static PFN_flushrange f = NULL;
    if (!f)
        f = (PFN_flushrange)nk_real_proc("glFlushMappedBufferRange");
    if (!f)
        return;
    GLuint prev;
    buf_begin(GL_ARRAY_BUFFER, buffer, &prev);
    f(GL_ARRAY_BUFFER, offset, length);
    buf_end(GL_ARRAY_BUFFER, prev);
}

/* Emulated read-only SSBO namespace: GL_SHADER_STORAGE_BUFFER binds are
 * redirected to GL_UNIFORM_BUFFER binding points 32.. (see glsl.c). */
#define NK_SSBO_UBO_OFFSET 32u

static GLenum nk_map_ssbo_target(GLenum target) {
    return target == GL_SHADER_STORAGE_BUFFER ? GL_UNIFORM_BUFFER : target;
}

static void nk_real_bindbuffer(GLenum target, GLuint buffer) {
    typedef void (*PFN)(GLenum, GLuint);
    static PFN f = NULL;
    if (!f)
        f = (PFN)nk_real_proc("glBindBuffer");
    if (f)
        f(target, buffer);
}

void glBindBuffer(GLenum target, GLuint buffer) {
    nk_real_bindbuffer(nk_map_ssbo_target(target), buffer);
}

void glBindBufferBase(GLenum target, GLuint index, GLuint buffer) {
    typedef void (*PFN)(GLenum, GLuint, GLuint);
    static PFN f = NULL;
    if (!f)
        f = (PFN)nk_real_proc("glBindBufferBase");
    if (!f)
        return;
    if (target == GL_SHADER_STORAGE_BUFFER) {
        target = GL_UNIFORM_BUFFER;
        index += NK_SSBO_UBO_OFFSET;
    }
    f(target, index, buffer);
}

void glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset,
                       GLsizeiptr size) {
    typedef void (*PFN)(GLenum, GLuint, GLuint, GLintptr, GLsizeiptr);
    static PFN f = NULL;
    if (!f)
        f = (PFN)nk_real_proc("glBindBufferRange");
    if (!f)
        return;
    if (target == GL_SHADER_STORAGE_BUFFER) {
        target = GL_UNIFORM_BUFFER;
        index += NK_SSBO_UBO_OFFSET;
    }
    f(target, index, buffer, offset, size);
}

void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage) {
    typedef void (*PFN)(GLenum, GLsizeiptr, const void *, GLenum);
    static PFN f = NULL;
    if (!f)
        f = (PFN)nk_real_proc("glBufferData");
    if (f)
        f(nk_map_ssbo_target(target), size, data, usage);
}

void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data) {
    typedef void (*PFN)(GLenum, GLintptr, GLsizeiptr, const void *);
    static PFN f = NULL;
    if (!f)
        f = (PFN)nk_real_proc("glBufferSubData");
    if (f)
        f(nk_map_ssbo_target(target), offset, size, data);
}

/* GL 4.3 range/base array bindings lowered to GL 3.3 glBindBufferBase/Range. */
void glBindBuffersBase(GLenum target, GLuint first, GLsizei count, const GLuint *buffers) {
    PFNGLBINDBUFFERSBASEPROC nf = nk_native_glBindBuffersBase();
    if (nf) {
        nf(target, first, count, buffers);
        return;
    }
    typedef void (*PFN_bindbase)(GLenum, GLuint, GLuint);
    static PFN_bindbase f = NULL;
    if (!f)
        f = (PFN_bindbase)nk_real_proc("glBindBufferBase");
    if (!f)
        return;
    for (GLsizei i = 0; i < count; i++)
        f(target, first + (GLuint)i, buffers ? buffers[i] : 0);
}

void glBindBuffersRange(GLenum target, GLuint first, GLsizei count, const GLuint *buffers,
                        const GLintptr *offsets, const GLsizeiptr *sizes) {
    PFNGLBINDBUFFERSRANGEPROC nf = nk_native_glBindBuffersRange();
    if (nf) {
        nf(target, first, count, buffers, offsets, sizes);
        return;
    }
    typedef void (*PFN_bindrange)(GLenum, GLuint, GLuint, GLintptr, GLsizeiptr);
    static PFN_bindrange f = NULL;
    if (!f)
        f = (PFN_bindrange)nk_real_proc("glBindBufferRange");
    if (!f)
        return;
    for (GLsizei i = 0; i < count; i++) {
        GLuint buf = buffers ? buffers[i] : 0;
        if (buf && (!offsets || !sizes)) {
            nk_log("glBindBuffersRange: missing offsets/sizes for index %d", (int)i);
            continue;
        }
        f(target, first + (GLuint)i, buf, buf ? offsets[i] : 0, buf ? sizes[i] : 0);
    }
}

/* GL 4.3 glClearBufferData/SubData lowered to glBufferSubData with a repeated pattern. */
static void clear_buffer_range(GLenum target, GLintptr offset, GLsizeiptr size, GLenum format,
                               GLenum type, const void *data) {
    if (size <= 0)
        return;
    PFNGLGETBUFFERPARAMETERIVPROC gp = p_getbufparam();
    PFNGLBUFFERSUBDATAPROC bs = p_bufsub();
    if (!gp || !bs)
        return;
    GLint buf_size = 0;
    gp(target, GL_BUFFER_SIZE, &buf_size);
    if (buf_size <= 0 || offset < 0 || offset + size > buf_size) {
        nk_log("glClearBuffer*Data: range out of bounds");
        return;
    }
    unsigned char *tmp = (unsigned char *)malloc((size_t)size);
    if (!tmp)
        return;
    size_t bpp = 4;
    format_type_size(format, type, &bpp);
    if (!data) {
        memset(tmp, 0, (size_t)size);
    } else {
        const unsigned char *src = (const unsigned char *)data;
        size_t n = (size_t)size / bpp;
        for (size_t i = 0; i < n; i++)
            memcpy(tmp + i * bpp, src, bpp);
        if ((size_t)size % bpp)
            memcpy(tmp + n * bpp, src, (size_t)size % bpp);
    }
    bs(target, offset, size, tmp);
    free(tmp);
}

void glClearBufferData(GLenum target, GLenum internalformat, GLenum format, GLenum type,
                       const void *data) {
    PFNGLCLEARBUFFERDATAPROC nf = nk_native_glClearBufferData();
    if (nf) {
        nf(target, internalformat, format, type, data);
        return;
    }
    (void)internalformat;
    PFNGLGETBUFFERPARAMETERIVPROC gp = p_getbufparam();
    if (!gp)
        return;
    GLint size = 0;
    gp(target, GL_BUFFER_SIZE, &size);
    clear_buffer_range(target, 0, size, format, type, data);
}

void glClearBufferSubData(GLenum target, GLenum internalformat, GLintptr offset, GLsizeiptr size,
                          GLenum format, GLenum type, const void *data) {
    PFNGLCLEARBUFFERSUBDATAPROC nf = nk_native_glClearBufferSubData();
    if (nf) {
        nf(target, internalformat, offset, size, format, type, data);
        return;
    }
    (void)internalformat;
    clear_buffer_range(target, offset, size, format, type, data);
}

void glCopyNamedBufferSubData(GLuint readBuffer, GLuint writeBuffer, GLintptr readOffset,
                              GLintptr writeOffset, GLsizeiptr size) {
    PFNGLCOPYNAMEDBUFFERSUBDATAPROC nf = nk_native_glCopyNamedBufferSubData();
    if (nf) {
        nf(readBuffer, writeBuffer, readOffset, writeOffset, size);
        return;
    }
    PFNGLCOPYBUFFERSUBDATAPROC f = p_copybufsub();
    if (!f)
        return;
    GLuint prev_r, prev_w;
    buf_begin(GL_COPY_READ_BUFFER, readBuffer, &prev_r);
    buf_begin(GL_COPY_WRITE_BUFFER, writeBuffer, &prev_w);
    f(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, readOffset, writeOffset, size);
    buf_end(GL_COPY_WRITE_BUFFER, prev_w);
    buf_end(GL_COPY_READ_BUFFER, prev_r);
}

/* ------------------------------------------------------------------ */
/* texture DSA                                                        */
/* ------------------------------------------------------------------ */

static NK_PFN_TEXIMAGE3D p_teximage3d(void) {
    static NK_PFN_TEXIMAGE3D p;
    if (!p)
        p = (NK_PFN_TEXIMAGE3D)nk_real_proc("glTexImage3D");
    return p;
}

static NK_PFN_TEXSUBIMAGE3D p_texsubimage3d(void) {
    static NK_PFN_TEXSUBIMAGE3D p;
    if (!p)
        p = (NK_PFN_TEXSUBIMAGE3D)nk_real_proc("glTexSubImage3D");
    return p;
}

static NK_PFN_TEXSTORAGE1D p_storage1d(void) {
    static NK_PFN_TEXSTORAGE1D p;
    if (!p)
        p = (NK_PFN_TEXSTORAGE1D)nk_real_proc("glTexStorage1D");
    return p;
}

static NK_PFN_TEXSTORAGE2D p_storage2d(void) {
    static NK_PFN_TEXSTORAGE2D p;
    if (!p)
        p = (NK_PFN_TEXSTORAGE2D)nk_real_proc("glTexStorage2D");
    return p;
}

static NK_PFN_TEXSTORAGE3D p_storage3d(void) {
    static NK_PFN_TEXSTORAGE3D p;
    if (!p)
        p = (NK_PFN_TEXSTORAGE3D)nk_real_proc("glTexStorage3D");
    return p;
}

static NK_PFN_TEXSTORAGE2DMS p_storage2dms(void) {
    static NK_PFN_TEXSTORAGE2DMS p;
    if (!p)
        p = (NK_PFN_TEXSTORAGE2DMS)nk_real_proc("glTexStorage2DMultisample");
    return p;
}

void glCreateTextures(GLenum target, GLsizei n, GLuint *textures) {
    PFNGLCREATETEXTURESPROC nf = nk_native_glCreateTextures();
    if (nf) {
        nf(target, n, textures);
        if (textures)
            for (GLsizei i = 0; i < n; i++)
                tex_record(textures[i], target);
        return;
    }
    PFNGLGENTEXTURESPROC f = p_gentex();
    if (!f)
        return;
    f(n, textures);
    if (textures)
        for (GLsizei i = 0; i < n; i++)
            tex_record(textures[i], target);
}

void glTextureStorage1D(GLuint texture, GLsizei levels, GLenum internalformat, GLsizei width) {
    PFNGLTEXTURESTORAGE1DPROC nf = nk_native_glTextureStorage1D();
    if (nf) {
        nf(texture, levels, internalformat, width);
        return;
    }
    GLenum target = tex_target_of(texture, GL_TEXTURE_1D);
    if (levels < 1)
        levels = 1;
    GLuint prev;
    tex_begin(texture, target, &prev);
    NK_PFN_TEXSTORAGE1D st = p_storage1d();
    if (st) {
        st(target, levels, internalformat, width);
    } else {
        NK_PFN_TEXIMAGE1D img =
            (NK_PFN_TEXIMAGE1D)nk_real_proc("glTexImage1D");
        GLenum fmt, type;
        map_internal_format(internalformat, &fmt, &type);
        if (img)
            for (GLsizei lvl = 0; lvl < levels; lvl++) {
                GLsizei w = width >> lvl;
                if (w < 1)
                    w = 1;
                img(target, lvl, internalformat, w, 0, fmt, type, NULL);
            }
    }
    tex_end(target, prev);
}

void glTextureStorage2D(GLuint texture, GLsizei levels, GLenum internalformat, GLsizei width,
                        GLsizei height) {
    PFNGLTEXTURESTORAGE2DPROC nf = nk_native_glTextureStorage2D();
    if (nf) {
        nf(texture, levels, internalformat, width, height);
        return;
    }
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    if (levels < 1)
        levels = 1;
    GLuint prev;
    tex_begin(texture, target, &prev);
    NK_PFN_TEXSTORAGE2D st = p_storage2d();
    if (st) {
        st(target, levels, internalformat, width, height);
    } else {
        PFNGLTEXIMAGE2DPROC img = p_teximage2d();
        GLenum fmt, type;
        map_internal_format(internalformat, &fmt, &type);
        if (img) {
            for (GLsizei lvl = 0; lvl < levels; lvl++) {
                GLsizei w = width >> lvl;
                GLsizei h = height >> lvl;
                if (w < 1)
                    w = 1;
                if (h < 1)
                    h = 1;
                if (target == GL_TEXTURE_CUBE_MAP) {
                    for (GLint face = 0; face < 6; face++)
                        img(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, lvl, internalformat, w, h, 0,
                            fmt, type, NULL);
                } else {
                    img(target, lvl, internalformat, w, h, 0, fmt, type, NULL);
                }
            }
        }
    }
    tex_end(target, prev);
}

void glTextureStorage2DMultisample(GLuint texture, GLsizei samples, GLenum internalformat,
                                   GLsizei width, GLsizei height, GLboolean fixedsamplelocations) {
    PFNGLTEXTURESTORAGE2DMULTISAMPLEPROC nf = nk_native_glTextureStorage2DMultisample();
    if (nf) {
        nf(texture, samples, internalformat, width, height, fixedsamplelocations);
        return;
    }
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    NK_PFN_TEXSTORAGE2DMS st = p_storage2dms();
    if (st) {
        st(target, samples, internalformat, width, height, fixedsamplelocations);
    } else {
        PFNGLTEXIMAGE2DMULTISAMPLEPROC img = p_teximage2dms();
        if (img)
            img(target, samples, internalformat, width, height, fixedsamplelocations);
        else
            nk_log("glTexImage2DMultisample unavailable");
    }
    tex_end(target, prev);
}

void glTextureStorage3D(GLuint texture, GLsizei levels, GLenum internalformat, GLsizei width,
                        GLsizei height, GLsizei depth) {
    PFNGLTEXTURESTORAGE3DPROC nf = nk_native_glTextureStorage3D();
    if (nf) {
        nf(texture, levels, internalformat, width, height, depth);
        return;
    }
    GLenum target = tex_target_of(texture, GL_TEXTURE_3D);
    if (levels < 1)
        levels = 1;
    GLuint prev;
    tex_begin(texture, target, &prev);
    NK_PFN_TEXSTORAGE3D st = p_storage3d();
    if (st) {
        st(target, levels, internalformat, width, height, depth);
    } else {
        NK_PFN_TEXIMAGE3D img = p_teximage3d();
        GLenum fmt, type;
        map_internal_format(internalformat, &fmt, &type);
        if (img)
            for (GLsizei lvl = 0; lvl < levels; lvl++) {
                GLsizei w = width >> lvl, h = height >> lvl, d = depth >> lvl;
                if (w < 1)
                    w = 1;
                if (h < 1)
                    h = 1;
                if (d < 1)
                    d = 1;
                img(target, lvl, internalformat, w, h, d, 0, fmt, type, NULL);
            }
    }
    tex_end(target, prev);
}

void glTextureSubImage1D(GLuint texture, GLint level, GLint xoffset, GLsizei width, GLenum format,
                         GLenum type, const void *pixels) {
    PFNGLTEXTURESUBIMAGE1DPROC nf = nk_native_glTextureSubImage1D();
    if (nf) {
        nf(texture, level, xoffset, width, format, type, pixels);
        return;
    }
    NK_PFN_TEXSUBIMAGE1D f = (NK_PFN_TEXSUBIMAGE1D)nk_real_proc("glTexSubImage1D");
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_1D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, level, xoffset, width, format, type, pixels);
    tex_end(target, prev);
}

void glTextureSubImage2D(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLsizei width,
                         GLsizei height, GLenum format, GLenum type, const void *pixels) {
    PFNGLTEXTURESUBIMAGE2DPROC nf = nk_native_glTextureSubImage2D();
    if (nf) {
        nf(texture, level, xoffset, yoffset, width, height, format, type, pixels);
        return;
    }
    PFNGLTEXSUBIMAGE2DPROC f = p_texsubimage2d();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, level, xoffset, yoffset, width, height, format, type, pixels);
    tex_end(target, prev);
}

void glTextureSubImage3D(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
                         GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type,
                         const void *pixels) {
    PFNGLTEXTURESUBIMAGE3DPROC nf = nk_native_glTextureSubImage3D();
    if (nf) {
        nf(texture, level, xoffset, yoffset, zoffset, width, height, depth, format, type, pixels);
        return;
    }
    GLenum target = tex_target_of(texture, GL_TEXTURE_3D);
    if (target == GL_TEXTURE_CUBE_MAP) {
        /* Cube faces are addressed with 2D subimage calls. */
        PFNGLTEXSUBIMAGE2DPROC f2 = p_texsubimage2d();
        if (!f2 || depth != 1 || zoffset < 0 || zoffset >= 6) {
            nk_log("glTextureSubImage3D on cube map requires depth 1 and face 0..5");
            return;
        }
        GLuint prev;
        tex_begin(texture, GL_TEXTURE_CUBE_MAP, &prev);
        f2(GL_TEXTURE_CUBE_MAP_POSITIVE_X + zoffset, level, xoffset, yoffset, width, height, format,
           type, pixels);
        tex_end(GL_TEXTURE_CUBE_MAP, prev);
        return;
    }
    NK_PFN_TEXSUBIMAGE3D f = p_texsubimage3d();
    if (!f)
        return;
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, level, xoffset, yoffset, zoffset, width, height, depth, format, type, pixels);
    tex_end(target, prev);
}

void glTextureParameteri(GLuint texture, GLenum pname, GLint param) {
    PFNGLTEXTUREPARAMETERIPROC nf = nk_native_glTextureParameteri();
    if (nf) {
        nf(texture, pname, param);
        return;
    }
    PFNGLTEXPARAMETERIPROC f = p_texparami();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, pname, param);
    tex_end(target, prev);
}

void glTextureParameterf(GLuint texture, GLenum pname, GLfloat param) {
    PFNGLTEXTUREPARAMETERFPROC nf = nk_native_glTextureParameterf();
    if (nf) {
        nf(texture, pname, param);
        return;
    }
    PFNGLTEXPARAMETERFPROC f = p_texparamf();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, pname, param);
    tex_end(target, prev);
}

void glTextureParameteriv(GLuint texture, GLenum pname, const GLint *params) {
    PFNGLTEXTUREPARAMETERIVPROC nf = nk_native_glTextureParameteriv();
    if (nf) {
        nf(texture, pname, params);
        return;
    }
    PFNGLTEXPARAMETERIVPROC f = p_texparamiv();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, pname, params);
    tex_end(target, prev);
}

void glTextureParameterfv(GLuint texture, GLenum pname, const GLfloat *params) {
    PFNGLTEXTUREPARAMETERFVPROC nf = nk_native_glTextureParameterfv();
    if (nf) {
        nf(texture, pname, params);
        return;
    }
    PFNGLTEXPARAMETERFVPROC f = p_texparamfv();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, pname, params);
    tex_end(target, prev);
}

void glTextureParameterIiv(GLuint texture, GLenum pname, const GLint *params) {
    PFNGLTEXTUREPARAMETERIIVPROC nf = nk_native_glTextureParameterIiv();
    if (nf) {
        nf(texture, pname, params);
        return;
    }
    glTextureParameteriv(texture, pname, params);
}

void glTextureParameterIuiv(GLuint texture, GLenum pname, const GLuint *params) {
    PFNGLTEXTUREPARAMETERIUIVPROC nf = nk_native_glTextureParameterIuiv();
    if (nf) {
        nf(texture, pname, params);
        return;
    }
    glTextureParameteriv(texture, pname, (const GLint *)params);
}

void glGetTextureLevelParameteriv(GLuint texture, GLint level, GLenum pname, GLint *params) {
    PFNGLGETTEXTURELEVELPARAMETERIVPROC nf = nk_native_glGetTextureLevelParameteriv();
    if (nf) {
        nf(texture, level, pname, params);
        return;
    }
    PFNGLGETTEXLEVELPARAMETERIVPROC f = p_gettexlevelparam();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, level, pname, params);
    tex_end(target, prev);
}

void glGetTextureParameteriv(GLuint texture, GLenum pname, GLint *params) {
    PFNGLGETTEXTUREPARAMETERIVPROC nf = nk_native_glGetTextureParameteriv();
    if (nf) {
        nf(texture, pname, params);
        return;
    }
    PFNGLGETTEXPARAMETERIVPROC f = p_gettexparam();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target, pname, params);
    tex_end(target, prev);
}

void glGenerateTextureMipmap(GLuint texture) {
    PFNGLGENERATETEXTUREMIPMAPPROC nf = nk_native_glGenerateTextureMipmap();
    if (nf) {
        nf(texture);
        return;
    }
    PFNGLGENERATEMIPMAPPROC f = p_genmipmap();
    if (!f)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(target);
    tex_end(target, prev);
}

void glGetTextureImage(GLuint texture, GLint level, GLenum format, GLenum type, GLsizei bufSize,
                       void *pixels) {
    (void)bufSize;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    /* Native Mesa rejects cube maps in glGetTextureImage; keep the classic
       face-0 fallback for those so callers still get data. */
    if (target != GL_TEXTURE_CUBE_MAP && target != GL_TEXTURE_CUBE_MAP_ARRAY) {
        PFNGLGETTEXTUREIMAGEPROC nf = nk_native_glGetTextureImage();
        if (nf) {
            nf(texture, level, format, type, bufSize, pixels);
            return;
        }
    }
    PFNGLGETTEXIMAGEPROC f = p_getteximage();
    if (!f)
        return;
    GLenum query_target = (target == GL_TEXTURE_CUBE_MAP) ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target;
    GLuint prev;
    tex_begin(texture, target, &prev);
    f(query_target, level, format, type, pixels);
    tex_end(target, prev);
}

void glGetTextureSubImage(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
                          GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type,
                          GLsizei bufSize, void *pixels) {
    PFNGLGETTEXTURESUBIMAGEPROC nf = nk_native_glGetTextureSubImage();
    if (nf) {
        nf(texture, level, xoffset, yoffset, zoffset, width, height, depth, format, type, bufSize,
           pixels);
        return;
    }
    if (width <= 0 || height <= 0 || depth <= 0 || !pixels)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    if (target == GL_TEXTURE_CUBE_MAP || target == GL_TEXTURE_CUBE_MAP_ARRAY) {
        nk_log("glGetTextureSubImage: cube map targets are not implemented");
        return;
    }
    size_t bpp = 4;
    format_type_size(format, type, &bpp);
    size_t row_bytes = (size_t)width * bpp;
    size_t need = row_bytes * (size_t)height * (size_t)depth;
    if (bufSize >= 0 && (size_t)bufSize < need) {
        nk_log("glGetTextureSubImage: bufSize %d < required %zu", (int)bufSize, need);
        return;
    }
    GLint fw = 0, fh = 0, fd = 1;
    glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_WIDTH, &fw);
    glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_HEIGHT, &fh);
    glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_DEPTH, &fd);
    if (fw <= 0)
        fw = xoffset + width;
    if (fh <= 0)
        fh = (target == GL_TEXTURE_1D || target == GL_TEXTURE_1D_ARRAY) ? 1 : yoffset + height;
    if (fd <= 0)
        fd = 1;
    if (xoffset < 0 || yoffset < 0 || zoffset < 0 || xoffset + width > fw ||
        yoffset + height > fh || zoffset + depth > fd) {
        nk_log("glGetTextureSubImage: region out of bounds");
        return;
    }
    size_t full_bytes = (size_t)fw * (size_t)fh * (size_t)fd * bpp;
    unsigned char *full = (unsigned char *)malloc(full_bytes);
    if (!full)
        return;
    memset(full, 0, full_bytes);

    typedef void (*PFN_pixelstorei)(GLenum, GLint);
    PFN_pixelstorei ps = (PFN_pixelstorei)nk_real_proc("glPixelStorei");
    NK_GETINTEGERVPROC gi = p_geti();
    GLint old_align = 4;
    if (gi)
        gi(GL_PACK_ALIGNMENT, &old_align);
    if (ps)
        ps(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(texture, level, format, type, (GLsizei)full_bytes, full);
    if (ps)
        ps(GL_PACK_ALIGNMENT, old_align);

    unsigned char *dst = (unsigned char *)pixels;
    for (GLsizei z = 0; z < depth; z++) {
        const unsigned char *layer =
            full + ((size_t)(zoffset + z) * (size_t)fh * (size_t)fw * bpp);
        for (GLsizei y = 0; y < height; y++) {
            const unsigned char *row =
                layer + ((size_t)(yoffset + y) * (size_t)fw + (size_t)xoffset) * bpp;
            memcpy(dst, row, row_bytes);
            dst += row_bytes;
        }
    }
    free(full);
}

/* GL 4.3 glCopyImageSubData: CPU read-back + upload for 2D/3D/array RGBA8-like targets. */
void glCopyImageSubData(GLuint srcName, GLenum srcTarget, GLint srcLevel, GLint srcX, GLint srcY,
                        GLint srcZ, GLuint dstName, GLenum dstTarget, GLint dstLevel, GLint dstX,
                        GLint dstY, GLint dstZ, GLsizei srcWidth, GLsizei srcHeight,
                        GLsizei srcDepth) {
    PFNGLCOPYIMAGESUBDATAPROC nf = nk_native_glCopyImageSubData();
    if (nf) {
        nf(srcName, srcTarget, srcLevel, srcX, srcY, srcZ, dstName, dstTarget, dstLevel, dstX,
           dstY, dstZ, srcWidth, srcHeight, srcDepth);
        return;
    }
    (void)srcTarget;
    (void)dstTarget;
    if (srcWidth <= 0 || srcHeight <= 0 || srcDepth <= 0)
        return;
    GLint ifmt = 0;
    glGetTextureLevelParameteriv(srcName, srcLevel, GL_TEXTURE_INTERNAL_FORMAT, &ifmt);
    GLenum format = GL_RGBA, type = GL_UNSIGNED_BYTE;
    switch (ifmt) {
    case GL_RGBA8:
    case GL_SRGB8_ALPHA8:
    case GL_RGBA:
        format = GL_RGBA;
        type = GL_UNSIGNED_BYTE;
        break;
    case GL_RGBA32F:
        format = GL_RGBA;
        type = GL_FLOAT;
        break;
    case GL_RGBA16F:
        format = GL_RGBA;
        type = GL_HALF_FLOAT;
        break;
    default:
        nk_log("glCopyImageSubData: unsupported source internal format 0x%x", ifmt);
        return;
    }
    size_t bpp = 4;
    format_type_size(format, type, &bpp);
    size_t bytes = (size_t)srcWidth * (size_t)srcHeight * (size_t)srcDepth * bpp;
    unsigned char *tmp = (unsigned char *)malloc(bytes);
    if (!tmp)
        return;
    glGetTextureSubImage(srcName, srcLevel, srcX, srcY, srcZ, srcWidth, srcHeight, srcDepth, format,
                         type, (GLsizei)bytes, tmp);
    GLenum dst_target = tex_target_of(dstName, GL_TEXTURE_2D);
    if (dst_target == GL_TEXTURE_3D || dst_target == GL_TEXTURE_2D_ARRAY ||
        dst_target == GL_TEXTURE_CUBE_MAP_ARRAY)
        glTextureSubImage3D(dstName, dstLevel, dstX, dstY, dstZ, srcWidth, srcHeight, srcDepth,
                            format, type, tmp);
    else if (dst_target == GL_TEXTURE_CUBE_MAP) {
        if (srcDepth != 1 || dstZ < 0 || dstZ >= 6)
            nk_log("glCopyImageSubData: cube map destination requires depth 1 and face 0..5");
        else {
            PFNGLTEXSUBIMAGE2DPROC f2 = p_texsubimage2d();
            if (f2) {
                GLuint prev;
                tex_begin(dstName, GL_TEXTURE_CUBE_MAP, &prev);
                f2(GL_TEXTURE_CUBE_MAP_POSITIVE_X + dstZ, dstLevel, dstX, dstY, srcWidth, srcHeight,
                   format, type, tmp);
                tex_end(GL_TEXTURE_CUBE_MAP, prev);
            }
        }
    } else
        glTextureSubImage2D(dstName, dstLevel, dstX, dstY, srcWidth, srcHeight, format, type, tmp);
    free(tmp);
}

void glBindTextures(GLuint first, GLsizei count, const GLuint *textures) {
    PFNGLBINDTEXTURESPROC nf = nk_native_glBindTextures();
    if (nf) {
        nf(first, count, textures);
        for (GLsizei i = 0; i < count; i++) {
            GLuint unit = first + (GLuint)i;
            if (unit < 128)
                g_unit_tex[unit] = textures ? textures[i] : 0;
        }
        return;
    }
    for (GLsizei i = 0; i < count; i++)
        glBindTextureUnit(first + (GLuint)i, textures ? textures[i] : 0);
}

void glBindImageTextures(GLuint first, GLsizei count, const GLuint *textures) {
    (void)first;
    (void)count;
    (void)textures;
    nk_log("NekoRender: glBindImageTextures is not supported on GL 3.3");
}

void glBindTextureUnit(GLuint unit, GLuint texture) {
    PFNGLBINDTEXTUREUNITPROC nf = nk_native_glBindTextureUnit();
    if (nf) {
        nf(unit, texture);
        if (unit < 128)
            g_unit_tex[unit] = texture;
        return;
    }
    PFNGLBINDTEXTUREPROC b = p_bindtex();
    PFNGLACTIVETEXTUREPROC a = p_activetex();
    if (!b || !a)
        return;
    GLint prev_unit = 0;
    NK_GETINTEGERVPROC g = p_geti();
    if (g)
        g(GL_ACTIVE_TEXTURE, &prev_unit);
    a(GL_TEXTURE0 + unit);
    if (texture != 0) {
        GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
        b(target, texture);
        if (unit < 128)
            g_unit_tex[unit] = texture;
    } else {
        GLuint old = unit < 128 ? g_unit_tex[unit] : 0;
        GLenum target = old ? tex_target_of(old, GL_TEXTURE_2D) : GL_TEXTURE_2D;
        b(target, 0);
        if (unit < 128)
            g_unit_tex[unit] = 0;
    }
    if (g && prev_unit > 0)
        a((GLenum)prev_unit);
}

static int format_type_size(GLenum format, GLenum type, size_t *bpp) {
    int components = 4;
    switch (format) {
    case GL_RED:
    case GL_RED_INTEGER:
    case GL_DEPTH_COMPONENT:
        components = 1;
        break;
    case GL_RG:
    case GL_RG_INTEGER:
        components = 2;
        break;
    case GL_RGB:
    case GL_RGB_INTEGER:
    case GL_BGR:
    case GL_BGR_INTEGER:
        components = 3;
        break;
    case GL_DEPTH_STENCIL:
        components = 4;
        break;
    default:
        components = 4;
        break;
    }
    int ts = 1;
    switch (type) {
    case GL_UNSIGNED_BYTE:
    case GL_BYTE:
        ts = 1;
        break;
    case GL_UNSIGNED_SHORT:
    case GL_SHORT:
    case GL_HALF_FLOAT:
        ts = 2;
        break;
    case GL_UNSIGNED_INT:
    case GL_INT:
    case GL_FLOAT:
        ts = 4;
        break;
    case GL_UNSIGNED_INT_24_8:
        ts = 4;
        components = 1;
        break;
    default:
        ts = 4;
        break;
    }
    *bpp = (size_t)components * (size_t)ts;
    return 1;
}

static void clear_image_tmp(GLuint texture, GLint level, GLenum target, GLint w, GLint h, GLint d,
                            GLenum format, GLenum type, const void *data) {
    size_t bpp = 4;
    format_type_size(format, type, &bpp);
    size_t total = (size_t)w * (size_t)h * (size_t)d * bpp;
    unsigned char *tmp = (unsigned char *)malloc(total);
    if (!tmp)
        return;
    if (data) {
        const unsigned char *src = (const unsigned char *)data;
        for (size_t i = 0; i < (size_t)w * (size_t)h * (size_t)d; i++)
            memcpy(tmp + i * bpp, src, bpp);
    } else {
        memset(tmp, 0, total);
    }
    if (target == GL_TEXTURE_3D || target == GL_TEXTURE_2D_ARRAY ||
        target == GL_TEXTURE_CUBE_MAP_ARRAY)
        glTextureSubImage3D(texture, level, 0, 0, 0, w, h, d, format, type, tmp);
    else
        glTextureSubImage2D(texture, level, 0, 0, w, h, format, type, tmp);
    free(tmp);
}

void glClearTexImage(GLuint texture, GLint level, GLenum format, GLenum type, const void *data) {
    PFNGLCLEARTEXIMAGEPROC nf = nk_native_glClearTexImage();
    if (nf) {
        nf(texture, level, format, type, data);
        return;
    }
    GLint w = 0, h = 0, d = 1;
    glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_WIDTH, &w);
    glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_HEIGHT, &h);
    glGetTextureLevelParameteriv(texture, level, GL_TEXTURE_DEPTH, &d);
    if (w <= 0 || h <= 0)
        return;
    if (d <= 0)
        d = 1;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    clear_image_tmp(texture, level, target, w, h, d, format, type, data);
}

void glClearTexSubImage(GLuint texture, GLint level, GLint xoffset, GLint yoffset, GLint zoffset,
                        GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type,
                        const void *data) {
    PFNGLCLEARTEXSUBIMAGEPROC nf = nk_native_glClearTexSubImage();
    if (nf) {
        nf(texture, level, xoffset, yoffset, zoffset, width, height, depth, format, type, data);
        return;
    }
    if (width <= 0 || height <= 0 || depth <= 0)
        return;
    GLenum target = tex_target_of(texture, GL_TEXTURE_2D);
    size_t bpp = 4;
    format_type_size(format, type, &bpp);
    size_t total = (size_t)width * (size_t)height * (size_t)depth * bpp;
    unsigned char *tmp = (unsigned char *)malloc(total);
    if (!tmp)
        return;
    if (data) {
        const unsigned char *src = (const unsigned char *)data;
        for (size_t i = 0; i < (size_t)width * (size_t)height * (size_t)depth; i++)
            memcpy(tmp + i * bpp, src, bpp);
    } else {
        memset(tmp, 0, total);
    }
    if (target == GL_TEXTURE_3D || target == GL_TEXTURE_2D_ARRAY ||
        target == GL_TEXTURE_CUBE_MAP_ARRAY)
        glTextureSubImage3D(texture, level, xoffset, yoffset, zoffset, width, height, depth, format,
                            type, tmp);
    else
        glTextureSubImage2D(texture, level, xoffset, yoffset, width, height, format, type, tmp);
    free(tmp);
}

/* ------------------------------------------------------------------ */
/* VAO DSA (emulated with classic glVertexAttribPointer)              */
/* ------------------------------------------------------------------ */

#define NK_MAX_VAOS 256
#define NK_MAX_ATTRIBS 16

typedef struct NkAttr {
    GLint size;
    GLenum type;
    GLboolean normalized;
    GLuint reloffset;
    GLuint binding;
    GLboolean is_integer;
    GLboolean enabled;
    GLint divisor;
    GLboolean valid;
} NkAttr;

typedef struct NkBinding {
    GLuint buffer;
    GLintptr offset;
    GLsizei stride;
    GLboolean valid;
} NkBinding;

typedef struct NkVAOState {
    GLuint vao;
    NkAttr attr[NK_MAX_ATTRIBS];
    NkBinding binding[NK_MAX_ATTRIBS];
    struct NkVAOState *next;
} NkVAOState;

static NkVAOState *g_vaos = NULL;

static NkVAOState *vao_state(GLuint vao, int create) {
    for (NkVAOState *s = g_vaos; s; s = s->next)
        if (s->vao == vao)
            return s;
    if (!create)
        return NULL;
    if (vao == 0)
        return NULL;
    NkVAOState *s = (NkVAOState *)calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->vao = vao;
    for (int i = 0; i < NK_MAX_ATTRIBS; i++) {
        s->attr[i].binding = (GLuint)i;
        s->attr[i].divisor = 0;
    }
    s->next = g_vaos;
    g_vaos = s;
    return s;
}

static void vao_remove(GLuint vao) {
    NkVAOState **pp = &g_vaos;
    while (*pp) {
        if ((*pp)->vao == vao) {
            NkVAOState *dead = *pp;
            *pp = dead->next;
            free(dead);
            return;
        }
        pp = &(*pp)->next;
    }
}

static PFNGLBINDVERTEXARRAYPROC p_bindvao(void) {
    static PFNGLBINDVERTEXARRAYPROC p;
    if (!p)
        p = (PFNGLBINDVERTEXARRAYPROC)nk_real_proc("glBindVertexArray");
    return p;
}
static PFNGLGENVERTEXARRAYSPROC p_genvao(void) {
    static PFNGLGENVERTEXARRAYSPROC p;
    if (!p)
        p = (PFNGLGENVERTEXARRAYSPROC)nk_real_proc("glGenVertexArrays");
    return p;
}
static PFNGLDELETEVERTEXARRAYSPROC p_delvao(void) {
    static PFNGLDELETEVERTEXARRAYSPROC p;
    if (!p)
        p = (PFNGLDELETEVERTEXARRAYSPROC)nk_real_proc("glDeleteVertexArrays");
    return p;
}

typedef struct VaoBind {
    GLuint prev;
} VaoBind;

static void vao_begin(GLuint vao, VaoBind *b) {
    b->prev = save_bind(GL_VERTEX_ARRAY_BINDING);
    PFNGLBINDVERTEXARRAYPROC f = p_bindvao();
    if (f && b->prev != vao)
        f(vao);
}
static void vao_end(VaoBind *b) {
    PFNGLBINDVERTEXARRAYPROC f = p_bindvao();
    if (f)
        f(b->prev);
}

static void vao_apply_attr(NkVAOState *s, GLuint index) {
    if (!s || index >= NK_MAX_ATTRIBS)
        return;
    NkAttr *a = &s->attr[index];
    if (!a->valid)
        return;
    GLuint bi = a->binding;
    if (bi >= NK_MAX_ATTRIBS || !s->binding[bi].valid)
        return;
    NkBinding *bd = &s->binding[bi];
    VaoBind vb;
    vao_begin(s->vao, &vb);
    GLuint prev_buf;
    buf_begin(GL_ARRAY_BUFFER, bd->buffer, &prev_buf);
    const void *ptr = (const void *)(uintptr_t)((char *)NULL + bd->offset + (GLintptr)a->reloffset);
    if (a->is_integer) {
        PFNGLVERTEXATTRIBIPOINTERPROC f =
            (PFNGLVERTEXATTRIBIPOINTERPROC)nk_real_proc("glVertexAttribIPointer");
        if (f)
            f(index, a->size, a->type, bd->stride, ptr);
    } else {
        PFNGLVERTEXATTRIBPOINTERPROC f =
            (PFNGLVERTEXATTRIBPOINTERPROC)nk_real_proc("glVertexAttribPointer");
        if (f)
            f(index, a->size, a->type, a->normalized, bd->stride, ptr);
    }
    buf_end(GL_ARRAY_BUFFER, prev_buf);
    PFNGLVERTEXATTRIBDIVISORPROC fd =
        (PFNGLVERTEXATTRIBDIVISORPROC)nk_real_proc("glVertexAttribDivisor");
    if (fd && a->divisor)
        fd(index, (GLuint)a->divisor);
    vao_end(&vb);
}

void glCreateVertexArrays(GLsizei n, GLuint *arrays) {
    PFNGLCREATEVERTEXARRAYSPROC nf = nk_native_glCreateVertexArrays();
    if (nf) {
        nf(n, arrays);
        return;
    }
    PFNGLGENVERTEXARRAYSPROC f = p_genvao();
    if (f)
        f(n, arrays);
}

void glDeleteVertexArrays(GLsizei n, const GLuint *arrays) {
    for (GLsizei i = 0; i < n; i++) {
        if (arrays)
            vao_remove(arrays[i]);
    }
    PFNGLDELETEVERTEXARRAYSPROC nf = nk_native_glDeleteVertexArrays();
    if (!nf)
        nf = p_delvao();
    if (nf)
        nf(n, arrays);
}

void glVertexArrayAttribFormat(GLuint vaobj, GLuint attribindex, GLint size, GLenum type,
                               GLboolean normalized, GLuint relativeoffset) {
    PFNGLVERTEXARRAYATTRIBFORMATPROC nf = nk_native_glVertexArrayAttribFormat();
    if (nf) {
        nf(vaobj, attribindex, size, type, normalized, relativeoffset);
        return;
    }
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || attribindex >= NK_MAX_ATTRIBS)
        return;
    NkAttr *a = &s->attr[attribindex];
    a->size = size;
    a->type = type;
    a->normalized = normalized;
    a->reloffset = relativeoffset;
    a->is_integer = GL_FALSE;
    a->valid = GL_TRUE;
    vao_apply_attr(s, attribindex);
}

void glVertexArrayAttribIFormat(GLuint vaobj, GLuint attribindex, GLint size, GLenum type,
                                GLuint relativeoffset) {
    PFNGLVERTEXARRAYATTRIBIFORMATPROC nf = nk_native_glVertexArrayAttribIFormat();
    if (nf) {
        nf(vaobj, attribindex, size, type, relativeoffset);
        return;
    }
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || attribindex >= NK_MAX_ATTRIBS)
        return;
    NkAttr *a = &s->attr[attribindex];
    a->size = size;
    a->type = type;
    a->normalized = GL_FALSE;
    a->reloffset = relativeoffset;
    a->is_integer = GL_TRUE;
    a->valid = GL_TRUE;
    vao_apply_attr(s, attribindex);
}

void glVertexArrayAttribLFormat(GLuint vaobj, GLuint attribindex, GLint size, GLenum type,
                                GLuint relativeoffset) {
    PFNGLVERTEXARRAYATTRIBLFORMATPROC nf = nk_native_glVertexArrayAttribLFormat();
    if (nf) {
        nf(vaobj, attribindex, size, type, relativeoffset);
        return;
    }
    /* 64-bit attributes need GL 4.1; emulate with the double pointer path. */
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || attribindex >= NK_MAX_ATTRIBS)
        return;
    NkAttr *a = &s->attr[attribindex];
    a->size = size;
    a->type = type;
    a->normalized = GL_FALSE;
    a->reloffset = relativeoffset;
    a->is_integer = GL_FALSE;
    a->valid = GL_TRUE;
    GLuint bi = a->binding;
    if (bi < NK_MAX_ATTRIBS && s->binding[bi].valid) {
        NkBinding *bd = &s->binding[bi];
        VaoBind vb;
        vao_begin(s->vao, &vb);
        GLuint prev_buf;
        buf_begin(GL_ARRAY_BUFFER, bd->buffer, &prev_buf);
        const void *ptr =
            (const void *)(uintptr_t)((char *)NULL + bd->offset + (GLintptr)a->reloffset);
        typedef void (*PFN_lptr)(GLuint, GLint, GLenum, GLsizei, const void *);
        PFN_lptr f = (PFN_lptr)nk_real_proc("glVertexAttribLPointer");
        if (f)
            f(attribindex, size, type, bd->stride, ptr);
        buf_end(GL_ARRAY_BUFFER, prev_buf);
        vao_end(&vb);
    }
}

void glVertexArrayAttribBinding(GLuint vaobj, GLuint attribindex, GLuint bindingindex) {
    PFNGLVERTEXARRAYATTRIBBINDINGPROC nf = nk_native_glVertexArrayAttribBinding();
    if (nf) {
        nf(vaobj, attribindex, bindingindex);
        return;
    }
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || attribindex >= NK_MAX_ATTRIBS)
        return;
    s->attr[attribindex].binding = bindingindex;
    vao_apply_attr(s, attribindex);
}

void glVertexArrayAttribDivisor(GLuint vaobj, GLuint attribindex, GLuint divisor) {
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || attribindex >= NK_MAX_ATTRIBS)
        return;
    s->attr[attribindex].divisor = (GLint)divisor;
    VaoBind vb;
    vao_begin(s->vao, &vb);
    PFNGLVERTEXATTRIBDIVISORPROC f =
        (PFNGLVERTEXATTRIBDIVISORPROC)nk_real_proc("glVertexAttribDivisor");
    if (f)
        f(attribindex, divisor);
    vao_end(&vb);
}

void glVertexArrayBindingDivisor(GLuint vaobj, GLuint bindingindex, GLuint divisor) {
    PFNGLVERTEXARRAYBINDINGDIVISORPROC nf = nk_native_glVertexArrayBindingDivisor();
    if (nf) {
        nf(vaobj, bindingindex, divisor);
        return;
    }
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || bindingindex >= NK_MAX_ATTRIBS)
        return;
    for (int i = 0; i < NK_MAX_ATTRIBS; i++) {
        if (s->attr[i].valid && s->attr[i].binding == bindingindex) {
            s->attr[i].divisor = (GLint)divisor;
            VaoBind vb;
            vao_begin(s->vao, &vb);
            PFNGLVERTEXATTRIBDIVISORPROC f =
                (PFNGLVERTEXATTRIBDIVISORPROC)nk_real_proc("glVertexAttribDivisor");
            if (f)
                f((GLuint)i, divisor);
            vao_end(&vb);
        }
    }
}

void glVertexArrayVertexBuffer(GLuint vaobj, GLuint bindingindex, GLuint buffer, GLintptr offset,
                               GLsizei stride) {
    PFNGLVERTEXARRAYVERTEXBUFFERPROC nf = nk_native_glVertexArrayVertexBuffer();
    if (nf) {
        nf(vaobj, bindingindex, buffer, offset, stride);
        return;
    }
    NkVAOState *s = vao_state(vaobj, 1);
    if (!s || bindingindex >= NK_MAX_ATTRIBS)
        return;
    NkBinding *bd = &s->binding[bindingindex];
    bd->buffer = buffer;
    bd->offset = offset;
    bd->stride = stride;
    bd->valid = GL_TRUE;
    for (int i = 0; i < NK_MAX_ATTRIBS; i++) {
        if (s->attr[i].valid && s->attr[i].binding == bindingindex)
            vao_apply_attr(s, (GLuint)i);
    }
}

void glVertexArrayVertexBuffers(GLuint vaobj, GLuint first, GLsizei count, const GLuint *buffers,
                                const GLintptr *offsets, const GLsizei *strides) {
    PFNGLVERTEXARRAYVERTEXBUFFERSPROC nf = nk_native_glVertexArrayVertexBuffers();
    if (nf) {
        nf(vaobj, first, count, buffers, offsets, strides);
        return;
    }
    for (GLsizei i = 0; i < count; i++) {
        GLuint buf = buffers ? buffers[i] : 0;
        GLintptr off = offsets ? offsets[i] : 0;
        GLsizei stride = strides ? strides[i] : 0;
        glVertexArrayVertexBuffer(vaobj, first + (GLuint)i, buf, off, stride);
    }
}

void glVertexArrayElementBuffer(GLuint vaobj, GLuint buffer) {
    PFNGLVERTEXARRAYELEMENTBUFFERPROC nf = nk_native_glVertexArrayElementBuffer();
    if (nf) {
        nf(vaobj, buffer);
        return;
    }
    VaoBind vb;
    vao_begin(vaobj, &vb);
    PFNGLBINDBUFFERPROC f = p_bindbuf();
    if (f)
        f(GL_ELEMENT_ARRAY_BUFFER, buffer);
    vao_end(&vb);
}

void glEnableVertexArrayAttrib(GLuint vaobj, GLuint index) {
    PFNGLENABLEVERTEXARRAYATTRIBPROC nf = nk_native_glEnableVertexArrayAttrib();
    if (nf) {
        nf(vaobj, index);
        return;
    }
    VaoBind vb;
    vao_begin(vaobj, &vb);
    PFNGLENABLEVERTEXATTRIBARRAYPROC f =
        (PFNGLENABLEVERTEXATTRIBARRAYPROC)nk_real_proc("glEnableVertexAttribArray");
    if (f)
        f(index);
    vao_end(&vb);
    NkVAOState *s = vao_state(vaobj, 1);
    if (s && index < NK_MAX_ATTRIBS)
        s->attr[index].enabled = GL_TRUE;
}

void glDisableVertexArrayAttrib(GLuint vaobj, GLuint index) {
    PFNGLDISABLEVERTEXARRAYATTRIBPROC nf = nk_native_glDisableVertexArrayAttrib();
    if (nf) {
        nf(vaobj, index);
        return;
    }
    VaoBind vb;
    vao_begin(vaobj, &vb);
    PFNGLDISABLEVERTEXATTRIBARRAYPROC f =
        (PFNGLDISABLEVERTEXATTRIBARRAYPROC)nk_real_proc("glDisableVertexAttribArray");
    if (f)
        f(index);
    vao_end(&vb);
    NkVAOState *s = vao_state(vaobj, 1);
    if (s && index < NK_MAX_ATTRIBS)
        s->attr[index].enabled = GL_FALSE;
}

/* ------------------------------------------------------------------ */
/* framebuffer DSA                                                    */
/* ------------------------------------------------------------------ */

typedef struct FbSaved {
    GLuint draw, read;
} FbSaved;

static void fb_begin(GLuint fb, FbSaved *s) {
    s->draw = save_bind(GL_DRAW_FRAMEBUFFER_BINDING);
    s->read = save_bind(GL_READ_FRAMEBUFFER_BINDING);
    PFNGLBINDFRAMEBUFFERPROC f = (PFNGLBINDFRAMEBUFFERPROC)nk_real_proc("glBindFramebuffer");
    if (f) {
        f(GL_DRAW_FRAMEBUFFER, fb);
        f(GL_READ_FRAMEBUFFER, fb);
    }
}

static void fb_end(FbSaved *s) {
    PFNGLBINDFRAMEBUFFERPROC f = (PFNGLBINDFRAMEBUFFERPROC)nk_real_proc("glBindFramebuffer");
    if (f) {
        f(GL_DRAW_FRAMEBUFFER, s->draw);
        f(GL_READ_FRAMEBUFFER, s->read);
    }
}

/* Shadow state for GL_FRAMEBUFFER_DEFAULT_* when the driver lacks
   GL_ARB_framebuffer_no_attachments (GL 4.3). Values round-trip through
   glNamedFramebufferParameteri/glGetNamedFramebufferParameteriv; rendering
   to an attachment-less framebuffer still requires real driver support. */
#define NK_MAX_FB_PARAM_STATES 64
typedef struct {
    GLuint name;
    GLint width, height, layers, samples;
    GLboolean fixed_sample_locations;
    int used;
} NkFbParamState;
static NkFbParamState g_fb_params[NK_MAX_FB_PARAM_STATES];

static NkFbParamState *fb_param_lookup(GLuint name, int create) {
    for (int i = 0; i < NK_MAX_FB_PARAM_STATES; i++) {
        if (g_fb_params[i].used && g_fb_params[i].name == name)
            return &g_fb_params[i];
    }
    if (!create)
        return NULL;
    for (int i = 0; i < NK_MAX_FB_PARAM_STATES; i++) {
        if (!g_fb_params[i].used) {
            memset(&g_fb_params[i], 0, sizeof(g_fb_params[i]));
            g_fb_params[i].used = 1;
            g_fb_params[i].name = name;
            g_fb_params[i].fixed_sample_locations = GL_FALSE;
            return &g_fb_params[i];
        }
    }
    return NULL;
}

static void fb_param_forget(GLuint name) {
    NkFbParamState *s = fb_param_lookup(name, 0);
    if (s)
        s->used = 0;
}

static int fb_param_is_default_pname(GLenum pname) {
    return pname == GL_FRAMEBUFFER_DEFAULT_WIDTH || pname == GL_FRAMEBUFFER_DEFAULT_HEIGHT ||
           pname == GL_FRAMEBUFFER_DEFAULT_LAYERS || pname == GL_FRAMEBUFFER_DEFAULT_SAMPLES ||
           pname == GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS;
}

static int nk_native_fb_no_attachments(void) {
    static int cached = -1;
    if (cached >= 0)
        return cached;
    cached = 0;
    typedef void (*PFN_giv)(GLenum, GLint *);
    typedef const GLubyte *(*PFN_gsi)(GLenum, GLuint);
    PFN_giv giv = (PFN_giv)nk_real_proc("glGetIntegerv");
    PFN_gsi gsi = (PFN_gsi)nk_real_proc("glGetStringi");
    if (!giv)
        return cached;
    GLint major = 0, minor = 0;
    giv(GL_MAJOR_VERSION, &major);
    giv(GL_MINOR_VERSION, &minor);
    if (major > 4 || (major == 4 && minor >= 3)) {
        cached = 1;
        return cached;
    }
    if (gsi) {
        GLint n = 0;
        giv(GL_NUM_EXTENSIONS, &n);
        for (GLint i = 0; i < n; i++) {
            const char *e = (const char *)gsi(GL_EXTENSIONS, (GLuint)i);
            if (e && !strcmp(e, "GL_ARB_framebuffer_no_attachments")) {
                cached = 1;
                break;
            }
        }
    }
    return cached;
}

void glCreateFramebuffers(GLsizei n, GLuint *framebuffers) {
    PFNGLCREATEFRAMEBUFFERSPROC nf = nk_native_glCreateFramebuffers();
    if (nf) {
        nf(n, framebuffers);
    } else {
        PFNGLGENFRAMEBUFFERSPROC f =
            (PFNGLGENFRAMEBUFFERSPROC)nk_real_proc("glGenFramebuffers");
        if (!f)
            return;
        f(n, framebuffers);
    }
    for (GLsizei i = 0; i < n; i++)
        fb_param_forget(framebuffers[i]);
}

void glNamedFramebufferTexture(GLuint framebuffer, GLenum attachment, GLuint texture, GLint level) {
    PFNGLNAMEDFRAMEBUFFERTEXTUREPROC nf = nk_native_glNamedFramebufferTexture();
    if (nf) {
        nf(framebuffer, attachment, texture, level);
        return;
    }
    PFNGLFRAMEBUFFERTEXTURE2DPROC f =
        (PFNGLFRAMEBUFFERTEXTURE2DPROC)nk_real_proc("glFramebufferTexture2D");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, texture, level);
    fb_end(&s);
}

void glNamedFramebufferTextureLayer(GLuint framebuffer, GLenum attachment, GLuint texture,
                                    GLint level, GLint layer) {
    PFNGLNAMEDFRAMEBUFFERTEXTURELAYERPROC nf = nk_native_glNamedFramebufferTextureLayer();
    if (nf) {
        nf(framebuffer, attachment, texture, level, layer);
        return;
    }
    PFNGLFRAMEBUFFERTEXTURELAYERPROC f =
        (PFNGLFRAMEBUFFERTEXTURELAYERPROC)nk_real_proc("glFramebufferTextureLayer");
    if (!f) {
        nk_log("glFramebufferTextureLayer unavailable");
        return;
    }
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(GL_FRAMEBUFFER, attachment, texture, level, layer);
    fb_end(&s);
}

void glNamedFramebufferRenderbuffer(GLuint framebuffer, GLenum attachment, GLenum renderbuffertarget,
                                    GLuint renderbuffer) {
    PFNGLNAMEDFRAMEBUFFERRENDERBUFFERPROC nf = nk_native_glNamedFramebufferRenderbuffer();
    if (nf) {
        nf(framebuffer, attachment, renderbuffertarget, renderbuffer);
        return;
    }
    PFNGLFRAMEBUFFERRENDERBUFFERPROC f =
        (PFNGLFRAMEBUFFERRENDERBUFFERPROC)nk_real_proc("glFramebufferRenderbuffer");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(GL_FRAMEBUFFER, attachment, renderbuffertarget, renderbuffer);
    fb_end(&s);
}

void glNamedFramebufferDrawBuffers(GLuint framebuffer, GLsizei n, const GLenum *bufs) {
    PFNGLNAMEDFRAMEBUFFERDRAWBUFFERSPROC nf = nk_native_glNamedFramebufferDrawBuffers();
    if (nf) {
        nf(framebuffer, n, bufs);
        return;
    }
    PFNGLDRAWBUFFERSPROC f = (PFNGLDRAWBUFFERSPROC)nk_real_proc("glDrawBuffers");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    if (framebuffer == 0) {
        /* Default framebuffer: GL_BACK/NONE handling via glDrawBuffers. */
        f(n, bufs);
    } else {
        f(n, bufs);
    }
    fb_end(&s);
}

void glNamedFramebufferReadBuffer(GLuint framebuffer, GLenum src) {
    PFNGLNAMEDFRAMEBUFFERREADBUFFERPROC nf = nk_native_glNamedFramebufferReadBuffer();
    if (nf) {
        nf(framebuffer, src);
        return;
    }
    PFNGLREADBUFFERPROC f = (PFNGLREADBUFFERPROC)nk_real_proc("glReadBuffer");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(src);
    fb_end(&s);
}

void glNamedFramebufferDrawBuffer(GLuint framebuffer, GLenum buf) {
    PFNGLNAMEDFRAMEBUFFERDRAWBUFFERPROC nf = nk_native_glNamedFramebufferDrawBuffer();
    if (nf) {
        nf(framebuffer, buf);
        return;
    }
    PFNGLDRAWBUFFERPROC f = (PFNGLDRAWBUFFERPROC)nk_real_proc("glDrawBuffer");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(buf);
    fb_end(&s);
}

GLenum glCheckNamedFramebufferStatus(GLuint framebuffer, GLenum target) {
    PFNGLCHECKNAMEDFRAMEBUFFERSTATUSPROC nf = nk_native_glCheckNamedFramebufferStatus();
    if (nf)
        return nf(framebuffer, target);
    PFNGLCHECKFRAMEBUFFERSTATUSPROC f =
        (PFNGLCHECKFRAMEBUFFERSTATUSPROC)nk_real_proc("glCheckFramebufferStatus");
    if (!f)
        return GL_FRAMEBUFFER_UNSUPPORTED;
    FbSaved s;
    fb_begin(framebuffer, &s);
    /* Use the compatible target for the currently bound framebuffer. */
    GLenum t = target;
    if (framebuffer == 0)
        t = GL_FRAMEBUFFER;
    GLenum r = f(t);
    fb_end(&s);
    return r;
}

void glNamedFramebufferParameteri(GLuint framebuffer, GLenum pname, GLint param) {
    if (fb_param_is_default_pname(pname) && !nk_native_fb_no_attachments()) {
        NkFbParamState *st = fb_param_lookup(framebuffer, 1);
        if (!st)
            return;
        switch (pname) {
        case GL_FRAMEBUFFER_DEFAULT_WIDTH: st->width = param; break;
        case GL_FRAMEBUFFER_DEFAULT_HEIGHT: st->height = param; break;
        case GL_FRAMEBUFFER_DEFAULT_LAYERS: st->layers = param; break;
        case GL_FRAMEBUFFER_DEFAULT_SAMPLES: st->samples = param; break;
        case GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS:
            st->fixed_sample_locations = param ? GL_TRUE : GL_FALSE;
            break;
        default: break;
        }
        return;
    }
    PFNGLNAMEDFRAMEBUFFERPARAMETERIPROC nf = nk_native_glNamedFramebufferParameteri();
    if (nf) {
        nf(framebuffer, pname, param);
        return;
    }
    typedef void (*PFN_fbparam)(GLenum, GLenum, GLint);
    static PFN_fbparam f = NULL;
    if (!f)
        f = (PFN_fbparam)nk_real_proc("glFramebufferParameteri");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(GL_FRAMEBUFFER, pname, param);
    fb_end(&s);
}

static GLuint fb_bound_name(GLenum target) {
    typedef void (*PFN_giv)(GLenum, GLint *);
    PFN_giv giv = (PFN_giv)nk_real_proc("glGetIntegerv");
    GLint fb = 0;
    if (!giv)
        return 0;
    giv(target == GL_READ_FRAMEBUFFER ? GL_READ_FRAMEBUFFER_BINDING : GL_DRAW_FRAMEBUFFER_BINDING, &fb);
    return (GLuint)fb;
}

void glFramebufferParameteri(GLenum target, GLenum pname, GLint param) {
    if (fb_param_is_default_pname(pname) && !nk_native_fb_no_attachments()) {
        glNamedFramebufferParameteri(fb_bound_name(target), pname, param);
        return;
    }
    typedef void (*PFN_fbp)(GLenum, GLenum, GLint);
    static PFN_fbp f = NULL;
    if (!f)
        f = (PFN_fbp)nk_real_proc("glFramebufferParameteri");
    if (f)
        f(target, pname, param);
}

void glGetNamedFramebufferParameteriv(GLuint framebuffer, GLenum pname, GLint *param);

void glGetFramebufferParameteriv(GLenum target, GLenum pname, GLint *param) {
    if (fb_param_is_default_pname(pname) && !nk_native_fb_no_attachments()) {
        glGetNamedFramebufferParameteriv(fb_bound_name(target), pname, param);
        return;
    }
    typedef void (*PFN_getfbparam)(GLenum, GLenum, GLint *);
    static PFN_getfbparam f = NULL;
    if (!f)
        f = (PFN_getfbparam)nk_real_proc("glGetFramebufferParameteriv");
    if (f)
        f(target, pname, param);
}

void glGetNamedFramebufferParameteriv(GLuint framebuffer, GLenum pname, GLint *param) {
    if (fb_param_is_default_pname(pname) && !nk_native_fb_no_attachments()) {
        const NkFbParamState *st = fb_param_lookup(framebuffer, 0);
        if (!param)
            return;
        switch (pname) {
        case GL_FRAMEBUFFER_DEFAULT_WIDTH: *param = st ? st->width : 0; break;
        case GL_FRAMEBUFFER_DEFAULT_HEIGHT: *param = st ? st->height : 0; break;
        case GL_FRAMEBUFFER_DEFAULT_LAYERS: *param = st ? st->layers : 0; break;
        case GL_FRAMEBUFFER_DEFAULT_SAMPLES: *param = st ? st->samples : 0; break;
        case GL_FRAMEBUFFER_DEFAULT_FIXED_SAMPLE_LOCATIONS:
            *param = st ? (GLint)st->fixed_sample_locations : (GLint)GL_FALSE;
            break;
        default: break;
        }
        return;
    }
    PFNGLGETNAMEDFRAMEBUFFERPARAMETERIVPROC nf = nk_native_glGetNamedFramebufferParameteriv();
    if (nf) {
        nf(framebuffer, pname, param);
        return;
    }
    typedef void (*PFN_getfbparam)(GLenum, GLenum, GLint *);
    static PFN_getfbparam f = NULL;
    if (!f)
        f = (PFN_getfbparam)nk_real_proc("glGetFramebufferParameteriv");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(GL_FRAMEBUFFER, pname, param);
    fb_end(&s);
}

void glGetNamedFramebufferAttachmentParameteriv(GLuint framebuffer, GLenum attachment, GLenum pname,
                                                GLint *params) {
    PFNGLGETNAMEDFRAMEBUFFERATTACHMENTPARAMETERIVPROC nf =
        nk_native_glGetNamedFramebufferAttachmentParameteriv();
    if (nf) {
        nf(framebuffer, attachment, pname, params);
        return;
    }
    PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC f =
        (PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC)
            nk_real_proc("glGetFramebufferAttachmentParameteriv");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(GL_FRAMEBUFFER, attachment, pname, params);
    fb_end(&s);
}

void glClearNamedFramebufferfv(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                               const GLfloat *value) {
    PFNGLCLEARNAMEDFRAMEBUFFERFVPROC nf = nk_native_glClearNamedFramebufferfv();
    if (nf) {
        nf(framebuffer, buffer, drawbuffer, value);
        return;
    }
    typedef void (*PFN_cbf)(GLenum, GLint, const GLfloat *);
    static PFN_cbf f = NULL;
    if (!f)
        f = (PFN_cbf)nk_real_proc("glClearBufferfv");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(buffer, drawbuffer, value);
    fb_end(&s);
}

void glClearNamedFramebufferfi(GLuint framebuffer, GLenum buffer, GLint drawbuffer, GLfloat depth,
                               GLint stencil) {
    PFNGLCLEARNAMEDFRAMEBUFFERFIPROC nf = nk_native_glClearNamedFramebufferfi();
    if (nf) {
        nf(framebuffer, buffer, drawbuffer, depth, stencil);
        return;
    }
    typedef void (*PFN_cbfi)(GLenum, GLint, GLfloat, GLint);
    static PFN_cbfi f = NULL;
    if (!f)
        f = (PFN_cbfi)nk_real_proc("glClearBufferfi");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(buffer, drawbuffer, depth, stencil);
    fb_end(&s);
}

void glClearNamedFramebufferiv(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                               const GLint *value) {
    PFNGLCLEARNAMEDFRAMEBUFFERIVPROC nf = nk_native_glClearNamedFramebufferiv();
    if (nf) {
        nf(framebuffer, buffer, drawbuffer, value);
        return;
    }
    typedef void (*PFN_cbiv)(GLenum, GLint, const GLint *);
    static PFN_cbiv f = NULL;
    if (!f)
        f = (PFN_cbiv)nk_real_proc("glClearBufferiv");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(buffer, drawbuffer, value);
    fb_end(&s);
}

void glClearNamedFramebufferuiv(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                                const GLuint *value) {
    PFNGLCLEARNAMEDFRAMEBUFFERUIVPROC nf = nk_native_glClearNamedFramebufferuiv();
    if (nf) {
        nf(framebuffer, buffer, drawbuffer, value);
        return;
    }
    typedef void (*PFN_cbuiv)(GLenum, GLint, const GLuint *);
    static PFN_cbuiv f = NULL;
    if (!f)
        f = (PFN_cbuiv)nk_real_proc("glClearBufferuiv");
    if (!f)
        return;
    FbSaved s;
    fb_begin(framebuffer, &s);
    f(buffer, drawbuffer, value);
    fb_end(&s);
}

void glBlitNamedFramebuffer(GLuint readFramebuffer, GLuint drawFramebuffer, GLint srcX0, GLint srcY0,
                            GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1,
                            GLint dstY1, GLbitfield mask, GLenum filter) {
    PFNGLBLITNAMEDFRAMEBUFFERPROC nf = nk_native_glBlitNamedFramebuffer();
    if (nf) {
        nf(readFramebuffer, drawFramebuffer, srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1,
           dstY1, mask, filter);
        return;
    }
    PFNGLBLITFRAMEBUFFERPROC f =
        (PFNGLBLITFRAMEBUFFERPROC)nk_real_proc("glBlitFramebuffer");
    if (!f)
        return;
    PFNGLBINDFRAMEBUFFERPROC bind =
        (PFNGLBINDFRAMEBUFFERPROC)nk_real_proc("glBindFramebuffer");
    if (!bind)
        return;
    GLuint prev_draw = save_bind(GL_DRAW_FRAMEBUFFER_BINDING);
    GLuint prev_read = save_bind(GL_READ_FRAMEBUFFER_BINDING);
    bind(GL_READ_FRAMEBUFFER, readFramebuffer);
    bind(GL_DRAW_FRAMEBUFFER, drawFramebuffer);
    f(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
    bind(GL_DRAW_FRAMEBUFFER, prev_draw);
    bind(GL_READ_FRAMEBUFFER, prev_read);
}

/* ------------------------------------------------------------------ */
/* sampler DSA                                                        */
/* ------------------------------------------------------------------ */

void glCreateSamplers(GLsizei n, GLuint *samplers) {
    PFNGLCREATESAMPLERSPROC nf = nk_native_glCreateSamplers();
    if (nf) {
        nf(n, samplers);
        return;
    }
    PFNGLGENSAMPLERSPROC f = (PFNGLGENSAMPLERSPROC)nk_real_proc("glGenSamplers");
    if (f)
        f(n, samplers);
}

void glBindSamplers(GLuint first, GLsizei count, const GLuint *samplers) {
    PFNGLBINDSAMPLERSPROC nf = nk_native_glBindSamplers();
    if (nf) {
        nf(first, count, samplers);
        return;
    }
    PFNGLBINDSAMPLERPROC f = (PFNGLBINDSAMPLERPROC)nk_real_proc("glBindSampler");
    if (!f)
        return;
    for (GLsizei i = 0; i < count; i++) {
        GLuint s = samplers ? samplers[i] : 0;
        f(first + (GLuint)i, s);
    }
}

/* ------------------------------------------------------------------ */
/* entry point table for glXGetProcAddress                            */
/* ------------------------------------------------------------------ */

typedef struct DsaEntry {
    const char *name;
    void *fn;
} DsaEntry;

/* ------------------------------------------------------------------ */
/* explicitly unsupported 4.x API entry points                        */
/* ------------------------------------------------------------------ */

static void reject_compute(const char *what) {
    nk_log("NekoRender: %s is not supported on GL 3.3 (compute shaders rejected)", what);
}

void glDispatchCompute(GLuint num_groups_x, GLuint num_groups_y, GLuint num_groups_z) {
    (void)num_groups_x;
    (void)num_groups_y;
    (void)num_groups_z;
    reject_compute("glDispatchCompute");
}

void glDispatchComputeIndirect(GLintptr indirect) {
    (void)indirect;
    reject_compute("glDispatchComputeIndirect");
}

void glMemoryBarrier(GLbitfield barriers) {
    (void)barriers;
    reject_compute("glMemoryBarrier");
}

void glMemoryBarrierByRegion(GLbitfield barriers) {
    (void)barriers;
    reject_compute("glMemoryBarrierByRegion");
}

void glBindImageTexture(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer,
                        GLenum access, GLenum format) {
    (void)unit;
    (void)texture;
    (void)level;
    (void)layered;
    (void)layer;
    (void)access;
    (void)format;
    nk_log("NekoRender: glBindImageTexture is not supported on GL 3.3 (image load/store)");
}

void glShaderStorageBlockBinding(GLuint program, GLuint storageBlockIndex,
                                 GLuint storageBlockBinding) {
    (void)program;
    (void)storageBlockIndex;
    (void)storageBlockBinding;
    nk_log("NekoRender: glShaderStorageBlockBinding is not supported on GL 3.3 (SSBO)");
}

void glTextureView(GLuint texture, GLenum target, GLuint origtexture, GLenum internalformat,
                   GLuint minlevel, GLuint numlevels, GLuint minlayer, GLuint numlayers) {
    PFNGLTEXTUREVIEWPROC nf = nk_native_glTextureView();
    if (nf) {
        nf(texture, target, origtexture, internalformat, minlevel, numlevels, minlayer,
           numlayers);
        return;
    }
    (void)texture;
    (void)target;
    (void)origtexture;
    (void)internalformat;
    (void)minlevel;
    (void)numlevels;
    (void)minlayer;
    (void)numlayers;
    nk_log("NekoRender: glTextureView is not implemented");
}

void glTextureBarrier(void) {
    PFNGLTEXTUREBARRIERPROC nf = nk_native_glTextureBarrier();
    if (nf) {
        nf();
        return;
    }
    /* GL 4.5 helper, no-op on GL 3.3 when the driver lacks it. */
}

void *nk_dsa_proc(const char *name) {
    static const DsaEntry table[] = {
        {"glCreateBuffers", (void *)glCreateBuffers},
        {"glNamedBufferData", (void *)glNamedBufferData},
        {"glNamedBufferStorage", (void *)glNamedBufferStorage},
        {"glNamedBufferSubData", (void *)glNamedBufferSubData},
        {"glGetNamedBufferSubData", (void *)glGetNamedBufferSubData},
        {"glGetNamedBufferParameteriv", (void *)glGetNamedBufferParameteriv},
        {"glGetNamedBufferParameteri64v", (void *)glGetNamedBufferParameteri64v},
        {"glMapNamedBuffer", (void *)glMapNamedBuffer},
        {"glMapNamedBufferRange", (void *)glMapNamedBufferRange},
        {"glUnmapNamedBuffer", (void *)glUnmapNamedBuffer},
        {"glFlushMappedNamedBufferRange", (void *)glFlushMappedNamedBufferRange},
        {"glCopyNamedBufferSubData", (void *)glCopyNamedBufferSubData},
        {"glBufferStorage", (void *)glBufferStorage},
        {"glBindBuffersBase", (void *)glBindBuffersBase},
        {"glBindBuffersRange", (void *)glBindBuffersRange},
        {"glClearBufferData", (void *)glClearBufferData},
        {"glClearBufferSubData", (void *)glClearBufferSubData},

        {"glDeleteTextures", (void *)glDeleteTextures},

        {"glCreateTextures", (void *)glCreateTextures},
        {"glTextureStorage1D", (void *)glTextureStorage1D},
        {"glTextureStorage2D", (void *)glTextureStorage2D},
        {"glTextureStorage2DMultisample", (void *)glTextureStorage2DMultisample},
        {"glTextureStorage3D", (void *)glTextureStorage3D},
        {"glTextureSubImage1D", (void *)glTextureSubImage1D},
        {"glTextureSubImage2D", (void *)glTextureSubImage2D},
        {"glTextureSubImage3D", (void *)glTextureSubImage3D},
        {"glTextureParameteri", (void *)glTextureParameteri},
        {"glTextureParameterf", (void *)glTextureParameterf},
        {"glTextureParameteriv", (void *)glTextureParameteriv},
        {"glTextureParameterfv", (void *)glTextureParameterfv},
        {"glTextureParameterIiv", (void *)glTextureParameterIiv},
        {"glTextureParameterIuiv", (void *)glTextureParameterIuiv},
        {"glGetTextureLevelParameteriv", (void *)glGetTextureLevelParameteriv},
        {"glGetTextureParameteriv", (void *)glGetTextureParameteriv},
        {"glGenerateTextureMipmap", (void *)glGenerateTextureMipmap},
        {"glGetTextureImage", (void *)glGetTextureImage},
        {"glGetTextureSubImage", (void *)glGetTextureSubImage},
        {"glCopyImageSubData", (void *)glCopyImageSubData},
        {"glBindTextureUnit", (void *)glBindTextureUnit},
        {"glBindTextures", (void *)glBindTextures},
        {"glBindImageTextures", (void *)glBindImageTextures},
        {"glClearTexImage", (void *)glClearTexImage},
        {"glClearTexSubImage", (void *)glClearTexSubImage},

        {"glCreateVertexArrays", (void *)glCreateVertexArrays},
        {"glDeleteVertexArrays", (void *)glDeleteVertexArrays},
        {"glVertexArrayAttribFormat", (void *)glVertexArrayAttribFormat},
        {"glVertexArrayAttribIFormat", (void *)glVertexArrayAttribIFormat},
        {"glVertexArrayAttribLFormat", (void *)glVertexArrayAttribLFormat},
        {"glVertexArrayAttribBinding", (void *)glVertexArrayAttribBinding},
        {"glVertexArrayAttribDivisor", (void *)glVertexArrayAttribDivisor},
        {"glVertexArrayBindingDivisor", (void *)glVertexArrayBindingDivisor},
        {"glVertexArrayVertexBuffer", (void *)glVertexArrayVertexBuffer},
        {"glVertexArrayVertexBuffers", (void *)glVertexArrayVertexBuffers},
        {"glVertexArrayElementBuffer", (void *)glVertexArrayElementBuffer},
        {"glEnableVertexArrayAttrib", (void *)glEnableVertexArrayAttrib},
        {"glDisableVertexArrayAttrib", (void *)glDisableVertexArrayAttrib},

        {"glCreateFramebuffers", (void *)glCreateFramebuffers},
        {"glNamedFramebufferTexture", (void *)glNamedFramebufferTexture},
        {"glNamedFramebufferTextureLayer", (void *)glNamedFramebufferTextureLayer},
        {"glNamedFramebufferRenderbuffer", (void *)glNamedFramebufferRenderbuffer},
        {"glNamedFramebufferDrawBuffers", (void *)glNamedFramebufferDrawBuffers},
        {"glNamedFramebufferReadBuffer", (void *)glNamedFramebufferReadBuffer},
        {"glNamedFramebufferDrawBuffer", (void *)glNamedFramebufferDrawBuffer},
        {"glCheckNamedFramebufferStatus", (void *)glCheckNamedFramebufferStatus},
        {"glNamedFramebufferParameteri", (void *)glNamedFramebufferParameteri},
        {"glGetNamedFramebufferParameteriv", (void *)glGetNamedFramebufferParameteriv},
        {"glFramebufferParameteri", (void *)glFramebufferParameteri},
        {"glGetFramebufferParameteriv", (void *)glGetFramebufferParameteriv},
        {"glGetNamedFramebufferAttachmentParameteriv",
         (void *)glGetNamedFramebufferAttachmentParameteriv},
        {"glClearNamedFramebufferfv", (void *)glClearNamedFramebufferfv},
        {"glClearNamedFramebufferfi", (void *)glClearNamedFramebufferfi},
        {"glClearNamedFramebufferiv", (void *)glClearNamedFramebufferiv},
        {"glClearNamedFramebufferuiv", (void *)glClearNamedFramebufferuiv},
        {"glBlitNamedFramebuffer", (void *)glBlitNamedFramebuffer},

        {"glCreateSamplers", (void *)glCreateSamplers},
        {"glBindSamplers", (void *)glBindSamplers},

        {"glDispatchCompute", (void *)glDispatchCompute},
        {"glDispatchComputeIndirect", (void *)glDispatchComputeIndirect},
        {"glMemoryBarrier", (void *)glMemoryBarrier},
        {"glMemoryBarrierByRegion", (void *)glMemoryBarrierByRegion},
        {"glBindImageTexture", (void *)glBindImageTexture},
        {"glShaderStorageBlockBinding", (void *)glShaderStorageBlockBinding},
        {"glTextureView", (void *)glTextureView},
        {"glTextureBarrier", (void *)glTextureBarrier},
    };
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++)
        if (!strcmp(name, table[i].name))
            return table[i].fn;
    return NULL;
}
