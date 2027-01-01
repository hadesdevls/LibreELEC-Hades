#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""link_again_src.py <kodi tree>: what is around the code that link_again_test.cpp runs, in the sources: the action
resendsignal, the keys that have it as Kodi comes, the button of the player, its texts, and who waits for it.
One line per check, "ok: <check>" or "FAIL: <check>", then LINK-AGAIN-SRC PASSED or LINK-AGAIN-SRC FAILED."""
import os
import re
import sys
from xml.etree import ElementTree as ET

fails = 0


def read(name):
    return open(os.path.join(sys.argv[1], name), encoding='utf-8').read()


def check(name, ok):
    global fails
    fails += not ok
    print('%s: %s' % ('ok' if ok else 'FAIL', name))


def body(src, head):
    i = src.find(head)
    j = src.find('\n{\n', i)
    k = src.find('\n}\n', j)
    return src[j:k] if min(i, j, k) >= 0 else ''


names = re.findall(r'^    \{"(\w+)", (ACTION_\w+)\}', read('xbmc/input/actions/ActionTranslator.cpp'), re.M)
check('the action has its name', ('resendsignal', 'ACTION_RESEND_SIGNAL') in names)
ids = re.findall(r'^constexpr const int (\w+) = (\d+);', read('xbmc/input/actions/ActionIDs.h'), re.M)
own = dict(ids).get('ACTION_RESEND_SIGNAL')
check('... and a number of its own', own and [n for _, n in ids].count(own) == 1)
check('the application does it, whatever window is open', re.search(
    r'if \(action\.GetID\(\) == ACTION_RESEND_SIGNAL\)\s*\{\s*'
    r'CServiceBroker::GetWinSystem\(\)->ResendSignal\(\);\s*return true;',
    body(read('xbmc/application/Application.cpp'), 'bool CApplication::OnAction(const CAction &action)')))


def keys(name):
    found = {}
    for window in ET.fromstring(read('system/keymaps/%s.xml' % name)):
        for device in window:
            for key in device:
                if isinstance(key.tag, str) and (key.text or '').strip().lower() == 'resendsignal':
                    found[(window.tag.lower(), key.tag, key.get('mod'))] = True
    return set(found)


green = ('fullscreenvideo', 'green', 'longpress')
check('a keyboard has it anywhere, and the green key held while a video plays',
      keys('keyboard') == {('global', 'l', 'ctrl,shift'), green} and keys('remote') == {green})

gles = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
check('a request is looked for with each frame', '\n  LookForLinkAgain();' in
      body(gles, 'void CWinSystemGbmGLESContext::PresentRender('))
for what, head in (('native Dolby Vision', 'bool CWinSystemGbmGLESContext::RenderDVBridge('),
                   ('HDR over the tunnel', 'int CWinSystemGbmGLESContext::RenderHdr10Tunnel(')):
    text = body(gles, head)
    hold = text.find('if (m_dvNativeRelink.Holds(SteadyNowNs() / 1000000, m_dispReset) ||')
    check('no frame of %s begins it again before its time' % what, 0 <= hold < text.find('!BeginDVBridge('))

check('... and the form that replaces Standard, with it', '\n  LookForOtherForm();' in
      body(gles, 'void CWinSystemGbmGLESContext::PresentRender('))
gbm = read('xbmc/windowing/gbm/WinSystemGbm.cpp')
check('the other form is that of one video', '\n    m_dvOtherForm = false;\n' in body(gbm, 'bool CWinSystemGbm::DVNewVideo('))
check('... and Low-Latency, whatever the settings say',
      body(gbm, 'bool CWinSystemGbm::DVLowLatencyOn(').startswith('\n{\n  if (m_dvOtherForm)\n    return true;\n') and
      'return DVLowLatencyOn() && (m_dvOtherForm || m_dvLowLatencyOn == 2);' in
      body(gbm, 'bool CWinSystemGbm::DVLowLatencyAlways('))
player = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
renderer = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
check('... for which the video stream is opened again', 'm_dvChoiceOpened != DVBRIDGE::OutputAsked()' in
      body(player, 'bool CVideoPlayer::DVChoiceChanged(') and 'm_dvChoiceOpened = DVBRIDGE::OutputAsked();' in player and
      'player->SetVideoStream(player->GetVideoStream());' in body(gles, 'bool CWinSystemGbmGLESContext::OtherForm('))
check('... and its renderer set up again', 'window->DVOtherForm() != m_dvOtherForm' in
      body(renderer, 'bool CLinuxRendererGLES::DVBridgeConfigChanged(') and
      renderer.count('m_dvOtherForm = dvWindow->DVOtherForm();') == 1)
asks = body(gles, 'void CWinSystemGbmGLESContext::AskOtherForm(')
kept = asks.find('SETTING_VIDEOSCREEN_HADESDVLLALWAYS, true')
check('only a yes keeps it for the next ones', 0 < asks.find('if (!yes)\n    return LeaveOtherForm();') < kept and
      asks.count('SetBool(') == 2 and 'm_otherForm.Over();' in asks[:kept])

dialog = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
check('the video settings of the player have a button for it', re.search(
    r'settingId == SETTING_VIDEO_HADES_RESEND_SIGNAL\)\s*CServiceBroker::GetWinSystem\(\)->ResendSignal\(\);', dialog) and
    re.search(r'AddButton\(groupSaveAsDefault, SETTING_VIDEO_HADES_RESEND_SIGNAL, 64905, SettingLevel::Basic, "", false, true,'
              r'\s*64906\);', dialog))
core = read('addons/resource.language.en_gb/resources/strings.po')
estuary = {code: read('addons/skin.estuary/language/resource.language.%s/strings.po' % code)
           for code in ('en_gb', 'es_es', 'es_ar', 'es_mx')}


def entry(text, number):
    found = re.search(r'^msgctxt "#%d"\nmsgid "(.*)"\nmsgstr "(.*)"$' % number, text, re.M)
    return found.groups() if found else ('', '')


ok = True
for number in (64905, 64906):
    english = entry(core, number)[0]
    for code, text in estuary.items():
        msgid, msgstr = entry(text, number - 8000)
        ok = ok and english and msgid == english and bool(msgstr) == (code != 'en_gb')
check('... with its texts in English and in Spanish', ok)
print('LINK-AGAIN-SRC ' + ('FAILED' if fails else 'PASSED'))
sys.exit(1 if fails else 0)
