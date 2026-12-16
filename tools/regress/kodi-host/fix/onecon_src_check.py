# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# onecon_src_check.py <Kodi tree>: in the source, a server that refused a second connection to a file, and an address
# written with a space or a letter outside ASCII.
# - CCurlFile::Open() reads a file over one connection where the server it is read from refused a second connection
#   before: checked once the file is open, on the server of the effective address (where a redirect sent; the server
#   a seek connects to again and the one AfterRefusal() remembers), not before, on the server of the address asked.
# - CCurlFile::ParseAndCorrectUrl() gives libcurl the address through HTTP_ADDRESS::Encoded() (httpaddress_test.cpp
#   runs its rules), and CHttpSourceMemory::Key() takes it the same way: (2.0) last, through
#   CREDENTIALS::AddressAsAsked(), which the credentials kept for the address are found by too.
# - The timeline scan of an internet source opens no connection of its own to a file of such a server.
# Prints FAIL lines and ONECON-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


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


curl = read('xbmc/filesystem/CurlFile.cpp')
opened = body(curl, 'bool CCurlFile::Open(const CURL& url)')
effective = opened.find('    m_url = efurl;\n')
check = opened.find('if (m_multisession && CHttpSourceMemory::AllowsOneConnection(HostOf(m_url)))')
need(effective > 0, 'Open() does not take the effective address (m_url = efurl)')
need(check > effective,
     'Open() does not check, after it took the effective address, whether its server allows one connection')
need(re.search(r'AllowsOneConnection\(HostOf\(m_url\)\)\)\s*\{\s*CLog::Log\([^;]*;\s*m_multisession = false;',
               opened[check:] if check > 0 else ''),
     'Open() does not read over one connection a file whose server allows one')
need(len(re.findall(r'AllowsOneConnection\(', opened)) == 1,
     'Open() checks the one connection in another place too (before the redirect: the server of the address asked)')

parse = body(curl, 'void CCurlFile::ParseAndCorrectUrl(')
encoded = parse.find('  m_url = CREDENTIALS::AddressAsAsked(url2);\n')
asked = body(read('xbmc/filesystem/CredentialOrigin.h'), 'inline std::string AddressAsAsked(CURL url)')
need(encoded > 0 and parse.rfind('m_url = ') == encoded + 2 and 'return HTTP_ADDRESS::Encoded(' in asked,
     'ParseAndCorrectUrl() does not give libcurl the address with its spaces and letters encoded')
memory = read('xbmc/filesystem/HttpSourceMemory.cpp')
key = body(memory, 'std::string CHttpSourceMemory::Key(std::string_view url)')
need('return HTTP_ADDRESS::Encoded(' in key, 'CHttpSourceMemory::Key() does not take the address as libcurl does')

demux = read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp')
scan = body(demux, 'void CDVDDemuxFFmpeg::ScanTimeline(')
skip = scan.find('if (XFILE::CHttpSourceMemory::AllowsOneConnectionFor(m_pInput->GetFileName()))')
thread = scan.find('m_timelineThread = std::thread(')
need(skip > 0 and thread > skip,
     'the timeline scan of an internet source opens a connection of its own whatever the server allows')
need(re.search(r'AllowsOneConnectionFor\(m_pInput->GetFileName\(\)\)\)\s*\{[^}]*ApplyTimelineScan\(outcome, started, '
               r'false\);\s*return;\s*\}', scan[skip:] if skip > 0 else ''),
     'the timeline scan does not end as when the file cannot be opened again where the server allows one connection')

if fails:
    print(f'ONECON-SRC FAILED ({len(fails)})')
    sys.exit(1)
print('ONECON-SRC PASSED')
