/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Minimal SPIR-V module editor used to lower desktop-only constructs. */
#include "spv_edit.h"

#define SPV_ENABLE_UTILITY_CODE
#include "spirv.hpp"

#include <algorithm>
#include <functional>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>

namespace {

struct Inst {
    spv::Op op;
    std::vector<uint32_t> ops; /* operands (everything after the first word) */
};

bool has_result_type(spv::Op op)
{
    bool has_result = false, has_type = false;
    spv::HasResultAndType(op, &has_result, &has_type);
    return has_type;
}

bool has_result(spv::Op op)
{
    bool has_result = false, has_type = false;
    spv::HasResultAndType(op, &has_result, &has_type);
    return has_result;
}

bool is_type_decl(spv::Op op)
{
    return op >= spv::OpTypeVoid && op <= spv::OpTypeForwardPointer;
}

class Module {
public:
    uint32_t header[5] = {};
    std::vector<Inst> insts;

    bool parse(const std::vector<uint32_t> &w)
    {
        if (w.size() < 5)
            return false;
        std::copy(w.begin(), w.begin() + 5, header);
        size_t i = 5;
        while (i < w.size()) {
            uint32_t n = w[i] >> 16;
            if (n == 0 || i + n > w.size())
                return false;
            Inst in;
            in.op = spv::Op(w[i] & 0xffff);
            in.ops.assign(w.begin() + i + 1, w.begin() + i + n);
            insts.push_back(std::move(in));
            i += n;
        }
        return true;
    }

    std::vector<uint32_t> serialize() const
    {
        std::vector<uint32_t> w(header, header + 5);
        for (const Inst &in : insts) {
            w.push_back(uint32_t(in.ops.size() + 1) << 16 | uint32_t(in.op));
            w.insert(w.end(), in.ops.begin(), in.ops.end());
        }
        return w;
    }

    uint32_t new_id() { return header[3]++; }

    size_t first_function() const
    {
        for (size_t i = 0; i < insts.size(); i++)
            if (insts[i].op == spv::OpFunction)
                return i;
        return insts.size();
    }

    /* Finds or appends a type/constant declaration matching (op, operands). */
    uint32_t get_decl(spv::Op op, std::vector<uint32_t> operands, bool result_typed = false)
    {
        for (const Inst &in : insts) {
            if (in.op != op)
                continue;
            if (result_typed) {
                /* operands[0] = result type, rest = values (result id excluded) */
                if (in.ops.size() == operands.size() + 1 && in.ops[0] == operands[0] &&
                    std::equal(operands.begin() + 1, operands.end(), in.ops.begin() + 2))
                    return in.ops[1];
            } else if (in.ops.size() == operands.size() + 1 &&
                       std::equal(operands.begin(), operands.end(), in.ops.begin() + 1)) {
                return in.ops[0];
            }
        }
        uint32_t id = new_id();
        Inst in;
        in.op = op;
        if (result_typed) {
            in.ops.push_back(operands[0]);
            in.ops.push_back(id);
            in.ops.insert(in.ops.end(), operands.begin() + 1, operands.end());
        } else {
            in.ops.push_back(id);
            in.ops.insert(in.ops.end(), operands.begin(), operands.end());
        }
        insts.insert(insts.begin() + first_function(), std::move(in));
        return id;
    }

    void add_capability(spv::Capability cap)
    {
        for (const Inst &in : insts)
            if (in.op == spv::OpCapability && in.ops[0] == uint32_t(cap))
                return;
        Inst in{ spv::OpCapability, { uint32_t(cap) } };
        insts.insert(insts.begin(), in);
    }

    void remove_capability(spv::Capability cap)
    {
        insts.erase(std::remove_if(insts.begin(), insts.end(),
                                   [&](const Inst &in) {
                                       return in.op == spv::OpCapability &&
                                              in.ops[0] == uint32_t(cap);
                                   }),
                    insts.end());
    }

    std::unordered_map<uint32_t, uint32_t> result_types() const
    {
        std::unordered_map<uint32_t, uint32_t> m;
        for (const Inst &in : insts)
            if (has_result_type(in.op) && in.ops.size() >= 2)
                m[in.ops[1]] = in.ops[0];
        return m;
    }

    const Inst *def(uint32_t id) const
    {
        for (const Inst &in : insts) {
            if (!has_result(in.op))
                continue;
            uint32_t rid = has_result_type(in.op) ? in.ops[1] : in.ops[0];
            if (rid == id)
                return &in;
        }
        return nullptr;
    }
};

/* ------------------------------------------------------------ rectangle textures */

bool is_sample_op(spv::Op op)
{
    switch (op) {
    case spv::OpImageSampleImplicitLod: case spv::OpImageSampleExplicitLod:
    case spv::OpImageSampleDrefImplicitLod: case spv::OpImageSampleDrefExplicitLod:
    case spv::OpImageSampleProjImplicitLod: case spv::OpImageSampleProjExplicitLod:
    case spv::OpImageSampleProjDrefImplicitLod: case spv::OpImageSampleProjDrefExplicitLod:
    case spv::OpImageGather: case spv::OpImageDrefGather:
        return true;
    default:
        return false;
    }
}

bool is_proj_op(spv::Op op)
{
    return op >= spv::OpImageSampleProjImplicitLod && op <= spv::OpImageSampleProjDrefExplicitLod;
}

bool has_dref(spv::Op op)
{
    return op == spv::OpImageSampleDrefImplicitLod || op == spv::OpImageSampleDrefExplicitLod ||
           op == spv::OpImageSampleProjDrefImplicitLod ||
           op == spv::OpImageSampleProjDrefExplicitLod || op == spv::OpImageDrefGather;
}

bool lower_rect(Module &m)
{
    std::set<uint32_t> rect_images;
    for (Inst &in : m.insts) {
        if (in.op == spv::OpTypeImage && in.ops[2] == spv::DimRect) {
            in.ops[2] = spv::Dim2D;
            rect_images.insert(in.ops[0]);
        }
    }
    if (rect_images.empty())
        return true;
    std::set<uint32_t> rect_sampled;
    for (Inst &in : m.insts)
        if (in.op == spv::OpTypeSampledImage && rect_images.count(in.ops[1]))
            rect_sampled.insert(in.ops[0]);
    m.remove_capability(spv::CapabilitySampledRect);
    m.remove_capability(spv::CapabilityImageRect);
    m.add_capability(spv::CapabilityImageQuery);

    uint32_t t_int = m.get_decl(spv::OpTypeInt, { 32, 1 });
    uint32_t t_float = m.get_decl(spv::OpTypeFloat, { 32 });
    uint32_t t_v2i = m.get_decl(spv::OpTypeVector, { t_int, 2 });
    uint32_t t_v2f = m.get_decl(spv::OpTypeVector, { t_float, 2 });
    uint32_t c_zero = m.get_decl(spv::OpConstant, { t_int, 0 }, true);
    auto types = m.result_types();

    std::vector<Inst> out;
    out.reserve(m.insts.size() + 16);
    for (Inst &in : m.insts) {
        if (in.op == spv::OpImageQuerySize && rect_images.count(types[in.ops[2]])) {
            /* textureSize(sampler2DRect) -> textureSize(sampler2D, 0) */
            in.op = spv::OpImageQuerySizeLod;
            in.ops.push_back(c_zero);
            out.push_back(in);
            continue;
        }
        if (!is_sample_op(in.op) || !rect_sampled.count(types[in.ops[2]])) {
            out.push_back(in);
            continue;
        }
        uint32_t sampled = in.ops[2], coord = in.ops[3];
        uint32_t img_type = 0;
        for (const Inst &t : m.insts)
            if (t.op == spv::OpTypeSampledImage && t.ops[0] == types[sampled])
                img_type = t.ops[1];
        uint32_t img = m.new_id(), size_i = m.new_id(), size_f = m.new_id();
        out.push_back({ spv::OpImage, { img_type, img, sampled } });
        out.push_back({ spv::OpImageQuerySizeLod, { t_v2i, size_i, img, c_zero } });
        out.push_back({ spv::OpConvertSToF, { t_v2f, size_f, size_i } });

        uint32_t coord_type = types[coord];
        uint32_t ncomp = 2;
        for (const Inst &t : m.insts)
            if (t.op == spv::OpTypeVector && t.ops[0] == coord_type)
                ncomp = t.ops[2];
        uint32_t new_coord = m.new_id();
        if (ncomp == 2) {
            out.push_back({ spv::OpFDiv, { t_v2f, new_coord, coord, size_f } });
        } else {
            /* Projective / layered coordinates: scale only .xy */
            uint32_t xy = m.new_id(), nxy = m.new_id();
            out.push_back({ spv::OpVectorShuffle, { t_v2f, xy, coord, coord, 0, 1 } });
            out.push_back({ spv::OpFDiv, { t_v2f, nxy, xy, size_f } });
            std::vector<uint32_t> sh = { coord_type, new_coord, nxy, coord, 0, 1 };
            for (uint32_t k = 2; k < ncomp; k++)
                sh.push_back(2 + k);
            out.push_back({ spv::OpVectorShuffle, sh });
        }
        in.ops[3] = new_coord;
        /* Image operands: scale explicit gradients. */
        size_t mask_pos = 4 + (has_dref(in.op) ? 1 : 0);
        if (in.ops.size() > mask_pos) {
            uint32_t mask = in.ops[mask_pos];
            size_t p = mask_pos + 1;
            if (mask & spv::ImageOperandsBiasMask) p++;
            if (mask & spv::ImageOperandsLodMask) p++;
            if ((mask & spv::ImageOperandsGradMask) && p + 1 < in.ops.size()) {
                for (int k = 0; k < 2; k++) {
                    uint32_t g = m.new_id();
                    out.push_back({ spv::OpFDiv, { t_v2f, g, in.ops[p + k], size_f } });
                    in.ops[p + k] = g;
                }
            }
        }
        (void)is_proj_op;
        out.push_back(in);
    }
    m.insts = std::move(out);
    return true;
}

/* ------------------------------------------------------------ doubles */

bool lower_doubles(Module &m, std::string &err)
{
    bool any = false;
    for (const Inst &in : m.insts)
        if (in.op == spv::OpTypeFloat && in.ops[1] == 64)
            any = true;
    if (!any)
        return true;
    for (const Inst &in : m.insts) {
        if (in.op == spv::OpExtInst && in.ops.size() >= 4 &&
            (in.ops[3] == 59 /* PackDouble2x32 */ || in.ops[3] == 60 /* UnpackDouble2x32 */)) {
            err = "packDouble2x32/unpackDouble2x32 are not supported";
            return false;
        }
    }
    std::set<uint32_t> f64_types;
    for (Inst &in : m.insts)
        if (in.op == spv::OpTypeFloat && in.ops[1] == 64) {
            in.ops[1] = 32;
            f64_types.insert(in.ops[0]);
        }
    /* Convert 64-bit constants (two literal words) to 32-bit floats. */
    for (Inst &in : m.insts) {
        if ((in.op == spv::OpConstant || in.op == spv::OpSpecConstant) &&
            f64_types.count(in.ops[0]) && in.ops.size() == 4) {
            uint64_t bits = uint64_t(in.ops[2]) | uint64_t(in.ops[3]) << 32;
            double d;
            memcpy(&d, &bits, 8);
            float f = float(d);
            uint32_t fw;
            memcpy(&fw, &f, 4);
            in.ops.resize(3);
            in.ops[2] = fw;
        }
    }
    m.remove_capability(spv::CapabilityFloat64);

    /* Deduplicate identical type declarations created by the width change. */
    std::map<uint32_t, uint32_t> remap;
    std::map<std::vector<uint32_t>, uint32_t> seen;
    auto map_id = [&](uint32_t id) {
        auto it = remap.find(id);
        return it == remap.end() ? id : it->second;
    };
    std::vector<Inst> out;
    for (Inst &in : m.insts) {
        if (is_type_decl(in.op) && in.op != spv::OpTypeStruct && in.op != spv::OpTypeForwardPointer) {
            for (size_t k = 1; k < in.ops.size(); k++)
                if (in.op != spv::OpTypeInt && in.op != spv::OpTypeFloat &&
                    in.op != spv::OpTypeImage)
                    in.ops[k] = map_id(in.ops[k]);
            if (in.op == spv::OpTypeImage)
                in.ops[1] = map_id(in.ops[1]);
            std::vector<uint32_t> key = { uint32_t(in.op) };
            key.insert(key.end(), in.ops.begin() + 1, in.ops.end());
            auto it = seen.find(key);
            if (it != seen.end() && in.op != spv::OpTypeArray && in.op != spv::OpTypeRuntimeArray &&
                in.op != spv::OpTypePointer) {
                remap[in.ops[0]] = it->second;
                continue;
            }
            seen[key] = in.ops[0];
        } else if (in.op == spv::OpTypeStruct) {
            for (size_t k = 1; k < in.ops.size(); k++)
                in.ops[k] = map_id(in.ops[k]);
        }
        out.push_back(in);
    }
    if (!remap.empty()) {
        for (Inst &in : out) {
            if (has_result_type(in.op))
                in.ops[0] = map_id(in.ops[0]);
            if (in.op == spv::OpFunction && in.ops.size() >= 4)
                in.ops[3] = map_id(in.ops[3]);
            if (in.op == spv::OpTypeFunction || in.op == spv::OpTypePointer)
                for (size_t k = 1; k < in.ops.size(); k++)
                    if (in.op == spv::OpTypeFunction || k == 2)
                        in.ops[k] = map_id(in.ops[k]);
        }
    }
    /* FConvert between now-identical widths becomes a copy. */
    for (Inst &in : out)
        if (in.op == spv::OpFConvert)
            in.op = spv::OpCopyObject;
    m.insts = std::move(out);
    return true;
}



/* ------------------------------------------------------------ draw parameters
 * gl_BaseVertex / gl_BaseInstance / gl_DrawID (ARB_shader_draw_parameters) do
 * not exist in GLSL ES: the built-in inputs become private variables named
 * gl4a_dp_*, which the translator initializes from GL4ALL's per-draw uniforms. */
bool lower_draw_parameters(Module &m)
{
    std::map<uint32_t, const char *> vars; /* variable id -> new name */
    for (const Inst &in : m.insts) {
        if (in.op != spv::OpDecorate || in.ops[1] != spv::DecorationBuiltIn)
            continue;
        switch (in.ops[2]) {
        case spv::BuiltInBaseVertex: vars[in.ops[0]] = "gl4a_dp_base_vertex"; break;
        case spv::BuiltInBaseInstance: vars[in.ops[0]] = "gl4a_dp_base_instance"; break;
        case spv::BuiltInDrawIndex: vars[in.ops[0]] = "gl4a_dp_draw_id"; break;
        default: break;
        }
    }
    if (vars.empty())
        return true;
    auto types = m.result_types();
    std::vector<Inst> out;
    for (Inst &in : m.insts) {
        if (in.op == spv::OpDecorate && vars.count(in.ops[0]))
            continue;
        if (in.op == spv::OpName && vars.count(in.ops[0]))
            continue;
        if (in.op == spv::OpCapability && in.ops[0] == spv::CapabilityDrawParameters)
            continue;
        if (in.op == spv::OpExtension) {
            const char *name = (const char *)in.ops.data();
            if (strcmp(name, "SPV_KHR_shader_draw_parameters") == 0)
                continue;
        }
        if (in.op == spv::OpEntryPoint) {
            Inst e{ in.op, {} };
            size_t i = 2;
            e.ops.assign(in.ops.begin(), in.ops.begin() + 2);
            while (i < in.ops.size()) {
                uint32_t w = in.ops[i++];
                e.ops.push_back(w);
                if (!(w & 0xff) || !(w & 0xff00) || !(w & 0xff0000) || !(w & 0xff000000u))
                    break;
            }
            for (; i < in.ops.size(); i++)
                if (!vars.count(in.ops[i]))
                    e.ops.push_back(in.ops[i]);
            out.push_back(e);
            continue;
        }
        out.push_back(in);
    }
    m.insts = std::move(out);
    for (auto &v : vars) {
        /* retype the variable as Private int */
        for (Inst &in : m.insts) {
            if (in.op != spv::OpVariable || in.ops[1] != v.first)
                continue;
            const Inst *ptr = m.def(in.ops[0]);
            uint32_t pointee = ptr ? ptr->ops[2] : 0;
            uint32_t pt = m.get_decl(spv::OpTypePointer, { spv::StorageClassPrivate, pointee });
            size_t vi = 0, pi = 0;
            for (size_t i = 0; i < m.insts.size(); i++) {
                Inst &in2 = m.insts[i];
                if (in2.op == spv::OpVariable && in2.ops[1] == v.first) {
                    in2.ops[0] = pt;
                    in2.ops[2] = spv::StorageClassPrivate;
                    vi = i;
                }
                if (in2.op == spv::OpTypePointer && in2.ops[0] == pt)
                    pi = i;
            }
            if (pi > vi) { /* types must be declared before use */
                Inst t = m.insts[pi];
                m.insts.erase(m.insts.begin() + pi);
                m.insts.insert(m.insts.begin() + vi, t);
            }
            break;
        }
        std::string name = v.second;
        Inst nm{ spv::OpName, { v.first } };
        std::vector<uint32_t> words((name.size() + 4) / 4, 0);
        memcpy(words.data(), name.c_str(), name.size());
        nm.ops.insert(nm.ops.end(), words.begin(), words.end());
        size_t at = 0;
        for (size_t i = 0; i < m.insts.size(); i++)
            if (m.insts[i].op == spv::OpName || m.insts[i].op == spv::OpSource ||
                m.insts[i].op == spv::OpSourceExtension || m.insts[i].op == spv::OpString ||
                m.insts[i].op == spv::OpExecutionMode || m.insts[i].op == spv::OpEntryPoint ||
                m.insts[i].op == spv::OpMemoryModel || m.insts[i].op == spv::OpExtInstImport ||
                m.insts[i].op == spv::OpExtension || m.insts[i].op == spv::OpCapability ||
                m.insts[i].op == spv::OpMemberName)
                at = i + 1;
        m.insts.insert(m.insts.begin() + at, nm);
    }
    (void)types;
    return true;
}

/* ------------------------------------------------------------ storage buffers -> texel buffers
 * Drivers often expose no shader storage blocks outside fragment/compute shaders.
 * Read-only blocks become usamplerBuffer uniforms (RGBA32UI views of the bound
 * buffer, set up by GL4ALL at draw time) and every load becomes texel fetches at
 * the byte offsets given by the block's explicit layout. std430/std140 alignment
 * keeps each vector inside one 16-byte texel. */

struct SsboChain {
    int ssbo;                     /* index into the block list */
    std::vector<uint32_t> idx;    /* access chain indices (ids) from the variable */
};

class SsboLowering {
public:
    SsboLowering(Module &m) : m(m) {}

    bool run(std::vector<int> &bindings, std::string &err)
    {
        index_module();
        find_blocks();
        if (blocks.empty())
            return true;
        for (const Block &b : blocks) {
            if (b.binding < 0) {
                err = "storage block without a binding in a stage without storage blocks";
                return false;
            }
        }
        m.add_capability(spv::CapabilitySampledBuffer);
        m.add_capability(spv::CapabilityImageQuery);
        t_uint = m.get_decl(spv::OpTypeInt, { 32, 0 });
        t_int = m.get_decl(spv::OpTypeInt, { 32, 1 });
        t_v4u = m.get_decl(spv::OpTypeVector, { t_uint, 4 });
        t_img = m.get_decl(spv::OpTypeImage, { t_uint, spv::DimBuffer, 0, 0, 0, 1,
                                                spv::ImageFormatUnknown });
        t_simg = m.get_decl(spv::OpTypeSampledImage, { t_img });
        uint32_t t_ptr = m.get_decl(spv::OpTypePointer, { spv::StorageClassUniformConstant, t_simg });
        for (Block &b : blocks) {
            b.tex = m.new_id();
            Inst var{ spv::OpVariable, { t_ptr, b.tex, spv::StorageClassUniformConstant } };
            m.insts.insert(m.insts.begin() + m.first_function(), var);
            std::string name = "gl4a_ssbo" + std::to_string(b.binding);
            Inst nm{ spv::OpName, { b.tex } };
            std::vector<uint32_t> words((name.size() + 4) / 4, 0);
            memcpy(words.data(), name.c_str(), name.size());
            nm.ops.insert(nm.ops.end(), words.begin(), words.end());
            m.insts.insert(m.insts.begin(), nm);
            /* OpName must precede annotations: move it after the last OpName/OpSource */
            bindings.push_back(b.binding);
        }
        sort_debug_names();
        index_module();

        std::set<uint32_t> removed;
        for (const Block &b : blocks)
            removed.insert(b.var);
        std::vector<Inst> out;
        out.reserve(m.insts.size() * 2);
        /* constants created while rewriting are appended to m.insts; walk a copy */
        const std::vector<Inst> src = m.insts;
        const uint32_t first_new_id = m.header[3];
        for (Inst in : src) {
            if ((in.op == spv::OpAccessChain || in.op == spv::OpInBoundsAccessChain) &&
                (chains.count(in.ops[2]) || is_block_var(in.ops[2]))) {
                SsboChain c = chain_of(in.ops[2]);
                c.idx.insert(c.idx.end(), in.ops.begin() + 3, in.ops.end());
                chains[in.ops[1]] = c;
                removed.insert(in.ops[1]);
                continue;
            }
            if (in.op == spv::OpLoad && (chains.count(in.ops[2]) || is_block_var(in.ops[2]))) {
                cur = &out;
                SsboChain c = chain_of(in.ops[2]);
                uint32_t img = load_image(c.ssbo);
                Offset off;
                Layout lay;
                uint32_t type = walk(c, off, lay);
                uint32_t v = load_value(img, type, off, lay);
                out.push_back({ spv::OpCopyObject, { in.ops[0], in.ops[1], v } });
                continue;
            }
            if (in.op == spv::OpArrayLength && (chains.count(in.ops[2]) || is_block_var(in.ops[2]))) {
                cur = &out;
                SsboChain c = chain_of(in.ops[2]);
                Offset off;
                Layout lay;
                uint32_t stype = walk(c, off, lay);
                uint32_t member = in.ops[3];
                uint32_t moff = member_deco(stype, member, spv::DecorationOffset);
                uint32_t arr = types[stype].ops[1 + member];
                uint32_t stride = deco(arr, spv::DecorationArrayStride);
                uint32_t img = load_image(c.ssbo);
                uint32_t sz = emit(spv::OpImageQuerySize, t_int, { img });
                uint32_t szu = emit(spv::OpBitcast, t_uint, { sz });
                uint32_t bytes = emit(spv::OpIMul, t_uint, { szu, cu(16) });
                uint32_t rest = emit(spv::OpISub, t_uint, { bytes, cu(off.konst * 4 + moff) });
                out.push_back({ spv::OpUDiv, { in.ops[0], in.ops[1], rest, cu(stride ? stride : 4) } });
                continue;
            }
            if (in.op == spv::OpVariable && removed.count(in.ops[1]))
                continue;
            if ((in.op == spv::OpDecorate || in.op == spv::OpName) && removed.count(in.ops[0]))
                continue;
            if (in.op == spv::OpEntryPoint) {
                /* drop the old variables from the interface list */
                Inst e{ in.op, {} };
                size_t i = 2;
                e.ops.assign(in.ops.begin(), in.ops.begin() + 2);
                while (i < in.ops.size()) { /* the name: a nul-terminated literal */
                    uint32_t w = in.ops[i++];
                    e.ops.push_back(w);
                    if (!(w & 0xff) || !(w & 0xff00) || !(w & 0xff0000) || !(w & 0xff000000u))
                        break;
                }
                for (; i < in.ops.size(); i++)
                    if (!removed.count(in.ops[i]))
                        e.ops.push_back(in.ops[i]);
                out.push_back(e);
                continue;
            }
            out.push_back(in);
        }
        /* any remaining use is a write, an atomic or a pointer escape */
        for (const Inst &in : out) {
            size_t first, last;
            if (in.op == spv::OpStore || in.op == spv::OpCopyMemory || in.op == spv::OpCopyMemorySized) {
                first = 0;
                last = in.op == spv::OpStore ? 1 : 2;
            } else if ((in.op >= spv::OpAtomicLoad && in.op <= spv::OpAtomicXor) ||
                       in.op == spv::OpPtrAccessChain || in.op == spv::OpCopyObject ||
                       in.op == spv::OpPhi || in.op == spv::OpSelect) {
                first = 2;
                last = in.ops.size();
            } else if (in.op == spv::OpFunctionCall) {
                first = 3;
                last = in.ops.size();
            } else {
                continue;
            }
            for (size_t i = first; i < last && i < in.ops.size(); i++) {
                if (removed.count(in.ops[i])) {
                    err = std::string("writes, atomics or pointer uses of storage blocks are not "
                                      "supported in this stage (") + spv::OpToString(in.op) + ")";
                    return false;
                }
            }
        }
        std::vector<Inst> decls;
        for (const Inst &in : m.insts)
            if ((in.op == spv::OpConstant || is_type_decl(in.op)) && has_result(in.op) &&
                (has_result_type(in.op) ? in.ops[1] : in.ops[0]) >= first_new_id)
                decls.push_back(in);
        size_t at = 0;
        while (at < out.size() && out[at].op != spv::OpFunction)
            at++;
        out.insert(out.begin() + at, decls.begin(), decls.end());
        m.insts = std::move(out);
        return true;
    }

private:
    struct Block {
        uint32_t var, type;
        int binding;
        uint32_t tex;
    };
    struct Offset {
        uint32_t konst = 0; /* in 32-bit words */
        uint32_t dyn = 0;   /* id of a uint word offset, 0 if none */
    };
    struct Layout {
        uint32_t matrix_stride = 16;
        bool row_major = false;
    };

    Module &m;
    std::vector<Block> blocks;
    std::unordered_map<uint32_t, Inst> types;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> decos;                 /* (id, deco) */
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, uint32_t> mdecos;    /* (type, member, deco) */
    std::set<std::pair<uint32_t, uint32_t>> flags;                           /* (id, deco) */
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, bool> mflags;
    std::unordered_map<uint32_t, uint32_t> constants; /* id -> value of 32-bit int constants */
    std::unordered_map<uint32_t, SsboChain> chains;
    std::vector<Inst> *cur = nullptr;
    uint32_t t_uint = 0, t_int = 0, t_v4u = 0, t_img = 0, t_simg = 0;

    void index_module()
    {
        types.clear();
        decos.clear();
        mdecos.clear();
        flags.clear();
        mflags.clear();
        constants.clear();
        for (const Inst &in : m.insts) {
            if (is_type_decl(in.op))
                types[in.ops[0]] = in;
            if (in.op == spv::OpDecorate) {
                flags.insert({ in.ops[0], in.ops[1] });
                if (in.ops.size() > 2)
                    decos[{ in.ops[0], in.ops[1] }] = in.ops[2];
            }
            if (in.op == spv::OpMemberDecorate) {
                mflags[{ in.ops[0], in.ops[1], in.ops[2] }] = true;
                if (in.ops.size() > 3)
                    mdecos[{ in.ops[0], in.ops[1], in.ops[2] }] = in.ops[3];
            }
            if (in.op == spv::OpConstant && in.ops.size() == 3)
                constants[in.ops[1]] = in.ops[2];
        }
    }

    void sort_debug_names()
    {
        /* keep the logical layout: OpName instructions belong to the debug section */
        std::vector<Inst> names, rest;
        size_t insert_at = 0;
        for (Inst &in : m.insts) {
            if (in.op == spv::OpName && in.ops.size() > 1 && blocks_tex(in.ops[0]))
                names.push_back(in);
            else
                rest.push_back(in);
        }
        for (size_t i = 0; i < rest.size(); i++)
            if (rest[i].op == spv::OpName || rest[i].op == spv::OpMemberName ||
                rest[i].op == spv::OpSource || rest[i].op == spv::OpSourceExtension ||
                rest[i].op == spv::OpString || rest[i].op == spv::OpExecutionMode ||
                rest[i].op == spv::OpEntryPoint || rest[i].op == spv::OpMemoryModel ||
                rest[i].op == spv::OpExtInstImport || rest[i].op == spv::OpExtension ||
                rest[i].op == spv::OpCapability || rest[i].op == spv::OpSourceContinued)
                insert_at = i + 1;
        rest.insert(rest.begin() + insert_at, names.begin(), names.end());
        m.insts = std::move(rest);
    }

    bool blocks_tex(uint32_t id) const
    {
        for (const Block &b : blocks)
            if (b.tex == id)
                return true;
        return false;
    }

    uint32_t deco(uint32_t id, spv::Decoration d) const
    {
        auto it = decos.find({ id, uint32_t(d) });
        return it == decos.end() ? 0 : it->second;
    }

    uint32_t member_deco(uint32_t type, uint32_t member, spv::Decoration d) const
    {
        auto it = mdecos.find({ type, member, uint32_t(d) });
        return it == mdecos.end() ? 0 : it->second;
    }

    bool member_flag(uint32_t type, uint32_t member, spv::Decoration d) const
    {
        return mflags.count({ type, member, uint32_t(d) }) != 0;
    }

    void find_blocks()
    {
        for (const Inst &in : m.insts) {
            if (in.op != spv::OpVariable)
                continue;
            auto pt = types.find(in.ops[0]);
            if (pt == types.end() || pt->second.op != spv::OpTypePointer)
                continue;
            uint32_t sc = pt->second.ops[1], pointee = pt->second.ops[2];
            bool ssbo = sc == spv::StorageClassStorageBuffer ||
                        (sc == spv::StorageClassUniform &&
                         flags.count({ pointee, uint32_t(spv::DecorationBufferBlock) }));
            if (!ssbo)
                continue;
            Block b;
            b.var = in.ops[1];
            b.type = pointee;
            auto bd = decos.find({ b.var, uint32_t(spv::DecorationBinding) });
            b.binding = bd == decos.end() ? 0 : (int)bd->second;
            b.tex = 0;
            blocks.push_back(b);
        }
    }

    bool is_block_var(uint32_t id) const
    {
        for (const Block &b : blocks)
            if (b.var == id)
                return true;
        return false;
    }

    SsboChain chain_of(uint32_t ptr)
    {
        auto it = chains.find(ptr);
        if (it != chains.end())
            return it->second;
        SsboChain c;
        for (size_t i = 0; i < blocks.size(); i++)
            if (blocks[i].var == ptr)
                c.ssbo = (int)i;
        return c;
    }

    uint32_t emit(spv::Op op, uint32_t type, std::vector<uint32_t> args)
    {
        uint32_t id = m.new_id();
        Inst in{ op, { type, id } };
        in.ops.insert(in.ops.end(), args.begin(), args.end());
        cur->push_back(std::move(in));
        return id;
    }

    uint32_t cu(uint32_t v) { return m.get_decl(spv::OpConstant, { t_uint, v }, true); }
    uint32_t ci(int32_t v) { return m.get_decl(spv::OpConstant, { t_int, uint32_t(v) }, true); }

    uint32_t load_image(int ssbo)
    {
        uint32_t si = emit(spv::OpLoad, t_simg, { blocks[ssbo].tex });
        return emit(spv::OpImage, t_img, { si });
    }

    /* Adds index * stride_words to the offset. */
    void add_index(Offset &off, uint32_t index, uint32_t stride_words)
    {
        auto k = constants.find(index);
        if (k != constants.end()) {
            off.konst += k->second * stride_words;
            return;
        }
        uint32_t idx = index;
        auto t = m.result_types();
        uint32_t ty = t[index];
        if (types.count(ty) && types[ty].op == spv::OpTypeInt && types[ty].ops[2] == 1)
            idx = emit(spv::OpBitcast, t_uint, { index });
        uint32_t scaled = stride_words == 1 ? idx : emit(spv::OpIMul, t_uint, { idx, cu(stride_words) });
        off.dyn = off.dyn ? emit(spv::OpIAdd, t_uint, { off.dyn, scaled }) : scaled;
    }

    /* Follows an access chain from the block type; returns the pointee type. */
    uint32_t walk(const SsboChain &c, Offset &off, Layout &lay)
    {
        uint32_t type = blocks[c.ssbo].type;
        for (uint32_t index : c.idx) {
            const Inst &t = types[type];
            switch (t.op) {
            case spv::OpTypeStruct: {
                uint32_t member = constants[index];
                off.konst += member_deco(type, member, spv::DecorationOffset) / 4;
                if (member_deco(type, member, spv::DecorationMatrixStride))
                    lay.matrix_stride = member_deco(type, member, spv::DecorationMatrixStride);
                lay.row_major = member_flag(type, member, spv::DecorationRowMajor);
                type = t.ops[1 + member];
                break;
            }
            case spv::OpTypeArray:
            case spv::OpTypeRuntimeArray:
                add_index(off, index, deco(type, spv::DecorationArrayStride) / 4);
                type = t.ops[1];
                break;
            case spv::OpTypeMatrix:
                add_index(off, index, lay.row_major ? 1 : lay.matrix_stride / 4);
                type = t.ops[1];
                break;
            case spv::OpTypeVector:
                add_index(off, index, lay.row_major ? lay.matrix_stride / 4 : 1);
                type = t.ops[1];
                break;
            default:
                break;
            }
        }
        return type;
    }

    uint32_t word_id(const Offset &off, uint32_t extra)
    {
        uint32_t k = cu(off.konst + extra);
        return off.dyn ? emit(spv::OpIAdd, t_uint, { off.dyn, k }) : k;
    }

    /* Fetches the texel holding word (off + extra); returns (texel, component id). */
    uint32_t fetch(uint32_t img, const Offset &off, uint32_t extra, uint32_t &comp, bool &comp_const,
                   uint32_t &comp_val)
    {
        uint32_t w = word_id(off, extra);
        if (!off.dyn) {
            uint32_t word = off.konst + extra;
            comp_const = true;
            comp_val = word & 3;
            comp = 0;
            uint32_t texel = ci(int32_t(word >> 2));
            return emit(spv::OpImageFetch, t_v4u, { img, texel });
        }
        comp_const = false;
        uint32_t texel_u = emit(spv::OpShiftRightLogical, t_uint, { w, cu(2) });
        uint32_t texel = emit(spv::OpBitcast, t_int, { texel_u });
        comp = emit(spv::OpBitwiseAnd, t_uint, { w, cu(3) });
        return emit(spv::OpImageFetch, t_v4u, { img, texel });
    }

    uint32_t extract(uint32_t texel, uint32_t comp, bool comp_const, uint32_t comp_val, uint32_t i)
    {
        if (comp_const)
            return emit(spv::OpCompositeExtract, t_uint, { texel, comp_val + i });
        uint32_t c = i ? emit(spv::OpIAdd, t_uint, { comp, cu(i) }) : comp;
        return emit(spv::OpVectorExtractDynamic, t_uint, { texel, c });
    }

    uint32_t to_type(uint32_t v, uint32_t type)
    {
        return type == t_uint ? v : emit(spv::OpBitcast, type, { v });
    }

    uint32_t load_value(uint32_t img, uint32_t type, const Offset &off, const Layout &lay)
    {
        const Inst &t = types[type];
        switch (t.op) {
        case spv::OpTypeInt:
        case spv::OpTypeFloat: {
            uint32_t comp, cv;
            bool cc;
            uint32_t texel = fetch(img, off, 0, comp, cc, cv);
            return to_type(extract(texel, comp, cc, cv, 0), type);
        }
        case spv::OpTypeVector: {
            uint32_t n = t.ops[2], scalar = t.ops[1];
            std::vector<uint32_t> parts;
            if (lay.row_major) {
                /* a matrix row: components one matrix stride apart */
                for (uint32_t i = 0; i < n; i++) {
                    Offset o = off;
                    o.konst += i * (lay.matrix_stride / 4);
                    Layout l;
                    parts.push_back(load_value(img, scalar, o, l));
                }
            } else {
                uint32_t comp, cv;
                bool cc;
                uint32_t texel = fetch(img, off, 0, comp, cc, cv);
                for (uint32_t i = 0; i < n; i++)
                    parts.push_back(to_type(extract(texel, comp, cc, cv, i), scalar));
            }
            std::vector<uint32_t> args = parts;
            return emit(spv::OpCompositeConstruct, type, args);
        }
        case spv::OpTypeMatrix: {
            uint32_t cols = t.ops[2], col_type = t.ops[1];
            uint32_t rows = types[col_type].ops[2], scalar = types[col_type].ops[1];
            std::vector<uint32_t> parts;
            for (uint32_t c = 0; c < cols; c++) {
                if (!lay.row_major) {
                    Offset o = off;
                    o.konst += c * (lay.matrix_stride / 4);
                    Layout l;
                    parts.push_back(load_value(img, col_type, o, l));
                } else {
                    std::vector<uint32_t> comps;
                    for (uint32_t r = 0; r < rows; r++) {
                        Offset o = off;
                        o.konst += r * (lay.matrix_stride / 4) + c;
                        Layout l;
                        comps.push_back(load_value(img, scalar, o, l));
                    }
                    parts.push_back(emit(spv::OpCompositeConstruct, col_type, comps));
                }
            }
            return emit(spv::OpCompositeConstruct, type, parts);
        }
        case spv::OpTypeArray: {
            uint32_t n = constants[t.ops[2]], elem = t.ops[1];
            uint32_t stride = deco(type, spv::DecorationArrayStride) / 4;
            std::vector<uint32_t> parts;
            for (uint32_t i = 0; i < n; i++) {
                Offset o = off;
                o.konst += i * stride;
                parts.push_back(load_value(img, elem, o, lay));
            }
            return emit(spv::OpCompositeConstruct, type, parts);
        }
        case spv::OpTypeStruct: {
            std::vector<uint32_t> parts;
            for (uint32_t i = 0; i + 1 < t.ops.size(); i++) {
                Offset o = off;
                o.konst += member_deco(type, i, spv::DecorationOffset) / 4;
                Layout l;
                if (member_deco(type, i, spv::DecorationMatrixStride))
                    l.matrix_stride = member_deco(type, i, spv::DecorationMatrixStride);
                l.row_major = member_flag(type, i, spv::DecorationRowMajor);
                parts.push_back(load_value(img, t.ops[1 + i], o, l));
            }
            return emit(spv::OpCompositeConstruct, type, parts);
        }
        default:
            return emit(spv::OpUndef, type, {});
        }
    }
};

/* ------------------------------------------------------------ storage images */

/* GLSL ES lacks most image formats and allows read-write access only for
 * r32f/r32i/r32ui. Images it cannot express are rewritten:
 *  - 32-bit formats (rg16f, r11f_g11f_b10f, rgb10_a2, rg16i/ui, read-write
 *    rgba8 family) become r32ui images over the same texture, with the texel
 *    packed/unpacked in the shader (texel size compatibility);
 *  - 64-bit two-channel formats (rg32*, and rg16 stored as rg32f) become
 *    rgba16ui images the same way;
 *  - formats GL4ALL stores wider (r16f and r16 as r32f, rgba16 as rgba32f)
 *    change their format qualifier;
 *  - read-write images of other formats become write-only, and their reads
 *    texel fetches through a sampler bound to the same texture. */
class ImageLowering {
public:
    ImageLowering(Module &m, const SpvImageOptions &opt) : m(m), opt(opt) {}

    bool run(std::vector<SpvImageFixup> &fixups, std::string &err)
    {
        index();
        find_images();
        bool any = false;
        for (Img &im : imgs)
            any = any || im.plan != NONE;
        if (!any)
            return true;
        for (const Inst &in : m.insts) {
            for (Img &im : imgs) {
                if (im.plan == NONE)
                    continue;
                bool bad = in.op == spv::OpImageTexelPointer && in.ops[2] == im.var;
                if (in.op == spv::OpFunctionCall)
                    for (size_t i = 3; i < in.ops.size(); i++)
                        bad = bad || in.ops[i] == im.var;
                if (in.op == spv::OpAccessChain && in.ops[2] == im.var)
                    bad = true;
                if (bad) {
                    err = "image '" + im.name + "' uses a format GLSL ES lacks and is passed to a "
                          "function, indexed or used atomically (unsupported)";
                    return false;
                }
            }
        }
        for (Img &im : imgs) {
            if (im.sampler_read && im.dim == spv::DimCube) {
                err = "read-write cube map image '" + im.name + "' with a format GLSL ES only "
                      "allows write-only (unsupported)";
                return false;
            }
        }
        setup_types();
        for (Img &im : imgs)
            if (im.plan != NONE)
                declare(im, fixups);
        const uint32_t first_new_id = m.header[3];
        const std::vector<Inst> src = m.insts;
        std::vector<Inst> out;
        out.reserve(src.size() + 64);
        cur = &out;
        for (Inst in : src) {
            if (in.op == spv::OpVariable) {
                if (Img *im = by_var(in.ops[1]))
                    in.ops[0] = im->new_ptr;
            } else if (in.op == spv::OpLoad) {
                if (Img *im = by_var(in.ops[2])) {
                    in.ops[0] = im->new_type;
                    loads[in.ops[1]] = im;
                }
            } else if (in.op == spv::OpImageRead && loads.count(in.ops[2])) {
                rewrite_read(*loads[in.ops[2]], in);
                continue;
            } else if (in.op == spv::OpImageWrite && loads.count(in.ops[0])) {
                rewrite_write(*loads[in.ops[0]], in);
                continue;
            } else if (in.op == spv::OpDecorate && in.ops[1] == spv::DecorationNonWritable) {
                Img *im = by_var(in.ops[0]);
                if (im && im->sampler_read)
                    continue; /* write-only now */
            }
            out.push_back(in);
        }
        std::vector<Inst> decls;
        std::set<uint32_t> present;
        for (const Inst &in : out)
            if (has_result(in.op))
                present.insert(has_result_type(in.op) ? in.ops[1] : in.ops[0]);
        for (const Inst &in : m.insts)
            if ((in.op == spv::OpConstant || in.op == spv::OpConstantComposite ||
                 is_type_decl(in.op)) &&
                has_result(in.op)) {
                uint32_t id = has_result_type(in.op) ? in.ops[1] : in.ops[0];
                if (id >= first_new_id && !present.count(id))
                    decls.push_back(in);
            }
        size_t at = 0;
        while (at < out.size() && out[at].op != spv::OpFunction)
            at++;
        out.insert(out.begin() + at, decls.begin(), decls.end());
        m.insts = std::move(out);
        return true;
    }

private:
    enum Plan { NONE, NATIVE, ALIAS32, ALIAS64 };
    enum Kind { KF, KI, KU }; /* sampled component kind */
    struct Img {
        uint32_t var = 0, type = 0;
        std::string name;
        int binding = -1;
        uint32_t fmt = 0, dim = 0, arrayed = 0, ms = 0;
        bool ro = false, wo = false;
        Kind kind = KF;
        Plan plan = NONE;
        uint32_t new_fmt = 0;
        bool sampler_read = false, clamp_unorm = false, clamp_snorm = false;
        bool unorm16 = false; /* rgba16/rg16 with native 16-bit normalized storage */
        uint32_t new_type = 0, new_ptr = 0;
        uint32_t samp_var = 0, samp_type = 0, samp_img = 0, samp_ct = 0, lod_var = 0;
    };

    Module &m;
    SpvImageOptions opt;
    std::vector<Img> imgs;
    std::unordered_map<uint32_t, Inst> types;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> decos;
    std::set<std::pair<uint32_t, uint32_t>> flags;
    std::unordered_map<uint32_t, std::string> names;
    std::unordered_map<uint32_t, Img *> loads;
    std::vector<Inst> *cur = nullptr;
    uint32_t glsl = 0;
    uint32_t t_f = 0, t_i = 0, t_u = 0, t_v2f = 0, t_v2u = 0, t_v4f = 0, t_v4i = 0, t_v4u = 0;
    uint32_t t_v3f = 0, t_ptr_i = 0;

    void index()
    {
        for (const Inst &in : m.insts) {
            if (is_type_decl(in.op))
                types[in.ops[0]] = in;
            else if (in.op == spv::OpDecorate) {
                flags.insert({ in.ops[0], in.ops[1] });
                if (in.ops.size() > 2)
                    decos[{ in.ops[0], in.ops[1] }] = in.ops[2];
            } else if (in.op == spv::OpName && in.ops.size() > 1) {
                names[in.ops[0]] = std::string((const char *)&in.ops[1]);
            } else if (in.op == spv::OpExtInstImport &&
                       std::string((const char *)&in.ops[1]) == "GLSL.std.450") {
                glsl = in.ops[0];
            }
        }
    }

    Img *by_var(uint32_t id)
    {
        for (Img &im : imgs)
            if (im.var == id && im.plan != NONE)
                return &im;
        return nullptr;
    }

    void find_images()
    {
        for (const Inst &in : m.insts) {
            if (in.op != spv::OpVariable || in.ops[2] != spv::StorageClassUniformConstant)
                continue;
            auto pt = types.find(in.ops[0]);
            if (pt == types.end() || pt->second.op != spv::OpTypePointer)
                continue;
            auto it = types.find(pt->second.ops[2]);
            if (it == types.end() || it->second.op != spv::OpTypeImage || it->second.ops[6] != 2)
                continue;
            const Inst &t = it->second;
            Img im;
            im.var = in.ops[1];
            im.type = t.ops[0];
            im.name = names.count(im.var) ? names[im.var] : "img" + std::to_string(im.var);
            auto b = decos.find({ im.var, uint32_t(spv::DecorationBinding) });
            im.binding = b == decos.end() ? -1 : (int)b->second;
            im.dim = t.ops[2];
            im.arrayed = t.ops[4];
            im.ms = t.ops[5];
            im.fmt = t.ops[7];
            im.ro = flags.count({ im.var, uint32_t(spv::DecorationNonWritable) }) != 0;
            im.wo = flags.count({ im.var, uint32_t(spv::DecorationNonReadable) }) != 0;
            const Inst &st = types[t.ops[1]];
            im.kind = st.op == spv::OpTypeFloat ? KF : st.ops[2] ? KI : KU;
            plan(im);
            imgs.push_back(im);
        }
    }

    static bool es_format(uint32_t f)
    {
        switch (f) {
        case spv::ImageFormatRgba32f: case spv::ImageFormatRgba16f: case spv::ImageFormatR32f:
        case spv::ImageFormatRgba8: case spv::ImageFormatRgba8Snorm:
        case spv::ImageFormatRgba32i: case spv::ImageFormatRgba16i: case spv::ImageFormatRgba8i:
        case spv::ImageFormatR32i: case spv::ImageFormatRgba32ui: case spv::ImageFormatRgba16ui:
        case spv::ImageFormatRgba8ui: case spv::ImageFormatR32ui:
            return true;
        }
        return false;
    }

    void plan(Img &im)
    {
        bool rw = !im.ro && !im.wo;
        switch (im.fmt) {
        case spv::ImageFormatR32f: case spv::ImageFormatR32i: case spv::ImageFormatR32ui:
            return;
        case spv::ImageFormatRgba32f: case spv::ImageFormatRgba16f: case spv::ImageFormatRgba32i:
        case spv::ImageFormatRgba16i: case spv::ImageFormatRgba32ui: case spv::ImageFormatRgba16ui:
            if (rw) {
                im.plan = NATIVE;
                im.new_fmt = im.fmt;
                im.sampler_read = true;
            }
            return;
        case spv::ImageFormatRgba8: case spv::ImageFormatRgba8Snorm: case spv::ImageFormatRgba8i:
        case spv::ImageFormatRgba8ui:
            if (rw)
                im.plan = ALIAS32;
            return;
        case spv::ImageFormatRg16f: case spv::ImageFormatR11fG11fB10f: case spv::ImageFormatRgb10A2:
        case spv::ImageFormatRgb10a2ui: case spv::ImageFormatRg16i: case spv::ImageFormatRg16ui:
            im.plan = ALIAS32;
            return;
        case spv::ImageFormatR16f:
            if (opt.r16f_as_r32f) {
                im.plan = NATIVE;
                im.new_fmt = spv::ImageFormatR32f;
            } else if (opt.r16f_as_rgba16f) {
                im.plan = NATIVE;
                im.new_fmt = spv::ImageFormatRgba16f;
                im.sampler_read = rw; /* GLSL ES: rgba16f images are read-only or write-only */
            }
            return;
        case spv::ImageFormatR16: case spv::ImageFormatR16Snorm:
            if (!opt.norm16) {
                im.plan = NATIVE;
                im.new_fmt = spv::ImageFormatR32f;
                im.clamp_unorm = im.fmt == spv::ImageFormatR16;
                im.clamp_snorm = !im.clamp_unorm;
            }
            return;
        case spv::ImageFormatRgba16: case spv::ImageFormatRgba16Snorm:
            if (opt.norm16) {
                im.plan = ALIAS64;
                im.unorm16 = true;
                im.sampler_read = rw;
            } else {
                im.plan = NATIVE;
                im.new_fmt = spv::ImageFormatRgba32f;
                im.clamp_unorm = im.fmt == spv::ImageFormatRgba16;
                im.clamp_snorm = !im.clamp_unorm;
                im.sampler_read = rw;
            }
            return;
        case spv::ImageFormatRg16: case spv::ImageFormatRg16Snorm:
            if (opt.norm16) {
                im.plan = ALIAS32;
                im.unorm16 = true;
            } else {
                im.plan = ALIAS64;
                im.clamp_unorm = im.fmt == spv::ImageFormatRg16;
                im.clamp_snorm = !im.clamp_unorm;
                im.sampler_read = rw;
            }
            return;
        case spv::ImageFormatRg32f: case spv::ImageFormatRg32i: case spv::ImageFormatRg32ui:
            im.plan = ALIAS64;
            im.sampler_read = rw;
            return;
        }
    }

    void setup_types()
    {
        if (!glsl) {
            glsl = m.new_id();
            Inst imp{ spv::OpExtInstImport, { glsl } };
            const char *n = "GLSL.std.450";
            std::vector<uint32_t> w(16 / 4, 0);
            memcpy(w.data(), n, strlen(n));
            imp.ops.insert(imp.ops.end(), w.begin(), w.end());
            size_t at = 0;
            while (at < m.insts.size() && m.insts[at].op != spv::OpMemoryModel)
                at++;
            m.insts.insert(m.insts.begin() + at, imp);
        }
        t_f = m.get_decl(spv::OpTypeFloat, { 32 });
        t_i = m.get_decl(spv::OpTypeInt, { 32, 1 });
        t_u = m.get_decl(spv::OpTypeInt, { 32, 0 });
        t_v2f = m.get_decl(spv::OpTypeVector, { t_f, 2 });
        t_v3f = m.get_decl(spv::OpTypeVector, { t_f, 3 });
        t_v4f = m.get_decl(spv::OpTypeVector, { t_f, 4 });
        t_v2u = m.get_decl(spv::OpTypeVector, { t_u, 2 });
        t_v4i = m.get_decl(spv::OpTypeVector, { t_i, 4 });
        t_v4u = m.get_decl(spv::OpTypeVector, { t_u, 4 });
        t_ptr_i = m.get_decl(spv::OpTypePointer, { spv::StorageClassUniformConstant, t_i });
    }

    void add_name(uint32_t id, const std::string &name)
    {
        Inst nm{ spv::OpName, { id } };
        std::vector<uint32_t> w(name.size() / 4 + 1, 0);
        memcpy(w.data(), name.c_str(), name.size());
        nm.ops.insert(nm.ops.end(), w.begin(), w.end());
        size_t at = 0;
        for (size_t i = 0; i < m.insts.size(); i++)
            if (m.insts[i].op == spv::OpName || m.insts[i].op == spv::OpSource ||
                m.insts[i].op == spv::OpSourceExtension || m.insts[i].op == spv::OpString ||
                m.insts[i].op == spv::OpExecutionMode || m.insts[i].op == spv::OpEntryPoint ||
                m.insts[i].op == spv::OpMemoryModel || m.insts[i].op == spv::OpExtInstImport ||
                m.insts[i].op == spv::OpExtension || m.insts[i].op == spv::OpCapability)
                at = i + 1;
        m.insts.insert(m.insts.begin() + at, nm);
    }

    uint32_t comp_type(Kind k) { return k == KF ? t_f : k == KI ? t_i : t_u; }

    void declare(Img &im, std::vector<SpvImageFixup> &fixups)
    {
        const Inst &t = types[im.type];
        uint32_t sampled = t.ops[1], fmt = im.new_fmt;
        if (im.plan == ALIAS32 || im.plan == ALIAS64) {
            sampled = t_u;
            fmt = im.plan == ALIAS32 ? spv::ImageFormatR32ui : spv::ImageFormatRgba16ui;
        }
        im.new_type = m.get_decl(spv::OpTypeImage, { sampled, im.dim, t.ops[3], im.arrayed, im.ms,
                                                     2, fmt });
        im.new_ptr = m.get_decl(spv::OpTypePointer, { spv::StorageClassUniformConstant, im.new_type });
        SpvImageFixup f;
        f.image = im.name;
        f.binding = im.binding;
        f.format = fmt;
        f.dim = im.dim;
        f.arrayed = im.arrayed != 0;
        f.ms = im.ms != 0;
        f.kind = im.kind;
        if (im.sampler_read) {
            if (!flags.count({ im.var, uint32_t(spv::DecorationNonReadable) })) {
                size_t at = 0;
                for (size_t i = 0; i < m.insts.size(); i++)
                    if (m.insts[i].op == spv::OpDecorate || m.insts[i].op == spv::OpMemberDecorate)
                        at = i + 1;
                m.insts.insert(m.insts.begin() + at,
                               Inst{ spv::OpDecorate, { im.var, spv::DecorationNonReadable } });
            }
            uint32_t ct = im.plan == NATIVE ? sampled : comp_type(im.kind);
            if (im.plan == ALIAS64)
                ct = im.kind == KF || im.unorm16 ? t_f : comp_type(im.kind);
            im.samp_ct = ct;
            im.samp_img = m.get_decl(spv::OpTypeImage, { ct, im.dim, 0, im.arrayed, im.ms, 1,
                                                         spv::ImageFormatUnknown });
            im.samp_type = m.get_decl(spv::OpTypeSampledImage, { im.samp_img });
            uint32_t sp = m.get_decl(spv::OpTypePointer, { spv::StorageClassUniformConstant,
                                                           im.samp_type });
            im.samp_var = m.new_id();
            m.insts.insert(m.insts.begin() + m.first_function(),
                           Inst{ spv::OpVariable, { sp, im.samp_var, spv::StorageClassUniformConstant } });
            f.sampler = "gl4a_imgtex_" + im.name;
            add_name(im.samp_var, f.sampler);
            if (!im.ms && im.dim != spv::DimBuffer) {
                im.lod_var = m.new_id();
                m.insts.insert(m.insts.begin() + m.first_function(),
                               Inst{ spv::OpVariable, { t_ptr_i, im.lod_var, spv::StorageClassUniformConstant } });
                f.lod = "gl4a_imglod_" + im.name;
                add_name(im.lod_var, f.lod);
            }
        }
        fixups.push_back(f);
    }

    /* --- emission helpers --- */
    uint32_t emit(spv::Op op, uint32_t type, std::vector<uint32_t> args)
    {
        uint32_t id = m.new_id();
        Inst in{ op, { type, id } };
        in.ops.insert(in.ops.end(), args.begin(), args.end());
        cur->push_back(std::move(in));
        return id;
    }
    uint32_t ext(uint32_t type, uint32_t inst, std::vector<uint32_t> args)
    {
        args.insert(args.begin(), { glsl, inst });
        return emit(spv::OpExtInst, type, args);
    }
    uint32_t cu(uint32_t v) { return m.get_decl(spv::OpConstant, { t_u, v }, true); }
    uint32_t ci(int32_t v) { return m.get_decl(spv::OpConstant, { t_i, uint32_t(v) }, true); }
    uint32_t cf(float v)
    {
        uint32_t w;
        memcpy(&w, &v, 4);
        return m.get_decl(spv::OpConstant, { t_f, w }, true);
    }
    uint32_t vec(uint32_t type, std::vector<uint32_t> c)
    {
        c.insert(c.begin(), type);
        return m.get_decl(spv::OpConstantComposite, c, true);
    }
    uint32_t x(uint32_t type, uint32_t v, uint32_t i) { return emit(spv::OpCompositeExtract, type, { v, i }); }
    uint32_t shr(uint32_t v, uint32_t n) { return n ? emit(spv::OpShiftRightLogical, t_u, { v, cu(n) }) : v; }
    uint32_t shl(uint32_t v, uint32_t n) { return n ? emit(spv::OpShiftLeftLogical, t_u, { v, cu(n) }) : v; }
    uint32_t band(uint32_t v, uint32_t mask) { return emit(spv::OpBitwiseAnd, t_u, { v, cu(mask) }); }
    uint32_t bor(uint32_t a, uint32_t b) { return emit(spv::OpBitwiseOr, t_u, { a, b }); }
    uint32_t ufield(uint32_t v, uint32_t off, uint32_t bits)
    {
        return emit(spv::OpBitFieldUExtract, t_u, { v, cu(off), cu(bits) });
    }
    uint32_t sfield(uint32_t v, uint32_t off, uint32_t bits)
    {
        uint32_t s = emit(spv::OpBitcast, t_i, { v });
        return emit(spv::OpBitFieldSExtract, t_i, { s, cu(off), cu(bits) });
    }
    /* builds a 4-vector of the requested kind from 4 scalar ids of that kind */
    uint32_t v4(Kind k, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
    {
        return emit(spv::OpCompositeConstruct, k == KF ? t_v4f : k == KI ? t_v4i : t_v4u, { a, b, c, d });
    }
    uint32_t one(Kind k) { return k == KF ? cf(1.0f) : k == KI ? ci(1) : cu(1); }
    uint32_t zero(Kind k) { return k == KF ? cf(0.0f) : k == KI ? ci(0) : cu(0); }
    /* converts texel components to uint bit patterns of the given kind */
    uint32_t as_uint(Kind k, uint32_t v) { return k == KU ? v : emit(spv::OpBitcast, t_u, { v }); }
    uint32_t clampv(uint32_t v4val, float lo, float hi)
    {
        return ext(t_v4f, 43 /* FClamp */, { v4val, vec(t_v4f, { cf(lo), cf(lo), cf(lo), cf(lo) }),
                                             vec(t_v4f, { cf(hi), cf(hi), cf(hi), cf(hi) }) });
    }

    /* Unpacks a 32-bit alias texel u into the 4-vector the original format reads as. */
    uint32_t unpack32(const Img &im, uint32_t u)
    {
        switch (im.fmt) {
        case spv::ImageFormatRg16f: {
            uint32_t h = ext(t_v2f, 62 /* UnpackHalf2x16 */, { u });
            return v4(KF, x(t_f, h, 0), x(t_f, h, 1), cf(0), cf(1));
        }
        case spv::ImageFormatR11fG11fB10f: {
            uint32_t rg = bor(shl(band(u, 0x7FF), 4), shl(ufield(u, 11, 11), 20));
            uint32_t h = ext(t_v2f, 62, { rg });
            uint32_t b = ext(t_v2f, 62, { shl(shr(u, 22), 5) });
            return v4(KF, x(t_f, h, 0), x(t_f, h, 1), x(t_f, b, 0), cf(1));
        }
        case spv::ImageFormatRgb10A2: {
            uint32_t q = emit(spv::OpCompositeConstruct, t_v4u,
                              { band(u, 1023), ufield(u, 10, 10), ufield(u, 20, 10), shr(u, 30) });
            uint32_t f = emit(spv::OpConvertUToF, t_v4f, { q });
            return emit(spv::OpFMul, t_v4f, { f, vec(t_v4f, { cf(1 / 1023.f), cf(1 / 1023.f),
                                                              cf(1 / 1023.f), cf(1 / 3.f) }) });
        }
        case spv::ImageFormatRgb10a2ui:
            return v4(KU, band(u, 1023), ufield(u, 10, 10), ufield(u, 20, 10), shr(u, 30));
        case spv::ImageFormatRg16ui:
            return v4(KU, band(u, 0xFFFF), shr(u, 16), cu(0), cu(1));
        case spv::ImageFormatRg16i:
            return v4(KI, sfield(u, 0, 16), sfield(u, 16, 16), ci(0), ci(1));
        case spv::ImageFormatRgba8:
            return ext(t_v4f, 64 /* UnpackUnorm4x8 */, { u });
        case spv::ImageFormatRgba8Snorm:
            return ext(t_v4f, 63 /* UnpackSnorm4x8 */, { u });
        case spv::ImageFormatRgba8ui:
            return v4(KU, band(u, 255), ufield(u, 8, 8), ufield(u, 16, 8), shr(u, 24));
        case spv::ImageFormatRgba8i:
            return v4(KI, sfield(u, 0, 8), sfield(u, 8, 8), sfield(u, 16, 8), sfield(u, 24, 8));
        case spv::ImageFormatRg16: case spv::ImageFormatRg16Snorm: { /* native 16-bit storage */
            uint32_t h = ext(t_v2f, im.fmt == spv::ImageFormatRg16 ? 61 : 60 /* Unpack[US]norm2x16 */,
                             { u });
            return v4(KF, x(t_f, h, 0), x(t_f, h, 1), cf(0), cf(1));
        }
        }
        return u;
    }

    uint32_t pack32(const Img &im, uint32_t t)
    {
        switch (im.fmt) {
        case spv::ImageFormatRg16f: {
            uint32_t xy = emit(spv::OpVectorShuffle, t_v2f, { t, t, 0, 1 });
            return ext(t_u, 58 /* PackHalf2x16 */, { xy });
        }
        case spv::ImageFormatR11fG11fB10f: {
            /* unsigned 11/11/10-bit floats share the half exponent: drop the sign
             * and the low mantissa bits (rounding toward zero) */
            uint32_t p = ext(t_v4f, 40 /* FMax */, { t, vec(t_v4f, { cf(0), cf(0), cf(0), cf(0) }) });
            uint32_t rg = ext(t_u, 58, { emit(spv::OpVectorShuffle, t_v2f, { p, p, 0, 1 }) });
            uint32_t bz = emit(spv::OpCompositeConstruct, t_v2f, { x(t_f, p, 2), cf(0) });
            uint32_t b = ext(t_u, 58, { bz });
            uint32_t r = shr(band(rg, 0x7FFF), 4);
            uint32_t g = shr(band(shr(rg, 16), 0x7FFF), 4);
            uint32_t bb = shr(band(b, 0x7FFF), 5);
            return bor(bor(r, shl(g, 11)), shl(bb, 22));
        }
        case spv::ImageFormatRgb10A2: {
            uint32_t c = clampv(t, 0, 1);
            uint32_t s = emit(spv::OpFMul, t_v4f, { c, vec(t_v4f, { cf(1023), cf(1023), cf(1023), cf(3) }) });
            uint32_t q = emit(spv::OpConvertFToU, t_v4u, { ext(t_v4f, 1 /* Round */, { s }) });
            return bor(bor(x(t_u, q, 0), shl(x(t_u, q, 1), 10)),
                       bor(shl(x(t_u, q, 2), 20), shl(x(t_u, q, 3), 30)));
        }
        case spv::ImageFormatRgb10a2ui: {
            return bor(bor(band(x(t_u, t, 0), 1023), shl(band(x(t_u, t, 1), 1023), 10)),
                       bor(shl(band(x(t_u, t, 2), 1023), 20), shl(x(t_u, t, 3), 30)));
        }
        case spv::ImageFormatRg16ui: case spv::ImageFormatRg16i: {
            Kind k = im.fmt == spv::ImageFormatRg16i ? KI : KU;
            uint32_t ct = comp_type(k);
            uint32_t a = as_uint(k, x(ct, t, 0)), b = as_uint(k, x(ct, t, 1));
            return bor(band(a, 0xFFFF), shl(b, 16));
        }
        case spv::ImageFormatRgba8:
            return ext(t_u, 55 /* PackUnorm4x8 */, { t });
        case spv::ImageFormatRgba8Snorm:
            return ext(t_u, 54 /* PackSnorm4x8 */, { t });
        case spv::ImageFormatRgba8ui: case spv::ImageFormatRgba8i: {
            Kind k = im.fmt == spv::ImageFormatRgba8i ? KI : KU;
            uint32_t ct = comp_type(k), r = 0;
            for (uint32_t i = 0; i < 4; i++) {
                uint32_t c = shl(band(as_uint(k, x(ct, t, i)), 255), 8 * i);
                r = i ? bor(r, c) : c;
            }
            return r;
        }
        case spv::ImageFormatRg16: case spv::ImageFormatRg16Snorm: {
            uint32_t xy = emit(spv::OpVectorShuffle, t_v2f, { t, t, 0, 1 });
            return ext(t_u, im.fmt == spv::ImageFormatRg16 ? 57 : 56 /* Pack[US]norm2x16 */, { xy });
        }
        }
        return t;
    }

    /* 64-bit aliases: rgba16ui components hold 16-bit halves of two 32-bit
     * words (rg32*), or four 16-bit normalized values. */
    uint32_t unpack64(const Img &im, uint32_t q)
    {
        uint32_t c[4];
        for (uint32_t i = 0; i < 4; i++)
            c[i] = x(t_u, q, i);
        if (im.unorm16) {
            uint32_t f = emit(spv::OpConvertUToF, t_v4f, { q });
            if (im.fmt == spv::ImageFormatRgba16)
                return emit(spv::OpVectorTimesScalar, t_v4f, { f, cf(1 / 65535.f) });
            /* snorm: sign-extend each 16-bit value */
            uint32_t s[4];
            for (int i = 0; i < 4; i++)
                s[i] = emit(spv::OpConvertSToF, t_f, { sfield(c[i], 0, 16) });
            uint32_t v = v4(KF, s[0], s[1], s[2], s[3]);
            v = emit(spv::OpVectorTimesScalar, t_v4f, { v, cf(1 / 32767.f) });
            return ext(t_v4f, 40, { v, vec(t_v4f, { cf(-1), cf(-1), cf(-1), cf(-1) }) });
        }
        uint32_t w0 = bor(c[0], shl(c[1], 16)), w1 = bor(c[2], shl(c[3], 16));
        Kind k = im.kind;
        if (k == KU)
            return v4(KU, w0, w1, cu(0), cu(1));
        uint32_t ct = comp_type(k);
        return v4(k, emit(spv::OpBitcast, ct, { w0 }), emit(spv::OpBitcast, ct, { w1 }), zero(k), one(k));
    }

    uint32_t pack64(const Img &im, uint32_t t)
    {
        if (im.unorm16) {
            bool un = im.fmt == spv::ImageFormatRgba16;
            uint32_t c = clampv(t, un ? 0.f : -1.f, 1.f);
            uint32_t s = emit(spv::OpVectorTimesScalar, t_v4f, { c, cf(un ? 65535.f : 32767.f) });
            uint32_t r = ext(t_v4f, 1, { s });
            if (un)
                return emit(spv::OpConvertFToU, t_v4u, { r });
            uint32_t iv = emit(spv::OpConvertFToS, t_v4i, { r });
            uint32_t uv = emit(spv::OpBitcast, t_v4u, { iv });
            return emit(spv::OpBitwiseAnd, t_v4u, { uv, vec(t_v4u, { cu(0xFFFF), cu(0xFFFF), cu(0xFFFF), cu(0xFFFF) }) });
        }
        Kind k = im.kind;
        uint32_t ct = comp_type(k);
        uint32_t w0 = as_uint(k, x(ct, t, 0)), w1 = as_uint(k, x(ct, t, 1));
        return emit(spv::OpCompositeConstruct, t_v4u,
                    { band(w0, 0xFFFF), shr(w0, 16), band(w1, 0xFFFF), shr(w1, 16) });
    }

    void rewrite_read(Img &im, const Inst &in)
    {
        uint32_t rtype = in.ops[0], rid = in.ops[1], coord = in.ops[3];
        uint32_t v;
        if (im.sampler_read) {
            uint32_t si = emit(spv::OpLoad, im.samp_type, { im.samp_var });
            uint32_t ti = emit(spv::OpImage, im.samp_img, { si });
            std::vector<uint32_t> args{ ti, coord };
            if (im.ms) {
                args.insert(args.end(), in.ops.begin() + 4, in.ops.end()); /* Sample */
            } else if (im.lod_var) {
                uint32_t lod = emit(spv::OpLoad, t_i, { im.lod_var });
                args.push_back(spv::ImageOperandsLodMask);
                args.push_back(lod);
            }
            uint32_t ct = im.samp_ct;
            uint32_t ft = ct == t_f ? t_v4f : ct == t_i ? t_v4i : t_v4u;
            v = emit(spv::OpImageFetch, ft, args);
            if (ft != rtype)
                v = emit(spv::OpBitcast, rtype, { v });
        } else if (im.plan == NATIVE) {
            std::vector<uint32_t> args(in.ops.begin() + 2, in.ops.end());
            v = emit(spv::OpImageRead, rtype, args);
        } else {
            std::vector<uint32_t> args(in.ops.begin() + 2, in.ops.end());
            uint32_t q = emit(spv::OpImageRead, t_v4u, args);
            v = im.plan == ALIAS32 ? unpack32(im, x(t_u, q, 0)) : unpack64(im, q);
        }
        cur->push_back(Inst{ spv::OpCopyObject, { rtype, rid, v } });
    }

    void rewrite_write(Img &im, const Inst &in)
    {
        uint32_t img = in.ops[0], coord = in.ops[1], texel = in.ops[2];
        uint32_t v = texel;
        if (im.plan == NATIVE) {
            if (im.clamp_unorm || im.clamp_snorm)
                v = clampv(texel, im.clamp_unorm ? 0.f : -1.f, 1.f);
        } else if (im.plan == ALIAS32) {
            uint32_t t = texel;
            if (im.clamp_unorm || im.clamp_snorm)
                t = clampv(texel, im.clamp_unorm ? 0.f : -1.f, 1.f);
            uint32_t u = pack32(im, t);
            v = emit(spv::OpCompositeConstruct, t_v4u, { u, cu(0), cu(0), cu(0) });
        } else {
            uint32_t t = texel;
            if (im.clamp_unorm || im.clamp_snorm)
                t = clampv(texel, im.clamp_unorm ? 0.f : -1.f, 1.f);
            v = pack64(im, t);
        }
        Inst w{ spv::OpImageWrite, { img, coord, v } };
        w.ops.insert(w.ops.end(), in.ops.begin() + 3, in.ops.end());
        cur->push_back(w);
    }
};

/* GL_ARB_derivative_control: GLSL ES only has the implementation-chosen
 * derivatives, which every implementation computes at fine or coarse precision. */
bool lower_derivative_control(Module &m)
{
    bool any = false;
    for (Inst &in : m.insts) {
        switch (in.op) {
        case spv::OpDPdxFine: case spv::OpDPdxCoarse: in.op = spv::OpDPdx; any = true; break;
        case spv::OpDPdyFine: case spv::OpDPdyCoarse: in.op = spv::OpDPdy; any = true; break;
        case spv::OpFwidthFine: case spv::OpFwidthCoarse: in.op = spv::OpFwidth; any = true; break;
        default: break;
        }
    }
    if (any)
        m.remove_capability(spv::CapabilityDerivativeControl);
    return true;
}

std::string spv_name_string(const std::vector<uint32_t> &ops, size_t first)
{
    std::string s;
    for (size_t i = first; i < ops.size(); i++)
        for (int b = 0; b < 4; b++) {
            char c = char((ops[i] >> (8 * b)) & 0xff);
            if (!c)
                return s;
            s += c;
        }
    return s;
}

void insert_name(Module &m, uint32_t id, const std::string &name)
{
    Inst nm{ spv::OpName, { id } };
    std::vector<uint32_t> w(name.size() / 4 + 1, 0);
    memcpy(w.data(), name.c_str(), name.size());
    nm.ops.insert(nm.ops.end(), w.begin(), w.end());
    size_t at = 0;
    for (size_t i = 0; i < m.insts.size(); i++)
        if (m.insts[i].op == spv::OpName || m.insts[i].op == spv::OpSource ||
            m.insts[i].op == spv::OpSourceExtension || m.insts[i].op == spv::OpString ||
            m.insts[i].op == spv::OpExecutionMode || m.insts[i].op == spv::OpEntryPoint ||
            m.insts[i].op == spv::OpMemoryModel || m.insts[i].op == spv::OpExtInstImport ||
            m.insts[i].op == spv::OpExtension || m.insts[i].op == spv::OpCapability)
            at = i + 1;
    m.insts.insert(m.insts.begin() + at, nm);
}

} // namespace

bool gl4a_spv_lower_sample_queries(std::vector<uint32_t> &spirv,
                                   std::vector<SpvImageFixup> &fixups, std::string &err)
{
    Module m;
    if (!m.parse(spirv)) {
        err = "malformed SPIR-V";
        return false;
    }
    bool any = false;
    for (const Inst &in : m.insts)
        any = any || in.op == spv::OpImageQuerySamples || in.op == spv::OpImageQueryLevels;
    if (!any)
        return true;
    std::unordered_map<uint32_t, size_t> def;
    std::unordered_map<uint32_t, std::string> names;
    std::unordered_map<uint32_t, int> bindings;
    auto index_defs = [&]() {
        def.clear();
        for (size_t k = 0; k < m.insts.size(); k++)
            if (has_result(m.insts[k].op))
                def[has_result_type(m.insts[k].op) ? m.insts[k].ops[1] : m.insts[k].ops[0]] = k;
    };
    index_defs();
    for (const Inst &in : m.insts) {
        if (in.op == spv::OpName && in.ops.size() > 1)
            names[in.ops[0]] = spv_name_string(in.ops, 1);
        if (in.op == spv::OpDecorate && in.ops.size() > 2 && in.ops[1] == spv::DecorationBinding)
            bindings[in.ops[0]] = int(in.ops[2]);
    }
    uint32_t t_i = m.get_decl(spv::OpTypeInt, { 32, 1 });
    uint32_t t_ptr_i = m.get_decl(spv::OpTypePointer, { spv::StorageClassUniformConstant, t_i });
    std::map<std::pair<uint32_t, bool>, uint32_t> uniform_of; /* (sampler, levels?) -> uniform */
    for (size_t i = 0; i < m.insts.size(); i++) {
        spv::Op op = m.insts[i].op;
        if (op != spv::OpImageQuerySamples && op != spv::OpImageQueryLevels)
            continue;
        bool levels = op == spv::OpImageQueryLevels;
        /* textureSamples(s): OpImageQuerySamples(OpImage(OpLoad(variable))) */
        uint32_t img = m.insts[i].ops[2], var = 0;
        auto d = def.find(img);
        if (d != def.end() && m.insts[d->second].op == spv::OpImage)
            d = def.find(m.insts[d->second].ops[2]);
        if (d != def.end() && m.insts[d->second].op == spv::OpLoad) {
            auto v = def.find(m.insts[d->second].ops[2]);
            if (v != def.end() && m.insts[v->second].op == spv::OpVariable &&
                m.insts[v->second].ops[2] == spv::StorageClassUniformConstant)
                var = m.insts[v->second].ops[1];
        }
        if (!var || !names.count(var)) {
            err = std::string(levels ? "textureQueryLevels()" : "textureSamples()/imageSamples()") +
                  " is only supported on a sampler uniform named directly (not an array "
                  "element, function argument or image)";
            return false;
        }
        auto u = uniform_of.find({ var, levels });
        if (u == uniform_of.end()) {
            uint32_t uvar = m.new_id();
            Inst v{ spv::OpVariable, { t_ptr_i, uvar, spv::StorageClassUniformConstant } };
            m.insts.insert(m.insts.begin() + m.first_function(), v);
            std::string un = (levels ? "gl4a_levels_" : "gl4a_samples_") + names[var];
            insert_name(m, uvar, un);
            uniform_of[{ var, levels }] = uvar;
            SpvImageFixup f;
            f.image = names[var];
            f.lod = un;
            f.binding = bindings.count(var) ? bindings[var] : -1;
            f.format = 0;
            f.dim = spv::Dim2D;
            f.kind = 0;
            f.arrayed = false;
            f.ms = false;
            f.query = levels ? 2 : 1;
            /* the declared type gives the texture target to look the texture up on */
            index_defs();
            auto vt = def.find(m.insts[def[var]].ops[0]);
            if (vt != def.end() && m.insts[vt->second].op == spv::OpTypePointer) {
                auto st = def.find(m.insts[vt->second].ops[2]);
                if (st != def.end() && m.insts[st->second].op == spv::OpTypeSampledImage)
                    st = def.find(m.insts[st->second].ops[1]);
                if (st != def.end() && m.insts[st->second].op == spv::OpTypeImage) {
                    f.dim = m.insts[st->second].ops[2];
                    f.arrayed = m.insts[st->second].ops[4] != 0;
                    f.ms = m.insts[st->second].ops[5] != 0;
                }
            }
            fixups.push_back(f);
            i = 0; /* the insertions moved instructions */
            continue;
        }
        /* result = uniform < 0 ? textureSize(s).x : uniform (the uniform is never
         * negative): the size query keeps the sampler active, so its unit can still
         * be set and read */
        uint32_t rtype = m.insts[i].ops[0], rid = m.insts[i].ops[1];
        uint32_t dim = spv::Dim2D, arrayed = 0, ms = 0;
        auto it = def.find(img);
        if (it != def.end()) {
            auto ty = def.find(m.insts[it->second].ops[0]);
            if (ty != def.end() && m.insts[ty->second].op == spv::OpTypeImage) {
                dim = m.insts[ty->second].ops[2];
                arrayed = m.insts[ty->second].ops[4];
                ms = m.insts[ty->second].ops[5];
            }
        }
        uint32_t comps = (dim == spv::Dim1D || dim == spv::DimBuffer ? 1
                          : dim == spv::Dim3D ? 3 : 2) + (arrayed ? 1 : 0);
        uint32_t t_bool = m.get_decl(spv::OpTypeBool, {});
        uint32_t zero = m.get_decl(spv::OpConstant, { t_i, 0 }, true);
        uint32_t rzero = rtype == t_i ? zero : m.get_decl(spv::OpConstant, { rtype, 0 }, true);
        uint32_t t_size = comps == 1 ? t_i : m.get_decl(spv::OpTypeVector, { t_i, comps });
        index_defs();
        for (i = 0; i < m.insts.size(); i++)
            if (has_result_type(m.insts[i].op) && m.insts[i].ops[1] == rid)
                break;
        uint32_t ld = m.new_id(), sz = m.new_id(), x = comps == 1 ? sz : m.new_id(),
                 neg = m.new_id();
        std::vector<Inst> seq;
        seq.push_back(Inst{ spv::OpLoad, { rtype, ld, u->second } });
        if (ms || dim == spv::DimBuffer || dim == spv::DimRect)
            seq.push_back(Inst{ spv::OpImageQuerySize, { t_size, sz, img } });
        else
            seq.push_back(Inst{ spv::OpImageQuerySizeLod, { t_size, sz, img, zero } });
        if (comps > 1)
            seq.push_back(Inst{ spv::OpCompositeExtract, { t_i, x, sz, 0 } });
        seq.push_back(Inst{ spv::OpSLessThan, { t_bool, neg, ld, rzero } });
        seq.push_back(Inst{ spv::OpSelect, { rtype, rid, neg, x, ld } });
        m.insts.erase(m.insts.begin() + i);
        m.insts.insert(m.insts.begin() + i, seq.begin(), seq.end());
        i += seq.size() - 1;
        index_defs();
    }
    spirv = m.serialize();
    return true;
}

bool gl4a_spv_lower(std::vector<uint32_t> &spirv, std::string &err)
{
    Module m;
    if (!m.parse(spirv)) {
        err = "malformed SPIR-V";
        return false;
    }
    if (!lower_rect(m))
        return false;
    if (!lower_doubles(m, err))
        return false;
    if (!lower_draw_parameters(m))
        return false;
    lower_derivative_control(m);
    spirv = m.serialize();
    return true;
}

bool gl4a_spv_split_input_arrays(std::vector<uint32_t> &spirv, std::vector<SpvInputArray> &arrays,
                                 uint32_t &reserved, std::string &err)
{
    Module m;
    if (!m.parse(spirv)) {
        err = "malformed SPIR-V";
        return false;
    }
    uint32_t entry = 0;
    for (size_t i = 0; i < m.insts.size(); i++)
        if (m.insts[i].op == spv::OpEntryPoint && m.insts[i].ops[0] == spv::ExecutionModelVertex) {
            entry = m.insts[i].ops[1];
        }
    if (!entry)
        return true;

    std::map<uint32_t, std::pair<uint32_t, uint32_t>> pointers; /* id -> storage, pointee */
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> array_types; /* id -> element, length id */
    std::map<uint32_t, uint32_t> matrices, constants; /* id -> columns, id -> value */
    std::map<uint32_t, std::string> names;
    std::map<uint32_t, int> locations;
    std::set<uint32_t> builtins;
    for (const Inst &in : m.insts) {
        if (in.op == spv::OpTypePointer)
            pointers[in.ops[0]] = { in.ops[1], in.ops[2] };
        else if (in.op == spv::OpTypeArray)
            array_types[in.ops[0]] = { in.ops[1], in.ops[2] };
        else if (in.op == spv::OpTypeMatrix)
            matrices[in.ops[0]] = in.ops[2];
        else if (in.op == spv::OpConstant)
            constants[in.ops[1]] = in.ops[2];
        else if (in.op == spv::OpName)
            names[in.ops[0]] = spv_name_string(in.ops, 1);
        else if (in.op == spv::OpDecorate && in.ops[1] == spv::DecorationLocation)
            locations[in.ops[0]] = int(in.ops[2]);
        else if (in.op == spv::OpDecorate && in.ops[1] == spv::DecorationBuiltIn)
            builtins.insert(in.ops[0]);
    }

    struct Split {
        uint32_t var, array, element, count, slots;
        int location;
        std::vector<uint32_t> inputs;
    };
    std::vector<Split> splits;
    for (const Inst &in : m.insts) {
        if (in.op != spv::OpVariable || in.ops[2] != spv::StorageClassInput ||
            builtins.count(in.ops[1]))
            continue;
        uint32_t pointee = pointers[in.ops[0]].second;
        auto arr = array_types.find(pointee);
        if (arr == array_types.end()) {
            auto loc = locations.find(in.ops[1]);
            if (loc != locations.end() && loc->second < 32)
                reserved |= 1u << loc->second;
            continue;
        }
        uint32_t element = arr->second.first;
        uint32_t slots = matrices.count(element) ? matrices[element] : 1;
        auto loc = locations.find(in.ops[1]);
        splits.push_back({ in.ops[1], pointee, element, constants[arr->second.second], slots,
                           loc == locations.end() ? -1 : loc->second, {} });
    }
    if (splits.empty())
        return true;

    std::set<uint32_t> originals;
    for (Split &sp : splits)
        originals.insert(sp.var);

    /* the array moves to private memory, including pointers derived from it */
    std::set<uint32_t> derived = originals;
    std::map<uint32_t, uint32_t> chain_pointee; /* access chain -> pointee type */
    for (const Inst &in : m.insts)
        if ((in.op == spv::OpAccessChain || in.op == spv::OpInBoundsAccessChain) &&
            derived.count(in.ops[2])) {
            derived.insert(in.ops[1]);
            chain_pointee[in.ops[1]] = pointers[in.ops[0]].second;
        }
    std::map<uint32_t, uint32_t> chain_type;
    for (const auto &c : chain_pointee)
        chain_type[c.first] = m.get_decl(spv::OpTypePointer, { spv::StorageClassPrivate, c.second });
    for (Inst &in : m.insts)
        if ((in.op == spv::OpAccessChain || in.op == spv::OpInBoundsAccessChain) &&
            chain_type.count(in.ops[1]))
            in.ops[0] = chain_type[in.ops[1]];

    uint32_t uint_type = m.get_decl(spv::OpTypeInt, { 32, 0 });
    std::vector<Inst> variables, prolog;
    for (Split &sp : splits) {
        uint32_t input_ptr = m.get_decl(spv::OpTypePointer, { spv::StorageClassInput, sp.element });
        uint32_t element_ptr = m.get_decl(spv::OpTypePointer, { spv::StorageClassPrivate, sp.element });
        uint32_t array_ptr = m.get_decl(spv::OpTypePointer, { spv::StorageClassPrivate, sp.array });
        variables.push_back(Inst{ spv::OpVariable, { array_ptr, sp.var, spv::StorageClassPrivate } });
        for (uint32_t i = 0; i < sp.count; i++) {
            uint32_t input = m.new_id();
            sp.inputs.push_back(input);
            variables.push_back(Inst{ spv::OpVariable, { input_ptr, input, spv::StorageClassInput } });
            uint32_t index = m.get_decl(spv::OpConstant, { uint_type, i }, true);
            uint32_t value = m.new_id(), ptr = m.new_id();
            prolog.push_back(Inst{ spv::OpLoad, { sp.element, value, input } });
            prolog.push_back(Inst{ spv::OpAccessChain, { element_ptr, ptr, sp.var, index } });
            prolog.push_back(Inst{ spv::OpStore, { ptr, value } });
        }
    }

    /* drop the original declarations, their decorations and interface entries */
    m.insts.erase(std::remove_if(m.insts.begin(), m.insts.end(),
                                 [&](const Inst &in) {
                                     return (in.op == spv::OpVariable && originals.count(in.ops[1])) ||
                                            (in.op == spv::OpDecorate && originals.count(in.ops[0]));
                                 }),
                  m.insts.end());
    for (Inst &in : m.insts) {
        if (in.op != spv::OpEntryPoint || in.ops[1] != entry)
            continue;
        size_t tail = 2;
        while (tail < in.ops.size() && (in.ops[tail] >> 24) != 0)
            tail++;
        tail++; /* past the word holding the name's terminator */
        std::vector<uint32_t> ids(in.ops.begin() + tail, in.ops.end());
        in.ops.resize(tail);
        for (uint32_t id : ids)
            if (!originals.count(id))
                in.ops.push_back(id);
        for (const Split &sp : splits)
            in.ops.insert(in.ops.end(), sp.inputs.begin(), sp.inputs.end());
    }
    m.insts.insert(m.insts.begin() + m.first_function(), variables.begin(), variables.end());
    for (Split &sp : splits) {
        const std::string &name = names[sp.var];
        for (uint32_t i = 0; i < sp.count; i++) {
            insert_name(m, sp.inputs[i], "gl4a_ia_" + name + "_" + std::to_string(i));
            if (sp.location >= 0) {
                Inst d{ spv::OpDecorate, { sp.inputs[i], spv::DecorationLocation,
                                           uint32_t(sp.location) + i * sp.slots } };
                size_t at = 0;
                while (at < m.insts.size() && m.insts[at].op != spv::OpDecorate)
                    at++;
                m.insts.insert(m.insts.begin() + at, d);
            }
        }
        arrays.push_back({ name, sp.count, sp.slots, sp.location });
    }

    /* the copies go after the local variables of main()'s first block */
    for (size_t i = 0; i < m.insts.size(); i++) {
        if (m.insts[i].op != spv::OpFunction || m.insts[i].ops[1] != entry)
            continue;
        size_t at = i;
        while (m.insts[at].op != spv::OpLabel)
            at++;
        at++;
        while (m.insts[at].op == spv::OpVariable)
            at++;
        m.insts.insert(m.insts.begin() + at, prolog.begin(), prolog.end());
        break;
    }
    spirv = m.serialize();
    return true;
}

bool gl4a_spv_ssbo_to_texel_buffers(std::vector<uint32_t> &spirv, std::vector<int> &bindings,
                                    std::string &err)
{
    Module m;
    if (!m.parse(spirv)) {
        err = "malformed SPIR-V";
        return false;
    }
    SsboLowering l(m);
    if (!l.run(bindings, err))
        return false;
    spirv = m.serialize();
    return true;
}

namespace {
struct BlockLayout {
    Module &m;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> offset, matrix_stride;
    std::set<std::pair<uint32_t, uint32_t>> row_major;
    std::map<uint32_t, uint32_t> array_stride;

    explicit BlockLayout(Module &mod) : m(mod)
    {
        for (const Inst &in : m.insts) {
            if (in.op == spv::OpMemberDecorate && in.ops.size() > 3) {
                std::pair<uint32_t, uint32_t> key{ in.ops[0], in.ops[1] };
                if (in.ops[2] == spv::DecorationOffset)
                    offset[key] = in.ops[3];
                else if (in.ops[2] == spv::DecorationMatrixStride)
                    matrix_stride[key] = in.ops[3];
            } else if (in.op == spv::OpMemberDecorate && in.ops.size() > 2 &&
                       in.ops[2] == spv::DecorationRowMajor) {
                row_major.insert({ in.ops[0], in.ops[1] });
            } else if (in.op == spv::OpDecorate && in.ops.size() > 2 &&
                       in.ops[1] == spv::DecorationArrayStride) {
                array_stride[in.ops[0]] = in.ops[2];
            }
        }
    }

    uint32_t scalar_bytes(const Inst *t)
    {
        if (t->op == spv::OpTypeVector)
            t = m.def(t->ops[1]);
        return t && (t->op == spv::OpTypeInt || t->op == spv::OpTypeFloat) ? t->ops[1] / 8 : 4;
    }

    /* bytes the member occupies; 0 if unknown (runtime arrays) */
    uint32_t size(uint32_t type, uint32_t mstride, bool rm)
    {
        const Inst *t = m.def(type);
        if (!t)
            return 0;
        switch (t->op) {
        case spv::OpTypeBool: case spv::OpTypeInt: case spv::OpTypeFloat:
            return t->op == spv::OpTypeBool ? 4 : t->ops[1] / 8;
        case spv::OpTypeVector:
            return t->ops[2] * scalar_bytes(t);
        case spv::OpTypeMatrix: {
            const Inst *col = m.def(t->ops[1]);
            uint32_t rows = col ? col->ops[2] : 4;
            return (rm ? rows : t->ops[2]) * mstride;
        }
        case spv::OpTypeArray: {
            const Inst *len = m.def(t->ops[2]);
            uint32_t n = len && len->op == spv::OpConstant ? len->ops[2] : 0;
            auto st = array_stride.find(t->ops[0]);
            return n * (st != array_stride.end() ? st->second : size(t->ops[1], mstride, rm));
        }
        case spv::OpTypeStruct: {
            uint32_t end = 0;
            for (uint32_t i = 1; i < t->ops.size(); i++) {
                auto o = offset.find({ t->ops[0], i - 1 });
                auto ms = matrix_stride.find({ t->ops[0], i - 1 });
                uint32_t e = (o != offset.end() ? o->second : 0) +
                             size(t->ops[i], ms != matrix_stride.end() ? ms->second : 16,
                                  row_major.count({ t->ops[0], i - 1 }) != 0);
                end = std::max(end, e);
            }
            return end;
        }
        default:
            return 0;
        }
    }

    /* alignment every layout gives scalars and vectors; 0 for other types */
    uint32_t base_alignment(uint32_t type)
    {
        const Inst *t = m.def(type);
        if (!t)
            return 0;
        if (t->op == spv::OpTypeInt || t->op == spv::OpTypeFloat || t->op == spv::OpTypeBool)
            return t->op == spv::OpTypeBool ? 4 : t->ops[1] / 8;
        if (t->op == spv::OpTypeVector)
            return (t->ops[2] == 2 ? 2 : 4) * scalar_bytes(t);
        return 0;
    }

    bool check(const Inst &st, const std::string &name, std::string &err)
    {
        uint32_t end = 0;
        for (uint32_t i = 1; i < st.ops.size(); i++) {
            std::pair<uint32_t, uint32_t> key{ st.ops[0], i - 1 };
            auto o = offset.find(key);
            if (o == offset.end())
                return true;
            uint32_t align = base_alignment(st.ops[i]);
            if (align && o->second % align) {
                err = "member " + std::to_string(i - 1) + " of block " + name + ": offset " +
                      std::to_string(o->second) + " is not a multiple of its alignment " +
                      std::to_string(align);
                return false;
            }
            if (o->second < end) {
                err = "member " + std::to_string(i - 1) + " of block " + name +
                      " overlaps the previous member (offset " + std::to_string(o->second) + ")";
                return false;
            }
            auto ms = matrix_stride.find(key);
            end = o->second + size(st.ops[i], ms != matrix_stride.end() ? ms->second : 16,
                                   row_major.count(key) != 0);
        }
        return true;
    }
};
} // namespace

bool gl4a_spv_check_block_layouts(const std::vector<uint32_t> &spirv, std::string &err)
{
    Module m;
    if (!m.parse(spirv))
        return true; /* reported by the passes that need the module */
    std::set<uint32_t> blocks;
    std::map<uint32_t, std::string> names;
    for (const Inst &in : m.insts) {
        if (in.op == spv::OpDecorate && in.ops.size() > 1 &&
            (in.ops[1] == spv::DecorationBlock || in.ops[1] == spv::DecorationBufferBlock))
            blocks.insert(in.ops[0]);
        else if (in.op == spv::OpName && in.ops.size() > 1)
            names[in.ops[0]] = spv_name_string(in.ops, 1);
    }
    BlockLayout l(m);
    for (const Inst &in : m.insts)
        if (in.op == spv::OpTypeStruct && blocks.count(in.ops[0]) &&
            !l.check(in, names[in.ops[0]], err))
            return false;
    return true;
}

void gl4a_spv_bind_images(std::vector<uint32_t> &spirv, SpvImageBindings &b, bool assign)
{
    Module m;
    if (!m.parse(spirv))
        return; /* reported by the passes that need the module */
    std::map<uint32_t, std::string> names;
    std::map<uint32_t, uint32_t> bindings;
    for (const Inst &in : m.insts) {
        if (in.op == spv::OpName && in.ops.size() > 1)
            names[in.ops[0]] = spv_name_string(in.ops, 1);
        else if (in.op == spv::OpDecorate && in.ops.size() > 2 &&
                 in.ops[1] == spv::DecorationBinding)
            bindings[in.ops[0]] = in.ops[2];
    }
    std::map<uint32_t, uint32_t> moved;
    for (const Inst &in : m.insts) {
        if (in.op != spv::OpVariable || in.ops[2] != spv::StorageClassUniformConstant)
            continue;
        const Inst *t = m.def(in.ops[0]);
        t = t && t->op == spv::OpTypePointer ? m.def(t->ops[2]) : nullptr;
        uint32_t count = 1;
        if (t && t->op == spv::OpTypeArray) {
            const Inst *len = m.def(t->ops[2]);
            count = len && len->op == spv::OpConstant ? len->ops[2] : 1;
            t = m.def(t->ops[1]);
        }
        uint32_t var = in.ops[1];
        if (!t || t->op != spv::OpTypeImage || t->ops[6] != 2 || !names.count(var))
            continue;
        const std::string &name = names[var];
        auto bound = bindings.find(var);
        int declared = bound != bindings.end() ? (int)bound->second : 0;
        bool owned = true;
        for (uint32_t i = 0; i < count; i++) {
            auto o = b.owner.find(declared + i);
            owned = owned && (o == b.owner.end() || o->second == name);
        }
        if (!assign) {
            for (uint32_t i = 0; owned && i < count; i++)
                b.owner[declared + i] = name;
            continue;
        }
        if (owned)
            continue;
        auto known = b.assigned.find(name);
        int unit;
        if (known != b.assigned.end()) {
            unit = known->second.first;
        } else {
            for (unit = 0;; unit++) {
                bool free_range = true;
                for (uint32_t i = 0; i < count; i++)
                    free_range = free_range && !b.owner.count(unit + i);
                if (free_range)
                    break;
            }
            for (uint32_t i = 0; i < count; i++)
                b.owner[unit + i] = name;
            b.assigned[name] = { unit, declared };
        }
        moved[var] = (uint32_t)unit;
    }
    if (moved.empty())
        return;
    for (Inst &in : m.insts) {
        if (in.op != spv::OpDecorate || in.ops.size() <= 2 || in.ops[1] != spv::DecorationBinding)
            continue;
        auto mv = moved.find(in.ops[0]);
        if (mv != moved.end()) {
            in.ops[2] = mv->second;
            moved.erase(mv);
        }
    }
    size_t at = 0;
    while (at < m.insts.size() && m.insts[at].op != spv::OpDecorate && !is_type_decl(m.insts[at].op))
        at++;
    for (const auto &mv : moved)
        m.insts.insert(m.insts.begin() + at,
                       Inst{ spv::OpDecorate, { mv.first, spv::DecorationBinding, mv.second } });
    spirv = m.serialize();
}

bool gl4a_spv_lower_images(std::vector<uint32_t> &spirv, const SpvImageOptions &opt,
                           std::vector<SpvImageFixup> &fixups, std::string &err)
{
    Module m;
    if (!m.parse(spirv)) {
        err = "malformed SPIR-V";
        return false;
    }
    /* Desktop write-only images may omit the format; GLSL ES always needs one. */
    for (Inst &in : m.insts) {
        if (in.op != spv::OpTypeImage || in.ops[6] != 2 || in.ops[7] != spv::ImageFormatUnknown)
            continue;
        const Inst *st = m.def(in.ops[1]);
        in.ops[7] = st && st->op == spv::OpTypeInt
                    ? (st->ops[2] ? spv::ImageFormatRgba32i : spv::ImageFormatRgba32ui)
                    : spv::ImageFormatRgba8;
    }
    ImageLowering l(m, opt);
    if (!l.run(fixups, err))
        return false;
    spirv = m.serialize();
    return true;
}

namespace {
struct XfbWalk {
    Module &m;
    std::map<std::pair<uint32_t, uint32_t>, std::string> member_names;
    std::map<uint32_t, std::string> names;

    /* tightly packed size; sets dbl if the type holds doubles */
    uint32_t bytes(uint32_t type, bool &dbl)
    {
        const Inst *t = m.def(type);
        if (!t)
            return 0;
        switch (t->op) {
        case spv::OpTypeBool: return 4;
        case spv::OpTypeInt: return t->ops[1] / 8;
        case spv::OpTypeFloat:
            dbl |= t->ops[1] == 64;
            return t->ops[1] / 8;
        case spv::OpTypeVector:
        case spv::OpTypeMatrix:
            return t->ops[2] * bytes(t->ops[1], dbl);
        case spv::OpTypeArray: {
            const Inst *len = m.def(t->ops[2]);
            return (len && len->op == spv::OpConstant ? len->ops[2] : 0) * bytes(t->ops[1], dbl);
        }
        case spv::OpTypeStruct: {
            uint32_t n = 0;
            for (uint32_t i = 1; i < t->ops.size(); i++)
                n += bytes(t->ops[i], dbl);
            return n;
        }
        default:
            return 0;
        }
    }

    /* GLSL ES captures structs member by member and arrays of structs element by element */
    void add(const std::string &name, uint32_t type, uint32_t buffer, uint32_t offset,
             std::vector<SpvXfbVar> &vars, size_t hidden_prefix = 0)
    {
        const Inst *t = m.def(type);
        const Inst *elem = t && t->op == spv::OpTypeArray ? m.def(t->ops[1]) : nullptr;
        if (t && t->op == spv::OpTypeStruct) {
            for (uint32_t i = 1; i < t->ops.size(); i++) {
                bool d = false;
                add(name + "." + member_names[{ t->ops[0], i - 1 }], t->ops[i], buffer, offset, vars,
                    hidden_prefix);
                offset += bytes(t->ops[i], d);
            }
        } else if (elem && elem->op == spv::OpTypeStruct) {
            const Inst *len = m.def(t->ops[2]);
            uint32_t n = len && len->op == spv::OpConstant ? len->ops[2] : 0;
            bool d = false;
            uint32_t sz = bytes(t->ops[1], d);
            for (uint32_t i = 0; i < n; i++)
                add(name + "[" + std::to_string(i) + "]", t->ops[1], buffer, offset + i * sz, vars,
                    hidden_prefix);
        } else {
            bool d = false;
            uint32_t sz = bytes(type, d);
            SpvXfbVar v{ name, name.substr(hidden_prefix), buffer, offset, sz, d, 0, 1, 1, 0 };
            if (t && t->op == spv::OpTypeArray) {
                const Inst *len = m.def(t->ops[2]);
                v.array_size = len && len->op == spv::OpConstant ? len->ops[2] : 0;
                t = elem;
            }
            if (t && t->op == spv::OpTypeMatrix) {
                v.columns = t->ops[2];
                t = m.def(t->ops[1]);
            }
            if (t && t->op == spv::OpTypeVector) {
                v.rows = t->ops[2];
                t = m.def(t->ops[1]);
            }
            if (t && t->op == spv::OpTypeInt)
                v.kind = t->ops[2] ? 1 : 2;
            else if (t && t->op == spv::OpTypeFloat)
                v.kind = t->ops[1] == 64 ? 3 : 0;
            else if (t && t->op == spv::OpTypeBool)
                v.kind = 4;
            vars.push_back(v);
        }
    }
};
} // namespace

bool gl4a_spv_strip_xfb(std::vector<uint32_t> &spirv, std::vector<SpvXfbVar> &vars,
                        std::map<uint32_t, uint32_t> &strides)
{
    Module m;
    if (!m.parse(spirv))
        return true; /* reported by the passes that need the module */
    bool xfb = false;
    for (const Inst &in : m.insts)
        xfb |= in.op == spv::OpExecutionMode && in.ops.size() > 1 &&
               in.ops[1] == spv::ExecutionModeXfb;
    if (!xfb)
        return true;
    XfbWalk w{ m, {}, {} };
    std::map<uint32_t, uint32_t> buffer, offset, stride;
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> member_offset;
    std::set<uint32_t> outputs, output_types;
    for (const Inst &in : m.insts) {
        if (in.op == spv::OpName && in.ops.size() > 1)
            w.names[in.ops[0]] = spv_name_string(in.ops, 1);
        else if (in.op == spv::OpMemberName && in.ops.size() > 2)
            w.member_names[{ in.ops[0], in.ops[1] }] = spv_name_string(in.ops, 2);
        else if (in.op == spv::OpDecorate && in.ops.size() > 2) {
            if (in.ops[1] == spv::DecorationXfbBuffer)
                buffer[in.ops[0]] = in.ops[2];
            else if (in.ops[1] == spv::DecorationXfbStride)
                stride[in.ops[0]] = in.ops[2];
            else if (in.ops[1] == spv::DecorationOffset)
                offset[in.ops[0]] = in.ops[2];
        } else if (in.op == spv::OpMemberDecorate && in.ops.size() > 3 &&
                   in.ops[2] == spv::DecorationOffset) {
            member_offset[{ in.ops[0], in.ops[1] }] = in.ops[3];
        } else if (in.op == spv::OpVariable && in.ops.size() > 2 &&
                   in.ops[2] == spv::StorageClassOutput) {
            const Inst *pt = m.def(in.ops[0]);
            const Inst *t = pt && pt->op == spv::OpTypePointer ? m.def(pt->ops[2]) : nullptr;
            outputs.insert(in.ops[1]);
            if (t && t->op == spv::OpTypeArray)
                t = m.def(t->ops[1]);
            if (t && t->op == spv::OpTypeStruct)
                output_types.insert(t->ops[0]);
        }
    }
    for (const Inst &in : m.insts) {
        if (in.op != spv::OpVariable || !outputs.count(in.ops[1]))
            continue;
        uint32_t var = in.ops[1];
        uint32_t buf = buffer.count(var) ? buffer[var] : 0;
        if (stride.count(var))
            strides[buf] = stride[var];
        const Inst *pt = m.def(in.ops[0]);
        uint32_t type = pt->ops[2];
        if (offset.count(var)) {
            w.add(w.names[var], type, buf, offset[var], vars);
            continue;
        }
        /* a block: its members with an offset, named Block.member (Block[i].member) */
        const Inst *t = m.def(type);
        uint32_t count = 0;
        if (t && t->op == spv::OpTypeArray) {
            const Inst *len = m.def(t->ops[2]);
            count = len && len->op == spv::OpConstant ? len->ops[2] : 0;
            t = m.def(t->ops[1]);
        }
        if (!t || t->op != spv::OpTypeStruct)
            continue;
        const std::string &block = w.names[t->ops[0]];
        uint32_t block_bytes = 0;
        for (uint32_t i = 1; i < t->ops.size(); i++) {
            auto o = member_offset.find({ t->ops[0], i - 1 });
            if (o == member_offset.end())
                continue;
            bool d = false;
            block_bytes = std::max(block_bytes, o->second + w.bytes(t->ops[i], d));
        }
        for (uint32_t e = 0; e < std::max(count, 1u); e++)
            for (uint32_t i = 1; i < t->ops.size(); i++) {
                auto o = member_offset.find({ t->ops[0], i - 1 });
                if (o == member_offset.end())
                    continue;
                const std::string &member = w.member_names[{ t->ops[0], i - 1 }];
                std::string name = block.compare(0, 3, "gl_") == 0 ? member
                                   : count ? block + "[" + std::to_string(e) + "]." + member
                                           : block + "." + member;
                /* no instance name: glslang leaves the variable unnamed */
                size_t hidden = !count && w.names[var].empty() && name != member ? block.size() + 1 : 0;
                w.add(name, t->ops[i], buf, o->second + e * block_bytes, vars, hidden);
            }
    }
    std::stable_sort(vars.begin(), vars.end(), [](const SpvXfbVar &a, const SpvXfbVar &b) {
        return a.buffer != b.buffer ? a.buffer < b.buffer : a.offset < b.offset;
    });
    std::vector<Inst> out;
    for (Inst &in : m.insts) {
        if (in.op == spv::OpExecutionMode && in.ops.size() > 1 &&
            in.ops[1] == spv::ExecutionModeXfb)
            continue;
        if (in.op == spv::OpDecorate && in.ops.size() > 1 &&
            (in.ops[1] == spv::DecorationXfbBuffer || in.ops[1] == spv::DecorationXfbStride ||
             (in.ops[1] == spv::DecorationOffset && outputs.count(in.ops[0]))))
            continue;
        if (in.op == spv::OpMemberDecorate && in.ops.size() > 2 &&
            in.ops[2] == spv::DecorationOffset && output_types.count(in.ops[0]))
            continue;
        out.push_back(std::move(in));
    }
    m.insts = std::move(out);
    spirv = m.serialize();
    return true;
}

namespace {
/* std140 / std430 natural layout of block types */
struct NaturalLayout {
    Module &m;
    const BlockLayout &l;
    bool std140;

    uint32_t scalar(const Inst *t)
    {
        while (t && (t->op == spv::OpTypeVector || t->op == spv::OpTypeMatrix ||
                     t->op == spv::OpTypeArray || t->op == spv::OpTypeRuntimeArray))
            t = m.def(t->ops[1]);
        return t && (t->op == spv::OpTypeInt || t->op == spv::OpTypeFloat) ? t->ops[1] / 8 : 4;
    }

    uint32_t round16(uint32_t a) { return std140 ? std::max(a, 16u) : a; }

    uint32_t align(uint32_t type, bool row_major)
    {
        const Inst *t = m.def(type);
        if (!t)
            return 4;
        switch (t->op) {
        case spv::OpTypeVector:
            return (t->ops[2] == 2 ? 2 : 4) * scalar(t);
        case spv::OpTypeMatrix: {
            const Inst *col = m.def(t->ops[1]);
            uint32_t n = row_major ? t->ops[2] : (col ? col->ops[2] : 4);
            return round16((n == 2 ? 2 : 4) * scalar(t));
        }
        case spv::OpTypeArray:
        case spv::OpTypeRuntimeArray:
            return round16(align(t->ops[1], row_major));
        case spv::OpTypeStruct: {
            uint32_t a = 4;
            for (uint32_t i = 1; i < t->ops.size(); i++)
                a = std::max(a, align(t->ops[i], l.row_major.count({ t->ops[0], i - 1 }) != 0));
            return round16(a);
        }
        default:
            return scalar(t);
        }
    }

    /* the stride an array of type would get; 0 if not an array */
    uint32_t array_stride(const Inst *t, bool row_major)
    {
        uint32_t a = round16(align(t->ops[1], row_major));
        uint32_t sz = size(t->ops[1], row_major);
        return (sz + a - 1) / a * a;
    }

    uint32_t size(uint32_t type, bool row_major)
    {
        const Inst *t = m.def(type);
        if (!t)
            return 0;
        switch (t->op) {
        case spv::OpTypeVector:
            return t->ops[2] * scalar(t);
        case spv::OpTypeMatrix: {
            const Inst *col = m.def(t->ops[1]);
            uint32_t n = row_major ? (col ? col->ops[2] : 4) : t->ops[2];
            return n * align(type, row_major);
        }
        case spv::OpTypeArray: {
            const Inst *len = m.def(t->ops[2]);
            uint32_t n = len && len->op == spv::OpConstant ? len->ops[2] : 0;
            return n * array_stride(t, row_major);
        }
        case spv::OpTypeStruct: {
            uint32_t end = 0;
            for (uint32_t i = 1; i < t->ops.size(); i++) {
                auto o = l.offset.find({ t->ops[0], i - 1 });
                bool rm = l.row_major.count({ t->ops[0], i - 1 }) != 0;
                end = std::max(end, (o != l.offset.end() ? o->second : end) + size(t->ops[i], rm));
            }
            uint32_t a = align(type, false);
            return (end + a - 1) / a * a;
        }
        case spv::OpTypeRuntimeArray:
            return 0;
        default:
            return scalar(t);
        }
    }

    /* strides inside the type the layout would choose itself */
    bool strides_match(uint32_t type, bool row_major)
    {
        const Inst *t = m.def(type);
        if (!t)
            return true;
        if (t->op == spv::OpTypeArray || t->op == spv::OpTypeRuntimeArray) {
            auto st = l.array_stride.find(t->ops[0]);
            if (st != l.array_stride.end() && st->second != array_stride(t, row_major))
                return false;
            return strides_match(t->ops[1], row_major);
        }
        return true;
    }
};
} // namespace

void gl4a_spv_pad_block_offsets(std::vector<uint32_t> &spirv)
{
    Module m;
    if (!m.parse(spirv))
        return;
    /* structs reachable from uniform and storage blocks */
    std::set<uint32_t> buffer_blocks, std430_structs, std140_structs;
    for (const Inst &in : m.insts)
        if (in.op == spv::OpDecorate && in.ops.size() > 1 && in.ops[1] == spv::DecorationBufferBlock)
            buffer_blocks.insert(in.ops[0]);
    std::function<void(uint32_t, bool)> reach = [&](uint32_t type, bool std430) {
        const Inst *t = m.def(type);
        while (t && (t->op == spv::OpTypeArray || t->op == spv::OpTypeRuntimeArray))
            t = m.def(t->ops[1]);
        if (!t || t->op != spv::OpTypeStruct)
            return;
        (std430 ? std430_structs : std140_structs).insert(t->ops[0]);
        for (uint32_t i = 1; i < t->ops.size(); i++)
            reach(t->ops[i], std430);
    };
    for (const Inst &in : m.insts) {
        if (in.op != spv::OpVariable || in.ops.size() < 3)
            continue;
        uint32_t sc = in.ops[2];
        if (sc != spv::StorageClassUniform && sc != spv::StorageClassStorageBuffer)
            continue;
        const Inst *pt = m.def(in.ops[0]);
        if (!pt || pt->op != spv::OpTypePointer)
            continue;
        const Inst *t = m.def(pt->ops[2]);
        while (t && (t->op == spv::OpTypeArray || t->op == spv::OpTypeRuntimeArray))
            t = m.def(t->ops[1]);
        if (t && t->op == spv::OpTypeStruct)
            reach(t->ops[0], sc == spv::StorageClassStorageBuffer || buffer_blocks.count(t->ops[0]));
    }

    /* padding to insert: struct -> (member index it goes before, padding bytes) */
    BlockLayout l(m);
    std::map<uint32_t, std::vector<std::pair<uint32_t, uint32_t>>> pads;
    for (const Inst &in : m.insts) {
        if (in.op != spv::OpTypeStruct)
            continue;
        bool is430 = std430_structs.count(in.ops[0]) != 0;
        if (!is430 && !std140_structs.count(in.ops[0]))
            continue;
        /* the padding that gives a struct its declared offsets under one layout's rules */
        auto padding = [&](bool std140, std::vector<std::pair<uint32_t, uint32_t>> &p) {
            NaturalLayout nl{ m, l, std140 };
            uint32_t end = 0;
            for (uint32_t i = 1; i < in.ops.size(); i++) {
                std::pair<uint32_t, uint32_t> key{ in.ops[0], i - 1 };
                auto o = l.offset.find(key);
                if (o == l.offset.end())
                    return false;
                bool rm = l.row_major.count(key) != 0;
                uint32_t a = nl.align(in.ops[i], rm);
                uint32_t natural = (end + a - 1) / a * a;
                /* gaps of megabytes (members near GL_MAX_SHADER_STORAGE_BLOCK_SIZE) would be
                 * huge padding arrays that drivers take minutes to compile */
                if (!nl.strides_match(in.ops[i], rm) || natural > o->second ||
                    o->second % 4 != 0 || o->second - end > (1u << 20))
                    return false;
                if (natural < o->second)
                    p.push_back({ i - 1, o->second - end });
                end = o->second + nl.size(in.ops[i], rm);
            }
            return true;
        };
        std::vector<std::pair<uint32_t, uint32_t>> p;
        bool ok = padding(!is430, p);
        if (is430 && (!ok || !p.empty())) {
            /* SPIR-V does not say whether a storage block was std140 or std430: one that
             * is plain std140 needs no padding */
            std::vector<std::pair<uint32_t, uint32_t>> p140;
            if (padding(true, p140) && (p140.empty() || !ok)) {
                ok = true;
                p = p140;
            }
        }
        if (ok && !p.empty())
            pads[in.ops[0]] = p;
    }
    if (pads.empty())
        return;

    /* padding types, declared ahead of every struct */
    size_t first_struct = 0;
    while (first_struct < m.insts.size() && m.insts[first_struct].op != spv::OpTypeStruct)
        first_struct++;
    /* finds or declares it ahead of the structs (moving a later declaration up: its
     * operands are declared first, by earlier calls) */
    auto decl_before = [&](spv::Op op, std::vector<uint32_t> ops, bool typed) {
        size_t end = m.first_function();
        for (size_t i = 0; i < end; i++) {
            const Inst &in = m.insts[i];
            if (in.op != op)
                continue;
            if (typed ? in.ops.size() == ops.size() + 1 && in.ops[0] == ops[0] &&
                            std::equal(ops.begin() + 1, ops.end(), in.ops.begin() + 2)
                      : in.ops.size() == ops.size() + 1 &&
                            std::equal(ops.begin(), ops.end(), in.ops.begin() + 1)) {
                uint32_t id = typed ? in.ops[1] : in.ops[0];
                if (i >= first_struct) {
                    Inst moved = in;
                    m.insts.erase(m.insts.begin() + i);
                    m.insts.insert(m.insts.begin() + first_struct++, moved);
                }
                return id;
            }
        }
        uint32_t id = m.new_id();
        Inst in{ op, {} };
        if (typed) {
            in.ops = { ops[0], id };
            in.ops.insert(in.ops.end(), ops.begin() + 1, ops.end());
        } else {
            in.ops = { id };
            in.ops.insert(in.ops.end(), ops.begin(), ops.end());
        }
        m.insts.insert(m.insts.begin() + first_struct++, in);
        return id;
    };
    uint32_t t_float = decl_before(spv::OpTypeFloat, { 32 }, false);
    uint32_t t_uint = decl_before(spv::OpTypeInt, { 32, 0 }, false);
    uint32_t t_vec4 = decl_before(spv::OpTypeVector, { t_float, 4 }, false);

    /* the padding members: floats up to a 16-byte boundary, a vec4 array, then floats;
     * struct -> member index -> (type, offset) pieces inserted before it */
    struct Piece {
        uint32_t type, offset;
    };
    std::map<uint32_t, std::map<uint32_t, std::vector<Piece>>> pieces;
    std::vector<Inst> decorations;
    for (const auto &pd : pads)
        for (const auto &gap : pd.second) {
            std::vector<Piece> &ps = pieces[pd.first][gap.first];
            uint32_t start = l.offset.at({ pd.first, gap.first }) - gap.second;
            uint32_t bytes = gap.second;
            while (bytes && (start % 16 || bytes < 16)) {
                ps.push_back({ t_float, start });
                start += 4;
                bytes -= 4;
            }
            if (bytes >= 16) {
                uint32_t n = bytes / 16;
                uint32_t len = decl_before(spv::OpConstant, { t_uint, n }, true);
                uint32_t arr = decl_before(spv::OpTypeArray, { t_vec4, len }, false);
                bool has_stride = false;
                for (const Inst &d : m.insts)
                    has_stride |= d.op == spv::OpDecorate && d.ops[0] == arr &&
                                  d.ops[1] == spv::DecorationArrayStride;
                for (const Inst &d : decorations)
                    has_stride |= d.ops[0] == arr;
                if (!has_stride)
                    decorations.push_back({ spv::OpDecorate, { arr, spv::DecorationArrayStride, 16 } });
                ps.push_back({ arr, start });
                start += n * 16;
                bytes -= n * 16;
            }
            while (bytes) {
                ps.push_back({ t_float, start });
                start += 4;
                bytes -= 4;
            }
        }

    /* new member lists and index maps */
    std::map<uint32_t, std::vector<uint32_t>> index_map; /* struct -> old index -> new */
    std::map<uint32_t, std::vector<uint32_t>> pad_types; /* struct -> types of new members */
    uint32_t pad_no = 0;
    for (Inst &in : m.insts) {
        auto ps = pieces.find(in.op == spv::OpTypeStruct ? in.ops[0] : 0);
        if (ps == pieces.end())
            continue;
        std::vector<uint32_t> members{ in.ops[0] }, map;
        for (uint32_t i = 1; i < in.ops.size(); i++) {
            auto before = ps->second.find(i - 1);
            for (size_t j = 0; before != ps->second.end() && j < before->second.size(); j++) {
                const Piece &pc = before->second[j];
                uint32_t idx = uint32_t(members.size() - 1);
                members.push_back(pc.type);
                decorations.push_back({ spv::OpMemberDecorate,
                                        { in.ops[0], idx, spv::DecorationOffset, pc.offset } });
                std::string nm = "gl4a_pad" + std::to_string(pad_no++);
                Inst n{ spv::OpMemberName, { in.ops[0], idx } };
                std::vector<uint32_t> words((nm.size() + 4) / 4, 0);
                memcpy(words.data(), nm.c_str(), nm.size());
                n.ops.insert(n.ops.end(), words.begin(), words.end());
                decorations.push_back(n);
                pad_types[in.ops[0]].push_back(pc.type);
            }
            map.push_back(uint32_t(members.size() - 1));
            members.push_back(in.ops[i]);
        }
        in.ops = members;
        index_map[in.ops[0]] = map;
    }
    auto remap = [&](uint32_t st, uint32_t idx) {
        auto im = index_map.find(st);
        return im != index_map.end() && idx < im->second.size() ? im->second[idx] : idx;
    };
    std::unordered_map<uint32_t, uint32_t> rtypes = m.result_types();
    auto pointee = [&](uint32_t id) -> uint32_t {
        auto rt = rtypes.find(id);
        const Inst *pt = rt != rtypes.end() ? m.def(rt->second) : nullptr;
        return pt && pt->op == spv::OpTypePointer ? pt->ops[2] : 0;
    };
    auto member_type = [&](uint32_t type, uint32_t idx) -> uint32_t {
        const Inst *t = m.def(type);
        if (!t)
            return 0;
        if (t->op == spv::OpTypeStruct)
            return idx + 1 < t->ops.size() ? t->ops[idx + 1] : 0;
        return t->ops[1]; /* arrays, vectors, matrices */
    };
    /* constants and undefs the walk needs, declared after it (inserting would move insts) */
    std::vector<Inst> pending;
    auto typed_decl = [&](spv::Op op, uint32_t type, std::vector<uint32_t> values) {
        for (const std::vector<Inst> *list : { &m.insts, &pending })
            for (const Inst &in : *list)
                if (in.op == op && in.ops.size() == values.size() + 2 && in.ops[0] == type &&
                    std::equal(values.begin(), values.end(), in.ops.begin() + 2))
                    return in.ops[1];
        Inst in{ op, { type, m.new_id() } };
        in.ops.insert(in.ops.end(), values.begin(), values.end());
        pending.push_back(in);
        return in.ops[1];
    };
    for (size_t k = 0; k < m.insts.size(); k++) {
        Inst &in = m.insts[k];
        switch (in.op) {
        case spv::OpMemberDecorate:
        case spv::OpMemberName:
            if (index_map.count(in.ops[0]))
                in.ops[1] = remap(in.ops[0], in.ops[1]);
            break;
        case spv::OpAccessChain:
        case spv::OpInBoundsAccessChain:
        case spv::OpPtrAccessChain:
        case spv::OpInBoundsPtrAccessChain: {
            bool ptr = in.op == spv::OpPtrAccessChain || in.op == spv::OpInBoundsPtrAccessChain;
            uint32_t type = pointee(in.ops[2]);
            for (size_t i = ptr ? 4 : 3; i < in.ops.size() && type; i++) {
                const Inst *t = m.def(type);
                if (t && t->op == spv::OpTypeStruct) {
                    const Inst *c = m.def(in.ops[i]);
                    uint32_t idx = c && c->op == spv::OpConstant ? c->ops[2] : 0;
                    uint32_t ni = remap(type, idx);
                    if (c && ni != idx)
                        in.ops[i] = typed_decl(spv::OpConstant, c->ops[0], { ni });
                    type = member_type(type, ni);
                } else {
                    type = member_type(type, 0);
                }
            }
            break;
        }
        case spv::OpArrayLength: {
            uint32_t st = pointee(in.ops[2]);
            if (index_map.count(st))
                in.ops[3] = remap(st, in.ops[3]);
            break;
        }
        case spv::OpCompositeExtract:
        case spv::OpCompositeInsert: {
            size_t first = in.op == spv::OpCompositeExtract ? 3 : 4;
            auto rt = rtypes.find(in.ops[first - 1]);
            uint32_t type = rt != rtypes.end() ? rt->second : 0;
            for (size_t i = first; i < in.ops.size() && type; i++) {
                if (index_map.count(type)) {
                    in.ops[i] = remap(type, in.ops[i]);
                }
                type = member_type(type, in.ops[i]);
            }
            break;
        }
        case spv::OpCompositeConstruct:
            if (index_map.count(in.ops[0])) {
                const std::vector<uint32_t> &map = index_map[in.ops[0]];
                const std::vector<uint32_t> &types = pad_types[in.ops[0]];
                std::vector<uint32_t> parts(in.ops.begin(), in.ops.begin() + 2);
                size_t pt = 0;
                for (size_t i = 0; i < map.size(); i++) {
                    while (parts.size() - 2 < map[i])
                        parts.push_back(typed_decl(spv::OpUndef, types[pt++], {}));
                    parts.push_back(in.ops[2 + i]);
                }
                in.ops = parts;
            }
            break;
        default:
            break;
        }
    }
    m.insts.insert(m.insts.begin() + m.first_function(), pending.begin(), pending.end());
    /* annotations go with the others */
    size_t at = 0;
    for (size_t i = 0; i < m.insts.size(); i++)
        if (m.insts[i].op == spv::OpDecorate || m.insts[i].op == spv::OpMemberDecorate)
            at = i + 1;
    std::vector<Inst> names, decos;
    for (Inst &d : decorations)
        (d.op == spv::OpMemberName ? names : decos).push_back(d);
    m.insts.insert(m.insts.begin() + at, decos.begin(), decos.end());
    size_t name_at = 0;
    for (size_t i = 0; i < m.insts.size(); i++)
        if (m.insts[i].op == spv::OpName || m.insts[i].op == spv::OpMemberName)
            name_at = i + 1;
    m.insts.insert(m.insts.begin() + name_at, names.begin(), names.end());
    spirv = m.serialize();
}
