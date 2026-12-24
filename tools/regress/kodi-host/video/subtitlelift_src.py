# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# subtitlelift_src.py <Kodi tree> [<overlay/xml of the Hades look>] (3.0): in the source, subtitles above the controls of
# the player (SubtitleLift.h, subtitlelift_test.cpp): the renderer asks the skin before its lock and follows it once a
# frame, only for the subtitles of the player; the pictures go up after they have their own place and the text in its own
# picture, made again only where the place is another; libass gets its list back as it was; the bars of level 5 know the
# subtitle's own place. Under the pages of the player information, which leave the line of the time free alone, no
# subtitle is drawn. And both skins of Hades say where their controls begin, with nothing where something else has
# that place.
# Prints FAIL lines and SUBTITLELIFT-SRC PASSED or FAILED (n) last.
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


def body(src, signature):
    at = src.find(signature)
    return src[at:src.find('\n}\n', at) + 3] if at >= 0 else ''


def ordered(text, *parts):
    at = -1
    for p in parts:
        at = text.find(p, at + 1)
        if at < 0:
            return False
    return True


V = os.path.join(K, 'xbmc/cores/VideoPlayer/VideoRenderers/')
src = open(V + 'OverlayRenderer.cpp', encoding='utf-8').read()
prep = body(src, 'void CRenderer::PrepareOverlays(int idx)')
need(ordered(prep, 'm_positionIsPlayers ? ControlsTop() : std::nullopt', 'std::unique_lock lock(m_section);',
             'bool doMarkDirty = m_lift.Follow(controls,', 'e.lift = {};', 'if (!m_lift.Idle())',
             'e.lift = m_lift.Of(std::move(drawn), 0.0f, rOpts.frameHeight);', 'if (doMarkDirty)\n    MarkDirty();'),
     'each frame: the skin asked before the lock and for the subtitles of the player alone, followed once, and drawn '
     'again while they move')
need(src.count('m_lift.Follow(') == 1 and src.count('ControlsTop()') == 2, 'followed in one place')
top = body(src, 'std::optional<float> ControlsTop()')
need('TranslateSkinVariableString(SUBTITLES::LIFT::VARIABLE,' in top and 'RegisterSkinVariableString(' in top and
     'hades.osd.inset' in top and
     'SUBTITLES::LIFT::TopOf(' in top, 'the variable of the skin, and the inset of a scope film')
res = body(src, 'CRenderer::ResolveRenderItems(')
need(ordered(res, 'RepositionBitmapSubtitles(items, bars);', 'if (!m_lift.Idle())\n    LiftSubtitles(items);', 'm_subtitleArea = area;'),
     'pictures: after their own place, before the depth measured around them')
lift = body(src, 'void CRenderer::LiftSubtitles(')
need(lift.count('m_isBitmapSubtitle') == 2 and 'item.state.y -= move.up;' in lift and 'item.lifted = move.up;' in lift,
     'pictures: the subtitles alone, never a menu of the disc or its window')
need('+ s.height + item.lifted);' in body(src, 'std::optional<CRect> CRenderer::RenderHDROverlays('),
     'level 5: the own place of a picture above the controls too')
ass = body(src, 'std::shared_ptr<COverlay> CRenderer::ConvertLibass(')
need(ordered(ass, 'it->second->m_lifted == e.lift', 'if (static_cast<float>(img->dst_y) >= e.lift.from)',
             'img->dst_y -= static_cast<int>(e.lift.up);', 'COverlay::Create(', 'img->dst_y += static_cast<int>(e.lift.up);',
             'overlay->m_lifted = e.lift;'),
     'text: its picture made again where its place is another, and the list of libass given back as it was')
need('IsWindowVisible(CGUIDialogPlayerProcessInfo::WindowOfHades())' in body(src, 'bool PagesOverVideo()') and
     ordered(prep, 'm_positionIsPlayers && PagesOverVideo();', 'std::unique_lock lock(m_section);',
             'if (std::exchange(m_covered, covered) != covered)\n    doMarkDirty = true;') and
     'item.covered = m_covered && (o->m_isBitmapSubtitle ||' in res and
     src.count('if (!item.covered)\n      item.overlay->Render(item.state);') == 2,
     'under the pages of the player information no subtitle is drawn, picture or text, and a menu of the disc is')
need('VARIABLE = "HadesSubtitlesAbove"' in open(V + 'SubtitleLift.h', encoding='utf-8').read(), 'the name of the variable')
need('SubtitleLift.h' in open(V + 'CMakeLists.txt', encoding='utf-8').read(), 'the header in the list of the build')


def skin(name, path, wanted):
    var = [v for v in ET.parse(path).getroot().iter('variable') if v.get('name') == 'HadesSubtitlesAbove']
    need(len(var) == 1, name + ': the variable, once')
    if len(var) != 1:
        return
    rows = [(v.get('condition'), v.text) for v in var[0]]
    need(rows[0][1] == '-' and all(w in (rows[0][0] or '') for w in (
        '!Window.IsActive(fullscreenvideo)', 'Window.IsVisible(playerprocessinfo)', 'Window.IsVisible(sliderdialog)',
        'Window.IsVisible(pvrosdchannels)')), name + ': first, nothing where another window has the place of the controls')
    need(all(c for c, _ in rows), name + ': nothing without a condition')
    need([t for _, t in rows[1:]] == wanted, name + ': where the controls begin (found %s)' % [t for _, t in rows[1:]])


skin('Estuary', os.path.join(K, 'addons/skin.estuary/xml/Variables.xml'), ['480', '610', '880', '900'])
if len(sys.argv) > 2:
    H = sys.argv[2]
    skin('Hades', os.path.join(H, 'Includes_HadesPlayback.xml'), ['572', '516', '634', '780', '828', '890', '1036'])
    t = open(os.path.join(H, 'Includes_HadesPlayback.xml'), encoding='utf-8').read()
    b = open(os.path.join(H, 'DialogSeekBar.xml'), encoding='utf-8').read()
    # (the slider of the film: 190 from the foot, 61 down in it, and up with the controls)
    place = re.search(r'name="HadesOsdPlace">\s*<animation effect="slide" end="0,(-\d+)"', t)
    need(place is not None and '<height>190</height>' in b and b.count('<top>61</top>') >= 3 and
         abs(1080 - 190 + 61 + int(place.group(1)) - 828) <= 2, 'Hades: 828 is the slider of the film')
print('SUBTITLELIFT-SRC FAILED (%d)' % len(fails) if fails else 'SUBTITLELIFT-SRC PASSED')
sys.exit(1 if fails else 0)
