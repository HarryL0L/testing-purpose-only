/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Basic smoke test: version/strings, clear, readback, a triangle with a
 * GLSL 3.30 program, textures (RGBA8 + BGRA upload + 1D), UBO, draw calls. */
#include "harness.h"

#include <string.h>

static const char *vs =
    "#version 330 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "in vec3 color;\n"
    "out vec3 vcolor;\n"
    "uniform float scale = 1.0;\n"
    "void main() { vcolor = color; gl_Position = vec4(pos * scale, 0.0, 1.0); }\n";
static const char *fs =
    "#version 330 core\n"
    "in vec3 vcolor;\n"
    "out vec4 frag;\n"
    "void main() { frag = vec4(vcolor, 1.0); }\n";

static const char *tex_vs =
    "#version 150\n"
    "in vec2 pos;\n"
    "out vec2 uv;\n"
    "void main() { uv = pos * 0.5 + 0.5; gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char *tex_fs =
    "#version 150\n"
    "in vec2 uv;\n"
    "uniform sampler2D tex;\n"
    "uniform sampler1D ramp;\n"
    "layout(std140) uniform Tint { vec4 tint; };\n"
    "out vec4 frag;\n"
    "void main() { frag = texture(tex, uv) * tint + vec4(0.0, texture(ramp, uv.x).g, 0.0, 0.0); }\n";

int main(void)
{
    t_init(3, 3, 64, 64);
    const char *ver = (const char *)glGetString(GL_VERSION);
    printf("GL_VERSION  = %s\nGL_RENDERER = %s\nGLSL        = %s\n", ver,
           glGetString(GL_RENDERER), glGetString(GL_SHADING_LANGUAGE_VERSION));
    GLint major = 0, minor = 0, next = 0, profile = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    glGetIntegerv(GL_NUM_EXTENSIONS, &next);
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &profile);
    printf("version %d.%d, %d extensions, profile 0x%x\n", major, minor, next, profile);
    CHECK(major >= 3, "major %d", major);
    CHECK(profile == GL_CONTEXT_CORE_PROFILE_BIT, "profile");

    /* clear + readback */
    glClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    unsigned char px[4];
    t_pixel(10, 10, px);
    CHECK(t_near(px, 255, 0, 0, 255, 1), "clear color %d %d %d %d", px[0], px[1], px[2], px[3]);
    CHECK_GL();

    GLint fbo = -1;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    CHECK(fbo == 0, "default framebuffer binding %d", fbo);

    /* triangle */
    GLuint prog = t_program(vs, fs);
    GLuint vao, vbo;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    const float verts[] = { -1, -1, 0, 1, 0, 3, -1, 0, 1, 0, -1, 3, 0, 1, 0 };
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    GLint color_loc = glGetAttribLocation(prog, "color");
    CHECK(color_loc >= 0, "color attrib %d", color_loc);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *)0);
    glVertexAttribPointer(color_loc, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float),
                          (void *)(2 * sizeof(float)));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(color_loc);
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(32, 32, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "triangle color %d %d %d %d", px[0], px[1], px[2], px[3]);
    CHECK_GL();

    /* uniform initializer applied? scale = 1.0 => full screen */
    t_pixel(1, 1, px);
    CHECK(t_near(px, 0, 255, 0, 255, 1), "scale initializer %d %d %d %d", px[0], px[1], px[2], px[3]);

    /* textures: BGRA upload into RGBA8, 1D ramp, UBO */
    GLuint p2 = t_program(tex_vs, tex_fs);
    GLuint tex[2];
    glGenTextures(2, tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex[0]);
    unsigned char bgra[4 * 4];
    for (int i = 0; i < 4; i++) {
        bgra[i * 4 + 0] = 255; /* B */
        bgra[i * 4 + 1] = 0;
        bgra[i * 4 + 2] = 0; /* R */
        bgra[i * 4 + 3] = 255;
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_BGRA, GL_UNSIGNED_BYTE, bgra);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    CHECK_GL();
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_1D, tex[1]);
    unsigned char ramp[4 * 3] = { 0, 128, 0, 255, 0, 128, 0, 255, 0, 128, 0, 255 };
    glTexImage1D(GL_TEXTURE_1D, 0, GL_RGBA8, 3, 0, GL_RGBA, GL_UNSIGNED_BYTE, ramp);
    glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    GLint tb = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_1D, &tb);
    CHECK(tb == (GLint)tex[1], "1D binding %d", tb);
    GLint w1 = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_1D, 0, GL_TEXTURE_WIDTH, &w1);
    CHECK(w1 == 3, "1D width %d", w1);
    CHECK_GL();

    GLuint ubo;
    glGenBuffers(1, &ubo);
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    const float tint[4] = { 1, 1, 1, 1 };
    glBufferData(GL_UNIFORM_BUFFER, sizeof(tint), tint, GL_STATIC_DRAW);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, ubo);
    GLuint bi = glGetUniformBlockIndex(p2, "Tint");
    CHECK(bi != GL_INVALID_INDEX, "block index");
    glUniformBlockBinding(p2, bi, 2);

    glUseProgram(p2);
    glUniform1i(glGetUniformLocation(p2, "tex"), 0);
    glUniform1i(glGetUniformLocation(p2, "ramp"), 1);
    GLint ploc = glGetAttribLocation(p2, "pos");
    glDisableVertexAttribArray(color_loc);
    glDisableVertexAttribArray(0);
    glEnableVertexAttribArray(ploc);
    glVertexAttribPointer(ploc, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *)0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    t_pixel(32, 32, px);
    CHECK(t_near(px, 0, 128, 255, 255, 2), "textured %d %d %d %d", px[0], px[1], px[2], px[3]);
    CHECK_GL();

    /* glGetTexImage roundtrip as BGRA */
    unsigned char back[16];
    glActiveTexture(GL_TEXTURE0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_BYTE, back);
    CHECK(memcmp(back, bgra, 16) == 0, "glGetTexImage BGRA %d %d %d %d", back[0], back[1],
          back[2], back[3]);
    CHECK_GL();

    /* glMapBuffer / glGetBufferSubData */
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    float *m = glMapBuffer(GL_ARRAY_BUFFER, GL_READ_ONLY);
    CHECK(m && m[0] == -1.0f && m[5] == 3.0f, "glMapBuffer");
    glUnmapBuffer(GL_ARRAY_BUFFER);
    float sub[2] = { 0 };
    glGetBufferSubData(GL_ARRAY_BUFFER, 5 * sizeof(float), sizeof(sub), sub);
    CHECK(sub[0] == 3.0f && sub[1] == -1.0f, "glGetBufferSubData %f %f", sub[0], sub[1]);
    CHECK_GL();

    t_finish();
    return t_report("t_basic");
}
