#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""soundsteps_gen.py <kodi tree> <out folder>: what the audio player does while a pause goes on picture by picture, cut
out of CVideoPlayerAudio::Process() for soundsteps_test.cpp: when it takes the next packet, what becomes of it, and how
the sound starts again."""
import os
import re
import sys

K, OUT = sys.argv[1:3]
src = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp'), encoding='utf-8').read()


def cut(what, pattern):
    found = re.findall(pattern, src, re.S)
    if len(found) != 1:
        sys.exit('soundsteps_gen: %s: found %d times' % (what, len(found)))
    return found[0]


asks = cut('when it takes a packet', r'(    const bool steps = currentSpeed.*?\n    }\n)')
packet = cut('what becomes of it', r'\n(      if \(steps && !bPacketDrop\)\n      \{\n.*?\n      }\n)')
again = cut('how the sound starts again',
            r'\n(          if \(m_syncState == IDVDStreamPlayer::SYNC_INSYNC && m_steps\.PlaysAgain\(\)[^\n]*\)\n.*?\n          }\n)')
os.makedirs(OUT, exist_ok=True)
with open(os.path.join(OUT, 'soundsteps_code.h'), 'w', encoding='utf-8') as f:
    f.write('// cut out of VideoPlayerAudio.cpp by soundsteps_gen.py\n'
            '#define STEPS_ASKS \\\n%s\n#define STEPS_PACKET \\\n%s\n#define STEPS_AGAIN \\\n%s\n' % tuple(
                '\\\n'.join(re.sub(r'//.*', '', line) for line in part.rstrip('\n').split('\n')) + '\n'
                for part in (asks, packet, again)))
