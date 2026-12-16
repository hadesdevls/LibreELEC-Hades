# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# kept_src.py <Kodi tree>: in the source, what an update of Kodi or of a library took away and Hades keeps:
# - curl: with the protocol option verifypeer=false, CCurlFile::SetCommonOptions() turns off the host name check
#   (CURLOPT_SSL_VERIFYHOST 0) together with the peer check, in the same block and nowhere else, so that a server
#   with its own certificate that names it only in the common name connects as before curl 8.24.0, and without
#   verifypeer=false both checks stay as libcurl has them;
# - DRM PRIME on x86: the settings "Allow using DRM PRIME decoder", "Allow hardware acceleration with DRM PRIME" and
#   "PRIME Render Method" stay in the settings, at the expert level only while the decoder is off at start, so that
#   the decoder can be turned on again after it was turned off.
# Prints "ok: <check>" or "FAIL: <check>: <why>" for each, and KEPT-SRC PASSED or KEPT-SRC FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = 0


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, signature):
    '''the text of the function whose definition starts with signature (a plain string), from its first { to the }
    that closes it'''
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


def check(name, ok, why):
    global fails
    if ok:
        print('ok: %s' % name)
    else:
        fails += 1
        print('FAIL: %s: %s' % (name, why))


# ---- curl: the name check goes with the peer check, and only with it
curl = read('xbmc/filesystem/CurlFile.cpp')
b = body(curl, 'void CCurlFile::SetCommonOptions(')
m = re.search(r'\n  if \(!m_verifyPeer\)\n  \{\n', b)
blk = body(b[m.start():], 'if (!m_verifyPeer)') if m else ''
check('curl-verifyhost-with-verifypeer',
      re.search(r'g_curlInterface\.easy_setopt\(h, CURLOPT_SSL_VERIFYPEER, 0\);', blk) is not None and
      re.search(r'g_curlInterface\.easy_setopt\(h, CURLOPT_SSL_VERIFYHOST, 0\);', blk) is not None,
      'with verifypeer=false, CURLOPT_SSL_VERIFYPEER and CURLOPT_SSL_VERIFYHOST are not both set to 0 in the block '
      'of "if (!m_verifyPeer)" of SetCommonOptions()')
check('curl-verifyhost-only-there',
      curl.count('CURLOPT_SSL_VERIFYHOST') == blk.count('CURLOPT_SSL_VERIFYHOST') and
      curl.count('CURLOPT_SSL_VERIFYPEER') == blk.count('CURLOPT_SSL_VERIFYPEER') and
      blk.count('CURLOPT_SSL_VERIFYHOST') == 1 and blk.count('CURLOPT_SSL_VERIFYPEER') == 1,
      'CurlFile.cpp sets a TLS check somewhere else than with verifypeer=false: without it, both checks must stay '
      'as libcurl has them')

# ---- DRM PRIME on x86: the settings stay, at the expert level while the decoder is off
dec = body(read('xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecDRMPRIME.cpp'),
           'void CDVDVideoCodecDRMPRIME::Register()')
check('prime-decoder-settings-kept',
      re.search(r'const bool expertOnly = CSysInfo::GetBuildTargetCpuFamily\(\) == "x86" &&\s+'
                r'!settings->GetBool\(CSettings::SETTING_VIDEOPLAYER_USEPRIMEDECODER\);', dec) is not None and
      len(re.findall(r'setting->SetVisible\(true\);\s+if \(expertOnly\)\s+'
                     r'setting->SetLevel\(SettingLevel::Expert\);', dec)) == 2 and
      dec.count('SetVisible(') == 2 and dec.count('SetLevel(') == 2,
      'the two settings of the decoder are not both shown, at the expert level only on x86 while the decoder is off')
ren = body(read('xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererDRMPRIME.cpp'),
           'void CRendererDRMPRIME::Register()')
check('prime-renderer-setting-kept',
      re.search(r'setting->SetVisible\(true\);\s+if \(CSysInfo::GetBuildTargetCpuFamily\(\) == "x86" &&\s+'
                r'!settings->GetBool\(CSettings::SETTING_VIDEOPLAYER_USEPRIMEDECODER\)\)\s+'
                r'setting->SetLevel\(SettingLevel::Expert\);', ren) is not None and
      ren.count('SetVisible(') == 1 and ren.count('SetLevel(') == 1,
      'the setting of the renderer is not shown, at the expert level only on x86 while the decoder is off')

print('KEPT-SRC PASSED' if fails == 0 else 'KEPT-SRC FAILED (%d)' % fails)
sys.exit(1 if fails else 0)
