#ifndef NEKO_GL45_INTERNAL_H
#define NEKO_GL45_INTERNAL_H

#include <stddef.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/glx.h>

void *nk_real_proc(const char *name);
void nk_log(const char *fmt, ...);
int nk_spoof_enabled(void);

/* DSA entry point table (dsa.c). */
void *nk_dsa_proc(const char *name);

/* GLSL 4.50 -> 3.30 translation and link-time binding remap (glsl.c). */
typedef struct NkBind {
    char kind;        /* 'S' sampler/opaque uniform, 'B' uniform block */
    int binding;
    char name[96];
} NkBind;

typedef struct NkBindList {
    NkBind *items;
    int count;
} NkBindList;

void nk_glsl_init(void);
void nk_glsl_translate(const char *src, char **out, NkBindList *list);
void nk_glsl_free_list(NkBindList *list);
void nk_glsl_set_shader_bindings(GLuint shader, const NkBindList *list);
void nk_glsl_clear_shader(GLuint shader);
void nk_glsl_attach(GLuint program, GLuint shader);
void nk_glsl_clear_program(GLuint program);
void nk_glsl_link(GLuint program);

#endif
