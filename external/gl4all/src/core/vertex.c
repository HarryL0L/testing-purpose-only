/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Vertex attributes: desktop-only formats and current-value entry points. */
#include "gl4a_internal.h"

static bool check_attrib_type(struct gl4a_context *ctx, GLint size, GLenum type, const char *fn)
{
    if (type == GL_DOUBLE) {
        GL4A_WARN_ONCE("double-precision vertex attributes are not supported on ES");
        gl4a_set_error(ctx, GL_INVALID_ENUM, "%s: GL_DOUBLE", fn);
        return false;
    }
    if (size == GL_BGRA) {
        GL4A_WARN_ONCE("GL_BGRA vertex attribute size is not supported on ES");
        gl4a_set_error(ctx, GL_INVALID_VALUE, "%s: size GL_BGRA", fn);
        return false;
    }
    if (type == GL_UNSIGNED_INT_10F_11F_11F_REV) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "%s: 10F_11F_11F attributes", fn);
        return false;
    }
    return true;
}

void GL4A_APIENTRY glVertexAttribPointer(GLuint index, GLint size, GLenum type,
                                         GLboolean normalized, GLsizei stride,
                                         const void *pointer)
{
    GET_CTX();
    if (!check_attrib_type(ctx, size, type, "glVertexAttribPointer"))
        return;
    gl4a_es.glVertexAttribPointer(index, size, type, normalized, stride, pointer);
}

void GL4A_APIENTRY glVertexAttribFormat(GLuint attribindex, GLint size, GLenum type,
                                        GLboolean normalized, GLuint relativeoffset)
{
    GET_CTX();
    if (!check_attrib_type(ctx, size, type, "glVertexAttribFormat"))
        return;
    gl4a_es.glVertexAttribFormat(attribindex, size, type, normalized, relativeoffset);
}

void GL4A_APIENTRY glVertexAttribLPointer(GLuint index, GLint size, GLenum type, GLsizei stride,
                                          const void *pointer)
{
    GET_CTX();
    check_attrib_type(ctx, size, GL_DOUBLE, "glVertexAttribLPointer");
}

void GL4A_APIENTRY glVertexAttribLFormat(GLuint attribindex, GLint size, GLenum type,
                                         GLuint relativeoffset)
{
    GET_CTX();
    check_attrib_type(ctx, size, GL_DOUBLE, "glVertexAttribLFormat");
}

void GL4A_APIENTRY glBindVertexBuffers(GLuint first, GLsizei count, const GLuint *buffers,
                                       const GLintptr *offsets, const GLsizei *strides)
{
    GET_CTX();
    for (GLsizei i = 0; i < count; i++)
        gl4a_es.glBindVertexBuffer(first + i, buffers ? buffers[i] : 0,
                                   buffers ? offsets[i] : 0, buffers ? strides[i] : 16);
}

void GL4A_APIENTRY glGetVertexAttribdv(GLuint index, GLenum pname, GLdouble *params)
{
    GET_CTX();
    GLfloat f[4] = { 0 };
    gl4a_es.glGetVertexAttribfv(index, pname, f);
    int n = pname == GL_CURRENT_VERTEX_ATTRIB ? 4 : 1;
    for (int i = 0; i < n; i++)
        params[i] = f[i];
}

void GL4A_APIENTRY glGetVertexAttribLdv(GLuint index, GLenum pname, GLdouble *params)
{
    glGetVertexAttribdv(index, pname, params);
}

/* ------------------------------------------------------------ current values */

#define ATTR4F(i, x, y, z, w) gl4a_es.glVertexAttrib4f(i, (GLfloat)(x), (GLfloat)(y), (GLfloat)(z), (GLfloat)(w))
#define ATTR4I(i, x, y, z, w) gl4a_es.glVertexAttribI4i(i, x, y, z, w)
#define ATTR4UI(i, x, y, z, w) gl4a_es.glVertexAttribI4ui(i, x, y, z, w)

void GL4A_APIENTRY glVertexAttrib1d(GLuint i, GLdouble x) { ATTR4F(i, x, 0, 0, 1); }
void GL4A_APIENTRY glVertexAttrib1dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], 0, 0, 1); }
void GL4A_APIENTRY glVertexAttrib1s(GLuint i, GLshort x) { ATTR4F(i, x, 0, 0, 1); }
void GL4A_APIENTRY glVertexAttrib1sv(GLuint i, const GLshort *v) { ATTR4F(i, v[0], 0, 0, 1); }
void GL4A_APIENTRY glVertexAttrib2d(GLuint i, GLdouble x, GLdouble y) { ATTR4F(i, x, y, 0, 1); }
void GL4A_APIENTRY glVertexAttrib2dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], v[1], 0, 1); }
void GL4A_APIENTRY glVertexAttrib2s(GLuint i, GLshort x, GLshort y) { ATTR4F(i, x, y, 0, 1); }
void GL4A_APIENTRY glVertexAttrib2sv(GLuint i, const GLshort *v) { ATTR4F(i, v[0], v[1], 0, 1); }
void GL4A_APIENTRY glVertexAttrib3d(GLuint i, GLdouble x, GLdouble y, GLdouble z) { ATTR4F(i, x, y, z, 1); }
void GL4A_APIENTRY glVertexAttrib3dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], v[1], v[2], 1); }
void GL4A_APIENTRY glVertexAttrib3s(GLuint i, GLshort x, GLshort y, GLshort z) { ATTR4F(i, x, y, z, 1); }
void GL4A_APIENTRY glVertexAttrib3sv(GLuint i, const GLshort *v) { ATTR4F(i, v[0], v[1], v[2], 1); }
void GL4A_APIENTRY glVertexAttrib4d(GLuint i, GLdouble x, GLdouble y, GLdouble z, GLdouble w) { ATTR4F(i, x, y, z, w); }
void GL4A_APIENTRY glVertexAttrib4dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttrib4s(GLuint i, GLshort x, GLshort y, GLshort z, GLshort w) { ATTR4F(i, x, y, z, w); }
void GL4A_APIENTRY glVertexAttrib4sv(GLuint i, const GLshort *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttrib4bv(GLuint i, const GLbyte *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttrib4iv(GLuint i, const GLint *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttrib4ubv(GLuint i, const GLubyte *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttrib4uiv(GLuint i, const GLuint *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttrib4usv(GLuint i, const GLushort *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }

#define NB(x) ((x) < -127 ? -1.0f : (x) / 127.0f)
#define NS(x) ((x) < -32767 ? -1.0f : (x) / 32767.0f)
#define NI(x) ((x) < -2147483647 ? -1.0f : (GLfloat)((x) / 2147483647.0))
void GL4A_APIENTRY glVertexAttrib4Nbv(GLuint i, const GLbyte *v) { ATTR4F(i, NB(v[0]), NB(v[1]), NB(v[2]), NB(v[3])); }
void GL4A_APIENTRY glVertexAttrib4Nsv(GLuint i, const GLshort *v) { ATTR4F(i, NS(v[0]), NS(v[1]), NS(v[2]), NS(v[3])); }
void GL4A_APIENTRY glVertexAttrib4Niv(GLuint i, const GLint *v) { ATTR4F(i, NI(v[0]), NI(v[1]), NI(v[2]), NI(v[3])); }
void GL4A_APIENTRY glVertexAttrib4Nub(GLuint i, GLubyte x, GLubyte y, GLubyte z, GLubyte w) { ATTR4F(i, x / 255.0f, y / 255.0f, z / 255.0f, w / 255.0f); }
void GL4A_APIENTRY glVertexAttrib4Nubv(GLuint i, const GLubyte *v) { ATTR4F(i, v[0] / 255.0f, v[1] / 255.0f, v[2] / 255.0f, v[3] / 255.0f); }
void GL4A_APIENTRY glVertexAttrib4Nusv(GLuint i, const GLushort *v) { ATTR4F(i, v[0] / 65535.0f, v[1] / 65535.0f, v[2] / 65535.0f, v[3] / 65535.0f); }
void GL4A_APIENTRY glVertexAttrib4Nuiv(GLuint i, const GLuint *v) { ATTR4F(i, v[0] / 4294967295.0, v[1] / 4294967295.0, v[2] / 4294967295.0, v[3] / 4294967295.0); }

void GL4A_APIENTRY glVertexAttribI1i(GLuint i, GLint x) { ATTR4I(i, x, 0, 0, 1); }
void GL4A_APIENTRY glVertexAttribI1iv(GLuint i, const GLint *v) { ATTR4I(i, v[0], 0, 0, 1); }
void GL4A_APIENTRY glVertexAttribI2i(GLuint i, GLint x, GLint y) { ATTR4I(i, x, y, 0, 1); }
void GL4A_APIENTRY glVertexAttribI2iv(GLuint i, const GLint *v) { ATTR4I(i, v[0], v[1], 0, 1); }
void GL4A_APIENTRY glVertexAttribI3i(GLuint i, GLint x, GLint y, GLint z) { ATTR4I(i, x, y, z, 1); }
void GL4A_APIENTRY glVertexAttribI3iv(GLuint i, const GLint *v) { ATTR4I(i, v[0], v[1], v[2], 1); }
void GL4A_APIENTRY glVertexAttribI4bv(GLuint i, const GLbyte *v) { ATTR4I(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttribI4sv(GLuint i, const GLshort *v) { ATTR4I(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttribI1ui(GLuint i, GLuint x) { ATTR4UI(i, x, 0, 0, 1); }
void GL4A_APIENTRY glVertexAttribI1uiv(GLuint i, const GLuint *v) { ATTR4UI(i, v[0], 0, 0, 1); }
void GL4A_APIENTRY glVertexAttribI2ui(GLuint i, GLuint x, GLuint y) { ATTR4UI(i, x, y, 0, 1); }
void GL4A_APIENTRY glVertexAttribI2uiv(GLuint i, const GLuint *v) { ATTR4UI(i, v[0], v[1], 0, 1); }
void GL4A_APIENTRY glVertexAttribI3ui(GLuint i, GLuint x, GLuint y, GLuint z) { ATTR4UI(i, x, y, z, 1); }
void GL4A_APIENTRY glVertexAttribI3uiv(GLuint i, const GLuint *v) { ATTR4UI(i, v[0], v[1], v[2], 1); }
void GL4A_APIENTRY glVertexAttribI4ubv(GLuint i, const GLubyte *v) { ATTR4UI(i, v[0], v[1], v[2], v[3]); }
void GL4A_APIENTRY glVertexAttribI4usv(GLuint i, const GLushort *v) { ATTR4UI(i, v[0], v[1], v[2], v[3]); }

void GL4A_APIENTRY glVertexAttribL1d(GLuint i, GLdouble x) { ATTR4F(i, x, 0, 0, 1); }
void GL4A_APIENTRY glVertexAttribL1dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], 0, 0, 1); }
void GL4A_APIENTRY glVertexAttribL2d(GLuint i, GLdouble x, GLdouble y) { ATTR4F(i, x, y, 0, 1); }
void GL4A_APIENTRY glVertexAttribL2dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], v[1], 0, 1); }
void GL4A_APIENTRY glVertexAttribL3d(GLuint i, GLdouble x, GLdouble y, GLdouble z) { ATTR4F(i, x, y, z, 1); }
void GL4A_APIENTRY glVertexAttribL3dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], v[1], v[2], 1); }
void GL4A_APIENTRY glVertexAttribL4d(GLuint i, GLdouble x, GLdouble y, GLdouble z, GLdouble w) { ATTR4F(i, x, y, z, w); }
void GL4A_APIENTRY glVertexAttribL4dv(GLuint i, const GLdouble *v) { ATTR4F(i, v[0], v[1], v[2], v[3]); }

/* Packed 2_10_10_10 current values. */
static void attrib_packed(GLuint index, GLenum type, GLboolean normalized, GLuint v, int n)
{
    GLfloat c[4];
    for (int k = 0; k < 4; k++) {
        int bits = k == 3 ? 2 : 10;
        GLuint raw = (v >> (10 * k)) & ((1u << bits) - 1);
        if (type == GL_INT_2_10_10_10_REV) {
            GLint s = (GLint)(raw << (32 - bits)) >> (32 - bits);
            GLfloat maxv = (GLfloat)((1 << (bits - 1)) - 1);
            c[k] = normalized ? (s / maxv < -1.0f ? -1.0f : s / maxv) : (GLfloat)s;
        } else {
            c[k] = normalized ? raw / (GLfloat)((1u << bits) - 1) : (GLfloat)raw;
        }
    }
    gl4a_es.glVertexAttrib4f(index, c[0], n > 1 ? c[1] : 0, n > 2 ? c[2] : 0, n > 3 ? c[3] : 1);
}

void GL4A_APIENTRY glVertexAttribP1ui(GLuint i, GLenum t, GLboolean n, GLuint v) { attrib_packed(i, t, n, v, 1); }
void GL4A_APIENTRY glVertexAttribP1uiv(GLuint i, GLenum t, GLboolean n, const GLuint *v) { attrib_packed(i, t, n, v[0], 1); }
void GL4A_APIENTRY glVertexAttribP2ui(GLuint i, GLenum t, GLboolean n, GLuint v) { attrib_packed(i, t, n, v, 2); }
void GL4A_APIENTRY glVertexAttribP2uiv(GLuint i, GLenum t, GLboolean n, const GLuint *v) { attrib_packed(i, t, n, v[0], 2); }
void GL4A_APIENTRY glVertexAttribP3ui(GLuint i, GLenum t, GLboolean n, GLuint v) { attrib_packed(i, t, n, v, 3); }
void GL4A_APIENTRY glVertexAttribP3uiv(GLuint i, GLenum t, GLboolean n, const GLuint *v) { attrib_packed(i, t, n, v[0], 3); }
void GL4A_APIENTRY glVertexAttribP4ui(GLuint i, GLenum t, GLboolean n, GLuint v) { attrib_packed(i, t, n, v, 4); }
void GL4A_APIENTRY glVertexAttribP4uiv(GLuint i, GLenum t, GLboolean n, const GLuint *v) { attrib_packed(i, t, n, v[0], 4); }
