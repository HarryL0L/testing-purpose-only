/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Buffer objects: glMapBuffer, glGetBufferSubData, glBufferStorage, buffer clears. */
#include "gl4a_internal.h"
#include "formats.h"
#include "pixels.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

struct gl4a_buffer *gl4a_buffer_get(GLuint name, bool create)
{
    if (!name)
        return NULL;
    pthread_mutex_lock(&gl4a_objs.lock);
    struct gl4a_buffer *b = gl4a_map_get(&gl4a_objs.buffers, name);
    if (!b && create) {
        b = calloc(1, sizeof(*b));
        b->name = name;
        gl4a_map_put(&gl4a_objs.buffers, name, b);
    }
    pthread_mutex_unlock(&gl4a_objs.lock);
    return b;
}

/* ------------------------------------------------------- texture buffer refs */

/* Mali (r32p1) leaves a texture buffer pointing at a buffer's previous storage
 * when a CPU update of a buffer that queued draws still read is resolved by
 * copy-on-write: every later draw samples the stale data (text batches and
 * other streamed data show the first upload). Texture buffers are therefore
 * re-attached after each CPU-side write to a buffer they reference. */
struct tbo_ref {
    GLuint buffer;
    GLenum format;
    GLintptr offset;
    GLsizeiptr size; /* < 0: whole buffer */
};
static struct gl4a_map tbo_refs; /* texture name -> struct tbo_ref, under gl4a_objs.lock */

static void tbo_bind(const struct tbo_ref *r)
{
    if (r->size < 0)
        gl4a_es.glTexBuffer(GL_TEXTURE_BUFFER, r->format, r->buffer);
    else
        gl4a_es.glTexBufferRange(GL_TEXTURE_BUFFER, r->format, r->buffer, r->offset, r->size);
}

void gl4a_tbo_attach(GLuint texture, GLenum es_format, GLuint buffer, GLintptr offset,
                     GLsizeiptr size)
{
    struct tbo_ref r = { buffer, es_format, offset, size };
    if (texture) {
        pthread_mutex_lock(&gl4a_objs.lock);
        struct tbo_ref *old = gl4a_map_remove(&tbo_refs, texture);
        if (buffer) {
            if (!old)
                old = malloc(sizeof(*old));
            *old = r;
            gl4a_map_put(&tbo_refs, texture, old);
        } else {
            free(old);
        }
        pthread_mutex_unlock(&gl4a_objs.lock);
    }
    tbo_bind(&r);
}

void gl4a_tbo_forget(GLuint texture)
{
    if (!texture)
        return;
    pthread_mutex_lock(&gl4a_objs.lock);
    struct tbo_ref *old = gl4a_map_remove(&tbo_refs, texture);
    pthread_mutex_unlock(&gl4a_objs.lock);
    free(old);
}

void gl4a_buffer_written(GLuint buffer)
{
    static int on = -1;
    if (on < 0)
        on = gl4a_env_bool("GL4ALL_TBO_REATTACH", true);
    if (!buffer || !on)
        return;
    struct gl4a_buffer *b = gl4a_buffer_get(buffer, false);
    if (b)
        __atomic_add_fetch(&b->write_gen, 1, __ATOMIC_RELAXED);
    GLuint texs[16];
    struct tbo_ref refs[16];
    int n = 0;
    pthread_mutex_lock(&gl4a_objs.lock);
    if (tbo_refs.count) {
        uint32_t tex;
        struct tbo_ref *r;
        GL4A_MAP_FOREACH(&tbo_refs, tex, r) {
            if (r->buffer == buffer && n < 16) {
                texs[n] = tex;
                refs[n++] = *r;
            }
        }
    }
    pthread_mutex_unlock(&gl4a_objs.lock);
    GL4A_TRACE("buffer %u written (ctx %p): re-attaching %d texel buffers%s%u", buffer,
               (void *)gl4a_current, n, n ? ", first " : "", n ? texs[0] : 0);
    if (!n)
        return;
    GLint prev = 0;
    gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_BUFFER, &prev);
    for (int i = 0; i < n; i++) {
        gl4a_es.glBindTexture(GL_TEXTURE_BUFFER, texs[i]);
        tbo_bind(&refs[i]);
    }
    gl4a_es.glBindTexture(GL_TEXTURE_BUFFER, prev);
}

/* ------------------------------------------------------------ buffer shadows */

/* Mali (r32p1) handles a glBufferSubData or synchronized write mapping of a
 * buffer that queued draws still read by copying the whole buffer while the
 * caller waits: about 0.4 ms for 8 KB and 1.6 ms for 1 MB per update, against
 * 15 us and 120 us for re-specifying the buffer with glBufferData, which just
 * gives it new storage. Dynamic buffers up to GL4ALL_BUFFER_SHADOW_MAX bytes
 * (default 4 MB; 0 disables) therefore keep a CPU copy of their contents, and a
 * partial update of one that a draw may still use can re-upload the whole copy
 * (see shadow_upload).
 * The copy is dropped when the GPU may write the buffer (transform feedback,
 * atomic counters, pixel packs, buffer copies and clears, storage blocks and
 * images in fragment or compute shaders); it returns with the next glBufferData. */
unsigned gl4a_shadow_epoch;

static GLsizeiptr shadow_max(void)
{
    static long v = -1;
    if (v < 0) {
        const char *s = gl4a_getenv("GL4ALL_BUFFER_SHADOW_MAX");
        v = s ? atol(s) : 4L << 20;
        if (v < 0)
            v = 0;
    }
    return v;
}

static bool shadow_valid(const struct gl4a_buffer *b)
{
    return b && b->shadow && b->shadow_ok && b->shadow_epoch == gl4a_shadow_epoch;
}

/* any draw or dispatch since the storage was last updated may still read it */
static bool maybe_in_use(const struct gl4a_buffer *b)
{
    return b->use_mark != gl4a_draw_count;
}

static void shadow_drop(struct gl4a_buffer *b, bool forever)
{
    if (!b)
        return;
    if (forever) {
        b->no_shadow = true;
        if (!b->shadow_mapped) {
            free(b->shadow);
            b->shadow = NULL;
        }
    }
    b->shadow_ok = false;
}

/* after glBufferData: keep (or start) a copy of a dynamic buffer's contents */
static void shadow_respecified(struct gl4a_buffer *b, GLsizeiptr size, const void *data,
                               GLenum usage)
{
    bool dynamic = usage != GL_STATIC_DRAW && usage != GL_STATIC_READ && usage != GL_STATIC_COPY;
    if (b->no_shadow || !dynamic || size <= 0 || size > shadow_max()) {
        free(b->shadow);
        b->shadow = NULL;
        b->shadow_ok = false;
        return;
    }
    uint8_t *s = realloc(b->shadow, size);
    if (!s) {
        free(b->shadow);
        b->shadow = NULL;
        b->shadow_ok = false;
        return;
    }
    b->shadow = s;
    if (data)
        memcpy(s, data, size);
    b->shadow_ok = true;
    b->shadow_epoch = gl4a_shadow_epoch;
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + ts.tv_nsec;
}

/* Writes [offset, offset+size) of the shadow to the buffer bound to target. When a
 * draw may still use the buffer, the update either re-specifies the whole buffer
 * or lets the driver handle it (it may not stall when nothing reads the buffer):
 * both are timed and the cheaper one is used; the other one is retried after 32
 * updates, backing off to 512 while it stays slower. */
static void shadow_upload(struct gl4a_buffer *b, GLenum target, GLintptr offset, GLsizeiptr size)
{
    if (!maybe_in_use(b)) {
        gl4a_es.glBufferSubData(target, offset, size, b->shadow + offset);
        return;
    }
    bool respec, retry = false;
    if (!b->respec_ns) {
        respec = true;
    } else if (!b->sub_ns) {
        respec = false;
    } else {
        respec = b->respec_ns <= b->sub_ns;
        if (b->upload_tick == 0) { /* time to try the slower way again */
            respec = !respec;
            retry = true;
        } else {
            b->upload_tick--;
        }
    }
    uint64_t t0 = now_ns();
    if (respec)
        gl4a_es.glBufferData(target, b->size, b->shadow, b->usage);
    else
        gl4a_es.glBufferSubData(target, offset, size, b->shadow + offset);
    uint64_t dt = now_ns() - t0;
    uint32_t *cost = respec ? &b->respec_ns : &b->sub_ns;
    uint32_t c = dt > 0xfffffff ? 0xfffffff : dt ? (uint32_t)dt : 1;
    *cost = *cost ? (*cost + c) / 2 : c;
    if (retry || b->retry_shift == 0) {
        bool still_slower = b->respec_ns && b->sub_ns &&
                            (respec ? b->respec_ns > b->sub_ns : b->sub_ns > b->respec_ns);
        if (b->retry_shift == 0)
            b->retry_shift = 5;
        else if (still_slower && b->retry_shift < 9)
            b->retry_shift++;
        else if (!still_slower)
            b->retry_shift = 5;
        b->upload_tick = (uint16_t)(1u << b->retry_shift);
    }
    b->use_mark = gl4a_draw_count;
}

void gl4a_buffer_note_gpu_writes(struct gl4a_context *ctx, bool storage, bool images)
{
    if (images)
        gl4a_shadow_epoch++;
    if (!storage)
        return;
    for (int i = 0; i < GL4A_MAX_SSBO_BINDINGS; i++) {
        if (ctx->ssbo[i].buffer) {
            struct gl4a_buffer *b = gl4a_buffer_get(ctx->ssbo[i].buffer, false);
            if (b)
                b->shadow_ok = false;
        }
    }
}

/* mapped through its CPU copy: the driver does not see the mapping, so GL4ALL raises
 * the errors the driver would for a mapped buffer */
bool gl4a_buffer_shadow_mapped(GLuint name)
{
    struct gl4a_buffer *b = name ? gl4a_buffer_get(name, false) : NULL;
    return b && b->shadow_mapped;
}

/* binding points through which the GPU writes buffers */
static bool gpu_write_target(GLenum target)
{
    return target == GL_TRANSFORM_FEEDBACK_BUFFER || target == GL_ATOMIC_COUNTER_BUFFER ||
           target == GL_PIXEL_PACK_BUFFER;
}

/* A deleted buffer's name may be reused: forget the attachments made under it
 * (called with gl4a_objs.lock held). */
static void tbo_forget_buffer(GLuint buffer)
{
    for (bool again = tbo_refs.count != 0; again;) {
        again = false;
        uint32_t tex;
        struct tbo_ref *r;
        GL4A_MAP_FOREACH(&tbo_refs, tex, r) {
            if (r->buffer == buffer) {
                free(gl4a_map_remove(&tbo_refs, tex));
                again = true; /* removal may reorder the table */
                break;
            }
        }
    }
}

GLuint *gl4a_buffer_binding(struct gl4a_context *ctx, GLenum target)
{
    switch (target) {
    case GL_ARRAY_BUFFER: return &ctx->array_buffer;
    case GL_PIXEL_PACK_BUFFER: return &ctx->pixel_pack_buffer;
    case GL_PIXEL_UNPACK_BUFFER: return &ctx->pixel_unpack_buffer;
    case GL_COPY_READ_BUFFER: return &ctx->copy_read_buffer;
    case GL_COPY_WRITE_BUFFER: return &ctx->copy_write_buffer;
    case GL_DRAW_INDIRECT_BUFFER: return &ctx->draw_indirect_buffer;
    case GL_DISPATCH_INDIRECT_BUFFER: return &ctx->dispatch_indirect_buffer;
    case GL_UNIFORM_BUFFER: return &ctx->uniform_buffer;
    case GL_SHADER_STORAGE_BUFFER: return &ctx->shader_storage_buffer;
    case GL_TRANSFORM_FEEDBACK_BUFFER: return &ctx->transform_feedback_buffer;
    case GL_ATOMIC_COUNTER_BUFFER: return &ctx->atomic_counter_buffer;
    case GL_TEXTURE_BUFFER: return &ctx->texture_buffer;
    case GL_QUERY_BUFFER: return &ctx->query_buffer;
    }
    return NULL;
}

/* Element array bindings live in the VAO; ask the driver. */
static GLuint bound_buffer(struct gl4a_context *ctx, GLenum target)
{
    if (target == GL_ELEMENT_ARRAY_BUFFER) {
        GLint v = 0;
        gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &v);
        return v;
    }
    GLuint *b = gl4a_buffer_binding(ctx, target);
    return b ? *b : 0;
}

void GL4A_APIENTRY glBindBuffer(GLenum target, GLuint buffer)
{
    GET_CTX();
    if (target == GL_QUERY_BUFFER) {
        ctx->query_buffer = buffer;
        return; /* ARB_query_buffer_object has no ES equivalent */
    }
    GLuint *b = gl4a_buffer_binding(ctx, target);
    if (b)
        *b = buffer;
    if (buffer) {
        struct gl4a_buffer *bo = gl4a_buffer_get(buffer, true);
        if (gpu_write_target(target))
            shadow_drop(bo, true);
    }
    gl4a_es.glBindBuffer(target, buffer);
}

void GL4A_APIENTRY glBindBufferBase(GLenum target, GLuint index, GLuint buffer)
{
    GET_CTX();
    GLuint *b = gl4a_buffer_binding(ctx, target);
    if (b)
        *b = buffer;
    if (buffer) {
        struct gl4a_buffer *bo = gl4a_buffer_get(buffer, true);
        if (gpu_write_target(target))
            shadow_drop(bo, true);
    }
    if (target == GL_SHADER_STORAGE_BUFFER && index < GL4A_MAX_SSBO_BINDINGS)
        ctx->ssbo[index] = (struct gl4a_range){ buffer, 0, 0 };
    gl4a_es.glBindBufferBase(target, index, buffer);
}

void GL4A_APIENTRY glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset,
                                     GLsizeiptr size)
{
    GET_CTX();
    GLuint *b = gl4a_buffer_binding(ctx, target);
    if (b)
        *b = buffer;
    if (buffer) {
        struct gl4a_buffer *bo = gl4a_buffer_get(buffer, true);
        if (gpu_write_target(target))
            shadow_drop(bo, true);
    }
    if (target == GL_SHADER_STORAGE_BUFFER && index < GL4A_MAX_SSBO_BINDINGS)
        ctx->ssbo[index] = (struct gl4a_range){ buffer, offset, size };
    gl4a_es.glBindBufferRange(target, index, buffer, offset, size);
}

void GL4A_APIENTRY glBindBuffersBase(GLenum target, GLuint first, GLsizei count,
                                     const GLuint *buffers)
{
    for (GLsizei i = 0; i < count; i++)
        glBindBufferBase(target, first + i, buffers ? buffers[i] : 0);
}

void GL4A_APIENTRY glBindBuffersRange(GLenum target, GLuint first, GLsizei count,
                                      const GLuint *buffers, const GLintptr *offsets,
                                      const GLsizeiptr *sizes)
{
    for (GLsizei i = 0; i < count; i++) {
        if (buffers && buffers[i])
            glBindBufferRange(target, first + i, buffers[i], offsets[i], sizes[i]);
        else
            glBindBufferBase(target, first + i, 0);
    }
}

void GL4A_APIENTRY glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
    GET_CTX();
    for (GLsizei i = 0; i < n; i++) {
        if (!buffers[i])
            continue;
        for (int t = 0; t < 14; t++) {
            static const GLenum targets[] = {
                GL_ARRAY_BUFFER, GL_PIXEL_PACK_BUFFER, GL_PIXEL_UNPACK_BUFFER,
                GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, GL_DRAW_INDIRECT_BUFFER,
                GL_DISPATCH_INDIRECT_BUFFER, GL_UNIFORM_BUFFER, GL_SHADER_STORAGE_BUFFER,
                GL_TRANSFORM_FEEDBACK_BUFFER, GL_ATOMIC_COUNTER_BUFFER, GL_TEXTURE_BUFFER,
                GL_QUERY_BUFFER, GL_ARRAY_BUFFER };
            GLuint *b = gl4a_buffer_binding(ctx, targets[t]);
            if (b && *b == buffers[i])
                *b = 0;
        }
        /* the internal texel buffer views are re-pointed if the name is reused */
        for (int k = 0; k < GL4A_SSBO_TBO_UNITS; k++)
            if (ctx->ssbo_tex_range[k].buffer == buffers[i])
                ctx->ssbo_tex_range[k].buffer = (GLuint)-1;
        if (ctx->indirect_tex_range.buffer == buffers[i])
            ctx->indirect_tex_range.buffer = (GLuint)-1;
        pthread_mutex_lock(&gl4a_objs.lock);
        struct gl4a_buffer *b = gl4a_map_remove(&gl4a_objs.buffers, buffers[i]);
        tbo_forget_buffer(buffers[i]);
        pthread_mutex_unlock(&gl4a_objs.lock);
        if (b) {
            free(b->shadow_map);
            free(b->shadow);
            free(b);
        }
    }
    gl4a_es.glDeleteBuffers(n, buffers);
}

void GL4A_APIENTRY glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    GET_CTX();
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), true);
    if (b) {
        if (b->immutable) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glBufferData on immutable buffer");
            return;
        }
        b->size = size;
        b->usage = usage;
        b->mapped = false;
        b->shadow_mapped = false;
    }
    GL4A_TRACE("buffer data %s size %ld %s", gl4a_enum_str(target), (long)size, data ? "data" : "null");
    /* Desktop usages STREAM_READ etc. are all valid in ES 3. */
    gl4a_es.glBufferData(target, size, data, usage);
    if (b) {
        shadow_respecified(b, size, data, usage);
        b->use_mark = gl4a_draw_count;
        gl4a_buffer_written(b->name);
    }
}

void GL4A_APIENTRY glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    GET_CTX();
    GL4A_TRACE("buffer subdata %s offset %ld size %ld (buffer size %ld)", gl4a_enum_str(target),
               (long)offset, (long)size, (long)(gl4a_buffer_get(bound_buffer(ctx, target), false) ?
               gl4a_buffer_get(bound_buffer(ctx, target), false)->size : -1));
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    if (b && b->shadow_mapped) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glBufferSubData on a mapped buffer");
        return;
    }
    if (shadow_valid(b) && !b->mapped && data && offset >= 0 && size > 0 &&
        offset + size <= b->size) {
        memcpy(b->shadow + offset, data, size);
        shadow_upload(b, target, offset, size);
    } else {
        gl4a_es.glBufferSubData(target, offset, size, data);
        if (b)
            b->use_mark = gl4a_draw_count;
    }
    if (b)
        gl4a_buffer_written(b->name);
}

void GL4A_APIENTRY glCopyBufferSubData(GLenum readTarget, GLenum writeTarget, GLintptr readOffset,
                                       GLintptr writeOffset, GLsizeiptr size)
{
    GET_CTX();
    if (gl4a_buffer_shadow_mapped(bound_buffer(ctx, readTarget)) ||
        gl4a_buffer_shadow_mapped(bound_buffer(ctx, writeTarget))) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glCopyBufferSubData with a mapped buffer");
        return;
    }
    gl4a_es.glCopyBufferSubData(readTarget, writeTarget, readOffset, writeOffset, size);
    shadow_drop(gl4a_buffer_get(bound_buffer(ctx, writeTarget), false), false);
    gl4a_buffer_written(bound_buffer(ctx, writeTarget));
}

void GL4A_APIENTRY glBufferStorage(GLenum target, GLsizeiptr size, const void *data,
                                   GLbitfield flags)
{
    GET_CTX();
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), true);
    if (!b) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glBufferStorage: no buffer bound");
        return;
    }
    if (b->immutable) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glBufferStorage on immutable buffer");
        return;
    }
    b->size = size;
    b->immutable = true;
    b->storage_flags = flags;
    shadow_drop(b, true); /* immutable storage cannot be re-specified */
    if (gl4a_es.glBufferStorageEXT) {
        gl4a_es.glBufferStorageEXT(target, size, data, flags);
    } else {
        if (flags & GL_MAP_PERSISTENT_BIT)
            GL4A_WARN_ONCE("persistent buffer mappings need GL_EXT_buffer_storage");
        gl4a_es.glBufferData(target, size, data,
                             (flags & GL_DYNAMIC_STORAGE_BIT) ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    }
    gl4a_buffer_written(b->name);
}

void *GL4A_APIENTRY glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length,
                                     GLbitfield access)
{
    GET_CTX(NULL);
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    GL4A_TRACE("map %s offset %ld length %ld access 0x%x", gl4a_enum_str(target), (long)offset,
               (long)length, access);
    if (b && b->shadow_mapped) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glMapBufferRange on a mapped buffer");
        return NULL;
    }
    if (b && b->shadow && (access & GL_MAP_PERSISTENT_BIT))
        shadow_drop(b, true); /* coherent writes would bypass the copy */
    /* unsynchronized and whole-buffer-invalidating maps are cheap in the driver
     * (no wait, or new storage): map it, and let the copy go */
    if (b && (access & GL_MAP_WRITE_BIT) &&
        (access & (GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_BUFFER_BIT)))
        shadow_drop(b, false);
    if (shadow_valid(b) && !b->mapped && offset >= 0 && length > 0 && offset + length <= b->size &&
        (access & (GL_MAP_READ_BIT | GL_MAP_WRITE_BIT)) &&
        !(access & ~(GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT |
                     GL_MAP_FLUSH_EXPLICIT_BIT)) &&
        !((access & GL_MAP_READ_BIT) && (access & (GL_MAP_INVALIDATE_RANGE_BIT |
                                                   GL_MAP_INVALIDATE_BUFFER_BIT |
                                                   GL_MAP_UNSYNCHRONIZED_BIT))) &&
        !((access & GL_MAP_FLUSH_EXPLICIT_BIT) && !(access & GL_MAP_WRITE_BIT))) {
        /* map the CPU copy: reads need no wait, writes are uploaded on unmap */
        b->mapped = true;
        b->shadow_mapped = true;
        b->map_write = (access & GL_MAP_WRITE_BIT) != 0;
        b->map_access = access;
        b->map_flags = access;
        b->map_offset = offset;
        b->map_length = length;
        b->map_ptr = b->shadow + offset;
        return b->map_ptr;
    }
    void *p = gl4a_es.glMapBufferRange(target, offset, length, access);
    if (b && p) {
        b->mapped = true;
        b->map_write = (access & GL_MAP_WRITE_BIT) != 0;
        b->map_access = access;
        b->map_offset = offset;
        b->map_length = length;
        b->map_ptr = p;
    }
    return p;
}

void *GL4A_APIENTRY glMapBuffer(GLenum target, GLenum access)
{
    GET_CTX(NULL);
    GLint64 size = 0;
    gl4a_es.glGetBufferParameteri64v(target, GL_BUFFER_SIZE, &size);
    GLbitfield bits;
    switch (access) {
    case GL_READ_ONLY: bits = GL_MAP_READ_BIT; break;
    case GL_WRITE_ONLY: bits = GL_MAP_WRITE_BIT; break;
    case GL_READ_WRITE: bits = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT; break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glMapBuffer(%s)", gl4a_enum_str(access));
        return NULL;
    }
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    if (b && (b->storage_flags & GL_MAP_PERSISTENT_BIT) && b->immutable)
        bits |= b->storage_flags & (GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT);
    void *p = glMapBufferRange(target, 0, (GLsizeiptr)size, bits);
    if (b && p)
        b->map_access = access; /* remembered for GL_BUFFER_ACCESS */
    return p;
}

void GL4A_APIENTRY glFlushMappedBufferRange(GLenum target, GLintptr offset, GLsizeiptr length)
{
    GET_CTX();
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    if (b && b->shadow_mapped) {
        if (!(b->map_flags & GL_MAP_FLUSH_EXPLICIT_BIT))
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glFlushMappedBufferRange: not explicit");
        else if (offset < 0 || length < 0 || offset + length > b->map_length)
            gl4a_set_error(ctx, GL_INVALID_VALUE, "glFlushMappedBufferRange: bad range");
        return; /* the whole mapped range is uploaded on unmap */
    }
    gl4a_es.glFlushMappedBufferRange(target, offset, length);
}

void GL4A_APIENTRY glGetBufferPointerv(GLenum target, GLenum pname, void **params)
{
    GET_CTX();
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    if (b && b->shadow_mapped && pname == GL_BUFFER_MAP_POINTER) {
        *params = b->map_ptr;
        return;
    }
    gl4a_es.glGetBufferPointerv(target, pname, params);
}

GLboolean GL4A_APIENTRY glUnmapBuffer(GLenum target)
{
    GET_CTX(GL_FALSE);
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    bool wrote = false;
    if (b) {
        wrote = b->mapped && b->map_write;
        b->mapped = false;
        b->map_ptr = NULL;
    }
    if (b && b->shadow_mapped) {
        b->shadow_mapped = false;
        if (wrote) {
            if (shadow_valid(b))
                shadow_upload(b, target, b->map_offset, b->map_length);
            else /* the rest of the copy went stale meanwhile */
                gl4a_es.glBufferSubData(target, b->map_offset, b->map_length,
                                        b->shadow + b->map_offset);
            gl4a_buffer_written(b->name);
        }
        if (b->no_shadow) { /* dropped while mapped */
            free(b->shadow);
            b->shadow = NULL;
        }
        return GL_TRUE;
    }
    GLboolean ok = gl4a_es.glUnmapBuffer(target);
    if (b)
        b->use_mark = gl4a_draw_count;
    if (wrote)
        gl4a_buffer_written(b->name);
    return ok;
}

void GL4A_APIENTRY glGetBufferParameteriv(GLenum target, GLenum pname, GLint *params)
{
    GET_CTX();
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    switch (pname) {
    case GL_BUFFER_ACCESS:
        *params = b && b->mapped && b->map_access <= GL_READ_WRITE && b->map_access >= GL_READ_ONLY
                      ? (GLint)b->map_access : GL_READ_WRITE;
        return;
    case GL_BUFFER_IMMUTABLE_STORAGE:
        *params = b && b->immutable;
        return;
    case GL_BUFFER_STORAGE_FLAGS:
        *params = b ? (GLint)b->storage_flags : 0;
        return;
    }
    if (b && b->shadow_mapped) {
        switch (pname) {
        case GL_BUFFER_MAPPED: *params = GL_TRUE; return;
        case GL_BUFFER_ACCESS_FLAGS: *params = (GLint)b->map_flags; return;
        case GL_BUFFER_MAP_OFFSET: *params = (GLint)b->map_offset; return;
        case GL_BUFFER_MAP_LENGTH: *params = (GLint)b->map_length; return;
        }
    }
    gl4a_es.glGetBufferParameteriv(target, pname, params);
}

void GL4A_APIENTRY glGetBufferParameteri64v(GLenum target, GLenum pname, GLint64 *params)
{
    GET_CTX();
    switch (pname) {
    case GL_BUFFER_ACCESS: case GL_BUFFER_IMMUTABLE_STORAGE: case GL_BUFFER_STORAGE_FLAGS: {
        GLint v;
        glGetBufferParameteriv(target, pname, &v);
        *params = v;
        return;
    }
    }
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    if (b && b->shadow_mapped) {
        switch (pname) {
        case GL_BUFFER_MAPPED: *params = GL_TRUE; return;
        case GL_BUFFER_ACCESS_FLAGS: *params = b->map_flags; return;
        case GL_BUFFER_MAP_OFFSET: *params = b->map_offset; return;
        case GL_BUFFER_MAP_LENGTH: *params = b->map_length; return;
        }
    }
    gl4a_es.glGetBufferParameteri64v(target, pname, params);
}

/* Internal mapping used by pixel transfers through PBOs. */
void *gl4a_map_buffer_for_read(struct gl4a_context *ctx, GLenum target, GLintptr off,
                               GLsizeiptr len)
{
    GLint64 size = 0;
    gl4a_es.glGetBufferParameteri64v(target, GL_BUFFER_SIZE, &size);
    if (off < 0 || off + len > size)
        len = size - off;
    if (len <= 0)
        return NULL;
    return gl4a_es.glMapBufferRange(target, off, len, GL_MAP_READ_BIT);
}

void gl4a_unmap_buffer_internal(struct gl4a_context *ctx, GLenum target)
{
    gl4a_es.glUnmapBuffer(target);
}

void GL4A_APIENTRY glGetBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, void *data)
{
    GET_CTX();
    if (size <= 0)
        return;
    struct gl4a_buffer *b = gl4a_buffer_get(bound_buffer(ctx, target), false);
    if (shadow_valid(b) && !b->mapped && offset >= 0 && offset + size <= b->size) {
        memcpy(data, b->shadow + offset, size);
        return;
    }
    /* ES can only read through a mapping: immutable storage without GL_MAP_READ_BIT
     * or a buffer that is already mapped is copied to a scratch buffer first */
    bool copy = b && (b->mapped || (b->immutable && !(b->storage_flags & GL_MAP_READ_BIT)));
    if (!copy) {
        void *p = gl4a_es.glMapBufferRange(target, offset, size, GL_MAP_READ_BIT);
        if (p) {
            memcpy(data, p, size);
            gl4a_es.glUnmapBuffer(target);
            return;
        }
        gl4a_stash_es_error(ctx);
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetBufferSubData: cannot map buffer");
        return;
    }
    GLuint scratch = 0;
    GLint prev_read = 0, prev_write = 0;
    gl4a_es.glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &prev_read);
    gl4a_es.glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &prev_write);
    gl4a_es.glGenBuffers(1, &scratch);
    gl4a_es.glBindBuffer(GL_COPY_WRITE_BUFFER, scratch);
    gl4a_es.glBufferData(GL_COPY_WRITE_BUFFER, size, NULL, GL_STREAM_READ);
    gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, b->name);
    gl4a_es.glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, offset, 0, size);
    void *p = gl4a_es.glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, size, GL_MAP_READ_BIT);
    if (p) {
        memcpy(data, p, size);
        gl4a_es.glUnmapBuffer(GL_COPY_WRITE_BUFFER);
    } else {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetBufferSubData: cannot read buffer");
    }
    gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, prev_read);
    gl4a_es.glBindBuffer(GL_COPY_WRITE_BUFFER, prev_write);
    gl4a_es.glDeleteBuffers(1, &scratch);
}

/* ------------------------------------------------------------ clears */

static void clear_buffer(struct gl4a_context *ctx, GLenum target, GLenum internalformat,
                         GLintptr offset, GLsizeiptr size, GLenum format, GLenum type,
                         const void *data)
{
    const struct gl4a_format_info *fmt = gl4a_format_lookup(internalformat);
    if (!fmt || (fmt->flags & GL4A_FMT_COMPRESSED)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glClearBufferData format %s",
                       gl4a_enum_str(internalformat));
        return;
    }
    /* Texel size in a buffer is that of the desktop format (no RGB->RGBA padding). */
    GLenum tf = fmt->format, tt = fmt->type;
    if (fmt->flags & GL4A_FMT_EXPANDED)
        tf = fmt->base;
    if (internalformat >= GL_R16 && internalformat <= GL_RG16)
        tt = GL_UNSIGNED_SHORT;
    if (internalformat == GL_RGBA16 || internalformat == GL_RGB16)
        tt = GL_UNSIGNED_SHORT;
    int texel = gl4a_pixel_bytes(tf, tt);
    if (!texel || offset % texel || size % texel) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glClearBufferData alignment");
        return;
    }
    uint8_t pattern[32] = { 0 };
    if (data) {
        struct gl4a_image si = { (void *)data, format, type, 0, 0, false };
        struct gl4a_image di = { pattern, tf, tt, 0, 0, false };
        if (!gl4a_convert_image(&si, &di, 1, 1, 1)) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glClearBufferData conversion");
            return;
        }
    }
    if (size <= 0) {
        GLint64 s = 0;
        gl4a_es.glGetBufferParameteri64v(target, GL_BUFFER_SIZE, &s);
        size = s - offset;
    }
    GLuint name = bound_buffer(ctx, target);
    shadow_drop(gl4a_buffer_get(name, false), false);
    if (name && gl4a_compute_available() &&
        gl4a_compute_fill_buffer(ctx, name, offset, size, pattern, texel))
        return;
    uint8_t *p = gl4a_es.glMapBufferRange(target, offset, size,
                                          GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
    if (!p) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glClearBufferData: cannot map buffer");
        return;
    }
    for (GLsizeiptr i = 0; i < size; i += texel)
        memcpy(p + i, pattern, texel);
    gl4a_es.glUnmapBuffer(target);
    gl4a_buffer_written(name);
}

void GL4A_APIENTRY glClearBufferData(GLenum target, GLenum internalformat, GLenum format,
                                     GLenum type, const void *data)
{
    GET_CTX();
    clear_buffer(ctx, target, internalformat, 0, 0, format, type, data);
}

void GL4A_APIENTRY glClearBufferSubData(GLenum target, GLenum internalformat, GLintptr offset,
                                        GLsizeiptr size, GLenum format, GLenum type,
                                        const void *data)
{
    GET_CTX();
    if (size == 0)
        return;
    clear_buffer(ctx, target, internalformat, offset, size, format, type, data);
}

void GL4A_APIENTRY glInvalidateBufferData(GLuint buffer)
{
    (void)buffer;
}

void GL4A_APIENTRY glInvalidateBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr length)
{
}
