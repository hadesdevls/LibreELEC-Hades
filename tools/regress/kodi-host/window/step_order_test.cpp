/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Verify the exact Dolby Vision step-down record, including ties after Recall().
 */
#include "windowing/gbm/DVStepDown.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <string>

namespace
{
using KODI::WINDOWING::GBM::CDVStepDown;
using Order = std::array<size_t, 8>;

// Two ladders per format. A format key alone cannot distinguish the entries.
uint64_t Id(size_t slot)
{
  return 0x8000000000000001ULL + slot / 2;
}

unsigned int Ladder(size_t slot)
{
  return slot % 2 == 0 ? 3 : 15;
}

const std::array<std::string, 8> ROWS{
    "|8000000000000001,3,1,0,6000,0,0,0",  "|8000000000000001,15,1,1,6100,0,0,0",
    "|8000000000000002,3,1,0,6200,0,0,0",  "|8000000000000002,15,1,1,6300,0,0,0",
    "|8000000000000003,3,1,0,6400,0,0,0",  "|8000000000000003,15,1,1,6500,0,0,0",
    "|8000000000000004,3,1,0,6600,0,0,0",  "|8000000000000004,15,1,1,6700,0,0,0"};

// The first measured window misses every refresh. Stop as soon as the level changes.
bool Learn(CDVStepDown& steps, size_t slot)
{
  const auto id = Id(slot);
  const auto ladder = Ladder(slot);
  constexpr auto pace = CDVStepDown::Pace::AHEAD;
  for (unsigned int n = 0; n < 4 * CDVStepDown::WINDOW; ++n)
  {
    const int level = steps.Draw(id, ladder).level;
    const auto measured =
        steps.Measured(id, level, 60.0 + static_cast<double>(slot), 40.0, pace, false,
                       slot % 2 != 0, ladder);
    if (measured.changed)
      return measured.why == CDVStepDown::Why::BEHIND && measured.to == 1;
    steps.Presented(id, level, true, pace, ladder);
  }
  return false;
}

// Compare the entire record and the bytes saved again after a restart.
// Keep checking even after a mismatch. Print one example per group.
unsigned int checks = 0;
unsigned int mismatches = 0;
unsigned int failed = 0;
unsigned int groups = 0;

void Verify(const CDVStepDown& steps, const std::string& expected)
{
  ++checks;
  const auto saved = steps.Known();
  CDVStepDown copy;
  const bool accepted = copy.Recall(saved);
  const auto restored = copy.Known();
  if (saved != expected || accepted != !saved.empty() || restored != saved)
  {
    if (mismatches++ == 0)
      std::printf("record %u expected '%s', got '%s', restored '%s'\n", checks, expected.c_str(),
                  saved.c_str(), restored.c_str());
  }
}

void Finish(const std::string& label)
{
  ++groups;
  if (mismatches)
  {
    ++failed;
    std::printf("FAIL: %s (mismatches: %u)\n", label.c_str(), mismatches);
  }
  else
    std::printf("ok: %s\n", label.c_str());
  mismatches = 0;
}

bool Check()
{
  // Restored entries tie until drawn. Promoting an entry or adding another must leave the
  // other ties in their original order, including a tie at the limit of four saved rows.
  CDVStepDown tied;
  const auto restored = ROWS[2] + ROWS[0] + ROWS[1] + ROWS[3];
  if (!tied.Recall(restored))
    return false;
  Verify(tied, restored);
  Finish("ties");
  tied.Draw(Id(1), Ladder(1));
  Verify(tied, ROWS[1] + ROWS[2] + ROWS[0] + ROWS[3]);
  Finish("promoted");
  if (!Learn(tied, 4))
    return false;
  Verify(tied, ROWS[4] + ROWS[1] + ROWS[2] + ROWS[0]);
  Finish("cutoff");
  tied.Restart();
  Verify(tied, ROWS[4] + ROWS[1] + ROWS[2] + ROWS[0]);
  Finish("restart");

  // Level zero can still have measured timings for a lower level.
  CDVStepDown mixed;
  const std::string atZero = "|8000000000000010,5,0,1,5000,0,2500,0";
  if (!mixed.Recall(atZero + "|8000000000000011,5,0,1,5000,0,0,0"))
    return false;
  Verify(mixed, atZero);
  Finish("explored");

  // All ways to leave holes in the table. Drawing alone never makes an entry persistent.
  for (unsigned int mask = 0; mask < 256; ++mask)
  {
    CDVStepDown steps;
    std::string expected;
    for (size_t i = 0; i < ROWS.size(); ++i)
    {
      if (mask & (1u << i))
      {
        if (!Learn(steps, i))
          return false;
      }
      else
        steps.Draw(Id(i), Ladder(i));
    }
    unsigned int written = 0;
    for (size_t i = ROWS.size(); i > 0 && written < 4; --i)
    {
      if (mask & (1u << (i - 1)))
      {
        expected += ROWS[i - 1];
        ++written;
      }
    }
    Verify(steps, expected);
  }
  Finish("mask");

  // Give each entry a distinct last frame, in every possible order for each table size.
  CDVStepDown learned;
  for (size_t count = 0; count <= ROWS.size(); ++count)
  {
    if (count != 0 && !Learn(learned, count - 1))
      return false;
    Order order{};
    std::iota(order.begin(), order.end(), size_t{0});
    do
    {
      auto steps = learned;
      std::string expected;
      for (size_t n = 0; n < count; ++n)
        steps.Draw(Id(order[n]), Ladder(order[n]));
      for (size_t n = 0; n < count && n < 4; ++n)
        expected += ROWS[order[count - 1 - n]];
      Verify(steps, expected);
    } while (std::next_permutation(order.begin(), order.begin() + count));
    Finish("permutations " + std::to_string(count));
  }
  return true;
}
} // namespace

int main()
{
  if (!Check() || groups != 15 || checks != 46495)
  {
    std::fprintf(stderr, "Incomplete run after %u groups and %u records\n", groups, checks);
    return 2;
  }
  std::printf("STEP ORDER %s (46495 records, %u failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
