// Does the OpenGL ES driver draw into a window right? nzygote runs this before
// SurfaceFlinger when the driver is Panfrost (the Log screen's switch): if it
// fails, the app goes back to ANGLE. Everything Android 17 draws goes this way:
// eglCreateWindowSurface on a buffer queue, eglSwapBuffers, the buffer and its
// fence to whoever shows it.
//
//   nglwindow        exit code 0: every pixel of every frame right
//
// Built as ngltest.c: clang, build.sh's headers, the NDK's EGL and GLES3 ones,
// and the image's libEGL, libGLESv2, libmediandk and libc.
//
// The window is an AImageReader's, an odd width so that a wrong stride shows.
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

// libmediandk (NdkImageReader.h, NdkImage.h)
typedef struct AImageReader AImageReader;
typedef struct AImage AImage;
int AImageReader_newWithUsage(int32_t w, int32_t h, int32_t format, uint64_t usage, int32_t max,
                              AImageReader** out);
int AImageReader_getWindow(AImageReader*, EGLNativeWindowType* out);
int AImageReader_acquireNextImage(AImageReader*, AImage** out);
int AImage_getPlaneData(const AImage*, int plane, uint8_t** data, int* len);
int AImage_getPlaneRowStride(const AImage*, int plane, int32_t* out);
void AImage_delete(AImage*);

#define W 1078
#define H 601
#define FRAMES 8
// CPU read often, GPU sampled, GPU colour output
#define USAGE (3ull | 1ull << 8 | 1ull << 9)

static int Fail(const char* what) {
  printf("nglwindow: %s failed, egl 0x%x\n", what, eglGetError());
  return 1;
}

static GLuint Shader(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  return s;
}

int main() {
  setvbuf(stdout, NULL, _IOLBF, 0);
  EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(d, NULL, NULL)) return Fail("eglInitialize");
  printf("EGL: %s, %s\n", eglQueryString(d, EGL_VENDOR), eglQueryString(d, EGL_VERSION));
  const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                       EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                       EGL_NONE};
  EGLConfig c;
  EGLint n = 0;
  if (!eglChooseConfig(d, ca, &c, 1, &n) || n < 1) return Fail("eglChooseConfig");
  const EGLint xa[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, xa);
  if (x == EGL_NO_CONTEXT) return Fail("eglCreateContext");

  AImageReader* reader;
  EGLNativeWindowType win;
  int r = AImageReader_newWithUsage(W, H, 1 /* RGBA_8888 */, USAGE, 3, &reader);
  if (r || AImageReader_getWindow(reader, &win)) {
    printf("nglwindow: no window (%d)\n", r);
    return 1;
  }
  EGLSurface s = eglCreateWindowSurface(d, c, win, NULL);
  if (s == EGL_NO_SURFACE) return Fail("eglCreateWindowSurface");
  if (!eglMakeCurrent(d, s, s, x)) return Fail("eglMakeCurrent");
  printf("GL: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

  GLuint p = glCreateProgram();
  glAttachShader(p, Shader(GL_VERTEX_SHADER,
      "#version 300 es\nvoid main(){vec2 v=vec2(gl_VertexID&1,gl_VertexID>>1);"
      "gl_Position=vec4(v*4.0-1.0,0,1);}"));
  glAttachShader(p, Shader(GL_FRAGMENT_SHADER,
      "#version 300 es\nprecision highp float;uniform int f;out vec4 o;void main(){"
      "ivec2 c=ivec2(gl_FragCoord.xy);o=vec4(vec3(c.x&255,c.y&255,f*30)/255.0,1);}"));
  glLinkProgram(p);
  glUseProgram(p);
  GLint frame = glGetUniformLocation(p, "f");
  glViewport(0, 0, W, H);

  int wrong_frames = 0;
  for (int f = 0; f < FRAMES; f++) {
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUniform1i(frame, f);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (glGetError()) return Fail("drawing");
    if (!eglSwapBuffers(d, s)) return Fail("eglSwapBuffers");
    AImage* image = NULL;
    // waits for the frame's fence
    for (int i = 0; i < 100 && AImageReader_acquireNextImage(reader, &image); i++) usleep(20000);
    uint8_t* data;
    int len;
    int32_t stride;
    if (!image || AImage_getPlaneData(image, 0, &data, &len) ||
        AImage_getPlaneRowStride(image, 0, &stride)) {
      printf("nglwindow: frame %d didn't arrive\n", f);
      return 1;
    }
    int wrong = 0;
    for (int y = 0; y < H; y++) {
      const uint8_t* q = data + (size_t)y * stride;
      for (int X = 0; X < W; X++, q += 4) {
        if (q[0] == (X & 255) && q[1] == ((H - 1 - y) & 255) && q[2] == f * 30 && q[3] == 255) continue;
        if (!wrong++)
          printf("frame %d: first wrong pixel %d,%d = %02x%02x%02x%02x\n", f, X, y, q[0], q[1], q[2], q[3]);
      }
    }
    if (wrong) printf("frame %d: %d pixels wrong (stride %d)\n", f, wrong, stride);
    wrong_frames += wrong != 0;
    AImage_delete(image);
  }
  printf("%d of %d frames wrong\n", wrong_frames, FRAMES);
  return wrong_frames != 0;
}
