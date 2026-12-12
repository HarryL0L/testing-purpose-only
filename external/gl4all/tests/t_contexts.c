/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Multiple contexts and threads: shared objects, per-context state, surfaces. */
#include "harness.h"

#include <pthread.h>
#include <string.h>

static GL4ALLcontext *main_ctx, *worker_ctx;
static GL4ALLsurface *surf_a, *surf_b;
static GLuint shared_tex;

static void *worker(void *arg)
{
    /* Upload a texture on another thread with a shared context and no surface. */
    if (!gl4allMakeCurrent(worker_ctx, NULL, NULL)) {
        t_failures++;
        return NULL;
    }
    glGenTextures(1, &shared_tex);
    glBindTexture(GL_TEXTURE_2D, shared_tex);
    const unsigned char green[4] = { 0, 255, 0, 255 };
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, green);
    GLsync s = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glClientWaitSync(s, GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000ull);
    glDeleteSync(s);
    CHECK(glGetError() == GL_NO_ERROR, "worker GL error");
    gl4allMakeCurrent(NULL, NULL, NULL);
    return NULL;
}

int main(void)
{
    main_ctx = gl4allCreateContext(3, 3, 0, NULL);
    worker_ctx = gl4allCreateContext(3, 3, 0, main_ctx);
    if (!main_ctx || !worker_ctx)
        return 77;
    surf_a = gl4allCreateSurface(32, 32, 0, GL4ALL_SURFACE_ALPHA | GL4ALL_SURFACE_DEPTH);
    surf_b = gl4allCreateSurface(16, 16, 4, GL4ALL_SURFACE_ALPHA); /* multisampled */

    pthread_t th;
    pthread_create(&th, NULL, worker, NULL);
    pthread_join(th, NULL);

    gl4allMakeCurrent(main_ctx, surf_a, surf_a);
    CHECK(glIsTexture(shared_tex), "texture from worker not visible");
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shared_tex, 0);
    unsigned char px[4];
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK(t_near(px, 0, 255, 0, 255, 0), "shared texture contents %d %d %d", px[0], px[1], px[2]);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);

    /* render to surface A, switch to multisampled surface B, then back */
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    gl4allMakeCurrent(main_ctx, surf_b, surf_b);
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    CHECK(samples == 4, "MSAA surface samples %d", samples);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    /* desktop GL resolves multisampled default framebuffers for glReadPixels */
    t_pixel(3, 3, px);
    CHECK(t_near(px, 0, 0, 255, 255, 0), "glReadPixels on MSAA default fb %d %d %d", px[0], px[1], px[2]);
    CHECK(glGetError() == GL_NO_ERROR, "glReadPixels on MSAA default fb raised an error");
    unsigned char img[16 * 16 * 4];
    CHECK(gl4allReadSurface(surf_b, img, 16 * 4), "read MSAA surface");
    CHECK(t_near(img, 0, 0, 255, 255, 0), "MSAA surface %d %d %d", img[0], img[1], img[2]);
    gl4allMakeCurrent(main_ctx, surf_a, surf_a);
    t_pixel(1, 1, px);
    CHECK(t_near(px, 255, 0, 0, 255, 0), "surface A preserved %d %d %d", px[0], px[1], px[2]);

    /* second context rendering into the same surface */
    gl4allMakeCurrent(worker_ctx, surf_a, surf_a);
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    CHECK(vp[2] == 32 && vp[3] == 32, "worker viewport %d %d", vp[2], vp[3]);
    t_pixel(1, 1, px);
    CHECK(t_near(px, 255, 0, 0, 255, 0), "surface A from second context %d %d %d", px[0], px[1], px[2]);

    /* surface resize */
    gl4allResizeSurface(surf_a, 48, 40);
    glViewport(0, 0, 48, 40);
    glClearColor(1, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    t_pixel(45, 38, px);
    CHECK(t_near(px, 255, 255, 0, 255, 0), "resized surface %d %d %d", px[0], px[1], px[2]);
    CHECK(glGetError() == GL_NO_ERROR, "GL error");

    gl4allMakeCurrent(NULL, NULL, NULL);
    gl4allDestroyContext(worker_ctx);
    gl4allDestroyContext(main_ctx);
    gl4allDestroySurface(surf_a);
    gl4allDestroySurface(surf_b);
    return t_report("t_contexts");
}
