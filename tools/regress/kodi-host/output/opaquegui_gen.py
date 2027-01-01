# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""The flip of an ordinary frame and the choice of its framebuffer, as the tree has them."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc/windowing/gbm/drm'
out = Path(sys.argv[2])


def extract(path, signature):
    text = (root / path).read_text(encoding='utf-8')
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}\n', start) + 3]


(out / 'opaquegui.inc').write_text(
    extract('DRMUtils.cpp',
            'uint32_t CDRMUtils::DrmOpaqueFbGetFromBo(struct gbm_bo* bo, uint32_t format)\n') +
    extract('DRMUtils.cpp',
            'uint32_t CDRMUtils::OpaqueGuiFb(struct gbm_bo* bo, drm_fb& fb, CDRMPlane& plane)\n') +
    extract('DRMAtomic.cpp', 'bool CDRMAtomic::PictureUnderGui(bool videoLayer) const\n') +
    extract('DRMAtomic.cpp',
            'void CDRMAtomic::FlipPage(struct gbm_bo* bo, bool rendered, bool videoLayer, bool async)\n'),
    encoding='utf-8')
