#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""vpaudio_src_check.py <kodi tree>: the audio thread of the video player, checked in the source (CVideoPlayerAudio
runs in no host test). While its stream is paused for a speed without sound (a pause, fast forward or rewind:
PLAYER_SETSPEED pauses it), a timeout of the message queue outputs nothing: the paused stream takes nothing, and
AddPackets() waited for it up to its delay and 2 s more, the thread hearing no order meanwhile, the resume among them
(CoreELEC's M4). The packets are left out in that state as before (DEMUXER_PACKET). One line per check,
"ok: <check>" or "FAIL: <check>: <why>", then VPAUDIO-SRC PASSED or VPAUDIO-SRC FAILED."""
import os
import re
import sys

K = sys.argv[1]
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


src = open(os.path.join(K, 'xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp')).read()
SILENT = (r'!m_processInfo\.IsTempoAllowed\(static_cast<float>\(m_speed\)\s*/\s*DVD_PLAYSPEED_NORMAL\)\s*&&\s*'
          r'm_syncState\s*==\s*IDVDStreamPlayer::SYNC_INSYNC')

# the branch of a timeout: from "ret == MSGQ_TIMEOUT" to its first ProcessDecoderOutput()
m = re.search(r'else if \(ret == MSGQ_TIMEOUT\)\s*\{(.*?)ProcessDecoderOutput\(audioframe\)', src, re.S)
check('the timeout branch is there', m is not None, 'no "ret == MSGQ_TIMEOUT" branch that outputs the decoder')
before = m.group(1) if m else ''
g = re.search(r'if \(' + SILENT + r'\)\s*continue;', before)
check('a timeout outputs nothing while the stream is paused for the speed', g is not None,
      'ProcessDecoderOutput() is reached on a timeout while the stream is paused (the thread waits in AddPackets())')
# the packets: left out in the same state, as before (the same condition, so that both agree)
p = re.search(r'IsType\(CDVDMsg::DEMUXER_PACKET\)\).*?if \(' + SILENT + r'\)\s*\{\s*continue;', src, re.S)
check('the packets are left out in the same state', p is not None,
      'DEMUXER_PACKET no longer leaves its packets out while the stream is paused for the speed')
# SETSPEED pauses the stream exactly where the tempo is not allowed
s = re.search(r'IsType\(CDVDMsg::PLAYER_SETSPEED\)\).*?if \(m_processInfo\.IsTempoAllowed\(static_cast<float>\(speed\)'
              r'/DVD_PLAYSPEED_NORMAL\)\).*?else\s*\{\s*m_audioSink\.Pause\(\);', src, re.S)
check('SETSPEED pauses the stream where the tempo is not allowed', s is not None,
      'the stream is no longer paused for a speed without sound: the rule above would leave frames out')

print('VPAUDIO-SRC %s' % ('PASSED' if fails == 0 else 'FAILED'))
sys.exit(1 if fails else 0)
