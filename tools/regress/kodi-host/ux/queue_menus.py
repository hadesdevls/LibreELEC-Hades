#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""queue_menus.py <Kodi source>: the menus of the sheet beside the cover (GUIDialogHadesQueue.cpp): each thing that they say
does what it says, with the queue as it is when the menu closes. And how the sheet gives way to the window of the lyrics.

SongMenu(), Move(), Remove(), MoreMenu() and Show() are taken from the source and driven here, with a menu that answers as that of Kodi:
Show() tells the place of what was chosen, ShowAndGetChoice() its number. No window opens while there is a dialog, and
ActivateWindow() of a dialog comes back when it is closed.
Each of the changes listed below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

TAKEN = ('Show', 'Remove', 'Move', 'SongMenu', 'MoreMenu')
STUB = r'''#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>
@LOGIC@
using namespace KODI;
using namespace KODI::MUSIC;
using CFileItem = std::string;
using Songs = std::vector<std::shared_ptr<CFileItem>>;
enum { WINDOW_MUSIC_PLAYLIST = 10500, WINDOW_DIALOG_HADES_LYRICS, WINDOW_DIALOG_HADES_QUEUE, GUI_MSG_PLAYLIST_CHANGED = 1 };
struct CFileItemList : Songs { bool IsEmpty() const { return empty(); } };
struct CGUIMessage { CGUIMessage(int, int, int) {} };
int window, told;
struct PLAYLIST { enum class Id { TYPE_NONE, TYPE_MUSIC }; };
struct Queue { Songs songs; void Swap(int a, int b) { std::swap(songs.at(a), songs.at(b)); } };
struct Player  // (as PlayListPlayer.cpp: what plays goes with its song)
{
  Queue queue;
  int playing = 1, played = -1;
  Queue& GetPlaylist(PLAYLIST::Id) { return queue; }
  void SetCurrentPlaylist(PLAYLIST::Id) {}
  void SetCurrentItemIdx(int at) { playing = at; }
  void Play(int at, const char*) { playing = played = at; }
  void Swap(PLAYLIST::Id, int a, int b) { queue.Swap(a, b); playing = playing == a ? b : playing == b ? a : playing; }
  void Remove(PLAYLIST::Id, int at) { queue.songs.erase(queue.songs.begin() + at); playing -= at <= playing; }
  void Insert(PLAYLIST::Id, const Songs& more, int at) { queue.songs.insert(queue.songs.begin() + at, more.begin(), more.end()); }
} player;
std::string did;            // what became of the windows
bool sheet, files;          // the sheet is open; the skin has its files
struct Dialog { std::string name; void Open(bool wait, const std::string& param) { did += name + ":" + param + (wait ? " and waits" : ""); } } lyrics{"lyrics"}, queue{"queue"};
struct CGUIDialogHadesQueue;
struct Windows
{
  void ActivateWindow(int which, const std::string& param = "") { which != WINDOW_MUSIC_PLAYLIST ? GetDialog(which)->Open(true, param) : void(window = sheet ? -1 : which); }
  void SendMessage(const CGUIMessage&) { ++told; }
  Dialog* GetDialog(int which) { return which == WINDOW_DIALOG_HADES_LYRICS ? &lyrics : &queue; }
  template<class W> W* GetWindow(int) { static W window; return &window; }
} windows;
struct Skin { bool HasSkinFile(const std::string& name) const { did += name.substr(11, 5) + " "; return files; } };
struct Gui { Windows& GetWindowManager() { return windows; } std::shared_ptr<Skin> GetSkinInfo() { return std::make_shared<Skin>(); } } gui;
struct CServiceBroker { static Player& GetPlaylistPlayer() { return player; } static Gui* GetGUI() { return &gui; } };
struct Party { bool on = false; int added = 0; void OnSongChange() {} bool IsEnabled() { return on; } void AddUserSongs(const Songs&, bool) { ++added; } } g_partyModeManager;
struct MUSIC_UTILS
{
  enum class QueuePosition { POSITION_BEGIN, POSITION_END };
  static void QueueItem(const std::shared_ptr<CFileItem>& song, QueuePosition where) { player.Insert({}, {song}, where == QueuePosition::POSITION_BEGIN ? player.playing + 1 : int(player.queue.songs.size())); }
  static bool GetItemsForPlayList(const std::shared_ptr<CFileItem>& song, CFileItemList& songs) { songs.push_back(song); return true; }
};
struct CContextButtons : std::vector<std::pair<unsigned int, int>> { void Add(unsigned int number, int text) { emplace_back(number, text); } };
int press;                  // the text that is pressed, 0 for none
void (*meanwhile)();        // what happens while the menu is open
std::vector<int> offered;
struct CGUIDialogContextMenu
{
  static int Show(const CContextButtons& menu, int = 0, const std::shared_ptr<CFileItem>& = {})
  {
    offered.clear();
    int at = -1;
    for (const auto& [number, text] : menu)
    {
      if (text == press)
        at = int(offered.size());
      offered.push_back(text);
    }
    if (meanwhile)
      meanwhile();
    return at;
  }
  static int ShowAndGetChoice(const CContextButtons& menu, const std::shared_ptr<CFileItem>& = {}) { const int at = Show(menu); return at < 0 ? -1 : int(menu[at].first); }
};
struct CGUIDialogHadesQueue
{
  struct Row { std::shared_ptr<CFileItem> song; };
  struct List { std::vector<std::shared_ptr<Row>> rows; } m_songs, m_more;
  int m_playing = -2, focus = -1;
  using Part = QUEUE::Part;
  static bool Show(Part from, Part to);
  void Set(Part part) { did += "part " + std::to_string(int(part)); }
  void Close(bool now) { sheet = !now; }
  int Playing() { return player.playing; }
  void Mark(int playing) { m_playing = playing; }
  void Select(const List&, int row) { focus = row; }
  int RowOf(const List& list, const std::shared_ptr<Row>& row) const { for (size_t i = 0; i < list.rows.size(); ++i) if (list.rows[i] == row) return int(i); return -1; }
  void FillSongs()
  {
    auto before = m_songs.rows;
    m_songs.rows.clear();
    for (const auto& song : player.queue.songs)
    {
      std::shared_ptr<Row> same;
      for (const auto& row : before)
        if (row->song == song)
          same = row;
      m_songs.rows.push_back(same ? same : std::make_shared<Row>(Row{song}));
    }
    Mark(Playing());
  }
  static std::shared_ptr<CFileItem> Named(const Row& row) { return row.song; }
  void Remove(int row); void Move(int row, int to); void SongMenu(int row); void MoreMenu(int row);
};
constexpr const char* NAMES[] = {@NAMES@};
@TAKEN@
int failures, checks;
void Is(const char* what, const std::string& is, const std::string& wanted)
{
  ++checks;
  if (is != wanted)
    ++failures, std::printf("%s: [%s], not [%s]\n", what, is.c_str(), wanted.c_str());
}
CGUIDialogHadesQueue Fresh()
{
  player = {}; g_partyModeManager = {}; window = 0; meanwhile = nullptr; ::sheet = true;
  for (const char* name : {"a", "b", "c", "d", "e"})
    player.queue.songs.push_back(std::make_shared<CFileItem>(name));
  CGUIDialogHadesQueue sheet;
  sheet.m_more.rows.push_back(std::make_shared<CGUIDialogHadesQueue::Row>(CGUIDialogHadesQueue::Row{std::make_shared<CFileItem>("z")}));
  sheet.FillSongs();
  return sheet;
}
// The queue, with a star after the one that plays, and the row with the focus after a colon
std::string Now(const CGUIDialogHadesQueue& sheet, bool focus = true)
{
  std::string text;
  for (size_t i = 0; i < player.queue.songs.size(); ++i)
    text += *player.queue.songs[i] + (int(i) == player.playing ? "*" : "");
  return focus ? text + ":" + std::to_string(sheet.focus) : text;
}
std::string Song(int row, int text, void (*other)() = nullptr) { auto sheet = Fresh(); press = text; meanwhile = other; sheet.SongMenu(row); return Now(sheet); }
std::string More(int text) { auto sheet = Fresh(); press = text; sheet.MoreMenu(0); return Now(sheet, false); }
std::string Shown(QUEUE::Part from, QUEUE::Part to, bool has = true) { did.clear(); files = has; return CGUIDialogHadesQueue::Show(from, to) ? did : did + "no"; }
std::string Offered() { std::string text; for (const int one : offered) text += std::to_string(one) + " "; return text; }
int main()
{
  enum { NEXT = 10008, UP = 13332, DOWN = 13333, REMOVE = 15015, WHOLE = 13350, LAST = 13347, NOW = 208 };
  Is("next", Song(4, NEXT), "ab*ecd:2");
  Is("what is offered of a song", Offered(), "10008 13332 15015 13350 ");
  Is("next, one that was heard", Song(0, NEXT), "b*acde:1");
  Is("what is offered of the first", Offered(), "10008 13333 15015 13350 ");
  Is("up", Song(3, UP), "ab*dce:2");
  Is("down", Song(3, DOWN), "ab*ced:4");
  Is("what is offered of one in the middle", Offered(), "10008 13332 13333 15015 13350 ");
  Is("out", Song(3, REMOVE), "ab*ce:-1");
  Is("out, the one that is next", Song(2, REMOVE), "ab*de:-1");
  Is("nothing chosen", Song(3, 0), "ab*cde:-1");
  Is("what is offered of the one that is next", (Song(2, 0), Offered()), "13332 13333 15015 13350 ");
  Is("what is offered of the one that plays", (Song(1, 0), Offered()), "13332 13333 13350 ");
  Is("the whole window", (Song(3, WHOLE), std::to_string(window)), "10500");
  Is("nothing else with it", Song(3, WHOLE), "ab*cde:-1");
  Is("no window for the rest", (Song(3, UP), std::to_string(window)), "0");
  Is("it is another row by now", Song(3, UP, [] { player.Remove({}, 0); }), "b*dce:1");
  Is("it is gone by now", Song(3, REMOVE, [] { player.Remove({}, 3); }), "ab*ce:-1");
  Is("it is gone by now, and was to be next", Song(3, NEXT, [] { player.Remove({}, 3); }), "ab*ce:-1");
  Is("another plays by now", Song(4, NEXT, [] { player.playing = 2; }), "abc*ed:3");
  Is("of the artist, next", More(NEXT), "ab*zcde");
  Is("what is offered of the artist", Offered(), "10008 13347 208 ");
  Is("of the artist, last", More(LAST), "ab*cdez");
  Is("of the artist, now", More(NOW), "abz*cde");
  Is("it is played", std::to_string(player.played), "2");
  Is("of the artist, nothing", More(0), "ab*cde");
  {
    auto sheet = Fresh(); g_partyModeManager.on = true; press = NOW; sheet.MoreMenu(0);
    Is("in party mode, the party plays it", Now(sheet, false) + std::to_string(g_partyModeManager.added), "ab*cde1");
  }
  using enum QUEUE::Part;
  Is("from a song to the artist", Shown(SONGS, ARTIST), "part 2");
  Is("to where it is", Shown(SONGS, SONGS), "");
  Is("to the lyrics", Shown(SONGS, LYRICS), "Lyric lyrics:lyrics");
  Is("from the lyrics to the queue", Shown(LYRICS, SONGS), "Queue queue:queue");
  Is("from the lyrics to the text", Shown(LYRICS, ABOUT), "Queue queue:about");
  Is("a skin with the lyrics only", Shown(LYRICS, SONGS, false), "Queue no");
  Is("a skin with the queue only", Shown(ABOUT, LYRICS, false), "Lyric no");
  std::printf("Menus of the queue failures: %d/%d\n", failures, checks);
  return failures != 0;
}
'''
CHANGES = (
    ('SongMenu', 'ShowAndGetChoice(menu,', 'Show(menu, 0,'), ('MoreMenu', 'ShowAndGetChoice(menu,', 'Show(menu, 0,'),
    ('SongMenu', '  if (can.next)\n', ''), ('SongMenu', '  if (can.up)\n', ''), ('SongMenu', '  if (can.down)\n', ''),
    ('SongMenu', '  if (can.remove)\n', ''), ('SongMenu', '  row = RowOf(m_songs, song);\n', ''),
    ('SongMenu', '  if (row < 0)\n    return;\n', ''), ('SongMenu', '  FillSongs();\n  Mark(Playing());\n', ''),
    ('SongMenu', 'player.SetCurrentItemIdx(playing = from)', '(void)from'), ('SongMenu', '    Close(true);\n', ''),
    ('Show', 'from != Part::LYRICS && to != Part::LYRICS', 'to != Part::LYRICS'), ('Show', 'window->Open(false,', 'window->Open(true,'),
    ('Show', 'lyrics ? "DialogHadesLyrics.xml" : "DialogHadesQueue.xml"', '"DialogHadesQueue.xml"'),
    ('Show', 'lyrics ? WINDOW_DIALOG_HADES_LYRICS : WINDOW_DIALOG_HADES_QUEUE', 'WINDOW_DIALOG_HADES_QUEUE'),

    ('SongMenu', 'chosen == UP ? row - 1 : row + 1', 'chosen == UP ? row + 1 : row - 1'),
    ('SongMenu', 'Select(m_songs, RowOf(m_songs, song))', 'Select(m_songs, row)'), ('Move', '  Select(m_songs, to);\n', ''),
    ('Remove', '.remove)', '.next)'), ('MoreMenu', 'POSITION_BEGIN', 'POSITION_END'), ('MoreMenu', 'POSITION_END', 'POSITION_BEGIN'),
    ('MoreMenu', 'Playing() + 1', 'Playing()'), ('MoreMenu', 'player.Play(next, "")', 'player.SetCurrentItemIdx(next)'),
    ('MoreMenu', 'g_partyModeManager.IsEnabled()', 'false'))


def works(logic, names, bodies):
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder, 'menus.cpp')
        source.write_text(STUB.replace('@LOGIC@', logic).replace('@NAMES@', names).replace('@TAKEN@', '\n'.join(bodies.values())))
        made = subprocess.run(['g++', '-std=c++20', '-Wno-unused', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', source,
                               '-o', source.with_suffix('')], capture_output=True, text=True)
        if made.returncode:
            sys.exit(made.stderr[:3000])
        said = subprocess.run([source.with_suffix('')], capture_output=True, text=True)
        return said.returncode == 0, said.stdout + said.stderr[:2000]


def main():
    tree = Path(sys.argv[1], 'xbmc/music')
    window = (tree / 'dialogs/GUIDialogHadesQueue.cpp').read_text()
    logic = ''.join(re.sub(r'(?m)^#(include "|pragma once).*\n', '', (tree / name).read_text()) for name in ('HadesQueue.h', 'HadesQueue.cpp'))
    names = re.search(r'NAMES\[PARTS\] = \{([^}]*)\}', window)[1]
    bodies = {}
    for name in TAKEN:
        found = re.findall(r'(?ms)^(?:void|bool) CGUIDialogHadesQueue::%s\([^)]*\)\n\{.*?^\}\n' % name, window)
        if len(found) != 1:
            sys.exit(f'{name}() was found {len(found)} times')
        bodies[name] = found[0]
    good, said = works(logic, names, bodies)
    print(said.strip())
    if not good:
        sys.exit(1)
    for name, old, _ in CHANGES:
        if bodies[name].count(old) != 1:
            sys.exit(f'{name}(): expected once: {old!r}')
    with ThreadPoolExecutor(int(os.environ.get('JOBS', 8))) as pool:
        results = list(pool.map(lambda c: works(logic, names, bodies | {c[0]: bodies[c[0]].replace(c[1], c[2])})[0], CHANGES))
    for (name, old, new), good in zip(CHANGES, results):
        if good:
            print(f'NOT SEEN: {name}(): {old!r} -> {new!r}')
    caught = results.count(False)
    print(f'Changes caught: {caught}/{len(CHANGES)}')
    sys.exit(caught != len(CHANGES))


main()
