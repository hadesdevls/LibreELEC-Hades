#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Compile the VA texture pool with Kodi's real descriptor cache and host file descriptors."""
from pathlib import Path
import sys

x = Path(sys.argv[1]) / 'xbmc'
v = x / 'cores/VideoPlayer'
b = v / 'Buffers'
r = v / 'VideoRenderers/HwDecRender'
output = Path(sys.argv[2])


def take(source, anchor, end=None):
    if source.count(anchor) != 1:
        raise ValueError(f"expected one {anchor!r}")
    pos = source.index(anchor)
    return source[pos:source.index(end, pos) if end else None]


identity = (b / 'DmaBufIdentity.h').read_text()
stat = (b / 'DmaBufIdentity.cpp').read_text()
va = (r / 'VaapiEGL.cpp').read_text()
# The VA pool uses only the dma-buf identity, not the FFmpeg descriptor parser.
parts = [
    'namespace DRMPRIME {',
    take(identity, 'struct DmaBufIdentity\n', '//! \\brief Identity of descriptor'),
    take(stat, 'bool StatInode(', '\nnamespace\n{'),
    '}',
    take((b / 'DmaBufIdentityCache.h').read_text(), 'namespace DRMPRIME\n{'),
    take((b / 'DmaBufIdentityCache.cpp').read_text(), 'namespace DRMPRIME\n{'),
    take((r / 'VaapiEGL.h').read_text(), 'namespace VAAPI\n{'),
    take(va, 'using namespace VAAPI;', '\nbool CVaapi2Texture::TestEsh('),
]
(output / 'surface_pool.inc').write_text('\n'.join(parts))
