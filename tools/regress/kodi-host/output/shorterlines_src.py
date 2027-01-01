#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# shorterlines_src.py <Kodi tree>: "Fix a scrambled picture at 24, 25 and 50 Hz" (videoscreen.hadesshorterlines,
# ShorterLines.h) in the source, what shorterlines_test.cpp cannot run: an expert setting, off by default, shown on a
# DisplayPort output; the commit of a mode, which carries the mode with shorter lines only with it on and never with
# native Dolby Vision, goes back to the mode of the display where the driver refuses it, before anything else of the
# request is given up, and keeps both alive; native Dolby Vision that starts over it changes the mode; the setting among those
# that go back by themselves, with the safe picture and with the settings of Hades; and its texts.
# Prints FAIL lines and SHORTERLINES-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
    print(('ok   ' if cond else 'FAIL: ') + text)


def read(rel):
    with open(os.path.join(K, rel), encoding='utf-8') as f:
        return f.read()


def body(text, start):
    """A function, from its first line to the brace that closes it at the edge"""
    at = text.find(start)
    return text[at:text.find('\n}\n', at)] if at >= 0 else ''


ID = 'videoscreen.hadesshorterlines'
at = read('system/settings/settings.xml')
m = re.search('<setting id="' + re.escape(ID) + '" type="boolean" label="66268" help="66269">(.*?)</setting>', at, re.S)
flat = re.sub(r'\s+', '', m.group(1)) if m else ''
need('<level>3</level><default>false</default>' in flat, 'an expert setting, off by default')
need('<dependencytype="visible"><conditionon="property"name="supportsshorterlines"/></dependency>' in flat, 'shown where the output is DisplayPort')
need('<condition>HAVE_GBM</condition><condition>HAS_GLES</condition>' in flat, 'on the platform that has it')
need('try_emplace("supportsshorterlines", SupportsShorterLinesChoice);' in read('xbmc/settings/SettingConditions.cpp'), 'and Kodi knows that condition')
window = read('xbmc/windowing/gbm/WinSystemGbm.cpp')
need('  m_shorterLinesChoice = SHORTER_LINES::Offers(connector.GetType(),\n                                               '
     'COutputHandover::NvidiaDrivenAsHdmi(connector));\n' in
     body(window, 'void CWinSystemGbm::ReadDVConverterOutput(CDRMConnector& connector)'), 'it is read with each output that is chosen')

drm = read('xbmc/windowing/gbm/drm/DRMAtomic.cpp')
commit = body(drm, 'bool CDRMAtomic::DrmAtomicCommit(')
order = ['modeBlob = CDRMPropertyBlob(m_fd, m_mode, sizeof(*m_mode));', 'if (!strict && (shorterMode = ShorterMode()))',
         'withoutShorterLines = modeBlob.Get();',
         'AddProperty(m_crtc, "MODE_ID", shorterMode ? shorterBlob.Get() : modeBlob.Get())',
         'm_req->KeepModeBlob(std::move(modeBlob), std::move(shorterBlob));',
         'if (ret < 0 && withoutShorterLines && m_req->AddProperty(m_crtc, "MODE_ID", *withoutShorterLines))',
         'CHDR10PlusOutput::Without(m_req->Value(m_connector, CHDR10PlusOutput::PROPERTY));',
         'm_committedMode.Accepted((flags & DRM_MODE_ATOMIC_ALLOW_MODESET) != 0 && !fellBack, m_mode);']
places = [commit.find(text) for text in order]
need(-1 not in places and places == sorted(places), 'a change of mode: the mode, the one with shorter lines unless it is for native Dolby '
     'Vision, both kept with the request, and the test without them before anything else is given up')
again = commit[places[5]:places[6]] if -1 not in places else ''
need('DRM_MODE_ATOMIC_TEST_ONLY' in again and 'shorterMode.reset();' in again, '... tested again with the mode of the display')
need('m_shorterModeBlob = std::move(shorter);' in read('xbmc/windowing/gbm/drm/DRMAtomic.h'), 'the blob lives as long as the request')
mode = body(drm, 'std::optional<drmModeModeInfo> CDRMAtomic::ShorterMode() const')
need('!SHORTER_LINES::Offers(m_connector->GetType(),' in mode and 'NvidiaDrivenAsHdmi(*m_connector)' in mode and '!settings->GetBool(CSettings::SETTING_VIDEOSCREEN_HADESSHORTERLINES)' in mode and
     mode.rstrip().endswith('return SHORTER_LINES::Of(*m_mode);'), 'only with the setting on, on DisplayPort')
need('  if (!fellBack && (flags & DRM_MODE_ATOMIC_ALLOW_MODESET))\n    m_shorterLinesOn = shorterMode.has_value();\n' in commit,
     'what went out last is known')
enters = body(drm, 'bool CDRMAtomic::FlipPageTransactional(')
need('modeset || m_need_modeset || (wanted && m_shorterLinesOn)\n                  ? DRM_MODE_ATOMIC_ALLOW_MODESET' in enters,
     'and native Dolby Vision that starts over it takes the mode of CTA-861 with it')
need(f'SETTING_VIDEOSCREEN_HADESSHORTERLINES = "{ID}";' in read('xbmc/settings/Settings.h'), 'its name in Kodi')
need(f'    "{ID}",\n' in read('xbmc/settings/DisplaySettings.cpp'), 'it goes back with the settings of Hades')
need('Value{"%s", "false"},' % ID in read('xbmc/settings/HadesSafeSignal.h'), 'and with the safe picture')
black = read('xbmc/network/hadesweb/SettingsList.h')
black = black[black.find('MAY_GO_BLACK{'):]
need(f'"{ID}"' in black[:black.find('};')], 'set from a phone, it goes back by itself unless somebody says that it looks well')


def msg(rel, number):
    found = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n' % number, read(rel))
    return found.groups() if found else ('', '')


en = [msg('addons/resource.language.en_gb/resources/strings.po', n)[0] for n in (66268, 66269)]
es = [msg('system/language-overlay/resource.language.es_es/strings.po', n) for n in (66268, 66269)]
need(all(en) and [e[0] for e in es] == en and all(e[1] for e in es), 'the label and the help, in English and in Spanish')
need('Off (the default)' in en[1] and 'Native Dolby Vision is always sent as announced' in en[1] and 'turn it off' in en[1],
     'the help says what it is without it, that Dolby Vision does not change and the way back')

print('SHORTERLINES-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
