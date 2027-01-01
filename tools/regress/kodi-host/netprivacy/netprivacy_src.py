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
headers. (2.0) Kodi's user agent: the full one as Kodi has always written it (CSysInfo::GetFullUserAgent(), the body of
Kodi's GetUserAgent() byte for byte), or its minimal form where the user chose it (network.hadesminimaluseragent, off
by default), read at each request by CCurlFile, the demuxer of FFmpeg and the RSS reader and given to add-ons as it is;
the setting and its strings, translated in Estuary. (3.0) CLog takes every line through
utils/LogAddress.h. One line per check, "ok: <check>" or "FAIL: <check>: <why>", then NETPRIVACY-SRC PASSED or
NETPRIVACY-SRC FAILED (n). Each mutant of mutants.py that names this check takes one rule out, and the check of that
rule must fail."""
import hashlib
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
cred = body(curl, 'void CCurlFile::TakeCredentialsFor(const std::string& url, const std::string& fingerprint)')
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

# ---- every line of the log, whoever writes it: the addresses in it without their keys (logaddress_test.cpp)
log = read('xbmc/utils/log.cpp')
check('log-lines-without-keys',
      log.count('fmt::vformat(') == log.count('KODI::UTILS::LOG_PRIVACY::TextForLog(fmt::vformat(format, args));') == 2,
      'CLog writes a line without TextForLog()')

# ---- built with Kodi
check('cmake-lists', re.search(r'^\s+LogPrivacy\.h$', read('xbmc/utils/CMakeLists.txt'), re.M) is not None and
      re.search(r'^\s+LogAddress\.h$', read('xbmc/utils/CMakeLists.txt'), re.M) is not None and
      re.search(r'^\s+OptionHeaders\.h$', read('xbmc/filesystem/CMakeLists.txt'), re.M) is not None,
      'LogPrivacy.h, LogAddress.h or OptionHeaders.h is not in the headers of its folder')

# ---- (2.0) the user agent: in full as Kodi has always written it, or minimal where the user chose it
# (the body of Kodi's CSysInfo::GetUserAgent() as Kodi has it, piers d3c8102: where Kodi changes it, it is read, and its
# hash taken again)
FULL_SHA256 = '74d6f1903da80317ab3f21206e485049c3068a4c92038e822cb8e400a7c9a0d7'
si = read('xbmc/utils/SystemInfo.cpp')
full = body(si, 'std::string CSysInfo::GetFullUserAgent()')
check('useragent-full-as-always', hashlib.sha256(full.encode('utf-8')).hexdigest() == FULL_SHA256 and
      'static std::string GetFullUserAgent();' in read('xbmc/utils/SystemInfo.h'),
      'the full user agent is not the one Kodi has always written, byte for byte')
ua = body(si, 'std::string CSysInfo::GetUserAgent()')
check('useragent-chosen-at-each-request',
      'bool minimal = false;' in ua and 'settings && settings->IsLoaded()' in ua and
      'minimal = settings->GetBool(CSettings::SETTING_NETWORK_HADESMINIMALUSERAGENT);' in ua and
      'return KODI::UTILS::USER_AGENT::Choose(GetFullUserAgent(), minimal);' in ua and 'static' not in ua and
      '#include "utils/UserAgent.h"' in si,
      'GetUserAgent() does not give the full user agent or its minimal form as the setting says at each call')
READERS = {'xbmc/filesystem/CurlFile.cpp':
           '    g_curlInterface.easy_setopt(h, CURLOPT_USERAGENT, CSysInfo::GetUserAgent().c_str());\n',
           'xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp':
           '      av_dict_set(&options, "user_agent", CSysInfo::GetUserAgent().c_str(), 0);\n',
           'xbmc/utils/RssReader.cpp': '    http->SetUserAgent(CSysInfo::GetUserAgent());\n'}
check('useragent-readers-as-chosen',
      all(text in read(rel) and '#include "utils/SystemInfo.h"' in read(rel) for rel, text in READERS.items()),
      'CCurlFile, the demuxer of FFmpeg or the RSS reader does not take the user agent as chosen at each request')
cached = []
for root, _, files in os.walk(os.path.join(K, 'xbmc')):
    for f in files:
        if f.endswith(('.cpp', '.h')) and f not in ('AdvancedSettings.cpp', 'AdvancedSettings.h'):
            with open(os.path.join(root, f), encoding='utf-8', errors='replace') as src:
                if re.search(r'(->|\.)m_userAgent\b', src.read()):
                    cached.append(os.path.relpath(os.path.join(root, f), K))
check('useragent-none-from-the-start', not cached,
      'the user agent of the start (the advanced settings) is read in %s' % cached)
check('useragent-add-ons-as-chosen',
      'return CSysInfo::GetUserAgent();' in read('xbmc/interfaces/legacy/ModuleXbmc.cpp') and
      'const std::string string{CSysInfo::GetUserAgent()};' in
      body(read('xbmc/addons/interfaces/Network.cpp'), 'char* Interface_Network::get_user_agent(void* kodiBase)'),
      'add-ons (xbmc.getUserAgent(), kodi::network::GetUserAgent()) are not given the user agent as chosen')
xml = read('system/settings/settings.xml')
check('useragent-setting-off-by-default',
      xml.count('"network.hadesminimaluseragent"') == 1 and
      re.search(r'<setting id="network.hadesminimaluseragent" type="boolean" label="63154" help="63155">\s*'
                r'<level>\d</level>\s*<default>false</default>\s*<control type="toggle" />\s*</setting>', xml) and
      'static constexpr auto SETTING_NETWORK_HADESMINIMALUSERAGENT = "network.hadesminimaluseragent";' in
      read('xbmc/settings/Settings.h'),
      'the setting of the minimal user agent is not there once, off by default')
check('useragent-strings-mapped',
      'if (labelId >= 63150 && labelId <= 63155)\n    return CGUIUtils::GetHadesString(labelId, labelId - 5350);' in
      read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp'),
      'the label and the help of the setting are not taken from Estuary')


def entry(text, ctx):
    found = re.search(r'msgctxt "#%s"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n' % ctx, text)
    return found.groups() if found else None


core = read('addons/resource.language.en_gb/resources/strings.po')
label, help_ = entry(core, '63154'), entry(core, '63155')
est = os.path.join(K, 'addons/skin.estuary/language')
langs, bad = [], []
for d in sorted(os.listdir(est)):
    with open(os.path.join(est, d, 'strings.po'), encoding='utf-8') as po:
        text = po.read()
    if 'msgctxt "#57803"\n' not in text:
        continue
    langs.append(d)
    lab, hlp = entry(text, '57804'), entry(text, '57805')
    if d == 'resource.language.en_us':  # (it has what is written otherwise there, and reads the rest from en_gb)
        lab, hlp = lab or (label[0], label[0]), hlp or (help_[0], help_[0])
    english = d == 'resource.language.en_gb'
    if not (lab and hlp and label and help_ and lab[0] == label[0] and hlp[0] == help_[0] and
            bool(lab[1]) != english and bool(hlp[1]) != english):
        bad.append(d)
check('useragent-strings-translated',
      label is not None and help_ is not None and label[0] != '' and help_[0] != '' and len(langs) >= 72 and not bad,
      'the strings of the setting are not in the core, or not translated in every language of Estuary that has the '
      'strings of Hades (%d languages; %s)' % (len(langs), bad))
check('useragent-cmake', re.search(r'^\s+UserAgent\.h$', read('xbmc/utils/CMakeLists.txt'), re.M) is not None,
      'UserAgent.h is not in the headers of its folder')

print('NETPRIVACY-SRC PASSED' if fails == 0 else 'NETPRIVACY-SRC FAILED (%d)' % fails)
sys.exit(0 if fails == 0 else 1)
