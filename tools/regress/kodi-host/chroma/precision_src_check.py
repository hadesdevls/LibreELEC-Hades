# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# precision_src_check.py <Kodi tree>: in the source, the precision of the fragment shaders that draw video on GLES
# (system/shaders/GLES), for the GPUs and paths no host test draws (the field shader of a DRM PRIME picture, the
# scaler of a plain bilinear second pass, the full-range DRM PRIME pictures through samplerExternalOES).
#  - where the GPU has highp in a fragment shader (GL_FRAGMENT_PRECISION_HIGH; always in GLSL ES 3.x), each of them
#    computes in highp float and every sampler it declares is highp (what a lowp or mediump sampler returns may be a
#    16-bit float: Mesa's radeonsi from GCN 3 on, llvmpipe and zink on a Vulkan driver with 16-bit floats make it so);
#  - where it does not, the shaders that build there today (those that were mediump) still have no highp.
# The preprocessor is run with GL_FRAGMENT_PRECISION_HIGH defined or not and every other macro undefined (a highp
# that only a define of Kodi's turns on is not enough).
# Prints FAIL lines and PRECISION-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
G2 = 'system/shaders/GLES/2.0/'
G3 = 'system/shaders/GLES/3.1/'
# the video's fragment shaders: those that fall back to mediump where the GPU has no highp are marked True
FILES = [(G2 + 'gles_yuv2rgb_basic.frag', True), (G2 + 'gles_yuv2rgb_bob.frag', False),
         (G2 + 'gles_videofilter.frag', True), (G2 + 'gles_convolution-4x4.frag', False),
         (G2 + 'gles_convolution-6x6.frag', False), (G3 + 'gles310_yuv2rgb_filter.frag', False),
         (G2 + 'gles_shader_rgba_oes.frag', True), (G2 + 'gles_shader_rgba_bob_oes.frag', False)]
fails = []


def fail(text):
    fails.append(text)
    print('FAIL: ' + text)


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def condition(expr, defined):
    expr = re.sub(r'defined\s*\(\s*(\w+)\s*\)', lambda m: ' 1 ' if m.group(1) in defined else ' 0 ', expr)
    expr = re.sub(r'defined\s+(\w+)', lambda m: ' 1 ' if m.group(1) in defined else ' 0 ', expr)
    expr = expr.replace('&&', ' and ').replace('||', ' or ')
    expr = re.sub(r'!(?!=)', ' not ', expr)
    if re.search(r'[A-Za-z_]\w*', re.sub(r'\b(and|or|not)\b', '', expr)):
        raise ValueError('a condition this check does not read: ' + expr)
    return bool(eval(expr, {'__builtins__': {}}, {}))


def preprocess(text, defined):
    out, stack = [], []  # stack: [taking this branch, a branch was taken, the enclosing one is taken]
    for line in strip_comments(text).split('\n'):
        s = line.strip()
        taking = all(t for t, _, _ in stack)
        m = re.match(r'#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*)', s)
        if not m:
            if taking:
                out.append(line)
            continue
        d, rest = m.group(1), m.group(2).strip()
        if d in ('ifdef', 'ifndef', 'if'):
            c = (rest in defined) if d == 'ifdef' else (rest not in defined) if d == 'ifndef' else condition(rest, defined)
            stack.append([c, c, taking])
        elif d == 'elif':
            top = stack[-1]
            c = not top[1] and condition(rest, defined)
            top[0], top[1] = c, top[1] or c
        elif d == 'else':
            top = stack[-1]
            top[0], top[1] = not top[1], True
        else:
            stack.pop()
    return '\n'.join(out)


for rel, falls_back in FILES:
    path = os.path.join(K, rel)
    if not os.path.isfile(path):
        fail('%s: not in the tree' % rel)
        continue
    text = open(path, encoding='utf-8').read()
    name = os.path.basename(rel)
    # with highp: the default float, and every sampler declared
    src = preprocess(text, {'GL_FRAGMENT_PRECISION_HIGH'})
    floats = re.findall(r'\bprecision\s+(lowp|mediump|highp)\s+float\s*;', src)
    if not floats or floats[-1] != 'highp':
        fail('%s: the default precision of float is %s where the GPU has highp' % (name, floats[-1] if floats else
                                                                                     'not given (mediump)'))
    defaults = {}  # (GLSL ES: a sampler is lowp unless a precision statement says otherwise)
    for d in re.finditer(r'\bprecision\s+(lowp|mediump|highp)\s+(sampler\w+)\s*;', src):
        defaults[d.group(2)] = d.group(1)
    samplers = re.findall(r'\buniform\s+(?:(lowp|mediump|highp)\s+)?(sampler\w+)\s+(\w+)\s*;', src)
    if not samplers:
        fail('%s: no sampler found (the check does not read the file)' % name)
    for qual, kind, var in samplers:
        p = qual or defaults.get(kind, 'lowp')
        if p != 'highp':
            fail('%s: the sampler %s is %s where the GPU has highp' % (name, var, p))
    # without highp: a shader that builds there today has none
    if falls_back:
        low = preprocess(text, set())
        if re.search(r'\bhighp\b', low):
            fail('%s: highp where the GPU has none in a fragment shader (it would not build there)' % name)

print('PRECISION-SRC %s' % ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
