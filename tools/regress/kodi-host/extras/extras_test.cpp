/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades: host test of what a picture is given besides being drawn as it is (VideoRenderers/PictureExtras.h):
 *  1. the bands of an 8-bit SDR picture: smoothed where every condition holds and in no other of the combinations of
 *     what it is decided by, against the rule written the other way round, with a reason for each no;
 *  2. the sharpness: the video's own goes first, then that of its picture profile; while two profiles are compared, the
 *     profile's; nothing that is no number, and never over 1; what each primaries weigh in the luma adds up to 1;
 *  3. the levels that a sharpened picture is dithered to are those that Kodi's own dither would have had, or the link's;
 *  4. the stretch: the ends and the middle of the picture stay where they are, it never turns back, it is the formula of
 *     Kodi's OpenGL shader (gl_yuv2rgb_basic.glsl of the tree, read), linear at 1, and drawn in
 *     STRETCH_STEPS straight pieces it is never more than 0.021 of a sample of 3840 from it at 1.7;
 *  5. what is taken back where the graphics do not keep up (CMeter): the bands first, then the sharpness, one at a time
 *     and measured again after each, nothing given back in the same video, and nothing taken where there is nothing.
 * Built with -I <Kodi tree>/xbmc; usage: extras_test <Kodi tree>. Each failure prints FAIL; the last line says
 * PICTURE-EXTRAS PASSED or FAILED.
 */
#include "cores/VideoPlayer/VideoRenderers/PictureExtras.h"

#include <cstdio>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <string>

using namespace KODI::PICTURE_EXTRAS;

namespace
{
int g_checks = 0;
int g_failures = 0;

void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

void TestBands()
{
  int used = 0;
  bool right = true, said = true;
  std::set<std::string> reasons;
  for (int bits = 0; bits < 256; ++bits)
    for (const int depth : {0, 8, 10, 12})
      for (const int setting : {0, 1, 2})
      {
        const auto on = [bits](int i) { return (bits >> i & 1) != 0; };
        const BandsFacts f{setting, on(0), on(1), depth, on(2), on(3), on(4), on(5), on(6)};
        if (on(7))
          continue;
        const BandsWhy why = Decide(f);
        const bool not8bit = depth != 8, lost = !(f.deep || f.dither);
        const bool any = setting != 1 || f.hdr || not8bit || !f.planes || f.field || lost || f.failed || f.slow;
        right = right && (why == BandsWhy::USE) == !any;
        used += why == BandsWhy::USE ? 1 : 0;
        said = said && std::string(WhyText(why)).size() > 10;
        reasons.insert(WhyText(why));
      }
  Check(right, "the bands are smoothed where everything holds, and nowhere else");
  Check(used == 3, "... which is an output of more bits, one that dithers, or both: " + std::to_string(used));
  Check(said && reasons.size() == 9, "each reason has words of its own: " + std::to_string(reasons.size()));
  Check(Decide({}) == BandsWhy::OFF, "with nothing known, off");
}

void TestSharpness()
{
  Check(Sharpness(0.0f, {}, false) == 0.0f && Sharpness(-1.0f, {}, false) == 0.0f, "none asked for: none");
  Check(Sharpness(std::numeric_limits<float>::quiet_NaN(), {}, false) == 0.0f, "what is no number is none");
  Check(Sharpness(0.4f, {}, false) == 0.4f && Sharpness(3.0f, {}, false) == 1.0f, "the video's own, 1 at most");
  Check(Sharpness(0.0f, 30, false) == 0.3f && Sharpness(0.4f, 30, false) == 0.4f, "a profile's where the video has none");
  Check(Sharpness(0.4f, 30, true) == 0.3f && Sharpness(0.4f, 0, true) == 0.0f, "two compared: the profile's");
  Check(Sharpness(0.4f, {}, true) == 0.4f, "... or the video's, where that profile gives none");
  Check(Sharpness(0.0f, 700, false) == 1.0f && Sharpness(0.0f, -5, false) == 0.0f, "a value out of its range is held in it");
  for (const Primaries p : {Primaries::BT709, Primaries::BT2020, Primaries::P3_D65})
  {
    const auto l = Luma(p);
    Check(std::fabs(l[0] + l[1] + l[2] - 1.0f) < 1e-6f && l[1] > l[0] && l[0] > l[2], "the luma of white is 1");
  }
  Check(Luma(Primaries::BT709)[0] == 0.2126f && Luma(Primaries::BT2020)[0] == 0.2627f, "BT.709 and BT.2020");
}

void TestLevels()
{
  Check(SharpenedLevels(0.0f, false, 0, false, 10) == 0.0f, "no dither asked for: what the window has");
  Check(SharpenedLevels(255.75f, false, 0, false, 10) == 255.75f && SharpenedLevels(255.75f, true, 10, true, 10) == 255.75f,
        "the bits that the link drops, whatever else");
  Check(SharpenedLevels(0.0f, true, 0, false, 10) == 255.0f, "Kodi's dither, automatic, on an SDR display: 8 bits");
  Check(SharpenedLevels(0.0f, true, 0, true, 10) == 0.0f, "... on one of HDR: the window's");
  Check(SharpenedLevels(0.0f, true, 6, true, 8) == 63.0f && SharpenedLevels(0.0f, true, 8, false, 8) == 0.0f,
        "... at the depth asked for, where the window has more");
}

void TestStretch(const std::string& tree)
{
  bool ends = true, turns = false, middle = true, line = true;
  double furthest = 0.0;
  for (const double s : {0.6, 0.75, 0.9, 1.0, 1.155, 1.33, 1.7})
  {
    ends = ends && std::fabs(StretchedAt(0.0, s)) < 1e-12 && std::fabs(StretchedAt(1.0, s) - 1.0) < 1e-12;
    middle = middle && std::fabs(StretchedAt(0.5, s) - 0.5) < 1e-12;
    double before = -1.0;
    for (int i = 0; i <= 100000; ++i)
    {
      const double at = i / 100000.0;
      const double v = StretchedAt(at, s);
      turns = turns || v <= before;
      before = v;
      line = line && (s != 1.0 || std::fabs(v - at) < 1e-12);
      const int step = std::min(static_cast<int>(at * STRETCH_STEPS), STRETCH_STEPS - 1);
      const double a = static_cast<double>(step) / STRETCH_STEPS, b = static_cast<double>(step + 1) / STRETCH_STEPS;
      const double drawn =
          StretchedAt(a, s) + (StretchedAt(b, s) - StretchedAt(a, s)) * (at - a) / (b - a);
      furthest = std::max(furthest, std::fabs(drawn - v));
    }
  }
  Check(ends && middle, "the edges and the middle of the picture stay where they are");
  Check(!turns, "it never turns back");
  Check(line, "at 1 it is straight");
  Check(furthest * 3840 < 0.021, "drawn in pieces, " + std::to_string(furthest * 3840) + " samples of 3840 from the curve");
  // the middle of a picture made wider is read in smaller steps than its edges: its shape is kept there
  const double wide = 1.33;
  const double inMiddle = StretchedAt(0.505, wide) - StretchedAt(0.495, wide);
  const double atEdge = StretchedAt(0.01, wide) - StretchedAt(0.0, wide);
  Check(inMiddle > 0.0131 && atEdge < 0.0069, "the middle of a picture made wider is stretched less than its edges");
  // the formula of Kodi's OpenGL renderer
  std::ifstream in(tree + "/system/shaders/GL/1.5/gl_yuv2rgb_basic.glsl");
  std::stringstream text;
  text << in.rdbuf();
  const std::string shader = text.str();
  Check(shader.find("x = pos.x - 0.5;") != std::string::npos &&
            shader.find("return vec2(mix(2.0 * x * abs(x), x, m_stretch) + 0.5, pos.y);") != std::string::npos,
        "the OpenGL shader has the formula that this one follows");
  bool same = true;
  for (int i = 0; i <= 1000; ++i)
  {
    const double x = i / 1000.0 - 0.5;
    const double bent = x * std::fabs(x) * 2.0;
    same = same && std::fabs(bent * (1.0 - 1.2) + x * 1.2 + 0.5 - StretchedAt(i / 1000.0, 1.2)) < 1e-12;
  }
  Check(same, "and this is it");
  Check(!Stretches(false, 1.33f) && !Stretches(true, 1.0f) && !Stretches(true, 0.0f) && Stretches(true, 1.33f) &&
            Stretches(true, 0.75f),
        "only where the view mode asks for it and changes the shape");
  Check(std::fabs(StretchOf(1.33f, 0.5f) - std::sqrt(1.33)) < 1e-6, "by the ratio of advancedsettings.xml");
}

// WINDOW pictures of which some take too long; what was taken back, if anything
std::optional<Extra> Window(CMeter& m, bool late, double p)
{
  std::optional<Extra> taken;
  for (unsigned int i = 0; i < KODI::CHROMA::CStepDown::WINDOW; ++i)
    if (const auto extra = m.Timed(late && i < 10 ? 0.9 * p : 1.0, p))
      taken = extra;
  return taken;
}

void TestMeter()
{
  const double p = 41.7;
  CMeter m;
  m.Start(CMeter::Measure::GPU_TIME);
  Check(!m.Any() && !m.Take() && !m.Timed(100.0, p), "a picture that has none of them loses none");
  m.Has(true, true);
  const unsigned int first = m.Generation();
  m.Has(true, true);
  Check(m.Generation() == first && m.Timing(), "the same as before: measured on");
  for (unsigned int i = 0; i < KODI::CHROMA::CStepDown::SKIP; ++i)
    m.Timed(1.0, p);
  Check(!Window(m, false, p) && !Window(m, true, p) && !Window(m, false, p), "one slow window alone takes nothing");
  Check(!Window(m, true, p) && Window(m, true, p) == Extra::BANDS, "two in a row: the bands first");
  Check(m.Out(Extra::BANDS) && !m.Out(Extra::SHARPNESS) && m.Any() && m.Generation() != first,
        "the sharpness stays, and is measured anew");
  Check(m.Decided().over == 10 && m.Decided().behind, "the window that decided it is there for the log");
  for (unsigned int i = 0; i < KODI::CHROMA::CStepDown::SKIP; ++i)
    m.Timed(100.0, p);
  Check(!m.Out(Extra::SHARPNESS), "the first pictures after it are left out");
  Check(!Window(m, true, p) && Window(m, true, p) == Extra::SHARPNESS && !m.Any(), "still slow: the sharpness too");
  m.Start(CMeter::Measure::GPU_TIME);
  Check(!m.Out(Extra::BANDS) && !m.Out(Extra::SHARPNESS), "the next video has them again");
  // the colour that the user gave the film: the last of them to go
  m.Has(true, true, true);
  Check(m.Take() == Extra::BANDS && m.Take() == Extra::SHARPNESS && !m.Out(Extra::COLOUR) && m.Any(),
        "the bands and the sharpness go before the colour");
  Check(m.Take() == Extra::COLOUR && m.Out(Extra::COLOUR) && !m.Any() && !m.Take(), "... and the colour after them");
  m.Start(CMeter::Measure::GPU_TIME);
  Check(!m.Out(Extra::COLOUR), "... until the video ends");
  m.Has(false, false, true);
  const unsigned int colour = m.Generation();
  m.Has(false, false, true);
  const bool same = m.Generation() == colour;
  m.Has(false, false);
  Check(same && m.Generation() != colour && !m.Any(), "... and is measured anew where it comes or goes");
  // what the pictures have changes after a slow window: that window says nothing of what they have now
  m.Has(true, true);
  for (unsigned int i = 0; i < KODI::CHROMA::CStepDown::SKIP; ++i)
    m.Timed(1.0, p);
  const bool slow = !Window(m, true, p);
  const unsigned int before = m.Generation();
  m.Has(true, false);
  Check(slow && m.Generation() != before && !Window(m, true, p) && !m.Out(Extra::BANDS),
        "measured from the start where what they have changes");
  // the refreshes missed, on a GPU without a timer
  m.Has(true, false);
  m.Start(CMeter::Measure::MISSED_REFRESHES);
  std::optional<Extra> taken;
  for (unsigned int i = 0; i < 4 * KODI::CHROMA::CStepDown::WINDOW && !taken; ++i)
    taken = m.Presented(true, p);
  Check(taken == Extra::BANDS && !m.Any(), "without a timer, by the refreshes that they miss");
  // taken back by another
  m.Start(CMeter::Measure::NONE);
  m.Has(false, true);
  Check(m.Take() == Extra::SHARPNESS && m.Out(Extra::SHARPNESS) && !m.Take(), "taken back because the upscaler was slow");
}
} // namespace

int main(int argc, char** argv)
{
  TestBands();
  TestSharpness();
  TestLevels();
  TestStretch(argc > 1 ? argv[1] : ".");
  TestMeter();
  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  std::printf("PICTURE-EXTRAS %s\n", g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
