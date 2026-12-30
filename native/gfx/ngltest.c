// Do small textures arrive whole on the GPU? Run on the phone by nzygote after a
// start (/data/local/tmp/ngltest.log, Log screen). HWUI cuts icons and digits
// out with 8-bit masks, drawn by the CPU, in textures it uses again and again;
// on the Mali they had 16x16 squares of an earlier mask.
//
//   ngltest [LABEL]
//
// Uploads patterns into re-used textures through ANGLE as HWUI does, draws each
// 1:1 and compares. Also prints whether ANGLE writes textures with the CPU
// (host image copy). ANGLE_FEATURE_OVERRIDES_DISABLED, or the property
// debug.angle.feature_overrides_disabled, turns that off.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// EGL_ANGLE_feature_control
#define EGL_FEATURE_NAME_ANGLE 0x3460
#define EGL_FEATURE_STATUS_ANGLE 0x3464
#define EGL_FEATURE_COUNT_ANGLE 0x3465
typedef const char* (*QueryStringi)(EGLDisplay, EGLint, EGLint);
typedef EGLBoolean (*QueryDisplayAttrib)(EGLDisplay, EGLint, EGLAttrib*);

#define SIZE 160
#define TEXTURES 4
#define ROUNDS 150

static unsigned char g_want[TEXTURES][SIZE * SIZE], g_got[SIZE * SIZE * 4];

static GLuint Shader(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  return s;
}

static int Fail(const char* what) {
  printf("ngltest: %s failed, egl 0x%x gl 0x%x\n", what, eglGetError(), glGetError());
  return 1;
}

int main(int argc, char** argv) {
  const char* label = argc > 1 ? argv[1] : "";
  EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(d, NULL, NULL)) return Fail("eglInitialize");
  const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                       EGL_RED_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
  EGLConfig c;
  EGLint n = 0;
  if (!eglChooseConfig(d, ca, &c, 1, &n) || n < 1) return Fail("eglChooseConfig");
  const EGLint xa[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, xa);
  const EGLint sa[] = {EGL_WIDTH, SIZE, EGL_HEIGHT, SIZE, EGL_NONE};
  EGLSurface s = eglCreatePbufferSurface(d, c, sa);
  if (!eglMakeCurrent(d, s, s, x)) return Fail("eglMakeCurrent");

  GLuint p = glCreateProgram();
  glAttachShader(p, Shader(GL_VERTEX_SHADER,
      "#version 300 es\nvoid main(){vec2 v=vec2(gl_VertexID&1,gl_VertexID>>1);"
      "gl_Position=vec4(v*4.0-1.0,0,1);}"));
  glAttachShader(p, Shader(GL_FRAGMENT_SHADER,
      "#version 300 es\nprecision highp float;uniform sampler2D t;out vec4 o;"
      "void main(){o=vec4(texelFetch(t,ivec2(gl_FragCoord.xy),0).r,0,0,1);}"));
  glLinkProgram(p);
  glUseProgram(p);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glViewport(0, 0, SIZE, SIZE);

  GLuint t[TEXTURES];
  glGenTextures(TEXTURES, t);
  for (int i = 0; i < TEXTURES; i++) {
    glBindTexture(GL_TEXTURE_2D, t[i]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, SIZE, SIZE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  }
  static unsigned char part[SIZE * SIZE];
  int bad_rounds = 0, bad_blocks = 0, old_blocks = 0;
  unsigned seed = 1;
  static unsigned char before[SIZE * SIZE];
  for (int r = 0; r < ROUNDS; r++) {
    int i = r % TEXTURES;
    // a part at any place, as an atlas gets them; whole now and then
    int w = SIZE, h = SIZE, px = 0, py = 0;
    if (r >= TEXTURES && r % 3) {
      w = 20 + rand_r(&seed) % 120, h = 20 + rand_r(&seed) % 120;
      px = rand_r(&seed) % (SIZE - w), py = rand_r(&seed) % (SIZE - h);
    }
    memcpy(before, g_want[i], sizeof(before));
    unsigned char v = (unsigned char)(rand_r(&seed) | 1);
    for (int y = 0; y < h; y++)
      for (int X = 0; X < w; X++)
        g_want[i][(py + y) * SIZE + px + X] = part[y * w + X] =
            (unsigned char)(v + X * 7 + y * 13);
    glBindTexture(GL_TEXTURE_2D, t[i]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, px, py, w, h, GL_RED, GL_UNSIGNED_BYTE, part);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glReadPixels(0, 0, SIZE, SIZE, GL_RGBA, GL_UNSIGNED_BYTE, g_got);
    int bad = 0;
    for (int by = 0; by < SIZE; by += 16)
      for (int bx = 0; bx < SIZE; bx += 16) {
        int wrong = 0, old = 0;
        for (int y = by; y < by + 16; y++)
          for (int X = bx; X < bx + 16; X++) {
            int k = y * SIZE + X, g = g_got[k * 4];
            if (g != g_want[i][k]) wrong++, old += g == before[k];
          }
        if (wrong) bad++, old_blocks += old == wrong;
      }
    bad_blocks += bad;
    bad_rounds += bad != 0;
  }
  if (glGetError()) return Fail("drawing");

  const char* copy = "unknown";
  QueryStringi q = (QueryStringi)eglGetProcAddress("eglQueryStringiANGLE");
  EGLAttrib count = 0;
  QueryDisplayAttrib a = (QueryDisplayAttrib)eglGetProcAddress("eglQueryDisplayAttribANGLE");
  if (q && a && a(d, EGL_FEATURE_COUNT_ANGLE, &count))
    for (EGLAttrib i = 0; i < count; i++) {
      const char* f = q(d, EGL_FEATURE_NAME_ANGLE, (EGLint)i);
      if (f && !strcmp(f, "supportsHostImageCopy")) copy = q(d, EGL_FEATURE_STATUS_ANGLE, (EGLint)i);
    }
  printf("%s: %d of %d uploads wrong, %d blocks (%d with what was there before); "
         "written by the CPU: %s; %s\n", label, bad_rounds, ROUNDS, bad_blocks, old_blocks, copy,
         glGetString(GL_RENDERER));
  return 0;
}
