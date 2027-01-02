# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""back_stops.py <Kodi source>: Back over a video on the whole screen, where it is asked to pause it or to stop it.

What it does in everything that can be on the screen, and that nothing changes without the setting; which keys are Back, as
the keymaps of Kodi send them; that what is open over the video is asked first; when a video that it paused goes on again;
and that the choice of 3.1 is kept. Each of the changes listed below must be seen."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

RULE, WINDOW = 'xbmc/video/BackStops.h', 'xbmc/video/windows/GUIWindowFullScreen.cpp'
KEYS = {'backspace': 'XBMCVK_BACK', 'browser_back': 'XBMCVK_BROWSER_BACK', 'escape': 'XBMCVK_ESCAPE'}
CHECKS = r'''
#include "video/BackStops.h"
#include <cstdio>
using namespace KODI::VIDEO::BACK;
using namespace std::chrono_literals;
int bad, total;
void Is(const char* what, bool ok) { ++total; if (!ok) ++bad, std::fprintf(stderr, "Back stops: %s\n", what); }
int main()
{
  for (int bits = 0; bits < 192; ++bits)
    for (const auto since : {std::chrono::steady_clock::duration(1s), std::chrono::steady_clock::duration::max()})
    {
      const Now now{static_cast<Wish>(bits >> 6), (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0, (bits & 16) != 0, (bits & 32) != 0, since};
      const Does does = What(now);
      const bool asks = now.wish != Wish::GOES_ON && !now.live && !now.alone;
      const bool menu = now.menu && now.film && since > 3s;
      Is("it does something that nobody asked for", asks || does == Does::AS_ALWAYS);
      Is("what is paused, or cannot be, does not get to the menus", !asks || now.time || menu || now.wish == Wish::STOPS || (does == (now.waits ? Does::AS_ALWAYS : Does::PAUSE)));
      Is("stopping is not stopping", !asks || now.time || menu || now.wish == Wish::PAUSES || does == Does::STOP);
      Is("the film stops with a time half typed", !asks || (does == Does::FORGET_TIME) == now.time);
      Is("a menu over the film is not closed first, or for ever", !asks || now.time || (does == Does::CLOSE_MENU) == menu);
    }
  Is("a film goes on behind the menus", What({.wish = Wish::STOPS}) == Does::STOP && What({.wish = Wish::PAUSES}) == Does::PAUSE);
  Is("the main menu of a disc goes on behind them", What({.wish = Wish::STOPS, .menu = true}) == Does::STOP && What({.wish = Wish::PAUSES, .menu = true}) == Does::PAUSE);
  // What the setting of 3.1 says is what the new one begins with, and a build of then finds its own
  Is("the choice of 3.1 is another", FromOld(true) == 2 && FromOld(false) == 0 && ToOld(2) && ToOld(1) && !ToOld(0) && ToOld(FromOld(true)) && !ToOld(FromOld(false)));
  Is("the one that was left paused does not go on", GoesOn(90min, 90min) && GoesOn(90min, 90min + 400ms) && GoesOn(90min, 90min - 400ms));
  Is("one that somebody paused elsewhere goes on", !GoesOn(90min, 90min + 1s) && !GoesOn(90min, 90min - 1s) && !GoesOn(90min, 0ms));
  Is("Back is not Back", IsBack(ACTION_NAV_BACK, 0) && IsBack(ACTION_PREVIOUS_MENU, 0));
  Is("another key is Back", !IsBack(ACTION_SELECT_ITEM, KEY_VKEY | XBMCVK_ESCAPE) && !IsBack(ACTION_STOP, 0));
  // (the mouse, a remote control over the network, and the keys of the whole screen have no key of these)
  Is("the change of screen is Back", !IsBack(ACTION_SHOW_GUI, 0) && !IsBack(ACTION_SHOW_GUI, KEY_VKEY | XBMCVK_TAB));
  for (const unsigned int key : {MAPPED})
    Is("a key that the keymap has for Back is not", IsBack(ACTION_SHOW_GUI, KEY_VKEY | key));
  std::printf("Back stops failures: %d/%d\n", bad, total);
  return bad != 0;
}
'''
CHANGES = {
    'it stops without the setting': (RULE, 'now.wish == Wish::GOES_ON || ', ''),
    'it always pauses': (RULE, '  if (now.wish == Wish::STOPS)\n    return Does::STOP;\n', ''),
    'it always stops': (RULE, 'return now.waits ? Does::AS_ALWAYS : Does::PAUSE;', 'return Does::STOP;'),
    'it is paused twice, or what cannot wait is asked to': (RULE, 'now.waits ? Does::AS_ALWAYS : Does::PAUSE', 'Does::PAUSE'),
    'who had it stop has it go on': (RULE, 'stops ? Wish::STOPS : Wish::GOES_ON', 'stops ? Wish::PAUSES : Wish::GOES_ON'),
    'a build of then goes on with it': (RULE, 'wish != static_cast<int>(Wish::GOES_ON)', 'wish == static_cast<int>(Wish::STOPS)'),
    'it goes on where somebody else left it': (RULE, 'now - left < std::chrono::seconds(1) && ', ''),
    'it never goes on': (WINDOW, '      GoOn();\n', ''),
    'another video goes on': (WINDOW, ' && paused == g_application.CurrentFileItem().GetPath()', ''),
    'it goes on again each time': (WINDOW, 'std::exchange(m_paused, {})', 'm_paused'),
    'the menus without their sounds': (WINDOW, '      CServiceBroker::GetGUI()->GetAudioManager().Enable(true);\n', ''),
    'a channel stops': (RULE, 'now.live || ', ''),
    'a film on a display of its own stops': (RULE, ' || now.alone', ''),
    'the time that is typed is lost with the film': (RULE, '  if (now.time)\n', '  if (false)\n'),
    'a menu over the film stops it': (RULE, 'now.menu && now.film &&', 'false &&'),
    'the main menu is closed for ever': (RULE, 'now.menu && now.film &&', 'now.menu &&'),
    'nobody leaves a disc that does not close it': (RULE, ' && now.since > std::chrono::seconds(3)', ''),
    'Tab is Back': (RULE, '  return action == ACTION_SHOW_GUI &&\n         (', '  return action == ACTION_SHOW_GUI ||\n         ('),
    'Escape is not': (RULE, 'XBMCVK_ESCAPE', 'XBMCVK_TAB'),
    'the card of the next episode is not asked first': (WINDOW, '  if (Back(action))\n    return true;\n', ''),
    'the setting is not looked at': (WINDOW, 'CSettings::SETTING_VIDEOPLAYER_HADESBACK)', 'CSettings::SETTING_VIDEOPLAYER_HADESBACKSTOPS)'),
    'it only leaves': (WINDOW, 'CAction(ACTION_STOP)', 'CAction(ACTION_SHOW_GUI)'),
}


def mapped(tree):
    """The keys of the keyboard that leave the video, but for those of the whole screen."""
    text = (tree / 'system/keymaps/keyboard.xml').read_text(encoding='utf-8')
    found = set()
    for window in ('FullscreenVideo', 'VideoMenu'):
        part = re.sub(r'<!--.*?-->', '', text[text.index(f'<{window}>'):text.index(f'</{window}>')], flags=re.S)
        found |= {key for key in re.findall(r'<(\w+)>fullscreen</', part, re.I) if key != 'tab'}
    if found != set(KEYS):
        raise ValueError(f'the keys that leave the video are others: {sorted(found)}')
    return ', '.join(KEYS[key] for key in sorted(found))


def failures(tree, edit=None):
    texts = {name: (tree / name).read_text(encoding='utf-8') for name in (RULE, WINDOW)}
    if edit:
        name, old, new = edit
        if texts[name].count(old) != 1:
            raise ValueError(f'expected once in {name}: {old!r}')
        texts[name] = texts[name].replace(old, new)
    window = texts[WINDOW]
    first = [window.find(word) for word in ('CGUIDialogHadesScopes::Dismiss(true)', 'CGUIDialogHadesNext::OnPlayerAction(action)',
                                            'CGUIDialogHadesPause::OnPlayerAction(action)', '  if (Back(action))\n    return true;\n',
                                            '  switch (action.GetID())\n')]
    if -1 in first or first != sorted(first) or any(word not in window for word in (
            'CSettings::SETTING_VIDEOPLAYER_HADESBACK)', '.waits = player->IsPaused() || !player->CanPause()', '      GoOn();\n',
            'std::exchange(m_paused, {})', 'player->IsPaused() && paused == g_application.CurrentFileItem().GetPath() &&\n      VIDEO::BACK::GoesOn(',
            '      player->SetPlaySpeed(0);\n      CServiceBroker::GetGUI()->GetAudioManager().Enable(true);\n', '.live = g_application.CurrentFileItem().IsLiveTV()', '.menu = player->IsInMenu()',
            '.film = CServiceBroker::GetDataCacheCore().GetDiscTopMenu()', 'return g_application.OnAction(CAction(ACTION_STOP));',
            'return player->OnAction(CAction(ACTION_DISC_POPUP_MENU));')):
        if not edit:
            print('Back stops: the window of the video does not ask it, or does so before what is open over it')
        return 1
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'video').mkdir()
        (work / 'video/BackStops.h').write_text(texts[RULE], encoding='utf-8')
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-w' if edit else '-Werror', '-I', work, '-I', tree / 'xbmc', '-x', 'c++',
                        '-', '-o', work / 'back'], input=CHECKS.replace('MAPPED', mapped(tree)), text=True, check=True)
        return subprocess.run([work / 'back'], capture_output=edit is not None).returncode


if __name__ == '__main__':
    root = Path(sys.argv[1]).resolve()
    code = failures(root)
    if code or '--quick' in sys.argv:
        sys.exit(code)
    missed = [name for name, edit in CHANGES.items() if not failures(root, edit)]
    for name in missed:
        print('NOT SEEN: ' + name)
    print(f'Changes caught: {len(CHANGES) - len(missed)}/{len(CHANGES)}')
    sys.exit(1 if missed else 0)
