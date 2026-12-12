/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Shader translation coverage: GLSL 4.30 features that need GL4ALL work. */
#include "harness.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *fullscreen_vs =
    "#version 430 core\n"
    "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
    "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";

static GLuint vao;

static void draw_fullscreen(GLuint prog)
{
    glUseProgram(prog);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void test_geometry_shader(void)
{
    /* GS turns one point into a full-screen triangle colored blue. */
    const char *vs = "#version 330 core\nvoid main() { gl_Position = vec4(0.0); }\n";
    const char *gs =
        "#version 330 core\n"
        "layout(points) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "out vec3 color;\n"
        "void main() {\n"
        "  color = vec3(0,0,1); gl_Position = vec4(-1,-1,0,1); EmitVertex();\n"
        "  color = vec3(0,0,1); gl_Position = vec4( 3,-1,0,1); EmitVertex();\n"
        "  color = vec3(0,0,1); gl_Position = vec4(-1, 3,0,1); EmitVertex();\n"
        "  EndPrimitive();\n"
        "}\n";
    const char *fs = "#version 330 core\nin vec3 color; out vec4 o; void main() { o = vec4(color, 1); }\n";
    GLuint p = glCreateProgram();
    GLuint s[3] = { t_shader(GL_VERTEX_SHADER, vs), t_shader(GL_GEOMETRY_SHADER, gs),
                    t_shader(GL_FRAGMENT_SHADER, fs) };
    for (int i = 0; i < 3; i++)
        glAttachShader(p, s[i]);
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "GS link");
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glBindVertexArray(vao);
    glDrawArrays(GL_POINTS, 0, 1);
    unsigned char px[4];
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 0, 255, 255, 1), "GS output %d %d %d", px[0], px[1], px[2]);
    CHECK_GL();
}

static void test_tessellation(void)
{
    const char *vs =
        "#version 400 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";
    const char *tcs =
        "#version 400 core\n"
        "layout(vertices = 3) out;\n"
        "void main() {\n"
        "  gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "  gl_TessLevelOuter[0] = 2.0; gl_TessLevelOuter[1] = 2.0; gl_TessLevelOuter[2] = 2.0;\n"
        "  gl_TessLevelInner[0] = 2.0;\n"
        "}\n";
    const char *tes =
        "#version 400 core\n"
        "layout(triangles, equal_spacing, ccw) in;\n"
        "void main() {\n"
        "  gl_Position = gl_TessCoord.x * gl_in[0].gl_Position + gl_TessCoord.y * gl_in[1].gl_Position"
        " + gl_TessCoord.z * gl_in[2].gl_Position;\n"
        "}\n";
    const char *fs = "#version 400 core\nout vec4 o; void main() { o = vec4(1, 1, 0, 1); }\n";
    GLuint p = glCreateProgram();
    GLuint s[4] = { t_shader(GL_VERTEX_SHADER, vs), t_shader(GL_TESS_CONTROL_SHADER, tcs),
                    t_shader(GL_TESS_EVALUATION_SHADER, tes), t_shader(GL_FRAGMENT_SHADER, fs) };
    for (int i = 0; i < 4; i++)
        glAttachShader(p, s[i]);
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "tess link");
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glDrawArrays(GL_PATCHES, 0, 3);
    unsigned char px[4];
    t_pixel(20, 20, px);
    CHECK(t_near(px, 255, 255, 0, 255, 1), "tess output %d %d %d", px[0], px[1], px[2]);
    CHECK_GL();
}

static GLuint image_tex(GLenum ifmt, int w, int h, int levels, GLenum fmt, GLenum type, const void *data)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, levels, ifmt, w, h);
    if (data)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, fmt, type, data);
    return t;
}

static GLuint compute_program(const char *cs)
{
    GLuint p = glCreateProgram();
    GLuint s = t_shader(GL_COMPUTE_SHADER, cs);
    glAttachShader(p, s);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        CHECK(ok, "compute link: %s", log);
    }
    return p;
}

static bool nearf(float a, float b, float tol) { return fabsf(a - b) <= tol; }

/* Image formats and read-write access GLSL ES lacks (packed aliases, R16F
 * stored as R32F, reads through samplers). */
static void test_image_formats(void)
{
    const char *cs =
        "#version 430 core\n"
        "layout(local_size_x = 4) in;\n"
        "layout(binding = 0, rg16f) uniform image2D a;\n"
        "layout(binding = 1, r11f_g11f_b10f) writeonly uniform image2D b;\n"
        "layout(binding = 2, rgb10_a2) uniform image2D c;\n"
        "layout(binding = 3, r16f) uniform image2D d;\n"
        "layout(binding = 4, rgba16f) uniform image2D e;\n"
        "layout(binding = 5, rgba32f) uniform image2D f;\n"
        "layout(binding = 6, rg16ui) uniform uimage2D g;\n"
        "layout(binding = 7, rg32f) uniform image2D h;\n"
        "void main() {\n"
        "  ivec2 p = ivec2(gl_GlobalInvocationID.xy);\n"
        "  float x = float(p.x);\n"
        "  imageStore(a, p, imageLoad(a, p) + vec4(x, 0.5, 9.0, 9.0));\n"
        "  imageStore(b, p, vec4(x + 0.5, 2.0, -1.0, 0.0));\n"
        "  imageStore(c, p, imageLoad(c, p).wzyx);\n"
        "  imageStore(d, p, imageLoad(d, p) * 2.0);\n"
        "  imageStore(e, p, imageLoad(e, p) + vec4(1.0, 2.0, 3.0, 4.0));\n"
        "  imageStore(f, p, imageLoad(f, p) * 2.0);\n"
        "  imageStore(g, p, imageLoad(g, p) + uvec4(1u, 65535u, 0u, 0u));\n"
        "  imageStore(h, p, imageLoad(h, p) + vec4(0.25, -1e6, 7.0, 7.0));\n"
        "}\n";
    GLuint p = compute_program(cs);
    float rg[8], rgba[16], one[4];
    unsigned short half[4];
    for (int i = 0; i < 4; i++) {
        rg[2 * i] = 1; rg[2 * i + 1] = 2;
        rgba[4 * i] = 0.2f; rgba[4 * i + 1] = 0.4f; rgba[4 * i + 2] = 0.6f; rgba[4 * i + 3] = 1.0f;
        one[i] = 1;
        half[i] = 0x3A00; /* 0.75 */
    }
    float ones[16], f32[16], h32[8];
    unsigned g16[8];
    for (int i = 0; i < 16; i++) {
        ones[i] = 1;
        f32[i] = 1.5f + i;
    }
    for (int i = 0; i < 4; i++) {
        g16[2 * i] = 5; g16[2 * i + 1] = 1;
        h32[2 * i] = 1; h32[2 * i + 1] = 3;
    }
    (void)one;
    GLuint t[8];
    t[0] = image_tex(GL_RG16F, 4, 1, 1, GL_RG, GL_FLOAT, rg);
    t[1] = image_tex(GL_R11F_G11F_B10F, 4, 1, 1, 0, 0, NULL);
    t[2] = image_tex(GL_RGB10_A2, 4, 1, 1, GL_RGBA, GL_FLOAT, rgba);
    t[3] = image_tex(GL_R16F, 4, 1, 1, GL_RED, GL_HALF_FLOAT, half);
    t[4] = image_tex(GL_RGBA16F, 4, 1, 1, GL_RGBA, GL_FLOAT, ones);
    t[5] = image_tex(GL_RGBA32F, 4, 1, 1, GL_RGBA, GL_FLOAT, f32);
    t[6] = image_tex(GL_RG16UI, 4, 1, 1, GL_RG_INTEGER, GL_UNSIGNED_INT, g16);
    t[7] = image_tex(GL_RG32F, 4, 1, 1, GL_RG, GL_FLOAT, h32);
    static const GLenum fmts[8] = { GL_RG16F, GL_R11F_G11F_B10F, GL_RGB10_A2, GL_R16F,
                                    GL_RGBA16F, GL_RGBA32F, GL_RG16UI, GL_RG32F };
    for (int i = 0; i < 8; i++)
        glBindImageTexture(i, t[i], 0, GL_FALSE, 0, i == 1 ? GL_WRITE_ONLY : GL_READ_WRITE, fmts[i]);
    GLint fmt_q = 0;
    glGetIntegeri_v(GL_IMAGE_BINDING_FORMAT, 1, &fmt_q);
    CHECK(fmt_q == GL_R11F_G11F_B10F, "image binding format query 0x%x", fmt_q);
    glUseProgram(p);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    CHECK_GL();

    float out[16];
    unsigned uout[8];
    glBindTexture(GL_TEXTURE_2D, t[0]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RG, GL_FLOAT, out);
    CHECK(nearf(out[0], 1, 1e-3f) && nearf(out[1], 2.5f, 1e-3f) && nearf(out[6], 4, 1e-3f),
          "rg16f read-write %g %g %g %g", out[0], out[1], out[6], out[7]);
    glBindTexture(GL_TEXTURE_2D, t[1]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, out);
    CHECK(nearf(out[0], 0.5f, 1e-2f) && nearf(out[1], 2, 1e-2f) && out[2] == 0 &&
          nearf(out[9], 3.5f, 2e-2f),
          "r11f_g11f_b10f write %g %g %g %g", out[0], out[1], out[2], out[9]);
    glBindTexture(GL_TEXTURE_2D, t[2]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, out);
    CHECK(nearf(out[0], 1, 2e-3f) && nearf(out[1], 0.6f, 2e-3f) && nearf(out[2], 0.4f, 2e-3f) &&
          nearf(out[3], 1.0f / 3, 2e-3f),
          "rgb10_a2 read-write %g %g %g %g", out[0], out[1], out[2], out[3]);
    glBindTexture(GL_TEXTURE_2D, t[3]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_FLOAT, out);
    CHECK(nearf(out[0], 1.5f, 1e-3f) && nearf(out[3], 1.5f, 1e-3f), "r16f read-write %g %g", out[0], out[3]);
    glBindTexture(GL_TEXTURE_2D, t[4]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, out);
    CHECK(nearf(out[0], 2, 1e-3f) && nearf(out[3], 5, 1e-3f) && nearf(out[15], 5, 1e-3f),
          "rgba16f read-write %g %g %g", out[0], out[3], out[15]);
    glBindTexture(GL_TEXTURE_2D, t[5]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_FLOAT, out);
    CHECK(out[0] == 3.0f && out[15] == 33.0f, "rgba32f read-write %g %g", out[0], out[15]);
    glBindTexture(GL_TEXTURE_2D, t[6]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RG_INTEGER, GL_UNSIGNED_INT, uout);
    CHECK(uout[0] == 6 && uout[1] == 0 && uout[6] == 6, "rg16ui read-write %u %u %u", uout[0],
          uout[1], uout[6]);
    glBindTexture(GL_TEXTURE_2D, t[7]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RG, GL_FLOAT, out);
    CHECK(out[0] == 1.25f && out[1] == 3.0f - 1e6f && out[6] == 1.25f, "rg32f read-write %g %g %g",
          out[0], out[1], out[6]);
    /* sampling the R16F texture (stored wider) still filters and reads 0,0,1 */
    glDeleteTextures(8, t);
    glDeleteProgram(p);
    CHECK_GL();

    /* read-write at a non-zero level, rgba8 read-write, rg16/r16 (normalized) */
    const char *cs2 =
        "#version 430 core\n"
        "layout(local_size_x = 2, local_size_y = 2) in;\n"
        "layout(binding = 0, rgba16f) uniform image2D lvl;\n"
        "layout(binding = 1, rgba8) uniform image2D u8;\n"
        "layout(binding = 2, rg16) writeonly uniform image2D n16;\n"
        "layout(binding = 3, r16) uniform image2D r16;\n"
        "void main() {\n"
        "  ivec2 p = ivec2(gl_GlobalInvocationID.xy);\n"
        "  imageStore(lvl, p, imageLoad(lvl, p) + vec4(1.0));\n"
        "  imageStore(u8, p, imageLoad(u8, p).bgra);\n"
        "  imageStore(n16, p, vec4(0.25, 1.5, 0.0, 0.0));\n"
        "  imageStore(r16, p, imageLoad(r16, p) + vec4(0.75));\n"
        "}\n";
    p = compute_program(cs2);
    float seven[16];
    unsigned char bytes[16];
    for (int i = 0; i < 16; i++)
        seven[i] = 7;
    for (int i = 0; i < 4; i++) {
        bytes[4 * i] = 10; bytes[4 * i + 1] = 20; bytes[4 * i + 2] = 30; bytes[4 * i + 3] = 40;
    }
    GLuint u[4];
    u[0] = image_tex(GL_RGBA16F, 4, 4, 2, 0, 0, NULL);
    glTexSubImage2D(GL_TEXTURE_2D, 1, 0, 0, 2, 2, GL_RGBA, GL_FLOAT, seven);
    glGetTexImage(GL_TEXTURE_2D, 1, GL_RGBA, GL_FLOAT, out);
    CHECK(out[0] == 7 && out[15] == 7, "level 1 upload %g %g", out[0], out[15]);
    u[1] = image_tex(GL_RGBA8, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, bytes);
    u[2] = image_tex(GL_RG16, 2, 2, 1, 0, 0, NULL);
    const unsigned short r16v[4] = { 0x4000, 0x4000, 0x4000, 0x4000 }; /* 0.25 */
    u[3] = image_tex(GL_R16, 2, 2, 1, GL_RED, GL_UNSIGNED_SHORT, r16v);
    glBindImageTexture(0, u[0], 1, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA16F);
    glBindImageTexture(1, u[1], 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(2, u[2], 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RG16);
    glBindImageTexture(3, u[3], 0, GL_FALSE, 0, GL_READ_WRITE, GL_R16);
    glUseProgram(p);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    glBindTexture(GL_TEXTURE_2D, u[0]);
    glGetTexImage(GL_TEXTURE_2D, 1, GL_RGBA, GL_FLOAT, out);
    CHECK(out[0] == 8 && out[15] == 8, "rgba16f read-write level 1: %g %g", out[0], out[15]);
    glBindTexture(GL_TEXTURE_2D, u[1]);
    unsigned char b8[16];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, b8);
    CHECK(b8[0] == 30 && b8[1] == 20 && b8[2] == 10 && b8[3] == 40, "rgba8 read-write %d %d %d %d",
          b8[0], b8[1], b8[2], b8[3]);
    glBindTexture(GL_TEXTURE_2D, u[2]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RG, GL_FLOAT, out);
    CHECK(nearf(out[0], 0.25f, 1e-4f) && out[1] == 1.0f, "rg16 write %g %g", out[0], out[1]);
    glBindTexture(GL_TEXTURE_2D, u[3]);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_FLOAT, out);
    CHECK(out[0] == 1.0f, "r16 read-write (clamped) %g", out[0]);
    glDeleteTextures(4, u);
    glDeleteProgram(p);
    CHECK_GL();
}

/* GL 4.3 work groups of 1024 invocations (split when the driver allows fewer). */
static void test_large_work_groups(void)
{
    GLint inv = 0;
    glGetIntegerv(GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, &inv);
    CHECK(inv >= 1024, "max work group invocations %d", inv);
    GLuint buf;
    glGenBuffers(1, &buf);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 4096 * 4, NULL, GL_DYNAMIC_READ);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, buf);
    const char *cs[4] = {
        /* ids, no barriers */
        "#version 430 core\n"
        "layout(local_size_x = 32, local_size_y = 32) in;\n"
        "layout(std430, binding = 0) buffer B { uint v[]; };\n"
        "void main() {\n"
        "  uint i = gl_GlobalInvocationID.y * 64u + gl_GlobalInvocationID.x;\n"
        "  v[i] = gl_LocalInvocationIndex | (gl_LocalInvocationID.x << 12) | (gl_WorkGroupID.x << 20)\n"
        "         | (gl_WorkGroupSize.y << 24);\n"
        "}\n",
        /* shared memory reduction: barriers in a loop */
        "#version 430 core\n"
        "layout(local_size_x = 1024) in;\n"
        "layout(std430, binding = 0) buffer B { uint v[]; };\n"
        "shared uint s[1024];\n"
        "void main() {\n"
        "  uint i = gl_LocalInvocationIndex;\n"
        "  s[i] = i + gl_WorkGroupID.x;\n"
        "  barrier();\n"
        "  for (uint stride = 512u; stride > 0u; stride >>= 1) {\n"
        "    if (i < stride) s[i] += s[i + stride];\n"
        "    barrier();\n"
        "  }\n"
        "  if (i == 0u) v[gl_WorkGroupID.x] = s[0];\n"
        "  v[16u + gl_GlobalInvocationID.x] = s[(i + 1u) & 1023u] == s[0] ? 1u : 0u;\n"
        "}\n",
        /* barriers in a helper with a parameter, return value and a global */
        "#version 430 core\n"
        "layout(local_size_x = 1024) in;\n"
        "layout(std430, binding = 0) buffer B { uint v[]; };\n"
        "shared uint s[1024];\n"
        "uint g;\n"
        "uint mirror(uint x, out uint before) {\n"
        "  s[gl_LocalInvocationIndex] = x;\n"
        "  before = g;\n"
        "  barrier();\n"
        "  uint o = s[1023u - gl_LocalInvocationIndex];\n"
        "  barrier();\n"
        "  if (o == 0u) return 7u;\n"
        "  return o;\n"
        "}\n"
        "void main() {\n"
        "  g = gl_LocalInvocationIndex + 100u;\n"
        "  uint b;\n"
        "  uint r = mirror(gl_LocalInvocationIndex * 2u, b);\n"
        "  v[gl_LocalInvocationIndex] = r + (b == gl_LocalInvocationIndex + 100u ? 0u : 1u);\n"
        "}\n",
        /* per-lane continue/break around barriers */
        "#version 430 core\n"
        "layout(local_size_x = 1024) in;\n"
        "layout(std430, binding = 0) buffer B { uint v[]; };\n"
        "shared uint s[1024];\n"
        "void main() {\n"
        "  uint i = gl_LocalInvocationIndex, acc = 0u;\n"
        "  for (int it = 0; it < 4; it++) {\n"
        "    s[i] = uint(it);\n"
        "    barrier();\n"
        "    acc += s[1023u - i];\n"
        "    barrier();\n"
        "    if ((i & 1u) == 1u && it == 1) continue;\n"
        "    acc += 10u;\n"
        "  }\n"
        "  v[i] = acc;\n"
        "}\n",
    };
    for (int t = 0; t < 4; t++) {
        GLuint p = compute_program(cs[t]);
        static const GLuint zero[4096];
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(zero), zero);
        glUseProgram(p);
        glDispatchCompute(t == 0 ? 2 : t == 1 ? 3 : 1, t == 0 ? 2 : 1, 1);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        const GLuint *v = glMapBufferRange(GL_SHADER_STORAGE_BUFFER, 0, 4096 * 4, GL_MAP_READ_BIT);
        int bad = 0;
        if (t == 0) {
            for (unsigned y = 0; y < 64; y++)
                for (unsigned x = 0; x < 64; x++) {
                    unsigned lx = x % 32, ly = y % 32;
                    unsigned want = (ly * 32 + lx) | (lx << 12) | ((x / 32) << 20) | (32u << 24);
                    bad += v[y * 64 + x] != want;
                }
            CHECK(!bad, "1024-invocation ids: %d wrong, v[33] = 0x%x", bad, v[33]);
        } else if (t == 1) {
            for (unsigned g = 0; g < 3; g++)
                bad += v[g] != 523776u + g * 1024u;
            CHECK(!bad, "1024-invocation reduction %u %u %u", v[0], v[1], v[2]);
        } else if (t == 2) {
            for (unsigned i = 0; i < 1024; i++)
                bad += v[i] != (i == 1023 ? 7u : (1023 - i) * 2);
            CHECK(!bad, "barriers in a function: %d wrong, v[0] = %u v[1023] = %u", bad, v[0], v[1023]);
        } else {
            for (unsigned i = 0; i < 1024; i++)
                bad += v[i] != 6u + ((i & 1) ? 30u : 40u);
            CHECK(!bad, "continue around barriers: %d wrong, v[0] = %u v[1] = %u", bad, v[0], v[1]);
        }
        glUnmapBuffer(GL_SHADER_STORAGE_BUFFER);
        glDeleteProgram(p);
    }
    glDeleteBuffers(1, &buf);
    CHECK_GL();
}

static GLuint rgba8_image(GLuint rgba)
{
    GLuint t, data[16];
    for (int i = 0; i < 16; i++)
        data[i] = rgba;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, data);
    return t;
}

/* Image units chosen with glUniform1i: ES can't do it, its units are fixed in the shader. */
static void test_image_uniforms(void)
{
    const char *cs =
        "#version 430 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(rgba8) uniform image2D a;\n"
        "layout(rgba8) uniform image2D b;\n"
        "layout(binding = 1, rgba8) uniform image2D c;\n"
        "void main() {\n"
        "  imageStore(c, ivec2(0), imageLoad(a, ivec2(0)) + imageLoad(b, ivec2(0)));\n"
        "}\n";
    GLuint p = compute_program(cs);
    glUseProgram(p);
    GLint la = glGetUniformLocation(p, "a"), lb = glGetUniformLocation(p, "b"),
          lc = glGetUniformLocation(p, "c"), v = -1;
    glGetUniformiv(p, la, &v);
    CHECK(v == 0, "image without binding starts on unit 0, got %d", v);
    glGetUniformiv(p, lc, &v);
    CHECK(v == 1, "image binding 1 reported as %d", v);
    glUniform1i(la, 3);
    glProgramUniform1i(p, lb, 5);
    glUniform1i(lc, 6);
    CHECK_GL();
    glGetUniformiv(p, lb, &v);
    CHECK(v == 5, "image uniform reads back %d", v);
    GLuint ta = rgba8_image(0x000000ff), tb = rgba8_image(0x0000ff00), tc = rgba8_image(0),
           other = rgba8_image(0xffffffff);
    glBindImageTexture(0, other, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(1, other, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(3, ta, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(5, tb, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(6, tc, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    GLuint px[16];
    glBindTexture(GL_TEXTURE_2D, tc);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK(px[0] == 0x0000ffff, "images on chosen units gave %08x", px[0]);
    glUniform1i(la, 40000);
    CHECK(glGetError() == GL_INVALID_VALUE, "image unit out of range");
    glDeleteProgram(p);

    /* a texture from glTexImage2D: ES images want immutable storage */
    const char *ms =
        "#version 430 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(binding = 0, rgba8) uniform image2D m;\n"
        "void main() { imageStore(m, ivec2(1, 0), imageLoad(m, ivec2(0)).bgra); }\n";
    p = compute_program(ms);
    glUseProgram(p);
    GLuint mt, mdata[4] = { 0x000000ff, 0, 0, 0 };
    glGenTextures(1, &mt);
    glBindTexture(GL_TEXTURE_2D, mt);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, mdata);
    glBindImageTexture(0, mt, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    CHECK_GL();
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    GLuint mout[4], gi = 7;
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, mout);
    CHECK(mout[0] == 0x000000ff && mout[1] == 0x00ff0000, "image on a mutable texture: %08x %08x",
          mout[0], mout[1]);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_IMMUTABLE_FORMAT, (GLint *)&gi);
    CHECK(gi == 0, "the texture must stay mutable for the application");
    mdata[0] = 0x0000ff00;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, mdata);
    CHECK_GL();
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, mout);
    CHECK(mout[0] == 0x0000ff00, "same-shape glTexImage2D after an image bind: %08x", mout[0]);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    CHECK_GL();
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
    glDeleteProgram(p);

    /* several images read in a fragment shader, with their declared units */
    const char *vs =
        "#version 430 core\n"
        "void main() {\n"
        "  gl_Position = vec4(vec2[](vec2(-1), vec2(3, -1), vec2(-1, 3))[gl_VertexID], 0, 1);\n"
        "}\n";
    const char *fs =
        "#version 430 core\n"
        "layout(binding = 1, rgba8) uniform image2D x;\n"
        "layout(binding = 2, rgba8) uniform image2D y;\n"
        "layout(binding = 4, rgba8) uniform image2D z;\n"
        "out vec4 color;\n"
        "void main() {\n"
        "  color = vec4(imageLoad(x, ivec2(0)).r, imageLoad(y, ivec2(0)).g,\n"
        "               imageLoad(z, ivec2(0)).b, 1.0);\n"
        "}\n";
    p = t_program(vs, fs);
    glUseProgram(p);
    GLuint tz = rgba8_image(0x00ff0000), vao;
    glBindImageTexture(1, ta, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(2, tb, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glBindImageTexture(4, tz, 0, GL_FALSE, 0, GL_READ_WRITE, GL_RGBA8);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char rgba[4];
    t_pixel(2, 2, rgba);
    CHECK(t_near(rgba, 255, 255, 255, 255, 2), "fragment images read %d %d %d", rgba[0], rgba[1], rgba[2]);
    CHECK_GL();
    glDeleteProgram(p);
}

/* glGetUniformdv writes one value's components, also for members of struct arrays. */
static void test_get_uniform_bounds(void)
{
    const char *vs =
        "#version 430 core\n"
        "struct S { double d; dvec2 v; };\n"
        "uniform S s[2];\n"
        "void main() { gl_Position = vec4(float(s[0].d + s[1].v.x), 0.0, 0.0, 1.0); }\n";
    const char *fs =
        "#version 430 core\nout vec4 c;\nvoid main() { c = vec4(1.0); }\n";
    GLuint p = t_program(vs, fs);
    GLint loc = glGetUniformLocation(p, "s[1].v");
    CHECK(loc >= 0, "struct array member location");
    double guard[17];
    for (int i = 0; i < 17; i++)
        guard[i] = -1.0;
    glGetUniformdv(p, loc, guard);
    CHECK_GL();
    CHECK(guard[2] == -1.0, "glGetUniformdv wrote more than a dvec2");
    glGetUniformdv(p, -1, guard);
    glGetError();
    CHECK(guard[2] == -1.0, "glGetUniformdv wrote for location -1");
    glDeleteProgram(p);
}

static void test_compute_ssbo_image(void)
{
    const char *cs =
        "#version 430 core\n"
        "layout(local_size_x = 64) in;\n"
        "layout(std430, binding = 3) buffer Data { uint values[]; };\n"
        "layout(binding = 0) uniform atomic_uint counter;\n"
        "layout(binding = 1, rgba8) writeonly uniform image2D img;\n"
        "uniform uint mul;\n"
        "void main() {\n"
        "  uint i = gl_GlobalInvocationID.x;\n"
        "  values[i] = i * mul;\n"
        "  atomicCounterIncrement(counter);\n"
        "  if (i < 16u) imageStore(img, ivec2(i % 4u, i / 4u), vec4(0.0, 1.0, 0.0, 1.0));\n"
        "}\n";
    GLuint p = glCreateProgram();
    GLuint s = t_shader(GL_COMPUTE_SHADER, cs);
    glAttachShader(p, s);
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "compute link");
    GLuint bufs[2];
    glGenBuffers(2, bufs);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, bufs[0]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, 256 * 4, NULL, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, bufs[0]);
    glBindBuffer(GL_ATOMIC_COUNTER_BUFFER, bufs[1]);
    GLuint zero = 0;
    glBufferData(GL_ATOMIC_COUNTER_BUFFER, 4, &zero, GL_DYNAMIC_DRAW);
    glBindBufferBase(GL_ATOMIC_COUNTER_BUFFER, 0, bufs[1]);
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    glBindImageTexture(1, tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA8);
    glUseProgram(p);
    glUniform1ui(glGetUniformLocation(p, "mul"), 3);
    glDispatchCompute(4, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    GLuint out[256];
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(out), out);
    CHECK(out[0] == 0 && out[100] == 300 && out[255] == 765, "SSBO %u %u %u", out[0], out[100],
          out[255]);
    GLuint cnt = 0;
    glGetBufferSubData(GL_ATOMIC_COUNTER_BUFFER, 0, 4, &cnt);
    CHECK(cnt == 256, "atomic counter %u", cnt);
    GLint nb = 0;
    glGetProgramiv(p, GL_ACTIVE_ATOMIC_COUNTER_BUFFERS, &nb);
    CHECK(nb == 1, "active atomic counter buffers %d", nb);
    unsigned char texels[64];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    CHECK(texels[1] == 255 && texels[61] == 255, "imageStore %d %d", texels[1], texels[61]);
    CHECK_GL();
}

/* Explicit block member offsets (GLSL ES has no offset qualifier). */
static void test_explicit_offsets(void)
{
    GLuint p = compute_program(
        "#version 440 core\n"
        "layout(local_size_x = 1) in;\n"
        "layout(std140, binding = 2) uniform U { layout(offset = 4) float a;\n"
        "  layout(offset = 32) vec4 b; layout(offset = 100) float c; layout(offset = 128) vec2 d[2]; };\n"
        "layout(std430, binding = 4) buffer S { layout(offset = 8) float x;\n"
        "  layout(offset = 64) vec3 y; float z[]; };\n"
        "void main() { x = a + c; y = b.xyz + d[1].xyy; z[1] = float(z.length()); }\n");
    float u[40] = { 0 };
    u[1] = 1.0f;                             /* a @4 */
    u[8] = 2.0f, u[9] = 3.0f, u[10] = 4.0f;  /* b @32 */
    u[25] = 10.0f;                           /* c @100 */
    u[36] = 20.0f, u[37] = 30.0f;            /* d[1] @144 */
    GLuint bufs[2];
    glGenBuffers(2, bufs);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, bufs[0]);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(u), u, GL_STATIC_DRAW);
    float sb[24] = { 0 };
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 4, bufs[1]);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(sb), sb, GL_DYNAMIC_DRAW);
    glUseProgram(p);
    glDispatchCompute(1, 1, 1);
    glMemoryBarrier(GL_ALL_BARRIER_BITS);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(sb), sb);
    /* z starts at 76 (19), 5 elements fit in the 96-byte buffer */
    CHECK(sb[2] == 11.0f && sb[16] == 22.0f && sb[17] == 33.0f && sb[18] == 34.0f &&
              sb[20] == 5.0f,
          "explicit offsets: x %g y %g %g %g z[1] %g", sb[2], sb[16], sb[17], sb[18], sb[20]);
    GLint n = 0;
    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n);
    for (GLint i = 0; i < n; i++) {
        char name[64];
        glGetActiveUniformName(p, (GLuint)i, sizeof(name), NULL, name);
        CHECK(strncmp(name, "gl4a_", 5) != 0, "private uniform %s is visible", name);
    }
    GLint off = -1;
    GLuint idx = glGetProgramResourceIndex(p, GL_UNIFORM, "c");
    GLenum prop = GL_OFFSET;
    glGetProgramResourceiv(p, GL_UNIFORM, idx, 1, &prop, 1, NULL, &off);
    CHECK(off == 100, "offset of c %d", off);
    glDeleteBuffers(2, bufs);
    glDeleteProgram(p);
    CHECK_GL();
}

static void test_mrt_bindfragdata(void)
{
    const char *fs =
        "#version 330 core\n"
        "out vec4 colorA;\n"
        "out vec4 colorB;\n"
        "void main() { colorA = vec4(1,0,0,1); colorB = vec4(0,0,1,1); }\n";
    GLuint p = glCreateProgram();
    GLuint v = t_shader(GL_VERTEX_SHADER, fullscreen_vs), f = t_shader(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindFragDataLocation(p, 1, "colorA");
    glBindFragDataLocation(p, 0, "colorB");
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "MRT link");
    CHECK(glGetFragDataLocation(p, "colorA") == 1, "colorA location %d",
          glGetFragDataLocation(p, "colorA"));

    GLuint fbo, tex[2];
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenTextures(2, tex);
    for (int i = 0; i < 2; i++) {
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, tex[i], 0);
    }
    GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    glDrawBuffers(2, bufs);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "MRT fbo");
    glViewport(0, 0, 8, 8);
    draw_fullscreen(p);
    unsigned char px[4];
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    t_pixel(1, 1, px);
    CHECK(t_near(px, 0, 0, 255, 255, 1), "attachment0 (colorB) %d %d %d", px[0], px[1], px[2]);
    glReadBuffer(GL_COLOR_ATTACHMENT1);
    t_pixel(1, 1, px);
    CHECK(t_near(px, 255, 0, 0, 255, 1), "attachment1 (colorA) %d %d %d", px[0], px[1], px[2]);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, 64, 64);
    glDeleteFramebuffers(1, &fbo);
    CHECK_GL();
}

static void test_rect_and_1d_array(void)
{
    const char *fs =
        "#version 330 core\n"
        "uniform sampler2DRect rect;\n"
        "uniform sampler1DArray arr;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "  vec4 a = texture(rect, vec2(3.5, 1.5));\n"           /* texel (3,1) */
        "  vec4 b = texture(arr, vec2(0.5, 1.0));\n"            /* layer 1 */
        "  ivec2 sz = textureSize(rect);\n"
        /* (width, layers); ES emulates 1D arrays with 2D arrays (Blender's image engine) */
        "  ivec2 asz = textureSize(arr, 0);\n"
        "  bool ok = sz == ivec2(4, 2) && asz == ivec2(2, 2) && textureSize(arr, 0).x == 2;\n"
        "  o = vec4(a.r, b.g, ok ? 1.0 : 0.0, 1.0);\n"
        "}\n";
    GLuint p = t_program(fullscreen_vs, fs);
    GLuint tex[2];
    glGenTextures(2, tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_RECTANGLE, tex[0]);
    unsigned char rect[4 * 2 * 4];
    memset(rect, 0, sizeof(rect));
    rect[(1 * 4 + 3) * 4 + 0] = 255; /* texel (3,1) red */
    glTexImage2D(GL_TEXTURE_RECTANGLE, 0, GL_RGBA8, 4, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, rect);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_RECTANGLE, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_1D_ARRAY, tex[1]);
    unsigned char arr[2 * 2 * 4] = { 0, 0, 0, 255, 0, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255 };
    glTexImage2D(GL_TEXTURE_1D_ARRAY, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, arr);
    glTexParameteri(GL_TEXTURE_1D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_1D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "rect"), 0);
    glUniform1i(glGetUniformLocation(p, "arr"), 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 255, 255, 255, 255, 1), "rect/1Darray sample %d %d %d", px[0], px[1], px[2]);
    glActiveTexture(GL_TEXTURE0);
    CHECK_GL();
}

static void test_clip_distance(void)
{
    const char *vs =
        "#version 330 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() {\n"
        "  gl_Position = vec4(p[gl_VertexID], 0.0, 1.0);\n"
        "  gl_ClipDistance[0] = gl_Position.x;\n" /* keep only the right half */
        "}\n";
    const char *fs = "#version 330 core\nout vec4 o; void main() { o = vec4(1,0,1,1); }\n";
    GLuint p = t_program(vs, fs);
    glEnable(GL_CLIP_DISTANCE0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    glDisable(GL_CLIP_DISTANCE0);
    unsigned char l[4], r[4];
    t_pixel(10, 32, l);
    t_pixel(50, 32, r);
    CHECK(t_near(l, 0, 0, 0, 255, 1), "clipped half %d %d %d", l[0], l[1], l[2]);
    CHECK(t_near(r, 255, 0, 255, 255, 1), "kept half %d %d %d", r[0], r[1], r[2]);
    /* with the plane disabled nothing is clipped */
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    t_pixel(10, 32, l);
    CHECK(t_near(l, 255, 0, 255, 255, 1), "disabled clip plane still clips %d %d %d", l[0], l[1], l[2]);
    /* GL4ALL's private uniform must not be visible */
    GLint n = 0;
    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n);
    CHECK(n == 0, "hidden uniforms visible: %d active uniforms", n);
    CHECK_GL();
}

static void test_doubles(void)
{
    const char *fs =
        "#version 400 core\n"
        "uniform double scale;\n"
        "out vec4 o;\n"
        "void main() { dvec2 v = dvec2(0.25, 0.5) * scale; o = vec4(vec2(v), 0.0, 1.0); }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    glUseProgram(p);
    glUniform1d(glGetUniformLocation(p, "scale"), 2.0);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 128, 255, 0, 255, 2), "doubles %d %d %d", px[0], px[1], px[2]);
    CHECK_GL();
}

static void test_legacy_glsl(void)
{
    const char *vs =
        "#version 120\n"
        "attribute vec2 pos;\n"
        "varying vec2 uv;\n"
        "void main() { uv = pos * 0.5 + 0.5; gl_Position = vec4(pos, 0.0, 1.0); }\n";
    const char *fs =
        "#version 120\n"
        "varying vec2 uv;\n"
        "uniform sampler2D tex;\n"
        "void main() { gl_FragColor = texture2D(tex, uv) + vec4(0.0, 0.0, 1.0, 0.0); }\n";
    GLuint p = t_program(vs, fs);
    GLuint tex, vbo, va;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    unsigned char red[4] = { 255, 0, 0, 255 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glGenVertexArrays(1, &va);
    glBindVertexArray(va);
    const float v[] = { -1, -1, 3, -1, -1, 3 };
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    GLint loc = glGetAttribLocation(p, "pos");
    glVertexAttribPointer(loc, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(loc);
    glUseProgram(p);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 255, 0, 255, 255, 1), "legacy GLSL %d %d %d", px[0], px[1], px[2]);
    CHECK_GL();
}

/* Written like Firefox's WebRender shaders: #version 150 with a line continuation
 * (GLSL 4.20 syntax that desktop drivers accept everywhere) and gl_FragColor only in
 * a branch that is not compiled, which must not move oFragColor off location 0. */
static void test_multi_version_glsl(void)
{
    const char *vs =
        "#version 150\n"
        "in vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
    const char *fs =
        "#version 150\n"
        "#define GREEN vec4(0.0, \\\n"
        "                   1.0, 0.0, 1.0)\n"
        "#if __VERSION__ < 130\n"
        "#define oFragColor gl_FragColor\n"
        "#else\n"
        "out vec4 oFragColor;\n"
        "#endif\n"
        "void main() { oFragColor = GREEN; }\n";
    GLuint p = t_program(vs, fs);
    CHECK(glGetFragDataLocation(p, "oFragColor") == 0, "oFragColor location %d",
          glGetFragDataLocation(p, "oFragColor"));
    GLuint vbo, va;
    glGenVertexArrays(1, &va);
    glBindVertexArray(va);
    const float v[] = { -1, -1, 3, -1, -1, 3 };
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    GLint loc = glGetAttribLocation(p, "pos");
    glVertexAttribPointer(loc, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(loc);
    glUseProgram(p);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "multi-version GLSL %d %d %d", px[0], px[1], px[2]);
    glDeleteBuffers(1, &vbo);
    glDeleteVertexArrays(1, &va);
    glBindVertexArray(vao);
    CHECK_GL();
}

static void test_separable_pipeline(void)
{
    const char *vs_src[] = { "#version 430 core\n"
                             "out gl_PerVertex { vec4 gl_Position; };\n"
                             "layout(location = 0) out vec4 col;\n"
                             "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
                             "void main() { col = vec4(0, 1, 1, 1); gl_Position = vec4(p[gl_VertexID], 0, 1); }\n" };
    const char *fs_src[] = { "#version 430 core\n"
                             "layout(location = 0) in vec4 col;\n"
                             "out vec4 o; void main() { o = col; }\n" };
    GLuint vp = glCreateShaderProgramv(GL_VERTEX_SHADER, 1, vs_src);
    GLuint fp = glCreateShaderProgramv(GL_FRAGMENT_SHADER, 1, fs_src);
    GLint ok1 = 0, ok2 = 0;
    glGetProgramiv(vp, GL_LINK_STATUS, &ok1);
    glGetProgramiv(fp, GL_LINK_STATUS, &ok2);
    CHECK(ok1 && ok2, "separable programs %d %d", ok1, ok2);
    if (!ok1 || !ok2) {
        char log[2048];
        glGetProgramInfoLog(ok1 ? fp : vp, sizeof(log), NULL, log);
        fprintf(stderr, "%s\n", log);
    }
    GLuint pipe;
    glGenProgramPipelines(1, &pipe);
    glUseProgramStages(pipe, GL_VERTEX_SHADER_BIT, vp);
    glUseProgramStages(pipe, GL_FRAGMENT_SHADER_BIT, fp);
    glUseProgram(0);
    glBindProgramPipeline(pipe);
    glBindVertexArray(vao);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 0, 255, 255, 255, 1), "pipeline %d %d %d", px[0], px[1], px[2]);
    glBindProgramPipeline(0);
    CHECK_GL();
}

static void test_interface_blocks_and_flat(void)
{
    const char *vs =
        "#version 330 core\n"
        "out VS_OUT { vec3 c; flat int id; } vo;\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { vo.c = vec3(1, 0.5, 0); vo.id = 7; gl_Position = vec4(p[gl_VertexID], 0, 1); }\n";
    const char *fs =
        "#version 330 core\n"
        "in VS_OUT { vec3 c; flat int id; } fi;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(fi.c, fi.id == 7 ? 1.0 : 0.0); }\n";
    GLuint p = t_program(vs, fs);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 255, 128, 0, 255, 2), "interface block %d %d %d %d", px[0], px[1], px[2], px[3]);
    CHECK_GL();
}

static void test_point_size(void)
{
    const char *vs =
        "#version 330 core\n"
        "uniform vec2 pos;\n"
        "void main() { gl_Position = vec4(pos, 0.0, 1.0); }\n";
    const char *fs = "#version 330 core\nout vec4 o; void main() { o = vec4(1, 1, 1, 1); }\n";
    GLuint p = t_program(vs, fs);
    glUseProgram(p);
    glUniform2f(glGetUniformLocation(p, "pos"), 0.0f, 0.0f);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glPointSize(8.0f);
    glBindVertexArray(vao);
    glDrawArrays(GL_POINTS, 0, 1);
    glPointSize(1.0f);
    unsigned char px[4];
    t_pixel(29, 29, px); /* 3 px from the center: inside an 8 px point only */
    CHECK(px[0] == 255, "glPointSize(8) point too small (%d)", px[0]);
    GLint n = 0;
    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n);
    CHECK(n == 1, "active uniforms %d (want 1: pos)", n);
    char name[32] = "";
    GLint sz;
    GLenum ty;
    glGetActiveUniform(p, 0, sizeof(name), NULL, &sz, &ty, name);
    CHECK(strcmp(name, "pos") == 0, "active uniform 0 is '%s'", name);
    GLuint idx = 0;
    const char *names[] = { "pos" };
    glGetUniformIndices(p, 1, names, &idx);
    CHECK(idx == 0, "uniform index of pos %u", idx);
    CHECK_GL();
}

static void test_subroutines(void)
{
    const char *fs =
        "#version 400 core\n"
        "subroutine vec4 ColorFn(vec2 uv);\n"
        "subroutine float ScaleFn();\n"
        "subroutine(ColorFn) vec4 red(vec2 uv) { return vec4(1, 0, 0, 1); }\n"
        "subroutine(ColorFn) vec4 blue(vec2 uv) { return vec4(0, 0, uv.x, 1); }\n"
        "subroutine(ScaleFn) float half_() { return 0.5; }\n"
        "subroutine(ScaleFn) float one() { return 1.0; }\n"
        "subroutine uniform ColorFn colorFn;\n"
        "subroutine uniform ScaleFn scale[2];\n"
        "uniform float tint;\n"
        "out vec4 o;\n"
        "void main() { o = colorFn(vec2(1.0)) * scale[1]() * tint; }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    glUseProgram(p);
    glUniform1f(glGetUniformLocation(p, "tint"), 1.0f);
    GLint nlocs = 0, nsubs = 0, nunis = 0;
    glGetProgramStageiv(p, GL_FRAGMENT_SHADER, GL_ACTIVE_SUBROUTINE_UNIFORM_LOCATIONS, &nlocs);
    glGetProgramStageiv(p, GL_FRAGMENT_SHADER, GL_ACTIVE_SUBROUTINES, &nsubs);
    glGetProgramStageiv(p, GL_FRAGMENT_SHADER, GL_ACTIVE_SUBROUTINE_UNIFORMS, &nunis);
    CHECK(nlocs == 3 && nsubs == 4 && nunis == 2, "subroutine counts %d %d %d", nlocs, nsubs, nunis);
    GLuint i_red = glGetSubroutineIndex(p, GL_FRAGMENT_SHADER, "red");
    GLuint i_blue = glGetSubroutineIndex(p, GL_FRAGMENT_SHADER, "blue");
    GLuint i_half = glGetSubroutineIndex(p, GL_FRAGMENT_SHADER, "half_");
    GLuint i_one = glGetSubroutineIndex(p, GL_FRAGMENT_SHADER, "one");
    GLint l_color = glGetSubroutineUniformLocation(p, GL_FRAGMENT_SHADER, "colorFn");
    GLint l_scale = glGetSubroutineUniformLocation(p, GL_FRAGMENT_SHADER, "scale");
    CHECK(i_red != GL_INVALID_INDEX && i_blue != GL_INVALID_INDEX && l_color >= 0 && l_scale >= 0,
          "subroutine lookups");
    GLuint idx[3];
    idx[l_color] = i_blue;
    idx[l_scale] = i_half;
    idx[l_scale + 1] = i_one;
    glUniformSubroutinesuiv(GL_FRAGMENT_SHADER, 3, idx);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 0, 0, 255, 255, 1), "blue * one %d %d %d", px[0], px[1], px[2]);
    idx[l_color] = i_red;
    idx[l_scale + 1] = i_half;
    glUniformSubroutinesuiv(GL_FRAGMENT_SHADER, 3, idx);
    draw_fullscreen(p);
    t_pixel(5, 5, px);
    CHECK(t_near(px, 128, 0, 0, 128, 1), "red * half %d %d %d %d", px[0], px[1], px[2], px[3]);
    GLuint got = 99;
    glGetUniformSubroutineuiv(GL_FRAGMENT_SHADER, l_color, &got);
    CHECK(got == i_red, "glGetUniformSubroutineuiv %u", got);
    GLint compat[4] = { -1, -1, -1, -1 }, ncompat = 0;
    glGetActiveSubroutineUniformiv(p, GL_FRAGMENT_SHADER, 0, GL_NUM_COMPATIBLE_SUBROUTINES, &ncompat);
    glGetActiveSubroutineUniformiv(p, GL_FRAGMENT_SHADER, 0, GL_COMPATIBLE_SUBROUTINES, compat);
    CHECK(ncompat == 2, "compatible subroutines %d", ncompat);
    char name[32] = "";
    glGetActiveSubroutineName(p, GL_FRAGMENT_SHADER, i_one, sizeof(name), NULL, name);
    CHECK(strcmp(name, "one") == 0, "subroutine name '%s'", name);
    GLint nu = 0;
    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &nu);
    CHECK(nu == 1, "active uniforms %d (subroutine selectors must be hidden)", nu);
    CHECK_GL();
}

static void test_object_lifetimes(void)
{
    const char *vs = "#version 330 core\nvoid main() { gl_Position = vec4(0); }\n";
    const char *fs = "#version 330 core\nout vec4 o; void main() { o = vec4(1); }\n";
    GLuint a = t_shader(GL_VERTEX_SHADER, vs);
    GLuint p = glCreateProgram();
    glAttachShader(p, a);
    glDeleteShader(a); /* flagged for deletion, still attached */
    CHECK(glIsShader(a), "flagged shader must still be a shader object");
    GLuint b = glCreateShader(GL_FRAGMENT_SHADER);
    CHECK(b != a, "name of a live shader was reused (%u)", b);
    glShaderSource(b, 1, &fs, NULL);
    glCompileShader(b);
    glAttachShader(p, b);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "link after delete-while-attached");
    glDeleteShader(b);
    glUseProgram(p);
    glDeleteProgram(p);
    CHECK(glIsProgram(p), "current program must survive glDeleteProgram");
    glUseProgram(0);
    CHECK(!glIsProgram(p) && !glIsShader(a), "program and shaders freed once unused");
    CHECK_GL();
}

static void test_dual_source_blend(void)
{
    GLint maxdual = 0;
    glGetIntegerv(GL_MAX_DUAL_SOURCE_DRAW_BUFFERS, &maxdual);
    if (maxdual < 1) {
        printf("dual-source blending unavailable, skipped\n");
        return;
    }
    const char *fs =
        "#version 330 core\n"
        "layout(location = 0, index = 0) out vec4 color;\n"
        "layout(location = 0, index = 1) out vec4 factor;\n"
        "void main() { color = vec4(1.0, 0.5, 0.0, 1.0); factor = vec4(0.25, 0.5, 0.25, 0.0); }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    CHECK(glGetFragDataIndex(p, "factor") == 1 && glGetFragDataLocation(p, "factor") == 0,
          "frag data index/location %d %d", glGetFragDataIndex(p, "factor"),
          glGetFragDataLocation(p, "factor"));
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_SRC1_COLOR); /* dst' = src + dst * src1 */
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 255, 128, 64, 255, 1), "dual-source blend %d %d %d %d", px[0], px[1], px[2], px[3]);
    /* ordinary program afterwards: fixed-function blending must be back */
    const char *fs2 = "#version 330 core\nout vec4 o; void main() { o = vec4(0.0, 0.0, 0.0, 0.5); }\n";
    GLuint p2 = t_program(fullscreen_vs, fs2);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    draw_fullscreen(p2);
    t_pixel(5, 5, px);
    CHECK(t_near(px, 128, 64, 32, -1, 2), "blend after shader-blend program %d %d %d", px[0], px[1], px[2]);
    glDisable(GL_BLEND);
    CHECK_GL();
}

static void test_depth_clamp(void)
{
    const char *vs =
        "#version 330 core\n"
        "uniform float z;\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], z, 1.0); }\n";
    const char *fs = "#version 330 core\nuniform vec4 c; out vec4 o; void main() { o = c; }\n";
    GLuint p = t_program(vs, fs);
    glUseProgram(p);
    glUniform1f(glGetUniformLocation(p, "z"), 2.0f); /* beyond the far plane */
    glUniform4f(glGetUniformLocation(p, "c"), 1, 0, 0, 1);
    glClearColor(0, 0, 0, 1);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 0, 0, 255, 1), "unclamped far geometry drawn %d %d %d", px[0], px[1], px[2]);
    glEnable(GL_DEPTH_CLAMP);
    CHECK(glIsEnabled(GL_DEPTH_CLAMP), "GL_DEPTH_CLAMP not enabled");
    draw_fullscreen(p);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 255, 0, 0, 255, 1), "depth clamp %d %d %d", px[0], px[1], px[2]);
    /* uniforms set while the clamped variant is in use reach it */
    glUniform4f(glGetUniformLocation(p, "c"), 0, 1, 0, 1);
    draw_fullscreen(p);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "uniform update under depth clamp %d %d %d", px[0], px[1], px[2]);
    /* near side: clamped to 0, passes LESS against a cleared depth of 0.5 */
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDepthFunc(GL_LESS);
    glUniform1f(glGetUniformLocation(p, "z"), -3.0f);
    glUniform4f(glGetUniformLocation(p, "c"), 0, 0, 1, 1);
    draw_fullscreen(p);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 0, 255, 255, 1), "near depth clamp %d %d %d", px[0], px[1], px[2]);
    glDisable(GL_DEPTH_CLAMP);
    glUniform4f(glGetUniformLocation(p, "c"), 1, 1, 1, 1);
    draw_fullscreen(p);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 0, 255, 255, 1), "near geometry not clipped after disable %d %d %d", px[0], px[1], px[2]);
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClearDepth(1.0);
    CHECK_GL();
}

static void test_logic_op(void)
{
    if (!t_has_extension("GL_ARB_blend_func_extended")) { /* both need framebuffer fetch */
        printf("logic ops unavailable, skipped\n");
        return;
    }
    const char *fs = "#version 330 core\nuniform vec4 c; out vec4 o; void main() { o = c; }\n";
    GLuint p = t_program(fullscreen_vs, fs);
    glUseProgram(p);
    glUniform4f(glGetUniformLocation(p, "c"), 1, 0, 1, 1);
    glClearColor(0.2f, 0.4f, 0.6f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 51 ^ 255, 102, 153 ^ 255, 0, 1), "logic op XOR %d %d %d %d", px[0], px[1], px[2], px[3]);
    glLogicOp(GL_AND_INVERTED); /* ~s & d */
    glUniform4f(glGetUniformLocation(p, "c"), 0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    t_pixel(5, 5, px);
    CHECK(t_near(px, 51, 102, 153, 255, 1), "logic op AND_INVERTED %d %d %d %d", px[0], px[1], px[2], px[3]);
    glDisable(GL_COLOR_LOGIC_OP);
    glUniform4f(glGetUniformLocation(p, "c"), 1, 1, 0, 1);
    draw_fullscreen(p);
    t_pixel(5, 5, px);
    CHECK(t_near(px, 255, 255, 0, 255, 1), "after logic op disabled %d %d %d", px[0], px[1], px[2]);
    glLogicOp(GL_COPY);
    CHECK_GL();
}

static void test_provoking_vertex(void)
{
    const char *vs =
        "#version 330 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "const vec3 c[3] = vec3[](vec3(1,0,0), vec3(0,1,0), vec3(0,0,1));\n"
        "flat out vec3 col;\n"
        "void main() { col = c[gl_VertexID]; gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";
    const char *fs = "#version 330 core\nflat in vec3 col; out vec4 o; void main() { o = vec4(col, 1); }\n";
    GLuint p = t_program(vs, fs);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 0, 255, 255, 1), "last vertex convention %d %d %d", px[0], px[1], px[2]);
    glProvokingVertex(GL_FIRST_VERTEX_CONVENTION);
    draw_fullscreen(p);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 255, 0, 0, 255, 1), "first vertex convention (triangles) %d %d %d", px[0], px[1], px[2]);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 3);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 255, 0, 0, 255, 1), "first vertex convention (strip) %d %d %d", px[0], px[1], px[2]);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_LINES, 0, 2); /* bottom edge, from red to green */
    t_pixel(20, 0, px);
    CHECK(t_near(px, 255, 0, 0, 255, 1), "first vertex convention (lines) %d %d %d", px[0], px[1], px[2]);
    glProvokingVertex(GL_LAST_VERTEX_CONVENTION);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_LINES, 0, 2);
    t_pixel(20, 0, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "last vertex convention (lines) %d %d %d", px[0], px[1], px[2]);
    CHECK_GL();
}

static void test_viewport_array(void)
{
    GLint maxvp = 0;
    glGetIntegerv(GL_MAX_VIEWPORTS, &maxvp);
    CHECK(maxvp >= 16, "GL_MAX_VIEWPORTS %d", maxvp);
    if (maxvp < 2)
        return;
    const char *gs =
        "#version 430 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 6) out;\n"
        "void main() {\n"
        "  for (int v = 0; v < 2; v++) {\n"
        "    for (int i = 0; i < 3; i++) {\n"
        "      gl_ViewportIndex = v;\n"
        "      gl_Position = gl_in[i].gl_Position;\n"
        "      EmitVertex();\n"
        "    }\n"
        "    EndPrimitive();\n"
        "  }\n"
        "}\n";
    const char *fs =
        "#version 430 core\nout vec4 o;\n"
        "void main() { o = gl_ViewportIndex == 0 ? vec4(1,0,0,1) : vec4(0,1,0,1); }\n";
    GLuint p = t_program3(fullscreen_vs, gs, fs);
    glViewportIndexedf(0, 0, 0, 32, 64);
    glViewportIndexedf(1, 32, 0, 32, 64);
    glScissorIndexed(1, 32, 0, 16, 64);
    glEnablei(GL_SCISSOR_TEST, 1);
    CHECK(glIsEnabledi(GL_SCISSOR_TEST, 1) && !glIsEnabledi(GL_SCISSOR_TEST, 0), "indexed scissor enables");
    GLfloat vp[4];
    glGetFloati_v(GL_VIEWPORT, 1, vp);
    CHECK(vp[0] == 32 && vp[2] == 32, "viewport 1 query %g %g %g %g", vp[0], vp[1], vp[2], vp[3]);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    unsigned char a[4], b[4], c[4];
    t_pixel(10, 32, a);
    t_pixel(40, 32, b);
    t_pixel(56, 32, c);
    CHECK(t_near(a, 255, 0, 0, 255, 1), "viewport 0 %d %d %d", a[0], a[1], a[2]);
    CHECK(t_near(b, 0, 255, 0, 255, 1), "viewport 1 %d %d %d", b[0], b[1], b[2]);
    CHECK(t_near(c, 0, 0, 0, 255, 1), "scissor 1 %d %d %d", c[0], c[1], c[2]);
    /* a program without gl_ViewportIndex uses viewport 0 and scissor 0 (disabled) */
    const char *fs2 = "#version 330 core\nout vec4 o; void main() { o = vec4(0,0,1,1); }\n";
    GLuint p2 = t_program(fullscreen_vs, fs2);
    draw_fullscreen(p2);
    t_pixel(10, 32, a);
    t_pixel(40, 32, b);
    CHECK(t_near(a, 0, 0, 255, 255, 1) && t_near(b, 0, 255, 0, 255, 1),
          "plain program after viewport array %d %d %d / %d %d %d", a[0], a[1], a[2], b[0], b[1], b[2]);
    /* glClear honours scissor 0 only */
    glEnablei(GL_SCISSOR_TEST, 0);
    glScissorIndexed(0, 0, 0, 8, 8);
    glClear(GL_COLOR_BUFFER_BIT);
    t_pixel(10, 32, a);
    t_pixel(2, 2, b);
    CHECK(t_near(a, 0, 0, 255, 255, 1) && t_near(b, 0, 0, 0, 255, 1), "scissored clear %d %d %d / %d %d %d",
          a[0], a[1], a[2], b[0], b[1], b[2]);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, 64, 64);
    CHECK_GL();
}

static void test_vertex_ssbo(void)
{
    GLint n = 0;
    glGetIntegerv(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, &n);
    if (n < 1) {
        printf("vertex shader storage blocks unavailable, skipped\n");
        return;
    }
    const char *vs =
        "#version 430 core\n"
        "layout(std430, binding = 3) readonly buffer B {\n"
        "  vec2 offs[3]; vec4 color; mat2 m; int count; float scale[];\n"
        "};\n"
        "out vec4 c;\n"
        "void main() {\n"
        "  gl_Position = vec4(offs[gl_VertexID], 0.0, 1.0);\n"
        "  c = vec4(m * color.xy, color.z * scale[1], float(count) / 7.0 * float(scale.length()) / 3.0);\n"
        "}\n";
    const char *fs = "#version 330 core\nin vec4 c; out vec4 o; void main() { o = c; }\n";
    GLuint p = t_program(vs, fs);
    float data[16 + 20];
    memset(data, 0, sizeof(data));
    float *d = data + 16; /* bound at byte offset 64 */
    d[0] = -1; d[1] = -1; d[2] = 3; d[3] = -1; d[4] = -1; d[5] = 3;
    d[8] = 0.25f; d[9] = 0.5f; d[10] = 0.75f; d[11] = 1.0f;
    d[12] = 2; d[13] = 0; d[14] = 0; d[15] = 1;
    int count = 7;
    memcpy(&d[16], &count, 4);
    d[17] = 0.5f; d[18] = 1.0f; d[19] = 2.0f;
    GLuint buf;
    glGenBuffers(1, &buf);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, buf);
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(data), data, GL_STATIC_DRAW);
    glBindBufferRange(GL_SHADER_STORAGE_BUFFER, 3, buf, 64, 80);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char px[4];
    t_pixel(20, 20, px);
    CHECK(t_near(px, 128, 128, 191, 255, 2), "vertex shader storage block %d %d %d %d", px[0], px[1], px[2], px[3]);
    /* rebinding takes effect at the next draw */
    d[8] = 0.0f;
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(data), data);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, 0);
    glBindBufferRange(GL_SHADER_STORAGE_BUFFER, 3, buf, 64, 80);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 128, 191, 255, 2), "updated storage block %d %d %d %d", px[0], px[1], px[2], px[3]);
    /* updates without rebinding: sub-data, then re-specifying the data store
     * (orphaning, as streaming apps do) must be seen by the next draw */
    d[8] = 0.25f;
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(data), data);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 128, 128, 191, 255, 2), "sub-data storage block %d %d %d %d", px[0], px[1], px[2], px[3]);
    d[8] = 0.0f;
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(data), data, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 128, 191, 255, 2), "orphaned storage block %d %d %d %d", px[0], px[1], px[2], px[3]);
    d[8] = 0.25f;
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(data), NULL, GL_STREAM_DRAW);
    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(data), data);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 128, 128, 191, 255, 2), "orphaned+sub-data storage block %d %d %d %d", px[0], px[1], px[2], px[3]);
    /* updates between draws with no synchronization in between (streaming,
     * e.g. text batches): each draw must see the data current at its call */
    GLint box[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < 4; i++) {
        d[8] = (i & 1) ? 0.25f : 0.0f;
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, sizeof(data), data);
        glScissor(i * 8, 0, 8, 64);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_SCISSOR_TEST);
    glScissor(box[0], box[1], box[2], box[3]);
    for (int i = 0; i < 4; i++) {
        t_pixel(i * 8 + 4, 20, px);
        CHECK(t_near(px, (i & 1) ? 128 : 0, 128, 191, 255, 2), "streamed storage block %d: %d %d %d %d",
              i, px[0], px[1], px[2], px[3]);
    }
    /* whole-buffer binding that grows */
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 3, buf);
    float big[64];
    memset(big, 0, sizeof(big));
    memcpy(big, d, 20 * sizeof(float));
    big[8] = 0.0f;
    glBufferData(GL_SHADER_STORAGE_BUFFER, sizeof(big), big, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(20, 20, px);
    CHECK(t_near(px, 0, 128, 191, 255, 2), "grown storage block %d %d %d %d", px[0], px[1], px[2], px[3]);
    glDeleteBuffers(1, &buf);
    CHECK_GL();
}

/* gl_in redeclared with fewer members than the vertex shader writes */
static void test_narrow_gl_in(void)
{
    const char *vs =
        "#version 430 core\n"
        "out gl_PerVertex { vec4 gl_Position; float gl_PointSize; float gl_ClipDistance[1]; };\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); gl_ClipDistance[0] = 1.0; }\n";
    const char *gs =
        "#version 430 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "in gl_PerVertex { vec4 gl_Position; } gl_in[];\n"
        "void main() {\n"
        "  for (int i = 0; i < 3; i++) { gl_Position = gl_in[i].gl_Position; EmitVertex(); }\n"
        "}\n";
    const char *fs = "#version 430 core\nout vec4 o; void main() { o = vec4(0.0, 1.0, 0.0, 1.0); }\n";
    GLuint p = t_program3(vs, gs, fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "narrowed gl_in link");
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    unsigned char px[4];
    t_pixel(10, 10, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "narrowed gl_in draw %d %d %d", px[0], px[1], px[2]);
    glDeleteProgram(p);
    /* stages on both sides of GLSL 4.50 (implicit gl_CullDistance) */
    const char *vs460 =
        "#version 460 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";
    const char *gs430 =
        "#version 430 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "void main() {\n"
        "  for (int i = 0; i < 3; i++) { gl_Position = gl_in[i].gl_Position; EmitVertex(); }\n"
        "}\n";
    p = t_program3(vs460, gs430, fs);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "4.60 vertex + 4.30 geometry link");
    glDeleteProgram(p);
    /* integer varying: flat out of the vertex shader, unqualified geometry input */
    const char *vsi =
        "#version 430 core\n"
        "flat out int vi;\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); vi = 1; }\n";
    const char *gsi =
        "#version 430 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "in int vi[];\n"
        "flat out int fo;\n"
        "void main() {\n"
        "  for (int i = 0; i < 3; i++) { gl_Position = gl_in[i].gl_Position; fo = vi[i]; EmitVertex(); }\n"
        "}\n";
    const char *fsi = "#version 430 core\nflat in int fo; out vec4 o;\n"
                      "void main() { o = vec4(0.0, float(fo), 0.0, 1.0); }\n";
    p = t_program3(vsi, gsi, fsi);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "flat integer vertex output into a geometry shader");
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    t_pixel(10, 10, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "integer varying through a geometry shader %d %d %d", px[0],
          px[1], px[2]);
    glDeleteProgram(p);
    CHECK_GL();
}

static void test_clip_distance_gs(void)
{
    /* the vertex shader's distances are ignored: the geometry shader is the last
     * pre-rasterization stage and writes its own */
    const char *vs =
        "#version 330 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); gl_ClipDistance[0] = -1.0; }\n";
    const char *gs =
        "#version 330 core\n"
        "layout(triangles) in;\n"
        "layout(triangle_strip, max_vertices = 3) out;\n"
        "void main() {\n"
        "  for (int i = 0; i < 3; i++) {\n"
        "    gl_Position = gl_in[i].gl_Position;\n"
        "    gl_ClipDistance[0] = gl_Position.y;\n" /* keep the top half */
        "    EmitVertex();\n"
        "  }\n"
        "  EndPrimitive();\n"
        "}\n";
    const char *fs = "#version 330 core\nout vec4 o; void main() { o = vec4(0,1,1,1); }\n";
    GLuint p = t_program3(vs, gs, fs);
    glEnable(GL_CLIP_DISTANCE0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    glDisable(GL_CLIP_DISTANCE0);
    unsigned char lo[4], hi[4];
    t_pixel(32, 10, lo);
    t_pixel(32, 50, hi);
    CHECK(t_near(lo, 0, 0, 0, 255, 1), "GS clipped half %d %d %d", lo[0], lo[1], lo[2]);
    CHECK(t_near(hi, 0, 255, 255, 255, 1), "GS kept half %d %d %d", hi[0], hi[1], hi[2]);
    CHECK_GL();
}

static void test_clip_distance_tess(void)
{
    const char *vs =
        "#version 400 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";
    const char *tcs =
        "#version 400 core\n"
        "layout(vertices = 3) out;\n"
        "void main() {\n"
        "  gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;\n"
        "  gl_TessLevelOuter[0] = gl_TessLevelOuter[1] = gl_TessLevelOuter[2] = 1.0;\n"
        "  gl_TessLevelInner[0] = 1.0;\n"
        "}\n";
    const char *tes =
        "#version 400 core\n"
        "layout(triangles) in;\n"
        "void main() {\n"
        "  gl_Position = gl_TessCoord.x * gl_in[0].gl_Position + gl_TessCoord.y * gl_in[1].gl_Position +\n"
        "                gl_TessCoord.z * gl_in[2].gl_Position;\n"
        "  gl_ClipDistance[0] = -gl_Position.x;\n" /* keep the left half */
        "}\n";
    const char *fs = "#version 330 core\nout vec4 o; void main() { o = vec4(1,1,0,1); }\n";
    GLuint p = glCreateProgram();
    GLuint s[4] = { t_shader(GL_VERTEX_SHADER, vs), t_shader(GL_TESS_CONTROL_SHADER, tcs),
                    t_shader(GL_TESS_EVALUATION_SHADER, tes), t_shader(GL_FRAGMENT_SHADER, fs) };
    for (int i = 0; i < 4; i++)
        glAttachShader(p, s[i]);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "tessellation clip program link");
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "%s\n", log);
        return;
    }
    glPatchParameteri(GL_PATCH_VERTICES, 3);
    glEnable(GL_CLIP_DISTANCE0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(p);
    glBindVertexArray(vao);
    glDrawArrays(GL_PATCHES, 0, 3);
    glDisable(GL_CLIP_DISTANCE0);
    unsigned char l[4], r[4];
    t_pixel(10, 32, l);
    t_pixel(50, 32, r);
    CHECK(t_near(l, 255, 255, 0, 255, 1), "TES kept half %d %d %d", l[0], l[1], l[2]);
    CHECK(t_near(r, 0, 0, 0, 255, 1), "TES clipped half %d %d %d", r[0], r[1], r[2]);
    CHECK_GL();
}

static void test_clip_control(void)
{
    const char *vs =
        "#version 330 core\n"
        "uniform vec3 off;\n" /* x, y offset and z */
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(1,-1), vec2(-1,1));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID] * 0.5 + off.xy, off.z, 1.0); }\n";
    const char *fs = "#version 330 core\nout vec4 o; void main() { o = vec4(1,0.5,0,1); }\n";
    GLuint p = t_program(vs, fs);
    glUseProgram(p);
    GLint off = glGetUniformLocation(p, "off");
    unsigned char px[4];
    /* zero-to-one depth: z = 0.5 is window depth 0.5 (0.75 with -1..1) */
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    GLint v = 0;
    glGetIntegerv(GL_CLIP_DEPTH_MODE, &v);
    CHECK(v == GL_ZERO_TO_ONE, "GL_CLIP_DEPTH_MODE query");
    glClearColor(0, 0, 0, 1);
    glClearDepth(0.6);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUniform3f(off, 0, 0, 0.5f);
    draw_fullscreen(p);
    t_pixel(28, 28, px);
    CHECK(t_near(px, 255, 128, 0, 255, 1), "zero-to-one depth 0.5 passes LESS 0.6: %d %d %d", px[0], px[1], px[2]);
    /* z = -0.5 is outside [0, w]: clipped */
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUniform3f(off, 0, 0, -0.5f);
    draw_fullscreen(p);
    t_pixel(28, 28, px);
    CHECK(t_near(px, 0, 0, 0, 255, 1), "zero-to-one depth clips z < 0: %d %d %d", px[0], px[1], px[2]);
    /* back to -1..1: z = 0.5 is depth 0.75 and fails LESS 0.6 */
    glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUniform3f(off, 0, 0, 0.5f);
    draw_fullscreen(p);
    t_pixel(28, 28, px);
    CHECK(t_near(px, 0, 0, 0, 255, 1), "-1..1 depth 0.75 fails LESS 0.6: %d %d %d", px[0], px[1], px[2]);
    glDisable(GL_DEPTH_TEST);
    glClearDepth(1.0);
    /* upper-left origin: a triangle in the top half of clip space lands in the
     * bottom rows; back-face culling keeps the same (counter-clockwise) triangles */
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glClipControl(GL_UPPER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    glClear(GL_COLOR_BUFFER_BIT);
    glUniform3f(off, 0, 0.5f, 0);
    draw_fullscreen(p);
    unsigned char top[4], bottom[4];
    t_pixel(20, 44, top);
    t_pixel(20, 20, bottom);
    CHECK(t_near(bottom, 255, 128, 0, 255, 1) && t_near(top, 0, 0, 0, 255, 1),
          "upper-left origin flips y and keeps facing: bottom %d top %d", bottom[0], top[0]);
    glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    glClear(GL_COLOR_BUFFER_BIT);
    draw_fullscreen(p);
    t_pixel(20, 44, top);
    CHECK(t_near(top, 255, 128, 0, 255, 1), "lower-left origin restored: top %d", top[0]);
    glDisable(GL_CULL_FACE);
    CHECK_GL();
}

static void test_draw_parameters(void)
{
    if (!t_has_extension("GL_ARB_shader_draw_parameters")) {
        printf("draw parameters unavailable, skipped\n");
        return;
    }
    /* each draw covers one quarter column; the color encodes the parameters */
    const char *vs =
        "#version 430 core\n"
        "#extension GL_ARB_shader_draw_parameters : require\n"
        "out vec4 c;\n"
        "void main() {\n"
        "  int v = gl_VertexID - gl_BaseVertexARB;\n" /* 0..3 within the quad */
        "  int col = gl_DrawIDARB + gl_BaseInstanceARB;\n"
        "  float x0 = -1.0 + 0.5 * float(col);\n"
        "  vec2 p = vec2(x0 + 0.5 * float(v & 1), float(v >> 1) * 2.0 - 1.0);\n"
        /* alpha: gl_InstanceID starts at 0 whatever the base instance (Mali adds the
         * baseInstance of indirect commands to it) */
        "  c = vec4(float(gl_DrawIDARB) / 4.0, float(gl_BaseInstanceARB) / 4.0, float(gl_BaseVertexARB) / 16.0,\n"
        "           gl_InstanceID == 0 ? 1.0 : 0.5);\n"
        "  gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n";
    const char *fs = "#version 330 core\nin vec4 c; out vec4 o; void main() { o = c; }\n";
    GLuint p = t_program(vs, fs);
    glUseProgram(p);
    glBindVertexArray(vao);
    GLushort idx[16];
    for (int i = 0; i < 16; i++)
        idx[i] = (GLushort)(i % 4);
    GLuint ebo, ib;
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    unsigned char px[4];
    /* direct: base vertex 8, base instance 2 -> column 2 */
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawElementsInstancedBaseVertexBaseInstance(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, 0, 1, 8, 2);
    t_pixel(40, 32, px);
    CHECK(t_near(px, 0, 128, 128, 255, 2), "direct draw parameters %d %d %d", px[0], px[1], px[2]);
    /* multi-draw: gl_DrawID 0..3 */
    glClear(GL_COLOR_BUFFER_BIT);
    GLsizei counts[4] = { 4, 4, 4, 4 };
    const void *offs[4] = { 0, 0, 0, 0 };
    glMultiDrawElements(GL_TRIANGLE_STRIP, counts, GL_UNSIGNED_SHORT, offs, 4);
    for (int k = 0; k < 4; k++) {
        t_pixel(8 + 16 * k, 32, px);
        CHECK(t_near(px, 64 * k, 0, 0, 255, 2), "multi-draw gl_DrawID %d: %d %d %d", k, px[0], px[1], px[2]);
    }
    /* multi-draw indirect: commands {count, instances, firstIndex, baseVertex, baseInstance} */
    const GLuint cmds[] = { 4, 1, 0, 4, 0,   4, 1, 4, 8, 1 };
    glGenBuffers(1, &ib);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, ib);
    glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(cmds), cmds, GL_STATIC_DRAW);
    glClear(GL_COLOR_BUFFER_BIT);
    glMultiDrawElementsIndirect(GL_TRIANGLE_STRIP, GL_UNSIGNED_SHORT, 0, 2, 0);
    t_pixel(8, 32, px);   /* draw 0: column 0, base vertex 4 */
    CHECK(t_near(px, 0, 0, 64, 255, 2), "indirect draw 0 %d %d %d", px[0], px[1], px[2]);
    t_pixel(40, 32, px);  /* draw 1: column 1 + 1, base vertex 8, base instance 1 */
    CHECK(t_near(px, 64, 64, 128, 255, 2), "indirect draw 1 %d %d %d", px[0], px[1], px[2]);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    glDeleteBuffers(1, &ib);
    glDeleteBuffers(1, &ebo);
    CHECK_GL();
}

static void test_noperspective(void)
{
    const char *vs =
        "#version 330 core\n"
        "noperspective out float u;\n"
        "out Blk { noperspective float v; smooth float p; } blk;\n"
        "const vec2 q[4] = vec2[](vec2(-1,-1), vec2(1,-1), vec2(-1,1), vec2(1,1));\n"
        "void main() {\n"
        "  vec2 xy = q[gl_VertexID];\n"
        "  float w = xy.x < 0.0 ? 1.0 : 3.0;\n"
        "  u = xy.x * 0.5 + 0.5; blk.v = u; blk.p = u;\n"
        "  gl_Position = vec4(xy * w, 0.0, w);\n"
        "}\n";
    const char *fs =
        "#version 330 core\n"
        "noperspective in float u;\n"
        "in Blk { noperspective float v; smooth float p; } blk;\n"
        "out vec4 o;\n"
        "void main() { o = vec4(u, blk.v, blk.p, 1.0); }\n";
    GLuint p = t_program(vs, fs);
    glUseProgram(p);
    glBindVertexArray(vao);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    unsigned char px[4];
    t_pixel(32, 32, px);
    /* screen-linear 0.5 for the noperspective ones, perspective-correct 0.25 */
    CHECK(t_near(px, 128, 128, 64, 255, 3), "noperspective %d %d %d", px[0], px[1], px[2]);
    CHECK_GL();
}

int main(void)
{
    t_init(4, 3, 64, 64);
    glGenVertexArrays(1, &vao);
    test_geometry_shader();
    test_tessellation();
    test_compute_ssbo_image();
    test_image_formats();
    test_large_work_groups();
    test_mrt_bindfragdata();
    test_rect_and_1d_array();
    test_clip_distance();
    test_doubles();
    test_legacy_glsl();
    test_multi_version_glsl();
    test_separable_pipeline();
    test_interface_blocks_and_flat();
    test_point_size();
    test_subroutines();
    test_object_lifetimes();
    test_dual_source_blend();
    test_depth_clamp();
    test_logic_op();
    test_provoking_vertex();
    test_viewport_array();
    test_vertex_ssbo();
    test_clip_distance_gs();
    test_narrow_gl_in();
    test_clip_distance_tess();
    test_clip_control();
    test_draw_parameters();
    test_noperspective();
    test_image_uniforms();
    test_get_uniform_bounds();
    test_explicit_offsets();
    t_finish();
    return t_report("t_shaders");
}
