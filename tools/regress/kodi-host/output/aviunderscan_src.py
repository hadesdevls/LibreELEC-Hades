#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# aviunderscan_src.py <Kodi tree>: "Ask the TV to show the whole picture" (videoscreen.hadesaviunderscan,
# AviUnderscan.h) in the source, what aviunderscan_test.cpp cannot run: an expert setting, off by default, shown where
# nvidia-modeset has the parameter hades_avi_underscan, reset with the settings of Hades; the window system listens
# to it and marks it to be looked at, as it is at its start; PresentRender() looks at it after the other looks at the
# output, a moment after the first frame, writes the parameter from the setting through Decide(), and turns the
# output off and on only for Act::WRITE_AND_SET_AGAIN, only a confirmed OFF starts the echo window; the label and help in
# English, and in Estuary in English and in Spanish of Spain, Argentina and Mexico.
# Prints FAIL lines and AVIUNDERSCAN-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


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
    # the body of a function whose definition starts with head, to its first closing brace at the start of a line
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b + 1] if b > 0 else ''


G = 'xbmc/windowing/gbm/'
ID = 'videoscreen.hadesaviunderscan'

# ---- the setting (settings.xml)
sx = read('system/settings/settings.xml')
m = re.search(r'<setting id="' + re.escape(ID) + r'" type="boolean" label="63920" help="63921">(.*?)</setting>', sx,
              re.S)
s = m.group(1) if m else ''
need(bool(s), 'settings.xml: the setting, boolean, label 63920 and help 63921')
need('<dependency type="visible" on="property" name="supportsaviunderscan"/>' in s,
     'shown where the driver has the parameter (supportsaviunderscan)')
need('<level>3</level>' in s, 'at the expert level')
need('<default>false</default>' in s, 'off by default: the AVI InfoFrame of SDR and HDR as NVIDIA sends it today')
need('<condition>HAVE_GBM</condition>' in s and '<condition>HAS_GLES</condition>' in s, 'GBM with GLES only')
need('inline constexpr const char* SETTING = "' + ID + '";' in read(G + 'AviUnderscan.h'),
     'AviUnderscan.h names it')

# ---- shown where the driver has it
sc = read('xbmc/settings/SettingConditions.cpp')
need('m_complexConditions.try_emplace("supportsaviunderscan", SupportsAviUnderscan);' in sc and
     'return winSystem && winSystem->SupportsAviUnderscan();' in body(sc, 'bool SupportsAviUnderscan('),
     'the condition asks the window system')
need('virtual bool SupportsAviUnderscan() const { return false; }' in read('xbmc/windowing/WinSystem.h'),
     'no other window system offers it')
wg = read(G + 'WinSystemGbm.cpp')
need('return AVI_UNDERSCAN::Supported();' in body(wg, 'bool CWinSystemGbm::SupportsAviUnderscan() const'),
     'the GBM window system offers it where the parameter is writable')
av = read(G + 'AviUnderscan.h')
need('"/sys/module/nvidia_modeset/parameters/hades_avi_underscan"' in av and
     'return access(PARAMETER, W_OK) == 0;' in av, 'the parameter of nvidia-modeset, writable')

# ---- the reset of the settings of Hades
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = ds[ds.find('HADES_RESET[] = {'):ds.find('};', ds.find('HADES_RESET[] = {'))]
need('"' + ID + '",' in reset, 'reset with the settings of Hades (HADES_RESET)')

# ---- listened to, and looked at
ctor = body(wg, 'CWinSystemGbm::CWinSystemGbm()')
watched = re.search(r'SettingsContainer watched\{([^}]*)\};', ctor)
need(watched is not None and 'AVI_UNDERSCAN::SETTING' in watched.group(1) and 'RegisterCallback(this, watched);' in ctor,
     'the window system listens to the setting for its lifetime')
osc = body(wg, 'void CWinSystemGbm::OnSettingChanged(')
need(re.search(r'if \(setting && setting->GetId\(\) == AVI_UNDERSCAN::SETTING\)\n'
               r'  \{\n    m_aviUnderscanLook = true;\n    return;\n  \}', osc) is not None,
     'a change marks it to be looked at, nothing more on the thread of the change')
wh = read(G + 'WinSystemGbm.h')
need('std::atomic<bool> m_aviUnderscanLook{true};' in wh, 'looked at once at the start, the mark atomic')

gc = read(G + 'WinSystemGbmGLESContext.cpp')
pr = body(gc, 'void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)')
a = pr.find('  LookForDeepLock();\n')
b = pr.find('  LookForAviUnderscan();\n')
need(a >= 0 and b > a, 'PresentRender() looks at it after the other looks at the output')
lf = body(gc, 'void CWinSystemGbmGLESContext::LookForAviUnderscan()')
need(re.search(r'if \(!m_aviUnderscanSince\)\n  \{\n    m_aviUnderscanSince = now;\n    return;\n  \}\n'
               r'  if \(now - \*m_aviUnderscanSince < std::chrono::milliseconds\(AVI_UNDERSCAN::LOOK_AFTER_MS\)\)\n'
               r'    return;\n', lf) is not None,
     'a moment after the first frame (LOOK_AFTER_MS)')
need('const bool wanted = settings->GetBool(AVI_UNDERSCAN::SETTING);' in lf and
     'AVI_UNDERSCAN::Decide(parameter, wanted, outputOn, hdmi, dolbyVision);' in lf,
     'the decision from the parameter, the setting, the output, HDMI and Dolby Vision')
need('dolbyVision = m_outputHandover.HoldsOutput() || m_dvMenus;' in lf,
     'Dolby Vision: native output or the menus in Dolby Vision')
need('NVIDIA_DUAL_MODE::DrivenAsHdmi(' in lf, 'HDMI: an HDMI connector or a dual-mode DisplayPort one')
w = lf.find('if (!AVI_UNDERSCAN::Write(wanted))')
n = lf.find('if (act == AVI_UNDERSCAN::Act::NOTHING)')
wr = lf.find('if (act == AVI_UNDERSCAN::Act::WRITE)\n')
need(n >= 0 and w > n and wr > w, 'nothing written where the decision is nothing; written before anything else')
tail = lf[wr:]
ret = tail.find('    return;\n  }\n')
# (3.1) the off and on itself is one function for all that ask for it
again = body(gc, 'void CWinSystemGbmGLESContext::SetOutputUpAgain(')
echo = again.find('  RelinkOffResult(off);\n')
confirmed = again.find('drm->GetCrtc()->ReadPropertyValue("ACTIVE") == 0;')
hide = again.find('  Hide();\n')
show = again.find('  Show(true);\n')
need(0 <= ret < tail.find('  SetOutputUpAgain(') and 0 <= hide < confirmed < echo < show and
     'm_relinkDone' not in tail + again,
     'the output turned off and on only after Act::WRITE returned, only a confirmed OFF starts the echo window')
need(lf.count('SetOutputUpAgain(') == 1 and 'Hide();' not in lf and 'Show(true);' not in lf and
     again.count('Hide();') == 1 and again.count('Show(true);') == 1, 'the output turned off and on once')

# ---- the strings
core = read('addons/resource.language.en_gb/resources/strings.po')


def msg(po, num):
    mm = re.search(r'msgctxt "#' + str(num) + r'"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"\n\n', po)
    return (mm.group(1), mm.group(2)) if mm else (None, None)


label = msg(core, 63920)[0]
helps = msg(core, 63921)[0]
need(bool(label) and bool(helps), 'the label and help in English (core #63920, #63921)')
need(bool(helps) and 'Off by default' in helps and 'goes black for a moment' in helps,
     'the help says it is off by default and that the screen goes black for a moment')
need('if (labelId == 63920 || labelId == 63921)\n    return CGUIUtils::GetHadesString(labelId, 57861 + (labelId - 63920));'
     in read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp'), 'the settings window takes them from Estuary')
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    po = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
    l1, t1 = msg(po, 57861)
    l2, t2 = msg(po, 57862)
    need(l1 == label and l2 == helps, 'Estuary %s: the English of #57861 and #57862 is that of the core' % lang)
    if lang != 'en_gb':
        need(bool(t1) and bool(t2), 'Estuary %s: translated' % lang)

print('AVIUNDERSCAN-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
