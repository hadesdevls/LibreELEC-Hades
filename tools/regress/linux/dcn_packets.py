#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The functions of DCN that send the packets of a stream, or stop them, and HDR10+ (linux-9953); see run-linux.sh.

dcn_packets.py recipe <package.mk>       "<version> <sha256>" of the kernel of Generic
dcn_packets.py patch <source> [<file>]   what the patches of the recipe in $RG_TREE change in dc/dio and dc/hpo, in
                                         the order of scripts/unpack, with -F0; with <file> (under dc/), without what
                                         the patch that adds hdr10plus to it changes there
dcn_packets.py sweep <source>            the functions, and those that do not name hdr10plus; status 1 if there is one
"""
import glob
import os
import re
import subprocess
import sys

DC = 'drivers/gpu/drm/amd/display/dc/'
ZONE = re.compile(re.escape(DC) + r'(dio|hpo)/')
# (those that scripts/unpack takes for Generic: the recipe's, PATCH_ARCH, its PKG_PATCH_DIRS, "default", and the project's)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')


def recipe(path):
    text = open(path, encoding='utf-8').read()
    branch = re.search(r'^  \*\)\n(.*?)^    ;;', text, re.M | re.S)
    # a commit (an archive of a commit) or a release, a stable update or a release candidate (7.4, 7.4.1, 7.4-rc6)
    ver = re.search(r'^\s*PKG_VERSION="([0-9a-f]{40}|[0-9]+\.[0-9]+(?:\.[0-9]+)?(?:-rc[0-9]+)?)"', branch.group(1),
                    re.M) if branch else None
    sha = re.search(r'^\s*PKG_SHA256="([0-9a-f]{64})"', branch.group(1), re.M) if branch else None
    if not (ver and sha):
        sys.exit('no kernel of Generic in ' + path)
    # the archive's name as scripts/get saves it (the rule of kfiles() in run-dvbridge-meta.sh): PKG_SOURCE_NAME where
    # the recipe sets one, else the file name of PKG_URL, else linux-<version>.tar.xz
    name = re.search(r'^\s*PKG_SOURCE_NAME="([^"]+)"', branch.group(1), re.M)
    url = re.search(r'^\s*PKG_URL="([^"]+)"', branch.group(1), re.M)
    name = name.group(1) if name else url.group(1).rsplit('/', 1)[-1] if url else 'linux-${PKG_VERSION}.tar.xz'
    name = name.replace('${LINUX}', 'default').replace('${PKG_VERSION}', ver.group(1))
    if '$' in name or '/' in name or not name:
        sys.exit('a kernel archive name that is not understood: ' + name)
    print(ver.group(1), sha.group(1), name)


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
                sys.exit('%s: %d files of dc/dio and dc/hpo, %d of them with a "diff --git" line'
                         % (os.path.basename(p), named, len(found)))
            for x in found:
                name = x.split('\n', 1)[0].split(' b/', 1)[-1]
                if without and name == DC + without and re.search(r'^\+.*hdr10plus', x, re.M):
                    left.append(os.path.basename(p))
                    continue
                r = subprocess.run(['patch', '-d', src, '-p1', '-F0', '-s', '--no-backup-if-mismatch'],
                                   input=x.encode('utf-8', 'surrogateescape'), stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT)
                if r.returncode != 0:
                    sys.exit('PATCH FAILED %s, %s: %s'
                             % (os.path.basename(p), name, r.stdout.decode(errors='replace')[:300]))
                parts += 1
            applied += bool(found)
    print('patches: %d of %d change dc/dio or dc/hpo, %d files of them applied with -F0' % (applied, files, parts))
    if without:
        print('left out: %d part%s of %s' % (len(left), '' if len(left) == 1 else 's', ', '.join(left) or 'none'))
    if not parts:
        sys.exit('no patch changes dc/dio or dc/hpo')


def sweep(src):
    n = 0
    bad = []
    for f in sorted(glob.glob(os.path.join(src, DC, '**', '*.c'), recursive=True)):
        name = os.path.relpath(f, os.path.join(src, DC))
        if not re.match(r'(dio|hpo)/dcn', name):
            continue
        text = open(f, encoding='utf-8', errors='replace').read()
        for m in re.finditer(r'^(?:static )?void ([a-z0-9_]*(?:update|stop)_(?:hdmi|dp)_info_packets)\(', text, re.M):
            body = text[m.start():text.index('\n}\n', m.start())]
            # (one that only calls another, and one that is empty, send and stop no packet themselves)
            if not re.search(r'GENERIC|GSP|update_hdmi_info_packet\(|update_generic_info_packet\(', body):
                continue
            n += 1
            if 'hdr10plus' not in body:
                bad.append('%s: %s' % (name, m.group(1)))
    print('%d functions of DCN send or stop packets, %d of them without HDR10+' % (n, len(bad)))
    for b in bad:
        print('WITHOUT ' + b)
    return 1 if bad or not n else 0


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'recipe':
        recipe(sys.argv[2])
    elif len(sys.argv) in (3, 4) and sys.argv[1] == 'patch':
        patch(sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
    elif len(sys.argv) == 3 and sys.argv[1] == 'sweep':
        sys.exit(sweep(sys.argv[2]))
    else:
        sys.exit(__doc__)
