/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: glPushAttrib/glPopAttrib and the client attribute stack.
 * State the compatibility layer owns is copied; core state is read back through
 * the core queries and restored with the core entry points. */
#include "compat/compat.h"

#include <stdlib.h>
#include <string.h>

static const GLenum enable_caps[] = {
    GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_DITHER, GL_POLYGON_OFFSET_FILL,
    GL_POLYGON_OFFSET_LINE, GL_POLYGON_OFFSET_POINT, GL_SCISSOR_TEST, GL_STENCIL_TEST,
    GL_LINE_SMOOTH, GL_POLYGON_SMOOTH, GL_MULTISAMPLE, GL_SAMPLE_ALPHA_TO_COVERAGE,
    GL_SAMPLE_COVERAGE, GL_COLOR_LOGIC_OP, GL_PROGRAM_POINT_SIZE, GL_CLIP_DISTANCE0,
    GL_CLIP_DISTANCE1, GL_CLIP_DISTANCE2, GL_CLIP_DISTANCE3, GL_CLIP_DISTANCE4, GL_CLIP_DISTANCE5,
};

/* core values saved per group */
struct core_state {
    GLboolean enabled[GL4A_ARRAY_SIZE(enable_caps)];
    GLint blend[4], blend_eq[2], depth_func, cull_mode, front_face, polygon_mode[2];
    GLint stencil[6], stencil_mask, clear_stencil, logic_op, active_texture, viewport[4];
    GLint scissor[4];
    GLint tex_binding[FF_MAX_UNITS][4];
    GLfloat blend_color[4], clear_color[4], clear_depth, depth_range[2], line_width;
    GLfloat point_size, offset[2];
    GLboolean color_mask[4], depth_mask;
};

struct ff_attrib_frame {
    GLbitfield mask;
    struct gl4a_compat snap;
    struct ff_unit units[FF_MAX_UNITS];
    struct core_state core;
};

static const GLenum tex_targets[4] = { GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_3D,
                                       GL_TEXTURE_CUBE_MAP };
static const GLenum tex_binding_names[4] = { GL_TEXTURE_BINDING_1D, GL_TEXTURE_BINDING_2D,
                                             GL_TEXTURE_BINDING_3D,
                                             GL_TEXTURE_BINDING_CUBE_MAP };

static void save_core(struct core_state *c, GLbitfield mask)
{
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(enable_caps); i++)
        c->enabled[i] = glIsEnabled(enable_caps[i]);
    glGetError(); /* caps the driver does not know */
    if (mask & GL_COLOR_BUFFER_BIT) {
        glGetIntegerv(GL_BLEND_SRC_RGB, &c->blend[0]);
        glGetIntegerv(GL_BLEND_DST_RGB, &c->blend[1]);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &c->blend[2]);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &c->blend[3]);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &c->blend_eq[0]);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &c->blend_eq[1]);
        glGetFloatv(GL_BLEND_COLOR, c->blend_color);
        glGetFloatv(GL_COLOR_CLEAR_VALUE, c->clear_color);
        glGetBooleanv(GL_COLOR_WRITEMASK, c->color_mask);
        glGetIntegerv(GL_LOGIC_OP_MODE, &c->logic_op);
    }
    if (mask & GL_DEPTH_BUFFER_BIT) {
        glGetIntegerv(GL_DEPTH_FUNC, &c->depth_func);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &c->depth_mask);
        glGetFloatv(GL_DEPTH_CLEAR_VALUE, &c->clear_depth);
    }
    if (mask & GL_POLYGON_BIT) {
        glGetIntegerv(GL_CULL_FACE_MODE, &c->cull_mode);
        glGetIntegerv(GL_FRONT_FACE, &c->front_face);
        glGetIntegerv(GL_POLYGON_MODE, c->polygon_mode);
        glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &c->offset[0]);
        glGetFloatv(GL_POLYGON_OFFSET_UNITS, &c->offset[1]);
    }
    if (mask & GL_STENCIL_BUFFER_BIT) {
        glGetIntegerv(GL_STENCIL_FUNC, &c->stencil[0]);
        glGetIntegerv(GL_STENCIL_REF, &c->stencil[1]);
        glGetIntegerv(GL_STENCIL_VALUE_MASK, &c->stencil[2]);
        glGetIntegerv(GL_STENCIL_FAIL, &c->stencil[3]);
        glGetIntegerv(GL_STENCIL_PASS_DEPTH_FAIL, &c->stencil[4]);
        glGetIntegerv(GL_STENCIL_PASS_DEPTH_PASS, &c->stencil[5]);
        glGetIntegerv(GL_STENCIL_WRITEMASK, &c->stencil_mask);
        glGetIntegerv(GL_STENCIL_CLEAR_VALUE, &c->clear_stencil);
    }
    if (mask & GL_VIEWPORT_BIT) {
        glGetIntegerv(GL_VIEWPORT, c->viewport);
        glGetFloatv(GL_DEPTH_RANGE, c->depth_range);
    }
    if (mask & GL_SCISSOR_BIT)
        glGetIntegerv(GL_SCISSOR_BOX, c->scissor);
    if (mask & GL_LINE_BIT)
        glGetFloatv(GL_LINE_WIDTH, &c->line_width);
    if (mask & GL_POINT_BIT)
        glGetFloatv(GL_POINT_SIZE, &c->point_size);
    if (mask & GL_TEXTURE_BIT) {
        glGetIntegerv(GL_ACTIVE_TEXTURE, &c->active_texture);
        for (int u = 0; u < FF_MAX_UNITS; u++) {
            glActiveTexture(GL_TEXTURE0 + u);
            for (int t = 0; t < 4; t++)
                glGetIntegerv(tex_binding_names[t], &c->tex_binding[u][t]);
        }
        glActiveTexture(c->active_texture);
    }
}

static void set_cap(GLenum cap, GLboolean on)
{
    if (on)
        glEnable(cap);
    else
        glDisable(cap);
}

/* caps that belong to group bit (besides GL_ENABLE_BIT) */
static GLbitfield cap_group(GLenum cap)
{
    switch (cap) {
    case GL_BLEND: case GL_DITHER: case GL_COLOR_LOGIC_OP: return GL_COLOR_BUFFER_BIT;
    case GL_CULL_FACE: case GL_POLYGON_OFFSET_FILL: case GL_POLYGON_OFFSET_LINE:
    case GL_POLYGON_OFFSET_POINT: case GL_POLYGON_SMOOTH:
        return GL_POLYGON_BIT;
    case GL_DEPTH_TEST: return GL_DEPTH_BUFFER_BIT;
    case GL_SCISSOR_TEST: return GL_SCISSOR_BIT;
    case GL_STENCIL_TEST: return GL_STENCIL_BUFFER_BIT;
    case GL_LINE_SMOOTH: return GL_LINE_BIT;
    case GL_MULTISAMPLE: case GL_SAMPLE_ALPHA_TO_COVERAGE: case GL_SAMPLE_COVERAGE:
        return GL_MULTISAMPLE_BIT;
    case GL_PROGRAM_POINT_SIZE: return GL_POINT_BIT;
    }
    return GL_TRANSFORM_BIT; /* clip distances */
}

static void restore_core(const struct core_state *c, GLbitfield mask)
{
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(enable_caps); i++)
        if (mask & (GL_ENABLE_BIT | cap_group(enable_caps[i])))
            set_cap(enable_caps[i], c->enabled[i]);
    glGetError();
    if (mask & GL_COLOR_BUFFER_BIT) {
        glBlendFuncSeparate(c->blend[0], c->blend[1], c->blend[2], c->blend[3]);
        glBlendEquationSeparate(c->blend_eq[0], c->blend_eq[1]);
        glBlendColor(c->blend_color[0], c->blend_color[1], c->blend_color[2], c->blend_color[3]);
        glClearColor(c->clear_color[0], c->clear_color[1], c->clear_color[2], c->clear_color[3]);
        glColorMask(c->color_mask[0], c->color_mask[1], c->color_mask[2], c->color_mask[3]);
        if (c->logic_op)
            glLogicOp(c->logic_op);
    }
    if (mask & GL_DEPTH_BUFFER_BIT) {
        glDepthFunc(c->depth_func);
        glDepthMask(c->depth_mask);
        glClearDepth(c->clear_depth);
    }
    if (mask & GL_POLYGON_BIT) {
        glCullFace(c->cull_mode);
        glFrontFace(c->front_face);
        glPolygonMode(GL_FRONT_AND_BACK, c->polygon_mode[0]);
        glPolygonOffset(c->offset[0], c->offset[1]);
    }
    if (mask & GL_STENCIL_BUFFER_BIT) {
        glStencilFunc(c->stencil[0], c->stencil[1], c->stencil[2]);
        glStencilOp(c->stencil[3], c->stencil[4], c->stencil[5]);
        glStencilMask(c->stencil_mask);
        glClearStencil(c->clear_stencil);
    }
    if (mask & GL_VIEWPORT_BIT) {
        glViewport(c->viewport[0], c->viewport[1], c->viewport[2], c->viewport[3]);
        glDepthRange(c->depth_range[0], c->depth_range[1]);
    }
    if (mask & GL_SCISSOR_BIT)
        glScissor(c->scissor[0], c->scissor[1], c->scissor[2], c->scissor[3]);
    if ((mask & GL_LINE_BIT) && c->line_width > 0)
        glLineWidth(c->line_width);
    if ((mask & GL_POINT_BIT) && c->point_size > 0)
        glPointSize(c->point_size);
    if (mask & GL_TEXTURE_BIT) {
        for (int u = 0; u < FF_MAX_UNITS; u++) {
            glActiveTexture(GL_TEXTURE0 + u);
            for (int t = 0; t < 4; t++)
                glBindTexture(tex_targets[t], c->tex_binding[u][t]);
        }
        glActiveTexture(c->active_texture);
    }
    glGetError();
}

void GL4A_APIENTRY glPushAttrib(GLbitfield mask)
{
    COMPAT_CTX();
    if (cs->attrib_depth >= FF_ATTRIB_DEPTH) {
        gl4a_set_error(ctx, GL_STACK_OVERFLOW, "glPushAttrib");
        return;
    }
    struct ff_attrib_frame *f = malloc(sizeof(*f));
    if (!f) {
        gl4a_set_error(ctx, GL_OUT_OF_MEMORY, "glPushAttrib");
        return;
    }
    f->mask = mask;
    f->snap = *cs;
    memcpy(f->units, cs->unit, sizeof(f->units));
    save_core(&f->core, mask);
    cs->attrib_stack[cs->attrib_depth++] = f;
}

void GL4A_APIENTRY glPopAttrib(void)
{
    COMPAT_CTX();
    if (cs->attrib_depth <= 0) {
        gl4a_set_error(ctx, GL_STACK_UNDERFLOW, "glPopAttrib");
        return;
    }
    struct ff_attrib_frame *f = cs->attrib_stack[--cs->attrib_depth];
    const struct gl4a_compat *s = &f->snap;
    GLbitfield m = f->mask;
    if (m & GL_CURRENT_BIT) {
        memcpy(cs->cur, s->cur, sizeof(cs->cur));
        cs->cur_dirty = ~0u;
        cs->cur_edge = s->cur_edge;
        cs->cur_index = s->cur_index;
        memcpy(cs->raster_pos, s->raster_pos, sizeof(cs->raster_pos));
        memcpy(cs->raster_color, s->raster_color, sizeof(cs->raster_color));
        memcpy(cs->raster_tex, s->raster_tex, sizeof(cs->raster_tex));
        cs->raster_valid = s->raster_valid;
    }
    if (m & (GL_LIGHTING_BIT | GL_ENABLE_BIT)) {
        cs->lighting = s->lighting;
        cs->color_material = s->color_material;
        cs->light_on = s->light_on;
    }
    if (m & GL_LIGHTING_BIT) {
        memcpy(cs->light, s->light, sizeof(cs->light));
        memcpy(cs->lm_ambient, s->lm_ambient, sizeof(cs->lm_ambient));
        cs->lm_two_side = s->lm_two_side;
        cs->lm_local_viewer = s->lm_local_viewer;
        cs->lm_color_control = s->lm_color_control;
        memcpy(cs->mat, s->mat, sizeof(cs->mat));
        cs->cm_face = s->cm_face;
        cs->cm_mode = s->cm_mode;
        cs->shade_model = s->shade_model;
    }
    if (m & (GL_FOG_BIT | GL_ENABLE_BIT))
        cs->fog = s->fog;
    if (m & GL_FOG_BIT) {
        cs->fog_mode = s->fog_mode;
        cs->fog_coord_src = s->fog_coord_src;
        cs->fog_density = s->fog_density;
        cs->fog_start = s->fog_start;
        cs->fog_end = s->fog_end;
        memcpy(cs->fog_color, s->fog_color, sizeof(cs->fog_color));
    }
    if (m & (GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT))
        cs->alpha_test = s->alpha_test;
    if (m & GL_COLOR_BUFFER_BIT) {
        cs->alpha_func = s->alpha_func;
        cs->alpha_ref = s->alpha_ref;
    }
    if (m & (GL_TRANSFORM_BIT | GL_ENABLE_BIT)) {
        cs->normalize = s->normalize;
        cs->rescale_normal = s->rescale_normal;
        cs->clip_on = s->clip_on;
    }
    if (m & GL_TRANSFORM_BIT) {
        cs->matrix_mode = s->matrix_mode;
        memcpy(cs->clip_plane, s->clip_plane, sizeof(cs->clip_plane));
    }
    if (m & GL_ENABLE_BIT) {
        cs->color_sum = s->color_sum;
        cs->line_stipple = s->line_stipple;
        cs->polygon_stipple = s->polygon_stipple;
        cs->two_side_vp = s->two_side_vp;
    }
    if (m & (GL_POINT_BIT | GL_ENABLE_BIT)) {
        cs->point_smooth = s->point_smooth;
        cs->point_sprite = s->point_sprite;
    }
    if (m & GL_POINT_BIT) {
        cs->point_size_min = s->point_size_min;
        cs->point_size_max = s->point_size_max;
        cs->point_fade = s->point_fade;
        memcpy(cs->point_atten, s->point_atten, sizeof(cs->point_atten));
    }
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        struct ff_unit *d = &cs->unit[u];
        const struct ff_unit *o = &f->units[u];
        if (m & (GL_TEXTURE_BIT | GL_ENABLE_BIT)) {
            d->enabled = (d->enabled & 0x100) | (o->enabled & 0xff);
            d->texgen_on = o->texgen_on;
        }
        if (m & GL_TEXTURE_BIT) {
            struct ff_stack keep = d->tm;
            unsigned en = d->enabled, gen = d->texgen_on;
            *d = *o;
            d->tm = keep;
            d->enabled = (en & 0xff) | (o->enabled & 0x100);
            d->texgen_on = gen;
        }
    }
    if (m & GL_LIST_BIT)
        cs->list_base = s->list_base;
    restore_core(&f->core, m);
    free(f);
    cs->state_gen++;
}

void ff_attrib_free(struct gl4a_compat *cs)
{
    while (cs->attrib_depth > 0)
        free(cs->attrib_stack[--cs->attrib_depth]);
}

void GL4A_APIENTRY glPushClientAttrib(GLbitfield mask)
{
    COMPAT_CTX();
    if (cs->client_attrib_depth >= FF_ATTRIB_DEPTH) {
        gl4a_set_error(ctx, GL_STACK_OVERFLOW, "glPushClientAttrib");
        return;
    }
    cs->client_attrib_stack[cs->client_attrib_depth][0] = mask;
    cs->client_attrib_stack[cs->client_attrib_depth][1] = cs->client_arrays |
                                                          (cs->client_unit << 24);
    cs->client_attrib_depth++;
}

void GL4A_APIENTRY glPopClientAttrib(void)
{
    COMPAT_CTX();
    if (cs->client_attrib_depth <= 0) {
        gl4a_set_error(ctx, GL_STACK_UNDERFLOW, "glPopClientAttrib");
        return;
    }
    cs->client_attrib_depth--;
    unsigned mask = cs->client_attrib_stack[cs->client_attrib_depth][0];
    unsigned v = cs->client_attrib_stack[cs->client_attrib_depth][1];
    if (!(mask & GL_CLIENT_VERTEX_ARRAY_BIT))
        return;
    static const GLenum arrays[] = { GL_VERTEX_ARRAY, GL_NORMAL_ARRAY, GL_COLOR_ARRAY,
                                     GL_SECONDARY_COLOR_ARRAY, GL_FOG_COORD_ARRAY };
    for (int i = 0; i < 5; i++)
        if (((v >> i) & 1) != ((cs->client_arrays >> i) & 1)) {
            if ((v >> i) & 1)
                glEnableClientState(arrays[i]);
            else
                glDisableClientState(arrays[i]);
        }
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        unsigned bit = 1u << (5 + u);
        if ((v & bit) != (cs->client_arrays & bit)) {
            cs->client_unit = u;
            if (v & bit)
                glEnableClientState(GL_TEXTURE_COORD_ARRAY);
            else
                glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        }
    }
    cs->client_unit = (v >> 24) & 0xff;
}
