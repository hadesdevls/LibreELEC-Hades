#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""netprivacy_src.py <kodi tree>: where Kodi takes utils/LogPrivacy.h and filesystem/OptionHeaders.h, checked in the
source (netprivacy_test.cpp checks the two headers themselves). CCurlFile::ParseAndCorrectUrl() undoes what the options
of the address before set (their headers, their cookie, their ciphers and verifypeer=false) before it reads those of
the new address, and the headers of the options and of the credentials kept for an address go through COptionHeaders,
never through SetRequestHeader(); a header that the user of the file sets is its own; the value of a header of the
options is logged through LOG_PRIVACY. CDVDDemuxFFmpeg logs the values of cookies and headers through it, and
CWebServer the address and the arguments of a request without their values, the values of the headers of a request
and of an answer through it, and no longer the headers of the request as those of the answer; libcurl's debug callback
writes the headers sent and received through it, and Kodi's log of FFmpeg the messages of its HTTP protocol that carry
headers. One line per check,
"ok: <check>" or "FAIL: <check>: <why>", then NETPRIVACY-SRC PASSED or NETPRIVACY-SRC FAILED (n). Each mutant of
mutants.py that names this check takes one rule out, and the check of that rule must fail."""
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


def read(rel):
    return open('%s/%s' % (K, rel), encoding='utf-8').read()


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


def calls(text, start):
    """the calls that begin with start, each up to its closing ');'"""
    return re.findall(re.escape(start) + r'.*?\);', text, re.S)


def before(b, first, *later):
    """first is there once, and before each of later that is there"""
    i = b.find(first)
    return i >= 0 and b.count(first) == 1 and all(b.find(x) < 0 or i < b.find(x) for x in later)


# ---- CCurlFile: the options of an address are that address's
curl = read('xbmc/filesystem/CurlFile.cpp')
parse = body(curl, 'void CCurlFile::ParseAndCorrectUrl(CURL &url2)')
check('curl-options-undone-first', before(parse, '  m_optionHeaders.Undo(m_requestheaders);\n', 'm_optionHeaders.Set('),
      'ParseAndCorrectUrl() does not undo the headers of the options before it sets those of the address')
check('curl-verifypeer-reset-first', before(parse, '  m_verifyPeer = true;\n', 'm_verifyPeer = false'),
      'ParseAndCorrectUrl() does not take verifypeer back to true before it reads the options of the address')
check('curl-ciphers-reset-first', before(parse, '  m_cipherlist.clear();\n', 'm_cipherlist = value'),
      'ParseAndCorrectUrl() does not clear the ciphers of the options before it reads those of the address')
m = re.search(r'\n  if \(m_cookieOfOptions\)\n  \{\n    m_cookie\.clear\(\);\n    m_cookieOfOptions = false;\n  \}\n',
              parse)
check('curl-cookie-of-options-reset-first', m is not None and 0 <= m.start() < parse.find('SetCookie('),
      'ParseAndCorrectUrl() does not clear the cookie of the options before it reads those of the address')
check('curl-option-headers-of-the-address',
      'SetRequestHeader(' not in parse and
      parse.count('m_optionHeaders.Set(m_requestheaders, header, value);') == 1 and
      parse.count('m_optionHeaders.Set(m_requestheaders, it.first, value);') == 1,
      'a header of the options is set for good (SetRequestHeader()) and not as the address\'s (COptionHeaders)')
check('curl-cookie-of-options-noted', len(re.findall(r'SetCookie\(value\);\s+m_cookieOfOptions = true;', parse)) == 1,
      'the cookie of the options is not noted as theirs')
cred = body(curl, 'void CCurlFile::TakeCredentialsFor(const std::string& url)')
check('curl-credentials-of-the-address',
      cred != '' and 'SetRequestHeader(' not in cred and 'm_optionHeaders.Set(m_requestheaders,' in cred and
      re.search(r'SetCookie\(value\);\s+m_cookieOfOptions = true;', cred) is not None,
      'the credentials kept for an address are set for good, not as that address\'s')
setters = [body(curl, 'void CCurlFile::SetRequestHeader(const std::string& header, const std::string& value)'),
           body(curl, 'void CCurlFile::SetRequestHeader(const std::string& header, long value)')]
clear = body(curl, 'void CCurlFile::ClearRequestHeaders()')
check('curl-user-header-its-own',
      all('m_optionHeaders.Forget(header);' in s for s in setters) and 'm_optionHeaders.Clear();' in clear,
      'a header that the user of the file sets, or its clearing, is undone with the options of an address')
h = read('xbmc/filesystem/CurlFile.h')
check('curl-members', '#include "OptionHeaders.h"' in h and 'COptionHeaders m_optionHeaders;' in h and
      'bool m_cookieOfOptions{false};' in h, 'CurlFile.h has no COptionHeaders or no note of the cookie of the options')
logged = [c for c in calls(curl, 'CLog::LogFC(') + calls(curl, 'CLog::Log(') if 'custom header option' in c]
check('curl-option-value-masked',
      len(logged) == 1 and all('KODI::UTILS::LOG_PRIVACY::ValueForLog(it.first, value)' in c for c in logged),
      'the value of a header of the options is logged without LOG_PRIVACY (%d calls)' % len(logged))

dbg = body(curl, 'extern "C" int debug_callback(')
check('curl-debug-lines-masked',
      re.search(r'if \(info == CURLINFO_HEADER_IN \|\| info == CURLINFO_HEADER_OUT\)\s+'
                r'CLog::Log\(LOGDEBUG, "Curl::Debug - \{\}\{\}", infotype,\s+'
                r'KODI::UTILS::LOG_PRIVACY::HttpLineForLog\(\*it\)\);\s+else\s+', dbg) is not None,
      'the headers that libcurl\'s debug callback writes do not go through LOG_PRIVACY')

# ---- FFmpeg's log: the messages of its HTTP protocol with headers
ff = read('xbmc/cores/FFmpeg.cpp')
hh = body(ff, 'bool HttpHeaders(std::string_view item, std::string_view message)')
check('ffmpeg-http-messages-taken',
      all(x in hh for x in ('item == "http"', 'item == "https"', 'item == "httpproxy"', 'message.starts_with("request: ")',
                            'message.starts_with("HTTP reply header: ")', 'message.starts_with("header=\'")')),
      'the messages of FFmpeg\'s HTTP protocol with the headers of a request or an answer are not all recognised')
log = body(ff, 'void ff_avutil_log(void* ptr, int level, const char* format, va_list va)')
check('ffmpeg-http-lines-masked',
      'const bool headers = HttpHeaders(item, message);' in log and
      re.search(r'if \(pos > start && headers\)\s+CLog::Log\(type, "\{\}\{\}", prefix,\s+'
                r'HttpHeadersLine\(std::string_view\{buffer\}\.substr\(start, pos - start\)\)\);', log) is not None and
      'KODI::UTILS::LOG_PRIVACY::HttpLineForLog(' in body(ff, 'std::string HttpHeadersLine(std::string_view line)'),
      'the lines of those messages are written without LOG_PRIVACY')

# ---- CDVDDemuxFFmpeg: the cookies and the headers that it hands to FFmpeg
dmx = body(read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp'),
           'AVDictionary* CDVDDemuxFFmpeg::GetFFMpegOptionsFromInput()')
logged = [c for c in calls(dmx, 'CLog::Log(') if re.search(r'cookie|header', c, re.I)]
MASKED = 'KODI::UTILS::LOG_PRIVACY::ValueForLog(name, value)'
# (a call that writes the value otherwise: "value" among its arguments, its texts and the masked one left aside)
raw = [c for c in logged if re.search(r'\bvalue\b', re.sub(r'"(?:[^"\\]|\\.)*"', '', c.replace(MASKED, '')))]
check('demux-values-masked', not raw and sum(MASKED in c for c in logged) == 3,
      'a cookie or a header that FFmpeg is given is logged without LOG_PRIVACY (%d calls with the value as it is, '
      '%d through it)' % (len(raw), sum(MASKED in c for c in logged)))

# ---- CWebServer: what it logs of a request and of its answer
ws = read('xbmc/network/WebServer.cpp')
uri = body(ws, 'void CWebServer::LogRequest(const char* uri) const')
logger = body(ws, 'void* CWebServer::UriRequestLogger(void* cls, const char* uri)')
check('webserver-uri-without-query',
      'KODI::UTILS::LOG_PRIVACY::WithoutQuery(uri)' in uri and '{}", uri)' not in uri and
      'KODI::UTILS::LOG_PRIVACY::WithoutQuery(uri != nullptr ? uri : "")' in logger and '{}", uri)' not in logger,
      'the address of a request is logged with its query')
req = body(ws, 'void CWebServer::LogRequest(const HTTPRequest& request) const')
check('webserver-request-arguments-by-name',
      'get.second' not in req and 'get.first + " = " + std::string{KODI::UTILS::LOG_PRIVACY::HIDDEN}' in req,
      'the values of the arguments of a request are logged')
res = body(ws, 'void CWebServer::LogResponse(const HTTPRequest& request, int responseStatus) const')
check('webserver-request-path-without-query',
      req.count('request.pathUrlFull') == req.count('KODI::UTILS::LOG_PRIVACY::WithoutQuery(request.pathUrlFull)') == 1
      and res.count('request.pathUrlFull') == res.count('KODI::UTILS::LOG_PRIVACY::WithoutQuery(request.pathUrlFull)')
      == 1, 'the path of a request or of its answer is logged with its query')
check('webserver-request-headers-masked',
      'KODI::UTILS::LOG_PRIVACY::ValueForLog(header.first, header.second)' in req and 'header.second);' not in req,
      'the values of the headers of a request are logged without LOG_PRIVACY')
check('webserver-response-no-request-headers',
      res != '' and 'GetRequestHeaderValues' not in res and 'MHD_HEADER_KIND' not in res,
      'the answer logs the headers of the request again')
add = body(ws, 'MHD_RESULT CWebServer::AddHeader(')
check('webserver-added-headers-masked',
      'm_logger->debug("[OUT] {}: {}", name, KODI::UTILS::LOG_PRIVACY::ValueForLog(name, value));' in add,
      'the values of the headers of an answer are logged without LOG_PRIVACY')

# ---- built with Kodi
check('cmake-lists', re.search(r'^\s+LogPrivacy\.h$', read('xbmc/utils/CMakeLists.txt'), re.M) is not None and
      re.search(r'^\s+OptionHeaders\.h$', read('xbmc/filesystem/CMakeLists.txt'), re.M) is not None,
      'LogPrivacy.h or OptionHeaders.h is not in the headers of its folder')

print('NETPRIVACY-SRC PASSED' if fails == 0 else 'NETPRIVACY-SRC FAILED (%d)' % fails)
sys.exit(0 if fails == 0 else 1)
