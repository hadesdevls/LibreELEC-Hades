#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# film_shape_src.py <Kodi tree> (3.1): the shape of the film and what is told of a playback, in the source, what
# film_shape_test.cpp and playpage_test.cpp cannot run: a picture is measured for its shape only while somebody looks,
# with a request of its own that turns nothing else on, and never where the picture goes past Kodi to the display; the
# metadata that Hades makes itself say nothing of what is in a picture; the page says who says it, and that it is not
# known yet rather than the shape of the frame; its first page counts the pictures lost as the playback page does; what
# the film does with its own picture has a colour of its own and is no fault; the list of the last film is kept in
# memory alone, and only for the profile that watched it; and a phone gets the same list, for whoever may see the picture.
# Prints FAIL lines and FILM-SHAPE-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.etree.ElementTree as ET

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
    print(('ok   ' if cond else 'FAIL: ') + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def code(text):
    # the code of a file, without its comments and with one space between words
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    text = re.sub(r'(?m)(^|\s)//.*$', ' ', text)
    return re.sub(r'\s+', ' ', text)


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    b = text.find('\n}\n', a)
    return code(text[a:b]) if a >= 0 and b > 0 else ''


R = 'xbmc/cores/VideoPlayer/VideoRenderers/'
GLES = read(R + 'LinuxRendererGLES.cpp')
MANAGER = read(R + 'RenderManager.cpp')
GBM = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
WATCH = read('xbmc/utils/PlaybackWatch.cpp')
WEB = read('xbmc/network/hadesweb/WebPicture.cpp')
ORDERS = code(read('xbmc/network/hadesweb/Orders.h'))

# ---- the measurement
tick = body(GLES, 'void CLinuxRendererGLES::FilmShapeTick(int index)')
stop = tick.find('if (!luma || !film.Looked()) { m_filmMeasure.Release(); return; }')
need(0 <= stop < tick.find('m_filmMeasure.Tick(') and tick.count('m_filmMeasure.Tick(') == 1 and
     code(GLES).count('m_filmMeasure.Tick(') == 1, 'a picture is measured for its shape only while somebody looks')
need('m_barsForPlayback' not in tick and 'm_subtitleBarsOn' not in tick and not re.search(r'\bm_barsMeasured\s*=', tick),
     'and nothing that uses the bars for something begins to do so for it')
need('if (sides && (m_barsMeasured || !m_filmMeasure.StartedTurned()))' in tick and
     re.search(r'else if \(!m_barsMeasured\) m_filmMeasure\.Upright\(\); else return;', tick) is not None,
     'nor are the same rows measured twice, where they are for the subtitles')
look = code(GBM)
need(look.count('CFilmShape::Get().Look(') == 1 and
     'if (!summary) KODI::FILM_SHAPE::CFilmShape::Get().Look(publishing.values);' in
     body(GBM, 'void CWinSystemGbmGLESContext::PublishPlayerInfo('),
     'somebody looks where the values of the page are asked for, on the TV or on a phone')
render = body(GLES, 'bool CLinuxRendererGLES::Render(unsigned int flags, int index)')
need(re.search(r'SubtitleBarsTick\(index\); FilmShapeTick\(index\); m_filmBarsMoved = false;', render) is not None and
     code(GLES).count('FilmShapeTick(index)') == 1, 'once for each picture that Kodi draws, and nowhere else')
bars = body(GLES, 'void CLinuxRendererGLES::SubtitleBarsTick(int index)')
need(0 <= bars.find('if (m_filmBarsMoved) m_barsMeasure.Forget();') < bars.find('m_barsMeasure.Tick(') and
     0 <= tick.find('if (m_filmBarsMoved) m_filmMeasure.Forget();') < tick.find('m_filmMeasure.Tick('),
     'a measurement of a picture from before its metadata said other bars does not say that these are wrong')
of = body(MANAGER, 'std::optional<KODI::FILM_SHAPE::Bars> CRenderManager::FilmBarsOf(')
need('if (picture.doviMeasured || picture.doviFromHdr10Plus ||' in of and 'CDVBridgeGLES::L5LeftAside(' in of,
     'metadata that Hades makes, and those that were left aside, say nothing of what is in the picture')
drawn = re.search(r'case From::|From::NOT_YET \? "wait"', look)
need(drawn is not None and 'info["hades.video.area"] = KODI::FILM_SHAPE::Text(shape);' in look, 'the page says who says it')

# ---- the page
xml = read('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml')
own = ET.fromstring(read('addons/skin.estuary/xml/Variables.xml') or '<includes/>')
skin = {v.get('name'): v for v in own.iter('variable')}
area = skin.get('HadesPictureAreaVar')
said = [(v.get('condition'), v.text) for v in area.iter('value')] if area is not None else []
need(len(said) == 2 and said[0][1] == '$INFO[Window(Home).Property(hades.video.area)]' and
     said[1] == (None, '$ADDON[skin.estuary 54940]'), 'and that it is not known yet')
rows = [i for i in ET.fromstring(xml or '<window/>').iter('include')
        if any(p.get('value') == '$VAR[HadesPictureAreaVar]' for p in i.findall('param'))]
need(len(rows) == 2 and 'value="$INFO[Window(Home).Property(hades.video.area)]"' not in xml and
     all(any(p.get('name') == 'visible' and 'hades.video.areafrom' in p.get('value') for p in r.findall('param')) for r in rows),
     'on its first page and on that of the picture')
health = skin.get('HadesPathHealthVar')
last = [v.text for v in health.iter('value')][-1] if health is not None else ''
need('hades.ev.lost' in last and 'hades.play.' not in ''.join(v.text or '' for v in health.iter('value')),
     'the first page counts the pictures lost as the playback page does, and not what a jump leaves out')
need(xml.count('hades.play.dropped') >= 1, 'the counters of the player are still where the system is told')
inc = ET.fromstring(read('addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml') or '<includes/>')
event = next((i for i in inc.iter('include') if i.get('name') == 'HadesPanelEvent'), None)
colours = {b.findtext('textcolor'): b.findtext('visible') for b in event.iter('control')
           if b.findtext('label') == '$PARAM[text]'} if event is not None else {}
need(colours.get('FF7FA6EE') == '$PARAM[shape]' and '![$PARAM[shape]]' in colours.values() and len(colours) == 2,
     'what the film does with its own picture has a colour of its own')

# ---- the last film
ended = body(WATCH, 'void CPlaybackWatch::Ended(')
need('home->SetProperty(LAST_PROPERTY, text);' in ended and
     not re.search(r'CFile|XFILE|ofstream|fopen|Database|CSettings|CLog::', code(WATCH).replace('CLog::Log(LOGDEBUG', '')),
     'the list of the last film is kept in memory, and nowhere else')
looked = body(WATCH, 'void CPlaybackWatch::Look(')
need('if (m_past && m_past->profile != Profile()) { m_past.reset(); if (auto* home = Home()) home->SetProperty(LAST_PROPERTY, ""); }'
     in looked and 'if (!m_past || m_past->profile != Profile()) return std::nullopt;' in
     body(WATCH, 'std::optional<CPlaybackWatch::Whole> CPlaybackWatch::Happened() const'), 'for the profile that watched it')
need('LEDGER::Told(' in body(WATCH, 'void CPlaybackWatch::Publish(Properties& info) const') and
     'm_shapes' not in body(WATCH, 'std::vector<std::string> CPlaybackWatch::EventsInEnglish('),
     'the page has the faults first, and the report nothing but them')

# ---- the phone
need('Rule{Op::HAPPENED, Level::PICTURE, Arg::NUMBER, Needs::NOTHING, 0, 1}' in ORDERS and
     'Op::HAPPENED' in ORDERS[ORDERS.find('OnlyLooks'):], 'a phone may ask for it that may see the picture, and it changes nothing')
need('CPlaybackWatch::Get().Happened();' in body(WEB, 'CVariant Happened()') and
     'out["lost"] = KODI::UTILS::CPlaybackWatch::Get().Ledger().LostInAll();' in code(WEB) and 'GetVideoDropped' not in WEB and
     'GetVideoSkipped' not in WEB, 'the same list and the same count as on the TV: a jump loses nothing')

print('FILM-SHAPE-SRC ' + ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
