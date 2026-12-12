/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* SDL2 + OpenGL 4.3 core smoke test: creates a window through SDL's GLX
 * backend, renders a rotating triangle for N frames, and verifies a pixel. */
#include <SDL2/SDL.h>
#include <GL/glcorearb.h>
#include <math.h>
#include <stdio.h>

#define GLF(type, name) type name = (type)SDL_GL_GetProcAddress(#name)

int main(int argc, char **argv)
{
    int frames = argc > 1 ? atoi(argv[1]) : 120;
    if (!getenv("DISPLAY")) {
        fprintf(stderr, "sdl2_core: no DISPLAY, skipping\n");
        return 77;
    }
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "x11"); /* GL4ALL provides GLX, not EGL */
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init: %s (no display?)\n", SDL_GetError());
        return 77;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);
    SDL_Window *win = SDL_CreateWindow("gl4all-sdl2", 0, 0, 320, 240, SDL_WINDOW_OPENGL);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) {
        fprintf(stderr, "SDL_GL_CreateContext: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(0);
    GLF(PFNGLGETSTRINGPROC, glGetString);
    GLF(PFNGLCREATESHADERPROC, glCreateShader);
    GLF(PFNGLSHADERSOURCEPROC, glShaderSource);
    GLF(PFNGLCOMPILESHADERPROC, glCompileShader);
    GLF(PFNGLCREATEPROGRAMPROC, glCreateProgram);
    GLF(PFNGLATTACHSHADERPROC, glAttachShader);
    GLF(PFNGLLINKPROGRAMPROC, glLinkProgram);
    GLF(PFNGLUSEPROGRAMPROC, glUseProgram);
    GLF(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays);
    GLF(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray);
    GLF(PFNGLUNIFORM1FPROC, glUniform1f);
    GLF(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation);
    GLF(PFNGLCLEARCOLORPROC, glClearColor);
    GLF(PFNGLCLEARPROC, glClear);
    GLF(PFNGLDRAWARRAYSPROC, glDrawArrays);
    GLF(PFNGLREADPIXELSPROC, glReadPixels);
    GLF(PFNGLGETINTEGERVPROC, glGetIntegerv);
    GLF(PFNGLGETERRORPROC, glGetError);
    printf("SDL video driver: %s\nGL_VERSION: %s\n", SDL_GetCurrentVideoDriver(),
           glGetString(GL_VERSION));
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    printf("default framebuffer samples: %d\n", samples);

    const char *vs = "#version 430 core\n"
                     "uniform float t;\n"
                     "out vec3 c;\n"
                     "void main() {\n"
                     "  vec2 p[3] = vec2[](vec2(-0.8,-0.8), vec2(0.8,-0.8), vec2(0.0,0.8));\n"
                     "  vec3 col[3] = vec3[](vec3(1,0,0), vec3(0,1,0), vec3(0,0,1));\n"
                     "  float s = sin(t), k = cos(t);\n"
                     "  gl_Position = vec4(mat2(k, s, -s, k) * p[gl_VertexID] * 0.5, 0, 1);\n"
                     "  c = col[gl_VertexID];\n"
                     "}\n";
    const char *fs = "#version 430 core\nin vec3 c; out vec4 o; void main() { o = vec4(c, 1); }\n";
    GLuint p = glCreateProgram();
    GLuint s1 = glCreateShader(GL_VERTEX_SHADER), s2 = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(s1, 1, &vs, NULL);
    glShaderSource(s2, 1, &fs, NULL);
    glCompileShader(s1);
    glCompileShader(s2);
    glAttachShader(p, s1);
    glAttachShader(p, s2);
    glLinkProgram(p);
    GLuint vao;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(p);
    GLint tl = glGetUniformLocation(p, "t");
    Uint32 start = SDL_GetTicks();
    unsigned char px[4] = { 0 };
    for (int i = 0; i < frames; i++) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            ;
        glClearColor(0.1f, 0.1f, 0.1f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUniform1f(tl, i * 0.05f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        if (i == frames - 1)
            glReadPixels(160, 120, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        SDL_GL_SwapWindow(win);
    }
    double secs = (SDL_GetTicks() - start) / 1000.0;
    printf("%d frames in %.2fs (%.1f fps), center pixel %d %d %d, GL error 0x%x\n", frames, secs,
           frames / secs, px[0], px[1], px[2], glGetError());
    int ok = px[0] + px[1] + px[2] > 100 && glGetError() == GL_NO_ERROR;
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    printf(ok ? "sdl2_core: OK\n" : "sdl2_core: FAILED\n");
    return ok ? 0 : 1;
}
