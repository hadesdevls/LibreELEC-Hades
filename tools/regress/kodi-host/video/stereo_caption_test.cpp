// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include "DVDOverlayCodecFFmpegUtils.h"

#include <cstdint>
#include <cstdio>
#include <vector>

using namespace KODI::VIDEO::SUBTITLES;

namespace
{
// A sparse caption, 100 columns wide. The sloping stroke is asymmetric.
bool Ink(int x, int y)
{
  return x >= 0 && x < 100 &&
         (x < 2 || x >= 98 || (x > 20 && x < 25 && y > 2) || x == 40 + y ||
          (y == 4 && x >= 12 && x < 70));
}

enum class Edit
{
  NONE,
  COLOR,
  EDGE_COLOR,
  EXTRA,
  REFLECT,
  MIXED,
  OPAQUE,
  DISPARITY,
  VERTICAL,
  TINY,
  LETTER,
  SINGLE,
  DIFFERENT_HEIGHT,
  CENTERED
};

bool Detect(BitmapStereoLayout layout, bool reverse, int phase, Edit edit)
{
  const bool side = layout == BitmapStereoLayout::LEFT_RIGHT;
  const int stride = 647;
  std::vector<uint8_t> data(stride * 192);
  BitmapSubtitle image{data.data(), stride, 0, 0, 640, 192, 640, 192};
  for (unsigned int i = 1; i < 256; ++i)
    image.palette[i] = (i << 24) | 0x00f4efdc;
  const int dx = edit == Edit::DISPARITY ? (side ? 41 : 81) : 7;
  const int dy = edit == Edit::VERTICAL ? 3 : 0;
  for (int y = 0; y < 16; ++y)
  {
    const int t = edit == Edit::MIXED && y == 6 ? 32 : phase;
    const auto ink = [&](int x)
    {
      if (edit == Edit::TINY)
        return x == 0 || x == 99;
      return Ink(x, y);
    };
    for (int x = 0; x <= 100; ++x)
    {
      const int a = edit == Edit::REFLECT ? 99 - x : x;
      const auto shifted = static_cast<uint8_t>((ink(a) ? 255 - t : 0) + (ink(a - 1) ? t : 0));
      for (int eye : {0, 1})
      {
        const bool wide = reverse != (eye == 1);
        const int start = edit == Edit::CENTERED ? (side ? (eye ? 321 : 218) : 100)
                                                : 95 + (side ? 320 * eye : 0) + dx * eye;
        const int top = edit == Edit::CENTERED && !side ? (eye ? 97 : 79)
                                                       : 18 + (side ? 0 : eye * 96) + dy * eye;
        auto* row = &data[(top + y) * stride + start];
        row[x] = wide ? shifted : static_cast<uint8_t>(ink(x) ? 255 : 0);
        if (!wide)
          continue;
        if (edit == Edit::COLOR && x == 1 && y == 1)
        {
          image.palette[254] = 0xfff4efdd;
          row[x] = 254;
        }
        if (edit == Edit::EDGE_COLOR && x == 0 && y == 1)
        {
          image.palette[253] = 0x7ff4efdd;
          row[x] = 253;
        }
        if (edit == Edit::EXTRA && y == 6)
          row[101] = 28;
        if (edit == Edit::OPAQUE && x == 100)
          row[x] = 255;
        if (edit == Edit::LETTER && x == 76)
          row[x] = 255;
        if (edit == Edit::SINGLE || (edit == Edit::DIFFERENT_HEIGHT && y == 0))
          row[x] = 0;
      }
    }
  }
  return IsStereoBitmap(image, layout);
}
} // namespace

int main()
{
  int good = 0;
  int bad = 0;
  int errors = 0;
  for (const auto layout : {BitmapStereoLayout::LEFT_RIGHT, BitmapStereoLayout::TOP_BOTTOM})
  {
    for (bool reverse : {false, true})
    {
      for (int phase = 1; phase < 255; ++phase)
      {
        if (Detect(layout, reverse, phase, Edit::NONE))
          ++good;
        else
          ++errors;
      }
      for (auto edit : {Edit::COLOR, Edit::EDGE_COLOR, Edit::EXTRA, Edit::REFLECT, Edit::MIXED,
                        Edit::OPAQUE, Edit::DISPARITY, Edit::VERTICAL, Edit::TINY, Edit::LETTER,
                        Edit::SINGLE, Edit::DIFFERENT_HEIGHT, Edit::CENTERED})
      {
        if (!Detect(layout, reverse, 128, edit))
          ++bad;
        else
        {
          ++errors;
          std::printf("FAIL: layout %d reverse %d edit %d\n", static_cast<int>(layout), reverse,
                      static_cast<int>(edit));
        }
      }
    }
  }
  if (good != 1016)
    std::printf("FAIL: detected %d of 1016 pairs\n", good);
  std::printf("Stereo captions: %d pairs, %d controls, %d errors\n", good, bad, errors);
  return errors || good != 1016 || bad != 52;
}
