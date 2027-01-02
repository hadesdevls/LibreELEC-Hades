#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""second_screen_src.py <kodi tree> <Hades skin>: what is around the code that the other tests of this folder run, in the
sources: the setting and its reset, the action, the entry of the power menu in Estuary and in the Hades skin, and the film
alone on the first display (nothing of it while the setting is off, its mode never touched while the film plays).
One line per check, "ok: <check>" or "FAIL: <check>", then PASSED or FAILED."""
import os
import re
import sys
from xml.etree import ElementTree as ET

fails = 0


def read(name):
    return open(os.path.join(sys.argv[1], name), encoding='utf-8').read()


def check(name, ok):
    global fails
    fails += not ok
    print('%s: %s' % ('ok' if ok else 'FAIL', name))


def body(src, head):
    i = src.find(head)
    if i < 0:
        return ''
    i = src.index('{', i)
    depth = 0
    for j in range(i, len(src)):
        depth += (src[j] == '{') - (src[j] == '}')
        if depth == 0:
            return src[i:j + 1]
    return ''


def order(src, *parts):
    """each of these parts is there, one after the other"""
    at = -1
    for part in parts:
        at = src.find(part, at + 1)
        if at < 0:
            return False
    return True


settings = {s.get('id'): s for s in ET.parse(os.path.join(sys.argv[1], 'system/settings/settings.xml')).iter('setting')}
first, which = settings.get('videoscreen.hadessecondscreen'), settings.get('videoscreen.hadessecondoutput')
check('the setting is there, off by default', first is not None and first.findtext('default') == '0')
check('... with the same picture and the menus', first is not None and
      [(o.text, o.get('label')) for o in first.iter('option')] == [('0', '351'), ('1', '67535'), ('2', '67536')])
check('which display: the one that is connected by default', which is not None and not which.findtext('default'))
reset = read('xbmc/settings/DisplaySettings.cpp')
check('they go back with the reset of LibreELEC Hades', all('"videoscreen.%s",' % s in reset for s in
                                                            ('hadessecondscreen', 'hadessecondlast', 'hadessecondoutput')))
last = settings.get('videoscreen.hadessecondlast')
check('what it is turned on again as is kept, and not shown', last is not None and last.findtext('visible') == 'false' and
      [last.findtext(p) for p in ('default', './/minimum', './/maximum')] == ['1', '1', '2'])

check('the action has its name', '{"secondscreen", ACTION_SECOND_SCREEN},' in read('xbmc/input/actions/ActionTranslator.cpp'))
does = body(read('xbmc/application/Application.cpp'), 'bool CApplication::OnAction(const CAction &action)')
found = re.search(r'if \(action\.GetID\(\) == ACTION_SECOND_SCREEN\)\s*\{\s*'
                  r'CServiceBroker::GetWinSystem\(\)->ToggleSecondScreen\(\);\s*return true;', does)
check('the application does it before the windows, one of which is the power menu that is still closing',
      found and found.start() < does.find('if (CServiceBroker::GetGUI()->GetWindowManager().OnAction(action))'))
ids = re.findall(r'^constexpr const int (\w+) = (\d+);', read('xbmc/input/actions/ActionIDs.h'), re.M)
own = dict(ids).get('ACTION_SECOND_SCREEN')
check('... and a number of its own', own and [n for _, n in ids].count(own) == 1)
for skin, path in (('Estuary', os.path.join(sys.argv[1], 'addons/skin.estuary')), ('Hades', sys.argv[2])):
    entries = [i for i in ET.parse(os.path.join(path, 'xml/DialogButtonMenu.xml')).iter('item')
               if 'Action(secondscreen)' in [c.text for c in i.findall('onclick')]]
    check('the power menu of %s has it once, where there is another display' % skin, len(entries) == 1 and
          entries[0].findtext('label') == '$INFO[System.SecondScreenLabel]' and
          [c.text for c in entries[0].findall('onclick')] == ['Dialog.Close(shutdownmenu)', 'Action(secondscreen)'] and
          [c.text for c in entries[0].findall('visible')] == ['!String.IsEmpty(System.SecondScreenLabel)'])

    first = ET.parse(os.path.join(path, 'xml/VideoFullScreen.xml')).find('controls')[0]
    when = first.findtext('visible') or ''
    low = [int(c.findtext('top')) + int(c.findtext('height')) for c in first.iter('control') if c.get('type') == 'image']
    check('under the controls of %s, the subtitles of the copy of a second display are put out, and nowhere else' % skin,
          when.startswith('System.MenusOnSecondScreen + VideoPlayer.HasSubtitles + VideoPlayer.SubtitlesEnabled + [') and
          all(w in when for w in ('Window.IsVisible(videoosd)', 'Window.IsVisible(playerprocessinfo)', 'Player.ShowInfo')) and
          len(low) == 2 and max(low) == 1080)
    check('... and Kodi does not hide them with the control 0', [c.get('id') for c in first.iter('control')] == ['20', '21', '22'])

check('a skin can ask for it', '{"menusonsecondscreen",     SYSTEM_MENUS_ON_SECOND_SCREEN}' in read('xbmc/GUIInfoManager.cpp') and
      'case SYSTEM_MENUS_ON_SECOND_SCREEN: // Hades\n      value = KODI::GUILIB::CFilmAlone::Is();' in
      read('xbmc/guilib/guiinfo/SystemGUIInfo.cpp'))

application = read('xbmc/application/Application.cpp')
move = body(application, 'void CApplication::FrameMove(')
check('it is decided for each frame, before the windows are processed',
      order(move, 'DecideFilmAlone();', 'CFilmAlone::Is();', 'GetWindowManager().Process('))
render = body(application, 'void CApplication::Render()')
check('the first display has its frame before the menus are drawn', order(render, '.Flip(', '  if (filmAlone)\n    RenderMenus();'))
check('without it, the windows are drawn as always', re.search(
    r'else if \(guiWillRender\)\s*\{[^}]*GetWindowManager\(\)\.Render\(\)', render))
cleanup = body(application, 'void CApplication::PlaybackCleanup()')
check('a film that ends gives the first display back before its mode is touched',
      order(cleanup, 'DecideFilmAlone(true);', 'PreviousWindow') and cleanup.count('DecideFilmAlone') == 1)

second = read('xbmc/windowing/gbm/WinSystemGbmSecondScreen.cpp')
toggle = body(second, 'void CWinSystemGbmGLESContext::ToggleSecondScreen()')
told = body(second, 'void CWinSystemGbmGLESContext::TellSecondScreen(')
check('it is turned on again as it was, also after a restart and from anywhere', 'static' not in toggle and
      order(toggle, 'if (now != 0)', 'HADESSECONDLAST, now);', 'now != 0 ? 0 : settings->GetInt(CSettings::SETTING_VIDEOSCREEN_HADESSECONDLAST)') and
      order(told, 'if (setting != 0 && setting != m_secondShown)', 'HADESSECONDLAST, setting);', 'm_secondShown = setting;'))
orders, phone = read('xbmc/network/hadesweb/Orders.h'), read('xbmc/network/hadesweb/WebScreen.cpp')
check('a phone turns it on as either of them', 'Rule{Op::SCREEN_SECOND, Level::PICTURE, Arg::NUMBER, Needs::NOTHING, 0, 2}' in orders and
      'HADESSECONDSCREEN, show);' in body(phone, 'void Second('))
decide = body(second, 'void CWinSystemGbmGLESContext::DecideFilmAlone(')
check('nothing of it while the second display has no menus', re.search(
    r'if \(!was && \(ended \|\| !m_second \|\| !m_second->HasMenus\(\)\)\)\s*return;', decide) and
      decide.index('return;') < decide.index('GetGfxContext()'))
check('the menu of a disc that shows it with no video is on the first display too',
      'facts.picture = player->IsRenderingVideo() || player->IsInMenu();' in decide)
graphic = read('xbmc/windowing/GraphicContext.cpp')
held = body(graphic, 'void CGraphicContext::SetFullScreenVideo(')
check('no window takes the first display out of the mode of the film', order(
    held, 'if (m_fullScreenVideoHeld && m_bFullScreenVideo)\n    return;', 'm_bFullScreenVideo = bOnOff;'))
hold = re.sub(r'//.*', '', body(graphic, 'void CGraphicContext::HoldFullScreenVideo('))
check('... nor do the menus when they come back to it', hold and 'SetVideoResolution' not in hold and
      hold.count('SetFullScreenVideo(') == 1 and order(hold, 'if (hold)', 'SetFullScreenVideo(true);', 'return;'))
check('a subtitle that changes is drawn again though no window is', 'CFilmAlone::Mark()' in
      read('xbmc/cores/VideoPlayer/VideoRenderers/OverlayRenderer.cpp'))
dim = body(read('xbmc/windows/GUIWindowScreensaverDim.cpp'), 'void CGUIWindowScreensaverDim::Render()')
check('the film among the menus is not dimmed once more', order(
    dim, 'if (KODI::GUILIB::CFilmAlone::Menus())', 'CFilmAlone::Dim(', 'else', 'CGUITexture::DrawQuad(rect, color);') and
      'menus.dim = KODI::GUILIB::CFilmAlone::Dimmed();' in second)
print('FAILED (%d)' % fails if fails else 'PASSED')
