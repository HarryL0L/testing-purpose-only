/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Same rendering workload through the native ES driver and through GL4ALL, to
 * measure GL4ALL's overhead. Build with -DNATIVE_ES for the system driver
 * (EGL pbuffer), without it for GL4ALL (headless API, desktop GL 4.3 core).
 *
 *   bench_overhead [width height frames frames_in_flight draws_per_frame]
 *
 * Each frame clears, draws a lit mesh (per-pixel lighting) draws_per_frame
 * times and, like a swap, inserts a fence and waits for the fence from
 * frames_in_flight frames earlier. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#ifdef NATIVE_ES
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#define GLSL_HEADER "#version 320 es\nprecision highp float;\n"
#else
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <GL4ALL/gl4all.h>
#define GLSL_HEADER "#version 330 core\n"
#endif

static const char *vs_src =
    GLSL_HEADER
    "layout(location = 0) in vec3 pos;\n"
    "layout(location = 1) in vec3 nrm;\n"
    "uniform mat4 mvp;\n"
    "out vec3 n; out vec3 p;\n"
    "void main() { n = nrm; p = pos; gl_Position = mvp * vec4(pos, 1.0); }\n";
static const char *fs_src =
    GLSL_HEADER
    "in vec3 n; in vec3 p;\n"
    "uniform vec3 light;\n"
    "out vec4 o;\n"
    "void main() {\n"
    "  vec3 N = normalize(n), L = normalize(light - p), V = normalize(-p);\n"
    "  float d = max(dot(N, L), 0.0);\n"
    "  float s = pow(max(dot(reflect(-L, N), V), 0.0), 32.0);\n"
    "  o = vec4(vec3(0.1, 0.2, 0.6) * d + vec3(s), 1.0);\n"
    "}\n";

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static GLuint shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "shader: %s\n", log);
        exit(1);
    }
    return s;
}

int main(int argc, char **argv)
{
    int w = argc > 1 ? atoi(argv[1]) : 1280, h = argc > 2 ? atoi(argv[2]) : 720;
    int frames = argc > 3 ? atoi(argv[3]) : 3000;
    int inflight = argc > 4 ? atoi(argv[4]) : 2;
    int draws = argc > 5 ? atoi(argv[5]) : 1;

#ifdef NATIVE_ES
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(dpy, NULL, NULL);
    EGLint ca[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                    EGL_DEPTH_SIZE, 24, EGL_NONE };
    EGLConfig cfg;
    EGLint n;
    eglChooseConfig(dpy, ca, &cfg, 1, &n);
    EGLint sa[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
    EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, sa);
    EGLint xa[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, xa);
    eglMakeCurrent(dpy, surf, surf, ctx);
    const char *what = "native ES driver";
#else
    GL4ALLcontext *ctx = gl4allCreateContext(4, 3, GL4ALL_CONTEXT_FORWARD_COMPATIBLE_BIT, NULL);
    GL4ALLsurface *surf = gl4allCreateSurface(w, h, 0, GL4ALL_SURFACE_ALPHA | GL4ALL_SURFACE_DEPTH);
    if (!ctx || !surf || !gl4allMakeCurrent(ctx, surf, surf)) {
        fprintf(stderr, "GL4ALL context creation failed\n");
        return 1;
    }
    const char *what = "GL4ALL";
#endif

    /* a sphere-like mesh: 256 x 128 grid, ~65k triangles */
    const int SX = 256, SY = 128;
    int nv = (SX + 1) * (SY + 1);
    float *v = malloc(sizeof(float) * 6 * nv);
    for (int y = 0; y <= SY; y++)
        for (int x = 0; x <= SX; x++) {
            float th = (float)y / SY * 3.14159f, ph = (float)x / SX * 6.28318f;
            float *p = v + 6 * (y * (SX + 1) + x);
            p[3] = sinf(th) * cosf(ph);
            p[4] = cosf(th);
            p[5] = sinf(th) * sinf(ph);
            p[0] = p[3] * 0.9f;
            p[1] = p[4] * 0.9f;
            p[2] = p[5] * 0.9f;
        }
    int ni = SX * SY * 6;
    unsigned *idx = malloc(sizeof(unsigned) * ni);
    int k = 0;
    for (int y = 0; y < SY; y++)
        for (int x = 0; x < SX; x++) {
            unsigned a = y * (SX + 1) + x, b = a + 1, c = a + SX + 1, d = c + 1;
            idx[k++] = a; idx[k++] = c; idx[k++] = b;
            idx[k++] = b; idx[k++] = c; idx[k++] = d;
        }
    GLuint vao, vbo, ebo;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6 * nv, v, GL_STATIC_DRAW);
    glGenBuffers(1, &ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(unsigned) * ni, idx, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 24, (void *)0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 24, (void *)12);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);

    GLuint prog = glCreateProgram();
    glAttachShader(prog, shader(GL_VERTEX_SHADER, vs_src));
    glAttachShader(prog, shader(GL_FRAGMENT_SHADER, fs_src));
    glLinkProgram(prog);
    glUseProgram(prog);
    GLint loc_mvp = glGetUniformLocation(prog, "mvp");
    glUniform3f(glGetUniformLocation(prog, "light"), 2.0f, 2.0f, 2.0f);
    glEnable(GL_DEPTH_TEST);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);

    GLsync fences[64] = { 0 };
    if (inflight > 64)
        inflight = 64;
    double t0 = 0;
    int warm = frames / 10;
    for (int f = 0; f < frames + warm; f++) {
        if (f == warm)
            t0 = now();
        float a = f * 0.01f, c = cosf(a), s = sinf(a), asp = (float)h / w;
        float mvp[16] = { c * asp, 0, s * 0.5f, 0, 0, 1, 0, 0, -s * asp, 0, c * 0.5f, 0, 0, 0, 0, 1 };
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glUniformMatrix4fv(loc_mvp, 1, GL_FALSE, mvp);
        for (int d = 0; d < draws; d++)
            glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_INT, 0);
        if (inflight > 0) {
            int slot = f % inflight;
            if (fences[slot]) {
                glClientWaitSync(fences[slot], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull);
                glDeleteSync(fences[slot]);
            }
            fences[slot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            glFlush();
        } else {
            glFlush();
        }
    }
    glFinish();
    double el = now() - t0;
    unsigned char px[4];
    glReadPixels(w / 2, h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    printf("%-16s %dx%d in-flight %d draws %d: %.0f fps (%.3f ms/frame), center %d %d %d\n", what,
           w, h, inflight, draws, frames / el, el * 1e3 / frames, px[0], px[1], px[2]);
    (void)surf;
    (void)ctx;
    return 0;
}
