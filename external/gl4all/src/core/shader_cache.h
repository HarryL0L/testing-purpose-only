/* SPDX-License-Identifier: LGPL-3.0-or-later */
#pragma once

#include "gl4a_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

struct gl4a_hash {
    uint64_t a, b;
};

void gl4a_hash_init(struct gl4a_hash *h);
void gl4a_hash_begin(struct gl4a_hash *h, const char *kind);
void gl4a_hash_bytes(struct gl4a_hash *h, const void *data, size_t n);
void gl4a_hash_str(struct gl4a_hash *h, const char *s);
void gl4a_hash_u32(struct gl4a_hash *h, uint32_t v);

bool gl4a_cache_enabled(void);
bool gl4a_cache_load(const struct gl4a_hash *key, void **data, size_t *size);
void gl4a_cache_store(const struct gl4a_hash *key, const void *data, size_t size);

/* growable byte buffer + reader for cache records */
struct gl4a_blob {
    uint8_t *data;
    size_t size, cap;
};
struct gl4a_reader {
    const uint8_t *data;
    size_t size, pos;
};
void gl4a_blob_init(struct gl4a_blob *b);
void gl4a_blob_put(struct gl4a_blob *b, const void *data, size_t n);
void gl4a_blob_put_u32(struct gl4a_blob *b, uint32_t v);
void gl4a_blob_put_str(struct gl4a_blob *b, const char *s);
bool gl4a_blob_get(struct gl4a_reader *r, void *out, size_t n);
bool gl4a_blob_get_u32(struct gl4a_reader *r, uint32_t *v);
char *gl4a_blob_get_str(struct gl4a_reader *r);

#ifdef __cplusplus
}
#endif
