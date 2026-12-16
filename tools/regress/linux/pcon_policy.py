#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The policy of Dolby Vision through a DisplayPort to HDMI converter on i915 (intel_dv_pcon_policy.h); see run-linux.sh.

pcon_policy.py header <out>          the header as the patches of the recipe in $RG_TREE make it (it is not in Linux): every
                                     part of them for it, in the order of scripts/unpack, with -F0, into an empty folder
pcon_policy.py mutants <header> <dir> one copy of the header for each mutant below, each made by one replacement that must
                                     match exactly once; status 1 if one does not
"""
import glob
import os
import re
import subprocess
import sys
import tempfile

HEADER = 'drivers/gpu/drm/i915/display/intel_dv_pcon_policy.h'
# (those that scripts/unpack takes for Generic: the recipe's, PATCH_ARCH, its PKG_PATCH_DIRS, and the project's; as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')

# Each one a rule of the policy taken out or turned around; the test must fail on every one. Each one still builds with
# -Wall -Wextra -Werror (every parameter used, no misleading indentation): one that does not build proves nothing.
MUTANTS = (
    ('ver11', 'display version 11 again, as before (the UHD 6xx of a NUC8 left out)',
     'return dv_lab && display_ver >= 9 &&', 'return dv_lab && display_ver >= 11 &&'),
    ('porta', 'port A taken before version 11 (it has no gamut metadata DIP there)',
     '(display_ver >= 11 || !port_a)', '(display_ver >= 11 || port_a || !port_a)'),
    ('lspconhdr', 'an LSPCON taken without saying that it sends HDR InfoFrames',
     'return lspcon_ready ? INTEL_DV_PCON_ROUTE_LSPCON : INTEL_DV_PCON_ROUTE_NONE;',
     'return lspcon_ready || !lspcon_ready ? INTEL_DV_PCON_ROUTE_LSPCON : INTEL_DV_PCON_ROUTE_NONE;'),
    ('lspconlast', 'an LSPCON taken as any branch device (its own route only where the DPCD declares none)',
     '\tif (lspcon)\n', '\tif (lspcon && !branch)\n'),
    ('nohidden', 'no route through a converter that does not declare itself',
     'return dv_standard ? INTEL_DV_PCON_ROUTE_HIDDEN : INTEL_DV_PCON_ROUTE_NONE;',
     'return (void)dv_standard, INTEL_DV_PCON_ROUTE_NONE;'),
    ('hiddennodv', 'a DisplayPort display with the EDID of its HDMI inputs taken for a converter without Dolby Vision',
     'return dv_standard ? INTEL_DV_PCON_ROUTE_HIDDEN : INTEL_DV_PCON_ROUTE_NONE;',
     'return dv_standard || !dv_standard ? INTEL_DV_PCON_ROUTE_HIDDEN : INTEL_DV_PCON_ROUTE_NONE;'),
    ('branchdv', 'a converter that declares itself refused for a display without Dolby Vision Standard',
     'return ds_hdmi && !frl ? INTEL_DV_PCON_ROUTE_BRANCH', 'return ds_hdmi && !frl && dv_standard ? INTEL_DV_PCON_ROUTE_BRANCH'),
    ('hiddenlisted', 'a converter that does not declare itself taken as listed by the lists of a branch device',
     '\tif (route != INTEL_DV_PCON_ROUTE_BRANCH)\n\t\treturn false;\n', ''),
    ('lspconunlisted', 'an LSPCON on no list, the list of converters either',
     '\tif (route == INTEL_DV_PCON_ROUTE_LSPCON)\n\t\treturn converter_listed;\n', ''),
    ('noroute', 'a verdict without a route',
     'if (route == INTEL_DV_PCON_ROUTE_NONE || param == 0)', 'if ((void)route, param == 0)'),
)


def header(out):
    tree = os.environ['RG_TREE']
    files = parts = 0
    names = []
    with tempfile.TemporaryDirectory() as src:
        for d in DIRS:
            for p in sorted(glob.glob(os.path.join(tree, d, '*.patch'))):
                files += 1
                text = open(p, 'rb').read().decode('utf-8', 'surrogateescape')
                found = [x for x in re.split(r'^(?=diff --git )', text, flags=re.M)[1:]
                         if x.split('\n', 1)[0].split(' b/', 1)[-1] == HEADER]
                for x in found:
                    r = subprocess.run(['patch', '-d', src, '-p1', '-F0', '-s', '--no-backup-if-mismatch'],
                                       input=x.encode('utf-8', 'surrogateescape'), stdout=subprocess.PIPE,
                                       stderr=subprocess.STDOUT)
                    if r.returncode != 0:
                        sys.exit('PATCH FAILED %s: %s' % (os.path.basename(p), r.stdout.decode(errors='replace')[:300]))
                    parts += 1
                    names.append(os.path.basename(p).split('-')[1])
        made = os.path.join(src, HEADER)
        if not os.path.exists(made):
            sys.exit('no patch of the recipe makes %s (%d patches read)' % (HEADER, files))
        open(out, 'wb').write(open(made, 'rb').read())
    print('header: %d parts of %d patches (linux-%s), with -F0' % (parts, files, ', '.join(names)))


def mutants(path, outdir):
    text = open(path, encoding='utf-8').read()
    bad = 0
    for name, why, old, new in MUTANTS:
        n = text.count(old)
        if n != 1:
            print('MUTANT %s: the text to replace is there %d times, not once' % (name, n))
            bad += 1
            continue
        open(os.path.join(outdir, name + '.h'), 'w', encoding='utf-8').write(text.replace(old, new))
        print('mutant %s: %s' % (name, why))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'header':
        header(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'mutants':
        mutants(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
