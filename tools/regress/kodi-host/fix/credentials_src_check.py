# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# credentials_src_check.py <Kodi tree>: in the source, the credentials of an address go to its own server only
# (CredentialOrigin.h; credentials_test.cpp runs its rules). CCurlFile takes the server of the address it is given
# (ParseAndCorrectUrl()) and sends the cookie, the user and password, and the headers Authorization and Cookie only to
# a request on that server: after a redirect, m_url is where it led, and a request that starts again there (a seek)
# goes without them. Where the server a redirect led to refuses the address later, the request that asks the first
# address again takes the credentials kept for it (2.0: for that address, as ParseAndCorrectUrl() makes it with
# CREDENTIALS::AddressAsAsked(), not for its server; first dropping the cookie and the credential headers the file
# held), in Open() and at a seek (AfterRefusal()). The stream
# factory and the probe of a disc image give the address a redirect led to the options of the first one through
# CREDENTIALS::CarryOver(), not all of them as before. Prints FAIL lines and CREDENTIALS-SRC PASSED or FAILED (n)
# last.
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

common = body(curl, 'void CCurlFile::SetCommonOptions(')
need('const bool credentials = CredentialsGoToUrl();' in common,
     'SetCommonOptions() does not ask whether the credentials go to m_url')
need(re.search(r'if \(!m_cookie\.empty\(\) && credentials\)\s*g_curlInterface\.easy_setopt\(h, CURLOPT_COOKIE',
               common), 'the cookie of the address is set for any server')
need(re.search(r'if \(!m_username\.empty\(\) && credentials\)\s*\{\s*g_curlInterface\.easy_setopt\(h, '
               r'CURLOPT_USERNAME', common), 'the user and password of the address are set for any server')
need(len(re.findall(r'CURLOPT_COOKIE,', common)) == 1 and len(re.findall(r'CURLOPT_USERNAME', common)) == 1,
     'SetCommonOptions() sets the cookie or the user in another place too')

headers = body(curl, 'void CCurlFile::SetRequestHeaders(')
need(re.search(r'const bool credentials = CredentialsGoToUrl\(\);\s*for \(const auto& it : m_requestheaders\)\s*\{'
               r'\s*//[^\n]*\n\s*if \(!credentials && CREDENTIALS::IsCredential\(it\.first\)\)\s*continue;',
               headers), 'the headers Authorization and Cookie are sent to any server')

goes = body(curl, 'bool CCurlFile::CredentialsGoToUrl(')
need(re.search(r'if \(m_credentialsOrigin\.empty\(\) \|\| CREDENTIALS::OriginOf\(CURL\(m_url\)\) == '
               r'm_credentialsOrigin\)\s*return true;', goes),
     'CredentialsGoToUrl() does not compare the server of m_url with that of the address')
need(re.search(r'return false;\s*\}$', goes), 'CredentialsGoToUrl() does not end by refusing')

parse = body(curl, 'void CCurlFile::ParseAndCorrectUrl(')
need(re.search(r'\n  m_credentialsOrigin = CREDENTIALS::OriginOf\(url2\);\n', parse),
     'ParseAndCorrectUrl() does not take the server of the address the credentials came with')
need(parse.rstrip().endswith('  m_url = CREDENTIALS::AddressAsAsked(url2);\n}'),
     'ParseAndCorrectUrl() does not ask for the address that the credentials of a redirect are kept for')

take = body(curl, 'void CCurlFile::TakeCredentialsFor(')
need('const auto kept = CHttpSourceMemory::FindCredentials(url);' in take and
     'm_credentialsOrigin = CREDENTIALS::OriginOf(CURL(url));' in take,
     'TakeCredentialsFor() does not take the credentials kept for the address it asks')
need(re.search(r'if \(!kept\.has_value\(\)\)\s*return;.*m_cookie\.clear\(\);\s*std::erase_if\(m_requestheaders,\s*'
               r'\[\]\(const auto& header\) \{ return CREDENTIALS::IsCredential\(header\.first\); \}\);'
               r'.*from\.GetProtocolOptions\(options\);', take, re.S),
     'TakeCredentialsFor() adds the credentials kept to those the file held (its cookie, its credential headers)')

open_ = body(curl, 'bool CCurlFile::Open(const CURL& url)')
need(re.search(r'm_url = from->origin;\s*m_origUrl = from->origin;\s*TakeCredentialsFor\(m_url\);', open_),
     'Open() asks the first address again without the credentials kept for its server')
refusal = body(curl, 'long CCurlFile::AfterRefusal(')
need(re.search(r'm_url = origin;\s*m_origUrl = origin;\s*TakeCredentialsFor\(m_url\);', refusal),
     'a seek (AfterRefusal()) asks the first address again without the credentials kept for its server')

play = read('xbmc/application/ApplicationPlay.cpp')
detect = body(play, 'void DetectDiscImage(')
need(re.search(r'CURL target\{probe\.m_target\};\s*XFILE::CREDENTIALS::CarryOver\(CURL\(path\), target\);', detect),
     'the probe of a disc image does not carry the options through CREDENTIALS::CarryOver()')
need('SetProtocolOptions' not in detect, 'the probe of a disc image sets the options of the address itself')

factory = read('xbmc/cores/VideoPlayer/DVDInputStreams/DVDFactoryInputStream.cpp')
need(len(re.findall(r'XFILE::CREDENTIALS::CarryOver\(origUrl, finalUrl\);', factory)) == 2,
     'the stream factory does not carry the options through CREDENTIALS::CarryOver() in both places')
need(not re.search(r'finalUrl\.Set(ProtocolOptions|UserName|Password)\(origUrl', factory),
     'the stream factory gives the address it resolved the options or credentials of the first one itself')

if fails:
    print(f'CREDENTIALS-SRC FAILED ({len(fails)})')
    sys.exit(1)
print('CREDENTIALS-SRC PASSED')
