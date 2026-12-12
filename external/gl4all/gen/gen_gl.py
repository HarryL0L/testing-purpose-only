#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""GL4ALL code generator.

Reads the Khronos gl.xml registry and emits:
  gl4a_es_table.h / .c  - table of OpenGL ES 3.2 (+ curated extension) entry
                          points, loaded at runtime from the system driver.
  gl4a_entry.c          - weak default definitions of every exported desktop GL
                          entry point (pass-through to ES when the ES command has
                          identical semantics, otherwise an "unimplemented" stub).
                          Hand-written strong definitions in src/ override these.
  gl4a_procs.c          - sorted name -> function table for glXGetProcAddress,
                          including ARB/EXT alias names of exported commands.
  gl4a_enum_names.c     - enum value -> name lookup used for debug logging.
  gl4a_cmdlist.txt      - list of exported commands (used by coverage tooling).
"""
import sys, os, xml.etree.ElementTree as ET

xml_path, out_dir = sys.argv[1], sys.argv[2]
root = ET.parse(xml_path).getroot()

# ---------------------------------------------------------------- commands
class Cmd:
    pass

cmds = {}
for c in root.find('commands'):
    cmd = Cmd()
    proto = c.find('proto')
    cmd.name = proto.find('name').text
    cmd.ret = ''.join(proto.itertext())[:-len(cmd.name)].strip()
    cmd.params = []
    cmd.lens = []
    for p in c.findall('param'):
        pname = p.find('name').text
        ptype = ''.join(p.itertext()).strip()
        ptype = ptype[:-len(pname)].strip()
        cmd.params.append((ptype, pname))
        cmd.lens.append(p.get('len'))
    a = c.find('alias')
    cmd.alias = a.get('name') if a is not None else None
    cmds[cmd.name] = cmd

def feature_set(api, names, profile=None):
    s = set()
    for f in root.findall('feature'):
        if f.get('api') != api or f.get('name') not in names:
            continue
        for req in f.findall('require'):
            if req.get('profile') not in (None, profile):
                continue
            for c in req.findall('command'):
                s.add(c.get('name'))
        for rem in f.findall('remove'):
            if rem.get('profile') not in (None, profile):
                continue
            for c in rem.findall('command'):
                s.discard(c.get('name'))
    return s

GL_VERSIONS = ['GL_VERSION_1_0', 'GL_VERSION_1_1', 'GL_VERSION_1_2', 'GL_VERSION_1_3',
               'GL_VERSION_1_4', 'GL_VERSION_1_5', 'GL_VERSION_2_0', 'GL_VERSION_2_1',
               'GL_VERSION_3_0', 'GL_VERSION_3_1', 'GL_VERSION_3_2', 'GL_VERSION_3_3',
               'GL_VERSION_4_0', 'GL_VERSION_4_1', 'GL_VERSION_4_2', 'GL_VERSION_4_3',
               'GL_VERSION_4_4', 'GL_VERSION_4_5']
gl_core = feature_set('gl', GL_VERSIONS, 'core')
es_core = feature_set('gles2', ['GL_ES_VERSION_2_0', 'GL_ES_VERSION_3_0',
                                'GL_ES_VERSION_3_1', 'GL_ES_VERSION_3_2'])

def ext_commands(name, api):
    for e in root.find('extensions'):
        if e.get('name') != name:
            continue
        if api not in e.get('supported', '').split('|'):
            return []
        out = []
        for req in e.findall('require'):
            if req.get('api') not in (None, api):
                continue
            out += [c.get('name') for c in req.findall('command')]
        return out
    raise SystemExit('unknown extension ' + name)

# Desktop extensions whose commands GL4ALL also exports (beyond 4.3 core).
GL_EXTRA_EXTS = ['GL_ARB_buffer_storage', 'GL_ARB_clear_texture', 'GL_ARB_multi_bind',
                 'GL_ARB_polygon_offset_clamp', 'GL_ARB_clip_control',
                 'GL_ARB_texture_barrier', 'GL_ARB_viewport_array']
gl_export = set(gl_core)
for e in GL_EXTRA_EXTS:
    gl_export.update(ext_commands(e, 'gl'))
# Compatibility profile (fixed function, immediate mode, display lists; src/compat):
# commands GL4ALL does not implement keep the weak "unimplemented" default.
gl_compat = feature_set('gl', GL_VERSIONS, 'compatibility') - gl_core
gl_export |= gl_compat

# ES extensions whose entry points are loaded from the driver when advertised.
ES_EXTS = ['GL_EXT_buffer_storage', 'GL_EXT_draw_elements_base_vertex',
           'GL_OES_draw_elements_base_vertex', 'GL_EXT_geometry_shader',
           'GL_OES_geometry_shader', 'GL_EXT_tessellation_shader',
           'GL_OES_tessellation_shader', 'GL_EXT_texture_buffer', 'GL_OES_texture_buffer',
           'GL_EXT_copy_image', 'GL_OES_copy_image', 'GL_EXT_texture_border_clamp',
           'GL_OES_texture_border_clamp', 'GL_EXT_draw_buffers_indexed',
           'GL_OES_draw_buffers_indexed', 'GL_EXT_primitive_bounding_box',
           'GL_KHR_debug', 'GL_KHR_robustness', 'GL_EXT_robustness',
           'GL_EXT_disjoint_timer_query', 'GL_NV_polygon_mode', 'GL_EXT_polygon_offset_clamp',
           'GL_EXT_clip_control', 'GL_EXT_multi_draw_indirect', 'GL_EXT_multi_draw_arrays',
           'GL_OES_viewport_array', 'GL_NV_viewport_array', 'GL_OES_texture_view',
           'GL_EXT_texture_view', 'GL_OES_EGL_image', 'GL_EXT_EGL_image_storage',
           'GL_KHR_blend_equation_advanced', 'GL_OES_sample_shading',
           'GL_OES_texture_storage_multisample_2d_array', 'GL_EXT_clear_texture',
           'GL_EXT_multisampled_render_to_texture', 'GL_EXT_base_instance',
           'GL_EXT_debug_label', 'GL_EXT_debug_marker',
           'GL_EXT_shader_framebuffer_fetch_non_coherent', 'GL_OES_mapbuffer',
           'GL_NV_copy_buffer', 'GL_EXT_separate_shader_objects']
es_ext_cmds = {}   # command -> [extensions providing it]
for e in ES_EXTS:
    for c in ext_commands(e, 'gles2'):
        es_ext_cmds.setdefault(c, []).append(e)

# Fallbacks: ES 3.2 core command -> extension-suffixed equivalents (for ES 3.1 drivers).
es_fallback = {}
for name, exts in es_ext_cmds.items():
    tgt = cmds[name].alias
    if tgt and tgt in es_core:
        es_fallback.setdefault(tgt, []).append(name)
es_table = sorted(es_core | {n for n in es_ext_cmds if n not in es_core
                             and not (cmds[n].alias in es_core)})

# ---------------------------------------------------------------- helpers
TYPE_FIX = {'GLDEBUGPROCKHR': 'GLDEBUGPROC', 'GLDEBUGPROCARB': 'GLDEBUGPROC', 'GLeglImageOES': 'void *'}

def fix(t):
    for k, v in TYPE_FIX.items():
        t = t.replace(k, v)
    return t

def params_decl(c):
    if not c.params:
        return 'void'
    return ', '.join('%s %s' % (fix(t), n) if not t.endswith('*') else '%s%s' % (fix(t), n)
                     for t, n in c.params)

def params_call(c):
    return ', '.join(n for _, n in c.params)

def pfn(name):
    return 'gl4a_PFN_' + name

def w(fname, text):
    with open(os.path.join(out_dir, fname), 'w') as f:
        f.write('/* Generated by gen/gen_gl.py from gl.xml - do not edit. */\n' + text)

# ---------------------------------------------------------------- ES table
h = ['#pragma once', '#include "gl4a_gltypes.h"', '']
for n in es_table:
    c = cmds[n]
    h.append('typedef %s (GL4A_APIENTRYP %s)(%s);' % (fix(c.ret), pfn(n), params_decl(c)))
h += ['', 'struct gl4a_es_table {']
for n in es_table:
    h.append('    %s %s;' % (pfn(n), n))
h += ['};', '', 'extern struct gl4a_es_table gl4a_es;',
      '/* Load every entry point. has_ext(name) reports driver extension support. */',
      'void gl4a_es_table_load(void *(*getproc)(const char *core, int is_ext),',
      '                        int (*has_ext)(const char *ext));', '']
w('gl4a_es_table.h', '\n'.join(h))

s = ['#include "gl4a_es_table.h"', '#include <stddef.h>', '',
     'struct gl4a_es_table gl4a_es;', '',
     'void gl4a_es_table_load(void *(*getproc)(const char *, int),',
     '                        int (*has_ext)(const char *))', '{',
     '    struct gl4a_es_table *t = &gl4a_es;']
for n in es_table:
    if n in es_core:
        s.append('    t->%s = (%s)getproc("%s", 0);' % (n, pfn(n), n))
        for fb in es_fallback.get(n, []):
            cond = ' || '.join('has_ext("%s")' % e for e in es_ext_cmds[fb])
            s.append('    if (!t->%s && (%s)) t->%s = (%s)getproc("%s", 1);'
                     % (n, cond, n, pfn(n), fb))
    else:
        cond = ' || '.join('has_ext("%s")' % e for e in es_ext_cmds[n])
        s.append('    if (%s) t->%s = (%s)getproc("%s", 1);' % (cond, n, pfn(n), n))
s += ['}', '']
w('gl4a_es_table.c', '\n'.join(s))

# ---------------------------------------------------------------- entry points
def es_equiv(n):
    """ES table member with the same signature/name as desktop command n."""
    if n in es_core:
        return n
    return None

e = ['#include "gl4a_internal.h"', '',
     '#define WEAK __attribute__((weak, visibility("default")))', '']
for n in sorted(gl_export):
    c = cmds[n]
    ret = fix(c.ret)
    eq = es_equiv(n)
    sig = '%s GL4A_APIENTRY %s(%s)' % (ret, n, params_decl(c))
    retv = '' if ret == 'void' else 'return (%s)0;' % ret
    e.append('WEAK %s' % sig)
    e.append('{')
    for _, pn in c.params:
        e.append('    (void)%s;' % pn)
    if eq:
        e.append('    if (GL4A_UNLIKELY(!gl4a_es.%s)) { gl4a_missing_es("%s"); %s }'
                 % (eq, n, retv or 'return;'))
        e.append('    %sgl4a_es.%s(%s);' % ('' if ret == 'void' else 'return ', eq, params_call(c)))
    else:
        e.append('    gl4a_unimplemented("%s");' % n)
        if retv:
            e.append('    ' + retv)
    e.append('}')
    e.append('')
w('gl4a_entry.c', '\n'.join(e))

# ---------------------------------------------------------------- proc table
procs = {n: n for n in gl_export}
for n, c in cmds.items():
    if c.alias in gl_export and n not in procs and not n.endswith(('OES', 'APPLE', 'ANGLE', 'NV', 'QCOM', 'IMG')):
        procs[n] = c.alias
# ARB/EXT/KHR-suffixed commands with a signature identical to an exported core
# command (e.g. EXT_framebuffer_object, which gl.xml does not alias) resolve to it.
def signature(c):
    return (fix(c.ret), tuple(fix(t) for t, _ in c.params))
for n, c in cmds.items():
    if n in procs:
        continue
    for suf in ('ARB', 'EXT', 'KHR'):
        if n.endswith(suf) and n[:-len(suf)] in gl_export:
            core = cmds[n[:-len(suf)]]
            if signature(core) == signature(c):
                procs[n] = core.name
p = ['#include "gl4a_internal.h"', '#include "gl4a_procs.h"', '']
for n in sorted(gl_export):
    c = cmds[n]
    p.append('extern %s GL4A_APIENTRY %s(%s);' % (fix(c.ret), n, params_decl(c)))
p += ['', 'const struct gl4a_proc gl4a_procs[] = {']
for n in sorted(procs):
    p.append('    { "%s", (gl4a_proc_fn)%s },' % (n, procs[n]))
p += ['};', 'const unsigned gl4a_num_procs = sizeof(gl4a_procs) / sizeof(gl4a_procs[0]);', '']
w('gl4a_procs.c', '\n'.join(p))

# ---------------------------------------------------------------- compatibility enums
# Enums of the compatibility profile, which glcorearb.h leaves out.
enum_vals = {}
for grp in root.findall('enums'):
    for en in grp.findall('enum'):
        if en.get('api') in (None, 'gl'):
            enum_vals.setdefault(en.get('name'), en.get('value'))
compat_enums = set()
for f in root.findall('feature'):
    if f.get('api') == 'gl' and f.get('name') in GL_VERSIONS:
        for req in f.findall('require'):
            compat_enums.update(e.get('name') for e in req.findall('enum'))
for ext in ('GL_ARB_multitexture', 'GL_EXT_secondary_color', 'GL_EXT_fog_coord',
            'GL_ARB_texture_env_combine', 'GL_ARB_window_pos'):
    for e in root.find('extensions'):
        if e.get('name') == ext:
            for req in e.findall('require'):
                compat_enums.update(x.get('name') for x in req.findall('enum'))
ce = ['#pragma once', '/* compatibility-profile enums (not in glcorearb.h) */']
for n in sorted(compat_enums):
    if n in enum_vals:
        ce.append('#ifndef %s\n#define %s %s\n#endif' % (n, n, enum_vals[n]))
w('gl4a_compat_enums.h', '\n'.join(ce) + '\n')

# ---------------------------------------------------------------- display lists
# Commands compiled into display lists (src/compat/lists.c): while a list is being
# compiled, the exported entry point records the call (gl4a_dl_rec_<name>) and,
# in GL_COMPILE mode, does not execute it; gl4a_dl_replay() runs recorded calls.
# Listed: the compatibility commands that change state or draw, plus core state
# commands. Calls that read client memory of variable size (vertex arrays, pixel
# data) execute immediately instead.
DL_NOT_LISTABLE = {
    'glNewList', 'glEndList', 'glGenLists', 'glDeleteLists', 'glIsList', 'glCallLists',
    'glFeedbackBuffer', 'glSelectBuffer', 'glRenderMode', 'glVertexPointer',
    'glNormalPointer', 'glColorPointer', 'glIndexPointer', 'glTexCoordPointer',
    'glEdgeFlagPointer', 'glFogCoordPointer', 'glSecondaryColorPointer',
    'glInterleavedArrays', 'glEnableClientState', 'glDisableClientState',
    'glClientActiveTexture', 'glPushClientAttrib', 'glPopClientAttrib', 'glArrayElement',
}
DL_CORE = {
    'glEnable', 'glDisable', 'glBindTexture', 'glBlendFunc', 'glBlendFuncSeparate',
    'glBlendEquation', 'glBlendEquationSeparate', 'glBlendColor', 'glDepthFunc', 'glDepthMask',
    'glDepthRange', 'glColorMask', 'glStencilFunc', 'glStencilOp', 'glStencilMask', 'glCullFace',
    'glFrontFace', 'glLineWidth', 'glPointSize', 'glPolygonMode', 'glPolygonOffset', 'glScissor',
    'glViewport', 'glClear', 'glClearColor', 'glClearDepth', 'glClearStencil', 'glActiveTexture',
    'glTexParameteri', 'glTexParameterf', 'glHint', 'glUseProgram', 'glLogicOp', 'glDrawBuffer',
    'glReadBuffer', 'glUniform1f', 'glUniform2f', 'glUniform3f', 'glUniform4f', 'glUniform1i',
    'glUniform2i', 'glUniform3i', 'glUniform4i',
}
DL_INT = {'GLenum', 'GLuint', 'GLint', 'GLsizei', 'GLbitfield', 'GLboolean', 'GLbyte',
          'GLubyte', 'GLshort', 'GLushort'}
DL_FLT = {'GLfloat', 'GLclampf'}
DL_DBL = {'GLdouble', 'GLclampd'}

def dl_base(t):
    return t.replace('const', '').replace('*', '').strip()

def dl_arg(c, i):
    """('s', base) scalar, ('p', base, n) fixed array, ('c', base, pname) COMPSIZE, None."""
    t, n = c.params[i]
    b = dl_base(t)
    if b not in DL_INT | DL_FLT | DL_DBL:
        return None
    if '*' not in t:
        return ('s', b)
    ln = c.lens[i] or ''
    if ln.isdigit() and int(ln) <= 16:
        return ('p', b, int(ln))
    if ln.startswith('COMPSIZE(') and ln[9:-1] in [pn for _, pn in c.params]:
        return ('c', b, ln[9:-1])
    return None

def dl_ok(n):
    c = cmds[n]
    if fix(c.ret) != 'void' or n in DL_NOT_LISTABLE or n.startswith(('glGet', 'glIs')):
        return False
    return all(dl_arg(c, i) for i in range(len(c.params)))

dl_cmds = sorted(n for n in (gl_compat | DL_CORE) if n in gl_export and dl_ok(n))

def dl_words(a):
    return 2 if a[1] in DL_DBL else 1

dh = ['#pragma once', '#include "gl4a_gltypes.h"', '#include "gl4a_compat_enums.h"', '#include <stdint.h>', '',
      'struct gl4a_context;',
      '/* reserves words in the list being compiled (NULL: out of memory) */',
      'uint32_t *gl4a_dl_alloc(struct gl4a_context *ctx, unsigned words);',
      '/* number of values a COMPSIZE(pname) parameter holds (at most 16) */',
      'unsigned gl4a_dl_pname_count(GLenum pname);',
      '/* commands recorded by hand-written code use ids from GL4A_DL_CUSTOM up */',
      '#define GL4A_DL_CUSTOM 0xff00u',
      'void gl4a_dl_custom(unsigned id, const uint32_t *args, unsigned words);',
      '/* executes recorded commands */',
      'void gl4a_dl_replay(const uint32_t *p, const uint32_t *end);', '']
for n in dl_cmds:
    c = cmds[n]
    dh.append('void gl4a_dl_rec_%s(struct gl4a_context *ctx%s);'
              % (n, ''.join(', ' + x for x in params_decl(c).split(', ')) if c.params else ''))
w('gl4a_dlist.h', '\n'.join(dh) + '\n')
cp = ['#pragma once', '/* compatibility-profile commands (not in glcorearb.h) */',
      '#include "gl4a_gltypes.h"', '#include "gl4a_compat_enums.h"']
for n in sorted(gl_compat):
    c = cmds[n]
    cp.append('%s GL4A_APIENTRY %s(%s);' % (fix(c.ret), n, params_decl(c)))
w('gl4a_compat_protos.h', '\n'.join(cp) + '\n')

dc = ['#include "gl4a_dlist.h"', '#include <string.h>', '']
for n in dl_cmds:
    c = cmds[n]
    dc.append('void GL4A_APIENTRY gl4a_impl_%s(%s);' % (n, params_decl(c)))
dc += ['', 'static inline void put_f(uint32_t *w, GLfloat v) { memcpy(w, &v, 4); }',
       'static inline void put_d(uint32_t *w, GLdouble v) { memcpy(w, &v, 8); }',
       'static inline GLfloat get_f(const uint32_t *w) { GLfloat v; memcpy(&v, w, 4); return v; }',
       'static inline GLdouble get_d(const uint32_t *w) { GLdouble v; memcpy(&v, w, 8); return v; }',
       '']
def put(b, dst, val):
    if b in DL_FLT: return 'put_f(%s, %s);' % (dst, val)
    if b in DL_DBL: return 'put_d(%s, %s);' % (dst, val)
    return '*(%s) = (uint32_t)(%s);' % (dst, val)
def get(b, src):
    if b in DL_FLT: return 'get_f(%s)' % src
    if b in DL_DBL: return 'get_d(%s)' % src
    return '(%s)(int32_t)*(%s)' % (b, src) if b in ('GLint', 'GLshort', 'GLbyte', 'GLsizei') else '(%s)*(%s)' % (b, src)
for idx, n in enumerate(dl_cmds):
    c = cmds[n]
    args = [dl_arg(c, i) for i in range(len(c.params))]
    dc.append('void gl4a_dl_rec_%s(struct gl4a_context *ctx%s)'
              % (n, ''.join(', ' + x for x in params_decl(c).split(', ')) if c.params else ''))
    dc.append('{')
    size = ['1']
    for (t, pn), a in zip(c.params, args):
        if a[0] == 's':
            size.append(str(dl_words(a)))
        elif a[0] == 'p':
            size.append(str(dl_words(a) * a[2]))
        else:
            dc.append('    unsigned dl_n_%s = %s ? gl4a_dl_pname_count(%s) : 0;' % (pn, pn, a[2]))
            size.append('1 + %d * dl_n_%s' % (dl_words(a), pn))
    dc.append('    unsigned dl_words_ = %s;' % ' + '.join(size))
    dc.append('    uint32_t *dl_w_ = gl4a_dl_alloc(ctx, dl_words_);')
    dc.append('    if (!dl_w_) return;')
    dc.append('    dl_w_[0] = %du | (dl_words_ << 16);' % idx)
    dc.append('    uint32_t *dl_o_ = dl_w_ + 1;')
    for (t, pn), a in zip(c.params, args):
        k = dl_words(a)
        if a[0] == 's':
            dc.append('    %s dl_o_ += %d;' % (put(a[1], 'dl_o_', pn), k))
        elif a[0] == 'p':
            dc.append('    for (int dl_i_ = 0; dl_i_ < %d; dl_i_++, dl_o_ += %d) { %s }' % (a[2], k, put(a[1], 'dl_o_', '%s ? %s[dl_i_] : 0' % (pn, pn))))
        else:
            dc.append('    *dl_o_++ = dl_n_%s;' % pn)
            dc.append('    for (unsigned dl_i_ = 0; dl_i_ < dl_n_%s; dl_i_++, dl_o_ += %d) { %s }' % (pn, k, put(a[1], 'dl_o_', '%s[dl_i_]' % pn)))
    dc.append('    (void)dl_o_;')
    dc.append('}')
    dc.append('')
dc += ['void gl4a_dl_replay(const uint32_t *p, const uint32_t *end)', '{',
       '    while (p < end) {', '        const uint32_t *o = p + 1;', '        unsigned words = p[0] >> 16;',
       '        if (!words) return;', '        switch (p[0] & 0xffff) {']
for idx, n in enumerate(dl_cmds):
    c = cmds[n]
    args = [dl_arg(c, i) for i in range(len(c.params))]
    dc.append('        case %d: {' % idx)
    call = []
    for i, ((t, pn), a) in enumerate(zip(c.params, args)):
        k = dl_words(a)
        if a[0] == 's':
            dc.append('            %s a%d = %s; o += %d;' % (a[1], i, get(a[1], 'o'), k))
            call.append('a%d' % i)
        else:
            dc.append('            %s a%d[16] = { 0 };' % (a[1], i))
            cnt = str(a[2]) if a[0] == 'p' else '*o++'
            dc.append('            for (unsigned i = 0, n = %s; i < n; i++, o += %d) if (i < 16) a%d[i] = %s;'
                      % (cnt, k, i, get(a[1], 'o')))
            call.append('a%d' % i)
    dc.append('            (void)o;')
    dc.append('            gl4a_impl_%s(%s);' % (n, ', '.join(call)))
    dc.append('            break;')
    dc.append('        }')
dc += ['        default:', '            gl4a_dl_custom(p[0] & 0xffff, o, words - 1);', '            break;',
       '        }', '        p += words;', '    }', '}', '']
w('gl4a_dlist.c', '\n'.join(dc))
print('gl4all-gen: %d display-list commands' % len(dl_cmds), file=sys.stderr)

# ---------------------------------------------------------------- ES-profile dispatch
# The desktop implementation is compiled as gl4a_impl_<name> (gl4a_rename.h is
# force-included into every implementation file); the exported <name> sends the
# call to the ES driver when the current context is an OpenGL ES context
# (GLX_EXT_create_context_es2_profile), to GL4ALL's ES-profile version for the
# commands touching the default framebuffer, and to the desktop one otherwise.
ES_PROFILE_OVERRIDES = {
    'glBindFramebuffer', 'glDeleteFramebuffers', 'glDrawBuffers', 'glReadBuffer',
    'glInvalidateFramebuffer', 'glInvalidateSubFramebuffer', 'glReadPixels', 'glReadnPixels',
    'glGetFramebufferAttachmentParameteriv', 'glCheckFramebufferStatus', 'glGetIntegerv',
    'glGetInteger64v', 'glGetBooleanv', 'glGetFloatv', 'glBlitFramebuffer',
}
r = ['#pragma once', '/* Renames the desktop implementation of every exported command. */',
     '#ifndef GL4A_NO_RENAME']
for n in sorted(gl_export):
    r.append('#define %s gl4a_impl_%s' % (n, n))
r.append('#endif')
w('gl4a_rename.h', '\n'.join(r) + '\n')

dl_set = set(dl_cmds)
d = ['#include "gl4a_internal.h"', '#include "gl4a_dlist.h"', '',
     '#define EXPORT __attribute__((visibility("default")))', '']
for n in sorted(gl_export):
    c = cmds[n]
    d.append('%s GL4A_APIENTRY gl4a_impl_%s(%s);' % (fix(c.ret), n, params_decl(c)))
    if n in ES_PROFILE_OVERRIDES:
        d.append('%s GL4A_APIENTRY gl4a_esp_%s(%s);' % (fix(c.ret), n, params_decl(c)))
d.append('')
# Desktop commands that ES drivers only offer under an extension name (e.g.
# glBufferStorage -> glBufferStorageEXT): ES contexts reach them through the
# desktop name too, as procaddr resolves the suffixed names to it.
es_alias = {}
for m in es_table:
    tgt = cmds[m].alias
    if not tgt:
        for suf in ('EXT', 'OES', 'KHR'):
            if m.endswith(suf) and m[:-len(suf)] in cmds and \
               signature(cmds[m[:-len(suf)]]) == signature(cmds[m]):
                tgt = m[:-len(suf)]
    if tgt and tgt in gl_export and tgt not in es_table:
        es_alias.setdefault(tgt, []).append(m)
for n in sorted(gl_export):
    c = cmds[n]
    ret = fix(c.ret)
    rv = '' if ret == 'void' else 'return '
    call = params_call(c)
    d.append('EXPORT %s GL4A_APIENTRY %s(%s)' % (ret, n, params_decl(c)))
    d.append('{')
    if n in ES_PROFILE_OVERRIDES or n in es_table or n in es_alias or n in dl_set:
        d.append('    struct gl4a_context *c_ = gl4a_current;')
    if n in dl_set:
        d.append('    if (GL4A_UNLIKELY(c_ && c_->list_mode)) {')
        d.append('        gl4a_dl_rec_%s(c_%s);' % (n, ''.join(', ' + pn for _, pn in c.params)))
        d.append('        if (c_->list_mode == GL_COMPILE) return;')
        d.append('    }')
    if n in ES_PROFILE_OVERRIDES:
        d.append('    if (GL4A_UNLIKELY(c_ && c_->es_api)) { %sgl4a_esp_%s(%s);%s }'
                 % (rv, n, call, '' if rv else ' return;'))
    elif n in es_table:
        d.append('    if (GL4A_UNLIKELY(c_ && c_->es_api && gl4a_es.%s)) { %sgl4a_es.%s(%s);%s }'
                 % (n, rv, n, call, '' if rv else ' return;'))
    elif n in es_alias:
        d.append('    if (GL4A_UNLIKELY(c_ && c_->es_api)) {')
        for m in sorted(es_alias[n]):
            d.append('        if (gl4a_es.%s) { %sgl4a_es.%s(%s);%s }'
                     % (m, rv, m, call, '' if rv else ' return;'))
        d.append('    }')
    d.append('    %sgl4a_impl_%s(%s);' % (rv, n, call))
    d.append('}')
    d.append('')
w('gl4a_dispatch.c', '\n'.join(d))

# ---------------------------------------------------------------- enum names
best = {}
def score(name):
    s = 0
    for suf in ('_ARB', '_EXT', '_OES', '_KHR', '_NV', '_AMD', '_APPLE', '_SGIX', '_SGIS', '_ATI', '_IBM', '_INTEL', '_IMG', '_QCOM', '_ANGLE', '_ARM', '_MESA', '_SUN', '_HP', '_3DFX', '_PGI', '_S3', '_WIN', '_OML', '_REND', '_GREMEDY', '_SGI', '_OVR', '_MESAX', '_INGR', '_FJ', '_DMP', '_VIV', '_VIVPROC'):
        if name.endswith(suf):
            s = 10
    if '_BIT' in name:
        s += 5
    return s
for grp in root.findall('enums'):
    if grp.get('type') == 'bitmask':
        continue
    for en in grp.findall('enum'):
        if en.get('api') not in (None, 'gl'):
            continue
        try:
            v = int(en.get('value'), 0)
        except ValueError:
            continue
        if v > 0xFFFFFFFF or v < 0x100 and v != 0:
            continue
        n = en.get('name')
        if v not in best or score(n) < score(best[v]):
            best[v] = n
en = ['#include <stddef.h>', 'struct gl4a_enum_name { unsigned value; const char *name; };',
      'static const struct gl4a_enum_name names[] = {']
for v in sorted(best):
    en.append('    { 0x%04X, "%s" },' % (v, best[v]))
en += ['};', 'const char *gl4a_enum_name(unsigned v)', '{',
       '    size_t lo = 0, hi = sizeof(names) / sizeof(names[0]);',
       '    while (lo < hi) {', '        size_t mid = (lo + hi) / 2;',
       '        if (names[mid].value == v) return names[mid].name;',
       '        if (names[mid].value < v) lo = mid + 1; else hi = mid;', '    }',
       '    return NULL;', '}', '']
w('gl4a_enum_names.c', '\n'.join(en))

with open(os.path.join(out_dir, 'gl4a_cmdlist.txt'), 'w') as f:
    for n in sorted(gl_export):
        f.write('%s %s\n' % (n, 'es' if es_equiv(n) else 'none'))

print('gl4all-gen: %d exported (%d with ES equivalent), %d ES table entries, %d proc names'
      % (len(gl_export), sum(1 for n in gl_export if es_equiv(n)), len(es_table), len(procs)),
      file=sys.stderr)

# ---------------------------------------------------------------- extension -> commands (tests)
lines = ['/* desktop extension -> command list, for advertised-extension checks */',
         'static const struct { const char *ext, *cmd; } gl4a_ext_cmds[] = {']
for e in root.find('extensions'):
    if 'gl' not in e.get('supported', '').split('|') and 'glcore' not in e.get('supported', '').split('|'):
        continue
    for req in e.findall('require'):
        if req.get('api') not in (None, 'gl') or req.get('profile') == 'compatibility':
            continue
        for c in req.findall('command'):
            lines.append('    { "%s", "%s" },' % (e.get('name'), c.get('name')))
lines += ['};', '']
with open(os.path.join(out_dir, 'gl4a_ext_cmds.h'), 'w') as f:
    f.write('\n'.join(lines))

# ---------------------------------------------------------------- link-only stubs
# Every other desktop GL command (compatibility profile, GL 4.4+, extensions) is
# exported as a weak stub so binaries that merely link against such symbols load
# (glvnd's libOpenGL exports them all too). Stubs are deliberately absent from the
# glXGetProcAddress table. Generated without GL headers: the signature is
# irrelevant to the AArch64/x86-64 calling conventions for a stub that ignores
# its arguments and returns 0.
gl_api_cmds = set()
for f in root.findall('feature'):
    if f.get('api') == 'gl':
        for req in f.findall('require'):
            gl_api_cmds.update(c.get('name') for c in req.findall('command'))
for e in root.find('extensions'):
    sup = e.get('supported', '').split('|')
    if 'gl' in sup or 'glcore' in sup:
        for req in e.findall('require'):
            if req.get('api') in (None, 'gl'):
                gl_api_cmds.update(c.get('name') for c in req.findall('command'))
stubs = sorted(n for n in gl_api_cmds if n not in gl_export)
lines = ['/* Generated by gen/gen_gl.py - link-compatibility stubs (see generator). */',
         '#include <stdint.h>',
         'void gl4a_unimplemented(const char *fn);',
         '#define STUB(n) __attribute__((weak, visibility("default"))) uintptr_t n(void) '
         '{ gl4a_unimplemented(#n); return 0; }']
lines += ['STUB(%s)' % n for n in stubs]
with open(os.path.join(out_dir, 'gl4a_link_stubs.c'), 'w') as f:
    f.write('\n'.join(lines) + '\n')
print('gl4all-gen: %d link-only stubs' % len(stubs), file=sys.stderr)
