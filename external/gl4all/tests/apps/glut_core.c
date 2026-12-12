/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* freeglut 4.3 core-profile smoke test: renders N frames, checks a pixel. */
#include <GL/glcorearb.h>
#include <stdio.h>
#include <stdlib.h>

/* freeglut API subset (avoid pulling in implementation GL headers) */
#define GLUT_RGBA 0x0000
#define GLUT_DOUBLE 0x0002
#define GLUT_DEPTH 0x0010
#define GLUT_CORE_PROFILE 0x0001
extern void glutInit(int *, char **);
extern void glutInitDisplayMode(unsigned int);
extern void glutInitWindowSize(int, int);
extern int glutCreateWindow(const char *);
extern void glutInitContextVersion(int, int);
extern void glutInitContextProfile(int);
extern void glutDisplayFunc(void (*)(void));
extern void glutIdleFunc(void (*)(void));
extern void glutSwapBuffers(void);
extern void glutPostRedisplay(void);
extern void glutMainLoopEvent(void);
extern void *glutGetProcAddress(const char *);

#define GLF(type, name) static type name
GLF(PFNGLGETSTRINGPROC, pGetString);
GLF(PFNGLCLEARCOLORPROC, pClearColor);
GLF(PFNGLCLEARPROC, pClear);
GLF(PFNGLREADPIXELSPROC, pReadPixels);
GLF(PFNGLGETERRORPROC, pGetError);

static int frame;
static unsigned char px[4];
static void display(void)
{
    pClearColor(0.0f, 0.75f, 0.25f, 1.0f);
    pClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    pReadPixels(5, 5, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glutSwapBuffers();
    frame++;
}

int main(int argc, char **argv)
{
    if (!getenv("DISPLAY"))
        return 77;
    glutInit(&argc, argv);
    glutInitContextVersion(4, 3);
    glutInitContextProfile(GLUT_CORE_PROFILE);
    glutInitDisplayMode(GLUT_RGBA | GLUT_DOUBLE | GLUT_DEPTH);
    glutInitWindowSize(200, 150);
    glutCreateWindow("gl4all-glut");
#define L(v, n) v = glutGetProcAddress(n)
    L(pGetString, "glGetString"); L(pClearColor, "glClearColor"); L(pClear, "glClear");
    L(pReadPixels, "glReadPixels"); L(pGetError, "glGetError");
    printf("GL_VERSION: %s\n", pGetString(GL_VERSION));
    glutDisplayFunc(display);
    while (frame < 30) {
        glutPostRedisplay();
        glutMainLoopEvent();
    }
    int ok = px[1] > 180 && px[2] > 50 && pGetError() == GL_NO_ERROR;
    printf("pixel %d %d %d -> %s\n", px[0], px[1], px[2], ok ? "glut_core: OK" : "glut_core: FAILED");
    return ok ? 0 : 1;
}
