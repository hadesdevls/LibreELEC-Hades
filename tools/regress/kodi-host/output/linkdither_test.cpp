/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  linkdither_test.cpp: LinkDither.h, Kodi's dither of HDR into the 8 bits that an Intel link carries of it.
 *  Decide() over every combination of its facts against the rule written here (native Dolby Vision, the tunnel, no
 *  HDR, another driver, frame packing, a link not described, YCbCr, other than 8 bits: never), with the outputs carried
 *  bit for bit first among the reasons; WhyText() for every answer; Renderer() over its inputs; and the quantiser, run
 *  as the shader runs it (gles_dither_body.frag in float, the dither texture of 16 bits times 16): for every code of
 *  8 bits and every value of the dither, the window gets exactly 4c, which a pipe that truncates and one that rounds
 *  both send as c, and the codes sent average the picture; Kodi's usual quantiser of 255 does not (why the scale of the
 *  pipe). Prints FAIL lines and LINKDITHER-TEST PASSED or FAILED last.
 */

#include "LinkDither.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

namespace LD = KODI::WINDOWING::GBM::LINK_DITHER;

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

// the rule, written again
static LD::Why Wanted(const LD::Facts& f)
{
  if (f.dv)
    return LD::Why::DOLBY_VISION;
  if (f.tunnel)
    return LD::Why::TUNNEL;
  if (!f.hdr)
    return LD::Why::NOT_HDR;
  if (!(f.driver == "i915" || f.driver == "xe"))
    return LD::Why::DRIVER;
  if (f.framePacked)
    return LD::Why::FRAME_PACKED;
  if (f.linkFormat.empty() || f.linkBpc == 0)
    return LD::Why::LINK_UNKNOWN;
  if (f.linkFormat != "rgb")
    return LD::Why::LINK_NOT_RGB;
  if (f.linkBpc != 8)
    return LD::Why::LINK_NOT_8;
  return LD::Why::USE;
}

static LD::Facts Base()
{
  LD::Facts f;
  f.driver = "i915";
  f.hdr = true;
  f.linkFormat = "rgb";
  f.linkBpc = 8;
  return f;
}

int main()
{
  // ---- the one case, and each fact that takes it away
  CHECK(LD::Decide(Base()) == LD::Why::USE, "i915, HDR, RGB at 8 bits: used");
  {
    LD::Facts f = Base();
    f.driver = "xe";
    CHECK(LD::Decide(f) == LD::Why::USE, "xe likewise");
  }
  {
    LD::Facts f = Base();
    f.dv = true;
    CHECK(LD::Decide(f) == LD::Why::DOLBY_VISION, "native Dolby Vision: never");
    f = Base();
    f.tunnel = true;
    CHECK(LD::Decide(f) == LD::Why::TUNNEL, "the tunnel: never");
    f = Base();
    f.hdr = false;
    CHECK(LD::Decide(f) == LD::Why::NOT_HDR, "no HDR: never");
    f = Base();
    f.framePacked = true;
    CHECK(LD::Decide(f) == LD::Why::FRAME_PACKED, "frame packing: never");
  }
  for (const char* driver : {"amdgpu", "nvidia-drm", "", "I915", "i915 ", "xe2", "radeon", "nouveau"})
  {
    LD::Facts f = Base();
    f.driver = driver;
    CHECK(LD::Decide(f) == LD::Why::DRIVER, "driver \"%s\": never", driver);
  }
  for (const char* format : {"ycbcr444", "ycbcr422", "ycbcr420", "RGB", "rgb "})
  {
    LD::Facts f = Base();
    f.linkFormat = format;
    CHECK(LD::Decide(f) == LD::Why::LINK_NOT_RGB, "link format \"%s\": never", format);
  }
  for (unsigned int bpc : {6u, 7u, 9u, 10u, 12u, 16u})
  {
    LD::Facts f = Base();
    f.linkBpc = bpc;
    CHECK(LD::Decide(f) == LD::Why::LINK_NOT_8, "a link of %u bits: never", bpc);
  }
  {
    LD::Facts f = Base();
    f.linkFormat = "";
    CHECK(LD::Decide(f) == LD::Why::LINK_UNKNOWN, "a link format not said: never");
    f = Base();
    f.linkBpc = 0;
    CHECK(LD::Decide(f) == LD::Why::LINK_UNKNOWN, "a link depth not said: never");
  }

  // ---- every combination, against the rule; the outputs carried bit for bit are never dithered
  const char* drivers[] = {"i915", "xe", "amdgpu", "nvidia-drm", ""};
  const char* formats[] = {"", "rgb", "ycbcr444", "ycbcr422", "ycbcr420"};
  const unsigned int depths[] = {0, 6, 8, 10, 12, 16};
  int combos = 0;
  int used = 0;
  for (int bits = 0; bits < 16; bits++)
    for (const char* driver : drivers)
      for (const char* format : formats)
        for (unsigned int bpc : depths)
        {
          LD::Facts f;
          f.dv = bits & 1;
          f.tunnel = bits & 2;
          f.hdr = bits & 4;
          f.framePacked = bits & 8;
          f.driver = driver;
          f.linkFormat = format;
          f.linkBpc = bpc;
          const LD::Why got = LD::Decide(f);
          combos++;
          used += got == LD::Why::USE;
          CHECK(got == Wanted(f), "dv %d tunnel %d hdr %d packed %d driver \"%s\" link \"%s\" %u: %d, not %d",
                f.dv, f.tunnel, f.hdr, f.framePacked, driver, format, bpc, static_cast<int>(got),
                static_cast<int>(Wanted(f)));
          if (f.dv || f.tunnel)
            CHECK(got != LD::Why::USE, "an output carried bit for bit is never dithered (dv %d tunnel %d)", f.dv,
                  f.tunnel);
          if (f.dv)
            CHECK(got == LD::Why::DOLBY_VISION, "native Dolby Vision is the reason first");
        }
  CHECK(combos == 16 * 5 * 5 * 6 && used == 2, "%d combinations, %d used (2: i915 and xe, RGB at 8 bits, HDR)", combos,
        used);

  // ---- the log lines
  std::set<std::string> texts;
  for (LD::Why why : {LD::Why::USE, LD::Why::DOLBY_VISION, LD::Why::TUNNEL, LD::Why::NOT_HDR, LD::Why::DRIVER,
                      LD::Why::FRAME_PACKED, LD::Why::LINK_UNKNOWN, LD::Why::LINK_NOT_RGB, LD::Why::LINK_NOT_8})
  {
    const char* t = LD::WhyText(why);
    CHECK(t && std::strlen(t) > 10, "a text for %d", static_cast<int>(why));
    texts.insert(t ? t : "");
  }
  CHECK(texts.size() == 9, "nine different texts (%zu)", texts.size());

  // ---- the renderer's part
  int renderers = 0;
  for (int says = 0; says < 2; says++)
    for (int hdr = 0; hdr < 2; hdr++)
      for (int windowBits : {0, 8, 10, 12, 16})
        for (int userDither = 0; userDither < 2; userDither++)
          for (unsigned int userDepth : {0u, 8u, 10u})
          {
            const bool got = LD::Renderer(says, hdr, windowBits, userDither, userDepth);
            const bool wanted = says && hdr && windowBits == 10 && (!userDither || userDepth == 0);
            renderers += got;
            CHECK(got == wanted, "Renderer(%d, %d, %d, %d, %u) = %d", says, hdr, windowBits, userDither, userDepth,
                  got);
          }
  CHECK(renderers == 4,
        "the renderer dithers in 4 of its combinations (%d): Kodi's own dither off (any depth) or automatic",
        renderers);

  // ---- the quantiser, as the shader runs it
  const float quant = LD::Quant();
  CHECK(quant == 1023.0f / 4.0f, "the scale of the pipe: 1023 / 4 (%f)", static_cast<double>(quant));
  int wrongWindow = 0;
  int wrongSent = 0;
  int clipped = 0;
  double worstMean = 0.0;
  for (int c = 0; c <= 255; c++)
  {
    // the picture at the code c and between it and the next: the codes sent average it
    for (int step = 0; step < 8; step++)
    {
      const float rgb = (static_cast<float>(c) + static_cast<float>(step) / 8.0f) / quant;
      if (rgb > 1.0f)
        continue;
      double sum = 0.0;
      for (int m = 0; m < 4096; m++)
      {
        // texture2D(m_dither, ...).r * 16.0: a 16-bit normalized texel holding m
        const float ditherval = static_cast<float>(m) / 65535.0f * 16.0f;
        const float code = std::floor(rgb * quant + ditherval);
        const float out = code / quant;
        // into the window of 10 bits (UNORM: clamped, rounded)
        const int window = static_cast<int>(std::lround(std::fmin(std::fmax(out, 0.0f), 1.0f) * 1023.0f));
        const int truncated = window >> 2;
        const int rounded = std::min((window + 2) >> 2, 255);
        if (code <= 255.0f)
        {
          wrongWindow += window != static_cast<int>(code) * 4;
          wrongSent += truncated != static_cast<int>(code) || rounded != static_cast<int>(code);
        }
        else
        {
          clipped++;
          wrongSent += truncated != 255 || rounded != 255;
        }
        sum += truncated;
      }
      const double mean = sum / 4096.0;
      const double target = static_cast<double>(rgb) * quant;
      // (below the top, where the codes above 255 are clipped)
      if (target < 255.0)
        worstMean = std::fmax(worstMean, std::fabs(mean - target));
    }
  }
  CHECK(wrongWindow == 0, "every code c is 4c in the window (%d not)", wrongWindow);
  CHECK(wrongSent == 0, "every code is sent as itself by a pipe that truncates and by one that rounds (%d not)",
        wrongSent);
  CHECK(clipped > 0, "the top is clipped to the window's last code (%d)", clipped);
  CHECK(worstMean < 0.001, "the codes sent average the picture (worst %.5f of a code)", worstMean);

  // ... and with Kodi's usual quantiser of 255 the window gets 4c + 2 or 4c + 3 from c = 128 on, which a pipe that
  // rounds sends as c + 1
  int offByOne = 0;
  int first = -1;
  for (int c = 0; c <= 255; c++)
  {
    const int window = static_cast<int>(std::lround(static_cast<float>(c) / 255.0f * 1023.0f));
    if (((window + 2) >> 2) != c)
    {
      offByOne++;
      if (first < 0)
        first = c;
    }
  }
  CHECK(offByOne > 0 && first == 128, "the quantiser of 255 is off by one through a rounding pipe from code %d (%d)",
        first, offByOne);

  std::printf("%d checks, %d failed\n", checks, fails);
  std::printf("LINKDITHER-TEST %s\n", fails ? "FAILED" : "PASSED");
  return fails ? 1 : 0;
}
