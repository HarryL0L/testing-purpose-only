/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Entry point lookup for glXGetProcAddress / gl4allGetProcAddress. */
#include "gl4a_internal.h"
#include "gl4a_procs.h"

#include <string.h>

void *gl4a_lookup_proc(const char *name)
{
    if (!name || name[0] != 'g' || name[1] != 'l')
        return NULL;
    unsigned lo = 0, hi = gl4a_num_procs;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        int c = strcmp(gl4a_procs[mid].name, name);
        if (c == 0)
            return (void *)gl4a_procs[mid].fn;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    /* OpenGL ES commands with no desktop counterpart (ES 3.2 core such as
     * glPrimitiveBoundingBox, or ES extensions) for ES-profile contexts: the
     * driver's own entry points */
    size_t n = strlen(name);
    static const char *const es_suffixes[] = { "OES", "EXT", "KHR", "ARM", "IMG", "QCOM", "NV" };
    bool es_ext = false;
    for (size_t i = 0; i < sizeof(es_suffixes) / sizeof(es_suffixes[0]); i++) {
        size_t k = strlen(es_suffixes[i]);
        es_ext = es_ext || (n > k && strcmp(name + n - k, es_suffixes[i]) == 0);
    }
    if (es_ext || !strcmp(name, "glPrimitiveBoundingBox") || !strcmp(name, "glBlendBarrier"))
        return gl4a_driver_proc(name);
    return NULL;
}

__attribute__((visibility("default"))) void *gl4allGetProcAddress(const char *name)
{
    return gl4a_lookup_proc(name);
}
