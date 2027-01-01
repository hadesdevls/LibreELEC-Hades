# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""back_stops.py <Kodi source>: Back over a video on the whole screen, where it is asked to stop it.

What it does in everything that can be on the screen, and that nothing changes without the setting; which keys are Back, as
the keymaps of Kodi send them; and that what is open over the video is asked first. Each of the changes listed below must be
seen."""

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
  for (int bits = 0; bits < 64; ++bits)
    for (const auto since : {std::chrono::steady_clock::duration(1s), std::chrono::steady_clock::duration::max()})
    {
      const Now now{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0, (bits & 16) != 0, (bits & 32) != 0, since};
      const Does does = What(now);
      const bool asks = now.asked && !now.live && !now.alone;
      Is("it does something that nobody asked for", (does == Does::AS_ALWAYS) == !asks);
      Is("the film stops with a time half typed", !asks || (does == Does::FORGET_TIME) == now.time);
      Is("a menu over the film is not closed first, or for ever", !asks || now.time || (does == Does::CLOSE_MENU) == (now.menu && now.film && since > 3s));
    }
  Is("a film goes on behind the menus", What({.asked = true}) == Does::STOP);
  Is("the main menu of a disc goes on behind them", What({.asked = true, .menu = true}) == Does::STOP);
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
    'it stops without the setting': (RULE, '!now.asked || ', ''),
    'a channel stops': (RULE, 'now.live || ', ''),
    'a film on a display of its own stops': (RULE, ' || now.alone', ''),
    'the time that is typed is lost with the film': (RULE, '  if (now.time)\n', '  if (false)\n'),
    'a menu over the film stops it': (RULE, 'now.menu && now.film &&', 'false &&'),
    'the main menu is closed for ever': (RULE, 'now.menu && now.film &&', 'now.menu &&'),
    'nobody leaves a disc that does not close it': (RULE, ' && now.since > std::chrono::seconds(3)', ''),
    'Tab is Back': (RULE, '  return action == ACTION_SHOW_GUI &&\n         (', '  return action == ACTION_SHOW_GUI ||\n         ('),
    'Escape is not': (RULE, 'XBMCVK_ESCAPE', 'XBMCVK_TAB'),
    'the card of the next episode is not asked first': (WINDOW, '  if (Back(action))\n    return true;\n', ''),
    'the setting is not looked at': (WINDOW, '.asked = CServiceBroker::GetSettingsComponent()->GetSettings()->GetBool(\n           CSettings::SETTING_VIDEOPLAYER_HADESBACKSTOPS)', '.asked = true'),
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
            'CSettings::SETTING_VIDEOPLAYER_HADESBACKSTOPS', '.live = g_application.CurrentFileItem().IsLiveTV()', '.menu = player->IsInMenu()',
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
