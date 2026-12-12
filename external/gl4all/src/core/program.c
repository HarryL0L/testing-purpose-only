/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Shader and program objects. Desktop GLSL is kept on the GL4ALL side and only
 * translated (per program, at link time) into driver shader objects. */
#include "gl4a_internal.h"
#include "compat/compat.h"
#include "shader/translate.h"

#include <ctype.h>
#include "shader_cache.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ATTACHED 32

struct gl4a_shader {
    GLuint name;
    GLenum type;
    char *source;      /* prepared source (legacy fixups applied) */
    char *raw_source;  /* app source for glGetShaderSource */
    char *log;
    bool compiled;
    bool delete_pending;
    int attach_count;
};

struct frag_binding {
    char *name;
    GLuint location, index;
};

struct attrib_binding {
    char *name;
    GLuint index;
};

/* Subroutines (lowered to int uniforms by the translator; see translate.cpp). */
struct sub_uniform {
    char *name, *type;
    int size;     /* 0 = not an array */
    int location; /* first subroutine uniform location */
};
struct sub_func {
    char *name;
    int index;
    char *types[8];
    int ntypes;
};
struct stage_subs {
    GLenum stage;
    struct sub_uniform *u;
    int nu;
    struct sub_func *f;
    int nf;
    int num_locations;
    GLuint values[256];
};

#define MAX_VARIANTS 6

/* A driver program: the application's program or one of its variants, with the
 * locations and last values of GL4ALL-private uniforms. */
struct es_prog {
    GLuint es;
    unsigned key; /* GL4A_VARIANT_* (0 = base) */
    bool failed;
    GLint loc_point_size, loc_clip_mask;
    GLint loc_blend_func, loc_blend_eq, loc_blend_color;
    GLint loc_depth_params, loc_logic_op;
    GLint loc_vp_xform, loc_vp_depth, loc_vp_rect; /* emulated viewport arrays */
    GLint loc_clip_ctl, last_clip_ctl;             /* emulated glClipControl */
    GLint loc_draw_params, loc_draw_indexed, loc_indirect_buf; /* draw parameters */
    GLint last_dp[4], last_indexed;
    bool indirect_unit_set;
    GLint loc_instance_bias;
    bool instance_bias_set;
    struct { int binding; GLint loc; } tbo[GL4A_SSBO_TBO_UNITS]; /* storage blocks as texel buffers */
    int num_tbo;
    bool tbo_units_set;
    unsigned vp_version;
    struct gl4a_context *vp_ctx;
    GLfloat last_point_size;
    GLint last_clip_mask, last_logic_op;
    GLfloat last_depth[4];
    unsigned blend_version;
    struct gl4a_context *state_ctx;
    GLint *loc_map; /* variants: base uniform location -> variant location */
    int loc_map_n;
    struct { GLint image, sampler, lod, last_lod; } *imgloc; /* per gl4a_program.imgfix */
    bool img_units_set;
    bool storage_writes; /* the driver program has storage blocks */
    bool image_buffers;  /* imageBuffer uniforms (may store to any buffer) */
};

struct gl4a_program {
    GLuint name;
    GLuint shaders[MAX_ATTACHED];
    int num_shaders;
    struct frag_binding *frag;
    int num_frag;
    struct attrib_binding *attribs; /* glBindAttribLocation (cache key) */
    int num_attribs;
    char **tf_varyings;             /* glTransformFeedbackVaryings (cache key) */
    int num_tf_varyings;
    GLenum tf_mode;
    bool linked, link_attempted;
    bool separable;
    bool delete_pending;
    int use_count; /* contexts that have the program current */
    char *log;
    char *label; /* glObjectLabel (profiling output) */

    /* the driver program and its draw-state variants */
    struct es_prog base;
    struct es_prog variants[MAX_VARIANTS];
    int num_variants;
    struct es_prog *active;        /* driver program used for the last draw */
    struct { GLenum stage; char *src; } *link_src; /* sources at link time (variants) */
    int num_link_src;
    bool fs_has_flat, has_gs_tess;

    char *dual_names[2]; /* lowered dual-source fragment outputs (index 0, index 1) */
    struct gl4a_image_fixup *imgfix; /* storage images the translation rewrote */
    int num_imgfix;
    char *bool_uniforms; /* see gl4a_link_result */
    char *auto_images;   /* see gl4a_link_result */
    char *xfb;           /* see gl4a_link_result */
    bool xfb_overrode;   /* the driver captures xfb rather than tf_varyings */
    /* Image uniforms. ES fixes an image's unit in the shader, so what the application
     * sets with glUniform1i is applied at draw time by rebinding es_unit. */
    struct image_uniform {
        char *name;
        GLint loc, es_unit, app_unit;
        bool array;
    } *imgu;
    int num_imgu;
    GLuint *app_to_es; /* active uniform index maps; NULL = identity */
    GLint *es_to_app;
    GLint num_app_uniforms;
    /* the same for buffer variables (padding members of storage blocks) */
    GLuint *bv_app_to_es;
    GLint *bv_es_to_app;
    GLint num_app_bvars;

    struct stage_subs subs[GL4A_MAX_STAGES];
    int num_sub_stages;
};

static void destroy_variants(struct gl4a_program *p);

static void free_image_fixups(struct gl4a_program *p)
{
    for (int i = 0; i < p->num_imgfix; i++) {
        free(p->imgfix[i].image);
        free(p->imgfix[i].sampler);
        free(p->imgfix[i].lod);
    }
    free(p->imgfix);
    p->imgfix = NULL;
    p->num_imgfix = 0;
}

static void set_image_fixups(struct gl4a_program *p, const struct gl4a_image_fixup *f, int n)
{
    free_image_fixups(p);
    if (!n)
        return;
    p->imgfix = calloc(n, sizeof(*f));
    for (int i = 0; i < n; i++) {
        p->imgfix[i] = f[i];
        p->imgfix[i].image = strdup(f[i].image);
        p->imgfix[i].sampler = f[i].sampler ? strdup(f[i].sampler) : NULL;
        p->imgfix[i].lod = f[i].lod ? strdup(f[i].lod) : NULL;
    }
    p->num_imgfix = n;
}

/* Locates the uniforms of the program's image fixups in a driver program. */
static void locate_images(struct gl4a_program *p, struct es_prog *e)
{
    free(e->imgloc);
    e->imgloc = NULL;
    e->img_units_set = false;
    if (!p->num_imgfix)
        return;
    e->imgloc = calloc(p->num_imgfix, sizeof(*e->imgloc));
    for (int i = 0; i < p->num_imgfix; i++) {
        const struct gl4a_image_fixup *f = &p->imgfix[i];
        e->imgloc[i].image = gl4a_es.glGetUniformLocation(e->es, f->image);
        e->imgloc[i].sampler = f->sampler ? gl4a_es.glGetUniformLocation(e->es, f->sampler) : -1;
        e->imgloc[i].lod = f->lod ? gl4a_es.glGetUniformLocation(e->es, f->lod) : -1;
        e->imgloc[i].last_lod = 0;
    }
}

static void free_image_uniforms(struct gl4a_program *p)
{
    for (int i = 0; i < p->num_imgu; i++)
        free(p->imgu[i].name);
    free(p->imgu);
    p->imgu = NULL;
    p->num_imgu = 0;
}

/* The unit declared for an image whose driver unit GL4ALL moved (name without an array
 * index), else -1. */
static int image_declared_unit(const struct gl4a_program *p, const char *name, size_t len)
{
    for (const char *line = p->auto_images; line && *line;) {
        const char *end = strchr(line, '\n');
        size_t n = end ? (size_t)(end - line) : strlen(line);
        if (n > len && line[len] == ' ' && strncmp(line, name, len) == 0)
            return atoi(line + len + 1);
        line += n + (end ? 1 : 0);
    }
    return -1;
}

static void locate_image_uniforms(struct gl4a_program *p)
{
    GLint n = 0;
    gl4a_es.glGetProgramiv(p->name, GL_ACTIVE_UNIFORMS, &n);
    for (GLint i = 0; i < n; i++) {
        char name[256];
        GLint size;
        GLenum type;
        gl4a_es.glGetActiveUniform(p->name, i, sizeof(name) - 16, NULL, &size, &type, name);
        if (type < GL_IMAGE_1D || type > GL_UNSIGNED_INT_IMAGE_2D_MULTISAMPLE_ARRAY)
            continue;
        char *br = strchr(name, '[');
        if (br)
            *br = 0;
        size_t len = strlen(name);
        int declared = image_declared_unit(p, name, len);
        p->imgu = realloc(p->imgu, (p->num_imgu + size) * sizeof(*p->imgu));
        for (GLint e = 0; e < size; e++) {
            char full[256];
            if (br)
                snprintf(full, sizeof(full), "%s[%d]", name, e);
            else
                snprintf(full, sizeof(full), "%s", name);
            struct image_uniform *u = &p->imgu[p->num_imgu++];
            u->name = strdup(full);
            u->loc = gl4a_es.glGetUniformLocation(p->name, full);
            u->es_unit = 0;
            gl4a_es.glGetUniformiv(p->name, u->loc, &u->es_unit);
            u->app_unit = declared >= 0 ? declared + e : u->es_unit;
            u->array = br != NULL;
        }
    }
}

struct pipeline {
    GLuint vs, fs;
};
static struct gl4a_map pipelines;

/* ------------------------------------------------------------ object tables */

static struct gl4a_shader *shader_get(GLuint name)
{
    pthread_mutex_lock(&gl4a_objs.lock);
    struct gl4a_shader *s = gl4a_map_get(&gl4a_objs.shaders, name);
    pthread_mutex_unlock(&gl4a_objs.lock);
    return s;
}

static struct gl4a_program *program_get(GLuint name)
{
    pthread_mutex_lock(&gl4a_objs.lock);
    struct gl4a_program *p = gl4a_map_get(&gl4a_objs.programs, name);
    pthread_mutex_unlock(&gl4a_objs.lock);
    return p;
}

static void shader_free(struct gl4a_shader *s)
{
    pthread_mutex_lock(&gl4a_objs.lock);
    gl4a_map_remove(&gl4a_objs.shaders, s->name);
    pthread_mutex_unlock(&gl4a_objs.lock);
    /* The driver object only reserves the name; release it last so the driver
     * cannot hand the name out again while GL4ALL still tracks the shader. */
    gl4a_es.glDeleteShader(s->name);
    free(s->source);
    free(s->raw_source);
    free(s->log);
    free(s);
}

static void shader_release(struct gl4a_shader *s)
{
    if (s && s->delete_pending && s->attach_count <= 0)
        shader_free(s);
}

static void set_str(char **dst, const char *src)
{
    free(*dst);
    *dst = src ? strdup(src) : NULL;
}

/* ------------------------------------------------------------ shaders */

static bool valid_stage(GLenum type)
{
    switch (type) {
    case GL_VERTEX_SHADER: case GL_FRAGMENT_SHADER: case GL_GEOMETRY_SHADER:
    case GL_TESS_CONTROL_SHADER: case GL_TESS_EVALUATION_SHADER: case GL_COMPUTE_SHADER:
        return true;
    }
    return false;
}

GLuint GL4A_APIENTRY glCreateShader(GLenum type)
{
    GET_CTX(0);
    if (!valid_stage(type)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glCreateShader(%s)", gl4a_enum_str(type));
        return 0;
    }
    /* The driver object only provides the name (shared namespace with programs). */
    GLuint name = gl4a_es.glCreateShader(type == GL_COMPUTE_SHADER ? type : GL_VERTEX_SHADER);
    if (!name)
        name = gl4a_es.glCreateShader(GL_VERTEX_SHADER);
    if (!name)
        return 0;
    struct gl4a_shader *s = calloc(1, sizeof(*s));
    s->name = name;
    s->type = type;
    pthread_mutex_lock(&gl4a_objs.lock);
    gl4a_map_put(&gl4a_objs.shaders, name, s);
    pthread_mutex_unlock(&gl4a_objs.lock);
    return name;
}

void GL4A_APIENTRY glDeleteShader(GLuint shader)
{
    GET_CTX();
    if (!shader)
        return;
    struct gl4a_shader *s = shader_get(shader);
    if (!s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glDeleteShader(%u)", shader);
        return;
    }
    s->delete_pending = true;
    shader_release(s);
}

GLboolean GL4A_APIENTRY glIsShader(GLuint shader)
{
    GET_CTX(GL_FALSE);
    /* shaders flagged for deletion are still shader objects until detached */
    return shader_get(shader) != NULL;
}

void GL4A_APIENTRY glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string,
                                  const GLint *length)
{
    GET_CTX();
    struct gl4a_shader *s = shader_get(shader);
    if (!s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glShaderSource(%u)", shader);
        return;
    }
    size_t total = 0;
    for (GLsizei i = 0; i < count; i++)
        if (string[i])
            total += length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
    char *raw = malloc(total + 1);
    char *p = raw;
    for (GLsizei i = 0; i < count; i++) {
        if (!string[i])
            continue;
        size_t n = length && length[i] >= 0 ? (size_t)length[i] : strlen(string[i]);
        memcpy(p, string[i], n);
        p += n;
    }
    *p = 0;
    free(s->raw_source);
    s->raw_source = raw;
    free(s->source);
    s->source = gl4a_glsl_prepare(s->type, string, length, count);
}

void GL4A_APIENTRY glCompileShader(GLuint shader)
{
    GET_CTX();
    struct gl4a_shader *s = shader_get(shader);
    if (!s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glCompileShader(%u)", shader);
        return;
    }
    char *log = NULL;
    struct gl4a_hash key;
    void *rec = NULL;
    size_t rec_size = 0;
    bool cached = false;
    if (s->source && gl4a_cache_enabled()) {
        gl4a_hash_begin(&key, "compile");
        gl4a_hash_u32(&key, s->type);
        gl4a_hash_str(&key, s->source);
        if (gl4a_cache_load(&key, &rec, &rec_size)) {
            struct gl4a_reader r = { rec, rec_size, 0 };
            uint32_t ok;
            if (gl4a_blob_get_u32(&r, &ok) && (log = gl4a_blob_get_str(&r))) {
                s->compiled = ok != 0;
                cached = true;
            }
            free(rec);
        }
    }
    if (!cached) {
        s->compiled = s->source && gl4a_glsl_compile_check(s->type, s->source, &log);
        if (s->source && gl4a_cache_enabled()) {
            struct gl4a_blob b;
            gl4a_blob_init(&b);
            gl4a_blob_put_u32(&b, s->compiled);
            gl4a_blob_put_str(&b, log);
            gl4a_cache_store(&key, b.data, b.size);
            free(b.data);
        }
    }
    free(s->log);
    s->log = log ? log : strdup("");
    if (!s->compiled) {
        GL4A_DEBUG("shader %u failed to compile:\n%s", shader, s->log);
        gl4a_dump_shader("failed source", s->type, s->source ? s->source : "");
    }
}

void GL4A_APIENTRY glGetShaderiv(GLuint shader, GLenum pname, GLint *params)
{
    GET_CTX();
    struct gl4a_shader *s = shader_get(shader);
    if (!s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetShaderiv(%u)", shader);
        return;
    }
    switch (pname) {
    case GL_SHADER_TYPE: *params = s->type; return;
    case GL_DELETE_STATUS: *params = s->delete_pending; return;
    case GL_COMPILE_STATUS: *params = s->compiled; return;
    case GL_INFO_LOG_LENGTH: *params = s->log && *s->log ? (GLint)strlen(s->log) + 1 : 0; return;
    case GL_SHADER_SOURCE_LENGTH:
        *params = s->raw_source ? (GLint)strlen(s->raw_source) + 1 : 0;
        return;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetShaderiv(%s)", gl4a_enum_str(pname));
}

static void copy_out(const char *src, GLsizei bufSize, GLsizei *length, GLchar *dst)
{
    if (!src)
        src = "";
    GLsizei n = (GLsizei)strlen(src);
    if (bufSize <= 0) {
        if (length)
            *length = 0;
        return;
    }
    if (n > bufSize - 1)
        n = bufSize - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
    if (length)
        *length = n;
}

void GL4A_APIENTRY glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length,
                                      GLchar *infoLog)
{
    GET_CTX();
    struct gl4a_shader *s = shader_get(shader);
    if (!s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetShaderInfoLog(%u)", shader);
        return;
    }
    copy_out(s->log, bufSize, length, infoLog);
}

void GL4A_APIENTRY glGetShaderSource(GLuint shader, GLsizei bufSize, GLsizei *length,
                                     GLchar *source)
{
    GET_CTX();
    struct gl4a_shader *s = shader_get(shader);
    if (!s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetShaderSource(%u)", shader);
        return;
    }
    copy_out(s->raw_source, bufSize, length, source);
}

void GL4A_APIENTRY glShaderBinary(GLsizei count, const GLuint *shaders, GLenum binaryformat,
                                  const void *binary, GLsizei length)
{
    GET_CTX();
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glShaderBinary: no binary formats supported");
}

/* ------------------------------------------------------------ programs */

GLuint GL4A_APIENTRY glCreateProgram(void)
{
    GET_CTX(0);
    GLuint name = gl4a_es.glCreateProgram();
    if (!name)
        return 0;
    struct gl4a_program *p = calloc(1, sizeof(*p));
    p->name = name;
    p->base.es = name;
    p->active = &p->base;
    pthread_mutex_lock(&gl4a_objs.lock);
    gl4a_map_put(&gl4a_objs.programs, name, p);
    pthread_mutex_unlock(&gl4a_objs.lock);
    return name;
}

static void program_free(struct gl4a_program *p)
{
    for (int i = 0; i < p->num_shaders; i++) {
        struct gl4a_shader *s = shader_get(p->shaders[i]);
        if (s) {
            s->attach_count--;
            shader_release(s);
        }
    }
    for (int i = 0; i < p->num_frag; i++)
        free(p->frag[i].name);
    free(p->frag);
    for (int i = 0; i < p->num_attribs; i++)
        free(p->attribs[i].name);
    free(p->attribs);
    for (int i = 0; i < p->num_tf_varyings; i++)
        free(p->tf_varyings[i]);
    free(p->tf_varyings);
    free(p->log);
    free(p->label);
    free(p->dual_names[0]);
    free(p->dual_names[1]);
    destroy_variants(p);
    free(p->base.imgloc);
    free_image_uniforms(p);
    free(p->auto_images);
    free(p->xfb);
    free_image_fixups(p);
    for (int i = 0; i < p->num_link_src; i++)
        free(p->link_src[i].src);
    free(p->link_src);
    for (int i = 0; i < p->num_sub_stages; i++) {
        struct stage_subs *ss = &p->subs[i];
        for (int k = 0; k < ss->nu; k++) {
            free(ss->u[k].name);
            free(ss->u[k].type);
        }
        for (int k = 0; k < ss->nf; k++) {
            free(ss->f[k].name);
            for (int t = 0; t < ss->f[k].ntypes; t++)
                free(ss->f[k].types[t]);
        }
        free(ss->u);
        free(ss->f);
    }
    free(p->bool_uniforms);
    free(p->app_to_es);
    free(p->es_to_app);
    free(p->bv_app_to_es);
    free(p->bv_es_to_app);
    pthread_mutex_lock(&gl4a_objs.lock);
    gl4a_map_remove(&gl4a_objs.programs, p->name);
    pthread_mutex_unlock(&gl4a_objs.lock);
    free(p);
}

void GL4A_APIENTRY glDeleteProgram(GLuint program)
{
    GET_CTX();
    if (!program)
        return;
    struct gl4a_program *p = program_get(program);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glDeleteProgram(%u)", program);
        return;
    }
    gl4a_es.glDeleteProgram(program);
    gl4a_compat_program_deleted(program);
    pthread_mutex_lock(&gl4a_objs.lock);
    bool in_use = p->use_count > 0;
    p->delete_pending = true; /* freed once no context has it current */
    pthread_mutex_unlock(&gl4a_objs.lock);
    if (!in_use)
        program_free(p);
}

GLboolean GL4A_APIENTRY glIsProgram(GLuint program)
{
    GET_CTX(GL_FALSE);
    /* programs flagged for deletion remain program objects while in use */
    return program_get(program) != NULL;
}

void GL4A_APIENTRY glAttachShader(GLuint program, GLuint shader)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    struct gl4a_shader *s = shader_get(shader);
    if (!p || !s) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glAttachShader(%u, %u)", program, shader);
        return;
    }
    for (int i = 0; i < p->num_shaders; i++) {
        if (p->shaders[i] == shader) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "shader %u already attached", shader);
            return;
        }
    }
    if (p->num_shaders == MAX_ATTACHED) {
        gl4a_set_error(ctx, GL_OUT_OF_MEMORY, "too many attached shaders");
        return;
    }
    p->shaders[p->num_shaders++] = shader;
    s->attach_count++;
}

void GL4A_APIENTRY glDetachShader(GLuint program, GLuint shader)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glDetachShader(%u)", program);
        return;
    }
    for (int i = 0; i < p->num_shaders; i++) {
        if (p->shaders[i] != shader)
            continue;
        p->shaders[i] = p->shaders[--p->num_shaders];
        struct gl4a_shader *s = shader_get(shader);
        if (s) {
            s->attach_count--;
            shader_release(s);
        }
        return;
    }
    gl4a_set_error(ctx, GL_INVALID_OPERATION, "shader %u not attached", shader);
}

void GL4A_APIENTRY glGetAttachedShaders(GLuint program, GLsizei maxCount, GLsizei *count,
                                        GLuint *shaders)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetAttachedShaders(%u)", program);
        return;
    }
    GLsizei n = 0;
    for (int i = 0; i < p->num_shaders && n < maxCount; i++)
        shaders[n++] = p->shaders[i];
    if (count)
        *count = n;
}

void GL4A_APIENTRY glBindFragDataLocationIndexed(GLuint program, GLuint colorNumber, GLuint index,
                                                 const GLchar *name)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (!p || !name) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glBindFragDataLocation(%u)", program);
        return;
    }
    if (strncmp(name, "gl_", 3) == 0) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot bind built-in %s", name);
        return;
    }
    for (int i = 0; i < p->num_frag; i++) {
        if (strcmp(p->frag[i].name, name) == 0) {
            p->frag[i].location = colorNumber;
            p->frag[i].index = index;
            return;
        }
    }
    p->frag = realloc(p->frag, sizeof(*p->frag) * (p->num_frag + 1));
    p->frag[p->num_frag].name = strdup(name);
    p->frag[p->num_frag].location = colorNumber;
    p->frag[p->num_frag].index = index;
    p->num_frag++;
}

void GL4A_APIENTRY glBindFragDataLocation(GLuint program, GLuint color, const GLchar *name)
{
    glBindFragDataLocationIndexed(program, color, 0, name);
}

GLint GL4A_APIENTRY glGetFragDataLocation(GLuint program, const GLchar *name)
{
    GET_CTX(-1);
    struct gl4a_program *p = program_get(program);
    if (p && name && ((p->dual_names[0] && strcmp(p->dual_names[0], name) == 0) ||
                      (p->dual_names[1] && strcmp(p->dual_names[1], name) == 0)))
        return 0; /* lowered dual-source outputs both live at location 0 */
    return gl4a_es.glGetFragDataLocation(program, name);
}

GLint GL4A_APIENTRY glGetFragDataIndex(GLuint program, const GLchar *name)
{
    GET_CTX(-1);
    struct gl4a_program *p = program_get(program);
    if (!p)
        return -1;
    if (p->dual_names[1] && strcmp(p->dual_names[1], name) == 0)
        return 1;
    if (p->dual_names[0] && strcmp(p->dual_names[0], name) == 0)
        return 0;
    if (gl4a_es.glGetFragDataLocation(program, name) < 0)
        return -1;
    for (int i = 0; i < p->num_frag; i++)
        if (strcmp(p->frag[i].name, name) == 0)
            return p->frag[i].index;
    return 0;
}

GLint GL4A_APIENTRY glGetProgramResourceLocationIndex(GLuint program, GLenum programInterface,
                                                      const GLchar *name)
{
    return glGetFragDataIndex(program, name);
}

void GL4A_APIENTRY glProgramParameteri(GLuint program, GLenum pname, GLint value)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (p && pname == GL_PROGRAM_SEPARABLE)
        p->separable = value != 0;
    gl4a_es.glProgramParameteri(program, pname, value);
}

static void apply_uniform_init(GLuint program, const struct gl4a_uniform_init *u)
{
    GLint loc = gl4a_es.glGetUniformLocation(program, u->name);
    if (loc < 0)
        return;
    int n = u->rows;
    if (u->columns > 1) {
        if (u->kind != GL4A_UNI_FLOAT)
            return;
        if (u->columns == 2 && n == 2) gl4a_es.glUniformMatrix2fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 3 && n == 3) gl4a_es.glUniformMatrix3fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 4 && n == 4) gl4a_es.glUniformMatrix4fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 2 && n == 3) gl4a_es.glUniformMatrix2x3fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 2 && n == 4) gl4a_es.glUniformMatrix2x4fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 3 && n == 2) gl4a_es.glUniformMatrix3x2fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 3 && n == 4) gl4a_es.glUniformMatrix3x4fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 4 && n == 2) gl4a_es.glUniformMatrix4x2fv(loc, 1, GL_FALSE, u->v.f);
        else if (u->columns == 4 && n == 3) gl4a_es.glUniformMatrix4x3fv(loc, 1, GL_FALSE, u->v.f);
        return;
    }
    switch (u->kind) {
    case GL4A_UNI_FLOAT:
        if (n == 1) gl4a_es.glUniform1fv(loc, 1, u->v.f);
        else if (n == 2) gl4a_es.glUniform2fv(loc, 1, u->v.f);
        else if (n == 3) gl4a_es.glUniform3fv(loc, 1, u->v.f);
        else gl4a_es.glUniform4fv(loc, 1, u->v.f);
        break;
    case GL4A_UNI_INT:
    case GL4A_UNI_BOOL:
        if (n == 1) gl4a_es.glUniform1iv(loc, 1, u->v.i);
        else if (n == 2) gl4a_es.glUniform2iv(loc, 1, u->v.i);
        else if (n == 3) gl4a_es.glUniform3iv(loc, 1, u->v.i);
        else gl4a_es.glUniform4iv(loc, 1, u->v.i);
        break;
    case GL4A_UNI_UINT:
        if (n == 1) gl4a_es.glUniform1uiv(loc, 1, u->v.u);
        else if (n == 2) gl4a_es.glUniform2uiv(loc, 1, u->v.u);
        else if (n == 3) gl4a_es.glUniform3uiv(loc, 1, u->v.u);
        else gl4a_es.glUniform4uiv(loc, 1, u->v.u);
        break;
    }
}

/* Finds the GL4ALL-private uniforms of a driver program. */
static void locate_private(struct es_prog *e)
{
    GLuint es = e->es;
    e->loc_point_size = gl4a_es.glGetUniformLocation(es, "gl4a_PointSize");
    e->loc_clip_mask = gl4a_es.glGetUniformLocation(es, "gl4a_ClipMask");
    e->loc_blend_func = gl4a_es.glGetUniformLocation(es, "gl4a_BlendFunc");
    e->loc_blend_eq = gl4a_es.glGetUniformLocation(es, "gl4a_BlendEq");
    e->loc_blend_color = gl4a_es.glGetUniformLocation(es, "gl4a_BlendColor");
    e->loc_depth_params = gl4a_es.glGetUniformLocation(es, "gl4a_DepthParams");
    e->loc_logic_op = gl4a_es.glGetUniformLocation(es, "gl4a_LogicOp");
    e->loc_draw_params = gl4a_es.glGetUniformLocation(es, "gl4a_DrawParams");
    e->loc_draw_indexed = gl4a_es.glGetUniformLocation(es, "gl4a_DrawIndexed");
    e->loc_indirect_buf = gl4a_es.glGetUniformLocation(es, "gl4a_IndirectBuf");
    e->last_dp[0] = e->last_dp[1] = e->last_dp[2] = e->last_dp[3] = 0;
    e->last_indexed = 0;
    e->indirect_unit_set = false;
    e->loc_instance_bias = gl4a_es.glGetUniformLocation(es, "gl4a_InstanceBias");
    e->instance_bias_set = false;
    e->loc_clip_ctl = gl4a_es.glGetUniformLocation(es, "gl4a_ClipCtl");
    e->last_clip_ctl = 0; /* uniforms start at 0 = GL default */
    e->loc_vp_xform = gl4a_es.glGetUniformLocation(es, "gl4a_VpXform");
    e->loc_vp_depth = gl4a_es.glGetUniformLocation(es, "gl4a_VpDepth");
    e->loc_vp_rect = gl4a_es.glGetUniformLocation(es, "gl4a_VpRect");
    e->vp_ctx = NULL;
    e->num_tbo = 0;
    e->tbo_units_set = false;
    if (gl4a_caps.ssbo_texel_buffers) {
        GLint n = 0;
        gl4a_es.glGetProgramiv(es, GL_ACTIVE_UNIFORMS, &n);
        for (GLint i = 0; i < n; i++) {
            char name[64];
            GLint size;
            GLenum type;
            int binding;
            gl4a_es.glGetActiveUniform(es, i, sizeof(name), NULL, &size, &type, name);
            if (sscanf(name, "gl4a_ssbo%d", &binding) == 1 && e->num_tbo < GL4A_SSBO_TBO_UNITS) {
                e->tbo[e->num_tbo].binding = binding;
                e->tbo[e->num_tbo++].loc = gl4a_es.glGetUniformLocation(es, name);
            }
        }
    }
    /* what the GPU may write (buffer shadows, see buffer.c) */
    e->storage_writes = false;
    e->image_buffers = false;
    if (gl4a_es.glGetProgramInterfaceiv && gl4a_es.glGetProgramResourceiv) {
        GLint nb = 0;
        gl4a_es.glGetProgramInterfaceiv(es, GL_SHADER_STORAGE_BLOCK, GL_ACTIVE_RESOURCES, &nb);
        /* blocks the driver does not support in a stage were turned into texel
         * buffers there, so any remaining reference can write */
        e->storage_writes = nb > 0;
        GLint nu = 0;
        gl4a_es.glGetProgramiv(es, GL_ACTIVE_UNIFORMS, &nu);
        for (GLint i = 0; i < nu && !e->image_buffers; i++) {
            GLint size;
            GLenum type = 0;
            char name[8];
            gl4a_es.glGetActiveUniform(es, i, sizeof(name), NULL, &size, &type, name);
            e->image_buffers = type == GL_IMAGE_BUFFER || type == GL_INT_IMAGE_BUFFER ||
                               type == GL_UNSIGNED_INT_IMAGE_BUFFER;
        }
    }
    e->last_point_size = -1.0f;
    e->last_clip_mask = -1;
    e->last_logic_op = -1;
    e->last_depth[0] = -1e30f;
    e->state_ctx = NULL;
}

static void destroy_variants(struct gl4a_program *p)
{
    for (int i = 0; i < p->num_variants; i++) {
        if (p->variants[i].es && !gl4a_drv.exiting) {
            gl4a_es.glDeleteProgram(p->variants[i].es);
            gl4a_compat_program_deleted(p->variants[i].es);
        }
        free(p->variants[i].loc_map);
        free(p->variants[i].imgloc);
    }
    memset(p->variants, 0, sizeof(p->variants));
    p->num_variants = 0;
    p->active = &p->base;
}

/* GL4ALL's own uniforms and the padding members of blocks (see gl4a_spv_pad_block_offsets) */
static bool private_name(const char *name)
{
    return strncmp(name, "gl4a_", 5) == 0 || strstr(name, ".gl4a_pad") != NULL;
}

/* Index maps that hide the private resources among the n of an interface; leaves
 * them NULL (identity) if there are none. Returns the number the application sees. */
static GLint build_index_map(GLuint prog, GLenum iface, GLint n, GLuint **app_to_es,
                             GLint **es_to_app)
{
    GLuint *a2e = calloc(n ? n : 1, sizeof(GLuint));
    GLint *e2a = calloc(n ? n : 1, sizeof(GLint));
    GLint k = 0;
    for (GLint i = 0; i < n; i++) {
        char name[300];
        name[0] = 0;
        if (iface == GL_UNIFORM) {
            GLint size;
            GLenum type;
            gl4a_es.glGetActiveUniform(prog, i, sizeof(name), NULL, &size, &type, name);
        } else {
            gl4a_es.glGetProgramResourceName(prog, iface, i, sizeof(name), NULL, name);
        }
        if (private_name(name)) {
            e2a[i] = -1;
            continue;
        }
        e2a[i] = k;
        a2e[k++] = i;
    }
    if (k == n) {
        free(a2e);
        free(e2a);
        a2e = NULL;
        e2a = NULL;
    }
    *app_to_es = a2e;
    *es_to_app = e2a;
    return k;
}

/* Locates GL4ALL-private uniforms and builds index maps that hide them. */
static void program_post_link(struct gl4a_program *p)
{
    free(p->app_to_es);
    free(p->es_to_app);
    free(p->bv_app_to_es);
    free(p->bv_es_to_app);
    p->app_to_es = NULL;
    p->es_to_app = NULL;
    p->bv_app_to_es = NULL;
    p->bv_es_to_app = NULL;
    p->num_app_uniforms = 0;
    p->num_app_bvars = 0;
    p->base.es = p->name;
    destroy_variants(p);
    free_image_uniforms(p);
    if (!p->linked)
        return;
    locate_private(&p->base);
    locate_images(p, &p->base);
    locate_image_uniforms(p);
    GLint n = 0;
    gl4a_es.glGetProgramiv(p->name, GL_ACTIVE_UNIFORMS, &n);
    p->num_app_uniforms = build_index_map(p->name, GL_UNIFORM, n, &p->app_to_es, &p->es_to_app);
    n = 0;
    if (gl4a_es.glGetProgramInterfaceiv)
        gl4a_es.glGetProgramInterfaceiv(p->name, GL_BUFFER_VARIABLE, GL_ACTIVE_RESOURCES, &n);
    p->num_app_bvars =
        build_index_map(p->name, GL_BUFFER_VARIABLE, n, &p->bv_app_to_es, &p->bv_es_to_app);
}

static void append_log(char **log, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void append_log(char **log, const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    size_t old = *log ? strlen(*log) : 0;
    *log = realloc(*log, old + strlen(buf) + 1);
    strcpy(*log + old, buf);
}

static char *es_shader_log(GLuint s)
{
    GLint len = 0;
    gl4a_es.glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
    char *l = calloc(1, len + 1);
    if (len)
        gl4a_es.glGetShaderInfoLog(s, len, NULL, l);
    return l;
}

void GL4A_APIENTRY glBindAttribLocation(GLuint program, GLuint index, const GLchar *name)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (p && name) {
        int i = 0;
        for (; i < p->num_attribs && strcmp(p->attribs[i].name, name); i++)
            ;
        if (i == p->num_attribs) {
            p->attribs = realloc(p->attribs, sizeof(*p->attribs) * (p->num_attribs + 1));
            p->attribs[p->num_attribs++].name = strdup(name);
        }
        p->attribs[i].index = index;
    }
    gl4a_es.glBindAttribLocation(program, index, name);
}

void GL4A_APIENTRY glTransformFeedbackVaryings(GLuint program, GLsizei count,
                                               const GLchar *const *varyings, GLenum bufferMode)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    GLint max_separate = 0;
    gl4a_es.glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, &max_separate);
    if (count < 0 || (bufferMode == GL_SEPARATE_ATTRIBS && count > max_separate)) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glTransformFeedbackVaryings: count %d", count);
        return;
    }
    if (bufferMode != GL_SEPARATE_ATTRIBS && bufferMode != GL_INTERLEAVED_ATTRIBS) {
        gl4a_es.glTransformFeedbackVaryings(program, count, varyings, bufferMode);
        return; /* the driver reports it */
    }
    if (p) {
        for (int i = 0; i < p->num_tf_varyings; i++)
            free(p->tf_varyings[i]);
        free(p->tf_varyings);
        p->tf_varyings = calloc(count > 0 ? count : 1, sizeof(char *));
        for (GLsizei i = 0; i < count; i++)
            p->tf_varyings[i] = strdup(varyings[i]);
        p->num_tf_varyings = count;
        p->tf_mode = bufferMode;
    }
    gl4a_es.glTransformFeedbackVaryings(program, count, varyings, bufferMode);
}

/* ------------------------------------------------------------ transform feedback layout */

#define XFB_MAX_BUFFERS 4

/* A captured output, from xfb_* qualifiers or from glTransformFeedbackVaryings. */
struct xfb_out {
    char name[128];     /* for the driver's glTransformFeedbackVaryings */
    char app_name[128]; /* in program queries */
    int buffer, offset, bytes;
    bool dbl;
    GLenum type;
    int array_size; /* 0: not an array */
};

static int xfb_parse(const char *xfb, struct xfb_out **outs, int *stride)
{
    int n = 0, cap = 0;
    *outs = NULL;
    for (const char *l = xfb; l && *l;) {
        const char *e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        char line[200];
        snprintf(line, sizeof(line), "%.*s", (int)len, l);
        int b, o, sz, d, ty, arr;
        char name[128], app[128];
        if (sscanf(line, "v %d %d %d %d %d %d %127s %127s", &b, &o, &sz, &d, &ty, &arr, name, app) == 8) {
            if (n == cap) {
                cap = cap ? cap * 2 : 8;
                *outs = realloc(*outs, cap * sizeof(**outs));
            }
            struct xfb_out *x = &(*outs)[n++];
            snprintf(x->name, sizeof(x->name), "%s", name);
            snprintf(x->app_name, sizeof(x->app_name), "%s", app);
            x->buffer = b;
            x->offset = o;
            x->bytes = sz;
            x->dbl = d != 0;
            x->type = (GLenum)ty;
            x->array_size = arr;
        } else if (sscanf(line, "s %d %d", &b, &o) == 2 && b >= 0 && b < XFB_MAX_BUFFERS) {
            stride[b] = o;
        }
        l = e ? e + 1 : l + len;
    }
    return n;
}

/* Hands the shader's xfb layout to the driver as glTransformFeedbackVaryings. ES
 * captures one buffer packed, or one variable per buffer: other layouts are captured
 * packed. Without an xfb layout, restores the application's varyings. */
/* The application's glTransformFeedbackVaryings, with gl_PointSize renamed when the
 * last stage writes it as a varying (gl4a_link_result.point_size_varying). */
static void set_tf_varyings(GLuint prog, struct gl4a_program *p, bool point_size_varying)
{
    const char *names[64];
    int n = p->num_tf_varyings < 64 ? p->num_tf_varyings : 64;
    bool renamed = false;
    for (int i = 0; i < n; i++) {
        names[i] = p->tf_varyings[i];
        if (point_size_varying && !strcmp(names[i], "gl_PointSize")) {
            names[i] = "gl4a_PointSize";
            renamed = true;
        }
    }
    gl4a_es.glTransformFeedbackVaryings(prog, n, names, n ? p->tf_mode : GL_INTERLEAVED_ATTRIBS);
    if (renamed)
        p->xfb_overrode = true; /* the next link sets the application's names again */
}

static void apply_xfb(GLuint prog, struct gl4a_program *p, const char *xfb,
                      bool point_size_varying)
{
    struct xfb_out *v;
    int stride[XFB_MAX_BUFFERS] = { 0 };
    int n = xfb_parse(xfb, &v, stride);
    if (!n) {
        bool overrode = p->xfb_overrode;
        p->xfb_overrode = false;
        if (overrode || point_size_varying)
            set_tf_varyings(prog, p, point_size_varying);
        free(v);
        return;
    }
    const char *names[64];
    int num = 0, buffers = 0, last = -1, end = 0;
    bool exact = true;
    for (int i = 0; i < n; i++)
        if (v[i].buffer != last) {
            buffers++;
            last = v[i].buffer;
        }
    bool separate = buffers > 1;
    last = -1;
    for (int i = 0; i < n && num < 64; i++) {
        bool first = v[i].buffer != last;
        if (separate && !first) {
            exact = false; /* ES separate mode: one variable per buffer */
            continue;
        }
        if (first)
            end = 0;
        exact &= v[i].offset == end && !v[i].dbl &&
                 v[i].buffer == (separate ? num : 0);
        end = v[i].offset + v[i].bytes;
        last = v[i].buffer;
        names[num++] = v[i].name;
        if (i + 1 == n || v[i + 1].buffer != v[i].buffer)
            exact &= !stride[v[i].buffer] || stride[v[i].buffer] == end;
    }
    if (!exact)
        GL4A_WARN_ONCE("program %u: the driver cannot capture this xfb layout exactly "
                       "(gaps, strides, doubles or several variables per buffer); "
                       "capturing it packed", p->name);
    gl4a_es.glTransformFeedbackVaryings(prog, num, names,
                                        separate ? GL_SEPARATE_ATTRIBS : GL_INTERLEAVED_ATTRIBS);
    p->xfb_overrode = true;
    free(v);
}

static int type_components(GLenum type);

/* The captured outputs and buffer strides, in the driver's varying order. */
static int xfb_layout(struct gl4a_program *p, struct xfb_out **outs, int *stride)
{
    for (int b = 0; b < XFB_MAX_BUFFERS; b++)
        stride[b] = 0;
    if (p->xfb) {
        int declared[XFB_MAX_BUFFERS];
        memcpy(declared, stride, sizeof(declared));
        int n = xfb_parse(p->xfb, outs, declared);
        /* buffers without a declared stride: the end of the last output */
        for (int i = 0; i < n; i++) {
            struct xfb_out *x = &(*outs)[i];
            int align = x->dbl ? 8 : 4;
            int end = (x->offset + x->bytes + align - 1) / align * align;
            if (x->buffer < XFB_MAX_BUFFERS && stride[x->buffer] < end)
                stride[x->buffer] = end;
        }
        for (int b = 0; b < XFB_MAX_BUFFERS; b++)
            if (declared[b])
                stride[b] = declared[b];
        return n;
    }
    GLint n = 0, mode = GL_INTERLEAVED_ATTRIBS;
    gl4a_es.glGetProgramiv(p->name, GL_TRANSFORM_FEEDBACK_VARYINGS, &n);
    gl4a_es.glGetProgramiv(p->name, GL_TRANSFORM_FEEDBACK_BUFFER_MODE, &mode);
    *outs = calloc(n ? n : 1, sizeof(**outs));
    int offset = 0;
    for (GLint i = 0; i < n; i++) {
        struct xfb_out *x = &(*outs)[i];
        GLsizei size = 0;
        GLenum type = 0;
        gl4a_es.glGetTransformFeedbackVarying(p->name, i, sizeof(x->name), NULL, &size, &type,
                                              x->name);
        memcpy(x->app_name, x->name, sizeof(x->app_name));
        x->bytes = size * type_components(type) * 4;
        x->type = type;
        x->array_size = size > 1 ? size : 0;
        x->buffer = mode == GL_SEPARATE_ATTRIBS ? i : 0;
        x->offset = mode == GL_SEPARATE_ATTRIBS ? 0 : offset;
        offset = x->offset + x->bytes;
        if (x->buffer < XFB_MAX_BUFFERS)
            stride[x->buffer] = offset;
    }
    return n;
}

/* Index of the captured output named name ("a" or "a[0]" for an array), -1 if none. */
static int xfb_find(const struct xfb_out *v, int n, const char *name)
{
    for (int i = 0; i < n; i++) {
        size_t len = strlen(v[i].app_name);
        if (!strcmp(v[i].app_name, name) ||
            (v[i].array_size && !strncmp(v[i].app_name, name, len) && !strcmp(name + len, "[0]")))
            return i;
    }
    return -1;
}

/* Index of buffer among the buffers that capture something, -1 if none. */
static int xfb_buffer_index(const struct xfb_out *v, int n, int buffer)
{
    int idx = -1, last = -1;
    bool found = false;
    for (int b = 0; b < XFB_MAX_BUFFERS && !found; b++)
        for (int i = 0; i < n; i++)
            if (v[i].buffer == b) {
                if (b != last)
                    idx++;
                last = b;
                found = b == buffer;
                break;
            }
    return found ? idx : -1;
}

/* Binding of the index-th buffer that captures something, -1 if none. */
static int xfb_buffer_at(const struct xfb_out *v, int n, int index)
{
    for (int b = 0; b < XFB_MAX_BUFFERS; b++)
        if (xfb_buffer_index(v, n, b) == index)
            return b;
    return -1;
}

/* ------------------------------------------------------------ subroutines */

static struct stage_subs *stage_subs(struct gl4a_program *p, GLenum stage)
{
    for (int i = 0; i < p->num_sub_stages; i++)
        if (p->subs[i].stage == stage)
            return &p->subs[i];
    return NULL;
}

/* Rebuilds the subroutine tables from the translator's metadata comments. */
static void parse_subroutines(struct gl4a_program *p)
{
    for (int i = 0; i < p->num_sub_stages; i++) {
        struct stage_subs *ss = &p->subs[i];
        for (int k = 0; k < ss->nu; k++) {
            free(ss->u[k].name);
            free(ss->u[k].type);
        }
        for (int k = 0; k < ss->nf; k++) {
            free(ss->f[k].name);
            for (int t = 0; t < ss->f[k].ntypes; t++)
                free(ss->f[k].types[t]);
        }
        free(ss->u);
        free(ss->f);
    }
    memset(p->subs, 0, sizeof(p->subs));
    p->num_sub_stages = 0;
    for (int i = 0; i < p->num_shaders; i++) {
        struct gl4a_shader *sh = shader_get(p->shaders[i]);
        if (!sh || !sh->source || !strstr(sh->source, "//gl4a-sub-"))
            continue;
        struct stage_subs *ss = stage_subs(p, sh->type);
        if (!ss) {
            if (p->num_sub_stages == GL4A_MAX_STAGES)
                continue;
            ss = &p->subs[p->num_sub_stages++];
            ss->stage = sh->type;
        }
        for (const char *line = strstr(sh->source, "//gl4a-sub-"); line;
             line = strstr(line + 1, "//gl4a-sub-")) {
            char name[128], type[128], rest[512];
            int size, loc, index;
            if (sscanf(line, "//gl4a-sub-uniform %127s %d %d %127s", name, &size, &loc, type) == 4) {
                ss->u = realloc(ss->u, sizeof(*ss->u) * (ss->nu + 1));
                ss->u[ss->nu].name = strdup(name);
                ss->u[ss->nu].type = strdup(type);
                ss->u[ss->nu].size = size;
                ss->u[ss->nu].location = loc;
                ss->nu++;
            } else if (sscanf(line, "//gl4a-sub-func %127s %d %511[^\n]", name, &index, rest) >= 2) {
                ss->f = realloc(ss->f, sizeof(*ss->f) * (ss->nf + 1));
                struct sub_func *f = &ss->f[ss->nf++];
                memset(f, 0, sizeof(*f));
                f->name = strdup(name);
                f->index = index;
                char *save = NULL;
                for (char *tok = strtok_r(rest, " ", &save); tok && f->ntypes < 8;
                     tok = strtok_r(NULL, " ", &save))
                    f->types[f->ntypes++] = strdup(tok);
            }
        }
        /* subroutine uniform locations: explicit ones first, then in declaration order */
        bool used[256] = { false };
        for (int k = 0; k < ss->nu; k++)
            if (ss->u[k].location >= 0)
                for (int e = 0; e < (ss->u[k].size ? ss->u[k].size : 1) && ss->u[k].location + e < 256; e++)
                    used[ss->u[k].location + e] = true;
        int next = 0;
        for (int k = 0; k < ss->nu; k++) {
            int n = ss->u[k].size ? ss->u[k].size : 1;
            if (ss->u[k].location < 0) {
                while (next < 256) {
                    bool free_run = true;
                    for (int e = 0; e < n; e++)
                        free_run &= next + e < 256 && !used[next + e];
                    if (free_run)
                        break;
                    next++;
                }
                ss->u[k].location = next;
                for (int e = 0; e < n && next + e < 256; e++)
                    used[next + e] = true;
            }
            if (ss->u[k].location + n > ss->num_locations)
                ss->num_locations = ss->u[k].location + n;
        }
    }
}

GLuint GL4A_APIENTRY glGetSubroutineIndex(GLuint program, GLenum shadertype, const GLchar *name)
{
    GET_CTX(GL_INVALID_INDEX);
    struct gl4a_program *p = program_get(program);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    for (int i = 0; ss && i < ss->nf; i++)
        if (strcmp(ss->f[i].name, name) == 0)
            return (GLuint)ss->f[i].index;
    return GL_INVALID_INDEX;
}

GLint GL4A_APIENTRY glGetSubroutineUniformLocation(GLuint program, GLenum shadertype,
                                                   const GLchar *name)
{
    GET_CTX(-1);
    struct gl4a_program *p = program_get(program);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    for (int i = 0; ss && i < ss->nu; i++)
        if (strcmp(ss->u[i].name, name) == 0)
            return ss->u[i].location;
    return -1;
}

void GL4A_APIENTRY glGetProgramStageiv(GLuint program, GLenum shadertype, GLenum pname,
                                       GLint *values)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    int v = 0;
    switch (pname) {
    case GL_ACTIVE_SUBROUTINE_UNIFORMS: v = ss ? ss->nu : 0; break;
    case GL_ACTIVE_SUBROUTINE_UNIFORM_LOCATIONS: v = ss ? ss->num_locations : 0; break;
    case GL_ACTIVE_SUBROUTINES: v = ss ? ss->nf : 0; break;
    case GL_ACTIVE_SUBROUTINE_UNIFORM_MAX_LENGTH:
        for (int i = 0; ss && i < ss->nu; i++)
            v = GL4A_MAX(v, (int)strlen(ss->u[i].name) + 1);
        break;
    case GL_ACTIVE_SUBROUTINE_MAX_LENGTH:
        for (int i = 0; ss && i < ss->nf; i++)
            v = GL4A_MAX(v, (int)strlen(ss->f[i].name) + 1);
        break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetProgramStageiv(%s)", gl4a_enum_str(pname));
        return;
    }
    *values = v;
}

void GL4A_APIENTRY glGetActiveSubroutineName(GLuint program, GLenum shadertype, GLuint index,
                                             GLsizei bufSize, GLsizei *length, GLchar *name)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    for (int i = 0; ss && i < ss->nf; i++) {
        if ((GLuint)ss->f[i].index == index) {
            copy_out(ss->f[i].name, bufSize, length, name);
            return;
        }
    }
    gl4a_set_error(ctx, GL_INVALID_VALUE, "no active subroutine %u", index);
}

void GL4A_APIENTRY glGetActiveSubroutineUniformName(GLuint program, GLenum shadertype,
                                                    GLuint index, GLsizei bufSize,
                                                    GLsizei *length, GLchar *name)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    if (!ss || index >= (GLuint)ss->nu) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "no active subroutine uniform %u", index);
        return;
    }
    copy_out(ss->u[index].name, bufSize, length, name);
}

void GL4A_APIENTRY glGetActiveSubroutineUniformiv(GLuint program, GLenum shadertype,
                                                  GLuint index, GLenum pname, GLint *values)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    if (!ss || index >= (GLuint)ss->nu) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "no active subroutine uniform %u", index);
        return;
    }
    const struct sub_uniform *u = &ss->u[index];
    int n = 0;
    switch (pname) {
    case GL_NUM_COMPATIBLE_SUBROUTINES:
    case GL_COMPATIBLE_SUBROUTINES:
        for (int i = 0; i < ss->nf; i++)
            for (int t = 0; t < ss->f[i].ntypes; t++)
                if (strcmp(ss->f[i].types[t], u->type) == 0) {
                    if (pname == GL_COMPATIBLE_SUBROUTINES)
                        values[n] = ss->f[i].index;
                    n++;
                }
        if (pname == GL_NUM_COMPATIBLE_SUBROUTINES)
            *values = n;
        return;
    case GL_UNIFORM_SIZE: *values = u->size ? u->size : 1; return;
    case GL_UNIFORM_NAME_LENGTH: *values = (GLint)strlen(u->name) + 1; return;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetActiveSubroutineUniformiv(%s)", gl4a_enum_str(pname));
}

static struct gl4a_program *program_for_stage(struct gl4a_context *ctx, GLenum stage)
{
    if (ctx->current_program)
        return ctx->bound_program;
    if (!ctx->program_pipeline)
        return NULL;
    GLint prog = 0;
    GLenum q = stage == GL_VERTEX_SHADER ? GL_VERTEX_SHADER
               : stage == GL_FRAGMENT_SHADER ? GL_FRAGMENT_SHADER : stage;
    gl4a_es.glGetProgramPipelineiv(ctx->program_pipeline, q, &prog);
    return prog ? program_get(prog) : NULL;
}

void GL4A_APIENTRY glUniformSubroutinesuiv(GLenum shadertype, GLsizei count,
                                           const GLuint *indices)
{
    GET_CTX();
    struct gl4a_program *p = program_for_stage(ctx, shadertype);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    if (!ss) {
        if (count)
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "no subroutine uniforms in this stage");
        return;
    }
    if (count != ss->num_locations) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glUniformSubroutinesuiv count %d != %d", count,
                       ss->num_locations);
        return;
    }
    for (int k = 0; k < ss->nu; k++) {
        const struct sub_uniform *u = &ss->u[k];
        int n = u->size ? u->size : 1;
        for (int e = 0; e < n; e++) {
            char es_name[160];
            if (u->size)
                snprintf(es_name, sizeof(es_name), "gl4a_sub_%s[%d]", u->name, e);
            else
                snprintf(es_name, sizeof(es_name), "gl4a_sub_%s", u->name);
            GLint loc = gl4a_es.glGetUniformLocation(p->name, es_name);
            GLuint v = indices[u->location + e];
            if (u->location + e < 256)
                ss->values[u->location + e] = v;
            if (loc >= 0)
                gl4a_es.glProgramUniform1i(p->name, loc, (GLint)v);
            for (int i = 0; i < p->num_variants; i++) {
                GLint vl = p->variants[i].failed ? -1
                           : gl4a_es.glGetUniformLocation(p->variants[i].es, es_name);
                if (vl >= 0)
                    gl4a_es.glProgramUniform1i(p->variants[i].es, vl, (GLint)v);
            }
        }
    }
}

void GL4A_APIENTRY glGetUniformSubroutineuiv(GLenum shadertype, GLint location, GLuint *params)
{
    GET_CTX();
    struct gl4a_program *p = program_for_stage(ctx, shadertype);
    struct stage_subs *ss = p ? stage_subs(p, shadertype) : NULL;
    if (!ss || location < 0 || location >= ss->num_locations || location >= 256) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "subroutine uniform location %d", location);
        return;
    }
    *params = ss->values[location];
}

/* ------------------------------------------------------------ program cache */

#define PROGRAM_RECORD_MAGIC 0x37503447u /* "G4P7" */

static void program_cache_key(struct gl4a_program *p, const struct gl4a_link_request *req,
                              struct gl4a_hash *key)
{
    gl4a_hash_begin(key, "program");
    gl4a_hash_u32(key, p->separable);
    for (int i = 0; i < req->num_stages; i++) {
        gl4a_hash_u32(key, req->stages[i].stage);
        gl4a_hash_u32(key, (uint32_t)req->stages[i].count);
        for (int j = 0; j < req->stages[i].count; j++)
            gl4a_hash_str(key, req->stages[i].sources[j]);
    }
    for (int i = 0; i < p->num_frag; i++) {
        gl4a_hash_str(key, p->frag[i].name);
        gl4a_hash_u32(key, p->frag[i].location);
        gl4a_hash_u32(key, p->frag[i].index);
    }
    gl4a_hash_u32(key, 0xffffffffu);
    for (int i = 0; i < p->num_attribs; i++) {
        gl4a_hash_str(key, p->attribs[i].name);
        gl4a_hash_u32(key, p->attribs[i].index);
    }
    gl4a_hash_u32(key, 0xffffffffu);
    gl4a_hash_u32(key, p->tf_mode);
    for (int i = 0; i < p->num_tf_varyings; i++)
        gl4a_hash_str(key, p->tf_varyings[i]);
}

static void apply_uniform_init(GLuint program, const struct gl4a_uniform_init *u);
static void program_post_link(struct gl4a_program *p);

static void apply_inits(GLuint program, const struct gl4a_uniform_init *inits, int n)
{
    if (!n)
        return;
    GLint prev = 0;
    gl4a_es.glGetIntegerv(GL_CURRENT_PROGRAM, &prev);
    gl4a_es.glUseProgram(program);
    for (int i = 0; i < n; i++)
        apply_uniform_init(program, &inits[i]);
    gl4a_es.glUseProgram(prev);
}

/* Tries to restore a linked program from the cache. */
static bool program_cache_restore(struct gl4a_program *p, const struct gl4a_hash *key)
{
    void *rec;
    size_t size;
    if (!gl4a_cache_load(key, &rec, &size))
        return false;
    struct gl4a_reader r = { rec, size, 0 };
    uint32_t magic, format, bin_size, n_inits;
    bool ok = gl4a_blob_get_u32(&r, &magic) && magic == PROGRAM_RECORD_MAGIC &&
              gl4a_blob_get_u32(&r, &format) && gl4a_blob_get_u32(&r, &bin_size) &&
              r.pos + bin_size <= r.size;
    const void *bin = ok ? (const uint8_t *)rec + r.pos : NULL;
    r.pos += ok ? bin_size : 0;
    struct gl4a_uniform_init *inits = NULL;
    ok = ok && gl4a_blob_get_u32(&r, &n_inits) && n_inits < 4096;
    if (ok) {
        inits = calloc(n_inits ? n_inits : 1, sizeof(*inits));
        for (uint32_t i = 0; i < n_inits && ok; i++) {
            uint32_t kind = 0, cols = 0, rows = 0;
            inits[i].name = gl4a_blob_get_str(&r);
            ok = inits[i].name && gl4a_blob_get_u32(&r, &kind) && gl4a_blob_get_u32(&r, &cols) &&
                 gl4a_blob_get_u32(&r, &rows) && gl4a_blob_get(&r, &inits[i].v, sizeof(inits[i].v));
            inits[i].kind = kind;
            inits[i].columns = (int)cols;
            inits[i].rows = (int)rows;
        }
    }
    char *dual0 = ok ? gl4a_blob_get_str(&r) : NULL;
    char *dual1 = ok ? gl4a_blob_get_str(&r) : NULL;
    char *log = ok ? gl4a_blob_get_str(&r) : NULL;
    char *bools = ok ? gl4a_blob_get_str(&r) : NULL;
    char *autos = ok ? gl4a_blob_get_str(&r) : NULL;
    char *xfb = ok ? gl4a_blob_get_str(&r) : NULL;
    uint32_t n_img = 0;
    struct gl4a_image_fixup *img = NULL;
    ok = ok && log && gl4a_blob_get_u32(&r, &n_img) && n_img < 256;
    if (ok) {
        img = calloc(n_img ? n_img : 1, sizeof(*img));
        for (uint32_t i = 0; i < n_img && ok; i++) {
            uint32_t binding = 0, format = 0, target = 0;
            img[i].image = gl4a_blob_get_str(&r);
            img[i].sampler = gl4a_blob_get_str(&r);
            img[i].lod = gl4a_blob_get_str(&r);
            ok = img[i].image && img[i].sampler && img[i].lod && gl4a_blob_get_u32(&r, &binding) &&
                 gl4a_blob_get_u32(&r, &format) && gl4a_blob_get_u32(&r, &target);
            img[i].binding = (int)binding;
            img[i].format = format;
            img[i].target = target;
            if (ok && !*img[i].sampler) {
                free(img[i].sampler);
                img[i].sampler = NULL;
            }
            if (ok && !*img[i].lod) {
                free(img[i].lod);
                img[i].lod = NULL;
            }
        }
    }
    if (ok && log) {
        free(p->dual_names[0]);
        free(p->dual_names[1]);
        p->dual_names[0] = dual0 && *dual0 ? dual0 : NULL;
        p->dual_names[1] = dual1 && *dual1 ? dual1 : NULL;
        if (!p->dual_names[0])
            free(dual0);
        if (!p->dual_names[1])
            free(dual1);
        dual0 = dual1 = NULL;
        gl4a_es.glProgramBinary(p->name, format, bin, (GLsizei)bin_size);
        GLint st = 0;
        gl4a_es.glGetProgramiv(p->name, GL_LINK_STATUS, &st);
        if (st) {
            p->linked = true;
            free(p->log);
            p->log = log;
            log = NULL;
            free(p->bool_uniforms);
            p->bool_uniforms = bools;
            bools = NULL;
            free(p->auto_images);
            p->auto_images = autos;
            autos = NULL;
            free(p->xfb);
            p->xfb = xfb && *xfb ? xfb : NULL;
            if (p->xfb)
                xfb = NULL;
            set_image_fixups(p, img, (int)n_img);
            program_post_link(p);
            apply_inits(p->name, inits, (int)n_inits);
            GL4A_DEBUG("program %u restored from the shader cache", p->name);
        } else {
            ok = false;
        }
    } else {
        ok = false;
    }
    free(log);
    free(bools);
    free(autos);
    free(xfb);
    free(dual0);
    free(dual1);
    for (uint32_t i = 0; img && i < n_img; i++) {
        free(img[i].image);
        free(img[i].sampler);
        free(img[i].lod);
    }
    free(img);
    for (uint32_t i = 0; inits && i < n_inits; i++)
        free(inits[i].name);
    free(inits);
    free(rec);
    return ok;
}

static void program_cache_save(struct gl4a_program *p, const struct gl4a_hash *key,
                               const struct gl4a_link_result *res)
{
    GLint len = 0;
    gl4a_es.glGetProgramiv(p->name, GL_PROGRAM_BINARY_LENGTH, &len);
    if (len <= 0)
        return;
    void *bin = malloc(len);
    GLenum format = 0;
    GLsizei got = 0;
    gl4a_es.glGetProgramBinary(p->name, len, &got, &format, bin);
    if (got > 0) {
        struct gl4a_blob b;
        gl4a_blob_init(&b);
        gl4a_blob_put_u32(&b, PROGRAM_RECORD_MAGIC);
        gl4a_blob_put_u32(&b, format);
        gl4a_blob_put_u32(&b, (uint32_t)got);
        gl4a_blob_put(&b, bin, got);
        gl4a_blob_put_u32(&b, (uint32_t)res->num_inits);
        for (int i = 0; i < res->num_inits; i++) {
            const struct gl4a_uniform_init *u = &res->inits[i];
            gl4a_blob_put_str(&b, u->name);
            gl4a_blob_put_u32(&b, u->kind);
            gl4a_blob_put_u32(&b, (uint32_t)u->columns);
            gl4a_blob_put_u32(&b, (uint32_t)u->rows);
            gl4a_blob_put(&b, &u->v, sizeof(u->v));
        }
        gl4a_blob_put_str(&b, p->dual_names[0]);
        gl4a_blob_put_str(&b, p->dual_names[1]);
        gl4a_blob_put_str(&b, p->log);
        gl4a_blob_put_str(&b, p->bool_uniforms);
        gl4a_blob_put_str(&b, p->auto_images);
        gl4a_blob_put_str(&b, p->xfb);
        gl4a_blob_put_u32(&b, (uint32_t)p->num_imgfix);
        for (int i = 0; i < p->num_imgfix; i++) {
            const struct gl4a_image_fixup *f = &p->imgfix[i];
            gl4a_blob_put_str(&b, f->image);
            gl4a_blob_put_str(&b, f->sampler);
            gl4a_blob_put_str(&b, f->lod);
            gl4a_blob_put_u32(&b, (uint32_t)f->binding);
            gl4a_blob_put_u32(&b, f->format);
            gl4a_blob_put_u32(&b, f->target);
        }
        gl4a_cache_store(key, b.data, b.size);
        free(b.data);
    }
    free(bin);
}

static bool has_word(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (const char *q = strstr(s, w); q; q = strstr(q + 1, w)) {
        bool pre = q == s || !(isalnum((unsigned char)q[-1]) || q[-1] == '_');
        bool post = !(isalnum((unsigned char)q[n]) || q[n] == '_');
        if (pre && post)
            return true;
    }
    return false;
}

/* Split array vertex inputs (gl4a_spv_split_input_arrays) must stay contiguous:
 * binds their elements as glBindAttribLocation or a free range at the top says. */
static void bind_input_arrays(GLuint prog, struct gl4a_program *p,
                              const struct gl4a_link_result *res)
{
    unsigned used = res->input_locations_used;
    for (int i = 0; i < p->num_attribs; i++)
        if (p->attribs[i].index < 32)
            used |= 1u << p->attribs[i].index;
    for (int a = 0; a < res->num_input_arrays; a++) {
        const struct gl4a_input_array *ia = &res->input_arrays[a];
        int span = ia->count * ia->slots;
        if (ia->location >= 0) {
            used |= ((span < 32 ? 1u << span : 0u) - 1u) << ia->location;
            continue;
        }
        int base = -1;
        for (int i = 0; i < p->num_attribs && base < 0; i++) {
            const char *n = p->attribs[i].name;
            size_t len = strlen(ia->name);
            if (!strcmp(n, ia->name) || (!strncmp(n, ia->name, len) && !strcmp(n + len, "[0]")))
                base = (int)p->attribs[i].index;
        }
        for (int at = gl4a_caps.max_vertex_attribs - span; at >= 0 && base < 0; at--) {
            unsigned mask = (span < 32 ? (1u << span) - 1u : ~0u) << at;
            if (!(used & mask))
                base = at;
        }
        if (base < 0)
            continue; /* the driver's link reports running out of attributes */
        used |= (span < 32 ? (1u << span) - 1u : ~0u) << base;
        for (int i = 0; i < ia->count; i++) {
            char name[300];
            snprintf(name, sizeof(name), "gl4a_ia_%s_%d", ia->name, i);
            gl4a_es.glBindAttribLocation(prog, base + i * ia->slots, name);
        }
    }
}

/* Compiles a translation into a new driver program with the application's
 * attribute and transform feedback bindings (used for variants). */
static GLuint link_es_program(struct gl4a_program *p, const struct gl4a_link_result *res)
{
    GLuint prog = gl4a_es.glCreateProgram();
    for (int i = 0; i < p->num_attribs; i++)
        gl4a_es.glBindAttribLocation(prog, p->attribs[i].index, p->attribs[i].name);
    bind_input_arrays(prog, p, res);
    if (res->xfb)
        apply_xfb(prog, p, res->xfb, false);
    else if (p->num_tf_varyings)
        set_tf_varyings(prog, p, res->point_size_varying);
    GLuint shaders[GL4A_MAX_STAGES + 1];
    int ns = 0;
    bool ok = true, has_fs = false;
    for (int i = 0; i <= res->num_stages && ok; i++) {
        GLenum stage;
        const char *src;
        char dummy[64];
        if (i < res->num_stages) {
            stage = res->stage[i];
            src = res->essl[i];
            has_fs |= stage == GL_FRAGMENT_SHADER;
        } else {
            if (has_fs)
                break;
            snprintf(dummy, sizeof(dummy), "#version %d es\nvoid main() {}\n",
                     gl4a_caps.essl_version);
            stage = GL_FRAGMENT_SHADER;
            src = dummy;
        }
        GLuint sh = gl4a_es.glCreateShader(stage);
        gl4a_es.glShaderSource(sh, 1, &src, NULL);
        gl4a_es.glCompileShader(sh);
        GLint st = 0;
        gl4a_es.glGetShaderiv(sh, GL_COMPILE_STATUS, &st);
        if (!st) {
            char *l = es_shader_log(sh);
            GL4A_WARN("program %u: variant shader rejected:\n%s\n%s", p->name, l, src);
            free(l);
            ok = false;
        }
        gl4a_es.glAttachShader(prog, sh);
        shaders[ns++] = sh;
    }
    if (ok) {
        gl4a_es.glLinkProgram(prog);
        GLint st = 0;
        gl4a_es.glGetProgramiv(prog, GL_LINK_STATUS, &st);
        ok = st != 0;
    }
    for (int i = 0; i < ns; i++) {
        gl4a_es.glDetachShader(prog, shaders[i]);
        gl4a_es.glDeleteShader(shaders[i]);
    }
    if (!ok) {
        gl4a_es.glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

void GL4A_APIENTRY glLinkProgram(GLuint program)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glLinkProgram(%u)", program);
        return;
    }
    gl4a_compat_program_deleted(program); /* uniforms change with the new link */
    p->linked = false;
    p->link_attempted = true;
    free(p->log);
    p->log = NULL;

    /* Group attached shaders by stage. */
    static const GLenum order[] = { GL_VERTEX_SHADER, GL_TESS_CONTROL_SHADER,
                                    GL_TESS_EVALUATION_SHADER, GL_GEOMETRY_SHADER,
                                    GL_FRAGMENT_SHADER, GL_COMPUTE_SHADER };
    struct gl4a_link_request req;
    memset(&req, 0, sizeof(req));
    const char *srcs[GL4A_MAX_STAGES][MAX_ATTACHED];
    for (unsigned o = 0; o < GL4A_ARRAY_SIZE(order); o++) {
        int n = 0;
        for (int i = 0; i < p->num_shaders; i++) {
            struct gl4a_shader *s = shader_get(p->shaders[i]);
            if (!s || s->type != order[o])
                continue;
            if (!s->compiled) {
                append_log(&p->log, "error: attached shader %u is not compiled\n", s->name);
                return;
            }
            srcs[o][n++] = s->source;
        }
        if (!n)
            continue;
        req.stages[req.num_stages].stage = order[o];
        req.stages[req.num_stages].sources = srcs[o];
        req.stages[req.num_stages].count = n;
        req.num_stages++;
    }
    if (!req.num_stages) {
        append_log(&p->log, "error: no shaders attached\n");
        return;
    }
    struct gl4a_frag_binding fb[64];
    for (int i = 0; i < p->num_frag && i < 64; i++) {
        fb[i].name = p->frag[i].name;
        fb[i].location = p->frag[i].location;
        fb[i].index = p->frag[i].index;
    }
    req.frag_bindings = fb;
    req.num_frag_bindings = p->num_frag < 64 ? p->num_frag : 64;
    req.separable = p->separable;

    /* Keep the sources for draw-state variants (program_before_draw). */
    for (int i = 0; i < p->num_link_src; i++)
        free(p->link_src[i].src);
    free(p->link_src);
    p->link_src = NULL;
    p->num_link_src = 0;
    p->fs_has_flat = p->has_gs_tess = false;
    if (!p->separable) {
        int total = 0;
        for (int i = 0; i < req.num_stages; i++)
            total += req.stages[i].count;
        p->link_src = calloc(total, sizeof(*p->link_src));
        for (int i = 0; i < req.num_stages; i++) {
            GLenum st = req.stages[i].stage;
            p->has_gs_tess |= st == GL_GEOMETRY_SHADER || st == GL_TESS_CONTROL_SHADER ||
                              st == GL_TESS_EVALUATION_SHADER;
            for (int k = 0; k < req.stages[i].count; k++) {
                const char *src = req.stages[i].sources[k];
                if (st == GL_FRAGMENT_SHADER && has_word(src, "flat"))
                    p->fs_has_flat = true;
                p->link_src[p->num_link_src].stage = st;
                p->link_src[p->num_link_src++].src = strdup(src);
            }
        }
    }

    parse_subroutines(p);

    struct gl4a_hash cache_key;
    bool use_cache = gl4a_cache_enabled() && gl4a_es.glProgramBinary;
    if (use_cache) {
        program_cache_key(p, &req, &cache_key);
        if (program_cache_restore(p, &cache_key))
            return;
    }

    struct gl4a_link_result res;
    gl4a_link_translate(&req, &res);
    if (res.log && *res.log)
        append_log(&p->log, "%s", res.log);
    if (!res.ok) {
        GL4A_DEBUG("program %u: translation failed:\n%s", program, p->log ? p->log : "");
        gl4a_link_result_free(&res);
        return;
    }

    /* ES cannot link a non-separable graphics program without a fragment shader
     * (desktop GL allows it, e.g. for transform feedback). */
    bool has_fs = false, has_cs = false;
    for (int i = 0; i < res.num_stages; i++) {
        has_fs |= res.stage[i] == GL_FRAGMENT_SHADER;
        has_cs |= res.stage[i] == GL_COMPUTE_SHADER;
    }
    if (!has_fs && !has_cs && !p->separable && res.num_stages < GL4A_MAX_STAGES) {
        res.stage[res.num_stages] = GL_FRAGMENT_SHADER;
        char dummy[64];
        snprintf(dummy, sizeof(dummy), "#version %d es\nvoid main() {}\n", gl4a_caps.essl_version);
        res.essl[res.num_stages] = strdup(dummy);
        res.num_stages++;
    }

    GLuint es_shaders[GL4A_MAX_STAGES];
    int num_es = 0;
    bool ok = true;
    for (int i = 0; i < res.num_stages; i++) {
        GLuint s = gl4a_es.glCreateShader(res.stage[i]);
        const char *src = res.essl[i];
        gl4a_es.glShaderSource(s, 1, &src, NULL);
        gl4a_es.glCompileShader(s);
        GLint st = 0;
        gl4a_es.glGetShaderiv(s, GL_COMPILE_STATUS, &st);
        if (!st) {
            char *l = es_shader_log(s);
            append_log(&p->log, "driver rejected translated shader: %s\n", l);
            GL4A_WARN("program %u: driver failed to compile translated shader:\n%s\n%s", program,
                      l, src);
            free(l);
            ok = false;
        }
        gl4a_es.glAttachShader(program, s);
        es_shaders[num_es++] = s;
    }
    if (ok) {
        if (use_cache)
            gl4a_es.glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
        bind_input_arrays(program, p, &res);
        apply_xfb(program, p, res.xfb, res.point_size_varying);
        gl4a_es.glLinkProgram(program);
        GLint st = 0, len = 0;
        gl4a_es.glGetProgramiv(program, GL_LINK_STATUS, &st);
        gl4a_es.glGetProgramiv(program, GL_INFO_LOG_LENGTH, &len);
        if (len > 1) {
            char *l = calloc(1, len + 1);
            gl4a_es.glGetProgramInfoLog(program, len, NULL, l);
            append_log(&p->log, "%s", l);
            free(l);
        }
        p->linked = st != 0;
        if (!p->linked)
            GL4A_WARN("program %u: driver link failed: %s", program, p->log ? p->log : "");
    }
    for (int i = 0; i < num_es; i++) {
        gl4a_es.glDetachShader(program, es_shaders[i]);
        gl4a_es.glDeleteShader(es_shaders[i]);
    }
    free(p->dual_names[0]);
    free(p->dual_names[1]);
    p->dual_names[0] = res.dual_source_names[0] ? strdup(res.dual_source_names[0]) : NULL;
    p->dual_names[1] = res.dual_source_names[1] ? strdup(res.dual_source_names[1]) : NULL;
    set_image_fixups(p, res.image_fixups, res.num_image_fixups);
    free(p->bool_uniforms);
    p->bool_uniforms = res.bool_uniforms ? strdup(res.bool_uniforms) : NULL;
    free(p->auto_images);
    p->auto_images = res.auto_images ? strdup(res.auto_images) : NULL;
    free(p->xfb);
    p->xfb = res.xfb ? strdup(res.xfb) : NULL;
    program_post_link(p);
    if (p->linked) {
        apply_inits(program, res.inits, res.num_inits);
        if (use_cache)
            program_cache_save(p, &cache_key, &res);
    }
    gl4a_link_result_free(&res);
}

/* Application names of split array vertex inputs: x and x[i] are gl4a_ia_x_<i>. */
GLint GL4A_APIENTRY glGetAttribLocation(GLuint program, const GLchar *name)
{
    GET_CTX(-1);
    GLint loc = gl4a_es.glGetAttribLocation(program, name);
    if (loc >= 0 || !name || !program_get(program) || strlen(name) > 256)
        return loc;
    char base[260], es_name[300];
    int index = 0;
    const char *bracket = strchr(name, '[');
    size_t len = bracket ? (size_t)(bracket - name) : strlen(name);
    memcpy(base, name, len);
    base[len] = 0;
    if (bracket)
        index = atoi(bracket + 1);
    snprintf(es_name, sizeof(es_name), "gl4a_ia_%s_%d", base, index);
    return gl4a_es.glGetAttribLocation(program, es_name);
}

/* Parses a driver attribute name gl4a_ia_<base>_<i>; returns the length of base or -1. */
static int split_attrib_name(const char *name, int *index)
{
    if (strncmp(name, "gl4a_ia_", 8))
        return -1;
    const char *us = strrchr(name, '_');
    *index = atoi(us + 1);
    return (int)(us - (name + 8));
}

/* The driver's active attributes with each split array as one attribute (element
 * 0 standing for it). Returns how many there are; with want >= 0, *es is the
 * driver's index of application attribute want and *array_size its array size. */
static int walk_active_attribs(GLuint program, int want, GLuint *es, GLint *array_size)
{
    GLint total = 0, count = 0, want_base_len = -1;
    char want_base[256] = "";
    gl4a_es.glGetProgramiv(program, GL_ACTIVE_ATTRIBUTES, &total);
    for (int pass = 0; pass < 2; pass++) {
        for (GLint i = 0; i < total; i++) {
            char name[300];
            GLint size = 0, index = 0;
            GLenum type = 0;
            gl4a_es.glGetActiveAttrib(program, i, sizeof(name), NULL, &size, &type, name);
            int len = split_attrib_name(name, &index);
            if (pass == 1) { /* array size: the highest element still active */
                if (len == want_base_len && want_base_len >= 0 &&
                    !strncmp(name + 8, want_base, len) && index + 1 > *array_size)
                    *array_size = index + 1;
                continue;
            }
            if (len >= 0 && index != 0) {
                char first[300];
                snprintf(first, sizeof(first), "gl4a_ia_%.*s_0", len, name + 8);
                /* element 0 may have been optimized out: the first one stands in */
                if (gl4a_es.glGetAttribLocation(program, first) >= 0)
                    continue;
            }
            if (count == want) {
                *es = i;
                *array_size = size;
                if (len >= 0 && len < (int)sizeof(want_base)) {
                    memcpy(want_base, name + 8, len);
                    want_base[len] = 0;
                    want_base_len = len;
                }
            }
            count++;
        }
        if (want_base_len < 0)
            break;
    }
    return count;
}

void GL4A_APIENTRY glGetActiveAttrib(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length,
                                     GLint *size, GLenum *type, GLchar *name)
{
    GET_CTX();
    GLuint es = index;
    GLint array_size = 0;
    if (!program_get(program) || walk_active_attribs(program, (int)index, &es, &array_size) <= (int)index) {
        gl4a_es.glGetActiveAttrib(program, index, bufSize, length, size, type, name);
        return;
    }
    char es_name[300], out[300];
    GLint es_size = 0;
    GLenum es_type = 0;
    gl4a_es.glGetActiveAttrib(program, es, sizeof(es_name), NULL, &es_size, &es_type, es_name);
    int idx = 0, len = split_attrib_name(es_name, &idx);
    if (len >= 0)
        snprintf(out, sizeof(out), "%.*s[0]", len, es_name + 8);
    else
        snprintf(out, sizeof(out), "%s", es_name);
    if (size)
        *size = len >= 0 ? array_size : es_size;
    if (type)
        *type = es_type;
    copy_out(out, bufSize, length, name);
}

void GL4A_APIENTRY glGetProgramiv(GLuint program, GLenum pname, GLint *params)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetProgramiv(%u)", program);
        return;
    }
    switch (pname) {
    case GL_LINK_STATUS: *params = p->linked; return;
    case GL_DELETE_STATUS: *params = p->delete_pending; return;
    case GL_ATTACHED_SHADERS: *params = p->num_shaders; return;
    case GL_INFO_LOG_LENGTH: *params = p->log && *p->log ? (GLint)strlen(p->log) + 1 : 0; return;
    case GL_PROGRAM_SEPARABLE: *params = p->separable; return;
    case GL_ACTIVE_UNIFORMS:
        if (p->app_to_es) {
            *params = p->num_app_uniforms;
            return;
        }
        break;
    case GL_ACTIVE_ATTRIBUTES:
        *params = walk_active_attribs(program, -1, NULL, NULL);
        return;
    case GL_ACTIVE_ATOMIC_COUNTER_BUFFERS:
        if (gl4a_es.glGetProgramInterfaceiv) {
            gl4a_es.glGetProgramInterfaceiv(program, GL_ATOMIC_COUNTER_BUFFER,
                                            GL_ACTIVE_RESOURCES, params);
            return;
        }
        *params = 0;
        return;
    }
    gl4a_es.glGetProgramiv(program, pname, params);
}

void GL4A_APIENTRY glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length,
                                       GLchar *infoLog)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetProgramInfoLog(%u)", program);
        return;
    }
    copy_out(p->log, bufSize, length, infoLog);
}

/* Tracks which contexts have a program current, so deleted programs stay
 * alive until no context uses them. */
void gl4a_program_set_current(struct gl4a_context *ctx, GLuint program)
{
    struct gl4a_program *old = ctx->bound_program;
    struct gl4a_program *p = program ? program_get(program) : NULL;
    ctx->current_program = program;
    ctx->bound_program = p;
    if (p == old)
        return;
    bool free_old = false;
    pthread_mutex_lock(&gl4a_objs.lock);
    if (p)
        p->use_count++;
    if (old) {
        old->use_count--;
        free_old = old->delete_pending && old->use_count <= 0;
    }
    pthread_mutex_unlock(&gl4a_objs.lock);
    if (free_old)
        program_free(old);
}

void GL4A_APIENTRY glUseProgram(GLuint program)
{
    GET_CTX();
    gl4a_es.glUseProgram(program);
    ctx->es_program = program;
    gl4a_program_set_current(ctx, program);
}

void GL4A_APIENTRY glProgramBinary(GLuint program, GLenum binaryFormat, const void *binary,
                                   GLsizei length)
{
    GET_CTX();
    struct gl4a_program *p = program_get(program);
    gl4a_es.glProgramBinary(program, binaryFormat, binary, length);
    if (p) {
        GLint st = 0;
        gl4a_es.glGetProgramiv(program, GL_LINK_STATUS, &st);
        p->linked = st != 0;
        p->link_attempted = true;
        set_str(&p->log, st ? "" : "program binary rejected by the driver\n");
        program_post_link(p);
    }
}

GLuint GL4A_APIENTRY glCreateShaderProgramv(GLenum type, GLsizei count,
                                            const GLchar *const *strings)
{
    GET_CTX(0);
    GLuint shader = glCreateShader(type);
    if (!shader)
        return 0;
    glShaderSource(shader, count, strings, NULL);
    glCompileShader(shader);
    GLuint program = glCreateProgram();
    if (program) {
        struct gl4a_shader *s = shader_get(shader);
        glProgramParameteri(program, GL_PROGRAM_SEPARABLE, GL_TRUE);
        if (s && s->compiled) {
            glAttachShader(program, shader);
            glLinkProgram(program);
            glDetachShader(program, shader);
        } else {
            struct gl4a_program *p = program_get(program);
            if (p && s)
                set_str(&p->log, s->log);
        }
    }
    glDeleteShader(shader);
    return program;
}

static void update_private_uniforms(struct gl4a_context *ctx, struct es_prog *vs,
                                    struct es_prog *fs)
{
    if (vs && vs->loc_clip_ctl >= 0) {
        GLint cc = (ctx->clip_origin == GL_UPPER_LEFT) | (ctx->clip_depth == GL_ZERO_TO_ONE) << 1;
        if (cc != vs->last_clip_ctl) {
            gl4a_es.glProgramUniform2f(vs->es, vs->loc_clip_ctl, (GLfloat)(cc & 1),
                                       (GLfloat)(cc >> 1));
            vs->last_clip_ctl = cc;
        }
    }
    if (vs && vs->loc_point_size >= 0 && vs->last_point_size != ctx->point_size) {
        gl4a_es.glProgramUniform1f(vs->es, vs->loc_point_size, ctx->point_size);
        vs->last_point_size = ctx->point_size;
    }
    if (!fs)
        return;
    if (fs->loc_clip_mask >= 0 && fs->last_clip_mask != (GLint)ctx->clip_distance_mask) {
        gl4a_es.glProgramUniform1i(fs->es, fs->loc_clip_mask, (GLint)ctx->clip_distance_mask);
        fs->last_clip_mask = (GLint)ctx->clip_distance_mask;
    }
    if (fs->loc_logic_op >= 0 && fs->last_logic_op != (GLint)ctx->logic_op) {
        gl4a_es.glProgramUniform1i(fs->es, fs->loc_logic_op, (GLint)ctx->logic_op);
        fs->last_logic_op = (GLint)ctx->logic_op;
    }
    if (fs->loc_depth_params >= 0) {
        /* depth range, then polygon offset (r = 2^-24 for 24-bit depth) */
        GLfloat d[4] = { (GLfloat)ctx->depth_range[0], (GLfloat)ctx->depth_range[1],
                         ctx->polygon_offset_fill ? ctx->polygon_offset_factor : 0.0f,
                         ctx->polygon_offset_fill ? ctx->polygon_offset_units / 16777216.0f : 0.0f };
        if (memcmp(d, fs->last_depth, sizeof(d)) != 0) {
            gl4a_es.glProgramUniform4fv(fs->es, fs->loc_depth_params, 1, d);
            memcpy(fs->last_depth, d, sizeof(d));
        }
    }
}

/* Blending of programs with dual-source outputs happens in their fragment
 * shader (as does a color logic op): keep fixed-function blending off for them
 * and feed the blend state. */
static void sync_blend(struct gl4a_context *ctx, struct es_prog *fs)
{
    bool shader_blend = fs && (fs->loc_blend_func >= 0 || fs->loc_logic_op >= 0);
    bool want_es = ctx->blend_enabled && !shader_blend;
    if (ctx->es_blend_on != want_es) {
        if (want_es)
            gl4a_es.glEnable(GL_BLEND);
        else
            gl4a_es.glDisable(GL_BLEND);
        ctx->es_blend_on = want_es;
    }
    if (!fs || fs->loc_blend_func < 0 ||
        (fs->blend_version == ctx->blend_version && fs->state_ctx == ctx))
        return;
    gl4a_es.glProgramUniform4i(fs->es, fs->loc_blend_func, (GLint)ctx->blend_src_rgb,
                               (GLint)ctx->blend_dst_rgb, (GLint)ctx->blend_src_a,
                               (GLint)ctx->blend_dst_a);
    if (fs->loc_blend_eq >= 0)
        gl4a_es.glProgramUniform3i(fs->es, fs->loc_blend_eq, ctx->blend_enabled,
                                   (GLint)ctx->blend_eq_rgb, (GLint)ctx->blend_eq_a);
    if (fs->loc_blend_color >= 0)
        gl4a_es.glProgramUniform4fv(fs->es, fs->loc_blend_color, 1, ctx->blend_color);
    fs->blend_version = ctx->blend_version;
    fs->state_ctx = ctx;
}

/* ------------------------------------------------------------ variants */

static int programs_with_variants; /* fast path for uniform mirroring */


static void copy_uniform(GLenum type, GLuint src, GLint sloc, GLuint dst, GLint dloc)
{
    GLfloat f[16];
    GLint iv[4];
    GLuint uv[4];
    switch (type) {
    case GL_FLOAT: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniform1fv(dst, dloc, 1, f); break;
    case GL_FLOAT_VEC2: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniform2fv(dst, dloc, 1, f); break;
    case GL_FLOAT_VEC3: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniform3fv(dst, dloc, 1, f); break;
    case GL_FLOAT_VEC4: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniform4fv(dst, dloc, 1, f); break;
    case GL_FLOAT_MAT2: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix2fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT3: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix3fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT4: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix4fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT2x3: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix2x3fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT2x4: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix2x4fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT3x2: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix3x2fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT3x4: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix3x4fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT4x2: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix4x2fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_FLOAT_MAT4x3: gl4a_es.glGetUniformfv(src, sloc, f); gl4a_es.glProgramUniformMatrix4x3fv(dst, dloc, 1, GL_FALSE, f); break;
    case GL_INT_VEC2: case GL_BOOL_VEC2:
        gl4a_es.glGetUniformiv(src, sloc, iv); gl4a_es.glProgramUniform2iv(dst, dloc, 1, iv); break;
    case GL_INT_VEC3: case GL_BOOL_VEC3:
        gl4a_es.glGetUniformiv(src, sloc, iv); gl4a_es.glProgramUniform3iv(dst, dloc, 1, iv); break;
    case GL_INT_VEC4: case GL_BOOL_VEC4:
        gl4a_es.glGetUniformiv(src, sloc, iv); gl4a_es.glProgramUniform4iv(dst, dloc, 1, iv); break;
    case GL_UNSIGNED_INT:
        gl4a_es.glGetUniformuiv(src, sloc, uv); gl4a_es.glProgramUniform1uiv(dst, dloc, 1, uv); break;
    case GL_UNSIGNED_INT_VEC2:
        gl4a_es.glGetUniformuiv(src, sloc, uv); gl4a_es.glProgramUniform2uiv(dst, dloc, 1, uv); break;
    case GL_UNSIGNED_INT_VEC3:
        gl4a_es.glGetUniformuiv(src, sloc, uv); gl4a_es.glProgramUniform3uiv(dst, dloc, 1, uv); break;
    case GL_UNSIGNED_INT_VEC4:
        gl4a_es.glGetUniformuiv(src, sloc, uv); gl4a_es.glProgramUniform4uiv(dst, dloc, 1, uv); break;
    default: /* int, bool, samplers, images */
        gl4a_es.glGetUniformiv(src, sloc, iv); gl4a_es.glProgramUniform1iv(dst, dloc, 1, iv); break;
    }
}

/* Copies all application-visible uniform values and block bindings from the base
 * program into a variant, and records the location mapping for mirroring. */
static void sync_variant_state(struct gl4a_program *p, struct es_prog *v)
{
    GLuint base = p->name;
    GLint n = 0, maxlen = 0;
    gl4a_es.glGetProgramiv(base, GL_ACTIVE_UNIFORMS, &n);
    gl4a_es.glGetProgramiv(base, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxlen);
    char *name = malloc(maxlen + 32);
    for (GLint i = 0; i < n; i++) {
        GLint size = 0, block = -1;
        GLenum type = 0;
        GLuint idx = (GLuint)i;
        gl4a_es.glGetActiveUniform(base, i, maxlen + 16, NULL, &size, &type, name);
        gl4a_es.glGetActiveUniformsiv(base, 1, &idx, GL_UNIFORM_BLOCK_INDEX, &block);
        if (block >= 0 || (strncmp(name, "gl4a_", 5) == 0 && strncmp(name, "gl4a_sub_", 9) != 0))
            continue;
        char *br = strstr(name, "[0]");
        if (br && br[3] == 0)
            *br = 0;
        for (GLint e = 0; e < size; e++) {
            char elem[600];
            if (size > 1)
                snprintf(elem, sizeof(elem), "%s[%d]", name, e);
            else
                snprintf(elem, sizeof(elem), "%s", name);
            GLint sl = gl4a_es.glGetUniformLocation(base, elem);
            GLint dl = gl4a_es.glGetUniformLocation(v->es, elem);
            if (sl < 0 || dl < 0)
                continue;
            if (sl >= v->loc_map_n) {
                int nn = sl + 64;
                v->loc_map = realloc(v->loc_map, sizeof(GLint) * nn);
                for (int k = v->loc_map_n; k < nn; k++)
                    v->loc_map[k] = -1;
                v->loc_map_n = nn;
            }
            v->loc_map[sl] = dl;
            copy_uniform(type, base, sl, v->es, dl);
        }
    }
    GLint nb = 0;
    gl4a_es.glGetProgramiv(base, GL_ACTIVE_UNIFORM_BLOCKS, &nb);
    for (GLint i = 0; i < nb; i++) {
        char bname[256];
        GLint binding = 0;
        gl4a_es.glGetActiveUniformBlockName(base, i, sizeof(bname), NULL, bname);
        gl4a_es.glGetActiveUniformBlockiv(base, i, GL_UNIFORM_BLOCK_BINDING, &binding);
        GLuint vi = gl4a_es.glGetUniformBlockIndex(v->es, bname);
        if (vi != GL_INVALID_INDEX)
            gl4a_es.glUniformBlockBinding(v->es, vi, binding);
    }
    free(name);
}

static struct es_prog *get_variant(struct gl4a_program *p, unsigned key)
{
    for (int i = 0; i < p->num_variants; i++)
        if (p->variants[i].key == key)
            return p->variants[i].failed ? &p->base : &p->variants[i];
    if (p->num_variants == MAX_VARIANTS)
        return &p->base;
    struct es_prog *v = &p->variants[p->num_variants++];
    memset(v, 0, sizeof(*v));
    v->key = key;
    v->failed = true;

    struct gl4a_link_request req;
    memset(&req, 0, sizeof(req));
    const char *srcs[GL4A_MAX_STAGES][MAX_ATTACHED];
    for (int i = 0; i < p->num_link_src; i++) {
        int st = 0;
        while (st < req.num_stages && req.stages[st].stage != p->link_src[i].stage)
            st++;
        if (st == req.num_stages) {
            req.stages[st].stage = p->link_src[i].stage;
            req.stages[st].sources = srcs[st];
            req.num_stages++;
        }
        if (req.stages[st].count < MAX_ATTACHED)
            srcs[st][req.stages[st].count++] = p->link_src[i].src;
    }
    struct gl4a_frag_binding fb[64];
    for (int i = 0; i < p->num_frag && i < 64; i++) {
        fb[i].name = p->frag[i].name;
        fb[i].location = p->frag[i].location;
        fb[i].index = p->frag[i].index;
    }
    req.frag_bindings = fb;
    req.num_frag_bindings = p->num_frag < 64 ? p->num_frag : 64;
    req.variant = key;
    struct gl4a_link_result res;
    gl4a_link_translate(&req, &res);
    GLuint es = res.ok ? link_es_program(p, &res) : 0;
    if (!es) {
        GL4A_WARN("program %u: draw-state variant 0x%x unavailable: %s", p->name, key,
                  res.log ? res.log : "");
        gl4a_link_result_free(&res);
        return &p->base;
    }
    v->es = es;
    v->failed = false;
    locate_private(v);
    locate_images(p, v);
    sync_variant_state(p, v);
    gl4a_link_result_free(&res);
    if (p->num_variants == 1)
        __atomic_add_fetch(&programs_with_variants, 1, __ATOMIC_RELAXED);
    GL4A_DEBUG("program %u: created variant 0x%x (driver program %u)", p->name, key, es);
    return v;
}

static unsigned variant_key(struct gl4a_context *ctx, struct gl4a_program *p, GLenum mode)
{
    unsigned key = 0;
    if (ctx->depth_clamp && !gl4a_caps.depth_clamp)
        key |= GL4A_VARIANT_DEPTH_CLAMP;
    if (ctx->color_logic_op && ctx->logic_op != GL_COPY && gl4a_caps.shader_framebuffer_fetch)
        key |= GL4A_VARIANT_LOGIC_OP;
    if (ctx->provoking_vertex == GL_FIRST_VERTEX_CONVENTION && p->fs_has_flat && !p->has_gs_tess &&
        gl4a_caps.geometry_shader) {
        switch (mode) {
        case GL_TRIANGLES: case GL_TRIANGLE_STRIP: case GL_TRIANGLE_FAN:
            key |= GL4A_VARIANT_FIRST_VERTEX_TRI;
            break;
        case GL_LINES: case GL_LINE_STRIP: case GL_LINE_LOOP:
            key |= GL4A_VARIANT_FIRST_VERTEX_LINE;
            break;
        }
    }
    return key;
}

/* Mali drops draws whose shaders can sample a buffer texture without a buffer:
 * empty views get a small zero-filled buffer instead (reads return 0). */
static void tex_buffer_range(struct gl4a_context *ctx, GLuint tex, GLenum fmt, GLuint buffer,
                             GLintptr offset, GLsizeiptr size)
{
    if (!buffer || !size) {
        if (!ctx->zero_buffer) {
            static const GLuint zeros[4];
            GLint prev = 0;
            gl4a_es.glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &prev);
            gl4a_es.glGenBuffers(1, &ctx->zero_buffer);
            gl4a_es.glBindBuffer(GL_COPY_WRITE_BUFFER, ctx->zero_buffer);
            gl4a_es.glBufferData(GL_COPY_WRITE_BUFFER, sizeof(zeros), zeros, GL_STATIC_DRAW);
            gl4a_es.glBindBuffer(GL_COPY_WRITE_BUFFER, prev);
        }
        buffer = ctx->zero_buffer;
        offset = 0;
        size = 16;
    }
    gl4a_tbo_attach(tex, fmt, buffer, offset, size);
}

/* Points the texel buffers that stand in for storage blocks at the current
 * storage buffer bindings (reserved units ssbo_tbo_unit_base + k). */
static void apply_ssbo_texel_buffers(struct gl4a_context *ctx, struct es_prog *e)
{
    bool switched = false;
    for (int k = 0; k < e->num_tbo; k++) {
        int binding = e->tbo[k].binding;
        struct gl4a_range r = { 0, 0, 0 };
        if (binding >= 0 && binding < GL4A_MAX_SSBO_BINDINGS)
            r = ctx->ssbo[binding];
        struct gl4a_buffer *b = r.buffer ? gl4a_buffer_get(r.buffer, false) : NULL;
        if (r.buffer && !r.size)
            r.size = b ? b->size : 0;
        unsigned gen = b ? __atomic_load_n(&b->write_gen, __ATOMIC_RELAXED) : 0;
        if (r.offset % gl4a_caps.tbo_offset_alignment) {
            GL4A_WARN_ONCE("storage buffer offset %ld is not a multiple of %d: vertex-stage "
                           "storage block reads are misaligned", (long)r.offset,
                           gl4a_caps.tbo_offset_alignment);
            r.offset -= r.offset % gl4a_caps.tbo_offset_alignment;
        }
        if (r.size > GL4A_SSBO_TBO_MAX_BYTES) {
            GL4A_WARN_ONCE("storage buffer range of %ld bytes exceeds the %d bytes a texel buffer "
                           "can address in vertex-stage shaders", (long)r.size,
                           GL4A_SSBO_TBO_MAX_BYTES);
            r.size = GL4A_SSBO_TBO_MAX_BYTES;
        }
        r.size &= ~(GLsizeiptr)15;
        struct gl4a_range *cur = &ctx->ssbo_tex_range[k];
        /* Mali keeps sampling the old copy of a buffer written by the CPU while draws
         * still used it until the texel buffer is attached again, and a texture
         * re-attached on another unit or in another context (Blender's second window)
         * is not seen by this one: re-attach here after every write. */
        if (!ctx->ssbo_tex[k] || cur->buffer != r.buffer || cur->offset != r.offset ||
            cur->size != r.size || ctx->ssbo_tex_gen[k] != gen) {
            gl4a_es.glActiveTexture(GL_TEXTURE0 + gl4a_caps.ssbo_tbo_unit_base + k);
            switched = true;
            if (!ctx->ssbo_tex[k])
                gl4a_es.glGenTextures(1, &ctx->ssbo_tex[k]);
            gl4a_es.glBindTexture(GL_TEXTURE_BUFFER, ctx->ssbo_tex[k]);
            ctx->ssbo_tex_gen[k] = gen;
            tex_buffer_range(ctx, ctx->ssbo_tex[k], GL_RGBA32UI, r.buffer, r.offset, r.size);
            GL4A_TRACE("ctx %p: storage block %d -> texel buffer %u (buffer %u +%ld, %ld bytes)",
                       (void *)ctx, k, ctx->ssbo_tex[k], r.buffer, (long)r.offset, (long)r.size);
            *cur = r;
        }
    }
    if (switched)
        gl4a_es.glActiveTexture(GL_TEXTURE0 + ctx->active_unit);
    if (!e->tbo_units_set) {
        for (int k = 0; k < e->num_tbo; k++)
            gl4a_es.glProgramUniform1i(e->es, e->tbo[k].loc, gl4a_caps.ssbo_tbo_unit_base + k);
        e->tbo_units_set = true;
    }
}

/* The application unit an image uses, by the driver unit the shader declares. */
static GLint app_image_unit(const struct gl4a_program *p, GLint es_unit)
{
    for (int i = 0; i < p->num_imgu; i++)
        if (p->imgu[i].es_unit == es_unit)
            return p->imgu[i].app_unit;
    return es_unit;
}

static void bind_es_image(GLint es_unit, const struct gl4a_image_unit *u, GLenum format)
{
    gl4a_es.glBindImageTexture(es_unit, u->texture, u->level, u->layered, u->layer,
                               u->access ? u->access : GL_READ_ONLY, format ? format : GL_R32UI);
}

/* Makes the driver unit of each image hold the application unit its uniform names. */
static void sync_image_uniforms(struct gl4a_context *ctx, const struct gl4a_program *p)
{
    for (int i = 0; i < p->num_imgu; i++) {
        GLint b = p->imgu[i].es_unit, v = p->imgu[i].app_unit;
        if (b < 0 || b >= GL4A_MAX_IMAGE_UNITS || v < 0 || v >= GL4A_MAX_IMAGE_UNITS)
            continue;
        uint8_t want = v == b ? 0 : (uint8_t)(v + 1);
        if (ctx->image_src[b] == want)
            continue;
        bind_es_image(b, &ctx->image_units[v], ctx->image_units[v].es_format);
        ctx->image_src[b] = want;
    }
}

/* Images the translation rewrote (see spv_edit.cpp): rebinds their units with
 * the format the shader now declares, and binds the textures of images read
 * through samplers to the reserved units (at the bound level). */
static void apply_image_fixups(struct gl4a_context *ctx, struct gl4a_program *p, struct es_prog *e)
{
    bool switched = false;
    int slot = 0;
    for (int i = 0; i < p->num_imgfix; i++) {
        const struct gl4a_image_fixup *f = &p->imgfix[i];
        int k = f->sampler ? slot++ : -1;
        if (e->imgloc[i].image < 0)
            continue; /* not active */
        GLint unit = f->binding;
        if (unit < 0)
            gl4a_es.glGetUniformiv(e->es, e->imgloc[i].image, &unit);
        if (f->format == GL4A_FIXUP_SAMPLES || f->format == GL4A_FIXUP_LEVELS) {
            /* textureSamples() / textureQueryLevels() of the texture on the sampler's unit */
            if (unit < 0 || unit >= GL4A_MAX_TEX_UNITS || e->imgloc[i].lod < 0)
                continue;
            struct gl4a_texture *t = gl4a_texture_get(
                ctx->tex_bindings[unit][gl4a_tex_slot(f->target)], false);
            GLint n = !t ? 0 : f->format == GL4A_FIXUP_SAMPLES ? t->samples : gl4a_texture_levels(t);
            if (!e->img_units_set || e->imgloc[i].last_lod != n) {
                gl4a_es.glProgramUniform1i(e->es, e->imgloc[i].lod, n);
                e->imgloc[i].last_lod = n;
            }
            continue;
        }
        if (unit < 0 || unit >= GL4A_MAX_IMAGE_UNITS)
            continue;
        GLint app = app_image_unit(p, unit);
        if (app < 0 || app >= GL4A_MAX_IMAGE_UNITS)
            continue;
        struct gl4a_image_unit *u = &ctx->image_units[app];
        if (u->texture && u->es_format != f->format) {
            bind_es_image(unit, u, f->format);
            if (app == unit)
                u->es_format = f->format;
            else
                ctx->image_src[unit] = GL4A_IMAGE_SRC_STALE;
        }
        if (k < 0 || e->imgloc[i].sampler < 0)
            continue;
        if (k >= GL4A_IMG_TEX_UNITS) {
            GL4A_WARN_ONCE("program %u reads more than %d images GLSL ES only allows write-only; "
                           "reads of the others return 0", p->name, GL4A_IMG_TEX_UNITS);
            continue;
        }
        GLuint tex = u->texture;
        struct gl4a_texture *t = gl4a_texture_get(tex, false);
        if (t && t->es_target != f->target) {
            GL4A_WARN_ONCE("image '%s' is bound to a texture of another dimensionality (a single "
                           "layer?); its emulated reads return 0", f->image);
            tex = 0;
        }
        GLint tu = gl4a_caps.img_tex_unit_base + k;
        if (ctx->img_tex[k] != tex || !ctx->img_sampler) {
            gl4a_es.glActiveTexture(GL_TEXTURE0 + tu);
            switched = true;
            gl4a_es.glBindTexture(f->target, tex);
            if (!ctx->img_sampler) {
                gl4a_es.glGenSamplers(1, &ctx->img_sampler);
                gl4a_es.glSamplerParameteri(ctx->img_sampler, GL_TEXTURE_MIN_FILTER,
                                            GL_NEAREST_MIPMAP_NEAREST); /* levels > base */
                gl4a_es.glSamplerParameteri(ctx->img_sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            }
            gl4a_es.glBindSampler(tu, ctx->img_sampler);
            ctx->img_tex[k] = tex;
        }
        if (!e->img_units_set)
            gl4a_es.glProgramUniform1i(e->es, e->imgloc[i].sampler, tu);
        if (e->imgloc[i].lod >= 0 && (!e->img_units_set || e->imgloc[i].last_lod != u->level)) {
            gl4a_es.glProgramUniform1i(e->es, e->imgloc[i].lod, u->level);
            e->imgloc[i].last_lod = u->level;
        }
    }
    e->img_units_set = true;
    if (switched)
        gl4a_es.glActiveTexture(GL_TEXTURE0 + ctx->active_unit);
}

static void apply_viewports(struct gl4a_context *ctx, struct es_prog *e)
{
    gl4a_viewport_activate(ctx);
    if (e->vp_ctx == ctx && e->vp_version == ctx->vp_version)
        return;
    GLfloat xform[GL4A_MAX_VIEWPORTS][4], depth[GL4A_MAX_VIEWPORTS][2], rect[GL4A_MAX_VIEWPORTS][4];
    gl4a_viewport_uniforms(ctx, xform, depth, rect);
    gl4a_es.glProgramUniform4fv(e->es, e->loc_vp_xform, GL4A_MAX_VIEWPORTS, &xform[0][0]);
    if (e->loc_vp_depth >= 0)
        gl4a_es.glProgramUniform2fv(e->es, e->loc_vp_depth, GL4A_MAX_VIEWPORTS, &depth[0][0]);
    if (e->loc_vp_rect >= 0)
        gl4a_es.glProgramUniform4fv(e->es, e->loc_vp_rect, GL4A_MAX_VIEWPORTS, &rect[0][0]);
    e->vp_ctx = ctx;
    e->vp_version = ctx->vp_version;
}

/* An upper-left clip origin is emulated by flipping y, which reverses the
 * winding in window space: the driver's front face is inverted to match. */
static inline void sync_front_face(struct gl4a_context *ctx)
{
    GLenum want = ctx->front_face;
    if (ctx->clip_origin == GL_UPPER_LEFT && !gl4a_caps.clip_control)
        want = want == GL_CCW ? GL_CW : GL_CCW;
    if (GL4A_UNLIKELY(want != ctx->es_front_face)) {
        gl4a_es.glFrontFace(want);
        ctx->es_front_face = want;
    }
}

void gl4a_program_before_draw(struct gl4a_context *ctx, GLenum mode)
{
    if (GL4A_UNLIKELY(ctx->compat))
        gl4a_compat_before_draw(ctx, mode);
    sync_front_face(ctx);
    struct gl4a_program *p = ctx->bound_program;
    if (GL4A_LIKELY(p)) {
        struct es_prog *e = &p->base;
        unsigned key = mode == GL_NONE ? 0 : variant_key(ctx, p, mode);
        if (GL4A_UNLIKELY(key) && p->linked)
            e = get_variant(p, key);
        if (GL4A_UNLIKELY(ctx->es_program != e->es)) {
            gl4a_es.glUseProgram(e->es);
            ctx->es_program = e->es;
        }
        p->active = e;
        if (GL4A_UNLIKELY(ctx->compat))
            gl4a_compat_program_uniforms(ctx, e->es);
        if (GL4A_UNLIKELY(e->storage_writes || e->image_buffers))
            gl4a_buffer_note_gpu_writes(ctx, e->storage_writes, e->image_buffers);
        if (GL4A_UNLIKELY(e->num_tbo))
            apply_ssbo_texel_buffers(ctx, e);
        if (GL4A_UNLIKELY(p->num_imgu))
            sync_image_uniforms(ctx, p);
        if (GL4A_UNLIKELY(p->num_imgfix))
            apply_image_fixups(ctx, p, e);
        if (GL4A_UNLIKELY(e->loc_vp_xform >= 0))
            apply_viewports(ctx, e);
        else if (GL4A_UNLIKELY(ctx->vp_active))
            gl4a_viewport_restore(ctx);
        if (e->loc_point_size >= 0 || e->loc_clip_mask >= 0 || e->loc_depth_params >= 0 ||
            e->loc_logic_op >= 0 || e->loc_clip_ctl >= 0)
            update_private_uniforms(ctx, e, e);
        if (e->loc_blend_func >= 0 || e->loc_logic_op >= 0 || ctx->es_blend_on != ctx->blend_enabled)
            sync_blend(ctx, e);
        return;
    }
    gl4a_viewport_restore(ctx);
    if (ctx->current_program || !ctx->program_pipeline) {
        if (ctx->es_blend_on != ctx->blend_enabled)
            sync_blend(ctx, NULL);
        return;
    }
    pthread_mutex_lock(&gl4a_objs.lock);
    struct pipeline *pl = gl4a_map_get(&pipelines, ctx->program_pipeline);
    pthread_mutex_unlock(&gl4a_objs.lock);
    struct gl4a_program *vs = pl && pl->vs ? program_get(pl->vs) : NULL;
    struct gl4a_program *fs = pl && pl->fs ? program_get(pl->fs) : NULL;
    if (vs)
        sync_image_uniforms(ctx, vs);
    if (fs && fs != vs)
        sync_image_uniforms(ctx, fs);
    for (int i = 0; i < 2; i++) {
        struct gl4a_program *sp = i ? fs : vs;
        if (sp && (i == 0 || fs != vs) && (sp->base.storage_writes || sp->base.image_buffers))
            gl4a_buffer_note_gpu_writes(ctx, sp->base.storage_writes, sp->base.image_buffers);
    }
    if (pl)
        update_private_uniforms(ctx, vs ? &vs->base : NULL, fs ? &fs->base : NULL);
    sync_blend(ctx, fs ? &fs->base : NULL);
}

/* ------------------------------------------------------------ draw parameters */

static struct es_prog *vertex_es_prog(struct gl4a_context *ctx)
{
    if (ctx->bound_program)
        return ctx->bound_program->active;
    if (!ctx->program_pipeline)
        return NULL;
    pthread_mutex_lock(&gl4a_objs.lock);
    struct pipeline *pl = gl4a_map_get(&pipelines, ctx->program_pipeline);
    pthread_mutex_unlock(&gl4a_objs.lock);
    struct gl4a_program *vs = pl && pl->vs ? program_get(pl->vs) : NULL;
    return vs ? &vs->base : NULL;
}

bool gl4a_program_uses_draw_params(struct gl4a_context *ctx)
{
    struct es_prog *e = vertex_es_prog(ctx);
    return e && e->loc_draw_params >= 0;
}

bool gl4a_program_draw_params(struct gl4a_context *ctx, GLint base_vertex, GLuint base_instance,
                              GLint draw_id, GLintptr indirect, bool indexed)
{
    struct es_prog *e = vertex_es_prog(ctx);
    if (GL4A_LIKELY(!e || e->loc_draw_params < 0))
        return false;
    GLint word = -1;
    if (e->loc_indirect_buf >= 0 && gl4a_caps.texture_buffer) {
        /* RGBA32I view of the whole indirect buffer on its reserved unit; the
         * sampler must always reference a buffer texture, direct draws included
         * (a sampler/texture type mismatch on a unit fails the draw) */
        struct gl4a_range r = ctx->indirect_tex_range;
        unsigned gen = ctx->indirect_tex_gen;
        if (indirect >= 0) {
            struct gl4a_buffer *b = gl4a_buffer_get(ctx->draw_indirect_buffer, false);
            r = (struct gl4a_range){ ctx->draw_indirect_buffer, 0, b ? b->size : 0 };
            gen = b ? __atomic_load_n(&b->write_gen, __ATOMIC_RELAXED) : 0;
        }
        if (r.size > GL4A_INDIRECT_TBO_MAX_BYTES)
            r.size = GL4A_INDIRECT_TBO_MAX_BYTES; /* draw.c reads larger buffers on the CPU */
        r.size &= ~(GLsizeiptr)3;
        GLint unit = gl4a_caps.indirect_tbo_unit;
        /* re-attached after CPU writes, on its own unit (see apply_ssbo_texel_buffers) */
        if (!ctx->indirect_tex || ctx->indirect_tex_range.buffer != r.buffer ||
            ctx->indirect_tex_range.size != r.size || ctx->indirect_tex_gen != gen) {
            gl4a_es.glActiveTexture(GL_TEXTURE0 + unit);
            if (!ctx->indirect_tex)
                gl4a_es.glGenTextures(1, &ctx->indirect_tex);
            gl4a_es.glBindTexture(GL_TEXTURE_BUFFER, ctx->indirect_tex);
            ctx->indirect_tex_gen = gen;
            tex_buffer_range(ctx, ctx->indirect_tex, GL_R32I, r.buffer, 0, r.size);
            gl4a_es.glActiveTexture(GL_TEXTURE0 + ctx->active_unit);
            ctx->indirect_tex_range = r;
        }
        if (!e->indirect_unit_set) {
            gl4a_es.glProgramUniform1i(e->es, e->loc_indirect_buf, unit);
            e->indirect_unit_set = true;
        }
        if (indirect >= 0 && e->loc_instance_bias >= 0 && !e->instance_bias_set) {
            /* known once indirect draws are probed (draw.c, before this call) */
            gl4a_es.glProgramUniform1i(e->es, e->loc_instance_bias,
                                       gl4a_caps.indirect_instance_bias);
            e->instance_bias_set = true;
        }
        if (indirect >= 0)
            word = (GLint)(indirect / 4);
        if (indirect >= 0 && e->loc_draw_indexed >= 0 && e->last_indexed != (GLint)indexed) {
            gl4a_es.glProgramUniform1i(e->es, e->loc_draw_indexed, indexed);
            e->last_indexed = indexed;
        }
    }
    GLint dp[4] = { base_vertex, (GLint)base_instance, draw_id, word };
    GL4A_TRACE("draw params %d %d %d %d -> driver program %u", dp[0], dp[1], dp[2], dp[3], e->es);
    if (memcmp(dp, e->last_dp, sizeof(dp)) != 0) {
        gl4a_es.glProgramUniform4iv(e->es, e->loc_draw_params, 1, dp);
        memcpy(e->last_dp, dp, sizeof(dp));
    }
    return true;
}

/* ------------------------------------------------------------ uniform mirroring
 * Uniform updates go to the application's program and to all of its variants
 * (through the location map built when the variant was created). */

static struct gl4a_program *mirror_target(struct gl4a_context *ctx, GLuint program)
{
    if (GL4A_LIKELY(__atomic_load_n(&programs_with_variants, __ATOMIC_RELAXED) == 0))
        return NULL;
    struct gl4a_program *p = program ? program_get(program) : ctx->bound_program;
    return p && p->num_variants ? p : NULL;
}

#define VLOC(v, loc) ((loc) >= 0 && (loc) < (v)->loc_map_n ? (v)->loc_map[loc] : -1)

/* glUniform1i[v] on an image uniform: true if handled here. */
static bool set_image_uniform(struct gl4a_context *ctx, struct gl4a_program *p, GLint loc,
                              GLsizei count, const GLint *value)
{
    if (!p || !p->num_imgu || loc < 0 || count < 0)
        return false;
    int first = 0;
    while (first < p->num_imgu && p->imgu[first].loc != loc)
        first++;
    if (first == p->num_imgu)
        return false;
    if (count > 1 && !p->imgu[first].array) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glUniform1iv: image '%s' is not an array",
                       p->imgu[first].name);
        return true;
    }
    GLint max_units = 0;
    gl4a_es.glGetIntegerv(GL_MAX_IMAGE_UNITS, &max_units);
    for (GLsizei i = 0; i < count; i++) {
        if (value[i] < 0 || value[i] >= max_units) {
            gl4a_set_error(ctx, GL_INVALID_VALUE, "glUniform1i: image unit %d", value[i]);
            return true;
        }
    }
    for (GLsizei i = 0; i < count && first + i < p->num_imgu; i++) {
        struct image_uniform *u = &p->imgu[first + i];
        if (u->loc != loc + i)
            break;
        u->app_unit = value[i];
    }
    return true;
}

/* forwards unless the program has an image uniform at that location */
static bool get_image_uniform(GLuint program, GLint loc, GLint *params)
{
    struct gl4a_program *p = program_get(program);
    for (int i = 0; p && i < p->num_imgu; i++) {
        if (p->imgu[i].loc == loc) {
            *params = p->imgu[i].app_unit;
            return true;
        }
    }
    return false;
}

void GL4A_APIENTRY glGetUniformiv(GLuint program, GLint location, GLint *params)
{
    GET_CTX();
    if (!get_image_uniform(program, location, params))
        gl4a_es.glGetUniformiv(program, location, params);
}

void GL4A_APIENTRY glGetnUniformiv(GLuint program, GLint location, GLsizei bufSize, GLint *params)
{
    GET_CTX();
    if (bufSize >= (GLsizei)sizeof(GLint) && get_image_uniform(program, location, params))
        return;
    if (gl4a_es.glGetnUniformiv)
        gl4a_es.glGetnUniformiv(program, location, bufSize, params);
    else
        gl4a_es.glGetUniformiv(program, location, params);
}

#define IMAGE_UNIFORM(p) false

#define UNIFORM_FN(N, T, SUF, ARGS, CALLARGS)                                              \
    void GL4A_APIENTRY glUniform##N##SUF ARGS                                             \
    {                                                                                     \
        GET_CTX();                                                                        \
        if (IMAGE_UNIFORM(ctx->bound_program))                                            \
            return;                                                                       \
        struct gl4a_program *p = mirror_target(ctx, 0);                                   \
        if (!p) {                                                                         \
            gl4a_es.glUniform##N##SUF CALLARGS;                                           \
            return;                                                                       \
        }                                                                                 \
        GLuint prog = p->name;                                                            \
        gl4a_es.glProgramUniform##N##SUF(prog, PROG_CALLARGS(loc));                       \
        for (int i = 0; i < p->num_variants; i++) {                                       \
            struct es_prog *v = &p->variants[i];                                          \
            GLint vl = VLOC(v, loc);                                                      \
            if (!v->failed && vl >= 0)                                                    \
                gl4a_es.glProgramUniform##N##SUF(v->es, PROG_CALLARGS(vl));               \
        }                                                                                 \
    }                                                                                     \
    void GL4A_APIENTRY glProgramUniform##N##SUF(GLuint program, PROG_PARAMS)              \
    {                                                                                     \
        GET_CTX();                                                                        \
        if (IMAGE_UNIFORM(program_get(program)))                                          \
            return;                                                                       \
        gl4a_es.glProgramUniform##N##SUF(program, PROG_CALLARGS(loc));                    \
        struct gl4a_program *p = mirror_target(ctx, program);                             \
        for (int i = 0; p && i < p->num_variants; i++) {                                  \
            struct es_prog *v = &p->variants[i];                                          \
            GLint vl = VLOC(v, loc);                                                      \
            if (!v->failed && vl >= 0)                                                    \
                gl4a_es.glProgramUniform##N##SUF(v->es, PROG_CALLARGS(vl));               \
        }                                                                                 \
    }

/* scalar forms */
#define PROG_PARAMS GLint loc, T x
#define PROG_CALLARGS(l) l, x
#define T GLfloat
UNIFORM_FN(1, GLfloat, f, (GLint loc, GLfloat x), (loc, x))
#undef T
#define T GLint
#undef IMAGE_UNIFORM
#define IMAGE_UNIFORM(p) set_image_uniform(ctx, p, loc, 1, &x)
UNIFORM_FN(1, GLint, i, (GLint loc, GLint x), (loc, x))
#undef IMAGE_UNIFORM
#define IMAGE_UNIFORM(p) false
#undef T
#define T GLuint
UNIFORM_FN(1, GLuint, ui, (GLint loc, GLuint x), (loc, x))
#undef T
#undef PROG_PARAMS
#undef PROG_CALLARGS

#define PROG_PARAMS GLint loc, T x, T y
#define PROG_CALLARGS(l) l, x, y
#define T GLfloat
UNIFORM_FN(2, GLfloat, f, (GLint loc, GLfloat x, GLfloat y), (loc, x, y))
#undef T
#define T GLint
UNIFORM_FN(2, GLint, i, (GLint loc, GLint x, GLint y), (loc, x, y))
#undef T
#define T GLuint
UNIFORM_FN(2, GLuint, ui, (GLint loc, GLuint x, GLuint y), (loc, x, y))
#undef T
#undef PROG_PARAMS
#undef PROG_CALLARGS

#define PROG_PARAMS GLint loc, T x, T y, T z
#define PROG_CALLARGS(l) l, x, y, z
#define T GLfloat
UNIFORM_FN(3, GLfloat, f, (GLint loc, GLfloat x, GLfloat y, GLfloat z), (loc, x, y, z))
#undef T
#define T GLint
UNIFORM_FN(3, GLint, i, (GLint loc, GLint x, GLint y, GLint z), (loc, x, y, z))
#undef T
#define T GLuint
UNIFORM_FN(3, GLuint, ui, (GLint loc, GLuint x, GLuint y, GLuint z), (loc, x, y, z))
#undef T
#undef PROG_PARAMS
#undef PROG_CALLARGS

#define PROG_PARAMS GLint loc, T x, T y, T z, T w
#define PROG_CALLARGS(l) l, x, y, z, w
#define T GLfloat
UNIFORM_FN(4, GLfloat, f, (GLint loc, GLfloat x, GLfloat y, GLfloat z, GLfloat w), (loc, x, y, z, w))
#undef T
#define T GLint
UNIFORM_FN(4, GLint, i, (GLint loc, GLint x, GLint y, GLint z, GLint w), (loc, x, y, z, w))
#undef T
#define T GLuint
UNIFORM_FN(4, GLuint, ui, (GLint loc, GLuint x, GLuint y, GLuint z, GLuint w), (loc, x, y, z, w))
#undef T
#undef PROG_PARAMS
#undef PROG_CALLARGS

/* vector forms */
#define PROG_PARAMS GLint loc, GLsizei count, const T *value
#define PROG_CALLARGS(l) l, count, value
#define VEC(N)                                                                               \
    UNIFORM_FN(N, GLfloat, fv, (GLint loc, GLsizei count, const GLfloat *value), (loc, count, value))
#define T GLfloat
UNIFORM_FN(1, GLfloat, fv, (GLint loc, GLsizei count, const GLfloat *value), (loc, count, value))
UNIFORM_FN(2, GLfloat, fv, (GLint loc, GLsizei count, const GLfloat *value), (loc, count, value))
UNIFORM_FN(3, GLfloat, fv, (GLint loc, GLsizei count, const GLfloat *value), (loc, count, value))
UNIFORM_FN(4, GLfloat, fv, (GLint loc, GLsizei count, const GLfloat *value), (loc, count, value))
#undef T
#define T GLint
#undef IMAGE_UNIFORM
#define IMAGE_UNIFORM(p) set_image_uniform(ctx, p, loc, count, value)
UNIFORM_FN(1, GLint, iv, (GLint loc, GLsizei count, const GLint *value), (loc, count, value))
#undef IMAGE_UNIFORM
#define IMAGE_UNIFORM(p) false
UNIFORM_FN(2, GLint, iv, (GLint loc, GLsizei count, const GLint *value), (loc, count, value))
UNIFORM_FN(3, GLint, iv, (GLint loc, GLsizei count, const GLint *value), (loc, count, value))
UNIFORM_FN(4, GLint, iv, (GLint loc, GLsizei count, const GLint *value), (loc, count, value))
#undef T
#define T GLuint
UNIFORM_FN(1, GLuint, uiv, (GLint loc, GLsizei count, const GLuint *value), (loc, count, value))
UNIFORM_FN(2, GLuint, uiv, (GLint loc, GLsizei count, const GLuint *value), (loc, count, value))
UNIFORM_FN(3, GLuint, uiv, (GLint loc, GLsizei count, const GLuint *value), (loc, count, value))
UNIFORM_FN(4, GLuint, uiv, (GLint loc, GLsizei count, const GLuint *value), (loc, count, value))
#undef T
#undef PROG_PARAMS
#undef PROG_CALLARGS
#undef VEC

/* matrix forms */
#define PROG_PARAMS GLint loc, GLsizei count, GLboolean transpose, const GLfloat *value
#define PROG_CALLARGS(l) l, count, transpose, value
#define MAT(N)                                                                             \
    UNIFORM_FN(Matrix##N, GLfloat, fv,                                                     \
               (GLint loc, GLsizei count, GLboolean transpose, const GLfloat *value),      \
               (loc, count, transpose, value))
MAT(2)
MAT(3)
MAT(4)
MAT(2x3)
MAT(3x2)
MAT(2x4)
MAT(4x2)
MAT(3x4)
MAT(4x3)
#undef MAT
#undef PROG_PARAMS
#undef PROG_CALLARGS

void GL4A_APIENTRY glUniformBlockBinding(GLuint program, GLuint index, GLuint binding)
{
    GET_CTX();
    gl4a_es.glUniformBlockBinding(program, index, binding);
    struct gl4a_program *p = mirror_target(ctx, program);
    if (!p)
        return;
    char bname[256] = "";
    gl4a_es.glGetActiveUniformBlockName(program, index, sizeof(bname), NULL, bname);
    for (int i = 0; i < p->num_variants; i++) {
        if (p->variants[i].failed)
            continue;
        GLuint vi = gl4a_es.glGetUniformBlockIndex(p->variants[i].es, bname);
        if (vi != GL_INVALID_INDEX)
            gl4a_es.glUniformBlockBinding(p->variants[i].es, vi, binding);
    }
}

/* ------------------------------------------------------------ program pipelines */

void GL4A_APIENTRY glBindProgramPipeline(GLuint pipeline)
{
    GET_CTX();
    ctx->program_pipeline = pipeline;
    gl4a_es.glBindProgramPipeline(pipeline);
}

void GL4A_APIENTRY glUseProgramStages(GLuint pipeline, GLbitfield stages, GLuint program)
{
    GET_CTX();
    pthread_mutex_lock(&gl4a_objs.lock);
    struct pipeline *pl = gl4a_map_get(&pipelines, pipeline);
    if (!pl) {
        pl = calloc(1, sizeof(*pl));
        gl4a_map_put(&pipelines, pipeline, pl);
    }
    if (stages & GL_VERTEX_SHADER_BIT)
        pl->vs = program;
    if (stages & GL_FRAGMENT_SHADER_BIT)
        pl->fs = program;
    pthread_mutex_unlock(&gl4a_objs.lock);
    gl4a_es.glUseProgramStages(pipeline, stages, program);
}

void GL4A_APIENTRY glDeleteProgramPipelines(GLsizei n, const GLuint *ids)
{
    GET_CTX();
    pthread_mutex_lock(&gl4a_objs.lock);
    for (GLsizei i = 0; i < n; i++)
        free(gl4a_map_remove(&pipelines, ids[i]));
    pthread_mutex_unlock(&gl4a_objs.lock);
    for (GLsizei i = 0; i < n; i++)
        if (ids[i] == ctx->program_pipeline)
            ctx->program_pipeline = 0;
    gl4a_es.glDeleteProgramPipelines(n, ids);
}

/* ------------------------------------------------------------ uniform reflection
 * GL4ALL-private uniforms are removed from the active uniform lists. */

static struct gl4a_program *hidden_map(GLuint program)
{
    struct gl4a_program *p = program_get(program);
    return p && p->app_to_es ? p : NULL;
}

static GLuint to_es_index(struct gl4a_program *p, GLuint index)
{
    if (!p || index == GL_INVALID_INDEX)
        return index;
    return index < (GLuint)p->num_app_uniforms ? p->app_to_es[index] : 0x7fffffff;
}

static GLuint to_app_index(struct gl4a_program *p, GLuint index)
{
    if (!p || index == GL_INVALID_INDEX)
        return index;
    return p->es_to_app[index] < 0 ? GL_INVALID_INDEX : (GLuint)p->es_to_app[index];
}

static GLuint bv_to_es_index(struct gl4a_program *p, GLuint index)
{
    if (!p || !p->bv_app_to_es || index == GL_INVALID_INDEX)
        return index;
    return index < (GLuint)p->num_app_bvars ? p->bv_app_to_es[index] : 0x7fffffff;
}

/* The members of a uniform or storage block the application sees, as its indices.
 * Returns their number; *out (malloc'ed) may be NULL if only the count is wanted. */
static GLint visible_block_members(struct gl4a_program *p, GLenum iface, GLuint index,
                                   GLint **out)
{
    GLenum q = GL_NUM_ACTIVE_VARIABLES;
    GLint n = 0;
    gl4a_es.glGetProgramResourceiv(p->name, iface, index, 1, &q, 1, NULL, &n);
    GLint *v = calloc(n > 0 ? n : 1, sizeof(GLint));
    q = GL_ACTIVE_VARIABLES;
    if (n > 0)
        gl4a_es.glGetProgramResourceiv(p->name, iface, index, 1, &q, n, NULL, v);
    const GLint *e2a = iface == GL_UNIFORM_BLOCK ? p->es_to_app : p->bv_es_to_app;
    GLint k = 0;
    for (GLint i = 0; i < n; i++)
        if (!e2a || e2a[v[i]] >= 0)
            v[k++] = e2a ? e2a[v[i]] : v[i];
    if (out)
        *out = v;
    else
        free(v);
    return k;
}

/* The GL type of a uniform the driver reports as es_type: bool block members are
 * declared unsigned in the translated shader. */
static GLenum app_uniform_type(struct gl4a_program *p, const char *name, GLenum es_type)
{
    bool may_differ = false;
    switch (es_type) {
    case GL_UNSIGNED_INT: case GL_UNSIGNED_INT_VEC2: case GL_UNSIGNED_INT_VEC3:
    case GL_UNSIGNED_INT_VEC4: case GL_FLOAT: case GL_FLOAT_VEC2: case GL_FLOAT_VEC3:
    case GL_FLOAT_VEC4: case GL_FLOAT_MAT2: case GL_FLOAT_MAT3: case GL_FLOAT_MAT4:
    case GL_FLOAT_MAT2x3: case GL_FLOAT_MAT2x4: case GL_FLOAT_MAT3x2: case GL_FLOAT_MAT3x4:
    case GL_FLOAT_MAT4x2: case GL_FLOAT_MAT4x3:
        may_differ = true;
    }
    if (!p->bool_uniforms || !may_differ)
        return es_type;
    char plain[300];
    size_t n = 0;
    for (const char *c = name; *c && n + 1 < sizeof(plain); c++) {
        if (*c == '[') {
            while (*c && *c != ']')
                c++;
            if (!*c)
                break;
            continue;
        }
        plain[n++] = *c;
    }
    plain[n] = 0;
    for (const char *line = p->bool_uniforms; line && *line;) {
        const char *sp = strchr(line, ' ');
        if (!sp)
            break;
        if ((size_t)(sp - line) == n && !strncmp(line, plain, n))
            return (GLenum)atoi(sp + 1);
        line = strchr(sp, '\n');
        line = line ? line + 1 : NULL;
    }
    return es_type;
}

void GL4A_APIENTRY glGetActiveUniform(GLuint program, GLuint index, GLsizei bufSize,
                                      GLsizei *length, GLint *size, GLenum *type, GLchar *name)
{
    GET_CTX();
    GLuint es = to_es_index(hidden_map(program), index);
    gl4a_es.glGetActiveUniform(program, es, bufSize, length, size, type, name);
    struct gl4a_program *p = program_get(program);
    if (p && p->bool_uniforms && type) {
        char full[300];
        GLint s;
        GLenum t;
        full[0] = 0;
        gl4a_es.glGetActiveUniform(program, es, sizeof(full), NULL, &s, &t, full);
        *type = app_uniform_type(p, full, *type);
    }
}

void GL4A_APIENTRY glGetActiveUniformsiv(GLuint program, GLsizei count, const GLuint *indices,
                                         GLenum pname, GLint *params)
{
    GET_CTX();
    struct gl4a_program *p = hidden_map(program);
    GLuint *mapped = malloc(sizeof(GLuint) * (count > 0 ? count : 1));
    for (GLsizei i = 0; i < count; i++)
        mapped[i] = p ? to_es_index(p, indices[i]) : indices[i];
    gl4a_es.glGetActiveUniformsiv(program, count, mapped, pname, params);
    struct gl4a_program *q = program_get(program);
    if (pname == GL_UNIFORM_TYPE && q && q->bool_uniforms) {
        for (GLsizei i = 0; i < count; i++) {
            char full[300];
            GLint s;
            GLenum t;
            full[0] = 0;
            gl4a_es.glGetActiveUniform(program, mapped[i], sizeof(full), NULL, &s, &t, full);
            params[i] = (GLint)app_uniform_type(q, full, (GLenum)params[i]);
        }
    }
    free(mapped);
}

void GL4A_APIENTRY glGetUniformIndices(GLuint program, GLsizei count,
                                       const GLchar *const *names, GLuint *indices)
{
    GET_CTX();
    gl4a_es.glGetUniformIndices(program, count, names, indices);
    struct gl4a_program *p = hidden_map(program);
    for (GLsizei i = 0; p && i < count; i++)
        indices[i] = to_app_index(p, indices[i]);
}

static void uniform_shape(GLenum type, GLint *cols, GLint *rows)
{
    *cols = 1;
    *rows = 1;
    switch (type) {
    case GL_FLOAT_VEC2: case GL_INT_VEC2: case GL_UNSIGNED_INT_VEC2: case GL_BOOL_VEC2: *rows = 2; break;
    case GL_FLOAT_VEC3: case GL_INT_VEC3: case GL_UNSIGNED_INT_VEC3: case GL_BOOL_VEC3: *rows = 3; break;
    case GL_FLOAT_VEC4: case GL_INT_VEC4: case GL_UNSIGNED_INT_VEC4: case GL_BOOL_VEC4: *rows = 4; break;
    case GL_FLOAT_MAT2: *cols = 2; *rows = 2; break;
    case GL_FLOAT_MAT2x3: *cols = 2; *rows = 3; break;
    case GL_FLOAT_MAT2x4: *cols = 2; *rows = 4; break;
    case GL_FLOAT_MAT3x2: *cols = 3; *rows = 2; break;
    case GL_FLOAT_MAT3: *cols = 3; *rows = 3; break;
    case GL_FLOAT_MAT3x4: *cols = 3; *rows = 4; break;
    case GL_FLOAT_MAT4x2: *cols = 4; *rows = 2; break;
    case GL_FLOAT_MAT4x3: *cols = 4; *rows = 3; break;
    case GL_FLOAT_MAT4: *cols = 4; *rows = 4; break;
    }
}

/* Mali counts a row-major matCxR as C rows when sizing a block, so its last members
 * can end past the reported size; their offsets and strides are right. */
static GLint uniform_block_size(GLuint program, GLuint block, GLint reported)
{
    GLint n = 0;
    gl4a_es.glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS, &n);
    if (n <= 0)
        return reported;
    GLint *indices = malloc(sizeof(GLint) * n);
    gl4a_es.glGetActiveUniformBlockiv(program, block, GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES,
                                      indices);
    GLint size = reported;
    for (GLint i = 0; i < n; i++) {
        GLuint u = (GLuint)indices[i];
        GLint type = 0, count = 1, offset = 0, array_stride = 0, matrix_stride = 0, row_major = 0;
        gl4a_es.glGetActiveUniformsiv(program, 1, &u, GL_UNIFORM_TYPE, &type);
        gl4a_es.glGetActiveUniformsiv(program, 1, &u, GL_UNIFORM_SIZE, &count);
        gl4a_es.glGetActiveUniformsiv(program, 1, &u, GL_UNIFORM_OFFSET, &offset);
        gl4a_es.glGetActiveUniformsiv(program, 1, &u, GL_UNIFORM_ARRAY_STRIDE, &array_stride);
        gl4a_es.glGetActiveUniformsiv(program, 1, &u, GL_UNIFORM_MATRIX_STRIDE, &matrix_stride);
        gl4a_es.glGetActiveUniformsiv(program, 1, &u, GL_UNIFORM_IS_ROW_MAJOR, &row_major);
        GLint cols, rows;
        uniform_shape((GLenum)type, &cols, &rows);
        GLint bytes = cols == 1 ? rows * 4 : (row_major ? rows : cols) * matrix_stride;
        GLint end = offset + (count > 1 ? (count - 1) * array_stride : 0) + bytes;
        if (end > size)
            size = end;
    }
    free(indices);
    return size;
}

void GL4A_APIENTRY glGetActiveUniformBlockiv(GLuint program, GLuint index, GLenum pname,
                                             GLint *params)
{
    GET_CTX();
    struct gl4a_program *p = hidden_map(program);
    GLint nblocks = 0;
    if (p)
        gl4a_es.glGetProgramiv(program, GL_ACTIVE_UNIFORM_BLOCKS, &nblocks);
    if (p && (GLint)index < nblocks &&
        (pname == GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS || pname == GL_UNIFORM_BLOCK_ACTIVE_UNIFORM_INDICES)) {
        GLint *v;
        GLint n = visible_block_members(p, GL_UNIFORM_BLOCK, index, &v);
        if (pname == GL_UNIFORM_BLOCK_ACTIVE_UNIFORMS)
            *params = n;
        else
            memcpy(params, v, n * sizeof(GLint));
        free(v);
        return;
    }
    gl4a_es.glGetActiveUniformBlockiv(program, index, pname, params);
    if (pname == GL_UNIFORM_BLOCK_DATA_SIZE)
        *params = uniform_block_size(program, index, *params);
}

void GL4A_APIENTRY glGetProgramInterfaceiv(GLuint program, GLenum programInterface,
                                           GLenum pname, GLint *params)
{
    GET_CTX();
    struct gl4a_program *p = hidden_map(program);
    if (p && programInterface == GL_UNIFORM && pname == GL_ACTIVE_RESOURCES) {
        *params = p->num_app_uniforms;
        return;
    }
    struct gl4a_program *xp = program_get(program);
    if (xp && xp->bv_app_to_es && programInterface == GL_BUFFER_VARIABLE &&
        pname == GL_ACTIVE_RESOURCES) {
        *params = xp->num_app_bvars;
        return;
    }
    if (xp && xp->linked && xp->xfb && programInterface == GL_TRANSFORM_FEEDBACK_VARYING &&
        (pname == GL_ACTIVE_RESOURCES || pname == GL_MAX_NAME_LENGTH)) {
        struct xfb_out *v;
        int stride[XFB_MAX_BUFFERS];
        int n = xfb_layout(xp, &v, stride), longest = 0;
        for (int i = 0; i < n; i++)
            longest = (int)strlen(v[i].app_name) + 1 > longest ? (int)strlen(v[i].app_name) + 1 : longest;
        free(v);
        *params = pname == GL_ACTIVE_RESOURCES ? n : longest;
        return;
    }
    if (xp && programInterface == GL_TRANSFORM_FEEDBACK_BUFFER) {
        /* GL 4.4: not in ES */
        if (pname != GL_ACTIVE_RESOURCES && pname != GL_MAX_NUM_ACTIVE_VARIABLES) {
            gl4a_set_error(ctx, pname == GL_MAX_NAME_LENGTH ? GL_INVALID_OPERATION : GL_INVALID_ENUM,
                           "glGetProgramInterfaceiv: pname 0x%x", pname);
            return;
        }
        struct xfb_out *v;
        int stride[XFB_MAX_BUFFERS];
        int n = xp->linked ? xfb_layout(xp, &v, stride) : 0;
        int buffers = 0, most = 0;
        for (int b = 0; b < XFB_MAX_BUFFERS; b++) {
            int in_b = 0;
            for (int i = 0; i < n; i++)
                in_b += v[i].buffer == b;
            buffers += in_b > 0;
            most = in_b > most ? in_b : most;
        }
        if (xp->linked)
            free(v);
        *params = pname == GL_ACTIVE_RESOURCES ? buffers : most;
        return;
    }
    gl4a_es.glGetProgramInterfaceiv(program, programInterface, pname, params);
}

/* GL 4.4 transform feedback resource properties (not in ES). Returns false if the
 * query is not about them. */
static bool xfb_resource_iv(struct gl4a_context *ctx, struct gl4a_program *p, GLenum iface,
                            GLuint index, GLsizei propCount, const GLenum *props, GLsizei count,
                            GLsizei *length, GLint *params)
{
    bool ours = iface == GL_TRANSFORM_FEEDBACK_BUFFER;
    for (GLsizei k = 0; k < propCount && iface == GL_TRANSFORM_FEEDBACK_VARYING; k++)
        ours |= props[k] == GL_OFFSET || props[k] == GL_TRANSFORM_FEEDBACK_BUFFER_INDEX;
    if (!p || !p->linked || !(ours || (p->xfb && iface == GL_TRANSFORM_FEEDBACK_VARYING)))
        return false;
    struct xfb_out *v;
    int stride[XFB_MAX_BUFFERS];
    int n = xfb_layout(p, &v, stride);
    const struct xfb_out *var = NULL;
    int buffer = -1;
    if (iface == GL_TRANSFORM_FEEDBACK_BUFFER) {
        buffer = xfb_buffer_at(v, n, (int)index);
    } else if (p->xfb) {
        var = index < (GLuint)n ? &v[index] : NULL; /* the shader's outputs, not the driver's */
    } else {
        char name[128];
        name[0] = 0;
        GLint nv = 0;
        gl4a_es.glGetProgramiv(p->name, GL_TRANSFORM_FEEDBACK_VARYINGS, &nv);
        if ((GLint)index < nv)
            gl4a_es.glGetProgramResourceName(p->name, iface, index, sizeof(name), NULL, name);
        int i = xfb_find(v, n, name);
        var = i >= 0 ? &v[i] : NULL;
    }
    if ((iface == GL_TRANSFORM_FEEDBACK_BUFFER && buffer < 0) ||
        (iface == GL_TRANSFORM_FEEDBACK_VARYING && !var)) {
        free(v);
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetProgramResourceiv: index %u", index);
        return true;
    }
    GLsizei pos = 0;
    for (GLsizei k = 0; k < propCount && pos < count; k++) {
        GLenum q = props[k];
        if (iface == GL_TRANSFORM_FEEDBACK_VARYING) {
            if (q == GL_OFFSET)
                params[pos++] = var->offset;
            else if (q == GL_TRANSFORM_FEEDBACK_BUFFER_INDEX)
                params[pos++] = xfb_buffer_index(v, n, var->buffer);
            else if (p->xfb && q == GL_NAME_LENGTH)
                params[pos++] = (GLint)strlen(var->app_name) + 1;
            else if (p->xfb && q == GL_TYPE)
                params[pos++] = (GLint)var->type;
            else if (p->xfb && q == GL_ARRAY_SIZE)
                params[pos++] = var->array_size ? var->array_size : 1;
            else if (p->xfb) {
                free(v);
                gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetProgramResourceiv: prop 0x%x", q);
                return true;
            } else {
                GLsizei got = 0;
                gl4a_es.glGetProgramResourceiv(p->name, iface, index, 1, &q, count - pos, &got,
                                               params + pos);
                pos += got;
            }
            continue;
        }
        switch (q) {
        case GL_BUFFER_BINDING: params[pos++] = buffer; break;
        case GL_TRANSFORM_FEEDBACK_BUFFER_STRIDE: params[pos++] = stride[buffer]; break;
        case GL_NUM_ACTIVE_VARIABLES:
        case GL_ACTIVE_VARIABLES: {
            int cnt = 0;
            for (int i = 0; i < n; i++)
                if (v[i].buffer == buffer) {
                    if (q == GL_ACTIVE_VARIABLES && pos < count)
                        params[pos++] = i;
                    cnt++;
                }
            if (q == GL_NUM_ACTIVE_VARIABLES)
                params[pos++] = cnt;
            break;
        }
        default:
            free(v);
            gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetProgramResourceiv: prop 0x%x", q);
            return true;
        }
    }
    if (length)
        *length = pos;
    free(v);
    return true;
}

GLuint GL4A_APIENTRY glGetProgramResourceIndex(GLuint program, GLenum programInterface,
                                               const GLchar *name)
{
    GET_CTX(GL_INVALID_INDEX);
    struct gl4a_program *xp = program_get(program);
    if (xp && xp->linked && xp->xfb && programInterface == GL_TRANSFORM_FEEDBACK_VARYING && name) {
        struct xfb_out *v;
        int stride[XFB_MAX_BUFFERS];
        int n = xfb_layout(xp, &v, stride), k = xfb_find(v, n, name);
        free(v);
        return k >= 0 ? (GLuint)k : GL_INVALID_INDEX;
    }
    GLuint i = gl4a_es.glGetProgramResourceIndex(program, programInterface, name);
    if (programInterface == GL_UNIFORM)
        i = to_app_index(hidden_map(program), i);
    if (programInterface == GL_BUFFER_VARIABLE && xp && xp->bv_es_to_app && i != GL_INVALID_INDEX)
        i = xp->bv_es_to_app[i] < 0 ? GL_INVALID_INDEX : (GLuint)xp->bv_es_to_app[i];
    return i;
}

void GL4A_APIENTRY glGetProgramResourceName(GLuint program, GLenum programInterface,
                                            GLuint index, GLsizei bufSize, GLsizei *length,
                                            GLchar *name)
{
    GET_CTX();
    struct gl4a_program *xp = program_get(program);
    if (xp && xp->linked && xp->xfb && programInterface == GL_TRANSFORM_FEEDBACK_VARYING) {
        struct xfb_out *v;
        int stride[XFB_MAX_BUFFERS];
        int n = xfb_layout(xp, &v, stride);
        if (index >= (GLuint)n || bufSize < 0) {
            gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetProgramResourceName: index %u", index);
        } else {
            GLsizei len = bufSize > 0 ? (GLsizei)snprintf(name, bufSize, "%s", v[index].app_name) : 0;
            if (len >= bufSize)
                len = bufSize > 0 ? bufSize - 1 : 0;
            if (length)
                *length = len;
        }
        free(v);
        return;
    }
    if (programInterface == GL_UNIFORM)
        index = to_es_index(hidden_map(program), index);
    if (programInterface == GL_BUFFER_VARIABLE)
        index = bv_to_es_index(xp, index);
    gl4a_es.glGetProgramResourceName(program, programInterface, index, bufSize, length, name);
}

void GL4A_APIENTRY glGetProgramResourceiv(GLuint program, GLenum programInterface, GLuint index,
                                          GLsizei propCount, const GLenum *props, GLsizei count,
                                          GLsizei *length, GLint *params)
{
    GET_CTX();
    struct gl4a_program *p = hidden_map(program);
    if (xfb_resource_iv(ctx, program_get(program), programInterface, index, propCount, props,
                        count, length, params))
        return;
    struct gl4a_program *bp = program_get(program);
    bool block = programInterface == GL_UNIFORM_BLOCK || programInterface == GL_SHADER_STORAGE_BLOCK;
    bool member_props = false;
    for (GLsizei k = 0; k < propCount; k++)
        member_props |= props[k] == GL_NUM_ACTIVE_VARIABLES || props[k] == GL_ACTIVE_VARIABLES;
    GLint nblocks = 0;
    if (bp && block && member_props &&
        (programInterface == GL_UNIFORM_BLOCK ? bp->app_to_es : bp->bv_app_to_es))
        gl4a_es.glGetProgramInterfaceiv(program, programInterface, GL_ACTIVE_RESOURCES, &nblocks);
    if ((GLint)index < nblocks) {
        /* the member lists without the private members, one property at a time */
        GLsizei pos = 0;
        for (GLsizei k = 0; k < propCount && pos < count; k++) {
            GLenum q = props[k];
            if (q == GL_NUM_ACTIVE_VARIABLES || q == GL_ACTIVE_VARIABLES) {
                GLint *v;
                GLint n = visible_block_members(bp, programInterface, index, &v);
                if (q == GL_NUM_ACTIVE_VARIABLES)
                    params[pos++] = n;
                for (GLint i = 0; q == GL_ACTIVE_VARIABLES && i < n && pos < count; i++)
                    params[pos++] = v[i];
                free(v);
                continue;
            }
            GLsizei got = 0;
            gl4a_es.glGetProgramResourceiv(program, programInterface, index, 1, &q, count - pos,
                                           &got, params + pos);
            if (q == GL_BUFFER_DATA_SIZE && programInterface == GL_UNIFORM_BLOCK && got)
                params[pos] = uniform_block_size(program, index, params[pos]);
            pos += got;
        }
        if (length)
            *length = pos;
        return;
    }
    if (programInterface == GL_UNIFORM)
        index = to_es_index(p, index);
    if (programInterface == GL_BUFFER_VARIABLE)
        index = bv_to_es_index(bp, index);
    GLsizei len = 0;
    gl4a_es.glGetProgramResourceiv(program, programInterface, index, propCount, props, count,
                                   &len, params);
    if (length)
        *length = len;
    struct gl4a_program *typed = program_get(program);
    if ((programInterface == GL_UNIFORM || programInterface == GL_BUFFER_VARIABLE) && typed &&
        typed->bool_uniforms) {
        GLsizei pos = 0;
        for (GLsizei k = 0; k < propCount && pos < len; k++, pos++)
            if (props[k] == GL_TYPE) {
                char full[300];
                full[0] = 0;
                gl4a_es.glGetProgramResourceName(program, programInterface, index, sizeof(full), NULL,
                                                  full);
                params[pos] = (GLint)app_uniform_type(typed, full, (GLenum)params[pos]);
            }
    }
    if (programInterface == GL_UNIFORM_BLOCK) {
        GLsizei pos = 0;
        for (GLsizei k = 0; k < propCount && pos < len; k++) {
            if (props[k] == GL_BUFFER_DATA_SIZE)
                params[pos] = uniform_block_size(program, index, params[pos]);
            if (props[k] == GL_ACTIVE_VARIABLES)
                break; /* a run of values: the sizes after it are not worth the walk */
            pos++;
        }
    }
}

/* ------------------------------------------------------------ uniforms (doubles) */

#define D2F(n, src, dst)                         \
    GLfloat dst[64];                             \
    for (int k_ = 0; k_ < (n) && k_ < 64; k_++) \
        dst[k_] = (GLfloat)(src)[k_]

void GL4A_APIENTRY glUniform1d(GLint l, GLdouble x) { gl4a_es.glUniform1f(l, (GLfloat)x); }
void GL4A_APIENTRY glUniform2d(GLint l, GLdouble x, GLdouble y) { gl4a_es.glUniform2f(l, (GLfloat)x, (GLfloat)y); }
void GL4A_APIENTRY glUniform3d(GLint l, GLdouble x, GLdouble y, GLdouble z) { gl4a_es.glUniform3f(l, (GLfloat)x, (GLfloat)y, (GLfloat)z); }
void GL4A_APIENTRY glUniform4d(GLint l, GLdouble x, GLdouble y, GLdouble z, GLdouble w) { gl4a_es.glUniform4f(l, (GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w); }

#define UNIFORM_DV(N, CNT)                                                              \
    void GL4A_APIENTRY glUniform##N##dv(GLint l, GLsizei c, const GLdouble *v)          \
    {                                                                                   \
        for (GLsizei i = 0; i < c; i += 16 / CNT) {                                     \
            GLsizei n = c - i < 16 / CNT ? c - i : 16 / CNT;                            \
            D2F(n * CNT, v + i * CNT, f);                                               \
            gl4a_es.glUniform##N##fv(l + i, n, f);                                      \
        }                                                                               \
    }                                                                                   \
    void GL4A_APIENTRY glProgramUniform##N##dv(GLuint p, GLint l, GLsizei c,            \
                                               const GLdouble *v)                       \
    {                                                                                   \
        for (GLsizei i = 0; i < c; i += 16 / CNT) {                                     \
            GLsizei n = c - i < 16 / CNT ? c - i : 16 / CNT;                            \
            D2F(n * CNT, v + i * CNT, f);                                               \
            gl4a_es.glProgramUniform##N##fv(p, l + i, n, f);                            \
        }                                                                               \
    }
UNIFORM_DV(1, 1)
UNIFORM_DV(2, 2)
UNIFORM_DV(3, 3)
UNIFORM_DV(4, 4)

void GL4A_APIENTRY glProgramUniform1d(GLuint p, GLint l, GLdouble x) { gl4a_es.glProgramUniform1f(p, l, (GLfloat)x); }
void GL4A_APIENTRY glProgramUniform2d(GLuint p, GLint l, GLdouble x, GLdouble y) { gl4a_es.glProgramUniform2f(p, l, (GLfloat)x, (GLfloat)y); }
void GL4A_APIENTRY glProgramUniform3d(GLuint p, GLint l, GLdouble x, GLdouble y, GLdouble z) { gl4a_es.glProgramUniform3f(p, l, (GLfloat)x, (GLfloat)y, (GLfloat)z); }
void GL4A_APIENTRY glProgramUniform4d(GLuint p, GLint l, GLdouble x, GLdouble y, GLdouble z, GLdouble w) { gl4a_es.glProgramUniform4f(p, l, (GLfloat)x, (GLfloat)y, (GLfloat)z, (GLfloat)w); }

#define UNIFORM_MDV(N, CNT)                                                                 \
    void GL4A_APIENTRY glUniformMatrix##N##dv(GLint l, GLsizei c, GLboolean t,              \
                                              const GLdouble *v)                            \
    {                                                                                       \
        for (GLsizei i = 0; i < c; i++) {                                                   \
            D2F(CNT, v + i * CNT, f);                                                       \
            gl4a_es.glUniformMatrix##N##fv(l + i, 1, t, f);                                 \
        }                                                                                   \
    }                                                                                       \
    void GL4A_APIENTRY glProgramUniformMatrix##N##dv(GLuint p, GLint l, GLsizei c,          \
                                                     GLboolean t, const GLdouble *v)        \
    {                                                                                       \
        for (GLsizei i = 0; i < c; i++) {                                                   \
            D2F(CNT, v + i * CNT, f);                                                       \
            gl4a_es.glProgramUniformMatrix##N##fv(p, l + i, 1, t, f);                       \
        }                                                                                   \
    }
UNIFORM_MDV(2, 4)
UNIFORM_MDV(3, 9)
UNIFORM_MDV(4, 16)
UNIFORM_MDV(2x3, 6)
UNIFORM_MDV(2x4, 8)
UNIFORM_MDV(3x2, 6)
UNIFORM_MDV(3x4, 12)
UNIFORM_MDV(4x2, 8)
UNIFORM_MDV(4x3, 12)

/* Components of a GLSL ES type (1 for those without a size). */
static int type_components(GLenum type)
{
    switch (type) {
    case GL_FLOAT: case GL_INT: case GL_UNSIGNED_INT: case GL_BOOL: return 1;
    case GL_FLOAT_VEC2: case GL_INT_VEC2: case GL_UNSIGNED_INT_VEC2: case GL_BOOL_VEC2: return 2;
    case GL_FLOAT_VEC3: case GL_INT_VEC3: case GL_UNSIGNED_INT_VEC3: case GL_BOOL_VEC3: return 3;
    case GL_FLOAT_VEC4: case GL_INT_VEC4: case GL_UNSIGNED_INT_VEC4: case GL_BOOL_VEC4: return 4;
    case GL_FLOAT_MAT2: return 4;
    case GL_FLOAT_MAT2x3: case GL_FLOAT_MAT3x2: return 6;
    case GL_FLOAT_MAT2x4: case GL_FLOAT_MAT4x2: return 8;
    case GL_FLOAT_MAT3: return 9;
    case GL_FLOAT_MAT3x4: case GL_FLOAT_MAT4x3: return 12;
    case GL_FLOAT_MAT4: return 16;
    default: return 1;
    }
}

/* Number of float components of the uniform at location (16 if unknown). */
static int uniform_components(GLuint program, GLint location)
{
    GLint n = 0, maxlen = 0;
    gl4a_es.glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &n);
    gl4a_es.glGetProgramiv(program, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxlen);
    char *name = malloc(maxlen + 16);
    int comps = 0; /* not a uniform: nothing to write */
    for (GLint i = 0; i < n && name; i++) {
        GLint size = 0;
        GLenum type = 0;
        gl4a_es.glGetActiveUniform(program, i, maxlen, NULL, &size, &type, name);
        /* only the last index: "s[1].a[0]" is the array a of element 1 of s */
        size_t len = strlen(name);
        if (len > 3 && strcmp(name + len - 3, "[0]") == 0)
            name[len - 3] = 0;
        GLint base = gl4a_es.glGetUniformLocation(program, name);
        if (base < 0 || location < base || location >= base + size)
            continue;
        comps = type_components(type);
        break;
    }
    free(name);
    return comps;
}

void GL4A_APIENTRY glGetnUniformdv(GLuint program, GLint location, GLsizei bufSize,
                                   GLdouble *params)
{
    GET_CTX();
    /* double uniforms are stored as floats in the ES program */
    GLfloat f[16] = {0};
    gl4a_es.glGetUniformfv(program, location, f);
    int n = uniform_components(program, location);
    if ((size_t)bufSize < n * sizeof(GLdouble)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetnUniformdv: buffer too small");
        return;
    }
    for (int i = 0; i < n; i++)
        params[i] = f[i];
}

void GL4A_APIENTRY glGetUniformdv(GLuint program, GLint location, GLdouble *params)
{
    glGetnUniformdv(program, location, 16 * sizeof(GLdouble), params);
}

/* ------------------------------------------------------------ reflection extras */

void GL4A_APIENTRY glGetActiveUniformName(GLuint program, GLuint uniformIndex, GLsizei bufSize,
                                          GLsizei *length, GLchar *uniformName)
{
    GET_CTX();
    GLint size;
    GLenum type;
    glGetActiveUniform(program, uniformIndex, bufSize, length, &size, &type, uniformName);
}

void GL4A_APIENTRY glGetActiveAtomicCounterBufferiv(GLuint program, GLuint bufferIndex,
                                                    GLenum pname, GLint *params)
{
    GET_CTX();
    if (!gl4a_es.glGetProgramResourceiv) {
        gl4a_missing_es("glGetActiveAtomicCounterBufferiv");
        return;
    }
    GLenum prop;
    switch (pname) {
    case GL_ATOMIC_COUNTER_BUFFER_BINDING: prop = GL_BUFFER_BINDING; break;
    case GL_ATOMIC_COUNTER_BUFFER_DATA_SIZE: prop = GL_BUFFER_DATA_SIZE; break;
    case GL_ATOMIC_COUNTER_BUFFER_ACTIVE_ATOMIC_COUNTERS: prop = GL_NUM_ACTIVE_VARIABLES; break;
    case GL_ATOMIC_COUNTER_BUFFER_ACTIVE_ATOMIC_COUNTER_INDICES: prop = GL_ACTIVE_VARIABLES; break;
    case GL_ATOMIC_COUNTER_BUFFER_REFERENCED_BY_VERTEX_SHADER: prop = GL_REFERENCED_BY_VERTEX_SHADER; break;
    case GL_ATOMIC_COUNTER_BUFFER_REFERENCED_BY_TESS_CONTROL_SHADER: prop = GL_REFERENCED_BY_TESS_CONTROL_SHADER; break;
    case GL_ATOMIC_COUNTER_BUFFER_REFERENCED_BY_TESS_EVALUATION_SHADER: prop = GL_REFERENCED_BY_TESS_EVALUATION_SHADER; break;
    case GL_ATOMIC_COUNTER_BUFFER_REFERENCED_BY_GEOMETRY_SHADER: prop = GL_REFERENCED_BY_GEOMETRY_SHADER; break;
    case GL_ATOMIC_COUNTER_BUFFER_REFERENCED_BY_FRAGMENT_SHADER: prop = GL_REFERENCED_BY_FRAGMENT_SHADER; break;
    case GL_ATOMIC_COUNTER_BUFFER_REFERENCED_BY_COMPUTE_SHADER: prop = GL_REFERENCED_BY_COMPUTE_SHADER; break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetActiveAtomicCounterBufferiv(%s)",
                       gl4a_enum_str(pname));
        return;
    }
    GLint count = 1;
    if (prop == GL_ACTIVE_VARIABLES)
        gl4a_es.glGetProgramResourceiv(program, GL_ATOMIC_COUNTER_BUFFER, bufferIndex, 1,
                                       (GLenum[]){ GL_NUM_ACTIVE_VARIABLES }, 1, NULL, &count);
    gl4a_es.glGetProgramResourceiv(program, GL_ATOMIC_COUNTER_BUFFER, bufferIndex, 1, &prop,
                                   count, NULL, params);
}

void GL4A_APIENTRY glShaderStorageBlockBinding(GLuint program, GLuint storageBlockIndex,
                                               GLuint storageBlockBinding)
{
    GET_CTX();
    GLint cur = -1;
    GLenum prop = GL_BUFFER_BINDING;
    if (gl4a_es.glGetProgramResourceiv)
        gl4a_es.glGetProgramResourceiv(program, GL_SHADER_STORAGE_BLOCK, storageBlockIndex, 1,
                                       &prop, 1, NULL, &cur);
    if (cur == (GLint)storageBlockBinding)
        return;
    GL4A_WARN_ONCE("glShaderStorageBlockBinding cannot change bindings on OpenGL ES; use "
                   "layout(binding = N) in the shader");
    gl4a_set_error(ctx, GL_INVALID_OPERATION, "glShaderStorageBlockBinding unsupported");
}


void GL4A_APIENTRY glObjectLabel(GLenum identifier, GLuint name, GLsizei length, const GLchar *label)
{
    GET_CTX();
    if (identifier == GL_PROGRAM) {
        struct gl4a_program *p = program_get(name);
        if (p) {
            free(p->label);
            p->label = label ? (length < 0 ? strdup(label) : strndup(label, length)) : NULL;
        }
    }
    if (gl4a_es.glObjectLabel)
        gl4a_es.glObjectLabel(identifier, name, length, label);
}

const char *gl4a_program_label(struct gl4a_context *ctx)
{
    static __thread char buf[32];
    struct gl4a_program *p = ctx->bound_program;
    if (p && p->label)
        return p->label;
    snprintf(buf, sizeof(buf), "program %u", p ? p->name : 0);
    return buf;
}

GLuint gl4a_program_name(struct gl4a_context *ctx)
{
    return ctx->bound_program ? ctx->bound_program->name : 0;
}
