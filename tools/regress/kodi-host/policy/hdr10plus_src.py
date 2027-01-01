#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# hdr10plus_src.py <Kodi tree>: "Play HDR10+ videos as Dolby Vision" in the source (1.2.3), what policy_test.cpp cannot
# run: the setting has three values (Off, If the display lacks HDR10+, Always), with the label and help of the
# boolean of before; that boolean stays, hidden, for earlier builds; it is taken over when the settings load (the
# HadesTakeOvers() of Settings.cpp, with DVBRIDGE::Hdr10PlusModeFromOld/ToOld: true in guisettings.xml becomes "Where the
# display has no HDR10+", what it did); nothing but the take-over names the boolean; the decision reads the setting,
# keeps what sent a video as Dolby Vision to a display that takes HDR10+ and gives it to the player information,
# which has its sentence and what to do; the value has its Spanish in Estuary. (2.0) A frame whose metadata cannot be
# queued (the blob not made, or not added to the request) takes away those queued before, which the kernel keeps from
# the last commit, as a frame without metadata does (SetHDR10Plus(), Step::SEND), and the log says what goes out.
# Prints FAIL lines and HDR10PLUS-SRC PASSED or FAILED (n) last.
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


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def flat(text):
    return re.sub(r'\s+', '', text)


def body(text, signature):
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


# the setting and the boolean (system/settings/settings.xml)
root = ET.parse(os.path.join(K, 'system/settings/settings.xml')).getroot()
settings = {s.get('id'): s for s in root.iter('setting')}
mode = settings.get('videoscreen.hadesdvfromhdr10plusmode')
need(mode is not None and mode.get('type') == 'integer', 'the setting videoscreen.hadesdvfromhdr10plusmode, an integer')
if mode is not None:
    need((mode.findtext('default') or '').strip() == '0', 'its default is 0, off')
    opts = [(o.get('label'), (o.text or '').strip()) for o in mode.iter('option')]
    need(opts == [('351', '0'), ('62877', '1'), ('20422', '2')],
         'its values: Off 0, If the display lacks HDR10+ 1, Always 2 (found %s)' % opts)
    need(mode.get('label') == '60922' and mode.get('help') == '60923', 'its label and help are those of before')
old = settings.get('videoscreen.hadesdvfromhdr10plus')
need(old is not None and old.get('type') == 'boolean' and (old.findtext('visible') or '').strip() == 'false' and
     (old.findtext('default') or '').strip() == 'false',
     'the boolean of earlier builds kept, hidden, default false')

# the take-over when the settings load, and while Kodi runs
cpp = read('xbmc/settings/Settings.cpp')
need('takeOvers.push_back({CSettings::SETTING_VIDEOSCREEN_HADESDVFROMHDR10PLUSMODE,'
     'CSettings::SETTING_VIDEOSCREEN_HADESDVFROMHDR10PLUS,DVBRIDGE::Hdr10PlusModeFromOld,'
     'DVBRIDGE::Hdr10PlusModeToOld});' in flat(body(cpp, 'std::vector<HadesTakeOver> HadesTakeOvers()')),
     'HadesTakeOvers() takes the boolean over with Hdr10PlusModeFromOld/ToOld')
need('MigrateHadesSettings(*GetSettingsManager())' in body(cpp, 'bool CSettings::Load(const TiXmlElement* root, bool& updated)'),
     'CSettings::Load() runs the take-overs')
need('RegisterCallback(&g_hadesTakeOverSync,CHadesTakeOverSync::Modes())' in flat(cpp),
     'the boolean follows the setting while Kodi runs (CHadesTakeOverSync)')
need(re.search(r'SETTING_VIDEOSCREEN_HADESDVFROMHDR10PLUSMODE\s*=\s*"videoscreen\.hadesdvfromhdr10plusmode"',
               read('xbmc/settings/Settings.h')) is not None, 'the id of the setting')

# nothing but the take-over names the boolean
named = []
for top, dirs, files in os.walk(os.path.join(K, 'xbmc')):
    for f in files:
        if f.endswith(('.cpp', '.h')):
            p = os.path.join(top, f)
            t = open(p, encoding='utf-8', errors='replace').read()
            if re.search(r'SETTING_VIDEOSCREEN_HADESDVFROMHDR10PLUS\b', t) or '"videoscreen.hadesdvfromhdr10plus"' in t:
                named.append(os.path.relpath(p, K))
# (1.3: and by the reset of the settings of Hades, only in the list of the states it keeps untouched: DisplaySettings.cpp)
ds = read('xbmc/settings/DisplaySettings.cpp')
kept = re.search(r'^constexpr std::string_view HADES_RESET_KEPT\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
keptOnly = (kept is not None and '\n    "videoscreen.hadesdvfromhdr10plus",\n' in kept.group(1) and
            ds.count('"videoscreen.hadesdvfromhdr10plus"') == 1 and
            re.search(r'SETTING_VIDEOSCREEN_HADESDVFROMHDR10PLUS\b', ds) is None)
need(sorted(named) == ['xbmc/settings/DisplaySettings.cpp', 'xbmc/settings/Settings.cpp', 'xbmc/settings/Settings.h']
     and keptOnly,
     'the boolean is named only by the take-over, and by the reset to keep it (found %s; kept only: %s)'
     % (sorted(named), keptOnly))

# the decision reads the setting and keeps both answers; the player information gets them
g = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
dec = flat(body(g, 'bool DVBRIDGE::Hdr10PlusAsDolbyVision(bool detected)'))
demux = read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp')
change = flat(body(demux, 'void CDVDDemuxFFmpeg::DVOutputChoiceChanged()'))
# If two tracks are independent, inspect the first pictures as the queues drain. Opening as
# HDR10 and then reopening as measured Dolby Vision can switch the HDMI link twice at Play.
header = read('xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.h')
layer = flat(body(header, 'bool IsDVLayer(int streamIdx) const'))
probe = flat(body(demux, 'void CDVDDemuxFFmpeg::ProbeDolbyVision('))
refused = flat(body(demux, 'void CDVDDemuxFFmpeg::CheckDVLayers()'))
need(layer == '{returnstreamIdx==m_dvEnhancementIndex||(streamIdx==m_dvBaseIndex&&'
     'm_dvMerge.GetVerification()!=CDVLayerMerge::Verification::REFUSED);}' and
     'IsDVLayer(streamIdx)||!data||size<=0)' in probe and '||IsDVLayer(streamIdx))' in change and
     'if(m_dvEnhancementIndex>=0){m_dvHeldProbed=0;' in refused,
     'only a refused pair can probe the base while the queues drain')
need('unsignedint&regular=m_dvProbed[streamIdx];unsignedint&probed=held?m_dvHeldProbed:regular;' in probe and
     'if(regular>=PROBED_PACKETS||probed>=PROBED_PACKETS)return;' in probe,
     'a separate bounded window preserves late RPUs and honors disabled conversion')
plus_probe = flat(body(demux, 'void CDVDDemuxFFmpeg::ProbeHdr10Plus('))
need('if(streamIdx==m_dvBaseIndex)m_dvHeldHdr10Plus=streamIdx;elseprobed=done;' in plus_probe and
     'constboolheldHdr10Plus=streamIdx==m_dvHeldHdr10Plus;' in probe and
     'if(!heldHdr10Plus)ProbeHdr10Plus(' in probe and
     'if(streamIdx==m_dvHeldHdr10Plus)m_dvHeldHdr10Plus=-1;' in change,
     'held HDR10+ cannot turn into measured Dolby Vision when the queues empty')
# (3.1) The line that says why an HDR10 video is not measured: for HDR10 alone, and with the reason of the packets only
# where none of them could be measured
need('constboolmeasurable=(m_dvMeasurable[streamIdx]|=!why);' in plus_probe and
     'if(probed>=done&&avStream->codecpar->color_trc==AVCOL_TRC_SMPTE2084&&DVBRIDGE::Hdr10MeasuredAsked())' in plus_probe and
     'measurable?"nativeDolbyVisionoutputcannotbehadnow":why,streamIdx,probed);' in plus_probe and
     'm_dvMeasurable.clear();' in flat(body(demux, 'void CDVDDemuxFFmpeg::Dispose()')),
     'the line of an HDR10 video that is not measured gives the reason of the whole video')
need('if(heldHdr10Plus&&video->doviFromHdr10Plus)UnmakeFromHdr10Plus(stream,streamIdx,' in probe and
     '&&!measured&&!(heldHdr10Plus&&video->doviFromHdr10Plus))' in probe and
     'if(heldHdr10Plus)m_dvHeldHdr10Plus=-1;' not in probe,
     'a stream with early HDR10+ keeps the right to its own RPUs')
restore = flat(body(header, 'void RestoreHeldHdr10Plus('))
need('PromoteDolbyVision(stream,record,nullptr);RestoreHeldHdr10Plus(video,streamIdx);' in probe and
     'st->doviFromHlg=m_dvMeasuredHlg.count(streamIdx)!=0;RestoreHeldHdr10Plus(st,streamIdx);' in flat(demux) and
     'if(streamIdx!=m_dvHeldHdr10Plus||IsDVLayer(streamIdx)||video->doviFromHdr10Plus||video->doviMeasured)return;'
     'video->doviHdr10Plus=true;UpdateDualHdr10Plus(video,streamIdx);' in restore,
     'apply the dual policy if the only HDR10+ metadata preceded the first native RPU')

need(0 <= dec.find('if(!detected)returnwhy.empty();') < dec.find('g_dvHdr10PlusWhy=why;') <
     dec.find('g_dvHdr10PlusWhyTold.exchange(true)') and
     'constboolfromHdr10Plus=DVBRIDGE::Hdr10PlusAsDolbyVision(false);' in change and
     0 <= change.find('if(m_dvFromHdr10Plus.count(streamIdx))') < change.find('if(!DVBRIDGE::Hdr10PlusAsDolbyVision())') and
     'DVBRIDGE::Hdr10PlusFound();if(!DVBRIDGE::Hdr10PlusAsDolbyVision())' in flat(demux),
     'only detected HDR10+ changes the log and player information')
need('Hdr10PlusModeOf(settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADESDVFROMHDR10PLUSMODE))' in dec,
     'Hdr10PlusAsDolbyVision() reads the setting of three values')
need('Hdr10PlusAsDolbyVisionWhy(mode,choice,native,takesHdr10Plus)' in dec and
     'Hdr10PlusAsDolbyVisionOver(mode,choice,native,takesHdr10Plus)' in dec,
     'it asks why not, and what sent it over HDR10+, on the same facts')
need('g_dvHdr10PlusWhy=why;' in dec and 'g_dvHdr10PlusOver=over;' in dec, 'it keeps both for the player information')
need('over=="always"' in dec and 'over=="choice"' in dec, 'kodi.log says what sent it over HDR10+')
need('returng_dvHdr10PlusOver;' in flat(body(g, 'std::string DVBRIDGE::Hdr10PlusAsDolbyVisionOverNow()')),
     'Hdr10PlusAsDolbyVisionOverNow() gives it')
need('g_dvHdr10PlusOver.clear();' in g, 'a new video starts without it')
need('input.hdr10PlusOver=DVBRIDGE::Hdr10PlusAsDolbyVisionOverNow();' in flat(g),
     'the player information is given it')

# the page: the sentence and what to do (Estuary; system/hades is made from it, make-playerinfo.py --check)
v = read('addons/skin.estuary/xml/Variables.xml')
need('Property(hades.sum.code),hdr10plus_as_dv)">$ADDON[skin.estuary 54969]' in v, 'the sentence of hdr10plus_as_dv')
need('Property(hades.sum.todo),hdr10plusmode)">$ADDON[skin.estuary 54970]' in v, 'what to do: hdr10plusmode')

# the value in Spanish (the settings show core strings, translated in Estuary)
need('if(labelId==62877)returnCGUIUtils::GetHadesString(62877,54968);' in
     flat(read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')), 'the value 62877 shown from Estuary\'s 54968')

# (2.0) a frame whose metadata cannot be queued: those of the frame before do not go out with it
w = read('xbmc/windowing/gbm/WinSystemGbm.cpp')
plus = body(w, 'void CWinSystemGbm::SetHDR10Plus(')
send = plus[plus.find('case CHDR10PlusOutput::Step::SEND:'):plus.find('case CHDR10PlusOutput::Step::CLEAR:')]
failed = flat(body(send, 'if (!blob.IsValid() || !drm->TryHDR10Plus(blob.Get()))'))
need('constboolbefore=m_hdr10Plus.Active()||connector->GetPropertyValue(CHDR10PlusOutput::PROPERTY).value_or(0)!=0;'
     in failed, 'a frame not queued: what was queued before, and what the kernel keeps, are looked at')
need('constboolcleared=before&&drm->AddProperty(connector,CHDR10PlusOutput::PROPERTY,0);if(cleared)'
     'm_hdr10Plus.Queued(0,std::nullopt);' in failed,
     'a frame not queued takes them away, as a frame without metadata does (Step::CLEAR)')
need('!before||cleared?"itgoesoutasHDR10"' in failed and failed.endswith('break;}'),
     'kodi.log says HDR10 only where nothing of before goes out with the frame')

if fails:
    print('FAILED (%d)' % len(fails))
    sys.exit(1)
print('HDR10PLUS-SRC PASSED')
