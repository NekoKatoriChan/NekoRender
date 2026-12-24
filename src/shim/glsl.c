/*
 * NekoRender GLSL 4.50 -> 3.30 translator and layout(binding) remapper.
 *
 * Supported:
 *   - #version > 330 rewritten to "#version 330 core"
 *   - layout(binding = N) removed from sampler uniforms and uniform blocks,
 *     and re-applied after linking with glUniform1i / glUniformBlockBinding.
 * Unsupported features (compute, tessellation, SSBO/std430, image types) are
 * rejected with a #error inserted into the translated shader.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GL_GLEXT_PROTOTYPES 1
#include <GL/gl.h>
#include <GL/glext.h>

#include "shim_internal.h"

/* ------------------------------------------------------------------ */
/* small growable buffer                                              */
/* ------------------------------------------------------------------ */

typedef struct Buf {
    char *data;
    size_t len;
    size_t cap;
} Buf;

static void buf_init(Buf *b) {
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static void buf_reserve(Buf *b, size_t extra) {
    if (b->len + extra + 1 <= b->cap)
        return;
    size_t cap = b->cap ? b->cap : 1024;
    while (cap < b->len + extra + 1)
        cap *= 2;
    char *p = (char *)realloc(b->data, cap);
    if (!p)
        return;
    b->data = p;
    b->cap = cap;
}

static void buf_append_n(Buf *b, const char *s, size_t n) {
    if (n == 0)
        return;
    buf_reserve(b, n);
    if (!b->data)
        return;
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void buf_append(Buf *b, const char *s) {
    buf_append_n(b, s, strlen(s));
}

static void buf_append_char(Buf *b, char c) {
    buf_append_n(b, &c, 1);
}

/* ------------------------------------------------------------------ */
/* binding lists                                                      */
/* ------------------------------------------------------------------ */

static void bindlist_add(NkBindList *list, char kind, int binding, const char *name) {
    if (!name || !*name)
        return;
    for (int i = 0; i < list->count; i++) {
        if (list->items[i].kind == kind && !strcmp(list->items[i].name, name)) {
            list->items[i].binding = binding;
            return;
        }
    }
    NkBind *p = (NkBind *)realloc(list->items, (size_t)(list->count + 1) * sizeof(NkBind));
    if (!p)
        return;
    list->items = p;
    NkBind *b = &p[list->count++];
    memset(b, 0, sizeof(*b));
    b->kind = kind;
    b->binding = binding;
    snprintf(b->name, sizeof(b->name), "%s", name);
}

static void bindlist_copy(NkBindList *dst, const NkBindList *src) {
    for (int i = 0; i < src->count; i++)
        bindlist_add(dst, src->items[i].kind, src->items[i].binding, src->items[i].name);
}

void nk_glsl_free_list(NkBindList *list) {
    if (!list)
        return;
    free(list->items);
    list->items = NULL;
    list->count = 0;
}

/* ------------------------------------------------------------------ */
/* shader / program binding registry                                  */
/* ------------------------------------------------------------------ */

typedef struct ShaderEntry {
    GLuint id;
    NkBindList binds;
    struct ShaderEntry *next;
} ShaderEntry;

typedef struct ProgramEntry {
    GLuint id;
    NkBindList binds;
    struct ProgramEntry *next;
} ProgramEntry;

static ShaderEntry *g_shaders = NULL;
static ProgramEntry *g_programs = NULL;

static ShaderEntry *find_or_add_shader(GLuint id) {
    for (ShaderEntry *s = g_shaders; s; s = s->next)
        if (s->id == id)
            return s;
    ShaderEntry *s = (ShaderEntry *)calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->id = id;
    s->next = g_shaders;
    g_shaders = s;
    return s;
}

static ProgramEntry *find_or_add_program(GLuint id) {
    for (ProgramEntry *p = g_programs; p; p = p->next)
        if (p->id == id)
            return p;
    ProgramEntry *p = (ProgramEntry *)calloc(1, sizeof(*p));
    if (!p)
        return NULL;
    p->id = id;
    p->next = g_programs;
    g_programs = p;
    return p;
}

void nk_glsl_init(void) {}

void nk_glsl_set_shader_bindings(GLuint shader, const NkBindList *list) {
    ShaderEntry *s = find_or_add_shader(shader);
    if (!s)
        return;
    nk_glsl_free_list(&s->binds);
    if (list)
        bindlist_copy(&s->binds, list);
}

void nk_glsl_clear_shader(GLuint shader) {
    ShaderEntry **pp = &g_shaders;
    while (*pp) {
        if ((*pp)->id == shader) {
            ShaderEntry *dead = *pp;
            *pp = dead->next;
            nk_glsl_free_list(&dead->binds);
            free(dead);
            return;
        }
        pp = &(*pp)->next;
    }
}

void nk_glsl_clear_program(GLuint program) {
    ProgramEntry **pp = &g_programs;
    while (*pp) {
        if ((*pp)->id == program) {
            ProgramEntry *dead = *pp;
            *pp = dead->next;
            nk_glsl_free_list(&dead->binds);
            free(dead);
            return;
        }
        pp = &(*pp)->next;
    }
}

void nk_glsl_attach(GLuint program, GLuint shader) {
    ShaderEntry *s = NULL;
    for (ShaderEntry *it = g_shaders; it; it = it->next) {
        if (it->id == shader) {
            s = it;
            break;
        }
    }
    if (!s || s->binds.count == 0)
        return;
    ProgramEntry *p = find_or_add_program(program);
    if (!p)
        return;
    bindlist_copy(&p->binds, &s->binds);
}

void nk_glsl_link(GLuint program) {
    ProgramEntry *p = NULL;
    for (ProgramEntry *it = g_programs; it; it = it->next) {
        if (it->id == program) {
            p = it;
            break;
        }
    }
    if (!p || p->binds.count == 0)
        return;

    typedef GLint (*PFN_getuniformlocation)(GLuint, const GLchar *);
    typedef void (*PFN_uniform1i)(GLint, GLint);
    typedef GLuint (*PFN_getuniformblockindex)(GLuint, const GLchar *);
    typedef void (*PFN_uniformblockbinding)(GLuint, GLuint, GLuint);
    typedef void (*PFN_use)(GLuint);
    typedef void (*PFN_getintegerv)(GLenum, GLint *);
    typedef void (*PFN_getprogramiv)(GLuint, GLenum, GLint *);

    static PFN_getuniformlocation f_loc = NULL;
    static PFN_uniform1i f_u1i = NULL;
    static PFN_getuniformblockindex f_blockidx = NULL;
    static PFN_uniformblockbinding f_blockbind = NULL;
    static PFN_use f_use = NULL;
    static PFN_getintegerv f_geti = NULL;
    static PFN_getprogramiv f_getpv = NULL;
    if (!f_loc)
        f_loc = (PFN_getuniformlocation)nk_real_proc("glGetUniformLocation");
    if (!f_u1i)
        f_u1i = (PFN_uniform1i)nk_real_proc("glUniform1i");
    if (!f_blockidx)
        f_blockidx = (PFN_getuniformblockindex)nk_real_proc("glGetUniformBlockIndex");
    if (!f_blockbind)
        f_blockbind = (PFN_uniformblockbinding)nk_real_proc("glUniformBlockBinding");
    if (!f_use)
        f_use = (PFN_use)nk_real_proc("glUseProgram");
    if (!f_geti)
        f_geti = (PFN_getintegerv)nk_real_proc("glGetIntegerv");
    if (!f_getpv)
        f_getpv = (PFN_getprogramiv)nk_real_proc("glGetProgramiv");

    if (f_getpv) {
        GLint ok = 0;
        f_getpv(program, GL_LINK_STATUS, &ok);
        if (!ok) {
            nk_log("program %u failed to link; bindings not applied", program);
            return;
        }
    }

    GLint prev_prog = 0;
    int have_prev = 0;
    if (f_geti) {
        f_geti(GL_CURRENT_PROGRAM, &prev_prog);
        have_prev = 1;
    }
    if (f_use && have_prev && (GLuint)prev_prog != program)
        f_use(program);

    for (int i = 0; i < p->binds.count; i++) {
        NkBind *b = &p->binds.items[i];
        if (b->kind == 'B' || b->kind == 'T') {
            if (f_blockidx && f_blockbind) {
                GLuint idx = f_blockidx(program, b->name);
                if (idx != GL_INVALID_INDEX) {
                    GLuint bind = (GLuint)b->binding;
                    if (b->kind == 'T')
                        bind += 32; /* emulated SSBO namespace */
                    f_blockbind(program, idx, bind);
                    nk_log("program %u block '%s' -> binding %u", program, b->name, bind);
                } else {
                    nk_log("program %u: uniform block '%s' not found for binding", program, b->name);
                }
            }
        } else if (b->kind == 'S') {
            if (f_loc && f_u1i) {
                GLint loc = f_loc(program, b->name);
                if (loc >= 0) {
                    f_u1i(loc, b->binding);
                    nk_log("program %u sampler '%s' -> unit %d", program, b->name, b->binding);
                } else {
                    nk_log("program %u: sampler '%s' not found (inactive?)", program, b->name);
                }
            }
        }
    }

    if (f_use && have_prev && (GLuint)prev_prog != program)
        f_use((GLuint)prev_prog);
    else if (f_use && !have_prev)
        f_use(0);
}

/* ------------------------------------------------------------------ */
/* source analysis helpers                                            */
/* ------------------------------------------------------------------ */

static int is_ident(int c) {
    return isalnum((unsigned char)c) || c == '_';
}

/* Blank out comments while keeping the byte offsets identical. */
static char *blank_comments(const char *src, size_t len) {
    char *code = (char *)malloc(len + 1);
    if (!code)
        return NULL;
    int in_line = 0, in_block = 0;
    for (size_t i = 0; i < len; i++) {
        char c = src[i];
        char next = (i + 1 < len) ? src[i + 1] : '\0';
        if (in_line) {
            if (c == '\n') {
                in_line = 0;
                code[i] = c;
            } else {
                code[i] = ' ';
            }
            continue;
        }
        if (in_block) {
            if (c == '*' && next == '/') {
                code[i] = ' ';
                if (i + 1 < len)
                    code[i + 1] = ' ';
                i++;
                in_block = 0;
            } else {
                code[i] = (c == '\n') ? '\n' : ' ';
            }
            continue;
        }
        if (c == '/' && next == '/') {
            in_line = 1;
            code[i] = ' ';
            continue;
        }
        if (c == '/' && next == '*') {
            in_block = 1;
            code[i] = ' ';
            if (i + 1 < len)
                code[i + 1] = ' ';
            i++;
            continue;
        }
        code[i] = c;
    }
    code[len] = '\0';
    return code;
}

static int has_word(const char *code, size_t len, const char *word) {
    size_t wl = strlen(word);
    for (size_t i = 0; i + wl <= len; i++) {
        if (strncmp(code + i, word, wl) != 0)
            continue;
        if (i > 0 && is_ident(code[i - 1]))
            continue;
        if (i + wl < len && is_ident(code[i + wl]))
            continue;
        return 1;
    }
    return 0;
}

static int has_substr(const char *code, size_t len, const char *sub) {
    size_t sl = strlen(sub);
    if (sl == 0 || len < sl)
        return 0;
    for (size_t i = 0; i + sl <= len; i++)
        if (strncmp(code + i, sub, sl) == 0)
            return 1;
    return 0;
}

static const char *detect_unsupported(const char *code, size_t len, int *tess_layout) {
    *tess_layout = 0;
    if (has_substr(code, len, "local_size"))
        return "compute shaders (layout local_size) are not supported on GL 3.3";
    /* Shader storage blocks: read-only ones are emulated with uniform
     * blocks (std140) and remapped bindings; writable SSBOs are rejected. */
    {
        int any_writable = 0;
        size_t wl = 6; /* "buffer" */
        for (size_t i = 0; i + wl <= len; i++) {
            if (strncmp(code + i, "buffer", wl) != 0)
                continue;
            if (i > 0 && is_ident(code[i - 1]))
                continue;
            if (i + wl < len && is_ident(code[i + wl]))
                continue;
            /* Look backwards on the same declaration for "readonly". */
            size_t a = i;
            while (a > 0 && code[a - 1] != ';' && code[a - 1] != '{' && code[a - 1] != '}')
                a--;
            int ro = 0;
            for (size_t k = a; k + 8 <= i; k++) {
                if (!strncmp(code + k, "readonly", 8) &&
                    (k == 0 || !is_ident(code[k - 1])) &&
                    (k + 8 >= i || !is_ident(code[k + 8])))
                    ro = 1;
            }
            if (!ro)
                any_writable = 1;
        }
        if (any_writable)
            return "writable shader storage buffer blocks are not supported on GL 3.3";
    }
    if (has_word(code, len, "subroutine"))
        return "subroutine uniforms are not supported on GL 3.3";
    if (has_word(code, len, "double") || has_word(code, len, "dvec2") ||
        has_word(code, len, "dvec3") || has_word(code, len, "dvec4") ||
        has_word(code, len, "dmat2") || has_word(code, len, "dmat3") ||
        has_word(code, len, "dmat4"))
        return "double-precision types are not supported on GL 3.3";
    static const char *const images[] = {
        "image1D", "image2D", "image3D", "image2DRect", "imageCube", "imageBuffer",
        "image1DArray", "image2DArray", "imageCubeArray", "image2DMS", "image2DMSArray",
        "iimage1D", "iimage2D", "iimage3D", "iimage2DRect", "iimageCube", "iimageBuffer",
        "iimage1DArray", "iimage2DArray", "iimageCubeArray", "iimage2DMS", "iimage2DMSArray",
        "uimage1D", "uimage2D", "uimage3D", "uimage2DRect", "uimageCube", "uimageBuffer",
        "uimage1DArray", "uimage2DArray", "uimageCubeArray", "uimage2DMS", "uimage2DMSArray",
    };
    for (size_t i = 0; i < sizeof(images) / sizeof(images[0]); i++) {
        if (has_word(code, len, images[i]))
            return "image load/store types are not supported on GL 3.3";
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* layout(binding) extraction                                         */
/* ------------------------------------------------------------------ */

typedef struct Seg {
    char *text;
    int is_binding;
} Seg;

static int trim_str(const char *s, size_t n, char *out, size_t outsz) {
    size_t a = 0, b = n;
    while (a < b && isspace((unsigned char)s[a]))
        a++;
    while (b > a && isspace((unsigned char)s[b - 1]))
        b--;
    size_t l = b - a;
    if (l >= outsz)
        l = outsz - 1;
    memcpy(out, s + a, l);
    out[l] = '\0';
    return (int)l;
}

/*
 * Parse a layout(...) qualifier. Returns 1 if a binding was found, sets
 * *binding. Rewrites qual into cleaned (without binding, "layout(...)" or
 * empty). Sets saw_tess if a tessellation-only qualifier is present.
 */
static int rewrite_layout_qual(const char *qual, size_t qlen, int *binding, Buf *cleaned,
                               int *saw_tess) {
    *binding = -1;
    *saw_tess = 0;
    cleaned->len = 0;
    if (cleaned->data)
        cleaned->data[0] = '\0';

    Seg segs[32];
    int nseg = 0;
    size_t p = 0;
    while (p < qlen) {
        while (p < qlen && (isspace((unsigned char)qual[p]) || qual[p] == ','))
            p++;
        if (p >= qlen)
            break;
        size_t start = p;
        while (p < qlen && qual[p] != ',' && qual[p] != '=')
            p++;
        size_t name_end = p;
        char name[64];
        trim_str(qual + start, name_end - start, name, sizeof(name));
        size_t val_start = p, val_end = p;
        if (p < qlen && qual[p] == '=') {
            p++;
            while (p < qlen && isspace((unsigned char)qual[p]))
                p++;
            val_start = p;
            while (p < qlen && qual[p] != ',' && !isspace((unsigned char)qual[p]))
                p++;
            val_end = p;
        }
        while (p < qlen && qual[p] != ',')
            p++;
        char value[64];
        trim_str(qual + val_start, val_end - val_start, value, sizeof(value));

        if (!strcmp(name, "binding")) {
            int b = atoi(value);
            *binding = b;
            if (nseg < 32) {
                segs[nseg].text = strdup("?");
                segs[nseg].is_binding = 1;
                nseg++;
            }
            continue;
        }
        if (!strcmp(name, "vertices") || !strcmp(name, "equal_spacing") ||
            !strcmp(name, "fractional_even") || !strcmp(name, "fractional_odd") ||
            !strcmp(name, "point_mode") || !strcmp(name, "isolines") ||
            !strcmp(name, "quads") || !strcmp(name, "cw") || !strcmp(name, "ccw"))
            *saw_tess = 1;
        /* GLSL 4.2 conservative-depth qualifiers are not in GLSL 3.30 core.
         * Dropping them keeps the declaration valid; depth writes still work. */
        if (!strncmp(name, "depth_", 6))
            continue;
        /* std430 is invalid for uniform blocks; the mapped read-only SSBO
         * uses uniform-block layout instead. */
        if (!strcmp(name, "std430"))
            continue;

        if (nseg < 32) {
            char *t = NULL;
            if (*value) {
                size_t need = strlen(name) + strlen(value) + 8;
                t = (char *)malloc(need);
                if (t)
                    snprintf(t, need, "%s = %s", name, value);
            } else if (*name) {
                t = strdup(name);
            }
            if (t) {
                segs[nseg].text = t;
                segs[nseg].is_binding = 0;
                nseg++;
            }
        }
    }

    int kept = 0;
    for (int i = 0; i < nseg; i++)
        if (!segs[i].is_binding)
            kept++;
    if (kept > 0) {
        buf_append(cleaned, "layout(");
        int first = 1;
        for (int i = 0; i < nseg; i++) {
            if (segs[i].is_binding)
                continue;
            if (!first)
                buf_append(cleaned, ", ");
            buf_append(cleaned, segs[i].text);
            first = 0;
        }
        buf_append_char(cleaned, ')');
    }
    for (int i = 0; i < nseg; i++)
        free(segs[i].text);
    return *binding >= 0;
}

static void extract_decl_binding(const char *src, const char *code, size_t len, size_t after,
                                 int binding, NkBindList *list) {
    /* Collect the declaration up to ';' or '{'. */
    size_t k = after;
    while (k < len && isspace((unsigned char)code[k]))
        k++;
    size_t end = k;
    while (end < len && code[end] != ';' && code[end] != '{')
        end++;
    if (end >= len)
        return;
    char decl[512];
    size_t n = end - k;
    if (n >= sizeof(decl))
        n = sizeof(decl) - 1;
    memcpy(decl, code + k, n);
    decl[n] = '\0';

    /* Skip leading qualifiers; find "uniform" keyword. */
    int is_uniform = 0;
    size_t u = 0;
    for (size_t i = 0; i < n;) {
        while (i < n && !is_ident(decl[i]))
            i++;
        size_t s = i;
        while (i < n && is_ident(decl[i]))
            i++;
        if (i > s && i - s == 7 && !strncmp(decl + s, "uniform", 7)) {
            is_uniform = 1;
            u = i;
            break;
        }
    }
    if (!is_uniform) {
        /* readonly buffer block: layout(binding=N, std430) restrict readonly
         * buffer Name { ... }; -> emulate as uniform block, kind 'T'. */
        if (binding >= 0) {
            size_t k = 0;
            int has_ro = 0, has_buf = 0;
            while (k < n) {
                while (k < n && !is_ident(decl[k]))
                    k++;
                size_t s2 = k;
                while (k < n && is_ident(decl[k]))
                    k++;
                if (k == s2)
                    continue;
                if (k - s2 == 8 && !strncmp(decl + s2, "readonly", 8))
                    has_ro = 1;
                if (k - s2 == 6 && !strncmp(decl + s2, "buffer", 6))
                    has_buf = 1;
            }
            if (has_ro && has_buf) {
                size_t q = 0;
                while (q < n && !is_ident(decl[q]))
                    q++;
                while (q < n) {
                    size_t s2 = q;
                    while (q < n && is_ident(decl[q]))
                        q++;
                    size_t l2 = q - s2;
                    if (l2 > 0 && l2 < 96) {
                        char tok[96];
                        memcpy(tok, decl + s2, l2);
                        tok[l2] = '\0';
                        if (strcmp(tok, "restrict") && strcmp(tok, "readonly") &&
                            strcmp(tok, "buffer") && strcmp(tok, "coherent") &&
                            strcmp(tok, "volatile")) {
                            bindlist_add(list, 'T', binding, tok);
                            break;
                        }
                    }
                    while (q < n && !is_ident(decl[q]))
                        q++;
                }
            }
        }
        return;
    }

    /* Uniform block: uniform BlockName { ... */
    if (code[end] == '{') {
        size_t i = u;
        while (i < n && isspace((unsigned char)decl[i]))
            i++;
        size_t s = i;
        while (i < n && is_ident(decl[i]))
            i++;
        if (i > s) {
            char name[96];
            size_t l = i - s;
            if (l >= sizeof(name))
                l = sizeof(name) - 1;
            memcpy(name, decl + s, l);
            name[l] = '\0';
            bindlist_add(list, 'B', binding, name);
        }
        return;
    }

    /* Sampler uniform: uniform [precision] sampler2D name[..]; */
    int is_sampler = 0;
    size_t i = u;
    char name[96] = "";
    int have_name = 0;
    while (i < n) {
        while (i < n && !is_ident(decl[i]))
            i++;
        size_t s = i;
        while (i < n && is_ident(decl[i]))
            i++;
        if (i == s)
            continue;
        char tok[96];
        size_t l = i - s;
        if (l >= sizeof(tok))
            l = sizeof(tok) - 1;
        memcpy(tok, decl + s, l);
        tok[l] = '\0';
        if (!strncmp(tok, "sampler", 7) || !strcmp(tok, "sampler") ||
            (!strcmp(tok, "texture2D") || !strcmp(tok, "texture3D") ||
             !strcmp(tok, "textureCube") || !strcmp(tok, "texture2DArray"))) {
            is_sampler = 1;
            have_name = 0;
            continue;
        }
        if (is_sampler) {
            /* first identifier after the sampler type is the variable name */
            snprintf(name, sizeof(name), "%s", tok);
            have_name = 1;
            break;
        }
    }
    (void)src;
    if (is_sampler && have_name && name[0])
        bindlist_add(list, 'S', binding, name);
}

static int find_layout(const char *code, size_t len, size_t from, size_t *out) {
    for (size_t i = from; i + 6 <= len; i++) {
        if (strncmp(code + i, "layout", 6) != 0)
            continue;
        if (i > 0 && is_ident(code[i - 1]))
            continue;
        if (i + 6 < len && is_ident(code[i + 6]))
            continue;
        *out = i;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* GLSL 3.30 integer compatibility                                    */
/*                                                                    */
/* GLSL 4.2+ allows implicit int/uint mixing; GLSL 3.30 does not.     */
/* Blender 4.x shaders use uint extensively with unsuffixed literals.  */
/* Lower uint/uvec to int/ivec when translating >330 shaders.          */
/* ------------------------------------------------------------------ */

static int is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_';
}
static int is_ident_char(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static void buf_append_uint_compat(Buf *b, const char *s, size_t n) {
    size_t i = 0;
    while (i < n) {
        char c = s[i];
        if (is_ident_start(c)) {
            size_t st = i++;
            while (i < n && is_ident_char(s[i]))
                i++;
            size_t len = i - st;
            const char *id = s + st;
            if (len == 4 && !strncmp(id, "uint", 4)) {
                buf_append(b, "int");
            } else if (len == 5 && !strncmp(id, "uvec2", 5)) {
                buf_append(b, "ivec2");
            } else if (len == 5 && !strncmp(id, "uvec3", 5)) {
                buf_append(b, "ivec3");
            } else if (len == 5 && !strncmp(id, "uvec4", 5)) {
                buf_append(b, "ivec4");
            } else if (len == 15 && !strncmp(id, "floatBitsToUint", 15)) {
                buf_append(b, "floatBitsToInt");
            } else if (len == 15 && !strncmp(id, "uintBitsToFloat", 15)) {
                buf_append(b, "intBitsToFloat");
            } else if (len > 8 && !strncmp(id, "usampler", 8)) {
                buf_append(b, "isampler");
                buf_append_n(b, id + 8, len - 8);
            } else {
                buf_append_n(b, id, len);
            }
        } else if (isdigit((unsigned char)c)) {
            size_t st = i++;
            while (i < n && (isalnum((unsigned char)s[i]) || s[i] == '.' || s[i] == '\''))
                i++;
            size_t len = i - st;
            if (len > 1 && (s[i - 1] == 'u' || s[i - 1] == 'U'))
                len--;
            buf_append_n(b, s + st, len);
        } else {
            buf_append_char(b, c);
            i++;
        }
    }
}

static void buf_append_ssbo_compat_line(Buf *b, const char *s, size_t n) {
    /* Strip leading "const" on declarations (GLSL 4.x permits runtime const
     * initialization; GLSL 3.30 does not). */
    size_t lead = 0;
    while (lead < n && (s[lead] == ' ' || s[lead] == '\t'))
        lead++;
    int has_leading_const =
        lead + 5 <= n && !strncmp(s + lead, "const", 5) &&
        (lead + 5 == n || isspace((unsigned char)s[lead + 5]));

    Buf tmp;
    buf_init(&tmp);
    buf_append_uint_compat(&tmp, s, n);
    if (!tmp.data)
        return;
    const char *p = tmp.data;
    size_t len = tmp.len;
    size_t i = 0;
    int consumed_const = !has_leading_const;
    while (i < len) {
        char c = p[i];
        if (is_ident_start(c)) {
            size_t st = i++;
            while (i < len && is_ident_char(p[i]))
                i++;
            size_t wl = i - st;
            const char *w = p + st;
            if (!consumed_const && wl == 5 && !strncmp(w, "const", 5)) {
                consumed_const = 1;
                buf_append_char(b, ' ');
            } else if (wl == 6 && !strncmp(w, "buffer", 6)) {
                buf_append(b, "uniform");
            } else if ((wl == 8 && !strncmp(w, "readonly", 8)) ||
                       (wl == 8 && !strncmp(w, "restrict", 8))) {
                buf_append_char(b, ' ');
            } else if (wl == 7 && !strncmp(w, "precise", 7)) {
                /* GLSL 4.00 qualifier; not a keyword in GLSL 3.30. */
                buf_append_char(b, ' ');
            } else {
                buf_append_n(b, w, wl);
            }
        } else {
            buf_append_char(b, c);
            i++;
        }
    }
    free(tmp.data);
}

static int line_declares_gl_fragdepth(const char *s, size_t n) {
    size_t a = 0, e = n;
    while (a < e && isspace((unsigned char)s[a]))
        a++;
    while (e > a && isspace((unsigned char)s[e - 1]))
        e--;
    if (e <= a || s[e - 1] != ';')
        return 0;
    int has_out = 0, has_fd = 0, has_eq = 0;
    for (size_t i = a; i + 3 <= e; i++) {
        if (!strncmp(s + i, "out", 3) &&
            (i == a || !is_ident_char(s[i - 1])) &&
            (i + 3 >= e || !is_ident_char(s[i + 3])))
            has_out = 1;
        if (!strncmp(s + i, "gl_FragDepth", 12) &&
            (i + 12 >= e || !is_ident_char(s[i + 12])))
            has_fd = 1;
    }
    for (size_t i = a; i < e; i++)
        if (s[i] == '=')
            has_eq = 1;
    return has_out && has_fd && !has_eq;
}

/* Remove duplicate function definitions created by lowering uint to int.
 * Blender's common_math_lib defines overloads for uint and int (e.g.
 * flag_test(uint,uint) and flag_test(int,int)). After lowering both become
 * the same signature. Keep the first definition and drop later duplicates. */
static char *dedupe_function_defs(const char *src, size_t len) {
    Buf out;
    buf_init(&out);
    Buf header;
    buf_init(&header);
    char **seen = NULL;
    size_t nseen = 0, capseen = 0;
    int in_block = 0;
    int brace_depth = 0;
    int skip_depth = 0;
    size_t pos = 0;
    while (pos < len) {
        size_t ls = pos;
        size_t le = ls;
        while (le < len && src[le] != '\n')
            le++;
        int had_nl = le < len;
        size_t next = had_nl ? le + 1 : le;

        if (skip_depth > 0) {
            /* Track braces inside the duplicate function body. */
            int skip_str = 0, skip_char = 0;
            for (size_t k = ls; k < le; k++) {
                char c = src[k];
                if (in_block) {
                    if (c == '*' && k + 1 < le && src[k + 1] == '/') {
                        in_block = 0;
                        k++;
                    }
                    continue;
                }
                if (skip_str) {
                    if (c == '\\' && k + 1 < le)
                        k++;
                    else if (c == '"')
                        skip_str = 0;
                    continue;
                }
                if (skip_char) {
                    if (c == '\\' && k + 1 < le)
                        k++;
                    else if (c == '\'')
                        skip_char = 0;
                    continue;
                }
                if (c == '/' && k + 1 < le && src[k + 1] == '/')
                    break;
                if (c == '/' && k + 1 < le && src[k + 1] == '*') {
                    in_block = 1;
                    k++;
                    continue;
                }
                if (c == '"') { skip_str = 1; continue; }
                if (c == '\'') { skip_char = 1; continue; }
                if (c == '{')
                    skip_depth++;
                else if (c == '}')
                    skip_depth--;
            }
            if (had_nl)
                buf_append_char(&out, '\n');
            pos = next;
            continue;
        }

        /* Structural scan of this physical line for top-level logic. */
        size_t brace_pos = (size_t)-1, semi_pos = (size_t)-1;
        size_t close_pos = (size_t)-1;
        int depth = brace_depth;
        int line_block = in_block;
        int in_str = 0, in_char = 0;
        int braces_delta = 0;
        int open_at = -1;
        for (size_t k = ls; k < le; k++) {
            char c = src[k];
            if (line_block) {
                if (c == '*' && k + 1 < le && src[k + 1] == '/') {
                    line_block = 0;
                    k++;
                }
                continue;
            }
            if (in_str) {
                if (c == '\\' && k + 1 < le)
                    k++;
                else if (c == '"')
                    in_str = 0;
                continue;
            }
            if (in_char) {
                if (c == '\\' && k + 1 < le)
                    k++;
                else if (c == '\'')
                    in_char = 0;
                continue;
            }
            if (c == '/' && k + 1 < le && src[k + 1] == '/')
                break;
            if (c == '/' && k + 1 < le && src[k + 1] == '*') {
                line_block = 1;
                k++;
                continue;
            }
            if (c == '"') { in_str = 1; continue; }
            if (c == '\'') { in_char = 1; continue; }
            if (c == '{') {
                if (depth == 0 && open_at < 0) {
                    open_at = (int)k;
                    brace_pos = k;
                }
                depth++;
                braces_delta++;
            } else if (c == '}') {
                if (depth == 0 && close_pos == (size_t)-1)
                    close_pos = k;
                depth--;
                braces_delta--;
            } else if (c == ';' && depth == 0 && semi_pos == (size_t)-1) {
                semi_pos = k;
            }
        }
        int line_block_end = line_block;
        int new_depth = brace_depth + braces_delta;

        if (brace_depth > 0) {
            buf_append_n(&out, src + ls, le - ls);
            if (had_nl)
                buf_append_char(&out, '\n');
            brace_depth = new_depth;
            in_block = line_block_end;
            pos = next;
            continue;
        }

        /* top-level line */
        size_t t = ls;
        while (t < le && (src[t] == ' ' || src[t] == '\t'))
            t++;
        int is_pp = (t < le && src[t] == '#');

        if (is_pp) {
            /* Emit header (if any) then preprocessor line. */
            if (header.len) {
                buf_append_n(&out, header.data, header.len);
                header.len = 0;
            }
            buf_append_n(&out, src + ls, le - ls);
            if (had_nl)
                buf_append_char(&out, '\n');
            in_block = line_block_end;
            pos = next;
            continue;
        }

        if (brace_pos == (size_t)-1 && semi_pos == (size_t)-1 &&
            close_pos == (size_t)-1) {
            /* Could be start/continuation of a function header, or a blank
             * / comment-only line. Buffer it. */
            buf_append_n(&header, src + ls, le - ls);
            if (had_nl)
                buf_append_char(&header, '\n');
            in_block = line_block_end;
            pos = next;
            continue;
        }

        if (brace_pos == (size_t)-1) {
            /* Declaration or expression statement at top level. */
            if (header.len) {
                buf_append_n(&out, header.data, header.len);
                header.len = 0;
            }
            buf_append_n(&out, src + ls, le - ls);
            if (had_nl)
                buf_append_char(&out, '\n');
            brace_depth = new_depth;
            in_block = line_block_end;
            pos = next;
            continue;
        }

        /* Found top-level '{'. Decide if it is a function definition by
         * examining header + text before '{'. */
        size_t pre_len = brace_pos - ls;
        const char *hdr_data = header.len ? header.data : "";
        size_t hdr_len = header.len;
        int has_paren = 0, has_eq = 0, has_struct = 0;
        for (size_t k = 0; k < hdr_len; k++) {
            if (hdr_data[k] == '(')
                has_paren = 1;
            if (hdr_data[k] == '=')
                has_eq = 1;
        }
        for (size_t k = 0; k < pre_len; k++) {
            if (src[ls + k] == '(')
                has_paren = 1;
            if (src[ls + k] == '=')
                has_eq = 1;
        }
        /* crude struct/interface block detection: header starts with
         * struct/uniform/buffer/in/out/flat/smooth without '(' */
        size_t hx = 0;
        while (hx < hdr_len && isspace((unsigned char)hdr_data[hx]))
            hx++;
        if (hx + 6 <= hdr_len && !strncmp(hdr_data + hx, "struct", 6))
            has_struct = 1;
        int is_func = has_paren && !has_eq && !has_struct;

        if (!is_func) {
            /* Interface block / struct: emit and keep brace tracking. */
            if (header.len) {
                buf_append_n(&out, header.data, header.len);
                header.len = 0;
            }
            buf_append_n(&out, src + ls, le - ls);
            if (had_nl)
                buf_append_char(&out, '\n');
            brace_depth = new_depth;
            in_block = line_block_end;
            pos = next;
            continue;
        }

        /* Build normalized signature: header + line up to before '{'. */
        Buf sig;
        buf_init(&sig);
        for (size_t k = 0; k < hdr_len; k++) {
            char c = hdr_data[k];
            if (!isspace((unsigned char)c))
                buf_append_char(&sig, c);
        }
        for (size_t k = 0; k < pre_len; k++) {
            char c = src[ls + k];
            if (!isspace((unsigned char)c))
                buf_append_char(&sig, c);
        }
        buf_append_char(&sig, '\0');
        int dup = 0;
        for (size_t k = 0; k < nseen; k++) {
            if (!strcmp(seen[k], sig.data)) {
                dup = 1;
                break;
            }
        }
        if (dup) {
            /* Skip the whole duplicate function. Determine braces on this
             * line (from one-line bodies too). */
            int d = 1; /* the opening brace */
            for (size_t k = brace_pos + 1; k < le; k++) {
                char c = src[k];
                if (c == '{')
                    d++;
                else if (c == '}')
                    d--;
            }
            skip_depth = d;
            nk_log("dropped duplicate function overload after uint lowering: %s", sig.data);
            free(sig.data);
            /* header is discarded */
            header.len = 0;
            in_block = line_block_end;
            pos = next;
            continue;
        }
        /* Keep definition. */
        if (nseen == capseen) {
            capseen = capseen ? capseen * 2 : 16;
            seen = realloc(seen, capseen * sizeof(*seen));
        }
        seen[nseen++] = strdup(sig.data);
        free(sig.data);
        if (header.len) {
            buf_append_n(&out, header.data, header.len);
            header.len = 0;
        }
        buf_append_n(&out, src + ls, le - ls);
        if (had_nl)
            buf_append_char(&out, '\n');
        brace_depth = new_depth;
        in_block = line_block_end;
        pos = next;
    }
    /* Flush any trailing buffered header. */
    if (header.len)
        buf_append_n(&out, header.data, header.len);
    free(header.data);
    for (size_t k = 0; k < nseen; k++)
        free(seen[k]);
    free(seen);
    buf_append_char(&out, '\0');
    return out.data;
}

/* ------------------------------------------------------------------ */
/* main translation                                                   */
/* ------------------------------------------------------------------ */

void nk_glsl_translate(const char *src, char **out, NkBindList *list) {
    if (out)
        *out = NULL;
    if (!src) {
        if (out)
            *out = strdup("");
        return;
    }
    size_t len = strlen(src);
    char *code = blank_comments(src, len);
    if (!code) {
        if (out)
            *out = strdup(src);
        return;
    }

    int tess_layout = 0;
    const char *unsupported = detect_unsupported(code, len, &tess_layout);
    if (!unsupported && tess_layout)
        unsupported = "tessellation shaders are not supported on GL 3.3";

    /* Pass 1: bindings and layout-stripping. */
    Buf b1;
    buf_init(&b1);
    size_t i = 0;
    while (i < len) {
        size_t start = 0;
        if (!find_layout(code, len, i, &start)) {
            buf_append_n(&b1, src + i, len - i);
            break;
        }
        buf_append_n(&b1, src + i, start - i);
        size_t j = start + 6;
        while (j < len && isspace((unsigned char)code[j]))
            j++;
        if (j >= len || code[j] != '(') {
            buf_append_n(&b1, src + start, 6);
            i = start + 6;
            continue;
        }
        int depth = 1;
        size_t close = j + 1;
        while (close < len && depth > 0) {
            if (code[close] == '(')
                depth++;
            else if (code[close] == ')')
                depth--;
            if (depth > 0)
                close++;
        }
        if (close >= len || depth != 0) {
            buf_append_n(&b1, src + start, len - start);
            break;
        }
        const char *qual = code + j + 1;
        size_t qlen = close - (j + 1);
        int binding = -1;
        int local_tess = 0;
        Buf cleaned;
        buf_init(&cleaned);
        int has_binding = rewrite_layout_qual(qual, qlen, &binding, &cleaned, &local_tess);
        if (local_tess && !tess_layout) {
            tess_layout = 1;
            if (!unsupported)
                unsupported = "tessellation shaders are not supported on GL 3.3";
        }
        if (cleaned.len > 0)
            buf_append_n(&b1, cleaned.data, cleaned.len);
        free(cleaned.data);

        if (has_binding) {
            /* Determine the declaration that follows this layout(...). */
            extract_decl_binding(src, code, len, close + 1, binding, list);
        }
        i = close + 1;
    }
    buf_append_char(&b1, '\0');

    /* Pass 2: version rewrite + reject unsupported features. */
    Buf b2;
    buf_init(&b2);
    int version_done = 0;
    int saw_version = 0;
    int inject_error = unsupported != NULL;

    /* Detect if there is any #version line at all. */
    size_t scan = 0;
    int found_version_line = 0;
    while (scan < b1.len) {
        size_t ls = scan;
        while (scan < b1.len && b1.data[scan] != '\n')
            scan++;
        size_t le = scan;
        size_t t = ls;
        while (t < le && (b1.data[t] == ' ' || b1.data[t] == '\t'))
            t++;
        if (le - t >= 8 && !strncmp(b1.data + t, "#version", 8)) {
            found_version_line = 1;
            break;
        }
        if (scan < b1.len)
            scan++;
    }
    if (inject_error && !found_version_line) {
        buf_append(&b2, "#error NekoRender: ");
        buf_append(&b2, unsupported);
        buf_append_char(&b2, '\n');
    }

    int compat_uints = 0;
    scan = 0;
    while (scan < b1.len) {
        size_t ls = scan;
        while (scan < b1.len && b1.data[scan] != '\n')
            scan++;
        size_t le = scan;
        int had_newline = (scan < b1.len);
        size_t t = ls;
        while (t < le && (b1.data[t] == ' ' || b1.data[t] == '\t'))
            t++;
        if (!saw_version && le - t >= 8 && !strncmp(b1.data + t, "#version", 8)) {
            saw_version = 1;
            size_t p = t + 8;
            while (p < le && (b1.data[p] == ' ' || b1.data[p] == '\t'))
                p++;
            int ver = 0;
            while (p < le && isdigit((unsigned char)b1.data[p])) {
                ver = ver * 10 + (b1.data[p] - '0');
                p++;
            }
            if (ver > 330) {
                buf_append(&b2, "#version 330 core");
                compat_uints = 1;
                nk_log("shader version %d -> 330 core", ver);
            } else {
                buf_append_n(&b2, b1.data + ls, le - ls);
            }
            buf_append_char(&b2, '\n');
            version_done = 1;
            if (inject_error) {
                buf_append(&b2, "#error NekoRender: ");
                buf_append(&b2, unsupported);
                buf_append_char(&b2, '\n');
                nk_log("shader rejected: %s", unsupported);
            }
            if (had_newline)
                scan++;
            continue;
        }
        if (compat_uints &&
            line_declares_gl_fragdepth(b1.data + ls, le - ls)) {
            /* GLSL 4.2+ allows redeclaring gl_FragDepth with a layout
             * qualifier; GLSL 3.30 has it as a built-in and rejects any
             * redeclaration. The built-in remains writable, so drop the
             * declaration line. */
            nk_log("dropping gl_FragDepth redeclaration for GLSL 3.30");
        } else if (compat_uints) {
            buf_append_ssbo_compat_line(&b2, b1.data + ls, le - ls);
        } else {
            buf_append_n(&b2, b1.data + ls, le - ls);
        }
        if (had_newline)
            buf_append_char(&b2, '\n');
        if (had_newline)
            scan++;
    }
    (void)version_done;

    free(b1.data);
    free(code);
    if (compat_uints && b2.len > 0) {
        char *deduped = dedupe_function_defs(b2.data, strlen(b2.data));
        free(b2.data);
        b2.data = deduped;
        b2.len = deduped ? strlen(deduped) : 0;
    }
    if (out)
        *out = b2.data ? b2.data : strdup("");
    else
        free(b2.data);
}
