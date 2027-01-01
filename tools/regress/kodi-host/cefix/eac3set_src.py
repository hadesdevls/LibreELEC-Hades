#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""eac3set_src.py <kodi tree>: (2.0) the passthrough codec asks an E-AC-3 frame whether it is the first of a set of
six blocks while the burst asks it (EAC3Burst.h: after a start, a seek or a change of the stream, the first burst
begins a set), and sends nothing of a frame before it. Prints FAIL lines, then "EAC3-SET-SRC PASSED|FAILED"."""
import pathlib
import re
import sys

K = pathlib.Path(sys.argv[1])
src = (K / 'xbmc/cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.cpp').read_text()
m = re.search(r'\nvoid CDVDAudioCodecPassthrough::JoinEAC3\(\)\n\{(.*?)\n\}\n', src, re.S)
body = m.group(1) if m else ''
fails = 0


def need(ok, what):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + what)
    if not ok:
        fails += 1


add = re.search(r'\nbool CDVDAudioCodecPassthrough::AddData\([^\n]*\)\n\{(.*?)\n\}\n', src, re.S)
take = re.search(r'\nbool CDVDAudioCodecPassthrough::TakeParsedUnit\(\)\n\{(.*?)\n\}\n', src, re.S)
need(add is not None and add.group(1).rstrip().endswith('return TakeParsedUnit();') and
     take is not None and
     '  if (m_format.m_streamInfo.m_type == CAEStreamInfo::STREAM_TYPE_EAC3 &&\n'
     '      m_eac3Burst.NeedsAssembly(m_format.m_streamInfo.m_repeat))\n'
     '    JoinEAC3();' in take.group(1),
     'parsed E-AC-3 frames reach the burst assembler')
need(bool(body), 'JoinEAC3() is found')
need('  const bool beginsSet = !m_eac3Burst.SeeksSet(perBurst) ||\n'
     '                         KODI::AE::DIALNORM::DETAIL::EAC3BeginsSet(m_buffer, m_dataSize);\n'
     '  switch (m_eac3Burst.Add(m_buffer, m_dataSize, perBurst, time, frameTime, beginsSet,\n'
     '                          m_frameDialnorm))' in body,
     'the frame is asked whether it begins a set of six blocks while the burst asks it, and the burst told')
need(re.search(r'    case AE::CEAC3Burst::Result::PART:\n    case AE::CEAC3Burst::Result::BEFORE_SET:\n      break;', body)
     is not None and body.rstrip().endswith('m_dataSize = 0;\n  m_currentPts = DVD_NOPTS_VALUE;'),
     'nothing of a frame before the first of a set is sent')
need('m_frameDialnorm = m_eac3Burst.Change();' in body and
     'frame.dialnormChange = m_frameDialnorm;' in src and 'SetAudioDialnormSent' not in src,
     'the packet owns the whole burst result and parsing never publishes it')
player = (K / 'xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp').read_text()
need('    framesOutput = m_audioSink.AddPackets(audioframe);\n\n'
     '    if (framesOutput > 0)\n    {\n      ReportOutput(true);\n'
     '      if (audioframe.passthrough &&\n'
     '          static_cast<unsigned int>(framesOutput) == audioframe.nb_frames - audioframe.framesOut)\n'
     '        CServiceBroker::GetDataCacheCore().SetAudioDialnormSent(m_outputTicket,\n'
     '                                                               audioframe.dialnormChange);' in player and
     player.count('audioframe.dialnormChange);') == 1,
     'only a full packet accepted by the sink publishes its change for this stream')
print('EAC3-SET-SRC PASSED' if fails == 0 else 'EAC3-SET-SRC FAILED (%d failed)' % fails)
sys.exit(1 if fails else 0)
