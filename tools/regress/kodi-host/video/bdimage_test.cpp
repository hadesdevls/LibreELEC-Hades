// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// bdimage_test.cpp: the images of a Blu-ray disc's graphics (HDMV) as Kodi makes them from libbluray's runs
// (BlurayGraphicsImage.h of the Kodi tree): only the part that the plane shows is made, never pixels of the size the
// disc gives (16 bits each way), and what a disc draws inside its plane comes out byte for byte as before.
// Built with -DOLD_RULE it makes them as Kodi did before (an int product of the two sizes, the whole image), which
// must fail: UndefinedBehaviorSanitizer stops it at the product of an image of 65535x65535.
// Inputs: none; the runs are made here as libbluray's decoder makes them (pg_decode.c, _decode_rle()).
#include "BlurayGraphicsImage.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace
{
struct Run // libbluray's BD_PG_RLE_ELEM
{
  uint16_t len;
  uint16_t color;
};

int g_failures = 0;
void Check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok)
    ++g_failures;
}

// The runs of an image as _decode_rle() leaves them: each line in runs of at most 16383 (14 bits), then an element of
// length 0 that ends it; the colours from a function of the position
template<typename F>
std::vector<Run> Runs(unsigned w, unsigned h, F colour)
{
  std::vector<Run> runs;
  for (unsigned y = 0; y < h; ++y)
  {
    unsigned x = 0;
    while (x < w)
    {
      const uint16_t c = colour(x, y);
      unsigned n = 1;
      while (x + n < w && n < 16383 && colour(x + n, y) == c)
        ++n;
      runs.push_back({static_cast<uint16_t>(n), c});
      x += n;
    }
    runs.push_back({0, 0});
  }
  return runs;
}

// Kodi before: the whole image from an int product of the sizes (uint16_t each, as BD_OVERLAY has them)
std::vector<uint8_t> Before(const Run* rlep, uint16_t w, uint16_t h)
{
  std::vector<uint8_t> pixels;
  size_t bytes = w * h;
  pixels.resize(bytes);
  for (size_t i = 0; i < bytes; i += rlep->len, rlep++)
    memset(pixels.data() + i, rlep->color, rlep->len);
  return pixels;
}

// What Kodi gives the player now (DVDInputStreamBluray.cpp): the part shown, or nothing
std::vector<uint8_t> Now(const Run* runs,
                         unsigned x,
                         unsigned y,
                         unsigned w,
                         unsigned h,
                         unsigned pw,
                         unsigned ph,
                         KODI::BLURAYGRAPHICS::PartShown& part)
{
  std::vector<uint8_t> pixels;
#ifdef OLD_RULE
  part = {w, h};
  pixels = Before(runs, static_cast<uint16_t>(w), static_cast<uint16_t>(h));
  (void)x, (void)y, (void)pw, (void)ph;
#else
  part = KODI::BLURAYGRAPHICS::ShownOf(x, y, w, h, pw, ph);
  KODI::BLURAYGRAPHICS::PixelsShown(runs, w, h, part, pixels);
#endif
  return pixels;
}

// The top left part.width x part.height of a whole image of width w
std::vector<uint8_t> Cut(const std::vector<uint8_t>& whole, unsigned w, KODI::BLURAYGRAPHICS::PartShown part)
{
  std::vector<uint8_t> out;
  for (unsigned r = 0; r < part.height; ++r)
    out.insert(out.end(), whole.begin() + static_cast<size_t>(r) * w,
               whole.begin() + static_cast<size_t>(r) * w + part.width);
  return out;
}
} // namespace

int main()
{
  using KODI::BLURAYGRAPHICS::PartShown;
  std::mt19937 rng(20261201);

  // 1. What discs draw: images inside a plane of 1920x1080, 1280x720, 720x480 and 3840x2160, every size from 8 up,
  //    with runs of every length: byte for byte as before
  {
    const unsigned planes[][2] = {{1920, 1080}, {1280, 720}, {720, 480}, {720, 576}, {3840, 2160}};
    unsigned same = 0, all = 0;
    for (const auto& p : planes)
    {
      for (int n = 0; n < 60; ++n)
      {
        const unsigned w = 8 + rng() % (p[0] - 7), h = 8 + rng() % (p[1] - 7);
        const unsigned x = rng() % (p[0] - w + 1), y = rng() % (p[1] - h + 1);
        const unsigned mode = rng() % 3;
        auto runs = Runs(w, h,
                         [&](unsigned cx, unsigned cy) -> uint16_t
                         {
                           if (mode == 0)
                             return static_cast<uint16_t>((cx / 37 + cy / 11) & 0xff);
                           if (mode == 1)
                             return static_cast<uint16_t>(((cx * 7) ^ (cy * 13)) & 0xff);
                           return static_cast<uint16_t>(cy & 0xff); // one run (or a few) a line
                         });
        PartShown part;
        const auto now = Now(runs.data(), x, y, w, h, p[0], p[1], part);
        const auto before = Before(runs.data(), static_cast<uint16_t>(w), static_cast<uint16_t>(h));
        ++all;
        if (part == PartShown{w, h} && now == before)
          ++same;
      }
    }
    Check(same == all, "images inside their plane, " + std::to_string(all) + " of 5 plane sizes: " +
                           std::to_string(same) + " the same size and bytes as before");
  }

  // 2. The largest sizes a disc can give: 65535x65535 on a plane of 65535x65535 opened by the disc
  {
    auto runs = Runs(65535, 65535, [](unsigned cx, unsigned cy) -> uint16_t
                     { return static_cast<uint16_t>((cx >> 12) + (cy >> 12) * 16); });
    PartShown part;
    const auto now = Now(runs.data(), 0, 0, 65535, 65535, 65535, 65535, part);
    bool right = part == PartShown{3840, 2160} && now.size() == 3840u * 2160u;
    for (unsigned r = 0; right && r < 2160; r += 97)
      for (unsigned c = 0; right && c < 3840; c += 31)
        right = now[static_cast<size_t>(r) * 3840 + c] == ((c >> 12) + (r >> 12) * 16);
    Check(right, "an image of 65535x65535 in a plane of 65535x65535: its top left 3840x2160 (" +
                     std::to_string(now.size()) + " bytes, not 4 GiB), each pixel its own");
  }

  // 3. An image that goes past its plane: the part inside, the same bytes as that part of the image before
  {
    const unsigned w = 300, h = 200;
    auto runs = Runs(w, h, [](unsigned cx, unsigned cy) -> uint16_t
                     { return static_cast<uint16_t>((cx * 3 + cy) & 0xff); });
    PartShown part;
    const auto now = Now(runs.data(), 1800, 1000, w, h, 1920, 1080, part);
    const auto before = Before(runs.data(), w, h);
    Check(part == PartShown{120, 80} && now == Cut(before, w, part),
          "300x200 at 1800,1000 of a plane of 1920x1080: its 120x80 inside, byte for byte");
    const auto off = Now(runs.data(), 1920, 0, w, h, 1920, 1080, part);
    Check(part.Empty() && off.empty(), "an image at x 1920 of a plane 1920 wide: nothing made");
    const auto below = Now(runs.data(), 0, 2000, w, h, 1920, 1080, part);
    Check(part.Empty() && below.empty(), "an image under the plane: nothing made");
  }

  // 4. A plane never opened (0 x 0) is taken as the largest; a plane larger than it, as it
  {
    auto runs = Runs(100, 50, [](unsigned cx, unsigned) -> uint16_t { return static_cast<uint16_t>(cx); });
    PartShown part;
    auto now = Now(runs.data(), 10, 10, 100, 50, 0, 0, part);
    Check(part == PartShown{100, 50} && now == Before(runs.data(), 100, 50),
          "a plane never opened: an image of 100x50 made whole, as before");
    now = Now(runs.data(), 3800, 2150, 100, 50, 60000, 60000, part);
    Check(part == PartShown{40, 10} && now == Cut(Before(runs.data(), 100, 50), 100, part),
          "a plane of 60000x60000: 100x50 at 3800,2150 cut to its 40x10 inside 3840x2160");
  }

  // 5. Runs that do not end with their line (the client of the isolated BD-J host may join them): the same pixels
  {
    const unsigned w = 70, h = 9;
    std::vector<Run> runs;
    unsigned left = w * h, k = 0;
    while (left)
    {
      const unsigned n = std::min(left, 1 + static_cast<unsigned>(rng() % 150));
      runs.push_back({static_cast<uint16_t>(n), static_cast<uint16_t>(k++ & 0xff)});
      left -= n;
    }
    runs.push_back({0, 0});
    PartShown part;
    auto now = Now(runs.data(), 0, 0, w, h, 1920, 1080, part);
    Check(part == PartShown{w, h} && now == Before(runs.data(), w, h), "runs across lines: the same pixels");
    now = Now(runs.data(), 1880, 1075, w, h, 1920, 1080, part);
    Check(part == PartShown{40, 5} && now == Cut(Before(runs.data(), w, h), w, part),
          "runs across lines, cut to 40x5: the same pixels");
  }

  std::printf("%s (%d failed)\n", g_failures ? "BD-IMAGE FAILED" : "BD-IMAGE PASSED", g_failures);
  return g_failures != 0;
}
