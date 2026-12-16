#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# dp420_src.py <Kodi tree>: HDR in YCbCr where RGB would be 8 bits, also through a DisplayPort to HDMI converter
# (videoscreen.hadeshdr420 2, DVBRIDGE_HDR_YCBCR420 "converter" of linux-9884) in the source, what dp420_test.cpp
# cannot run: both places that set DVBRIDGE_HDR_YCBCR420 for HDR (a video, SetHDR(); the question ahead of one,
# ProbeHdr10DepthAhead()) take it from DVBRIDGE::LINK::Hdr420Value() with the setting and whether the driver offers
# "converter"; the one place that sets "deep" as such (the ordinary output that the HDR10 tunnel compares with) runs
# on an HDMI connector only; the setting has the value 2 with its label, shown from Estuary in Spanish; its strings;
# and what the player information says of it (only 8-bit RGB is a choice that changes the picture, and only it is
# "setting" for HDR at 8 bits; only it steps the HDR10 tunnel aside). Prints FAIL lines and DP420-SRC PASSED or
# FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []
G = 'xbmc/windowing/gbm/'
VALUE_EN = 'YCbCr, also through a DisplayPort converter'
VALUE_ES = 'YCbCr, también por un conversor DisplayPort'


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b + 1] if b > 0 else ''


link = read(G + 'drm/DVBridgeLink.h')
need('inline const char* Hdr420Value(int setting, bool formatChosen, bool converterOffered)\n' in link,
     'DVBRIDGE::LINK::Hdr420Value() is in DVBridgeLink.h (dp420_test.cpp runs it)')

# ---- where Kodi sets DVBRIDGE_HDR_YCBCR420
g = read(G + 'WinSystemGbm.cpp')
need('        const bool chosen = gbm.m_outputFormatChoice &&\n'
     '                            settings.GetInt(CSettings::SETTING_VIDEOSCREEN_HADESCOLORFORMAT) != 0;\n'
     '        const char* const name = DVBRIDGE::LINK::Hdr420Value(\n'
     '            settings.GetInt(CSettings::SETTING_VIDEOSCREEN_HADESHDR420), chosen,\n'
     '            connector.GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420, "converter").has_value());\n'
     '        if (const auto value = connector.GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420, name))\n'
     '          drm.AddProperty(&connector, DVBRIDGE::LINK::HDR_YCBCR420, *value);\n' in g,
     'a video (SetHDR()): the value of Hdr420Value() for the setting, a chosen format and "converter" offered')
need(g.count('GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420') == 2,
     'the window system names DVBRIDGE_HDR_YCBCR420 values in that one place only (two lookups)')
need('    key.hdr420 = settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADESHDR420);\n' in g,
     'the key of a depth question carries the setting as it is (0, 1 or 2)')

c = read(G + 'WinSystemGbmGLESContext.cpp')
ahead = body(c, 'void CWinSystemGbmGLESContext::ProbeHdr10DepthAhead()')
need('    const char* const name = DVBRIDGE::LINK::Hdr420Value(\n'
     '        key.hdr420, false,\n'
     '        connector->GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420, "converter").has_value());\n'
     '    if (const auto value = connector->GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420, name))\n'
     '      properties.emplace_back(DVBRIDGE::LINK::HDR_YCBCR420, *value);\n' in ahead,
     'the question ahead of a video (ProbeHdr10DepthAhead()): the same value, from the key')
lookups = [m.start() for m in re.finditer(r'GetPropertyEnumValue\(DVBRIDGE::LINK::HDR_YCBCR420', c)]
ordinary = body(c, 'int CWinSystemGbmGLESContext::Hdr10TunnelOrdinaryLink(const drmModeModeInfo& mode)')
need(len(lookups) == 3 and ahead.count('GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420') == 2 and
     ordinary.count('GetPropertyEnumValue(DVBRIDGE::LINK::HDR_YCBCR420, "deep")') == 1,
     'the context sets it there and in the ordinary output of the HDR10 tunnel only')
need('    in.hdmiTmds = connector->GetType().rfind("HDMI", 0) == 0;\n' in c,
     'the HDR10 tunnel, and the "deep" of its ordinary output, run on an HDMI connector only (never through a '
     'DisplayPort converter)')

# ---- the setting
xml = read('system/settings/settings.xml')
a = xml.find('<setting id="videoscreen.hadeshdr420"')
entry = xml[a:xml.find('</setting>', a)] if a >= 0 else ''
need('<default>0</default>' in entry and '<level>3</level>' in entry, 'default 0 (YCbCr), Expert level')
need(re.search(r'<option label="59850">0</option>[^\n]*\n\s*<option label="59851">1</option>[^\n]*\n'
               r'\s*<option label="63925">2</option>', entry) is not None,
     'values 0 (59850), 1 (59851) and 2 (63925), in that order')
need('<dependency type="visible" on="property" name="supportshdrycbcr420"/>' in entry,
     'shown where the connector has DVBRIDGE_HDR_YCBCR420 (DisplayPort ones too, with linux-9885 and 9886)')
base = read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')
need('  if (labelId == 63925)\n    return CGUIUtils::GetHadesString(63925, 57866);\n' in base,
     'the label of value 2 shown from Estuary in Spanish (63925 -> 57866)')

# ---- the strings
core = read('addons/resource.language.en_gb/resources/strings.po')
need(re.search(r'\nmsgctxt "#63925"\nmsgid "%s"\n' % re.escape(VALUE_EN), core) is not None,
     'core en_gb has #63925')
helpen = re.search(r'\nmsgctxt "#59849"\nmsgid "([^"]+)"', core)
need(helpen is not None and "'%s'" % VALUE_EN in helpen.group(1) and 'DisplayPort to HDMI converter' in helpen.group(1),
     'the help (#59849) names value 2 as labelled and says what it is for')
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    po = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
    e = re.search(r'\(core #63925\)\nmsgctxt "#57866"\nmsgid "%s"\nmsgstr "([^"]*)"' % re.escape(VALUE_EN), po)
    need(e is not None and e.group(1) == ('' if lang == 'en_gb' else VALUE_ES),
         'Estuary %s has #57866%s' % (lang, '' if lang == 'en_gb' else ', translated'))
    h = re.search(r'\nmsgctxt "#51981"\nmsgid "([^"]+)"\nmsgstr "([^"]*)"', po)
    need(h is not None and helpen is not None and h.group(1) == helpen.group(1) and
         (lang == 'en_gb' or "'%s'" % VALUE_ES in h.group(2)),
         'Estuary %s: the help (#51981) is the core one%s' % (lang, '' if lang == 'en_gb' else ', translated with value 2'))

# ---- what the player information says of it
pd = read('xbmc/settings/PictureDefaults.h')
need('      {"videoscreen.hadeshdr420", ANY_HDR, 1, 54437, "8-bit RGB"},\n' in pd and
     pd.count('"videoscreen.hadeshdr420"') == 1,
     'only 8-bit RGB is a choice that changes the picture of an HDR video (value 2 carries more bits, as the default)')
need('settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADESHDR420) == 1 ? "setting"' in c,
     'HDR at 8 bits is "setting" for 8-bit RGB only')
need('       settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADESHDR420) == 1) ||\n' in c,
     'only 8-bit RGB steps the HDR10 tunnel aside')

print('DP420-SRC %s' % ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
