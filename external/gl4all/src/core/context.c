/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL contexts and default-framebuffer surfaces. */
#include "gl4a_internal.h"
#include "compat/compat.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <stdlib.h>
#include <time.h>
#include <string.h>

__thread struct gl4a_context *gl4a_current;
struct gl4a_shared gl4a_objs = { .lock = PTHREAD_MUTEX_INITIALIZER };

/* Driver object names that must be deleted once some context is current. */
static pthread_mutex_t orphan_lock = PTHREAD_MUTEX_INITIALIZER;
static GLuint *orphan_rbs, *orphan_texs;
static int num_orphan_rbs, num_orphan_texs, cap_orphan_rbs, cap_orphan_texs;

static void orphan(GLuint **arr, int *n, int *cap, GLuint name)
{
    if (!name)
        return;
    pthread_mutex_lock(&orphan_lock);
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 16;
        *arr = realloc(*arr, *cap * sizeof(GLuint));
    }
    (*arr)[(*n)++] = name;
    pthread_mutex_unlock(&orphan_lock);
}

static void delete_orphans(void)
{
    pthread_mutex_lock(&orphan_lock);
    if (num_orphan_rbs)
        gl4a_es.glDeleteRenderbuffers(num_orphan_rbs, orphan_rbs);
    if (num_orphan_texs)
        gl4a_es.glDeleteTextures(num_orphan_texs, orphan_texs);
    num_orphan_rbs = num_orphan_texs = 0;
    pthread_mutex_unlock(&orphan_lock);
}

/* ------------------------------------------------------------- surfaces */

struct gl4a_surface *gl4a_surface_create(int w, int h, int samples, bool alpha, bool depth,
                                         bool stencil, bool double_buffered)
{
    struct gl4a_surface *s = calloc(1, sizeof(*s));
    s->width = w > 0 ? w : 1;
    s->height = h > 0 ? h : 1;
    s->samples = samples > 1 ? samples : 0;
    s->has_alpha = alpha;
    s->has_depth = depth;
    s->has_stencil = stencil;
    s->double_buffered = double_buffered;
    s->refcount = 1;
    s->generation = 1;
    return s;
}

static void surface_release_storage(struct gl4a_surface *s)
{
    if (s->samples)
        orphan(&orphan_rbs, &num_orphan_rbs, &cap_orphan_rbs, s->color);
    else
        orphan(&orphan_texs, &num_orphan_texs, &cap_orphan_texs, s->color);
    orphan(&orphan_rbs, &num_orphan_rbs, &cap_orphan_rbs, s->depth_stencil);
    s->color = s->depth_stencil = 0;
    s->storage_valid = false;
}

void gl4a_surface_resize(struct gl4a_surface *s, int w, int h)
{
    w = w > 0 ? w : 1;
    h = h > 0 ? h : 1;
    if (w == s->width && h == s->height)
        return;
    s->width = w;
    s->height = h;
    surface_release_storage(s);
    s->generation++;
}

void gl4a_surface_ref(struct gl4a_surface *s)
{
    __atomic_add_fetch(&s->refcount, 1, __ATOMIC_ACQ_REL);
}

void gl4a_surface_unref(struct gl4a_surface *s)
{
    if (!s || __atomic_sub_fetch(&s->refcount, 1, __ATOMIC_ACQ_REL) != 0)
        return;
    surface_release_storage(s);
    for (int i = 0; i < 16; i++)
        if (s->frame_fences[i] && gl4a_current && !gl4a_drv.exiting)
            gl4a_es.glDeleteSync(s->frame_fences[i]);
    if (s->destroy_user)
        s->destroy_user(s);
    free(s);
}

/* Allocates driver storage for a surface. Requires a current ES context.
 * GL state touched here (texture/renderbuffer bindings) is restored. */
static void surface_alloc_storage(struct gl4a_context *ctx, struct gl4a_surface *s)
{
    if (s->storage_valid)
        return;
    GLint prev_rb = 0, prev_tex = 0;
    gl4a_es.glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rb);
    gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);

    GLenum cfmt = s->srgb ? GL4A_ES_SRGB8_ALPHA8 : GL_RGBA8;
    if (s->samples) {
        gl4a_es.glGenRenderbuffers(1, &s->color);
        gl4a_es.glBindRenderbuffer(GL_RENDERBUFFER, s->color);
        gl4a_es.glRenderbufferStorageMultisample(GL_RENDERBUFFER, s->samples, cfmt,
                                                 s->width, s->height);
    } else {
        gl4a_es.glGenTextures(1, &s->color);
        gl4a_es.glBindTexture(GL_TEXTURE_2D, s->color);
        gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, cfmt, s->width, s->height);
        gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    if (s->has_depth || s->has_stencil) {
        GLenum dfmt = s->has_stencil ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT24;
        gl4a_es.glGenRenderbuffers(1, &s->depth_stencil);
        gl4a_es.glBindRenderbuffer(GL_RENDERBUFFER, s->depth_stencil);
        if (s->samples)
            gl4a_es.glRenderbufferStorageMultisample(GL_RENDERBUFFER, s->samples, dfmt,
                                                     s->width, s->height);
        else
            gl4a_es.glRenderbufferStorage(GL_RENDERBUFFER, dfmt, s->width, s->height);
    }
    gl4a_es.glBindRenderbuffer(GL_RENDERBUFFER, prev_rb);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, prev_tex);
    s->storage_valid = true;
    GL4A_DEBUG("surface %p: allocated %dx%d samples=%d gen=%u", (void *)s, s->width,
               s->height, s->samples, s->generation);
}

/* Returns this context's FBO wrapping surface s, creating/refreshing it. */
GLuint gl4a_surface_fbo(struct gl4a_context *ctx, struct gl4a_surface *s)
{
    if (!s)
        return 0;
    surface_alloc_storage(ctx, s);
    struct gl4a_surface_fbo *slot = NULL, *lru = &ctx->surf_fbos[0];
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(ctx->surf_fbos); i++) {
        if (ctx->surf_fbos[i].surface == s) {
            slot = &ctx->surf_fbos[i];
            break;
        }
        if (!ctx->surf_fbos[i].surface)
            lru = &ctx->surf_fbos[i];
    }
    if (!slot) {
        slot = lru;
        if (slot->surface && slot->surface != ctx->draw_surface &&
            slot->surface != ctx->read_surface) {
            /* evict */
        } else if (slot->surface) {
            /* All slots busy with live surfaces: reuse slot 3 (rare). */
            slot = &ctx->surf_fbos[GL4A_ARRAY_SIZE(ctx->surf_fbos) - 1];
        }
        if (slot->fbo)
            gl4a_es.glDeleteFramebuffers(1, &slot->fbo);
        if (slot->surface)
            gl4a_surface_unref(slot->surface);
        slot->surface = s;
        gl4a_surface_ref(s);
        slot->fbo = 0;
        slot->generation = 0;
    }
    if (!slot->fbo)
        gl4a_es.glGenFramebuffers(1, &slot->fbo);
    if (slot->generation != s->generation) {
        GLint prev = 0;
        gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev);
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, slot->fbo);
        if (s->samples)
            gl4a_es.glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                              GL_RENDERBUFFER, s->color);
        else
            gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                           GL_TEXTURE_2D, s->color, 0);
        GLenum ds = s->has_depth && s->has_stencil ? GL_DEPTH_STENCIL_ATTACHMENT
                    : s->has_depth                 ? GL_DEPTH_ATTACHMENT
                                                   : GL_STENCIL_ATTACHMENT;
        gl4a_es.glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                          GL_RENDERBUFFER, 0);
        if (s->depth_stencil)
            gl4a_es.glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, ds, GL_RENDERBUFFER,
                                              s->depth_stencil);
        GLenum st = gl4a_es.glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
        if (st != GL_FRAMEBUFFER_COMPLETE)
            GL4A_ERROR("default framebuffer incomplete: %s", gl4a_enum_str(st));
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev);
        slot->generation = s->generation;
    }
    return slot->fbo;
}

void gl4a_bind_default_fbos(struct gl4a_context *ctx)
{
    ctx->draw_surface_fbo = gl4a_surface_fbo(ctx, ctx->draw_surface);
    ctx->read_surface_fbo = ctx->read_surface == ctx->draw_surface
                                ? ctx->draw_surface_fbo
                                : gl4a_surface_fbo(ctx, ctx->read_surface);
    if (ctx->app_draw_fbo == 0)
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->draw_surface_fbo);
    if (ctx->app_read_fbo == 0)
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ctx->read_surface_fbo);
    if (ctx->app_draw_fbo == 0 && ctx->draw_surface_fbo) {
        GLenum bufs[GL4A_MAX_DRAW_BUFFERS];
        int n = 0;
        for (int i = 0; i < GL4A_MAX_DRAW_BUFFERS; i++)
            if (ctx->default_draw_buffers[i] != GL_NONE)
                n = i + 1;
        for (int i = 0; i < n; i++)
            bufs[i] = ctx->default_draw_buffers[i] == GL_NONE ? GL_NONE : GL_COLOR_ATTACHMENT0;
        /* Only attachment 0 exists; extra entries must be NONE in ES. */
        for (int i = 1; i < n; i++)
            bufs[i] = GL_NONE;
        if (n == 0)
            bufs[n++] = GL_NONE;
        gl4a_es.glDrawBuffers(n, bufs);
    }
    if (ctx->app_read_fbo == 0 && ctx->read_surface_fbo)
        gl4a_es.glReadBuffer(ctx->default_read_buffer == GL_NONE ? GL_NONE
                                                                 : GL_COLOR_ATTACHMENT0);
}

/* ------------------------------------------------------------- contexts */

struct gl4a_context *gl4a_context_create(int major, int minor, int flags, int profile_mask,
                                         struct gl4a_context *share)
{
    (void)share; /* every context shares the process-wide ES share group */
    if (!gl4a_driver_init())
        return NULL;
    if (major * 10 + minor > gl4a_caps.gl_major * 10 + gl4a_caps.gl_minor) {
        GL4A_WARN("requested OpenGL %d.%d but only %d.%d is available", major, minor,
                  gl4a_caps.gl_major, gl4a_caps.gl_minor);
        return NULL;
    }
    struct gl4a_context *ctx = calloc(1, sizeof(*ctx));
    EGLint attrs[16], n = 0;
    attrs[n++] = EGL_CONTEXT_MAJOR_VERSION_KHR;
    attrs[n++] = gl4a_drv.es_major;
    attrs[n++] = EGL_CONTEXT_MINOR_VERSION_KHR;
    attrs[n++] = gl4a_drv.es_minor;
    if (flags & GL_CONTEXT_FLAG_DEBUG_BIT) {
        attrs[n++] = EGL_CONTEXT_FLAGS_KHR;
        attrs[n++] = EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR;
    }
    attrs[n++] = EGL_NONE;
    gl4a_egl.BindAPI(EGL_OPENGL_ES_API);
    ctx->es_ctx = gl4a_egl.CreateContext(gl4a_drv.display, gl4a_drv.config, gl4a_drv.root_ctx,
                                         attrs);
    if (ctx->es_ctx == EGL_NO_CONTEXT && n > 5) {
        /* Retry without the debug flag. */
        attrs[4] = EGL_NONE;
        ctx->es_ctx = gl4a_egl.CreateContext(gl4a_drv.display, gl4a_drv.config,
                                             gl4a_drv.root_ctx, attrs);
    }
    if (ctx->es_ctx == EGL_NO_CONTEXT) {
        GL4A_ERROR("eglCreateContext failed (0x%x)", gl4a_egl.GetError());
        free(ctx);
        return NULL;
    }
    if (!gl4a_caps.surfaceless) {
        static const EGLint pb[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
        ctx->es_surf = gl4a_egl.CreatePbufferSurface(gl4a_drv.display, gl4a_drv.config, pb);
    }
    ctx->major = major;
    ctx->minor = minor;
    ctx->flags = flags & (GL_CONTEXT_FLAG_DEBUG_BIT | GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT |
                          GL_CONTEXT_FLAG_ROBUST_ACCESS_BIT);
    ctx->debug = flags & GL_CONTEXT_FLAG_DEBUG_BIT;
    ctx->forward_compatible = flags & GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT;
    ctx->profile_mask = profile_mask ? profile_mask : GL_CONTEXT_CORE_PROFILE_BIT;
    if (ctx->profile_mask == GL_CONTEXT_COMPATIBILITY_PROFILE_BIT)
        gl4a_compat_init(ctx);

    ctx->blend_src_rgb = ctx->blend_src_a = GL_ONE;
    ctx->blend_dst_rgb = ctx->blend_dst_a = GL_ZERO;
    ctx->blend_eq_rgb = ctx->blend_eq_a = GL_FUNC_ADD;
    ctx->blend_version = 1;
    ctx->default_draw_buffers[0] = GL_BACK;
    ctx->default_read_buffer = GL_BACK;
    ctx->polygon_mode = GL_FILL;
    ctx->provoking_vertex = GL_LAST_VERTEX_CONVENTION;
    ctx->clip_origin = GL_LOWER_LEFT;
    ctx->clip_depth = GL_NEGATIVE_ONE_TO_ONE;
    ctx->front_face = ctx->es_front_face = GL_CCW;
    ctx->logic_op = GL_COPY;
    ctx->multisample = true;
    ctx->point_size = 1.0f;
    ctx->line_width = 1.0f;
    ctx->clamp_read_color = GL_FIXED_ONLY;
    ctx->depth_range[0] = 0.0;
    ctx->depth_range[1] = 1.0;
    ctx->clear_depth = 1.0;
    ctx->pack.alignment = ctx->unpack.alignment = 4;
    GL4A_DEBUG("created context %p (GL %d.%d flags=0x%x)", (void *)ctx, major, minor, flags);
    return ctx;
}

static void release_context_objects(struct gl4a_context *ctx)
{
    gl4a_program_set_current(ctx, 0);
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(ctx->surf_fbos); i++) {
        if (ctx->surf_fbos[i].fbo)
            gl4a_es.glDeleteFramebuffers(1, &ctx->surf_fbos[i].fbo);
        if (ctx->surf_fbos[i].surface)
            gl4a_surface_unref(ctx->surf_fbos[i].surface);
        memset(&ctx->surf_fbos[i], 0, sizeof(ctx->surf_fbos[i]));
    }
    if (ctx->helper_fbo[0])
        gl4a_es.glDeleteFramebuffers(2, ctx->helper_fbo);
    if (ctx->helper_vao)
        gl4a_es.glDeleteVertexArrays(1, &ctx->helper_vao);
    if (ctx->helper_buffer)
        gl4a_es.glDeleteBuffers(1, &ctx->helper_buffer);
    if (ctx->cs_index_buffer)
        gl4a_es.glDeleteBuffers(1, &ctx->cs_index_buffer);
    if (ctx->zero_buffer)
        gl4a_es.glDeleteBuffers(1, &ctx->zero_buffer);
    if (ctx->img_sampler)
        gl4a_es.glDeleteSamplers(1, &ctx->img_sampler);
    gl4a_tbo_forget(ctx->indirect_tex);
    if (ctx->indirect_tex)
        gl4a_es.glDeleteTextures(1, &ctx->indirect_tex);
    for (int k = 0; k < GL4A_SSBO_TBO_UNITS; k++)
        gl4a_tbo_forget(ctx->ssbo_tex[k]);
    if (ctx->ssbo_tex[0])
        gl4a_es.glDeleteTextures(GL4A_SSBO_TBO_UNITS, ctx->ssbo_tex);
}

void gl4a_context_destroy(struct gl4a_context *ctx)
{
    if (!ctx)
        return;
    if (GL4A_UNLIKELY(gl4a_drv.exiting)) {
        if (gl4a_current == ctx)
            gl4a_current = NULL;
        free(ctx->compat);
        free(ctx->scratch);
        free(ctx);
        return;
    }
    struct gl4a_context *prev = gl4a_current;
    struct gl4a_surface *pd = prev ? prev->draw_surface : NULL;
    struct gl4a_surface *pr = prev ? prev->read_surface : NULL;
    /* Make it current briefly so that per-context objects can be deleted. */
    if (prev != ctx) {
        if (pd) gl4a_surface_ref(pd);
        if (pr) gl4a_surface_ref(pr);
        gl4a_make_current(ctx, NULL, NULL);
    }
    release_context_objects(ctx);
    gl4a_compat_destroy(ctx);
    gl4a_make_current(NULL, NULL, NULL);
    if (prev && prev != ctx) {
        gl4a_make_current(prev, pd, pr);
        if (pd) gl4a_surface_unref(pd);
        if (pr) gl4a_surface_unref(pr);
    }
    gl4a_egl.DestroyContext(gl4a_drv.display, ctx->es_ctx);
    if (ctx->es_surf)
        gl4a_egl.DestroySurface(gl4a_drv.display, ctx->es_surf);
    free(ctx->scratch);
    free(ctx);
}

bool gl4a_make_current(struct gl4a_context *ctx, struct gl4a_surface *draw,
                       struct gl4a_surface *read)
{
    if (GL4A_UNLIKELY(gl4a_drv.exiting)) {
        /* the driver may already be gone; only update bookkeeping */
        gl4a_current = ctx;
        return true;
    }
    struct gl4a_context *old = gl4a_current;
    if (!ctx) {
        if (old) {
            if (old->draw_surface)
                gl4a_flush_surface(old, old->draw_surface);
            gl4a_surface_unref(old->draw_surface);
            gl4a_surface_unref(old->read_surface);
            old->draw_surface = old->read_surface = NULL;
        }
        gl4a_current = NULL;
        if (gl4a_drv.initialized)
            gl4a_egl.MakeCurrent(gl4a_drv.display, EGL_NO_SURFACE, EGL_NO_SURFACE,
                                 EGL_NO_CONTEXT);
        return true;
    }
    if (old && old != ctx) {
        if (old->draw_surface)
            gl4a_flush_surface(old, old->draw_surface);
        gl4a_surface_unref(old->draw_surface);
        gl4a_surface_unref(old->read_surface);
        old->draw_surface = old->read_surface = NULL;
    }
    if (old != ctx || gl4a_egl.GetCurrentContext() != ctx->es_ctx) {
        void *surf = ctx->es_surf ? ctx->es_surf : EGL_NO_SURFACE;
        if (!gl4a_egl.MakeCurrent(gl4a_drv.display, surf, surf, ctx->es_ctx)) {
            GL4A_ERROR("eglMakeCurrent failed (0x%x)", gl4a_egl.GetError());
            return false;
        }
    }
    gl4a_current = ctx;
    ctx->thread = pthread_self();
    delete_orphans();

    if (draw) gl4a_surface_ref(draw);
    if (read) gl4a_surface_ref(read);
    gl4a_surface_unref(ctx->draw_surface);
    gl4a_surface_unref(ctx->read_surface);
    ctx->draw_surface = draw;
    ctx->read_surface = read;
    gl4a_bind_default_fbos(ctx);

    if (!ctx->ever_current && ctx->debug && gl4a_caps.khr_debug)
        gl4a_es.glEnable(GL_DEBUG_OUTPUT); /* on by default in desktop debug contexts */
    if (!ctx->ever_current && gl4a_caps.srgb_write_control && !ctx->es_api)
        gl4a_es.glDisable(GL4A_ES_FRAMEBUFFER_SRGB_EXT); /* desktop default: no encoding */
    if (!ctx->ever_current && draw) {
        ctx->ever_current = true;
        gl4a_es.glViewport(0, 0, draw->width, draw->height);
        gl4a_es.glScissor(0, 0, draw->width, draw->height);
        gl4a_viewport_init(ctx, draw->width, draw->height);
    }
    return true;
}

/* GL4ALL_PROFILE=1: per-frame GPU time (timer queries between swaps), CPU
 * time, draw calls and time blocked on frames in flight, logged every 2 s. */
static void frame_profile(double wait_ms)
{
    enum { RING = 4 };
    static int on = -1;
    static GLuint q[RING];
    static unsigned n, pending;
    static double t_start, t_last, cpu_ms, gpu_ms, wait_sum;
    static unsigned frames, gpu_frames, draws_at_start;
    if (on < 0)
        on = gl4a_env_bool("GL4ALL_PROFILE", false) && gl4a_caps.timer_query;
    if (!on)
        return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
    if (!q[0]) {
        gl4a_es.glGenQueries(RING, q);
        t_start = t_last = t;
        draws_at_start = gl4a_draw_count;
    } else {
        gl4a_es.glEndQuery(GL_TIME_ELAPSED);
        pending++;
        frames++;
        cpu_ms += t - t_last - wait_ms;
        wait_sum += wait_ms;
    }
    /* collect the oldest result once the ring is full (no stall in practice) */
    if (pending == RING) {
        GLuint64 ns = 0;
        gl4a_es.glGetQueryObjectui64vEXT(q[(n + 1) % RING], GL_QUERY_RESULT, &ns);
        gpu_ms += ns / 1e6;
        gpu_frames++;
        pending--;
    }
    n = (n + 1) % RING;
    static int finish = -1;
    static double finish_ms;
    if (finish < 0)
        finish = gl4a_env_bool("GL4ALL_PROFILE_FINISH", false);
    if (finish) {
        /* how long the GPU really takes to drain the frame (serializes!) */
        struct timespec f0, f1;
        clock_gettime(CLOCK_MONOTONIC, &f0);
        gl4a_es.glFinish();
        clock_gettime(CLOCK_MONOTONIC, &f1);
        finish_ms += (f1.tv_sec - f0.tv_sec) * 1e3 + (f1.tv_nsec - f0.tv_nsec) / 1e6;
    }
    gl4a_es.glBeginQuery(GL_TIME_ELAPSED, q[n]);
    t_last = t;
    if (t - t_start >= 2000.0 && frames) {
        GL4A_INFO("frames: %.1f/s; per frame: %.2f ms GPU, %.2f ms CPU, %.2f ms waiting for the "
                  "GPU, %.0f draws",
                  frames * 1e3 / (t - t_start), gpu_frames ? gpu_ms / gpu_frames : 0.0,
                  cpu_ms / frames, wait_sum / frames,
                  (double)(gl4a_draw_count - draws_at_start) / frames);
        if (finish)
            GL4A_INFO("frames: glFinish at swap took %.2f ms", finish_ms / frames);
        finish_ms = 0;
        t_start = t;
        frames = gpu_frames = 0;
        cpu_ms = gpu_ms = wait_sum = 0;
        draws_at_start = gl4a_draw_count;
    }
}

void gl4a_surface_throttle(struct gl4a_surface *s)
{
    static int depth = -1;
    if (depth < 0) {
        const char *v = gl4a_getenv("GL4ALL_MAX_FRAMES_IN_FLIGHT");
        depth = v ? atoi(v) : 3; /* triple buffering, as Android swapchains */
        if (depth > 16)
            depth = 16;
    }
    if (depth <= 0)
        return;
    unsigned slot = s->frame_idx++ % (unsigned)depth;
    GLsync old = s->frame_fences[slot];
    s->frame_fences[slot] = gl4a_es.glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    gl4a_es.glFlush();
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (old) {
        gl4a_es.glClientWaitSync(old, 0, 1000000000ull); /* 1 s safety timeout */
        gl4a_es.glDeleteSync(old);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    frame_profile((t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
    static int profile_draws = -1;
    if (profile_draws < 0)
        profile_draws = gl4a_env_bool("GL4ALL_PROFILE_DRAWS", false);
    if (profile_draws)
        gl4a_profile_mark(NULL, NULL);
}

void gl4a_flush_surface(struct gl4a_context *ctx, struct gl4a_surface *s)
{
    if (s->front_dirty && s->present) {
        s->front_dirty = false;
        s->present(s, ctx);
    }
}

void *gl4a_scratch(struct gl4a_context *ctx, size_t size)
{
    if (size > ctx->scratch_size) {
        free(ctx->scratch);
        ctx->scratch_size = size + size / 2;
        ctx->scratch = malloc(ctx->scratch_size);
    }
    return ctx->scratch;
}

static bool surface_read_impl(struct gl4a_context *ctx, struct gl4a_surface *s, void *dst,
                              int stride, bool bgra, bool top_down, GLuint pbo);

/* Reads back a surface (used by window-system presentation and tests). */
bool gl4a_surface_read(struct gl4a_context *ctx, struct gl4a_surface *s, void *dst, int stride,
                       bool bgra, bool top_down)
{
    return surface_read_impl(ctx, s, dst, stride, bgra, top_down, 0);
}

/* Same, but into a pixel pack buffer (asynchronous on the GPU). BGRA is only
 * honored when the driver can read BGRA directly; returns false otherwise. */
/* Copies the surface's color buffer into a texture of the same size, resolving
 * multisampling and flipping it vertically (rows top down, as X expects).
 * Used for zero-copy presentation. */
bool gl4a_surface_blit_to_texture(struct gl4a_context *ctx, struct gl4a_surface *s, GLuint tex)
{
    if (!s->storage_valid)
        return false;
    gl4a_stash_es_error(ctx);
    GLint prev_read = 0, prev_draw = 0;
    gl4a_es.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    GLboolean scissor = gl4a_es.glIsEnabled(GL_SCISSOR_TEST);
    GLboolean rast_discard = gl4a_es.glIsEnabled(GL_RASTERIZER_DISCARD);
    if (!ctx->helper_fbo[0])
        gl4a_es.glGenFramebuffers(2, ctx->helper_fbo);
    if (scissor)
        gl4a_es.glDisable(GL_SCISSOR_TEST);
    if (rast_discard)
        gl4a_es.glDisable(GL_RASTERIZER_DISCARD);
    int w = s->width, h = s->height;
    GLenum att = GL_COLOR_ATTACHMENT0;
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, gl4a_surface_fbo(ctx, s));
    gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
    static __thread GLuint resolve_tex;
    static __thread int resolve_w, resolve_h;
    if (s->samples) {
        /* ES cannot flip while resolving: resolve into a scratch texture first */
        if (!resolve_tex || resolve_w != w || resolve_h != h) {
            GLint prev_tex = 0;
            gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
            if (resolve_tex)
                gl4a_es.glDeleteTextures(1, &resolve_tex);
            gl4a_es.glGenTextures(1, &resolve_tex);
            gl4a_es.glBindTexture(GL_TEXTURE_2D, resolve_tex);
            gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
            gl4a_es.glBindTexture(GL_TEXTURE_2D, prev_tex);
            resolve_w = w;
            resolve_h = h;
        }
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->helper_fbo[1]);
        gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       resolve_tex, 0);
        gl4a_es.glDrawBuffers(1, &att);
        gl4a_es.glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ctx->helper_fbo[0]);
        gl4a_es.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       resolve_tex, 0);
    }
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->helper_fbo[1]);
    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    gl4a_es.glDrawBuffers(1, &att);
    gl4a_es.glBlitFramebuffer(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    if (s->samples)
        gl4a_es.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_read);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
    if (scissor)
        gl4a_es.glEnable(GL_SCISSOR_TEST);
    if (rast_discard)
        gl4a_es.glEnable(GL_RASTERIZER_DISCARD);
    bool ok = gl4a_es.glGetError() == GL_NO_ERROR;
    return ok;
}

bool gl4a_surface_read_to_buffer(struct gl4a_context *ctx, struct gl4a_surface *s, GLuint pbo,
                                 int stride, bool bgra)
{
    if (bgra && !gl4a_caps.read_format_bgra)
        return false;
    return surface_read_impl(ctx, s, NULL, stride, bgra, true, pbo);
}

static bool surface_read_impl(struct gl4a_context *ctx, struct gl4a_surface *s, void *dst,
                              int stride, bool bgra, bool top_down, GLuint pbo)
{
    if (!s->storage_valid)
        return false;
    gl4a_stash_es_error(ctx);
    GLint prev_read = 0, prev_draw = 0, prev_pack_buf = 0;
    GLint prev_align = 4, prev_row = 0, prev_skip_r = 0, prev_skip_p = 0;
    gl4a_es.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    gl4a_es.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &prev_pack_buf);
    gl4a_es.glGetIntegerv(GL_PACK_ALIGNMENT, &prev_align);
    gl4a_es.glGetIntegerv(GL_PACK_ROW_LENGTH, &prev_row);
    gl4a_es.glGetIntegerv(GL_PACK_SKIP_ROWS, &prev_skip_r);
    gl4a_es.glGetIntegerv(GL_PACK_SKIP_PIXELS, &prev_skip_p);
    GLboolean scissor = gl4a_es.glIsEnabled(GL_SCISSOR_TEST);
    GLboolean rast_discard = gl4a_es.glIsEnabled(GL_RASTERIZER_DISCARD);

    if (!ctx->helper_fbo[0])
        gl4a_es.glGenFramebuffers(2, ctx->helper_fbo);
    GLuint src_fbo = gl4a_surface_fbo(ctx, s);
    int w = s->width, h = s->height;

    /* Resolve (if multisampled) and flip vertically into a scratch texture via blits. */
    static __thread GLuint tmp_tex[2];
    static __thread int tmp_w, tmp_h;
    if (!tmp_tex[0] || tmp_w != w || tmp_h != h) {
        GLint prev_tex = 0;
        gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
        if (tmp_tex[0])
            gl4a_es.glDeleteTextures(2, tmp_tex);
        gl4a_es.glGenTextures(2, tmp_tex);
        for (int i = 0; i < 2; i++) {
            gl4a_es.glBindTexture(GL_TEXTURE_2D, tmp_tex[i]);
            gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
        }
        gl4a_es.glBindTexture(GL_TEXTURE_2D, prev_tex);
        tmp_w = w;
        tmp_h = h;
    }
    if (scissor)
        gl4a_es.glDisable(GL_SCISSOR_TEST);
    if (rast_discard)
        gl4a_es.glDisable(GL_RASTERIZER_DISCARD);
    GLuint read_fbo = src_fbo;
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, src_fbo);
    gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
    if (s->samples) {
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->helper_fbo[1]);
        gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       tmp_tex[1], 0);
        GLenum att = GL_COLOR_ATTACHMENT0;
        gl4a_es.glDrawBuffers(1, &att);
        gl4a_es.glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        read_fbo = ctx->helper_fbo[1];
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    }
    if (top_down) {
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->helper_fbo[0]);
        gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       tmp_tex[0], 0);
        GLenum att = GL_COLOR_ATTACHMENT0;
        gl4a_es.glDrawBuffers(1, &att);
        gl4a_es.glBlitFramebuffer(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        read_fbo = ctx->helper_fbo[0];
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    }
    gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    gl4a_es.glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl4a_es.glPixelStorei(GL_PACK_ROW_LENGTH, stride / 4);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    bool ok = true;
    if (pbo) {
        gl4a_es.glReadPixels(0, 0, w, h, bgra ? GL4A_ES_BGRA : GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    } else if (bgra && gl4a_caps.read_format_bgra) {
        gl4a_es.glReadPixels(0, 0, w, h, GL4A_ES_BGRA, GL_UNSIGNED_BYTE, dst);
    } else {
        gl4a_es.glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, dst);
        if (bgra) {
            for (int y = 0; y < h; y++) {
                uint8_t *p = (uint8_t *)dst + (size_t)y * stride;
                for (int x = 0; x < w; x++, p += 4) {
                    uint8_t t = p[0];
                    p[0] = p[2];
                    p[2] = t;
                }
            }
        }
    }
    if (gl4a_es.glGetError() != GL_NO_ERROR)
        ok = false;

    gl4a_es.glPixelStorei(GL_PACK_ALIGNMENT, prev_align);
    gl4a_es.glPixelStorei(GL_PACK_ROW_LENGTH, prev_row);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_ROWS, prev_skip_r);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_PIXELS, prev_skip_p);
    gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, prev_pack_buf);
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_read);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
    if (scissor)
        gl4a_es.glEnable(GL_SCISSOR_TEST);
    if (rast_discard)
        gl4a_es.glEnable(GL_RASTERIZER_DISCARD);
    /* glReadBuffer / glDrawBuffers state of the default FBO was modified; restore it. */
    gl4a_bind_default_fbos(ctx);
    if (prev_read != (GLint)ctx->read_surface_fbo && ctx->app_read_fbo)
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_read);
    return ok;
}
