#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The source of the host test of the Dolby Vision tunnel on DCE (stage dcetunnel of run-linux.sh).

patch.py <source> [without]   what the patches of the recipe in $RG_TREE change in drivers/gpu/drm/amd and in
                              include/linux/hdmi.h, in the order of scripts/unpack, with -F0; with "without", all of
                              them but the patch that adds amdgpu.dvbridge_dce_input (linux-9281, found by its content,
                              not by its number), and nothing of amdgpu_dm, which that tree does not build and where later
                              patches change lines next to those of linux-9281: the tree before it, whose ordinary pipes
                              the test compares with those of the tree with it
"""
import glob
import os
import re
import subprocess
import sys

ZONE = re.compile(r'(drivers/gpu/drm/amd/(display|include)/|include/linux/hdmi\.h$)')
# (those that scripts/unpack takes for Generic: the recipe's, PATCH_ARCH, its PKG_PATCH_DIRS, "default", and the project's)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')
INPUT_PATH = re.compile(r'^\+module_param_cb\(dvbridge_dce_input,', re.M)
NOT_BUILT = 'drivers/gpu/drm/amd/display/amdgpu_dm/'


def patch(src, without):
    tree = os.environ['RG_TREE']
    files = parts = applied = 0
    left = []
    for d in DIRS:
        for p in sorted(glob.glob(os.path.join(tree, d, '*.patch'))):
            files += 1
            text = open(p, 'rb').read().decode('utf-8', 'surrogateescape')
            # one part for each file that the patch changes
            found = [x for x in re.split(r'^(?=diff --git )', text, flags=re.M)[1:]
                     if ZONE.match(x.split('\n', 1)[0].split(' b/', 1)[-1])]
            named = len([1 for x in re.findall(r'^\+\+\+ b/(\S+)', text, re.M) if ZONE.match(x)])
            if named != len(found):
                sys.exit('%s: %d files of the zone, %d of them with a "diff --git" line' % (os.path.basename(p), named,
                                                                                          len(found)))
            if without and INPUT_PATH.search(text):
                left.append(os.path.basename(p))
                continue
            if without:
                found = [x for x in found if not x.split('\n', 1)[0].split(' b/', 1)[-1].startswith(NOT_BUILT)]
            for x in found:
                name = x.split('\n', 1)[0].split(' b/', 1)[-1]
                r = subprocess.run(['patch', '-d', src, '-p1', '-F0', '-s', '--no-backup-if-mismatch'],
                                   input=x.encode('utf-8', 'surrogateescape'), stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT)
                if r.returncode != 0:
                    sys.exit('PATCH FAILED %s, %s: %s' % (os.path.basename(p), name, r.stdout.decode(errors='replace')[:300]))
                parts += 1
            applied += bool(found)
    print('patches: %d of %d change drivers/gpu/drm/amd or include/linux/hdmi.h, %d files of them applied with -F0'
          % (applied, files, parts))
    if without:
        print('left out: %d patch%s, %s' % (len(left), '' if len(left) == 1 else 'es', ', '.join(left) or 'none'))
        if len(left) != 1:
            sys.exit('not one patch adds amdgpu.dvbridge_dce_input')
    if not parts:
        sys.exit('no patch changes drivers/gpu/drm/amd')


if __name__ == '__main__':
    if len(sys.argv) in (2, 3) and (len(sys.argv) == 2 or sys.argv[2] == 'without'):
        patch(sys.argv[1], len(sys.argv) == 3)
    else:
        sys.exit(__doc__)
