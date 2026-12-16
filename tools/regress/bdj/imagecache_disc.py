#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# imagecache_disc.py <out dir>: for imagecache_test.c, <out>/disc, a folder of two clips (BDMV/STREAM/00001.m2ts of
# 40 MiB and 00002.m2ts of 12 MiB, bytes of a seeded generator, not video) and two small files, and <out>/disc.iso,
# its UDF image made by genisoimage.
import os
import random
import subprocess
import sys

out = sys.argv[1]
root = os.path.join(out, 'disc')
for d in ('BDMV/STREAM', 'BDMV/CLIPINF', 'BDMV/PLAYLIST'):
    os.makedirs(os.path.join(root, d), exist_ok=True)
files = (('BDMV/STREAM/00001.m2ts', 40 << 20, 1), ('BDMV/STREAM/00002.m2ts', 12 << 20, 2),
         ('BDMV/CLIPINF/00001.clpi', 5000, 3), ('BDMV/PLAYLIST/00001.mpls', 700, 4))
for name, size, seed in files:
    with open(os.path.join(root, name), 'wb') as f:
        f.write(random.Random(seed).randbytes(size))
iso = os.path.join(out, 'disc.iso')
subprocess.run(['genisoimage', '-quiet', '-udf', '-iso-level', '3', '-V', 'IMAGECACHE', '-o', iso, root], check=True)
print('IMAGECACHE-DISC %s %d bytes' % (iso, os.path.getsize(iso)))
