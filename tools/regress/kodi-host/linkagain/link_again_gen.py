#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""link_again_gen.py <kodi tree> <folder>: what link_again_test.cpp runs of Kodi, on a clock of its own: LinkAgain.h, the
functions of the window system that take the request and do it, and the parts of FlipDVBridgePage() that turn the output
off and on as native output leaves and enters."""
from pathlib import Path
import sys

G, out = Path(sys.argv[1]) / 'xbmc/windowing/gbm', Path(sys.argv[2])


def between(text, first, last):
    if text.count(first) != 1:
        raise SystemExit('not there once: %r' % first)
    start = text.index(first)
    return text[start:text.index(last, start + len(first))]


def write(name, text):
    (out / name).write_text(text.replace('std::chrono::steady_clock', 'TestClock'), encoding='utf-8', newline='\n')


write('LinkAgain.inc', (G / 'LinkAgain.h').read_text(encoding='utf-8').replace('#pragma once\n', ''))
write('HdrMoreBits.inc', (G / 'HdrMoreBits.h').read_text(encoding='utf-8').replace('#pragma once\n', '')
      .replace('#include "utils/log.h"', ''))
gles = (G / 'WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')
write('link_again_look.inc',
      between(gles, 'void CWinSystemGbmGLESContext::RelinkOffResult(bool off)', '\nvoid CWinSystemGbmGLESContext::LookForRelink()') +
      between(gles, 'void CWinSystemGbmGLESContext::ResendSignal()\n',
              '\n#ifdef HAVE_DVBRIDGE\nvoid CWinSystemGbmGLESContext::BetweenFrames(') +
      between(gles, 'void CWinSystemGbmGLESContext::TakeOtherForm()\n', '\nvoid CWinSystemGbmGLESContext::AskOtherForm()') +
      between(gles, 'bool CWinSystemGbmGLESContext::LinkAgainBusy() const\n', '\nbool CWinSystemGbmGLESContext::HoldsModeForVideo('))
gbm = (G / 'WinSystemGbm.cpp').read_text(encoding='utf-8')
flip = between(gbm, 'bool CWinSystemGbm::FlipDVBridgePage(', '\n}\n')
write('link_again_leave.inc', between(flip, '  const bool fromScratch = withMode && ',
                                      '  // Hades: the entry into native output where it brings the link up from'))
write('link_again_enter.inc', between(flip, '  // Hades: native output that enters again after somebody asked',
                                      '  if (!accepted && inPlace)\n'))
write('link_again_left.inc', between(flip, '  if (accepted && restore)\n  {\n', '    surface.EndTransactionalMode();') + '  }\n')
