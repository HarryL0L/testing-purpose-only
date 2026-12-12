/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Texture formats and pixel transfers that need GL4ALL conversion. */
#include "harness.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static GLuint fbo;

/* Attaches tex level 0 to a read framebuffer and reads one pixel as float RGBA. */
static void read_texel_f(GLuint tex, int x, int y, float out[4])
{
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_FLOAT, out);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
}

/* GL (unlike ES immutable storage) accepts zero-sized multisample images. */
static void test_ms_zero_size(void)
{
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 1, GL_RGBA8, 0, 0, GL_TRUE);
    CHECK_GL();
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, 0);
    glTexImage3DMultisample(GL_TEXTURE_2D_MULTISAMPLE_ARRAY, 1, GL_RGBA8, 0, 0, 0, GL_TRUE);
    CHECK_GL();
}

static void test_rgb16f_renderable(void)
{
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, 4, 4, 0, GL_RGB, GL_FLOAT, NULL);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    CHECK(st == GL_FRAMEBUFFER_COMPLETE, "RGB16F not renderable: 0x%x", st);
    glClearColor(2.5f, -1.0f, 0.25f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    float c[4];
    read_texel_f(tex, 1, 1, c);
    CHECK(c[0] == 2.5f && c[1] == -1.0f && c[2] == 0.25f, "RGB16F %f %f %f", c[0], c[1], c[2]);
    GLint ifmt = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &ifmt);
    CHECK(ifmt == GL_RGB16F, "internal format query 0x%x", ifmt);
    CHECK_GL();
}

static void test_norm16_and_packed(void)
{
    GLuint tex[3];
    glGenTextures(3, tex);
    /* R16 uploaded as unsigned shorts */
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    const GLushort r16[4] = { 0, 16384, 32768, 65535 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, 2, 2, 0, GL_RED, GL_UNSIGNED_SHORT, r16);
    GLushort back[4] = { 1, 1, 1, 1 };
    glPixelStorei(GL_PACK_ALIGNMENT, 2);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RED, GL_UNSIGNED_SHORT, back);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    CHECK(back[0] == 0 && back[3] == 65535 && abs(back[1] - 16384) <= 1, "R16 roundtrip %u %u %u %u",
          back[0], back[1], back[2], back[3]);

    /* GL_UNSIGNED_SHORT_5_6_5_REV into RGB8: red = 0x001F */
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    const GLushort px565[1] = { 0x001F };
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 1, 1, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5_REV, px565);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    float c[4];
    read_texel_f(tex[1], 0, 0, c);
    CHECK(c[0] > 0.99f && c[1] < 0.01f && c[2] < 0.01f, "5_6_5_REV %f %f %f", c[0], c[1], c[2]);

    /* RGBA8 with GL_UNSIGNED_INT_8_8_8_8 (big-endian component order) */
    glBindTexture(GL_TEXTURE_2D, tex[2]);
    const GLuint px8888 = 0xFF000080; /* R=0xFF G=0 B=0 A=0x80 */
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_INT_8_8_8_8, &px8888);
    unsigned char b[4];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, b);
    CHECK(b[0] == 255 && b[1] == 0 && b[3] == 128, "8_8_8_8 %d %d %d %d", b[0], b[1], b[2], b[3]);
    GLuint packed = 0;
    glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, &packed);
    CHECK(packed == 0x80FF0000, "readback as 8_8_8_8_REV BGRA 0x%08x", packed);
    CHECK_GL();
}

static void test_s3tc(void)
{
    /* One DXT1 block: color0 = pure red (0xF800), color1 = blue, all indices 0. */
    const unsigned char block[8] = { 0x00, 0xF8, 0x1F, 0x00, 0, 0, 0, 0 };
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, 0x83F0 /* RGB_S3TC_DXT1 */, 4, 4, 0, 8, block);
    CHECK_GL();
    unsigned char out[4 * 16];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK(out[0] == 255 && out[1] == 0 && out[2] == 0 && out[60] == 255, "DXT1 decode %d %d %d",
          out[0], out[1], out[2]);
    GLint compressed = 0, size = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED, &compressed);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &size);
    CHECK(compressed && size == 8, "compressed queries %d %d", compressed, size);
    CHECK_GL();
}

static void test_pbo_and_unpack(void)
{
    /* Upload BGR data with row length / skip through a pixel unpack buffer. */
    unsigned char src[3 * 4 * 3]; /* 4x3 image, BGR */
    for (int i = 0; i < 12; i++) {
        src[i * 3 + 0] = (unsigned char)(i * 10);      /* B */
        src[i * 3 + 1] = 0;
        src[i * 3 + 2] = (unsigned char)(200 + i);     /* R */
    }
    GLuint pbo, tex;
    glGenBuffers(1, &pbo);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, pbo);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, sizeof(src), src, GL_STATIC_DRAW);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 4);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_BGR, GL_UNSIGNED_BYTE, 0);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    unsigned char out[16];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    /* texel (0,0) = source pixel index 5 */
    CHECK(out[0] == 205 && out[2] == 50 && out[3] == 255, "PBO BGR unpack %d %d %d %d", out[0],
          out[1], out[2], out[3]);

    /* readback into a pixel pack buffer with conversion */
    GLuint pack;
    glGenBuffers(1, &pack);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    glBufferData(GL_PIXEL_PACK_BUFFER, 64, NULL, GL_STREAM_READ);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_BGR, GL_UNSIGNED_BYTE, (void *)4);
    unsigned char *m = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 64, GL_MAP_READ_BIT);
    CHECK(m && m[4] == 50 && m[6] == 205, "pack PBO BGR %d %d", m ? m[4] : -1, m ? m[6] : -1);
    glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    CHECK_GL();
}

static void test_texture_buffer_and_arrays(void)
{
    const char *vs =
        "#version 430 core\n"
        "const vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
        "void main() { gl_Position = vec4(p[gl_VertexID], 0.0, 1.0); }\n";
    const char *fs =
        "#version 430 core\n"
        "uniform samplerBuffer tb;\n"
        "uniform samplerCubeArray ca;\n"
        "uniform sampler2DMS ms;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "  o = vec4(texelFetch(tb, 2).r, texture(ca, vec4(1, 0, 0, 1)).g,\n"
        "           texelFetch(ms, ivec2(0), 3).b, 1.0);\n"
        "}\n";
    GLuint p = t_program(vs, fs);
    GLuint buf, tex[3];
    glGenBuffers(1, &buf);
    glBindBuffer(GL_TEXTURE_BUFFER, buf);
    const float data[4] = { 0, 0, 1, 0 };
    glBufferData(GL_TEXTURE_BUFFER, sizeof(data), data, GL_STATIC_DRAW);
    glGenTextures(3, tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_BUFFER, tex[0]);
    glTexBuffer(GL_TEXTURE_BUFFER, GL_R32F, buf);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, tex[1]);
    glTexStorage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 1, GL_RGBA8, 1, 1, 12);
    unsigned char green[12 * 4];
    for (int i = 0; i < 12; i++) {
        green[i * 4 + 0] = 0; green[i * 4 + 1] = i >= 6 ? 255 : 0;
        green[i * 4 + 2] = 0; green[i * 4 + 3] = 255;
    }
    glTexSubImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, 0, 0, 0, 1, 1, 12, GL_RGBA, GL_UNSIGNED_BYTE, green);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, tex[2]);
    glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, 4, GL_RGBA8, 4, 4, GL_TRUE);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, tex[2], 0);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    CHECK_GL();

    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "tb"), 0);
    glUniform1i(glGetUniformLocation(p, "ca"), 1);
    glUniform1i(glGetUniformLocation(p, "ms"), 2);
    GLuint vao;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    unsigned char px[4];
    t_pixel(5, 5, px);
    CHECK(t_near(px, 255, 255, 255, 255, 1), "TBO/cube array/MS fetch %d %d %d", px[0], px[1], px[2]);
    /* buffer updates between unsynchronized draws are seen by each draw */
    GLint box[4];
    glGetIntegerv(GL_SCISSOR_BOX, box);
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < 4; i++) {
        const float v[4] = { 0, 0, (i & 1) ? 1.0f : 0.0f, 0 };
        if (i == 2)
            glBufferData(GL_TEXTURE_BUFFER, sizeof(v), v, GL_STREAM_DRAW);
        else
            glBufferSubData(GL_TEXTURE_BUFFER, 0, sizeof(v), v);
        glScissor(i * 8, 0, 8, 64);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_SCISSOR_TEST);
    glScissor(box[0], box[1], box[2], box[3]);
    for (int i = 0; i < 4; i++) {
        t_pixel(i * 8 + 4, 5, px);
        CHECK(t_near(px, (i & 1) ? 255 : 0, 255, 255, 255, 1), "streamed TBO %d: %d %d %d", i, px[0],
              px[1], px[2]);
    }
    glActiveTexture(GL_TEXTURE0);
    CHECK_GL();
}

/* size limits are powers of two (applications size atlases to them and address
 * texels with masks) */
static void test_size_limits(void)
{
    static const GLenum q[] = { GL_MAX_TEXTURE_SIZE, GL_MAX_3D_TEXTURE_SIZE,
                                GL_MAX_CUBE_MAP_TEXTURE_SIZE, GL_MAX_RENDERBUFFER_SIZE };
    for (int i = 0; i < 4; i++) {
        GLint v = 0;
        glGetIntegerv(q[i], &v);
        CHECK(v >= 2048 && (v & (v - 1)) == 0, "size limit 0x%x = %d", q[i], v);
    }
    /* a texture of the reported maximum width can be created */
    GLint max = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max);
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, max, 1);
    CHECK_GL();
    glDeleteTextures(1, &t);
}

static void test_params_and_proxy(void)
{
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    const GLint swz[4] = { GL_BLUE, GL_GREEN, GL_RED, GL_ONE };
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swz);
    GLint q[4] = { 0 };
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, q);
    CHECK(q[0] == GL_BLUE && q[3] == GL_ONE, "swizzle rgba query");
    const float border[4] = { 1, 0, 0, 1 };
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, 0.5f);
    float bias = 0;
    glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_LOD_BIAS, &bias);
    CHECK(bias == 0.5f, "lod bias %f", bias);
    CHECK_GL();

    glTexImage2D(GL_PROXY_TEXTURE_2D, 0, GL_RGBA8, 1 << 20, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    GLint w = -1;
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    CHECK(w == 0, "oversized proxy accepted (%d)", w);
    glTexImage2D(GL_PROXY_TEXTURE_2D, 0, GL_RGBA8, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGetTexLevelParameteriv(GL_PROXY_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    CHECK(w == 256, "proxy width %d", w);
    CHECK_GL();
}

static void test_copy_and_default_fb_readback(void)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glClearColor(0.0f, 0.5f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 0, 0, 8, 8, 0);
    unsigned char out[8 * 8 * 4];
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK(out[0] == 0 && abs(out[1] - 128) <= 1 && out[2] == 255, "copytex %d %d %d", out[0],
          out[1], out[2]);
    /* GL_BGRA readback of the default framebuffer, with GL_PACK_ROW_LENGTH */
    unsigned char rb[16 * 4];
    memset(rb, 0xAA, sizeof(rb));
    glPixelStorei(GL_PACK_ROW_LENGTH, 4);
    glReadPixels(0, 0, 2, 2, GL_BGRA, GL_UNSIGNED_BYTE, rb);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    CHECK(rb[0] == 255 && rb[2] == 0 && rb[16] == 255 && rb[8] == 0xAA, "BGRA readback rowlen %d %d %d %d",
          rb[0], rb[2], rb[16], rb[8]);
    /* draw buffer queries on the default framebuffer */
    GLint db = 0;
    glGetIntegerv(GL_DRAW_BUFFER, &db);
    CHECK(db == GL_BACK, "GL_DRAW_BUFFER 0x%x", db);
    glDrawBuffer(GL_FRONT);
    glGetIntegerv(GL_DRAW_BUFFER, &db);
    CHECK(db == GL_FRONT, "GL_DRAW_BUFFER after glDrawBuffer(GL_FRONT) 0x%x", db);
    glDrawBuffer(GL_BACK);
    GLint type = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_BACK_LEFT,
                                          GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    CHECK(type == GL_FRAMEBUFFER_DEFAULT, "default attachment type 0x%x", type);
    GLint dbits = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH,
                                          GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &dbits);
    CHECK(dbits == 24, "default depth bits %d", dbits);
    CHECK_GL();
}

static void test_depth_stencil_readback(void)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glEnable(GL_SCISSOR_TEST);
    glClearDepth(1.0);
    glClearStencil(0);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glScissor(0, 0, 8, 8);
    glClearDepth(0.25);
    glClearStencil(0x5A);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glClearDepth(1.0);
    glClearStencil(0);
    float d[2] = { -1, -1 };
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d[0]);
    glReadPixels(20, 20, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d[1]);
    CHECK(fabsf(d[0] - 0.25f) < 1e-5f && d[1] == 1.0f, "depth readback %f %f", d[0], d[1]);
    GLuint du = 0;
    glReadPixels(4, 4, 1, 1, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, &du);
    CHECK(du > 0x3FFF0000u && du < 0x40010000u, "depth as uint 0x%08x", du);
    unsigned char st[2] = { 0, 0 };
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(4, 4, 2, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, st);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    CHECK(st[0] == 0x5A && st[1] == 0x5A, "stencil readback %x %x", st[0], st[1]);
    GLuint ds = 0;
    glReadPixels(4, 4, 1, 1, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, &ds);
    CHECK((ds & 0xff) == 0x5A && (ds >> 8) == 0x400000, "depth-stencil 24_8 0x%08x", ds);

    /* glGetTexImage on a depth texture */
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    const float dv[4] = { 0.0f, 0.5f, 0.75f, 1.0f };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, 2, 2, 0, GL_DEPTH_COMPONENT, GL_FLOAT, dv);
    float back[4] = { -1, -1, -1, -1 };
    glGetTexImage(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, GL_FLOAT, back);
    CHECK(back[0] == 0.0f && back[1] == 0.5f && back[2] == 0.75f && back[3] == 1.0f,
          "depth texture readback %f %f %f %f", back[0], back[1], back[2], back[3]);
    CHECK_GL();
}

struct bitwriter { unsigned char b[16]; unsigned pos; };
static void put(struct bitwriter *w, unsigned v, unsigned n)
{
    for (unsigned i = 0; i < n; i++, w->pos++)
        if ((v >> i) & 1)
            w->b[w->pos >> 3] |= 1u << (w->pos & 7);
}

static void upload_and_read(GLenum ifmt, const unsigned char *block, GLenum type, void *out)
{
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glCompressedTexImage2D(GL_TEXTURE_2D, 0, ifmt, 4, 4, 0, 16, block);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, type, out);
    glDeleteTextures(1, &tex);
}

static void test_bptc(void)
{
    /* BC7 mode 6: R0=127 G0=0 B0=64 A0=127, P0=1, all indices 0 */
    struct bitwriter w = { { 0 }, 0 };
    put(&w, 1 << 6, 7);
    unsigned comps[4][2] = { { 127, 0 }, { 0, 0 }, { 64, 0 }, { 127, 0 } };
    for (int c = 0; c < 4; c++)
        for (int e = 0; e < 2; e++)
            put(&w, comps[c][e], 7);
    put(&w, 1, 1); /* P0 */
    put(&w, 0, 1); /* P1 */
    unsigned char rgba[16 * 4];
    upload_and_read(GL_COMPRESSED_RGBA_BPTC_UNORM, w.b, GL_UNSIGNED_BYTE, rgba);
    CHECK(rgba[0] == 255 && rgba[1] == 1 && rgba[2] == 129 && rgba[3] == 255 && rgba[60] == 255,
          "BC7 mode 6 %d %d %d %d", rgba[0], rgba[1], rgba[2], rgba[3]);

    /* BC7 mode 1, partition 0 (columns 0-1 subset 0, 2-3 subset 1): subset 0 red, subset 1 blue */
    memset(&w, 0, sizeof(w));
    put(&w, 1 << 1, 2);
    put(&w, 0, 6);                                  /* partition */
    unsigned r[4] = { 63, 63, 0, 0 }, g[4] = { 0, 0, 0, 0 }, b[4] = { 0, 0, 63, 63 };
    for (int i = 0; i < 4; i++) put(&w, r[i], 6);   /* s0e0 s0e1 s1e0 s1e1 */
    for (int i = 0; i < 4; i++) put(&w, g[i], 6);
    for (int i = 0; i < 4; i++) put(&w, b[i], 6);
    put(&w, 3, 2);                                  /* shared P-bits = 1 for both subsets */
    upload_and_read(GL_COMPRESSED_RGBA_BPTC_UNORM, w.b, GL_UNSIGNED_BYTE, rgba);
    CHECK(rgba[0] == 255 && rgba[1] == 2 && rgba[2] == 2 && rgba[3] == 255,
          "BC7 mode 1 subset 0 %d %d %d %d", rgba[0], rgba[1], rgba[2], rgba[3]);
    CHECK(rgba[8] == 2 && rgba[9] == 2 && rgba[10] == 255,
          "BC7 mode 1 subset 1 %d %d %d", rgba[8], rgba[9], rgba[10]);
    CHECK(rgba[4 * 15 + 2] == 255 && rgba[4 * 12 + 0] == 255, "BC7 partition layout");

    /* BC6H mode 3 (unsigned): R0 = max, G0 = 0, B0 = 512 */
    memset(&w, 0, sizeof(w));
    put(&w, 3, 5);
    put(&w, 1023, 10);
    put(&w, 0, 10);
    put(&w, 512, 10);
    unsigned short half[16 * 4];
    upload_and_read(GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT, w.b, GL_HALF_FLOAT, half);
    CHECK(half[0] == 0x7BFF && half[1] == 0 && half[2] == 0x3E0F && half[3] == 0x3C00,
          "BC6H unsigned %04x %04x %04x %04x", half[0], half[1], half[2], half[3]);
    /* signed: R0 = +511 (max), G0 = -1 */
    memset(&w, 0, sizeof(w));
    put(&w, 3, 5);
    put(&w, 511, 10);
    put(&w, 0x3FF, 10);
    put(&w, 0, 10);
    upload_and_read(GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT, w.b, GL_HALF_FLOAT, half);
    CHECK(half[0] == 0x7BFF && half[1] == 0x805D && half[2] == 0,
          "BC6H signed %04x %04x %04x", half[0], half[1], half[2]);
    CHECK_GL();
}

static void test_unrenderable_readback(void)
{
    GLuint tex[3];
    glGenTextures(3, tex);
    /* RGB9_E5 (not color-renderable on ES) */
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    const float rgb[3 * 4] = { 1.0f, 2.0f, 0.5f, 0, 0, 0, 4.0f, 0.25f, 8.0f, 1, 1, 1 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB9_E5, 2, 2, 0, GL_RGB, GL_FLOAT, rgb);
    float out[12] = { 0 };
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_FLOAT, out);
    CHECK(out[0] == 1.0f && out[1] == 2.0f && out[2] == 0.5f && out[6] == 4.0f && out[8] == 8.0f,
          "RGB9_E5 readback %f %f %f / %f %f", out[0], out[1], out[2], out[6], out[8]);
    /* RGBA8_SNORM */
    glBindTexture(GL_TEXTURE_2D, tex[1]);
    const signed char sn[4] = { -127, 127, 0, 64 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8_SNORM, 1, 1, 0, GL_RGBA, GL_BYTE, sn);
    signed char snb[4] = { 0 };
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_BYTE, snb);
    CHECK(snb[0] == -127 && snb[1] == 127 && snb[2] == 0 && snb[3] == 64, "SNORM readback %d %d %d %d",
          snb[0], snb[1], snb[2], snb[3]);
    /* RGB16UI (integer, not renderable) on a cube map face */
    glBindTexture(GL_TEXTURE_CUBE_MAP, tex[2]);
    glTexStorage2D(GL_TEXTURE_CUBE_MAP, 1, GL_RGB16UI, 2, 2);
    const unsigned short ui[3 * 4] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 60000, 11, 12 };
    glTexSubImage2D(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, 0, 0, 2, 2, GL_RGB_INTEGER, GL_UNSIGNED_SHORT, ui);
    unsigned short uib[12] = { 0 };
    glPixelStorei(GL_PACK_ALIGNMENT, 2);
    glGetTexImage(GL_TEXTURE_CUBE_MAP_NEGATIVE_Z, 0, GL_RGB_INTEGER, GL_UNSIGNED_SHORT, uib);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    CHECK(memcmp(ui, uib, sizeof(ui)) == 0, "RGB16UI cube face readback %u %u %u .. %u", uib[0], uib[1],
          uib[2], uib[9]);
    CHECK_GL();
}

static void test_framebuffer_srgb(void)
{
    GLuint tex, f;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_SRGB8_ALPHA8, 1, 1);
    glGenFramebuffers(1, &f);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    unsigned char px[4];
    /* desktop default: GL_FRAMEBUFFER_SRGB disabled -> values stored as written */
    glClearColor(0.5f, 0.5f, 0.5f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK(px[0] >= 127 && px[0] <= 128, "sRGB FBO without GL_FRAMEBUFFER_SRGB: %d", px[0]);
    glEnable(GL_FRAMEBUFFER_SRGB);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_FRAMEBUFFER_SRGB);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK(px[0] >= 186 && px[0] <= 189, "sRGB FBO with GL_FRAMEBUFFER_SRGB: %d", px[0]);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &f);
    CHECK_GL();
}

static void test_texture_view(void)
{
    /* linear RGBA8 storage viewed as sRGB, and one layer of an array viewed as 2D */
    GLuint orig, view, arr, layer_view;
    glGenTextures(1, &orig);
    glBindTexture(GL_TEXTURE_2D, orig);
    glTexStorage2D(GL_TEXTURE_2D, 2, GL_RGBA8, 4, 4);
    unsigned char red[4 * 16];
    for (int i = 0; i < 16; i++) {
        red[i * 4] = 200; red[i * 4 + 1] = 10; red[i * 4 + 2] = 20; red[i * 4 + 3] = 255;
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glTexSubImage2D(GL_TEXTURE_2D, 1, 0, 0, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, red);
    glGenTextures(1, &view);
    glTextureView(view, GL_TEXTURE_2D, orig, GL_SRGB8_ALPHA8, 0, 2, 0, 1);
    CHECK_GL();
    glBindTexture(GL_TEXTURE_2D, view);
    GLint ifmt = 0, w = 0, levels = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_INTERNAL_FORMAT, &ifmt);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 1, GL_TEXTURE_WIDTH, &w);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_VIEW_NUM_LEVELS, &levels);
    CHECK(ifmt == GL_SRGB8_ALPHA8 && w == 2 && levels == 2, "view queries 0x%x %d %d", ifmt, w, levels);
    unsigned char out[16];
    glGetTexImage(GL_TEXTURE_2D, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
    CHECK(out[0] == 200 && out[1] == 10, "view contents %d %d", out[0], out[1]);

    glGenTextures(1, &arr);
    glBindTexture(GL_TEXTURE_2D_ARRAY, arr);
    glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 2, 2, 3);
    unsigned char layer2[16] = { 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4, 1, 2, 3, 4 };
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, 2, 2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, layer2);
    glGenTextures(1, &layer_view);
    glTextureView(layer_view, GL_TEXTURE_2D, arr, GL_RGBA8UI, 0, 1, 2, 1);
    glBindTexture(GL_TEXTURE_2D, layer_view);
    unsigned char ui[16] = { 0 };
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, ui);
    CHECK(ui[0] == 1 && ui[3] == 4 && ui[15] == 4, "array layer view %d %d %d", ui[0], ui[3], ui[15]);
    CHECK_GL();
}

/* The robust reads must refuse what does not fit, not write past the buffer. */
static void test_robust_read_bounds(void)
{
    unsigned char small[8];
    memset(small, 0x55, sizeof(small));
    glReadnPixels(0, 0, 4, 4, GL_RGBA, GL_UNSIGNED_BYTE, 4, small);
    CHECK(glGetError() == GL_INVALID_OPERATION, "glReadnPixels over bufSize");
    CHECK(small[4] == 0x55, "glReadnPixels wrote past bufSize");
    glReadnPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, 4, small);
    CHECK_GL();
    glReadnPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, -1, small);
    CHECK(glGetError() == GL_INVALID_VALUE, "glReadnPixels negative bufSize");

    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 4, 4);
    memset(small, 0x55, sizeof(small));
    glGetnTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, 4, small);
    CHECK(glGetError() == GL_INVALID_OPERATION, "glGetnTexImage over bufSize");
    glGetTextureImage(t, 0, GL_RGBA, GL_UNSIGNED_BYTE, 4, small);
    CHECK(glGetError() == GL_INVALID_OPERATION, "glGetTextureImage over bufSize");
    CHECK(small[4] == 0x55, "texture read wrote past bufSize");
    glDeleteTextures(1, &t);
}

int main(void)
{
    t_init(4, 3, 64, 64);
    glGenFramebuffers(1, &fbo);
    test_ms_zero_size();
    test_robust_read_bounds();
    test_rgb16f_renderable();
    test_norm16_and_packed();
    test_s3tc();
    test_pbo_and_unpack();
    test_texture_buffer_and_arrays();
    test_params_and_proxy();
    test_size_limits();
    test_copy_and_default_fb_readback();
    test_depth_stencil_readback();
    test_bptc();
    test_unrenderable_readback();
    test_framebuffer_srgb();
    test_texture_view();
    t_finish();
    return t_report("t_textures");
}
