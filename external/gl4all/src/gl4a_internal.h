/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL internal interfaces shared by all translation modules. */
#pragma once

#include "gl4a_gltypes.h"
#include "gl4a_es_table.h"
#include "gl4a_compat_enums.h"

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GL4A_LIKELY(x) __builtin_expect(!!(x), 1)
#define GL4A_UNLIKELY(x) __builtin_expect(!!(x), 0)
#define GL4A_ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define GL4A_MIN(a, b) ((a) < (b) ? (a) : (b))
#define GL4A_MAX(a, b) ((a) > (b) ? (a) : (b))

struct gl4a_context;
struct gl4a_compat;

#define GL4A_MAX_VIEWPORTS 16

/* ------------------------------------------------------------------ logging */
enum { GL4A_LOG_ERROR, GL4A_LOG_WARN, GL4A_LOG_INFO, GL4A_LOG_DEBUG, GL4A_LOG_TRACE };
extern int gl4a_log_level;
void gl4a_log(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define GL4A_ERROR(...) gl4a_log(GL4A_LOG_ERROR, __VA_ARGS__)
#define GL4A_WARN(...) gl4a_log(GL4A_LOG_WARN, __VA_ARGS__)
#define GL4A_INFO(...) gl4a_log(GL4A_LOG_INFO, __VA_ARGS__)
#define GL4A_DEBUG(...) \
    do { if (GL4A_UNLIKELY(gl4a_log_level >= GL4A_LOG_DEBUG)) gl4a_log(GL4A_LOG_DEBUG, __VA_ARGS__); } while (0)
#define GL4A_TRACE(...) \
    do { if (GL4A_UNLIKELY(gl4a_log_level >= GL4A_LOG_TRACE)) gl4a_log(GL4A_LOG_TRACE, __VA_ARGS__); } while (0)
/* Logs a message only the first time a given call site is reached. */
#define GL4A_WARN_ONCE(...) \
    do { static int warned_; if (!warned_) { warned_ = 1; GL4A_WARN(__VA_ARGS__); } } while (0)
const char *gl4a_enum_name(unsigned value);
const char *gl4a_enum_str(GLenum e); /* never NULL; uses a small rotating buffer */
const char *gl4a_getenv(const char *name);
bool gl4a_env_bool(const char *name, bool def);
int gl4a_default_swap_interval(void);
int gl4a_app_swap_interval(int requested);

/* --------------------------------------------------------- integer hash map */
struct gl4a_map {
    uint32_t *keys;
    void **vals;
    uint32_t cap, count;
};
void *gl4a_map_get(const struct gl4a_map *m, uint32_t key);
void gl4a_map_put(struct gl4a_map *m, uint32_t key, void *val);
void *gl4a_map_remove(struct gl4a_map *m, uint32_t key);
void gl4a_map_free(struct gl4a_map *m);
#define GL4A_MAP_FOREACH(m, k, v)                                               \
    for (uint32_t it_ = 0; it_ < (m)->cap; it_++)                               \
        if ((m)->keys[it_] != 0 && ((k) = (m)->keys[it_], (v) = (m)->vals[it_], 1))

/* --------------------------------------------------------- driver backend */
struct gl4a_caps {
    int es_major, es_minor;
    int gl_major, gl_minor;       /* reported desktop version */
    int glsl_version;             /* reported desktop GLSL version (e.g. 430) */
    int essl_version;             /* target ES shading language version (310/320) */
    const char *es_renderer, *es_vendor, *es_version;
    char renderer[256];
    char version_string[128];
    char compat_version_string[128];
    char glsl_version_string[64];

    /* driver ES extensions/features we depend on */
    bool geometry_shader, tessellation_shader, texture_buffer, cube_map_array;
    bool texture_border_clamp, draw_buffers_indexed, copy_image, buffer_storage;
    bool sample_shading, shader_io_blocks, gpu_shader5, base_vertex, base_instance;
    bool clip_cull_distance, depth_clamp, polygon_mode, clip_control, texture_view;
    bool viewport_array, multi_draw_indirect, polygon_offset_clamp, texture_norm16;
    bool texture_format_bgra, read_format_bgra, color_buffer_float, color_buffer_half_float;
    bool float_blend, texture_float_linear, anisotropic, timer_query, srgb_write_control;
    bool r16f_as_r32f;  /* R16F textures stored as R32F so storage images can use them */
    bool r16f_as_rgba16f; /* otherwise as RGBA16F (R32F not filterable/blendable) */
    bool s3tc, rgtc, bptc, ms_2d_array, khr_debug, robustness, shader_framebuffer_fetch;
    bool astc_ldr, etc2; /* (etc2 is core ES3) */
    bool surfaceless;
    /* the driver keeps a CPU copy of index buffers (Mali Midgard) and misses GPU
     * writes to them, so GPU-built index buffers are re-specified before each write */
    bool index_writes_respecify;

    /* desktop extension strings advertised by GL4ALL */
    const char **extensions;
    int num_extensions;
    char *extensions_string;
    int num_compat_extensions;       /* compatibility contexts list more */
    char *compat_extensions_string;

    /* selected limits */
    GLint max_texture_size, max_samples, max_vertex_attribs, max_draw_buffers;
    GLint max_color_attachments, max_texture_units, max_combined_texture_units;
    GLint max_viewport_dims[2];
    /* storage blocks in vertex/tess/geometry stages via texel buffers (program.c) */
    GLint es_stage_ssbo[4];       /* driver limits: VS, TCS, TES, GS */
    bool ssbo_texel_buffers;
    GLint ssbo_tbo_unit_base;     /* first of GL4A_RESERVED_UNITS reserved texture units */
    GLint indirect_tbo_unit;      /* reserved unit for the indirect-buffer view */
    GLint img_tex_unit_base;      /* GL4A_IMG_TEX_UNITS reserved units (image reads) */
    GLint cs_max_invocations, cs_max_size[3]; /* driver compute work group limits */
    GLint max_3d_texture_size, max_cube_texture_size, max_renderbuffer_size; /* powers of two */
    bool cs_coarsen;              /* larger work groups are split (coarsen.cpp) */
    bool indirect_base_instance;  /* driver honours baseInstance of indirect commands */
    bool indirect_instance_bias;  /* ... and adds it to gl_InstanceID (Mali) */
    int indirect_base_instance_probed;
    GLint tbo_offset_alignment, ssbo_offset_alignment;
};
#define GL4A_SSBO_TBO_UNITS 12
#define GL4A_MAX_SSBO_BINDINGS 96
#define GL4A_MAX_IMAGE_UNITS 32
#define GL4A_IMAGE_SRC_STALE 255
#define GL4A_IMG_TEX_UNITS 4 /* reserved units for reads of write-only-in-ES images */
#define GL4A_SSBO_TBO_MAX_BYTES (65536 * 16) /* GL_MAX_TEXTURE_BUFFER_SIZE minimum, RGBA32UI */
#define GL4A_INDIRECT_TBO_MAX_BYTES (65536 * 4) /* R32I: one word per texel */
extern struct gl4a_caps gl4a_caps;

/* Process-wide driver state. All GL4ALL contexts share one ES share group so
 * that default-framebuffer storage and objects are visible from any context. */
struct gl4a_driver {
    void *egl_lib, *gles_lib;
    void *display;   /* EGLDisplay */
    void *config;    /* EGLConfig used for all ES contexts */
    void *root_ctx;  /* EGLContext: share-group root, never current for apps */
    void *root_surf; /* 1x1 pbuffer for when surfaceless is unavailable */
    bool window_config; /* config also supports window surfaces (Android windows) */
    int es_major, es_minor;
    bool initialized, failed;
    bool exiting; /* process exit in progress: driver calls are disabled */
    pthread_mutex_t lock;
};
extern struct gl4a_driver gl4a_drv;
/* An entry point of the ES driver (NULL if it has none). */
void *gl4a_driver_proc(const char *name);

bool gl4a_driver_init(void);
bool gl4a_has_es_ext(const char *name);
/* EGL entry points of the system driver (resolved at init). */
struct gl4a_egl_fns {
    void *(*GetDisplay)(void *);
    unsigned (*Initialize)(void *, int *, int *);
    unsigned (*ChooseConfig)(void *, const int *, void **, int, int *);
    unsigned (*GetConfigAttrib)(void *, void *, int, int *);
    unsigned (*BindAPI)(unsigned);
    void *(*CreateContext)(void *, void *, void *, const int *);
    unsigned (*DestroyContext)(void *, void *);
    void *(*CreatePbufferSurface)(void *, void *, const int *);
    unsigned (*DestroySurface)(void *, void *);
    unsigned (*MakeCurrent)(void *, void *, void *, void *);
    void *(*GetCurrentContext)(void);
    int (*GetError)(void);
    const char *(*QueryString)(void *, int);
    void *(*GetProcAddress)(const char *);
    unsigned (*ReleaseThread)(void);
    void *(*CreateImageKHR)(void *, void *, unsigned, void *, const int *);
    unsigned (*DestroyImageKHR)(void *, void *);
    void *(*CreateSyncKHR)(void *, unsigned, const int *);
    unsigned (*DestroySyncKHR)(void *, void *);
    int (*ClientWaitSyncKHR)(void *, void *, int, uint64_t);
    /* window surfaces (gl4allCreateWindowSurface on Android) */
    void *(*CreateWindowSurface)(void *, void *, void *, const int *);
    unsigned (*SwapBuffers)(void *, void *);
    unsigned (*SwapInterval)(void *, int);
    unsigned (*QuerySurface)(void *, void *, int, int *);
};
extern struct gl4a_egl_fns gl4a_egl;

/* ------------------------------------------------------------- surfaces */
/* A surface is GL4ALL's implementation of a default framebuffer: driver
 * renderbuffers/textures that every context renders into through a private FBO. */
struct gl4a_surface {
    int width, height, samples;
    bool has_depth, has_stencil, has_alpha, double_buffered, srgb;
    GLuint color;            /* texture (samples == 0) or renderbuffer */
    GLuint depth_stencil;    /* renderbuffer, 0 if none */
    unsigned generation;     /* bumped whenever storage is reallocated */
    bool storage_valid;
    int refcount;
    bool front_dirty;        /* single-buffered or front rendering pending present */
    void *user;              /* window-system binding private data */
    void (*present)(struct gl4a_surface *s, struct gl4a_context *ctx);
    void (*destroy_user)(struct gl4a_surface *s);
    /* fences of the last frames, bounding how far the app runs ahead of the GPU */
    GLsync frame_fences[16];
    unsigned frame_idx;
};

/* Called at every swap: waits until the GPU has finished the frame from
 * GL4ALL_MAX_FRAMES_IN_FLIGHT (default 3) swaps ago, like a swapchain does, so
 * uncapped rendering measures real GPU throughput instead of queuing work. */
void gl4a_surface_throttle(struct gl4a_surface *s);

struct gl4a_surface *gl4a_surface_create(int w, int h, int samples, bool alpha, bool depth,
                                         bool stencil, bool double_buffered);
void gl4a_surface_resize(struct gl4a_surface *s, int w, int h);
void gl4a_surface_ref(struct gl4a_surface *s);
void gl4a_surface_unref(struct gl4a_surface *s);
/* Reads the surface color buffer (top-down rows, BGRA or RGBA bytes) into dst.
 * Must be called with a context current. Returns false on failure. */
bool gl4a_surface_read(struct gl4a_context *ctx, struct gl4a_surface *s, void *dst,
                       int stride, bool bgra, bool top_down);
bool gl4a_surface_blit_to_texture(struct gl4a_context *ctx, struct gl4a_surface *s, GLuint tex);
bool gl4a_surface_read_to_buffer(struct gl4a_context *ctx, struct gl4a_surface *s, GLuint pbo,
                                 int stride, bool bgra);

/* ------------------------------------------------------------- objects */
enum gl4a_tex_kind { GL4A_TEX_NATIVE, GL4A_TEX_1D_AS_2D, GL4A_TEX_1D_ARRAY_AS_2D_ARRAY,
                     GL4A_TEX_RECT_AS_2D };

struct gl4a_format_info;
struct gl4a_texture {
    GLuint name;
    GLenum target;        /* desktop target, 0 until first bind */
    GLenum es_target;     /* target used with the driver */
    enum gl4a_tex_kind kind;
    bool immutable;
    GLint immutable_levels;
    /* Mutable for the application, immutable in the driver: ES images require it. */
    bool es_immutable;
    GLint es_levels;
    GLenum internalformat;           /* app-visible internal format of level 0 */
    const struct gl4a_format_info *fmt; /* mapping used for uploads */
    GLint width, height, depth;      /* level 0 (desktop dimensions) */
    GLint samples;                   /* multisample textures */
    GLint base_level, max_level;
    GLuint buffer;                   /* texture buffer object */
    GLfloat lod_bias;
    bool legacy_swizzle;             /* GL4ALL set the driver swizzle (texture.c) */
    bool is_view;
    GLenum view_min_level, view_num_levels, view_min_layer, view_num_layers;
};

struct gl4a_buffer {
    GLuint name;
    GLsizeiptr size;
    GLenum usage;
    GLbitfield storage_flags;
    bool immutable;
    bool mapped;
    bool map_write;     /* current mapping has GL_MAP_WRITE_BIT */
    GLbitfield map_access;
    GLintptr map_offset;
    GLsizeiptr map_length;
    void *map_ptr;
    void *shadow_map;   /* client memory used for emulated maps (e.g. GL_READ_WRITE on ES) */
    unsigned write_gen; /* bumped by CPU-side writes (gl4a_buffer_written) */
    /* CPU copy of a dynamic buffer's contents (see buffer.c): partial updates of a
     * buffer that draws use re-upload the whole copy instead of stalling the driver */
    uint8_t *shadow;
    bool shadow_ok;        /* shadow matches the buffer (no GPU write since) */
    bool no_shadow;        /* the GPU may write it behind our back: never shadow */
    bool shadow_mapped;    /* current mapping points into the shadow */
    unsigned shadow_epoch; /* gl4a_shadow_epoch when the shadow was last valid */
    unsigned use_mark;     /* gl4a_draw_count at the last storage update */
    GLbitfield map_flags;  /* glMapBufferRange access bits of a shadow mapping */
    uint32_t sub_ns, respec_ns; /* measured cost of an in-use partial update each way */
    uint16_t upload_tick;       /* updates until the slower way is tried again */
    uint8_t retry_shift;        /* log2 of that interval (backs off while it stays slower) */
};
/* Bumped to invalidate every buffer shadow (image stores may write any buffer). */
extern unsigned gl4a_shadow_epoch;
/* The draw or dispatch about to run may write the buffers bound to storage block
 * bindings (and, with images, any buffer): their shadows become stale. */
void gl4a_buffer_note_gpu_writes(struct gl4a_context *ctx, bool storage, bool images);
/* the buffer is mapped through GL4ALL's CPU copy (the driver does not know) */
bool gl4a_buffer_shadow_mapped(GLuint name);

struct gl4a_shader;
struct gl4a_program;

/* Objects shared by every context (single process-wide share group). */
struct gl4a_shared {
    pthread_mutex_t lock;
    struct gl4a_map textures, buffers, shaders, programs;
};
extern struct gl4a_shared gl4a_objs;

struct gl4a_texture *gl4a_texture_get(GLuint name, bool create);
/* texture bound to a unit and binding slot, including default textures (name 0) */
struct gl4a_texture *gl4a_unit_texture(struct gl4a_context *ctx, GLuint unit, int slot);
struct gl4a_buffer *gl4a_buffer_get(GLuint name, bool create);
/* Attaches a buffer (or none) to the texture bound to GL_TEXTURE_BUFFER on the
 * active unit (size < 0: whole buffer) and remembers the attachment, so that
 * gl4a_buffer_written() can re-attach it. es_format is the driver format. */
void gl4a_tbo_attach(GLuint texture, GLenum es_format, GLuint buffer, GLintptr offset,
                     GLsizeiptr size);
void gl4a_tbo_forget(GLuint texture);
/* Call after a CPU-side write to a buffer's data store. */
void gl4a_buffer_written(GLuint buffer);
extern unsigned gl4a_draw_count; /* draw calls issued (GL4ALL_PROFILE) */
const char *gl4a_program_label(struct gl4a_context *ctx);
GLuint gl4a_program_name(struct gl4a_context *ctx);
/* GL4ALL_PROFILE_DRAWS=1: finishes the GPU at every draw and swap and charges
 * the elapsed time to the previous draw's program (serializes everything). */
void gl4a_profile_mark(struct gl4a_context *ctx, const char *next);
/* Image unit format the driver accepts for an application binding (GLSL ES has
 * fewer image formats; see spv_edit.cpp). */
GLenum gl4a_image_es_format(GLenum format, GLuint texture);
GLint gl4a_texture_levels(const struct gl4a_texture *t);
/* glGetTextureSubImage; w < 0 reads the whole level (all faces of a cube map). */
void gl4a_get_texture_sub_image(struct gl4a_context *ctx, GLuint texture, GLint level, GLint x,
                                GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum format,
                                GLenum type, GLsizei buf_size, void *pixels);

/* ------------------------------------------------------------- contexts */
#define GL4A_MAX_TEX_UNITS 96
#define GL4A_MAX_DRAW_BUFFERS 8
#define GL4A_MAX_VERTEX_ATTRIBS 32

enum gl4a_tex_slot {
    GL4A_SLOT_1D, GL4A_SLOT_2D, GL4A_SLOT_3D, GL4A_SLOT_1D_ARRAY, GL4A_SLOT_2D_ARRAY,
    GL4A_SLOT_RECT, GL4A_SLOT_CUBE, GL4A_SLOT_CUBE_ARRAY, GL4A_SLOT_BUFFER,
    GL4A_SLOT_2D_MS, GL4A_SLOT_2D_MS_ARRAY, GL4A_NUM_TEX_SLOTS
};

struct gl4a_surface_fbo {
    struct gl4a_surface *surface;
    unsigned generation;
    GLuint fbo;
};

struct gl4a_context {
    void *es_ctx;            /* EGLContext */
    void *es_surf;           /* pbuffer used when surfaceless is unavailable */
    int major, minor;        /* requested desktop version */
    GLint flags;             /* GL_CONTEXT_FLAGS */
    GLint profile_mask;      /* GL_CONTEXT_PROFILE_MASK */
    /* compatibility profile (src/compat), NULL in core contexts */
    struct gl4a_compat *compat;
    GLenum list_mode;        /* display list being compiled: GL_COMPILE[_AND_EXECUTE], or 0 */
    bool debug, forward_compatible, robust;

    GLenum error;            /* pending GL4ALL-generated error */
    bool ever_current;
    pthread_t thread;

    /* default framebuffer */
    struct gl4a_surface *draw_surface, *read_surface;
    struct gl4a_surface_fbo surf_fbos[4];
    GLuint draw_surface_fbo, read_surface_fbo;
    GLuint app_draw_fbo, app_read_fbo;          /* app-visible bindings */
    GLenum default_draw_buffers[GL4A_MAX_DRAW_BUFFERS];
    GLenum default_read_buffer;

    /* textures */
    GLuint active_unit;
    bool es_api; /* OpenGL ES context: commands go to the driver (es_profile.c) */
    GLuint tex_bindings[GL4A_MAX_TEX_UNITS][GL4A_NUM_TEX_SLOTS];

    /* buffers */
    GLuint array_buffer, element_array_buffer_cache, pixel_pack_buffer, pixel_unpack_buffer;
    GLuint copy_read_buffer, copy_write_buffer, draw_indirect_buffer, dispatch_indirect_buffer;
    GLuint uniform_buffer, shader_storage_buffer, transform_feedback_buffer;
    GLuint atomic_counter_buffer, texture_buffer, query_buffer;
    /* indexed storage buffer bindings (for texel-buffer emulated storage blocks) */
    struct gl4a_range { GLuint buffer; GLintptr offset; GLsizeiptr size; } ssbo[GL4A_MAX_SSBO_BINDINGS];
    GLuint ssbo_tex[GL4A_SSBO_TBO_UNITS];
    struct gl4a_image_unit {
        GLuint texture;
        GLint level, layer;
        GLboolean layered;
        GLenum access, format; /* as the application bound it */
        GLenum es_format;      /* format the driver unit currently uses */
    } image_units[GL4A_MAX_IMAGE_UNITS];
    /* what each driver unit holds: 0 the application unit of the same number,
     * n the application unit n - 1 (image uniform set by glUniform1i) */
    uint8_t image_src[GL4A_MAX_IMAGE_UNITS];
    GLuint img_tex[GL4A_IMG_TEX_UNITS]; /* textures bound to the reserved image-read units */
    GLuint img_sampler;                 /* nearest-filtering sampler for those units */
    GLuint indirect_tex;             /* R32I view of the indirect buffer (draw parameters) */
    GLuint zero_buffer;              /* 16 zero bytes behind otherwise empty buffer textures */
    struct gl4a_range indirect_tex_range;
    unsigned indirect_tex_gen; /* buffer write_gen when attached */
    GLint draw_id;                   /* index within the current multi-draw */
    struct gl4a_range ssbo_tex_range[GL4A_SSBO_TBO_UNITS];
    unsigned ssbo_tex_gen[GL4A_SSBO_TBO_UNITS]; /* buffer write_gen when attached */

    /* pixel store (desktop-only parameters tracked here, ES ones forwarded) */
    struct { GLint swap_bytes, lsb_first, row_length, image_height, skip_rows, skip_pixels,
             skip_images, alignment;
             GLint block_w, block_h, block_d, block_size; /* GL_*_COMPRESSED_BLOCK_* */
    } pack, unpack;

    /* blend state (tracked for shader-evaluated blending) */
    bool blend_enabled, es_blend_on;
    GLenum blend_src_rgb, blend_dst_rgb, blend_src_a, blend_dst_a, blend_eq_rgb, blend_eq_a;
    GLfloat blend_color[4];
    unsigned blend_version;

    /* misc state emulated by GL4ALL */
    bool primitive_restart, primitive_restart_fixed;
    GLuint primitive_restart_index;
    GLenum polygon_mode;      /* GL_FILL / GL_LINE / GL_POINT */
    GLenum provoking_vertex;
    GLenum clip_origin, clip_depth;    /* glClipControl */
    GLenum front_face, es_front_face;  /* app state / driver state (inverted for UPPER_LEFT) */
    GLenum logic_op;
    bool color_logic_op, depth_clamp, program_point_size, line_smooth, polygon_smooth;
    bool multisample, framebuffer_srgb, texture_cube_map_seamless, sample_alpha_to_one;
    bool polygon_offset_line, polygon_offset_point, polygon_offset_fill;
    GLfloat polygon_offset_factor, polygon_offset_units;
    GLuint clip_distance_mask;
    GLfloat point_size;
    GLfloat line_width;
    GLenum clamp_read_color;
    GLdouble depth_range[2]; /* index 0 */
    /* viewport arrays (viewport.c); the ES state holds index 0 except while a
     * program using gl_ViewportIndex is drawn with emulated arrays (vp_active) */
    GLfloat viewports[GL4A_MAX_VIEWPORTS][4];
    GLdouble depth_ranges[GL4A_MAX_VIEWPORTS][2];
    GLint scissors[GL4A_MAX_VIEWPORTS][4];
    GLuint scissor_mask;
    unsigned vp_version;
    bool vp_active;
    GLdouble clear_depth;

    /* programs */
    GLuint current_program;
    struct gl4a_program *bound_program; /* metadata of current_program */
    GLuint es_program;                  /* driver program in use (may be a variant) */
    GLuint program_pipeline;
    GLuint vao;

    /* GL4ALL helper objects (lazily created, owned by this context) */
    GLuint helper_fbo[2];
    GLuint resolve_fbo, resolve_tex;
    GLint resolve_w, resolve_h;
    GLuint helper_vao;
    GLuint helper_buffer;
    GLuint cs_index_buffer; /* output of compute index generation (compute.c) */
    GLsizeiptr cs_index_capacity;
    void *scratch;
    size_t scratch_size;

    /* KHR_debug callback of the app (we forward driver messages and add ours) */
    GLDEBUGPROC debug_callback;
    const void *debug_user;
};

extern __thread struct gl4a_context *gl4a_current;

static inline struct gl4a_context *gl4a_ctx(void) { return gl4a_current; }

/* Every hand-written entry point starts with GET_CTX(retval-or-nothing). */
#define GET_CTX(...)                                                  \
    struct gl4a_context *ctx = gl4a_current;                          \
    if (GL4A_UNLIKELY(!ctx)) { gl4a_no_context(__func__); return __VA_ARGS__; }

void gl4a_no_context(const char *fn);
void gl4a_set_error(struct gl4a_context *ctx, GLenum err, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void gl4a_unimplemented(const char *fn);
void gl4a_missing_es(const char *fn);
void *gl4a_scratch(struct gl4a_context *ctx, size_t size);
/* Moves a pending driver error into ctx->error so that GL4ALL's internal
 * glGetError checks do not swallow errors the application has not read yet. */
void gl4a_stash_es_error(struct gl4a_context *ctx);
/* Multisampled default read framebuffer: resolve the region into a helper FBO
 * and bind it for reading. Returns true if a resolve happened (call the end
 * function afterwards). */
bool gl4a_begin_resolved_read(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w, GLsizei h);
void gl4a_end_resolved_read(struct gl4a_context *ctx);

struct gl4a_context *gl4a_context_create(int major, int minor, int flags, int profile_mask,
                                         struct gl4a_context *share);
void gl4a_context_destroy(struct gl4a_context *ctx);
bool gl4a_make_current(struct gl4a_context *ctx, struct gl4a_surface *draw,
                       struct gl4a_surface *read);
/* (Re)binds the private FBO of the default framebuffer when the app has 0 bound. */
void gl4a_bind_default_fbos(struct gl4a_context *ctx);
GLuint gl4a_surface_fbo(struct gl4a_context *ctx, struct gl4a_surface *s);
/* Called before a surface's contents are presented (finishes front-buffer work). */
void gl4a_flush_surface(struct gl4a_context *ctx, struct gl4a_surface *s);

/* ------------------------------------------------------------- helpers */
/* texture.c */
GLenum gl4a_es_tex_target(GLenum target);         /* desktop target -> ES target */
int gl4a_tex_slot(GLenum target);                 /* -1 if not a texture target */
struct gl4a_texture *gl4a_bound_texture(struct gl4a_context *ctx, GLenum target);
GLuint gl4a_tex_binding_es(struct gl4a_context *ctx, GLenum es_target);
/* buffer.c */
GLuint *gl4a_buffer_binding(struct gl4a_context *ctx, GLenum target);
void *gl4a_map_buffer_for_read(struct gl4a_context *ctx, GLenum target, GLintptr off, GLsizeiptr len);
void gl4a_unmap_buffer_internal(struct gl4a_context *ctx, GLenum target);
/* get.c */
void gl4a_caps_init(void);
/* program.c */
/* mode: primitive type of the draw, GL_NONE for compute */
void gl4a_program_before_draw(struct gl4a_context *ctx, GLenum mode);

/* compute.c: GPU versions of index rewriting and buffer clears. The index
 * functions leave the generated buffer bound as GL_ELEMENT_ARRAY_BUFFER. */
bool gl4a_compute_available(void);
bool gl4a_compute_restart_indices(struct gl4a_context *ctx, GLuint ebo, GLenum type,
                                  GLsizei count, GLintptr offset, GLuint restart);
/* returns the number of GL_UNSIGNED_INT indices generated, -1 if unavailable */
GLsizei gl4a_compute_wire_indices(struct gl4a_context *ctx, GLenum mode, bool points, GLint first,
                                  GLsizei count, GLuint ebo, GLenum type, GLintptr offset,
                                  bool restart_on, GLuint restart);
bool gl4a_compute_fill_buffer(struct gl4a_context *ctx, GLuint buffer, GLintptr offset,
                              GLsizeiptr size, const void *pattern, int pattern_bytes);

/* query.c: true if conditional rendering discards the next draw/clear */
bool gl4a_conditional_skip(struct gl4a_context *ctx);

/* Per-draw values for programs using ARB_shader_draw_parameters, set after
 * gl4a_program_before_draw. indirect: byte offset of the command in the indirect
 * buffer, or -1 for direct draws. Returns false if the program does not use them. */
bool gl4a_program_draw_params(struct gl4a_context *ctx, GLint base_vertex, GLuint base_instance,
                              GLint draw_id, GLintptr indirect, bool indexed);
bool gl4a_program_uses_draw_params(struct gl4a_context *ctx);

/* viewport.c: viewport arrays emulated through gl_ViewportIndex rewriting */
bool gl4a_viewports_emulated(void);
void gl4a_viewport_init(struct gl4a_context *ctx, GLsizei w, GLsizei h);
void gl4a_viewport_restore(struct gl4a_context *ctx); /* back to index-0 ES state */
void gl4a_viewport_activate(struct gl4a_context *ctx); /* bounding-box ES state */
/* per-index transforms for shaders: xform = (sx, tx, sy, ty), depth = (scale, offset),
 * rect = window-space bounds (x0, y0, x1, y1) including the scissor box */
void gl4a_viewport_uniforms(struct gl4a_context *ctx, GLfloat xform[][4], GLfloat depth[][2],
                            GLfloat rect[][4]);
void gl4a_program_set_current(struct gl4a_context *ctx, GLuint program);
/* query.c */
GLuint64 gl4a_query_result(GLuint id, GLenum pname);
void gl4a_query_invalidate(GLuint id);
/* draw.c */
bool gl4a_draw_needs_emulation(struct gl4a_context *ctx);

#ifdef __cplusplus
}
#endif
