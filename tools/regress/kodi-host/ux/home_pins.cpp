// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades

#include "windows/HomePins.h"

#include <algorithm>
#include <cstdio>
#include <vector>

using KODI::HOME::Pin;
using KODI::HOME::Pins;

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

void CheckPins(const Pins& pins, const std::vector<Pin>& expected)
{
  std::string setting = expected.empty() ? "" : "v1:";
  bool search = false;
  for (const auto& pin : expected)
  {
    setting += pin.row ? 'r' : (pin.search ? 'q' : 's');
    setting += pin.key;
    search |= pin.search;
  }
  CHECK(pins.Save() == setting);
  const auto loaded = Pins::Parse(setting);
  CHECK(loaded.has_value());
  if (!loaded)
    return;
  const size_t n = expected.size();
  CHECK(loaded->Count() == n);
  CHECK(loaded->HasSearch() == search);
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
    CHECK((*loaded)[i].row == pin.row);
    CHECK((*loaded)[i].search == pin.search);
  }
}
} // namespace

int main()
{
  Pins pins;
  std::vector<Pin> expected;
  CHECK(Pins::MAX_PINS == 24);
  CheckPins(pins, expected);
  for (size_t i = 0; i < 24; ++i)
  {
    const auto old = pins.Save();
    CHECK(!pins.Add({Key(i), true, true}));
    CHECK(!pins.Add({"plugin://example/", false}));
    CHECK(!pins.Change(i, Pins::Edit::REMOVE));
    CHECK(pins.Save() == old);
    expected.push_back({Key(i), i % 3 == 1, i % 3 == 2});
    CHECK(pins.Add(expected.back()));
    CHECK(!pins.Add({Key(i), i % 3 != 1}));
    CHECK(!pins.Change(0, Pins::Edit::UP));
    CHECK(!pins.Change(i, Pins::Edit::DOWN));
    CheckPins(pins, expected);
    for (size_t j = i; j > 0; --j)
    {
      CHECK(pins.Change(j, Pins::Edit::UP));
      std::swap(expected[j], expected[j - 1]);
      CheckPins(pins, expected);
    }
    for (size_t j = 0; j < i; ++j)
    {
      CHECK(pins.Change(j, Pins::Edit::DOWN));
      std::swap(expected[j], expected[j + 1]);
      CheckPins(pins, expected);
    }
  }
  CHECK(!pins.Add({Key(24), true}));
  CHECK(!Pins::Parse(pins.Save() + 's' + Key(24)));
  for (size_t n = 24; n > 0; --n)
  {
    const size_t pos = n / 2;
    const auto key = expected[pos].key;
    for (auto mode : {Pins::Edit::SEARCH, Pins::Edit::ROW, Pins::Edit::SHORTCUT})
    {
      CHECK(pins.Change(pos, mode));
      expected[pos] = {key, mode == Pins::Edit::ROW, mode == Pins::Edit::SEARCH};
      CheckPins(pins, expected);
    }
    CHECK(pins.Change(pos, Pins::Edit::REMOVE));
    expected.erase(expected.begin() + pos);
    CHECK(pins.Restore(key, pos + 1) == std::min(pos + 1, n - 1));
    CheckPins(pins, expected);
  }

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
  CHECK(!Pins::Parse(valid + 'q' + Key(0)));
  CHECK(!Pins::Parse("v2:r" + Key(0)));
  CHECK(!Pins::Parse("v1:rplugin://example/?value=test"));
  std::printf("Home pin failures: %d/%d\n", failed, checked);
  return failed != 0;
}
