// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: the window of a colour meter and its corrections, as Kodi makes them (measure/Picture.h),
// for measured_colour_test.c.
#include "Correction.h"
#include "Picture.h"

#include <cstdio>

extern "C"
{
#include "dvbridge_lut.h"
}

using namespace KODI::WINDOWING::GBM::MEASURE;

namespace
{
//! The corrections of a display whose red is too much, whose greys sink, and whose colours are too strong
Picture& Bad()
{
  static Picture picture = []
  {
    Picture out;
    Correction correction;
    for (size_t i = 0; i < Greys::POINTS; ++i)
    {
      const double x = static_cast<double>(i) / (Greys::POINTS - 1);
      correction.greys.at.push_back({0.96 * std::pow(x, 0.97), std::pow(x, 0.95), 0.99 * std::pow(x, 0.96)});
    }
    correction.cube.side = 33;
    for (int b = 0; b < 33; ++b)
      for (int g = 0; g < 33; ++g)
        for (int r = 0; r < 33; ++r)
        {
          const double grey = (r + g + b) / 96.0;
          const auto one = [grey](int v) { return static_cast<float>(grey + 0.9 * (v / 32.0 - grey)); };
          correction.cube.at.push_back({one(r), one(g), one(b)});
        }
    std::string why;
    out.greys = LutOf(correction.greys.Text("greys"), why);
    out.cube = LutOf(correction.cube.Text("colours"), why);
    if (!out.greys || !out.cube)
      std::printf("FAIL: a correction is not read: %s\n", why.c_str());
    return out;
  }();
  return picture;
}
} // namespace

extern "C" const dvbridge_lut_chain* measured_film(int with)
{
  static dvbridge_lut_chain chain;
  chain = {};
  chain.part[DVBRIDGE_LUT_PART_FILE] = with == 2 ? Bad().cube.get() : nullptr;
  chain.part[DVBRIDGE_LUT_PART_GREYS] = with ? Bad().greys.get() : nullptr;
  return Bad().greys && Bad().cube ? &chain : nullptr;
}

extern "C" const dvbridge_lut_chain* measured_window(const double colour[3], double share, int with, int w, int h)
{
  static const std::shared_ptr<dvbridge_lut> window = MakeWindow();
  static dvbridge_lut_chain chain;
  Picture& picture = Bad();
  if (!window || !picture.greys || !picture.cube)
    return nullptr;
  picture.patch = {{colour[0], colour[1], colour[2]}, with == 2 ? With::ALL : with == 1 ? With::GREYS : With::NOTHING, share};
  PlaceWindow(*window, picture.patch, w, h);
  ChainOf(picture, *window, chain);
  return &chain;
}
