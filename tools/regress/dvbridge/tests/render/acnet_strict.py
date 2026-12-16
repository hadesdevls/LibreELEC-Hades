#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# acnet_strict.py: TEST ONLY. The strict reader of the shaders of ACNetGLSL (TianZerL: the networks ACNet and ARNet
# of Anime4KCPP as mpv user shaders), which reads a file as text before anything of it is loaded. Every line must be
# one of the forms below: the directives of an mpv user shader, and the arithmetic of a convolution with plain
# numbers. Anything else stops the reading at its line. Every texture that a pass reads is bound in that pass, every
# texture bound is LUMA or one saved by an earlier pass, every number is finite, and the last pass is the pixel
# shuffle that doubles the picture. The parameters (biases, weights and the slopes of PReLU) are counted, to compare
# with the figure that the author publishes. As a module, read() also gives the passes as they were read, for
# acnet_ref.py.
# Usage: acnet_strict.py <file.glsl>...   one line per file, OK or STOP, then "STRICT read <n>, stopped <n>"
import re
import sys

F = r'-?(?:\d+\.\d*|\d+)(?:[eE][-+]?\d+)?'
O = r'(-1\.0|0\.0|1\.0)'
NAME = r'((?:TMP\d+|FEAT)_TEX_\d+)'
F4 = r'(' + F + r'), (' + F + r'), (' + F + r'), (' + F + r')'
F16 = ', '.join(['(' + F + ')'] * 16)

WHEN = '//!WHEN OUTPUT.w LUMA.w / 1.2 > OUTPUT.h LUMA.h / 1.2 > *'
RE_DESC = re.compile(r'//!DESC (ACNet|ARNet) F8B(\d+) ?(head conv|body block \d+ conv( \d+)?|body fusion conv|'
                     r'upscale conv|upscale pixelshuff)( \d+x\d+x\d+x\d+ part \d+)?')
RE_COMP = re.compile(r'//!COMPONENTS ([14])')
RE_SAVE = re.compile(r'//!SAVE ' + NAME)
RE_BIND = re.compile(r'//!BIND (LUMA|' + NAME[1:-1] + ')')

BODY = [
    ('bias', re.compile(r'    vec4 result = vec4\(' + F4 + r'\);')),
    ('luma', re.compile(r'    result \+= vec4\(' + F4 + r'\) \* LUMA_texOff\(vec2\(' + O + ', ' + O + r'\)\)\.x;')),
    ('mat', re.compile(r'    result \+= mat4\(' + F16 + r'\) \* ' + NAME + r'_texOff\(vec2\(' + O + ', ' + O + r'\)\);')),
    ('prelu', re.compile(r'    result = max\(result, vec4\(0\.0\)\) \+ vec4\(' + F4 + r'\) \* min\(result, vec4\(0\.0\)\);')),
    ('scaled', re.compile(r'    result = result \* (' + F + r') \+ ' + NAME + r'_texOff\(vec2\(0\.0, 0\.0\)\);')),
    ('plus', re.compile(r'    result = result \+ ' + NAME + r'_texOff\(vec2\(0\.0, 0\.0\)\);')),
    ('plusluma', re.compile(r'    result = result \+ LUMA_texOff\(vec2\(0\.0, 0\.0\)\)\.x;')),
    ('return', re.compile(r'    return result;')),
]
SHUFFLE = [
    re.compile(r'    vec2 f0 = fract\(' + NAME + r'_pos \* ' + NAME + r'_size\);'),
    re.compile(r'    ivec2 i0 = ivec2\(f0 \* vec2\(2\.0\)\);'),
    re.compile(r'    float c0 = ' + NAME + r'_tex\(' + NAME + r'_pos \+ \(vec2\(0\.5\) - f0\) \* ' + NAME +
               r'_pt\)\[i0\.y \* 2 \+ i0\.x\];'),
    re.compile(r'    return vec4\(clamp\(c0, 0\.0, 1\.0\), 0\.0, 0\.0, 1\.0\);'),
]


class Stop(Exception):
    pass


def read(path):
    """The file read strictly: (a line that sums it up, the passes). Each pass is a dict: 'save' (the texture it
    saves; None for the pixel shuffle), 'ops' (the lines of its body in order: ('bias', [4]), ('luma', [4], (x, y)),
    ('mat', [16], texture, (x, y)), ('prelu', [4]), ('scaled', s, texture), ('plus', texture), ('plusluma',)) and, for
    the pixel shuffle, 'shuffle' (the texture it reads). Raises Stop with the line where it stopped."""
    with open(path, 'rb') as fh:
        raw = fh.read()
    try:
        text = raw.decode('ascii')
    except UnicodeDecodeError:
        raise Stop('not ASCII')
    if '\r' in text or '\t' in text:
        raise Stop('a carriage return or a tab')
    lines = text.split('\n')
    if lines and lines[-1] == '':
        lines.pop()
    i, n = 0, len(lines)
    saved = set()
    params = 0
    passes = []
    shuffles = 0
    biggest = 0.0
    scales = set()
    nets = set()

    def at(k):
        return lines[k] if k < n else '<end of file>'

    def need(rx, what):
        nonlocal i
        m = rx.fullmatch(at(i))
        if not m:
            raise Stop('line %d: %s expected: %r' % (i + 1, what, at(i)[:120]))
        i += 1
        return m

    def floats(m, first, count):
        nonlocal biggest
        vals = [float(m.group(first + k)) for k in range(count)]
        for v in vals:
            if v != v or abs(v) == float('inf'):
                raise Stop('line %d: not a finite number' % i)
            biggest = max(biggest, abs(v))
        return vals

    def offset(m, first):
        return (float(m.group(first)), float(m.group(first + 1)))

    while i < n:
        if at(i) == '':
            i += 1
            continue
        if shuffles:
            raise Stop('line %d: something after the pixel shuffle' % (i + 1))
        d = need(RE_DESC, 'DESC')
        nets.add((d.group(1), d.group(2)))
        shuffle = d.group(3) == 'upscale pixelshuff'
        if (d.group(5) is None) != shuffle:
            raise Stop('line %d: DESC without its shape' % i)
        need(re.compile(re.escape(WHEN)), 'WHEN')
        c = need(RE_COMP, 'COMPONENTS')
        if (c.group(1) == '1') != shuffle:
            raise Stop('line %d: components %s' % (i, c.group(1)))
        if shuffle:
            need(re.compile(r'//!WIDTH LUMA\.w 2 \*'), 'WIDTH')
            need(re.compile(r'//!HEIGHT LUMA\.h 2 \*'), 'HEIGHT')
        need(re.compile(r'//!HOOK LUMA'), 'HOOK')
        save = None
        if not shuffle:
            save = need(RE_SAVE, 'SAVE').group(1)
        binds = set()
        while RE_BIND.fullmatch(at(i)):
            b = RE_BIND.fullmatch(at(i)).group(1)
            if b != 'LUMA' and b not in saved:
                raise Stop('line %d: %s bound before it is saved' % (i + 1, b))
            binds.add(b)
            i += 1
        if not binds:
            raise Stop('line %d: a pass without BIND' % (i + 1))
        need(re.compile(r'vec4 hook\(\) \{'), 'vec4 hook() {')
        p = {'save': save, 'ops': []}
        if shuffle:
            names = set()
            for k, rx in enumerate(SHUFFLE):
                m = need(rx, 'pixel shuffle line %d' % (k + 1))
                for g in (m.groups() if m.groups() else ()):
                    if g not in binds:
                        raise Stop('line %d: %s not bound' % (i, g))
                    names.add(g)
            if len(names) != 1:
                raise Stop('line %d: the pixel shuffle reads more than one texture: %s' % (i, sorted(names)))
            p['shuffle'] = names.pop()
            shuffles += 1
        else:
            p['ops'].append(('bias', floats(need(BODY[0][1], 'bias'), 1, 4)))
            params += 4
            seen_return = False
            while not seen_return:
                for kind, rx in BODY[1:]:
                    m = rx.fullmatch(at(i))
                    if m:
                        break
                else:
                    raise Stop('line %d: unknown form: %r' % (i + 1, at(i)[:120]))
                i += 1
                if kind == 'luma':
                    if 'LUMA' not in binds:
                        raise Stop('line %d: LUMA not bound' % i)
                    p['ops'].append(('luma', floats(m, 1, 4), offset(m, 5)))
                    params += 4
                elif kind == 'mat':
                    w = floats(m, 1, 16)
                    if m.group(17) not in binds:
                        raise Stop('line %d: %s not bound' % (i, m.group(17)))
                    p['ops'].append(('mat', w, m.group(17), offset(m, 18)))
                    params += 16
                elif kind == 'prelu':
                    p['ops'].append(('prelu', floats(m, 1, 4)))
                    params += 4
                elif kind == 'scaled':
                    scales.add(m.group(1))
                    if m.group(2) not in binds:
                        raise Stop('line %d: %s not bound' % (i, m.group(2)))
                    p['ops'].append(('scaled', floats(m, 1, 1)[0], m.group(2)))
                elif kind == 'plus':
                    if m.group(1) not in binds:
                        raise Stop('line %d: %s not bound' % (i, m.group(1)))
                    p['ops'].append(('plus', m.group(1)))
                elif kind == 'plusluma':
                    if 'LUMA' not in binds:
                        raise Stop('line %d: LUMA not bound' % i)
                    p['ops'].append(('plusluma',))
                elif kind == 'return':
                    seen_return = True
            saved.add(save)
        need(re.compile(r'\}'), '}')
        passes.append(p)
    if shuffles != 1:
        raise Stop('no pixel shuffle at the end')
    if len(nets) != 1:
        raise Stop('more than one network named: %s' % sorted(nets))
    net = sorted(nets)[0]
    return ('%s F8B%s passes=%d params=%d max|w|=%.4g residual-scales=%s textures=%d' % (
        net[0], net[1], len(passes), params, biggest, ','.join(sorted(scales)) or '-', len(saved)), passes)


def main():
    bad = 0
    for p in sys.argv[1:]:
        try:
            print('OK   %s %s' % (p.rsplit('/', 1)[-1], read(p)[0]))
        except Stop as e:
            bad += 1
            print('STOP %s %s' % (p.rsplit('/', 1)[-1], e))
    print('STRICT read %d, stopped %d' % (len(sys.argv) - 1, bad))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
