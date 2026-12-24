#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""bar_place.py <Kodi source>: the bar of the player goes on pixel by pixel, and its slider where a seek will go.

BarPlace() of GUIBarPlace.h, GetPercent() of the information of the player and the part of the slider that chooses its
place, of the source, against doubles of the player. With whole percents, without the steps chosen so far, and with a
slider that goes back while it is dragged, the same checks must fail."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

TESTS = r'''
#include "GUIBarPlace.h"
#include <cstdio>
#include <limits>
#include <memory>
#include <optional>
#include <set>
enum { PLAYER_PROGRESS = 1, PLAYER_PROGRESS_CACHE, PLAYER_SEEKBAR, PLAYER_VOLUME };
enum { SLIDER_CONTROL_TYPE_PERCENTAGE = 3 };
struct { float percent = 0, cache = 0; double total = 0;
  float GetPercentage() const { return percent; } float GetCachePercentage() const { return cache; }
  double GetTotalTime() const { return total; } } g_application;
struct Seek { int size = 0; int GetSeekSize() const { return size; } };
struct Player { Seek seek; const Seek& GetSeekHandler() const { return seek; } };
struct CPlayerGUIInfo
{
  std::shared_ptr<Player> m_appPlayer = std::make_shared<Player>();
  std::optional<float> GetPercent(int info) const;
} player;
@GET@
namespace INFO { constexpr int DEFAULT_CONTEXT = 0; }
struct CGUIInfoManager
{
  std::optional<float> GetPlayerPercent(int info) const { return player.GetPercent(info); }
  bool GetInt(int& v, int info, int) const { v = info == PLAYER_VOLUME ? 41 : 7; return true; }
};
struct Gui { CGUIInfoManager m; CGUIInfoManager& GetInfoManager() { return m; } };
struct CServiceBroker { static Gui* GetGUI() { static Gui g; return &g; } };
struct Act { int infoCode; bool fireOnDrag; };
struct Slider
{
  const Act* m_action; int m_iInfoCode; bool m_dragging = false; int m_iType = SLIDER_CONTROL_TYPE_PERCENTAGE;
  float place = -1, width = 1728;
  void SetPlace(float p) { place = KODI::GUILIB::BarPlace(p, width); }
  void SetIntValue(int v) { place = static_cast<float>(v); }
  void Process()
  {
@CHOICE@
  }
};
int checks = 0, bad = 0;
void is(bool ok, const char* what) { ++checks; if (!ok) { ++bad; std::printf("FAILED %s\n", what); } }
bool near(float a, float b, float d) { return std::abs(a - b) <= d; }
int main()
{
  using KODI::GUILIB::BarPlace;
  // a film of two hours on the bar of the player, as it plays
  std::set<float> places;
  float last = -1; bool back = false, far = false;
  for (int s = 0; s <= 7200; ++s)
  {
    const float p = s / 72.0f, at = BarPlace(p, 1728);
    back |= at < last; far |= !near(at * 17.28f, p * 17.28f, 0.501f); last = at; places.insert(at);
  }
  is(!back, "never back"); is(!far, "at the pixel nearest to it");
  is(places.size() > 1700 && places.size() <= 1729, "one place for each pixel, no more");
  is(BarPlace(0, 1728) == 0 && BarPlace(100, 1728) == 100, "both ends");
  is(BarPlace(-3, 1728) == 0 && BarPlace(140, 1728) == 100, "outside");
  is(BarPlace(std::numeric_limits<float>::quiet_NaN(), 1728) == 0, "no number");
  is(near(BarPlace(37.2f, 0), 37, 0.001f) && near(BarPlace(37.2f, 20), 37, 0.001f), "a bar with no room: whole percents");
  is(near(BarPlace(50, 1555.2f), 50, 0.04f), "the middle of a bar of no whole length");
  // what the player says
  g_application.percent = 33.337f; g_application.cache = 40.4f; g_application.total = 7200;
  is(near(*player.GetPercent(PLAYER_PROGRESS), 33.337f, 0.0001f), "the place, not rounded");
  is(near(*player.GetPercent(PLAYER_PROGRESS_CACHE), 40.4f, 0.0001f), "the cache, not rounded");
  is(near(*player.GetPercent(PLAYER_SEEKBAR), 33.337f, 0.0001f), "no seek pending: the same place");
  is(!player.GetPercent(PLAYER_VOLUME) && !player.GetPercent(0), "nothing for any other information");
  player.m_appPlayer->seek.size = 180;
  is(near(*player.GetPercent(PLAYER_SEEKBAR), 35.837f, 0.001f), "three minutes on");
  is(near(*player.GetPercent(PLAYER_PROGRESS), 33.337f, 0.0001f), "the place played does not move");
  player.m_appPlayer->seek.size = -7200; is(*player.GetPercent(PLAYER_SEEKBAR) == 0, "before the start");
  player.m_appPlayer->seek.size = 7200; is(*player.GetPercent(PLAYER_SEEKBAR) == 100, "after the end");
  g_application.total = 0; is(near(*player.GetPercent(PLAYER_SEEKBAR), 33.337f, 0.0001f), "no length known");
  g_application.total = 7200; player.m_appPlayer->seek.size = 180;
  // the sliders of a skin
  const Act seek{PLAYER_SEEKBAR, false}, volume{PLAYER_VOLUME, true};
  Slider osd{&seek, PLAYER_PROGRESS}; osd.Process();
  is(near(osd.place, 35.837f, 0.03f), "the slider of the player goes where the seek will");
  is(!near(osd.place, 36, 0.03f), "and not in whole percents");
  osd.m_dragging = true; osd.place = 80; osd.Process(); is(osd.place == 80, "it stays with the pointer while it is dragged");
  osd.m_dragging = false; osd.Process(); is(near(osd.place, 35.837f, 0.03f), "and follows the film after it");
  Slider bare{&seek, 0}; bare.m_dragging = true; bare.place = 12; bare.Process(); is(bare.place == 12, "the same with no information of its own");
  Slider loud{&volume, 0}; loud.Process(); is(loud.place == 41, "the volume, in whole values");
  loud.m_dragging = true; loud.place = 3; loud.Process(); is(loud.place == 41, "also while it is dragged: it acts at once");
  Slider shown{nullptr, PLAYER_PROGRESS}; shown.Process(); is(near(shown.place, 33.337f, 0.03f), "a slider that only shows");
  Slider other{nullptr, 99}; other.Process(); is(other.place == 7, "any other information, as before");
  Slider none{nullptr, 0}; none.Process(); is(none.place == -1, "no information at all");
  std::printf("Bar place failures: %d/%d\n", bad, checks);
  return bad != 0;
}
'''


def block(text, head, end):
    at = text.index(head)
    return text[at:text.index(end, at) + len(end)]


def run(header, get, choice, folder):
    (folder / 'GUIBarPlace.h').write_text(header)
    (folder / 't.cpp').write_text(TESTS.replace('@GET@', get).replace('@CHOICE@', choice))
    subprocess.run(['g++', '-std=c++20', '-O1', '-fsanitize=address,undefined', '-I', folder, '-o',
                    folder / 't', folder / 't.cpp'], check=True)
    return subprocess.run([folder / 't'], capture_output=True, text=True)


def once(text, old, new):
    assert text.count(old) == 1, (text.count(old), old)
    return text.replace(old, new)


tree = Path(sys.argv[1]) / 'xbmc'
header = (tree / 'guilib/GUIBarPlace.h').read_text()
get = block((tree / 'guilib/guiinfo/PlayerGUIInfo.cpp').read_text(),
            'std::optional<float> CPlayerGUIInfo::GetPercent(int info) const\n', '\n}\n')
slider = (tree / 'guilib/GUISliderControl.cpp').read_text()
choice = block(slider, '  int infoCode = ', '\n  }\n')
assert re.search(r'\{"seek", "PlayerControl\(SeekPercentage\(\{:2f\}\)\)", PLAYER_SEEKBAR, false\}', slider)
# every bar that shows a place of the player asks for it without rounding it
progress = (tree / 'guilib/GUIProgressControl.cpp').read_text()
assert progress.count('infoManager.GetPlayerPercent(') == 2 and progress.count('BarPlace(*percent, m_width)') == 2
seekbar = (tree / 'dialogs/GUIDialogSeekBar.cpp').read_text()
assert 'slider->SetPlace(progress)' in seekbar and 'GetPlayerPercent(PLAYER_SEEKBAR)' in seekbar
with tempfile.TemporaryDirectory() as folder:
    folder = Path(folder)
    good = run(header, get, choice, folder)
    print(good.stdout, end='')
    caught = 0
    broken = (
        ('whole percents', once(header, 'std::round(percent * places / 100.0f) * 100.0f / places', 'std::round(percent)'), get, choice),
        ('a place for any fraction', once(header, 'std::round(percent * places / 100.0f) * 100.0f / places', 'percent'), get, choice),
        ('no steps chosen so far', header, once(get, 'seek == 0 || ', 'seek != 0 || '), choice),
        ('no end', header, once(get, 'std::clamp(', 'std::max(').replace(', 0.0f, 100.0f)', ', 0.0f)'), choice),
        ('back while it is dragged', header, get, once(choice, 'infoCode = 0;', 'infoCode = m_iInfoCode;')),
        ('the volume does not follow', header, get, once(choice, ' && !m_action->fireOnDrag', '')))
    for name, *parts in broken:
        result = run(*parts, folder)
        caught += result.returncode == 1
        if result.returncode != 1:
            print('NOT CAUGHT', name)
print(f'Changes caught: {caught}/{len(broken)}')
sys.exit(good.returncode or caught != len(broken))
