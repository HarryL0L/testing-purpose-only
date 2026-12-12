/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* SPIR-V rewrites applied before SPIRV-Cross generates GLSL ES. */
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

/* Lowers constructs GLSL ES cannot express:
 *  - rectangle samplers become 2D samplers with normalized coordinates;
 *  - 64-bit floats become 32-bit floats (precision loss, see docs).
 * Returns false (with err set) if the module uses something unsupported. */
bool gl4a_spv_lower(std::vector<uint32_t> &spirv, std::string &err);

/* GLSL rules glslang does not enforce on explicit block layouts: members may not
 * overlap or go backwards, and each starts at a multiple of its alignment. */
bool gl4a_spv_check_block_layouts(const std::vector<uint32_t> &spirv, std::string &err);

/* GLSL ES has no offset qualifier: inserts padding members into uniform (std140) and
 * storage (std430) block structs so that their explicit member offsets become the
 * natural ones. Leaves structs it cannot fix (array or matrix strides) alone. */
void gl4a_spv_pad_block_offsets(std::vector<uint32_t> &spirv);

/* ES gives each image one unit in the shader, but in GL several images can share a
 * declared unit (those without a binding all start on unit 0) until the application
 * sets them apart. The first image on a unit keeps it, the others get free ones, the
 * same in every stage: call first with assign = false on all stages to claim the
 * declared units, then with assign = true. */
struct SpvImageBindings {
    std::map<int, std::string> owner;
    std::map<std::string, std::pair<int, int>> assigned; /* name -> (unit, declared unit) */
};
void gl4a_spv_bind_images(std::vector<uint32_t> &spirv, SpvImageBindings &b, bool assign);

/* A variable (or block member) captured by transform feedback through xfb_* layout
 * qualifiers: name as glTransformFeedbackVaryings takes it, buffer, byte offset
 * size (doubles count 8 bytes; has_double marks them) and type. */
struct SpvXfbVar {
    std::string name;
    std::string app_name; /* in program queries: members of blocks without an instance
                           * name have no block prefix */
    uint32_t buffer, offset, bytes;
    bool has_double;
    /* type: kind 0 float, 1 int, 2 uint, 3 double, 4 bool; matrix columns (1 for
     * vectors), vector rows; array_size 0 if not an array */
    uint32_t kind, columns, rows, array_size;
};

/* GLSL ES has no xfb_* qualifiers: removes them, appending what they captured to
 * vars (in buffer, offset order) and the buffers' declared strides to strides. */
bool gl4a_spv_strip_xfb(std::vector<uint32_t> &spirv, std::vector<SpvXfbVar> &vars,
                        std::map<uint32_t, uint32_t> &strides);

/* An array vertex input split into count inputs gl4a_ia_<name>_<i>, each taking
 * slots locations. location: its first one if the shader chose it, else -1. */
struct SpvInputArray {
    std::string name;
    uint32_t count, slots;
    int location;
};

/* GLSL ES has no array vertex inputs: splits them into separate inputs copied to
 * a private array at the start of main(). Appends the arrays that were split and
 * returns in reserved the bit mask of other inputs' explicit locations. */
bool gl4a_spv_split_input_arrays(std::vector<uint32_t> &spirv, std::vector<SpvInputArray> &arrays,
                                 uint32_t &reserved, std::string &err);

/* Turns read-only shader storage blocks into usamplerBuffer uniforms named
 * gl4a_ssbo<binding> (RGBA32UI views of the bound buffer ranges) for stages
 * where the driver supports no storage blocks. Appends the bindings used. */
bool gl4a_spv_ssbo_to_texel_buffers(std::vector<uint32_t> &spirv, std::vector<int> &bindings,
                                    std::string &err);

struct SpvImageOptions {
    bool r16f_as_r32f; /* R16F textures are stored as R32F */
    bool r16f_as_rgba16f; /* ... or as RGBA16F */
    bool norm16;       /* 16-bit normalized textures are stored natively */
};

/* A storage image the shader now accesses differently: the image unit must be
 * bound with format (a spv::ImageFormat), and if sampler is set, its reads are
 * texel fetches through that sampler (bound to the image's texture), at the
 * level given by the lod uniform. kind: 0 float, 1 int, 2 uint. */
struct SpvImageFixup {
    std::string image, sampler, lod;
    int binding; /* -1 if not decorated */
    uint32_t format, dim, kind;
    bool arrayed, ms;
    int query = 0; /* 1/2: image names a sampler whose sample/level count lod receives */
};

/* Rewrites storage images whose format or access GLSL ES cannot express. */
bool gl4a_spv_lower_images(std::vector<uint32_t> &spirv, const SpvImageOptions &opt,
                           std::vector<SpvImageFixup> &fixups, std::string &err);

/* textureSamples() and textureQueryLevels() (no GLSL ES equivalents) read int
 * uniforms gl4a_samples_<sampler> / gl4a_levels_<sampler> instead; appends a
 * fixup with query set for each. */
bool gl4a_spv_lower_sample_queries(std::vector<uint32_t> &spirv,
                                   std::vector<SpvImageFixup> &fixups, std::string &err);
