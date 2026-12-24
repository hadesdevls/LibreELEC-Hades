# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Native Dolby Vision of the 3D films that play in 2D (profile 20) in the source of Kodi: its setting (expert, off, reset
with the others), the trial that turning it on runs, which is one for both of its kinds (20.0 and 20.4) since nothing
that sends a picture knows the profile; the two places that decide how a stream goes out, which must decide the same;
what is a 2D video of these films; and that a base layer that is no picture by itself is drawn by nothing of Kodi's.
usage: dvprofile20_src.py <kodi tree>"""
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

K = Path(sys.argv[1])
G = 'xbmc/windowing/gbm/'
failed = 0


def need(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what)
    failed += not ok


def read(path):
    return (K / path).read_text()


def body(source, head):
    start = source.find(head)
    end = source.find('\n}\n', start)
    return source[start:end] if start >= 0 and end > start else ''


ID = 'videoscreen.hadesdvprofile20'
NAME = 'CSettings::SETTING_VIDEOSCREEN_HADESDVPROFILE20'
found = ET.parse(K / 'system/settings/settings.xml').findall(f".//setting[@id='{ID}']")
s = found[0] if len(found) == 1 else None
need(s is not None and s.findtext('default') == 'false' and s.findtext('level') == '3', 'expert, and off')
need(s is not None and [(d.get('type'), d.get('setting'), d.text) for d in s.iter('dependency')] ==
     [('enable', 'videoscreen.hadesdvnative', 'true')], 'with native Dolby Vision output only')
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = re.search(r'HADES_RESET\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
need(reset is not None and f'    "{ID}",\n' in reset.group(1), 'reset with the settings of Hades')
need('settingId == ' + NAME + ' ||\n' in body(ds, 'void CDisplaySettings::OnSettingChanged(') and
     NAME in body(read('xbmc/settings/Settings.cpp'), 'void CSettings::InitializeISettingCallbacks()'),
     'its change is told to the window system once it is done')
need(f'"{ID}"' in read('xbmc/settings/HadesSafeSignal.h'), 'left as it was by the safe signal, as the others that are tried')
need(f'"{ID}"' in read('xbmc/network/hadesweb/SettingsList.h'), 'not turned on from a phone: its question is on the TV')

ws = read(G + 'WinSystemGbm.cpp')
need('  m_dvProfile20On = -1;\n' in body(ws, 'bool CWinSystemGbm::DVNewVideo()'), 'read again with each video')
need('DV_PROFILE20_TRIAL_PATTERN = "/usr/share/hades/patterns/hades-trial-dv20.mkv";' in ws,
     'tried with a pattern of its own, of the package hades-patterns')
ASKED = (r'DVBRIDGE::NativeProfile\(\s*{0}\.dovi\.dv_profile,\s*{0}\.dovi\.dv_profile == 20 &&\s*'
         r'DVBRIDGE::SendsProfile20\(\)\)')
gc = read(G + 'WinSystemGbmGLESContext.cpp')
codec = read('xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp')
need(len(re.findall(ASKED.format('stream'), body(gc, 'bool StreamEligible('))) == 1 and
     len(re.findall('!' + ASKED.format('hints'), codec)) == 1 and
     '  m_dvNoNative = m_dvNoNative || m_dvProfileNotNative;\n' in codec and
     (gc + codec).count('NativeProfile(') - (gc + codec).count('NativeProfile()') == 2,
     'the output and the decoder ask the same of a stream, with the answer for this display')
sends = body(gc, 'bool DVBRIDGE::SendsProfile20()')
need('dynamic_cast<CWinSystemGbmGLESContext*>(CServiceBroker::GetWinSystem())' in sends and
     '  return window && window->SendsDVProfile20();' in sends, 'no without a window, and the answer of the window')
need('!stream.stereo_mode.empty()' in body(gc, 'bool StreamEligible('), 'never in 3D')

# one trial for 20.0 and 20.4: the bridge and what signals the output know no profile, only the RPU of a picture and how
# its base layer is coded (8.4, which 20.4 is once sent, goes out without a trial)
sent = [p for d in ('tools/dvbridge', G + 'drm') for p in sorted((K / d).glob('*.[ch]*'))]
sent += sorted((K / 'xbmc/cores/VideoPlayer/VideoRenderers').glob('DVBridge*'))
need(len(sent) > 40 and 'DVBridgeGLES.cpp' in [p.name for p in sent] and not [p.name for p in sent if re.search(r'\bdv_profile\b', p.read_text())],
     'nothing that makes or signals a picture sent natively knows the profile of its stream')

demux = read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp')
views = body(demux, 'void CDVDDemuxFFmpeg::ChooseTwoViews(')
need('  const bool plays2D = hevcViews && KODI::MULTIVIEW::OneViewIs2D(containerMode);\n' in views and
     '    st->stereo_mode.clear();\n' in views, 'of a file whose container says two eyes, one view alone is a 2D video')
# ... and where what decodes the second view was looked for in the packets and is not there: opened again as 2D
look = body(demux, 'void CDVDDemuxFFmpeg::LookForSecondViewSets(')
need('    if (video && KODI::MULTIVIEW::OneViewIs2D(video->stereo_mode))\n    {\n      video->stereo_mode.clear();\n'
     '      video->changes++;\n' in look and
     len(re.findall(r'    playsAs2D\(\);\n    return;\n', look)) == look.count('    return;\n') - 1,
     'also where its second view turns out not to be decodable')
player = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
need(re.search(r'KODI::MULTIVIEW::OneViewIs2D\(current\.hint\.stereo_mode\) &&\n\s+CDVDStreamInfo\(\*stream, true\)'
               r'\.stereo_mode\.empty\(\)\)\n\s+m_dvNewFile = true;', body(player, 'void CVideoPlayer::CheckStreamChanges(')) is not None,
     'and its output is chosen again, as that of the 2D film it is')

gles = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
render = body(gles, 'bool CLinuxRendererGLES::Render(unsigned int flags, int index)')
guard = render.find('  if (m_buffers[index].doviBaseNever && (!m_dvRequested || m_hdr10Tunnel))\n')
after = [render.find(w) for w in ('  if (m_plainMap)\n', '  if (m_upscaled && ', '  if (m_dvRequested)\n', 'm_renderMethod')]
need('  buf.doviBaseNever = picture.doviBaseNever;\n' in gles and 0 < guard < min(after) and
     re.search(r'\n    return false;\n  }\n', render[guard:guard + 900]) is not None,
     'the renderer draws nothing of a base layer that is no picture by itself')
need('doviBaseNever = false;' in read('xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodec.cpp') and
     re.search(r'm_dvLastOwn\.Reset\(\);\n  m_dvWithoutOwn\.Reset\(\);\n', codec) is not None,
     'nor is anything of one stream kept for the next')

# the first picture decides the mode: without metadata of its own that can be read, no Dolby Vision is asked for
eligible = body(gc, 'bool PictureEligible(')
need('picture->doviMetadata.Data()' in eligible and '!picture->doviNoNative' in eligible,
     'a picture without metadata, or one that goes to the ordinary output, does not ask for the Dolby Vision mode')
taken = re.search(r'bool ProfileTaken\(int profile, int compatibility\)\n  \{\n(.*?)\n  \}\n', read(G + 'DVStartSignal.h'), re.S)
need(taken is not None and 'return profile == 5 || profile == 7 ||' in taken.group(1) and '20' not in taken.group(1),
     'nor is it asked for before the first picture of a 3D film')

# what the player information says
for f in ('xbmc/cores/VideoPlayer/VideoPlayer.cpp', 'xbmc/cores/VideoPlayer/DVDFileInfo.cpp'):
    need('dovi.dv_profile == 20)' in read(f), f'{Path(f).name}: the profile with what its base layer is, "20.0" or "20.4"')
for code, text in (('rpu', 67108), ('profile20', 67107)):
    need(f'reason = "{code}";' in gc, f'why it does not go out in Dolby Vision: {code}')
    for f in ('addons/skin.estuary/xml/Variables.xml', 'system/hades/HadesIncludes.xml'):
        need(f'hades.dv.reason),{code})">$LOCALIZE[{text}]<' in read(f), f'... in words, {Path(f).name}')

# 3D and one eye of it
packer = read('xbmc/cores/VideoPlayer/DVDCodecs/Video/MultiviewPacker.cpp')
need('else if (++m_alone == m_aloneTold)' in packer and 'm_paired, m_alone, m_unshown);' in packer,
     'how often the second eye was missing is in the log')
player = read('xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp')
need('if (m_processInfo.GetVideoSettings().m_StereoInvert &&\n'
     '        !KODI::STEREO_EYE::EyeOfItsMetadata(\n'
     '            m_hints.stereo_mode, m_picture.hdrType == StreamHdrType::HDR_TYPE_DOLBYVISION,\n' in player,
     'the eyes of a film are turned, but for the one eye that its Dolby Vision metadata are of')

gb = read('addons/resource.language.en_gb/resources/strings.po')
for n in range(67100, 67109):
    m = re.search(r'msgctxt "#%d"\n(msgid ".+"\n)' % n, gb)
    ok = m is not None
    for l in ('es_es', 'es_ar', 'es_mx'):
        t = read(f'system/language-overlay/resource.language.{l}/strings.po')
        ok = ok and re.search(r'msgctxt "#%d"\n%smsgstr ".+"\n' % (n, re.escape(m.group(1))), t) is not None
    need(ok, f'the text {n} in English and Spanish, of the same English')
print('DVPROFILE20-SRC ' + ('FAILED' if failed else 'PASSED'))
sys.exit(failed != 0)
