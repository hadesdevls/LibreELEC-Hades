#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The RGB to limited range YCbCr matrices of i915 and amdgpu (linux-9853, 9854; stage cscmatrix of run-linux.sh) and
of NVKMS (nvidia-open-kernel-modules-9090, nvidia-legacy-open-9104; stage cscmatrix of run-nvkms.sh): the tables as they
are in the patched sources, decoded as each display engine holds them and set against the matrix that BT.709, BT.2020
and BT.601 define, in exact fractions, over the RGB cube (the worst error of a matrix is at a corner):
  i915   sign, exponent and 9 bits of mantissa, the post offsets in 1/4096; 1.0 is code 2^n
  amdgpu S2.13 of 16 bits; 1.0 is code 2^n, as the denormalisation is left at unity, and white of a framebuffer of m
         bits is (2^m - 1) / 2^m
  NVKMS  S5.14 in S5.16 words of 21 bits (the two lowest are dropped); 1.0 is code 2^n

csc_matrix.py patch <source>              what the patches of the recipe in $RG_TREE change in the files below, in the
                                          order of scripts/unpack, with -F0
csc_matrix.py check <source> [<mutant>]   the rules on the files of i915 and amdgpu (with <mutant> made in them first):
                                          one line per rule; status 1 if one fails, 2 if the mutant cannot be made
csc_matrix.py nvkms <file> [<mutant>]     the same on nvkms-evo3.c
csc_matrix.py mutants | nvmutants         the names of the mutants, one per line
"""
import itertools
import math
import os
import re
import sys
from fractions import Fraction as F

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dp_hdr_src  # noqa: E402

COL = 'drivers/gpu/drm/i915/display/intel_color.c'
AMD = 'drivers/gpu/drm/amd/display/dc/'
SEQ = AMD + 'core/dc_hw_sequencer.c'
DCN = AMD + 'hwss/dcn20/dcn20_hwseq.c'
FILES = (COL, SEQ, DCN)
KRKB = {'2020': (F(2627, 10000), F(593, 10000)), '709': (F(2126, 10000), F(722, 10000)),
        '601': (F(299, 1000), F(114, 1000))}
CUBE = list(itertools.product((0, 1), repeat=3))


def exact(col, bits):
    """Cr, Y, Cb in codes of the depth: three gains of full range RGB (0 to 1) and the offset"""
    kr, kb = KRKB[col]
    kg, s = 1 - kr - kb, 2**(bits - 8)
    y, c = 219 * s, 112 * s
    return [[c, -kg / (1 - kr) * c, -kb / (1 - kr) * c, 128 * s], [kr * y, kg * y, kb * y, 16 * s],
            [-kr / (1 - kb) * c, -kg / (1 - kb) * c, c, 128 * s]]


def ilk(x):
    return (-1 if x & 0x8000 else 1) * F(x >> 3 & 0x1ff, 512) * {0: 1, 1: F(1, 2), 2: F(1, 4), 3: F(1, 8), 6: 4,
                                                                7: 2}[x >> 12 & 7]


def amd(x):
    return F(x - 0x10000 if x & 0x8000 else x, 8192)


def nv(x):
    x &= ~3
    return F(x - (1 << 21) if x >> 20 else x, 65536)


def codes(t, dec, one):
    return [[dec(x) * one for x in t[i:i + 4]] for i in (0, 4, 8)]


def words(text, pattern, n):
    m = re.findall(pattern, text, re.S)
    if len(m) != 1:
        return None
    v = [int(x, 0) for x in re.findall(r'0x[0-9a-fA-F]+|\b\d+\b', m[0])]
    return v if len(v) == n else None


class Rules:
    def __init__(self):
        self.n = self.bad = 0

    def rule(self, name, ok, text):
        self.n += 1
        self.bad += not ok
        print('%s %s: %s' % ('ok' if ok else 'FAILED', name, text))

    def table(self, name, got, col, bits, chroma, luma, white):
        """a table in codes against the exact one: greys neutral at every level, black and grey exact, white within
        <white>, and no colour of the cube further than <chroma> and <luma>"""
        want = exact(col, bits)
        d = [[a - b for a, b in zip(g, w)] for g, w in zip(got, want)]
        e = [max((r[3] + sum(x for x, k in zip(r, c) if k) for c in CUBE), key=abs) for r in d]
        self.rule(name + '.neutral', sum(got[0][:3]) == 0 and sum(got[2][:3]) == 0,
                  'the chroma rows add up to %.4f and %.4f' % (sum(got[0][:3]), sum(got[2][:3])))
        self.rule(name + '.offsets', d[0][3] == d[1][3] == d[2][3] == 0,
                  'black and grey off by %.3f, %.3f and %.3f' % (d[1][3], d[0][3], d[2][3]))
        self.rule(name + '.white', abs(sum(d[1])) <= white, 'white off by %+.3f' % sum(d[1]))
        self.rule(name + '.cube', max(abs(e[0]), abs(e[2])) <= chroma and abs(e[1]) <= luma,
                  'worst of the cube Cr %+.3f, Y %+.3f, Cb %+.3f codes of %d bits' % (e[0], e[1], e[2], bits))


def ilk_table(text, name):
    m = re.search(r'intel_csc_matrix %s = \{(.*?)\n\};' % name, text, re.S)
    if not m:
        return None
    c = words(m.group(1), r'\.coeff = \{(.*?)\}', 9)
    o = words(m.group(1), r'\.postoff = \{(.*?)\}', 3)
    return c and o and [[ilk(x) * 1024 for x in c[3 * i:3 * i + 3]] + [F(o[i], 4)] for i in range(3)]


def amd_table(text, array, kind):
    m = re.search(r'out_csc_color_matrix_type %s\[\] = \{(.*?)\n\};' % array, text, re.S)
    return m and words(m.group(1), r'\{ %s,\s*\{(.*?)\}' % kind, 12)


def check_linux(t, r, root):
    for name, col, white in (('ilk_csc_matrix_rgb_to_ycbcr', '709', F(1, 7)),
                             ('ilk_csc_matrix_rgb_to_ycbcr_bt2020', '2020', F(1, 7))):
        got = ilk_table(t[COL], name)
        if not got:
            r.rule('i915-' + col, False, 'no table ' + name)
            continue
        r.table('i915-' + col, got, col, 10, F(35, 100), F(53, 100), white)
    # ... 1.0 at 256, as the limited range RGB matrix of the same units
    c = dp_hdr_src.code(t[COL])
    r.rule('i915-one', re.search(r'ILK_CSC_COEFF_LIMITED_RANGE\s+\(\(235 - 16\) << \(12 - 8\)\)', c) is not None and
           re.search(r'ILK_CSC_POSTOFF_LIMITED_RANGE\s+\(16 << \(12 - 8\)\)', c) is not None,
           'the limited range of i915 is 219/256 and 16/256')
    # ... 1.0 leaves as code 2^n: nothing sets the denormalisation, and the framebuffer comes in as c / 2^m
    every = {f: t.get(f) or open(os.path.join(root, f), encoding='utf-8', errors='replace').read() for f in dc_files(root)}
    found = [f for f, x in every.items() if re.search(r'->\s*set_denorm\s*\(', x)]
    r.rule('amdgpu-unity', len(every) > 100 and not found, 'the denormalisation of the output is set in %s, of %d files' %
           (', '.join(found) or 'none', len(every)))
    found = [f for f in (AMD + 'hwss/dcn10/dcn10_hwseq.c', DCN)
             if not re.search(r'->dpp_setup\(dpp,\s*[^,]+,\s*EXPANSION_MODE_ZERO,', dp_hdr_src.code(every.get(f, '')))]
    r.rule('amdgpu-zero', not found, 'a framebuffer without zero expansion in %s' % (', '.join(found) or 'none'))
    for col, kind in (('601', 'COLOR_SPACE_YCBCR601_TYPE'), ('709', 'COLOR_SPACE_YCBCR709_TYPE'),
                      ('2020', 'COLOR_SPACE_YCBCR2020_LIMITED_TYPE')):
        tab = amd_table(t[SEQ], 'output_csc_matrix', kind)
        if not tab:
            r.rule('amdgpu-' + col, False, 'no table ' + kind)
            continue
        g = codes(tab, amd, 4096)
        r.rule('amdgpu-%s.neutral' % col, sum(g[0][:3]) == 0 and sum(g[2][:3]) == 0,
               'the chroma rows add up to %.4f and %.4f' % (sum(g[0][:3]), sum(g[2][:3])))
        # the formatter gets 12 bits, adds what dithers them to 8 or 10 and drops the rest
        full = F(1023, 1024)
        v = [math.floor(x) for x in (g[1][3], sum(g[1][:3]) * full + g[1][3], g[0][3], g[2][3])]
        for n, w in ((12, (256, 3760, 2048, 2048)), (10, (64, 940, 512, 512)), (8, (16, 235, 128, 128))):
            step = 1 << 12 - n
            r.rule('amdgpu-%s.codes-%d' % (col, n), all(x // step == (x + step - 1) // step == k for x, k in zip(v, w)),
                   'black %d, white %d, grey %d and %d of 12 bits, on the code of %d bits with any dither' % (*v, n))
        g, want = codes(tab, amd, 1024), exact(col, 10)
        e = max(abs(sum((a * full - b) * k for a, b, k in zip(p, q, c)) + p[3] - q[3]) for c in CUBE for p, q in zip(g, want))
        r.rule('amdgpu-%s.cube' % col, e < F(1, 3), 'the worst colour of the cube, at 10 bits: %.2f codes' % e)


def dc_files(root):
    # (of AMD's display code)
    return sorted(os.path.relpath(os.path.join(d, f), root) for d, _, fs in os.walk(os.path.join(root, AMD)) for f in fs
                  if f.endswith('.c'))


def check_nvkms(text, r):
    for col, chroma, luma in (('2020', F(13, 100), F(1, 20)), ('709', F(13, 100), F(1, 10)),
                              ('601', F(1, 10), F(1, 10))):
        t = words(text, r'NvKmsCscMatrix RGBToLimitedRangeYCbCrRec%sMatrix = \{\{(.*?)\}\};' % col, 12)
        if not t:
            r.rule('nvkms-' + col, False, 'no table')
            continue
        n = sum(x & 3 != 0 for x in t)
        r.rule('nvkms-%s.s5.14' % col, n == 0, '%d words with something in the two bits that are dropped' % n)
        r.table('nvkms-' + col, codes(t, nv, 4096), col, 12, chroma, luma, 0)


# (name, file, text, what takes its place): the tables as they were, and what they rest on undone
MUTANTS = (
    ('i915-709-255', COL, '0x1e00, 0x9cb8, 0xb520,\n\t\t0x2ba8, 0x09c8, 0x37f0,\n\t\t0xbce0, 0x9ac8, 0x1e00,',
     '0x1e08, 0x9cc0, 0xb528,\n\t\t0x2ba8, 0x09d8, 0x37e8,\n\t\t0xbce8, 0x9ad8, 0x1e08,'),
    ('i915-2020-255', COL, '0x1e00, 0x9ce0, 0xb480,\n\t\t0x2e60, 0x0948, 0x3680,\n\t\t0xbfa0, 0x9a18, 0x1e00,',
     '0x1e10, 0x9cf0, 0xb480,\n\t\t0x2e70, 0x0950, 0x3688,\n\t\t0xbfb8, 0x9a20, 0x1e10,'),
    ('i915-2020-cb', COL, '0xbfa0, 0x9a18, 0x1e00', '0xbfa8, 0x9a18, 0x1e00'),
    ('i915-swapped', COL, '0x1e00, 0x9ce0, 0xb480,', '0x1e00, 0xb480, 0x9ce0,'),
    ('amdgpu-2020-before', SEQ, '0x0E04, 0xF31D, 0xFEDF, 0x1001,', '0x0E04, 0xF31D, 0xFEDF, 0x1004,'),
    ('amdgpu-709-before', SEQ, '0xFCCA, 0xF532, 0xE04,  0x1001', '0xFCCA, 0xF532, 0xE04,  0x1004'),
    ('amdgpu-709-low', SEQ, '0xE04,  0xF345, 0xFEB7, 0x1001,', '0xE04,  0xF345, 0xFEB7, 0x0FFF,'),
    ('amdgpu-709-row', SEQ, '0xFCCA, 0xF532, 0xE04,', '0xFCCA, 0xF533, 0xE04,'),
    ('amdgpu-601-row', SEQ, '0xE04,  0xF443, 0xFDB9,', '0xE04,  0xF444, 0xFDB9,'),
    ('amdgpu-2020-white', SEQ, '0x0733, 0x1294, 0x01A0, 0x0201,', '0x0731, 0x1290, 0x01A0, 0x0201,'),
    ('amdgpu-709-black', SEQ, '0x5D3,  0x1399, 0x1FA,  0x201,', '0x5D3,  0x1399, 0x1FA,  0x1FF,'),
    ('amdgpu-denorm', DCN, 'void dcn20_program_output_csc(struct dc *dc,',
     'static void depth(struct mpc *mpc) { mpc->funcs->set_denorm(mpc, 0, 2); }\nvoid dcn20_program_output_csc(struct dc *dc,'),
    ('amdgpu-expansion', DCN, 'EXPANSION_MODE_ZERO,', 'EXPANSION_MODE_DYNAMIC,'),
)
NVMUTANTS = (
    ('nvkms-2020-cb', None, '0x1faf48,', '0x1faf44,'),
    ('nvkms-709-y', None, '0x9ca0,', '0x9ca4,'),
    ('nvkms-709-cb', None, '0x1fa9ac,', '0x1fa9a8,'),
    ('nvkms-601-cr', None, '0x1fa238,', '0x1fa234,'),
    ('nvkms-601-y', None, '0x808c,', '0x8090,'),
    ('nvkms-s5.16', None, '0x1f9900, 0x1ff700,', '0x1f9902, 0x1ff6fe,'),
)


def mutate(texts, mutants, name):
    m = [x for x in mutants if x[0] == name]
    if len(m) != 1 or texts[m[0][1]].count(m[0][2]) != 1:
        print('MUTANT %s: not made (its text is not there exactly once)' % name)
        sys.exit(2)
    texts[m[0][1]] = texts[m[0][1]].replace(m[0][2], m[0][3])
    print('mutant %s made' % name)


def main(a):
    if a == ['mutants'] or a == ['nvmutants']:
        print('\n'.join(m[0] for m in (MUTANTS if a == ['mutants'] else NVMUTANTS)))
        return 0
    if len(a) == 2 and a[0] == 'patch':
        dp_hdr_src.FILES = FILES
        dp_hdr_src.patch(a[1])
        return 0
    if len(a) not in (2, 3) or a[0] not in ('check', 'nvkms'):
        sys.exit(__doc__)
    nvkms = a[0] == 'nvkms'
    paths = {None: a[1]} if nvkms else {f: os.path.join(a[1], f) for f in FILES}
    texts = {f: open(p, encoding='utf-8', errors='surrogateescape').read() for f, p in paths.items()}
    if len(a) == 3:
        mutate(texts, NVMUTANTS if nvkms else MUTANTS, a[2])
    r = Rules()
    check_nvkms(texts[None], r) if nvkms else check_linux(texts, r, a[1])
    print('csc matrix: %d rules, %d failed' % (r.n, r.bad))
    return 1 if r.bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
