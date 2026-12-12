/* Two scenes that exercise the paths Minecraft needs from GL4ALL:
 *  - core: GLSL 3.30 core shaders, VAO/VBO (Minecraft 1.17 and newer);
 *  - compat: fixed function, immediate mode, display lists, matrix stack
 *    (Minecraft 1.7 to 1.16).
 * All GL functions are loaded through gl4allGetProcAddress: the app process already
 * has the system libGLESv2 loaded, which defines the same names. */
#include "test_scenes.h"

#include "gl4all_loader.h"

#include <GL/glcorearb.h>
#include <math.h>
#include <stdio.h>

/* ------------------------------------------------------------------ GL functions */

#define CORE_FUNCS(X)                                                           \
    X(PFNGLVIEWPORTPROC, glViewport)                                            \
    X(PFNGLCLEARCOLORPROC, glClearColor)                                        \
    X(PFNGLCLEARPROC, glClear)                                                  \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                              \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                              \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)                        \
    X(PFNGLGENBUFFERSPROC, glGenBuffers)                                        \
    X(PFNGLBINDBUFFERPROC, glBindBuffer)                                        \
    X(PFNGLBUFFERDATAPROC, glBufferData)                                        \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                                  \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)                      \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray)              \
    X(PFNGLCREATESHADERPROC, glCreateShader)                                    \
    X(PFNGLSHADERSOURCEPROC, glShaderSource)                                    \
    X(PFNGLCOMPILESHADERPROC, glCompileShader)                                  \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv)                                      \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                            \
    X(PFNGLDELETESHADERPROC, glDeleteShader)                                    \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                                  \
    X(PFNGLATTACHSHADERPROC, glAttachShader)                                    \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram)                                      \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                    \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                          \
    X(PFNGLUSEPROGRAMPROC, glUseProgram)                                        \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                                  \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                        \
    X(PFNGLUNIFORM1FPROC, glUniform1f)                                          \
    X(PFNGLDRAWARRAYSPROC, glDrawArrays)                                        \
    X(PFNGLENABLEPROC, glEnable)                                                \
    X(PFNGLDISABLEPROC, glDisable)

/* Compatibility-profile entry points are not in glcorearb.h. */
#define GL_COMPILE 0x1300
#define GL_MODELVIEW 0x1700
#define GL_PROJECTION 0x1701
#define GL_QUADS 0x0007
typedef void (*PFN_glBegin)(GLenum);
typedef void (*PFN_glEnd)(void);
typedef void (*PFN_glVertex2f)(GLfloat, GLfloat);
typedef void (*PFN_glColor3f)(GLfloat, GLfloat, GLfloat);
typedef void (*PFN_glMatrixMode)(GLenum);
typedef void (*PFN_glLoadIdentity)(void);
typedef void (*PFN_glOrtho)(GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble);
typedef void (*PFN_glRotatef)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void (*PFN_glTranslatef)(GLfloat, GLfloat, GLfloat);
typedef void (*PFN_glPushMatrix)(void);
typedef void (*PFN_glPopMatrix)(void);
typedef GLuint (*PFN_glGenLists)(GLsizei);
typedef void (*PFN_glNewList)(GLuint, GLenum);
typedef void (*PFN_glEndList)(void);
typedef void (*PFN_glCallList)(GLuint);
typedef void (*PFN_glDeleteLists)(GLuint, GLsizei);

#define COMPAT_FUNCS(X)                                                         \
    X(PFN_glBegin, glBegin)                                                     \
    X(PFN_glEnd, glEnd)                                                         \
    X(PFN_glVertex2f, glVertex2f)                                               \
    X(PFN_glColor3f, glColor3f)                                                 \
    X(PFN_glMatrixMode, glMatrixMode)                                           \
    X(PFN_glLoadIdentity, glLoadIdentity)                                       \
    X(PFN_glOrtho, glOrtho)                                                     \
    X(PFN_glRotatef, glRotatef)                                                 \
    X(PFN_glTranslatef, glTranslatef)                                           \
    X(PFN_glPushMatrix, glPushMatrix)                                           \
    X(PFN_glPopMatrix, glPopMatrix)                                             \
    X(PFN_glGenLists, glGenLists)                                               \
    X(PFN_glNewList, glNewList)                                                 \
    X(PFN_glEndList, glEndList)                                                 \
    X(PFN_glCallList, glCallList)                                               \
    X(PFN_glDeleteLists, glDeleteLists)

#define DECLARE(type, name) static type p_##name;
CORE_FUNCS(DECLARE)
COMPAT_FUNCS(DECLARE)
#undef DECLARE

static bool load_funcs(bool compat, char *err, int err_size)
{
#define LOAD(type, name)                                                        \
    if (!(p_##name = (type)gl4all.GetProcAddress(#name))) {                     \
        snprintf(err, err_size, "gl4allGetProcAddress(\"%s\") returned NULL", #name); \
        return false;                                                           \
    }
    CORE_FUNCS(LOAD)
    if (compat) {
        COMPAT_FUNCS(LOAD)
    }
#undef LOAD
    return true;
}

/* ------------------------------------------------------------------ core scene */

static const char *const core_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec2 pos;\n"
    "layout(location = 1) in vec3 color;\n"
    "uniform float angle;\n"
    "uniform float aspect;\n"
    "out vec3 vcolor;\n"
    "void main() {\n"
    "    float c = cos(angle), s = sin(angle);\n"
    "    vec2 p = vec2(c * pos.x - s * pos.y, s * pos.x + c * pos.y);\n"
    "    gl_Position = vec4(p.x / aspect, p.y, 0.0, 1.0);\n"
    "    vcolor = color;\n"
    "}\n";

static const char *const core_fs =
    "#version 330 core\n"
    "in vec3 vcolor;\n"
    "out vec4 frag;\n"
    "void main() { frag = vec4(vcolor, 1.0); }\n";

static GLuint core_prog, core_vao, core_vbo;
static GLint core_angle, core_aspect;

static GLuint compile(GLenum type, const char *src, char *err, int err_size)
{
    GLuint s = p_glCreateShader(type);
    p_glShaderSource(s, 1, &src, NULL);
    p_glCompileShader(s);
    GLint ok = 0;
    p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[256] = "";
        p_glGetShaderInfoLog(s, sizeof(log), NULL, log);
        snprintf(err, err_size, "shader compile failed: %s", log);
        p_glDeleteShader(s);
        return 0;
    }
    return s;
}

static bool core_init(char *err, int err_size)
{
    if (!load_funcs(false, err, err_size))
        return false;
    GLuint vs = compile(GL_VERTEX_SHADER, core_vs, err, err_size);
    GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, core_fs, err, err_size) : 0;
    if (!fs)
        return false;
    core_prog = p_glCreateProgram();
    p_glAttachShader(core_prog, vs);
    p_glAttachShader(core_prog, fs);
    p_glLinkProgram(core_prog);
    p_glDeleteShader(vs);
    p_glDeleteShader(fs);
    GLint ok = 0;
    p_glGetProgramiv(core_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[256] = "";
        p_glGetProgramInfoLog(core_prog, sizeof(log), NULL, log);
        snprintf(err, err_size, "program link failed: %s", log);
        return false;
    }
    core_angle = p_glGetUniformLocation(core_prog, "angle");
    core_aspect = p_glGetUniformLocation(core_prog, "aspect");

    static const float verts[] = {
        /* x      y      r  g  b */
        0.0f,  0.8f,   1, 0, 0,
        -0.7f, -0.4f,  0, 1, 0,
        0.7f,  -0.4f,  0, 0, 1,
    };
    p_glGenVertexArrays(1, &core_vao);
    p_glBindVertexArray(core_vao);
    p_glGenBuffers(1, &core_vbo);
    p_glBindBuffer(GL_ARRAY_BUFFER, core_vbo);
    p_glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *)0);
    p_glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void *)(2 * sizeof(float)));
    p_glEnableVertexAttribArray(0);
    p_glEnableVertexAttribArray(1);
    return true;
}

static void core_draw(int w, int h, float t)
{
    p_glViewport(0, 0, w, h);
    p_glClearColor(0.08f, 0.10f, 0.14f, 1.0f);
    p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p_glUseProgram(core_prog);
    p_glUniform1f(core_angle, t);
    p_glUniform1f(core_aspect, h > 0 ? (float)w / (float)h : 1.0f);
    p_glBindVertexArray(core_vao);
    p_glDrawArrays(GL_TRIANGLES, 0, 3);
}

static void core_fini(void)
{
    if (core_vbo)
        p_glDeleteBuffers(1, &core_vbo);
    if (core_vao)
        p_glDeleteVertexArrays(1, &core_vao);
    if (core_prog)
        p_glDeleteProgram(core_prog);
    core_vbo = core_vao = core_prog = 0;
}

/* ------------------------------------------------------------------ compat scene */

static GLuint compat_list;

static bool compat_init(char *err, int err_size)
{
    if (!load_funcs(true, err, err_size))
        return false;
    /* a display list holding an immediate-mode triangle */
    compat_list = p_glGenLists(1);
    p_glNewList(compat_list, GL_COMPILE);
    p_glBegin(GL_TRIANGLES);
    p_glColor3f(1, 0.6f, 0);
    p_glVertex2f(0.0f, 0.8f);
    p_glColor3f(0, 0.8f, 1);
    p_glVertex2f(-0.7f, -0.4f);
    p_glColor3f(0.9f, 0, 0.9f);
    p_glVertex2f(0.7f, -0.4f);
    p_glEnd();
    p_glEndList();
    return true;
}

static void compat_draw(int w, int h, float t)
{
    float aspect = h > 0 ? (float)w / (float)h : 1.0f;
    p_glViewport(0, 0, w, h);
    p_glClearColor(0.12f, 0.08f, 0.10f, 1.0f);
    p_glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    p_glMatrixMode(GL_PROJECTION);
    p_glLoadIdentity();
    p_glOrtho(-aspect, aspect, -1, 1, -1, 1);
    p_glMatrixMode(GL_MODELVIEW);
    p_glLoadIdentity();

    p_glPushMatrix();
    p_glRotatef(t * 57.2958f, 0, 0, 1);
    p_glCallList(compat_list);
    p_glPopMatrix();

    /* an orbiting immediate-mode quad, drawn directly */
    p_glPushMatrix();
    p_glTranslatef(cosf(t) * 0.9f, sinf(t) * 0.9f, 0);
    p_glRotatef(-t * 120.0f, 0, 0, 1);
    p_glBegin(GL_QUADS);
    p_glColor3f(1, 1, 1);
    p_glVertex2f(-0.08f, -0.08f);
    p_glVertex2f(0.08f, -0.08f);
    p_glColor3f(0.3f, 0.9f, 0.3f);
    p_glVertex2f(0.08f, 0.08f);
    p_glVertex2f(-0.08f, 0.08f);
    p_glEnd();
    p_glPopMatrix();
}

static void compat_fini(void)
{
    if (compat_list)
        p_glDeleteLists(compat_list, 1);
    compat_list = 0;
}

/* ------------------------------------------------------------------ table */

static const struct scene scenes[] = {
    { "OpenGL core profile",
      { { 4, 5 }, { 3, 3 }, { 3, 2 }, { 0, 0 } },
      GL4ALL_CONTEXT_FORWARD_COMPATIBLE_BIT,
      core_init, core_draw, core_fini },
    { "OpenGL compatibility profile",
      { { 2, 1 }, { 0, 0 } },
      GL4ALL_CONTEXT_COMPATIBILITY_BIT,
      compat_init, compat_draw, compat_fini },
};

const struct scene *scene_get(int test)
{
    return test == 1 ? &scenes[1] : &scenes[0];
}
