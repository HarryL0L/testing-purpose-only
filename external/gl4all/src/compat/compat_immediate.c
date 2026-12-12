/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: immediate mode (glBegin/glEnd), rectangles, legacy
 * vertex arrays, quads and polygons, raster position. */
#include "compat/compat.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ primitive conversion */

/* Quads, quad strips and polygons become triangles. GL takes the flat-shading
 * color of a quad from its last vertex and of a polygon from its first one, ES
 * from the last vertex of each triangle: the triangles are ordered to match.
 * Writes vertex indices (relative to the first vertex) to out (NULL: count only)
 * and returns how many. */
static unsigned triangulate(GLenum mode, unsigned n, uint32_t *out)
{
    /* smooth shading splits a quad along its first diagonal (0-2), as other
     * implementations do; the split matters only for color interpolation */
    bool flat = !gl4a_current || !gl4a_current->compat ||
                gl4a_current->compat->shade_model == GL_FLAT;
    unsigned k = 0;
#define TRI(a, b, c)                                                                        \
    do {                                                                                    \
        if (out) {                                                                          \
            out[k] = (a), out[k + 1] = (b), out[k + 2] = (c);                               \
        }                                                                                   \
        k += 3;                                                                             \
    } while (0)
    switch (mode) {
    case GL_QUADS:
        for (unsigned i = 0; i + 3 < n; i += 4) {
            if (flat) {
                TRI(i, i + 1, i + 3);
                TRI(i + 1, i + 2, i + 3);
            } else {
                TRI(i, i + 1, i + 2);
                TRI(i, i + 2, i + 3);
            }
        }
        break;
    case GL_QUAD_STRIP:
        for (unsigned i = 0; i + 3 < n; i += 2) {
            if (flat) {
                TRI(i, i + 1, i + 3);
                TRI(i + 2, i, i + 3);
            } else { /* like the independent quad (v0, v1, v3, v2) */
                TRI(i, i + 1, i + 3);
                TRI(i, i + 3, i + 2);
            }
        }
        break;
    case GL_POLYGON:
        for (unsigned i = 1; i + 1 < n; i++)
            TRI(i, i + 1, 0);
        break;
    }
#undef TRI
    return k;
}

static bool converted_mode(GLenum mode)
{
    return mode == GL_QUADS || mode == GL_QUAD_STRIP || mode == GL_POLYGON;
}

/* draws count indices from the internal element buffer, keeping the bound one */
static void draw_quad_indices(struct gl4a_context *ctx, const uint32_t *idx, unsigned count,
                              GLsizei instances)
{
    struct gl4a_compat *cs = ctx->compat;
    if (!count)
        return;
    if (!cs->quad_ebo)
        gl4a_es.glGenBuffers(1, &cs->quad_ebo);
    GLint prev = 0;
    gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prev);
    gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cs->quad_ebo);
    gl4a_es.glBufferData(GL_ELEMENT_ARRAY_BUFFER, count * sizeof(uint32_t), idx, GL_STREAM_DRAW);
    cs->internal_draw = true;
    if (instances == 1)
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, NULL);
    else
        glDrawElementsInstanced(GL_TRIANGLES, count, GL_UNSIGNED_INT, NULL, instances);
    cs->internal_draw = false;
    gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, prev);
}

bool gl4a_compat_draw_arrays(struct gl4a_context *ctx, GLenum mode, GLint first, GLsizei count,
                             GLsizei instances)
{
    if (!converted_mode(mode) || !ctx->compat)
        return false;
    if (count <= 0)
        return true;
    unsigned n = triangulate(mode, count, NULL);
    uint32_t *idx = malloc(n * sizeof(uint32_t) + 1);
    triangulate(mode, count, idx);
    for (unsigned i = 0; i < n; i++)
        idx[i] += first;
    draw_quad_indices(ctx, idx, n, instances);
    free(idx);
    return true;
}

bool gl4a_compat_draw_elements(struct gl4a_context *ctx, GLenum mode, GLsizei count, GLenum type,
                               const void *indices, GLsizei instances, GLint base_vertex)
{
    if (!converted_mode(mode) || !ctx->compat)
        return false;
    if (count <= 0)
        return true;
    int sz = type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4;
    GLint ebo = 0;
    gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ebo);
    const uint8_t *src = indices;
    if (ebo) {
        src = gl4a_map_buffer_for_read(ctx, GL_ELEMENT_ARRAY_BUFFER, (GLintptr)indices,
                                       (GLsizeiptr)count * sz);
        if (!src) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot read the element buffer");
            return true;
        }
    }
    uint32_t *in = malloc(count * sizeof(uint32_t));
    for (GLsizei i = 0; i < count; i++)
        in[i] = (sz == 1 ? src[i] : sz == 2 ? ((const uint16_t *)src)[i]
                                            : ((const uint32_t *)src)[i]) + base_vertex;
    if (ebo)
        gl4a_unmap_buffer_internal(ctx, GL_ELEMENT_ARRAY_BUFFER);
    unsigned n = triangulate(mode, count, NULL);
    uint32_t *idx = malloc(n * sizeof(uint32_t) + 1);
    triangulate(mode, count, idx);
    for (unsigned i = 0; i < n; i++)
        idx[i] = in[idx[i]];
    draw_quad_indices(ctx, idx, n, instances);
    free(idx);
    free(in);
    return true;
}

/* ------------------------------------------------------------ immediate mode */

void GL4A_APIENTRY glBegin(GLenum mode)
{
    COMPAT_CTX();
    if (cs->in_begin) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glBegin inside glBegin/glEnd");
        return;
    }
    if (mode > GL_POLYGON) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glBegin(%s)", gl4a_enum_str(mode));
        return;
    }
    cs->in_begin = true;
    cs->begin_mode = mode;
    cs->nverts = 0;
    cs->im_mask = 0;
}

void ff_emit_vertex(struct gl4a_compat *cs, float x, float y, float z, float w)
{
    if (!cs->in_begin)
        return; /* undefined outside glBegin/glEnd */
    if (cs->nverts == cs->cap_verts) {
        unsigned cap = cs->cap_verts ? cs->cap_verts * 2 : 256;
        float *v = realloc(cs->verts, (size_t)cap * IV_FLOATS * sizeof(float));
        if (!v)
            return;
        cs->verts = v;
        cs->cap_verts = cap;
    }
    float *d = cs->verts + (size_t)cs->nverts++ * IV_FLOATS;
    memcpy(d, cs->cur, sizeof(cs->cur));
    d[0] = x, d[1] = y, d[2] = z, d[3] = w;
}

static void vertex(float x, float y, float z, float w)
{
    COMPAT_CTX();
    ff_emit_vertex(cs, x, y, z, w);
}

#define VERTEX_FNS(suf, T)                                                                  \
    void GL4A_APIENTRY glVertex2##suf(T x, T y) { vertex(x, y, 0, 1); }                    \
    void GL4A_APIENTRY glVertex2##suf##v(const T *v) { vertex(v[0], v[1], 0, 1); }         \
    void GL4A_APIENTRY glVertex3##suf(T x, T y, T z) { vertex(x, y, z, 1); }               \
    void GL4A_APIENTRY glVertex3##suf##v(const T *v) { vertex(v[0], v[1], v[2], 1); }      \
    void GL4A_APIENTRY glVertex4##suf(T x, T y, T z, T w) { vertex(x, y, z, w); }          \
    void GL4A_APIENTRY glVertex4##suf##v(const T *v) { vertex(v[0], v[1], v[2], v[3]); }
VERTEX_FNS(s, GLshort)
VERTEX_FNS(i, GLint)
VERTEX_FNS(f, GLfloat)
VERTEX_FNS(d, GLdouble)

/* attribute slots of the immediate-mode vertex, with component counts and the
 * generic attribute each one feeds */
static const struct { int slot, n, attr; } im_attrs[] = {
    { IV_NORMAL, 3, FF_ATTR_NORMAL }, { IV_COLOR, 4, FF_ATTR_COLOR },
    { IV_COLOR2, 4, FF_ATTR_COLOR2 }, { IV_FOG, 1, FF_ATTR_FOG },
    { IV_TEX + 0, 4, FF_ATTR_TEX0 + 0 }, { IV_TEX + 4, 4, FF_ATTR_TEX0 + 1 },
    { IV_TEX + 8, 4, FF_ATTR_TEX0 + 2 }, { IV_TEX + 12, 4, FF_ATTR_TEX0 + 3 },
    { IV_TEX + 16, 4, FF_ATTR_TEX0 + 4 }, { IV_TEX + 20, 4, FF_ATTR_TEX0 + 5 },
    { IV_TEX + 24, 4, FF_ATTR_TEX0 + 6 }, { IV_TEX + 28, 4, FF_ATTR_TEX0 + 7 },
};

/* draws the vertices collected since glBegin */
static void flush_immediate(struct gl4a_context *ctx)
{
    struct gl4a_compat *cs = ctx->compat;
    GLenum mode = cs->begin_mode;
    unsigned n = cs->nverts;
    const uint32_t *order = NULL;
    uint32_t *tri = NULL;
    if (converted_mode(mode)) {
        unsigned k = triangulate(mode, n, NULL);
        tri = malloc(k * sizeof(uint32_t) + 1);
        triangulate(mode, n, tri);
        order = tri;
        n = k;
        mode = GL_TRIANGLES;
    }
    if (!n) {
        free(tri);
        return;
    }
    /* pack position plus the attributes given per vertex */
    int sel[GL4A_ARRAY_SIZE(im_attrs)], nsel = 0, stride = 4;
    for (unsigned a = 0; a < GL4A_ARRAY_SIZE(im_attrs); a++)
        if (cs->im_mask & ff_attr_bit(im_attrs[a].slot)) {
            sel[nsel++] = a;
            stride += im_attrs[a].n;
        }
    size_t need = (size_t)n * stride;
    if (need > cs->expand_cap) {
        free(cs->expand);
        cs->expand = malloc(need * sizeof(float));
        cs->expand_cap = cs->expand ? need : 0;
        if (!cs->expand) {
            free(tri);
            return;
        }
    }
    float *o = cs->expand;
    for (unsigned i = 0; i < n; i++) {
        const float *v = cs->verts + (size_t)(order ? order[i] : i) * IV_FLOATS;
        memcpy(o, v, 4 * sizeof(float));
        o += 4;
        for (int s = 0; s < nsel; s++) {
            memcpy(o, v + im_attrs[sel[s]].slot, im_attrs[sel[s]].n * sizeof(float));
            o += im_attrs[sel[s]].n;
        }
    }
    free(tri);

    GLint prev_vao = 0;
    gl4a_es.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    if (!cs->im_vao) {
        gl4a_es.glGenVertexArrays(1, &cs->im_vao);
        gl4a_es.glGenBuffers(1, &cs->im_vbo);
    }
    gl4a_es.glBindVertexArray(cs->im_vao);
    gl4a_es.glBindBuffer(GL_ARRAY_BUFFER, cs->im_vbo);
    gl4a_es.glBufferData(GL_ARRAY_BUFFER, need * sizeof(float), cs->expand, GL_STREAM_DRAW);
    GLsizei bytes = stride * sizeof(float);
    gl4a_es.glVertexAttribPointer(FF_ATTR_POS, 4, GL_FLOAT, GL_FALSE, bytes, NULL);
    gl4a_es.glEnableVertexAttribArray(FF_ATTR_POS);
    uintptr_t off = 4 * sizeof(float);
    unsigned on = 0;
    for (int s = 0; s < nsel; s++) {
        int a = sel[s];
        gl4a_es.glVertexAttribPointer(im_attrs[a].attr, im_attrs[a].n, GL_FLOAT, GL_FALSE, bytes,
                                      (const void *)off);
        off += im_attrs[a].n * sizeof(float);
        on |= 1u << a;
    }
    for (unsigned a = 0; a < GL4A_ARRAY_SIZE(im_attrs); a++) {
        if (on & (1u << a))
            gl4a_es.glEnableVertexAttribArray(im_attrs[a].attr);
        else
            gl4a_es.glDisableVertexAttribArray(im_attrs[a].attr);
    }
    gl4a_es.glBindBuffer(GL_ARRAY_BUFFER, ctx->array_buffer);
    cs->internal_draw = true;
    glDrawArrays(mode, 0, n);
    cs->internal_draw = false;
    gl4a_es.glBindVertexArray(prev_vao);
}

void GL4A_APIENTRY glEnd(void)
{
    COMPAT_CTX();
    if (!cs->in_begin) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glEnd without glBegin");
        return;
    }
    cs->in_begin = false;
    flush_immediate(ctx);
}

/* ------------------------------------------------------------ rectangles */

static void rect(float x1, float y1, float x2, float y2)
{
    COMPAT_CTX();
    if (cs->in_begin) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glRect inside glBegin/glEnd");
        return;
    }
    glBegin(GL_POLYGON);
    ff_emit_vertex(cs, x1, y1, 0, 1);
    ff_emit_vertex(cs, x2, y1, 0, 1);
    ff_emit_vertex(cs, x2, y2, 0, 1);
    ff_emit_vertex(cs, x1, y2, 0, 1);
    glEnd();
}

#define RECT_FNS(suf, T)                                                                    \
    void GL4A_APIENTRY glRect##suf(T x1, T y1, T x2, T y2) { rect(x1, y1, x2, y2); }       \
    void GL4A_APIENTRY glRect##suf##v(const T *a, const T *b) { rect(a[0], a[1], b[0], b[1]); }
RECT_FNS(s, GLshort)
RECT_FNS(i, GLint)
RECT_FNS(f, GLfloat)
RECT_FNS(d, GLdouble)

/* ------------------------------------------------------------ legacy vertex arrays */

static bool norm_type(GLenum type)
{
    return type != GL_FLOAT && type != GL_DOUBLE && type != GL_HALF_FLOAT;
}

static void array_pointer(GLuint attr, GLint size, GLenum type, GLboolean normalized,
                          GLsizei stride, const void *ptr)
{
    if (type == GL_DOUBLE) {
        GL4A_WARN_ONCE("GL_DOUBLE vertex arrays are not supported");
        return;
    }
    if (size == GL_BGRA) {
        GL4A_WARN_ONCE("GL_BGRA color arrays are not supported");
        size = 4;
    }
    glVertexAttribPointer(attr, size, type, normalized, stride, ptr);
}

void GL4A_APIENTRY glVertexPointer(GLint size, GLenum type, GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
    array_pointer(FF_ATTR_POS, size, type, GL_FALSE, stride, ptr);
}

void GL4A_APIENTRY glNormalPointer(GLenum type, GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
    array_pointer(FF_ATTR_NORMAL, 3, type, norm_type(type), stride, ptr);
}

void GL4A_APIENTRY glColorPointer(GLint size, GLenum type, GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
    array_pointer(FF_ATTR_COLOR, size, type, norm_type(type), stride, ptr);
}

void GL4A_APIENTRY glSecondaryColorPointer(GLint size, GLenum type, GLsizei stride,
                                           const void *ptr)
{
    COMPAT_CTX();
    array_pointer(FF_ATTR_COLOR2, size, type, norm_type(type), stride, ptr);
}

void GL4A_APIENTRY glFogCoordPointer(GLenum type, GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
    array_pointer(FF_ATTR_FOG, 1, type, GL_FALSE, stride, ptr);
}

void GL4A_APIENTRY glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
    array_pointer(FF_ATTR_TEX0 + cs->client_unit, size, type, GL_FALSE, stride, ptr);
}

void GL4A_APIENTRY glIndexPointer(GLenum type, GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
}

void GL4A_APIENTRY glEdgeFlagPointer(GLsizei stride, const void *ptr)
{
    COMPAT_CTX();
}

/* bit in client_arrays and generic attribute of a legacy array, -1 if none */
static int client_array(struct gl4a_compat *cs, GLenum array, unsigned *bit)
{
    switch (array) {
    case GL_VERTEX_ARRAY: *bit = 1; return FF_ATTR_POS;
    case GL_NORMAL_ARRAY: *bit = 2; return FF_ATTR_NORMAL;
    case GL_COLOR_ARRAY: *bit = 4; return FF_ATTR_COLOR;
    case GL_SECONDARY_COLOR_ARRAY: *bit = 8; return FF_ATTR_COLOR2;
    case GL_FOG_COORD_ARRAY: *bit = 16; return FF_ATTR_FOG;
    case GL_TEXTURE_COORD_ARRAY:
        *bit = 1u << (5 + cs->client_unit);
        return FF_ATTR_TEX0 + cs->client_unit;
    case GL_INDEX_ARRAY: case GL_EDGE_FLAG_ARRAY:
        *bit = 0;
        return -2;
    }
    return -1;
}

static void client_state(GLenum array, bool on)
{
    COMPAT_CTX();
    unsigned bit;
    int attr = client_array(cs, array, &bit);
    if (attr == -1) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "client state %s", gl4a_enum_str(array));
        return;
    }
    if (attr < 0)
        return;
    cs->client_arrays = on ? cs->client_arrays | bit : cs->client_arrays & ~bit;
    if (on)
        gl4a_es.glEnableVertexAttribArray(attr);
    else
        gl4a_es.glDisableVertexAttribArray(attr);
    /* a disabled array leaves the current value in use */
    if (!on && attr != FF_ATTR_POS)
        cs->cur_dirty = ~0u;
}

void GL4A_APIENTRY glEnableClientState(GLenum array) { client_state(array, true); }
void GL4A_APIENTRY glDisableClientState(GLenum array) { client_state(array, false); }

void GL4A_APIENTRY glClientActiveTexture(GLenum texture)
{
    COMPAT_CTX();
    if (texture < GL_TEXTURE0 || texture >= GL_TEXTURE0 + FF_MAX_UNITS) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glClientActiveTexture(%s)", gl4a_enum_str(texture));
        return;
    }
    cs->client_unit = texture - GL_TEXTURE0;
}

void GL4A_APIENTRY glInterleavedArrays(GLenum format, GLsizei stride, const void *pointer)
{
    COMPAT_CTX();
    /* components: texcoord, color (4ub = -4), normal, vertex */
    int tc = 0, c = 0, nrm = 0, v = 3;
    switch (format) {
    case GL_V2F: v = 2; break;
    case GL_V3F: break;
    case GL_C4UB_V2F: c = -4, v = 2; break;
    case GL_C4UB_V3F: c = -4; break;
    case GL_C3F_V3F: c = 3; break;
    case GL_N3F_V3F: nrm = 3; break;
    case GL_C4F_N3F_V3F: c = 4, nrm = 3; break;
    case GL_T2F_V3F: tc = 2; break;
    case GL_T4F_V4F: tc = 4, v = 4; break;
    case GL_T2F_C4UB_V3F: tc = 2, c = -4; break;
    case GL_T2F_C3F_V3F: tc = 2, c = 3; break;
    case GL_T2F_N3F_V3F: tc = 2, nrm = 3; break;
    case GL_T2F_C4F_N3F_V3F: tc = 2, c = 4, nrm = 3; break;
    case GL_T4F_C4F_N3F_V4F: tc = 4, c = 4, nrm = 3, v = 4; break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glInterleavedArrays(%s)", gl4a_enum_str(format));
        return;
    }
    int size = (tc + (c < 0 ? 1 : c) + nrm + v) * 4;
    if (!stride)
        stride = size;
    const char *p = pointer;
    glDisableClientState(GL_EDGE_FLAG_ARRAY);
    glDisableClientState(GL_INDEX_ARRAY);
    glDisableClientState(GL_SECONDARY_COLOR_ARRAY);
    glDisableClientState(GL_FOG_COORD_ARRAY);
    if (tc) {
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(tc, GL_FLOAT, stride, p);
        p += tc * 4;
    } else {
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    }
    if (c) {
        glEnableClientState(GL_COLOR_ARRAY);
        glColorPointer(c < 0 ? 4 : c, c < 0 ? GL_UNSIGNED_BYTE : GL_FLOAT, stride, p);
        p += c < 0 ? 4 : c * 4;
    } else {
        glDisableClientState(GL_COLOR_ARRAY);
    }
    if (nrm) {
        glEnableClientState(GL_NORMAL_ARRAY);
        glNormalPointer(GL_FLOAT, stride, p);
        p += 12;
    } else {
        glDisableClientState(GL_NORMAL_ARRAY);
    }
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(v, GL_FLOAT, stride, p);
}

/* glArrayElement: reads the enabled arrays from client memory or buffers */
static void fetch(GLuint attr, GLint i, float *out, int *n)
{
    GLint enabled = 0, size = 4, type = GL_FLOAT, stride = 0, norm = 0, buf = 0;
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
    *n = 0;
    if (!enabled)
        return;
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_SIZE, &size);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_TYPE, &type);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &stride);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &norm);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &buf);
    void *ptr = NULL;
    gl4a_es.glGetVertexAttribPointerv(attr, GL_VERTEX_ATTRIB_ARRAY_POINTER, &ptr);
    int tsz = type == GL_BYTE || type == GL_UNSIGNED_BYTE ? 1
              : type == GL_SHORT || type == GL_UNSIGNED_SHORT || type == GL_HALF_FLOAT ? 2 : 4;
    if (!stride)
        stride = tsz * size;
    const uint8_t *src;
    GLint prev = 0;
    if (buf) {
        gl4a_es.glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &prev);
        gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, buf);
        src = gl4a_es.glMapBufferRange(GL_COPY_READ_BUFFER, (GLintptr)ptr + (GLintptr)i * stride,
                                       tsz * size, GL_MAP_READ_BIT);
        if (!src) {
            gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, prev);
            return;
        }
    } else {
        src = (const uint8_t *)ptr + (size_t)i * stride;
    }
    for (int c = 0; c < size && c < 4; c++) {
        float f;
        switch (type) {
        case GL_BYTE: f = ((const int8_t *)src)[c]; if (norm) f /= 127.0f; break;
        case GL_UNSIGNED_BYTE: f = src[c]; if (norm) f /= 255.0f; break;
        case GL_SHORT: f = ((const int16_t *)src)[c]; if (norm) f /= 32767.0f; break;
        case GL_UNSIGNED_SHORT: f = ((const uint16_t *)src)[c]; if (norm) f /= 65535.0f; break;
        case GL_INT: f = (float)((const int32_t *)src)[c]; break;
        case GL_UNSIGNED_INT: f = (float)((const uint32_t *)src)[c]; break;
        default: memcpy(&f, src + 4 * c, 4); break;
        }
        out[c] = f;
    }
    *n = size;
    if (buf) {
        gl4a_es.glUnmapBuffer(GL_COPY_READ_BUFFER);
        gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, prev);
    }
}

void GL4A_APIENTRY glArrayElement(GLint i)
{
    COMPAT_CTX();
    float v[4];
    int n;
    static const struct { GLuint attr; int slot; } attrs[] = {
        { FF_ATTR_NORMAL, IV_NORMAL }, { FF_ATTR_COLOR, IV_COLOR }, { FF_ATTR_COLOR2, IV_COLOR2 },
        { FF_ATTR_FOG, IV_FOG },
    };
    for (unsigned a = 0; a < GL4A_ARRAY_SIZE(attrs); a++) {
        float d[4] = { 0, 0, 0, 1 };
        fetch(attrs[a].attr, i, d, &n);
        if (n)
            ff_set_attr(cs, attrs[a].slot, d[0], d[1], d[2], d[3], attrs[a].slot == IV_FOG ? 1 : 4);
    }
    for (int u = 0; u < FF_MAX_UNITS; u++) {
        float d[4] = { 0, 0, 0, 1 };
        fetch(FF_ATTR_TEX0 + u, i, d, &n);
        if (n)
            ff_set_attr(cs, IV_TEX + 4 * u, d[0], d[1], d[2], d[3], 4);
    }
    float p[4] = { 0, 0, 0, 1 };
    fetch(FF_ATTR_POS, i, p, &n);
    if (n)
        ff_emit_vertex(cs, p[0], p[1], p[2], p[3]);
    (void)v;
}

/* ------------------------------------------------------------ array draws in display lists */

struct array_desc {
    bool on, norm, mapped;
    GLint size, type, stride, buf, prev;
    const uint8_t *base;
};

static void desc_init(struct array_desc *d, GLuint attr)
{
    memset(d, 0, sizeof(*d));
    GLint enabled = 0;
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
    if (!enabled)
        return;
    GLint norm = 0;
    void *ptr = NULL;
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_SIZE, &d->size);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_TYPE, &d->type);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &d->stride);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &norm);
    gl4a_es.glGetVertexAttribiv(attr, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &d->buf);
    gl4a_es.glGetVertexAttribPointerv(attr, GL_VERTEX_ATTRIB_ARRAY_POINTER, &ptr);
    d->norm = norm != 0;
    int tsz = d->type == GL_BYTE || d->type == GL_UNSIGNED_BYTE ? 1
              : d->type == GL_SHORT || d->type == GL_UNSIGNED_SHORT || d->type == GL_HALF_FLOAT ? 2
              : 4;
    if (!d->stride)
        d->stride = tsz * d->size;
    if (d->buf) {
        GLint64 size = 0;
        gl4a_es.glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &d->prev);
        gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, d->buf);
        gl4a_es.glGetBufferParameteri64v(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &size);
        const uint8_t *m = size > 0 ? gl4a_es.glMapBufferRange(GL_COPY_READ_BUFFER, 0, size,
                                                                GL_MAP_READ_BIT)
                                    : NULL;
        if (!m) {
            gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, d->prev);
            return;
        }
        d->mapped = true;
        d->base = m + (uintptr_t)ptr;
    } else {
        d->base = ptr;
    }
    d->on = d->base != NULL;
}

static void desc_done(struct array_desc *d)
{
    if (d->mapped) {
        gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, d->buf);
        gl4a_es.glUnmapBuffer(GL_COPY_READ_BUFFER);
        gl4a_es.glBindBuffer(GL_COPY_READ_BUFFER, d->prev);
    }
}

static void desc_fetch(const struct array_desc *d, GLint i, float *out)
{
    const uint8_t *src = d->base + (size_t)i * d->stride;
    for (int c = 0; c < d->size && c < 4; c++) {
        float f;
        switch (d->type) {
        case GL_BYTE: f = ((const int8_t *)src)[c]; if (d->norm) f /= 127.0f; break;
        case GL_UNSIGNED_BYTE: f = src[c]; if (d->norm) f /= 255.0f; break;
        case GL_SHORT: f = ((const int16_t *)src)[c]; if (d->norm) f /= 32767.0f; break;
        case GL_UNSIGNED_SHORT: f = ((const uint16_t *)src)[c]; if (d->norm) f /= 65535.0f; break;
        case GL_INT: f = (float)((const int32_t *)src)[c]; break;
        case GL_UNSIGNED_INT: f = (float)((const uint32_t *)src)[c]; break;
        default: memcpy(&f, src + 4 * c, 4); break;
        }
        out[c] = f;
    }
}

bool gl4a_compat_list_draw(struct gl4a_context *ctx, GLenum mode, GLint first, GLsizei count,
                           GLenum type, const void *indices, GLint base_vertex)
{
    struct gl4a_compat *cs = ctx->compat;
    if (!cs || cs->internal_draw || !ctx->list_mode || count <= 0)
        return false;
    uint32_t *idx = NULL;
    if (type != GL_NONE) {
        int sz = type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4;
        GLint ebo = 0;
        gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ebo);
        const uint8_t *src = indices;
        if (ebo)
            src = gl4a_map_buffer_for_read(ctx, GL_ELEMENT_ARRAY_BUFFER, (GLintptr)indices,
                                           (GLsizeiptr)count * sz);
        if (!src)
            return ctx->list_mode == GL_COMPILE;
        idx = malloc(count * sizeof(uint32_t));
        for (GLsizei i = 0; i < count; i++)
            idx[i] = (sz == 1 ? src[i] : sz == 2 ? ((const uint16_t *)src)[i]
                                                 : ((const uint32_t *)src)[i]) + base_vertex;
        if (ebo)
            gl4a_unmap_buffer_internal(ctx, GL_ELEMENT_ARRAY_BUFFER);
    }
    enum { A_POS, A_NRM, A_COL, A_COL2, A_FOG, A_TEX };
    static const GLuint attrs[A_TEX + FF_MAX_UNITS] = {
        FF_ATTR_POS, FF_ATTR_NORMAL, FF_ATTR_COLOR, FF_ATTR_COLOR2, FF_ATTR_FOG,
        FF_ATTR_TEX0, FF_ATTR_TEX0 + 1, FF_ATTR_TEX0 + 2, FF_ATTR_TEX0 + 3,
        FF_ATTR_TEX0 + 4, FF_ATTR_TEX0 + 5, FF_ATTR_TEX0 + 6, FF_ATTR_TEX0 + 7,
    };
    struct array_desc d[A_TEX + FF_MAX_UNITS];
    for (int a = 0; a < A_TEX + FF_MAX_UNITS; a++)
        desc_init(&d[a], attrs[a]);
    if (d[A_POS].on) {
        gl4a_dl_rec_glBegin(ctx, mode);
        for (GLsizei k = 0; k < count; k++) {
            GLint i = idx ? (GLint)idx[k] : first + k;
            float v[4];
            for (int a = A_NRM; a < A_TEX + FF_MAX_UNITS; a++) {
                if (!d[a].on)
                    continue;
                v[0] = v[1] = v[2] = 0, v[3] = 1;
                desc_fetch(&d[a], i, v);
                if (a == A_NRM)
                    gl4a_dl_rec_glNormal3f(ctx, v[0], v[1], v[2]);
                else if (a == A_COL)
                    gl4a_dl_rec_glColor4f(ctx, v[0], v[1], v[2], d[a].size == 3 ? 1.0f : v[3]);
                else if (a == A_COL2)
                    gl4a_dl_rec_glSecondaryColor3f(ctx, v[0], v[1], v[2]);
                else if (a == A_FOG)
                    gl4a_dl_rec_glFogCoordf(ctx, v[0]);
                else
                    gl4a_dl_rec_glMultiTexCoord4f(ctx, GL_TEXTURE0 + (a - A_TEX), v[0], v[1],
                                                  v[2], v[3]);
            }
            v[0] = v[1] = v[2] = 0, v[3] = 1;
            desc_fetch(&d[A_POS], i, v);
            gl4a_dl_rec_glVertex4f(ctx, v[0], v[1], v[2], v[3]);
        }
        gl4a_dl_rec_glEnd(ctx);
    }
    for (int a = 0; a < A_TEX + FF_MAX_UNITS; a++)
        desc_done(&d[a]);
    free(idx);
    return ctx->list_mode == GL_COMPILE;
}

/* ------------------------------------------------------------ raster position */

static void raster_pos(float x, float y, float z, float w)
{
    COMPAT_CTX();
    float mvp[16], c[4];
    ff_mat_mul(mvp, ff_top(&cs->proj), ff_top(&cs->mv));
    for (int r = 0; r < 4; r++)
        c[r] = mvp[r] * x + mvp[4 + r] * y + mvp[8 + r] * z + mvp[12 + r] * w;
    cs->raster_valid = c[3] != 0 && fabsf(c[0]) <= fabsf(c[3]) && fabsf(c[1]) <= fabsf(c[3]) &&
                       fabsf(c[2]) <= fabsf(c[3]);
    if (!cs->raster_valid)
        return;
    GLint vp[4];
    GLfloat dr[2];
    glGetIntegerv(GL_VIEWPORT, vp);
    glGetFloatv(GL_DEPTH_RANGE, dr);
    cs->raster_pos[0] = vp[0] + (c[0] / c[3] + 1) * vp[2] / 2;
    cs->raster_pos[1] = vp[1] + (c[1] / c[3] + 1) * vp[3] / 2;
    cs->raster_pos[2] = dr[0] + (c[2] / c[3] + 1) * (dr[1] - dr[0]) / 2;
    cs->raster_pos[3] = c[3];
    memcpy(cs->raster_color, cs->cur + IV_COLOR, 16);
    memcpy(cs->raster_tex, cs->cur + IV_TEX, 16);
}

#define RASTER_FNS(suf, T)                                                                  \
    void GL4A_APIENTRY glRasterPos2##suf(T x, T y) { raster_pos(x, y, 0, 1); }             \
    void GL4A_APIENTRY glRasterPos2##suf##v(const T *v) { raster_pos(v[0], v[1], 0, 1); }  \
    void GL4A_APIENTRY glRasterPos3##suf(T x, T y, T z) { raster_pos(x, y, z, 1); }        \
    void GL4A_APIENTRY glRasterPos3##suf##v(const T *v) { raster_pos(v[0], v[1], v[2], 1); } \
    void GL4A_APIENTRY glRasterPos4##suf(T x, T y, T z, T w) { raster_pos(x, y, z, w); }   \
    void GL4A_APIENTRY glRasterPos4##suf##v(const T *v) { raster_pos(v[0], v[1], v[2], v[3]); }
RASTER_FNS(s, GLshort)
RASTER_FNS(i, GLint)
RASTER_FNS(f, GLfloat)
RASTER_FNS(d, GLdouble)

static void window_pos(float x, float y, float z)
{
    COMPAT_CTX();
    GLfloat dr[2];
    glGetFloatv(GL_DEPTH_RANGE, dr);
    cs->raster_pos[0] = x;
    cs->raster_pos[1] = y;
    cs->raster_pos[2] = dr[0] + (z < 0 ? 0 : z > 1 ? 1 : z) * (dr[1] - dr[0]);
    cs->raster_pos[3] = 1;
    cs->raster_valid = true;
    memcpy(cs->raster_color, cs->cur + IV_COLOR, 16);
    memcpy(cs->raster_tex, cs->cur + IV_TEX, 16);
}

#define WINDOW_FNS(suf, T)                                                                  \
    void GL4A_APIENTRY glWindowPos2##suf(T x, T y) { window_pos(x, y, 0); }                \
    void GL4A_APIENTRY glWindowPos2##suf##v(const T *v) { window_pos(v[0], v[1], 0); }     \
    void GL4A_APIENTRY glWindowPos3##suf(T x, T y, T z) { window_pos(x, y, z); }           \
    void GL4A_APIENTRY glWindowPos3##suf##v(const T *v) { window_pos(v[0], v[1], v[2]); }
WINDOW_FNS(s, GLshort)
WINDOW_FNS(i, GLint)
WINDOW_FNS(f, GLfloat)
WINDOW_FNS(d, GLdouble)

/* ------------------------------------------------------------ draw hook */

void gl4a_compat_before_draw(struct gl4a_context *ctx, GLenum mode)
{
    /* mode 0 is both GL_POINTS and the compute dispatch marker; a dispatch always
     * has a program bound, so the fixed-function program is never chosen for one */
    struct gl4a_compat *cs = ctx->compat;
    ff_sync_current(cs);
    if (!ctx->current_program && !ctx->program_pipeline)
        ff_bind_program(ctx, mode);
}
