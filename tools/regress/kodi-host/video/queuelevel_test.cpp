// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// queuelevel_test.cpp (point 38 of 1.3): the level of the data in a message queue of the player, as
// CDVDMessageQueue::GetLevel() computes it. Kodi computes it in 64 bits since 572fd13 ("Prevent 32-bit integer
// overflow in CDVDMessageQueue::GetLevel"), which took the place of Hades' DVDQueueLevel.h: the test reads that line in
// the tree (KODI_TREE) and checks the same expression on every size of 0 to 256 MB against the largest sizes the player
// sets, against the level in exact arithmetic. -DOLD_RULE computes it as before (100 * size in an int), which must
// fail: UndefinedBehaviorSanitizer stops it at the first size over 21.47 MB.
#include <algorithm>
#include <cctype>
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
std::string Squeeze(const std::string& s)
{
  std::string out;
  for (const char c : s)
    if (!std::isspace(static_cast<unsigned char>(c)))
      out += c;
  return out;
}
// The expression of the line below, as GetLevel() of the tree has to have it
const char* const TREE_LINE =
    "return std::min(100, static_cast<int>(static_cast<int64_t>(100) * m_iDataSize / m_iMaxDataSize));";
int Level(int m_iDataSize, int m_iMaxDataSize)
{
#ifdef OLD_RULE
  return std::min(100, 100 * m_iDataSize / m_iMaxDataSize);
#else
  return std::min(100, static_cast<int>(static_cast<int64_t>(100) * m_iDataSize / m_iMaxDataSize));
#endif
}
} // namespace

int main()
{
  std::ifstream in(std::string(KODI_TREE) + "/xbmc/cores/VideoPlayer/DVDMessageQueue.cpp");
  std::stringstream src;
  src << in.rdbuf();
  const std::string all = Squeeze(src.str());
  const size_t body = all.find(Squeeze("int CDVDMessageQueue::GetLevel(bool dataLevel) const"));
  const size_t data = all.find(Squeeze("if (IsDataBased() || dataLevel)"), body);
  check(body != std::string::npos && data != std::string::npos &&
            all.compare(all.find('{', data) + 1, Squeeze(TREE_LINE).size(), Squeeze(TREE_LINE)) == 0,
        "the level of the data in GetLevel() of the tree is the expression of this test, in 64 bits");

  const int maxima[] = {8 * 1024 * 1024, 16 * 1024 * 1024, 64 * 1024 * 1024, 256 * 1024 * 1024};
  long wrong = 0, sizes = 0;
  for (const int max : maxima)
    for (int64_t size = 0; size <= max; size += 4093)
    {
      ++sizes;
      const int64_t exact = std::min<int64_t>(100, size * 100 / max);
      if (Level(static_cast<int>(size), max) != exact)
        ++wrong;
    }
  check(wrong == 0, std::to_string(sizes) + " sizes up to the largest of 8, 16, 64 and 256 MB: " +
                        std::to_string(wrong) + " levels wrong");
  check(Level(30 * 1000 * 1000, 256 * 1024 * 1024) == 11, "30 MB (4 s at 60 Mbit/s) of 256 MB: 11");
  check(Level(300 * 1024 * 1024, 256 * 1024 * 1024) == 100, "over the largest: 100");
  std::printf("%s (%d failed)\n", failures ? "QUEUE-LEVEL FAILED" : "QUEUE-LEVEL PASSED", failures);
  return failures != 0;
}
