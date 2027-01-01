// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades

#include "windows/HomeMenu.h"
#include "windows/HomePins.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using KODI::HOME::Pin;
using KODI::HOME::Pins;
using KODI::HOME::Where;

namespace
{
int checked = 0;
int failed = 0;

void Check(bool value, int line)
{
  ++checked;
  if (!value)
  {
    ++failed;
    std::fprintf(stderr, "Home pins at line %d\n", line);
  }
}

#define CHECK(condition) Check((condition), __LINE__)

std::string Key(size_t index)
{
  std::string result(64, 'a');
  result.replace(0, std::to_string(index).size(), std::to_string(index));
  return result;
}

// Every place, by the letter that it has in the setting. The first three are those that 3.0 wrote.
constexpr std::array PLACES{std::pair{Where::SHORTCUT, 's'}, std::pair{Where::ROW, 'r'},
                            std::pair{Where::SEARCH, 'q'},   std::pair{Where::MOVIES, 'm'},
                            std::pair{Where::TVSHOWS, 't'},  std::pair{Where::VIDEOS, 'v'},
                            std::pair{Where::OWN, 'o'}};

void CheckPins(const Pins& pins, const std::vector<Pin>& expected)
{
  std::string setting = expected.empty() ? "" : "v1:";
  std::vector<Pin> first;
  bool search = false;
  for (const auto& pin : expected)
  {
    for (const auto& [where, letter] : PLACES)
      if (pin.where == where)
        setting += letter;
    setting += pin.key;
    search |= pin.where == Where::SEARCH;
    if (pin.where == Where::SHORTCUT || pin.where == Where::ROW || pin.where == Where::SEARCH)
      first.push_back(pin);
  }
  CHECK(pins.Save() == setting);
  const auto loaded = Pins::Parse(setting);
  CHECK(loaded.has_value());
  if (!loaded)
    return;
  const size_t n = expected.size();
  CHECK(loaded->Count() == n);
  CHECK(loaded->HasSearch() == search);
  CHECK(loaded->HasRows() == (first.size() < n));
  CHECK(loaded->Find(Key(99)) == n);
  CHECK(loaded->Step(n + 1, true) == 0);
  CHECK(loaded->Step(n + 1, false) == 0);
  CHECK(loaded->Restore(Key(99), n + 1) == n);
  for (size_t i = 0; i <= n; ++i)
  {
    CHECK(loaded->Step(i, true) == (i + 1) % (n + 1));
    CHECK(loaded->Step(i, false) == (n + i) % (n + 1));
    if (i == n)
      break;
    const auto& pin = expected[i];
    CHECK(loaded->Find(pin.key) == i);
    CHECK(loaded->Restore(pin.key, 0) == i + 1);
    CHECK((*loaded)[i].key == pin.key);
    CHECK((*loaded)[i].where == pin.where);
  }
  // The first page of Home goes through its own, and through nothing of the sections.
  const auto page = loaded->FirstPage();
  CHECK(page.Count() == first.size());
  for (size_t i = 0; i < std::min(page.Count(), first.size()); ++i)
    CHECK(page[i].key == first[i].key && page[i].where == first[i].where);
}

void Categories()
{
  using KODI::HOME::MenuOrder;
  using KODI::HOME::MenuSelection;
  const std::vector<std::string_view> original{
      "movies", "tvshows", "own", "music", "disc", "musicvideos", "livetv", "radio",
      "games", "addons", "pictures", "video", "favorites", "weather", "folder1", "folder2",
      "folder3", "folder4"};
  const auto defaults = MenuOrder{}.Ids();
  CHECK(defaults.size() == static_cast<size_t>(MenuOrder::TAB_COUNT));
  for (size_t from = 0; from < original.size(); ++from)
    for (size_t to = 0; to < original.size(); ++to)
    {
      auto expected = original;
      expected.erase(expected.begin() + from);
      expected.insert(expected.begin() + to, original[from]);
      std::vector<std::string_view> ids{"hades"};
      for (const auto id : expected)
        if (id == "own")
          ids.insert(ids.end(), {"own1", "own2", "own3"});
        else
          ids.emplace_back(id);
      MenuOrder order;
      order.Move(from, to);
      CHECK(order.Ids() == ids);
      CHECK(order.Save().empty() == (from == to));
      CHECK(MenuOrder::Read(order.Save()).Ids() == ids);
      order.Move(to, from);
      CHECK(order.Save().empty());
    }
  const std::string rest = ",own,music,disc,musicvideos,livetv,radio,games,addons,pictures,video,favorites,weather";
  for (const auto& bad : {"v2:tvshows,movies" + rest, "v1:tvshows,tvshows" + rest,
                          "v1:other,movies" + rest, "v1:tvshows" + rest, "v1:tvshows,movies" + rest + ",",
                          "v1:" + std::string(500, 'x'), "v1:tvshows,plugin://a/" + rest})
    CHECK(MenuOrder::Read(bad).Ids() == defaults);
  const auto oldOrder = "v1:tvshows,movies" + rest;
  const auto read = MenuOrder::Read(oldOrder);
  CHECK(read.Save() == oldOrder);
  CHECK(read.Ids()[1] == "tvshows" && read.Ids().back() == "folder4");
  const auto current = "v2:tvshows,movies" + rest + ",folder4,folder3,folder2,folder1";
  CHECK(MenuOrder::Read(current).Save() == current);
  for (const auto& bad : {current + ",", current + ",folder1", oldOrder + ",folder1",
                          "v2:tvshows,movies" + rest + ",folder1,folder2,folder3,folder3",
                          "v1:tvshows,folder1" + rest})
    CHECK(MenuOrder::Read(bad).Ids() == defaults);
  const MenuSelection old{7, 2, {"hades", "movies", "tvshows", "music", "disc"}, {}};
  CHECK(old.Resolve({7, 2, {"hades", "tvshows", "music", "disc"}, {}}) == 1);
  CHECK(old.Resolve({7, 0, {"hades", "disc", "movies", "music"}, {}}) == 3);
  CHECK(old.Resolve({7, 0, {"hades", "movies"}, {}}) == 1);
  CHECK(old.Resolve({7, 0, {"hades"}, {}}) == 0);
  CHECK(old.Resolve({19, 0, old.visible, {}}) == 0);
  CHECK(old.Resolve({}) == -1);
  const MenuSelection slot{7, 2, {"hades", "first", "second", "music"}, {}};
  CHECK(slot.Resolve({7, 2, {"hades", "second", "music"}, {}}) == 1);
  CHECK(slot.Resolve({7, 2, {"hades", "other", "music"}, {}}) == 2);
}
} // namespace

int main()
{
  Categories();
  Pins pins;
  std::vector<Pin> expected;
  CHECK(Pins::MAX_PINS == 48);
  CheckPins(pins, expected);
  for (size_t i = 0; i < Pins::MAX_PINS; ++i)
  {
    const auto old = pins.Save();
    CHECK(!pins.Add({"plugin://example/", Where::ROW}));
    CHECK(!pins.Remove(i));
    CHECK(!pins.Put(i, Where::MOVIES));
    CHECK(!pins.Swap(0, i));
    CHECK(!pins.Swap(0, 0));
    CHECK(pins.Save() == old);
    expected.push_back({Key(i), PLACES[i % PLACES.size()].first});
    CHECK(pins.Add(expected.back()));
    CHECK(!pins.Add({Key(i), Where::ROW}));
    CheckPins(pins, expected);
    for (size_t j = i; j > 0; --j)
    {
      CHECK(pins.Swap(j, j - 1));
      std::swap(expected[j], expected[j - 1]);
    }
    CheckPins(pins, expected);
  }
  CHECK(!pins.Add({Key(Pins::MAX_PINS), Where::ROW}));
  CHECK(!Pins::Parse(pins.Save() + 's' + Key(Pins::MAX_PINS)));
  CHECK(!Pins::Parse("v1:z" + Key(0)));
  for (size_t n = Pins::MAX_PINS; n > 0; --n)
  {
    const size_t pos = n / 2;
    const auto key = expected[pos].key;
    for (const auto& [where, letter] : PLACES)
    {
      // In another place it goes after those that are there. In the same one it stays where it is.
      const size_t at = pins.Find(key);
      const bool other = expected[at].where != where;
      CHECK(pins.Put(at, where));
      if (other)
      {
        expected.erase(expected.begin() + at);
        expected.push_back({key, where});
      }
      CheckPins(pins, expected);
      CHECK(pins.Put(pins.Find(key), where));
      CHECK(pins.Find(key) == (other ? n - 1 : at));
    }
    const size_t last = pins.Find(key);
    CHECK(pins.Remove(last));
    expected.erase(expected.begin() + last);
    CHECK(pins.Restore(key, pos + 1) == std::min(pos + 1, n - 1));
    CheckPins(pins, expected);
  }

  // What 3.0 wrote is read as it was meant, and written again without a change.
  const std::string old = "v1:s" + Key(1) + 'r' + Key(2) + 'q' + Key(3);
  const auto kept = Pins::Parse(old);
  CHECK(kept && kept->Save() == old && kept->FirstPage().Save() == old);

  const auto valid = "v1:r" + Key(0);
  for (size_t n = 1; n < valid.size(); ++n)
    CHECK(!Pins::Parse(valid.substr(0, n)));
  for (size_t i = 0; i < valid.size(); ++i)
  {
    for (char bad : {'\0', '\n', '/', '$', 'Z', ' '})
    {
      auto broken = valid;
      broken[i] = bad;
      CHECK(!Pins::Parse(broken));
    }
  }
  CHECK(!Pins::Parse(valid + 'm' + Key(0)));
  CHECK(!Pins::Parse("v2:r" + Key(0)));
  CHECK(!Pins::Parse("v1:rplugin://example/?value=test"));
  std::printf("Home pin failures: %d/%d\n", failed, checked);
  return failed != 0;
}
