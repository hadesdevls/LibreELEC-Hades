#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

# Keep the complete worker and the real statistics, plots and images. The
# harness can wait for an empty queue or hold an image just before publication.
from pathlib import Path
import sys

vr = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/VideoRenderers'
service = (vr / 'HadesScopesService.cpp').read_text()
start = service.index('struct Context\n')
code = service[start:service.index('//! The render thread', start)]
for point, probe in (
    ('        m_wake.wait(', '        if (!m_queue && !m_redraw) idle.release();'),
    ('    s.profileSettings = c.profileSettings;',
     '    if (holdDrawing.exchange(false)) { drawn.release(); resumeDrawing.acquire(); }'),
):
    if code.count(point) != 1:
        raise ValueError(point)
    code = code.replace(point, probe + '\n' + point)
start = service.index('  void Unavailable(State ')
method = service[start:service.index('\n  ~Service()', start)]
# (its members that the method uses, as they are there, but for the picture that waits: only whether there is one)
members = []
for one in ('  Cadence cadence;', '  bool decided = ', '  std::optional<unsigned int> stoppedIn;', '  std::map<uint64_t, Context> contexts;'):
    members.append(next(line for line in service.splitlines() if line.startswith(one)))
code += '\n'.join(['struct Service {', '  CDrawer drawer;', *members, '  std::mutex lastLock;', '  CLastPictures last;', '  std::optional<int> taken;', method + '};', ''])
(Path(sys.argv[2]) / 'scopedrawer.inc').write_text(code)

# Exercise the read side as well. Only the owner and the current video are supplied by the test.
history = []
for head, end in (('bool TakeLastPictures(', '\nbool TakeAfar('),
                  ('bool IsCurrentPicture(', '\nbool TakePicture('),
                  ('std::vector<FilmSecond> FilmSeen(int from)\n{', '\nvoid Show(')):
    if service.count(head) != 1:
        raise ValueError(head)
    start = service.index(head)
    history.append(service[start:service.index(end, start)])
(Path(sys.argv[2]) / 'scopehistory.inc').write_text('\n'.join(history))
