/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: values of the GLSL compatibility built-ins (gl_ModelViewMatrix,
 * gl_LightSource[], gl_FrontMaterial, gl_Fog, ...). The translator turns them into
 * gl4a_ uniforms (translate.cpp, compat_builtins); before a draw with a program that
 * has any, they are filled from the fixed-function state. */
#include "compat/compat.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum kind {
    K_MAT,          /* a: 0 modelview, 1 projection, 2 mvp, 3 texture; b: variant */
    K_NORMAL_MATRIX, K_NORMAL_SCALE, K_CLIP, K_ENVCOLOR,
    K_PLANE,        /* a: 0 eye, 1 object; b: coordinate */
    K_MATERIAL,     /* a: face; c: member */
    K_LIGHT,        /* idx: light; c: member */
    K_LIGHTMODEL, K_LMPRODUCT, /* a: face */
    K_LPRODUCT,     /* a: face; idx: light; c: member */
    K_FOG, K_POINT, /* c: member */
    K_TWOSIDE, K_COORDREPLACE,
};

struct sh_uni {
    GLint loc;
    GLenum type;
    int count; /* array elements from idx on */
    uint8_t kind, a, b, c, idx;
};

struct sh_prog {
    GLuint prog;
    unsigned gen;
    int n;
    struct sh_uni *u;
    struct sh_prog *next;
};

static struct sh_prog *progs; /* driver programs are shared by every context */
static pthread_mutex_t progs_lock = PTHREAD_MUTEX_INITIALIZER;

static int member_index(const char *m, const char *const *names, int n)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(m, names[i]))
            return i;
    return -1;
}

static const char *const material_members[] = { "emission", "ambient", "diffuse", "specular",
                                                 "shininess" };
static const char *const light_members[] = {
    "ambient", "diffuse", "specular", "position", "halfVector", "spotDirection", "spotExponent",
    "spotCutoff", "spotCosCutoff", "constantAttenuation", "linearAttenuation",
    "quadraticAttenuation",
};
static const char *const product_members[] = { "ambient", "diffuse", "specular" };
static const char *const fog_members[] = { "color", "density", "start", "end", "scale" };
static const char *const point_members[] = {
    "size", "sizeMin", "sizeMax", "fadeThresholdSize", "distanceConstantAttenuation",
    "distanceLinearAttenuation", "distanceQuadraticAttenuation",
};

/* name without "gl4a_": fills u, false if not a compatibility built-in */
static bool classify(const char *name, struct sh_uni *u)
{
    char base[64];
    int idx = 0;
    const char *member = NULL;
    size_t bl = strcspn(name, "[.");
    if (bl >= sizeof(base))
        return false;
    memcpy(base, name, bl);
    base[bl] = 0;
    const char *p = name + bl;
    if (*p == '[') {
        idx = atoi(p + 1);
        p = strchr(p, ']');
        if (!p)
            return false;
        p++;
    }
    if (*p == '.')
        member = p + 1;
    u->idx = (uint8_t)idx;
    static const char *const mats[] = { "ModelViewMatrix", "ProjectionMatrix",
                                        "ModelViewProjectionMatrix", "TextureMatrix" };
    static const char *const variants[] = { "", "Inverse", "Transpose", "InverseTranspose" };
    for (int a = 0; a < 4; a++)
        for (int b = 0; b < 4; b++) {
            char n[64];
            snprintf(n, sizeof(n), "%s%s", mats[a], variants[b]);
            if (!strcmp(base, n)) {
                u->kind = K_MAT, u->a = a, u->b = b;
                return true;
            }
        }
    if (!strcmp(base, "NormalMatrix")) return u->kind = K_NORMAL_MATRIX, true;
    if (!strcmp(base, "NormalScale")) return u->kind = K_NORMAL_SCALE, true;
    if (!strcmp(base, "ClipPlane")) return u->kind = K_CLIP, true;
    if (!strcmp(base, "TextureEnvColor")) return u->kind = K_ENVCOLOR, true;
    if (!strcmp(base, "TwoSide")) return u->kind = K_TWOSIDE, true;
    if (!strcmp(base, "CoordReplace")) return u->kind = K_COORDREPLACE, true;
    if ((!strncmp(base, "EyePlane", 8) || !strncmp(base, "ObjectPlane", 11)) && strlen(base) <= 12) {
        char c = base[strlen(base) - 1];
        const char *cs = strchr("STRQ", c);
        if (!cs || !c)
            return false;
        u->kind = K_PLANE, u->a = base[0] == 'O', u->b = (uint8_t)(cs - "STRQ");
        return true;
    }
    int m;
    if (!member)
        return false;
    if (!strcmp(base, "FrontMaterial") || !strcmp(base, "BackMaterial")) {
        if ((m = member_index(member, material_members, 5)) < 0) return false;
        u->kind = K_MATERIAL, u->a = base[0] == 'B', u->c = m;
        return true;
    }
    if (!strcmp(base, "LightSource")) {
        if ((m = member_index(member, light_members, 12)) < 0) return false;
        u->kind = K_LIGHT, u->c = m;
        return true;
    }
    if (!strcmp(base, "LightModel")) return u->kind = K_LIGHTMODEL, true;
    if (!strcmp(base, "FrontLightModelProduct") || !strcmp(base, "BackLightModelProduct")) {
        u->kind = K_LMPRODUCT, u->a = base[0] == 'B';
        return true;
    }
    if (!strcmp(base, "FrontLightProduct") || !strcmp(base, "BackLightProduct")) {
        if ((m = member_index(member, product_members, 3)) < 0) return false;
        u->kind = K_LPRODUCT, u->a = base[0] == 'B', u->c = m;
        return true;
    }
    if (!strcmp(base, "Fog")) {
        if ((m = member_index(member, fog_members, 5)) < 0) return false;
        u->kind = K_FOG, u->c = m;
        return true;
    }
    if (!strcmp(base, "Point")) {
        if ((m = member_index(member, point_members, 7)) < 0) return false;
        u->kind = K_POINT, u->c = m;
        return true;
    }
    return false;
}

static struct sh_prog *lookup(GLuint prog)
{
    pthread_mutex_lock(&progs_lock);
    struct sh_prog *s = progs;
    while (s && s->prog != prog)
        s = s->next;
    pthread_mutex_unlock(&progs_lock);
    if (s)
        return s;
    s = calloc(1, sizeof(*s));
    s->prog = prog;
    GLint n = 0;
    gl4a_es.glGetProgramiv(prog, GL_ACTIVE_UNIFORMS, &n);
    for (GLint i = 0; i < n; i++) {
        char name[128];
        GLint size = 0;
        GLenum type = 0;
        gl4a_es.glGetActiveUniform(prog, i, sizeof(name), NULL, &size, &type, name);
        struct sh_uni u = { 0 };
        if (strncmp(name, "gl4a_", 5) || !classify(name + 5, &u))
            continue;
        u.loc = gl4a_es.glGetUniformLocation(prog, name);
        if (u.loc < 0)
            continue;
        u.type = type;
        u.count = size;
        s->u = realloc(s->u, (s->n + 1) * sizeof(*s->u));
        s->u[s->n++] = u;
    }
    pthread_mutex_lock(&progs_lock);
    s->next = progs;
    progs = s;
    pthread_mutex_unlock(&progs_lock);
    return s;
}

static void transpose(float *o, const float *m)
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            o[c * 4 + r] = m[r * 4 + c];
}

static void matrix(struct gl4a_compat *cs, int which, int variant, int unit, float *out)
{
    float m[16];
    switch (which) {
    case 0: memcpy(m, ff_top(&cs->mv), 64); break;
    case 1: memcpy(m, ff_top(&cs->proj), 64); break;
    case 2: ff_mat_mul(m, ff_top(&cs->proj), ff_top(&cs->mv)); break;
    default: memcpy(m, ff_top(&cs->unit[unit < FF_MAX_UNITS ? unit : 0].tm), 64); break;
    }
    if (variant & 1) {
        float inv[16];
        if (ff_mat_invert(inv, m))
            memcpy(m, inv, 64);
    }
    if (variant & 2)
        transpose(out, m);
    else
        memcpy(out, m, 64);
}

static void normal_matrix(struct gl4a_compat *cs, float *nm, float *scale)
{
    float inv[16];
    if (!ff_mat_invert(inv, ff_top(&cs->mv)))
        ff_mat_identity(inv);
    for (int c = 0; c < 3; c++)
        for (int r = 0; r < 3; r++)
            nm[c * 3 + r] = inv[r * 4 + c];
    float s = sqrtf(nm[6] * nm[6] + nm[7] * nm[7] + nm[8] * nm[8]);
    *scale = s > 0 ? 1.0f / s : 1.0f;
}

/* value of element i of u: up to 16 floats */
static void value(struct gl4a_context *ctx, const struct sh_uni *u, int i, float *v)
{
    struct gl4a_compat *cs = ctx->compat;
    int idx = u->idx + i;
    memset(v, 0, 16 * sizeof(float));
    switch (u->kind) {
    case K_MAT: matrix(cs, u->a, u->b, idx, v); break;
    case K_NORMAL_MATRIX: { float s; normal_matrix(cs, v, &s); break; }
    case K_NORMAL_SCALE: { float nm[9]; normal_matrix(cs, nm, v); break; }
    case K_CLIP:
        for (int c = 0; c < 4; c++)
            v[c] = idx < FF_MAX_CLIP_PLANES ? (float)cs->clip_plane[idx][c] : 0;
        break;
    case K_ENVCOLOR:
        if (idx < FF_MAX_UNITS)
            memcpy(v, cs->unit[idx].env_color, 16);
        break;
    case K_PLANE:
        if (idx < FF_MAX_UNITS)
            memcpy(v, u->a ? cs->unit[idx].gen[u->b].object_plane
                           : cs->unit[idx].gen[u->b].eye_plane, 16);
        break;
    case K_MATERIAL: {
        const struct ff_material *m = &cs->mat[u->a];
        const float *src[] = { m->emission, m->ambient, m->diffuse, m->specular };
        if (u->c < 4)
            memcpy(v, src[u->c], 16);
        else
            v[0] = m->shininess;
        break;
    }
    case K_LIGHT: {
        if (idx >= FF_MAX_LIGHTS)
            break;
        const struct ff_light *l = &cs->light[idx];
        switch (u->c) {
        case 0: memcpy(v, l->ambient, 16); break;
        case 1: memcpy(v, l->diffuse, 16); break;
        case 2: memcpy(v, l->specular, 16); break;
        case 3: memcpy(v, l->position, 16); break;
        case 4: { /* half vector for an infinite viewer */
            float d[3] = { l->position[0], l->position[1], l->position[2] };
            float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (len > 0)
                d[0] /= len, d[1] /= len, d[2] /= len;
            d[2] += 1;
            len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (int c = 0; c < 3; c++)
                v[c] = len > 0 ? d[c] / len : 0;
            v[3] = 1;
            break;
        }
        case 5: memcpy(v, l->spot_dir, 12); break;
        case 6: v[0] = l->spot_exponent; break;
        case 7: v[0] = l->spot_cutoff; break;
        case 8: v[0] = l->spot_cutoff == 180 ? -1.0f : cosf(l->spot_cutoff * (float)M_PI / 180); break;
        default: v[0] = l->attenuation[u->c - 9]; break;
        }
        break;
    }
    case K_LIGHTMODEL: memcpy(v, cs->lm_ambient, 16); break;
    case K_LMPRODUCT: {
        const struct ff_material *m = &cs->mat[u->a];
        for (int c = 0; c < 3; c++)
            v[c] = m->emission[c] + cs->lm_ambient[c] * m->ambient[c];
        v[3] = m->diffuse[3];
        break;
    }
    case K_LPRODUCT: {
        if (idx >= FF_MAX_LIGHTS)
            break;
        const struct ff_material *m = &cs->mat[u->a];
        const struct ff_light *l = &cs->light[idx];
        const float *a = u->c == 0 ? m->ambient : u->c == 1 ? m->diffuse : m->specular;
        const float *b = u->c == 0 ? l->ambient : u->c == 1 ? l->diffuse : l->specular;
        for (int c = 0; c < 4; c++)
            v[c] = a[c] * b[c];
        break;
    }
    case K_FOG: {
        float span = cs->fog_end - cs->fog_start;
        switch (u->c) {
        case 0: memcpy(v, cs->fog_color, 16); break;
        case 1: v[0] = cs->fog_density; break;
        case 2: v[0] = cs->fog_start; break;
        case 3: v[0] = cs->fog_end; break;
        default: v[0] = span != 0 ? 1.0f / span : 0; break;
        }
        break;
    }
    case K_POINT: {
        const float p[] = { ctx->point_size, cs->point_size_min, cs->point_size_max,
                            cs->point_fade, cs->point_atten[0], cs->point_atten[1],
                            cs->point_atten[2] };
        v[0] = p[u->c];
        break;
    }
    case K_TWOSIDE: v[0] = cs->two_side_vp; break;
    case K_COORDREPLACE: {
        unsigned m = 0;
        for (int u2 = 0; u2 < FF_MAX_UNITS; u2++)
            if (cs->point_sprite && (cs->unit[u2].enabled & 0x100))
                m |= 1u << u2;
        v[0] = (float)m;
        break;
    }
    }
}

void gl4a_compat_program_uniforms(struct gl4a_context *ctx, GLuint prog)
{
    struct gl4a_compat *cs = ctx->compat;
    struct sh_prog *s = lookup(prog);
    if (!s->n || s->gen == cs->state_gen)
        return;
    s->gen = cs->state_gen;
    for (int k = 0; k < s->n; k++) {
        const struct sh_uni *u = &s->u[k];
        int n = u->count > 0 ? u->count : 1;
        float buf[16 * 8];
        if (n > 8)
            n = 8;
        for (int i = 0; i < n; i++)
            value(ctx, u, i, buf + 16 * i);
        switch (u->type) {
        case GL_FLOAT_MAT4: gl4a_es.glUniformMatrix4fv(u->loc, n, GL_FALSE, buf); break;
        case GL_FLOAT_MAT3:
            for (int i = 0; i < n; i++)
                gl4a_es.glUniformMatrix3fv(u->loc + i, 1, GL_FALSE, buf + 16 * i);
            break;
        case GL_INT: gl4a_es.glUniform1i(u->loc, (GLint)buf[0]); break;
        default: {
            int comps = u->type == GL_FLOAT_VEC4 ? 4 : u->type == GL_FLOAT_VEC3 ? 3
                        : u->type == GL_FLOAT_VEC2 ? 2 : 1;
            float packed[4 * 8];
            for (int i = 0; i < n; i++)
                memcpy(packed + comps * i, buf + 16 * i, comps * sizeof(float));
            if (comps == 4) gl4a_es.glUniform4fv(u->loc, n, packed);
            else if (comps == 3) gl4a_es.glUniform3fv(u->loc, n, packed);
            else if (comps == 2) gl4a_es.glUniform2fv(u->loc, n, packed);
            else gl4a_es.glUniform1fv(u->loc, n, packed);
            break;
        }
        }
    }
}

/* a deleted driver program's name may be reused */
void gl4a_compat_program_deleted(GLuint prog)
{
    pthread_mutex_lock(&progs_lock);
    for (struct sh_prog **pp = &progs; *pp; pp = &(*pp)->next)
        if ((*pp)->prog == prog) {
            struct sh_prog *s = *pp;
            *pp = s->next;
            free(s->u);
            free(s);
            break;
        }
    pthread_mutex_unlock(&progs_lock);
}
