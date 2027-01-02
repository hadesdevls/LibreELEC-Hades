#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# hdr10menus_src.py <Kodi tree>: "HDR10 for the menus" (videoscreen.hadeshdr10menus, Hdr10Menus.h) in the source, what
# hdr10menus_test.cpp cannot run: a setting off by default, under "Use HDR display capabilities", shown where the
# display takes HDR (or in expert mode), greyed out while Kodi's HDR output is off, reset with the settings of Hades;
# looked at with each frame after Dolby Vision for the menus, which comes first (it tells whether it gives way,
# CHdr10Menus::GivesWay(), and ends them where it can go out); their composite kept against everything but their end
# and the renderer that gives the output back; a video's output that takes it from them or ends them where it is set
# up (SetVideoOutput(), SetColorimetry(), SetHDR()); their picture told to the display without "Play HDR videos as
# SDR" of the video before (HdrSentAsSdr()), with their static metadata in the units that SetHDR() reads; what Dolby
# Vision for the menus counts as busy unchanged but for them; a look at the modes that is due before they start; their
# end where the display sleeps, the system wakes, the window system ends or Kodi moves to another output; the question
# to keep them; the label, help and question in English, and in Estuary in English and in Spanish of Spain, Argentina
# and Mexico.
# Prints FAIL lines and HDR10MENUS-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []
G = 'xbmc/windowing/gbm/'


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


def before(text, first, second):
    a = text.find(first)
    b = text.find(second)
    return a >= 0 and b >= 0 and a < b


# ---- the setting
xml = read('system/settings/settings.xml')
m = re.search(r'\n( *)<setting id="videoscreen\.hadeshdr10menus"(.*?)\n\1</setting>', xml, re.S)
entry = m.group(0) if m else ''
need(entry != '', 'settings.xml has videoscreen.hadeshdr10menus')
need('parent="winsystem.ishdrdisplay" type="boolean" label="63922" help="63923"' in entry,
     'a boolean under "Use HDR display capabilities", label 63922 and help 63923')
need('<default>false</default>' in entry, 'off by default')
need('<level>2</level>' in entry, 'at the advanced level, as the other settings of HDR')
need(re.search(r'<dependency type="visible">\s*<or>\s*<condition on="property" name="ishdrdisplay" />\s*'
               r'<condition on="property" name="hadesexpertlevel" />\s*</or>\s*</dependency>', entry) is not None,
     'shown where the display takes HDR, or in expert mode')
need('<dependency type="enable" setting="winsystem.ishdrdisplay">true</dependency>' in entry,
     "greyed out while Kodi's HDR output is off")
need('<condition>HAVE_GBM</condition>' in entry and '<condition>HAS_GLES</condition>' in entry,
     'only with GBM and OpenGL ES')
a = xml.find('<setting id="videoscreen.hadeshdrassdr"')
b = xml.find('<setting id="videoscreen.hadeshdr10menus"')
need(a >= 0 and b > a and '</group>' not in xml[a:b], 'in the group of HDR, after "Play HDR videos as SDR"')

ds = read('xbmc/settings/DisplaySettings.cpp')
r = ds.find('constexpr std::string_view HADES_RESET[] = {')
reset = ds[r:ds.find('};', r)] if r >= 0 else ''
need('"videoscreen.hadeshdr10menus",' in reset, 'reset with the settings of Hades (HADES_RESET)')

base = read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')
need('  if (labelId == 63922 || labelId == 63923)\n'
     '    return CGUIUtils::GetHadesString(labelId, 57863 + (labelId - 63922));\n' in base,
     'the label and help shown from Estuary in Spanish (63922-63923 -> 57863-57864)')

# ---- the strings
core = read('addons/resource.language.en_gb/resources/strings.po')
for n in (63922, 63923, 63924):
    need(re.search(r'\nmsgctxt "#%d"\nmsgid "[^"]+' % n, core) is not None, 'core en_gb has #%d' % n)
need(re.search(r'msgctxt "#63924"\nmsgid "[^"]*\{0\} seconds', core) is not None,
     'the question says the seconds it waits ({0})')
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    po = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
    for n in (57863, 57864, 57865):
        e = re.search(r'\nmsgctxt "#%d"\nmsgid "([^"]+)"\nmsgstr "([^"]*)"' % n, po)
        ok = e is not None and (lang == 'en_gb' or e.group(2) != '')
        need(ok, 'Estuary %s has #%d%s' % (lang, n, '' if lang == 'en_gb' else ', translated'))
    if lang != 'en_gb':
        e = re.search(r'\nmsgctxt "#57865"\nmsgid "[^"]+"\nmsgstr "([^"]*)"', po)
        need(e is not None and '{0}' in e.group(1), 'Estuary %s: the question keeps {0}' % lang)

# ---- the window system
cm = read(G + 'CMakeLists.txt')
need('Hdr10Menus.h' in cm, 'Hdr10Menus.h is listed in CMakeLists.txt')

h = read(G + 'WinSystemGbmGLESContext.h')
need('    return !m_hdr10MenusSignalling && HdrAsSdr(picture);\n' in h,
     'their picture is never sent as SDR by the setting read for the video before (HdrSentAsSdr())')
need('#include "Hdr10Menus.h"' in h, 'the context includes Hdr10Menus.h')
need('  void Hdr10MenusLeave(const char* why) override;\n' in h, 'the context ends them for a move (Hdr10MenusLeave)')

c = read(G + 'WinSystemGbmGLESContext.cpp')
bgc = body(c, 'bool CWinSystemGbmGLESContext::BeginGuiComposite(bool guiWillRender)')
need(before(bgc, '  DVMenusUpdate();\n', '  Hdr10MenusUpdate();\n') and
     before(bgc, '  Hdr10MenusUpdate();\n', '  if (!m_guiCompositing)\n'),
     'each frame: Dolby Vision for the menus first, then HDR10, before the composite is asked for')

sgc = body(c, 'bool CWinSystemGbmGLESContext::SetGuiCompositing(int colorTransfer)')
need(before(sgc, '  if (colorTransfer == 0 && (m_hdr10Menus || Hdr10MenusAfterVideo()))\n    return m_guiCompositing;\n',
            '  m_guiCompositing = (colorTransfer != 0);\n'),
     'their composite is not turned off by anything but their end, or kept for the renderer that gives it back')

svo = body(c, 'bool CWinSystemGbmGLESContext::SetVideoOutput(const VideoPicture* picture)')
need('  if (picture)\n    Hdr10MenusVideoStarts(*picture);\n' in svo,
     "a video's output: it takes the output from them, or ends them, before it is set up")

pr = body(c, 'void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)')
need('  Hdr10MenusPresented(rendered);\n' in pr, 'a frame of theirs presented is noted (for the question)')

dvs = body(c, 'CDVMenus::State CWinSystemGbmGLESContext::DVMenusState(bool forStart, bool forSdr)')
need('  if (!forSdr)\n'
     '    s.busy = (hdr10Menus ? m_modeHold.Holding() != CModeChangeHold::Kind::NONE || NativeDVOutputInUse()\n'
     '                         : CWinSystemGbm::OutputMoveBlocked()) ||\n'
     '             m_dvEndDeferred || m_dvMovePending || m_dvHandOver || m_dvStartWaits || m_flipOutputOff ||\n'
     '             (m_guiCompositing && !hdr10Menus) || DisplaySwitching();\n' in dvs,
     'Dolby Vision for the menus counts as busy what it did, but their HDR signalling and composite')
need(dvs.count('s.busy = ') == 3 and dvs.count('    s.busy = OutputCarriesHdr() || ') == 2,
     'an SDR video in Dolby Vision by itself waits for their HDR signalling to be off the output')

dvu = body(c, 'void CWinSystemGbmGLESContext::DVMenusUpdate()')
need('    m_dvMenusLetHdr10 = true;\n    return;\n' in dvu, 'Dolby Vision for the menus turned off gives way')
need(before(dvu, '  if (const auto way = CHdr10Menus::GivesWay(why, m_dvMenusPolicy.Failures()))\n'
                 '    m_dvMenusLetHdr10 = *way;\n',
            '  if (why == CDVMenus::Why::NONE && m_hdr10Menus)\n  {\n'
            '    Hdr10MenusEnd("the menus can go out in Dolby Vision, which comes first", false);\n    return;\n  }\n'),
     'it tells whether it gives way, and ends them where it can go out')

stop = body(c, 'void CWinSystemGbmGLESContext::DVMenusStop(const char* why)')
need('  Hdr10MenusEnd(why, false);\n' in stop, 'they end where the display sleeps and the system wakes (DVMenusStop())')
leave = body(c, 'void CWinSystemGbmGLESContext::Hdr10MenusLeave(const char* why)')
need('  Hdr10MenusEnd(why, false);\n' in leave, 'they end for a move to another output (Hdr10MenusLeave())')
dws = [body(c[i:], 'bool CWinSystemGbmGLESContext::DestroyWindowSystem()')
       for i in [mm.start() for mm in re.finditer(r'bool CWinSystemGbmGLESContext::DestroyWindowSystem\(\)', c)]]
need(any(d.startswith('bool CWinSystemGbmGLESContext::DestroyWindowSystem()\n{\n'
                      '  EndSecondScreen();\n'
                      '  // Hades: the menus in HDR10 end with the window system (CHdr10Menus)\n'
                      '  Hdr10MenusEnd("Kodi\'s window system ends", false);\n') for d in dws),
     'they end first where the window system ends, once the second screen has let go of its own')

st = body(c, 'CHdr10Menus::State CWinSystemGbmGLESContext::Hdr10MenusState(bool forStart)')
need('  s.dolbyVision = m_dvMenus || !m_dvMenusLetHdr10;\n' in st,
     'Dolby Vision for the menus comes first: it holds the output, or does not give way')
need('  s.asSdr = Hdr10MenusAsSdrSetting();\n' in st, '"Play HDR videos as SDR" as it is now')
need('m_dvRendererNative || g_modeChangeOutput != 0;\n' in st,
     'a video counts from its renderer and its change of mode on')
need('  s.busy = OutputMoveBlocked() || m_outputHandover.HoldsOutput() || m_dvMenus || ModesLookDue() ||\n'
     '           DisplaySwitching();\n' in st,
     'what a video left, native output, and a look at the modes that is due keep them from starting')
need('  s.display = Hdr10MenusDisplay();\n' in st, 'the display is asked')
disp = body(c, 'bool CWinSystemGbmGLESContext::Hdr10MenusDisplay()')
need('  return IsHDRDisplay() && info && info->SupportsEOTF(KODI::UTILS::Eotf::PQ);\n' in disp,
     'only where the display declares HDR10: static metadata and PQ, with HDR_OUTPUT_METADATA')

upd = body(c, 'void CWinSystemGbmGLESContext::Hdr10MenusUpdate()')
need('  Hdr10MenusKeepStep();\n' in upd, 'the question to keep them is looked at with each frame')
need('    const auto why = CHdr10Menus::Stays(Hdr10MenusState(false), hotplugs != m_hdr10MenusHotplugs,\n' in upd,
     'while they go out, what ends them is asked (CHdr10Menus::Stays())')
need('  const auto why = CHdr10Menus::Start(Hdr10MenusState(true), m_hdr10MenusPolicy.Waiting(nowMs));\n' in upd,
     'while they are off, whether they start (CHdr10Menus::Start())')
need(before(upd, '  if (!Hdr10MenusSetting())\n', '  const auto why = CHdr10Menus::Start('),
     'nothing is asked while the setting is off, the default')

sig = body(c, 'bool CWinSystemGbmGLESContext::Hdr10MenusSignal()')
need('  m_hdr10MenusSignalling = true;\n  const bool sent = CWinSystemGbm::SetHDR(&picture);\n'
     '  m_hdr10MenusSignalling = false;\n' in sig, 'their HDR signalling set with the flag of their picture')
pic = body(c, 'void Hdr10PictureOf(VideoPicture& picture, const CHdr10Menus::Metadata& m, int width, int height)')
need('Hdr10PictureOf(picture, CHdr10Menus::MetadataOf(whitePercent), width, height);' in
     body(c, 'void Hdr10MenusPicture(VideoPicture& picture, int whitePercent, int width, int height)'),
     'their picture is that of the white of the GUI')
need('av_make_q(m.primaries[i][0], 50000)' in pic and 'av_make_q(m.whitePoint[1], 50000)' in pic and
     'av_make_q(m.maxLuminance, 1)' in pic and 'av_make_q(m.minLuminance, 10000)' in pic,
     'their metadata in the units that SetHDR() reads (x / 50000, cd/m2, 0.0001 cd/m2)')
need('  picture.color_transfer = AVCOL_TRC_SMPTE2084;\n' in pic and '  picture.color_primaries = AVCOL_PRI_BT2020;\n'
     in pic and '  picture.hasDisplayMetadata = true;\n' in pic and '  picture.hasLightMetadata = true;\n' in pic,
     'PQ in BT.2020, with mastering display and content light metadata')
beg = body(c, 'bool CWinSystemGbmGLESContext::Hdr10MenusBegin()')
need(before(beg, '  if (!Hdr10MenusSignal())\n', '  if (!SetGuiCompositing(AVCOL_TRC_SMPTE2084))\n'),
     'they start with their HDR signalling, then the composite into PQ')
need(beg.count('    CWinSystemGbm::SetHDR(nullptr);\n    CWinSystemGbm::SetColorimetry(nullptr);\n') == 2,
     'a start that fails leaves nothing of theirs on the output')
end = body(c, 'void CWinSystemGbmGLESContext::Hdr10MenusEnd(const char* why, bool failed)')
need(before(end, '  m_hdr10Menus = false;\n', '  SetGuiCompositing(0);\n') and
     before(end, '  SetGuiCompositing(0);\n', '  CWinSystemGbm::SetHDR(nullptr);\n') and
     '  CWinSystemGbm::SetColorimetry(nullptr);\n' in end,
     'their end: the composite, the HDR signalling and the colorimetry of the interface')
# (their start and their end, and the end of Dolby Vision: a screen that shows nothing yet needs a frame of the
# interface also where nothing in it changes)
ASKS = '  if (auto* gui = CServiceBroker::GetGUI())\n    gui->GetWindowManager().MarkDirty();\n'
need(ASKS in beg and before(end, '  CWinSystemGbm::SetColorimetry(nullptr);\n', ASKS),
     'the whole interface is asked for as they start and as they end')
dvend = body(c, 'bool CWinSystemGbmGLESContext::EndDVBridge(bool tellModeset, bool withMode)')
need(before(dvend, '  SetGuiCompositing(0);\n', ASKS) and
     '  if (!EndDVBridge())\n' in body(c, 'void CWinSystemGbmGLESContext::DVMenusEnd(const char* why, bool failed)'),
     'the whole interface is asked for where Dolby Vision ends, for the menus too')

shdr = body(c, 'bool CWinSystemGbmGLESContext::SetHDR(const VideoPicture* videoPicture)')
need('    if (std::exchange(m_hdr10MenusBackPending, false))\n' in shdr and
     '      Hdr10MenusEnd("the display could not be told their HDR10 metadata at the end of the video", true);\n'
     in shdr, 'the output given back at the end of an HDR10 video, or they end as failed')
need('      Hdr10MenusEnd("the HDR signalling of the output is taken away (another display, or another output)", '
     'false);\n' in shdr, 'anything else that takes the HDR signalling away ends them')
need('    Hdr10MenusVideoStarts(*videoPicture);\n' in shdr, "the D2P renderer's video takes the output or ends them")
need('      hdr10 && !m_dvRendererNative && !KODI::UTILS::STEREO3D::IsStereo(videoPicture->stereoMode);\n' in shdr,
     'no output given back after HDR over the tunnel or a 3D video')
scol = body(c, 'void CWinSystemGbmGLESContext::SetColorimetry(const VideoPicture* videoPicture)')
need('    if (std::exchange(m_hdr10MenusBackColour, false) && m_hdr10Menus)\n      return;\n' in scol,
     'their colorimetry stays where they took the output back')
need('      Hdr10MenusEnd("the colorimetry of the output is set again (another display, or another output)", '
     'false);\n' in scol, 'anything else that sets the colorimetry again ends them')

vs = body(c, 'void CWinSystemGbmGLESContext::Hdr10MenusVideoStarts(const VideoPicture& picture)')
need('  if (CHdr10Menus::VideoTakes(pq, asSdr, m_dvRendererNative, stereo))\n' in vs,
     'which video takes the output is CHdr10Menus::VideoTakes()')
aft = body(c, 'bool CWinSystemGbmGLESContext::Hdr10MenusAfterVideo()')
need('  a.native = m_outputHandover.HoldsOutput();\n' in aft and
     '  a.hotplug = DVMenusHotplugs() != m_hdr10MenusVideoHotplugs;\n' in aft and
     '  if (!CHdr10Menus::AfterVideo(a, m_hdr10MenusPolicy.Waiting(nowMs)))\n' in aft,
     'whether the output is given back is CHdr10Menus::AfterVideo(), with native output and hot-plug events')

ask = body(c, 'void CWinSystemGbmGLESContext::Hdr10MenusAskKeep()')
need('  const bool yes = answer == HELPERS::DialogResponse::CHOICE_YES;\n' in ask and
     '    settings->SetBool(CHdr10Menus::SETTING, false);\n' in ask,
     'only a Yes keeps them: anything else turns the setting off')
need('CGUIUtils::GetHadesString(63922, 57863)' in ask and 'CGUIUtils::GetHadesString(63924, 57865)' in ask,
     'the question with the label and its own text, in Spanish from Estuary')
need('CDVMenusKeep::ASK_SECONDS * 1000' in ask, 'the question waits ASK_SECONDS')

g = read(G + 'WinSystemGbm.cpp')
need('  return (m_displayWatch && m_displayWatch->Hotplugs() != m_modesHotplugs) || GoneLookDue();\n'
     in body(g, 'bool CWinSystemGbm::ModesLookDue() const'), 'a look at the modes is due as LookAtModes() finds it')
need('    Hdr10MenusLeave("Kodi moves to another output");\n'
     in body(g, 'bool CWinSystemGbm::OutputMoveBlockedForMove()'), 'a move to another output ends them first')
need('  if (playing || OutputMoveBlockedForMove())\n    return refuse(playing);\n' in g,
     'the Monitor setting moves Kodi while they go out')
need('  else if (OutputMoveBlockedForMove())\n    why = "the output carries more than the interface";\n' in g,
     'the display watch moves Kodi while they go out')
gh = read(G + 'WinSystemGbm.h')
need('  virtual void Hdr10MenusLeave(const char* why) {}\n' in gh and '  bool ModesLookDue() const;\n' in gh,
     'the window system declares Hdr10MenusLeave() and ModesLookDue()')

print('HDR10MENUS-SRC ' + ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
