/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Desktop GLSL -> GLSL ES translation.
 *
 * Pipeline per program link:
 *   1. every stage's shader objects are parsed by glslang (OpenGL semantics) and
 *      linked into one SPIR-V module per stage. Locations/bindings are *not*
 *      auto-assigned (no mapIO), so only explicit app layouts survive;
 *   2. SPIR-V level fixups (spv_edit.cpp): rectangle samplers, doubles;
 *   3. SPIRV-Cross emits GLSL ES with program-level fixups applied through its
 *      reflection API (fragment output locations, interpolation matching,
 *      uniform initializers, unsupported qualifiers);
 *   4. small textual fixups on the generated source (gl_PointSize, clip
 *      distance emulation).
 */
#include "translate.h"
#include "coarsen.h"
#include "spv_edit.h"

#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>

#include "spirv_glsl.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using spirv_cross::CompilerGLSL;
using spirv_cross::SPIRConstant;
using spirv_cross::SPIRType;
using spirv_cross::SPIRVariable;

namespace {

std::once_flag glslang_once;

void init_glslang()
{
    std::call_once(glslang_once, [] { glslang::InitializeProcess(); });
}

EShLanguage to_lang(GLenum stage)
{
    switch (stage) {
    case GL_VERTEX_SHADER: return EShLangVertex;
    case GL_TESS_CONTROL_SHADER: return EShLangTessControl;
    case GL_TESS_EVALUATION_SHADER: return EShLangTessEvaluation;
    case GL_GEOMETRY_SHADER: return EShLangGeometry;
    case GL_FRAGMENT_SHADER: return EShLangFragment;
    case GL_COMPUTE_SHADER: return EShLangCompute;
    }
    return EShLangVertex;
}

const char *stage_name(GLenum stage)
{
    switch (stage) {
    case GL_VERTEX_SHADER: return "vertex";
    case GL_TESS_CONTROL_SHADER: return "tess-control";
    case GL_TESS_EVALUATION_SHADER: return "tess-evaluation";
    case GL_GEOMETRY_SHADER: return "geometry";
    case GL_FRAGMENT_SHADER: return "fragment";
    case GL_COMPUTE_SHADER: return "compute";
    }
    return "?";
}

char *dup_string(const std::string &s)
{
    char *p = (char *)malloc(s.size() + 1);
    memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

TBuiltInResource make_resources()
{
    TBuiltInResource r = *GetDefaultResources();
    r.maxDrawBuffers = 8;
    r.maxClipDistances = 8;
    r.maxCullDistances = 8;
    r.maxCombinedClipAndCullDistances = 8;
    return r;
}

/* ------------------------------------------------------------ source prep */

struct VersionInfo {
    int version = 110;
    bool es = false;
    bool compat = false;
    size_t line_start = std::string::npos, line_end = 0;
    int line_number = 0; /* 1-based line of the directive */
};

VersionInfo find_version(const std::string &s)
{
    VersionInfo vi;
    size_t i = 0;
    int line = 1;
    while (i < s.size()) {
        /* skip whitespace and comments */
        if (s[i] == '\n') { line++; i++; continue; }
        if (isspace((unsigned char)s[i])) { i++; continue; }
        if (s.compare(i, 2, "//") == 0) {
            while (i < s.size() && s[i] != '\n') i++;
            continue;
        }
        if (s.compare(i, 2, "/*") == 0) {
            size_t e = s.find("*/", i + 2);
            for (size_t k = i; k < (e == std::string::npos ? s.size() : e); k++)
                if (s[k] == '\n') line++;
            i = e == std::string::npos ? s.size() : e + 2;
            continue;
        }
        if (s[i] == '#') {
            size_t j = i + 1;
            while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) j++;
            if (s.compare(j, 7, "version") == 0) {
                size_t end = s.find('\n', j);
                if (end == std::string::npos) end = s.size();
                std::string rest = s.substr(j + 7, end - j - 7);
                vi.version = atoi(rest.c_str());
                vi.es = rest.find("es") != std::string::npos;
                vi.compat = rest.find("compatibility") != std::string::npos;
                vi.line_start = i;
                vi.line_end = end;
                vi.line_number = line;
            }
        }
        break;
    }
    return vi;
}

bool uses_identifier(const std::string &s, const char *id)
{
    size_t n = strlen(id);
    for (size_t p = s.find(id); p != std::string::npos; p = s.find(id, p + 1)) {
        bool lb = p == 0 || !(isalnum((unsigned char)s[p - 1]) || s[p - 1] == '_');
        bool rb = p + n >= s.size() || !(isalnum((unsigned char)s[p + n]) || s[p + n] == '_');
        if (lb && rb)
            return true;
    }
    return false;
}

/* ------------------------------------------------------------ subroutines
 * glslang cannot target subroutines, so they are lowered in source:
 *   subroutine vec4 T(vec2);                      -> removed
 *   subroutine(T) vec4 f(vec2 uv) { ... }         -> vec4 f(vec2 uv) { ... }
 *   subroutine uniform T u;                       -> uniform int gl4a_sub_u;
 *                                                    + vec4 u(vec2 uv) { switch ... }
 * Metadata for the subroutine API is appended as "//gl4a-sub" comments. */

std::string blank_comments(const std::string &s)
{
    std::string o = s;
    for (size_t i = 0; i + 1 < o.size(); i++) {
        if (o[i] == '/' && o[i + 1] == '/') {
            while (i < o.size() && o[i] != '\n')
                o[i++] = ' ';
        } else if (o[i] == '/' && o[i + 1] == '*') {
            size_t e = o.find("*/", i + 2);
            e = e == std::string::npos ? o.size() : e + 2;
            for (; i < e; i++)
                if (o[i] != '\n')
                    o[i] = ' ';
            i--;
        }
    }
    return o;
}

std::string blank_range(const std::string &s)
{
    std::string o = s;
    for (char &c : o)
        if (c != '\n')
            c = ' ';
    return o;
}

std::string trim(const std::string &s)
{
    size_t a = s.find_first_not_of(" \t\n"), b = s.find_last_not_of(" \t\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

struct SubFunc {
    std::string name, ret, params;
    std::vector<std::string> types;
    int index;
};

std::vector<std::string> split_params(const std::string &params)
{
    std::vector<std::string> out;
    int depth = 0;
    std::string cur;
    for (char c : params) {
        if (c == '(' || c == '[') depth++;
        if (c == ')' || c == ']') depth--;
        if (c == ',' && depth == 0) {
            out.push_back(trim(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!trim(cur).empty() && trim(cur) != "void")
        out.push_back(trim(cur));
    return out;
}

std::string param_name(const std::string &p)
{
    std::string q = p;
    size_t br = q.find('[');
    if (br != std::string::npos)
        q = q.substr(0, br);
    q = trim(q);
    size_t sp = q.find_last_of(" \t");
    return sp == std::string::npos ? q : q.substr(sp + 1);
}

std::string lower_subroutines(const std::string &src)
{
    std::string s = blank_comments(src);
    std::map<std::string, std::string> type_ret; /* subroutine type -> return type */
    std::vector<SubFunc> funcs;
    std::string meta;

    /* 1. subroutine type declarations */
    std::regex type_re("\\bsubroutine\\s+((?:\\w+\\s+)*?\\w+)\\s+(\\w+)\\s*\\(([^)]*)\\)\\s*;");
    std::smatch m;
    std::string out;
    std::string rest = s;
    while (std::regex_search(rest, m, type_re)) {
        type_ret[m[2]] = trim(m[1]);
        out += m.prefix().str() + blank_range(m[0].str());
        rest = m.suffix().str();
    }
    s = out + rest;

    /* 2. subroutine function definitions */
    std::regex func_re("(layout\\s*\\(\\s*index\\s*=\\s*(\\d+)\\s*\\)\\s*)?\\bsubroutine\\s*\\(([^)]*)\\)"
                       "(\\s*((?:\\w+\\s+)*?\\w+)\\s+(\\w+)\\s*\\(([^)]*)\\))");
    out.clear();
    rest = s;
    int next_index = 0;
    std::set<int> used_indices;
    std::vector<std::pair<SubFunc *, bool>> pending;
    while (std::regex_search(rest, m, func_re)) {
        SubFunc f;
        f.name = m[6];
        f.ret = trim(m[5]);
        f.params = m[7];
        f.index = m[2].matched ? atoi(m[2].str().c_str()) : -1;
        std::string types = m[3];
        for (std::string t : split_params(types))
            f.types.push_back(trim(t));
        if (f.index >= 0)
            used_indices.insert(f.index);
        funcs.push_back(f);
        out += m.prefix().str() + blank_range(m[1].str() + "subroutine(" + m[3].str() + ")") +
               m[4].str();
        rest = m.suffix().str();
    }
    s = out + rest;
    for (SubFunc &f : funcs) {
        if (f.index >= 0)
            continue;
        while (used_indices.count(next_index))
            next_index++;
        f.index = next_index++;
    }

    /* 3. subroutine uniforms -> int uniform + dispatcher */
    std::regex uni_re("(layout\\s*\\(\\s*location\\s*=\\s*(\\d+)\\s*\\)\\s*)?\\bsubroutine\\s+uniform\\s+"
                      "(\\w+)\\s+(\\w+)\\s*(\\[\\s*(\\d+)\\s*\\])?\\s*;");
    out.clear();
    rest = s;
    std::vector<std::string> array_uniforms;
    while (std::regex_search(rest, m, uni_re)) {
        std::string type = m[3], name = m[4];
        int size = m[6].matched ? atoi(m[6].str().c_str()) : 0;
        std::vector<SubFunc *> compat;
        for (SubFunc &f : funcs)
            for (const std::string &t : f.types)
                if (t == type)
                    compat.push_back(&f);
        std::string code = "uniform int gl4a_sub_" + name + (size ? "[" + std::to_string(size) + "]" : "") + ";";
        if (!compat.empty()) {
            SubFunc *f0 = compat[0];
            std::vector<std::string> params = split_params(f0->params);
            std::string args;
            for (size_t i = 0; i < params.size(); i++)
                args += (i ? ", " : "") + param_name(params[i]);
            for (SubFunc *f : compat)
                code += " " + f->ret + " " + f->name + "(" + f->params + ");";
            std::string sel = size ? "gl4a_sub_" + name + "[gl4a_i]" : "gl4a_sub_" + name;
            code += " " + f0->ret + " " + name + "(" + (size ? std::string("int gl4a_i") + (params.empty() ? "" : ", ") : "") +
                    f0->params + ") { switch (" + sel + ") {";
            bool is_void = f0->ret == "void";
            for (SubFunc *f : compat)
                code += " case " + std::to_string(f->index) + ": " +
                        (is_void ? f->name + "(" + args + "); return;" : "return " + f->name + "(" + args + ");");
            code += " } " + (is_void ? f0->name + "(" + args + ");" : "return " + f0->name + "(" + args + ");") + " }";
        }
        /* keep everything on one line so that line numbers do not move */
        out += m.prefix().str() + code;
        std::string matched = m[0].str();
        for (char c : matched)
            if (c == '\n')
                out += '\n';
        rest = m.suffix().str();
        meta += "//gl4a-sub-uniform " + name + " " + std::to_string(size) + " " +
                (m[2].matched ? m[2].str() : std::string("-1")) + " " + type + "\n";
        if (size)
            array_uniforms.push_back(name);
    }
    s = out + rest;
    /* calls through subroutine uniform arrays: u[i](args) -> u(i, args) */
    for (const std::string &name : array_uniforms) {
        s = std::regex_replace(s, std::regex("\\b" + name + "\\s*\\[([^\\[\\]]*)\\]\\s*\\(\\s*\\)"), name + "($1)");
        s = std::regex_replace(s, std::regex("\\b" + name + "\\s*\\[([^\\[\\]]*)\\]\\s*\\("), name + "($1, ");
    }
    for (const SubFunc &f : funcs) {
        meta += "//gl4a-sub-func " + f.name + " " + std::to_string(f.index);
        for (const std::string &t : f.types)
            meta += " " + t;
        meta += "\n";
    }
    return s + "\n" + meta;
}

/* Whether a name survives preprocessing: shaders written for several GLSL versions
 * (Firefox's WebRender) mention gl_FragColor in branches that are not compiled. */
static bool used_after_preprocess(GLenum stage, const std::string &src, const char *id)
{
    init_glslang();
    TBuiltInResource res = make_resources();
    glslang::TShader sh(to_lang(stage));
    const char *s = src.c_str();
    sh.setStrings(&s, 1);
    sh.setEnvInput(glslang::EShSourceGlsl, to_lang(stage), glslang::EShClientOpenGL, 100);
    sh.setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
    std::string out;
    glslang::TShader::ForbidIncluder includer;
    if (!sh.preprocess(&res, 110, ENoProfile, false, false, EShMsgDefault, &out, includer))
        return true; /* let the compiler report the problem */
    return uses_identifier(out, id);
}

/* An object-like macro whose body uses 'defined', used in #if: desktop drivers expand
 * it (the result is undefined by the spec but relied on), glslang refuses. Expand it
 * in the #if and #elif lines that follow its definition (lines are kept). */
static std::string expand_defined_macros(const std::string &src)
{
    if (src.find("defined") == std::string::npos)
        return src;
    static const std::regex def("^[ \t]*#[ \t]*define[ \t]+([A-Za-z_][A-Za-z0-9_]*)[ \t]+"
                                "(.*\\bdefined\\b.*)$");
    static const std::regex cond("^[ \t]*#[ \t]*(if|elif)\\b.*$");
    std::vector<std::pair<std::regex, std::string>> macros;
    std::string out;
    size_t pos = 0;
    while (pos <= src.size()) {
        size_t nl = src.find('\n', pos);
        std::string line = src.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        std::smatch m;
        if (std::regex_match(line, m, def))
            macros.push_back({ std::regex("\\b" + m[1].str() + "\\b"), "(" + m[2].str() + ")" });
        else if (!macros.empty() && std::regex_match(line, cond))
            for (const auto &mc : macros)
                line = std::regex_replace(line, mc.first, mc.second);
        out += line;
        if (nl == std::string::npos)
            break;
        out += '\n';
        pos = nl + 1;
    }
    return out;
}

/* Backslash-newline joins lines from GLSL 4.20 on, and desktop drivers accept it at
 * every version (Firefox's WebRender shaders use it with #version 150); glslang
 * refuses it below 4.20. Join the lines here, then re-add the removed newlines after
 * the joined line so later line numbers stay the same. */
static std::string join_line_continuations(const std::string &src)
{
    if (src.find("\\\n") == std::string::npos && src.find("\\\r\n") == std::string::npos)
        return src;
    std::string out;
    out.reserve(src.size());
    int pending = 0;
    for (size_t i = 0; i < src.size(); i++) {
        if (src[i] == '\\' && i + 1 < src.size() &&
            (src[i + 1] == '\n' || (src[i + 1] == '\r' && i + 2 < src.size() && src[i + 2] == '\n'))) {
            i += src[i + 1] == '\r' ? 2 : 1;
            pending++;
            continue;
        }
        out += src[i];
        if (src[i] == '\n') {
            out.append(pending, '\n');
            pending = 0;
        }
    }
    out.append(pending, '\n');
    return out;
}

/* A #version directive that names no desktop GLSL version: left for glslang to report,
 * since rewriting the directive would hide the error. */
static bool bad_version(const VersionInfo &vi)
{
    if (vi.line_start == std::string::npos)
        return false;
    static const int versions[] = { 100, 110, 120, 130, 140, 150, 330, 400, 410, 420, 430, 440, 450, 460 };
    for (int v : versions)
        if (vi.version == v)
            return false;
    return true;
}

/* Compatibility-profile built-ins of GLSL 1.10 - 1.40 (and "compatibility" shaders):
 * vertex attributes alias the generic attributes the fixed-function arrays use
 * (src/compat), state becomes gl4a_ uniforms the compatibility layer fills at draw
 * time, varyings become ordinary in/out variables. gl_TexCoord[n] with a literal n
 * becomes gl4a_TexCoordn, so stages that use different elements still link; legacy
 * vertex shaders declare every color, texture coordinate and fog output. Returns the
 * declarations; src is rewritten in place (line count kept). */
static std::string compat_builtins(GLenum stage, std::string &src)
{
    std::string d;
    const bool vs = stage == GL_VERTEX_SHADER, fs = stage == GL_FRAGMENT_SHADER;
    auto use = [&](const char *id) { return uses_identifier(src, id); };
    if (!vs && !fs)
        return d;

    /* gl_TexCoord: redeclarations dropped, literal elements renamed */
    if (use("gl_TexCoord")) {
        static const std::regex redecl(R"(\b(varying|in|out)\s+vec4\s+gl_TexCoord\s*\[\s*\d*\s*\]\s*;)");
        src = std::regex_replace(src, redecl, "");
        static const std::regex elem(R"(\bgl_TexCoord\s*\[\s*([0-7])\s*\])");
        src = std::regex_replace(src, elem, "gl4a_TexCoord$1");
    }
    bool tc_dynamic = use("gl_TexCoord");
    if (vs) {
        static const char *const attrs[][3] = {
            { "gl_Vertex", "vec4", "0" }, { "gl_Normal", "vec3", "2" }, { "gl_Color", "vec4", "3" },
            { "gl_SecondaryColor", "vec4", "4" }, { "gl_FogCoord", "float", "5" },
        };
        bool ftrans = use("ftransform");
        for (auto &a : attrs)
            if (use(a[0]) || (ftrans && !strcmp(a[0], "gl_Vertex")))
                d += std::string("layout(location = ") + a[2] + ") in " + a[1] + " gl4a_" +
                     (a[0] + 3) + ";\n#define " + a[0] + " gl4a_" + (a[0] + 3) + "\n";
        for (int i = 0; i < 8; i++) {
            std::string n = "gl_MultiTexCoord" + std::to_string(i);
            if (use(n.c_str()))
                d += "layout(location = " + std::to_string(8 + i) + ") in vec4 gl4a_MultiTexCoord" +
                     std::to_string(i) + ";\n#define " + n + " gl4a_MultiTexCoord" +
                     std::to_string(i) + "\n";
        }
        d += "out vec4 gl4a_FrontColor, gl4a_BackColor, gl4a_FrontSecondaryColor, "
             "gl4a_BackSecondaryColor;\nout float gl4a_FogFragCoord;\n";
        for (int i = 0; i < 8; i++)
            d += "out vec4 gl4a_TC" + std::to_string(i) + ";\n#define gl4a_TexCoord" +
                 std::to_string(i) + " gl4a_TC" + std::to_string(i) + "\n";
        d += "#define gl_FrontColor gl4a_FrontColor\n#define gl_BackColor gl4a_BackColor\n"
             "#define gl_FrontSecondaryColor gl4a_FrontSecondaryColor\n"
             "#define gl_BackSecondaryColor gl4a_BackSecondaryColor\n"
             "#define gl_FogFragCoord gl4a_FogFragCoord\n";
        if (use("gl_ClipVertex"))
            d += "vec4 gl4a_ClipVertex;\n#define gl_ClipVertex gl4a_ClipVertex\n";
        if (ftrans)
            d += "#define ftransform() (gl4a_ModelViewProjectionMatrix * gl4a_Vertex)\n";
    } else {
        bool two = false;
        if (use("gl_Color")) {
            d += "in vec4 gl4a_FrontColor, gl4a_BackColor;\n"
                 "#define gl_Color (gl4a_TwoSide != 0 && !gl_FrontFacing ? gl4a_BackColor : "
                 "gl4a_FrontColor)\n";
            two = true;
        }
        if (use("gl_SecondaryColor")) {
            d += "in vec4 gl4a_FrontSecondaryColor, gl4a_BackSecondaryColor;\n"
                 "#define gl_SecondaryColor (gl4a_TwoSide != 0 && !gl_FrontFacing ? "
                 "gl4a_BackSecondaryColor : gl4a_FrontSecondaryColor)\n";
            two = true;
        }
        if (two)
            d += "uniform int gl4a_TwoSide;\n";
        if (use("gl_FogFragCoord"))
            d += "in float gl4a_FogFragCoord;\n#define gl_FogFragCoord gl4a_FogFragCoord\n";
        /* point sprites replace the coordinates of some units with gl_PointCoord */
        bool tc = false;
        for (int i = 0; i < 8; i++) {
            std::string n = "gl4a_TexCoord" + std::to_string(i), v = "gl4a_TC" + std::to_string(i);
            if (use(n.c_str())) {
                d += "in vec4 " + v + ";\n#define " + n + " ((gl4a_CoordReplace & " +
                     std::to_string(1 << i) + ") != 0 ? vec4(gl_PointCoord, 0.0, 1.0) : " + v +
                     ")\n";
                tc = true;
            }
        }
        if (tc)
            d += "uniform int gl4a_CoordReplace;\n";
    }
    if (tc_dynamic) /* indexed with a variable: an array (the other stage must match) */
        d += std::string(vs ? "out" : "in") + " vec4 gl4a_TexCoordA[8];\n"
             "#define gl_TexCoord gl4a_TexCoordA\n";

    /* state */
    bool mvp = use("gl_ModelViewProjectionMatrix") || (vs && use("ftransform"));
    static const char *const mats[] = {
        "ModelViewMatrix", "ProjectionMatrix", "ModelViewProjectionMatrix",
        "ModelViewMatrixInverse", "ProjectionMatrixInverse", "ModelViewProjectionMatrixInverse",
        "ModelViewMatrixTranspose", "ProjectionMatrixTranspose",
        "ModelViewProjectionMatrixTranspose", "ModelViewMatrixInverseTranspose",
        "ProjectionMatrixInverseTranspose", "ModelViewProjectionMatrixInverseTranspose",
    };
    for (const char *m : mats) {
        std::string g = std::string("gl_") + m;
        if (use(g.c_str()) || (mvp && !strcmp(m, "ModelViewProjectionMatrix")))
            d += std::string("uniform mat4 gl4a_") + m + ";\n#define " + g + " gl4a_" + m + "\n";
    }
    static const char *const tmats[] = { "TextureMatrix", "TextureMatrixInverse",
                                         "TextureMatrixTranspose",
                                         "TextureMatrixInverseTranspose" };
    for (const char *m : tmats) {
        std::string g = std::string("gl_") + m;
        if (use(g.c_str()))
            d += std::string("uniform mat4 gl4a_") + m + "[8];\n#define " + g + " gl4a_" + m + "\n";
    }
    if (use("gl_NormalMatrix"))
        d += "uniform mat3 gl4a_NormalMatrix;\n#define gl_NormalMatrix gl4a_NormalMatrix\n";
    if (use("gl_NormalScale"))
        d += "uniform float gl4a_NormalScale;\n#define gl_NormalScale gl4a_NormalScale\n";
    if (use("gl_ClipPlane"))
        d += "uniform vec4 gl4a_ClipPlane[8];\n#define gl_ClipPlane gl4a_ClipPlane\n";
    if (use("gl_TextureEnvColor"))
        d += "uniform vec4 gl4a_TextureEnvColor[8];\n#define gl_TextureEnvColor gl4a_TextureEnvColor\n";
    for (const char *k : { "Eye", "Object" })
        for (const char *c : { "S", "T", "R", "Q" }) {
            std::string g = std::string("gl_") + k + "Plane" + c;
            if (use(g.c_str()))
                d += std::string("uniform vec4 gl4a_") + k + "Plane" + c + "[8];\n#define " + g +
                     " gl4a_" + k + "Plane" + c + "\n";
        }
    auto struct_use = [&](const char *type, const char *body, std::initializer_list<const char *> vars) {
        bool any = use((std::string("gl_") + type).c_str());
        for (const char *v : vars)
            any |= use(v);
        if (!any)
            return;
        d += std::string("struct gl4a_") + type + " {" + body + "};\n#define gl_" + type +
             " gl4a_" + type + "\n";
    };
    struct_use("MaterialParameters",
               "vec4 emission; vec4 ambient; vec4 diffuse; vec4 specular; float shininess;",
               { "gl_FrontMaterial", "gl_BackMaterial" });
    struct_use("LightSourceParameters",
               "vec4 ambient; vec4 diffuse; vec4 specular; vec4 position; vec4 halfVector; "
               "vec3 spotDirection; float spotExponent; float spotCutoff; float spotCosCutoff; "
               "float constantAttenuation; float linearAttenuation; float quadraticAttenuation;",
               { "gl_LightSource" });
    struct_use("LightModelParameters", "vec4 ambient;", { "gl_LightModel" });
    struct_use("LightModelProducts", "vec4 sceneColor;",
               { "gl_FrontLightModelProduct", "gl_BackLightModelProduct" });
    struct_use("LightProducts", "vec4 ambient; vec4 diffuse; vec4 specular;",
               { "gl_FrontLightProduct", "gl_BackLightProduct" });
    struct_use("FogParameters", "vec4 color; float density; float start; float end; float scale;",
               { "gl_Fog" });
    struct_use("PointParameters",
               "float size; float sizeMin; float sizeMax; float fadeThresholdSize; "
               "float distanceConstantAttenuation; float distanceLinearAttenuation; "
               "float distanceQuadraticAttenuation;",
               { "gl_Point" });
    static const char *const vars[][3] = {
        { "gl_FrontMaterial", "MaterialParameters", "" },
        { "gl_BackMaterial", "MaterialParameters", "" },
        { "gl_LightSource", "LightSourceParameters", "[8]" },
        { "gl_LightModel", "LightModelParameters", "" },
        { "gl_FrontLightModelProduct", "LightModelProducts", "" },
        { "gl_BackLightModelProduct", "LightModelProducts", "" },
        { "gl_FrontLightProduct", "LightProducts", "[8]" },
        { "gl_BackLightProduct", "LightProducts", "[8]" },
        { "gl_Fog", "FogParameters", "" },
        { "gl_Point", "PointParameters", "" },
    };
    for (auto &v : vars)
        if (use(v[0]))
            d += std::string("uniform gl4a_") + v[1] + " gl4a_" + (v[0] + 3) + v[2] +
                 ";\n#define " + v[0] + " gl4a_" + (v[0] + 3) + "\n";
    static const char *const consts[][2] = {
        { "gl_MaxLights", "8" }, { "gl_MaxClipPlanes", "8" }, { "gl_MaxTextureUnits", "8" },
        { "gl_MaxTextureCoords", "8" },
    };
    for (auto &c : consts)
        if (use(c[0]))
            d += std::string("#define ") + c[0] + " " + c[1] + "\n";
    return d;
}

std::string prepare_source(GLenum stage, std::string src)
{
    VersionInfo vi = find_version(src);
    if (vi.es || bad_version(vi))
        return src; /* GLSL ES source: handed to the driver as-is */
    if (vi.version < 420)
        src = join_line_continuations(src);
    src = expand_defined_macros(src);
    /* glslang hides gl_NumSamples when generating SPIR-V; restored after SPIRV-Cross */
    const bool num_samples = stage == GL_FRAGMENT_SHADER && uses_identifier(src, "gl_NumSamples");
    if (vi.version < 460 && vi.line_start != std::string::npos &&
        (uses_identifier(src, "gl_BaseVertexARB") || uses_identifier(src, "gl_BaseInstanceARB") ||
         uses_identifier(src, "gl_DrawIDARB"))) {
        /* glslang declares the ARB_shader_draw_parameters built-ins only for
         * GLSL 4.50+: use their GLSL 4.60 names (same line count kept) */
        src = std::regex_replace(src, std::regex("\\bgl_(BaseVertex|BaseInstance|DrawID)ARB\\b"),
                                 "gl_$1");
        src = std::regex_replace(src, std::regex("#[ \t]*extension[ \t]+GL_ARB_shader_draw_parameters[^\n]*"), "");
        src.replace(vi.line_start, vi.line_end - vi.line_start,
                    vi.compat ? "#version 460 compatibility" : "#version 460 core");
        vi = find_version(src);
    }
    if (src.find("GL_ARB_cull_distance") != std::string::npos) {
        /* glslang only knows gl_CullDistance as part of GLSL 4.50, and refuses to define
         * the GL_ name; settle its uses here (lines kept) */
        static const std::regex directive("#[ \\t]*extension[ \\t]+GL_ARB_cull_distance[^\\n]*");
        static const std::regex ifndef_("#[ \\t]*ifndef[ \\t]+GL_ARB_cull_distance\\b");
        static const std::regex ifdef_("#[ \\t]*ifdef[ \\t]+GL_ARB_cull_distance\\b");
        static const std::regex defined_("\\bdefined[ \\t]*\\(?[ \\t]*GL_ARB_cull_distance[ \\t]*\\)?");
        static const std::regex name("\\bGL_ARB_cull_distance\\b");
        src = std::regex_replace(src, directive, "");
        src = std::regex_replace(src, ifndef_, "#if 0");
        src = std::regex_replace(src, ifdef_, "#if 1");
        src = std::regex_replace(src, defined_, "1");
        src = std::regex_replace(src, name, "1");
        vi = find_version(src);
        if (vi.version < 450 && vi.line_start != std::string::npos) {
            src.replace(vi.line_start, vi.line_end - vi.line_start, "#version 450 core");
            vi = find_version(src);
        }
    }
    if (uses_identifier(src, "subroutine"))
        src = lower_subroutines(src);
    if (stage != GL_FRAGMENT_SHADER && stage != GL_COMPUTE_SHADER &&
        uses_identifier(src, "gl_PerVertex")) {
        /* A redeclared gl_PerVertex only narrows the built-ins, but glslang then fails
         * to link it against a neighbour stage that has more of them; desktop drivers
         * accept that. Use the implicit blocks (newlines kept, so line numbers stay). */
        static const std::regex block("\\b(in|out)\\s+gl_PerVertex\\s*\\{[^{}]*\\}\\s*"
                                      "(gl_in|gl_out)?\\s*(\\[[^\\]]*\\])?\\s*;");
        std::smatch mt;
        std::string out;
        std::string rest = src;
        while (std::regex_search(rest, mt, block)) {
            std::string blank = mt.str();
            bool qualified = blank.find("invariant") != std::string::npos ||
                             blank.find("layout") != std::string::npos ||
                             blank.find("precise") != std::string::npos;
            if (!qualified)
                for (char &c : blank)
                    if (c != '\n')
                        c = ' ';
            out += mt.prefix().str() + blank;
            rest = mt.suffix().str();
        }
        src = out + rest;
    }
    bool legacy = vi.version < 330 || vi.compat;
    bool frag_data = stage == GL_FRAGMENT_SHADER && uses_identifier(src, "gl_FragData") &&
                     used_after_preprocess(stage, src, "gl_FragData");
    bool frag_color = stage == GL_FRAGMENT_SHADER &&
                      (frag_data || (uses_identifier(src, "gl_FragColor") &&
                                     used_after_preprocess(stage, src, "gl_FragColor")));
    if (!legacy && !frag_color && !num_samples)
        return src;

    std::string pre;
    int ver = vi.version < 330 ? 330 : vi.version;
    pre += "#version " + std::to_string(ver) + " core\n";
    if (legacy) {
        pre += "#define texture1D texture\n#define texture2D texture\n#define texture3D texture\n"
               "#define textureCube texture\n#define texture2DRect texture\n"
               "#define texture1DProj textureProj\n#define texture2DProj textureProj\n"
               "#define texture3DProj textureProj\n#define texture1DLod textureLod\n"
               "#define texture2DLod textureLod\n#define texture3DLod textureLod\n"
               "#define textureCubeLod textureLod\n#define texture2DProjLod textureProjLod\n"
               "#define texture2DGrad textureGrad\n#define shadow1D(s, c) vec4(texture(s, c))\n"
               "#define shadow2D(s, c) vec4(texture(s, c))\n"
               "#define shadow2DProj(s, c) vec4(textureProj(s, c))\n"
               "#define shadow2DRect(s, c) vec4(texture(s, c))\n";
        if (stage == GL_VERTEX_SHADER)
            pre += "#define attribute in\n#define varying out\n";
        else if (stage == GL_FRAGMENT_SHADER)
            pre += "#define varying in\n";
        pre += compat_builtins(stage, src);
    }
    if (num_samples)
        pre += "uniform int gl4a_NumSamples;\n#define gl_NumSamples gl4a_NumSamples\n";
    if (frag_color) {
        if (frag_data)
            pre += "layout(location = 0) out vec4 gl4a_FragData[8];\n#define gl_FragData gl4a_FragData\n";
        else
            pre += "layout(location = 0) out vec4 gl4a_FragColor;\n#define gl_FragColor gl4a_FragColor\n";
    }
    std::string body;
    int next_line;
    if (vi.line_start != std::string::npos) {
        body = src.substr(vi.line_end < src.size() ? vi.line_end + 1 : src.size());
        next_line = vi.line_number + 1;
        /* keep anything (comments) that preceded #version */
        std::string head = src.substr(0, vi.line_start);
        for (char &c : head)
            if (c != '\n') c = ' ';
        (void)head;
    } else {
        body = src;
        next_line = 1;
    }
    pre += "#line " + std::to_string(next_line) + "\n";
    return pre + body;
}

/* ------------------------------------------------------------ SPIRV-Cross */

class Xlate : public CompilerGLSL {
public:
    explicit Xlate(std::vector<uint32_t> spv) : CompilerGLSL(std::move(spv)) {}

    /* the name the generated GLSL uses for an id (generated for unnamed ones) */
    std::string emitted_name(uint32_t id) { return to_name(id); }

    /* Removes initializers of loose uniforms and returns their values. */
    void take_uniform_initializers(std::vector<gl4a_uniform_init> &out)
    {
        ir.for_each_typed_id<SPIRVariable>([&](uint32_t id, SPIRVariable &var) {
            if (var.storage != spv::StorageClassUniformConstant || !var.initializer)
                return;
            auto *c = maybe_get<SPIRConstant>(var.initializer);
            const SPIRType &type = get<SPIRType>(var.basetype);
            gl4a_uniform_init u = {};
            if (c && type.array.empty() && type.basetype != SPIRType::Struct) {
                u.name = dup_string(get_name(id));
                u.columns = (int)type.columns;
                u.rows = (int)type.vecsize;
                switch (type.basetype) {
                case SPIRType::Float: u.kind = GL4A_UNI_FLOAT; break;
                case SPIRType::Int: u.kind = GL4A_UNI_INT; break;
                case SPIRType::UInt: u.kind = GL4A_UNI_UINT; break;
                case SPIRType::Boolean: u.kind = GL4A_UNI_BOOL; break;
                default: free(u.name); u.name = nullptr; break;
                }
                if (u.name) {
                    for (uint32_t col = 0; col < type.columns; col++)
                        for (uint32_t row = 0; row < type.vecsize; row++) {
                            int k = col * type.vecsize + row;
                            if (k >= 16) continue;
                            if (u.kind == GL4A_UNI_FLOAT)
                                u.v.f[k] = c->scalar_f32(col, row);
                            else
                                u.v.u[k] = c->scalar(col, row);
                        }
                    out.push_back(u);
                }
            }
            var.initializer = 0;
        });
    }

    std::string glsl_type(uint32_t type_id, uint32_t var_id)
    {
        const SPIRType &t = get<SPIRType>(type_id);
        return type_to_glsl(t, var_id);
    }
    std::string glsl_array(uint32_t type_id, uint32_t var_id)
    {
        const SPIRType &t = get<SPIRType>(type_id);
        return type_to_array_glsl(t, var_id);
    }

    /* Clears execution modes ES cannot express. */
    void strip_unsupported_modes()
    {
        unset_execution_mode(spv::ExecutionModeDepthGreater);
        unset_execution_mode(spv::ExecutionModeDepthLess);
        unset_execution_mode(spv::ExecutionModeDepthUnchanged);
        unset_execution_mode(spv::ExecutionModeOriginUpperLeft);
        unset_execution_mode(spv::ExecutionModePixelCenterInteger);
    }
};

/* SPIRV-Cross sanitizes identifiers that are reserved in GLSL ES (e.g. names
 * containing "__"). GLSL ES only reserves them, so restore the application's
 * names to keep name-based reflection (glGetUniformLocation etc.) working. */
/* Functions named like built-ins of ES extensions some front-ends predeclare
 * unconditionally (glslang: GL_INTEL_shader_integer_functions2) are renamed;
 * ES itself has no built-in of these names, so every call is the user's. */
void avoid_extension_builtins(std::string &glsl)
{
    static const char *names[] = { "average", "averageRounded", "addSaturate", "subtractSaturate",
                                   "multiply32x16", "absoluteDifference", "countLeadingZeros",
                                   "countTrailingZeros" };
    for (const char *n : names)
        if (glsl.find(n) != std::string::npos)
            glsl = std::regex_replace(glsl, std::regex(std::string("\\b") + n + "(\\s*\\()"),
                                      std::string("gl4a_") + n + "$1");
}

void restore_original_names(Xlate &c, const std::vector<uint32_t> &spv, std::string &glsl)
{
    auto lit = [&](size_t start, size_t end) {
        std::string out;
        for (size_t i = start; i < end; i++)
            for (int b = 0; b < 4; b++) {
                char ch = char((spv[i] >> (8 * b)) & 0xff);
                if (!ch)
                    return out;
                out += ch;
            }
        return out;
    };
    /* Interface objects: global variables of interface storage classes, and the
     * struct types behind them (block names and member names). */
    std::set<uint32_t> iface_ids, iface_types;
    std::map<uint32_t, uint32_t> pointee;
    std::map<uint32_t, std::vector<uint32_t>> struct_members;
    std::map<uint32_t, std::string> names;
    std::map<std::string, int> name_count;
    std::vector<std::tuple<uint32_t, uint32_t, std::string>> member_names;
    for (size_t i = 5; i < spv.size();) {
        uint32_t n = spv[i] >> 16, op = spv[i] & 0xffff;
        if (!n)
            break;
        if (op == spv::OpFunction)
            break; /* only the module-level declarations matter */
        if (op == spv::OpName && n >= 3) {
            names[spv[i + 1]] = lit(i + 2, i + n);
            name_count[names[spv[i + 1]]]++;
        } else if (op == spv::OpMemberName && n >= 4) {
            member_names.emplace_back(spv[i + 1], spv[i + 2], lit(i + 3, i + n));
        } else if (op == spv::OpTypePointer && n >= 4) {
            pointee[spv[i + 1]] = spv[i + 3];
        } else if (op == spv::OpTypeStruct) {
            struct_members[spv[i + 1]].assign(spv.begin() + i + 2, spv.begin() + i + n);
        } else if ((op == spv::OpTypeArray || op == spv::OpTypeRuntimeArray) && n >= 3) {
            pointee[spv[i + 1]] = spv[i + 2]; /* element type */
        } else if (op == spv::OpVariable && n >= 4) {
            uint32_t sc = spv[i + 3];
            if (sc == spv::StorageClassUniform || sc == spv::StorageClassUniformConstant ||
                sc == spv::StorageClassInput || sc == spv::StorageClassOutput ||
                sc == spv::StorageClassStorageBuffer) {
                iface_ids.insert(spv[i + 2]);
                /* walk pointer/array types down to structs, recursively */
                std::vector<uint32_t> work = { spv[i + 1] };
                while (!work.empty()) {
                    uint32_t t = work.back();
                    work.pop_back();
                    if (iface_types.count(t))
                        continue;
                    iface_types.insert(t);
                    if (pointee.count(t))
                        work.push_back(pointee[t]);
                    if (struct_members.count(t))
                        for (uint32_t m : struct_members[t])
                            work.push_back(m);
                }
            }
        }
        i += n;
    }
    std::map<std::string, std::string> renames;
    auto consider = [&](const std::string &cur, const std::string &orig) {
        if (orig.empty() || cur.empty() || cur == orig || orig.compare(0, 3, "gl_") == 0 ||
            orig.find('(') != std::string::npos || cur.compare(0, 5, "gl4a_") == 0)
            return;
        renames[cur] = orig;
    };
    for (uint32_t id : iface_ids)
        if (names.count(id) && name_count[names[id]] == 1)
            consider(c.get_name(id), names[id]);
    for (uint32_t t : iface_types)
        if (struct_members.count(t) && names.count(t) && name_count[names[t]] == 1)
            consider(c.get_name(t), names[t]);
    for (auto &m : member_names)
        if (iface_types.count(std::get<0>(m)))
            consider(c.get_member_name(std::get<0>(m), std::get<1>(m)), std::get<2>(m));
    for (auto &r : renames)
        glsl = std::regex_replace(glsl, std::regex("\\b" + r.first + "\\b"), r.second);
}

/* GL reports the members of a block without instance name as plain <member>, but
 * SPIRV-Cross names every instance (the driver would report <block>.<member>). */
void strip_anonymous_blocks(Xlate &c, const std::vector<uint32_t> &spv, std::string &glsl)
{
    std::map<uint32_t, std::string> names;
    std::map<uint32_t, uint32_t> pointee;
    std::set<uint32_t> blocks;
    std::vector<uint32_t> vars;
    for (size_t i = 5; i < spv.size();) {
        uint32_t n = spv[i] >> 16, op = spv[i] & 0xffff;
        if (!n || op == spv::OpFunction)
            break;
        if (op == spv::OpName && n >= 3) {
            names[spv[i + 1]] = reinterpret_cast<const char *>(&spv[i + 2]);
        } else if (op == spv::OpTypePointer && n >= 4) {
            pointee[spv[i + 1]] = spv[i + 3];
        } else if (op == spv::OpDecorate && n >= 3 &&
                   (spv[i + 2] == spv::DecorationBlock || spv[i + 2] == spv::DecorationBufferBlock)) {
            blocks.insert(spv[i + 1]);
        } else if (op == spv::OpVariable && n >= 4 &&
                   (spv[i + 3] == spv::StorageClassUniform ||
                    spv[i + 3] == spv::StorageClassStorageBuffer) &&
                   blocks.count(pointee[spv[i + 1]])) {
            vars.push_back(spv[i + 2]);
        }
        i += n;
    }
    for (uint32_t id : vars) {
        if (!names[id].empty())
            continue;
        std::string inst = c.emitted_name(id);
        glsl = std::regex_replace(glsl, std::regex("\\}\\s*" + inst + "\\s*;"), "};");
        glsl = std::regex_replace(glsl, std::regex("\\b" + inst + "\\."), "");
    }
}

/* glslang has no shared or packed block layouts when generating SPIR-V; GL lets the
 * implementation lay them out as it likes, so they become std140. */
void rewrite_block_layouts(std::string &src)
{
    if (src.find("shared") == std::string::npos && src.find("packed") == std::string::npos)
        return;
    static const std::regex layout_re("\\blayout\\s*\\([^)]*\\)");
    static const std::regex word_re("\\b(shared|packed)\\b");
    std::string out;
    auto last = src.cbegin();
    for (std::sregex_iterator it(src.cbegin(), src.cend(), layout_re), end; it != end; ++it) {
        out.append(last, (*it)[0].first);
        out += std::regex_replace(it->str(), word_re, "std140");
        last = (*it)[0].second;
    }
    out.append(last, src.cend());
    src = std::move(out);
}

struct Interp {
    bool flat = false, centroid = false, sample = false;
};

bool is_integer_type(const SPIRType &t)
{
    return t.basetype == SPIRType::Int || t.basetype == SPIRType::UInt ||
           t.basetype == SPIRType::Int64 || t.basetype == SPIRType::UInt64 ||
           t.basetype == SPIRType::Boolean;
}

/* True if the type is or contains (through structs) an integer component. */
bool contains_integer(const CompilerGLSL &c, const SPIRType &t)
{
    if (is_integer_type(t))
        return true;
    if (t.basetype == SPIRType::Struct)
        for (uint32_t m : t.member_types)
            if (contains_integer(c, c.get_type(m)))
                return true;
    return false;
}

/* A noperspective varying emulated with perspective-correct interpolation:
 * the last pre-rasterization stage outputs value * w (and w), the fragment
 * shader divides by the interpolated w, which yields screen-linear values. */
struct NpVar {
    std::string expr; /* access expression: name, or block instance '.' member */
    unsigned array;   /* array size, 0 if not an array */
};

struct StageOut {
    GLenum stage;
    std::vector<uint32_t> spirv;
    std::string essl;
    std::vector<NpVar> np; /* noperspective outputs (pre-raster) or inputs (fragment) */
};

bool driver_has_noperspective()
{
    return gl4a_has_es_ext("GL_NV_shader_noperspective_interpolation");
}

/* Strips NoPerspective from interface variables and block members (GLSL ES has
 * no such qualifier) and returns those whose name is in want (all if null). */
template <class C>
std::vector<NpVar> take_noperspective(C &c,
                                      const spirv_cross::SmallVector<spirv_cross::Resource> &vars,
                                      const std::set<std::string> *want)
{
    std::vector<NpVar> out;
    for (auto &v : vars) {
        const SPIRType &t = c.get_type(v.type_id);
        std::string name = c.get_name(v.id).empty() ? v.name : c.get_name(v.id);
        if (c.has_decoration(t.self, spv::DecorationBlock)) {
            for (uint32_t i = 0; i < t.member_types.size(); i++) {
                if (!c.has_member_decoration(t.self, i, spv::DecorationNoPerspective))
                    continue;
                c.unset_member_decoration(t.self, i, spv::DecorationNoPerspective);
                std::string m = c.get_member_name(t.self, i);
                const SPIRType &mt = c.get_type(t.member_types[i]);
                if (!want || want->count(m))
                    out.push_back({ c.emitted_name(v.id) + "." + m,
                                    mt.array.empty() ? 0u : mt.array[0] });
            }
            continue;
        }
        if (!c.has_decoration(v.id, spv::DecorationNoPerspective))
            continue;
        c.unset_decoration(v.id, spv::DecorationNoPerspective);
        if (!want || want->count(name))
            out.push_back({ name, t.array.empty() ? 0u : t.array[0] });
    }
    return out;
}

void replace_all(std::string &s, const std::string &from, const std::string &to)
{
    for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size()))
        s.replace(p, from.size(), to);
}

/* Wraps main() so code can run after the original body. */
bool wrap_main(std::string &s, const std::string &prologue, const std::string &epilogue)
{
    size_t p = s.find("void main()\n{");
    if (p == std::string::npos)
        return false;
    if (s.find("void gl4a_main()") != std::string::npos) {
        /* already wrapped: extend the wrapper around the gl4a_main() call */
        size_t call = s.find("    gl4a_main();\n", p);
        if (call == std::string::npos)
            return false;
        s.insert(call + strlen("    gl4a_main();\n"), epilogue);
        s.insert(call, prologue);
        return true;
    }
    s.replace(p, strlen("void main()"), "void gl4a_main()");
    s += "void main()\n{\n" + prologue + "    gl4a_main();\n" + epilogue + "}\n";
    return true;
}

/* Inserts declarations after the #version / #extension / precision header and the
 * invariant redeclarations of built-ins, which must come before helpers use them. */
void insert_decls(std::string &s, const std::string &decls)
{
    size_t pos = 0, p;
    while ((p = s.find('\n', pos)) != std::string::npos) {
        std::string line = s.substr(pos, p - pos);
        if (line.rfind("#version", 0) == 0 || line.rfind("#extension", 0) == 0 ||
            line.rfind("precision ", 0) == 0 || line.rfind("invariant gl_", 0) == 0 ||
            line.empty())
            pos = p + 1;
        else
            break;
    }
    s.insert(pos, decls);
}

/* ESSL 3.10 needs explicit extensions for features that are core in 3.20;
 * SPIRV-Cross does not request all of them. */
void add_es31_extensions(std::string &s)
{
    if (gl4a_caps.essl_version >= 320)
        return;
    static const struct { const char *pattern; const char *ext; const char *alt; } table[] = {
        { "\\b[iu]?(samplerCubeArray(Shadow)?|imageCubeArray)\\b", "GL_EXT_texture_cube_map_array",
          "GL_OES_texture_cube_map_array" },
        { "\\b[iu]?sampler2DMSArray\\b", "GL_OES_texture_storage_multisample_2d_array", nullptr },
        { "\\bgl_(SampleID|SamplePosition|SampleMaskIn|SampleMask)\\b", "GL_OES_sample_variables",
          nullptr },
        { "\\binterpolateAt(Centroid|Sample|Offset)\\b", "GL_OES_shader_multisample_interpolation",
          nullptr },
        { "\\b[iu]?(samplerBuffer|imageBuffer)\\b", "GL_EXT_texture_buffer", "GL_OES_texture_buffer" },
        { "\\b(textureGatherOffsets|fma)\\b", "GL_EXT_gpu_shader5", "GL_OES_gpu_shader5" },
        { "\\bgl_PrimitiveID\\b|\\bgl_Layer\\b", "GL_EXT_geometry_shader", "GL_OES_geometry_shader" },
    };
    std::string exts;
    for (const auto &e : table) {
        if (s.find(std::string("#extension ") + e.ext) != std::string::npos ||
            (e.alt && s.find(std::string("#extension ") + e.alt) != std::string::npos))
            continue;
        if (!std::regex_search(s, std::regex(e.pattern)))
            continue;
        const char *ext = gl4a_has_es_ext(e.ext) ? e.ext : e.alt && gl4a_has_es_ext(e.alt) ? e.alt : e.ext;
        exts += std::string("#extension ") + ext + " : require\n";
    }
    if (exts.empty())
        return;
    size_t p = s.find('\n');
    s.insert(p == std::string::npos ? s.size() : p + 1, exts);
}

/* Fixed-function blending evaluated in the fragment shader (dual-source blending
 * on drivers without EXT_blend_func_extended). gl4a_BlendFunc = (srcRGB, dstRGB,
 * srcA, dstA), gl4a_BlendEq = (enabled, eqRGB, eqA). */
const char *shader_blend_decls =
    "layout(location = 0) inout highp vec4 gl4a_FragOut;\n"
    "uniform highp ivec4 gl4a_BlendFunc;\n"
    "uniform highp ivec3 gl4a_BlendEq;\n"
    "uniform highp vec4 gl4a_BlendColor;\n"
    "vec3 gl4a_frgb(int f, vec4 s, vec4 s1, vec4 d) {\n"
    "  if (f == 0) return vec3(0.0); if (f == 1) return vec3(1.0);\n"
    "  if (f == 0x300) return s.rgb; if (f == 0x301) return 1.0 - s.rgb;\n"
    "  if (f == 0x302) return vec3(s.a); if (f == 0x303) return vec3(1.0 - s.a);\n"
    "  if (f == 0x304) return vec3(d.a); if (f == 0x305) return vec3(1.0 - d.a);\n"
    "  if (f == 0x306) return d.rgb; if (f == 0x307) return 1.0 - d.rgb;\n"
    "  if (f == 0x308) return vec3(min(s.a, 1.0 - d.a));\n"
    "  if (f == 0x8001) return gl4a_BlendColor.rgb; if (f == 0x8002) return 1.0 - gl4a_BlendColor.rgb;\n"
    "  if (f == 0x8003) return vec3(gl4a_BlendColor.a); if (f == 0x8004) return vec3(1.0 - gl4a_BlendColor.a);\n"
    "  if (f == 0x88F9) return s1.rgb; if (f == 0x88FA) return 1.0 - s1.rgb;\n"
    "  if (f == 0x8589) return vec3(s1.a); if (f == 0x88FB) return vec3(1.0 - s1.a);\n"
    "  return vec3(1.0);\n"
    "}\n"
    "float gl4a_fa(int f, vec4 s, vec4 s1, vec4 d) {\n"
    "  if (f == 0) return 0.0; if (f == 1 || f == 0x308) return 1.0;\n"
    "  if (f == 0x300 || f == 0x302) return s.a; if (f == 0x301 || f == 0x303) return 1.0 - s.a;\n"
    "  if (f == 0x304 || f == 0x306) return d.a; if (f == 0x305 || f == 0x307) return 1.0 - d.a;\n"
    "  if (f == 0x8001 || f == 0x8003) return gl4a_BlendColor.a;\n"
    "  if (f == 0x8002 || f == 0x8004) return 1.0 - gl4a_BlendColor.a;\n"
    "  if (f == 0x88F9 || f == 0x8589) return s1.a; if (f == 0x88FA || f == 0x88FB) return 1.0 - s1.a;\n"
    "  return 1.0;\n"
    "}\n"
    "float gl4a_eq(int e, float s, float d) {\n"
    "  if (e == 0x800A) return s - d; if (e == 0x800B) return d - s;\n"
    "  if (e == 0x8007) return min(s, d); if (e == 0x8008) return max(s, d);\n"
    "  return s + d;\n"
    "}\n"
    "vec4 gl4a_blend(vec4 s, vec4 s1, vec4 d) {\n"
    "  if (gl4a_BlendEq.x == 0) return s;\n"
    "  s = clamp(s, 0.0, 1.0); s1 = clamp(s1, 0.0, 1.0);\n"
    "  vec3 sf = gl4a_frgb(gl4a_BlendFunc.x, s, s1, d), df = gl4a_frgb(gl4a_BlendFunc.y, s, s1, d);\n"
    "  float sa = gl4a_fa(gl4a_BlendFunc.z, s, s1, d), da = gl4a_fa(gl4a_BlendFunc.w, s, s1, d);\n"
    "  bool mm = gl4a_BlendEq.y == 0x8007 || gl4a_BlendEq.y == 0x8008;\n"
    "  vec3 rgb = vec3(gl4a_eq(gl4a_BlendEq.y, mm ? s.r : s.r * sf.r, mm ? d.r : d.r * df.r),\n"
    "                  gl4a_eq(gl4a_BlendEq.y, mm ? s.g : s.g * sf.g, mm ? d.g : d.g * df.g),\n"
    "                  gl4a_eq(gl4a_BlendEq.y, mm ? s.b : s.b * sf.b, mm ? d.b : d.b * df.b));\n"
    "  bool mma = gl4a_BlendEq.z == 0x8007 || gl4a_BlendEq.z == 0x8008;\n"
    "  float a = gl4a_eq(gl4a_BlendEq.z, mma ? s.a : s.a * sa, mma ? d.a : d.a * da);\n"
    "  return clamp(vec4(rgb, a), 0.0, 1.0);\n"
    "}\n";

const char *logic_op_decls =
    "uniform highp int gl4a_LogicOp;\n"
    "uvec4 gl4a_logic(uvec4 s, uvec4 d) {\n"
    "  uvec4 r;\n"
    "  int op = gl4a_LogicOp;\n"
    "  if (op == 0x1500) r = uvec4(0u); else if (op == 0x1501) r = s & d;\n"
    "  else if (op == 0x1502) r = s & ~d; else if (op == 0x1504) r = ~s & d;\n"
    "  else if (op == 0x1505) r = d; else if (op == 0x1506) r = s ^ d;\n"
    "  else if (op == 0x1507) r = s | d; else if (op == 0x1508) r = ~(s | d);\n"
    "  else if (op == 0x1509) r = ~(s ^ d); else if (op == 0x150A) r = ~d;\n"
    "  else if (op == 0x150B) r = s | ~d; else if (op == 0x150C) r = ~s;\n"
    "  else if (op == 0x150D) r = ~s | d; else if (op == 0x150E) r = ~(s & d);\n"
    "  else if (op == 0x150F) r = uvec4(255u); else r = s;\n"
    "  return r & uvec4(255u);\n"
    "}\n";

/* Emulated viewport arrays (see core/viewport.c): the geometry shader maps each
 * vertex from its viewport into the bounding box the driver viewport covers. */
const char *viewport_gs_decls =
    "flat out highp int gl4a_Vpi;\n"
    "highp int gl4a_vpi_v = 0;\n"
    "uniform highp vec4 gl4a_VpXform[16];\n"
    "uniform highp vec2 gl4a_VpDepth[16];\n"
    "void gl4a_vp_emit() {\n"
    "    gl4a_Vpi = clamp(gl4a_vpi_v, 0, 15);\n"
    "    highp vec4 t = gl4a_VpXform[gl4a_Vpi];\n"
    "    gl_Position.xy = gl_Position.xy * t.xz + gl_Position.w * t.yw;\n"
    "    gl_Position.z = gl_Position.z * gl4a_VpDepth[gl4a_Vpi].x + gl_Position.w * gl4a_VpDepth[gl4a_Vpi].y;\n"
    "}\n";
const char *viewport_fs_decls =
    "flat in highp int gl4a_Vpi;\n"
    "uniform highp vec4 gl4a_VpRect[16];\n";
const char *viewport_fs_prologue =
    "    highp vec4 gl4a_r = gl4a_VpRect[gl4a_Vpi];\n"
    "    if (gl_FragCoord.x < gl4a_r.x || gl_FragCoord.y < gl4a_r.y ||\n"
    "        gl_FragCoord.x >= gl4a_r.z || gl_FragCoord.y >= gl4a_r.w) discard;\n";

const char *depth_clamp_fs_decls =
    "in highp vec2 gl4a_ZW;\n"
    "uniform highp vec4 gl4a_DepthParams;\n" /* near, far, offset factor, offset units */
    "highp float gl4a_FragZ;\n";

const char *depth_clamp_prologue =
    "    gl4a_FragZ = (gl4a_ZW.x / gl4a_ZW.y) * 0.5 * (gl4a_DepthParams.y - gl4a_DepthParams.x)"
    " + 0.5 * (gl4a_DepthParams.y + gl4a_DepthParams.x);\n"
    "    gl_FragDepth = gl4a_FragZ + gl4a_DepthParams.z * max(abs(dFdx(gl4a_FragZ)), "
    "abs(dFdy(gl4a_FragZ))) + gl4a_DepthParams.w;\n";

const char *depth_clamp_epilogue =
    "    gl_FragDepth = clamp(gl_FragDepth, min(gl4a_DepthParams.x, gl4a_DepthParams.y), "
    "max(gl4a_DepthParams.x, gl4a_DepthParams.y));\n";

struct VaryingInfo {
    std::string name, type, array, qual;
};

/* Pass-through geometry shader that rotates each primitive so the first vertex
 * becomes the last (= ES provoking) vertex; winding is preserved. */
std::string first_vertex_gs(const std::vector<VaryingInfo> &vars, bool lines, bool depth_clamp)
{
    std::string g = "#version " + std::to_string(gl4a_caps.essl_version) + " es\n";
    if (gl4a_caps.essl_version < 320)
        g += "#extension GL_EXT_geometry_shader : require\n";
    g += "precision highp float;\nprecision highp int;\n";
    g += lines ? "layout(lines) in;\nlayout(line_strip, max_vertices = 2) out;\n"
               : "layout(triangles) in;\nlayout(triangle_strip, max_vertices = 3) out;\n";
    for (const VaryingInfo &v : vars) {
        g += v.qual + "in " + v.type + " gl4a_v_" + v.name + "[]" + v.array + ";\n";
        g += v.qual + "out " + v.type + " " + v.name + v.array + ";\n";
    }
    if (depth_clamp)
        g += "out highp vec2 gl4a_ZW;\n";
    int n = lines ? 2 : 3;
    g += "void main() {\n  for (int k = 0; k < " + std::to_string(n) + "; k++) {\n";
    g += "    int i = (k + 1) % " + std::to_string(n) + ";\n";
    g += "    gl_Position = gl_in[i].gl_Position;\n    gl_PrimitiveID = gl_PrimitiveIDIn;\n";
    for (const VaryingInfo &v : vars)
        g += "    " + v.name + " = gl4a_v_" + v.name + "[i];\n";
    if (depth_clamp)
        g += "    gl4a_ZW = gl_Position.zw; gl_Position.z = 0.0;\n";
    g += "    EmitVertex();\n  }\n  EndPrimitive();\n}\n";
    return g;
}

} // namespace

/* ------------------------------------------------------------ C interface */

extern "C" char *gl4a_glsl_prepare(GLenum stage, const char *const *strings, const GLint *lengths,
                                   int count)
{
    std::string src;
    for (int i = 0; i < count; i++) {
        if (!strings[i])
            continue;
        if (lengths && lengths[i] >= 0)
            src.append(strings[i], lengths[i]);
        else
            src.append(strings[i]);
    }
    return dup_string(prepare_source(stage, src));
}

static bool is_es_source(const char *src)
{
    VersionInfo vi = find_version(src);
    return vi.es || vi.version == 100;
}

extern "C" bool gl4a_glsl_compile_check(GLenum stage, const char *source, char **log)
{
    init_glslang();
    if (is_es_source(source)) {
        /* GLSL ES (ARB_ES3_compatibility) goes to the driver unchanged; let it
         * validate now so compile status and logs are accurate. */
        GLuint s = gl4a_es.glCreateShader(stage);
        gl4a_es.glShaderSource(s, 1, &source, nullptr);
        gl4a_es.glCompileShader(s);
        GLint ok = 0, len = 0;
        gl4a_es.glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        gl4a_es.glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::string l(len > 0 ? len : 0, '\0');
        if (len > 0)
            gl4a_es.glGetShaderInfoLog(s, len, nullptr, &l[0]);
        gl4a_es.glDeleteShader(s);
        *log = dup_string(l.c_str());
        return ok != 0;
    }
    /* GLSL has no stringification: '#' in a macro body is an error even if the macro is
     * never used (glslang only notices on expansion) */
    static const std::regex stringify("(^|\n)[ \t]*#[ \t]*define[ \t]+[A-Za-z_][A-Za-z0-9_]*"
                                      "(\\([^)\n]*\\))?[^\n]*[^#\n]#[ \t]*[A-Za-z_][^\n]*");
    std::string text = source;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), stringify);
         it != std::sregex_iterator(); ++it) {
        std::string line = it->str();
        /* '##' (token pasting) is allowed: drop it before looking for a lone '#' */
        std::string body = std::regex_replace(line, std::regex("##"), "  ");
        size_t def = body.find("define");
        if (def != std::string::npos && body.find('#', def) != std::string::npos) {
            *log = dup_string("ERROR: '#' : stringification is not supported in GLSL\n");
            return false;
        }
    }
    TBuiltInResource res = make_resources();
    glslang::TShader sh(to_lang(stage));
    std::string rewritten = source;
    rewrite_block_layouts(rewritten);
    const char *rewritten_src = rewritten.c_str();
    sh.setStrings(&rewritten_src, 1);
    sh.setEnvInput(glslang::EShSourceGlsl, to_lang(stage), glslang::EShClientOpenGL, 100);
    sh.setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
    sh.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
    sh.setAutoMapLocations(true);
    sh.setAutoMapBindings(true);
    bool ok = sh.parse(&res, 110, ENoProfile, false, false, EShMsgDefault);
    *log = dup_string(sh.getInfoLog());
    return ok;
}

namespace {

/* ------------------------------------------------------------ ES validation
 * Every generated GLSL ES program is checked with glslang's ES front-end and
 * linker, so GL4ALL never relies on a lenient driver accepting invalid code:
 * what passes here is portable to any conforming ES driver.
 * GL4ALL_VALIDATE_ESSL: 0 off, 1 log problems (default), 2 fail the link. */

int validate_mode()
{
    static int mode = -1;
    if (mode < 0) {
        const char *v = getenv("GL4ALL_VALIDATE_ESSL");
        mode = v && *v ? atoi(v) : 1;
    }
    return mode;
}

/* Extensions glslang's ES front-end does not know are rewritten into
 * equivalent core constructs for checking only. */
std::string validation_text(const std::string &essl)
{
    std::string t = essl;
    if (t.find("GL_EXT_shader_framebuffer_fetch") != std::string::npos) {
        replace_all(t, "#extension GL_EXT_shader_framebuffer_fetch : require\n", "");
        t = std::regex_replace(t, std::regex("\\binout ((highp|mediump|lowp) )?(vec4|ivec4|uvec4) "),
                               "out $1$3 ");
    }
    if (t.find("GL_EXT_clip_cull_distance") != std::string::npos) {
        replace_all(t, "#extension GL_EXT_clip_cull_distance : require\n", "");
        t = std::regex_replace(t, std::regex("(out|in) (highp )?float gl_(Clip|Cull)Distance\\[\\d+\\];\n"), "");
        t = std::regex_replace(t, std::regex("\\bgl_(Clip|Cull)Distance\\b"), "gl4a_v$1");
        size_t nl = t.find('\n');
        t.insert(nl + 1, "highp float gl4a_vClip[8];\nhighp float gl4a_vCull[8];\n");
    }
    return t;
}

bool validate_es_program(const std::vector<std::pair<GLenum, std::string>> &stages, bool separable,
                         std::string &err)
{
    TBuiltInResource res = make_resources();
    std::vector<std::unique_ptr<glslang::TShader>> shaders;
    std::vector<std::string> texts;
    texts.reserve(stages.size());
    glslang::TProgram prog;
    bool ok = true;
    for (auto &st : stages) {
        texts.push_back(validation_text(st.second));
        const char *src = texts.back().c_str();
        auto sh = std::make_unique<glslang::TShader>(to_lang(st.first));
        sh->setStrings(&src, 1);
        sh->setEnvInput(glslang::EShSourceGlsl, to_lang(st.first), glslang::EShClientNone, 100);
        if (!sh->parse(&res, 100, false, EShMsgDefault)) {
            err += std::string(stage_name(st.first)) + ": " + sh->getInfoLog();
            ok = false;
        }
        prog.addShader(sh.get());
        shaders.push_back(std::move(sh));
    }
    if (ok && !separable && !prog.link(EShMsgDefault)) {
        err += std::string("link: ") + prog.getInfoLog();
        ok = false;
    }
    return ok;
}

} // namespace

extern "C" bool gl4a_validate_essl(GLenum stage, const char *source)
{
    init_glslang();
    if (validate_mode() <= 0)
        return true;
    std::string err;
    if (validate_es_program({ { stage, source } }, true, err))
        return true;
    GL4A_WARN("internal %s shader failed GLSL ES validation:\n%s", stage_name(stage), err.c_str());
    return validate_mode() < 2;
}

extern "C" void gl4a_dump_shader(const char *what, GLenum stage, const char *text)
{
    static const char *dump = getenv("GL4ALL_DUMP_SHADERS");
    if (!dump || !*dump)
        return;
    fprintf(stderr, "[gl4all:shader] ----- %s %s -----\n%s\n", what, stage_name(stage), text);
}

GLenum image_format_enum(uint32_t f)
{
    switch (f) {
    case spv::ImageFormatRgba32f: return GL_RGBA32F;
    case spv::ImageFormatRgba16f: return GL_RGBA16F;
    case spv::ImageFormatR32f: return GL_R32F;
    case spv::ImageFormatRgba8: return GL_RGBA8;
    case spv::ImageFormatRgba8Snorm: return GL_RGBA8_SNORM;
    case spv::ImageFormatRgba32i: return GL_RGBA32I;
    case spv::ImageFormatRgba16i: return GL_RGBA16I;
    case spv::ImageFormatRgba8i: return GL_RGBA8I;
    case spv::ImageFormatR32i: return GL_R32I;
    case spv::ImageFormatRgba32ui: return GL_RGBA32UI;
    case spv::ImageFormatRgba16ui: return GL_RGBA16UI;
    case spv::ImageFormatRgba8ui: return GL_RGBA8UI;
    case spv::ImageFormatR32ui: return GL_R32UI;
    }
    return GL_NONE;
}

/* A NaN can reach gl_Position: SPIRV-Cross spells NaN constants this way. */
bool nan_positions_possible(const std::string &essl)
{
    return essl.find("gl_Position") != std::string::npos &&
           essl.find("/* nan */") != std::string::npos;
}

/* Lists the storage images of a module with their formats (for error logs). */
static std::string storage_image_report(const std::vector<uint32_t> &spirv)
{
    std::string r;
    try {
        spirv_cross::Compiler c(spirv);
        for (auto &img : c.get_shader_resources().storage_images) {
            const SPIRType &t = c.get_type(img.type_id);
            r += "  storage image '" + c.get_name(img.id) + "': format " +
                 std::to_string((int)t.image.format) +
                 (c.has_decoration(img.id, spv::DecorationNonWritable) ? " readonly" : "") +
                 (c.has_decoration(img.id, spv::DecorationNonReadable) ? " writeonly" : "") + "\n";
        }
    } catch (const std::exception &) {
    }
    return r;
}

/* GL type enum of a captured output */
static GLenum xfb_gl_type(const SpvXfbVar &v)
{
    static const GLenum vec[5][4] = {
        { GL_FLOAT, GL_FLOAT_VEC2, GL_FLOAT_VEC3, GL_FLOAT_VEC4 },
        { GL_INT, GL_INT_VEC2, GL_INT_VEC3, GL_INT_VEC4 },
        { GL_UNSIGNED_INT, GL_UNSIGNED_INT_VEC2, GL_UNSIGNED_INT_VEC3, GL_UNSIGNED_INT_VEC4 },
        { GL_DOUBLE, GL_DOUBLE_VEC2, GL_DOUBLE_VEC3, GL_DOUBLE_VEC4 },
        { GL_BOOL, GL_BOOL_VEC2, GL_BOOL_VEC3, GL_BOOL_VEC4 },
    };
    static const GLenum mat[2][3][3] = { /* [double][columns - 2][rows - 2] */
        { { GL_FLOAT_MAT2, GL_FLOAT_MAT2x3, GL_FLOAT_MAT2x4 },
          { GL_FLOAT_MAT3x2, GL_FLOAT_MAT3, GL_FLOAT_MAT3x4 },
          { GL_FLOAT_MAT4x2, GL_FLOAT_MAT4x3, GL_FLOAT_MAT4 } },
        { { GL_DOUBLE_MAT2, GL_DOUBLE_MAT2x3, GL_DOUBLE_MAT2x4 },
          { GL_DOUBLE_MAT3x2, GL_DOUBLE_MAT3, GL_DOUBLE_MAT3x4 },
          { GL_DOUBLE_MAT4x2, GL_DOUBLE_MAT4x3, GL_DOUBLE_MAT4 } },
    };
    uint32_t r = v.rows >= 1 && v.rows <= 4 ? v.rows : 1;
    if (v.columns >= 2 && v.columns <= 4 && r >= 2)
        return mat[v.kind == 3][v.columns - 2][r - 2];
    return vec[v.kind <= 4 ? v.kind : 0][r - 1];
}

extern "C" void gl4a_link_translate(const struct gl4a_link_request *req,
                                    struct gl4a_link_result *res)
{
    init_glslang();
    memset(res, 0, sizeof(*res));
    std::string log;
    std::vector<gl4a_uniform_init> inits;

    /* GLSL ES programs bypass translation entirely. */
    bool all_es = req->num_stages > 0;
    for (int i = 0; i < req->num_stages; i++)
        for (int j = 0; j < req->stages[i].count; j++)
            all_es = all_es && is_es_source(req->stages[i].sources[j]);
    if (all_es) {
        res->ok = true;
        res->num_stages = req->num_stages;
        for (int i = 0; i < req->num_stages; i++) {
            res->stage[i] = req->stages[i].stage;
            res->essl[i] = dup_string(req->stages[i].sources[0]);
        }
        res->log = dup_string("");
        return;
    }

    /* glslang's implicit gl_PerVertex gains gl_CullDistance at GLSL 4.50, and it
     * refuses to link stages on either side of that (a vertex shader GL4ALL
     * raised to 4.60 for draw parameters, a 4.30 geometry shader): raise them
     * all to the highest version (same line count). */
    std::vector<std::vector<std::string>> srcs(req->num_stages);
    int max_ver = 0, min_ver = 1000;
    for (int i = 0; i < req->num_stages; i++)
        for (int j = 0; j < req->stages[i].count; j++) {
            srcs[i].push_back(req->stages[i].sources[j]);
            VersionInfo vi = find_version(srcs[i].back());
            if (vi.line_start == std::string::npos || vi.compat)
                continue;
            max_ver = std::max(max_ver, vi.version);
            min_ver = std::min(min_ver, vi.version);
        }
    if (min_ver < 450 && max_ver >= 450)
        for (auto &stage : srcs)
            for (std::string &src : stage) {
                VersionInfo vi = find_version(src);
                if (vi.line_start != std::string::npos && !vi.compat && vi.version < 450)
                    src.replace(vi.line_start, vi.line_end - vi.line_start,
                                "#version " + std::to_string(max_ver) + " core");
            }

    for (auto &stage : srcs)
        for (std::string &src : stage)
            rewrite_block_layouts(src);

    /* 1. glslang: parse + link every stage into SPIR-V */
    TBuiltInResource limits = make_resources();
    std::vector<std::unique_ptr<glslang::TShader>> shaders;
    glslang::TProgram program;
    for (int i = 0; i < req->num_stages; i++) {
        const gl4a_link_stage &st = req->stages[i];
        for (int j = 0; j < st.count; j++) {
            auto sh = std::make_unique<glslang::TShader>(to_lang(st.stage));
            const char *src = srcs[i][j].c_str();
            sh->setStrings(&src, 1);
            sh->setEnvInput(glslang::EShSourceGlsl, to_lang(st.stage), glslang::EShClientOpenGL,
                            100);
            sh->setEnvClient(glslang::EShClientOpenGL, glslang::EShTargetOpenGL_450);
            sh->setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
            sh->setAutoMapLocations(true);
            sh->setAutoMapBindings(true);
            if (!sh->parse(&limits, 110, ENoProfile, false, false, EShMsgDefault)) {
                log += std::string(stage_name(st.stage)) + " shader:\n" + sh->getInfoLog();
                res->log = dup_string(log);
                return;
            }
            program.addShader(sh.get());
            shaders.push_back(std::move(sh));
        }
    }
    if (!program.link(EShMsgDefault)) {
        log += program.getInfoLog();
        res->log = dup_string(log);
        for (int i = 0; i < req->num_stages; i++)
            for (int j = 0; j < req->stages[i].count; j++)
                gl4a_dump_shader("unlinkable desktop", req->stages[i].stage, req->stages[i].sources[j]);
        return;
    }

    std::string bool_uniforms;
    /* every block member: shared and std140 blocks report unused members too */
    if (program.buildReflection(EShReflectionAllBlockVariables)) {
        static const std::regex array_index("\\[[0-9]+\\]");
        for (int i = 0; i < program.getNumUniformVariables(); i++) {
            const glslang::TObjectReflection &u = program.getUniform(i);
            int t = u.glDefineType;
            if (t == GL_BOOL || t == GL_BOOL_VEC2 || t == GL_BOOL_VEC3 || t == GL_BOOL_VEC4 ||
                t == GL_DOUBLE || t == GL_DOUBLE_VEC2 || t == GL_DOUBLE_VEC3 || t == GL_DOUBLE_VEC4 ||
                t == GL_DOUBLE_MAT2 || t == GL_DOUBLE_MAT3 || t == GL_DOUBLE_MAT4 ||
                t == GL_DOUBLE_MAT2x3 || t == GL_DOUBLE_MAT2x4 || t == GL_DOUBLE_MAT3x2 ||
                t == GL_DOUBLE_MAT3x4 || t == GL_DOUBLE_MAT4x2 || t == GL_DOUBLE_MAT4x3)
                bool_uniforms += std::regex_replace(u.name, array_index, "") + " " +
                                 std::to_string(t) + "\n";
        }
        for (int i = 0; i < program.getNumBufferVariables(); i++) {
            const glslang::TObjectReflection &u = program.getBufferVariable(i);
            int t = u.glDefineType;
            if (t == GL_BOOL || t == GL_BOOL_VEC2 || t == GL_BOOL_VEC3 || t == GL_BOOL_VEC4)
                bool_uniforms += std::regex_replace(u.name, array_index, "") + " " +
                                 std::to_string(t) + "\n";
        }
    }

    /* glslang lets layout(align = N) through for any N; GLSL wants a power of two */
    static const std::regex align_q("\\balign\\s*=\\s*([0-9]+)");
    for (int i = 0; i < req->num_stages; i++)
        for (int j = 0; j < req->stages[i].count; j++) {
            std::string src = req->stages[i].sources[j];
            for (std::sregex_iterator it(src.begin(), src.end(), align_q), e; it != e; ++it) {
                unsigned long a = std::stoul((*it)[1].str());
                if (a == 0 || (a & (a - 1))) {
                    log += std::string(stage_name(req->stages[i].stage)) + " shader: align = " +
                           (*it)[1].str() + " is not a power of 2\n";
                    res->log = dup_string(log);
                    return;
                }
            }
        }

    /* offset and align need a std140/std430 block (glslang does not check); blocks
     * without a packing take the default of earlier "layout(...) uniform;" lines */
    static const std::regex block_q(
        "(?:layout\\s*\\(([^)]*)\\)\\s*)?(?:\\w+\\s+)*?\\b(uniform|buffer)\\s*(\\w+\\s*\\{([^{}]*)\\}|;)");
    static const std::regex packing_q("\\b(std140|std430|shared|packed)\\b");
    static const std::regex member_q("\\b(offset|align)\\s*=");
    for (int i = 0; i < req->num_stages; i++) {
        std::string def[2] = { "shared", "shared" }; /* uniform, buffer */
        for (int j = 0; j < req->stages[i].count; j++) {
            std::string src = req->stages[i].sources[j];
            for (std::sregex_iterator it(src.begin(), src.end(), block_q), e; it != e; ++it) {
                std::string quals = (*it)[1].str();
                int kind = (*it)[2].str() == "buffer";
                std::smatch pk;
                std::string packing = std::regex_search(quals, pk, packing_q) ? pk[1].str() : "";
                if ((*it)[3].str() == ";") {
                    if (!packing.empty())
                        def[kind] = packing;
                    continue;
                }
                if (packing.empty())
                    packing = def[kind];
                std::string body = (*it)[4].str();
                if ((packing == "shared" || packing == "packed") &&
                    std::regex_search(body, member_q)) {
                    log += std::string(stage_name(req->stages[i].stage)) +
                           " shader: offset and align need a std140 or std430 block, not " +
                           packing + "\n";
                    res->log = dup_string(log);
                    return;
                }
            }
        }
    }

    std::vector<StageOut> outs;
    for (int i = 0; i < req->num_stages; i++) {
        StageOut so;
        so.stage = req->stages[i].stage;
        glslang::TIntermediate *im = program.getIntermediate(to_lang(so.stage));
        if (!im)
            continue;
        glslang::SpvOptions opt;
        opt.generateDebugInfo = false;
        opt.disableOptimizer = true;
        opt.validate = false;
        spv::SpvBuildLogger spv_log;
        glslang::GlslangToSpv(*im, so.spirv, &spv_log, &opt);
        std::string msgs = spv_log.getAllMessages();
        if (!msgs.empty())
            GL4A_DEBUG("glslang SPIR-V: %s", msgs.c_str());
        outs.push_back(std::move(so));
    }

    /* 2. SPIR-V level rewrites */
    for (StageOut &so : outs) {
        std::string err;
        if (!gl4a_spv_check_block_layouts(so.spirv, err)) {
            log += std::string(stage_name(so.stage)) + " shader: " + err + "\n";
            res->log = dup_string(log);
            return;
        }
    }
    std::string xfb;
    GLenum xfb_stage = 0;
    for (GLenum st : { GL_GEOMETRY_SHADER, GL_TESS_EVALUATION_SHADER, GL_VERTEX_SHADER })
        for (StageOut &so : outs)
            if (!xfb_stage && so.stage == st)
                xfb_stage = st;
    for (StageOut &so : outs) {
        std::vector<SpvXfbVar> vars;
        std::map<uint32_t, uint32_t> strides;
        gl4a_spv_strip_xfb(so.spirv, vars, strides);
        if (so.stage != xfb_stage)
            continue; /* only the last vertex processing stage is captured */
        for (const SpvXfbVar &v : vars)
            xfb += "v " + std::to_string(v.buffer) + " " + std::to_string(v.offset) + " " +
                   std::to_string(v.bytes) + " " + (v.has_double ? "1 " : "0 ") +
                   std::to_string(xfb_gl_type(v)) + " " + std::to_string(v.array_size) + " " +
                   v.name + " " + v.app_name + "\n";
        for (const auto &kv : strides)
            xfb += "s " + std::to_string(kv.first) + " " + std::to_string(kv.second) + "\n";
    }
    SpvImageBindings image_bindings;
    for (StageOut &so : outs)
        gl4a_spv_bind_images(so.spirv, image_bindings, false);
    for (StageOut &so : outs)
        gl4a_spv_bind_images(so.spirv, image_bindings, true);
    std::vector<SpvImageFixup> image_fixups;
    std::vector<SpvInputArray> input_arrays;
    uint32_t input_locations_used = 0;
    for (StageOut &so : outs) {
        std::string err;
        std::vector<SpvImageFixup> ifix;
        /* before gl4a_spv_lower, which turns rectangle samplers into 2D ones */
        if (!gl4a_spv_lower_sample_queries(so.spirv, ifix, err)) {
            log += std::string(stage_name(so.stage)) + " shader: " + err + "\n";
            res->log = dup_string(log);
            return;
        }
        if (!gl4a_spv_lower(so.spirv, err)) {
            log += std::string(stage_name(so.stage)) + " shader: " + err + "\n";
            res->log = dup_string(log);
            return;
        }
        if (so.stage == GL_VERTEX_SHADER &&
            !gl4a_spv_split_input_arrays(so.spirv, input_arrays, input_locations_used, err)) {
            log += std::string(stage_name(so.stage)) + " shader: " + err + "\n";
            res->log = dup_string(log);
            return;
        }
        SpvImageOptions iopt{ gl4a_caps.r16f_as_r32f, gl4a_caps.r16f_as_rgba16f,
                              gl4a_caps.texture_norm16 };
        if (!gl4a_spv_lower_images(so.spirv, iopt, ifix, err)) {
            log += std::string(stage_name(so.stage)) + " shader: " + err + "\n";
            res->log = dup_string(log);
            return;
        }

        for (const SpvImageFixup &f : ifix) {
            bool seen = false;
            for (const SpvImageFixup &g : image_fixups)
                seen = seen || g.image == f.image;
            if (!seen)
                image_fixups.push_back(f);
        }
        int si = so.stage == GL_VERTEX_SHADER ? 0 : so.stage == GL_TESS_CONTROL_SHADER ? 1
                 : so.stage == GL_TESS_EVALUATION_SHADER ? 2 : so.stage == GL_GEOMETRY_SHADER ? 3 : -1;
        if (si >= 0 && gl4a_caps.ssbo_texel_buffers && gl4a_caps.es_stage_ssbo[si] == 0) {
            std::vector<int> bindings;
            if (!gl4a_spv_ssbo_to_texel_buffers(so.spirv, bindings, err)) {
                log += std::string(stage_name(so.stage)) + " shader: " + err + "\n";
                res->log = dup_string(log);
                return;
            }
        }
        gl4a_spv_pad_block_offsets(so.spirv);
        if (const char *dir = getenv("GL4ALL_DUMP_SPIRV")) {
            /* debug: the module SPIRV-Cross gets, for spirv-dis */
            std::string path = std::string(dir) + "/" + stage_name(so.stage) + ".spv";
            if (FILE *f = fopen(path.c_str(), "wb")) {
                fwrite(so.spirv.data(), 4, so.spirv.size(), f);
                fclose(f);
            }
        }
    }

    /* Program-level reflection: fragment input interpolation by name. */
    std::map<std::string, Interp> frag_interp;
    std::set<std::string> frag_noperspective; /* names of variables / block members */
    for (StageOut &so : outs) {
        if (so.stage != GL_FRAGMENT_SHADER)
            continue;
        try {
            Xlate c(so.spirv);
            auto r = c.get_shader_resources();
            for (auto &in : r.stage_inputs) {
                Interp ip;
                ip.flat = c.has_decoration(in.id, spv::DecorationFlat);
                ip.centroid = c.has_decoration(in.id, spv::DecorationCentroid);
                ip.sample = c.has_decoration(in.id, spv::DecorationSample);
                frag_interp[c.get_name(in.id).empty() ? in.name : c.get_name(in.id)] = ip;
            }
            if (!driver_has_noperspective())
                for (const NpVar &v : take_noperspective(c, r.stage_inputs, nullptr)) {
                    size_t dot = v.expr.find('.');
                    frag_noperspective.insert(dot == std::string::npos ? v.expr : v.expr.substr(dot + 1));
                }
        } catch (const std::exception &e) {
            log += std::string("fragment reflection: ") + e.what() + "\n";
        }
    }

    bool has_gs = false, has_tes = false, has_fs = false;
    for (StageOut &so : outs) {
        has_gs |= so.stage == GL_GEOMETRY_SHADER;
        has_tes |= so.stage == GL_TESS_EVALUATION_SHADER;
        has_fs |= so.stage == GL_FRAGMENT_SHADER;
    }
    /* neighbouring stages of this program, 0 if none */
    static const GLenum stage_order[] = { GL_VERTEX_SHADER, GL_TESS_CONTROL_SHADER,
                                          GL_TESS_EVALUATION_SHADER, GL_GEOMETRY_SHADER,
                                          GL_FRAGMENT_SHADER };
    auto present = [&](GLenum st) {
        for (StageOut &o : outs)
            if (o.stage == st)
                return true;
        return false;
    };
    auto next_stage = [&](GLenum st) -> GLenum {
        bool after = false;
        for (GLenum o : stage_order) {
            if (after && present(o))
                return o;
            after |= o == st;
        }
        return 0;
    };
    auto prev_stage = [&](GLenum st) -> GLenum {
        GLenum prev = 0;
        for (GLenum o : stage_order) {
            if (o == st)
                return prev;
            if (present(o))
                prev = o;
        }
        return 0;
    };
    /* gl_PointSize going into a tessellation or geometry stage, as a varying */
    auto point_size_varying_name = [](GLenum consumer) -> std::string {
        return consumer == GL_TESS_CONTROL_SHADER      ? "gl4a_PS_tc"
               : consumer == GL_TESS_EVALUATION_SHADER ? "gl4a_PS_te"
                                                       : "gl4a_PS_gs";
    };
    auto stage_mentions = [](const struct gl4a_link_request *rq, GLenum st, const char *id) {
        for (int i = 0; i < rq->num_stages; i++)
            if (rq->stages[i].stage == st)
                for (int j = 0; j < rq->stages[i].count; j++)
                    if (rq->stages[i].sources[j] && strstr(rq->stages[i].sources[j], id))
                        return true;
        return false;
    };
    /* a tessellation control shader writing gl_out[].gl_PointSize */
    auto stage_writes_out_point_size = [](const struct gl4a_link_request *rq) {
        static const std::regex w("\\bgl_out\\s*\\[[^\\]]*\\]\\s*\\.\\s*gl_PointSize\\b");
        for (int i = 0; i < rq->num_stages; i++)
            if (rq->stages[i].stage == GL_TESS_CONTROL_SHADER)
                for (int j = 0; j < rq->stages[i].count; j++)
                    if (rq->stages[i].sources[j] && std::regex_search(rq->stages[i].sources[j], w))
                        return true;
        return false;
    };
    auto point_size_builtin = [](GLenum st) {
        bool gs = st == GL_GEOMETRY_SHADER;
        return gl4a_has_es_ext(gs ? "GL_EXT_geometry_point_size" : "GL_EXT_tessellation_point_size") ||
               gl4a_has_es_ext(gs ? "GL_OES_geometry_point_size" : "GL_OES_tessellation_point_size");
    };
    bool clip_emulated = false;
    int cull_emulated = 0; /* number of emulated cull distances */
    bool vp_emulated = false; /* geometry shader writes gl_ViewportIndex (emulated) */
    std::string dual_names[2]; /* dual-source outputs (shader blending) */
    unsigned variant = req->variant;
    bool want_fv = (variant & (GL4A_VARIANT_FIRST_VERTEX_TRI | GL4A_VARIANT_FIRST_VERTEX_LINE)) &&
                   !has_gs && !has_tes && has_fs;
    std::vector<VaryingInfo> fv_vars;
    bool fv_ok = want_fv;
    if (want_fv)
        has_gs = true; /* the generated geometry shader becomes the last stage */

    /* 3. SPIRV-Cross */
    for (StageOut &so : outs) {
        try {
            Xlate c(so.spirv);
            CompilerGLSL::Options o = c.get_common_options();
            o.version = gl4a_caps.essl_version;
            o.es = true;
            o.vulkan_semantics = false;
            o.separate_shader_objects = req->separable;
            o.enable_420pack_extension = false;
            o.fragment.default_float_precision = CompilerGLSL::Options::Highp;
            o.fragment.default_int_precision = CompilerGLSL::Options::Highp;
            c.set_common_options(o);
            c.strip_unsupported_modes();
            c.take_uniform_initializers(inits);

            auto r = c.get_shader_resources();
            bool pre_raster = so.stage != GL_FRAGMENT_SHADER && so.stage != GL_COMPUTE_SHADER;
            if (!driver_has_noperspective()) {
                bool last = (so.stage == GL_VERTEX_SHADER && !has_gs && !has_tes) ||
                            (so.stage == GL_TESS_EVALUATION_SHADER && !has_gs) ||
                            so.stage == GL_GEOMETRY_SHADER;
                auto in_np = take_noperspective(c, r.stage_inputs, nullptr);
                auto out_np = take_noperspective(c, r.stage_outputs, &frag_noperspective);
                if (so.stage == GL_FRAGMENT_SHADER)
                    so.np = in_np;
                else if (last && has_fs)
                    so.np = out_np;
            }
            /* Interpolation qualifiers of pre-rasterization interfaces: outputs
             * follow the fragment inputs (and integers are flat, as ES requires);
             * inputs of the tessellation and geometry stages get the same, since
             * ES drivers require them to match the previous stage's outputs. */
            std::vector<spirv_cross::Resource> interp_vars(r.stage_outputs.begin(), r.stage_outputs.end());
            if (so.stage == GL_TESS_CONTROL_SHADER || so.stage == GL_TESS_EVALUATION_SHADER ||
                so.stage == GL_GEOMETRY_SHADER)
                interp_vars.insert(interp_vars.end(), r.stage_inputs.begin(), r.stage_inputs.end());
            for (auto &out : interp_vars) {
                if (!pre_raster)
                    continue;
                if (c.has_decoration(out.id, spv::DecorationBuiltIn))
                    continue;
                std::string name = c.get_name(out.id).empty() ? out.name : c.get_name(out.id);
                auto it = frag_interp.find(name);
                const SPIRType &t = c.get_type(out.type_id);
                bool is_block = c.has_decoration(t.self, spv::DecorationBlock);
                bool want_flat = !is_block && contains_integer(c, t);
                if (it != frag_interp.end()) {
                    want_flat |= it->second.flat;
                    if (it->second.centroid)
                        c.set_decoration(out.id, spv::DecorationCentroid);
                    else
                        c.unset_decoration(out.id, spv::DecorationCentroid);
                    if (it->second.sample)
                        c.set_decoration(out.id, spv::DecorationSample);
                    else
                        c.unset_decoration(out.id, spv::DecorationSample);
                }
                if (want_flat)
                    c.set_decoration(out.id, spv::DecorationFlat);
            }
            if (want_fv && so.stage == GL_VERTEX_SHADER) {
                for (auto &out : r.stage_outputs) {
                    const SPIRType &t = c.get_type(out.type_id);
                    if (c.has_decoration(t.self, spv::DecorationBlock)) {
                        fv_ok = false; /* interface blocks are not forwarded */
                        continue;
                    }
                    VaryingInfo v;
                    v.name = c.get_name(out.id);
                    v.type = c.glsl_type(out.type_id, out.id);
                    v.array = c.glsl_array(out.type_id, out.id);
                    if (c.has_decoration(out.id, spv::DecorationFlat)) v.qual += "flat ";
                    if (c.has_decoration(out.id, spv::DecorationCentroid)) v.qual += "centroid ";
                    if (c.has_decoration(out.id, spv::DecorationSample)) v.qual += "sample ";
                    if (c.has_decoration(out.id, spv::DecorationLocation)) {
                        c.unset_decoration(out.id, spv::DecorationLocation);
                    }
                    c.set_name(out.id, "gl4a_v_" + v.name);
                    fv_vars.push_back(v);
                }
            }
            if (so.stage == GL_FRAGMENT_SHADER && gl4a_caps.shader_framebuffer_fetch) {
                /* Dual-source outputs (layout(index = 1) or glBindFragDataLocationIndexed). */
                std::string idx0, idx1;
                for (auto &out : r.stage_outputs) {
                    std::string name = c.get_name(out.id);
                    int index = c.has_decoration(out.id, spv::DecorationIndex)
                                    ? (int)c.get_decoration(out.id, spv::DecorationIndex) : -1;
                    int loc = c.has_decoration(out.id, spv::DecorationLocation)
                                  ? (int)c.get_decoration(out.id, spv::DecorationLocation) : -1;
                    for (int k = 0; k < req->num_frag_bindings; k++)
                        if (name == req->frag_bindings[k].name) {
                            if (index < 0)
                                index = req->frag_bindings[k].index;
                            if (loc < 0)
                                loc = req->frag_bindings[k].location;
                        }
                    if (index == 1)
                        idx1 = name;
                    else if (loc <= 0)
                        idx0 = idx0.empty() ? name : idx0;
                }
                if (!idx1.empty() && !idx0.empty()) {
                    dual_names[0] = idx0;
                    dual_names[1] = idx1;
                    for (auto &out : r.stage_outputs)
                        c.unset_decoration(out.id, spv::DecorationIndex);
                }
            }
            if (so.stage == GL_FRAGMENT_SHADER) {
                /* Fragment outputs: explicit layout > glBindFragDataLocation > auto. */
                std::set<uint32_t> used;
                std::vector<spirv_cross::Resource> unlocated;
                for (auto &out : r.stage_outputs) {
                    if (c.has_decoration(out.id, spv::DecorationLocation)) {
                        used.insert(c.get_decoration(out.id, spv::DecorationLocation));
                        continue;
                    }
                    std::string name = c.get_name(out.id);
                    bool bound = false;
                    for (int k = 0; k < req->num_frag_bindings; k++) {
                        if (name == req->frag_bindings[k].name) {
                            c.set_decoration(out.id, spv::DecorationLocation,
                                             req->frag_bindings[k].location);
                            used.insert(req->frag_bindings[k].location);
                            bound = true;
                        }
                    }
                    if (!bound)
                        unlocated.push_back(out);
                }
                if (unlocated.size() > 1 || (!unlocated.empty() && !used.empty())) {
                    uint32_t next = 0;
                    for (auto &out : unlocated) {
                        while (used.count(next))
                            next++;
                        const SPIRType &t = c.get_type(out.type_id);
                        c.set_decoration(out.id, spv::DecorationLocation, next);
                        uint32_t n = t.array.empty() ? 1 : t.array[0];
                        for (uint32_t k = 0; k < n; k++)
                            used.insert(next + k);
                    }
                }
            }
            so.essl = c.compile();
            restore_original_names(c, so.spirv, so.essl);
            strip_anonymous_blocks(c, so.spirv, so.essl);
            if (so.essl.find("gl4a_NumSamples") != std::string::npos) {
                so.essl = std::regex_replace(so.essl,
                                             std::regex("uniform\\s+(\\w+\\s+)?int\\s+gl4a_NumSamples\\s*;"),
                                             "#define gl4a_NumSamples gl_NumSamples");
                if (gl4a_caps.essl_version < 320)
                    so.essl.insert(so.essl.find('\n') + 1,
                                   "#extension GL_OES_sample_variables : require\n");
            }
            avoid_extension_builtins(so.essl);
        } catch (const std::exception &e) {
            log += std::string(stage_name(so.stage)) + " shader translation failed: " + e.what() +
                   "\n" + storage_image_report(so.spirv);
            res->log = dup_string(log);
            for (auto &u : inits)
                free(u.name);
            return;
        }

        /* 4. textual fixups */
        bool last_pre_raster = (so.stage == GL_VERTEX_SHADER && !has_gs && !has_tes) ||
                               (so.stage == GL_TESS_EVALUATION_SHADER && !has_gs) ||
                               so.stage == GL_GEOMETRY_SHADER;
        std::string decls, prologue, epilogue, np_epilogue;
        if (so.stage == GL_VERTEX_SHADER && !last_pre_raster && !req->separable) {
            GLenum next = next_stage(so.stage);
            if (next && next != GL_FRAGMENT_SHADER && !point_size_builtin(next) &&
                stage_mentions(req, next, "gl_PointSize")) {
                /* the next stage reads gl_in[].gl_PointSize, which the driver lacks there */
                std::string out = point_size_varying_name(next);
                decls += "out highp float " + out + ";\n";
                epilogue += "    " + out + " = gl_PointSize;\n";
            }
        }
        if (so.stage == GL_VERTEX_SHADER && last_pre_raster &&
            so.essl.find("gl_PointSize =") == std::string::npos) {
            /* fixed-function point size (glPointSize), set by GL4ALL before draws */
            decls += "uniform highp float gl4a_PointSize;\n";
            epilogue += "    gl_PointSize = gl4a_PointSize;\n";
        }
        if ((so.stage == GL_TESS_CONTROL_SHADER || so.stage == GL_TESS_EVALUATION_SHADER ||
             so.stage == GL_GEOMETRY_SHADER) && so.essl.find("gl_PointSize") != std::string::npos) {
            /* Always there in desktop GL, an extension in ES: without it these points
             * rasterize at size 1. */
            bool gs = so.stage == GL_GEOMETRY_SHADER;
            const char *ext = gs ? "GL_EXT_geometry_point_size" : "GL_EXT_tessellation_point_size";
            const char *alt = gs ? "GL_OES_geometry_point_size" : "GL_OES_tessellation_point_size";
            const char *have = gl4a_has_es_ext(ext) ? ext : gl4a_has_es_ext(alt) ? alt : nullptr;
            if (have) {
                so.essl.insert(so.essl.find('\n') + 1, std::string("#extension ") + have + " : require\n");
            } else {
                /* Points from these stages rasterize at size 1, but the values travel
                 * between stages as varyings and reach transform feedback. */
                GL4A_WARN_ONCE("gl_PointSize outside the vertex shader does not size points: "
                               "the driver has no %s", ext);
                so.essl = std::regex_replace(so.essl, std::regex("\\b(highp |mediump |lowp )?float gl_PointSize;"), "");
                if (req->separable) {
                    /* the other stages are in other programs, whose interfaces must match
                     * this one's exactly: drop the point size */
                    so.essl = std::regex_replace(so.essl, std::regex("[^;{}\\n]*\\bgl_PointSize\\s*=[^;=][^;]*;"), "");
                    so.essl = std::regex_replace(so.essl, std::regex("\\bgl_(in|out)\\s*\\[[^\\]]*\\]\\.gl_PointSize\\b"), "1.0");
                    so.essl = std::regex_replace(so.essl, std::regex("\\bgl_PointSize\\b"), "1.0");
                }
                std::string in_name = point_size_varying_name(so.stage);
                GLenum prev = prev_stage(so.stage);
                bool fed = prev == GL_TESS_CONTROL_SHADER
                               ? stage_writes_out_point_size(req)
                               : stage_mentions(req, prev, "gl_PointSize");
                if (std::regex_search(so.essl, std::regex("\\bgl_in\\s*\\[[^\\]]*\\]\\.gl_PointSize\\b"))) {
                    so.essl = std::regex_replace(so.essl, std::regex("\\bgl_in\\s*\\[([^\\]]*)\\]\\.gl_PointSize\\b"),
                                                 fed ? in_name + "[$1]" : std::string("1.0"));
                    if (fed)
                        decls += "in highp float " + in_name + "[];\n";
                }
                GLenum next = next_stage(so.stage);
                if (so.stage == GL_TESS_CONTROL_SHADER) {
                    std::string out = point_size_varying_name(next);
                    if (std::regex_search(so.essl, std::regex("\\bgl_out\\s*\\[[^\\]]*\\]\\.gl_PointSize\\b"))) {
                        so.essl = std::regex_replace(so.essl, std::regex("\\bgl_out\\s*\\[([^\\]]*)\\]\\.gl_PointSize\\b"),
                                                     out + "[$1]");
                        decls += "out highp float " + out + "[];\n";
                    }
                } else if (uses_identifier(so.essl, "gl_PointSize")) {
                    std::string out = last_pre_raster ? "gl4a_PointSize" : point_size_varying_name(next);
                    so.essl = std::regex_replace(so.essl, std::regex("\\bgl_PointSize\\b"), out);
                    decls += "out highp float " + out + ";\n";
                    if (last_pre_raster)
                        res->point_size_varying = true;
                }
            }
        }
        if (!gl4a_caps.clip_cull_distance && so.essl.find("gl_ClipDistance") != std::string::npos) {
            /* No EXT_clip_cull_distance: the last pre-rasterization stage passes the
             * distances to the fragment shader, which discards (exact for planar
             * distances). Earlier stages' distances are not used by GL either. */
            replace_all(so.essl, "#extension GL_EXT_clip_cull_distance : require\n", "");
            /* SPIRV-Cross' redeclarations, plain or inside gl_PerVertex blocks */
            so.essl = std::regex_replace(
                so.essl, std::regex("(out |in )?(highp |mediump )?float gl_ClipDistance\\[\\d*\\];\n"), "");
            if (std::regex_search(so.essl, std::regex("gl_in\\[[^\\]]*\\]\\.gl_ClipDistance"))) {
                log += std::string(stage_name(so.stage)) +
                       " shader: reading gl_in[].gl_ClipDistance is not supported without "
                       "EXT_clip_cull_distance\n";
                res->log = dup_string(log);
                for (auto &u : inits)
                    free(u.name);
                return;
            }
            if (last_pre_raster && has_fs && so.stage != GL_TESS_CONTROL_SHADER) {
                replace_all(so.essl, "gl_ClipDistance", "gl4a_ClipDistance");
                decls += "out highp float gl4a_ClipDistance[8];\n";
                prologue += "    for (int i = 0; i < 8; i++) gl4a_ClipDistance[i] = 1.0;\n";
                clip_emulated = true;
            } else {
                so.essl = std::regex_replace(
                    so.essl, std::regex("gl_out\\[[^\\]]*\\]\\.gl_ClipDistance"), "gl4a_UnusedClip");
                replace_all(so.essl, "gl_ClipDistance", "gl4a_UnusedClip");
                decls += "highp float gl4a_UnusedClip[8];\n";
            }
        }
        if (!gl4a_caps.clip_cull_distance && so.essl.find("gl_CullDistance") != std::string::npos) {
            /* No EXT_clip_cull_distance: each vertex passes 1 for a negative distance
             * and -1e6 otherwise. A fragment's interpolated value then stays near 1
             * only when every vertex of its primitive is negative, i.e. exactly when
             * GL culls the primitive, and the fragment shader discards it. */
            replace_all(so.essl, "#extension GL_EXT_clip_cull_distance : require\n", "");
            int n = 8;
            std::smatch m;
            std::regex decl("(out |in )?(highp |mediump )?float gl_CullDistance\\[(\\d*)\\];\n");
            if (std::regex_search(so.essl, m, decl) && m[3].length())
                n = std::max(1, std::min(8, std::stoi(m[3].str())));
            so.essl = std::regex_replace(so.essl, decl, "");
            if (std::regex_search(so.essl, std::regex("gl_in\\[[^\\]]*\\]\\.gl_CullDistance")) ||
                so.stage == GL_FRAGMENT_SHADER) {
                log += std::string(stage_name(so.stage)) +
                       " shader: reading gl_CullDistance is not supported without "
                       "EXT_clip_cull_distance\n";
                res->log = dup_string(log);
                for (auto &u : inits)
                    free(u.name);
                return;
            }
            if (last_pre_raster && has_fs && so.stage != GL_TESS_CONTROL_SHADER) {
                std::string ns = std::to_string(n);
                so.essl = std::regex_replace(so.essl, std::regex("\\bgl_CullDistance\\b"), "gl4a_cullv");
                decls += "highp float gl4a_cullv[" + ns + "];\n"
                         "out highp float gl4a_CullDistance[" + ns + "];\n"
                         "void gl4a_cull_map() {\n"
                         "    for (int i = 0; i < " + ns + "; i++)\n"
                         "        gl4a_CullDistance[i] = gl4a_cullv[i] < 0.0 ? 1.0 : -1.0e6;\n"
                         "}\n";
                prologue += "    for (int i = 0; i < " + ns + "; i++) gl4a_cullv[i] = 0.0;\n";
                if (so.stage == GL_GEOMETRY_SHADER)
                    replace_all(so.essl, "EmitVertex();", "gl4a_cull_map(); EmitVertex();");
                else
                    epilogue += "    gl4a_cull_map();\n";
                cull_emulated = n;
            } else {
                so.essl = std::regex_replace(
                    so.essl, std::regex("gl_out\\[[^\\]]*\\]\\.gl_CullDistance"), "gl4a_UnusedCull");
                so.essl = std::regex_replace(so.essl, std::regex("\\bgl_CullDistance\\b"), "gl4a_UnusedCull");
                decls += "highp float gl4a_UnusedCull[8];\n";
            }
        }
        if (!so.np.empty()) {
            auto scale = [](const NpVar &v, const char *op, const char *w) {
                std::string e;
                if (v.array)
                    e = "for (int gl4a_i = 0; gl4a_i < " + std::to_string(v.array) + "; gl4a_i++) " +
                        v.expr + "[gl4a_i] " + op + " " + w + "; ";
                else
                    e = v.expr + " " + op + " " + w + "; ";
                return e;
            };
            if (so.stage == GL_FRAGMENT_SHADER) {
                decls += "in highp float gl4a_NpW;\n";
                /* inputs are read-only: divide at every read inside function bodies */
                size_t body = so.essl.find("\nvoid ");
                if (body != std::string::npos) {
                    std::string head = so.essl.substr(0, body), tail = so.essl.substr(body);
                    for (const NpVar &v : so.np) {
                        std::string pat = v.expr;
                        replace_all(pat, ".", "\\.");
                        tail = std::regex_replace(tail, std::regex("\\b" + pat + "\\b(\\[[^\\]]*\\])?"),
                                                  "($& / gl4a_NpW)");
                    }
                    so.essl = head + tail;
                }
            } else {
                decls += "out highp float gl4a_NpW;\n";
                std::string code = "gl4a_NpW = gl_Position.w; ";
                for (const NpVar &v : so.np)
                    code += scale(v, "*=", "gl_Position.w");
                if (so.stage == GL_GEOMETRY_SHADER)
                    replace_all(so.essl, "EmitVertex();", code + "EmitVertex();");
                else
                    np_epilogue = "    " + code + "\n";
            }
        }
        bool instance_id = so.stage == GL_VERTEX_SHADER && gl4a_caps.texture_buffer &&
                           uses_identifier(so.essl, "gl_InstanceID");
        if (instance_id) {
            /* Mali adds the baseInstance of indirect commands to gl_InstanceID, which
             * GL starts at 0 (Blender then reads the wrong per-object data) */
            so.essl = std::regex_replace(so.essl, std::regex("\\bgl_InstanceID\\b"), "gl4a_InstanceID");
        }
        if (so.stage == GL_VERTEX_SHADER &&
            (instance_id || so.essl.find("gl4a_dp_") != std::string::npos)) {
            /* draw parameters (spv_edit lowers the built-ins to gl4a_dp_* variables):
             * gl4a_DrawParams = (base vertex, base instance, draw id, command word or -1);
             * indirect draws read the values from the command in the indirect buffer
             * (gl4a_DrawIndexed: DrawElementsIndirectCommand layout). */
            decls += "uniform highp ivec4 gl4a_DrawParams;\n";
            if (gl4a_caps.texture_buffer) {
                decls += "uniform highp int gl4a_DrawIndexed;\n"
                         "uniform highp isamplerBuffer gl4a_IndirectBuf;\n"
                         "highp int gl4a_indirect_word(highp int w) {\n"
                         "    return texelFetch(gl4a_IndirectBuf, w).x;\n"
                         "}\n";
                decls += "uniform highp int gl4a_InstanceBias;\n"
                         "highp int gl4a_InstanceID;\n";
                prologue += "    gl4a_InstanceID = gl_InstanceID;\n"
                            "    if (gl4a_DrawParams.w >= 0) {\n"
                            "        highp int w = gl4a_DrawParams.w;\n"
                            "        gl4a_dp_base_vertex = gl4a_DrawIndexed != 0 ? gl4a_indirect_word(w + 3) : 0;\n"
                            "        gl4a_dp_base_instance = gl4a_indirect_word(w + (gl4a_DrawIndexed != 0 ? 4 : 3));\n"
                            "        if (gl4a_InstanceBias != 0)\n"
                            "            gl4a_InstanceID -= gl4a_dp_base_instance;\n"
                            "    } else {\n"
                            "        gl4a_dp_base_vertex = gl4a_DrawParams.x;\n"
                            "        gl4a_dp_base_instance = gl4a_DrawParams.y;\n"
                            "    }\n";
            } else {
                prologue += "    gl4a_dp_base_vertex = gl4a_DrawParams.x;\n"
                            "    gl4a_dp_base_instance = gl4a_DrawParams.y;\n";
            }
            prologue += "    gl4a_dp_draw_id = gl4a_DrawParams.z;\n";
            /* every variable must exist even if the shader used only some */
            for (const char *v : { "gl4a_dp_base_vertex", "gl4a_dp_base_instance", "gl4a_dp_draw_id" })
                if (!uses_identifier(so.essl, v))
                    decls += std::string("highp int ") + v + ";\n";
        }
        if (last_pre_raster && so.stage != GL_TESS_CONTROL_SHADER && nan_positions_possible(so.essl) &&
            gl4a_env_bool("GL4ALL_CULL_NAN_POSITIONS", true)) {
            /* Shaders cull primitives with NaN positions (Blender's overlay grid
             * does for most of its lines). Desktop GPUs discard them; Mali bins
             * them into every tile, which costs tens of milliseconds per frame.
             * Move them outside the clip volume instead (trivially rejected). */
            decls += "void gl4a_nan_pos() {\n"
                     "    uvec4 b = floatBitsToUint(gl_Position) & uvec4(0x7fffffffu);\n"
                     "    if (any(greaterThan(b, uvec4(0x7f800000u)))) gl_Position = vec4(2.0, 2.0, 2.0, 1.0);\n"
                     "}\n";
            if (so.stage == GL_GEOMETRY_SHADER)
                replace_all(so.essl, "EmitVertex();", "gl4a_nan_pos(); EmitVertex();");
            else
                epilogue += "    gl4a_nan_pos();\n";
        }
        if (!gl4a_caps.clip_control && last_pre_raster && so.stage != GL_TESS_CONTROL_SHADER &&
            so.essl.find("gl_Position") != std::string::npos) {
            /* glClipControl without EXT_clip_control: gl4a_ClipCtl = (upper-left
             * origin, zero-to-one depth), 0 = GL default. z' = 2z - w maps the
             * [0, w] depth range onto ES' [-w, w] (same clipping and window depth). */
            decls += "uniform highp vec2 gl4a_ClipCtl;\n"
                     "void gl4a_clip_ctl() {\n"
                     "    if (gl4a_ClipCtl.x != 0.0) gl_Position.y = -gl_Position.y;\n"
                     "    if (gl4a_ClipCtl.y != 0.0) gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;\n"
                     "}\n";
            if (so.stage == GL_GEOMETRY_SHADER)
                replace_all(so.essl, "EmitVertex();", "gl4a_clip_ctl(); EmitVertex();");
            else
                epilogue += "    gl4a_clip_ctl();\n";
        }
        if (so.stage == GL_GEOMETRY_SHADER && gl4a_viewports_emulated() && !req->separable &&
            uses_identifier(so.essl, "gl_ViewportIndex")) {
            so.essl = std::regex_replace(so.essl, std::regex("\\bgl_ViewportIndex\\b"), "gl4a_vpi_v");
            replace_all(so.essl, "EmitVertex();", "gl4a_vp_emit(); EmitVertex();");
            decls += viewport_gs_decls;
            vp_emulated = true;
        }
        if (so.stage == GL_FRAGMENT_SHADER && !gl4a_caps.viewport_array &&
            uses_identifier(so.essl, "gl_ViewportIndex")) {
            so.essl = std::regex_replace(so.essl, std::regex("\\bgl_ViewportIndex\\b"),
                                         vp_emulated ? "gl4a_Vpi" : "0");
        }
        if (so.stage == GL_FRAGMENT_SHADER && vp_emulated) {
            decls += viewport_fs_decls;
            prologue += viewport_fs_prologue;
        }
        if ((variant & GL4A_VARIANT_DEPTH_CLAMP) && last_pre_raster) {
            decls += "out highp vec2 gl4a_ZW;\n";
            if (so.stage == GL_GEOMETRY_SHADER)
                replace_all(so.essl, "EmitVertex();",
                            "gl4a_ZW = gl_Position.zw; gl_Position.z = 0.0; EmitVertex();");
            else
                epilogue += "    gl4a_ZW = gl_Position.zw;\n    gl_Position.z = 0.0;\n";
        }
        if ((variant & GL4A_VARIANT_DEPTH_CLAMP) && so.stage == GL_FRAGMENT_SHADER) {
            replace_all(so.essl, "gl_FragCoord.z", "gl4a_FragZ");
            decls += depth_clamp_fs_decls;
            prologue += depth_clamp_prologue;
            epilogue += depth_clamp_epilogue;
        }
        if ((variant & GL4A_VARIANT_LOGIC_OP) && so.stage == GL_FRAGMENT_SHADER &&
            dual_names[1].empty() && gl4a_caps.shader_framebuffer_fetch) {
            std::regex out_re("(layout\\(location = (\\d+)\\) )?out ((highp|mediump|lowp) )?vec4 (\\w+);");
            std::smatch m;
            std::string text = so.essl, rebuilt;
            bool any = false;
            while (std::regex_search(text, m, out_re)) {
                std::string loc = m[2].matched ? m[2].str() : "0", name = m[5];
                rebuilt += m.prefix().str() + "highp vec4 " + name + ";";
                decls += "layout(location = " + loc + ") inout highp vec4 gl4a_lo_" + name + ";\n";
                epilogue += "    gl4a_lo_" + name + " = vec4(gl4a_logic(uvec4(round(clamp(" + name +
                            ", 0.0, 1.0) * 255.0)), uvec4(round(gl4a_lo_" + name +
                            " * 255.0)))) / 255.0;\n";
                text = m.suffix().str();
                any = true;
            }
            if (any) {
                so.essl = rebuilt + text;
                size_t nl = so.essl.find('\n');
                so.essl.insert(nl + 1, "#extension GL_EXT_shader_framebuffer_fetch : require\n");
                decls += logic_op_decls;
            }
        }
        if (so.stage == GL_FRAGMENT_SHADER && !dual_names[1].empty()) {
            /* the two outputs become private variables blended into the fetched color */
            for (const std::string &n : dual_names)
                so.essl = std::regex_replace(
                    so.essl,
                    std::regex("(layout\\([^)]*\\) )?out ((highp|mediump|lowp) )?vec4 " + n + ";"),
                    "highp vec4 " + n + ";");
            size_t nl = so.essl.find('\n');
            so.essl.insert(nl + 1, "#extension GL_EXT_shader_framebuffer_fetch : require\n");
            decls += shader_blend_decls;
            epilogue += "    gl4a_FragOut = gl4a_blend(" + dual_names[0] + ", " + dual_names[1] +
                        ", gl4a_FragOut);\n";
        }
        epilogue += np_epilogue; /* after every change to gl_Position */
        if (!decls.empty())
            insert_decls(so.essl, decls);
        if (!prologue.empty() || !epilogue.empty())
            wrap_main(so.essl, prologue, epilogue);
    }
    if (want_fv) {
        if (!fv_ok) {
            log += "first-vertex provoking variant: vertex outputs use interface blocks\n";
            res->log = dup_string(log);
            for (auto &u : inits)
                free(u.name);
            return;
        }
        StageOut gs;
        gs.stage = GL_GEOMETRY_SHADER;
        gs.essl = first_vertex_gs(fv_vars, variant & GL4A_VARIANT_FIRST_VERTEX_LINE,
                                  variant & GL4A_VARIANT_DEPTH_CLAMP);
        for (size_t i = 0; i < outs.size(); i++)
            if (outs[i].stage == GL_FRAGMENT_SHADER) {
                outs.insert(outs.begin() + i, gs);
                break;
            }
    }
    bool dc = variant & GL4A_VARIANT_DEPTH_CLAMP;
    if ((dc || vp_emulated) && !has_fs && !req->separable) {
        StageOut fs;
        fs.stage = GL_FRAGMENT_SHADER;
        fs.essl = "#version " + std::to_string(gl4a_caps.essl_version) + " es\n"
                  "precision highp float;\n" + (vp_emulated ? viewport_fs_decls : "") +
                  (dc ? depth_clamp_fs_decls : "") + "void main()\n{\n" +
                  (vp_emulated ? viewport_fs_prologue : "") + (dc ? depth_clamp_prologue : "") +
                  (dc ? depth_clamp_epilogue : "") + "}\n";
        outs.push_back(fs);
    }
    if (clip_emulated || cull_emulated) {
        for (StageOut &so : outs) {
            if (so.stage != GL_FRAGMENT_SHADER)
                continue;
            std::string decls, checks;
            if (clip_emulated) {
                /* gl4a_ClipMask mirrors the GL_CLIP_DISTANCEi enables */
                decls += "in highp float gl4a_ClipDistance[8];\n"
                         "uniform highp int gl4a_ClipMask;\n";
                checks += "    for (int i = 0; i < 8; i++)\n"
                          "        if (((gl4a_ClipMask >> i) & 1) != 0 && gl4a_ClipDistance[i] < 0.0) discard;\n";
            }
            if (cull_emulated) {
                std::string ns = std::to_string(cull_emulated);
                decls += "in highp float gl4a_CullDistance[" + ns + "];\n";
                checks += "    for (int i = 0; i < " + ns + "; i++)\n"
                          "        if (gl4a_CullDistance[i] > 0.5) discard;\n";
            }
            insert_decls(so.essl, decls);
            wrap_main(so.essl, checks, "");
        }
    }

    /* compute work groups larger than the driver's limit */
    for (StageOut &so : outs) {
        if (so.stage != GL_COMPUTE_SHADER || !gl4a_caps.cs_coarsen)
            continue;
        const unsigned size[3] = { (unsigned)gl4a_caps.cs_max_size[0], (unsigned)gl4a_caps.cs_max_size[1],
                                   (unsigned)gl4a_caps.cs_max_size[2] };
        std::string err;
        if (!gl4a_coarsen_compute(so.essl, (unsigned)gl4a_caps.cs_max_invocations, size, err)) {
            log += "compute shader: " + err + "\n";
            res->log = dup_string(log);
            return;
        }
    }

    /* ES 3.1 extension directives last, so they cover GL4ALL's own additions too */
    for (StageOut &so : outs)
        add_es31_extensions(so.essl);
    if (validate_mode() > 0) {
        std::vector<std::pair<GLenum, std::string>> st;
        for (auto &o : outs)
            st.push_back({ o.stage, o.essl });
        std::string verr;
        if (!validate_es_program(st, req->separable, verr)) {
            GL4A_WARN("generated GLSL ES failed validation (it may not work on other drivers):\n%s",
                      verr.c_str());
            if (validate_mode() >= 2) {
                log += "generated GLSL ES failed validation:\n" + verr;
                res->log = dup_string(log);
                for (auto &u : inits)
                    free(u.name);
                return;
            }
        }
    }

    res->ok = true;
    if (!image_fixups.empty()) {
        res->image_fixups = (gl4a_image_fixup *)calloc(image_fixups.size(), sizeof(gl4a_image_fixup));
        for (const SpvImageFixup &f : image_fixups) {
            gl4a_image_fixup &o = res->image_fixups[res->num_image_fixups++];
            o.image = dup_string(f.image);
            o.sampler = f.sampler.empty() ? nullptr : dup_string(f.sampler);
            o.lod = f.lod.empty() ? nullptr : dup_string(f.lod);
            o.binding = f.binding;
            o.format = f.query == 1 ? GL4A_FIXUP_SAMPLES : f.query == 2 ? GL4A_FIXUP_LEVELS
                       : image_format_enum(f.format);
            o.target = f.dim == spv::DimBuffer ? GL_TEXTURE_BUFFER
                       : f.dim == spv::Dim3D   ? GL_TEXTURE_3D
                       : f.dim == spv::DimCube ? (f.arrayed ? GL_TEXTURE_CUBE_MAP_ARRAY : GL_TEXTURE_CUBE_MAP)
                       : f.ms ? (f.arrayed ? GL_TEXTURE_2D_MULTISAMPLE_ARRAY : GL_TEXTURE_2D_MULTISAMPLE)
                              : (f.arrayed ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D);
            if (f.query && f.dim == spv::Dim1D)
                o.target = f.arrayed ? GL_TEXTURE_1D_ARRAY : GL_TEXTURE_1D;
            if (f.query && f.dim == spv::DimRect)
                o.target = GL_TEXTURE_RECTANGLE;
        }
    }
    res->num_stages = (int)outs.size();
    for (size_t i = 0; i < outs.size(); i++) {
        res->stage[i] = outs[i].stage;
        res->essl[i] = dup_string(outs[i].essl);
        gl4a_dump_shader("translated", outs[i].stage, res->essl[i]);
    }
    res->uses_clip_emulation = clip_emulated;
    if (!dual_names[1].empty()) {
        res->uses_shader_blend = true;
        res->dual_source_names[0] = dup_string(dual_names[0]);
        res->dual_source_names[1] = dup_string(dual_names[1]);
    }
    if (!input_arrays.empty()) {
        res->input_arrays =
            (gl4a_input_array *)calloc(input_arrays.size(), sizeof(gl4a_input_array));
        for (size_t i = 0; i < input_arrays.size(); i++)
            res->input_arrays[i] = { dup_string(input_arrays[i].name), int(input_arrays[i].count),
                                     int(input_arrays[i].slots), input_arrays[i].location };
        res->num_input_arrays = (int)input_arrays.size();
    }
    res->input_locations_used = input_locations_used;
    if (!bool_uniforms.empty())
        res->bool_uniforms = dup_string(bool_uniforms);
    if (!image_bindings.assigned.empty()) {
        std::string names;
        for (const auto &kv : image_bindings.assigned)
            names += kv.first + " " + std::to_string(kv.second.second) + "\n";
        res->auto_images = dup_string(names);
    }
    if (!xfb.empty())
        res->xfb = dup_string(xfb);
    if (!inits.empty()) {
        res->inits = (gl4a_uniform_init *)calloc(inits.size(), sizeof(gl4a_uniform_init));
        memcpy(res->inits, inits.data(), inits.size() * sizeof(gl4a_uniform_init));
        res->num_inits = (int)inits.size();
    }
    res->log = dup_string(log);
}

extern "C" void gl4a_link_result_free(struct gl4a_link_result *res)
{
    for (int i = 0; i < res->num_stages; i++)
        free(res->essl[i]);
    for (int i = 0; i < res->num_inits; i++)
        free(res->inits[i].name);
    free(res->inits);
    free(res->log);
    free(res->dual_source_names[0]);
    free(res->dual_source_names[1]);
    for (int i = 0; i < res->num_image_fixups; i++) {
        free(res->image_fixups[i].image);
        free(res->image_fixups[i].sampler);
        free(res->image_fixups[i].lod);
    }
    free(res->image_fixups);
    for (int i = 0; i < res->num_input_arrays; i++)
        free(res->input_arrays[i].name);
    free(res->input_arrays);
    free(res->bool_uniforms);
    free(res->auto_images);
    free(res->xfb);
    memset(res, 0, sizeof(*res));
}
