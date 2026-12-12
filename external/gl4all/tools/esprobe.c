/* SPDX-License-Identifier: LGPL-3.0-or-later */
// Probe the system ES driver: version, extensions, key limits.
#include <dlfcn.h>
#include <stdio.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#define L(h,n) n##_t n = (n##_t)dlsym(h,#n)
typedef EGLDisplay (*eglGetDisplay_t)(EGLNativeDisplayType);
typedef EGLBoolean (*eglInitialize_t)(EGLDisplay,EGLint*,EGLint*);
typedef EGLBoolean (*eglChooseConfig_t)(EGLDisplay,const EGLint*,EGLConfig*,EGLint,EGLint*);
typedef EGLBoolean (*eglBindAPI_t)(EGLenum);
typedef EGLContext (*eglCreateContext_t)(EGLDisplay,EGLConfig,EGLContext,const EGLint*);
typedef EGLSurface (*eglCreatePbufferSurface_t)(EGLDisplay,EGLConfig,const EGLint*);
typedef EGLBoolean (*eglMakeCurrent_t)(EGLDisplay,EGLSurface,EGLSurface,EGLContext);
typedef const char*(*eglQueryString_t)(EGLDisplay,EGLint);
typedef const GLubyte*(*glGetString_t)(GLenum);
typedef const GLubyte*(*glGetStringi_t)(GLenum,GLuint);
typedef void(*glGetIntegerv_t)(GLenum,GLint*);
int main(){
 void*e=dlopen("/system/lib64/libEGL.so",RTLD_NOW|RTLD_LOCAL); void*g=dlopen("/system/lib64/libGLESv3.so",RTLD_NOW|RTLD_LOCAL);
 L(e,eglGetDisplay);L(e,eglInitialize);L(e,eglChooseConfig);L(e,eglBindAPI);L(e,eglCreateContext);L(e,eglCreatePbufferSurface);L(e,eglMakeCurrent);L(e,eglQueryString);
 L(g,glGetString);L(g,glGetStringi);L(g,glGetIntegerv);
 EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY); EGLint ma,mi; eglInitialize(d,&ma,&mi);
 printf("EGL %d.%d %s\nEGL ext: %s\n",ma,mi,eglQueryString(d,EGL_VENDOR),eglQueryString(d,EGL_EXTENSIONS));
 EGLint a[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,24,EGL_STENCIL_SIZE,8,EGL_NONE};
 EGLConfig c; EGLint n; eglChooseConfig(d,a,&c,1,&n); eglBindAPI(EGL_OPENGL_ES_API);
 EGLint ca[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,2,EGL_NONE};
 EGLContext ctx=eglCreateContext(d,c,0,ca); EGLint pa[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
 EGLSurface s=eglCreatePbufferSurface(d,c,pa); printf("ctx %p surf %p mc %d\n",ctx,s,eglMakeCurrent(d,s,s,ctx));
 printf("%s | %s | %s | %s\n",glGetString(GL_VENDOR),glGetString(GL_RENDERER),glGetString(GL_VERSION),glGetString(GL_SHADING_LANGUAGE_VERSION));
 GLint ne; glGetIntegerv(GL_NUM_EXTENSIONS,&ne); for(int i=0;i<ne;i++) printf("%s\n",glGetStringi(GL_EXTENSIONS,i));
 GLenum lim[]={GL_MAX_TEXTURE_SIZE,GL_MAX_COLOR_ATTACHMENTS,GL_MAX_DRAW_BUFFERS,GL_MAX_VERTEX_ATTRIBS,GL_MAX_UNIFORM_BUFFER_BINDINGS,GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS,GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS,GL_MAX_IMAGE_UNITS,GL_MAX_SAMPLES,GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS,GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS,GL_MAX_TESS_GEN_LEVEL,GL_MAX_GEOMETRY_OUTPUT_VERTICES,0x825B};
 const char*ln[]={"TEX_SIZE","COLOR_ATT","DRAW_BUF","VATTRIBS","UBO_BIND","SSBO_BIND","COMB_TEX","IMG_UNITS","SAMPLES","VS_SSBO","CS_INV","TESS_LVL","GS_OUTV","VIEWPORTS"};
 for(int i=0;i<14;i++){GLint v=-1; glGetIntegerv(lim[i],&v); printf("%s=%d ",ln[i],v);} printf("\n");
}
