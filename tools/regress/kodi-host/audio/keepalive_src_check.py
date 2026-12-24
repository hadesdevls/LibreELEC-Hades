#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""keepalive_src_check.py <kodi tree>: a pause keeps the output open for as long as it lasts, checked in the source
where engine_pause_long.cpp cannot reach it. Its fake output takes a reconfiguration for every change of the settings
(the name it gives back is not the one asked for), and a reconfiguration in a pause tells the sink of the pause again:
so "Keep audio device alive" set to Off in a pause reaches the sink there. On a real output, a change of that setting
alone reconfigures nothing, and only the sink's own handling of the new time (SETSILENCETIMEOUT) lets the output go.
- the engine tells the sink of a pause (PauseWithOutput(): STREAMPAUSED) and, in a reconfiguration, of a pause still
  going on (Configure(): the only stream, paused once it had started);
- the sink keeps the output for a pause with no end unless the time is none (SetSilenceTimer()), forgets the pause when
  a stream streams or stops (SetStreaming(), CONFIGURE, UNCONFIGURE), and arms its time again when the setting changes
  in a pause (SETSILENCETIMEOUT).
And what engine_pause_pcm.cpp and engine_sync_raw.cpp only see where an average of the error ends within a correction:
- whatever puts the sound right (silence before a packet or in samples, packets or samples left out) moves the readings
  that are summed already by as much as it moves the error.
One line per check, "ok: <check>" or "FAIL: <check>: <why>", then KEEPALIVE-SRC PASSED or KEEPALIVE-SRC FAILED."""
import os
import re
import sys

K = sys.argv[1]
A = os.path.join(K, 'xbmc/cores/AudioEngine/Engines/ActiveAE')
fails = 0


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


def body(src, head):
    i = src.find(head)
    if i < 0:
        return ''
    i = src.index('{', i)
    depth = 0
    for j in range(i, len(src)):
        if src[j] == '{':
            depth += 1
        elif src[j] == '}':
            depth -= 1
            if depth == 0:
                return src[i:j + 1]
    return ''


ae = open(os.path.join(A, 'ActiveAE.cpp'), encoding='utf-8').read()
sink = open(os.path.join(A, 'ActiveAESink.cpp'), encoding='utf-8').read()

pause = body(ae, 'void CActiveAE::PauseWithOutput(CActiveAEStream* stream)')
check('a pause tells the sink of it', 'SendOutMessage(CSinkControlProtocol::STREAMPAUSED);' in pause and
      'CSinkControlProtocol::STREAMING' not in pause, 'PauseWithOutput() sends no STREAMPAUSED, or STREAMING')
conf = body(ae, 'void CActiveAE::Configure(AEAudioFormat *desiredFmt)')
check('a reconfiguration in a pause tells the sink of the pause again',
      'if (m_streams.size() == 1 && m_streams.front()->m_paused && m_streams.front()->m_started)\n'
      '      m_sink.m_controlPort.SendOutMessage(CSinkControlProtocol::STREAMPAUSED);' in conf,
      'Configure() tells the sink that a paused stream streams')

timer = body(sink, 'void CActiveAESink::SetSilenceTimer()')
check('a pause holds the output unless the time is none',
      'else if (m_extPaused && m_silenceTimeOut > std::chrono::minutes::zero())\n'
      '      m_extSilenceTimeout = XbmcThreads::EndTime<decltype(m_extSilenceTimeout)>::Max();' in timer,
      'SetSilenceTimer() has no branch for a pause')
streaming = body(sink, 'void CActiveAESink::SetStreaming(bool streaming, bool paused)')
check('a stream that streams or stops ends the pause', '  m_extPaused = paused;\n' in streaming,
      'SetStreaming() does not set m_extPaused from what it is told')
check('a configuration of the sink ends the pause', sink.count('          m_extPaused = false; // (Hades)\n') == 2,
      'CONFIGURE and UNCONFIGURE do not both forget the pause')
check('the sink takes STREAMPAUSED where it takes STREAMING',
      sink.count('        case CSinkControlProtocol::STREAMPAUSED: // (Hades)\n') == 3 and
      sink.count('          SetStreaming(signal == CSinkControlProtocol::STREAMING && '
                 '*reinterpret_cast<bool*>(msg->data),\n'
                 '                       signal == CSinkControlProtocol::STREAMPAUSED); // (Hades)\n') == 3,
      'not in the three places that take STREAMING')
i = sink.find('        case CSinkControlProtocol::SETSILENCETIMEOUT:')
rearm = body(sink[i:], 'case CSinkControlProtocol::SETSILENCETIMEOUT:') if i >= 0 else ''
check('the time set in a pause is taken at once',
      'if (changed && m_extPaused &&' in rearm and 'SetSilenceTimer();\n            m_extTimeout = 0ms;' in rearm,
      'SETSILENCETIMEOUT does not arm the time again in a pause')

sync = re.sub(r'//[^\n]*', '', body(ae, 'CActiveAE::SyncResult CActiveAE::SyncStream(CActiveAEStream* stream)'))
for what, by in (('silence before a packet', '-ret->pkt->pause_burst_ms * scale'), ('silence in samples', '-delayed'),
                 ('a packet left out', 'stream->m_format.m_streamInfo.GetDuration() * scale'), ('samples left out', 'skipped')):
    i = sync.find('stream->m_syncError.Correction(%s);' % by)
    while i >= 0:
        end = sync.find('error ', sync.find(';', i))
        moved = 'stream->m_syncError.MoveReadings(%s);' % by in sync[i:end]
        check('%s: the readings summed so far are moved' % what, moved, 'Correction(%s) without its MoveReadings()' % by)
        i = sync.find('stream->m_syncError.Correction(%s);' % by, i + 1)
    check('%s: there' % what, 'stream->m_syncError.Correction(%s);' % by in sync, 'SyncStream() puts nothing right that way')

print('KEEPALIVE-SRC FAILED' if fails else 'KEEPALIVE-SRC PASSED')
sys.exit(1 if fails else 0)
