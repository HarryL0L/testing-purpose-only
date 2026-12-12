/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: display lists. While a list is compiled the exported
 * entry points record calls (gl4a_dispatch.c, gl4a_dlist.c, generated from
 * gl.xml); executing a list replays them. Lists belong to the process-wide
 * share group, like other objects. */
#include "compat/compat.h"

#include <stdlib.h>
#include <string.h>

struct dlist {
    uint32_t *words;
    unsigned n;
};

static struct gl4a_map lists; /* name -> struct dlist, under gl4a_objs.lock */
static GLuint next_name = 1;

unsigned gl4a_dl_pname_count(GLenum pname)
{
    switch (pname) {
    case GL_AMBIENT: case GL_DIFFUSE: case GL_SPECULAR: case GL_POSITION: case GL_EMISSION:
    case GL_AMBIENT_AND_DIFFUSE: case GL_LIGHT_MODEL_AMBIENT: case GL_FOG_COLOR:
    case GL_TEXTURE_ENV_COLOR: case GL_TEXTURE_BORDER_COLOR: case GL_OBJECT_PLANE:
    case GL_EYE_PLANE: case GL_TEXTURE_SWIZZLE_RGBA:
        return 4;
    case GL_SPOT_DIRECTION: case GL_COLOR_INDEXES: case GL_POINT_DISTANCE_ATTENUATION:
        return 3;
    }
    return 1;
}

uint32_t *gl4a_dl_alloc(struct gl4a_context *ctx, unsigned words)
{
    struct gl4a_compat *cs = ctx->compat;
    if (!cs)
        return NULL;
    if (cs->dl_len + words > cs->dl_cap) {
        unsigned cap = cs->dl_cap ? cs->dl_cap * 2 : 1024;
        while (cap < cs->dl_len + words)
            cap *= 2;
        uint32_t *d = realloc(cs->dl, cap * sizeof(uint32_t));
        if (!d) {
            gl4a_set_error(ctx, GL_OUT_OF_MEMORY, "display list");
            return NULL;
        }
        cs->dl = d;
        cs->dl_cap = cap;
    }
    uint32_t *w = cs->dl + cs->dl_len;
    cs->dl_len += words;
    return w;
}

static void free_list(struct dlist *l)
{
    if (l) {
        free(l->words);
        free(l);
    }
}

GLuint GL4A_APIENTRY glGenLists(GLsizei range)
{
    COMPAT_CTX(0);
    if (range < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGenLists(%d)", range);
        return 0;
    }
    if (range == 0)
        return 0;
    pthread_mutex_lock(&gl4a_objs.lock);
    GLuint first = next_name;
    next_name += range;
    for (GLsizei i = 0; i < range; i++) {
        struct dlist *l = calloc(1, sizeof(*l)); /* names are reserved by empty lists */
        free_list(gl4a_map_remove(&lists, first + i));
        gl4a_map_put(&lists, first + i, l);
    }
    pthread_mutex_unlock(&gl4a_objs.lock);
    return first;
}

void GL4A_APIENTRY glDeleteLists(GLuint list, GLsizei range)
{
    COMPAT_CTX();
    if (range < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glDeleteLists range %d", range);
        return;
    }
    pthread_mutex_lock(&gl4a_objs.lock);
    for (GLsizei i = 0; i < range; i++)
        free_list(gl4a_map_remove(&lists, list + i));
    pthread_mutex_unlock(&gl4a_objs.lock);
}

GLboolean GL4A_APIENTRY glIsList(GLuint list)
{
    COMPAT_CTX(GL_FALSE);
    pthread_mutex_lock(&gl4a_objs.lock);
    bool found = list && gl4a_map_get(&lists, list) != NULL;
    pthread_mutex_unlock(&gl4a_objs.lock);
    return found;
}

void GL4A_APIENTRY glNewList(GLuint list, GLenum mode)
{
    COMPAT_CTX();
    if (!list) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glNewList(0)");
        return;
    }
    if (mode != GL_COMPILE && mode != GL_COMPILE_AND_EXECUTE) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glNewList mode %s", gl4a_enum_str(mode));
        return;
    }
    if (ctx->list_mode || cs->in_begin) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glNewList while compiling a list");
        return;
    }
    cs->list_name = list;
    cs->dl_len = 0;
    ctx->list_mode = mode;
}

void GL4A_APIENTRY glEndList(void)
{
    COMPAT_CTX();
    if (!ctx->list_mode) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glEndList without glNewList");
        return;
    }
    ctx->list_mode = 0;
    struct dlist *l = calloc(1, sizeof(*l));
    if (cs->dl_len) {
        l->words = malloc(cs->dl_len * sizeof(uint32_t));
        memcpy(l->words, cs->dl, cs->dl_len * sizeof(uint32_t));
        l->n = cs->dl_len;
    }
    /* keep the scratch buffer small after compiling a large list */
    if (cs->dl_cap > (1u << 20)) {
        free(cs->dl);
        cs->dl = NULL;
        cs->dl_cap = 0;
    }
    cs->dl_len = 0;
    pthread_mutex_lock(&gl4a_objs.lock);
    free_list(gl4a_map_remove(&lists, cs->list_name));
    gl4a_map_put(&lists, cs->list_name, l);
    if (cs->list_name >= next_name)
        next_name = cs->list_name + 1;
    pthread_mutex_unlock(&gl4a_objs.lock);
}

static void call_list(struct gl4a_context *ctx, GLuint name)
{
    struct gl4a_compat *cs = ctx->compat;
    if (cs->call_depth >= 64)
        return;
    pthread_mutex_lock(&gl4a_objs.lock);
    struct dlist *l = gl4a_map_get(&lists, name);
    /* a copy: the list may be replaced or deleted while it runs */
    uint32_t *w = NULL;
    unsigned n = 0;
    if (l && l->n) {
        w = malloc(l->n * sizeof(uint32_t));
        if (w) {
            memcpy(w, l->words, l->n * sizeof(uint32_t));
            n = l->n;
        }
    }
    pthread_mutex_unlock(&gl4a_objs.lock);
    if (!w)
        return;
    cs->call_depth++;
    gl4a_dl_replay(w, w + n);
    cs->call_depth--;
    free(w);
}

void GL4A_APIENTRY glCallList(GLuint list)
{
    COMPAT_CTX();
    call_list(ctx, list);
}

void GL4A_APIENTRY glCallLists(GLsizei n, GLenum type, const void *lists_)
{
    COMPAT_CTX();
    if (n < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glCallLists(%d)", n);
        return;
    }
    const uint8_t *p = lists_;
    for (GLsizei i = 0; i < n; i++) {
        GLuint id;
        switch (type) {
        case GL_BYTE: id = (GLuint)(GLint)((const GLbyte *)p)[i]; break;
        case GL_UNSIGNED_BYTE: id = p[i]; break;
        case GL_SHORT: id = (GLuint)(GLint)((const GLshort *)p)[i]; break;
        case GL_UNSIGNED_SHORT: id = ((const GLushort *)p)[i]; break;
        case GL_INT: id = (GLuint)((const GLint *)p)[i]; break;
        case GL_UNSIGNED_INT: id = ((const GLuint *)p)[i]; break;
        case GL_FLOAT: id = (GLuint)((const GLfloat *)p)[i]; break;
        case GL_2_BYTES: id = p[2 * i] * 256u + p[2 * i + 1]; break;
        case GL_3_BYTES: id = (p[3 * i] * 256u + p[3 * i + 1]) * 256u + p[3 * i + 2]; break;
        case GL_4_BYTES:
            id = ((p[4 * i] * 256u + p[4 * i + 1]) * 256u + p[4 * i + 2]) * 256u + p[4 * i + 3];
            break;
        default:
            gl4a_set_error(ctx, GL_INVALID_ENUM, "glCallLists type %s", gl4a_enum_str(type));
            return;
        }
        id += cs->list_base;
        if (ctx->list_mode) {
            gl4a_dl_rec_glCallList(ctx, id);
            if (ctx->list_mode == GL_COMPILE)
                continue;
        }
        call_list(ctx, id);
    }
}

void GL4A_APIENTRY glListBase(GLuint base)
{
    COMPAT_CTX();
    cs->list_base = base;
}
