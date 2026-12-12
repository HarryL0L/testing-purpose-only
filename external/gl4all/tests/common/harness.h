/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Minimal test harness for GL4ALL tests (headless, via the GL4ALL native API). */
#pragma once
#include <GL/glcorearb.h>
#include <GL4ALL/gl4all.h>
#include <stdbool.h>
#include <stdio.h>

extern int t_failures;
#define CHECK(cond, ...)                                                                    \
    do {                                                                                    \
        if (!(cond)) {                                                                      \
            t_failures++;                                                                   \
            fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond);                 \
            fprintf(stderr, __VA_ARGS__);                                                   \
            fprintf(stderr, "\n");                                                          \
        }                                                                                   \
    } while (0)
#define CHECK_GL() CHECK(glGetError() == GL_NO_ERROR, "GL error")

/* Creates a context of the given version + a w*h RGBA/D24S8 surface and makes it current. */
void t_init(int major, int minor, int w, int h);
/* extra gl4allCreateContext flags for t_init (e.g. GL4ALL_CONTEXT_COMPATIBILITY_BIT) */
extern int t_context_flags;
void t_finish(void);
/* Reads pixel (x,y) (bottom-left origin) of the current read framebuffer as RGBA8. */
void t_pixel(int x, int y, unsigned char rgba[4]);
int t_near(const unsigned char a[4], int r, int g, int b, int al, int tol);
GLuint t_program(const char *vs, const char *fs);
bool t_has_extension(const char *name);
GLuint t_program3(const char *vs, const char *gs, const char *fs); /* gs may be NULL */
GLuint t_shader(GLenum type, const char *src);
int t_report(const char *name);
/* GetProcAddress of the implementation under test */
void (*t_proc(const char *name))(void);
