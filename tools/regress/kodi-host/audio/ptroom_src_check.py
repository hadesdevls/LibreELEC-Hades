#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""ptroom_src_check.py <kodi tree>: the passthrough audio codec copies only where its buffer has room, checked in the
source of CDVDAudioCodecPassthrough: the buffer of the bytes that the parser has not taken grows only where realloc()
gives the block (ReserveBacklog(): its answer checked before it replaces the pointer, the sizes as size_t and within
what the buffer's size counts), and both copies into it come after it; the 24 TrueHD units of a RAW device are copied
into the frame only where they fit. One line per check, "ok: <check>" or "FAIL: <check>: <why>", then PTROOM-SRC PASSED
or PTROOM-SRC FAILED (n). Each mutant of mutants.py that names this check takes one rule out, and the check of that
rule must fail."""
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


def body(text, head):
    """the body of the function whose definition starts with head: from its { to the } that closes it ('' if none)"""
    i = text.find(head)
    if i < 0:
        return ''
    i = text.index('{', i + len(head))
    depth = 0
    for j in range(i, len(text)):
        if text[j] == '{':
            depth += 1
        elif text[j] == '}':
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    return ''


src = open('%s/xbmc/cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.cpp' % K, encoding='utf-8').read()
reserve = body(src, 'bool CDVDAudioCodecPassthrough::ReserveBacklog(std::size_t size)')
add = body(src, 'bool CDVDAudioCodecPassthrough::AddData(const DemuxPacket &packet)')
pack = body(src, 'unsigned int CDVDAudioCodecPassthrough::PackTrueHD()')

m = re.search(r'auto\* buffer = .*?realloc\(m_backlogBuffer, grown\).*?;\s+if \(!buffer\)\s+\{.*?return false;\s+\}\s+'
              r'm_backlogBuffer = buffer;', reserve, re.S)
check('backlog-realloc-checked', m is not None and len(re.findall(r'\brealloc\((?!\))', src)) == 1,
      'the answer of realloc() replaces the pointer of the buffer before it is checked, or realloc() is called '
      'elsewhere')
check('backlog-sizes-counted',
      'grown <= std::numeric_limits<unsigned int>::max()' in reserve and
      'static_cast<int>(m_backlogSize + iSize)' not in src and 'std::max(TRUEHD_BUF_SIZE, iSize - used)' not in src,
      'the size of the buffer is added as an int, or grows past what m_backlogBufferSize counts')
first = re.search(r'if \(used != iSize && ReserveBacklog\(static_cast<std::size_t>\(iSize - used\)\)\)\s+\{\s+'
                  r'm_backlogSize = iSize - used;\s+memcpy\(m_backlogBuffer, pData \+ used, m_backlogSize\);', add)
more = re.search(r'else if \(pData && iSize > 0 &&\s+ReserveBacklog\(static_cast<std::size_t>\(m_backlogSize\) \+ '
                 r'static_cast<std::size_t>\(iSize\)\)\)\s+\{\s+memcpy\(m_backlogBuffer \+ m_backlogSize, pData, iSize\);',
                 add)
check('backlog-copies-after-room', first is not None and more is not None and add.count('memcpy(m_backlogBuffer') == 2,
      'a copy into the buffer of the bytes not taken does not wait for ReserveBacklog()')
guard = re.search(r'if \(m_dataSize > m_trueHDBuffer\.size\(\) - m_trueHDoffset\)\s+\{.*?m_trueHDoffset = 0;\s+'
                  r'm_trueHDframes = 0;\s+return 0;\s+\}', pack, re.S)
copy = pack.find('memcpy(m_trueHDBuffer.data() + m_trueHDoffset, m_buffer, m_dataSize);')
check('raw-truehd-bounded', guard is not None and 0 <= guard.end() < copy,
      'a TrueHD unit is copied into the frame of a RAW device without the room for it checked first')

print('PTROOM-SRC PASSED' if fails == 0 else 'PTROOM-SRC FAILED (%d)' % fails)
sys.exit(0 if fails == 0 else 1)
