/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Splits compute work groups larger than the driver supports (see coarsen.cpp). */
#pragma once

#include <string>

/* Rewrites a GLSL ES compute shader whose local size exceeds max_invocations or
 * max_size so that each invocation runs several logical invocations. Returns
 * false (with err) if the shader cannot be transformed; no-op if it fits. */
bool gl4a_coarsen_compute(std::string &essl, unsigned max_invocations, const unsigned max_size[3],
                          std::string &err);
