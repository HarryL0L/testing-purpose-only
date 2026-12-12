/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: immediate mode, matrices, fixed-function lighting and
 * texturing, display lists, legacy vertex arrays, queries, attribute stack. */
#include "harness.h"
#include "gl4a_gltypes.h"
#include "gl4a_compat_protos.h"

#include <math.h>
#include <string.h>

#define W 64
#define H 64

static void reset(void)
{
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, W, 0, H, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

static void expect(int x, int y, int r, int g, int b, const char *what)
{
    unsigned char px[4];
    t_pixel(x, y, px);
    CHECK(t_near(px, r, g, b, px[3], 8), "%s: (%d,%d) reads %d %d %d, want %d %d %d", what, x, y,
          px[0], px[1], px[2], r, g, b);
}

static void test_immediate(void)
{
    reset();
    glColor3f(1, 0, 0);
    glBegin(GL_QUADS);
    glVertex2f(0, 0), glVertex2f(32, 0), glVertex2f(32, 64), glVertex2f(0, 64);
    glEnd();
    glBegin(GL_TRIANGLES);
    glColor3ub(0, 255, 0);
    glVertex2i(32, 0), glVertex2i(64, 0), glVertex2i(64, 64);
    glEnd();
    glColor4f(0, 0, 1, 1);
    glRectf(36, 50, 44, 60);
    expect(10, 30, 255, 0, 0, "quad");
    expect(60, 10, 0, 255, 0, "triangle");
    expect(40, 55, 0, 0, 255, "rect");
    expect(40, 40, 0, 0, 0, "outside");
    GLint v = 0;
    glGetIntegerv(GL_CONTEXT_PROFILE_MASK, &v);
    CHECK(v == GL_CONTEXT_COMPATIBILITY_PROFILE_BIT, "profile mask %x", v);
    const char *ver = (const char *)glGetString(GL_VERSION);
    CHECK(ver && strstr(ver, "Compatibility"), "version %s", ver ? ver : "(null)");
    CHECK_GL();
}

static void test_flat_and_polygon(void)
{
    reset();
    /* flat shading takes a quad's color from its last vertex, a polygon's from its first */
    glShadeModel(GL_FLAT);
    glBegin(GL_QUAD_STRIP);
    glColor3f(1, 0, 0), glVertex2f(0, 0);
    glColor3f(1, 0, 0), glVertex2f(0, 32);
    glColor3f(1, 0, 0), glVertex2f(32, 0);
    glColor3f(0, 1, 0), glVertex2f(32, 32);
    glEnd();
    glBegin(GL_POLYGON);
    glColor3f(0, 0, 1), glVertex2f(32, 32);
    glColor3f(1, 0, 0), glVertex2f(64, 32);
    glColor3f(1, 0, 0), glVertex2f(64, 64);
    glColor3f(1, 0, 0), glVertex2f(48, 64);
    glColor3f(1, 0, 0), glVertex2f(32, 64);
    glEnd();
    glShadeModel(GL_SMOOTH);
    expect(5, 5, 0, 255, 0, "flat quad strip");
    expect(28, 28, 0, 255, 0, "flat quad strip (other triangle)");
    expect(60, 60, 0, 0, 255, "flat polygon");
    CHECK_GL();
}

static void test_lighting(void)
{
    reset();
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0); /* white directional light along -z (towards the viewer's scene) */
    static const float red[4] = { 1, 0, 0, 1 }, spec[4] = { 0, 0, 0, 1 };
    glMaterialfv(GL_FRONT, GL_AMBIENT_AND_DIFFUSE, red);
    glMaterialfv(GL_FRONT, GL_SPECULAR, spec);
    glNormal3f(0, 0, 1);
    glRectf(0, 0, 32, 64);
    glNormal3f(0, 0, -1); /* facing away: ambient only */
    glRectf(32, 0, 64, 64);
    /* color material: the current color is the diffuse/ambient color */
    glEnable(GL_COLOR_MATERIAL);
    glColor3f(0, 1, 0);
    glNormal3f(0, 0, 1);
    glRectf(16, 48, 24, 56);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_LIGHTING);
    expect(10, 10, 255, 0, 0, "lit");
    expect(50, 10, 51, 0, 0, "ambient only (0.2 * 0.2 + 0.2 * light ambient 0)");
    expect(20, 52, 0, 255, 0, "color material");
    GLboolean on = glIsEnabled(GL_LIGHT0);
    CHECK(on, "GL_LIGHT0 not enabled");
    float pos[4];
    glGetLightfv(GL_LIGHT0, GL_POSITION, pos);
    CHECK(pos[2] == 1 && pos[3] == 0, "light position %g %g %g %g", pos[0], pos[1], pos[2], pos[3]);
    glDisable(GL_LIGHT0);
    CHECK_GL();
}

static void test_lists(void)
{
    reset();
    GLuint l = glGenLists(2);
    CHECK(l && glIsList(l), "glGenLists %u", l);
    glNewList(l, GL_COMPILE);
    glColor3f(1, 1, 0);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(0, 0), glVertex2f(16, 0), glVertex2f(16, 16), glVertex2f(0, 16);
    glEnd();
    glEndList();
    expect(8, 8, 0, 0, 0, "GL_COMPILE does not draw");
    /* a list calling another, with a transform in between */
    glNewList(l + 1, GL_COMPILE);
    glCallList(l);
    glTranslatef(32, 32, 0);
    glCallList(l);
    glEndList();
    glPushMatrix();
    glCallList(l + 1);
    glPopMatrix();
    expect(8, 8, 255, 255, 0, "list");
    expect(40, 40, 255, 255, 0, "nested list after glTranslatef");
    expect(40, 8, 0, 0, 0, "outside the lists");
    float m[16];
    glGetFloatv(GL_MODELVIEW_MATRIX, m);
    CHECK(m[12] == 0 && m[13] == 0, "modelview after pop %g %g", m[12], m[13]);
    float c[4];
    glGetFloatv(GL_CURRENT_COLOR, c);
    CHECK(c[0] == 1 && c[1] == 1 && c[2] == 0, "current color after list %g %g %g", c[0], c[1],
          c[2]);
    glDeleteLists(l, 2);
    CHECK(!glIsList(l), "list not deleted");
    CHECK_GL();
}

static void test_arrays(void)
{
    reset();
    static const float pos[] = { 0, 0, 64, 0, 64, 32, 0, 32 };
    static const unsigned char col[] = { 0, 255, 255, 255, 0, 255, 255, 255,
                                         0, 255, 255, 255, 0, 255, 255, 255 };
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, pos);
    glColorPointer(4, GL_UNSIGNED_BYTE, 0, col);
    glDrawArrays(GL_QUADS, 0, 4);
    glDisableClientState(GL_COLOR_ARRAY);
    static const unsigned short idx[] = { 0, 1, 2, 3 };
    glColor3f(1, 0, 1);
    glTranslatef(0, 32, 0);
    glDrawElements(GL_QUADS, 4, GL_UNSIGNED_SHORT, idx);
    glDisableClientState(GL_VERTEX_ARRAY);
    expect(30, 16, 0, 255, 255, "glDrawArrays(GL_QUADS) with a color array");
    expect(30, 48, 255, 0, 255, "glDrawElements(GL_QUADS) with the current color");
    CHECK_GL();
}

static void test_texture_alpha_fog(void)
{
    reset();
    static const unsigned char texels[] = { 255, 0, 0, 255, 0, 255, 0, 255,
                                            0, 0, 255, 255, 255, 255, 255, 255 };
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    glColor3f(0.5f, 0.5f, 0.5f);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0), glVertex2f(0, 0);
    glTexCoord2f(1, 0), glVertex2f(32, 0);
    glTexCoord2f(1, 1), glVertex2f(32, 32);
    glTexCoord2f(0, 1), glVertex2f(0, 32);
    glEnd();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0), glVertex2f(32, 0);
    glTexCoord2f(1, 0), glVertex2f(64, 0);
    glTexCoord2f(1, 1), glVertex2f(64, 32);
    glTexCoord2f(0, 1), glVertex2f(32, 32);
    glEnd();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    expect(8, 8, 128, 0, 0, "modulate");
    expect(24, 24, 128, 128, 128, "modulate (white texel)");
    expect(56, 8, 0, 255, 0, "replace");

    /* alpha test drops fragments with alpha 0.25 */
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glColor4f(1, 1, 1, 0.25f);
    glRectf(0, 40, 32, 64);
    glColor4f(1, 1, 1, 0.75f);
    glRectf(32, 40, 64, 64);
    glDisable(GL_ALPHA_TEST);
    expect(16, 50, 0, 0, 0, "alpha test GL_GREATER 0.5 fails");
    expect(48, 50, 255, 255, 255, "alpha test passes");

    /* linear fog over the eye distance: z = 0 eye depth -> fully fogged with end 0 */
    glEnable(GL_FOG);
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glFogf(GL_FOG_START, 0.0f);
    glFogf(GL_FOG_END, 0.0001f);
    static const float fogc[4] = { 0, 0, 1, 1 };
    glFogfv(GL_FOG_COLOR, fogc);
    glTranslatef(0, 0, -0.5f);
    glColor3f(1, 1, 1);
    glRectf(0, 32, 8, 40);
    glDisable(GL_FOG);
    expect(4, 36, 0, 0, 255, "fog");
    glDeleteTextures(1, &tex);
    CHECK_GL();
}

static void test_attrib_stack(void)
{
    reset();
    glColor3f(0.25f, 0.5f, 0.75f);
    glPushAttrib(GL_CURRENT_BIT | GL_ENABLE_BIT | GL_LIGHTING_BIT);
    glEnable(GL_LIGHTING);
    glEnable(GL_DEPTH_TEST);
    glShadeModel(GL_FLAT);
    glColor3f(1, 1, 1);
    glPopAttrib();
    float c[4];
    glGetFloatv(GL_CURRENT_COLOR, c);
    CHECK(c[0] == 0.25f && c[1] == 0.5f && c[2] == 0.75f, "color after pop %g %g %g", c[0], c[1],
          c[2]);
    CHECK(!glIsEnabled(GL_LIGHTING) && !glIsEnabled(GL_DEPTH_TEST), "enables after pop");
    GLint shade = 0;
    glGetIntegerv(GL_SHADE_MODEL, &shade);
    CHECK(shade == GL_SMOOTH, "shade model after pop %x", shade);
    GLint depth = 0;
    glGetIntegerv(GL_ATTRIB_STACK_DEPTH, &depth);
    CHECK(depth == 0, "attribute stack depth %d", depth);
    CHECK_GL();
}

static void test_legacy_pixels(void)
{
    reset();
    /* luminance texture: (L, L, L, 1) */
    static const unsigned char lum[4] = { 200, 200, 200, 200 };
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, 2, 2, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, lum);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0), glVertex2f(0, 0);
    glTexCoord2f(1, 0), glVertex2f(16, 0);
    glTexCoord2f(1, 1), glVertex2f(16, 16);
    glTexCoord2f(0, 1), glVertex2f(0, 16);
    glEnd();
    /* the same texture object redefined as RGB loses the luminance swizzle */
    static const unsigned char rgb[12] = { 255, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 2, 2, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0), glVertex2f(16, 0);
    glTexCoord2f(1, 0), glVertex2f(32, 0);
    glTexCoord2f(1, 1), glVertex2f(32, 16);
    glTexCoord2f(0, 1), glVertex2f(16, 16);
    glEnd();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(1, &tex);
    expect(8, 8, 200, 200, 200, "GL_LUMINANCE texture");
    expect(24, 8, 255, 0, 0, "RGB after luminance");

    /* glBitmap in a display list (as fonts are), drawn in the raster color */
    static const unsigned char bits[8] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    GLuint l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glBitmap(8, 8, 0, 0, 10, 0, bits);
    glEndList();
    glColor3f(0, 1, 0);
    glRasterPos2i(40, 4);
    glCallList(l);
    glCallList(l); /* advanced by 10 pixels */
    float rp[4];
    glGetFloatv(GL_CURRENT_RASTER_POSITION, rp);
    CHECK(rp[0] == 60 && rp[1] == 4, "raster position after bitmaps %g %g", rp[0], rp[1]);
    glDeleteLists(l, 1);
    expect(44, 8, 0, 255, 0, "glBitmap");
    expect(54, 8, 0, 255, 0, "second glBitmap");
    expect(49, 8, 0, 0, 0, "between bitmaps");

    /* glDrawPixels at the raster position */
    unsigned char px[4 * 4 * 4];
    for (int i = 0; i < 16; i++)
        px[4 * i] = 0, px[4 * i + 1] = 0, px[4 * i + 2] = 255, px[4 * i + 3] = 255;
    glRasterPos2i(4, 40);
    glDrawPixels(4, 4, GL_RGBA, GL_UNSIGNED_BYTE, px);
    expect(5, 41, 0, 0, 255, "glDrawPixels");
    expect(10, 41, 0, 0, 0, "outside glDrawPixels");

    /* glDrawArrays compiled into a list records the vertices (freeglut shapes) */
    static const float tri[] = { 32, 32, 64, 32, 64, 64 };
    glEnableClientState(GL_VERTEX_ARRAY);
    glVertexPointer(2, GL_FLOAT, 0, tri);
    l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glColor3f(1, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glEndList();
    glDisableClientState(GL_VERTEX_ARRAY);
    expect(60, 36, 0, 0, 0, "glDrawArrays not run while compiling");
    glCallList(l);
    glDeleteLists(l, 1);
    expect(60, 36, 255, 0, 255, "glDrawArrays from a list");
    CHECK_GL();
}

static void test_legacy_glsl(void)
{
    reset();
    /* GLSL 1.10 with compatibility built-ins */
    const char *vs = "#version 110\n"
                     "varying vec3 n;\n"
                     "void main() {\n"
                     "  gl_Position = ftransform();\n"
                     "  gl_FrontColor = gl_Color;\n"
                     "  gl_TexCoord[1] = gl_MultiTexCoord1;\n"
                     "  n = gl_NormalMatrix * gl_Normal;\n"
                     "}\n";
    const char *fs = "#version 110\n"
                     "varying vec3 n;\n"
                     "void main() {\n"
                     "  vec4 lit = gl_FrontMaterial.diffuse * gl_LightSource[0].diffuse *\n"
                     "             max(dot(normalize(n), normalize(gl_LightSource[0].position.xyz)), 0.0);\n"
                     "  gl_FragColor = gl_TexCoord[1].x > 0.5 ? lit : gl_Color;\n"
                     "}\n";
    GLuint p = t_program(vs, fs);
    glUseProgram(p);
    static const float green[4] = { 0, 1, 0, 1 };
    glMaterialfv(GL_FRONT, GL_DIFFUSE, green);
    glColor3f(1, 0, 0);
    glNormal3f(0, 0, 1);
    glMultiTexCoord2f(GL_TEXTURE1, 0, 0);
    glRectf(0, 0, 32, 64);   /* gl_Color */
    glMultiTexCoord2f(GL_TEXTURE1, 1, 0);
    glRectf(32, 0, 64, 64);  /* lit by light 0 (white, along +z) with the material */
    glUseProgram(0);
    expect(16, 32, 255, 0, 0, "gl_Color through gl_FrontColor");
    expect(48, 32, 0, 255, 0, "gl_LightSource / gl_FrontMaterial / gl_NormalMatrix");
    /* the matrix built-ins follow later matrix changes */
    glUseProgram(p);
    glMultiTexCoord2f(GL_TEXTURE1, 0, 0);
    glColor3f(0, 0, 1);
    glTranslatef(0, 48, 0);
    glRectf(0, 0, 16, 16);
    glUseProgram(0);
    expect(8, 56, 0, 0, 255, "gl_ModelViewProjectionMatrix after glTranslatef");
    glDeleteProgram(p);
    CHECK_GL();
}

int main(void)
{
    t_context_flags = GL4ALL_CONTEXT_COMPATIBILITY_BIT;
    t_init(4, 5, W, H);
    test_immediate();
    test_flat_and_polygon();
    test_lighting();
    test_lists();
    test_arrays();
    test_texture_alpha_fog();
    test_attrib_stack();
    test_legacy_pixels();
    test_legacy_glsl();
    t_finish();
    return t_report("t_compat");
}
