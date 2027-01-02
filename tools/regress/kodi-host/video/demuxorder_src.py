# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# demuxorder_src.py <Kodi tree> (2.0): CDemuxMultiSource (a video and the audio files beside it) reads its demuxers only
# through the order of DemuxReadOrder.h, which demuxorder_test.cpp tests:
#  - the header declares that order and no queue of its own (no priority_queue, no DemuxQueue)
#  - Open() adds each demuxer with no time (read first, in the order of the files); Dispose() clears the order
#  - Read() is the order's read, with the demuxer's own read and the end of its input; (3.1.1) first, the files that are
#    played again take their place in it
#  - SeekTime() starts the order again from the start each demuxer gave (no -1, no queue of its own)
#  - the header is listed in DVDDemuxers/CMakeLists.txt
# Against the tree before every check fails. Prints FAIL lines and DEMUXORDER-SRC PASSED or FAILED (n) last.
import os
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.index('{', at)
    depth = 0
    for i in range(start, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
    return ''


D = os.path.join(K, 'xbmc/cores/VideoPlayer/DVDDemuxers/')
C = open(D + 'DemuxMultiSource.cpp', encoding='utf-8').read()
H = open(D + 'DemuxMultiSource.h', encoding='utf-8').read()
L = open(D + 'CMakeLists.txt', encoding='utf-8').read()

need('#include "DemuxReadOrder.h"' in H and 'KODI::VIDEOPLAYER::CDemuxReadOrder<DemuxPtr> m_readOrder;' in H,
     'the header declares the order of DemuxReadOrder.h')
need('priority_queue' not in H + C and 'DemuxQueue' not in H + C and 'm_demuxerQueue' not in H + C,
     'no queue of its own is left')
opened = body(C, 'bool CDemuxMultiSource::Open(')
need(opened.count('m_readOrder.Add(demuxer, DVD_NOPTS_VALUE);') == 1, 'Open(): each demuxer added with no time')
need('m_readOrder.Clear();' in body(C, 'void CDemuxMultiSource::Dispose()'), 'Dispose(): the order cleared')
read = body(C, 'DemuxPacket* CDemuxMultiSource::Read()')
need(read.lstrip('{ \n').startswith('if (!m_comeBack.empty())\n    TakeBackUsed();\n') and
     read.find('return ') == read.find('return m_readOrder.Read(') > 0 and
     'demuxer->Read()' in read and 'input->second->IsEOF()' in read and 'currentDemuxer' not in read,
     'Read(): the order\'s read, with the demuxer\'s read and the end of its input')
seek = body(C, 'bool CDemuxMultiSource::SeekTime(')
clear_at = seek.find('m_readOrder.Clear();')
need(0 <= clear_at < seek.find('for (') and 'm_readOrder.Add(demuxer, start);' in seek and
     'm_readOrder.Add(video, start);' in seek and '-1' not in seek,
     'SeekTime(): the order again from the start each demuxer gave')
need('            DemuxReadOrder.h\n' in L, 'the header is listed in CMakeLists.txt')

print('DEMUXORDER-SRC %s' % ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
