#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# extras_src.py <Kodi tree>: what a picture is given besides being drawn as it is (VideoRenderers/PictureExtras.h), in
# the source, what extras_test.cpp and extras_gl_test.cpp cannot run: decided once for each picture that goes to the
# window, before anything is drawn, and for none drawn elsewhere (a capture); nothing of it for native Dolby Vision nor
# for HDR over its transport, whose pictures the native bridge draws; with each of them off, none of its code is reached
# (the planes, the framebuffer and the quad of before); the bands only in an SDR picture, whole; the bridge given its
# sharpness, edges and bands before each of the pictures that it draws for this renderer, and only there; the picture
# drawn as it is where the copy that sharpens fails; what is taken back said in kodi.log and in the player information;
# the settings with their defaults, in the reset of the picture and in a profile, their help saying that native Dolby
# Vision is not changed, and every text in English and in the three Spanish ones.
# Prints FAIL lines and EXTRAS-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.etree.ElementTree as ET

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, head):
    a = text.find('\n' + head)
    b = text.find('\n}\n', a)
    return re.sub(r'\s*//[^\n]*', '', text[a:b]) if a >= 0 and b > 0 else ''


V = 'xbmc/cores/VideoPlayer/VideoRenderers/'
r, w = read(V + 'LinuxRendererGLES.cpp'), read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
b = read(V + 'DVBridgeGLES.cpp')

# ---- decided once a picture
up = body(r, 'void CLinuxRendererGLES::RenderUpdate(')
need(r.count('  ExtrasTake(index, ') == 1 and 0 < up.find('  ExtrasTake(index, ') < up.find('  LinkDitherTake();') and
     up.find('  ExtrasTake(index, ') < up.find('DrawFrame('), 'decided once for each picture, before it is drawn')
take = body(r, 'void CLinuxRendererGLES::ExtrasTake(')
need(re.search(r'if \(target != static_cast<GLint>\(KODI::RENDERING::OutputFramebuffer\(\)\)\)\s+return;', take) is not None,
     'a picture drawn elsewhere than into the window changes nothing')
frame = body(r, 'void CLinuxRendererGLES::DrawFrame(')
need(re.search(r'm_extrasIn = true;\s+#endif\s+const bool rendered = Render\(flags, index\);\s+#ifdef HAVE_DVBRIDGE\s+'
               r'm_extrasIn = false;', frame) is not None and r.count('m_extrasIn = true;') == 1,
     'and only a picture for the window is drawn with it')

# ---- never native Dolby Vision
need('const bool ours = !m_dvRequested && !m_dvConvert && !m_plainMap && (!m_upscaled || stretch != 1.0);' in take,
     'this renderer: the pictures that its own shaders draw')
need('facts.hdr = m_dvRequested || m_dvConvert || m_plainMap || m_passthroughHDR ||' in take, 'the bands: SDR alone')
need(re.search(r'const float strength =\s+m_dvRequested \? 0\.0f', take) is not None, 'the sharpness: none in native Dolby Vision')
users = [name for name in re.findall(r'\n\w[\w:<>\* ]*? CWinSystemGbmGLESContext::(\w+)\(', w)
         if '= BridgeExtras(' in body(w, next(l for l in w.split('\n') if 'CWinSystemGbmGLESContext::%s(' % name in l and
                                             l[:1].isalpha()))]
need(sorted(set(users)) == ['RenderDVConversion', 'RenderPlainMapping', 'RenderUpscaled'] and
     w.count('= BridgeExtras(') == 3, 'the bridge: the pictures that it draws for this renderer, never the native ones (%s)' %
     ' '.join(sorted(set(users))))
for name in sorted(set(users)):
    t = body(w, 'int CWinSystemGbmGLESContext::%s(' % name)
    need(0 < t.find('= BridgeExtras(') < t.find('SetConversionTarget('), name + ': told before its picture is prepared')
give = body(w, 'bool CWinSystemGbmGLESContext::BridgeExtras(')
need('SetSharpness(' in give and 'SetChromaEdges(' in give and
     len(re.findall(r'(?:->|\.)(?:SetSharpness|SetChromaEdges)\(', w)) == 2, 'and told nowhere else')

# ---- off, as before
draw = body(r, 'bool CLinuxRendererGLES::BandsDraw(')
need('if (!m_bandsOn || !m_extrasIn || m_currentField != FIELD_FULL)\n    return false;' in draw,
     'the bands: off, the planes of before; and never of a field')
need(re.search(r'if \(index != m_bandsIndex \|\| !m_extrasGl \|\|[^;]*\)\s+return;',
               body(r, 'void CLinuxRendererGLES::BindSmoothed(')) is not None, 'nothing else is bound where there are none')
need('if (!m_sharpTarget || !m_extrasIn)\n    return false;' in body(r, 'bool CLinuxRendererGLES::SharpBegin('),
     'the sharpness: off, the framebuffer of before')
need(r.count('  if (m_stretch != 1.0)\n') == 2 and len(re.findall(r'\n +DrawStretched\(', r)) == 2,
     'the stretch: off, the quad of before in the one pass and in the last of two')
need('double m_stretch = 1.0;' in read(V + 'LinuxRendererGLES.h'), '... which it is until a view mode asks for it')
copy = body(b, 'bool CDVBridgeGLES::CopyConversion(')
need(0 < copy.find('dvbridge_gl_copier_sharpen(m_copier, m_sharpness, ') < copy.find('dvbridge_gl_copy_moved(') <
     copy.find('dvbridge_gl_copier_sharpen(m_copier, 0.0f, nullptr);'),
     'the copier of the bridge sharpens this copy alone')

# ---- where the GPU fails or does not keep up
need(re.search(r'if \(sharpened && !SharpEnd\(\)\)\s+draw\(\);', body(r, 'bool CLinuxRendererGLES::Render(')) is not None,
     'a copy that fails: the picture drawn as it is')
need(re.search(r'm_chromaEdgesFailed = true;\s+m_chroma\.WantEdges\(false\);', r) is not None,
     'a chroma shader that is not made with its edges: made without them')
need('else if (method != 0 && m_bridgeExtras.Any() &&' in body(w, 'void CWinSystemGbmGLESContext::UpscaleStatsLog(') and
     body(w, 'void CWinSystemGbmGLESContext::UpscaleStatsLog(').find('m_bridgeExtras.Any()') <
     body(w, 'void CWinSystemGbmGLESContext::UpscaleStatsLog(').find('DisableUpscaler('), 'they go before the upscaler')

# ---- the bands only where the GPU is known to have the time for them (BandsTrial.h)
fit = body(r, 'KODI::PICTURE_EXTRAS::CBandsTrial::State CLinuxRendererGLES::BandsFit(')
need(re.search(r"if \(PE::Decide\(facts\) == PE::BandsWhy::USE\)\s+\{\s+const auto fits = BandsFit\(upscaled\);", take) is not None and
     take.find('BandsFit(') < take.find('m_bandsOn = bands;'), 'the bands: asked of the GPU before they are smoothed')
need('facts.trying = fits == PE::CBandsTrial::State::TRYING;' in take, '... and not smoothed until it is found')
need(re.search(r'if \(known \|\| m_extras\.HowMeasured\(\) != PE::CMeter::Measure::GPU_TIME\)\s+m_bandsTrial\.Known\('
               r'known\.value_or\(true\)\);\s+else\s+m_bandsTrial\.Start\(\);', fit) is not None,
     '... tried where it is not known and there is a timer')
beside = body(r, 'void CLinuxRendererGLES::BandsTry(')
need('m_bandsWhy != PE::BandsWhy::TRYING || !m_extrasIn' in beside and r.count('->Try(') == 1 and '->Try(' in beside,
     '... a strip only while it is tried, and in no capture')
drawn = body(r, 'bool CLinuxRendererGLES::Render(')
need(drawn.count('BandsTry(index);') == 2 and
     re.search(r'else\s+BandsTry\(index\);\s+AfterRenderHook\(index\);', drawn) is not None and
     drawn.rfind('ChromaTimerMark(false);') < drawn.rfind('BandsTry(index);') < drawn.rfind('AfterRenderHook(index);'),
     '... after the picture, whose time is not its own, and before its planes are given back')
need('m_bandsTrial.Now() == PE::CBandsTrial::State::FITS)\n      BandsRemember(false);' in take and
     'BandsRemember(fits, true);' in body(r, 'void CLinuxRendererGLES::BandsTried(') and
     re.search(r'after = fits \|\| !tried \? Memory::Put\(before, key, \*m_bandsCase, fits\)\s+: Memory::TooSlow\(before, key, '
               r'\*m_bandsCase\);', body(r, 'void CLinuxRendererGLES::BandsRemember(')) is not None,
     '... kept what a trial found, either way (issue 103), and that it was taken back')
need(re.search(r'if \(facts\.setting == 0 && [^{]*GetInt\(CSettings::SETTING_VIDEOSCREEN_HADESDEBAND\) == 0\)\s+\{[^}]*Forget\(', take)
     is not None, '... and forgotten when it is turned off')
need('m_bandsCase.reset();' in body(r, 'bool CLinuxRendererGLES::Configure('), '... looked up again with each video')

# ---- the clock of the GPU goes before any of it (GPUPOWER::CGPUPowerProfile::Waits(): amdgpu alone)
conf = body(r, 'bool CLinuxRendererGLES::Configure(')
need(0 < conf.find('m_chroma.AskBefore(window->ClockBefore(From::CHROMA));') < conf.find('m_chroma.Start(') and
     0 < conf.find('m_extras.AskBefore(window->ClockBefore(From::EXTRAS));') < conf.find('m_extras.Start('),
     'the clock before the chroma, the bands, the sharpness and the colour that this renderer draws')
need(re.search(r'm_bridgeExtras\.AskBefore\(ClockBefore\(GPUPOWER::PaceReport::From::EXTRAS\)\);\s+m_bridgeExtras\.Start\(',
               body(w, 'void CWinSystemGbmGLESContext::PictureExtrasStart(')) is not None, '... and that the bridge draws')
times = body(w, 'void CWinSystemGbmGLESContext::DVGpuTimerCollect(')
need(times.count('timer.paced ? timer.pace : DVStepPace(), hold);') == 2 and
     'const bool hold = m_gpuPower && m_gpuPower->MayHelp();' in times and
     'GpuPowerGuiPace(GPUPOWER::PaceReport::From::GUI_LEVEL, step);' in times and
     'GpuPowerGuiPace(GPUPOWER::PaceReport::From::GUI, step);' in times,
     '... and before the levels of the frames with GUI elements')
guard = body(w, 'void CWinSystemGbmGLESContext::Hdr10TunnelGuardFrame(')
need(0 < guard.find('m_hdr10TunnelGuard.Hold(m_gpuPower->MayHelp())') < guard.find('if (holds)\n      return;') <
     guard.find('m_hdr10TunnelSlowTold = true;'), '... and before HDR over the tunnel is given up')
info = body(w, 'std::string CWinSystemGbmGLESContext::PictureExtrasInfo(') or w[w.find('PictureExtrasInfo('):][:4000]
need(all('hades.video.' + n in w for n in ('bands', 'edges', 'sharpness', 'stretch')), 'the player information says them')
need('info.stretched = ours && stretch != 1.0;' in take, '... and the stretch only of a picture that has it')

# ---- (3.0) the colour that the user gave the film: the last to go, and never the display's own adjustment
plainmap = body(w, 'int CWinSystemGbmGLESContext::RenderPlainMapping(')
need('BridgeExtras(false, levels && m_stereoLevel > 0, ConversionPrimaries(), !levels);' in plainmap and
     'const bool levels = ladder != 1u && m_convStep.Measuring(true);' in plainmap and
     'if (adapted || upscaling || extras)' in plainmap,
     'the colour is not timed where HDR10 is mapped (3.1.1: but where the picture has a fidelity of its own to lower)')
need(re.search(r'BT709,\s+true\);', body(w, 'int CWinSystemGbmGLESContext::RenderUpscaled(')) is not None,
     'the colour is not timed where the upscaler draws')
need('colour && HandColour() && !m_bridgeExtras.Out(Extra::COLOUR)' in give and
     'm_upscaleMethod.load(std::memory_order_relaxed) == 0' in give, 'the upscaler does not go before the colour')
need('ours && window && window->HandColour() && !m_extras.Out(PE::Extra::COLOUR)' in take,
     "the colour is not timed in this renderer's own pictures")
for text in (r, w):
    need(re.search(r'== KODI::PICTURE_EXTRAS::Extra::COLOUR\)\s+(?:if \(auto\* window [^;]*\)\s+window->)?HandColourTooSlow\(\);', text)
         is not None, 'the colour is told to be taken back, and is not')
lut = body(w, 'const dvbridge_lut_chain* CWinSystemGbmGLESContext::LutFor(')
need(re.search(r'\|\| m_handColourOut\)\s+colour = \{\};', lut) is not None and lut.count('m_handColourOut') == 1,
     'what does not keep up is not the colour alone')
need('if (m_handColourOut.exchange(false))' in body(w, 'void CWinSystemGbmGLESContext::PictureExtrasStart('),
     'the next video does not have its colour again')

# ---- the settings
tree = ET.parse(os.path.join(K, 'system/settings/settings.xml'))
found = {s.get('id'): s for s in tree.iter('setting')}
for id_, default, level in (('videoscreen.hadesdeband', '1', '2'), ('videoscreen.hadeschromaedges', 'true', '3'),
                            ('videoscreen.hadessharpness', '0', '4')):
    s = found.get(id_)
    need(s is not None and s.findtext('default') == default and s.findtext('level') == level,
         '%s: default %s, level %s' % (id_, default, level))
    need('"%s"' % id_ in read('xbmc/settings/DisplaySettings.cpp'), id_ + ' is in the reset of the picture')
    need('"%s"' % id_ in read('xbmc/settings/HadesProfiles.h'), id_ + ' is a setting of a profile')
need('"videoplayer.stretch43"' in read('xbmc/settings/HadesProfiles.h') and
     'PROFILES::Override(CSettings::SETTING_VIDEOPLAYER_STRETCH43' in body(r, 'int CLinuxRendererGLES::Stretch43()'),
     'and how a 4:3 video fills the screen, read through the profile')
hidden = found.get('videoscreen.hadesbandsfit')
need(hidden is not None and hidden.findtext('visible') == 'false' and not hidden.findtext('default'),
     'what was found with each GPU is kept, and is not shown')
dialog = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
need('0.0f, 0.02f, 1.0f, 66524, usePopup' in dialog, 'the sharpness of a video goes from none to 1')


def texts(path):
    return {int(n): (i, s) for n, i, s in re.findall(r'msgctxt "#(\d+)"\nmsgid "(.*)"\nmsgstr "(.*)"\n', read(path))}


english = texts('addons/resource.language.en_gb/resources/strings.po')
mine = [n for n in english if 66520 <= n <= 66541]  # (those after them are of the headphones)
need(mine == list(range(66520, 66542)), 'the texts are numbers 66520 to 66541')
for lang in ('es_es', 'es_ar', 'es_mx'):
    t = texts('system/language-overlay/resource.language.%s/strings.po' % lang)
    need(all(n in t and t[n][1] and t[n][0] == english[n][0] for n in mine), lang + ' has them all')
for n in (66521, 66523, 66525, 66526):
    need('Dolby Vision' in english.get(n, ('',))[0], 'the help #%d says what it does with Dolby Vision' % n)
used = r + w + dialog + read('system/settings/settings.xml') + read('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml') + \
    read('addons/skin.estuary/xml/Variables.xml') + read('xbmc/settings/HadesProfilesKodi.cpp')
need(all(str(n) in used for n in mine), 'and each one is used (not: %s)' % ' '.join(str(n) for n in mine if str(n) not in used))
print('EXTRAS-SRC %s' % ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
