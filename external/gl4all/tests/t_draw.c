/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Draw-call emulation: primitive restart, base vertex/instance, indirect and
 * multi draws, polygon mode, transform feedback draws, queries, conditional
 * rendering, sync objects, debug output, buffer clears. */
#include "harness.h"

#include <string.h>

/* Each draw writes a solid color selected by an instanced attribute. */
static const char *vs =
    "#version 330 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "layout(location = 1) in vec4 icolor;\n"
    "out vec4 c;\n"
    "void main() { c = icolor; gl_Position = vec4(pos, 0.0, 1.0); }\n";
static const char *fs = "#version 330 core\nin vec4 c; out vec4 o; void main() { o = c; }\n";

static GLuint prog, vao, vbo, cbo, ebo;

/* Quads covering the four screen quadrants (BL, BR, TL, TR), 4 vertices each. */
static void setup(void)
{
    prog = t_program(vs, fs);
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    float v[4 * 4 * 2];
    const float ox[4] = { -1, 0, -1, 0 }, oy[4] = { -1, -1, 0, 0 };
    for (int q = 0; q < 4; q++) {
        float *p = v + q * 8;
        p[0] = ox[q]; p[1] = oy[q];
        p[2] = ox[q] + 1; p[3] = oy[q];
        p[4] = ox[q]; p[5] = oy[q] + 1;
        p[6] = ox[q] + 1; p[7] = oy[q] + 1;
    }
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    /* per-instance colors: red, green, blue, white */
    const float colors[] = { 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1 };
    glGenBuffers(1, &cbo);
    glBindBuffer(GL_ARRAY_BUFFER, cbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(colors), colors, GL_STATIC_DRAW);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, 0);
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(1);
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glUseProgram(prog);
}

static void clear(void)
{
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
}

/* quadrant centers: BL, BR, TL, TR */
static void quad_px(int q, unsigned char px[4])
{
    const int cx[4] = { 16, 48, 16, 48 }, cy[4] = { 16, 16, 48, 48 };
    t_pixel(cx[q], cy[q], px);
}

static void expect(int q, int r, int g, int b, const char *what)
{
    unsigned char px[4];
    quad_px(q, px);
    CHECK(t_near(px, r, g, b, -1, 1), "%s: quadrant %d = %d %d %d (want %d %d %d)", what, q,
          px[0], px[1], px[2], r, g, b);
}

static void test_base_instance_and_vertex(void)
{
    clear();
    /* instance 2 (blue) drawn into quadrant 1 via baseinstance + first */
    glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 4, 4, 1, 2);
    expect(1, 0, 0, 255, "baseinstance");
    expect(0, 0, 0, 0, "baseinstance (untouched)");

    /* indices 0..3 + basevertex 12 => quadrant 3, instance 3 (white) */
    const GLushort idx[] = { 0, 1, 2, 3 };
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glDrawElementsInstancedBaseVertexBaseInstance(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, 0, 1,
                                                  12, 3);
    expect(3, 255, 255, 255, "basevertex+baseinstance");
    glDrawElementsBaseVertex(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, 0, 8);
    expect(2, 255, 0, 0, "basevertex");
    CHECK_GL();
}

static void test_primitive_restart(void)
{
    clear();
    /* two strips separated by a non-fixed restart index (7) */
    const GLuint idx[] = { 0, 1, 2, 3, 7, 12, 13, 14, 15 };
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glEnable(GL_PRIMITIVE_RESTART);
    glPrimitiveRestartIndex(7);
    glDrawElements(GL_TRIANGLE_STRIP, 9, GL_UNSIGNED_INT, 0);
    glDisable(GL_PRIMITIVE_RESTART);
    expect(0, 255, 0, 0, "restart strip 1");
    expect(3, 255, 0, 0, "restart strip 2");
    expect(1, 0, 0, 0, "restart gap");
    /* 16- and 8-bit indices at a byte offset */
    clear();
    const GLushort idx16[] = { 0xdead, 4, 5, 6, 7, 300, 8, 9, 10, 11 };
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx16), idx16, GL_STATIC_DRAW);
    glEnable(GL_PRIMITIVE_RESTART);
    glPrimitiveRestartIndex(300);
    glDrawElements(GL_TRIANGLE_STRIP, 9, GL_UNSIGNED_SHORT, (void *)2);
    expect(1, 255, 0, 0, "16-bit restart strip 1");
    expect(2, 255, 0, 0, "16-bit restart strip 2");
    expect(0, 0, 0, 0, "16-bit restart gap");
    clear();
    const GLubyte idx8[] = { 99, 99, 99, 0, 1, 2, 3, 200, 12, 13, 14, 15 };
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx8), idx8, GL_STATIC_DRAW);
    glPrimitiveRestartIndex(200);
    glDrawElements(GL_TRIANGLE_STRIP, 9, GL_UNSIGNED_BYTE, (void *)3);
    expect(0, 255, 0, 0, "8-bit restart strip 1");
    expect(3, 255, 0, 0, "8-bit restart strip 2");
    expect(1, 0, 0, 0, "8-bit restart gap");
    glDisable(GL_PRIMITIVE_RESTART);
    GLint v = 0;
    glGetIntegerv(GL_PRIMITIVE_RESTART_INDEX, &v);
    CHECK(v == 200, "restart index query %d", v);
    CHECK_GL();
}

static void test_indirect(void)
{
    clear();
    /* two DrawArraysIndirectCommand: quadrant 1 and 2 */
    const GLuint cmds[] = { 4, 1, 4, 0, 4, 1, 8, 0 };
    GLuint ib;
    glGenBuffers(1, &ib);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, ib);
    glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(cmds), cmds, GL_STATIC_DRAW);
    glMultiDrawArraysIndirect(GL_TRIANGLE_STRIP, 0, 2, 0);
    expect(1, 255, 0, 0, "MDI #1");
    expect(2, 255, 0, 0, "MDI #2");
    expect(3, 0, 0, 0, "MDI untouched");

    const GLint first[] = { 0, 12 };
    const GLsizei count[] = { 4, 4 };
    clear();
    glMultiDrawArrays(GL_TRIANGLE_STRIP, first, count, 2);
    expect(0, 255, 0, 0, "glMultiDrawArrays #1");
    expect(3, 255, 0, 0, "glMultiDrawArrays #2");
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
    CHECK_GL();
}

static void test_polygon_mode(void)
{
    clear();
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    /* the strip's shared diagonal runs from (32,0) to (0,32) */
    int on_diag = 0;
    for (int y = 14; y <= 18; y++) {
        unsigned char px[3][4];
        for (int k = 0; k < 3; k++)
            t_pixel(31 - y - 1 + k, y, px[k]);
        on_diag += px[0][0] > 128 || px[1][0] > 128 || px[2][0] > 128;
    }
    unsigned char inside[4];
    t_pixel(8, 8, inside);
    CHECK(on_diag >= 3, "wireframe diagonal pixels %d", on_diag);
    CHECK(inside[0] == 0, "wireframe interior %d", inside[0]);
    /* indexed (16-bit, byte offset): outline of the top-right quad only */
    clear();
    const GLushort widx[] = { 0, 12, 13, 14, 15 };
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(widx), widx, GL_STATIC_DRAW);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glDrawElements(GL_TRIANGLE_STRIP, 4, GL_UNSIGNED_SHORT, (void *)2);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    unsigned char edge[4], mid[4], other[4];
    /* the quad's left edge runs along x = 32 (mid-screen); a line exactly on a pixel
     * boundary may light either column. Its right edge lies on the window border,
     * where hardware differs (Midgard/Bifrost drop it), so it is not checked. */
    int edge_hits = 0;
    for (int x = 31; x <= 32; x++) {
        t_pixel(x, 48, edge);
        edge_hits += edge[0] > 128;
    }
    t_pixel(52, 52, mid);   /* inside, off the diagonal */
    t_pixel(16, 16, other); /* bottom-left quad */
    CHECK(edge_hits > 0, "indexed wireframe edge");
    CHECK(mid[0] == 0 && other[0] == 0, "indexed wireframe interior %d / %d", mid[0], other[0]);
    /* point mode draws the vertices only */
    clear();
    glPolygonMode(GL_FRONT_AND_BACK, GL_POINT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    t_pixel(16, 16, mid);
    CHECK(mid[0] == 0, "point mode interior %d", mid[0]);
    GLint pm[2];
    glGetIntegerv(GL_POLYGON_MODE, pm);
    CHECK(pm[0] == GL_FILL, "polygon mode query");
    CHECK_GL();
}

static void test_queries_and_conditional(void)
{
    GLuint q[2];
    glGenQueries(2, q);
    clear();
    glBeginQuery(GL_SAMPLES_PASSED, q[0]);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEndQuery(GL_SAMPLES_PASSED);
    GLuint passed = 0;
    glGetQueryObjectuiv(q[0], GL_QUERY_RESULT, &passed);
    CHECK(passed > 0, "samples passed %u", passed);

    /* query that passes nothing: viewport-sized scissor of 0 */
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, 0, 0);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, q[1]);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEndQuery(GL_ANY_SAMPLES_PASSED);
    glDisable(GL_SCISSOR_TEST);

    clear();
    glBeginConditionalRender(q[1], GL_QUERY_WAIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEndConditionalRender();
    expect(0, 0, 0, 0, "conditional render skipped");
    glBeginConditionalRender(q[0], GL_QUERY_WAIT);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEndConditionalRender();
    expect(0, 255, 0, 0, "conditional render drawn");

    if (t_has_extension("GL_ARB_timer_query")) {
        GLuint t;
        glGenQueries(1, &t);
        glBeginQuery(GL_TIME_ELAPSED, t);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glEndQuery(GL_TIME_ELAPSED);
        GLuint64 ns = 0;
        glGetQueryObjectui64v(t, GL_QUERY_RESULT, &ns);
        CHECK(glGetError() == GL_NO_ERROR, "timer query");
        printf("time elapsed query: %llu ns\n", (unsigned long long)ns);
    }
}

static void test_transform_feedback(void)
{
    const char *tvs =
        "#version 330 core\n"
        "layout(location = 0) in vec2 pos;\n"
        "out vec2 tf_pos;\n"
        "void main() { tf_pos = pos * 0.5; gl_Position = vec4(pos, 0, 1); }\n";
    GLuint p = glCreateProgram();
    GLuint s = t_shader(GL_VERTEX_SHADER, tvs);
    glAttachShader(p, s);
    const char *vars[] = { "tf_pos" };
    glTransformFeedbackVaryings(p, 1, vars, GL_INTERLEAVED_ATTRIBS);
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    CHECK(ok, "TF link");
    GLuint tfo, buf;
    glGenTransformFeedbacks(1, &tfo);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, tfo);
    glGenBuffers(1, &buf);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, buf);
    glBufferData(GL_TRANSFORM_FEEDBACK_BUFFER, 64 * 4, NULL, GL_DYNAMIC_COPY);
    glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buf);
    glUseProgram(p);
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(GL_POINTS);
    glDrawArrays(GL_POINTS, 0, 5);
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);
    float out[10];
    glGetBufferSubData(GL_TRANSFORM_FEEDBACK_BUFFER, 0, sizeof(out), out);
    CHECK(out[0] == -0.5f && out[3] == -0.5f, "TF data %f %f", out[0], out[3]);

    /* draw the captured points back with glDrawTransformFeedback */
    glUseProgram(prog);
    GLuint va;
    glGenVertexArrays(1, &va);
    glBindVertexArray(va);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glEnableVertexAttribArray(0);
    glVertexAttrib4f(1, 0, 1, 0, 1);
    clear();
    glDrawTransformFeedback(GL_POINTS, tfo);
    /* the point at (-0.5,-0.5) lands on the corner of pixels 15/16 */
    unsigned char block[4 * 4];
    glReadPixels(15, 15, 2, 2, GL_RGBA, GL_UNSIGNED_BYTE, block);
    int green = 0;
    for (int i = 0; i < 4; i++)
        green += block[i * 4 + 1] == 255;
    CHECK(green >= 1, "glDrawTransformFeedback point not drawn");
    glBindVertexArray(vao);
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, 0);
    CHECK_GL();
}

static int debug_messages;
static void APIENTRY on_debug(GLenum source, GLenum type, GLuint id, GLenum severity,
                              GLsizei length, const GLchar *message, const void *user)
{
    if (type == GL_DEBUG_TYPE_ERROR)
        debug_messages++;
}

static void test_sync_debug_clearbuffer(void)
{
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    GLenum r = glClientWaitSync(s, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull);
    CHECK(r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED, "fence %x", r);
    glDeleteSync(s);

    glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    glDebugMessageCallback(on_debug, NULL);
    glBindTexture(GL_TEXTURE_2D, 0);
    glTexParameteri(GL_TEXTURE_2D, 0x1234, 0); /* invalid pname */
    glGetError();
    CHECK(debug_messages > 0, "debug callback not invoked");
    glDebugMessageCallback(NULL, NULL);

    GLuint b;
    glGenBuffers(1, &b);
    glBindBuffer(GL_COPY_WRITE_BUFFER, b);
    glBufferData(GL_COPY_WRITE_BUFFER, 64, NULL, GL_STATIC_DRAW);
    const float val = 2.5f;
    glClearBufferData(GL_COPY_WRITE_BUFFER, GL_R32F, GL_RED, GL_FLOAT, &val);
    const GLubyte rgba[4] = { 1, 2, 3, 4 };
    glClearBufferSubData(GL_COPY_WRITE_BUFFER, GL_RGBA8, 16, 16, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    float f[16];
    glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, sizeof(f), f);
    unsigned char *bytes = (unsigned char *)f;
    CHECK(f[0] == 2.5f && f[15] == 2.5f, "clear buffer data %f %f", f[0], f[15]);
    CHECK(bytes[16] == 1 && bytes[19] == 4 && bytes[31] == 4, "clear buffer subdata %d %d",
          bytes[16], bytes[19]);
    CHECK_GL();
}

int main(void)
{
    t_init(4, 3, 64, 64);
    setup();
    test_base_instance_and_vertex();
    test_primitive_restart();
    test_indirect();
    test_polygon_mode();
    test_queries_and_conditional();
    test_transform_feedback();
    test_sync_debug_clearbuffer();
    t_finish();
    return t_report("t_draw");
}
