/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Persistent cache for shader compile results and linked program binaries.
 *
 * Entries live in $GL4ALL_SHADER_CACHE_DIR (default $XDG_CACHE_HOME/gl4all or
 * ~/.cache/gl4all), one file per 128-bit key, written atomically. Keys always
 * include the GL4ALL version and the driver identification, so driver updates
 * invalidate everything. GL4ALL_SHADER_CACHE=0 disables the cache. */
#include "shader_cache.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static pthread_once_t once = PTHREAD_ONCE_INIT;
static char cache_dir[512];
static bool enabled;

static void mkdirs(const char *path)
{
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0700);
            *p = '/';
        }
    }
    mkdir(tmp, 0700);
}

static void init(void)
{
    if (!gl4a_env_bool("GL4ALL_SHADER_CACHE", true))
        return;
    const char *dir = gl4a_getenv("GL4ALL_SHADER_CACHE_DIR");
    if (dir) {
        snprintf(cache_dir, sizeof(cache_dir), "%s", dir);
    } else {
        const char *xdg = gl4a_getenv("XDG_CACHE_HOME");
        const char *home = gl4a_getenv("HOME");
        if (xdg)
            snprintf(cache_dir, sizeof(cache_dir), "%s/gl4all", xdg);
        else if (home)
            snprintf(cache_dir, sizeof(cache_dir), "%s/.cache/gl4all", home);
        else
            return;
    }
    mkdirs(cache_dir);
    struct stat st;
    enabled = stat(cache_dir, &st) == 0 && S_ISDIR(st.st_mode) && access(cache_dir, W_OK) == 0;
    GL4A_DEBUG("shader cache: %s (%s)", cache_dir, enabled ? "enabled" : "unavailable");
}

bool gl4a_cache_enabled(void)
{
    pthread_once(&once, init);
    return enabled;
}

/* ------------------------------------------------------------ hashing */

void gl4a_hash_init(struct gl4a_hash *h)
{
    h->a = 0xcbf29ce484222325ull;
    h->b = 0x84222325cbf29ce4ull ^ 0x9e3779b97f4a7c15ull;
}

void gl4a_hash_bytes(struct gl4a_hash *h, const void *data, size_t n)
{
    const uint8_t *p = data;
    uint64_t a = h->a, b = h->b;
    for (size_t i = 0; i < n; i++) {
        a = (a ^ p[i]) * 0x100000001b3ull;
        b = (b ^ p[i]) * 0x00000100000001b3ull + 0x9e3779b97f4a7c15ull;
        b ^= b >> 29;
    }
    h->a = a;
    h->b = b;
}

void gl4a_hash_str(struct gl4a_hash *h, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    gl4a_hash_bytes(h, &n, sizeof(n)); /* length-prefixed: no ambiguity */
    if (n)
        gl4a_hash_bytes(h, s, n);
}

void gl4a_hash_u32(struct gl4a_hash *h, uint32_t v)
{
    gl4a_hash_bytes(h, &v, sizeof(v));
}

/* Every key starts with the implementation and driver identity. */
void gl4a_hash_begin(struct gl4a_hash *h, const char *kind)
{
    gl4a_hash_init(h);
    gl4a_hash_str(h, kind);
    gl4a_hash_str(h, GL4ALL_VERSION);
    gl4a_hash_str(h, __DATE__ " " __TIME__); /* development builds change often */
    gl4a_hash_str(h, gl4a_caps.es_vendor);
    gl4a_hash_str(h, gl4a_caps.es_renderer);
    gl4a_hash_str(h, gl4a_caps.es_version);
    gl4a_hash_u32(h, (uint32_t)gl4a_caps.essl_version);
    gl4a_hash_u32(h, (uint32_t)(gl4a_caps.gl_major * 10 + gl4a_caps.gl_minor));
    /* driver features that change the translation (GL4ALL_HIDE_ES_EXTENSIONS and
     * GL4ALL_PROMOTE_R16F can change them on the same driver) */
    gl4a_hash_u32(h, gl4a_caps.r16f_as_r32f | gl4a_caps.r16f_as_rgba16f << 1 |
                     gl4a_caps.texture_norm16 << 2 | gl4a_caps.ssbo_texel_buffers << 3);
    const char *hidden = gl4a_getenv("GL4ALL_HIDE_ES_EXTENSIONS");
    gl4a_hash_str(h, hidden ? hidden : "");
}

static void key_path(const struct gl4a_hash *key, char *out, size_t n)
{
    snprintf(out, n, "%s/%016llx%016llx", cache_dir, (unsigned long long)key->a,
             (unsigned long long)key->b);
}

/* ------------------------------------------------------------ storage */

bool gl4a_cache_load(const struct gl4a_hash *key, void **data, size_t *size)
{
    if (!gl4a_cache_enabled())
        return false;
    char path[600];
    key_path(key, path, sizeof(path));
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0 || st.st_size > (64 << 20)) {
        close(fd);
        return false;
    }
    void *buf = malloc(st.st_size);
    ssize_t got = 0;
    while (got < st.st_size) {
        ssize_t r = read(fd, (char *)buf + got, st.st_size - got);
        if (r <= 0)
            break;
        got += r;
    }
    close(fd);
    if (got != st.st_size) {
        free(buf);
        return false;
    }
    *data = buf;
    *size = (size_t)st.st_size;
    return true;
}

void gl4a_cache_store(const struct gl4a_hash *key, const void *data, size_t size)
{
    if (!gl4a_cache_enabled() || !size)
        return;
    char path[600], tmp[640];
    key_path(key, path, sizeof(path));
    snprintf(tmp, sizeof(tmp), "%s.%d.%lx.tmp", path, getpid(), (unsigned long)pthread_self());
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return;
    size_t done = 0;
    while (done < size) {
        ssize_t w = write(fd, (const char *)data + done, size - done);
        if (w <= 0)
            break;
        done += (size_t)w;
    }
    close(fd);
    if (done != size || rename(tmp, path) != 0)
        unlink(tmp);
}

/* ------------------------------------------------------------ record helpers */

void gl4a_blob_init(struct gl4a_blob *b)
{
    memset(b, 0, sizeof(*b));
}

void gl4a_blob_put(struct gl4a_blob *b, const void *data, size_t n)
{
    if (b->size + n > b->cap) {
        b->cap = (b->size + n) * 2 + 64;
        b->data = realloc(b->data, b->cap);
    }
    memcpy(b->data + b->size, data, n);
    b->size += n;
}

void gl4a_blob_put_u32(struct gl4a_blob *b, uint32_t v)
{
    gl4a_blob_put(b, &v, sizeof(v));
}

void gl4a_blob_put_str(struct gl4a_blob *b, const char *s)
{
    uint32_t n = s ? (uint32_t)strlen(s) : 0;
    gl4a_blob_put_u32(b, n);
    if (n)
        gl4a_blob_put(b, s, n);
}

bool gl4a_blob_get(struct gl4a_reader *r, void *out, size_t n)
{
    if (r->pos + n > r->size)
        return false;
    memcpy(out, r->data + r->pos, n);
    r->pos += n;
    return true;
}

bool gl4a_blob_get_u32(struct gl4a_reader *r, uint32_t *v)
{
    return gl4a_blob_get(r, v, sizeof(*v));
}

char *gl4a_blob_get_str(struct gl4a_reader *r)
{
    uint32_t n;
    if (!gl4a_blob_get_u32(r, &n) || r->pos + n > r->size)
        return NULL;
    char *s = malloc(n + 1);
    memcpy(s, r->data + r->pos, n);
    s[n] = 0;
    r->pos += n;
    return s;
}
