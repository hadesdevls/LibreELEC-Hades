/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  edidreturn_test.cpp: EdidReturn.h, a display with Dolby Vision whose EDID is away for a moment as a video
 *  starts: which video waits for it (every combination of what Waits() asks, one alone waits), and what each look at
 *  the kernel's EDID gives (Next(): connected or not, no EDID, the same one, another one, a byte more or less, every
 *  time from 0 to 3 s, against the rule written here), and over sequences of looks as a video meets them (the
 *  hot-plug line of a receiver back after about a second, a TV that stays off, another TV): what it ends with and
 *  after how many looks, never past MAX_MS and one POLL_MS. Prints FAIL lines and EDIDRETURN-TEST PASSED or FAILED
 *  last.
 */

#include "EdidReturn.h"

#include <cstdio>
#include <utility>
#include <vector>

namespace ER = KODI::WINDOWING::GBM::EDID_RETURN;
using Step = ER::Step;

static int fails = 0;
static int checks = 0;

#define CHECK(cond, ...) \
  do \
  { \
    checks++; \
    if (!(cond)) \
    { \
      fails++; \
      std::printf("FAIL (line %d): ", __LINE__); \
      std::printf(__VA_ARGS__); \
      std::printf("\n"); \
    } \
  } while (0)

static const char* Name(Step s)
{
  switch (s)
  {
    case Step::WAIT:
      return "WAIT";
    case Step::SAME:
      return "SAME";
    case Step::OTHER:
      return "OTHER";
    case Step::OUT:
      return "OUT";
  }
  return "?";
}

static void TestWaits()
{
  unsigned int waits = 0;
  for (unsigned int v = 0; v < 32; ++v)
  {
    const bool dv = v & 1, edid = v & 2, away = v & 4, asleep = v & 8, spent = v & 16;
    const bool want = dv && edid && away && !asleep && !spent;
    const bool got = ER::Waits(dv, edid, away, asleep, spent);
    CHECK(got == want, "Waits(Dolby Vision %d, EDID known %d, away %d, asleep %d, spent %d): %d, wanted %d", dv,
          edid, away, asleep, spent, got, want);
    if (got)
      waits++;
  }
  CHECK(waits == 1, "Waits(): %u combinations wait, not 1", waits);
}

static void TestNext()
{
  std::vector<uint8_t> known(256);
  for (size_t i = 0; i < known.size(); ++i)
    known[i] = static_cast<uint8_t>(i * 7 + 3);
  std::vector<uint8_t> other = known;
  other[200] ^= 0x01;
  std::vector<uint8_t> longer = known;
  longer.resize(384, 0x00);
  std::vector<uint8_t> shorter(known.begin(), known.begin() + 128);
  const std::vector<uint8_t> none;
  struct Edid
  {
    const char* name;
    const std::vector<uint8_t>* bytes;
    Step connectedStep; //!< what it gives with a display connected (WAIT: what the time says)
  };
  const std::vector<Edid> edids = {{"no EDID", &none, Step::WAIT},
                                   {"the same EDID", &known, Step::SAME},
                                   {"another EDID (one bit)", &other, Step::OTHER},
                                   {"the same with a block more", &longer, Step::OTHER},
                                   {"its first block only", &shorter, Step::OTHER}};
  for (int64_t ms = 0; ms <= 3000; ms += 10)
  {
    const Step byTime = ms >= ER::MAX_MS ? Step::OUT : Step::WAIT;
    for (const bool connected : {false, true})
      for (const auto& e : edids)
      {
        const Step want = connected && e.connectedStep != Step::WAIT ? e.connectedStep : byTime;
        const Step got = ER::Next(ms, connected, *e.bytes, known);
        CHECK(got == want, "Next(%lld ms, %s, %s): %s, wanted %s", static_cast<long long>(ms),
              connected ? "connected" : "nothing connected", e.name, Name(got), Name(want));
      }
  }
  // the edges, written out
  CHECK(ER::Next(ER::MAX_MS - 1, true, none, known) == Step::WAIT, "1 ms before MAX_MS it still waits");
  CHECK(ER::Next(ER::MAX_MS, true, none, known) == Step::OUT, "at MAX_MS it is out");
  CHECK(ER::Next(ER::MAX_MS + 500, true, known, known) == Step::SAME, "a late look that finds it takes it");
  CHECK(ER::MAX_MS == 2000 && ER::POLL_MS == 100, "2 s at most, a look every 100 ms");
}

// a video's wait as AwaitEdidBack() runs it: a look after each POLL_MS, until a step that is not WAIT
static std::pair<Step, int> Run(const std::vector<std::pair<bool, const std::vector<uint8_t>*>>& kernel,
                                const std::vector<uint8_t>& known)
{
  int looks = 0;
  for (int64_t waited = ER::POLL_MS;; waited += ER::POLL_MS)
  {
    const auto& [connected, edid] = kernel[std::min<size_t>(looks, kernel.size() - 1)];
    ++looks;
    const Step s = ER::Next(waited, connected, *edid, known);
    if (s != Step::WAIT)
      return {s, looks};
  }
}

static void TestSequences()
{
  const std::vector<uint8_t> known(256, 0x5a);
  const std::vector<uint8_t> tv2(256, 0x3c);
  const std::vector<uint8_t> none;
  std::vector<std::pair<bool, const std::vector<uint8_t>*>> avr;
  // a receiver that changes its input: its hot-plug line down 1.0 s, its EDID read 100 ms later
  for (int i = 0; i < 10; ++i)
    avr.emplace_back(false, &none);
  avr.emplace_back(true, &none);
  avr.emplace_back(true, &known);
  auto [s, looks] = Run(avr, known);
  CHECK(s == Step::SAME && looks == 12, "a receiver back after 1.1 s: %s after %d looks, wanted SAME after 12",
        Name(s), looks);
  // a TV that stays off
  const std::vector<std::pair<bool, const std::vector<uint8_t>*>> off = {{false, &none}};
  std::tie(s, looks) = Run(off, known);
  CHECK(s == Step::OUT && looks == ER::MAX_MS / ER::POLL_MS,
        "a TV that stays off: %s after %d looks, wanted OUT after %lld", Name(s), looks,
        static_cast<long long>(ER::MAX_MS / ER::POLL_MS));
  // connected, its EDID unread for a while, then another TV
  const std::vector<std::pair<bool, const std::vector<uint8_t>*>> swap = {
      {true, &none}, {true, &none}, {true, &none}, {true, &tv2}};
  std::tie(s, looks) = Run(swap, known);
  CHECK(s == Step::OTHER && looks == 4, "another TV: %s after %d looks, wanted OTHER after 4", Name(s), looks);
  // back on the last look before the time runs out, and one look too late
  std::vector<std::pair<bool, const std::vector<uint8_t>*>> late(ER::MAX_MS / ER::POLL_MS - 1, {false, &none});
  late.emplace_back(true, &known);
  std::tie(s, looks) = Run(late, known);
  CHECK(s == Step::SAME, "back at the last look (%d): %s, wanted SAME", looks, Name(s));
  late.insert(late.begin(), {false, &none});
  std::tie(s, looks) = Run(late, known);
  CHECK(s == Step::OUT, "back one look too late (%d): %s, wanted OUT", looks, Name(s));
}

int main()
{
  TestWaits();
  TestNext();
  TestSequences();
  std::printf("%d checks, %d failed\n", checks, fails);
  std::printf("EDIDRETURN-TEST %s\n", fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}
