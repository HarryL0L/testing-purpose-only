/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: programs generated from the fixed-function state
 * (transform, lighting, texture coordinate generation, texture environment and
 * combiners, color sum, fog, alpha test, user clip planes, points). */
#include "compat/compat.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct ff_key {
    uint8_t lighting, two_side, local_viewer, sep_spec, normalize, flat;
    uint8_t cm_mode, cm_face, light_mask, fog, fog_coord, alpha;
    uint8_t color_sum, points, clip_mask, sprite, smooth_points;
    uint8_t tex[FF_MAX_UNITS];    /* 0 none, 1 1D, 2 2D, 3 3D, 4 cube, 5 rect */
    uint8_t env[FF_MAX_UNITS];    /* 0 modulate, 1 replace, 2 decal, 3 blend, 4 add, 5 combine */
    uint8_t base[FF_MAX_UNITS];   /* bit 0 has color, bit 1 has alpha, bit 2 intensity */
    uint8_t replace[FF_MAX_UNITS]; /* point sprite coordinate replacement */
    uint16_t texgen[FF_MAX_UNITS]; /* 3 bits per coordinate: 0 off, mode 1..5 */
    uint8_t comb[FF_MAX_UNITS][16]; /* combine rgb, alpha, 3 x (src, op) rgb, 3 x (src, op) alpha, scales */
};

enum {
    U_MVP, U_MV, U_NM, U_PSIZE, U_PATTEN, U_LMAMB, U_MAT_A, U_MAT_D, U_MAT_S, U_MAT_E, U_MAT_SH,
    U_LA, U_LD, U_LS, U_LP, U_LSD, U_LAT, U_TM, U_TGO, U_TGE, U_ENVC, U_FOGC, U_FOGP, U_AREF,
    U_CLIP, U_COUNT
};
static const char *const uniform_names[U_COUNT] = {
    "u_mvp", "u_mv", "u_nm", "u_psize", "u_patten", "u_lmamb", "u_mat_a", "u_mat_d", "u_mat_s",
    "u_mat_e", "u_mat_sh", "u_la", "u_ld", "u_ls", "u_lp", "u_lsd", "u_lat", "u_tm", "u_tgo",
    "u_tge", "u_envc", "u_fogc", "u_fogp", "u_aref", "u_clip",
};

struct ff_prog {
    struct ff_key key;
    GLuint prog;
    GLint loc[U_COUNT];
    unsigned gen;
    struct ff_prog *next;
};

/* ------------------------------------------------------------ key */

static uint8_t env_code(GLenum m)
{
    switch (m) {
    case GL_REPLACE: return 1;
    case GL_DECAL: return 2;
    case GL_BLEND: return 3;
    case GL_ADD: return 4;
    case GL_COMBINE: return 5;
    }
    return 0;
}

static uint8_t base_class(GLenum f)
{
    switch (f) {
    case GL_ALPHA: case GL_ALPHA4: case GL_ALPHA8: case GL_ALPHA12: case GL_ALPHA16:
        return 2;
    case GL_LUMINANCE: case GL_LUMINANCE4: case GL_LUMINANCE8: case GL_LUMINANCE12:
    case GL_LUMINANCE16: case GL_SLUMINANCE: case GL_SLUMINANCE8:
    case GL_RGB: case GL_RGB8: case GL_R3_G3_B2: case GL_RGB4: case GL_RGB5: case GL_RGB10:
    case GL_RGB12: case GL_RGB16: case GL_SRGB: case GL_SRGB8: case GL_RGB565: case GL_RGB16F:
    case GL_RGB32F: case GL_R11F_G11F_B10F: case GL_RGB9_E5: case GL_COMPRESSED_RGB:
    case GL_R8: case GL_RG8: case GL_RED: case GL_RG: case GL_R16F: case GL_RG16F: case GL_R32F:
    case GL_RG32F: case GL_DEPTH_COMPONENT: case GL_DEPTH_COMPONENT16:
    case GL_DEPTH_COMPONENT24: case GL_DEPTH_COMPONENT32F:
        return 1;
    case GL_INTENSITY: case GL_INTENSITY4: case GL_INTENSITY8: case GL_INTENSITY12:
    case GL_INTENSITY16:
        return 7;
    }
    return 3;
}

static uint8_t src_code(GLenum s)
{
    switch (s) {
    case GL_TEXTURE: return 0;
    case GL_CONSTANT: return 1;
    case GL_PRIMARY_COLOR: return 2;
    case GL_PREVIOUS: return 3;
    }
    if (s >= GL_TEXTURE0 && s < GL_TEXTURE0 + FF_MAX_UNITS)
        return 4 + (s - GL_TEXTURE0);
    return 0;
}

static uint8_t op_code(GLenum o)
{
    switch (o) {
    case GL_ONE_MINUS_SRC_COLOR: return 1;
    case GL_SRC_ALPHA: return 2;
    case GL_ONE_MINUS_SRC_ALPHA: return 3;
    }
    return 0;
}

static uint8_t func_code(GLenum f)
{
    switch (f) {
    case GL_REPLACE: return 0;
    case GL_MODULATE: return 1;
    case GL_ADD: return 2;
    case GL_ADD_SIGNED: return 3;
    case GL_INTERPOLATE: return 4;
    case GL_SUBTRACT: return 5;
    case GL_DOT3_RGB: return 6;
    case GL_DOT3_RGBA: return 7;
    }
    return 1;
}

static uint8_t gen_code(GLenum m)
{
    switch (m) {
    case GL_OBJECT_LINEAR: return 1;
    case GL_EYE_LINEAR: return 2;
    case GL_SPHERE_MAP: return 3;
    case GL_REFLECTION_MAP: return 4;
    case GL_NORMAL_MAP: return 5;
    }
    return 2;
}

static void build_key(struct gl4a_context *ctx, GLenum mode, struct ff_key *k)
{
    struct gl4a_compat *cs = ctx->compat;
    memset(k, 0, sizeof(*k));
    k->lighting = cs->lighting;
    if (cs->lighting) {
        k->two_side = cs->lm_two_side;
        k->local_viewer = cs->lm_local_viewer;
        k->sep_spec = cs->lm_color_control == GL_SEPARATE_SPECULAR_COLOR;
        k->light_mask = cs->light_on;
        if (cs->color_material) {
            k->cm_mode = cs->cm_mode == GL_AMBIENT ? 1 : cs->cm_mode == GL_DIFFUSE ? 2
                         : cs->cm_mode == GL_SPECULAR ? 3 : cs->cm_mode == GL_EMISSION ? 4 : 5;
            k->cm_face = cs->cm_face == GL_FRONT ? 1 : cs->cm_face == GL_BACK ? 2 : 3;
        }
    }
    k->normalize = cs->normalize || cs->rescale_normal;
    k->flat = cs->shade_model == GL_FLAT;
    if (cs->fog) {
        k->fog = cs->fog_mode == GL_LINEAR ? 1 : cs->fog_mode == GL_EXP ? 2 : 3;
        k->fog_coord = cs->fog_coord_src == GL_FOG_COORD;
    }
    if (cs->alpha_test && cs->alpha_func != GL_ALWAYS)
        k->alpha = 1 + (cs->alpha_func - GL_NEVER);
    k->color_sum = !cs->lighting && cs->color_sum;
    k->points = mode == GL_POINTS;
    k->sprite = k->points && cs->point_sprite;
    k->smooth_points = k->points && cs->point_smooth && !k->sprite;
    k->clip_mask = cs->clip_on;
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        const struct ff_unit *t = &cs->unit[u];
        unsigned e = t->enabled & 0x1f;
        if (!e)
            continue;
        int slot;
        if (e & 8)
            k->tex[u] = 4, slot = GL4A_SLOT_CUBE;
        else if (e & 4)
            k->tex[u] = 3, slot = GL4A_SLOT_3D;
        else if (e & 16)
            k->tex[u] = 5, slot = GL4A_SLOT_RECT;
        else if (e & 2)
            k->tex[u] = 2, slot = GL4A_SLOT_2D;
        else
            k->tex[u] = 1, slot = GL4A_SLOT_1D;
        k->env[u] = env_code(t->env_mode);
        struct gl4a_texture *tex = gl4a_unit_texture(ctx, u, slot);
        k->base[u] = tex ? base_class(tex->internalformat) : 3;
        k->replace[u] = k->sprite && (t->enabled & 0x100);
        for (int c = 0; c < 4; c++)
            if (t->texgen_on & (1u << c))
                k->texgen[u] |= gen_code(t->gen[c].mode) << (3 * c);
        if (k->env[u] == 5) {
            uint8_t *b = k->comb[u];
            b[0] = func_code(t->combine_rgb);
            b[1] = func_code(t->combine_alpha);
            for (int i = 0; i < 3; i++) {
                b[2 + 2 * i] = src_code(t->src_rgb[i]);
                b[3 + 2 * i] = op_code(t->op_rgb[i]);
                b[8 + 2 * i] = src_code(t->src_alpha[i]);
                b[9 + 2 * i] = op_code(t->op_alpha[i]);
            }
        }
    }
}

/* ------------------------------------------------------------ source generation */

struct sbuf {
    char *s;
    size_t n, cap;
};

static void add(struct sbuf *b, const char *fmt, ...)
{
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int w = vsnprintf(b->s + b->n, b->cap - b->n, fmt, ap);
        va_end(ap);
        if (w >= 0 && b->n + w < b->cap) {
            b->n += w;
            return;
        }
        b->cap = b->cap ? b->cap * 2 + w : 4096;
        b->s = realloc(b->s, b->cap);
    }
}

static bool needs_normal(const struct ff_key *k)
{
    if (k->lighting)
        return true;
    for (int u = 0; u < FF_MAX_UNITS; u++)
        for (int c = 0; c < 4; c++) {
            int m = (k->texgen[u] >> (3 * c)) & 7;
            if (k->tex[u] && m >= 3)
                return true;
        }
    return false;
}

static bool needs_tc_attr(const struct ff_key *k, int u)
{
    if (!k->tex[u] || k->replace[u])
        return false;
    for (int c = 0; c < 4; c++)
        if (!((k->texgen[u] >> (3 * c)) & 7))
            return true;
    return false;
}

static void gen_lighting(struct sbuf *b, const struct ff_key *k)
{
    add(b, "vec4 ff_light(vec3 n, vec3 V, vec3 P, vec4 ma, vec4 md, vec4 ms, vec4 me, float sh,"
           " out vec3 spec) {\n"
           "  vec3 c = me.rgb + u_lmamb.rgb * ma.rgb;\n  spec = vec3(0.0);\n");
    for (int i = 0; i < FF_MAX_LIGHTS; i++) {
        if (!(k->light_mask & (1u << i)))
            continue;
        add(b, "  {\n    vec3 L; float att = 1.0;\n"
               "    if (u_lp[%d].w != 0.0) {\n"
               "      vec3 d = u_lp[%d].xyz - P; float dist = length(d); L = d / max(dist, 1e-20);\n"
               "      att = 1.0 / max(u_lat[%d].x + u_lat[%d].y * dist + u_lat[%d].z * dist * dist, 1e-20);\n"
               "      if (u_lsd[%d].w > -1.5) {\n"
               "        float sd = dot(-L, normalize(u_lsd[%d].xyz));\n"
               "        att *= sd >= u_lsd[%d].w ? pow(max(sd, 0.0), u_lat[%d].w) : 0.0;\n"
               "      }\n"
               "    } else L = normalize(u_lp[%d].xyz);\n"
               "    float nl = max(dot(n, L), 0.0);\n"
               "    c += att * (u_la[%d].rgb * ma.rgb + nl * u_ld[%d].rgb * md.rgb);\n"
               "    if (nl > 0.0) {\n"
               "      float nh = max(dot(n, normalize(L + V)), 0.0);\n"
               "      spec += att * (sh > 0.0 ? pow(nh, sh) : 1.0) * u_ls[%d].rgb * ms.rgb;\n"
               "    }\n  }\n",
            i, i, i, i, i, i, i, i, i, i, i, i, i);
    }
    add(b, "  return vec4(c, md.a);\n}\n");
}

static void gen_vertex(struct sbuf *b, const struct ff_key *k)
{
    const char *fl = k->flat ? "flat " : "";
    bool nrm = needs_normal(k);
    bool two = k->lighting && k->two_side;
    bool spec_var = (k->lighting && k->sep_spec) || k->color_sum;
    add(b, "#version %d es\nprecision highp float;\n", gl4a_caps.essl_version);
    add(b, "layout(location = 0) in vec4 a_pos;\n");
    if (nrm)
        add(b, "layout(location = %d) in vec3 a_nrm;\n", FF_ATTR_NORMAL);
    add(b, "layout(location = %d) in vec4 a_col;\n", FF_ATTR_COLOR);
    if (k->color_sum)
        add(b, "layout(location = %d) in vec4 a_col2;\n", FF_ATTR_COLOR2);
    if (k->fog_coord)
        add(b, "layout(location = %d) in float a_fog;\n", FF_ATTR_FOG);
    for (int u = 0; u < FF_MAX_UNITS; u++)
        if (needs_tc_attr(k, u))
            add(b, "layout(location = %d) in vec4 a_tc%d;\n", FF_ATTR_TEX0 + u, u);
    add(b, "uniform mat4 u_mvp, u_mv;\nuniform mat3 u_nm;\n");
    if (k->points)
        add(b, "uniform vec4 u_psize;\nuniform vec3 u_patten;\n");
    if (k->lighting)
        add(b, "uniform vec4 u_lmamb;\nuniform vec4 u_mat_a[2], u_mat_d[2], u_mat_s[2], u_mat_e[2];\n"
               "uniform vec2 u_mat_sh;\n"
               "uniform vec4 u_la[%d], u_ld[%d], u_ls[%d], u_lp[%d], u_lsd[%d], u_lat[%d];\n",
            FF_MAX_LIGHTS, FF_MAX_LIGHTS, FF_MAX_LIGHTS, FF_MAX_LIGHTS, FF_MAX_LIGHTS,
            FF_MAX_LIGHTS);
    bool any_tex = false, any_gen = false;
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        any_tex |= k->tex[u] && !k->replace[u];
        any_gen |= k->tex[u] && k->texgen[u];
    }
    if (any_tex)
        add(b, "uniform mat4 u_tm[%d];\n", FF_MAX_UNITS);
    if (any_gen)
        add(b, "uniform vec4 u_tgo[%d], u_tge[%d];\n", 4 * FF_MAX_UNITS, 4 * FF_MAX_UNITS);
    add(b, "%sout vec4 v_col;\n", fl);
    if (spec_var)
        add(b, "%sout vec4 v_col2;\n", fl);
    if (two) {
        add(b, "%sout vec4 v_bcol;\n", fl);
        if (spec_var)
            add(b, "%sout vec4 v_bcol2;\n", fl);
    }
    for (int u = 0; u < FF_MAX_UNITS; u++)
        if (k->tex[u] && !k->replace[u])
            add(b, "out vec4 v_tc%d;\n", u);
    if (k->fog)
        add(b, "out float v_fogz;\n");
    if (k->clip_mask)
        add(b, "out vec4 v_eye;\n");
    if (k->smooth_points)
        add(b, "out float v_psize;\n");
    if (k->lighting)
        gen_lighting(b, k);

    add(b, "void main() {\n  vec4 eye = u_mv * a_pos;\n  gl_Position = u_mvp * a_pos;\n");
    if (k->points)
        add(b, "  { float d = length(eye.xyz);\n"
               "    float s = u_psize.x * inversesqrt(max(u_patten.x + u_patten.y * d + u_patten.z * d * d, 1e-20));\n"
               "    gl_PointSize = clamp(s, u_psize.y, u_psize.z);\n%s  }\n",
            k->smooth_points ? "    v_psize = gl_PointSize;\n" : "");
    if (nrm)
        add(b, "  vec3 n = u_nm * a_nrm;\n%s", k->normalize ? "  n = normalize(n);\n" : "");
    if (k->lighting) {
        add(b, "  vec3 V = %s;\n  vec3 sp;\n", k->local_viewer ? "normalize(-eye.xyz)" : "vec3(0.0, 0.0, 1.0)");
        for (int f = 0; f < (two ? 2 : 1); f++) {
            add(b, "  vec4 ma%d = u_mat_a[%d], md%d = u_mat_d[%d], ms%d = u_mat_s[%d], me%d = u_mat_e[%d];\n",
                f, f, f, f, f, f, f, f);
            if (k->cm_mode && (k->cm_face & (1 << f))) {
                static const char *const which[] = { "", "ma", "md", "ms", "me", "ma" };
                add(b, "  %s%d = a_col;\n", which[k->cm_mode], f);
                if (k->cm_mode == 5)
                    add(b, "  md%d = a_col;\n", f);
            }
            const char *dst = f ? "v_bcol" : "v_col";
            add(b, "  {\n    vec4 c = ff_light(%sn, V, eye.xyz, ma%d, md%d, ms%d, me%d, u_mat_sh.%c, sp);\n",
                f ? "-" : "", f, f, f, f, f ? 'y' : 'x');
            if (k->sep_spec)
                add(b, "    %s = clamp(c, 0.0, 1.0);\n    %s2 = vec4(clamp(sp, 0.0, 1.0), 0.0);\n", dst, dst);
            else
                add(b, "    %s = clamp(vec4(c.rgb + sp, c.a), 0.0, 1.0);\n", dst);
            add(b, "  }\n");
        }
    } else {
        add(b, "  v_col = a_col;\n");
        if (k->color_sum)
            add(b, "  v_col2 = vec4(a_col2.rgb, 0.0);\n");
    }
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        if (!k->tex[u] || k->replace[u])
            continue;
        if (needs_tc_attr(k, u))
            add(b, "  {\n    vec4 tc = a_tc%d;\n", u);
        else
            add(b, "  {\n    vec4 tc = vec4(0.0, 0.0, 0.0, 1.0);\n");
        bool sphere = false, refl = false;
        for (int c = 0; c < 4; c++) {
            int m = (k->texgen[u] >> (3 * c)) & 7;
            sphere |= m == 3;
            refl |= m == 3 || m == 4;
        }
        if (refl)
            add(b, "    vec3 r = reflect(normalize(eye.xyz), n);\n");
        if (sphere)
            add(b, "    float sm = 2.0 * sqrt(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0));\n");
        static const char comp[] = "xyzw";
        for (int c = 0; c < 4; c++) {
            int m = (k->texgen[u] >> (3 * c)) & 7;
            int pi = 4 * u + c;
            switch (m) {
            case 1: add(b, "    tc.%c = dot(a_pos, u_tgo[%d]);\n", comp[c], pi); break;
            case 2: add(b, "    tc.%c = dot(eye, u_tge[%d]);\n", comp[c], pi); break;
            case 3: add(b, "    tc.%c = r.%c / sm + 0.5;\n", comp[c], comp[c]); break;
            case 4: add(b, "    tc.%c = r.%c;\n", comp[c], comp[c]); break;
            case 5: add(b, "    tc.%c = n.%c;\n", comp[c], comp[c]); break;
            }
        }
        add(b, "    v_tc%d = u_tm[%d] * tc;\n  }\n", u, u);
    }
    if (k->fog)
        add(b, "  v_fogz = %s;\n", k->fog_coord ? "abs(a_fog)" : "abs(eye.z)");
    if (k->clip_mask)
        add(b, "  v_eye = eye;\n");
    add(b, "}\n");
}

/* expression for argument i of a combiner (rgb or alpha) */
static void comb_arg(struct sbuf *b, int unit, int src, int op, bool alpha)
{
    char s[32];
    switch (src) {
    case 0: snprintf(s, sizeof(s), "t%d", unit); break;
    case 1: snprintf(s, sizeof(s), "u_envc[%d]", unit); break;
    case 2: snprintf(s, sizeof(s), "prim"); break;
    case 3: snprintf(s, sizeof(s), "c"); break;
    default: snprintf(s, sizeof(s), "t%d", src - 4); break;
    }
    if (alpha)
        add(b, op & 1 ? "(1.0 - %s.a)" : "%s.a", s);
    else if (op == 0)
        add(b, "%s.rgb", s);
    else if (op == 1)
        add(b, "(vec3(1.0) - %s.rgb)", s);
    else if (op == 2)
        add(b, "vec3(%s.a)", s);
    else
        add(b, "vec3(1.0 - %s.a)", s);
}

static void comb_func(struct sbuf *b, const uint8_t *cb, int unit, bool alpha)
{
    int f = cb[alpha ? 1 : 0];
    const uint8_t *a = cb + (alpha ? 8 : 2);
#define ARG(i) comb_arg(b, unit, a[2 * (i)], a[2 * (i) + 1], alpha)
    switch (f) {
    case 0: ARG(0); break;
    case 1: ARG(0), add(b, " * "), ARG(1); break;
    case 2: ARG(0), add(b, " + "), ARG(1); break;
    case 3: ARG(0), add(b, " + "), ARG(1), add(b, alpha ? " - 0.5" : " - vec3(0.5)"); break;
    case 4:
        add(b, "mix("), ARG(1), add(b, ", "), ARG(0), add(b, ", "), ARG(2), add(b, ")");
        break;
    case 5: ARG(0), add(b, " - "), ARG(1); break;
    default:
        add(b, alpha ? "" : "vec3(");
        add(b, "4.0 * dot("), ARG(0), add(b, alpha ? "" : " - vec3(0.5)");
        add(b, ", "), ARG(1), add(b, alpha ? ")" : " - vec3(0.5))");
        add(b, alpha ? "" : ")");
        break;
    }
#undef ARG
}

static void gen_fragment(struct sbuf *b, const struct ff_key *k)
{
    const char *fl = k->flat ? "flat " : "";
    bool two = k->lighting && k->two_side;
    bool spec_var = (k->lighting && k->sep_spec) || k->color_sum;
    add(b, "#version %d es\nprecision highp float;\nprecision highp sampler2D;\n"
           "precision highp sampler3D;\nprecision highp samplerCube;\n", gl4a_caps.essl_version);
    add(b, "%sin vec4 v_col;\n", fl);
    if (spec_var)
        add(b, "%sin vec4 v_col2;\n", fl);
    if (two) {
        add(b, "%sin vec4 v_bcol;\n", fl);
        if (spec_var)
            add(b, "%sin vec4 v_bcol2;\n", fl);
    }
    bool envc = false;
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        if (!k->tex[u])
            continue;
        static const char *const st[] = { "", "sampler2D", "sampler2D", "sampler3D",
                                          "samplerCube", "sampler2D" };
        add(b, "uniform %s u_s%d;\n", st[k->tex[u]], u);
        if (!k->replace[u])
            add(b, "in vec4 v_tc%d;\n", u);
        envc |= k->env[u] >= 3;
    }
    if (envc)
        add(b, "uniform vec4 u_envc[%d];\n", FF_MAX_UNITS);
    if (k->fog)
        add(b, "in float v_fogz;\nuniform vec4 u_fogc, u_fogp;\n");
    if (k->alpha)
        add(b, "uniform float u_aref;\n");
    if (k->smooth_points)
        add(b, "in float v_psize;\n");
    if (k->clip_mask)
        add(b, "in vec4 v_eye;\nuniform vec4 u_clip[%d];\n", FF_MAX_CLIP_PLANES);
    add(b, "layout(location = 0) out vec4 o_col;\nvoid main() {\n");
    for (int i = 0; i < FF_MAX_CLIP_PLANES; i++)
        if (k->clip_mask & (1u << i))
            add(b, "  if (dot(u_clip[%d], v_eye) < 0.0) discard;\n", i);
    add(b, "  vec4 prim = %s;\n", two ? "gl_FrontFacing ? v_col : v_bcol" : "v_col");
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        if (!k->tex[u])
            continue;
        if (k->replace[u])
            add(b, "  vec4 tc%d = vec4(gl_PointCoord, 0.0, 1.0);\n", u);
        else
            add(b, "  vec4 tc%d = v_tc%d;\n", u, u);
        switch (k->tex[u]) {
        case 1: add(b, "  vec4 t%d = texture(u_s%d, vec2(tc%d.x / tc%d.w, 0.5));\n", u, u, u, u); break;
        case 2: add(b, "  vec4 t%d = textureProj(u_s%d, tc%d.xyw);\n", u, u, u); break;
        case 3: add(b, "  vec4 t%d = textureProj(u_s%d, tc%d);\n", u, u, u); break;
        case 4: add(b, "  vec4 t%d = texture(u_s%d, tc%d.xyz);\n", u, u, u); break;
        case 5:
            add(b, "  vec4 t%d = texture(u_s%d, tc%d.xy / tc%d.w / vec2(textureSize(u_s%d, 0)));\n",
                u, u, u, u, u);
            break;
        }
    }
    add(b, "  vec4 c = prim;\n");
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        if (!k->tex[u])
            continue;
        bool rgb = k->base[u] & 1, al = k->base[u] & 2, in = k->base[u] & 4;
        switch (k->env[u]) {
        case 0: /* modulate */
            if (rgb)
                add(b, "  c.rgb *= t%d.rgb;\n", u);
            if (al)
                add(b, "  c.a *= t%d.a;\n", u);
            break;
        case 1: /* replace */
            if (rgb)
                add(b, "  c.rgb = t%d.rgb;\n", u);
            if (al)
                add(b, "  c.a = t%d.a;\n", u);
            break;
        case 2: /* decal */
            if (al)
                add(b, "  c.rgb = mix(c.rgb, t%d.rgb, t%d.a);\n", u, u);
            else
                add(b, "  c.rgb = t%d.rgb;\n", u);
            break;
        case 3: /* blend */
            if (rgb)
                add(b, "  c.rgb = mix(c.rgb, u_envc[%d].rgb, t%d.rgb);\n", u, u);
            if (in)
                add(b, "  c.a = mix(c.a, u_envc[%d].a, t%d.a);\n", u, u);
            else if (al)
                add(b, "  c.a *= t%d.a;\n", u);
            break;
        case 4: /* add */
            if (rgb)
                add(b, "  c.rgb += t%d.rgb;\n", u);
            if (in)
                add(b, "  c.a += t%d.a;\n", u);
            else if (al)
                add(b, "  c.a *= t%d.a;\n", u);
            break;
        case 5: { /* combine */
            const uint8_t *cb = k->comb[u];
            add(b, "  {\n    vec3 r = ");
            comb_func(b, cb, u, false);
            add(b, ";\n    float a = ");
            if (cb[0] == 7)
                add(b, "r.x");
            else
                comb_func(b, cb, u, true);
            add(b, ";\n    c = clamp(vec4(r, a), 0.0, 1.0);\n  }\n");
            break;
        }
        }
        add(b, "  c = clamp(c, 0.0, 1.0);\n");
    }
    if (spec_var)
        add(b, "  c.rgb = clamp(c.rgb + (%s).rgb, 0.0, 1.0);\n",
            two ? "gl_FrontFacing ? v_col2 : v_bcol2" : "v_col2");
    if (k->fog) {
        static const char *const fogf[] = { "", "(u_fogp.y - z) * u_fogp.w", "exp(-u_fogp.z * z)",
                                            "exp(-(u_fogp.z * z) * (u_fogp.z * z))" };
        add(b, "  { float z = v_fogz; float f = clamp(%s, 0.0, 1.0);\n"
               "    c.rgb = mix(u_fogc.rgb, c.rgb, f); }\n", fogf[k->fog]);
    }
    if (k->alpha) {
        static const char *const cmp[] = { "", "false", "c.a < u_aref", "c.a == u_aref",
                                           "c.a <= u_aref", "c.a > u_aref", "c.a != u_aref",
                                           "c.a >= u_aref", "true" };
        add(b, "  if (!(%s)) discard;\n", cmp[k->alpha]);
    }
    if (k->smooth_points) /* round point: coverage over the outer pixel */
        add(b, "  { float r = length(gl_PointCoord - 0.5) * v_psize;\n"
               "    c.a *= clamp(0.5 * v_psize - r + 0.5, 0.0, 1.0);\n"
               "    if (c.a <= 0.0) discard; }\n");
    add(b, "  o_col = c;\n}\n");
}

/* ------------------------------------------------------------ programs */

static GLuint compile(GLenum stage, const char *src)
{
    GLuint s = gl4a_es.glCreateShader(stage);
    gl4a_es.glShaderSource(s, 1, &src, NULL);
    gl4a_es.glCompileShader(s);
    GLint ok = 0;
    gl4a_es.glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = "";
        gl4a_es.glGetShaderInfoLog(s, sizeof(log), NULL, log);
        GL4A_ERROR("fixed-function %s shader: %s\n%s", stage == GL_VERTEX_SHADER ? "vertex"
                   : "fragment", log, src);
    }
    return s;
}

static struct ff_prog *create_program(struct gl4a_compat *cs, const struct ff_key *k)
{
    struct sbuf vs = { 0 }, fs = { 0 };
    gen_vertex(&vs, k);
    gen_fragment(&fs, k);
    GLuint v = compile(GL_VERTEX_SHADER, vs.s), f = compile(GL_FRAGMENT_SHADER, fs.s);
    GLuint p = gl4a_es.glCreateProgram();
    gl4a_es.glAttachShader(p, v);
    gl4a_es.glAttachShader(p, f);
    gl4a_es.glLinkProgram(p);
    gl4a_es.glDeleteShader(v);
    gl4a_es.glDeleteShader(f);
    GLint ok = 0;
    gl4a_es.glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = "";
        gl4a_es.glGetProgramInfoLog(p, sizeof(log), NULL, log);
        GL4A_ERROR("fixed-function program: %s", log);
    }
    if (gl4a_log_level >= GL4A_LOG_TRACE)
        GL4A_TRACE("fixed-function program %u:\n%s\n%s", p, vs.s, fs.s);
    free(vs.s);
    free(fs.s);
    struct ff_prog *fp = calloc(1, sizeof(*fp));
    fp->key = *k;
    fp->prog = p;
    for (int i = 0; i < U_COUNT; i++)
        fp->loc[i] = gl4a_es.glGetUniformLocation(p, uniform_names[i]);
    GLint prev = 0;
    gl4a_es.glGetIntegerv(GL_CURRENT_PROGRAM, &prev);
    gl4a_es.glUseProgram(p);
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        char name[16];
        snprintf(name, sizeof(name), "u_s%d", u);
        GLint loc = gl4a_es.glGetUniformLocation(p, name);
        if (loc >= 0)
            gl4a_es.glUniform1i(loc, u);
    }
    gl4a_es.glUseProgram(prev);
    fp->next = cs->progs;
    cs->progs = fp;
    return fp;
}

void ff_programs_free(struct gl4a_compat *cs)
{
    for (struct ff_prog *p = cs->progs, *n; p; p = n) {
        n = p->next;
        gl4a_es.glDeleteProgram(p->prog);
        free(p);
    }
    cs->progs = NULL;
}

static void upload(struct gl4a_context *ctx, struct ff_prog *fp)
{
    struct gl4a_compat *cs = ctx->compat;
    const GLint *L = fp->loc;
    const float *mv = ff_top(&cs->mv);
    float mvp[16];
    ff_mat_mul(mvp, ff_top(&cs->proj), mv);
    gl4a_es.glUniformMatrix4fv(L[U_MVP], 1, GL_FALSE, mvp);
    gl4a_es.glUniformMatrix4fv(L[U_MV], 1, GL_FALSE, mv);
    if (L[U_NM] >= 0) {
        float inv[16], nm[9];
        if (!ff_mat_invert(inv, mv))
            ff_mat_identity(inv);
        for (int c = 0; c < 3; c++)
            for (int r = 0; r < 3; r++)
                nm[c * 3 + r] = inv[r * 4 + c]; /* transpose of the inverse */
        if (cs->rescale_normal && !cs->normalize) {
            float s = sqrtf(nm[6] * nm[6] + nm[7] * nm[7] + nm[8] * nm[8]);
            if (s > 0)
                for (int i = 0; i < 9; i++)
                    nm[i] /= s;
        }
        gl4a_es.glUniformMatrix3fv(L[U_NM], 1, GL_FALSE, nm);
    }
    if (L[U_PSIZE] >= 0) {
        float ps[4] = { ctx->point_size, cs->point_size_min, cs->point_size_max, cs->point_fade };
        gl4a_es.glUniform4fv(L[U_PSIZE], 1, ps);
        gl4a_es.glUniform3fv(L[U_PATTEN], 1, cs->point_atten);
    }
    if (fp->key.lighting) {
        gl4a_es.glUniform4fv(L[U_LMAMB], 1, cs->lm_ambient);
        float a[8], d[8], s[8], e[8], sh[2];
        for (int f = 0; f < 2; f++) {
            memcpy(a + 4 * f, cs->mat[f].ambient, 16);
            memcpy(d + 4 * f, cs->mat[f].diffuse, 16);
            memcpy(s + 4 * f, cs->mat[f].specular, 16);
            memcpy(e + 4 * f, cs->mat[f].emission, 16);
            sh[f] = cs->mat[f].shininess;
        }
        gl4a_es.glUniform4fv(L[U_MAT_A], 2, a);
        gl4a_es.glUniform4fv(L[U_MAT_D], 2, d);
        gl4a_es.glUniform4fv(L[U_MAT_S], 2, s);
        gl4a_es.glUniform4fv(L[U_MAT_E], 2, e);
        gl4a_es.glUniform2fv(L[U_MAT_SH], 1, sh);
        float la[4 * FF_MAX_LIGHTS], ld[4 * FF_MAX_LIGHTS], ls[4 * FF_MAX_LIGHTS];
        float lp[4 * FF_MAX_LIGHTS], lsd[4 * FF_MAX_LIGHTS], lat[4 * FF_MAX_LIGHTS];
        for (int i = 0; i < FF_MAX_LIGHTS; i++) {
            const struct ff_light *l = &cs->light[i];
            memcpy(la + 4 * i, l->ambient, 16);
            memcpy(ld + 4 * i, l->diffuse, 16);
            memcpy(ls + 4 * i, l->specular, 16);
            memcpy(lp + 4 * i, l->position, 16);
            memcpy(lsd + 4 * i, l->spot_dir, 12);
            lsd[4 * i + 3] = l->spot_cutoff == 180 ? -2.0f
                                                   : cosf(l->spot_cutoff * (float)M_PI / 180.0f);
            memcpy(lat + 4 * i, l->attenuation, 12);
            lat[4 * i + 3] = l->spot_exponent;
        }
        gl4a_es.glUniform4fv(L[U_LA], FF_MAX_LIGHTS, la);
        gl4a_es.glUniform4fv(L[U_LD], FF_MAX_LIGHTS, ld);
        gl4a_es.glUniform4fv(L[U_LS], FF_MAX_LIGHTS, ls);
        gl4a_es.glUniform4fv(L[U_LP], FF_MAX_LIGHTS, lp);
        gl4a_es.glUniform4fv(L[U_LSD], FF_MAX_LIGHTS, lsd);
        gl4a_es.glUniform4fv(L[U_LAT], FF_MAX_LIGHTS, lat);
    }
    if (L[U_TM] >= 0) {
        float tm[16 * FF_MAX_UNITS];
        for (int u = 0; u < FF_MAX_UNITS; u++)
            memcpy(tm + 16 * u, ff_top(&cs->unit[u].tm), 64);
        gl4a_es.glUniformMatrix4fv(L[U_TM], FF_MAX_UNITS, GL_FALSE, tm);
    }
    if (L[U_TGO] >= 0 || L[U_TGE] >= 0) {
        float o[16 * FF_MAX_UNITS], e[16 * FF_MAX_UNITS];
        for (int u = 0; u < FF_MAX_UNITS; u++)
            for (int c = 0; c < 4; c++) {
                memcpy(o + 16 * u + 4 * c, cs->unit[u].gen[c].object_plane, 16);
                memcpy(e + 16 * u + 4 * c, cs->unit[u].gen[c].eye_plane, 16);
            }
        gl4a_es.glUniform4fv(L[U_TGO], 4 * FF_MAX_UNITS, o);
        gl4a_es.glUniform4fv(L[U_TGE], 4 * FF_MAX_UNITS, e);
    }
    if (L[U_ENVC] >= 0) {
        float c[4 * FF_MAX_UNITS];
        for (int u = 0; u < FF_MAX_UNITS; u++)
            memcpy(c + 4 * u, cs->unit[u].env_color, 16);
        gl4a_es.glUniform4fv(L[U_ENVC], FF_MAX_UNITS, c);
    }
    if (L[U_FOGC] >= 0) {
        float span = cs->fog_end - cs->fog_start;
        float p[4] = { cs->fog_start, cs->fog_end, cs->fog_density, span != 0 ? 1.0f / span : 0 };
        gl4a_es.glUniform4fv(L[U_FOGC], 1, cs->fog_color);
        gl4a_es.glUniform4fv(L[U_FOGP], 1, p);
    }
    if (L[U_AREF] >= 0)
        gl4a_es.glUniform1f(L[U_AREF], cs->alpha_ref);
    if (L[U_CLIP] >= 0) {
        float c[4 * FF_MAX_CLIP_PLANES];
        for (int i = 0; i < 4 * FF_MAX_CLIP_PLANES; i++)
            c[i] = (float)cs->clip_plane[i / 4][i % 4];
        gl4a_es.glUniform4fv(L[U_CLIP], FF_MAX_CLIP_PLANES, c);
    }
}

void ff_bind_program(struct gl4a_context *ctx, GLenum mode)
{
    struct gl4a_compat *cs = ctx->compat;
    struct ff_key k;
    build_key(ctx, mode, &k);
    struct ff_prog *fp = cs->progs, *prev = NULL;
    while (fp && memcmp(&fp->key, &k, sizeof(k)) != 0)
        prev = fp, fp = fp->next;
    if (!fp) {
        fp = create_program(cs, &k);
    } else if (prev) { /* most recently used first */
        prev->next = fp->next;
        fp->next = cs->progs;
        cs->progs = fp;
    }
    if (ctx->es_program != fp->prog) {
        gl4a_es.glUseProgram(fp->prog);
        ctx->es_program = fp->prog;
    }
    /* points use the current point size, which glPointSize changes without a state bump */
    if (fp->gen != cs->state_gen || k.points) {
        upload(ctx, fp);
        fp->gen = cs->state_gen;
    }
}
