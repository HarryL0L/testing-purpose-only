/* SPDX-License-Identifier: LGPL-3.0-or-later */
#pragma once

#include "gl4a_internal.h"

struct gl4a_presenter;

/* Starts an asynchronous presenter for an X drawable on the named display.
 * Returns NULL if async presentation is not possible (caller presents itself). */
struct gl4a_presenter *gl4a_presenter_create(const char *display_name, uint32_t drawable);
/* Queues the current contents of s (call with ctx current). With block=false
 * the frame is dropped instead of waiting when the presenter is behind.
 * Returns false if the frame could not be handled (e.g. the window is gone). */
bool gl4a_presenter_submit(struct gl4a_presenter *p, struct gl4a_context *ctx,
                           struct gl4a_surface *s, bool block);
/* Waits until every queued frame has been pushed to the X server. */
void gl4a_presenter_wait_idle(struct gl4a_presenter *p);
void gl4a_presenter_destroy(struct gl4a_presenter *p);
