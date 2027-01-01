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


# The GUI already contains text and SDR bitmaps. A separate PQ pass can
# invalidate that frame and force a second composite even when empty.
hdr = body(src, 'std::optional<CRect> CRenderer::RenderHDROverlays(')
need(hdr.count('ResolveRenderItems(') == 1 and
     ordered(hdr, 'auto items = ResolveRenderItems(idx, true);', 'if (!items.empty() && beforeDraw)',
             'beforeDraw();', 'for (auto& item : items)', 'item.overlay->Render(item.state);'),
     'only resolved HDR overlays need their own pass')
render = body(open(V + 'RenderManager.cpp', encoding='utf-8').read(), 'void CRenderManager::Render(')
need(ordered(render, 'm_overlays.HasVisibleOverlay(', 'BeginDVBridgeHDROverlays();',
             'if (dvWindow->DeferDVBridgeHDROverlays())', 'beforeDraw = begin;', 'else',
             'begin();', 'm_overlays.RenderHDROverlays(m_presentsource, beforeDraw);',
             'if (dvOverlays)', 'EndDVBridgeHDROverlays('),
     'pair the HDR target with the actual overlay pass')
gbm = open(os.path.join(K, 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp'), encoding='utf-8').read()
defer = body(gbm, 'bool CWinSystemGbmGLESContext::DeferDVBridgeHDROverlays()')
need(ordered(defer, 'if (!m_outputHandover.HoldsOutput() || !m_dvFrame || !m_dvBridge || m_dvMenus ||',
             '!m_dvBridge->GuiInPlace())', 'return false;', 'if (m_dvBridge->LowLatency())',
             'return true;', 'm_dvBridge->CanCoverInPlace() && m_guiFbo.IsValid() && m_guiFbo.IsBound()',
             'm_guiWillRender ? m_guiPassElements != 0', 'm_guiReusing && !m_guiFboClean',
             '!(m_DRM && m_DRM->GetVideoPlane() && m_DRM->GetGuiPlane())'),
     'defer in-place video only, with a measurable GUI in standard Dolby Vision')
pack = body(open(V + 'DVBridgeGLES.cpp', encoding='utf-8').read(), 'bool CDVBridgeGLES::Pack(')
need(pack.count('m_packed = pack(') == 2 and
     ordered(pack, 'const bool packerGui = dvbridge_render_gui_in_place(m_renderer);',
             'const bool sourceGui = packerGui && !m_lowLatencyOn && dvbridge_render_source(m_renderer, nullptr);',
             'm_packed = pack(mode);', 'if (!m_packed && packerGui &&',
             'sourceGui ? !dvbridge_render_can_gui_in_place(m_renderer) : !dvbridge_gl_packer_gui(m_packer)',
             'const bool retry = sourceGui ? GuiInPlace() : dvbridge_gl_take_gui_retry(m_packer);',
             'if (retry && redrawGui && CompletePicture() && !GuiInPlace() && redrawGui())',
             'm_packed = pack(DVBRIDGE_COVER_NONE);', 'if (!m_packed)', 'TakeStaleGLErrors(',
             'if (!m_packed)', 'return Fail("transport-packing");'),
     'one retry with the GUI and the original picture without consuming the subtitle edges twice')
source = open(os.path.join(K, 'tools/dvbridge/dvbridge_source.c'), encoding='utf-8').read()
need(ordered(body(source, 'bool dvbridge_source_pack('),
             'if (p->inplace && layer && params->affine)', 'glUseProgram(p->pack_gui);',
             'const bool ok = dvbridge_gl_gui_restore(&state, &p->inplace);',
             'if (!ok)', 'p->inplace_failed = true;', 'return ok;') and
     ordered(body(source, 'bool dvbridge_source_complete('),
             'if (p && p->inplace)', 'p->inplace = false;', 'draw_picture('),
     'the source packer can still draw the entire picture after its GUI program fails')
gl = open(os.path.join(K, 'tools/dvbridge/dvbridge_gl_pack.c'), encoding='utf-8').read()
check = body(gl, 'bool dvbridge_gl_gui_restore(')
need(ordered(check, 'const GLenum draw = glGetError();', 'dvbridge_gl_state_restore(state);',
             'const bool restored = glGetError() == GL_NO_ERROR;',
             '*retry = restored && (draw == GL_INVALID_ENUM || draw == GL_INVALID_VALUE ||',
             'draw == GL_INVALID_OPERATION);', 'return restored && draw == GL_NO_ERROR;') and
     ordered(gl, 'if (gui)', 'return dvbridge_gl_gui_restore(&state, &p->gui_retry);') and
     ordered(body(gl, 'bool dvbridge_gl_take_gui_retry('), 'if (!p || !p->gui_failed || !p->gui_retry)',
             'return false;', 'p->gui_retry = false;', 'return true;'),
     'retry only a rejected GUI command after a clean restore, once')
present = body(gbm, 'void CWinSystemGbmGLESContext::PresentRender(')
blend = body(gbm, 'void CWinSystemGbmGLESContext::CompositeGui()')
need(ordered(present, 'const auto redrawGui = [this, gui = m_dvGuiOver]', 'if (!gui || !m_dvFrame',
             'm_dvGuiRetry = true;', 'CompositeGui();', 'std::exchange(m_dvGuiOver, false)',
             'return drawn && m_dvFrame && glGetError() == GL_NO_ERROR;',
             'true, cover, redrawGui)', 'DVBridgeFrameShown(presented,') and
     ordered(blend, 'const bool retry = std::exchange(m_dvGuiRetry, false);', 'if (!retry)',
             'm_guiVideoLast = m_guiVideoNow;', 'if (!target)', 'if (!retry)', 'DVBridgeFrameShown(false,'),
     'do not advance or count the same frame twice on a failed redraw')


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


def card(name, path):
    """The card of the next episode, and the button that skips the intro: the lines end 12 above the top of each"""
    controls = ET.parse(path).getroot().find('controls')
    tops = [(c.get('type'), c.findtext('top')) for c in controls if c.findtext('top')]
    need(tops == [('group', str(818 + 12)), ('grouplist', str(946 + 12))],
         name + ': 818 and 946 are the card and the button of the next episode (found %s)' % tops)


skin('Estuary', os.path.join(K, 'addons/skin.estuary/xml/Variables.xml'), ['480', '610', '880', '900', '946', '818'])
card('Kodi', os.path.join(K, 'system/hades/overlays/DialogHadesNext.xml'))
if len(sys.argv) > 2:
    H = sys.argv[2]
    card('Hades', os.path.join(H, 'DialogHadesNext.xml'))
    skin('Hades', os.path.join(H, 'Includes_HadesPlayback.xml'), ['572', '516', '634', '780', '828', '890', '1036', '946', '818'])
    t = open(os.path.join(H, 'Includes_HadesPlayback.xml'), encoding='utf-8').read()
    b = open(os.path.join(H, 'DialogSeekBar.xml'), encoding='utf-8').read()
    # (the slider of the film: 190 from the foot, 61 down in it, and up with the controls)
    place = re.search(r'name="HadesOsdPlace">\s*<animation effect="slide" end="0,(-\d+)"', t)
    need(place is not None and '<height>190</height>' in b and b.count('<top>61</top>') >= 3 and
         abs(1080 - 190 + 61 + int(place.group(1)) - 828) <= 2, 'Hades: 828 is the slider of the film')
print('SUBTITLELIFT-SRC FAILED (%d)' % len(fails) if fails else 'SUBTITLELIFT-SRC PASSED')
sys.exit(1 if fails else 0)
