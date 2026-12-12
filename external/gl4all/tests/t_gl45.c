/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* OpenGL 4.4 / 4.5 additions: direct state access, query buffers, GLSL 4.50. */
#include "harness.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *fullscreen_vs =
    "#version 450 core\n"
    "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
    "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";

static GLuint vao;

static void draw_fullscreen(GLuint prog)
{
    glUseProgram(prog);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void test_version(void)
{
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    CHECK(major * 10 + minor >= 45, "GL %d.%d", major, minor);
    const char *glsl = (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION);
    CHECK(glsl && atof(glsl) >= 4.5, "GLSL %s", glsl ? glsl : "(null)");
    CHECK(t_has_extension("GL_ARB_direct_state_access"), "no GL_ARB_direct_state_access");
    GLint cull = 0, combined = 0;
    glGetIntegerv(GL_MAX_CULL_DISTANCES, &cull);
    glGetIntegerv(GL_MAX_COMBINED_CLIP_AND_CULL_DISTANCES, &combined);
    CHECK(cull >= 8 && combined >= 8, "cull %d combined %d", cull, combined);
    CHECK_GL();
}

static void test_dsa_buffers(void)
{
    GLuint b[2];
    glCreateBuffers(2, b);
    CHECK(glIsBuffer(b[0]) && glIsBuffer(b[1]), "created buffers are not buffers");
    unsigned data[64];
    for (int i = 0; i < 64; i++)
        data[i] = i * 3u;
    glNamedBufferData(b[0], sizeof(data), data, GL_STATIC_DRAW);
    glNamedBufferStorage(b[1], sizeof(data), NULL, GL_MAP_READ_BIT | GL_DYNAMIC_STORAGE_BIT);
    glCopyNamedBufferSubData(b[0], b[1], 16, 0, 64);
    unsigned v = 7;
    glNamedBufferSubData(b[1], 4, 4, &v);
    GLint size = 0, immutable = 0;
    glGetNamedBufferParameteriv(b[1], GL_BUFFER_SIZE, &size);
    glGetNamedBufferParameteriv(b[1], GL_BUFFER_IMMUTABLE_STORAGE, &immutable);
    CHECK(size == (GLint)sizeof(data) && immutable, "size %d immutable %d", size, immutable);
    const unsigned *m = glMapNamedBufferRange(b[1], 0, 64, GL_MAP_READ_BIT);
    CHECK(m && m[0] == 12 && m[1] == 7 && m[2] == 18, "mapped %u %u %u", m ? m[0] : 0,
          m ? m[1] : 0, m ? m[2] : 0);
    CHECK(glUnmapNamedBuffer(b[1]), "unmap failed");
    unsigned out[4] = {0};
    glGetNamedBufferSubData(b[0], 8, 16, out);
    CHECK(out[0] == 6 && out[3] == 15, "subdata %u %u", out[0], out[3]);
    unsigned pattern = 0xabcdu;
    glClearNamedBufferSubData(b[0], GL_R32UI, 0, 16, GL_RED_INTEGER, GL_UNSIGNED_INT, &pattern);
    glGetNamedBufferSubData(b[0], 0, 16, out);
    CHECK(out[0] == 0xabcd && out[3] == 0xabcd, "clear %x %x", out[0], out[3]);
    /* the bindings the app sees are untouched */
    GLint bound = -1;
    glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &bound);
    CHECK(bound == 0, "copy write binding changed to %d", bound);
    glDeleteBuffers(2, b);
    CHECK_GL();
}

static void test_dsa_textures(void)
{
    GLuint t;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 2, GL_RGBA8, 8, 8);
    unsigned char px[8 * 8 * 4];
    for (int i = 0; i < 64; i++) {
        px[i * 4] = i * 4;
        px[i * 4 + 1] = 255 - i;
        px[i * 4 + 2] = 7;
        px[i * 4 + 3] = 255;
    }
    glTextureSubImage2D(t, 0, 0, 0, 8, 8, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    GLint filter = 0, w = 0, levels = 0;
    glGetTextureParameteriv(t, GL_TEXTURE_MIN_FILTER, &filter);
    glGetTextureLevelParameteriv(t, 1, GL_TEXTURE_WIDTH, &w);
    glGetTextureParameteriv(t, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    CHECK(filter == GL_NEAREST && w == 4 && levels == 2, "filter %x width %d levels %d", filter, w,
          levels);
    unsigned char back[8 * 8 * 4] = {0};
    glGetTextureImage(t, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(back), back);
    CHECK(memcmp(back, px, sizeof(px)) == 0, "texture image differs (%d %d)", back[4], back[5]);
    unsigned char sub[2 * 2 * 4] = {0};
    glGetTextureSubImage(t, 0, 3, 5, 0, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(sub), sub);
    CHECK(sub[0] == px[(5 * 8 + 3) * 4] && sub[12] == px[(6 * 8 + 4) * 4], "sub image %d %d",
          sub[0], sub[12]);
    GLint bound = -1;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
    CHECK(bound == 0, "texture binding changed to %d", bound);

    /* cube maps are six layers to the DSA image commands */
    GLuint c;
    glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &c);
    glTextureStorage2D(c, 1, GL_RGBA8, 4, 4);
    unsigned char faces[6][4 * 4 * 4];
    for (int f = 0; f < 6; f++)
        memset(faces[f], 40 * f + 10, sizeof(faces[f]));
    glTextureSubImage3D(c, 0, 0, 0, 0, 4, 4, 6, GL_RGBA, GL_UNSIGNED_BYTE, faces);
    unsigned char face[4 * 4 * 4] = {0};
    glGetTextureSubImage(c, 0, 0, 0, 3, 4, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(face), face);
    CHECK(face[0] == 130 && face[63] == 130, "cube face 3 reads %d", face[0]);
    unsigned char all[6][4 * 4 * 4];
    memset(all, 0, sizeof(all));
    glGetTextureImage(c, 0, GL_RGBA, GL_UNSIGNED_BYTE, sizeof(all), all);
    CHECK(all[5][0] == 210 && all[0][0] == 10, "cube faces read %d %d", all[0][0], all[5][0]);

    /* sample through glBindTextureUnit */
    const char *fs = "#version 450 core\n"
                     "layout(binding = 3) uniform sampler2D s;\n"
                     "out vec4 o; void main() { o = texelFetch(s, ivec2(1, 0), 0); }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    glBindTextureUnit(3, t);
    draw_fullscreen(p);
    unsigned char r[4];
    t_pixel(5, 5, r);
    CHECK(t_near(r, 4, 254, 7, 255, 1), "sampled %d %d %d", r[0], r[1], r[2]);
    glBindTextureUnit(3, 0);
    glDeleteProgram(p);
    glDeleteTextures(1, &t);
    glDeleteTextures(1, &c);
    CHECK_GL();
}

static void test_dsa_framebuffers(void)
{
    GLuint tex, fbo, rb;
    glCreateTextures(GL_TEXTURE_2D, 1, &tex);
    glTextureStorage2D(tex, 1, GL_RGBA8, 16, 16);
    glCreateRenderbuffers(1, &rb);
    glNamedRenderbufferStorage(rb, GL_DEPTH24_STENCIL8, 16, 16);
    GLint rbw = 0;
    glGetNamedRenderbufferParameteriv(rb, GL_RENDERBUFFER_WIDTH, &rbw);
    CHECK(rbw == 16, "renderbuffer width %d", rbw);
    glCreateFramebuffers(1, &fbo);
    glNamedFramebufferTexture(fbo, GL_COLOR_ATTACHMENT0, tex, 0);
    glNamedFramebufferRenderbuffer(fbo, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb);
    CHECK(glCheckNamedFramebufferStatus(fbo, GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
          "framebuffer incomplete");
    const float green[4] = {0, 1, 0, 1};
    glClearNamedFramebufferfv(fbo, GL_COLOR, 0, green);
    const float black[4] = {0, 0, 0, 1};
    glClearNamedFramebufferfv(0, GL_COLOR, 0, black);
    glBlitNamedFramebuffer(fbo, 0, 0, 0, 16, 16, 0, 0, 16, 16, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    unsigned char a[4], b[4];
    t_pixel(8, 8, a);
    t_pixel(40, 40, b);
    CHECK(t_near(a, 0, 255, 0, 255, 1), "blitted %d %d %d", a[0], a[1], a[2]);
    CHECK(t_near(b, 0, 0, 0, 255, 1), "outside blit %d %d %d", b[0], b[1], b[2]);
    GLint type = 0;
    glGetNamedFramebufferAttachmentParameteriv(fbo, GL_COLOR_ATTACHMENT0,
                                               GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    CHECK(type == GL_TEXTURE, "attachment type %x", type);
    GLint bound = -1;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &bound);
    CHECK(bound == 0, "draw framebuffer binding changed to %d", bound);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
    glDeleteTextures(1, &tex);
    CHECK_GL();
}

static void test_dsa_vertex_arrays(void)
{
    const float verts[] = {-1, -1, 3, -1, -1, 3};
    const unsigned short idx[] = {0, 1, 2};
    GLuint buf[2], va;
    glCreateBuffers(2, buf);
    glNamedBufferStorage(buf[0], sizeof(verts), verts, 0);
    glNamedBufferStorage(buf[1], sizeof(idx), idx, 0);
    glCreateVertexArrays(1, &va);
    glVertexArrayVertexBuffer(va, 2, buf[0], 0, 8);
    glVertexArrayElementBuffer(va, buf[1]);
    glVertexArrayAttribFormat(va, 1, 2, GL_FLOAT, GL_FALSE, 0);
    glVertexArrayAttribBinding(va, 1, 2);
    glEnableVertexArrayAttrib(va, 1);
    GLint eb = 0, enabled = 0, stride = 0;
    glGetVertexArrayiv(va, GL_ELEMENT_ARRAY_BUFFER_BINDING, &eb);
    glGetVertexArrayIndexediv(va, 1, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &enabled);
    glGetVertexArrayIndexediv(va, 2, GL_VERTEX_BINDING_STRIDE, &stride);
    CHECK(eb == (GLint)buf[1] && enabled && stride == 8, "element %d enabled %d stride %d", eb,
          enabled, stride);
    const char *vs = "#version 450 core\nlayout(location = 1) in vec2 pos;\n"
                     "void main() { gl_Position = vec4(pos, 0, 1); }\n";
    const char *fs = "#version 450 core\nout vec4 o; void main() { o = vec4(0, 0, 1, 1); }\n";
    GLuint p = t_program(vs, fs);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glBindVertexArray(va);
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, 0);
    unsigned char c[4];
    t_pixel(20, 20, c);
    CHECK(t_near(c, 0, 0, 255, 255, 1), "dsa vao draw %d %d %d", c[0], c[1], c[2]);
    glBindVertexArray(0);
    glDeleteVertexArrays(1, &va);
    glDeleteBuffers(2, buf);
    glDeleteProgram(p);
    CHECK_GL();
}

static void test_query_buffer(void)
{
    GLuint q, qb;
    glCreateQueries(GL_SAMPLES_PASSED, 1, &q);
    glCreateBuffers(1, &qb);
    unsigned init[4] = {~0u, ~0u, ~0u, ~0u};
    glNamedBufferStorage(qb, sizeof(init), init, GL_DYNAMIC_STORAGE_BIT);
    const char *fs = "#version 450 core\nout vec4 o; void main() { o = vec4(1); }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    glBeginQuery(GL_SAMPLES_PASSED, q);
    draw_fullscreen(p);
    glEndQuery(GL_SAMPLES_PASSED);
    glGetQueryBufferObjectuiv(q, qb, GL_QUERY_RESULT, 4);
    glBindBuffer(GL_QUERY_BUFFER, qb);
    glGetQueryObjectuiv(q, GL_QUERY_RESULT_AVAILABLE, (GLuint *)(uintptr_t)8);
    glBindBuffer(GL_QUERY_BUFFER, 0);
    unsigned out[4];
    glGetNamedBufferSubData(qb, 0, sizeof(out), out);
    CHECK(out[0] == ~0u && out[1] > 0 && out[2] == 1 && out[3] == ~0u,
          "query buffer %x %u %u %x", out[0], out[1], out[2], out[3]);
    glDeleteQueries(1, &q);
    glDeleteBuffers(1, &qb);
    glDeleteProgram(p);
    CHECK_GL();
}

static void test_derivative_control(void)
{
    const char *fs =
        "#version 450 core\nout vec4 o;\n"
        "void main() {\n"
        "  float a = dFdxFine(gl_FragCoord.x), b = dFdyCoarse(gl_FragCoord.y);\n"
        "  float c = fwidthFine(gl_FragCoord.x) + fwidthCoarse(gl_FragCoord.y);\n"
        "  o = (a == 1.0 && b == 1.0 && c == 2.0) ? vec4(0, 1, 0, 1) : vec4(1, 0, 0, 1);\n"
        "}\n";
    GLuint p = t_program(fullscreen_vs, fs);
    CHECK(p != 0, "derivative control program failed");
    draw_fullscreen(p);
    unsigned char c[4];
    t_pixel(13, 21, c);
    CHECK(t_near(c, 0, 255, 0, 255, 1), "derivatives %d %d %d", c[0], c[1], c[2]);
    glDeleteProgram(p);
    CHECK_GL();
}

static void test_texture_samples(void)
{
    GLuint ms;
    glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &ms);
    glTextureStorage2DMultisample(ms, 4, GL_RGBA8, 4, 4, GL_TRUE);
    GLint samples = 0;
    glGetTextureLevelParameteriv(ms, 0, GL_TEXTURE_SAMPLES, &samples);
    const char *fs =
        "#version 450 core\nlayout(binding = 2) uniform sampler2DMS s;\n"
        "layout(binding = 4) uniform sampler2D plain;\nout vec4 o;\n"
        "void main() {\n"
        "  o = vec4(float(textureSamples(s)) / 255.0, textureQueryLevels(plain) == 3 ? 1.0 : 0.0, 0, 1);\n"
        "}\n";
    GLuint t;
    glCreateTextures(GL_TEXTURE_2D, 1, &t);
    glTextureStorage2D(t, 3, GL_RGBA8, 4, 4);
    GLuint p = t_program(fullscreen_vs, fs);
    CHECK(p != 0, "textureSamples program failed");
    glBindTextureUnit(2, ms);
    glBindTextureUnit(4, t);
    draw_fullscreen(p);
    unsigned char c[4];
    t_pixel(5, 5, c);
    CHECK(c[0] == samples && samples >= 4 && c[1] == 255, "textureSamples %d (texture has %d), levels %d",
          c[0], samples, c[1]);
    glBindTextureUnit(2, 0);
    glBindTextureUnit(4, 0);
    glDeleteTextures(1, &ms);
    glDeleteTextures(1, &t);
    glDeleteProgram(p);
    CHECK_GL();
}

static void test_cull_distance(void)
{
    /* left triangle: every vertex has a negative cull distance -> culled;
     * right triangle: only one vertex negative -> drawn in full */
    const char *vs =
        "#version 450 core\n"
        "const vec2 p[6] = vec2[](vec2(-1,-1), vec2(-0.1,-1), vec2(-1,1),\n"
        "                         vec2(0.1,-1), vec2(1,-1), vec2(0.1,1));\n"
        "const float d[6] = float[](-1.0, -2.0, -0.5, -1.0, 1.0, 1.0);\n"
        "out float gl_CullDistance[1];\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0, 1); gl_CullDistance[0] = d[gl_VertexID]; }\n";
    const char *fs = "#version 450 core\nout vec4 o; void main() { o = vec4(1, 1, 0, 1); }\n";
    GLuint p = t_program(vs, fs);
    CHECK(p != 0, "cull distance program failed");
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    unsigned char l[4], r[4], corner[4];
    t_pixel(8, 16, l);
    t_pixel(37, 3, r);     /* right triangle, next to its negative vertex */
    t_pixel(60, 1, corner);
    CHECK(t_near(l, 0, 0, 0, 255, 1), "culled triangle drawn %d %d %d", l[0], l[1], l[2]);
    CHECK(t_near(r, 255, 255, 0, 255, 1), "kept triangle missing %d %d %d", r[0], r[1], r[2]);
    CHECK(t_near(corner, 255, 255, 0, 255, 1), "kept corner missing %d %d %d", corner[0],
          corner[1], corner[2]);
    /* clip and cull distances together */
    const char *vs2 =
        "#version 450 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "out float gl_ClipDistance[1]; out float gl_CullDistance[1];\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0, 1);\n"
        "  gl_ClipDistance[0] = gl_Position.x; gl_CullDistance[0] = 1.0; }\n";
    GLuint p2 = t_program(vs2, fs);
    glEnable(GL_CLIP_DISTANCE0);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p2);
    glDisable(GL_CLIP_DISTANCE0);
    t_pixel(10, 32, l);
    t_pixel(50, 32, r);
    CHECK(t_near(l, 0, 0, 0, 255, 1) && t_near(r, 255, 255, 0, 255, 1),
          "clip + cull: %d %d", l[0], r[0]);
    glDeleteProgram(p);
    glDeleteProgram(p2);
    CHECK_GL();
}

static void test_get_uniform_double(void)
{
    const char *fs = "#version 450 core\nuniform vec2 v; out vec4 o; void main() { o = vec4(v, 0, 1); }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    glUseProgram(p);
    GLint loc = glGetUniformLocation(p, "v");
    glUniform2f(loc, 0.25f, 0.5f);
    double d[4] = {-1, -1, -1, -1};
    glGetUniformdv(p, loc, d);
    CHECK(d[0] == 0.25 && d[1] == 0.5 && d[2] == -1 && d[3] == -1, "uniform %g %g %g", d[0], d[1],
          d[2]);
    glDeleteProgram(p);
    CHECK_GL();
}

/* Partial updates of dynamic buffers between draws go through GL4ALL's CPU copy
 * (buffer shadows): every draw must still see the contents at its own time, and
 * GPU writes must not be lost behind the copy. */
static void test_buffer_updates_between_draws(void)
{
    const char *fs = "#version 450 core\n"
                     "layout(std140, binding = 3) uniform C { vec4 color; };\n"
                     "out vec4 o; void main() { o = color; }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    GLuint ubo;
    glGenBuffers(1, &ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    float init[64] = { 0 };
    glBufferData(GL_UNIFORM_BUFFER, sizeof(init), init, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 3, ubo);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    static const float colors[4][4] = { { 1, 0, 0, 1 }, { 0, 1, 0, 1 }, { 0, 0, 1, 1 },
                                        { 1, 1, 0, 1 } };
    for (int i = 0; i < 4; i++) {
        if (i < 2) {
            glBufferSubData(GL_UNIFORM_BUFFER, 0, 16, colors[i]);
        } else if (i == 2) {
            float *m = glMapBufferRange(GL_UNIFORM_BUFFER, 0, 16,
                                        GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
            CHECK(m != NULL, "map failed");
            GLint mapped = 0;
            void *ptr = NULL;
            glGetBufferParameteriv(GL_UNIFORM_BUFFER, GL_BUFFER_MAPPED, &mapped);
            glGetBufferPointerv(GL_UNIFORM_BUFFER, GL_BUFFER_MAP_POINTER, &ptr);
            CHECK(mapped && ptr == m, "mapped %d pointer %p vs %p", mapped, ptr, (void *)m);
            if (m)
                memcpy(m, colors[i], 16);
            CHECK(glUnmapBuffer(GL_UNIFORM_BUFFER), "unmap failed");
        } else {
            float *m = glMapBufferRange(GL_UNIFORM_BUFFER, 0, 32,
                                        GL_MAP_WRITE_BIT | GL_MAP_FLUSH_EXPLICIT_BIT);
            if (m) {
                memcpy(m, colors[i], 16);
                glFlushMappedBufferRange(GL_UNIFORM_BUFFER, 0, 16);
            }
            CHECK(glUnmapBuffer(GL_UNIFORM_BUFFER), "unmap (explicit flush) failed");
        }
        glScissor(i * 16, 0, 16, 64);
        draw_fullscreen(p);
    }
    glDisable(GL_SCISSOR_TEST);
    for (int i = 0; i < 4; i++) {
        unsigned char px[4];
        t_pixel(i * 16 + 8, 32, px);
        CHECK(t_near(px, (int)(colors[i][0] * 255), (int)(colors[i][1] * 255),
                     (int)(colors[i][2] * 255), 255, 2),
              "strip %d reads %d %d %d", i, px[0], px[1], px[2]);
    }
    float back[4] = { 0 };
    glGetBufferSubData(GL_UNIFORM_BUFFER, 0, 16, back);
    CHECK(back[0] == 1 && back[1] == 1 && back[2] == 0, "buffer reads %g %g %g", back[0], back[1],
          back[2]);
    glDeleteBuffers(1, &ubo);
    glDeleteProgram(p);
    CHECK_GL();

    /* a compute shader writes the buffer; a later partial CPU update keeps it */
    const char *cs = "#version 450 core\nlayout(local_size_x = 16) in;\n"
                     "layout(std430, binding = 2) buffer B { uint v[]; };\n"
                     "void main() { v[gl_GlobalInvocationID.x] = gl_GlobalInvocationID.x + 100u; }\n";
    GLuint c = glCreateProgram();
    glAttachShader(c, t_shader(GL_COMPUTE_SHADER, cs));
    glLinkProgram(c);
    GLuint sb;
    glGenBuffers(1, &sb);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, sb);
    unsigned zero[16] = { 0 };
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(zero), zero, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, sb);
    glUseProgram(c);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
    unsigned seven = 7;
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, 4, &seven);
    unsigned out[16] = { 0 };
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(out), out);
    CHECK(out[0] == 7 && out[1] == 101 && out[15] == 115, "storage buffer reads %u %u %u", out[0],
          out[1], out[15]);
    glDeleteBuffers(1, &sb);
    glDeleteProgram(c);
    CHECK_GL();
}

int main(void)
{
    t_init(4, 5, 64, 64);
    glGenVertexArrays(1, &vao);
    test_version();
    test_dsa_buffers();
    test_dsa_textures();
    test_dsa_framebuffers();
    test_dsa_vertex_arrays();
    test_query_buffer();
    test_derivative_control();
    test_texture_samples();
    test_cull_distance();
    test_get_uniform_double();
    test_buffer_updates_between_draws();
    t_finish();
    return t_report("t_gl45");
}
