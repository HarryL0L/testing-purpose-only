/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: fixed-function state, immediate mode and display lists
 * on top of the core implementation. Fixed-function drawing uses programs
 * generated from the current state (ffprog.c); legacy vertex arrays and current
 * values alias generic attributes (position 0, normal 2, color 3, secondary color
 * 4, fog coordinate 5, texture coordinates 8 + unit), as on other drivers. */
#pragma once
#include "gl4a_internal.h"
#include "gl4a_dlist.h"
#include "gl4a_compat_protos.h"

#define FF_MAX_LIGHTS 8
#define FF_MAX_UNITS 8
#define FF_MAX_CLIP_PLANES 6
#define FF_MV_DEPTH 32
#define FF_PROJ_DEPTH 32
#define FF_TEX_DEPTH 10
#define FF_ATTRIB_DEPTH 16

enum { FF_ATTR_POS = 0, FF_ATTR_NORMAL = 2, FF_ATTR_COLOR = 3, FF_ATTR_COLOR2 = 4,
       FF_ATTR_FOG = 5, FF_ATTR_TEX0 = 8 };

/* immediate-mode vertex: position, normal, color, secondary color, fog, texcoords */
enum { IV_POS = 0, IV_NORMAL = 4, IV_COLOR = 7, IV_COLOR2 = 11, IV_FOG = 15, IV_TEX = 16,
       IV_FLOATS = 16 + 4 * FF_MAX_UNITS };

struct ff_stack {
    float (*m)[16];
    int depth, max;
};

struct ff_light {
    float ambient[4], diffuse[4], specular[4];
    float position[4];  /* eye coordinates */
    float spot_dir[3];  /* eye coordinates */
    float spot_exponent, spot_cutoff;
    float attenuation[3];
};

struct ff_material {
    float ambient[4], diffuse[4], specular[4], emission[4];
    float shininess;
};

struct ff_texgen {
    GLenum mode;
    float object_plane[4], eye_plane[4];
};

struct ff_unit {
    unsigned enabled;   /* bit per target: 1 1D, 2 2D, 4 3D, 8 cube, 16 rect */
    GLenum env_mode;
    float env_color[4];
    float lod_bias;
    /* GL_COMBINE */
    GLenum combine_rgb, combine_alpha;
    GLenum src_rgb[3], src_alpha[3], op_rgb[3], op_alpha[3];
    float rgb_scale, alpha_scale;
    unsigned texgen_on; /* bit per coordinate S T R Q */
    struct ff_texgen gen[4];
    struct ff_stack tm;
};

/* state saved by glPushAttrib (everything the compatibility layer owns, plus a
 * few core states read back from the driver) */
struct ff_attrib_frame;

struct ff_prog;

struct gl4a_compat {
    GLenum matrix_mode;
    struct ff_stack mv, proj, color;
    float cur[IV_FLOATS]; /* current vertex attributes in IV_* layout */
    unsigned cur_dirty;   /* attributes to send to the driver as current values */
    GLboolean cur_edge;
    float cur_index;

    bool lighting, color_material, normalize, rescale_normal, fog, alpha_test, color_sum;
    bool point_smooth, line_stipple, polygon_stipple, point_sprite, two_side_vp;
    unsigned light_on;
    struct ff_light light[FF_MAX_LIGHTS];
    float lm_ambient[4];
    bool lm_two_side, lm_local_viewer;
    GLenum lm_color_control;
    struct ff_material mat[2]; /* front, back */
    GLenum cm_face, cm_mode;
    GLenum shade_model;
    GLenum fog_mode, fog_coord_src;
    float fog_density, fog_start, fog_end, fog_color[4];
    GLenum alpha_func;
    float alpha_ref;
    unsigned clip_on;
    double clip_plane[FF_MAX_CLIP_PLANES][4]; /* eye coordinates */
    float point_size_min, point_size_max, point_fade, point_atten[3];
    struct ff_unit unit[FF_MAX_UNITS];
    GLuint client_unit;

    /* legacy vertex arrays (enabled bits) */
    unsigned client_arrays;

    /* raster position */
    float raster_pos[4], raster_color[4], raster_tex[4];
    bool raster_valid;

    /* immediate mode */
    bool in_begin;
    GLenum begin_mode;
    float *verts;
    unsigned nverts, cap_verts;
    unsigned im_mask;     /* attributes given inside glBegin/glEnd */
    GLuint im_vao, im_vbo, quad_ebo;
    bool internal_draw;   /* drawing for immediate mode / quads: not a list command */
    float *expand;
    unsigned expand_cap;

    /* display lists */
    GLuint list_name, list_base;
    uint32_t *dl;
    unsigned dl_len, dl_cap;
    int call_depth;

    /* attribute stack */
    struct ff_attrib_frame *attrib_stack[FF_ATTRIB_DEPTH];
    int attrib_depth;
    unsigned client_attrib_stack[FF_ATTRIB_DEPTH][2];
    int client_attrib_depth;

    /* glBitmap / glDrawPixels */
    GLuint pix_prog, pix_vao, pix_vbo, pix_tex;
    GLint pix_loc_mode, pix_loc_color, pix_loc_z;
    float zoom[2];

    /* generated programs */
    struct ff_prog *progs;
    unsigned state_gen; /* bumped by any fixed-function state change */
    GLuint ff_program;  /* driver program bound for the last fixed-function draw */
};

/* lifetime (context.c) */
void gl4a_compat_init(struct gl4a_context *ctx);
void gl4a_compat_destroy(struct gl4a_context *ctx);

/* hooks into core code; each returns true when it handled the call */
bool gl4a_compat_set_cap(struct gl4a_context *ctx, GLenum cap, bool on);
bool gl4a_compat_is_enabled(struct gl4a_context *ctx, GLenum cap, GLboolean *out);
/* type: 0 int, 1 bool, 2 float, 3 normalized float (as in get.c) */
bool gl4a_compat_get(struct gl4a_context *ctx, GLenum pname, double *out, int *n, int *type);
/* before every draw or compute dispatch in a compatibility context */
void gl4a_compat_before_draw(struct gl4a_context *ctx, GLenum mode);
/* glDrawArrays/glDrawElements with GL_QUADS, GL_QUAD_STRIP, GL_POLYGON */
bool gl4a_compat_draw_arrays(struct gl4a_context *ctx, GLenum mode, GLint first, GLsizei count,
                             GLsizei instances);
bool gl4a_compat_draw_elements(struct gl4a_context *ctx, GLenum mode, GLsizei count, GLenum type,
                               const void *indices, GLsizei instances, GLint base_vertex);
/* glDrawArrays (type GL_NONE) / glDrawElements while a display list is compiled: records
 * the vertices from the enabled arrays; true if the draw must not run (GL_COMPILE) */
bool gl4a_compat_list_draw(struct gl4a_context *ctx, GLenum mode, GLint first, GLsizei count,
                           GLenum type, const void *indices, GLint base_vertex);

/* GLSL compatibility built-ins of the driver program about to draw (compat_glsl.c) */
void gl4a_compat_program_uniforms(struct gl4a_context *ctx, GLuint es_program);
void gl4a_compat_program_deleted(GLuint es_program);

/* internal */
#define COMPAT_CTX(ret)                                                                     \
    struct gl4a_context *ctx = gl4a_current;                                                \
    if (GL4A_UNLIKELY(!ctx))                                                                \
        return ret;                                                                         \
    struct gl4a_compat *cs = ctx->compat;                                                   \
    if (GL4A_UNLIKELY(!cs)) {                                                               \
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s needs a compatibility context",       \
                       __func__);                                                           \
        return ret;                                                                         \
    }

float *ff_top(struct ff_stack *s);
struct ff_stack *ff_current_stack(struct gl4a_compat *cs);
void ff_mat_mul(float *out, const float *a, const float *b);
void ff_mat_identity(float *m);
bool ff_mat_invert(float *out, const float *m);
void ff_sync_current(struct gl4a_compat *cs);
void ff_set_attr(struct gl4a_compat *cs, int slot, float x, float y, float z, float w, int n);
void ff_emit_vertex(struct gl4a_compat *cs, float x, float y, float z, float w);
void ff_bind_program(struct gl4a_context *ctx, GLenum mode);
void ff_programs_free(struct gl4a_compat *cs);
void ff_attrib_free(struct gl4a_compat *cs);
unsigned ff_attr_bit(int slot);
