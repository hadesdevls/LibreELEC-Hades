#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# For gbm_surface_test.cpp: takes DrmFbDestroyCallback() out of the DRMUtils.cpp of a Kodi tree
# (argv[1]) into argv[2]/fbcallback.inc, and prints "-DMARK_BEFORE_DESTROY" where that tree's
# CreateOutputSurface() marks the window's buffers (KeepOnScreenWhenGone) before the EGL surface goes.
import re, sys

tree, out = sys.argv[1], sys.argv[2]
drm = open(tree + '/xbmc/windowing/gbm/drm/DRMUtils.cpp').read()
m = re.search(r'^void DrmFbDestroyCallback\(gbm_bo\* bo, void\* data\)\n\{\n.*?^\}\n', drm, re.S | re.M)
if not m:
    sys.exit('no DrmFbDestroyCallback in DRMUtils.cpp')
open(out + '/fbcallback.inc', 'w').write(m.group(0))

egl = open(tree + '/xbmc/windowing/gbm/WinSystemGbmEGLContext.cpp').read()
m = re.search(r'^bool CWinSystemGbmEGLContext::CreateOutputSurface\(.*?^\}\n', egl, re.S | re.M)
if not m:
    sys.exit('no CreateOutputSurface() in WinSystemGbmEGLContext.cpp')
body = m.group(0)
mark = body.find('ForEachWindowBuffer(KeepOnScreenWhenGone)')
destroy = body.find('m_eglContext.DestroySurface()')
if destroy < 0:
    sys.exit('CreateOutputSurface() does not destroy the EGL surface any more: look at the test again')
print('-DMARK_BEFORE_DESTROY' if 0 <= mark < destroy else '')
