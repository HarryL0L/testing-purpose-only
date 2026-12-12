/* SPDX-License-Identifier: LGPL-3.0-or-later */
#pragma once
typedef void (*gl4a_proc_fn)(void);
struct gl4a_proc {
    const char *name;
    gl4a_proc_fn fn;
};
extern const struct gl4a_proc gl4a_procs[];
extern const unsigned gl4a_num_procs;
