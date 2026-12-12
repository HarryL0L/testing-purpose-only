/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Fixed-function state: enables, depth range/clear, point/line/polygon state. */
#include "gl4a_internal.h"
#include "compat/compat.h"

/* Returns true if cap is handled entirely by GL4ALL. */
static bool set_cap(struct gl4a_context *ctx, GLenum cap, bool on)
{
    if (GL4A_UNLIKELY(ctx->compat) && gl4a_compat_set_cap(ctx, cap, on))
        return true;
    switch (cap) {
    case GL_BLEND:
        ctx->blend_enabled = on;
        ctx->es_blend_on = on;
        ctx->blend_version++;
        return false;
    case GL_PRIMITIVE_RESTART:
        ctx->primitive_restart = on;
        return true;
    case GL_PRIMITIVE_RESTART_FIXED_INDEX:
        ctx->primitive_restart_fixed = on;
        return true;
    case GL_DEPTH_CLAMP:
        ctx->depth_clamp = on;
        if (gl4a_caps.depth_clamp)
            return false;
        return true; /* emulated by a program variant (program.c) */
    case GL_PROGRAM_POINT_SIZE:
        ctx->program_point_size = on; /* ES always takes gl_PointSize from the shader */
        return true;
    case GL_LINE_SMOOTH: ctx->line_smooth = on; return true;
    case GL_POLYGON_SMOOTH: ctx->polygon_smooth = on; return true;
    case GL_MULTISAMPLE: ctx->multisample = on; return true;
    case GL_TEXTURE_CUBE_MAP_SEAMLESS: ctx->texture_cube_map_seamless = on; return true;
    case GL_SAMPLE_ALPHA_TO_ONE: ctx->sample_alpha_to_one = on; return true;
    case GL_POLYGON_OFFSET_LINE: ctx->polygon_offset_line = on; return true;
    case GL_POLYGON_OFFSET_POINT: ctx->polygon_offset_point = on; return true;
    case GL_POLYGON_OFFSET_FILL: ctx->polygon_offset_fill = on; return false;
    case GL_COLOR_LOGIC_OP:
        ctx->color_logic_op = on;
        if (on && ctx->logic_op != GL_COPY && !gl4a_caps.shader_framebuffer_fetch)
            GL4A_WARN_ONCE("logic ops need EXT_shader_framebuffer_fetch; ignored");
        return true;
    case GL_FRAMEBUFFER_SRGB:
        ctx->framebuffer_srgb = on;
        return !gl4a_caps.srgb_write_control;
    case GL_SAMPLE_SHADING:
        return !gl4a_caps.sample_shading;
    case GL_SCISSOR_TEST:
        gl4a_viewport_restore(ctx);
        ctx->scissor_mask = on ? (1u << GL4A_MAX_VIEWPORTS) - 1 : 0;
        ctx->vp_version++;
        return false;
    case GL_DEBUG_OUTPUT: case GL_DEBUG_OUTPUT_SYNCHRONOUS:
        return !gl4a_caps.khr_debug;
    }
    if (cap >= GL_CLIP_DISTANCE0 && cap < GL_CLIP_DISTANCE0 + 8) {
        GLuint bit = 1u << (cap - GL_CLIP_DISTANCE0);
        ctx->clip_distance_mask = on ? ctx->clip_distance_mask | bit
                                     : ctx->clip_distance_mask & ~bit;
        return !gl4a_caps.clip_cull_distance;
    }
    return false;
}

void GL4A_APIENTRY glEnable(GLenum cap)
{
    GET_CTX();
    if (!set_cap(ctx, cap, true))
        gl4a_es.glEnable(cap);
}

void GL4A_APIENTRY glDisable(GLenum cap)
{
    GET_CTX();
    if (!set_cap(ctx, cap, false))
        gl4a_es.glDisable(cap);
}

GLboolean GL4A_APIENTRY glIsEnabled(GLenum cap)
{
    GET_CTX(GL_FALSE);
    GLboolean v;
    if (GL4A_UNLIKELY(ctx->compat) && gl4a_compat_is_enabled(ctx, cap, &v))
        return v;
    switch (cap) {
    case GL_BLEND:
        return ctx->blend_enabled;
    case GL_SCISSOR_TEST:
        return ctx->scissor_mask & 1;
    case GL_PRIMITIVE_RESTART: case GL_PRIMITIVE_RESTART_FIXED_INDEX: case GL_DEPTH_CLAMP:
    case GL_PROGRAM_POINT_SIZE: case GL_LINE_SMOOTH: case GL_POLYGON_SMOOTH:
    case GL_MULTISAMPLE: case GL_TEXTURE_CUBE_MAP_SEAMLESS: case GL_SAMPLE_ALPHA_TO_ONE:
    case GL_POLYGON_OFFSET_LINE: case GL_POLYGON_OFFSET_POINT: case GL_COLOR_LOGIC_OP:
    case GL_FRAMEBUFFER_SRGB:
        glGetBooleanv(cap, &v);
        return v;
    }
    if (cap >= GL_CLIP_DISTANCE0 && cap < GL_CLIP_DISTANCE0 + 8)
        return (ctx->clip_distance_mask >> (cap - GL_CLIP_DISTANCE0)) & 1;
    return gl4a_es.glIsEnabled(cap);
}

void GL4A_APIENTRY glEnablei(GLenum target, GLuint index)
{
    GET_CTX();
    if (target == GL_BLEND && index == 0) {
        ctx->blend_enabled = ctx->es_blend_on = true;
        ctx->blend_version++;
    }
    if (target == GL_BLEND && gl4a_es.glEnablei) {
        gl4a_es.glEnablei(target, index);
        return;
    }
    if (target == GL_SCISSOR_TEST && index < GL4A_MAX_VIEWPORTS && gl4a_viewports_emulated()) {
        gl4a_viewport_restore(ctx);
        ctx->scissor_mask |= 1u << index;
        ctx->vp_version++;
        if (index == 0)
            gl4a_es.glEnable(GL_SCISSOR_TEST);
        return;
    }
    if (target == GL_SCISSOR_TEST && gl4a_caps.viewport_array && gl4a_es.glEnablei) {
        ctx->scissor_mask |= 1u << (index & 31);
        gl4a_es.glEnablei(target, index);
        return;
    }
    if (index == 0 || target == GL_BLEND) {
        glEnable(target);
        return;
    }
    gl4a_set_error(ctx, GL_INVALID_VALUE, "glEnablei(%s, %u)", gl4a_enum_str(target), index);
}

void GL4A_APIENTRY glDisablei(GLenum target, GLuint index)
{
    GET_CTX();
    if (target == GL_BLEND && index == 0) {
        ctx->blend_enabled = ctx->es_blend_on = false;
        ctx->blend_version++;
    }
    if (target == GL_BLEND && gl4a_es.glDisablei) {
        gl4a_es.glDisablei(target, index);
        return;
    }
    if (target == GL_SCISSOR_TEST && index < GL4A_MAX_VIEWPORTS && gl4a_viewports_emulated()) {
        gl4a_viewport_restore(ctx);
        ctx->scissor_mask &= ~(1u << index);
        ctx->vp_version++;
        if (index == 0)
            gl4a_es.glDisable(GL_SCISSOR_TEST);
        return;
    }
    if (target == GL_SCISSOR_TEST && gl4a_caps.viewport_array && gl4a_es.glDisablei) {
        ctx->scissor_mask &= ~(1u << (index & 31));
        gl4a_es.glDisablei(target, index);
        return;
    }
    if (index == 0 || target == GL_BLEND) {
        glDisable(target);
        return;
    }
    gl4a_set_error(ctx, GL_INVALID_VALUE, "glDisablei(%s, %u)", gl4a_enum_str(target), index);
}

GLboolean GL4A_APIENTRY glIsEnabledi(GLenum target, GLuint index)
{
    GET_CTX(GL_FALSE);
    if (target == GL_BLEND && gl4a_es.glIsEnabledi)
        return gl4a_es.glIsEnabledi(target, index);
    if (target == GL_SCISSOR_TEST && index < 32)
        return (ctx->scissor_mask >> index) & 1;
    return glIsEnabled(target);
}

void GL4A_APIENTRY glClearDepth(GLdouble depth)
{
    GET_CTX();
    ctx->clear_depth = depth;
    gl4a_es.glClearDepthf((GLfloat)depth);
}

void GL4A_APIENTRY glClearDepthf(GLfloat d)
{
    GET_CTX();
    ctx->clear_depth = d;
    gl4a_es.glClearDepthf(d);
}

void GL4A_APIENTRY glPointSize(GLfloat size)
{
    GET_CTX();
    if (size <= 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glPointSize(%f)", size);
        return;
    }
    ctx->point_size = size; /* applied through the vertex shader (see program.c) */
    if (ctx->compat)
        ctx->compat->state_gen++; /* gl_Point.size, fixed-function point size */
}

/* glPointParameter*: compat/compat_state.c (fixed-function point state) */

void GL4A_APIENTRY glLineWidth(GLfloat width)
{
    GET_CTX();
    ctx->line_width = width;
    GL4A_TRACE("line width %g", width);
    gl4a_es.glLineWidth(width);
}

void GL4A_APIENTRY glPolygonMode(GLenum face, GLenum mode)
{
    GET_CTX();
    if (ctx->compat && (face == GL_FRONT || face == GL_BACK)) {
        /* separate front and back modes: the front one applies to both */
        if (face == GL_BACK)
            return;
        face = GL_FRONT_AND_BACK;
    }
    if (face != GL_FRONT_AND_BACK) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glPolygonMode(%s)", gl4a_enum_str(face));
        return;
    }
    if (mode != GL_FILL && mode != GL_LINE && mode != GL_POINT) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glPolygonMode mode %s", gl4a_enum_str(mode));
        return;
    }
    ctx->polygon_mode = mode;
    if (gl4a_es.glPolygonModeNV)
        gl4a_es.glPolygonModeNV(face, mode);
    /* otherwise emulated at draw time (draw.c) */
}

void GL4A_APIENTRY glPolygonOffset(GLfloat factor, GLfloat units)
{
    GET_CTX();
    ctx->polygon_offset_factor = factor;
    ctx->polygon_offset_units = units;
    gl4a_es.glPolygonOffset(factor, units);
}

void GL4A_APIENTRY glPolygonOffsetClamp(GLfloat factor, GLfloat units, GLfloat clamp)
{
    GET_CTX();
    ctx->polygon_offset_factor = factor;
    ctx->polygon_offset_units = units;
    if (gl4a_es.glPolygonOffsetClampEXT)
        gl4a_es.glPolygonOffsetClampEXT(factor, units, clamp);
    else
        gl4a_es.glPolygonOffset(factor, units);
}

void GL4A_APIENTRY glProvokingVertex(GLenum mode)
{
    GET_CTX();
    ctx->provoking_vertex = mode; /* first vertex: program variant (program.c) */
}

void GL4A_APIENTRY glLogicOp(GLenum opcode)
{
    GET_CTX();
    ctx->logic_op = opcode;
    if (ctx->color_logic_op && opcode != GL_COPY && !gl4a_caps.shader_framebuffer_fetch)
        GL4A_WARN_ONCE("logic ops need EXT_shader_framebuffer_fetch; ignored");
}

void GL4A_APIENTRY glClampColor(GLenum target, GLenum clamp)
{
    GET_CTX();
    if (target == GL_CLAMP_READ_COLOR)
        ctx->clamp_read_color = clamp;
}

void GL4A_APIENTRY glClipControl(GLenum origin, GLenum depth)
{
    GET_CTX();
    if ((origin != GL_LOWER_LEFT && origin != GL_UPPER_LEFT) ||
        (depth != GL_NEGATIVE_ONE_TO_ONE && depth != GL_ZERO_TO_ONE)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glClipControl(%s, %s)", gl4a_enum_str(origin),
                       gl4a_enum_str(depth));
        return;
    }
    ctx->clip_origin = origin;
    ctx->clip_depth = depth;
    if (gl4a_caps.clip_control && gl4a_es.glClipControlEXT)
        gl4a_es.glClipControlEXT(origin, depth);
    /* otherwise emulated in the last pre-rasterization stage (gl4a_ClipCtl) */
}

void GL4A_APIENTRY glFrontFace(GLenum mode)
{
    GET_CTX();
    ctx->front_face = mode;
    ctx->es_front_face = mode;
    gl4a_es.glFrontFace(mode);
}

void GL4A_APIENTRY glHint(GLenum target, GLenum mode)
{
    GET_CTX();
    if (target == GL4A_ES_GENERATE_MIPMAP_HINT || target == GL_FRAGMENT_SHADER_DERIVATIVE_HINT)
        gl4a_es.glHint(target, mode);
}

void GL4A_APIENTRY glTextureBarrier(void)
{
    GET_CTX();
    if (gl4a_es.glFramebufferFetchBarrierEXT)
        gl4a_es.glFramebufferFetchBarrierEXT();
    else
        gl4a_es.glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT);
}

void GL4A_APIENTRY glMinSampleShading(GLfloat value)
{
    GET_CTX();
    if (gl4a_es.glMinSampleShading)
        gl4a_es.glMinSampleShading(value);
}

void GL4A_APIENTRY glDebugMessageCallback(GLDEBUGPROC callback, const void *userParam)
{
    GET_CTX();
    ctx->debug_callback = callback;
    ctx->debug_user = userParam;
    if (gl4a_es.glDebugMessageCallback)
        gl4a_es.glDebugMessageCallback(callback, userParam);
}

void GL4A_APIENTRY glFlush(void)
{
    GET_CTX();
    gl4a_es.glFlush();
    if (ctx->draw_surface && !ctx->draw_surface->double_buffered) {
        ctx->draw_surface->front_dirty = true;
        gl4a_flush_surface(ctx, ctx->draw_surface);
    }
}

void GL4A_APIENTRY glFinish(void)
{
    GET_CTX();
    gl4a_es.glFinish();
    if (ctx->draw_surface && !ctx->draw_surface->double_buffered) {
        ctx->draw_surface->front_dirty = true;
        gl4a_flush_surface(ctx, ctx->draw_surface);
    }
}

void GL4A_APIENTRY glPatchParameterfv(GLenum pname, const GLfloat *values)
{
    GET_CTX();
    /* Default tessellation levels only apply without a control shader, which
     * OpenGL ES always requires. Programs here always provide one. */
    GL4A_WARN_ONCE("glPatchParameterfv default levels are ignored (ES requires a TCS)");
}

/* ------------------------------------------------------------ blend state
 * Tracked so dual-source blending can be evaluated in shaders; the dual-source
 * factors are replaced by their single-source counterparts for the driver. */

static GLenum es_factor(GLenum f)
{
    switch (f) {
    case GL_SRC1_COLOR: return GL_SRC_COLOR;
    case GL_ONE_MINUS_SRC1_COLOR: return GL_ONE_MINUS_SRC_COLOR;
    case GL_SRC1_ALPHA: return GL_SRC_ALPHA;
    case GL_ONE_MINUS_SRC1_ALPHA: return GL_ONE_MINUS_SRC_ALPHA;
    }
    return f;
}

void GL4A_APIENTRY glBlendFuncSeparate(GLenum srgb, GLenum drgb, GLenum sa, GLenum da)
{
    GET_CTX();
    ctx->blend_src_rgb = srgb;
    ctx->blend_dst_rgb = drgb;
    ctx->blend_src_a = sa;
    ctx->blend_dst_a = da;
    ctx->blend_version++;
    gl4a_es.glBlendFuncSeparate(es_factor(srgb), es_factor(drgb), es_factor(sa), es_factor(da));
}

void GL4A_APIENTRY glBlendFunc(GLenum sfactor, GLenum dfactor)
{
    glBlendFuncSeparate(sfactor, dfactor, sfactor, dfactor);
}

void GL4A_APIENTRY glBlendFuncSeparatei(GLuint buf, GLenum srgb, GLenum drgb, GLenum sa, GLenum da)
{
    GET_CTX();
    if (buf == 0) {
        ctx->blend_src_rgb = srgb;
        ctx->blend_dst_rgb = drgb;
        ctx->blend_src_a = sa;
        ctx->blend_dst_a = da;
        ctx->blend_version++;
    }
    if (gl4a_es.glBlendFuncSeparatei)
        gl4a_es.glBlendFuncSeparatei(buf, es_factor(srgb), es_factor(drgb), es_factor(sa),
                                     es_factor(da));
    else if (buf == 0)
        gl4a_es.glBlendFuncSeparate(es_factor(srgb), es_factor(drgb), es_factor(sa), es_factor(da));
}

void GL4A_APIENTRY glBlendFunci(GLuint buf, GLenum src, GLenum dst)
{
    glBlendFuncSeparatei(buf, src, dst, src, dst);
}

void GL4A_APIENTRY glBlendEquationSeparate(GLenum modeRGB, GLenum modeAlpha)
{
    GET_CTX();
    ctx->blend_eq_rgb = modeRGB;
    ctx->blend_eq_a = modeAlpha;
    ctx->blend_version++;
    gl4a_es.glBlendEquationSeparate(modeRGB, modeAlpha);
}

void GL4A_APIENTRY glBlendEquation(GLenum mode)
{
    glBlendEquationSeparate(mode, mode);
}

void GL4A_APIENTRY glBlendEquationSeparatei(GLuint buf, GLenum modeRGB, GLenum modeAlpha)
{
    GET_CTX();
    if (buf == 0) {
        ctx->blend_eq_rgb = modeRGB;
        ctx->blend_eq_a = modeAlpha;
        ctx->blend_version++;
    }
    if (gl4a_es.glBlendEquationSeparatei)
        gl4a_es.glBlendEquationSeparatei(buf, modeRGB, modeAlpha);
    else if (buf == 0)
        gl4a_es.glBlendEquationSeparate(modeRGB, modeAlpha);
}

void GL4A_APIENTRY glBlendEquationi(GLuint buf, GLenum mode)
{
    glBlendEquationSeparatei(buf, mode, mode);
}

void GL4A_APIENTRY glBlendColor(GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    GET_CTX();
    ctx->blend_color[0] = r;
    ctx->blend_color[1] = g;
    ctx->blend_color[2] = b;
    ctx->blend_color[3] = a;
    ctx->blend_version++;
    gl4a_es.glBlendColor(r, g, b, a);
}

/* Storage blocks read through texel buffers (program.c) need texture-fetch
 * visibility for writes made visible to storage reads. */
void GL4A_APIENTRY glMemoryBarrier(GLbitfield barriers)
{
    GET_CTX();
    /* GL4ALL reads vertex-stage storage blocks and indirect draw commands (for
     * gl_BaseInstance) through texel buffers */
    if ((gl4a_caps.ssbo_texel_buffers && (barriers & GL_SHADER_STORAGE_BARRIER_BIT)) ||
        (barriers & GL_COMMAND_BARRIER_BIT))
        barriers |= GL_TEXTURE_FETCH_BARRIER_BIT;
    gl4a_es.glMemoryBarrier(barriers);
}

void GL4A_APIENTRY glMemoryBarrierByRegion(GLbitfield barriers)
{
    GET_CTX();
    /* GL4ALL reads vertex-stage storage blocks and indirect draw commands (for
     * gl_BaseInstance) through texel buffers */
    if ((gl4a_caps.ssbo_texel_buffers && (barriers & GL_SHADER_STORAGE_BARRIER_BIT)) ||
        (barriers & GL_COMMAND_BARRIER_BIT))
        barriers |= GL_TEXTURE_FETCH_BARRIER_BIT;
    gl4a_es.glMemoryBarrierByRegion(barriers);
}
