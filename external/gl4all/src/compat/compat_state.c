/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: matrix stacks, current values, lighting, texture
 * environment, texture coordinate generation, fog, alpha test, clip planes,
 * enables and queries. */
#include "compat/compat.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ helpers */

void ff_mat_identity(float *m)
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

/* out = a * b (column-major); out may alias a or b */
void ff_mat_mul(float *out, const float *a, const float *b)
{
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 4; i++)
            r[c * 4 + i] = a[i] * b[c * 4] + a[4 + i] * b[c * 4 + 1] + a[8 + i] * b[c * 4 + 2] +
                           a[12 + i] * b[c * 4 + 3];
    memcpy(out, r, sizeof(r));
}

bool ff_mat_invert(float *out, const float *m)
{
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
             m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
             m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
              m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
             m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
             m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
             m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
             m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
              m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
             m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
              m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (det == 0.0f)
        return false;
    det = 1.0f / det;
    for (int i = 0; i < 16; i++)
        out[i] = inv[i] * det;
    return true;
}

static void stack_init(struct ff_stack *s, int max)
{
    s->m = calloc(max, sizeof(*s->m));
    s->max = max;
    s->depth = 1;
    ff_mat_identity(s->m[0]);
}

float *ff_top(struct ff_stack *s)
{
    return s->m[s->depth - 1];
}

static GLuint unit_index(struct gl4a_context *ctx)
{
    return ctx->active_unit < FF_MAX_UNITS ? ctx->active_unit : FF_MAX_UNITS - 1;
}

struct ff_stack *ff_current_stack(struct gl4a_compat *cs)
{
    switch (cs->matrix_mode) {
    case GL_PROJECTION: return &cs->proj;
    case GL_TEXTURE: return &cs->unit[unit_index(gl4a_current)].tm;
    case GL_COLOR: return &cs->color;
    default: return &cs->mv;
    }
}

static void set4(float *d, float a, float b, float c, float e)
{
    d[0] = a, d[1] = b, d[2] = c, d[3] = e;
}

unsigned ff_attr_bit(int slot)
{
    switch (slot) {
    case IV_POS: return 1u << 0;
    case IV_NORMAL: return 1u << 1;
    case IV_COLOR: return 1u << 2;
    case IV_COLOR2: return 1u << 3;
    case IV_FOG: return 1u << 4;
    }
    return 1u << (5 + (slot - IV_TEX) / 4);
}

/* ------------------------------------------------------------ lifetime */

void gl4a_compat_init(struct gl4a_context *ctx)
{
    struct gl4a_compat *cs = calloc(1, sizeof(*cs));
    ctx->compat = cs;
    cs->matrix_mode = GL_MODELVIEW;
    stack_init(&cs->mv, FF_MV_DEPTH);
    stack_init(&cs->proj, FF_PROJ_DEPTH);
    stack_init(&cs->color, FF_TEX_DEPTH);
    set4(cs->cur + IV_POS, 0, 0, 0, 1);
    set4(cs->cur + IV_NORMAL, 0, 0, 1, 0);
    set4(cs->cur + IV_COLOR, 1, 1, 1, 1);
    set4(cs->cur + IV_COLOR2, 0, 0, 0, 1);
    for (int u = 0; u < FF_MAX_UNITS; u++)
        set4(cs->cur + IV_TEX + 4 * u, 0, 0, 0, 1);
    cs->cur_dirty = ~0u;
    cs->cur_edge = GL_TRUE;
    for (int i = 0; i < FF_MAX_LIGHTS; i++) {
        struct ff_light *l = &cs->light[i];
        set4(l->ambient, 0, 0, 0, 1);
        if (i == 0) {
            set4(l->diffuse, 1, 1, 1, 1);
            set4(l->specular, 1, 1, 1, 1);
        } else {
            set4(l->diffuse, 0, 0, 0, 1);
            set4(l->specular, 0, 0, 0, 1);
        }
        set4(l->position, 0, 0, 1, 0);
        l->spot_dir[2] = -1;
        l->spot_cutoff = 180;
        l->attenuation[0] = 1;
    }
    set4(cs->lm_ambient, 0.2f, 0.2f, 0.2f, 1);
    cs->lm_color_control = GL_SINGLE_COLOR;
    for (int f = 0; f < 2; f++) {
        set4(cs->mat[f].ambient, 0.2f, 0.2f, 0.2f, 1);
        set4(cs->mat[f].diffuse, 0.8f, 0.8f, 0.8f, 1);
        set4(cs->mat[f].specular, 0, 0, 0, 1);
        set4(cs->mat[f].emission, 0, 0, 0, 1);
    }
    cs->cm_face = GL_FRONT_AND_BACK;
    cs->cm_mode = GL_AMBIENT_AND_DIFFUSE;
    cs->shade_model = GL_SMOOTH;
    cs->fog_mode = GL_EXP;
    cs->fog_density = 1;
    cs->fog_end = 1;
    cs->fog_coord_src = GL_FRAGMENT_DEPTH;
    cs->alpha_func = GL_ALWAYS;
    cs->point_size_max = 64;
    cs->point_fade = 1;
    cs->point_atten[0] = 1;
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        struct ff_unit *t = &cs->unit[u];
        t->env_mode = GL_MODULATE;
        t->combine_rgb = t->combine_alpha = GL_MODULATE;
        t->src_rgb[0] = t->src_alpha[0] = GL_TEXTURE;
        t->src_rgb[1] = t->src_alpha[1] = GL_PREVIOUS;
        t->src_rgb[2] = t->src_alpha[2] = GL_CONSTANT;
        for (int i = 0; i < 3; i++) {
            t->op_rgb[i] = i == 2 ? GL_SRC_ALPHA : GL_SRC_COLOR;
            t->op_alpha[i] = GL_SRC_ALPHA;
        }
        t->rgb_scale = t->alpha_scale = 1;
        for (int c = 0; c < 4; c++) {
            t->gen[c].mode = GL_EYE_LINEAR;
            t->gen[c].object_plane[c] = c < 2 ? 1.0f : 0.0f;
            t->gen[c].eye_plane[c] = c < 2 ? 1.0f : 0.0f;
        }
        stack_init(&t->tm, FF_TEX_DEPTH);
    }
    cs->zoom[0] = cs->zoom[1] = 1;
    cs->raster_valid = true;
    set4(cs->raster_pos, 0, 0, 0, 1);
    set4(cs->raster_color, 1, 1, 1, 1);
    set4(cs->raster_tex, 0, 0, 0, 1);
    cs->state_gen = 1;
}

void gl4a_compat_destroy(struct gl4a_context *ctx)
{
    struct gl4a_compat *cs = ctx->compat;
    if (!cs)
        return;
    ff_programs_free(cs);
    ff_attrib_free(cs);
    if (cs->im_vao)
        gl4a_es.glDeleteVertexArrays(1, &cs->im_vao);
    if (cs->im_vbo)
        gl4a_es.glDeleteBuffers(1, &cs->im_vbo);
    if (cs->quad_ebo)
        gl4a_es.glDeleteBuffers(1, &cs->quad_ebo);
    if (cs->pix_vao)
        gl4a_es.glDeleteVertexArrays(1, &cs->pix_vao);
    if (cs->pix_vbo)
        gl4a_es.glDeleteBuffers(1, &cs->pix_vbo);
    if (cs->pix_tex)
        gl4a_es.glDeleteTextures(1, &cs->pix_tex);
    if (cs->pix_prog)
        gl4a_es.glDeleteProgram(cs->pix_prog);
    free(cs->mv.m);
    free(cs->proj.m);
    free(cs->color.m);
    for (int u = 0; u < FF_MAX_UNITS; u++)
        free(cs->unit[u].tm.m);
    free(cs->verts);
    free(cs->expand);
    free(cs->dl);
    free(cs);
    ctx->compat = NULL;
}

/* ------------------------------------------------------------ matrices */

void GL4A_APIENTRY glMatrixMode(GLenum mode)
{
    COMPAT_CTX();
    if (mode != GL_MODELVIEW && mode != GL_PROJECTION && mode != GL_TEXTURE && mode != GL_COLOR) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glMatrixMode(%s)", gl4a_enum_str(mode));
        return;
    }
    cs->matrix_mode = mode;
}

static void mult(struct gl4a_compat *cs, const float *m)
{
    float *t = ff_top(ff_current_stack(cs));
    ff_mat_mul(t, t, m);
    cs->state_gen++;
}

void GL4A_APIENTRY glLoadIdentity(void)
{
    COMPAT_CTX();
    ff_mat_identity(ff_top(ff_current_stack(cs)));
    cs->state_gen++;
}

void GL4A_APIENTRY glLoadMatrixf(const GLfloat *m)
{
    COMPAT_CTX();
    memcpy(ff_top(ff_current_stack(cs)), m, 16 * sizeof(float));
    cs->state_gen++;
}

void GL4A_APIENTRY glLoadMatrixd(const GLdouble *m)
{
    COMPAT_CTX();
    float *t = ff_top(ff_current_stack(cs));
    for (int i = 0; i < 16; i++)
        t[i] = (float)m[i];
    cs->state_gen++;
}

void GL4A_APIENTRY glMultMatrixf(const GLfloat *m)
{
    COMPAT_CTX();
    mult(cs, m);
}

void GL4A_APIENTRY glMultMatrixd(const GLdouble *m)
{
    COMPAT_CTX();
    float f[16];
    for (int i = 0; i < 16; i++)
        f[i] = (float)m[i];
    mult(cs, f);
}

static void transpose(float *o, const float *m)
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            o[c * 4 + r] = m[r * 4 + c];
}

void GL4A_APIENTRY glLoadTransposeMatrixf(const GLfloat *m)
{
    COMPAT_CTX();
    transpose(ff_top(ff_current_stack(cs)), m);
    cs->state_gen++;
}

void GL4A_APIENTRY glLoadTransposeMatrixd(const GLdouble *m)
{
    COMPAT_CTX();
    float f[16];
    for (int i = 0; i < 16; i++)
        f[i] = (float)m[i];
    transpose(ff_top(ff_current_stack(cs)), f);
    cs->state_gen++;
}

void GL4A_APIENTRY glMultTransposeMatrixf(const GLfloat *m)
{
    COMPAT_CTX();
    float t[16];
    transpose(t, m);
    mult(cs, t);
}

void GL4A_APIENTRY glMultTransposeMatrixd(const GLdouble *m)
{
    COMPAT_CTX();
    float f[16], t[16];
    for (int i = 0; i < 16; i++)
        f[i] = (float)m[i];
    transpose(t, f);
    mult(cs, t);
}

static void rotate(struct gl4a_compat *cs, float angle, float x, float y, float z)
{
    float len = sqrtf(x * x + y * y + z * z);
    if (len == 0.0f)
        return;
    x /= len, y /= len, z /= len;
    float a = angle * (float)M_PI / 180.0f, c = cosf(a), s = sinf(a), t = 1.0f - c;
    float m[16] = { x * x * t + c,     y * x * t + z * s, x * z * t - y * s, 0,
                    x * y * t - z * s, y * y * t + c,     y * z * t + x * s, 0,
                    x * z * t + y * s, y * z * t - x * s, z * z * t + c,     0,
                    0,                 0,                 0,                 1 };
    mult(cs, m);
}

void GL4A_APIENTRY glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
    COMPAT_CTX();
    rotate(cs, angle, x, y, z);
}

void GL4A_APIENTRY glRotated(GLdouble angle, GLdouble x, GLdouble y, GLdouble z)
{
    COMPAT_CTX();
    rotate(cs, (float)angle, (float)x, (float)y, (float)z);
}

static void translate(struct gl4a_compat *cs, float x, float y, float z)
{
    float m[16];
    ff_mat_identity(m);
    m[12] = x, m[13] = y, m[14] = z;
    mult(cs, m);
}

void GL4A_APIENTRY glTranslatef(GLfloat x, GLfloat y, GLfloat z)
{
    COMPAT_CTX();
    translate(cs, x, y, z);
}

void GL4A_APIENTRY glTranslated(GLdouble x, GLdouble y, GLdouble z)
{
    COMPAT_CTX();
    translate(cs, (float)x, (float)y, (float)z);
}

static void scale(struct gl4a_compat *cs, float x, float y, float z)
{
    float m[16];
    ff_mat_identity(m);
    m[0] = x, m[5] = y, m[10] = z;
    mult(cs, m);
}

void GL4A_APIENTRY glScalef(GLfloat x, GLfloat y, GLfloat z)
{
    COMPAT_CTX();
    scale(cs, x, y, z);
}

void GL4A_APIENTRY glScaled(GLdouble x, GLdouble y, GLdouble z)
{
    COMPAT_CTX();
    scale(cs, (float)x, (float)y, (float)z);
}

void GL4A_APIENTRY glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n,
                             GLdouble f)
{
    COMPAT_CTX();
    if (n <= 0 || f <= 0 || l == r || b == t || n == f) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glFrustum");
        return;
    }
    float m[16] = { 0 };
    m[0] = (float)(2 * n / (r - l));
    m[5] = (float)(2 * n / (t - b));
    m[8] = (float)((r + l) / (r - l));
    m[9] = (float)((t + b) / (t - b));
    m[10] = (float)(-(f + n) / (f - n));
    m[11] = -1;
    m[14] = (float)(-2 * f * n / (f - n));
    mult(cs, m);
}

void GL4A_APIENTRY glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    COMPAT_CTX();
    if (l == r || b == t || n == f) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glOrtho");
        return;
    }
    float m[16];
    ff_mat_identity(m);
    m[0] = (float)(2 / (r - l));
    m[5] = (float)(2 / (t - b));
    m[10] = (float)(-2 / (f - n));
    m[12] = (float)(-(r + l) / (r - l));
    m[13] = (float)(-(t + b) / (t - b));
    m[14] = (float)(-(f + n) / (f - n));
    mult(cs, m);
}

void GL4A_APIENTRY glPushMatrix(void)
{
    COMPAT_CTX();
    struct ff_stack *s = ff_current_stack(cs);
    if (s->depth >= s->max) {
        gl4a_set_error(ctx, GL_STACK_OVERFLOW, "glPushMatrix");
        return;
    }
    memcpy(s->m[s->depth], s->m[s->depth - 1], sizeof(s->m[0]));
    s->depth++;
}

void GL4A_APIENTRY glPopMatrix(void)
{
    COMPAT_CTX();
    struct ff_stack *s = ff_current_stack(cs);
    if (s->depth <= 1) {
        gl4a_set_error(ctx, GL_STACK_UNDERFLOW, "glPopMatrix");
        return;
    }
    s->depth--;
    cs->state_gen++;
}

/* ------------------------------------------------------------ current values */

void ff_set_attr(struct gl4a_compat *cs, int slot, float x, float y, float z, float w, int n)
{
    float *d = cs->cur + slot;
    d[0] = x;
    if (n > 1)
        d[1] = y;
    if (n > 2)
        d[2] = z;
    if (n > 3)
        d[3] = w;
    unsigned bit = ff_attr_bit(slot);
    if (cs->in_begin)
        cs->im_mask |= bit;
    cs->cur_dirty |= bit;
    if (slot == IV_COLOR && cs->color_material && !cs->in_begin)
        cs->state_gen++; /* material tracks the color (queries) */
}

/* sends changed current values to the driver's generic attributes */
void ff_sync_current(struct gl4a_compat *cs)
{
    unsigned d = cs->cur_dirty & ~1u;
    cs->cur_dirty = 0;
    if (!d)
        return;
    if (d & (1u << 1))
        gl4a_es.glVertexAttrib4f(FF_ATTR_NORMAL, cs->cur[IV_NORMAL], cs->cur[IV_NORMAL + 1],
                                 cs->cur[IV_NORMAL + 2], 1.0f);
    if (d & (1u << 2))
        gl4a_es.glVertexAttrib4fv(FF_ATTR_COLOR, cs->cur + IV_COLOR);
    if (d & (1u << 3))
        gl4a_es.glVertexAttrib4fv(FF_ATTR_COLOR2, cs->cur + IV_COLOR2);
    if (d & (1u << 4))
        gl4a_es.glVertexAttrib1f(FF_ATTR_FOG, cs->cur[IV_FOG]);
    for (int u = 0; u < FF_MAX_UNITS; u++)
        if (d & (1u << (5 + u)))
            gl4a_es.glVertexAttrib4fv(FF_ATTR_TEX0 + u, cs->cur + IV_TEX + 4 * u);
}

/* integer to float conversions of normalized colors and normals */
#define CV_B(x) ((GLfloat)(x) / 127.0f)
#define CV_UB(x) ((GLfloat)(x) / 255.0f)
#define CV_S(x) ((GLfloat)(x) / 32767.0f)
#define CV_US(x) ((GLfloat)(x) / 65535.0f)
#define CV_I(x) ((GLfloat)((double)(x) / 2147483647.0))
#define CV_UI(x) ((GLfloat)((double)(x) / 4294967295.0))
#define CV_F(x) ((GLfloat)(x))

static void color(float r, float g, float b, float a)
{
    COMPAT_CTX();
    ff_set_attr(cs, IV_COLOR, r, g, b, a, 4);
}

#define COLOR_FNS(suf, T, CV)                                                               \
    void GL4A_APIENTRY glColor3##suf(T r, T g, T b) { color(CV(r), CV(g), CV(b), 1.0f); }  \
    void GL4A_APIENTRY glColor3##suf##v(const T *v) { color(CV(v[0]), CV(v[1]), CV(v[2]), 1.0f); } \
    void GL4A_APIENTRY glColor4##suf(T r, T g, T b, T a) { color(CV(r), CV(g), CV(b), CV(a)); } \
    void GL4A_APIENTRY glColor4##suf##v(const T *v)                                         \
    {                                                                                       \
        color(CV(v[0]), CV(v[1]), CV(v[2]), CV(v[3]));                                      \
    }
COLOR_FNS(b, GLbyte, CV_B)
COLOR_FNS(ub, GLubyte, CV_UB)
COLOR_FNS(s, GLshort, CV_S)
COLOR_FNS(us, GLushort, CV_US)
COLOR_FNS(i, GLint, CV_I)
COLOR_FNS(ui, GLuint, CV_UI)
COLOR_FNS(f, GLfloat, CV_F)
COLOR_FNS(d, GLdouble, CV_F)

static void color2(float r, float g, float b)
{
    COMPAT_CTX();
    ff_set_attr(cs, IV_COLOR2, r, g, b, 1.0f, 3);
}

#define COLOR2_FNS(suf, T, CV)                                                              \
    void GL4A_APIENTRY glSecondaryColor3##suf(T r, T g, T b) { color2(CV(r), CV(g), CV(b)); } \
    void GL4A_APIENTRY glSecondaryColor3##suf##v(const T *v) { color2(CV(v[0]), CV(v[1]), CV(v[2])); }
COLOR2_FNS(b, GLbyte, CV_B)
COLOR2_FNS(ub, GLubyte, CV_UB)
COLOR2_FNS(s, GLshort, CV_S)
COLOR2_FNS(us, GLushort, CV_US)
COLOR2_FNS(i, GLint, CV_I)
COLOR2_FNS(ui, GLuint, CV_UI)
COLOR2_FNS(f, GLfloat, CV_F)
COLOR2_FNS(d, GLdouble, CV_F)

static void normal(float x, float y, float z)
{
    COMPAT_CTX();
    ff_set_attr(cs, IV_NORMAL, x, y, z, 0.0f, 3);
}

#define NORMAL_FNS(suf, T, CV)                                                              \
    void GL4A_APIENTRY glNormal3##suf(T x, T y, T z) { normal(CV(x), CV(y), CV(z)); }      \
    void GL4A_APIENTRY glNormal3##suf##v(const T *v) { normal(CV(v[0]), CV(v[1]), CV(v[2])); }
NORMAL_FNS(b, GLbyte, CV_B)
NORMAL_FNS(s, GLshort, CV_S)
NORMAL_FNS(i, GLint, CV_I)
NORMAL_FNS(f, GLfloat, CV_F)
NORMAL_FNS(d, GLdouble, CV_F)

static void texcoord(GLuint unit, float s, float t, float r, float q)
{
    COMPAT_CTX();
    if (unit >= FF_MAX_UNITS)
        return;
    ff_set_attr(cs, IV_TEX + 4 * unit, s, t, r, q, 4);
}

#define TEX_FNS(suf, T)                                                                     \
    void GL4A_APIENTRY glTexCoord1##suf(T s) { texcoord(0, s, 0, 0, 1); }                  \
    void GL4A_APIENTRY glTexCoord1##suf##v(const T *v) { texcoord(0, v[0], 0, 0, 1); }     \
    void GL4A_APIENTRY glTexCoord2##suf(T s, T t) { texcoord(0, s, t, 0, 1); }             \
    void GL4A_APIENTRY glTexCoord2##suf##v(const T *v) { texcoord(0, v[0], v[1], 0, 1); }  \
    void GL4A_APIENTRY glTexCoord3##suf(T s, T t, T r) { texcoord(0, s, t, r, 1); }        \
    void GL4A_APIENTRY glTexCoord3##suf##v(const T *v) { texcoord(0, v[0], v[1], v[2], 1); } \
    void GL4A_APIENTRY glTexCoord4##suf(T s, T t, T r, T q) { texcoord(0, s, t, r, q); }   \
    void GL4A_APIENTRY glTexCoord4##suf##v(const T *v) { texcoord(0, v[0], v[1], v[2], v[3]); } \
    void GL4A_APIENTRY glMultiTexCoord1##suf(GLenum u, T s) { texcoord(u - GL_TEXTURE0, s, 0, 0, 1); } \
    void GL4A_APIENTRY glMultiTexCoord1##suf##v(GLenum u, const T *v)                       \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, v[0], 0, 0, 1);                                           \
    }                                                                                       \
    void GL4A_APIENTRY glMultiTexCoord2##suf(GLenum u, T s, T t)                            \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, s, t, 0, 1);                                              \
    }                                                                                       \
    void GL4A_APIENTRY glMultiTexCoord2##suf##v(GLenum u, const T *v)                       \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, v[0], v[1], 0, 1);                                        \
    }                                                                                       \
    void GL4A_APIENTRY glMultiTexCoord3##suf(GLenum u, T s, T t, T r)                       \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, s, t, r, 1);                                              \
    }                                                                                       \
    void GL4A_APIENTRY glMultiTexCoord3##suf##v(GLenum u, const T *v)                       \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, v[0], v[1], v[2], 1);                                     \
    }                                                                                       \
    void GL4A_APIENTRY glMultiTexCoord4##suf(GLenum u, T s, T t, T r, T q)                  \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, s, t, r, q);                                              \
    }                                                                                       \
    void GL4A_APIENTRY glMultiTexCoord4##suf##v(GLenum u, const T *v)                       \
    {                                                                                       \
        texcoord(u - GL_TEXTURE0, v[0], v[1], v[2], v[3]);                                  \
    }
TEX_FNS(s, GLshort)
TEX_FNS(i, GLint)
TEX_FNS(f, GLfloat)
TEX_FNS(d, GLdouble)

static void fogcoord(float f)
{
    COMPAT_CTX();
    ff_set_attr(cs, IV_FOG, f, 0, 0, 0, 1);
}

void GL4A_APIENTRY glFogCoordf(GLfloat f) { fogcoord(f); }
void GL4A_APIENTRY glFogCoordfv(const GLfloat *f) { fogcoord(f[0]); }
void GL4A_APIENTRY glFogCoordd(GLdouble f) { fogcoord((float)f); }
void GL4A_APIENTRY glFogCoorddv(const GLdouble *f) { fogcoord((float)f[0]); }

void GL4A_APIENTRY glEdgeFlag(GLboolean flag)
{
    COMPAT_CTX();
    cs->cur_edge = flag;
}

void GL4A_APIENTRY glEdgeFlagv(const GLboolean *flag)
{
    COMPAT_CTX();
    cs->cur_edge = *flag;
}

/* color index mode does not exist on RGBA visuals: accepted and ignored */
#define INDEX_FNS(suf, T)                                                                   \
    void GL4A_APIENTRY glIndex##suf(T c) { COMPAT_CTX(); cs->cur_index = (float)c; }       \
    void GL4A_APIENTRY glIndex##suf##v(const T *c) { COMPAT_CTX(); cs->cur_index = (float)c[0]; }
INDEX_FNS(s, GLshort)
INDEX_FNS(i, GLint)
INDEX_FNS(f, GLfloat)
INDEX_FNS(d, GLdouble)
INDEX_FNS(ub, GLubyte)

void GL4A_APIENTRY glIndexMask(GLuint mask) { (void)mask; }
void GL4A_APIENTRY glClearIndex(GLfloat c) { (void)c; }

/* ------------------------------------------------------------ lighting */

static int light_index(struct gl4a_context *ctx, GLenum light)
{
    if (light < GL_LIGHT0 || light >= GL_LIGHT0 + FF_MAX_LIGHTS) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "light %s", gl4a_enum_str(light));
        return -1;
    }
    return light - GL_LIGHT0;
}

static void light_fv(GLenum light, GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    int i = light_index(ctx, light);
    if (i < 0)
        return;
    struct ff_light *l = &cs->light[i];
    const float *mv = ff_top(&cs->mv);
    switch (pname) {
    case GL_AMBIENT: memcpy(l->ambient, p, 16); break;
    case GL_DIFFUSE: memcpy(l->diffuse, p, 16); break;
    case GL_SPECULAR: memcpy(l->specular, p, 16); break;
    case GL_POSITION:
        for (int r = 0; r < 4; r++)
            l->position[r] = mv[r] * p[0] + mv[4 + r] * p[1] + mv[8 + r] * p[2] + mv[12 + r] * p[3];
        break;
    case GL_SPOT_DIRECTION:
        for (int r = 0; r < 3; r++)
            l->spot_dir[r] = mv[r] * p[0] + mv[4 + r] * p[1] + mv[8 + r] * p[2];
        break;
    case GL_SPOT_EXPONENT:
        if (p[0] < 0 || p[0] > 128)
            goto bad_value;
        l->spot_exponent = p[0];
        break;
    case GL_SPOT_CUTOFF:
        if ((p[0] < 0 || p[0] > 90) && p[0] != 180)
            goto bad_value;
        l->spot_cutoff = p[0];
        break;
    case GL_CONSTANT_ATTENUATION: case GL_LINEAR_ATTENUATION: case GL_QUADRATIC_ATTENUATION:
        if (p[0] < 0)
            goto bad_value;
        l->attenuation[pname - GL_CONSTANT_ATTENUATION] = p[0];
        break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glLight(%s)", gl4a_enum_str(pname));
        return;
    }
    cs->state_gen++;
    return;
bad_value:
    gl4a_set_error(ctx, GL_INVALID_VALUE, "glLight(%s, %f)", gl4a_enum_str(pname), p[0]);
}

static bool color_pname(GLenum pname)
{
    switch (pname) {
    case GL_AMBIENT: case GL_DIFFUSE: case GL_SPECULAR: case GL_EMISSION:
    case GL_AMBIENT_AND_DIFFUSE: case GL_LIGHT_MODEL_AMBIENT: case GL_FOG_COLOR:
    case GL_TEXTURE_ENV_COLOR:
        return true;
    }
    return false;
}

/* integer vector parameters: colors map [-2^31, 2^31-1] to [-1, 1] */
static void ints_to_floats(GLenum pname, const GLint *in, GLfloat *out)
{
    unsigned n = gl4a_dl_pname_count(pname);
    for (unsigned i = 0; i < n; i++)
        out[i] = color_pname(pname) ? CV_I(in[i]) : (GLfloat)in[i];
}

void GL4A_APIENTRY glLightfv(GLenum light, GLenum pname, const GLfloat *p) { light_fv(light, pname, p); }
void GL4A_APIENTRY glLightf(GLenum light, GLenum pname, GLfloat p) { light_fv(light, pname, &p); }
void GL4A_APIENTRY glLighti(GLenum light, GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    light_fv(light, pname, &f);
}
void GL4A_APIENTRY glLightiv(GLenum light, GLenum pname, const GLint *p)
{
    GLfloat f[4];
    ints_to_floats(pname, p, f);
    light_fv(light, pname, f);
}

void GL4A_APIENTRY glGetLightfv(GLenum light, GLenum pname, GLfloat *p)
{
    COMPAT_CTX();
    int i = light_index(ctx, light);
    if (i < 0)
        return;
    struct ff_light *l = &cs->light[i];
    switch (pname) {
    case GL_AMBIENT: memcpy(p, l->ambient, 16); return;
    case GL_DIFFUSE: memcpy(p, l->diffuse, 16); return;
    case GL_SPECULAR: memcpy(p, l->specular, 16); return;
    case GL_POSITION: memcpy(p, l->position, 16); return;
    case GL_SPOT_DIRECTION: memcpy(p, l->spot_dir, 12); return;
    case GL_SPOT_EXPONENT: *p = l->spot_exponent; return;
    case GL_SPOT_CUTOFF: *p = l->spot_cutoff; return;
    case GL_CONSTANT_ATTENUATION: case GL_LINEAR_ATTENUATION: case GL_QUADRATIC_ATTENUATION:
        *p = l->attenuation[pname - GL_CONSTANT_ATTENUATION];
        return;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetLight(%s)", gl4a_enum_str(pname));
}

void GL4A_APIENTRY glGetLightiv(GLenum light, GLenum pname, GLint *p)
{
    GLfloat f[4] = { 0 };
    glGetLightfv(light, pname, f);
    unsigned n = gl4a_dl_pname_count(pname);
    for (unsigned i = 0; i < n; i++)
        p[i] = color_pname(pname) ? (GLint)(f[i] * 2147483647.0) : (GLint)lroundf(f[i]);
}

static void light_model_fv(GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    switch (pname) {
    case GL_LIGHT_MODEL_AMBIENT: memcpy(cs->lm_ambient, p, 16); break;
    case GL_LIGHT_MODEL_TWO_SIDE: cs->lm_two_side = p[0] != 0; break;
    case GL_LIGHT_MODEL_LOCAL_VIEWER: cs->lm_local_viewer = p[0] != 0; break;
    case GL_LIGHT_MODEL_COLOR_CONTROL:
        if (p[0] != GL_SINGLE_COLOR && p[0] != GL_SEPARATE_SPECULAR_COLOR) {
            gl4a_set_error(ctx, GL_INVALID_ENUM, "GL_LIGHT_MODEL_COLOR_CONTROL");
            return;
        }
        cs->lm_color_control = (GLenum)p[0];
        break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glLightModel(%s)", gl4a_enum_str(pname));
        return;
    }
    cs->state_gen++;
}

void GL4A_APIENTRY glLightModelfv(GLenum pname, const GLfloat *p) { light_model_fv(pname, p); }
void GL4A_APIENTRY glLightModelf(GLenum pname, GLfloat p) { light_model_fv(pname, &p); }
void GL4A_APIENTRY glLightModeli(GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    light_model_fv(pname, &f);
}
void GL4A_APIENTRY glLightModeliv(GLenum pname, const GLint *p)
{
    GLfloat f[4];
    ints_to_floats(pname, p, f);
    light_model_fv(pname, f);
}

static void material_fv(GLenum face, GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    if (face != GL_FRONT && face != GL_BACK && face != GL_FRONT_AND_BACK) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glMaterial face %s", gl4a_enum_str(face));
        return;
    }
    for (int f = 0; f < 2; f++) {
        if ((f == 0 && face == GL_BACK) || (f == 1 && face == GL_FRONT))
            continue;
        struct ff_material *m = &cs->mat[f];
        switch (pname) {
        case GL_AMBIENT: memcpy(m->ambient, p, 16); break;
        case GL_DIFFUSE: memcpy(m->diffuse, p, 16); break;
        case GL_SPECULAR: memcpy(m->specular, p, 16); break;
        case GL_EMISSION: memcpy(m->emission, p, 16); break;
        case GL_AMBIENT_AND_DIFFUSE:
            memcpy(m->ambient, p, 16);
            memcpy(m->diffuse, p, 16);
            break;
        case GL_SHININESS:
            if (p[0] < 0 || p[0] > 128) {
                gl4a_set_error(ctx, GL_INVALID_VALUE, "GL_SHININESS %f", p[0]);
                return;
            }
            m->shininess = p[0];
            break;
        case GL_COLOR_INDEXES:
            break;
        default:
            gl4a_set_error(ctx, GL_INVALID_ENUM, "glMaterial(%s)", gl4a_enum_str(pname));
            return;
        }
    }
    cs->state_gen++;
}

void GL4A_APIENTRY glMaterialfv(GLenum face, GLenum pname, const GLfloat *p) { material_fv(face, pname, p); }
void GL4A_APIENTRY glMaterialf(GLenum face, GLenum pname, GLfloat p) { material_fv(face, pname, &p); }
void GL4A_APIENTRY glMateriali(GLenum face, GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    material_fv(face, pname, &f);
}
void GL4A_APIENTRY glMaterialiv(GLenum face, GLenum pname, const GLint *p)
{
    GLfloat f[4];
    ints_to_floats(pname, p, f);
    material_fv(face, pname, f);
}

/* material with GL_COLOR_MATERIAL applied (queries) */
static void effective_material(struct gl4a_compat *cs, int f, struct ff_material *out)
{
    *out = cs->mat[f];
    if (!cs->color_material || (f == 0 && cs->cm_face == GL_BACK) ||
        (f == 1 && cs->cm_face == GL_FRONT))
        return;
    const float *c = cs->cur + IV_COLOR;
    switch (cs->cm_mode) {
    case GL_AMBIENT: memcpy(out->ambient, c, 16); break;
    case GL_DIFFUSE: memcpy(out->diffuse, c, 16); break;
    case GL_SPECULAR: memcpy(out->specular, c, 16); break;
    case GL_EMISSION: memcpy(out->emission, c, 16); break;
    case GL_AMBIENT_AND_DIFFUSE:
        memcpy(out->ambient, c, 16);
        memcpy(out->diffuse, c, 16);
        break;
    }
}

void GL4A_APIENTRY glGetMaterialfv(GLenum face, GLenum pname, GLfloat *p)
{
    COMPAT_CTX();
    struct ff_material m;
    effective_material(cs, face == GL_BACK, &m);
    switch (pname) {
    case GL_AMBIENT: memcpy(p, m.ambient, 16); return;
    case GL_DIFFUSE: memcpy(p, m.diffuse, 16); return;
    case GL_SPECULAR: memcpy(p, m.specular, 16); return;
    case GL_EMISSION: memcpy(p, m.emission, 16); return;
    case GL_SHININESS: *p = m.shininess; return;
    case GL_COLOR_INDEXES: p[0] = 0, p[1] = 1, p[2] = 1; return;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetMaterial(%s)", gl4a_enum_str(pname));
}

void GL4A_APIENTRY glGetMaterialiv(GLenum face, GLenum pname, GLint *p)
{
    GLfloat f[4] = { 0 };
    glGetMaterialfv(face, pname, f);
    unsigned n = gl4a_dl_pname_count(pname);
    for (unsigned i = 0; i < n; i++)
        p[i] = color_pname(pname) ? (GLint)(f[i] * 2147483647.0) : (GLint)lroundf(f[i]);
}

void GL4A_APIENTRY glColorMaterial(GLenum face, GLenum mode)
{
    COMPAT_CTX();
    cs->cm_face = face;
    cs->cm_mode = mode;
    cs->state_gen++;
}

void GL4A_APIENTRY glShadeModel(GLenum mode)
{
    COMPAT_CTX();
    if (mode != GL_FLAT && mode != GL_SMOOTH) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glShadeModel(%s)", gl4a_enum_str(mode));
        return;
    }
    cs->shade_model = mode;
    cs->state_gen++;
}

/* ------------------------------------------------------------ texture environment */

static void tex_env_fv(GLenum target, GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    struct ff_unit *t = &cs->unit[unit_index(ctx)];
    GLenum e = (GLenum)p[0];
    if (target == GL_TEXTURE_FILTER_CONTROL && pname == GL_TEXTURE_LOD_BIAS) {
        t->lod_bias = p[0];
    } else if (target == GL_POINT_SPRITE && pname == GL_COORD_REPLACE) {
        /* point sprite coordinates: gl_PointCoord replaces this unit's coordinates */
        t->enabled = p[0] != 0 ? t->enabled | 0x100 : t->enabled & ~0x100u;
    } else if (target != GL_TEXTURE_ENV) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glTexEnv target %s", gl4a_enum_str(target));
        return;
    } else {
        switch (pname) {
        case GL_TEXTURE_ENV_MODE: t->env_mode = e; break;
        case GL_TEXTURE_ENV_COLOR: memcpy(t->env_color, p, 16); break;
        case GL_COMBINE_RGB: t->combine_rgb = e; break;
        case GL_COMBINE_ALPHA: t->combine_alpha = e; break;
        case GL_SRC0_RGB: case GL_SRC1_RGB: case GL_SRC2_RGB:
            t->src_rgb[pname - GL_SRC0_RGB] = e;
            break;
        case GL_SRC0_ALPHA: case GL_SRC1_ALPHA: case GL_SRC2_ALPHA:
            t->src_alpha[pname - GL_SRC0_ALPHA] = e;
            break;
        case GL_OPERAND0_RGB: case GL_OPERAND1_RGB: case GL_OPERAND2_RGB:
            t->op_rgb[pname - GL_OPERAND0_RGB] = e;
            break;
        case GL_OPERAND0_ALPHA: case GL_OPERAND1_ALPHA: case GL_OPERAND2_ALPHA:
            t->op_alpha[pname - GL_OPERAND0_ALPHA] = e;
            break;
        case GL_RGB_SCALE: t->rgb_scale = p[0]; break;
        case GL_ALPHA_SCALE: t->alpha_scale = p[0]; break;
        default:
            gl4a_set_error(ctx, GL_INVALID_ENUM, "glTexEnv(%s)", gl4a_enum_str(pname));
            return;
        }
    }
    cs->state_gen++;
}

void GL4A_APIENTRY glTexEnvfv(GLenum target, GLenum pname, const GLfloat *p) { tex_env_fv(target, pname, p); }
void GL4A_APIENTRY glTexEnvf(GLenum target, GLenum pname, GLfloat p) { tex_env_fv(target, pname, &p); }
void GL4A_APIENTRY glTexEnvi(GLenum target, GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    tex_env_fv(target, pname, &f);
}
void GL4A_APIENTRY glTexEnviv(GLenum target, GLenum pname, const GLint *p)
{
    GLfloat f[4];
    ints_to_floats(pname, p, f);
    tex_env_fv(target, pname, f);
}

void GL4A_APIENTRY glGetTexEnvfv(GLenum target, GLenum pname, GLfloat *p)
{
    COMPAT_CTX();
    struct ff_unit *t = &cs->unit[unit_index(ctx)];
    if (target == GL_TEXTURE_FILTER_CONTROL) {
        *p = t->lod_bias;
        return;
    }
    if (target == GL_POINT_SPRITE) {
        *p = (t->enabled & 0x100) ? 1.0f : 0.0f;
        return;
    }
    switch (pname) {
    case GL_TEXTURE_ENV_MODE: *p = (GLfloat)t->env_mode; return;
    case GL_TEXTURE_ENV_COLOR: memcpy(p, t->env_color, 16); return;
    case GL_COMBINE_RGB: *p = (GLfloat)t->combine_rgb; return;
    case GL_COMBINE_ALPHA: *p = (GLfloat)t->combine_alpha; return;
    case GL_SRC0_RGB: case GL_SRC1_RGB: case GL_SRC2_RGB:
        *p = (GLfloat)t->src_rgb[pname - GL_SRC0_RGB];
        return;
    case GL_SRC0_ALPHA: case GL_SRC1_ALPHA: case GL_SRC2_ALPHA:
        *p = (GLfloat)t->src_alpha[pname - GL_SRC0_ALPHA];
        return;
    case GL_OPERAND0_RGB: case GL_OPERAND1_RGB: case GL_OPERAND2_RGB:
        *p = (GLfloat)t->op_rgb[pname - GL_OPERAND0_RGB];
        return;
    case GL_OPERAND0_ALPHA: case GL_OPERAND1_ALPHA: case GL_OPERAND2_ALPHA:
        *p = (GLfloat)t->op_alpha[pname - GL_OPERAND0_ALPHA];
        return;
    case GL_RGB_SCALE: *p = t->rgb_scale; return;
    case GL_ALPHA_SCALE: *p = t->alpha_scale; return;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetTexEnv(%s)", gl4a_enum_str(pname));
}

void GL4A_APIENTRY glGetTexEnviv(GLenum target, GLenum pname, GLint *p)
{
    GLfloat f[4] = { 0 };
    glGetTexEnvfv(target, pname, f);
    unsigned n = gl4a_dl_pname_count(pname);
    for (unsigned i = 0; i < n; i++)
        p[i] = color_pname(pname) ? (GLint)(f[i] * 2147483647.0) : (GLint)f[i];
}

/* ------------------------------------------------------------ texture coordinate generation */

static void tex_gen_fv(GLenum coord, GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    if (coord < GL_S || coord > GL_Q) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glTexGen coord %s", gl4a_enum_str(coord));
        return;
    }
    struct ff_texgen *g = &cs->unit[unit_index(ctx)].gen[coord - GL_S];
    switch (pname) {
    case GL_TEXTURE_GEN_MODE: {
        GLenum m = (GLenum)p[0];
        bool ok = m == GL_OBJECT_LINEAR || m == GL_EYE_LINEAR ||
                  (coord <= GL_T && m == GL_SPHERE_MAP) ||
                  (coord <= GL_R && (m == GL_REFLECTION_MAP || m == GL_NORMAL_MAP));
        if (!ok) {
            gl4a_set_error(ctx, GL_INVALID_ENUM, "GL_TEXTURE_GEN_MODE %s", gl4a_enum_str(m));
            return;
        }
        g->mode = m;
        break;
    }
    case GL_OBJECT_PLANE: memcpy(g->object_plane, p, 16); break;
    case GL_EYE_PLANE: {
        /* stored in eye coordinates: plane * inverse(modelview) */
        float inv[16];
        if (!ff_mat_invert(inv, ff_top(&cs->mv)))
            ff_mat_identity(inv);
        for (int c = 0; c < 4; c++)
            g->eye_plane[c] = p[0] * inv[c * 4] + p[1] * inv[c * 4 + 1] + p[2] * inv[c * 4 + 2] +
                              p[3] * inv[c * 4 + 3];
        break;
    }
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glTexGen(%s)", gl4a_enum_str(pname));
        return;
    }
    cs->state_gen++;
}

void GL4A_APIENTRY glTexGenfv(GLenum coord, GLenum pname, const GLfloat *p) { tex_gen_fv(coord, pname, p); }
void GL4A_APIENTRY glTexGenf(GLenum coord, GLenum pname, GLfloat p) { tex_gen_fv(coord, pname, &p); }
void GL4A_APIENTRY glTexGeni(GLenum coord, GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    tex_gen_fv(coord, pname, &f);
}
void GL4A_APIENTRY glTexGeniv(GLenum coord, GLenum pname, const GLint *p)
{
    GLfloat f[4];
    for (unsigned i = 0; i < gl4a_dl_pname_count(pname); i++)
        f[i] = (GLfloat)p[i];
    tex_gen_fv(coord, pname, f);
}
void GL4A_APIENTRY glTexGend(GLenum coord, GLenum pname, GLdouble p)
{
    GLfloat f = (GLfloat)p;
    tex_gen_fv(coord, pname, &f);
}
void GL4A_APIENTRY glTexGendv(GLenum coord, GLenum pname, const GLdouble *p)
{
    GLfloat f[4];
    for (unsigned i = 0; i < gl4a_dl_pname_count(pname); i++)
        f[i] = (GLfloat)p[i];
    tex_gen_fv(coord, pname, f);
}

void GL4A_APIENTRY glGetTexGenfv(GLenum coord, GLenum pname, GLfloat *p)
{
    COMPAT_CTX();
    if (coord < GL_S || coord > GL_Q)
        return;
    struct ff_texgen *g = &cs->unit[unit_index(ctx)].gen[coord - GL_S];
    switch (pname) {
    case GL_TEXTURE_GEN_MODE: *p = (GLfloat)g->mode; return;
    case GL_OBJECT_PLANE: memcpy(p, g->object_plane, 16); return;
    case GL_EYE_PLANE: memcpy(p, g->eye_plane, 16); return;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetTexGen(%s)", gl4a_enum_str(pname));
}

void GL4A_APIENTRY glGetTexGeniv(GLenum coord, GLenum pname, GLint *p)
{
    GLfloat f[4] = { 0 };
    glGetTexGenfv(coord, pname, f);
    for (unsigned i = 0; i < gl4a_dl_pname_count(pname); i++)
        p[i] = (GLint)f[i];
}

void GL4A_APIENTRY glGetTexGendv(GLenum coord, GLenum pname, GLdouble *p)
{
    GLfloat f[4] = { 0 };
    glGetTexGenfv(coord, pname, f);
    for (unsigned i = 0; i < gl4a_dl_pname_count(pname); i++)
        p[i] = f[i];
}

/* ------------------------------------------------------------ fog, alpha test, clip planes */

static void fog_fv(GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    switch (pname) {
    case GL_FOG_MODE: cs->fog_mode = (GLenum)p[0]; break;
    case GL_FOG_DENSITY:
        if (p[0] < 0) {
            gl4a_set_error(ctx, GL_INVALID_VALUE, "GL_FOG_DENSITY %f", p[0]);
            return;
        }
        cs->fog_density = p[0];
        break;
    case GL_FOG_START: cs->fog_start = p[0]; break;
    case GL_FOG_END: cs->fog_end = p[0]; break;
    case GL_FOG_COLOR: memcpy(cs->fog_color, p, 16); break;
    case GL_FOG_COORD_SRC: cs->fog_coord_src = (GLenum)p[0]; break;
    case GL_FOG_INDEX: break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glFog(%s)", gl4a_enum_str(pname));
        return;
    }
    cs->state_gen++;
}

void GL4A_APIENTRY glFogfv(GLenum pname, const GLfloat *p) { fog_fv(pname, p); }
void GL4A_APIENTRY glFogf(GLenum pname, GLfloat p) { fog_fv(pname, &p); }
void GL4A_APIENTRY glFogi(GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    fog_fv(pname, &f);
}
void GL4A_APIENTRY glFogiv(GLenum pname, const GLint *p)
{
    GLfloat f[4];
    ints_to_floats(pname, p, f);
    fog_fv(pname, f);
}

void GL4A_APIENTRY glAlphaFunc(GLenum func, GLfloat ref)
{
    COMPAT_CTX();
    if (func < GL_NEVER || func > GL_ALWAYS) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glAlphaFunc(%s)", gl4a_enum_str(func));
        return;
    }
    cs->alpha_func = func;
    cs->alpha_ref = ref < 0 ? 0 : ref > 1 ? 1 : ref;
    cs->state_gen++;
}

void GL4A_APIENTRY glClipPlane(GLenum plane, const GLdouble *eq)
{
    COMPAT_CTX();
    if (plane < GL_CLIP_PLANE0 || plane >= GL_CLIP_PLANE0 + FF_MAX_CLIP_PLANES) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glClipPlane(%s)", gl4a_enum_str(plane));
        return;
    }
    float inv[16];
    if (!ff_mat_invert(inv, ff_top(&cs->mv)))
        ff_mat_identity(inv);
    double *d = cs->clip_plane[plane - GL_CLIP_PLANE0];
    for (int c = 0; c < 4; c++)
        d[c] = eq[0] * inv[c * 4] + eq[1] * inv[c * 4 + 1] + eq[2] * inv[c * 4 + 2] +
               eq[3] * inv[c * 4 + 3];
    cs->state_gen++;
}

void GL4A_APIENTRY glGetClipPlane(GLenum plane, GLdouble *eq)
{
    COMPAT_CTX();
    if (plane < GL_CLIP_PLANE0 || plane >= GL_CLIP_PLANE0 + FF_MAX_CLIP_PLANES) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetClipPlane(%s)", gl4a_enum_str(plane));
        return;
    }
    memcpy(eq, cs->clip_plane[plane - GL_CLIP_PLANE0], 4 * sizeof(double));
}

static void point_param_fv(GLenum pname, const GLfloat *p)
{
    COMPAT_CTX();
    switch (pname) {
    case GL_POINT_SIZE_MIN: cs->point_size_min = p[0]; break;
    case GL_POINT_SIZE_MAX: cs->point_size_max = p[0]; break;
    case GL_POINT_FADE_THRESHOLD_SIZE: cs->point_fade = p[0]; break;
    case GL_POINT_DISTANCE_ATTENUATION: memcpy(cs->point_atten, p, 12); break;
    case GL_POINT_SPRITE_COORD_ORIGIN: break; /* GL_UPPER_LEFT only */
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glPointParameter(%s)", gl4a_enum_str(pname));
        return;
    }
    cs->state_gen++;
}

/* core in 1.4 but only meaningful with fixed function; core contexts accept them */
void GL4A_APIENTRY glPointParameterfv(GLenum pname, const GLfloat *p)
{
    if (gl4a_current && !gl4a_current->compat)
        return;
    point_param_fv(pname, p);
}
void GL4A_APIENTRY glPointParameterf(GLenum pname, GLfloat p) { glPointParameterfv(pname, &p); }
void GL4A_APIENTRY glPointParameteri(GLenum pname, GLint p)
{
    GLfloat f = (GLfloat)p;
    glPointParameterfv(pname, &f);
}
void GL4A_APIENTRY glPointParameteriv(GLenum pname, const GLint *p)
{
    GLfloat f[3] = { (GLfloat)p[0], 0, 0 };
    if (pname == GL_POINT_DISTANCE_ATTENUATION)
        f[1] = (GLfloat)p[1], f[2] = (GLfloat)p[2];
    glPointParameterfv(pname, f);
}

/* stipple and pixel zoom / transfer: accepted, not emulated */
void GL4A_APIENTRY glLineStipple(GLint factor, GLushort pattern)
{
    COMPAT_CTX();
    (void)factor, (void)pattern;
}

void GL4A_APIENTRY glPolygonStipple(const GLubyte *mask)
{
    COMPAT_CTX();
    (void)mask;
}

/* ------------------------------------------------------------ enables */

bool gl4a_compat_set_cap(struct gl4a_context *ctx, GLenum cap, bool on)
{
    struct gl4a_compat *cs = ctx->compat;
    struct ff_unit *u = &cs->unit[unit_index(ctx)];
    unsigned tbit = 0;
    switch (cap) {
    case GL_LIGHTING: cs->lighting = on; break;
    case GL_COLOR_MATERIAL: cs->color_material = on; break;
    case GL_NORMALIZE: cs->normalize = on; break;
    case GL_RESCALE_NORMAL: cs->rescale_normal = on; break;
    case GL_FOG: cs->fog = on; break;
    case GL_ALPHA_TEST: cs->alpha_test = on; break;
    case GL_COLOR_SUM: cs->color_sum = on; break;
    case GL_POINT_SMOOTH: cs->point_smooth = on; break;
    case GL_LINE_STIPPLE: cs->line_stipple = on; break;
    case GL_POLYGON_STIPPLE: cs->polygon_stipple = on; break;
    case GL_POINT_SPRITE: cs->point_sprite = on; break;
    case GL_VERTEX_PROGRAM_TWO_SIDE: cs->two_side_vp = on; break;
    case GL_TEXTURE_1D: tbit = 1; break;
    case GL_TEXTURE_2D: tbit = 2; break;
    case GL_TEXTURE_3D: tbit = 4; break;
    case GL_TEXTURE_CUBE_MAP: tbit = 8; break;
    case GL_TEXTURE_RECTANGLE: tbit = 16; break;
    case GL_TEXTURE_GEN_S: case GL_TEXTURE_GEN_T: case GL_TEXTURE_GEN_R: case GL_TEXTURE_GEN_Q: {
        unsigned b = 1u << (cap - GL_TEXTURE_GEN_S);
        u->texgen_on = on ? u->texgen_on | b : u->texgen_on & ~b;
        break;
    }
    case GL_AUTO_NORMAL: case GL_INDEX_LOGIC_OP:
    case GL_MAP1_COLOR_4: case GL_MAP1_INDEX: case GL_MAP1_NORMAL: case GL_MAP1_TEXTURE_COORD_1:
    case GL_MAP1_TEXTURE_COORD_2: case GL_MAP1_TEXTURE_COORD_3: case GL_MAP1_TEXTURE_COORD_4:
    case GL_MAP1_VERTEX_3: case GL_MAP1_VERTEX_4: case GL_MAP2_COLOR_4: case GL_MAP2_INDEX:
    case GL_MAP2_NORMAL: case GL_MAP2_TEXTURE_COORD_1: case GL_MAP2_TEXTURE_COORD_2:
    case GL_MAP2_TEXTURE_COORD_3: case GL_MAP2_TEXTURE_COORD_4: case GL_MAP2_VERTEX_3:
    case GL_MAP2_VERTEX_4:
        GL4A_WARN_ONCE("evaluators are not supported (%s ignored)", gl4a_enum_str(cap));
        return true;
    default:
        if (cap >= GL_LIGHT0 && cap < GL_LIGHT0 + FF_MAX_LIGHTS) {
            unsigned b = 1u << (cap - GL_LIGHT0);
            cs->light_on = on ? cs->light_on | b : cs->light_on & ~b;
            break;
        }
        if (cap >= GL_CLIP_PLANE0 && cap < GL_CLIP_PLANE0 + FF_MAX_CLIP_PLANES) {
            /* shared with GL_CLIP_DISTANCEi, which the core code also tracks */
            unsigned b = 1u << (cap - GL_CLIP_PLANE0);
            cs->clip_on = on ? cs->clip_on | b : cs->clip_on & ~b;
            cs->state_gen++;
            return false;
        }
        return false;
    }
    if (tbit)
        u->enabled = on ? u->enabled | tbit : u->enabled & ~tbit;
    cs->state_gen++;
    return true;
}

bool gl4a_compat_is_enabled(struct gl4a_context *ctx, GLenum cap, GLboolean *out)
{
    struct gl4a_compat *cs = ctx->compat;
    struct ff_unit *u = &cs->unit[unit_index(ctx)];
    bool v;
    switch (cap) {
    case GL_LIGHTING: v = cs->lighting; break;
    case GL_COLOR_MATERIAL: v = cs->color_material; break;
    case GL_NORMALIZE: v = cs->normalize; break;
    case GL_RESCALE_NORMAL: v = cs->rescale_normal; break;
    case GL_FOG: v = cs->fog; break;
    case GL_ALPHA_TEST: v = cs->alpha_test; break;
    case GL_COLOR_SUM: v = cs->color_sum; break;
    case GL_POINT_SMOOTH: v = cs->point_smooth; break;
    case GL_LINE_STIPPLE: v = cs->line_stipple; break;
    case GL_POLYGON_STIPPLE: v = cs->polygon_stipple; break;
    case GL_POINT_SPRITE: v = cs->point_sprite; break;
    case GL_VERTEX_PROGRAM_TWO_SIDE: v = cs->two_side_vp; break;
    case GL_TEXTURE_1D: v = u->enabled & 1; break;
    case GL_TEXTURE_2D: v = u->enabled & 2; break;
    case GL_TEXTURE_3D: v = u->enabled & 4; break;
    case GL_TEXTURE_CUBE_MAP: v = u->enabled & 8; break;
    case GL_TEXTURE_RECTANGLE: v = u->enabled & 16; break;
    case GL_TEXTURE_GEN_S: case GL_TEXTURE_GEN_T: case GL_TEXTURE_GEN_R: case GL_TEXTURE_GEN_Q:
        v = (u->texgen_on >> (cap - GL_TEXTURE_GEN_S)) & 1;
        break;
    case GL_VERTEX_ARRAY: v = cs->client_arrays & 1; break;
    case GL_NORMAL_ARRAY: v = cs->client_arrays & 2; break;
    case GL_COLOR_ARRAY: v = cs->client_arrays & 4; break;
    case GL_SECONDARY_COLOR_ARRAY: v = cs->client_arrays & 8; break;
    case GL_FOG_COORD_ARRAY: v = cs->client_arrays & 16; break;
    case GL_TEXTURE_COORD_ARRAY: v = (cs->client_arrays >> (5 + cs->client_unit)) & 1; break;
    case GL_INDEX_ARRAY: case GL_EDGE_FLAG_ARRAY: case GL_AUTO_NORMAL: case GL_INDEX_LOGIC_OP:
        v = false;
        break;
    default:
        if (cap >= GL_LIGHT0 && cap < GL_LIGHT0 + FF_MAX_LIGHTS) {
            v = (cs->light_on >> (cap - GL_LIGHT0)) & 1;
            break;
        }
        if (cap >= GL_MAP1_COLOR_4 && cap <= GL_MAP2_VERTEX_4) {
            v = false;
            break;
        }
        return false;
    }
    *out = v ? GL_TRUE : GL_FALSE;
    return true;
}

/* ------------------------------------------------------------ queries */

bool gl4a_compat_get(struct gl4a_context *ctx, GLenum pname, double *out, int *n, int *type)
{
    struct gl4a_compat *cs = ctx->compat;
    GLboolean b;
    if (gl4a_compat_is_enabled(ctx, pname, &b)) {
        out[0] = b;
        *n = 1;
        *type = 1;
        return true;
    }
    const float *src = NULL;
    int cnt = 0;
    *type = 2;
    struct ff_unit *u = &cs->unit[unit_index(ctx)];
    float tmp[16];
    switch (pname) {
    case GL_MATRIX_MODE: out[0] = cs->matrix_mode; *n = 1; *type = 0; return true;
    case GL_MODELVIEW_MATRIX: src = ff_top(&cs->mv), cnt = 16; break;
    case GL_PROJECTION_MATRIX: src = ff_top(&cs->proj), cnt = 16; break;
    case GL_TEXTURE_MATRIX: src = ff_top(&u->tm), cnt = 16; break;
    case GL_TRANSPOSE_MODELVIEW_MATRIX: transpose(tmp, ff_top(&cs->mv)), src = tmp, cnt = 16; break;
    case GL_TRANSPOSE_PROJECTION_MATRIX:
        transpose(tmp, ff_top(&cs->proj)), src = tmp, cnt = 16;
        break;
    case GL_TRANSPOSE_TEXTURE_MATRIX: transpose(tmp, ff_top(&u->tm)), src = tmp, cnt = 16; break;
    case GL_MODELVIEW_STACK_DEPTH: out[0] = cs->mv.depth; *n = 1; *type = 0; return true;
    case GL_PROJECTION_STACK_DEPTH: out[0] = cs->proj.depth; *n = 1; *type = 0; return true;
    case GL_TEXTURE_STACK_DEPTH: out[0] = u->tm.depth; *n = 1; *type = 0; return true;
    case GL_MAX_MODELVIEW_STACK_DEPTH: out[0] = FF_MV_DEPTH; *n = 1; *type = 0; return true;
    case GL_MAX_PROJECTION_STACK_DEPTH: out[0] = FF_PROJ_DEPTH; *n = 1; *type = 0; return true;
    case GL_MAX_TEXTURE_STACK_DEPTH: out[0] = FF_TEX_DEPTH; *n = 1; *type = 0; return true;
    case GL_CURRENT_COLOR: src = cs->cur + IV_COLOR, cnt = 4, *type = 3; break;
    case GL_CURRENT_SECONDARY_COLOR: src = cs->cur + IV_COLOR2, cnt = 4, *type = 3; break;
    case GL_CURRENT_NORMAL: src = cs->cur + IV_NORMAL, cnt = 3; break;
    case GL_CURRENT_TEXTURE_COORDS: src = cs->cur + IV_TEX + 4 * unit_index(ctx), cnt = 4; break;
    case GL_CURRENT_FOG_COORD: src = cs->cur + IV_FOG, cnt = 1; break;
    case GL_CURRENT_INDEX: src = &cs->cur_index, cnt = 1; break;
    case GL_EDGE_FLAG: out[0] = cs->cur_edge; *n = 1; *type = 1; return true;
    case GL_CURRENT_RASTER_POSITION: src = cs->raster_pos, cnt = 4; break;
    case GL_CURRENT_RASTER_COLOR: src = cs->raster_color, cnt = 4, *type = 3; break;
    case GL_CURRENT_RASTER_TEXTURE_COORDS: src = cs->raster_tex, cnt = 4; break;
    case GL_CURRENT_RASTER_POSITION_VALID: out[0] = cs->raster_valid; *n = 1; *type = 1; return true;
    case GL_CURRENT_RASTER_DISTANCE: out[0] = 0; *n = 1; return true;
    case GL_SHADE_MODEL: out[0] = cs->shade_model; *n = 1; *type = 0; return true;
    case GL_LIGHT_MODEL_AMBIENT: src = cs->lm_ambient, cnt = 4, *type = 3; break;
    case GL_LIGHT_MODEL_TWO_SIDE: out[0] = cs->lm_two_side; *n = 1; *type = 1; return true;
    case GL_LIGHT_MODEL_LOCAL_VIEWER: out[0] = cs->lm_local_viewer; *n = 1; *type = 1; return true;
    case GL_LIGHT_MODEL_COLOR_CONTROL: out[0] = cs->lm_color_control; *n = 1; *type = 0; return true;
    case GL_COLOR_MATERIAL_FACE: out[0] = cs->cm_face; *n = 1; *type = 0; return true;
    case GL_COLOR_MATERIAL_PARAMETER: out[0] = cs->cm_mode; *n = 1; *type = 0; return true;
    case GL_FOG_MODE: out[0] = cs->fog_mode; *n = 1; *type = 0; return true;
    case GL_FOG_DENSITY: src = &cs->fog_density, cnt = 1; break;
    case GL_FOG_START: src = &cs->fog_start, cnt = 1; break;
    case GL_FOG_END: src = &cs->fog_end, cnt = 1; break;
    case GL_FOG_COLOR: src = cs->fog_color, cnt = 4, *type = 3; break;
    case GL_FOG_COORD_SRC: out[0] = cs->fog_coord_src; *n = 1; *type = 0; return true;
    case GL_FOG_INDEX: out[0] = 0; *n = 1; return true;
    case GL_ALPHA_TEST_FUNC: out[0] = cs->alpha_func; *n = 1; *type = 0; return true;
    case GL_ALPHA_TEST_REF: src = &cs->alpha_ref, cnt = 1, *type = 3; break;
    case GL_MAX_LIGHTS: out[0] = FF_MAX_LIGHTS; *n = 1; *type = 0; return true;
    case GL_MAX_TEXTURE_UNITS: out[0] = FF_MAX_UNITS; *n = 1; *type = 0; return true;
    case GL_MAX_TEXTURE_COORDS: out[0] = FF_MAX_UNITS; *n = 1; *type = 0; return true;
    case GL_CLIENT_ACTIVE_TEXTURE: out[0] = GL_TEXTURE0 + cs->client_unit; *n = 1; *type = 0; return true;
    case GL_LIST_BASE: out[0] = cs->list_base; *n = 1; *type = 0; return true;
    case GL_LIST_INDEX: out[0] = ctx->list_mode ? cs->list_name : 0; *n = 1; *type = 0; return true;
    case GL_LIST_MODE: out[0] = ctx->list_mode; *n = 1; *type = 0; return true;
    case GL_MAX_LIST_NESTING: out[0] = 64; *n = 1; *type = 0; return true;
    case GL_ATTRIB_STACK_DEPTH: out[0] = cs->attrib_depth; *n = 1; *type = 0; return true;
    case GL_MAX_ATTRIB_STACK_DEPTH: out[0] = FF_ATTRIB_DEPTH; *n = 1; *type = 0; return true;
    case GL_CLIENT_ATTRIB_STACK_DEPTH: out[0] = cs->client_attrib_depth; *n = 1; *type = 0; return true;
    case GL_MAX_CLIENT_ATTRIB_STACK_DEPTH: out[0] = FF_ATTRIB_DEPTH; *n = 1; *type = 0; return true;
    case GL_RGBA_MODE: out[0] = 1; *n = 1; *type = 1; return true;
    case GL_INDEX_MODE: out[0] = 0; *n = 1; *type = 1; return true;
    case GL_AUX_BUFFERS: case GL_ACCUM_RED_BITS: case GL_ACCUM_GREEN_BITS:
    case GL_ACCUM_BLUE_BITS: case GL_ACCUM_ALPHA_BITS: case GL_INDEX_BITS:
    case GL_MAX_EVAL_ORDER: case GL_MAX_PIXEL_MAP_TABLE: case GL_MAX_NAME_STACK_DEPTH:
        out[0] = pname == GL_MAX_EVAL_ORDER ? 8 : pname == GL_MAX_PIXEL_MAP_TABLE ? 256
                 : pname == GL_MAX_NAME_STACK_DEPTH ? 64 : 0;
        *n = 1;
        *type = 0;
        return true;
    case GL_POINT_SIZE_MIN: src = &cs->point_size_min, cnt = 1; break;
    case GL_POINT_SIZE_MAX: src = &cs->point_size_max, cnt = 1; break;
    case GL_POINT_FADE_THRESHOLD_SIZE: src = &cs->point_fade, cnt = 1; break;
    case GL_POINT_DISTANCE_ATTENUATION: src = cs->point_atten, cnt = 3; break;
    case GL_ZOOM_X: case GL_ZOOM_Y: out[0] = 1; *n = 1; return true;
    default:
        return false;
    }
    for (int i = 0; i < cnt; i++)
        out[i] = src[i];
    *n = cnt;
    return true;
}
