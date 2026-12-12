# SPDX-License-Identifier: LGPL-3.0-or-later
"""PyOpenGL + freeglut 4.3 core smoke test (ctypes loading of libGL)."""
import os
import sys

if not os.environ.get("DISPLAY"):
    sys.exit(77)
try:
    from OpenGL import GL, GLUT
except ImportError:
    sys.exit(77)
GLUT.glutInit(sys.argv)
GLUT.glutInitContextVersion(4, 3)
GLUT.glutInitContextProfile(GLUT.GLUT_CORE_PROFILE)
GLUT.glutInitDisplayMode(GLUT.GLUT_RGBA | GLUT.GLUT_DOUBLE)
GLUT.glutInitWindowSize(64, 64)
GLUT.glutCreateWindow(b"pyopengl")
print("GL_VERSION:", GL.glGetString(GL.GL_VERSION).decode())
vs = GL.glCreateShader(GL.GL_VERTEX_SHADER)
GL.glShaderSource(vs, "#version 430 core\nvoid main(){ vec2 p[3]=vec2[](vec2(-1,-1),vec2(3,-1),vec2(-1,3)); gl_Position=vec4(p[gl_VertexID],0,1); }")
GL.glCompileShader(vs)
fs = GL.glCreateShader(GL.GL_FRAGMENT_SHADER)
GL.glShaderSource(fs, "#version 430 core\nlayout(location=0) out vec4 o; uniform vec4 c; void main(){ o=c; }")
GL.glCompileShader(fs)
p = GL.glCreateProgram(); GL.glAttachShader(p, vs); GL.glAttachShader(p, fs); GL.glLinkProgram(p)
assert GL.glGetProgramiv(p, GL.GL_LINK_STATUS), GL.glGetProgramInfoLog(p)
vao = GL.glGenVertexArrays(1); GL.glBindVertexArray(vao)
GL.glUseProgram(p); GL.glUniform4f(GL.glGetUniformLocation(p, "c"), 1.0, 0.5, 0.0, 1.0)
GL.glDrawArrays(GL.GL_TRIANGLES, 0, 3)
px = GL.glReadPixels(10, 10, 1, 1, GL.GL_RGBA, GL.GL_UNSIGNED_BYTE)
GLUT.glutSwapBuffers()
ok = list(px)[:3] == [255, 128, 0]
print("pixel", list(px), "pyopengl:", "OK" if ok else "FAILED")
sys.exit(0 if ok else 1)
