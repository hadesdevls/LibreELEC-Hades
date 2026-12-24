# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# knownredirect_src_check.py <Kodi tree>: in the source, a disc image read where its address redirected to a moment
# ago, without asking the address again (CCurlFile::TakeKnownRedirect(); knownredirect_test.cpp runs the rule of the
# memory it takes it from, CHttpSourceMemory::FindRecentRedirect()).
# - Only for a disc image of HTTP or HTTPS (CURL::IsDiscImage()), for 30 s (KNOWN_REDIRECT_AGE), and the credentials
#   of the address stay with its own server: TakeKnownRedirect() changes m_url and not m_credentialsOrigin; (2.0)
#   and only where the address was asked with the same credentials (m_fingerprint, credentials_src_check.py).
# - Open(), Stat() and Exists() take it before their request; ProbeTarget(), which is asked where an address leads,
#   does not.
# - Where it does not answer (any failure: a refusal, another error of HTTP, no connection), the address itself is
#   asked, as without it: Open() before its handling of a refusal, with what it keeps of the address it came from;
#   Stat() and Exists() again, with the shortcut off.
# - What is learned of a request that took it is not remembered: the redirect of the address keeps its age, and the
#   address is asked again once that is over.
# Prints FAIL lines and KNOWNREDIRECT-SRC PASSED or FAILED (n) last.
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


def at(text, needle):
    i = text.find(needle)
    return i if i >= 0 else 10 ** 9


curl = read('xbmc/filesystem/CurlFile.cpp')
need('constexpr auto KNOWN_REDIRECT_AGE = std::chrono::seconds(30);\n' in curl,
     'the address a disc image redirected to is not taken for 30 s (KNOWN_REDIRECT_AGE)')
need(len(re.findall(r'\bTakeKnownRedirect\(url2\)', curl)) == 3,
     'TakeKnownRedirect() is not taken by Open(), Stat() and Exists() alone')

take = body(curl, 'bool CCurlFile::TakeKnownRedirect(const CURL& url)')
first = re.search(r'if \((.*?)\)\n    return false;', take, re.S)
need(first and 'm_knownRedirectOff' in first.group(1) and 'url.IsProtocol("http")' in first.group(1) and
     'url.IsProtocol("https")' in first.group(1) and '!url.IsDiscImage()' in first.group(1),
     'TakeKnownRedirect() takes an address for other files than disc images of HTTP, or with the shortcut off')
need('CHttpSourceMemory::FindRecentRedirect(m_url, KNOWN_REDIRECT_AGE, m_fingerprint)' in take and 'm_url = known->target;' in take,
     'TakeKnownRedirect() does not take the recent redirect of the address as m_url')
need('m_credentialsOrigin' not in take and 'TakeCredentialsFor' not in take,
     'TakeKnownRedirect() moves the credentials of the address to the server it led to')

opened = body(curl, 'bool CCurlFile::Open(const CURL& url)')
need(at(opened, 'ParseAndCorrectUrl(url2);') < at(opened, 'const std::string original{m_url};') <
     at(opened, 'bool shortcut = TakeKnownRedirect(url2);') < at(opened, 'm_httpresponse = m_state->Connect('),
     'Open() does not take the shortcut after the address is parsed and before its request')
need('m_origUrl = shortcut ? original : "";' in opened,
     'Open() does not keep the address as the one a refusal of the file goes back to')
fallback = re.search(r'\n  if \(shortcut && \(m_httpresponse <= 0 \|\| m_httpresponse >= 400\)\)\n  \{\n(.*?)\n  \}\n',
                     opened, re.S)
need(fallback and all(s in fallback.group(1) for s in (
    'm_state->Disconnect();', 'shortcut = false;', 'm_url = original;', 'asked = original;', 'm_origUrl.clear();',
    'm_httpresponse = m_state->Connect(')) and
     fallback.start() < at(opened, 'if (RefusesTheAddress(m_httpresponse)'),
     'Open() does not ask the address itself, as without the shortcut, where it led a moment ago gives no file')
need('      if (!shortcut)\n        CHttpSourceMemory::RememberRedirect(m_url, efurl,' in opened and
     len(re.findall(r'RememberRedirect\(', opened)) == 1,
     'Open() remembers what a request that took the shortcut learned')

for name, sig, cond, again in (
        ('Stat()', 'int CCurlFile::Stat(const CURL& url, struct __stat64* buffer)', 'shortcut && result != CURLE_OK',
         'const int ret = Stat(url, buffer);'),
        ('Exists()', 'bool CCurlFile::Exists(const CURL& url)',
         'shortcut && result != CURLE_WRITE_ERROR && result != CURLE_OK', 'const bool exists = Exists(url);')):
    b = body(curl, sig)
    need(at(b, 'ParseAndCorrectUrl(url2);') < at(b, 'const bool shortcut = TakeKnownRedirect(url2);') <
         at(b, 'g_curlInterface.easy_acquire('),
         name + ' does not take the shortcut after the address is parsed and before its request')
    first = re.search(r'CURLcode result =\s+PerformWithTransientRetries\(', b)
    perform = first.start() if first else 10 ** 9
    block = re.search(r'\n  if \(' + re.escape(cond) + r'\)\n  \{\n(.*?)\n  \}\n', b, re.S)
    need(block and block.start() > perform and
         re.search(r'easy_release\(&m_state->m_easyHandle, NULL\);.*m_knownRedirectOff = true;\s*' + re.escape(again) +
                   r'\s*m_knownRedirectOff = false;', block.group(1), re.S) and
         b.find('PerformWithTransientRetries(', b.find(';', perform)) > block.start(),
         name + ' does not ask the address itself, as without the shortcut, where it led a moment ago did not answer')

stat = body(curl, 'int CCurlFile::Stat(const CURL& url, struct __stat64* buffer)')
need('if (!shortcut && (url2.IsProtocol("http") || url2.IsProtocol("https")))' in stat,
     'Stat() remembers what a request that took the shortcut learned')
need('TakeKnownRedirect' not in body(curl, 'bool CCurlFile::ProbeTarget('),
     'ProbeTarget(), which is asked where an address leads, takes the shortcut')

if fails:
    print(f'KNOWNREDIRECT-SRC FAILED ({len(fails)})')
else:
    print('KNOWNREDIRECT-SRC PASSED')
sys.exit(1 if fails else 0)
