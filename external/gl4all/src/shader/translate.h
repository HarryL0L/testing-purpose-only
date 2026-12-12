/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Desktop GLSL -> GLSL ES translation (glslang -> SPIR-V -> SPIRV-Cross). */
#pragma once

#include "gl4a_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GL4A_MAX_STAGES 6

/* Applies source-level fixups (legacy #version handling) to the concatenated
 * shader strings. Returns a malloc'ed string. */
char *gl4a_glsl_prepare(GLenum stage, const char *const *strings, const GLint *lengths,
                        int count);

/* Front-end check at glCompileShader time. Returns true on success; *log is a
 * malloc'ed info log (possibly empty). */
bool gl4a_glsl_compile_check(GLenum stage, const char *source, char **log);

struct gl4a_frag_binding {
    const char *name;
    int location;
    int index;
};

struct gl4a_link_stage {
    GLenum stage;
    const char *const *sources; /* prepared sources of the stage's shader objects */
    int count;
};

/* Program variants: alternative translations used for draw-time state ES lacks. */
enum {
    GL4A_VARIANT_DEPTH_CLAMP = 1 << 0,    /* clamp depth instead of near/far clipping */
    GL4A_VARIANT_LOGIC_OP = 1 << 1,       /* color logic op via framebuffer fetch */
    GL4A_VARIANT_FIRST_VERTEX_TRI = 1 << 2, /* first-vertex provoking, triangles */
    GL4A_VARIANT_FIRST_VERTEX_LINE = 1 << 3, /* first-vertex provoking, lines */
};

struct gl4a_link_request {
    struct gl4a_link_stage stages[GL4A_MAX_STAGES];
    int num_stages;
    const struct gl4a_frag_binding *frag_bindings;
    int num_frag_bindings;
    bool separable;
    unsigned variant; /* GL4A_VARIANT_* */
};

enum gl4a_uniform_kind { GL4A_UNI_FLOAT, GL4A_UNI_INT, GL4A_UNI_UINT, GL4A_UNI_BOOL };

/* Default values of uniforms declared with initializers (not allowed in ES). */
struct gl4a_uniform_init {
    char *name;
    enum gl4a_uniform_kind kind;
    int columns, rows; /* rows = vector size; columns > 1 for matrices */
    union { float f[16]; int32_t i[16]; uint32_t u[16]; } v;
};

/* A storage image accessed differently from its declaration (see spv_edit.h):
 * its image unit must be bound with format; with a sampler, reads fetch from
 * the image's texture bound to a reserved unit, at level lod.
 * format GL4A_FIXUP_SAMPLES / GL4A_FIXUP_LEVELS: image is a sampler whose
 * texture's sample / mipmap level count goes to the int uniform lod. */
#define GL4A_FIXUP_SAMPLES 0
#define GL4A_FIXUP_LEVELS 1
struct gl4a_image_fixup {
    char *image, *sampler, *lod;
    int binding; /* -1: read the image uniform's value */
    GLenum format;
    GLenum target; /* texture target of the sampler */
};

/* An array vertex input split for ES (gl4a_spv_split_input_arrays). */
struct gl4a_input_array {
    char *name;
    int count, slots;
    int location; /* first location chosen by the shader, else -1 */
};

struct gl4a_link_result {
    bool ok;
    char *log;
    int num_stages;
    GLenum stage[GL4A_MAX_STAGES];
    char *essl[GL4A_MAX_STAGES];
    struct gl4a_uniform_init *inits;
    int num_inits;
    bool uses_clip_emulation;
    bool uses_shader_blend;      /* dual-source blending emulated with framebuffer fetch */
    char *dual_source_names[2];  /* fragment outputs with index 0 and index 1 */
    struct gl4a_image_fixup *image_fixups;
    int num_image_fixups;
    struct gl4a_input_array *input_arrays;
    int num_input_arrays;
    unsigned input_locations_used; /* explicit locations of other vertex inputs */
    /* uniforms the driver sees as another type (bool in a block as unsigned, double as float):
     * lines of <name without array indices> <GL type>, NULL if none */
    char *bool_uniforms;
    /* images that share a declared unit and got a driver unit of their own (see
     * gl4a_spv_bind_images): lines of <name> <declared unit>, NULL if none */
    char *auto_images;
    /* transform feedback declared with xfb_* qualifiers in the last vertex processing
     * stage, NULL if none: lines
     * "v <buffer> <offset> <bytes> <has double> <GL type> <array size or 0> <name>
     * <name in program queries>"
     * in buffer, offset order, then "s <buffer> <stride>" for declared strides */
    char *xfb;
    /* the driver has no gl_PointSize outside vertex shaders: the last stage writes it
     * to the output gl4a_PointSize, which transform feedback captures for it */
    bool point_size_varying;
};

void gl4a_link_translate(const struct gl4a_link_request *req, struct gl4a_link_result *res);
void gl4a_link_result_free(struct gl4a_link_result *res);

/* Checks a GLSL ES shader with glslang (GL4ALL_VALIDATE_ESSL); used for GL4ALL's
 * internal shaders. Returns false only in strict mode when it is invalid. */
bool gl4a_validate_essl(GLenum stage, const char *source);

/* Debug helper: dump translated shaders when GL4ALL_DUMP_SHADERS is set. */
void gl4a_dump_shader(const char *what, GLenum stage, const char *text);

#ifdef __cplusplus
}
#endif
