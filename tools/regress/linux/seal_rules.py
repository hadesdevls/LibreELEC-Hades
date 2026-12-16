#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The rules of the seal of the disk of the system (include/linux/hades_seal_rules.h); see run-linux.sh.

seal_rules.py header <out>           the header as the patches of the recipe in $RG_TREE make it (it is not in Linux): every
                                     part of them for it, in the order of scripts/unpack, with -F0, into an empty folder
seal_rules.py mutants <header> <dir> one copy of the header for each check marked "seal-check: <name>" in it, without that
                                     check: a marked "if (...)" goes with the "return" under it; a marked "return" lets
                                     through instead (true, or HADES_SEAL_EFI_ALLOW); status 1 if a mark is on another line,
                                     a name is there twice, or a mutant changes nothing
"""
import glob
import os
import re
import subprocess
import sys
import tempfile

HEADER = 'include/linux/hades_seal_rules.h'
# (those that scripts/unpack takes for Generic: the recipe's, PATCH_ARCH, its PKG_PATCH_DIRS, and the project's; as dcn_packets.py)
DIRS = ('packages/linux/patches', 'packages/linux/patches/x86', 'packages/linux/patches/default',
        'projects/Generic/patches/linux', 'projects/Generic/patches/linux/x86', 'projects/Generic/patches/linux/default')
MARK = re.compile(r'/\* seal-check: ([a-z0-9-]+) \*/')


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
    lines = open(path, encoding='utf-8').read().split('\n')
    seen = set()
    bad = 0
    for i, line in enumerate(lines):
        m = MARK.search(line)
        if not m:
            continue
        name = m.group(1)
        if name in seen:
            print('MUTANT %s: the name is there twice' % name)
            bad += 1
            continue
        seen.add(name)
        code = line[:m.start()].strip()
        new = list(lines)
        if code.startswith('if (') and i + 1 < len(lines) and lines[i + 1].strip().startswith('return '):
            del new[i:i + 2]
            how = 'without "%s"' % code
        elif code.startswith('return ') and code.endswith(';'):
            allow = 'HADES_SEAL_EFI_ALLOW' if 'HADES_SEAL_EFI_' in code else 'true'
            indent = line[:len(line) - len(line.lstrip())]
            new[i] = '%sreturn %s;' % (indent, allow)
            how = '"%s" lets through' % code
        else:
            print('MUTANT %s: the mark is on a line that is neither "if (...)" over a return nor a return: %s' % (name, code))
            bad += 1
            continue
        if new == lines or new[i] == lines[i] and len(new) == len(lines):
            print('MUTANT %s: it changes nothing' % name)
            bad += 1
            continue
        open(os.path.join(outdir, name + '.h'), 'w', encoding='utf-8').write('\n'.join(new))
        print('mutant %s: %s' % (name, how))
    if not seen:
        print('MUTANT: no check is marked in %s' % path)
        bad += 1
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == 'header':
        header(sys.argv[2])
    elif len(sys.argv) == 4 and sys.argv[1] == 'mutants':
        mutants(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
