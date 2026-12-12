#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-3.0-or-later
"""Reports how each exported GL entry point is implemented in a built libGL.

usage: coverage.py <build-dir>
  pass-through : weak default forwarding to the identically named ES function
  translated   : hand-written GL4ALL implementation (strong symbol)
  missing      : weak default stub that raises GL_INVALID_OPERATION
"""
import subprocess, sys, os

build = sys.argv[1]
cmds = [l.split() for l in open(os.path.join(build, 'generated', 'gl4a_cmdlist.txt'))]
# The implementation of each command is gl4a_impl_<name>: a weak default in
# gl4a_entry.c unless a hand-written strong definition exists in another object.
objs = []
for root, _, files in os.walk(os.path.join(build, 'CMakeFiles', 'gl4a_objs.dir')):
    objs += [os.path.join(root, f) for f in files
             if f.endswith('.o') and f != 'gl4a_entry.c.o']
nm = subprocess.run(['nm', '--defined-only'] + objs, capture_output=True, text=True).stdout
kind = {}
for line in nm.splitlines():
    parts = line.split()
    if len(parts) == 3 and parts[2].startswith('gl4a_impl_') and parts[1] == 'T':
        kind[parts[2][len('gl4a_impl_'):]] = 'T'
stats = {'pass-through': [], 'translated': [], 'missing': []}
for name, es in cmds:
    k = kind.get(name)
    if k == 'T':
        stats['translated'].append(name)
    elif es == 'es':
        stats['pass-through'].append(name)
    else:
        stats['missing'].append(name)
for k, v in stats.items():
    print('%-13s %d' % (k, len(v)))
if '-v' in sys.argv:
    print('\nmissing:', ' '.join(stats['missing']))
