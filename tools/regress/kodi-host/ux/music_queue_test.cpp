// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Built by music_queue.py with music/HadesQueue.* of the source.
#include <algorithm>
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "HadesQueue.h"
#include "HadesQueue.cpp"

using namespace KODI::MUSIC::QUEUE;
using Rows = std::vector<int>;

int checks = 0, failures = 0;
void check(bool right, const char* said)
{
  ++checks;
  if (!right)
  {
    ++failures;
    std::cout << "FAIL: " << said << '\n';
  }
}

// The queue after its songs change places, and the row of the one that plays, which is 'p'
std::string after(std::string songs, int row)
{
  size_t playing = songs.find('p');
  for (const auto& [from, to] : ToNext(row, static_cast<int>(playing)))
  {
    if (std::abs(from - to) != 1)
      return "a jump";
    std::swap(songs[from], songs[to]);
  }
  return songs;
}

int main()
{
  const Parts all{Part::LYRICS, Part::SONGS, Part::ARTIST, Part::ABOUT}, some{Part::SONGS, Part::ABOUT};
  check(Beside(all, Part::LYRICS, 1) == Part::SONGS && Beside(all, Part::SONGS, 1) == Part::ARTIST && Beside(all, Part::ARTIST, 1) == Part::ABOUT, "to the right");
  check(Beside(all, Part::ABOUT, -1) == Part::ARTIST && Beside(all, Part::SONGS, -1) == Part::LYRICS, "to the left");
  check(Beside(all, Part::ABOUT, 1) == Part::ABOUT && Beside(all, Part::LYRICS, -1) == Part::LYRICS, "it does not go round");
  check(Beside(some, Part::SONGS, 1) == Part::ABOUT && Beside(some, Part::ABOUT, -1) == Part::SONGS, "over those that have nothing");
  check(Beside(some, Part::LYRICS, 1) == Part::SONGS, "from one that is gone");
  check(Nearest(all, Part::ABOUT) == Part::ABOUT && Nearest(some, Part::ARTIST) == Part::SONGS, "the queue in the place of what has nothing");
  check(Nearest({Part::ABOUT}, Part::ARTIST) == Part::ABOUT && Nearest({}, Part::ARTIST) == Part::ARTIST, "without a queue");

  check(LeftAfter({10, 20, 30, 40}, 1) == Left{2, 70}, "what comes after the one that plays");
  check(LeftAfter({10, 20}, 1) == Left{0, 0}, "the last one");
  check(LeftAfter({10, 0, 30}, 0) == Left{2, -1} && LeftAfter({10, 30, 0}, 0) == Left{2, -1}, "one whose length is not known, anywhere");
  check(LeftAfter({0, 30}, 0) == Left{1, 30}, "that of the one that plays is of the player");
  check(LeftAfter({10, 20}, -1) == Left{2, 30} && LeftAfter({}, -1) == Left{}, "none that plays");

  check(CanDo(3, 1, 5) == Can{true, true, true, true}, "anything");
  check(CanDo(2, 1, 5) == Can{false, true, true, true}, "it is already the next one");
  check(CanDo(1, 1, 5) == Can{false, true, true, false}, "the one that plays stays");
  check(CanDo(0, 1, 5) == Can{true, false, true, true} && CanDo(4, 1, 5) == Can{true, true, false, true}, "at both ends");
  check(CanDo(1, -1, 2) == Can{false, true, false, true}, "with none that plays");
  check(CanDo(5, 1, 5) == Can{} && CanDo(-1, 1, 5) == Can{}, "no song");

  check(after("apbcd", 4) == "apdbc" && after("apbcd", 3) == "apcbd", "the next one, and the rest in their order");
  check(after("abcpd", 0) == "bcpad" && after("abcpd", 2) == "abpcd", "from those that were heard");
  check(after("apbcd", 2) == "apbcd" && after("apbcd", 1) == "apbcd" && ToNext(3, -1).empty(), "nothing to do");
  // the player follows the one that plays by the second row of each pair, as the dialog does
  const auto swaps = ToNext(0, 3);
  check(swaps.size() == 3 && swaps.back() == std::pair{2, 3}, "it is met last");

  std::set<int> have, lengths;
  const auto known = [&](int row) { return have.contains(row); };
  const auto timed = [&](int row) { return lengths.contains(row); };
  const auto asked = [&](int top, int count, int playing) { return ToAsk(top, 6, count, playing, known, timed); };
  check(asked(20, 100, 20) == Rows{20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31}, "what is seen, and the next page");
  check(asked(0, 4, 0) == Rows{0, 1, 2, 3} && asked(0, 0, -1).empty(), "a short one, and none");
  for (int row = 20; row < 32; ++row)
    have.insert(row);
  check(asked(20, 100, 20) == Rows{14, 15, 16, 17, 18, 19}, "then the page before");
  for (int row = 14; row < 20; ++row)
    have.insert(row);
  check(asked(20, 100, 20) == Rows{32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43}, "and then the lengths, after the one that plays");
  lengths = {33, 34};
  check(asked(20, 36, 20) == Rows{32, 35}, "that are not known");
  check(asked(20, 36, 36).empty() && asked(20, 36, 34) == Rows{35}, "and not those that were heard");
  for (int row = 0; row < 5000; ++row)
    if (row < 520 || row > 530)
      lengths.insert(row);
  check(asked(20, 5000, 20) == Rows{520} && asked(20, 5000, 19).empty(), "nor the whole of thousands");

  check(Told({{"A record    1999", "It was made."}, {"Who", "Four friends."}}) == "[COLOR white]A record    1999[/COLOR][CR]It was made.[CR][CR][COLOR white]Who[/COLOR][CR]Four friends.", "what is told");
  check(Told({{"A record", ""}, {"Who", "Four friends."}}) == "[COLOR white]Who[/COLOR][CR]Four friends." && Told({{"A", ""}}).empty(), "only what is known");
  check(Told({{"", "It was made."}}) == "It was made.", "without a name");

  std::cout << "Queue of the music failures: " << failures << '/' << checks << '\n';
  return failures ? 1 : 0;
}
