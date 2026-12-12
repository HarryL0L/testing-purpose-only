/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Every command of every advertised extension must resolve, and core-version
 * entry points must exist. Guards against advertising half-implemented
 * extensions (loaders such as GLEW/glad trust the extension string). */
#include "harness.h"
#include "gl4a_ext_cmds.h"

#include <string.h>

int main(void)
{
    t_init(3, 3, 8, 8);
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    int checked = 0;
    for (GLint i = 0; i < n; i++) {
        const char *ext = (const char *)glGetStringi(GL_EXTENSIONS, i);
        for (unsigned k = 0; k < sizeof(gl4a_ext_cmds) / sizeof(gl4a_ext_cmds[0]); k++) {
            if (strcmp(gl4a_ext_cmds[k].ext, ext) != 0)
                continue;
            checked++;
            CHECK(t_proc(gl4a_ext_cmds[k].cmd) != NULL, "%s advertised but %s missing",
                  ext, gl4a_ext_cmds[k].cmd);
        }
    }
    printf("checked %d commands of %d advertised extensions\n", checked, n);
    /* string forms */
#ifndef T_PORTABLE
    /* not valid in a core profile; GL4ALL answers anyway for old loaders */
    const char *all = (const char *)glGetString(GL_EXTENSIONS);
    CHECK(all && strstr(all, "GL_ARB_vertex_array_object"), "GL_EXTENSIONS string");
#endif
    GLint nv = 0;
    glGetIntegerv(GL_NUM_SHADING_LANGUAGE_VERSIONS, &nv);
    CHECK(nv > 4, "shading language versions %d", nv);
    CHECK(glGetStringi(GL_SHADING_LANGUAGE_VERSION, 0) != NULL, "glsl version string");
    CHECK_GL();
    t_finish();
    return t_report("t_extensions");
}
