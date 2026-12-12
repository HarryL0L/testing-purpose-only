/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Pixel transfer helpers: layout computation and format/type conversion. */
#pragma once

#include "gl4a_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

struct gl4a_pixel_store {
    GLint row_length, image_height, skip_rows, skip_pixels, skip_images, alignment;
    bool swap_bytes, lsb_first;
};

/* Number of components of a pixel format (0 if invalid). */
int gl4a_format_components(GLenum format);
bool gl4a_format_is_integer(GLenum format);
bool gl4a_type_is_packed(GLenum type);
/* false if a pixel transfer with this format and type is GL_INVALID_OPERATION */
bool gl4a_pixel_combo_valid(GLenum format, GLenum type);
/* Bytes per pixel for a format/type pair (0 if the combination is invalid). */
int gl4a_pixel_bytes(GLenum format, GLenum type);
/* Size in bytes of one element of the type (packed types: whole pixel). */
int gl4a_type_bytes(GLenum type);

/* Computes the memory layout of a w*h*d image under pixel store state ps.
 * Returns the offset of the first pixel; strides are written to *row and *image.
 * *total receives the number of bytes from the start that the image touches. */
size_t gl4a_image_layout(const struct gl4a_pixel_store *ps, GLenum format, GLenum type, int w,
                         int h, int d, size_t *row, size_t *image, size_t *total);

/* A tightly described image in memory. */
struct gl4a_image {
    void *data;
    GLenum format, type;
    size_t row_stride, image_stride;
    bool swap_bytes;
};

/* Converts a w*h*d region between formats/types. Integer formats convert through
 * 64-bit integers, everything else through floats. Returns false if unsupported. */
bool gl4a_convert_image(const struct gl4a_image *src, struct gl4a_image *dst, int w, int h,
                        int d);

/* Half-float helpers. */
uint16_t gl4a_float_to_half(float f);
float gl4a_half_to_float(uint16_t h);

#ifdef __cplusplus
}
#endif
