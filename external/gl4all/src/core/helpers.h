/* SPDX-License-Identifier: LGPL-3.0-or-later */
#pragma once

#include "gl4a_internal.h"

/* Saves the ES state GL4ALL's internal draws touch and sets neutral values. */
struct gl4a_saved_state {
    GLint program, pipeline, vao, draw_fbo, read_fbo, viewport[4];
    GLint active_texture, tex2d, sampler;
    GLint pack_buffer, pack_alignment, pack_row_length, pack_skip_rows, pack_skip_pixels;
    GLboolean color_mask[4], depth_mask;
    GLboolean caps[16];
};

void gl4a_state_save(struct gl4a_context *ctx, struct gl4a_saved_state *s);
void gl4a_state_restore(struct gl4a_context *ctx, const struct gl4a_saved_state *s);

enum gl4a_helper_prog {
    GL4A_HELPER_DEPTH_TO_RGBA,
    GL4A_HELPER_STENCIL_TO_RGBA,
    GL4A_HELPER_COUNT
};

enum gl4a_fetch_kind { GL4A_FETCH_FLOAT, GL4A_FETCH_INT, GL4A_FETCH_UINT };

/* Reads one level (and layer / cube face) of any sampleable texture through a
 * shader into 4 x 32-bit components per texel (float, int or uint), for formats
 * the driver cannot attach to a framebuffer. es_target is the texture's ES
 * target; face is a GL_TEXTURE_CUBE_MAP_* face for cube maps. */
bool gl4a_fetch_texture(struct gl4a_context *ctx, GLuint tex, GLenum es_target, GLenum face,
                        GLint level, GLint layer, GLsizei w, GLsizei h,
                        enum gl4a_fetch_kind kind, void *out);
GLuint gl4a_helper_program(enum gl4a_helper_prog which);
bool gl4a_probe_indirect_base_instance(struct gl4a_context *ctx);

/* Reads depth (as floats) and/or stencil values of the current ES read
 * framebuffer region. Either output may be NULL. */
bool gl4a_read_depth_stencil(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w, GLsizei h,
                             float *depth, uint8_t *stencil);
