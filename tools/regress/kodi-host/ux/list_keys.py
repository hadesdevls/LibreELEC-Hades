#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""list_keys.py <Kodi source>: a list tells its window of every key that it does not know (CGUIBaseContainer::OnClick()).

The windows of Hades that have one, and the power menu, are to take the OK of the remote control and the click of the mouse,
and to leave the others for Kodi: the volume, a screenshot. The queue of the music has a menu for each song as well. Their
OnMessage(), and what that one calls, is taken from the source and driven here.
Each of the changes listed below must make the same checks fail."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

WINDOWS = {  # what it does when it is pressed, said by "did"
    'HadesEars': 'constexpr int LIST = 50; constexpr static int CARDS = 60, NO_DIFFERENCE = 61; struct Row { std::function<void()> act; }; '
                 'std::vector<Row> m_rows{{[this] { ++did; }}}; void Answer(int) { ++did; }',
    'HadesMeasure': 'constexpr static int LIST = 50; struct Row { std::function<void()> act; }; Row row{[this] { ++did; }}; '
                    'const Row* Focused() const { return &row; }',
    'HadesMeter': 'int List() const { return 50; } void Choose(int) { ++did; }',
    'ButtonMenu': 'void Close() { ++did; }',
    'HadesQueue': '''inline static CGUIDialogHadesQueue* self; CGUIDialogHadesQueue() { self = this; }
  struct PLAYLIST { enum class Id { TYPE_NONE, TYPE_MUSIC }; };
  struct Player { PLAYLIST::Id GetCurrentPlaylist() { return {}; } void SetCurrentPlaylist(PLAYLIST::Id) {} void Play(int, const char*) { ++self->did; } };
  struct CServiceBroker { static Player& GetPlaylistPlayer() { static Player player; return player; } };
  struct MUSIC_UTILS { enum class QueuePosition { POSITION_BEGIN, POSITION_END }; static void QueueItem(int, QueuePosition) { ++self->did; } };
  enum { ID_SONGS = 50, ID_MORE = 51, ID_OUTSIDE = 53 }; enum class Part { LYRICS, SONGS }; inline static const char* const NAMES[] = {"lyrics", "queue"};
  struct Row { int song; }; struct List { std::vector<Row*> rows{new Row}; } m_songs, m_more; int m_playing = 3; Part m_part;
  static bool Clicked(Part, int) { return false; } int Selected(List&) { return 0; } void Controls() { ++did; } void SongMenu(int) { ++did; }
  void MoreMenu(int) { ++did; } void Remove(int) { ++did; } void Move(int, int) { ++did; } bool OnSong(int action, int row); bool OnMore(int action, int row);''',
}
MORE = {'HadesQueue': ('OnSong', 'OnMore')}  # what OnMessage() asks of the window itself
FOLDERS = {'HadesQueue': 'xbmc/music/dialogs'}
STUB = '''#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
enum { GUI_MSG_CLICKED = 1, GUI_MSG_ITEM_SELECTED, GUI_MSG_WINDOW_INIT, ACTION_SELECT_ITEM = 7, ACTION_VOLUME_UP = 88, ACTION_TAKE_SCREENSHOT = 85,
       ACTION_CONTEXT_MENU = 117, ACTION_MOUSE_LEFT_CLICK = 100, ACTION_MOUSE_RIGHT_CLICK, ACTION_DELETE_ITEM, ACTION_MOVE_ITEM_UP,
       ACTION_MOVE_ITEM_DOWN, ACTION_QUEUE_ITEM, ACTION_QUEUE_ITEM_NEXT };
struct CGUIMessage
{
  int message, sender, to, param1;
  CGUIMessage(int m, int s, int t, int p = 0) : message(m), sender(s), to(t), param1(p) {}
  int GetMessage() const { return message; }
  int GetSenderId() const { return sender; }
  int GetParam1() const { return param1; }
  std::string GetStringParam() const { return ""; }
};
struct Base
{
  int did = 0;
  int GetID() const { return 9; }
  bool OnMessage(CGUIMessage&) { return false; }
};
using CGUIDialogHadesOverlay = Base;
using CGUIDialog = Base;
int failures = 0;
template<class W> void Check(const char* name, int list = 50, bool menu = false)
{
  const auto press = [name](int control, int action, bool acts)
  {
    W w;
    CGUIMessage message(GUI_MSG_CLICKED, control, 9, action);
    const bool taken = w.OnMessage(message);
    if (taken != acts || (w.did == 1) != acts || w.did > 1)
      std::printf("FAIL: %s, action %d of control %d: %s, did %d\\n", name, action, control, taken ? "taken" : "left", w.did),
          ++failures;
  };
  press(list, ACTION_SELECT_ITEM, true);
  press(list, ACTION_MOUSE_LEFT_CLICK, true);
  press(list, ACTION_CONTEXT_MENU, menu);
  for (const int action : {ACTION_VOLUME_UP, ACTION_TAKE_SCREENSHOT})
    press(list, action, false);
}
'''
KEYS = re.compile(r'&&\n\s+\((action == 0 \|\| )?(message\.GetParam1\(\)|action) == ACTION_SELECT_ITEM')
TAKES_ALL = '&& (true || (message.GetParam1() == ACTION_SELECT_ITEM)'
CHANGES = {name: (name, lambda body: KEYS.sub(TAKES_ALL, body, count=1)) for name in WINDOWS}
for name in MORE['HadesQueue']:  # each of its two lists leaves what it does not know by itself
    CHANGES[f'{name} of HadesQueue'] = ('HadesQueue', lambda body, name=name: re.sub(
        r'(?s)(::%s\(.*?    default:\n      return )false;' % name, r'\1true;', body, count=1))
del CHANGES['HadesQueue']
CHANGES['the cards of HadesEars'] = ('HadesEars', lambda body: TAKES_ALL.join(body.rsplit(KEYS.search(body)[0], 1)))


def program(bodies):
    parts = [STUB]
    for name, members in WINDOWS.items():
        parts.append('struct CGUIDialog%s : Base { %s bool OnMessage(CGUIMessage& message); };\n%s\n'
                     % (name, members.replace('constexpr int LIST', 'constexpr static int LIST'), bodies[name]))
    parts.append('int main()\n{\n%s  { CGUIDialogButtonMenu w; CGUIMessage m(GUI_MSG_CLICKED, 3, 9); if (!w.OnMessage(m) || w.did != 1) '
                 'std::puts("FAIL: a button of the power menu"), ++failures; }\n  return failures;\n}\n'
                 % ''.join('  Check<CGUIDialog%s>("%s");\n' % (n, n) for n in WINDOWS)
                 .replace('("HadesEars");', '("HadesEars");\n  Check<CGUIDialogHadesEars>("the cards of HadesEars", 60);')
                 .replace('("HadesQueue");', '("HadesQueue", 50, true);\n  Check<CGUIDialogHadesQueue>("the artist in HadesQueue", 51, true);'))
    return ''.join(parts)


def run(folder, bodies):
    source = folder / 'keys.cpp'
    source.write_text(program(bodies))
    subprocess.run(['g++', '-std=c++20', '-Wall', '-o', folder / 'keys', source], check=True)
    done = subprocess.run([folder / 'keys'], capture_output=True, text=True)
    return done.returncode, done.stdout


def main():
    bodies = {}
    for name in WINDOWS:
        text = (Path(sys.argv[1]) / FOLDERS.get(name, 'xbmc/dialogs') / f'GUIDialog{name}.cpp').read_text()
        asked = ('OnMessage', *MORE.get(name, ()))
        found = re.findall(r'^bool CGUIDialog%s::(?:%s)\(.*?^}$' % (name, '|'.join(asked)), text, re.M | re.S)
        if len(found) != len(asked):
            raise SystemExit(f'FAIL: OnMessage of {name}: {len(found)}')
        bodies[name] = '\n'.join(found)
    with tempfile.TemporaryDirectory() as folder:
        failures, said = run(Path(folder), bodies)
        print(said, end='')
        caught = 0
        for name, (window, change) in CHANGES.items():
            other = change(bodies[window])
            if other == bodies[window]:
                print(f'FAIL: the change of {name} no longer applies')
            elif run(Path(folder), {**bodies, window: other})[0]:
                caught += 1
            else:
                print(f'FAIL: nobody noticed the change of {name}')
    print(f'Keys of a list failures: {failures}/36\nChanges caught: {caught}/{len(CHANGES)}')
    return bool(failures) or caught != len(CHANGES)


if __name__ == '__main__':
    sys.exit(main())
