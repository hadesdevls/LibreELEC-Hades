#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# upscaler_src.py <Kodi tree>: the rules of the upscalers of 2.0 in the source, what upscaler_choice_test.cpp cannot
# run: the renderer and the player information read the setting for videos above 30 frames per second and give the
# choice the rate (the renderer: the one of the render manager, or the one of Configure() until it gives one, as
# UpscaleSettings() and UpscaleFps() give them, also to a change of the settings while it plays; the
# player information and the browser: a snapshot of that same rate and picture). The player information edits
# the setting that decides, and a change of category refreshes an open browser page. The player
# reads the folder of animation when a file opens and takes a video in it as animation, also with no genre; both
# settings are in the settings, at the expert level, in the list of the reset that puts them back to their defaults;
# (2.0) the size the choice takes is the largest drawn lately (CDrawnSize), a picture still interlaced is not upscaled,
# and an interlaced video of 25 or 29.97 frames counts as 50 or 59.94 whatever its deinterlacing (at half rate it takes
# the setting above 30 fps: no picture is lost, and only where that setting is not the same as the others); (2.0)
# ACNet f8b8, an upscaler for animation: its file, its condition, its value and its file in the bridge, offered for
# animation alone and not for Dolby Vision, its names and the help, and the defaults of the four settings.
# Prints FAIL lines and UPSCALER-SRC PASSED or FAILED (n) last.
import hashlib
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
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


lr = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
um = body(lr, 'int CLinuxRendererGLES::UpscaleMethod(')
us = body(lr, 'KODI::UPSCALER::Settings CLinuxRendererGLES::UpscaleSettings(')
uf = body(lr, 'float CLinuxRendererGLES::UpscaleFps(')
BY = r'SettingsBy\(\s*\[&\]\(const char\* (\w+)\)\s*\{\s*const auto profile = KODI::SETTINGS::PROFILES::Override\(\1, %s\);' \
     r'\s*return profile \? \*profile : settings->GetInt\(\1\);\s*\}\);'
need(re.search(BY % 'video', us) is not None and
     re.search(r'return m_fps > 0\.0f \? m_fps : m_upscaleConfigFps\.load\(', uf) is not None and
     re.search(r'U::Choose\(UpscaleSettings\(VideoOf\(picture\)\),[^;]*PlayingAnimation\(\)\.load\([^)]*\), UpscaleFps\(\), from\);', um,
               re.S) is not None,
     'the renderer takes the four settings, each from the picture profile of the video of the picture where it sets it, '
     'and gives the choice the rate')
need('return picture.doviVideo ? picture.doviVideo : DVBRIDGE::VideoNumber();' in body(lr, 'unsigned int VideoOf('),
     'the video of a picture is the one it was decoded with')
hq = body(lr, 'int CLinuxRendererGLES::ScalersFrom(')
ex = body(lr, 'void CLinuxRendererGLES::ExtrasTake(')
need('PROFILES::Override(id, DVBRIDGE::VideoNumber()))\n    return *profile;' in hq and
     'if (scalePercent < ScalersFrom())\n    return 0.0f;' in body(lr, 'float CLinuxRendererGLES::ScalingAboveThreshold(') and
     lr.count('SETTING_VIDEOPLAYER_HQSCALERS') == 1 and
     re.search(r'm_scalersFrom = ScalersFrom\(\);\n\s*m_scalingMethodGui = m_videoSettings\.m_ScalingMethod;', lr) is not None
     and re.search(r'if \(m_scalersFrom >= 0 && ScalersFrom\(\) != m_scalersFrom\)\n\s*\{\n\s*m_reloadShaders = true;\n'
                   r'\s*m_scalingMethodGui = VS_SCALINGMETHOD_MAX;', ex) is not None,
     "from how much larger on Kodi's good scalers work: that of the picture profile first, and the scaler chosen again "
     'when it changes')
# (3.0.1) "Auto" compared with the scaler it had chosen loaded the shaders again at each change of zoom
vf = body(lr, 'void CLinuxRendererGLES::UpdateVideoFilter(')
need(vf.count('m_reloadShaders = true;') == 1 and
     -1 < vf.find('  const ESCALINGMETHOD previousMethod = m_scalingMethod;\n') <
     vf.find('      m_scalingMethod = VS_SCALINGMETHOD_LINEAR;\n  }\n\n'
             '  if (m_scalingMethod != previousMethod)\n    m_reloadShaders = true;\n'),
     'the shaders are loaded again where the scaler that is used changes, which is known once "Auto" has chosen it')
ma = body(lr, 'void CLinuxRendererGLES::ManageRenderArea(')
need(re.search(r'm_upscaleDrawn\.Drawn\(m_destRect\.Width\(\), m_destRect\.Height\(\),\s*std::chrono::duration_cast<std::chrono::milliseconds>\(\s*'
               r'std::chrono::steady_clock::now\(\)\.time_since_epoch\(\)\)\s*\.count\(\)\);\s*'
               r'm_upscaleDestWidth = m_upscaleDrawn\.Width\(\);\s*m_upscaleDestHeight = m_upscaleDrawn\.Height\(\);', ma)
     is not None,
     'the choice takes the largest size drawn lately (CDrawnSize), not the size of the last draw')
wu = body(lr, 'bool CLinuxRendererGLES::WantsUpscale(')
need(re.search(r'else if \(picture\.iFlags & DVP_FLAG_INTERLACED\)\s*no = "the picture is interlaced";', wu) is not None,
     'a picture still interlaced (deinterlaced by the renderer, or not at all) is not upscaled')
pv = read('xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp')
need(re.search(r'const auto \[decodedInterlaced, stereoChanged\] = m_processInfo\.GetPictureFlags\(pPicture->stereoMode\);\s+'
               r'double config_framerate = m_bFpsInvalid \? 0\.0 : m_fFrameRate;\s*(//[^\n]*\n\s*)*'
               r'if \(decodedInterlaced && !m_filmCadence\)\s*\{\s*'
               r'if \(MathUtils::FloatEquals\(config_framerate, 25\.0, 0\.02\)\)\s*config_framerate = 50\.0;\s*'
               r'else if \(MathUtils::FloatEquals\(config_framerate, 29\.97, 0\.02\)\)\s*config_framerate = 59\.94;', pv)
     is not None and
     re.search(r'm_renderManager\.Configure\(\*pPicture, static_cast<float>\(config_framerate\)', pv) is not None,
     'an interlaced video of 25 or 29.97 frames counts as 50 or 59.94, whatever its deinterlacing: deinterlaced at half '
     'rate it takes the setting above 30 fps, the side where no picture is lost')
cf = body(lr, 'bool CLinuxRendererGLES::Configure(')
need('m_upscaleConfigFps.store(fps, std::memory_order_relaxed);' in cf,
     'Configure() keeps the rate it is given for the choice')

rm = read('xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp')
rc = ' '.join(body(rm, 'bool CRenderManager::Configure(const VideoPicture& picture,').split())
need('virtual float UpscaleFps() const' in read('xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.h') and
     'float UpscaleFps() const override;' in read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.h') and
     'const unsigned int video = picture.doviVideo ? picture.doviVideo : DVBRIDGE::VideoNumber();' in rc and
     'if (m_pRenderer && (changed || !U::PlayingPicture().Ready(video))) '
     'U::PlayingPicture().Configured({video, static_cast<int>(picture.iWidth), '
     'static_cast<int>(picture.iHeight), m_pRenderer->UpscaleFps(), '
     'U::PlayingAnimation().load(std::memory_order_relaxed)});' in rc and
     rc.count('publishUpscaler(') == 2 and
     -1 < rc.find('m_pRenderer->SetFps(fps);') < rc.find('publishUpscaler(fpsChanged);') <
     rc.find('if (m_renderState != STATE_CONFIGURED)') and
     rc.endswith('return false; } #ifdef HAVE_DVBRIDGE publishUpscaler(true); #endif return true;'),
     'the snapshot follows the confirmed renderer, its rate changes and a new file that reuses it')

vs = read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')
sn = body(vs, 'bool UpscalerSettingNow(')
need(re.search(BY % r'picture\.video', sn) is not None and
     'const auto picture = U::PlayingPicture().Get(DVBRIDGE::VideoNumber());' in sn and
     'if (!picture.Ready())\n    return false;' in sn and
     'value = U::Choose(s, picture.width, picture.height, picture.animation, picture.fps, &from);' in sn and
     'GetVideoFps(' not in sn and
     all(re.search(r'case U::From::%s:\n\s*id = CSettings::SETTING_VIDEOPLAYER_HADESUPSCALER%s;' % (key, key), sn)
         for key in ('HD', 'SD', 'ANIME', 'FAST')),
     'the player information takes the same settings with the rate used for scaling and names the one that decides')
sel = body(vs, 'void CGUIDialogVideoSettings::SelectUpscaler(')
opened = sel.find('dialog->Open();')
confirmed = sel.find('dialog->IsConfirmed() ? dialog->GetSelectedItem() : -1;')
guard = sel.find('if (!UpscalerSettingNow(active, from, value) || active != id || DVBRIDGE::VideoNumber() != video)\n'
                 '    return;')
write = sel.find('settings->SetInt(')
need(-1 < sel.find('const unsigned int video = DVBRIDGE::VideoNumber();') <
     sel.find('if (!UpscalerSettingNow(id, from, value))') < opened < confirmed <
     sel.find('if (chosen < 0 || chosen >= static_cast<int>(values.size()) || values[chosen] == current)') <
     sel.find('    return;', confirmed) <
     guard < sel.find('if (KODI::SETTINGS::PROFILES::DecisionOf(video) != decision || '
                      'settings->GetInt(id) != current)\n  {\n    notify(66046);\n    return;') < write,
     'the dialog checks consent, the video, setting, profile and original default before writing')
need('const auto decision = KODI::SETTINGS::PROFILES::DecisionOf(video);' in sel[:opened] and
     'const bool overridden = decision && KODI::SETTINGS::PROFILES::ValueFor(*decision, id).has_value();' in sel[:opened] and
     'const std::string heading = UpscalerScope(from, true, overridden);' in sel[:opened] and
     'dialog->SetHeading(CVariant{heading});' in sel[:opened] and
     'if (overridden && values[i] == value)\n      name = StringUtils::Format(text(decision->trial ? 66045 : 66044), name);'
     '\n    dialog->Add(name);\n    if (values[i] == current)\n      selected = static_cast<int>(i);' in sel[:opened] and
     'dialog->SetSelected(selected);' in sel[:opened] and
     all(re.search(r'case U::From::%s:\s+if \(defaultOnly\)\s+return .*Get\(%d\);' % (kind, 66040 + idx),
                   body(vs, 'std::string UpscalerScope(')) for idx, kind in enumerate(('HD', 'SD', 'ANIME', 'FAST'))),
     'the default stays selected while the effective profile or preview is marked before confirmation')
need(-1 < sel.find('const int next = values[chosen];') <
     sel.find('const bool applied = settings->SetInt(id, next) && settings->GetInt(id) == next;') <
     sel.find('const bool saved = applied && settings->Save();\n  if (!saved)') <
     sel.find('if (applied && settings->GetInt(id) == next)\n      settings->SetInt(id, current);') <
     sel.find('const bool restored = settings->GetInt(id) == current;') <
     sel.find('notify(restored ? 66047 : 66048);\n    return;') <
     sel.find('if (overridden && decision->trial)\n  {\n    notify(66049);\n    return;') and
     sel.count('settings->Save()') == 1 and sel.count('settings->SetInt(') == 2 and 'it applies at once' not in sel,
     'only accepted changes reach disk and only our own unsaved value is rolled back')
web = read('xbmc/network/hadesweb/WebPicture.cpp')
film = ' '.join(body(web, 'bool ReachesFilm(').split())
profiles = body(web, 'CVariant Profiles()')
tell = ' '.join(body(web, 'void TellPicture(').split())
need(-1 < profiles.find('const unsigned int video = Video();') <
     profiles.find('const auto picture = KODI::UPSCALER::PlayingPicture().Get(video);') <
     profiles.find('for (const std::string& id : KODI::SETTINGS::PROFILES::Settings())') <
     profiles.find('one["here"] = ReachesFilm(route, id, facts ? facts->kind : Kind::HDR10, picture);') and
     'Override(of, picture.video).value_or(settings->GetInt(of))' in film and
     'return picture.Ready() && KODI::UPSCALER::IsFor(upscaler->second, KODI::UPSCALER::SettingsBy(now), '
     'picture.width, picture.height, picture.animation, picture.fps);' in film and
     'GetVideoFps(' not in film and
     all('{CSettings::SETTING_VIDEOPLAYER_HADESUPSCALER%s, From::%s}' % (key, key) in film
         for key in ('HD', 'SD', 'ANIME', 'FAST')),
     'the browser tests all four controls against one snapshot and the overrides of that video')
need('static KODI::UPSCALER::Picture previous; const auto picture = KODI::UPSCALER::PlayingPicture().Get(Video()); '
     'if (!picture.SameControls(previous)) { previous = picture; ++g_changes; } out["v"] = g_changes;' in tell,
     'an open browser page is told to ask for controls again if their scope changes')
need('return UpscalerValueName(value);' in body(vs, 'std::string CGUIDialogVideoSettings::UpscalerChoiceName(') and
     re.search(r'settings->Save\(\);.*if \(decision && decision->profile >= 0 && '
               r'KODI::SETTINGS::PROFILES::ValueFor\(\*decision, id\)\)\n\s*KODI::MESSAGING::HELPERS::ShowOKDialogText\(.*'
               r'GetHadesString\(60661, 52661\), decision->name', sel, re.S) is not None,
     'it says the upscaler that the video has; one chosen there that a picture profile goes before is said')

vp = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
need(re.search(r'settings->GetString\(CSettings::SETTING_VIDEOPLAYER_HADESUPSCALERANIMEFOLDER\)', vp) is not None and
     re.search(r'InFolder\(m_item\.GetPath\(\), folder\) \|\|\s*KODI::UPSCALER::InFolder\(m_item\.GetDynPath\(\), folder\)',
               vp) is not None and 'PlayingAnimation().store(byGenre || byFolder);' in vp,
     'the player takes a video in the folder of animation as animation')

prepare = body(vp, 'void CVideoPlayer::Prepare(')
need(-1 < prepare.find('DVBRIDGE::NewVideo();') < prepare.find('KODI::UPSCALER::PlayingPicture().Begin(DVBRIDGE::VideoNumber());'),
     'a new video starts without any settings from the previous picture')

st = read('system/settings/settings.xml')
for sid, kind in (('videoplayer.hadesupscalerfast', 'integer'), ('videoplayer.hadesupscaleranimefolder', 'path')):
    m = re.search(r'<setting id="%s" type="%s".*?</setting>' % (re.escape(sid), kind), st, re.S)
    need(m is not None and '<level>3</level>' in m.group(0) and
         ('<default>-1</default>' if kind == 'integer' else '<default></default>') in m.group(0),
         '%s: a setting for experts, by default %s' % (sid, 'the same as the others' if kind == 'integer' else 'empty'))
ds = read('xbmc/settings/DisplaySettings.cpp')
need('    "videoplayer.hadesupscalerfast",\n    "videoplayer.hadesupscaleranimefolder",\n' in ds,
     'the reset of the settings of Hades puts both back')

# (2.0) ACNet f8b8, an upscaler for animation: the file of ACNetGLSL v3.2.0 byte for byte, with the licence of its
# repository beside it; every pass of it with its condition, which ShadersRun() follows (more than 1.2 times); the value 7
# in UpscalerChoice.h and in the bridge (its name and its file), not among those the bridge takes for Dolby Vision; the
# settings offer it in the setting for animation alone, by a label with its Spanish in Estuary, and the defaults of the
# four settings are what they were; the player information offers it for animation alone; the help of the setting names
# it in the four languages; SOURCES.md and LICENSES/README.md name it.
ACNET_SHA256 = '619ec147e5d679d806567af1f783f77f22b60066ea866cbab731c94ff1a2c885'  # acnet_f8b8.glsl of v3.2.0
ACNET_LICENSE_SHA256 = 'e173831b12b2c19404b18b2731829aee745b67b015a8463685f16865c8d1f82d'  # LICENSE of v3.2.0


def read_bytes(rel):
    p = os.path.join(K, rel)
    return open(p, 'rb').read() if os.path.isfile(p) else b''


shader = read_bytes('system/hades/upscalers/acnet_f8b8.glsl')
need(hashlib.sha256(shader).hexdigest() == ACNET_SHA256,
     'ACNet: the shader is acnet_f8b8.glsl of ACNetGLSL v3.2.0, byte for byte (SHA256 %s...)' % ACNET_SHA256[:12])
need(hashlib.sha256(read_bytes('system/hades/upscalers/LICENSE-MIT-ACNetGLSL.txt')).hexdigest() == ACNET_LICENSE_SHA256,
     "ACNet: LICENSE-MIT-ACNetGLSL.txt is ACNetGLSL's LICENSE of v3.2.0")
text = shader.decode('ascii', 'replace')
when = re.findall(r'(?m)^//!WHEN (.*)$', text)
hooks = re.findall(r'(?m)^//!HOOK (.*)$', text)
need(len(when) == len(hooks) == 20 and set(hooks) == {'LUMA'} and
     set(when) == {'OUTPUT.w LUMA.w / 1.2 > OUTPUT.h LUMA.h / 1.2 > *'},
     'ACNet: its 20 passes hook the luma, each drawn more than 1.2 times its size in width and in height')
uc = read('xbmc/cores/VideoPlayer/VideoRenderers/UpscalerChoice.h')
sr = re.search(r'inline bool ShadersRun\(.*?\n}\n', uc, re.S)
cases = re.findall(r'((?:    case \w+:\n)+)      return ([^;]*);', sr.group(0)) if sr else []
need(re.search(r'(?m)^constexpr int ACNET = 7;', uc) is not None and
     [ret for labels, ret in cases if 'case ACNET:' in labels] == ['dstWidth / width > 1.2f && dstHeight / height > 1.2f'],
     'ACNet: the value 7 in UpscalerChoice.h, and ShadersRun() asks for it what its condition says (more than 1.2 times)')
uh = read('tools/dvbridge/dvbridge_upscale.h')
uc_ = read('tools/dvbridge/dvbridge_upscale.c')
dv = re.search(r'static inline bool dvbridge_upscale_for_dolby_vision\(int method\)\n\{\n(.*?)\n\}', uh, re.S)
dva = re.search(r'static inline bool dvbridge_upscale_for_dolby_vision_animation\(int method\)\n\{\n(.*?)\n\}', uh, re.S)
need('DVBRIDGE_UPSCALE_ACNET = 7,' in uh and
     'static const char *const FILES_ACNET[] = {"acnet_f8b8.glsl", NULL};' in uc_ and
     'case DVBRIDGE_UPSCALE_ACNET: return FILES_ACNET;' in uc_ and
     'case DVBRIDGE_UPSCALE_ACNET: return "ACNet f8b8";' in uc_,
     'ACNet: the bridge gives the value 7 its name and the file acnet_f8b8.glsl')
need(dv is not None and dva is not None and 'ACNET' not in dv.group(1) and 'ACNET' not in dva.group(1),
     'ACNet: not among the upscalers that the bridge takes for Dolby Vision, nor for Dolby Vision animation')
offered, defaults = {}, {}
for sid in ('videoplayer.hadesupscalerhd', 'videoplayer.hadesupscalersd', 'videoplayer.hadesupscalerfast',
            'videoplayer.hadesupscaleranime'):
    m = re.search(r'<setting id="%s".*?</setting>' % re.escape(sid), st, re.S)
    offered[sid] = re.findall(r'<option label="(\d+)">7</option>', m.group(0)) if m else None
    defaults[sid] = re.findall(r'<default>(-?\d+)</default>', m.group(0)) if m else None
need(offered == {'videoplayer.hadesupscalerhd': [], 'videoplayer.hadesupscalersd': [],
                 'videoplayer.hadesupscalerfast': [], 'videoplayer.hadesupscaleranime': ['63964']},
     'ACNet: the settings offer it (7, label 63964) in the setting for animation alone: %s' % offered)
need(defaults == {'videoplayer.hadesupscalerhd': ['0'], 'videoplayer.hadesupscalersd': ['0'],
                  'videoplayer.hadesupscalerfast': ['-1'], 'videoplayer.hadesupscaleranime': ['-1']},
     'the four settings of the upscalers keep their defaults (off, off, the same as the others): %s' % defaults)
need(re.search(r'  if \(from == U::From::ANIME\)\n  \{\n    values\.push_back\(U::ARTCNN\);\n'
               r'    values\.push_back\(U::ACNET\);\n  \}\n', vs) is not None and vs.count('U::ACNET') == 2 and
     'case U::ACNET:\n      return CGUIUtils::GetHadesString(63964, 57884);' in vs,
     'ACNet: the list of the player information offers it for animation alone, by its name')
core = read('addons/resource.language.en_gb/resources/strings.po')
estuary = {lang: read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
           for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx')}
need(re.search(r'msgctxt "#63964"\nmsgid "ACNet \(animation\)"\nmsgstr ""', core) is not None and
     re.search(r'msgctxt "#57884"\nmsgid "ACNet \(animation\)"\nmsgstr ""', estuary['en_gb']) is not None and
     all(re.search(r'msgctxt "#57884"\nmsgid "ACNet \(animation\)"\nmsgstr "ACNet \(animación\)"', estuary[lang])
         for lang in ('es_es', 'es_ar', 'es_mx')),
     'ACNet: its name in the core strings and in Estuary, with its Spanish')
helps = [re.search(r'msgctxt "#62065"\nmsgid "([^\n]*)"', core)] + \
        [re.search(r'msgctxt "#54065"\nmsgid "[^\n]*"\nmsgstr "([^\n]*)"' if lang != 'en_gb' else
                   r'msgctxt "#54065"\nmsgid "([^\n]*)"', estuary[lang]) for lang in estuary]
need(all(h and 'ACNet' in h.group(1) for h in helps),
     'ACNet: the help of the setting for animation names it, in the four languages')
src = read('system/hades/upscalers/SOURCES.md')
lic = read('LICENSES/README.md')
need(ACNET_SHA256 in src and 'c7d2d8dbb5364c550e5bfb738860fc9bcc0ea424' in src and 'TianZerL/ACNetGLSL' in src and
     'LICENSE-MIT-ACNetGLSL.txt' in src and 'LICENSE-MIT-ACNetGLSL.txt' in lic,
     'ACNet: SOURCES.md gives its origin, commit and SHA256, and its licence; LICENSES/README.md names it')

print('UPSCALER-SRC PASSED' if not fails else 'UPSCALER-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
