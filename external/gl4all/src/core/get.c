/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Capability detection, version/extension reporting and the glGet* family. */
#include "gl4a_internal.h"
#include "compat/compat.h"

static GLint pow2_floor(GLint v)
{
    GLint p = 1;
    while (p <= v / 2)
        p *= 2;
    return v > 0 ? p : v;
}


#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gl4a_caps gl4a_caps;

static bool any_ext(const char *a, const char *b)
{
    return gl4a_has_es_ext(a) || (b && gl4a_has_es_ext(b));
}

/* ------------------------------------------------------------ caps / version */

static void add_ext(const char ***list, int *n, int *cap, const char *e)
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 64;
        *list = realloc(*list, *cap * sizeof(char *));
    }
    (*list)[(*n)++] = e;
}

static void build_extension_list(void)
{
    struct gl4a_caps *c = &gl4a_caps;
    const char **l = NULL;
    int n = 0, cap = 0;
#define EXT(name) add_ext(&l, &n, &cap, name)
#define EXT_IF(cond, name) do { if (cond) EXT(name); } while (0)
    bool es31 = c->es_major > 3 || (c->es_major == 3 && c->es_minor >= 1);
    /* Pre-3.0 extensions promoted to core that desktop drivers keep advertising
     * (older applications test the strings). */
    EXT("GL_ARB_depth_texture");
    EXT("GL_ARB_draw_buffers");
    EXT("GL_ARB_point_sprite");
    EXT("GL_ARB_shadow");
    EXT("GL_ARB_texture_cube_map");
    EXT("GL_ARB_texture_mirrored_repeat");
    EXT("GL_ARB_vertex_buffer_object");
    EXT("GL_EXT_blend_equation_separate");
    EXT("GL_EXT_blend_func_separate");
    EXT("GL_EXT_blend_minmax");
    EXT("GL_EXT_blend_subtract");
    EXT("GL_EXT_packed_float");
    EXT("GL_EXT_texture3D");
    EXT("GL_EXT_texture_array");
    EXT("GL_EXT_texture_shared_exponent");
    EXT("GL_EXT_texture_swizzle");
    /* Features that ES 3.0 provides (possibly via GL4ALL emulation). */
    EXT("GL_ARB_ES2_compatibility");
    EXT("GL_ARB_ES3_compatibility");
    EXT("GL_ARB_copy_buffer");
    EXT("GL_ARB_depth_buffer_float");
    EXT("GL_ARB_draw_instanced");
    EXT("GL_ARB_explicit_attrib_location");
    EXT("GL_ARB_fragment_coord_conventions");
    EXT("GL_ARB_framebuffer_object");
    EXT("GL_ARB_get_program_binary");
    EXT("GL_ARB_half_float_pixel");
    EXT("GL_ARB_half_float_vertex");
    EXT("GL_ARB_instanced_arrays");
    EXT("GL_ARB_internalformat_query");
    EXT("GL_ARB_invalidate_subdata");
    EXT("GL_ARB_map_buffer_alignment");
    EXT("GL_ARB_map_buffer_range");
    EXT("GL_ARB_occlusion_query");
    EXT("GL_ARB_occlusion_query2");
    EXT("GL_ARB_pixel_buffer_object");
    EXT("GL_ARB_sampler_objects");
    EXT("GL_ARB_seamless_cube_map");
    EXT("GL_ARB_shader_bit_encoding");
    EXT("GL_ARB_shading_language_420pack");
    EXT("GL_ARB_shading_language_packing");
    EXT("GL_ARB_sync");
    EXT("GL_ARB_texture_float");
    EXT("GL_ARB_texture_non_power_of_two");
    EXT("GL_ARB_texture_rectangle");
    EXT("GL_ARB_texture_rg");
    EXT("GL_ARB_texture_rgb10_a2ui");
    EXT("GL_ARB_texture_storage");
    EXT("GL_ARB_texture_swizzle");
    EXT("GL_ARB_transform_feedback2");
    EXT("GL_ARB_uniform_buffer_object");
    EXT("GL_ARB_vertex_array_object");
    EXT("GL_ARB_vertex_type_2_10_10_10_rev");
    EXT("GL_ARB_base_instance");
    EXT("GL_ARB_clear_buffer_object");
    EXT("GL_ARB_conservative_depth");
    EXT("GL_ARB_multi_bind");
    EXT("GL_EXT_framebuffer_blit");
    EXT("GL_EXT_framebuffer_object");
    EXT("GL_EXT_framebuffer_multisample");
    EXT("GL_EXT_packed_depth_stencil");
    EXT("GL_EXT_texture_sRGB");
    /* decoded on the CPU when the driver lacks them (formats.c, bptc.c) */
    EXT("GL_EXT_texture_compression_s3tc");
    EXT("GL_EXT_texture_compression_dxt1");
    EXT("GL_EXT_texture_compression_rgtc");
    EXT("GL_ARB_texture_compression_rgtc");
    EXT("GL_ARB_texture_compression_bptc");
    EXT("GL_EXT_texture_sRGB_s3tc");
    EXT_IF(c->astc_ldr, "GL_KHR_texture_compression_astc_ldr");
    EXT_IF(c->astc_ldr && gl4a_has_es_ext("GL_KHR_texture_compression_astc_sliced_3d"),
           "GL_KHR_texture_compression_astc_sliced_3d");
    EXT_IF(c->astc_ldr && gl4a_has_es_ext("GL_KHR_texture_compression_astc_hdr"),
           "GL_KHR_texture_compression_astc_hdr");
    EXT_IF(gl4a_has_es_ext("GL_EXT_texture_sRGB_decode"), "GL_EXT_texture_sRGB_decode");
    EXT_IF(c->srgb_write_control, "GL_ARB_framebuffer_sRGB");
    EXT_IF(c->color_buffer_float, "GL_ARB_color_buffer_float");
    if (es31) {
        EXT("GL_ARB_arrays_of_arrays");
        EXT("GL_ARB_compute_shader");
        EXT("GL_ARB_draw_indirect");
        EXT("GL_ARB_explicit_uniform_location");
        EXT("GL_ARB_framebuffer_no_attachments");
        EXT("GL_ARB_multi_draw_indirect");
        EXT("GL_ARB_program_interface_query");
        EXT("GL_ARB_separate_shader_objects");
        EXT("GL_ARB_shader_atomic_counters");
        EXT("GL_ARB_shader_image_load_store");
        EXT("GL_ARB_shader_image_size");
        EXT("GL_ARB_shader_storage_buffer_object");
        EXT("GL_ARB_stencil_texturing");
        EXT("GL_ARB_texture_gather");
        EXT("GL_ARB_texture_multisample");
        EXT("GL_ARB_texture_storage_multisample");
        EXT("GL_ARB_vertex_attrib_binding");
        EXT("GL_ARB_gpu_shader5"); /* only usable with c->gpu_shader5; checked below */
    }
    if (!c->gpu_shader5 && es31)
        n--; /* drop GL_ARB_gpu_shader5 */
    EXT_IF(c->base_vertex, "GL_ARB_draw_elements_base_vertex");
    EXT_IF(c->texture_buffer, "GL_ARB_texture_buffer_object");
    EXT_IF(c->texture_buffer, "GL_ARB_texture_buffer_range");
    EXT_IF(c->geometry_shader, "GL_ARB_fragment_layer_viewport");
    EXT_IF(c->tessellation_shader, "GL_ARB_tessellation_shader");
    EXT_IF(c->cube_map_array, "GL_ARB_texture_cube_map_array");
    EXT_IF(c->sample_shading, "GL_ARB_sample_shading");
    EXT_IF(c->copy_image, "GL_ARB_copy_image");
    EXT_IF(c->draw_buffers_indexed, "GL_ARB_draw_buffers_blend");
    EXT_IF(c->shader_framebuffer_fetch, "GL_ARB_blend_func_extended");
    EXT_IF(c->buffer_storage, "GL_ARB_buffer_storage");
    EXT_IF(c->texture_border_clamp, "GL_ARB_texture_border_clamp");
    EXT_IF(c->anisotropic, "GL_ARB_texture_filter_anisotropic");
    EXT_IF(c->anisotropic, "GL_EXT_texture_filter_anisotropic");
    EXT_IF(c->timer_query, "GL_ARB_timer_query");
    EXT("GL_ARB_depth_clamp"); /* native or a program variant */
    EXT_IF(c->geometry_shader, "GL_ARB_provoking_vertex");
    EXT_IF(c->polygon_offset_clamp, "GL_ARB_polygon_offset_clamp");
    EXT("GL_ARB_clip_control"); /* native or emulated in shaders */
    EXT("GL_ARB_shader_draw_parameters"); /* lowered to per-draw uniforms */
    EXT_IF(c->texture_view, "GL_ARB_texture_view");
    EXT_IF(c->viewport_array || gl4a_viewports_emulated(), "GL_ARB_viewport_array");
    if (c->gl_major * 10 + c->gl_minor >= 45) {
        /* GL 4.4 / 4.5 additions (dsa.c, query.c, shader translation) */
        EXT("GL_ARB_clear_texture");
        EXT("GL_ARB_conditional_render_inverted");
        EXT("GL_ARB_cull_distance");
        EXT("GL_ARB_derivative_control");
        EXT("GL_ARB_direct_state_access");
        EXT("GL_ARB_enhanced_layouts");
        EXT("GL_ARB_ES3_1_compatibility");
        EXT("GL_ARB_get_texture_sub_image");
        EXT("GL_ARB_query_buffer_object");
        EXT("GL_ARB_shader_texture_image_samples");
        EXT("GL_ARB_texture_barrier");
        EXT("GL_ARB_texture_mirror_clamp_to_edge");
        EXT("GL_ARB_texture_stencil8");
        EXT_IF(c->robustness, "GL_ARB_robustness");
        EXT_IF(c->robustness, "GL_KHR_robustness");
    }
    EXT_IF(c->khr_debug, "GL_KHR_debug");
    EXT_IF(c->khr_debug, "GL_ARB_debug_output");
    /* compatibility contexts only: legacy extensions the compatibility layer provides */
    int core_n = n;
    EXT("GL_ARB_multitexture");
    EXT("GL_ARB_texture_env_add");
    EXT("GL_EXT_texture_env_add");
    EXT("GL_ARB_texture_env_combine");
    EXT("GL_EXT_texture_env_combine");
    EXT("GL_ARB_texture_env_crossbar");
    EXT("GL_ARB_texture_env_dot3");
    EXT("GL_ARB_transpose_matrix");
    EXT("GL_ARB_window_pos");
    EXT("GL_ARB_point_parameters");
    EXT("GL_EXT_point_parameters");
    EXT("GL_EXT_secondary_color");
    EXT("GL_EXT_fog_coord");
    EXT("GL_EXT_separate_specular_color");
    EXT("GL_EXT_rescale_normal");
#undef EXT
#undef EXT_IF
    c->extensions = l;
    c->num_extensions = core_n;
    c->num_compat_extensions = n;
    for (int pass = 0; pass < 2; pass++) {
        int cnt = pass ? n : core_n;
        size_t len = 1;
        for (int i = 0; i < cnt; i++)
            len += strlen(l[i]) + 1;
        char *s = malloc(len), *p = s;
        for (int i = 0; i < cnt; i++)
            p += sprintf(p, "%s%s", i ? " " : "", l[i]);
        *p = 0;
        if (pass)
            c->compat_extensions_string = s;
        else
            c->extensions_string = s;
    }
}

void gl4a_caps_init(void)
{
    struct gl4a_caps *c = &gl4a_caps;
    c->es_major = gl4a_drv.es_major;
    c->es_minor = gl4a_drv.es_minor;
    c->es_vendor = (const char *)gl4a_es.glGetString(GL_VENDOR);
    c->es_renderer = (const char *)gl4a_es.glGetString(GL_RENDERER);
    c->es_version = (const char *)gl4a_es.glGetString(GL_VERSION);
    bool es32 = c->es_major == 3 && c->es_minor >= 2;
    bool es31 = c->es_major == 3 && c->es_minor >= 1;
    c->index_writes_respecify = gl4a_env_bool("GL4ALL_INDEX_RESPECIFY",
                                              c->es_renderer && strstr(c->es_renderer, "Mali-T"));

    c->geometry_shader = es32 || any_ext("GL_EXT_geometry_shader", "GL_OES_geometry_shader");
    c->tessellation_shader =
        es32 || any_ext("GL_EXT_tessellation_shader", "GL_OES_tessellation_shader");
    c->texture_buffer = es32 || any_ext("GL_EXT_texture_buffer", "GL_OES_texture_buffer");
    c->cube_map_array =
        es32 || any_ext("GL_EXT_texture_cube_map_array", "GL_OES_texture_cube_map_array");
    c->texture_border_clamp =
        es32 || any_ext("GL_EXT_texture_border_clamp", "GL_OES_texture_border_clamp");
    c->draw_buffers_indexed =
        es32 || any_ext("GL_EXT_draw_buffers_indexed", "GL_OES_draw_buffers_indexed");
    c->copy_image = es32 || any_ext("GL_EXT_copy_image", "GL_OES_copy_image");
    c->buffer_storage = any_ext("GL_EXT_buffer_storage", NULL);
    c->sample_shading = es32 || any_ext("GL_OES_sample_shading", NULL);
    c->shader_io_blocks = es32 || any_ext("GL_EXT_shader_io_blocks", "GL_OES_shader_io_blocks");
    c->gpu_shader5 = es32 || any_ext("GL_EXT_gpu_shader5", "GL_OES_gpu_shader5");
    c->base_vertex = es32 || any_ext("GL_EXT_draw_elements_base_vertex",
                                     "GL_OES_draw_elements_base_vertex");
    c->base_instance = any_ext("GL_EXT_base_instance", NULL);
    c->clip_cull_distance = any_ext("GL_EXT_clip_cull_distance", NULL);
    c->depth_clamp = any_ext("GL_EXT_depth_clamp", NULL);
    c->polygon_mode = any_ext("GL_NV_polygon_mode", NULL);
    c->clip_control = any_ext("GL_EXT_clip_control", NULL);
    c->texture_view = any_ext("GL_OES_texture_view", "GL_EXT_texture_view");
    c->viewport_array = any_ext("GL_OES_viewport_array", "GL_NV_viewport_array");
    c->multi_draw_indirect = any_ext("GL_EXT_multi_draw_indirect", NULL);
    c->polygon_offset_clamp = any_ext("GL_EXT_polygon_offset_clamp", NULL);
    c->texture_norm16 = any_ext("GL_EXT_texture_norm16", NULL);
    c->texture_format_bgra = any_ext("GL_EXT_texture_format_BGRA8888", NULL);
    c->read_format_bgra = any_ext("GL_EXT_read_format_bgra", NULL);
    c->color_buffer_float = es32 || any_ext("GL_EXT_color_buffer_float", NULL);
    c->color_buffer_half_float =
        c->color_buffer_float || any_ext("GL_EXT_color_buffer_half_float", NULL);
    c->float_blend = any_ext("GL_EXT_float_blend", NULL);
    c->texture_float_linear = any_ext("GL_OES_texture_float_linear", NULL);
    /* GLSL ES has no r16f image format: R16F textures are stored as R32F (which
     * read-write images support) when that loses nothing else */
    c->r16f_as_r32f = c->color_buffer_float && c->float_blend && c->texture_float_linear &&
                      gl4a_env_bool("GL4ALL_PROMOTE_R16F", true);
    /* without float blending or filtering (Mali-G52), RGBA16F keeps both and is an
     * image format; a swizzle hides the extra channels (texture.c) */
    c->r16f_as_rgba16f = !c->r16f_as_r32f && c->color_buffer_half_float &&
                         gl4a_env_bool("GL4ALL_PROMOTE_R16F", true);
    c->anisotropic = any_ext("GL_EXT_texture_filter_anisotropic", NULL);
    c->timer_query = any_ext("GL_EXT_disjoint_timer_query", NULL);
    c->srgb_write_control = any_ext("GL_EXT_sRGB_write_control", NULL);
    c->s3tc = any_ext("GL_EXT_texture_compression_s3tc", NULL);
    c->rgtc = any_ext("GL_EXT_texture_compression_rgtc", NULL);
    c->bptc = any_ext("GL_EXT_texture_compression_bptc", NULL);
    c->ms_2d_array = es32 || any_ext("GL_OES_texture_storage_multisample_2d_array", NULL);
    c->khr_debug = es32 || any_ext("GL_KHR_debug", NULL);
    c->robustness = any_ext("GL_KHR_robustness", "GL_EXT_robustness");
    c->shader_framebuffer_fetch = any_ext("GL_EXT_shader_framebuffer_fetch", NULL);
    c->astc_ldr = any_ext("GL_KHR_texture_compression_astc_ldr", NULL);
    c->etc2 = true;

    /* Size limits are reported as powers of two, as on every desktop driver:
     * Mali reports 16383, and applications (Blender's glyph atlas) size
     * textures to the limit and address them with masks and shifts. */
    gl4a_es.glGetIntegerv(GL_MAX_TEXTURE_SIZE, &c->max_texture_size);
    c->max_texture_size = pow2_floor(c->max_texture_size);
    gl4a_es.glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &c->max_3d_texture_size);
    c->max_3d_texture_size = pow2_floor(c->max_3d_texture_size);
    gl4a_es.glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &c->max_cube_texture_size);
    c->max_cube_texture_size = pow2_floor(c->max_cube_texture_size);
    gl4a_es.glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &c->max_renderbuffer_size);
    c->max_renderbuffer_size = pow2_floor(c->max_renderbuffer_size);
    gl4a_es.glGetIntegerv(GL_MAX_SAMPLES, &c->max_samples);
    gl4a_es.glGetIntegerv(GL_MAX_VERTEX_ATTRIBS, &c->max_vertex_attribs);
    gl4a_es.glGetIntegerv(GL_MAX_DRAW_BUFFERS, &c->max_draw_buffers);
    gl4a_es.glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &c->max_color_attachments);
    gl4a_es.glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &c->max_texture_units);
    gl4a_es.glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &c->max_combined_texture_units);
    gl4a_es.glGetIntegerv(GL_MAX_VIEWPORT_DIMS, c->max_viewport_dims);
    if (c->max_combined_texture_units > GL4A_MAX_TEX_UNITS)
        c->max_combined_texture_units = GL4A_MAX_TEX_UNITS;
    static const GLenum stage_ssbo[4] = { GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS,
                                          GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS,
                                          GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS,
                                          GL_MAX_GEOMETRY_SHADER_STORAGE_BLOCKS };
    bool no_stage_ssbo = false;
    for (int i = 0; i < 4; i++) {
        c->es_stage_ssbo[i] = 0;
        if (c->es_minor >= 1 || c->es_major > 3)
            gl4a_es.glGetIntegerv(stage_ssbo[i], &c->es_stage_ssbo[i]);
        no_stage_ssbo |= c->es_stage_ssbo[i] == 0;
    }
    c->ssbo_offset_alignment = 256;
    c->tbo_offset_alignment = 256;
    gl4a_es.glGetIntegerv(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT, &c->ssbo_offset_alignment);
    if (c->texture_buffer)
        gl4a_es.glGetIntegerv(GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT, &c->tbo_offset_alignment);
    c->ssbo_texel_buffers = no_stage_ssbo && c->texture_buffer &&
                            c->max_combined_texture_units >= 48 + GL4A_SSBO_TBO_UNITS + 1 &&
                            gl4a_env_bool("GL4ALL_SSBO_TEXEL_BUFFERS", true);
    /* reserved units at the top: the storage-block views, the indirect view and
     * the units for image reads through samplers */
    int reserved = (c->ssbo_texel_buffers ? GL4A_SSBO_TBO_UNITS : 0) + (c->texture_buffer ? 1 : 0) +
                   GL4A_IMG_TEX_UNITS;
    c->max_combined_texture_units -= reserved;
    c->ssbo_tbo_unit_base = c->max_combined_texture_units;
    c->indirect_tbo_unit = c->ssbo_tbo_unit_base + (c->ssbo_texel_buffers ? GL4A_SSBO_TBO_UNITS : 0);
    c->img_tex_unit_base = c->indirect_tbo_unit + (c->texture_buffer ? 1 : 0);
    if (c->es_minor >= 1) {
        gl4a_es.glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &c->cs_max_invocations);
        for (int i = 0; i < 3; i++)
            gl4a_es.glGetIntegeri_v(GL_MAX_COMPUTE_WORK_GROUP_SIZE, i, &c->cs_max_size[i]);
        /* GL 4.3 requires 1024 invocations (1024 x 1024 x 64): larger groups are
         * run with several logical invocations per driver invocation */
        c->cs_coarsen = c->cs_max_invocations < 1024 && gl4a_env_bool("GL4ALL_SPLIT_WORK_GROUPS", true);
    }
    if (c->max_vertex_attribs > GL4A_MAX_VERTEX_ATTRIBS)
        c->max_vertex_attribs = GL4A_MAX_VERTEX_ATTRIBS;

    /* Desktop version ladder: each step requires the ES features it cannot emulate. */
    int ver = 30;
    if (c->texture_buffer)
        ver = 31;
    if (ver == 31 && c->geometry_shader && c->base_vertex && es31)
        ver = 33; /* 3.2 + 3.3 additions are emulated or core in ES 3.1 */
    if (ver == 33 && c->tessellation_shader && c->cube_map_array && c->gpu_shader5 &&
        c->sample_shading && c->shader_io_blocks)
        ver = 45; /* 4.0 - 4.5 additions are core in ES 3.1 or emulated */
    const char *force = gl4a_getenv("GL4ALL_GL_VERSION");
    if (force) {
        int fm = 0, fn = 0;
        if (sscanf(force, "%d.%d", &fm, &fn) == 2 && fm * 10 + fn <= 45 && fm >= 3)
            ver = fm * 10 + fn;
    }
    c->gl_major = ver / 10;
    c->gl_minor = ver % 10;
    c->glsl_version = ver >= 33 ? ver * 10 : ver == 32 ? 150 : ver == 31 ? 140 : 130;
    c->essl_version = es32 ? 320 : es31 ? 310 : 300;
    snprintf(c->version_string, sizeof(c->version_string), "%d.%d%s GL4ALL %s", c->gl_major,
             c->gl_minor, ver >= 32 ? " (Core Profile)" : "", GL4ALL_VERSION);
    snprintf(c->compat_version_string, sizeof(c->compat_version_string), "%d.%d%s GL4ALL %s",
             c->gl_major, c->gl_minor, ver >= 32 ? " (Compatibility Profile)" : "",
             GL4ALL_VERSION);
    snprintf(c->glsl_version_string, sizeof(c->glsl_version_string), "%d.%02d GL4ALL",
             c->glsl_version / 100, c->glsl_version % 100);
    snprintf(c->renderer, sizeof(c->renderer), "GL4ALL on %s (%s)", c->es_renderer,
             c->es_version);
    build_extension_list();
}

/* ------------------------------------------------------------ glGetString */

const GLubyte *GL4A_APIENTRY glGetString(GLenum name)
{
    GET_CTX(NULL);
    switch (name) {
    case GL_VENDOR:
        return (const GLubyte *)"GL4ALL";
    case GL_RENDERER:
        return (const GLubyte *)gl4a_caps.renderer;
    case GL_VERSION:
        return (const GLubyte *)(ctx->compat ? gl4a_caps.compat_version_string
                                             : gl4a_caps.version_string);
    case GL_SHADING_LANGUAGE_VERSION:
        return (const GLubyte *)gl4a_caps.glsl_version_string;
    case GL_EXTENSIONS:
        /* Not valid in a core profile, but many loaders still ask; be lenient
         * unless the context is forward-compatible. */
        if (ctx->forward_compatible) {
            gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetString(GL_EXTENSIONS) in core profile");
            return NULL;
        }
        return (const GLubyte *)(ctx->compat ? gl4a_caps.compat_extensions_string
                                             : gl4a_caps.extensions_string);
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetString(%s)", gl4a_enum_str(name));
    return NULL;
}

static const char *const glsl_versions[] = { "430 core", "420 core", "410 core", "400 core",
                                             "330 core", "150 core", "140", "130", "120",
                                             "110", "100", "300 es", "310 es", "320 es", "" };

static int num_glsl_versions(void)
{
    int n = 0;
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(glsl_versions); i++)
        if (atoi(glsl_versions[i]) <= gl4a_caps.glsl_version || strstr(glsl_versions[i], "es") ||
            !glsl_versions[i][0])
            n++;
    return n;
}

const GLubyte *GL4A_APIENTRY glGetStringi(GLenum name, GLuint index)
{
    GET_CTX(NULL);
    if (name == GL_EXTENSIONS) {
        if (index >= (GLuint)(ctx->compat ? gl4a_caps.num_compat_extensions
                                           : gl4a_caps.num_extensions)) {
            gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetStringi index %u", index);
            return NULL;
        }
        return (const GLubyte *)gl4a_caps.extensions[index];
    }
    if (name == GL_SHADING_LANGUAGE_VERSION) {
        int n = 0;
        for (unsigned i = 0; i < GL4A_ARRAY_SIZE(glsl_versions); i++) {
            if (!(atoi(glsl_versions[i]) <= gl4a_caps.glsl_version ||
                  strstr(glsl_versions[i], "es") || !glsl_versions[i][0]))
                continue;
            if ((GLuint)n++ == index)
                return (const GLubyte *)glsl_versions[i];
        }
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetStringi index %u", index);
        return NULL;
    }
    gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetStringi(%s)", gl4a_enum_str(name));
    return NULL;
}

/* ------------------------------------------------------------ glGet* */

enum vtype { V_INT, V_BOOL, V_FLOAT, V_NORM /* float in [0,1] mapped to int range */ };
struct value {
    int n;
    enum vtype type;
    double d[16];
};

static void set_i(struct value *v, int n, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    v->n = n;
    v->type = V_INT;
    for (int i = 0; i < n; i++)
        v->d[i] = __builtin_va_arg(ap, GLint64);
    __builtin_va_end(ap);
}
#define SET_I1(v, x) set_i(v, 1, (GLint64)(x))
#define SET_B1(v, x) (SET_I1(v, (x) ? 1 : 0), (v)->type = V_BOOL)

/* Desktop default-framebuffer draw buffer value for queries. */
static GLenum default_buffer_name(GLenum b)
{
    return b;
}

static GLuint tex_binding(struct gl4a_context *ctx, int slot)
{
    return ctx->tex_bindings[ctx->active_unit][slot];
}

/* Returns true if pname is handled by GL4ALL (value filled in v). */
static bool get_special(struct gl4a_context *ctx, GLenum pname, struct value *v)
{
    const struct gl4a_caps *c = &gl4a_caps;
    if (GL4A_UNLIKELY(ctx->compat)) {
        int n = 0, type = 0;
        if (gl4a_compat_get(ctx, pname, v->d, &n, &type)) {
            v->n = n;
            v->type = (enum vtype)type;
            return true;
        }
    }
    switch (pname) {
    case GL_MAJOR_VERSION: SET_I1(v, c->gl_major); return true;
    case GL_MINOR_VERSION: SET_I1(v, c->gl_minor); return true;
    case GL_NUM_EXTENSIONS:
        SET_I1(v, ctx->compat ? c->num_compat_extensions : c->num_extensions);
        return true;
    case GL_NUM_SHADING_LANGUAGE_VERSIONS: SET_I1(v, num_glsl_versions()); return true;
    case GL_CONTEXT_FLAGS: SET_I1(v, ctx->flags); return true;
    case GL_CONTEXT_PROFILE_MASK: SET_I1(v, ctx->profile_mask); return true;
    case GL_DRAW_FRAMEBUFFER_BINDING: SET_I1(v, ctx->app_draw_fbo); return true;
    case GL_READ_FRAMEBUFFER_BINDING: SET_I1(v, ctx->app_read_fbo); return true;
    case GL_DOUBLEBUFFER:
        SET_B1(v, ctx->draw_surface && ctx->draw_surface->double_buffered);
        return true;
    case GL_STEREO: SET_B1(v, 0); return true;
    case GL_DRAW_BUFFER:
    case GL_DRAW_BUFFER0:
        if (ctx->app_draw_fbo)
            return false;
        SET_I1(v, default_buffer_name(ctx->default_draw_buffers[0]));
        return true;
    case GL_READ_BUFFER:
        if (ctx->app_read_fbo)
            return false;
        SET_I1(v, ctx->default_read_buffer);
        return true;
    case GL_TEXTURE_BINDING_1D: SET_I1(v, tex_binding(ctx, GL4A_SLOT_1D)); return true;
    case GL_TEXTURE_BINDING_2D: SET_I1(v, tex_binding(ctx, GL4A_SLOT_2D)); return true;
    case GL_TEXTURE_BINDING_3D: SET_I1(v, tex_binding(ctx, GL4A_SLOT_3D)); return true;
    case GL_TEXTURE_BINDING_1D_ARRAY: SET_I1(v, tex_binding(ctx, GL4A_SLOT_1D_ARRAY)); return true;
    case GL_TEXTURE_BINDING_2D_ARRAY: SET_I1(v, tex_binding(ctx, GL4A_SLOT_2D_ARRAY)); return true;
    case GL_TEXTURE_BINDING_RECTANGLE: SET_I1(v, tex_binding(ctx, GL4A_SLOT_RECT)); return true;
    case GL_TEXTURE_BINDING_CUBE_MAP: SET_I1(v, tex_binding(ctx, GL4A_SLOT_CUBE)); return true;
    case GL_TEXTURE_BINDING_CUBE_MAP_ARRAY:
        SET_I1(v, tex_binding(ctx, GL4A_SLOT_CUBE_ARRAY));
        return true;
    case GL_TEXTURE_BINDING_BUFFER: SET_I1(v, tex_binding(ctx, GL4A_SLOT_BUFFER)); return true;
    case GL_TEXTURE_BINDING_2D_MULTISAMPLE: SET_I1(v, tex_binding(ctx, GL4A_SLOT_2D_MS)); return true;
    case GL_TEXTURE_BINDING_2D_MULTISAMPLE_ARRAY:
        SET_I1(v, tex_binding(ctx, GL4A_SLOT_2D_MS_ARRAY));
        return true;
    case GL_PRIMITIVE_RESTART: SET_B1(v, ctx->primitive_restart); return true;
    case GL_PRIMITIVE_RESTART_FIXED_INDEX: SET_B1(v, ctx->primitive_restart_fixed); return true;
    case GL_PRIMITIVE_RESTART_INDEX: SET_I1(v, ctx->primitive_restart_index); return true;
    case GL_POLYGON_MODE: set_i(v, 2, (GLint64)ctx->polygon_mode, (GLint64)ctx->polygon_mode); return true;
    case GL_PROVOKING_VERTEX: SET_I1(v, ctx->provoking_vertex); return true;
    case GL_CLIP_ORIGIN: SET_I1(v, ctx->clip_origin); return true;
    case GL_CLIP_DEPTH_MODE: SET_I1(v, ctx->clip_depth); return true;
    case GL_FRONT_FACE: SET_I1(v, ctx->front_face); return true;
    case GL_LOGIC_OP_MODE: SET_I1(v, ctx->logic_op); return true;
    case GL_COLOR_LOGIC_OP: SET_B1(v, ctx->color_logic_op); return true;
    case GL_DEPTH_CLAMP: SET_B1(v, ctx->depth_clamp); return true;
    case GL_PROGRAM_POINT_SIZE: SET_B1(v, ctx->program_point_size); return true;
    case GL_POINT_SIZE: v->n = 1; v->type = V_FLOAT; v->d[0] = ctx->point_size; return true;
    case GL_LINE_SMOOTH: SET_B1(v, ctx->line_smooth); return true;
    case GL_POLYGON_SMOOTH: SET_B1(v, ctx->polygon_smooth); return true;
    case GL_MULTISAMPLE: SET_B1(v, ctx->multisample); return true;
    case GL_FRAMEBUFFER_SRGB: SET_B1(v, ctx->framebuffer_srgb); return true;
    case GL_TEXTURE_CUBE_MAP_SEAMLESS: SET_B1(v, 1); return true;
    case GL_SAMPLE_ALPHA_TO_ONE: SET_B1(v, ctx->sample_alpha_to_one); return true;
    case GL_POLYGON_OFFSET_LINE: SET_B1(v, ctx->polygon_offset_line); return true;
    case GL_POLYGON_OFFSET_POINT: SET_B1(v, ctx->polygon_offset_point); return true;
    case GL_CLAMP_READ_COLOR: SET_I1(v, ctx->clamp_read_color); return true;
    case GL_DEPTH_RANGE:
        v->n = 2; v->type = V_NORM; v->d[0] = ctx->depth_range[0]; v->d[1] = ctx->depth_range[1];
        return true;
    case GL_VIEWPORT:
        v->n = 4; v->type = V_FLOAT;
        for (int i = 0; i < 4; i++)
            v->d[i] = ctx->viewports[0][i];
        return true;
    case GL_SCISSOR_BOX:
        set_i(v, 4, (GLint64)ctx->scissors[0][0], (GLint64)ctx->scissors[0][1],
              (GLint64)ctx->scissors[0][2], (GLint64)ctx->scissors[0][3]);
        return true;
    case GL_SCISSOR_TEST: SET_B1(v, ctx->scissor_mask & 1); return true;
    case GL_DEPTH_CLEAR_VALUE:
        v->n = 1; v->type = V_NORM; v->d[0] = ctx->clear_depth;
        return true;
    case GL_PACK_SWAP_BYTES: SET_B1(v, ctx->pack.swap_bytes); return true;
    case GL_PACK_LSB_FIRST: SET_B1(v, ctx->pack.lsb_first); return true;
    case GL_PACK_IMAGE_HEIGHT: SET_I1(v, ctx->pack.image_height); return true;
    case GL_PACK_SKIP_IMAGES: SET_I1(v, ctx->pack.skip_images); return true;
    case GL_UNPACK_SWAP_BYTES: SET_B1(v, ctx->unpack.swap_bytes); return true;
    case GL_UNPACK_LSB_FIRST: SET_B1(v, ctx->unpack.lsb_first); return true;
    case GL_UNPACK_COMPRESSED_BLOCK_WIDTH: SET_I1(v, ctx->unpack.block_w); return true;
    case GL_UNPACK_COMPRESSED_BLOCK_HEIGHT: SET_I1(v, ctx->unpack.block_h); return true;
    case GL_UNPACK_COMPRESSED_BLOCK_DEPTH: SET_I1(v, ctx->unpack.block_d); return true;
    case GL_UNPACK_COMPRESSED_BLOCK_SIZE: SET_I1(v, ctx->unpack.block_size); return true;
    case GL_PACK_COMPRESSED_BLOCK_WIDTH: SET_I1(v, ctx->pack.block_w); return true;
    case GL_PACK_COMPRESSED_BLOCK_HEIGHT: SET_I1(v, ctx->pack.block_h); return true;
    case GL_PACK_COMPRESSED_BLOCK_DEPTH: SET_I1(v, ctx->pack.block_d); return true;
    case GL_PACK_COMPRESSED_BLOCK_SIZE: SET_I1(v, ctx->pack.block_size); return true;
    case GL_POINT_FADE_THRESHOLD_SIZE: v->n = 1; v->type = V_FLOAT; v->d[0] = 1.0; return true;
    case GL_POINT_SPRITE_COORD_ORIGIN: SET_I1(v, GL_UPPER_LEFT); return true;
    case GL_POINT_SIZE_RANGE:
    case GL_SMOOTH_LINE_WIDTH_RANGE: {
        GLfloat r[2] = { 1, 1 };
        gl4a_es.glGetFloatv(pname == GL_POINT_SIZE_RANGE ? GL4A_ES_ALIASED_POINT_SIZE_RANGE
                                                         : GL_ALIASED_LINE_WIDTH_RANGE, r);
        v->n = 2; v->type = V_FLOAT; v->d[0] = r[0]; v->d[1] = r[1];
        return true;
    }
    case GL_POINT_SIZE_GRANULARITY:
    case GL_SMOOTH_LINE_WIDTH_GRANULARITY:
        v->n = 1; v->type = V_FLOAT; v->d[0] = 0.125; return true;
    case GL_MAX_CLIP_DISTANCES: SET_I1(v, 8); return true;
    case GL_MAX_CULL_DISTANCES: SET_I1(v, 8); return true;
    case GL_MAX_COMBINED_CLIP_AND_CULL_DISTANCES: SET_I1(v, 8); return true;
    case GL_MAX_DUAL_SOURCE_DRAW_BUFFERS: SET_I1(v, c->shader_framebuffer_fetch ? 1 : 0); return true;
    case GL_BLEND_SRC_RGB: case GL_BLEND_SRC: SET_I1(v, ctx->blend_src_rgb); return true;
    case GL_BLEND_DST_RGB: case GL_BLEND_DST: SET_I1(v, ctx->blend_dst_rgb); return true;
    case GL_BLEND_SRC_ALPHA: SET_I1(v, ctx->blend_src_a); return true;
    case GL_BLEND_DST_ALPHA: SET_I1(v, ctx->blend_dst_a); return true;
    case GL_BLEND: SET_B1(v, ctx->blend_enabled); return true;
    case GL_MAX_RECTANGLE_TEXTURE_SIZE:
    case GL_MAX_TEXTURE_SIZE: SET_I1(v, c->max_texture_size); return true;
    case GL_MAX_3D_TEXTURE_SIZE: SET_I1(v, c->max_3d_texture_size); return true;
    case GL_MAX_CUBE_MAP_TEXTURE_SIZE: SET_I1(v, c->max_cube_texture_size); return true;
    case GL_MAX_RENDERBUFFER_SIZE: SET_I1(v, c->max_renderbuffer_size); return true;
    case GL_MAX_VERTEX_STREAMS: SET_I1(v, 1); return true;
    case GL_MAX_TRANSFORM_FEEDBACK_BUFFERS: { /* separate mode: one buffer per variable */
        GLint n = 0;
        gl4a_es.glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, &n);
        SET_I1(v, n < 4 ? n : 4);
        return true;
    }
    case GL_MAX_SUBROUTINES: SET_I1(v, 256); return true;
    case GL_MAX_SUBROUTINE_UNIFORM_LOCATIONS: SET_I1(v, 1024); return true;
    case GL_MAX_TEXTURE_LOD_BIAS: v->n = 1; v->type = V_FLOAT; v->d[0] = 15.0; return true;
    case GL_MIN_MAP_BUFFER_ALIGNMENT: SET_I1(v, 64); return true;
    case GL_TEXTURE_COMPRESSION_HINT: SET_I1(v, GL_DONT_CARE); return true;
    case GL_LINE_SMOOTH_HINT:
    case GL_POLYGON_SMOOTH_HINT: SET_I1(v, GL_DONT_CARE); return true;
    case GL_MAX_VIEWPORTS:
        if (c->viewport_array)
            return false;
        SET_I1(v, gl4a_viewports_emulated() ? GL4A_MAX_VIEWPORTS : 1);
        return true;
    case GL_VIEWPORT_SUBPIXEL_BITS: SET_I1(v, 0); return true;
    case GL_VIEWPORT_BOUNDS_RANGE:
        if (c->viewport_array)
            return false;
        v->n = 2; v->type = V_FLOAT;
        v->d[0] = -c->max_viewport_dims[0]; v->d[1] = c->max_viewport_dims[0];
        return true;
    case GL_LAYER_PROVOKING_VERTEX:
    case GL_VIEWPORT_INDEX_PROVOKING_VERTEX:
        SET_I1(v, GL_UNDEFINED_VERTEX); return true;
    case GL_TIMESTAMP:
        if (!c->timer_query) {
            set_i(v, 1, (GLint64)0);
            return true;
        }
        return false;
    case GL_MAX_COLOR_TEXTURE_SAMPLES:
    case GL_MAX_DEPTH_TEXTURE_SAMPLES:
    case GL_MAX_INTEGER_SAMPLES:
        if (c->es_minor >= 1)
            return false;
        SET_I1(v, 1);
        return true;
    case GL_MAX_VERTEX_ATTRIBS: SET_I1(v, c->max_vertex_attribs); return true;
    case GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS:
        if (!c->cs_coarsen)
            return false;
        SET_I1(v, 1024);
        return true;
    case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS: SET_I1(v, c->max_combined_texture_units); return true;
    case GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS:
    case GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS:
    case GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS:
    case GL_MAX_GEOMETRY_SHADER_STORAGE_BLOCKS: {
        int i = pname == GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS ? 0
                : pname == GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS ? 1
                : pname == GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS ? 2 : 3;
        if (c->es_stage_ssbo[i] || !c->ssbo_texel_buffers)
            return false;
        SET_I1(v, GL4A_SSBO_TBO_UNITS); /* read-only, emulated with texel buffers */
        return true;
    }
    case GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT:
        SET_I1(v, c->ssbo_texel_buffers ? GL4A_MAX(c->ssbo_offset_alignment, c->tbo_offset_alignment)
                                        : c->ssbo_offset_alignment);
        return true;
    case GL_ACTIVE_TEXTURE: SET_I1(v, GL_TEXTURE0 + ctx->active_unit); return true;
    case GL_CURRENT_PROGRAM: SET_I1(v, ctx->current_program); return true;
    case GL_PRIMITIVE_RESTART_FOR_PATCHES_SUPPORTED: SET_B1(v, 0); return true;
    case GL_PIXEL_UNPACK_BUFFER_BINDING: SET_I1(v, ctx->pixel_unpack_buffer); return true;
    case GL_PIXEL_PACK_BUFFER_BINDING: SET_I1(v, ctx->pixel_pack_buffer); return true;
    default:
        if (pname >= GL_CLIP_DISTANCE0 && pname < GL_CLIP_DISTANCE0 + 8) {
            SET_B1(v, ctx->clip_distance_mask & (1u << (pname - GL_CLIP_DISTANCE0)));
            return true;
        }
        if (pname >= GL_DRAW_BUFFER1 && pname <= GL_DRAW_BUFFER15 && !ctx->app_draw_fbo) {
            int i = pname - GL_DRAW_BUFFER0;
            SET_I1(v, i < GL4A_MAX_DRAW_BUFFERS ? ctx->default_draw_buffers[i] : GL_NONE);
            return true;
        }
        return false;
    }
}

static GLint64 to_int(const struct value *v, int i)
{
    if (v->type == V_NORM) {
        double x = v->d[i] < 0 ? 0 : v->d[i] > 1 ? 1 : v->d[i];
        return (GLint64)llround(x * 2147483647.0);
    }
    if (v->type == V_FLOAT)
        return (GLint64)llround(v->d[i]);
    return (GLint64)v->d[i];
}

/* GL_COMPRESSED_TEXTURE_FORMATS: the driver's formats plus GL4ALL-decoded ones. */
static int compressed_formats(GLint *out)
{
    static const GLint ours[] = { 0x83F0, 0x83F1, 0x83F2, 0x83F3, 0x8C4C, 0x8C4D, 0x8C4E, 0x8C4F,
                                  GL_COMPRESSED_RED_RGTC1, GL_COMPRESSED_SIGNED_RED_RGTC1,
                                  GL_COMPRESSED_RG_RGTC2, GL_COMPRESSED_SIGNED_RG_RGTC2,
                                  GL_COMPRESSED_RGBA_BPTC_UNORM,
                                  GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM,
                                  GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT,
                                  GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT };
    GLint n_es = 0;
    gl4a_es.glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &n_es);
    GLint *es = calloc(n_es + 1, sizeof(GLint));
    gl4a_es.glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, es);
    int n = 0;
    for (GLint i = 0; i < n_es; i++) {
        if (out)
            out[n] = es[i];
        n++;
    }
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(ours); i++) {
        bool dup = false;
        for (GLint k = 0; k < n_es; k++)
            dup |= es[k] == ours[i];
        if (dup)
            continue;
        if (out)
            out[n] = ours[i];
        n++;
    }
    free(es);
    return n;
}

void GL4A_APIENTRY glGetIntegerv(GLenum pname, GLint *data)
{
    GET_CTX();
    if (pname == GL_NUM_COMPRESSED_TEXTURE_FORMATS) {
        *data = compressed_formats(NULL);
        return;
    }
    if (pname == GL_COMPRESSED_TEXTURE_FORMATS) {
        compressed_formats(data);
        return;
    }
    struct value v;
    if (get_special(ctx, pname, &v)) {
        for (int i = 0; i < v.n; i++)
            data[i] = (GLint)to_int(&v, i);
        return;
    }
    gl4a_es.glGetIntegerv(pname, data);
}

void GL4A_APIENTRY glGetInteger64v(GLenum pname, GLint64 *data)
{
    GET_CTX();
    struct value v;
    if (get_special(ctx, pname, &v)) {
        for (int i = 0; i < v.n; i++)
            data[i] = to_int(&v, i);
        return;
    }
    gl4a_es.glGetInteger64v(pname, data);
}

void GL4A_APIENTRY glGetBooleanv(GLenum pname, GLboolean *data)
{
    GET_CTX();
    struct value v;
    if (get_special(ctx, pname, &v)) {
        for (int i = 0; i < v.n; i++)
            data[i] = v.d[i] != 0.0;
        return;
    }
    gl4a_es.glGetBooleanv(pname, data);
}

void GL4A_APIENTRY glGetFloatv(GLenum pname, GLfloat *data)
{
    GET_CTX();
    struct value v;
    if (get_special(ctx, pname, &v)) {
        for (int i = 0; i < v.n; i++)
            data[i] = (GLfloat)v.d[i];
        return;
    }
    gl4a_es.glGetFloatv(pname, data);
}

void GL4A_APIENTRY glGetDoublev(GLenum pname, GLdouble *data)
{
    GET_CTX();
    struct value v;
    if (get_special(ctx, pname, &v)) {
        for (int i = 0; i < v.n; i++)
            data[i] = v.d[i];
        return;
    }
    GLfloat f[16];
    for (int i = 0; i < 16; i++)
        f[i] = NAN;
    gl4a_es.glGetFloatv(pname, f);
    for (int i = 0; i < 16 && !isnan(f[i]); i++)
        data[i] = f[i];
}

/* Indexed viewport state is tracked by GL4ALL (viewport.c). Returns the number
 * of values, 0 if target is not viewport state, -1 for a bad index. */
static int indexed_viewport(struct gl4a_context *ctx, GLenum target, GLuint index, double *out)
{
    switch (target) {
    case GL_VIEWPORT: case GL_SCISSOR_BOX: case GL_DEPTH_RANGE: case GL_SCISSOR_TEST:
        break;
    case GL_MAX_COMPUTE_WORK_GROUP_SIZE:
        if (!gl4a_caps.cs_coarsen || index > 2)
            return 0;
        out[0] = index == 2 ? (gl4a_caps.cs_max_size[2] > 64 ? gl4a_caps.cs_max_size[2] : 64)
                            : (gl4a_caps.cs_max_size[index] > 1024 ? gl4a_caps.cs_max_size[index] : 1024);
        return 1;
    case GL_IMAGE_BINDING_NAME: case GL_IMAGE_BINDING_LEVEL: case GL_IMAGE_BINDING_LAYERED:
    case GL_IMAGE_BINDING_LAYER: case GL_IMAGE_BINDING_ACCESS: case GL_IMAGE_BINDING_FORMAT: {
        /* image units are tracked too: the driver may use another format */
        if (index >= GL4A_MAX_IMAGE_UNITS)
            return 0;
        const struct gl4a_image_unit *u = &ctx->image_units[index];
        out[0] = target == GL_IMAGE_BINDING_NAME ? u->texture
                 : target == GL_IMAGE_BINDING_LEVEL ? u->level
                 : target == GL_IMAGE_BINDING_LAYERED ? u->layered
                 : target == GL_IMAGE_BINDING_LAYER ? u->layer
                 : target == GL_IMAGE_BINDING_ACCESS ? (u->access ? u->access : GL_READ_ONLY)
                 : (u->format ? u->format : GL_R8);
        return 1;
    }
    default:
        return 0;
    }
    GLuint max = gl4a_caps.viewport_array || gl4a_viewports_emulated() ? GL4A_MAX_VIEWPORTS : 1;
    if (index >= max) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "%s index %u", gl4a_enum_str(target), index);
        return -1;
    }
    switch (target) {
    case GL_VIEWPORT:
        for (int i = 0; i < 4; i++)
            out[i] = ctx->viewports[index][i];
        return 4;
    case GL_SCISSOR_BOX:
        for (int i = 0; i < 4; i++)
            out[i] = ctx->scissors[index][i];
        return 4;
    case GL_DEPTH_RANGE:
        out[0] = ctx->depth_ranges[index][0];
        out[1] = ctx->depth_ranges[index][1];
        return 2;
    default:
        out[0] = (ctx->scissor_mask >> index) & 1;
        return 1;
    }
}

void GL4A_APIENTRY glGetIntegeri_v(GLenum target, GLuint index, GLint *data)
{
    GET_CTX();
    double d[4];
    int n = indexed_viewport(ctx, target, index, d);
    for (int i = 0; i < n; i++)
        data[i] = target == GL_DEPTH_RANGE ? (GLint)(d[i] * 2147483647.0) : (GLint)lround(d[i]);
    if (n == 0)
        gl4a_es.glGetIntegeri_v(target, index, data);
}

void GL4A_APIENTRY glGetFloati_v(GLenum target, GLuint index, GLfloat *data)
{
    GET_CTX();
    double d[4];
    int n = indexed_viewport(ctx, target, index, d);
    for (int i = 0; i < n; i++)
        data[i] = (GLfloat)d[i];
    if (n != 0)
        return;
    if (gl4a_es.glGetFloati_vOES)
        gl4a_es.glGetFloati_vOES(target, index, data);
    else if (gl4a_es.glGetFloati_vNV)
        gl4a_es.glGetFloati_vNV(target, index, data);
    else
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetFloati_v(%s)", gl4a_enum_str(target));
}

void GL4A_APIENTRY glGetDoublei_v(GLenum target, GLuint index, GLdouble *data)
{
    GET_CTX();
    double d[4];
    int n = indexed_viewport(ctx, target, index, d);
    for (int i = 0; i < n; i++)
        data[i] = d[i];
    if (n != 0)
        return;
    GLfloat f[4] = { 0 };
    glGetFloati_v(target, index, f);
    for (int i = 0; i < 4; i++)
        data[i] = f[i];
}

void GL4A_APIENTRY glGetBooleani_v(GLenum target, GLuint index, GLboolean *data)
{
    GET_CTX();
    double d[4];
    int n = indexed_viewport(ctx, target, index, d);
    for (int i = 0; i < n; i++)
        data[i] = d[i] != 0.0;
    if (n == 0)
        gl4a_es.glGetBooleani_v(target, index, data);
}

void GL4A_APIENTRY glGetInteger64i_v(GLenum target, GLuint index, GLint64 *data)
{
    GET_CTX();
    double d[4];
    int n = indexed_viewport(ctx, target, index, d);
    for (int i = 0; i < n; i++)
        data[i] = target == GL_DEPTH_RANGE ? (GLint64)(d[i] * 2147483647.0) : llround(d[i]);
    if (n == 0)
        gl4a_es.glGetInteger64i_v(target, index, data);
}
