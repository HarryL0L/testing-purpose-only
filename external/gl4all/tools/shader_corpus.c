/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Runs every shader file given on the command line through GL4ALL:
 * compile (glslang front-end), then link as a single-stage separable program
 * (translation + driver compile/link). Prints a summary and the failures.
 * usage: shader_corpus [-v] files... */
#include <GL/glcorearb.h>
#include <GL4ALL/gl4all.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define F(type, name) static type name
F(PFNGLCREATESHADERPROC, pCreateShader);
F(PFNGLSHADERSOURCEPROC, pShaderSource);
F(PFNGLCOMPILESHADERPROC, pCompileShader);
F(PFNGLGETSHADERIVPROC, pGetShaderiv);
F(PFNGLCREATEPROGRAMPROC, pCreateProgram);
F(PFNGLPROGRAMPARAMETERIPROC, pProgramParameteri);
F(PFNGLATTACHSHADERPROC, pAttachShader);
F(PFNGLLINKPROGRAMPROC, pLinkProgram);
F(PFNGLGETPROGRAMIVPROC, pGetProgramiv);
F(PFNGLGETPROGRAMINFOLOGPROC, pGetProgramInfoLog);
F(PFNGLDELETEPROGRAMPROC, pDeleteProgram);
F(PFNGLDELETESHADERPROC, pDeleteShader);
F(PFNGLGETERRORPROC, pGetError);

static GLenum stage_of(const char *path)
{
    const char *e = strrchr(path, '.');
    if (!e) return 0;
    if (!strcmp(e, ".vert")) return GL_VERTEX_SHADER;
    if (!strcmp(e, ".frag")) return GL_FRAGMENT_SHADER;
    if (!strcmp(e, ".geom")) return GL_GEOMETRY_SHADER;
    if (!strcmp(e, ".tesc")) return GL_TESS_CONTROL_SHADER;
    if (!strcmp(e, ".tese")) return GL_TESS_EVALUATION_SHADER;
    if (!strcmp(e, ".comp")) return GL_COMPUTE_SHADER;
    return 0;
}

static char *slurp(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *s = malloc(n + 1);
    s[fread(s, 1, n, f)] = 0;
    fclose(f);
    return s;
}

int main(int argc, char **argv)
{
    int verbose = argc > 1 && !strcmp(argv[1], "-v");
    GL4ALLcontext *ctx = gl4allCreateContext(4, 3, 0, NULL);
    GL4ALLsurface *s = gl4allCreateSurface(8, 8, 0, 0);
    if (!ctx || !gl4allMakeCurrent(ctx, s, s))
        return 77;
#define L(v, n) v = (void *)gl4allGetProcAddress(n)
    L(pCreateShader, "glCreateShader"); L(pShaderSource, "glShaderSource");
    L(pCompileShader, "glCompileShader"); L(pGetShaderiv, "glGetShaderiv");
    L(pCreateProgram, "glCreateProgram"); L(pProgramParameteri, "glProgramParameteri");
    L(pAttachShader, "glAttachShader"); L(pLinkProgram, "glLinkProgram");
    L(pGetProgramiv, "glGetProgramiv"); L(pGetProgramInfoLog, "glGetProgramInfoLog");
    L(pDeleteProgram, "glDeleteProgram"); L(pDeleteShader, "glDeleteShader");
    L(pGetError, "glGetError");
    int total = 0, rejected = 0, ok = 0, failed = 0;
    for (int i = verbose ? 2 : 1; i < argc; i++) {
        GLenum stage = stage_of(argv[i]);
        char *src = stage ? slurp(argv[i]) : NULL;
        if (!src)
            continue;
        total++;
        if (getenv("CORPUS_TRACE"))
            fprintf(stderr, "TRACE %s\n", argv[i]);
        GLuint sh = pCreateShader(stage);
        const char *p = src;
        pShaderSource(sh, 1, &p, NULL);
        pCompileShader(sh);
        GLint st = 0;
        pGetShaderiv(sh, GL_COMPILE_STATUS, &st);
        if (!st) {
            rejected++;
            pDeleteShader(sh);
            free(src);
            continue;
        }
        GLuint prog = pCreateProgram();
        pProgramParameteri(prog, GL_PROGRAM_SEPARABLE, GL_TRUE);
        pAttachShader(prog, sh);
        pLinkProgram(prog);
        pGetProgramiv(prog, GL_LINK_STATUS, &st);
        if (st) {
            ok++;
        } else {
            failed++;
            char log[2048] = "";
            pGetProgramInfoLog(prog, sizeof(log), NULL, log);
            char *nl = verbose ? NULL : strchr(log, '\n');
            if (nl) *nl = 0;
            printf("FAIL %s: %s\n", argv[i], log);
        }
        pDeleteProgram(prog);
        pDeleteShader(sh);
        while (pGetError() != GL_NO_ERROR)
            ;
        free(src);
    }
    printf("corpus: %d shaders, %d rejected by the GLSL front-end, %d translated+linked, %d failed\n",
           total, rejected, ok, failed);
    return 0;
}
