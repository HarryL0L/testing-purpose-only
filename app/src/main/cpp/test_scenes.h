/* GL4ALL smoke-test scenes for the :game process. */
#ifndef TEST_SCENES_H
#define TEST_SCENES_H

#include <stdbool.h>

struct scene {
    const char *name;
    /* context versions to try, best first; {0,0} ends the list */
    int versions[4][2];
    int flags; /* GL4ALL_CONTEXT_* */
    bool (*init)(char *err, int err_size);
    void (*draw)(int width, int height, float seconds);
    void (*fini)(void);
};

/* test: 0 = OpenGL core profile, 1 = compatibility profile */
const struct scene *scene_get(int test);

#endif
