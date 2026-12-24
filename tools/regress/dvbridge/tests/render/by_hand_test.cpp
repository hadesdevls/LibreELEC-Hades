/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: test of the picture by hand as text and integers (windowing/gbm/PictureByHand.h, 3.0): the fine
 * adjustment, the display's own colours and the curves that the user drew, read whole or not at all and written as they
 * are read; a curve that would leave the film in the dark refused; what the integers of the settings make of the shape
 * and the colour, nothing at 0; what is said of each part, for every way that a picture goes out; and what is said of a
 * file that is not read, in plain text whatever is in the file.
 */
#include "windowing/gbm/PictureByHand.h"

extern "C"
{
#include "dvbridge_lut.h"
}

#include <cstdio>
#include <cstring>
#include <random>
#include <set>
#include <string>

using namespace KODI::WINDOWING::GBM::BY_HAND;

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static void Fine()
{
  const auto centre = FineOf("");
  Check(centre && dvbridge_fine_neutral(&*centre) && FineText(*centre).empty(), "the empty text is the centre, and the centre the empty text");
  const auto some = FineOf("black=0.4;red=-1.5;temperature=6200");
  Check(some && some->black == 0.4f && some->gain[0] == -1.5f && some->temperature == 6200.0f && !dvbridge_fine_neutral(&*some) &&
            FineText(*some) == "black=0.4;red=-1.5;temperature=6200",
        "the values that a text names, the rest in its centre, and the same text again");
  const auto far = FineOf("black=80;white=30;temperature=1");
  Check(far && far->black == 5.0f && far->white == 0.0f && far->temperature == 4000.0f, "a value past its limits is held at them");
  bool refused = true;
  for (const char* bad : {"black", "black=", "black=x", "black=nan", "black=inf", "light=1", "black=1;black=2", "=1", "black=1,2", "black=1;red"})
    refused = refused && !FineOf(bad);
  Check(refused, "a text that names what there is not, twice the same, or no number, is not half used");
  // every value of every slider: written and read back, the same to the step
  bool all = true;
  int values = 0;
  for (const FineValue& v : FineValues())
    for (int i = 0; v.low + i * v.step <= v.high + v.step / 2; ++i, ++values)
    {
      dvbridge_fine fine;
      dvbridge_fine_centre(&fine);
      v.of(fine) = v.low + i * v.step;
      const std::string text = FineText(fine);
      auto back = FineOf(text);
      all = all && back && std::abs(v.of(*back) - v.of(fine)) < v.step / 100 + 1e-4f && FineText(*back) == text &&
            text.empty() == (std::abs(v.of(fine) - v.centre) < v.step / 2);
    }
  Check(all && values > 1500, "every step of every slider is written and read back as it is (" + std::to_string(values) + ")");
}

static void In3D()
{
  // "Brighter in 3D": over what the display has, never past the limits of the adjustment
  dvbridge_fine fine, centre;
  dvbridge_fine_centre(&centre);
  const auto raised = [](dvbridge_fine from, int percent)
  {
    RaiseFor3D(from, percent);
    return from;
  };
  fine = raised(centre, 0);
  Check(!std::memcmp(&fine, &centre, sizeof(fine)) && dvbridge_fine_neutral(&fine), "at 0 there is nothing to draw");
  Check(raised(centre, 100).gamma == -0.5f && raised(centre, 50).gamma == -0.25f && raised(centre, 200).gamma == -0.5f &&
            raised(centre, -10).gamma == 0.0f,
        "a share of the gamma, from none to all of it");
  fine = centre;
  fine.gamma = 0.2f;
  fine.gain[2] = -3.0f;
  fine.black = 0.4f;
  const dvbridge_fine both = raised(fine, 60);
  Check(std::abs(both.gamma + 0.1f) < 1e-6f && both.gain[2] == -3.0f && both.black == 0.4f, "over the adjustment of the display, which stays");
  fine.gamma = -0.4f;
  Check(raised(fine, 60).gamma == -0.5f, "both together keep the limits");
  // what it does to the light: a wall in the middle of the signal, black and the peak
  const dvbridge_fine_signal sdr{false, 100.0, 2.4, {0.64, 0.33, 0.3, 0.6, 0.15, 0.06, 0.3127, 0.329}};
  const dvbridge_fine all = raised(centre, 100);
  double before = 0.0;
  bool rises = true;
  for (int i = 0; i <= 1000; ++i)
  {
    const double v = dvbridge_fine_at(&all, &sdr, 0, i / 1000.0);
    rises = rises && v >= before && v >= i / 1000.0 - 1e-9;
    before = v;
  }
  const double grey = std::pow(dvbridge_fine_at(&all, &sdr, 1, 0.5) / 0.5, 2.4);
  Check(rises && dvbridge_fine_at(&all, &sdr, 0, 0.0) == 0.0 && std::abs(dvbridge_fine_at(&all, &sdr, 0, 1.0) - 1.0) < 1e-9 &&
            grey > 1.38 && grey < 1.45,
        "all of it: a grey in the middle has 40 % more light, and black and white stay where they are (" + std::to_string(grey) + ")");
}

static void OwnColours()
{
  const std::string text = "0.68 0.32 0.265 0.69 0.15 0.06 0.3127 0.329";
  const auto xy = ColoursOf(text);
  Check(xy && (*xy)[0] == 0.68f && (*xy)[7] == 0.329f && ColoursText(*xy) == text, "eight numbers are read, and written the same");
  bool refused = true;
  for (const char* bad : {"", "0.68 0.32", "0.68 0.32 0.265 0.69 0.15 0.06 0.3127 0.329 0.1", "0.68 0.32 0.265 0.69 0.15 0.06 0.3127 1.0",
                          "0.68 0.32 0.265 0.69 0.15 0.06 0.3127 -0.3", "a b c d e f g h", "0,68 0,32 0,265 0,69 0,15 0,06 0,3127 0,329"})
    refused = refused && !ColoursOf(bad);
  Check(refused, "fewer, more, or what is no x or y is refused");
}

static Curve Drawn(bool fixed, float peak, std::vector<std::array<float, 2>> points)
{
  return Curve{1, "Mine", fixed, peak, std::move(points)};
}

static void Drawing()
{
  const std::string text = "1|over|800|1:1,100:120,1000:760|My curve;12|fixed|600|0.5:0.4,200:190|Night, 2";
  const auto curves = CurvesOf(text);
  Check(curves && curves->size() == 2 && !(*curves)[0].fixed && (*curves)[1].fixed && (*curves)[1].id == 12 &&
            (*curves)[1].name == "Night, 2" && (*curves)[0].points.size() == 3 && (*curves)[0].peak == 800.0f &&
            std::abs((*curves)[0].points[1][1] - 120.0) < 1e-4 && std::abs((*curves)[1].points[0][0] - 0.5) < 1e-6 &&
            std::abs((*curves)[1].points[1][1] - 190.0) < 1e-4,
        "two curves are read, with their points, their maximum and their names");
  Check(CurvesOf("") && CurvesOf("")->empty(), "no text, no curves");
  bool refused = true;
  for (const char* bad :
       {"1", "1|over|800|1:1,100:120", "1|other|800|1:1,100:120|A", "0|over|800|1:1,100:120|A", "1000|over|800|1:1,100:120|A",
        "1|over|800|1:1,100:120|", "1|over|800|1:1,100:120| A", "1|over|0|1:1,100:120|A", "1|over|800|1:1;100:120|A",
        "1|over|800|100:120,1:1|A", "1|over|800|1:10,100:5|A", "1|over|800|1:1,100:x|A",
        "1|over|800|1:1,100:120|A;1|over|800|1:1,100:120|B", "1|over|800|1:1:1,100:120|A"})
    refused = refused && !CurvesOf(bad);
  Check(refused, "a curve that falls, without a name, with a number of another or twice the same is refused, and the text with it");
  Check(!CurvesOf(std::string(MAX_CURVES_TEXT + 1, 'x')), "a text longer than the limit is refused");
  std::string many;
  for (size_t i = 1; i <= MAX_CURVES; ++i)
    many += (i > 1 ? ";" : "") + std::to_string(i) + "|over|800|1:1,100:120|" + std::string(MAX_CURVE_NAME, 'n');
  Check(CurvesOf(many) && !CurvesOf(many + ";99|over|800|1:1,100:120|A"), "32 curves are read, 33 refused");
  // nothing that leaves the screen black
  Check(!CurveValid(Drawn(true, 1000, {{1000, 1}})) && !CurveValid(Drawn(true, 1000, {{100, 4.9f}, {1000, 900}})) &&
            !CurveValid(Drawn(true, 1000, {{50, 0.1f}, {150, 1.0f}, {1000, 900}})) && !CurveValid(Drawn(false, 1000, {{10000, 0.01f}})),
        "a curve that leaves in the dark what the film has at 100 cd/m2 is refused");
  Check(CurveValid(Drawn(true, 1000, {{100, 5.0f}, {1000, 900}})) && CurveValid(Drawn(true, 48, {{100, 2.5f}, {1000, 45}})) &&
            CurveValid(Drawn(true, 1000, {{50, 20}})),
        "a dark one, and one for the light of a cinema, are taken");
  std::mt19937 random(7);
  std::uniform_real_distribution<float> unit(0.0f, 1.0f);
  int seen = 0;
  bool light = true;
  for (int n = 0; n < 20000; ++n)
  {
    Curve curve = Drawn(unit(random) < 0.5f, std::pow(10.0f, 1.0f + 3.0f * unit(random)), {});
    float film = 0.01f, display = 0.0f;
    for (int i = 0, points = 1 + static_cast<int>(unit(random) * 8); i < points; ++i)
      curve.points.push_back({film *= 1.0f + 20.0f * unit(random), display += curve.peak * 0.3f * unit(random) * unit(random)});
    if (!CurveValid(curve))
      continue;
    ++seen;
    // (the brightest of the points up to 100 and the darkest after it: between them is what 100 comes out as)
    float after = curve.points.back()[1];
    for (const auto& p : curve.points)
      if (p[0] >= 100.0f)
      {
        after = p[1];
        break;
      }
    light = light && after >= std::min(5.0f, curve.peak / 20.0f);
  }
  Check(light && seen > 5000, "of 20000 drawn at random, none that is taken is dark (" + std::to_string(seen) + " taken)");
}

static void Integers()
{
  const dvbridge_shape none = ShapeOf(0, 0, 0, 0, 0, nullptr);
  dvbridge_shape empty{};
  Check(dvbridge_shape_neutral(&none) && std::memcmp(&none, &empty, sizeof(empty)) == 0, "every integer at 0 is no shape at all, byte for byte");
  bool each = true;
  for (int i = 0; i < 5; ++i)
    for (const int value : {-100, -5, 5, 100, 400})
    {
      int v[5]{};
      v[i] = value;
      const dvbridge_shape shape = ShapeOf(v[0], v[1], v[2], v[3], v[4], nullptr);
      const float* const at[5] = {&shape.start, &shape.shoulder, &shape.midtones, &shape.shadows, &shape.colour};
      each = each && dvbridge_shape_valid(&shape) && !dvbridge_shape_neutral(&shape) && *at[i] == std::min(value, 100) / 100.0f;
    }
  Check(each, "each integer goes to its own part of the shape, in hundredths, held at its limits");
  const Curve curve = Drawn(true, 600, {{1, 1}, {100, 90}});
  const dvbridge_shape drawn = ShapeOf(0, 0, 0, 0, 0, &curve);
  Check(!dvbridge_shape_neutral(&drawn) && drawn.points == 2 && drawn.made_for == 600.0f && drawn.point[1][1] == 90.0f, "a curve that was drawn goes in the shape");
}

static void States()
{
  std::set<std::string> ids;
  std::set<int> words;
  for (int i = 0; i <= static_cast<int>(State::TRUE_BLACK); ++i)
  {
    ids.insert(StateId(static_cast<State>(i)));
    words.insert(StateWord(static_cast<State>(i)));
  }
  Check(ids.size() == static_cast<size_t>(State::TRUE_BLACK) + 1 && words.size() == ids.size(), "each state has its own name and its own words");
  const auto is = [](Part part, Facts facts, State state) { return StateOf(part, facts) == state; };
  bool centre = true, tv = true, prime = true, none = true;
  for (int i = 0; i < PARTS; ++i)
    for (int way = 0; way <= static_cast<int>(Way::MAPPED); ++way)
    {
      const Part part = static_cast<Part>(i);
      Facts facts;
      facts.way = static_cast<Way>(way);
      facts.steps = true;
      centre = centre && is(part, facts, State::CENTRE);
      facts.parts[i] = {true, false, false};
      // (the shape of the screen is of where the picture goes, whoever makes its light: States of the shape, below)
      if (part == Part::SCREEN)
        continue;
      if (facts.way == Way::TV)
        tv = tv && is(part, facts, State::TV_MAPS);
      if (facts.way == Way::PRIME)
        prime = prime && is(part, facts, State::NO_SHADERS);
      if (facts.way == Way::NONE)
        none = none && is(part, facts, State::NO_VIDEO);
    }
  Check(centre, "what is not set is in its centre, however the picture goes out");
  Check(tv && prime && none, "nothing acts where the TV makes the picture, on a video of DRM PRIME, or without one");
  Facts all;
  for (auto& part : all.parts)
    part.set = true;
  all.steps = all.hdr10 = all.measured = true;
  all.black = FilmBlack::TAKEN_OUT;
  all.way = Way::MAPPED;
  bool applied = true;
  for (int i = 0; i < PARTS; ++i)
    applied = applied && is(static_cast<Part>(i), all, State::APPLIED);
  Check(applied, "all of it acts on HDR10 that is mapped and measured");
  Facts sdr = all;
  sdr.way = Way::AS_IT_IS;
  Check(is(Part::FINE, sdr, State::APPLIED) && is(Part::FILE, sdr, State::APPLIED) && is(Part::GREYS, sdr, State::APPLIED) &&
            is(Part::COLOUR, sdr, State::APPLIED) && is(Part::CURVE, sdr, State::NOTHING_TO_MAP) && is(Part::COLOURS, sdr, State::NOTHING_TO_MAP) &&
            is(Part::SPEED, sdr, State::NOTHING_TO_MAP) && is(Part::PEAK, sdr, State::NOTHING_TO_MAP) &&
            is(Part::BLACK, sdr, State::NOTHING_TO_MAP),
        "on SDR as it is: the display's steps and the colour, not the curve");
  sdr.way = Way::SDR_IN_HDR;
  Check(is(Part::FINE, sdr, State::DISPLAY_IN_HDR) && is(Part::FILE, sdr, State::DISPLAY_IN_HDR) && is(Part::GREYS, sdr, State::DISPLAY_IN_HDR) &&
            is(Part::COLOUR, sdr, State::APPLIED),
        "on SDR inside HDR: the colour alone");
  Facts dv = all;
  dv.hdr10 = dv.measured = false;
  Check(is(Part::SPEED, dv, State::FROM_METADATA) && is(Part::PEAK, dv, State::FROM_METADATA) && is(Part::CURVE, dv, State::APPLIED),
        "Dolby Vision that is mapped says its own light");
  Facts unmeasured = all;
  unmeasured.measured = false;
  Check(is(Part::SPEED, unmeasured, State::NOT_MEASURED) && is(Part::PEAK, unmeasured, State::APPLIED), "without measuring there are no times of scenes, and the peak is used");
  Facts bad = all;
  for (auto& part : bad.parts)
    part.bad = true;
  Check(is(Part::FINE, bad, State::NOT_USABLE) && is(Part::COLOURS, bad, State::NOT_USABLE) && is(Part::CURVE, bad, State::NOT_USABLE) && is(Part::GREYS, bad, State::NOT_USABLE),
        "what cannot be used is said");
  Facts failed = all;
  failed.steps = false;
  failed.failed = true;
  Check(is(Part::FINE, failed, State::GPU_FAILED) && is(Part::COLOUR, failed, State::GPU_FAILED) && is(Part::CURVE, failed, State::APPLIED), "a GPU that could not draw the steps is said, never that they act");
  Facts slow = all;
  slow.colourOut = true;
  Check(is(Part::COLOUR, slow, State::TOO_SLOW) && is(Part::FINE, slow, State::APPLIED) && is(Part::GREYS, slow, State::APPLIED) &&
            is(Part::FILE, slow, State::APPLIED),
        "a colour that the GPU does not keep up with is said, and what corrects the display stays");
  Facts reading = all;
  reading.parts[static_cast<size_t>(Part::GREYS)].loading = true;
  Facts notyet = all;
  notyet.steps = false;
  Check(is(Part::GREYS, reading, State::LOADING) && is(Part::FINE, notyet, State::LOADING), "what is being read, or was not drawn yet, does not act yet");
  bool screen = true;
  for (int way = 0; way <= static_cast<int>(Way::MAPPED); ++way)
    for (const bool native : {false, true})
    {
      Facts shape = all;
      shape.way = static_cast<Way>(way);
      shape.native = native;
      screen = screen && is(Part::SCREEN, shape, shape.way == Way::NONE ? State::NO_VIDEO : native ? State::STAYS : State::APPLIED);
    }
  Check(screen, "the shape of the screen: every video goes into it, whoever makes its light, but native Dolby Vision, that stays, which is said");
  Facts black = all;
  bool said = true;
  for (const auto& [of, state] : {std::pair{FilmBlack::NOT_MEASURED, State::NOT_MEASURED}, std::pair{FilmBlack::LEARNING, State::LEARNING},
                                  std::pair{FilmBlack::TRUE_BLACK, State::TRUE_BLACK}, std::pair{FilmBlack::TAKEN_OUT, State::APPLIED}})
  {
    black.black = of;
    said = said && is(Part::BLACK, black, state);
  }
  Check(said, "the black of the film: not known, being learned, a true one, or taken out: each is said, and only the last one acts");
}

// Why a file is not read quotes the file, whose text may be in any encoding: it goes to a screen, to a log and to a phone
static void Refused()
{
  std::string e(39, 'e');
  const std::string files[] = {"LUT_3D_SIZE 2\nVOIL\xC0 1\n", "caf\xE9 1\n", e + "\xC3\xA9 1\n", "a\x01z 1\n",
                               "<ProcessList id=\"1\" compCLFversion=\"3\"><Matri\xE9 inBitDepth=\"32f\" outBitDepth=\"32f\"/></ProcessList>",
                               "<ProcessList id=\"1\" compCLFversion=\"3\"><Range inBitDepth=\"32f\" outBitDepth=\"32f\" style=\"\xC3\xA9\"/></ProcessList>",
                               "<ProcessList id=\"1\" compCLFversion=\"3\"><LUT1D inBitDepth=\"32f\" outBitDepth=\"32f\"><Array dim=\"2 1\">0 \xE9</Array></LUT1D></ProcessList>"};
  for (const std::string& file : files)
  {
    char why[256] = {};
    dvbridge_lut* lut = dvbridge_lut_parse(file.data(), file.size(), file[0] == '<' ? "a.clf" : "a.cube", dvbridge_lut_range{0.0f, 255.0f}, why, sizeof(why));
    bool plain = why[0] != '\0';
    for (const char* c = why; *c; ++c)
      plain = plain && *c >= 0x20 && *c <= 0x7e;
    Check(!lut && plain && std::strchr(why, '?'), std::string("a file with other bytes than plain text is refused in plain text: ") + why);
    dvbridge_lut_free(&lut);
  }
}

int main()
{
  Refused();
  Fine();
  In3D();
  OwnColours();
  Drawing();
  Integers();
  States();
  std::printf(g_failures ? "FAILED: %d of %d\n" : "PASSED: %d failed of %d\n", g_failures, g_checks);
  return g_failures ? 1 : 0;
}
