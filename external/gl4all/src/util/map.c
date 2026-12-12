/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Open-addressing uint32 -> pointer map (key 0 is reserved as "empty"). */
#include "gl4a_internal.h"

#include <stdlib.h>

static inline uint32_t hash32(uint32_t k)
{
    k ^= k >> 16;
    k *= 0x7feb352dU;
    k ^= k >> 15;
    k *= 0x846ca68bU;
    k ^= k >> 16;
    return k;
}

void *gl4a_map_get(const struct gl4a_map *m, uint32_t key)
{
    if (!m->cap || key == 0)
        return NULL;
    uint32_t mask = m->cap - 1;
    for (uint32_t i = hash32(key) & mask;; i = (i + 1) & mask) {
        if (m->keys[i] == key)
            return m->vals[i];
        if (m->keys[i] == 0)
            return NULL;
    }
}

static void insert(struct gl4a_map *m, uint32_t key, void *val)
{
    uint32_t mask = m->cap - 1;
    for (uint32_t i = hash32(key) & mask;; i = (i + 1) & mask) {
        if (m->keys[i] == key || m->keys[i] == 0) {
            if (m->keys[i] == 0)
                m->count++;
            m->keys[i] = key;
            m->vals[i] = val;
            return;
        }
    }
}

static void grow(struct gl4a_map *m)
{
    struct gl4a_map old = *m;
    m->cap = old.cap ? old.cap * 2 : 64;
    m->keys = calloc(m->cap, sizeof(uint32_t));
    m->vals = calloc(m->cap, sizeof(void *));
    m->count = 0;
    for (uint32_t i = 0; i < old.cap; i++)
        if (old.keys[i])
            insert(m, old.keys[i], old.vals[i]);
    free(old.keys);
    free(old.vals);
}

void gl4a_map_put(struct gl4a_map *m, uint32_t key, void *val)
{
    if (key == 0)
        return;
    if ((m->count + 1) * 4 >= m->cap * 3)
        grow(m);
    insert(m, key, val);
}

void *gl4a_map_remove(struct gl4a_map *m, uint32_t key)
{
    if (!m->cap || key == 0)
        return NULL;
    uint32_t mask = m->cap - 1;
    uint32_t i = hash32(key) & mask;
    while (m->keys[i] != key) {
        if (m->keys[i] == 0)
            return NULL;
        i = (i + 1) & mask;
    }
    void *val = m->vals[i];
    m->keys[i] = 0;
    m->vals[i] = NULL;
    m->count--;
    /* Re-insert the rest of the cluster (backward-shift deletion). */
    for (uint32_t j = (i + 1) & mask; m->keys[j]; j = (j + 1) & mask) {
        uint32_t k = m->keys[j];
        void *v = m->vals[j];
        m->keys[j] = 0;
        m->vals[j] = NULL;
        m->count--;
        insert(m, k, v);
    }
    return val;
}

void gl4a_map_free(struct gl4a_map *m)
{
    free(m->keys);
    free(m->vals);
    m->keys = NULL;
    m->vals = NULL;
    m->cap = m->count = 0;
}
