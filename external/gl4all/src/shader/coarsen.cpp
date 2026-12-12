/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compute work groups larger than the driver allows (GL 4.3 requires 1024
 * invocations; Mali offers 512): each driver invocation runs K logical
 * invocations ("lanes"), like a SIMD unit with an execution mask.
 *
 * Works on the structured GLSL ES that SPIRV-Cross generates:
 *  - straight-line code between barriers ("regions") becomes a function that
 *    runs once per active lane, with the invocation ids of that lane;
 *  - control flow containing barrier() runs once per driver invocation: branch
 *    conditions are evaluated per lane, and lanes that take the other side,
 *    leave a loop, continue or return are masked off (barriers must be in
 *    uniform control flow, so lanes normally agree);
 *  - variables live in more than one region, and global variables, become
 *    per-lane arrays; functions containing barriers take their parameters and
 *    return values through per-lane arrays. */
#include "coarsen.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

namespace {

struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};

bool ident_start(char c) { return isalpha((unsigned char)c) || c == '_'; }
bool ident_char(char c) { return isalnum((unsigned char)c) || c == '_'; }

std::string trim(const std::string &s)
{
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a]))
        a++;
    while (b > a && isspace((unsigned char)s[b - 1]))
        b--;
    return s.substr(a, b - a);
}

/* Identifiers in an expression that are not member names. */
std::set<std::string> idents(const std::string &s)
{
    std::set<std::string> r;
    for (size_t i = 0; i < s.size();) {
        if (ident_start(s[i])) {
            size_t j = i;
            while (j < s.size() && ident_char(s[j]))
                j++;
            size_t p = i;
            while (p > 0 && isspace((unsigned char)s[p - 1]))
                p--;
            if (!(p > 0 && s[p - 1] == '.'))
                r.insert(s.substr(i, j - i));
            i = j;
        } else if (isdigit((unsigned char)s[i])) {
            while (i < s.size() && (ident_char(s[i]) || s[i] == '.'))
                i++;
        } else {
            i++;
        }
    }
    return r;
}

/* Replaces identifiers (not member names, not calls) using map. */
std::string rename(const std::string &s, const std::map<std::string, std::string> &map)
{
    if (map.empty())
        return s;
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (ident_start(s[i])) {
            size_t j = i;
            while (j < s.size() && ident_char(s[j]))
                j++;
            std::string id = s.substr(i, j - i);
            size_t p = i;
            while (p > 0 && isspace((unsigned char)s[p - 1]))
                p--;
            bool member = p > 0 && s[p - 1] == '.';
            auto it = member ? map.end() : map.find(id);
            out += it == map.end() ? id : it->second;
            i = j;
        } else if (isdigit((unsigned char)s[i])) {
            size_t j = i;
            while (j < s.size() && (ident_char(s[j]) || s[j] == '.'))
                j++;
            out += s.substr(i, j - i);
            i = j;
        } else {
            out += s[i++];
        }
    }
    return out;
}

bool has_call(const std::string &s, const std::string &fn)
{
    for (size_t i = s.find(fn); i != std::string::npos; i = s.find(fn, i + 1)) {
        if (i > 0 && (ident_char(s[i - 1]) || s[i - 1] == '.'))
            continue;
        size_t j = i + fn.size();
        if (j < s.size() && ident_char(s[j]))
            continue;
        while (j < s.size() && isspace((unsigned char)s[j]))
            j++;
        if (j < s.size() && s[j] == '(')
            return true;
    }
    return false;
}

/* Splits at top-level commas. */
std::vector<std::string> split_commas(const std::string &s)
{
    std::vector<std::string> r;
    int depth = 0;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '(' || c == '[' || c == '{')
            depth++;
        else if (c == ')' || c == ']' || c == '}')
            depth--;
        else if (c == ',' && depth == 0) {
            r.push_back(trim(s.substr(start, i - start)));
            start = i + 1;
        }
    }
    std::string last = trim(s.substr(start));
    if (!last.empty() || !r.empty())
        r.push_back(last);
    return r;
}

/* ------------------------------------------------------------ statements */

struct Stmt {
    enum Kind { SIMPLE, BLOCK, IF, FOR, WHILE, DO, SWITCH, BREAK, CONTINUE, RETURN, LABEL } k;
    std::string text; /* SIMPLE: statement without ';'; RETURN: value; LABEL: "case X:" */
    std::string cond, init, step;
    std::vector<Stmt> kids; /* BLOCK/SWITCH: statements; IF: then [, else]; loops: body */
    bool barrier = false;
};

class Parser {
public:
    Parser(const std::string &s, size_t b, size_t e) : s(s), i(b), end(e) {}

    std::vector<Stmt> list()
    {
        std::vector<Stmt> r;
        for (;;) {
            ws();
            if (i >= end)
                break;
            r.push_back(stmt());
        }
        return r;
    }

private:
    const std::string &s;
    size_t i, end;

    void ws()
    {
        for (;;) {
            while (i < end && isspace((unsigned char)s[i]))
                i++;
            if (i + 1 < end && s[i] == '/' && s[i + 1] == '/') {
                while (i < end && s[i] != '\n')
                    i++;
            } else if (i + 1 < end && s[i] == '/' && s[i + 1] == '*') {
                size_t e = s.find("*/", i + 2);
                i = e == std::string::npos ? end : e + 2;
            } else {
                break;
            }
        }
    }

    bool keyword(const char *kw)
    {
        size_t n = strlen(kw);
        if (s.compare(i, n, kw) == 0 && (i + n >= end || !ident_char(s[i + n]))) {
            i += n;
            return true;
        }
        return false;
    }

    size_t match(char open, char close, size_t from)
    {
        int depth = 0;
        for (size_t j = from; j < end; j++) {
            if (s[j] == open)
                depth++;
            else if (s[j] == close && --depth == 0)
                return j;
        }
        throw Error("unbalanced brackets");
    }

    std::string paren()
    {
        ws();
        if (i >= end || s[i] != '(')
            throw Error("expected (");
        size_t e = match('(', ')', i);
        std::string r = s.substr(i + 1, e - i - 1);
        i = e + 1;
        return r;
    }

    /* text up to the next ';' at depth 0 (consumed) */
    std::string until_semicolon()
    {
        int depth = 0;
        size_t b = i;
        for (; i < end; i++) {
            char c = s[i];
            if (c == '(' || c == '[' || c == '{')
                depth++;
            else if (c == ')' || c == ']' || c == '}')
                depth--;
            else if (c == ';' && depth == 0) {
                std::string r = trim(s.substr(b, i - b));
                i++;
                return r;
            }
        }
        throw Error("missing ;");
    }

    Stmt stmt()
    {
        ws();
        Stmt st;
        if (s[i] == '{') {
            size_t e = match('{', '}', i);
            Parser p(s, i + 1, e);
            st.k = Stmt::BLOCK;
            st.kids = p.list();
            i = e + 1;
        } else if (keyword("if")) {
            st.k = Stmt::IF;
            st.cond = paren();
            st.kids.push_back(stmt());
            ws();
            if (keyword("else"))
                st.kids.push_back(stmt());
        } else if (keyword("for")) {
            st.k = Stmt::FOR;
            std::string h = paren();
            Parser p(h, 0, h.size());
            st.init = p.until_semicolon();
            st.cond = p.until_semicolon();
            st.step = trim(h.substr(p.i));
            st.kids.push_back(stmt());
        } else if (keyword("while")) {
            st.k = Stmt::WHILE;
            st.cond = paren();
            st.kids.push_back(stmt());
        } else if (keyword("do")) {
            st.k = Stmt::DO;
            st.kids.push_back(stmt());
            ws();
            if (!keyword("while"))
                throw Error("expected while");
            st.cond = paren();
            ws();
            if (i < end && s[i] == ';')
                i++;
        } else if (keyword("switch")) {
            st.k = Stmt::SWITCH;
            st.cond = paren();
            ws();
            size_t e = match('{', '}', i);
            Parser p(s, i + 1, e);
            st.kids = p.list();
            i = e + 1;
        } else if (keyword("case") || keyword("default")) {
            size_t b = i;
            while (i < end && s[i] != ':')
                i++;
            st.k = Stmt::LABEL;
            st.text = s.substr(b, i - b);
            st.cond = s.compare(b - 4, 4, "case") == 0 ? "case" : "default";
            i++;
        } else if (keyword("break")) {
            st.k = Stmt::BREAK;
            until_semicolon();
        } else if (keyword("continue")) {
            st.k = Stmt::CONTINUE;
            until_semicolon();
        } else if (keyword("return")) {
            st.k = Stmt::RETURN;
            st.text = until_semicolon();
        } else {
            st.k = Stmt::SIMPLE;
            st.text = until_semicolon();
        }
        return st;
    }
};

/* ------------------------------------------------------------ declarations */

const std::set<std::string> &builtin_types()
{
    static const std::set<std::string> t = {
        "bool", "int", "uint", "float", "vec2", "vec3", "vec4", "ivec2", "ivec3", "ivec4",
        "uvec2", "uvec3", "uvec4", "bvec2", "bvec3", "bvec4", "mat2", "mat3", "mat4",
        "mat2x2", "mat2x3", "mat2x4", "mat3x2", "mat3x3", "mat3x4", "mat4x2", "mat4x3", "mat4x4",
    };
    return t;
}

struct Declarator {
    std::string name, suffix, init; /* suffix: array dimensions "[4]" */
};

struct Decl {
    std::string type; /* without precision/const qualifiers */
    std::vector<Declarator> vars;
};

/* Parses "[const] [precision] TYPE a [= x], b[2] [= y]" (false if not a declaration). */
bool parse_decl(const std::string &text, const std::set<std::string> &structs, Decl &d)
{
    size_t i = 0;
    auto word = [&](std::string &w) {
        while (i < text.size() && isspace((unsigned char)text[i]))
            i++;
        size_t b = i;
        while (i < text.size() && ident_char(text[i]))
            i++;
        w = text.substr(b, i - b);
        return !w.empty() && ident_start(w[0]);
    };
    std::string w;
    size_t save;
    for (;;) {
        save = i;
        if (!word(w))
            return false;
        if (w == "const" || w == "highp" || w == "mediump" || w == "lowp")
            continue;
        break;
    }
    if (!builtin_types().count(w) && !structs.count(w)) {
        i = save;
        return false;
    }
    d.type = w;
    while (i < text.size() && isspace((unsigned char)text[i]))
        i++;
    if (i < text.size() && text[i] == '[')
        return false; /* "T[] x" form: SPIRV-Cross does not emit it */
    std::string rest = text.substr(i);
    for (const std::string &part : split_commas(rest)) {
        Declarator v;
        size_t j = 0;
        while (j < part.size() && ident_char(part[j]))
            j++;
        v.name = part.substr(0, j);
        if (v.name.empty() || !ident_start(v.name[0]))
            return false;
        size_t eq = std::string::npos;
        int depth = 0;
        for (size_t k = j; k < part.size(); k++) {
            if (part[k] == '[' || part[k] == '(')
                depth++;
            else if (part[k] == ']' || part[k] == ')')
                depth--;
            else if (part[k] == '=' && depth == 0) {
                eq = k;
                break;
            }
        }
        v.suffix = trim(part.substr(j, eq == std::string::npos ? std::string::npos : eq - j));
        if (!v.suffix.empty() && v.suffix[0] != '[')
            return false;
        if (eq != std::string::npos)
            v.init = trim(part.substr(eq + 1));
        d.vars.push_back(v);
    }
    return !d.vars.empty();
}

/* ------------------------------------------------------------ the transform */

struct Param {
    std::string qual; /* in, out, inout */
    std::string type, name, suffix;
};

struct Function {
    std::string ret, name;
    std::vector<Param> params;
    size_t begin, end; /* whole definition in the source */
    size_t body_begin, body_end;
    std::vector<Stmt> body;
    bool barrier = false;
    int id = 0;
};

struct Region {
    std::vector<Stmt> stmts;
    Function *fn;
    int loop; /* innermost barrier loop, -1 if none */
};

class Coarsener {
public:
    Coarsener(std::string &src, int k, unsigned phys, unsigned lx, unsigned ly, unsigned lz)
        : src(src), K(k), P(phys), X(lx), Y(ly), Z(lz)
    {
    }

    void run()
    {
        scan_top_level();
        for (Function &f : fns)
            f.body = Parser(src, f.body_begin, f.body_end).list();
        /* functions containing barriers, transitively */
        for (bool changed = true; changed;) {
            changed = false;
            for (Function &f : fns) {
                if (f.barrier)
                    continue;
                if (mark(f.body)) {
                    f.barrier = true;
                    changed = true;
                }
            }
        }
        Function *main = find("main");
        if (!main)
            throw Error("no main");
        main->barrier = true;
        for (Function &f : fns)
            if (f.barrier && f.name != "main")
                for (const Param &p : f.params)
                    if (p.type.find("sampler") != std::string::npos ||
                        p.type.find("image") != std::string::npos)
                        throw Error("function " + f.name + " has opaque parameters");
        int id = 0;
        for (Function &f : fns)
            f.id = id++;

        std::map<std::string, std::string> fn_text;
        for (Function &f : fns) {
            if (!f.barrier)
                continue;
            cur_fn = &f;
            loops.clear();
            std::string body;
            if (f.name == "main")
                body += "    for (int gl4a_i = 0; gl4a_i < " + std::to_string(K) + "; gl4a_i++)\n"
                        "    {\n"
                        "        gl4a_m[gl4a_i] = uint(gl4a_i) * " + std::to_string(P) +
                        "u + gl_LocalInvocationIndex < " + std::to_string(X * Y * Z) + "u;\n"
                        "        gl4a_ret[gl4a_i] = false;\n"
                        "    }\n";
            body += control(f.body, 1);
            flush(body, 1);
            fn_text[f.name] = body;
        }
        decide_arrays();
        emit(fn_text);
    }

private:
    std::string &src;
    int K;
    unsigned P, X, Y, Z;
    std::set<std::string> structs;
    std::vector<Function> fns;
    struct Global {
        std::string type, name, suffix, init;
        size_t begin, end;
    };
    std::vector<Global> globals;
    std::vector<Region> regions;
    std::vector<Stmt> run_stmts; /* the region being collected */
    Function *cur_fn = nullptr;
    std::vector<int> loops; /* barrier loop ids, innermost last */
    int next_cond = 0, next_loop = 0, next_tmp = 0;
    std::vector<std::string> decls; /* generated global declarations */
    /* per function: variables kept per lane, name -> type info */
    std::map<int, std::map<std::string, std::pair<std::string, std::string>>> fn_arrays;

    Function *find(const std::string &name)
    {
        for (Function &f : fns)
            if (f.name == name)
                return &f;
        return nullptr;
    }

    bool is_barrier_call(const std::string &text) const
    {
        if (has_call(text, "barrier"))
            return true;
        for (const Function &f : fns)
            if (f.barrier && has_call(text, f.name))
                return true;
        return false;
    }

    bool mark(std::vector<Stmt> &list)
    {
        bool any = false;
        for (Stmt &st : list) {
            bool b = false;
            if (st.k == Stmt::SIMPLE || st.k == Stmt::RETURN)
                b = is_barrier_call(st.text);
            if (st.k == Stmt::IF || st.k == Stmt::WHILE || st.k == Stmt::FOR || st.k == Stmt::DO) {
                if (is_barrier_call(st.cond + ";" + st.init + ";" + st.step))
                    throw Error("call of a function with barriers in a condition");
            }
            if (mark(st.kids))
                b = true;
            st.barrier = b;
            any = any || b;
        }
        return any;
    }

    /* --- top level --- */
    void scan_top_level()
    {
        size_t i = 0, n = src.size();
        while (i < n) {
            while (i < n && isspace((unsigned char)src[i]))
                i++;
            if (i >= n)
                break;
            if (src[i] == '#') {
                i = src.find('\n', i);
                if (i == std::string::npos)
                    break;
                continue;
            }
            size_t b = i;
            /* a top-level item ends at ';' at depth 0, or is a function / struct */
            int depth = 0;
            size_t j = i;
            for (; j < n; j++) {
                char c = src[j];
                if (c == '(' || c == '[')
                    depth++;
                else if (c == ')' || c == ']')
                    depth--;
                else if (depth == 0 && (c == ';' || c == '{'))
                    break;
            }
            if (j >= n)
                break;
            std::string head = trim(src.substr(b, j - b));
            if (src[j] == ';') {
                top_decl(head, b, j + 1);
                i = j + 1;
                continue;
            }
            /* '{': struct, block or function */
            int d = 0;
            size_t e = j;
            for (; e < n; e++) {
                if (src[e] == '{')
                    d++;
                else if (src[e] == '}' && --d == 0)
                    break;
            }
            if (head.compare(0, 6, "struct") == 0) {
                structs.insert(trim(head.substr(6)));
            } else if (head.find('(') != std::string::npos && head.back() == ')' &&
                       head.find("layout") != 0 && head.find("uniform") == std::string::npos &&
                       head.find("buffer") == std::string::npos) {
                function(head, b, j, e);
            }
            /* interface blocks / structs end with "} name;" */
            size_t semi = e + 1;
            while (semi < n && src[semi] != ';' && src[semi] != '\n' && semi < e + 200)
                semi++;
            i = (semi < n && src[semi] == ';' && head.find('(') == std::string::npos) ? semi + 1 : e + 1;
        }
    }

    void top_decl(const std::string &head, size_t b, size_t e)
    {
        /* only plain (private) variables are per invocation */
        std::set<std::string> w = idents(head);
        for (const char *k : { "uniform", "in", "out", "buffer", "shared", "const", "layout", "precision",
                               "struct", "invariant" })
            if (w.count(k))
                return;
        Decl d;
        if (!parse_decl(head, structs, d))
            return;
        for (const Declarator &v : d.vars)
            globals.push_back({ d.type, v.name, v.suffix, v.init, b, e });
    }

    void function(const std::string &head, size_t b, size_t brace, size_t e)
    {
        Function f;
        size_t lp = head.find('(');
        std::string sig = trim(head.substr(0, lp));
        size_t sp = sig.find_last_of(" \t");
        f.ret = trim(sig.substr(0, sp));
        f.name = trim(sig.substr(sp + 1));
        std::string ps = head.substr(lp + 1, head.size() - lp - 2);
        for (const std::string &p : split_commas(ps)) {
            if (p.empty() || p == "void")
                continue;
            std::vector<std::string> w;
            size_t i = 0;
            while (i < p.size()) {
                while (i < p.size() && isspace((unsigned char)p[i]))
                    i++;
                size_t s0 = i;
                while (i < p.size() && !isspace((unsigned char)p[i]))
                    i++;
                if (i > s0)
                    w.push_back(p.substr(s0, i - s0));
            }
            Param pr;
            pr.qual = "in";
            size_t k = 0;
            for (; k < w.size(); k++) {
                if (w[k] == "in" || w[k] == "out" || w[k] == "inout")
                    pr.qual = w[k];
                else if (w[k] != "const" && w[k] != "highp" && w[k] != "mediump" && w[k] != "lowp")
                    break;
            }
            if (k + 1 >= w.size())
                throw Error("cannot parse parameter '" + p + "'");
            pr.type = w[k];
            std::string nm = w[k + 1];
            size_t br = nm.find('[');
            pr.name = nm.substr(0, br);
            pr.suffix = br == std::string::npos ? "" : nm.substr(br);
            f.params.push_back(pr);
        }
        f.begin = b;
        f.end = e + 1;
        f.body_begin = brace + 1;
        f.body_end = e;
        fns.push_back(f);
    }

    /* --- control code --- */
    std::string ind(int n) { return std::string(4 * n, ' '); }

    std::string lanes(int lv, const std::string &body)
    {
        return ind(lv) + "for (int gl4a_i = 0; gl4a_i < " + std::to_string(K) + "; gl4a_i++)\n" +
               ind(lv) + "{\n" + body + ind(lv) + "}\n";
    }

    std::string ret_flags() const
    {
        return cur_fn->name == "main" ? "gl4a_ret" : "gl4a_fret" + std::to_string(cur_fn->id);
    }

    /* mask = saved & !(returned | left or continued the innermost barrier loop) */
    std::string restore(int lv, const std::string &saved)
    {
        std::string e = saved + "[gl4a_i] && !" + ret_flags() + "[gl4a_i]";
        if (!loops.empty()) {
            std::string l = std::to_string(loops.back());
            e += " && !gl4a_brk" + l + "[gl4a_i] && !gl4a_cnt" + l + "[gl4a_i]";
        }
        return lanes(lv, ind(lv + 1) + "gl4a_m[gl4a_i] = " + e + ";\n");
    }

    void flush(std::string &out, int lv)
    {
        bool code = false;
        for (const Stmt &s : run_stmts) {
            Decl d;
            if (!(s.k == Stmt::SIMPLE && parse_decl(s.text, structs, d) && all_uninit(d)))
                code = true;
        }
        if (run_stmts.empty())
            return;
        int id = (int)regions.size();
        regions.push_back({ run_stmts, cur_fn, loops.empty() ? -1 : loops.back() });
        run_stmts.clear();
        if (!code)
            return; /* declarations only: nothing to run */
        out += lanes(lv, ind(lv + 1) + "if (gl4a_m[gl4a_i])\n" + ind(lv + 1) + "{\n" + ind(lv + 2) +
                             "gl4a_k = gl4a_i;\n" + ind(lv + 2) + "gl4a_ids();\n" + ind(lv + 2) +
                             "gl4a_r" + std::to_string(id) + "();\n" + ind(lv + 1) + "}\n");
    }

    static bool all_uninit(const Decl &d)
    {
        for (const Declarator &v : d.vars)
            if (!v.init.empty())
                return false;
        return true;
    }

    Stmt simple(const std::string &t)
    {
        Stmt s;
        s.k = Stmt::SIMPLE;
        s.text = t;
        return s;
    }

    std::string new_mask(int lv, std::string &out)
    {
        std::string n = "gl4a_s" + std::to_string(next_tmp++);
        out += ind(lv) + "bool " + n + "[" + std::to_string(K) + "] = gl4a_m;\n";
        return n;
    }

    std::string control(const std::vector<Stmt> &list, int lv)
    {
        std::string out;
        for (const Stmt &st : list) {
            if (!st.barrier) {
                run_stmts.push_back(st);
                continue;
            }
            switch (st.k) {
            case Stmt::SIMPLE:
                if (trim(st.text) == "barrier()") {
                    flush(out, lv);
                    out += ind(lv) + "barrier();\n";
                } else {
                    call(st.text, out, lv);
                }
                break;
            case Stmt::BLOCK:
                out += control(st.kids, lv);
                break;
            case Stmt::IF: {
                int c = next_cond++;
                std::string cn = "gl4a_c" + std::to_string(c);
                decls.push_back("bool " + cn + "[" + std::to_string(K) + "];");
                run_stmts.push_back(simple(cn + "[gl4a_k] = (" + st.cond + ")"));
                flush(out, lv);
                out += ind(lv) + "{\n";
                std::string m0 = new_mask(lv + 1, out);
                out += ind(lv + 1) + "bool gl4a_t = false, gl4a_f = false;\n";
                out += lanes(lv + 1, ind(lv + 2) + "if (" + m0 + "[gl4a_i]) { if (" + cn +
                                         "[gl4a_i]) gl4a_t = true; else gl4a_f = true; }\n");
                for (int side = 0; side < (int)st.kids.size(); side++) {
                    out += ind(lv + 1) + (side ? "if (gl4a_f)\n" : "if (gl4a_t)\n") + ind(lv + 1) + "{\n";
                    out += lanes(lv + 2, ind(lv + 3) + "gl4a_m[gl4a_i] = " + m0 + "[gl4a_i] && " +
                                             (side ? "!" : "") + cn + "[gl4a_i];\n");
                    out += control({ st.kids[side] }, lv + 2);
                    flush(out, lv + 2);
                    out += ind(lv + 1) + "}\n";
                }
                out += restore(lv + 1, m0);
                out += ind(lv) + "}\n";
                break;
            }
            case Stmt::FOR: case Stmt::WHILE: case Stmt::DO:
                loop(st, out, lv);
                break;
            default:
                throw Error("barrier inside a switch or other construct");
            }
        }
        return out;
    }

    void loop(const Stmt &st, std::string &out, int lv)
    {
        int l = next_loop++;
        std::string ls = std::to_string(l), Ks = std::to_string(K);
        decls.push_back("bool gl4a_brk" + ls + "[" + Ks + "];");
        decls.push_back("bool gl4a_cnt" + ls + "[" + Ks + "];");
        int c = next_cond++;
        std::string cn = "gl4a_c" + std::to_string(c);
        decls.push_back("bool " + cn + "[" + Ks + "];");
        if (st.k == Stmt::FOR && !st.init.empty())
            run_stmts.push_back(simple(st.init));
        flush(out, lv);
        out += ind(lv) + "{\n";
        std::string entry = new_mask(lv + 1, out);
        std::string in = "gl4a_l" + std::to_string(next_tmp++);
        out += ind(lv + 1) + "bool " + in + "[" + Ks + "] = gl4a_m;\n";
        out += lanes(lv + 1, ind(lv + 2) + "gl4a_brk" + ls + "[gl4a_i] = false;\n");
        out += ind(lv + 1) + "for (;;)\n" + ind(lv + 1) + "{\n";
        auto test = [&](int at) {
            std::string cond = st.cond.empty() ? "true" : st.cond;
            run_stmts.push_back(simple(cn + "[gl4a_k] = (" + cond + ")"));
            out += lanes(at, ind(at + 1) + "gl4a_m[gl4a_i] = " + in + "[gl4a_i];\n");
            flush(out, at);
            out += ind(at) + "bool gl4a_any = false;\n";
            out += lanes(at, ind(at + 1) + in + "[gl4a_i] = " + in + "[gl4a_i] && " + cn + "[gl4a_i];\n" +
                                 ind(at + 1) + "gl4a_any = gl4a_any || " + in + "[gl4a_i];\n");
            out += ind(at) + "if (!gl4a_any)\n" + ind(at + 1) + "break;\n";
        };
        if (st.k != Stmt::DO)
            test(lv + 2);
        out += lanes(lv + 2, ind(lv + 3) + "gl4a_cnt" + ls + "[gl4a_i] = false;\n" + ind(lv + 3) +
                                 "gl4a_m[gl4a_i] = " + in + "[gl4a_i];\n");
        loops.push_back(l);
        out += control(st.kids, lv + 2);
        flush(out, lv + 2);
        loops.pop_back();
        out += lanes(lv + 2, ind(lv + 3) + in + "[gl4a_i] = " + in + "[gl4a_i] && !gl4a_brk" + ls +
                                 "[gl4a_i] && !" + ret_flags() + "[gl4a_i];\n" + ind(lv + 3) +
                                 "gl4a_m[gl4a_i] = " + in + "[gl4a_i];\n");
        if (st.k == Stmt::FOR && !st.step.empty()) {
            run_stmts.push_back(simple(st.step));
            flush(out, lv + 2);
        }
        if (st.k == Stmt::DO)
            test(lv + 2);
        out += ind(lv + 1) + "}\n";
        out += lanes(lv + 1, ind(lv + 2) + "gl4a_m[gl4a_i] = " + entry + "[gl4a_i] && !" + ret_flags() +
                                 "[gl4a_i];\n");
        out += ind(lv) + "}\n";
    }

    /* a call of a function containing barriers: "f(a);", "x = f(a);", "T x = f(a);" */
    void call(const std::string &text, std::string &out, int lv)
    {
        Function *f = nullptr;
        for (Function &g : fns)
            if (g.barrier && has_call(text, g.name))
                f = &g;
        if (!f)
            throw Error("barrier in an unsupported statement: " + text);
        size_t at = text.find(f->name + "(");
        while (at != std::string::npos && at > 0 && ident_char(text[at - 1]))
            at = text.find(f->name + "(", at + 1);
        std::string lhs = trim(text.substr(0, at));
        size_t lp = at + f->name.size();
        int depth = 0;
        size_t rp = lp;
        for (; rp < text.size(); rp++) {
            if (text[rp] == '(')
                depth++;
            else if (text[rp] == ')' && --depth == 0)
                break;
        }
        if (rp >= text.size() || !trim(text.substr(rp + 1)).empty())
            throw Error("call of " + f->name + " inside an expression: " + text);
        std::vector<std::string> args = split_commas(text.substr(lp + 1, rp - lp - 1));
        if (args.size() != f->params.size())
            throw Error("argument count of " + f->name);
        std::string fid = std::to_string(f->id);
        for (size_t i = 0; i < args.size(); i++)
            if (f->params[i].qual != "out")
                run_stmts.push_back(simple("gl4a_p" + fid + "_" + std::to_string(i) + "[gl4a_k] = " + args[i]));
        flush(out, lv);
        out += ind(lv) + "{\n";
        std::string me = new_mask(lv + 1, out);
        out += lanes(lv + 1, ind(lv + 2) + "gl4a_fret" + fid + "[gl4a_i] = false;\n");
        out += ind(lv + 1) + f->name + "();\n";
        out += ind(lv + 1) + "gl4a_m = " + me + ";\n";
        out += ind(lv) + "}\n";
        for (size_t i = 0; i < args.size(); i++)
            if (f->params[i].qual != "in")
                run_stmts.push_back(simple(args[i] + " = gl4a_p" + fid + "_" + std::to_string(i) + "[gl4a_k]"));
        if (!lhs.empty()) {
            if (lhs.back() != '=')
                throw Error("unsupported call statement: " + text);
            run_stmts.push_back(simple(trim(lhs.substr(0, lhs.size() - 1)) + " = gl4a_rv" + fid + "[gl4a_k]"));
        }
    }

    /* --- per-lane variables --- */
    void collect(const std::vector<Stmt> &list, int region, std::map<std::string, std::set<int>> &uses,
                 std::map<std::string, std::pair<std::string, std::string>> &types)
    {
        for (const Stmt &s : list) {
            std::string t = s.text + " " + s.cond + " " + s.init + " " + s.step;
            for (const std::string &id : idents(t))
                uses[id].insert(region);
            Decl d;
            if (s.k == Stmt::SIMPLE && parse_decl(s.text, structs, d))
                for (const Declarator &v : d.vars)
                    types[v.name] = { d.type, v.suffix };
            if (s.k == Stmt::FOR) {
                Decl fd;
                if (parse_decl(s.init, structs, fd))
                    for (const Declarator &v : fd.vars)
                        types[v.name] = { fd.type, v.suffix };
            }
            collect(s.kids, region, uses, types);
        }
    }

    void decide_arrays()
    {
        for (Function &f : fns) {
            if (!f.barrier)
                continue;
            std::map<std::string, std::set<int>> uses;
            std::map<std::string, std::pair<std::string, std::string>> types;
            for (size_t r = 0; r < regions.size(); r++)
                if (regions[r].fn == &f)
                    collect(regions[r].stmts, (int)r, uses, types);
            auto &arr = fn_arrays[f.id];
            for (auto &t : types)
                if (uses[t.first].size() > 1)
                    arr[t.first] = t.second;
        }
    }

    std::map<std::string, std::string> rename_map(const Function &f)
    {
        std::map<std::string, std::string> m;
        for (const Global &g : globals)
            m[g.name] = "gl4a_g_" + g.name + "[gl4a_k]";
        m["gl_LocalInvocationID"] = "gl4a_lid";
        m["gl_LocalInvocationIndex"] = "gl4a_lidx";
        m["gl_GlobalInvocationID"] = "gl4a_gid";
        m["gl_WorkGroupSize"] = "gl4a_wgsize";
        if (!f.barrier)
            return m;
        std::string fid = std::to_string(f.id);
        for (auto &a : fn_arrays[f.id])
            m[a.first] = "gl4a_v" + fid + "_" + a.first + "[gl4a_k]";
        for (size_t i = 0; i < f.params.size(); i++)
            m[f.params[i].name] = "gl4a_p" + fid + "_" + std::to_string(i) + "[gl4a_k]";
        return m;
    }

    /* lane code of a region (break_depth/cont_depth: enclosing lane-local
     * constructs that capture break/continue) */
    void lane(const Stmt &s, const Region &r, const std::map<std::string, std::string> &m, int lv,
              int break_depth, int cont_depth, std::string &out)
    {
        auto R = [&](const std::string &t) { return rename(t, m); };
        std::string fid = std::to_string(r.fn->id);
        bool main = r.fn->name == "main";
        std::string exit = main ? "gl4a_ret" : "gl4a_fret" + fid;
        switch (s.k) {
        case Stmt::SIMPLE: {
            Decl d;
            if (parse_decl(s.text, structs, d)) {
                std::vector<Declarator> keep;
                for (const Declarator &v : d.vars) {
                    if (m.count(v.name) && m.at(v.name).compare(0, 6, "gl4a_v") == 0) {
                        if (!v.init.empty())
                            out += ind(lv) + m.at(v.name) + " = " + R(v.init) + ";\n";
                    } else {
                        keep.push_back(v);
                    }
                }
                if (!keep.empty()) {
                    out += ind(lv) + d.type + " ";
                    for (size_t i = 0; i < keep.size(); i++)
                        out += (i ? ", " : "") + keep[i].name + keep[i].suffix +
                               (keep[i].init.empty() ? "" : " = " + R(keep[i].init));
                    out += ";\n";
                }
            } else {
                out += ind(lv) + R(s.text) + ";\n";
            }
            break;
        }
        case Stmt::BLOCK:
            out += ind(lv) + "{\n";
            for (const Stmt &k : s.kids)
                lane(k, r, m, lv + 1, break_depth, cont_depth, out);
            out += ind(lv) + "}\n";
            break;
        case Stmt::IF:
            out += ind(lv) + "if (" + R(s.cond) + ")\n";
            lane_body(s.kids[0], r, m, lv, break_depth, cont_depth, out);
            if (s.kids.size() > 1) {
                out += ind(lv) + "else\n";
                lane_body(s.kids[1], r, m, lv, break_depth, cont_depth, out);
            }
            break;
        case Stmt::FOR: {
            Decl d;
            std::string init = s.init;
            if (parse_decl(init, structs, d)) {
                bool arrayed = false;
                for (const Declarator &v : d.vars)
                    arrayed = arrayed || (m.count(v.name) && m.at(v.name).compare(0, 6, "gl4a_v") == 0);
                if (arrayed) {
                    /* declared per lane: assign before the loop */
                    lane(simple(init), r, m, lv, break_depth, cont_depth, out);
                    init.clear();
                }
            }
            out += ind(lv) + "for (" + R(init) + "; " + R(s.cond) + "; " + R(s.step) + ")\n";
            lane_body(s.kids[0], r, m, lv, break_depth + 1, cont_depth + 1, out);
            break;
        }
        case Stmt::WHILE:
            out += ind(lv) + "while (" + R(s.cond) + ")\n";
            lane_body(s.kids[0], r, m, lv, break_depth + 1, cont_depth + 1, out);
            break;
        case Stmt::DO:
            out += ind(lv) + "do\n";
            lane_body(s.kids[0], r, m, lv, break_depth + 1, cont_depth + 1, out);
            out += ind(lv) + "while (" + R(s.cond) + ");\n";
            break;
        case Stmt::SWITCH:
            out += ind(lv) + "switch (" + R(s.cond) + ")\n" + ind(lv) + "{\n";
            for (const Stmt &k : s.kids)
                lane(k, r, m, lv + 1, break_depth + 1, cont_depth, out);
            out += ind(lv) + "}\n";
            break;
        case Stmt::LABEL:
            out += ind(lv - 1) + (s.cond == "case" ? "case " + R(s.text) : std::string("default")) + ":\n";
            break;
        case Stmt::BREAK:
            if (break_depth > 0)
                out += ind(lv) + "break;\n";
            else if (r.loop >= 0)
                out += ind(lv) + "{ gl4a_brk" + std::to_string(r.loop) + "[gl4a_k] = true; gl4a_m[gl4a_k] = false; return; }\n";
            else
                throw Error("break outside a loop");
            break;
        case Stmt::CONTINUE:
            if (cont_depth > 0)
                out += ind(lv) + "continue;\n";
            else if (r.loop >= 0)
                out += ind(lv) + "{ gl4a_cnt" + std::to_string(r.loop) + "[gl4a_k] = true; gl4a_m[gl4a_k] = false; return; }\n";
            else
                throw Error("continue outside a loop");
            break;
        case Stmt::RETURN:
            out += ind(lv) + "{ ";
            if (!s.text.empty() && !main)
                out += "gl4a_rv" + fid + "[gl4a_k] = " + R(s.text) + "; ";
            out += exit + "[gl4a_k] = true; gl4a_m[gl4a_k] = false; return; }\n";
            break;
        }
    }

    void lane_body(const Stmt &s, const Region &r, const std::map<std::string, std::string> &m, int lv,
                   int bd, int cd, std::string &out)
    {
        if (s.k == Stmt::BLOCK) {
            lane(s, r, m, lv, bd, cd, out);
        } else {
            out += ind(lv) + "{\n";
            lane(s, r, m, lv + 1, bd, cd, out);
            out += ind(lv) + "}\n";
        }
    }

    /* --- output --- */
    void emit(std::map<std::string, std::string> &fn_text)
    {
        std::string Ks = std::to_string(K);
        std::string g;
        g += "const uvec3 gl4a_wgsize = uvec3(" + std::to_string(X) + "u, " + std::to_string(Y) + "u, " +
             std::to_string(Z) + "u);\n";
        g += "int gl4a_k;\nuvec3 gl4a_lid;\nuint gl4a_lidx;\nuvec3 gl4a_gid;\n";
        g += "bool gl4a_m[" + Ks + "];\nbool gl4a_ret[" + Ks + "];\n";
        for (const std::string &d : decls)
            g += d + "\n";
        for (Function &f : fns) {
            if (!f.barrier || f.name == "main")
                continue;
            std::string fid = std::to_string(f.id);
            g += "bool gl4a_fret" + fid + "[" + Ks + "];\n";
            if (f.ret != "void")
                g += f.ret + " gl4a_rv" + fid + "[" + Ks + "];\n";
            for (size_t i = 0; i < f.params.size(); i++)
                g += f.params[i].type + " gl4a_p" + fid + "_" + std::to_string(i) + "[" + Ks + "]" +
                     f.params[i].suffix + ";\n";
        }
        for (auto &fa : fn_arrays)
            for (auto &a : fa.second)
                g += a.second.first + " gl4a_v" + std::to_string(fa.first) + "_" + a.first + "[" + Ks +
                     "]" + a.second.second + ";\n";
        g += "void gl4a_ids()\n{\n"
             "    uint L = uint(gl4a_k) * " + std::to_string(P) + "u + gl_LocalInvocationIndex;\n"
             "    gl4a_lidx = L;\n"
             "    gl4a_lid = uvec3(L % gl4a_wgsize.x, (L / gl4a_wgsize.x) % gl4a_wgsize.y, "
             "L / (gl4a_wgsize.x * gl4a_wgsize.y));\n"
             "    gl4a_gid = gl_WorkGroupID * gl4a_wgsize + gl4a_lid;\n}\n";

        /* rebuild the source: globals per lane, functions renamed / replaced */
        std::string out;
        size_t pos = 0;
        struct Piece {
            size_t b, e;
            std::string text;
        };
        std::vector<Piece> pieces;
        std::set<size_t> done_globals;
        for (const Global &gl : globals) {
            if (done_globals.count(gl.begin))
                continue;
            done_globals.insert(gl.begin);
            std::string t;
            for (const Global &h : globals) {
                if (h.begin != gl.begin)
                    continue;
                std::string init;
                if (!h.init.empty()) {
                    init = " = " + h.type + h.suffix + "[" + Ks + "](";
                    for (int i = 0; i < K; i++)
                        init += (i ? ", " : "") + h.init;
                    init += ")";
                    if (!h.suffix.empty())
                        throw Error("initialized global array " + h.name);
                }
                t += h.type + " gl4a_g_" + h.name + "[" + Ks + "]" + h.suffix + init + ";\n";
            }
            pieces.push_back({ gl.begin, gl.end, t });
        }
        bool first_fn = true;
        for (Function &f : fns) {
            std::string text;
            if (first_fn) {
                text += g;
                /* region functions are defined before the first function that
                 * runs them; helpers they call come earlier in the source */
                first_fn = false;
            }
            auto m = rename_map(f);
            if (!f.barrier) {
                text += rename(src.substr(f.begin, f.end - f.begin), m);
            } else {
                for (size_t r = 0; r < regions.size(); r++) {
                    if (regions[r].fn != &f)
                        continue;
                    text += "void gl4a_r" + std::to_string(r) + "()\n{\n";
                    for (const Stmt &s : regions[r].stmts)
                        lane(s, regions[r], m, 1, 0, 0, text);
                    text += "}\n\n";
                }
                text += "void " + f.name + "()\n{\n" + fn_text[f.name] + "}\n";
            }
            pieces.push_back({ f.begin, f.end, text });
        }
        std::sort(pieces.begin(), pieces.end(), [](const Piece &a, const Piece &b) { return a.b < b.b; });
        for (const Piece &p : pieces) {
            out += src.substr(pos, p.b - pos);
            out += p.text;
            pos = p.e;
        }
        out += src.substr(pos);
        src = out;
    }
};

} // namespace

bool gl4a_coarsen_compute(std::string &essl, unsigned max_invocations, const unsigned max_size[3],
                          std::string &err)
{
    size_t at = essl.find("layout(local_size_x = ");
    if (at == std::string::npos)
        return true;
    unsigned x = 1, y = 1, z = 1;
    if (sscanf(essl.c_str() + at, "layout(local_size_x = %u, local_size_y = %u, local_size_z = %u)", &x,
               &y, &z) < 1)
        return true;
    unsigned n = x * y * z;
    if (n <= max_invocations && x <= max_size[0] && y <= max_size[1] && z <= max_size[2])
        return true;
    unsigned limit = std::min(max_invocations, max_size[0]);
    unsigned k = (n + limit - 1) / limit;
    unsigned p = (n + k - 1) / k;
    try {
        std::string src = essl;
        size_t end = src.find(')', at);
        src.replace(at, end + 1 - at,
                    "layout(local_size_x = " + std::to_string(p) + ", local_size_y = 1, local_size_z = 1)");
        Coarsener c(src, (int)k, p, x, y, z);
        c.run();
        essl = src;
        return true;
    } catch (const std::exception &e) {
        err = std::string("work group of ") + std::to_string(n) + " invocations exceeds the driver's " +
              std::to_string(max_invocations) + " and cannot be split: " + e.what();
        return false;
    }
}
