/* SPDX-License-Identifier: LGPL-3.0-or-later */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Decodes one 16-byte BC7 block into 16 RGBA8 texels (row-major 4x4). */
void gl4a_bc7_block(const uint8_t *block, uint8_t out[16][4]);
/* Decodes one 16-byte BC6H block into 16 RGBA half-float texels. */
void gl4a_bc6h_block(const uint8_t *block, bool is_signed, uint16_t out[16][4]);
