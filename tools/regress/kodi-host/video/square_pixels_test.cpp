// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// square_pixels_test.cpp (3.1): a shape that a file gives as a rounded number, and the pixels that it has
// (SquarePixels.h), with the place that Kodi gives the picture on the screen (CBaseRenderer::CalcDestRect(), its sums
// written again here for a picture that is not turned, zoomed or moved):
//  - films whose file says a rounded ratio are drawn one to one on a screen of their width, or their height, and at the
//    same size in both directions on a larger one;
//  - the pixels that are not square stay as the file says: DVD, 1440x1080, 1920x1088 shown as 16:9;
//  - nothing said, or no picture: as it was;
//  - the source: CalculateFrameAspectRatio() uses it for the whole picture and for the part of it that is shown, and
//    leaves the sizes of DVD and VCD to what follows it.
// Built with -DOLD_RULE the shape is the file's own, as before, which must fail.
// Prints FAIL lines, then "SQUARE-PIXELS PASSED|FAILED (<n> failed)".
#include "cores/VideoPlayer/VideoRenderers/SquarePixels.h"

#include <cmath>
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
float Shape(float said, float width, float height)
{
#ifdef OLD_RULE
  (void)width, (void)height;
  return said;
#else
  return KODI::SQUARE_PIXELS::Shape(said, width, height);
#endif
}
struct Size
{
  int width, height;
};
// the file's shape becomes the display size of the picture (VideoPlayer), that becomes the shape of the renderer, and
// that the size on the screen
Size OnScreen(double said, int width, int height, float screenWidth, float screenHeight)
{
  int w = static_cast<int>(std::lrint(height * said)), h = height;
  if (w > width)
  {
    w = width;
    h = static_cast<int>(std::lrint(width / said));
  }
  float shape = static_cast<float>(w) / static_cast<float>(h);
  if (w != width || h != height)
    shape = Shape(shape, static_cast<float>(width), static_cast<float>(height));
  float newWidth = screenWidth, newHeight = screenWidth / shape;
  if (newHeight > screenHeight)
  {
    newHeight = screenHeight;
    newWidth = newHeight * shape;
  }
  if (std::abs(newWidth - screenWidth) < 1.0f)
    newWidth = screenWidth;
  if (std::abs(newHeight - screenHeight) < 1.0f)
    newHeight = screenHeight;
  return {static_cast<int>(std::lround(newWidth)), static_cast<int>(std::lround(newHeight))};
}
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
} // namespace

int main()
{
  const auto film = [](double said, int width, int height, float screenWidth, float screenHeight, int w, int h,
                       const std::string& what)
  {
    const Size at = OnScreen(said, width, height, screenWidth, screenHeight);
    check(at.width == w && at.height == h, what + ": " + std::to_string(at.width) + "x" + std::to_string(at.height) +
                                               ", must be " + std::to_string(w) + "x" + std::to_string(h));
  };
  film(1.85, 3840, 2080, 3840, 2160, 3840, 2080, "3840x2080 that says 1.85, on 4K");
  film(1.85, 3840, 2072, 3840, 2160, 3840, 2072, "3840x2072 that says 1.85, on 4K");
  film(2.39, 3840, 1600, 3840, 2160, 3840, 1600, "3840x1600 that says 2.39, on 4K");
  film(2.40, 3840, 1604, 3840, 2160, 3840, 1604, "3840x1604 that says 2.40, on 4K");
  film(1.78, 1920, 1080, 3840, 2160, 3840, 2160, "1920x1080 that says 1.78, on 4K");
  film(1.33, 2880, 2160, 3840, 2160, 2880, 2160, "2880x2160 that says 1.33, on 4K");
  film(1.85, 1920, 1040, 3840, 2160, 3840, 2080, "1920x1040 that says 1.85, on 4K: two for one both ways");
  film(3840.0 / 2080, 3840, 2080, 3840, 2160, 3840, 2080, "3840x2080 that says nothing else");
  // (the pixels are not square: as the file says)
  film(16.0 / 9, 1440, 1080, 3840, 2160, 3840, 2160, "1440x1080 of 16:9");
  check(std::abs(Shape(1024.0f / 576, 720, 576) - 16.0f / 9) < 1e-5f, "a DVD of 16:9 keeps its shape");
  check(std::abs(Shape(768.0f / 576, 720, 576) - 4.0f / 3) < 1e-5f, "a DVD of 4:3 keeps its shape");
  check(std::abs(Shape(16.0f / 9, 1920, 1088) - 16.0f / 9) < 1e-5f, "1920x1088 shown as 16:9 keeps its shape");
  check(std::abs(Shape(2.35f, 3840, 1600) - 2.35f) < 1e-5f, "2.35 is not 2.40");
  check(Shape(0.0f, 3840, 2080) == 0.0f && Shape(1.85f, 0, 2080) == 1.85f && Shape(1.85f, 3840, 0) == 1.85f,
        "nothing said, or no picture: as it was");

  const std::string renderer = Read("xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.cpp");
  const size_t at = renderer.find("void CBaseRenderer::CalculateFrameAspectRatio(");
  const std::string body = at == std::string::npos ? "" : renderer.substr(at, renderer.find("\n}\n", at) - at);
  const size_t part = body.find("SQUARE_PIXELS::Shape(m_sourceFrameRatio, shownWidth, shownHeight)");
  const size_t crop = body.find("if (m_crop.Any())");
  const size_t whole = body.find("SQUARE_PIXELS::Shape(m_sourceFrameRatio, static_cast<float>(m_sourceWidth)");
  const size_t dvd = body.find("if (m_sourceWidth == 352)");
  check(part != std::string::npos && crop != std::string::npos && crop < part, "the part that is shown, by its own size");
  check(whole != std::string::npos && dvd != std::string::npos && part < whole && whole < dvd,
        "the whole picture, before the sizes of DVD and VCD");

  std::printf("SQUARE-PIXELS %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
