// Multisampled drawing into a shared buffer, as a WebView does it: a hardware
// buffer as a texture, drawn to with EXT_multisampled_render_to_texture.
// Google's sign-in page crashed there: ANGLE used PanVK's
// VK_EXT_multisampled_render_to_single_sampled, and PanVK had no multisampled
// image for the buffer (a null pointer in panvk_v9_cmd_init_render_state).
//
//   nglms [LABEL]
//
// Draws a triangle 20 times with 4 samples, reads it back: the inside and the
// outside must be right, and its edge must be smoothed. nzygote runs it after a
// start with ANGLE's shortcut off (as the apps have it) and on (nglms.log).
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <android/hardware_buffer.h>
#include <stdio.h>
#include <string.h>

// EGL_ANGLE_feature_control
#define EGL_FEATURE_NAME_ANGLE 0x3460
#define EGL_FEATURE_STATUS_ANGLE 0x3464
#define EGL_FEATURE_COUNT_ANGLE 0x3465
typedef const char* (*QueryStringi)(EGLDisplay, EGLint, EGLint);
typedef EGLBoolean (*QueryDisplayAttrib)(EGLDisplay, EGLint, EGLAttrib*);

#define SIZE 256

static unsigned char g_px[SIZE * SIZE * 4];

static int Fail(const char* label, const char* what) {
  printf("%s: %s failed, egl 0x%x gl 0x%x\n", label, what, eglGetError(), glGetError());
  return 1;
}

static GLuint Shader(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  return s;
}

int main(int argc, char** argv) {
  const char* label = argc > 1 ? argv[1] : "nglms";
  setvbuf(stdout, NULL, _IONBF, 0);
  EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(d, NULL, NULL)) return Fail(label, "eglInitialize");
  const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                       EGL_RED_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  EGLConfig c;
  EGLint n = 0;
  if (!eglChooseConfig(d, ca, &c, 1, &n) || n < 1) return Fail(label, "eglChooseConfig");
  const EGLint xa[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, xa);
  const EGLint sa[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
  EGLSurface s = eglCreatePbufferSurface(d, c, sa);
  if (!eglMakeCurrent(d, s, s, x)) return Fail(label, "eglMakeCurrent");
  QueryStringi q = (QueryStringi)eglGetProcAddress("eglQueryStringiANGLE");
  QueryDisplayAttrib a = (QueryDisplayAttrib)eglGetProcAddress("eglQueryDisplayAttribANGLE");
  EGLAttrib count = 0;
  if (q && a && a(d, EGL_FEATURE_COUNT_ANGLE, &count))
    for (EGLAttrib i = 0; i < count; i++) {
      const char* name = q(d, EGL_FEATURE_NAME_ANGLE, (EGLint)i);
      if (name && !strcmp(name, "supportsMultisampledRenderToSingleSampled"))
        printf("%s: the driver's shortcut is %s\n", label, q(d, EGL_FEATURE_STATUS_ANGLE, (EGLint)i));
    }
  const char* ext = (const char*)glGetString(GL_EXTENSIONS);
  if (!ext || !strstr(ext, "GL_EXT_multisampled_render_to_texture")) {
    printf("%s: not offered; %s\n", label, glGetString(GL_RENDERER));
    return 0;
  }
  PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC client =
      (PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC)eglGetProcAddress("eglGetNativeClientBufferANDROID");
  PFNEGLCREATEIMAGEKHRPROC create =
      (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
  PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target =
      (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
  PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC attach =
      (PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC)eglGetProcAddress(
          "glFramebufferTexture2DMultisampleEXT");
  PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC storage =
      (PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC)eglGetProcAddress(
          "glRenderbufferStorageMultisampleEXT");
  PFNEGLCREATESYNCKHRPROC sync = (PFNEGLCREATESYNCKHRPROC)eglGetProcAddress("eglCreateSyncKHR");
  if (!client || !create || !target || !attach || !storage || !sync)
    return Fail(label, "eglGetProcAddress");

  AHardwareBuffer_Desc desc = {
      .width = SIZE, .height = SIZE, .layers = 1, .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
      .usage = AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE};
  AHardwareBuffer* b = NULL;
  if (AHardwareBuffer_allocate(&desc, &b)) return Fail(label, "AHardwareBuffer_allocate");
  const EGLint ia[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
  EGLImageKHR image =
      create(d, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, client(b), ia);
  if (!image) return Fail(label, "eglCreateImageKHR");
  GLuint t, z, f;
  glGenTextures(1, &t);
  glBindTexture(GL_TEXTURE_2D, t);
  target(GL_TEXTURE_2D, image);
  glGenRenderbuffers(1, &z);
  glBindRenderbuffer(GL_RENDERBUFFER, z);
  storage(GL_RENDERBUFFER, 4, GL_DEPTH24_STENCIL8, SIZE, SIZE);
  glGenFramebuffers(1, &f);
  glBindFramebuffer(GL_FRAMEBUFFER, f);
  attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0, 4);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, z);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    return Fail(label, "framebuffer");

  GLuint p = glCreateProgram();
  glAttachShader(p, Shader(GL_VERTEX_SHADER,
      "#version 300 es\nvoid main(){vec2 v=vec2(gl_VertexID&1,gl_VertexID>>1);"
      "gl_Position=vec4(v.x*1.9-0.95,v.y*1.7-0.95,0,1);}"));
  glAttachShader(p, Shader(GL_FRAGMENT_SHADER,
      "#version 300 es\nprecision highp float;uniform vec4 c;out vec4 o;void main(){o=c;}"));
  glLinkProgram(p);
  glUseProgram(p);
  GLint color = glGetUniformLocation(p, "c");
  glViewport(0, 0, SIZE, SIZE);
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LEQUAL);
  int wrong = 0, hard = 0;
  for (int r = 0; r < 20; r++) {
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glUniform4f(color, r & 1, 1, 0, 1);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    // the page's way out of the drawing (where it crashed), then on with the same
    // picture: what was drawn has to come back from the buffer
    sync(d, EGL_SYNC_FENCE_KHR, NULL);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_SCISSOR_TEST);
    glScissor(SIZE - 16, SIZE - 16, 16, 16);
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glReadPixels(0, 0, SIZE, SIZE, GL_RGBA, GL_UNSIGNED_BYTE, g_px);
    const unsigned char* in = g_px + (40 * SIZE + 40) * 4;
    const unsigned char* out = g_px + (150 * SIZE + 200) * 4;
    const unsigned char* corner = g_px + (250 * SIZE + 250) * 4;
    if (in[0] != (r & 1) * 255 || in[1] != 255 || in[2] != 0 || out[0] || out[1] ||
        out[2] != 255 || corner[0] != 255 || corner[1] != 255 || corner[2] != 255)
      wrong++;
    int edge = 0;
    for (int i = 0; i < SIZE * SIZE; i++) edge += g_px[i * 4 + 1] > 20 && g_px[i * 4 + 1] < 235;
    if (edge < 50) hard++;
  }
  if (glGetError()) return Fail(label, "drawing");
  printf("%s: %d of 20 pictures wrong, %d without smooth edges; %s\n", label, wrong, hard,
         glGetString(GL_RENDERER));
  return 0;
}
