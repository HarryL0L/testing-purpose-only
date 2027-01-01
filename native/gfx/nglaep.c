// Does OpenGL ES here do what android.hardware.opengles.aep promises (the Android
// Extension Pack: among others geometry and tessellation shaders)? nzygote runs
// this before zygote, with the driver Android 17 then uses:
//
//   nglaep FILE      writes the feature's permissions file if so, else removes it
//
// The driver has to list GL_ANDROID_extension_pack_es31a, and a geometry and a
// tessellation shader have to draw right here. Built as nglwindow.c, without
// libmediandk; the log is /data/local/tmp/aep.log.
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define SIZE 64
#define PACK "GL_ANDROID_extension_pack_es31a"
#define HEAD "#version 310 es\n#extension " PACK " : require\nprecision highp float;\n"

static int Fail(const char* what) {
  printf("nglaep: %s failed, egl 0x%x gl 0x%x\n", what, eglGetError(), glGetError());
  return 1;
}

static int Add(GLuint p, GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[512] = "";
    glGetShaderInfoLog(s, sizeof(log), NULL, log);
    printf("shader 0x%x: %s\n", type, log);
  }
  glAttachShader(p, s);
  return ok;
}

// Both draw a rectangle over the left half, in a colour that its stage makes.
static int Draws(const char* what, GLuint p, GLenum mode, int count, int r, int g, int b) {
  GLint ok = 0;
  glLinkProgram(p);
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[512] = "";
    glGetProgramInfoLog(p, sizeof(log), NULL, log);
    printf("%s: doesn't link: %s\n", what, log);
    return 0;
  }
  static unsigned char px[SIZE * SIZE * 4];
  glUseProgram(p);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glDrawArrays(mode, 0, count);
  glReadPixels(0, 0, SIZE, SIZE, GL_RGBA, GL_UNSIGNED_BYTE, px);
  GLenum e = glGetError();
  int wrong = 0;
  for (int y = 0; y < SIZE; y++)
    for (int x = 0; x < SIZE; x++) {
      const unsigned char* q = px + (y * SIZE + x) * 4;
      int in = x < SIZE / 2;
      wrong += q[0] != (in ? r : 0) || q[1] != (in ? g : 0) || q[2] != (in ? b : 0);
    }
  printf("%s: %d of %d pixels wrong, gl 0x%x\n", what, wrong, SIZE * SIZE, e);
  return !wrong && !e;
}

static int Works(void) {
  EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(d, NULL, NULL)) return !Fail("eglInitialize");
  const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                       EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                       EGL_NONE};
  EGLConfig c;
  EGLint n = 0;
  if (!eglChooseConfig(d, ca, &c, 1, &n) || n < 1) return !Fail("eglChooseConfig");
  const EGLint xa[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
  EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, xa);
  const EGLint sa[] = {EGL_WIDTH, SIZE, EGL_HEIGHT, SIZE, EGL_NONE};
  EGLSurface s = eglCreatePbufferSurface(d, c, sa);
  if (!eglMakeCurrent(d, s, s, x)) return !Fail("eglMakeCurrent");
  printf("GL: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));

  // what the pack consists of, and whether each part is there
  static const char* const parts[] = {
      PACK, "GL_KHR_debug", "GL_KHR_texture_compression_astc_ldr", "GL_KHR_blend_equation_advanced",
      "GL_OES_sample_shading", "GL_OES_sample_variables", "GL_OES_shader_image_atomic",
      "GL_OES_shader_multisample_interpolation", "GL_OES_texture_stencil8",
      "GL_OES_texture_storage_multisample_2d_array", "GL_EXT_copy_image",
      "GL_EXT_draw_buffers_indexed", "GL_EXT_geometry_shader", "GL_EXT_gpu_shader5",
      "GL_EXT_primitive_bounding_box", "GL_EXT_shader_io_blocks", "GL_EXT_tessellation_shader",
      "GL_EXT_texture_border_clamp", "GL_EXT_texture_buffer", "GL_EXT_texture_cube_map_array",
      "GL_EXT_texture_sRGB_decode"};
  GLint count = 0;
  int missing = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &count);
  for (unsigned i = 0; i < sizeof(parts) / sizeof(*parts); i++) {
    int has = 0;
    for (GLint k = 0; k < count && !has; k++) {
      const char* e = (const char*)glGetStringi(GL_EXTENSIONS, (GLuint)k);
      has = e && !strcmp(e, parts[i]);
    }
    if (!has) missing++, printf("not there: %s\n", parts[i]);
  }
  if (missing) return 0;

  glViewport(0, 0, SIZE, SIZE);
  const char* fs = HEAD "in vec3 c;out vec4 o;void main(){o=vec4(c,1);}";
  GLuint p = glCreateProgram();
  int ok = Add(p, GL_VERTEX_SHADER, HEAD "void main(){gl_Position=vec4(-1,-1,0,1);}") &
           Add(p, GL_GEOMETRY_SHADER,
               HEAD "layout(points)in;layout(triangle_strip,max_vertices=4)out;out vec3 c;"
               "void main(){for(int i=0;i<4;i++){c=vec3(0,1,0);gl_Position=gl_in[0].gl_Position"
               "+vec4(i&1,(i>>1)*2,0,0);EmitVertex();}EndPrimitive();}") &
           Add(p, GL_FRAGMENT_SHADER, fs);
  int geometry = ok && Draws("geometry shader", p, GL_POINTS, 1, 0, 255, 0);

  p = glCreateProgram();
  ok = Add(p, GL_VERTEX_SHADER, HEAD "void main(){gl_Position=vec4(gl_VertexID&1,gl_VertexID>>1,0,1);}") &
       Add(p, GL_TESS_CONTROL_SHADER,
           HEAD "layout(vertices=4)out;void main(){"
           "gl_out[gl_InvocationID].gl_Position=gl_in[gl_InvocationID].gl_Position;"
           "for(int i=0;i<4;i++)gl_TessLevelOuter[i]=5.0;"
           "gl_TessLevelInner[0]=gl_TessLevelInner[1]=5.0;}") &
       Add(p, GL_TESS_EVALUATION_SHADER,
           HEAD "layout(quads,equal_spacing)in;out vec3 c;void main(){c=vec3(0,0,1);"
           "vec2 v=mix(gl_in[0].gl_Position.xy,gl_in[3].gl_Position.xy,gl_TessCoord.xy);"
           "gl_Position=vec4(v.x-1.0,v.y*2.0-1.0,0,1);}") &
       Add(p, GL_FRAGMENT_SHADER, fs);
  glPatchParameteri(GL_PATCH_VERTICES, 4);
  return (ok && Draws("tessellation shader", p, GL_PATCHES, 4, 0, 0, 255)) & geometry;
}

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc < 2) return 2;
  unlink(argv[1]);  // also if the driver crashes below
  if (!Works()) {
    printf("the extension pack isn't all there: not listed\n");
    return 0;
  }
  FILE* f = fopen(argv[1], "w");
  if (!f) return 1;
  fputs("<permissions>\n    <feature name=\"android.hardware.opengles.aep\" />\n</permissions>\n", f);
  fclose(f);
  printf("the extension pack works: listed\n");
  return 0;
}
