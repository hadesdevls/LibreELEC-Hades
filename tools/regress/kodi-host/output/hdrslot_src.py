#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# hdrslot_src.py <Kodi tree> <LibreELEC tree>: "Stop HDR from coming and going with sound (Intel)"
# (videoscreen.hadeshdrslot, HdrSlot.h) in the source, what hdrslot_test.cpp cannot run: a setting of five values, 0 by
# default, shown where the driver has the choice and the display takes HDR, kept for each display and reset with the
# settings of Hades; the window system marks it to be looked at and goes on to note it for the display; PresentRender()
# looks at it, writes the parameter from Decide(), waits only before it sets the output again, and sets it again only for
# Act::WRITE_AND_SET_AGAIN; the output turned off and on in one place for all that ask for it (SetOutputUpAgain()), only a
# confirmed OFF starting the echo window; its texts in English; and that the values are those of the parameter of the driver
# (intel_hdmi_gmp_hdr.h, in the patch of the kernel).
# Prints FAIL lines and HDRSLOT-SRC PASSED or FAILED (n) last.
import glob
import os
import re
import sys

K, L = sys.argv[1:3]
G = 'xbmc/windowing/gbm/'
ID = 'videoscreen.hadeshdrslot'
fails = []


def need(cond, text):
    print(('ok   ' if cond else 'FAIL: ') + text)
    if not cond:
        fails.append(text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, head):
    a = text.find(head)
    b = text.find('\n}\n', a)
    return text[a:b + 1] if 0 <= a < b else ''


def ordered(text, *parts):
    at = 0
    for part in parts:
        at = text.find(part, at)
        if at < 0:
            return False
        at += len(part)
    return True


# ---- the setting
m = re.search(r'<setting id="' + re.escape(ID) + r'" type="integer" label="67565" help="67566">(.*?)</setting>',
              read('system/settings/settings.xml'), re.S)
s = m.group(1) if m else ''
need(bool(s), 'settings.xml: the setting, a number, label 67565 and help 67566')
need('<default>0</default>' in s, 'as the driver does it by default')
need(re.search(r'<dependency type="visible">\s*<and>\s*<condition on="property" name="supportshdrslot"/>\s*'
               r'<condition on="property" name="ishdrdisplay"/>\s*</and>\s*</dependency>', s) is not None,
     'shown where the driver has the choice and the display takes HDR')
need(re.findall(r'<option label="(\d+)">(\d)</option>', s) ==
     [('571', '0'), ('67567', '1'), ('67568', '2'), ('67569', '3'), ('66194', '4')], 'its five values, in order')
need('<condition>HAVE_GBM</condition>' in s and '<condition>HAS_GLES</condition>' in s, 'GBM with GLES only')
hs = read(G + 'HdrSlot.h')
need('inline constexpr const char* SETTING = "' + ID + '";' in hs, 'HdrSlot.h names it')
need('{"' + ID + '", true},' in read(G + 'DisplayValues.h'),
     'kept for each display, and at nothing for one not seen before (DisplayValues.h)')
ds = read('xbmc/settings/DisplaySettings.cpp')
need('"' + ID + '",' in ds[ds.find('HADES_RESET[] = {'):ds.find('};', ds.find('HADES_RESET[] = {'))],
     'reset with the settings of Hades')
sc = read('xbmc/settings/SettingConditions.cpp')
need('m_complexConditions.try_emplace("supportshdrslot", SupportsHdrSlot);' in sc and
     'return winSystem && winSystem->SupportsHdrSlot();' in body(sc, 'bool SupportsHdrSlot(') and
     'virtual bool SupportsHdrSlot() const { return false; }' in read('xbmc/windowing/WinSystem.h'),
     'the condition asks the window system, and no other than GBM has it')
wg = read(G + 'WinSystemGbm.cpp')
need(ordered(body(wg, 'bool CWinSystemGbm::SupportsHdrSlot() const'),
             'HDR_SLOT::Offered(HDR_SLOT::Writable(HDR_SLOT::Parameter(m_rgbRangeDriver)),',
             'connector->GetType(), OffersBootOption("videoscreen.hadeshdrgmp"));'),
     'offered by the driver of the output, its connector and the choice of display version 9')

# ---- a change, and the look at it
osc = body(wg, 'void CWinSystemGbm::OnSettingChanged(')
need(ordered(osc, 'if (setting && setting->GetId() == HDR_SLOT::SETTING)\n    m_hdrSlotLook = true;\n  //',
             'DISPLAY_VALUES::EntryOf(setting->GetId())', 'NoteDisplayValue(setting);'),
     'a change marks it to be looked at and is noted for the display')
need('std::atomic<bool> m_hdrSlotLook{true};' in read(G + 'WinSystemGbm.h'), 'looked at once at the start')
gc = read(G + 'WinSystemGbmGLESContext.cpp')
need(ordered(body(gc, 'void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)'),
             '  LookForAviUnderscan();\n', '  LookForHdrSlot();\n'), 'PresentRender() looks at it')
look = body(gc, 'void CWinSystemGbmGLESContext::LookForHdrSlot()')
need(look.count('ReadPropertyValue("HDR_OUTPUT_METADATA").value_or(0) != 0') == 1 and
     ordered(look, 'const bool hdrOut = on && HDR_SLOT::IsHdmi(connector->GetType()) &&',
             'HDR_SLOT::Decide(HDR_SLOT::Read(parameter), wanted, hdrOut);'),
     'the decision from the parameter, the setting and whether HDR goes out over HDMI')
need(ordered(look, 'if (act == HDR_SLOT::Act::WRITE_AND_SET_AGAIN)\n  {', 'HDR_SLOT::LOOK_AFTER_MS))\n      return;\n  }',
             'm_hdrSlotSince.reset();\n  m_hdrSlotLook = false;', 'if (act == HDR_SLOT::Act::NOTHING)\n    return;',
             'if (!HDR_SLOT::Write(parameter, wanted))', 'return;\n  }',
             'if (act == HDR_SLOT::Act::WRITE_AND_SET_AGAIN)\n    SetOutputUpAgain('),
     'a wait only before the output is set again, then written, and only then set again where HDR goes out')
need(look.count('SetOutputUpAgain(') == 1 and 'Hide()' not in look, 'the output is set again once')

# ---- the output off and on, in one place
again = body(gc, 'void CWinSystemGbmGLESContext::SetOutputUpAgain(')
need(ordered(again, '  Hide();\n', '!drm->LastCommitRefused()', 'ReadPropertyValue("ACTIVE") == 0;',
             '  RelinkOffResult(off);\n  Show(true);\n', '  ResetOutputDepth();\n', 'if (!off)', 'LOGWARNING', 'return;',
             'LOGERROR', 'drm->AllowModeset();\n    OutputLeftOff();'),
     'off, confirmed, on, looked at again; a refusal said, and asked for again where it stays off')
need(gc.count('  SetOutputUpAgain("') == 4, 'for the depth, HDR of more than 8 bits, the AVI InfoFrame and this')

# ---- the texts
po = read('addons/resource.language.en_gb/resources/strings.po')


def msg(num):
    mm = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"' % num, po)
    return mm.group(1) if mm else ''


helps = msg(67566)
need(msg(67565).endswith('(Intel)') and [msg(n) for n in (67567, 67568, 67569, 66194)] ==
     ['Method 1', 'Method 2', 'Method 3', 'Method 4'],
     'the label says that it is of Intel, and the methods have a number')
need(all(w in helps for w in ('keeps switching between SDR and HDR', 'the picture is the same', '(method 4)',
                              'Try the methods one by one',
                              'goes black for a moment', 'It is saved for each display', 'The first option changes nothing')),
     'the help says for what, that the picture is the same, how to try, what is seen and how to go back')

# ---- the values are those of the driver
kernel = ''.join(open(p, encoding='utf-8', errors='replace').read() for p in sorted(
    glob.glob(os.path.join(L, 'projects/Generic/patches/linux/**/*.patch'), recursive=True))
    if 'hdmi_hdr_slot' in open(p, encoding='utf-8', errors='replace').read())
added = '\n'.join(line[1:] for line in kernel.split('\n') if line.startswith('+') and not line.startswith('+++'))
need('module_param(hdmi_hdr_slot, int, 0644);' in added, 'the driver has the parameter, which root can write')
need(re.findall(r'asked == (\d)\)\n\t\tdip = INTEL_HDMI_DRM_DIP_(\w+);', added) ==
     [('1', 'GMP'), ('2', 'SPD'), ('3', 'VENDOR'), ('4', 'REPEATED')] and
     [re.search(r'case %d:\n      return "([^"]*)"' % n, hs).group(1) for n in (1, 2, 3, 4)] ==
     ['that of the gamut metadata', 'that of the name of the source', "that of the vendor's packet, where it is free",
      'their own, and again those of the gamut metadata and of the name of the source'],
     'the slots of the driver are those that the log names')

print('HDRSLOT-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
