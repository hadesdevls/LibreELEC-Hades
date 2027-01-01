#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The end of Dolby Vision and of 3D, said to the display (nvidia-open-kernel-modules-9097, nvidia-legacy-open-9112); see
run-nvkms.sh.

vendor_end.py check <tree> [<mutant>]  vendor_end_test.c with nvkms-hdmi.c of the tree, whole, and its timing code; then the
                                       RULES on nvkms-dpy.c. <mutant>: one of MUTANTS made first (status 2 where its text is
                                       not there exactly once)
vendor_end.py mutants <tree>           their names, one per line
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
HADES = 'src/nvidia-modeset/include/nvkms-hades.h'
HDMI = 'src/nvidia-modeset/src/nvkms-hdmi.c'
DPY = 'src/nvidia-modeset/src/nvkms-dpy.c'
FILES = (HADES, HDMI, DPY)
C = 'src/common/'
M = 'src/nvidia-modeset/'
TIMING = (C + 'inc', C + 'modeset/timing', C + 'sdk/nvidia/inc', C + 'shared/inc')
# as NVIDIA's own makefile gives them to nvkms-hdmi.c
INCLUDES = (C + 'sdk/nvidia/inc', C + 'sdk/nvidia/inc/hw', C + 'shared/inc', C + 'inc', C + 'unix/common/utils/interface',
            C + 'unix/common/inc', C + 'modeset', M + 'os-interface/include', M + 'kapi/interface',
            'src/nvidia/arch/nvalloc/unix/include', M + 'interface', M + 'include', M + 'kapi/include',
            C + 'displayport/inc', C + 'displayport/inc/dptestutil', C + 'inc/displayport', C + 'unix/nvidia-3d/interface',
            C + 'unix/nvidia-push/interface', C + 'unix/nvidia-3d/include', C + 'unix/nvidia-push/include',
            C + 'unix/xzminidec/interface', C + 'unix/nvidia-headsurface', M + 'src')
DEFINES = ('NV_LINUX', 'NV_X86_64', 'NV_ARCH_BITS=64', 'NDEBUG', '_LANGUAGE_C', 'NVHDMIPKT_RM_CALLS_INTERNAL=0',
           'NVHDMIPKT_NVKMS', 'NVT_USE_NVKMS', 'NV_SMG_IN_NVKMS')

LATER = '    pDpyEvo->hadesVendorEnd = end;\n    pDpyEvo->hadesVendorEnding = FALSE;\n}\n'
# name: (file, what it is in the two drivers, what it becomes)
MUTANTS = {
    # as NVIDIA has it: the slot is left empty
    'silence': (HDMI, LATER, LATER.replace('= end;', '= NV_HADES_VENDOR_END_NONE;')),
    # the InfoFrame of the end still has the bit of the signal
    'signal-stays': (HADES, "        payload[0] = 0x46;\n        payload[1] = 0xD0;\n",
                     "        payload[0] = 0x46;\n        payload[1] = 0xD0;\n        payload[3] = 0x02;\n"),
    # every Dolby one has an end, also the one of a client that says it itself
    'end-of-the-end': (HADES, re.compile(r'(?<=\?\n            NV_HADES_VENDOR_END_DOLBY : )NV_HADES_VENDOR_END_NONE'),
                       'NV_HADES_VENDOR_END_DOLBY'),
    # nothing after the signalling of HDMI 1.4b
    'hdmi14b': (HADES, re.compile(r'    if \((nvHades(?:IsDolbyHdmi14bVsif|VsifIsDolbyHdmi14b)\([^)]*\)) \|\|\n(?=        \(nvHadesHalf)'),
                '    if (\n'),
    # nothing after a half 3D layout
    'half-3d': (HADES, re.compile(r'        \(nvHadesHalfLayoutVsif\([^)]*\) !=\s+NV_HADES_HALF_NONE\)\) \{\n(?=        return NV_HADES_VENDOR_END_HDMI)'),
                '        0) {\n'),
    # nothing after frame packing
    'frame-packing': (HDMI, '    if (is3D) {\n        HadesVendorEndLater(pDpyEvo, NV_HADES_VENDOR_END_HDMI);',
                      '    if (is3D) {\n        HadesVendorEndLater(pDpyEvo, NV_HADES_VENDOR_END_NONE);'),
    # over the HDR InfoFrame, where they have the same slot
    'over-hdr': (HADES, 'return (end != NV_HADES_VENDOR_END_NONE) && (!hdrSlot || hdrOver);',
                 'return (end != NV_HADES_VENDOR_END_NONE);'),
    # only where they have a slot each
    'never-shared': (HADES, 'return (end != NV_HADES_VENDOR_END_NONE) && (!hdrSlot || hdrOver);',
                     'return (end != NV_HADES_VENDOR_END_NONE) && !hdrSlot;'),
    # the SDR InfoFrame goes over it there
    'sdr-over': (HDMI, re.compile(r'(?<=if \()((?:!pDevEvo->caps\.supportsGenericSharedInfoFrames && )?pDpyEvo->hadesVendorEnding)(?=\) \{\n +return;)'),
                 '0'),
    # NVKMS's own one does not hold the slot there
    'own-over': (HDMI, 'pDpyEvo->hadesVendorEnding = HadesVendorEndNow(pDispEvo, head, pDpyEvo);\n    } else',
                 'pDpyEvo->hadesVendorEnding = FALSE;\n    } else'),
    # it goes on after another vendor InfoFrame took its place in a slot of its own
    'for-ever': (HDMI, '        HadesVendorEndLater(pDpyEvo, NV_HADES_VENDOR_END_NONE);\n    }\n}', '    }\n}'),
    # the log says it with every update
    'log': (HDMI, '    if (!pDpyEvo->hadesVendorEnding) {\n', '    {\n'),
    # another display is told that what it never had ended
    'another-display': (DPY, '\n    pDpyEvo->hadesVendorEnd = NV_HADES_VENDOR_END_NONE;\n', '\n'),
}


def func(src, name):
    m = re.findall(r'^((?:[A-Za-z_][^;(){}\n]*[\s*])%s\([^;{}]*\)\n\{\n.*?^\}\n)' % re.escape(name), src, re.M | re.S)
    if len(m) != 1:
        sys.exit('function %s: %d definitions found' % (name, len(m)))
    return m[0]


def rules(t):
    gone = func(t[DPY], 'DpyDisconnectEvo')
    return [('a display that goes takes with it what was left to say to it',
             'pDpyEvo->hadesVendorEnd = NV_HADES_VENDOR_END_NONE;' in gone and
             'pDpyEvo->hadesVendorEnding = FALSE;' in gone)]


def cc(args):
    r = subprocess.run(['gcc', '-std=gnu11'] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode:
        print('FAILED not built: ' + r.stdout.decode(errors='replace')[:1500])
        sys.exit(1)


def timing(tree):
    """The objects of the timing code of the tree, made once: the tree is a copy of the test's own"""
    out = os.path.join(tree, 'vendor-end-timing')
    src = os.path.join(tree, C + 'modeset/timing')
    names = sorted(n for n in os.listdir(src) if n.endswith('.c'))
    if not os.path.isdir(out):
        with tempfile.TemporaryDirectory(dir=tree) as tmp:
            for n in names:
                cc(['-c', '-w', '-ffunction-sections'] + ['-I' + os.path.join(tree, i) for i in TIMING] +
                   [os.path.join(src, n), '-o', os.path.join(tmp, n[:-2] + '.o')])
            os.mkdir(out)
            for n in names:
                os.rename(os.path.join(tmp, n[:-2] + '.o'), os.path.join(out, n[:-2] + '.o'))
    return [os.path.join(out, n[:-2] + '.o') for n in names]


def run(texts, tree, tmp):
    for f in (HADES, HDMI):
        with open(os.path.join(tmp, os.path.basename(f)), 'w', encoding='utf-8', newline='\n') as h:
            h.write(texts[f])
    exe = os.path.join(tmp, 't')
    cc(['-O1', '-fsanitize=undefined', '-fno-sanitize-recover=undefined', '-Wall', '-Wextra', '-Werror',
        '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-sign-compare', '-Wno-missing-field-initializers',
        '-Wno-unused-but-set-variable', '-Wno-implicit-fallthrough', '-ffunction-sections', '-fdata-sections',
        '-fno-strict-aliasing', '-Wl,--gc-sections', '-include', os.path.join(tree, C + 'sdk/nvidia/inc/cpuopsys.h'),
        # (nvkms-types.h takes the nvkms-hades.h that is next to it: the one of this test comes first)
        '-include', 'stddef.h', '-include', os.path.join(tmp, 'nvkms-hades.h')] +
       ['-D' + d for d in DEFINES] + ['-I' + tmp] + ['-I' + os.path.join(tree, i) for i in INCLUDES] +
       ['-o', exe, os.path.join(HERE, 'vendor_end_test.c')] + timing(tree))
    r = subprocess.run([exe], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    out = r.stdout.decode(errors='replace')
    m = re.search(r'^(\d+) checks, (\d+) failed$', out, re.M)
    if not m or r.returncode not in (0, 1):
        print('FAILED no verdict: exit %d %s' % (r.returncode, out[-600:]))
        sys.exit(1)
    for line in out.splitlines():
        if line.startswith('FAIL: '):
            print('FAILED ' + line[6:])
    return int(m.group(1)), int(m.group(2))


def main():
    tree = sys.argv[2]
    if sys.argv[1] == 'mutants':
        print('\n'.join(MUTANTS))
        return 0
    texts = {f: open(os.path.join(tree, f), encoding='utf-8').read() for f in FILES}
    if len(sys.argv) > 3:
        name, old, new = MUTANTS[sys.argv[3]]
        found = len(old.findall(texts[name])) if hasattr(old, 'findall') else texts[name].count(old)
        if found != 1:
            print('mutant %s: its text is there %d times' % (sys.argv[3], found))
            return 2
        texts[name] = old.sub(new, texts[name]) if hasattr(old, 'sub') else texts[name].replace(old, new)
    with tempfile.TemporaryDirectory(dir=os.environ.get('RG_TMP')) as tmp:
        checks, failed = run(texts, tree, tmp)
    for what, ok in rules(texts):
        checks += 1
        if not ok:
            failed += 1
            print('FAILED ' + what)
    print('vendor end of %s: %d checks, %d failed' %
          ('nvidia-legacy-open' if 'nvHadesVsifIsDolby(' in texts[HADES] else 'nvidia-open-kernel-modules', checks, failed))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
