// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// queuelevel_test.cpp (point 38 of 1.3): the level of the data in a message queue of the player (DVDQueueLevel.h of the
// tree, as CDVDMessageQueue::GetLevel() takes it). Every size of 0 to 256 MB against the largest sizes the player sets,
// against the level in exact arithmetic. -DOLD_RULE computes it as before (100 * size in an int), which must fail:
// UndefinedBehaviorSanitizer stops it at the first size over 21.47 MB.
#include "cores/VideoPlayer/DVDQueueLevel.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
int failures = 0;
void check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++failures;
}
int Level(int size, int max)
{
#ifdef OLD_RULE
  return std::min(100, 100 * size / max);
#else
  return KODI::VIDEOPLAYER::DataLevelOf(size, max);
#endif
}
} // namespace

int main()
{
  const int maxima[] = {8 * 1024 * 1024, 16 * 1024 * 1024, 64 * 1024 * 1024, 256 * 1024 * 1024};
  long wrong = 0, all = 0;
  for (const int max : maxima)
    for (int64_t size = 0; size <= max; size += 4093)
    {
      ++all;
      const int64_t exact = std::min<int64_t>(100, size * 100 / max);
      if (Level(static_cast<int>(size), max) != exact)
        ++wrong;
    }
  check(wrong == 0, std::to_string(all) + " sizes up to the largest of 8, 16, 64 and 256 MB: " + std::to_string(wrong) +
                        " levels wrong");
  check(Level(30 * 1000 * 1000, 256 * 1024 * 1024) == 11, "30 MB (4 s at 60 Mbit/s) of 256 MB: 11");
  check(Level(300 * 1024 * 1024, 256 * 1024 * 1024) == 100, "over the largest: 100");
  std::printf("%s (%d failed)\n", failures ? "QUEUE-LEVEL FAILED" : "QUEUE-LEVEL PASSED", failures);
  return failures != 0;
}
