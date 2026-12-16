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
# CREDENTIALS::CarryOver(), not all of them as before.
# (2.0) Sessions: what the memory of the addresses (CHttpSourceMemory) learns of an address is kept with the
# fingerprint of the credentials it was asked with, and taken again by a request with the same only: CCurlFile takes
# the fingerprint of the address and of the credentials its user set (ParseAndCorrectUrl(), after the options of the
# address before are undone and before those of this one are set), remembers and finds with it, keeps the one of the
# address a refusal goes back to; the type of an address (GetMimeType()), the stream factory and CarryOver() take it
# of the address with its credentials. Neither a fingerprint nor the credentials it is made of is ever logged.
# Prints FAIL lines and CREDENTIALS-SRC PASSED or FAILED (n) last.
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
need('const auto kept = CHttpSourceMemory::FindCredentials(url, fingerprint);' in take and
     'm_credentialsOrigin = CREDENTIALS::OriginOf(CURL(url));' in take and 'm_fingerprint = fingerprint;' in take,
     'TakeCredentialsFor() does not take the credentials kept for the address it asks, with the credentials it was '
     'asked with')
need(re.search(r'if \(!kept\.has_value\(\)\)\s*return;.*m_cookie\.clear\(\);\s*std::erase_if\(m_requestheaders,\s*'
               r'\[\]\(const auto& header\) \{ return CREDENTIALS::IsCredential\(header\.first\); \}\);'
               r'.*from\.GetProtocolOptions\(options\);', take, re.S),
     'TakeCredentialsFor() adds the credentials kept to those the file held (its cookie, its credential headers)')

open_ = body(curl, 'bool CCurlFile::Open(const CURL& url)')
need(re.search(r'm_url = from->origin;\s*m_origUrl = from->origin;\s*m_origFingerprint = from->fingerprint;\s*'
               r'TakeCredentialsFor\(m_url, from->fingerprint\);', open_),
     'Open() asks the first address again without the credentials kept for its server')
refusal = body(curl, 'long CCurlFile::AfterRefusal(')
need(re.search(r'std::string fingerprint\{m_origFingerprint\};', refusal) and
     re.search(r'origin = from->origin;\s*fingerprint = from->fingerprint;', refusal) and
     re.search(r'm_url = origin;\s*m_origUrl = origin;\s*m_origFingerprint = fingerprint;\s*'
               r'TakeCredentialsFor\(m_url, fingerprint\);', refusal),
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

# ---- (2.0) sessions
def flat(text):
    return re.sub(r'\s+', ' ', text)


undo = parse.find('  m_optionHeaders.Undo(m_requestheaders);\n')
cookie = parse.find('    m_cookieOfOptions = false;\n')
taken = re.search(r'\n  std::string credentials\{CREDENTIALS::CredentialsOf\(url2\)\};\n'
                  r'  for \(const auto& \[name, value\] : m_requestheaders\)\n  \{\n'
                  r'    if \(CREDENTIALS::IsCredential\(name\)\)\n'
                  r'      credentials \+= CREDENTIALS::Credential\("set " \+ name, value\);\n  \}\n'
                  r'  if \(!m_cookie\.empty\(\)\)\n'
                  r'    credentials \+= CREDENTIALS::Credential\("set cookie", m_cookie\);\n'
                  r'  m_fingerprint = CHttpSourceMemory::Fingerprint\(credentials\);\n', parse)
later = [i for i in (parse.find('m_optionHeaders.Set('), parse.find('SetCookie(value);')) if i >= 0]
need(taken and 0 <= undo < taken.start() and 0 <= cookie < taken.start() and later and
     all(taken.end() <= i for i in later) and parse.count('m_fingerprint =') == 1,
     'ParseAndCorrectUrl() does not take the fingerprint of the credentials of the address and of those its user set, '
     'after the options of the address before are undone and before those of this one are set')

remembered = [flat(c) for c in re.findall(r'CHttpSourceMemory::Remember(?:Redirect|Direct)\(.*?\);', curl, re.S)]
need(len(remembered) == 5 and all(c.endswith(', m_fingerprint);') for c in remembered),
     'CCurlFile remembers what it learned of an address without the fingerprint of its credentials: %s' %
     [c for c in remembered if not c.endswith(', m_fingerprint);')])
found = [flat(c) for c in re.findall(r'CHttpSourceMemory::Find(?:ByTarget|RecentRedirect)\(.*?\)', curl, re.S)]
need(len(found) == 4 and all(c.endswith(', m_fingerprint)') for c in found),
     'CCurlFile takes what was learned of an address with any credentials: %s' %
     [c for c in found if not c.endswith(', m_fingerprint)')])
mime = body(curl, 'bool CCurlFile::GetMimeType(')
need(0 <= mime.find('const CURL authUrl = URIUtils::AddCredentials(url);') <
     flat(mime).find('CHttpSourceMemory::FindByOrigin(url.Get(), MIME_TYPE_KEPT, CREDENTIALS::FingerprintOf(authUrl))'),
     'the type of an address is taken from what a request with other credentials learned')

assigned = re.findall(r'm_origUrl = [^;]*;\s*(m_origFingerprint = [^;]*;)?', open_ + refusal)
need(len(assigned) == 5 and all(assigned) and
     'm_origUrl.clear();\n  m_origFingerprint.clear();\n  m_fingerprint.clear();\n' in body(curl, 'void CCurlFile::Close()'),
     'the address a refusal goes back to is kept without the fingerprint of the credentials it was asked with')

need(len(re.findall(r'XFILE::CHttpSourceMemory::FindByOrigin\(\s*finalFileitem\.GetDynPath\(\), 30s, '
                    r'XFILE::CREDENTIALS::FingerprintOf\(origUrl\)\);', factory)) == 1,
     'the stream factory takes where an address led a moment ago for a request with any credentials')
origin = read('xbmc/filesystem/CredentialOrigin.h')
need('  CHttpSourceMemory::RememberCredentials(AddressAsAsked(from), FingerprintOf(from), from.Get());\n' in
     body(origin, 'inline bool CarryOver('),
     'CarryOver() keeps the credentials of an address without their fingerprint')

LOGGED = re.compile(r'\b(m_fingerprint|m_origFingerprint|fingerprint|Fingerprint\w*|CredentialsOf|credentials)\b')
said = []
for rel in ('xbmc/filesystem/CurlFile.cpp', 'xbmc/filesystem/HttpSourceMemory.cpp', 'xbmc/filesystem/CredentialOrigin.h',
            'xbmc/cores/VideoPlayer/DVDInputStreams/DVDFactoryInputStream.cpp', 'xbmc/application/ApplicationPlay.cpp'):
    for c in re.findall(r'CLog::Log\w*\(.*?\);', read(rel), re.S):
        if LOGGED.search(re.sub(r'"(?:[^"\\]|\\.)*"', '""', c)):
            said.append('%s: %s' % (rel, flat(c)[:100]))
need(not said, 'a fingerprint or the credentials it is made of are logged: %s' % said)

if fails:
    print(f'CREDENTIALS-SRC FAILED ({len(fails)})')
    sys.exit(1)
print('CREDENTIALS-SRC PASSED')
