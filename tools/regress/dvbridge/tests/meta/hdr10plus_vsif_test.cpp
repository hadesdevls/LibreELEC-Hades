// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of the places of the distribution of maxRGB in the HDR10+ InfoFrame (HDR10PlusVsif.h:
// VSIF_PERCENTAGES, DistributionFrom(), MakeVsif()) and of the line of the log for metadata that it
// cannot carry (CGap::Picture() with a reason); and, for the player information, what the display is
// sent: the payload that the kernel keeps (CHDR10PlusOutput::Sent()) and what it says (Describe()). And
// a tone curve of more than the nine Bezier curve anchors of the InfoFrame (FitNineAnchors()): sent as
// the curve of nine closest to it, or not at all; and a curve of nine or fewer as it went before.
//
// The InfoFrame has nine places, each of one percentage (1, 5, 10, 25, 50, 75, 90, 95 and 99); the
// metadata give each entry its percentage. The runner proves the checks with mutants of HDR10PlusVsif.h and
// HDR10PlusOutput.h: entries taken by their places, no reading of what is sent, each check of the curve
// of nine taken out; the checks of each fail there.
//
// Usage: hdr10plus_vsif_test (exit 0 when every check passed)

#include "HDR10PlusOutput.h"
#include "utils/HDR10PlusVsif.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using KODI::UTILS::HDR10PLUS::CGap;
using KODI::UTILS::HDR10PLUS::Payload;

static int g_failures = 0;
static int g_checks = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  if (!ok)
    ++g_failures;
}

static std::optional<Payload> Make(const AVDynamicHDRPlus& m, const char** why = nullptr)
{
  return KODI::UTILS::HDR10PLUS::MakeVsif(m, why);
}

static std::optional<Payload> Picture(CGap& g, const std::optional<Payload>& own, const char* why)
{
  return g.Picture(own, why);
}

// The metadata of FFmpeg's FATE test hevc-hdr10-plus-metadata (as the first host test has them)
static AVDynamicHDRPlus Fate()
{
  AVDynamicHDRPlus m{};
  m.itu_t_t35_country_code = 0xB5;
  m.application_version = 1;
  m.num_windows = 1;
  m.targeted_system_display_maximum_luminance = {400, 1};
  AVHDRPlusColorTransformParams& w = m.params[0];
  w.maxscl[0] = {3340, 100000};
  w.maxscl[1] = {2870, 100000};
  w.maxscl[2] = {2720, 100000};
  w.average_maxrgb = {510, 100000};
  const int percentages[9] = {1, 5, 10, 25, 50, 75, 90, 95, 99};
  const int percentiles[9] = {30, 2940, 255, 70, 1340, 1600, 1850, 1950, 2940};
  w.num_distribution_maxrgb_percentiles = 9;
  for (int i = 0; i < 9; ++i)
  {
    w.distribution_maxrgb[i].percentage = percentages[i];
    w.distribution_maxrgb[i].percentile = {percentiles[i], 100000};
  }
  w.fraction_bright_pixels = {1, 1000};
  w.tone_mapping_flag = 1;
  w.knee_point_x = {0, 4095};
  w.knee_point_y = {0, 4095};
  w.num_bezier_curve_anchors = 9;
  const int anchors[9] = {102, 205, 307, 410, 512, 614, 717, 819, 922};
  for (int i = 0; i < 9; ++i)
    w.bezier_curve_anchors[i] = {anchors[i], 1023};
  return m;
}

// A distribution of the given percentages, each value made so that its code in the InfoFrame tells it
// apart: entry k gets (16 * (10 + k) + 8) * 10 in 1/100000 (code 10 + k), so a place that takes another
// entry shows another code
static AVDynamicHDRPlus Distribution(int version, const std::initializer_list<int>& percentages)
{
  AVDynamicHDRPlus m = Fate();
  m.application_version = version;
  AVHDRPlusColorTransformParams& w = m.params[0];
  w.num_distribution_maxrgb_percentiles = static_cast<uint8_t>(percentages.size());
  int k = 0;
  for (int p : percentages)
  {
    w.distribution_maxrgb[k].percentage = static_cast<uint8_t>(p);
    w.distribution_maxrgb[k].percentile = {(16 * (10 + k)) * 10, 100000};
    ++k;
  }
  return m;
}

static std::string Hex(const std::optional<Payload>& p, int from = 5, int to = 14)
{
  if (!p)
    return "(none)";
  std::string s;
  char b[4];
  for (int i = from; i < to; ++i)
  {
    std::snprintf(b, sizeof(b), "%02X ", (*p)[i]);
    s += b;
  }
  return s;
}

// The FATE metadata in application version 0 (ST 2094-40 allows 15 anchors there) with a tone curve of
// these anchors, in 10 bits
static AVDynamicHDRPlus Curve(const std::vector<int>& anchors)
{
  AVDynamicHDRPlus m = Fate();
  m.application_version = 0;
  AVHDRPlusColorTransformParams& w = m.params[0];
  w.num_bezier_curve_anchors = static_cast<uint8_t>(anchors.size());
  for (size_t i = 0; i < anchors.size(); ++i)
    w.bezier_curve_anchors[i] = {anchors[i], 1023};
  return m;
}

// The points of the same Bezier curve one degree up (degree elevation): p from 0 to 1023 with its ends
static std::vector<double> Raised(const std::vector<double>& p)
{
  const size_t n = p.size();
  std::vector<double> q(n + 1);
  q[0] = p[0];
  q[n] = p[n - 1];
  for (size_t k = 1; k < n; ++k)
    q[k] = (static_cast<double>(k) * p[k - 1] + static_cast<double>(n - k) * p[k]) / static_cast<double>(n);
  return q;
}

// The anchors of a curve of nine (10 bits) raised to a curve of count anchors: rounded, and whether each
// came out whole
static std::vector<int> RaisedTo(const std::vector<int>& nine, size_t count, bool& whole)
{
  std::vector<double> p{0.0};
  for (int a : nine)
    p.push_back(a);
  p.push_back(1023.0);
  while (p.size() < count + 2)
    p = Raised(p);
  std::vector<int> a;
  whole = true;
  for (size_t k = 1; k + 1 < p.size(); ++k)
  {
    a.push_back(static_cast<int>(std::lround(p[k])));
    whole = whole && std::abs(p[k] - std::round(p[k])) < 1e-9;
  }
  return a;
}

static std::string List(const std::vector<int>& v)
{
  std::string s;
  for (int x : v)
    s += (s.empty() ? "" : " ") + std::to_string(x);
  return s;
}

// splitmix64, for the metadata of the digest of curves of nine or fewer
static uint64_t g_seed = 0x48445231302B2021ull;
static uint64_t Next()
{
  uint64_t z = (g_seed += 0x9E3779B97F4A7C15ull);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}
static int Below(uint64_t n)
{
  return static_cast<int>(Next() % n);
}

static double CurveError(const AVDynamicHDRPlus& m, const Payload& payload)
{
  const auto& w = m.params[0];
  const auto evaluate = [](std::array<double, 17> a, unsigned int degree, double x)
  {
    for (unsigned int n = degree; n > 0; --n)
      for (unsigned int i = 0; i < n; ++i)
        a[i] += x * (a[i + 1] - a[i]);
    return a[0];
  };
  std::array<double, 17> original{}, sent{};
  const unsigned int degree = w.num_bezier_curve_anchors + 1;
  for (unsigned int i = 1; i < degree; ++i)
    original[i] = KODI::UTILS::HDR10PLUS::Coded(w.bezier_curve_anchors[i - 1], 1023) / 1023.0;
  original[degree] = sent[10] = 1.0;
  for (unsigned int i = 1; i <= 9; ++i)
    sent[i] = payload[16 + i] * 4.0 / 1023.0;
  double worst = 0.0;
  for (unsigned int j = 0; j <= 4096; ++j)
  {
    const double x = static_cast<double>(j) / 4096;
    worst = std::max(worst, std::abs(evaluate(original, degree, x) - evaluate(sent, 10, x)));
  }
  return worst;
}

static void ConstrainedCurves()
{
  using namespace KODI::UTILS::HDR10PLUS;
  int kept = 0, keptSame = 0, recovered = 0, invalid = 0;
  double worst = 0.0;
  uint32_t seed = 0x59445348;
  for (unsigned int count = 10; count <= 15; ++count)
  {
    for (unsigned int n = 0; n < 112; ++n)
    {
      std::vector<int> anchors;
      if (n < 64)
      {
        const double power = 0.18 + n * 0.065;
        for (unsigned int i = 1; i <= count; ++i)
        {
          const double t = static_cast<double>(i) / (count + 1);
          const double v = n % 2 ? 1.0 - std::pow(1.0 - t, power) : std::pow(t, power);
          anchors.push_back(std::lround(v * 1023.0));
        }
      }
      else
      {
        for (unsigned int i = 0; i < count; ++i)
        {
          seed = seed * 1664525u + 1013904223u;
          anchors.push_back((seed >> 16) & 1023);
        }
        if (n % 4)
          std::sort(anchors.begin(), anchors.end());
      }
      const auto m = ::Curve(anchors);
      const char* oldWhy = nullptr;
      const auto before = FitNineAnchors(m.params[0], &oldWhy);
      const char* why = nullptr;
      const auto after = Make(m, &why);
      if (before)
      {
        ++kept;
        if (after && !why && std::equal(before->begin(), before->end(), after->begin() + 17))
          ++keptSame;
      }
      else if (after)
      {
        ++recovered;
        const double error = CurveError(m, *after);
        worst = std::max(worst, error);
        if (why || !oldWhy || !std::strstr(oldWhy, "has anchors that go down") ||
            !std::is_sorted(after->begin() + 17, after->begin() + 26) ||
            error > 3.0 / 1023.0)
          ++invalid;
      }
    }
  }
  Check(kept > 0 && keptSame == kept,
        "all " + std::to_string(kept) + " long curves accepted before retain the nine codes");
  Check(recovered > 0, "the constrained fit recovers " + std::to_string(recovered) + " previously refused curves");
  char text[160];
  std::snprintf(text, sizeof(text), "constrained curves: %d invalid, worst measured error %.6f/1023",
                invalid, worst * 1023.0);
  Check(invalid == 0 && worst <= 3.0 / 1023.0,
        text);

  std::array<double, 17> step{};
  for (unsigned int i = 8; i <= 16; ++i)
    step[i] = 1.0;
  const FIT::Codes linear{26, 51, 77, 102, 128, 153, 179, 205, 230};
  Check(!FIT::CertifiedError(step, 15, linear), "the continuous error bound refuses a distant curve");
}

int main()
{
  setvbuf(stdout, nullptr, _IOLBF, 0);
  std::printf("HDR10+ InfoFrame test, %s\n",
              "the new HDR10PlusVsif.h"
  );

  // ---------------------------------------------------------------- what was right stays
  {
    const Payload expected = {0x8B, 0x84, 0x90, 0x5A, 0x03, 0x00, 0x12, 0xFF, 0x00,
                              0x08, 0x0A, 0x0C, 0x0C, 0x12, 0x90, 0x00, 0x00, 0x1A,
                              0x33, 0x4D, 0x67, 0x80, 0x9A, 0xB3, 0xCD, 0xE7, 0x40};
    const char* why = "x";
    const auto p = Make(Fate(), &why);
    Check(p == expected && !why, "the FATE metadata (nine at 1 ... 99): the same 27 bytes, and no reason");
    // the standard nine, in their places: entry k in place k
    const auto q = Make(Distribution(1, {1, 5, 10, 25, 50, 75, 90, 95, 99}));
    bool places = q.has_value();
    for (int i = 0; q && i < 9; ++i)
      places = places && (i == 2 ? (*q)[5 + i] == 255 : (*q)[5 + i] == 10 + i);
    Check(places, "version 1, the nine: each entry in its place (the third as coded, 255): " + Hex(q));
    // version 0 with ten (98 before 99): the tenth in the ninth place, as before
    const auto v0 = Make(Distribution(0, {1, 5, 10, 25, 50, 75, 90, 95, 98, 99}));
    Check(v0 && (*v0)[13] == 10 + 9 && (*v0)[12] == 10 + 7 && (*v0)[7] == 10 + 2,
          "version 0, ten with 98 before 99: the 99th in the ninth place, the third coded: " + Hex(v0));
  }

  // ---------------------------------------------------------------- the place of each value
  {
    // version 1 with ten (hdr10plus_tool's second form): the 99th goes in the ninth place, not the 98th
    const auto p = Make(Distribution(1, {1, 5, 10, 25, 50, 75, 90, 95, 98, 99}));
    Check(p && (*p)[13] == 10 + 9,
          "version 1, ten with 98 before 99: the ninth place takes the 99th (it took the 98th): " + Hex(p));
  }
  {
    // a percentage that is not the one of its place, at each place: no InfoFrame
    const int standard[9] = {1, 5, 10, 25, 50, 75, 90, 95, 99};
    for (int at = 0; at < 9; ++at)
    {
      AVDynamicHDRPlus m = Distribution(1, {1, 5, 10, 25, 50, 75, 90, 95, 99});
      m.params[0].distribution_maxrgb[at].percentage = static_cast<uint8_t>(standard[at] + 1);
      const char* why = nullptr;
      const auto p = Make(m, &why);
      Check(!p, "the entry of place " + std::to_string(at + 1) + " at " + std::to_string(standard[at] + 1) +
                    " %: no InfoFrame (its value would go in the place of the one at " +
                    std::to_string(standard[at]) + " %): " + Hex(p));
      if (at == 0)
        Check(why && std::strstr(why, "distribution of maxRGB"), std::string("... and why: ") + (why ? why : ""));
    }
  }
  {
    struct
    {
      int version;
      std::initializer_list<int> percentages;
      const char* what;
    } cases[] = {
        {1, {1, 5, 10, 25, 50, 75, 90, 95}, "eight entries (the ninth place went out 0)"},
        {1, {1, 5, 10, 25, 50, 75, 90, 95, 99, 100}, "ten entries that end at 100"},
        {0, {1, 5, 10, 25, 50, 75, 90, 95, 97, 99}, "version 0, ten with 97 before 99"},
        {0, {1, 5, 10, 25, 50, 75, 90, 95, 99, 98}, "version 0, ten with 99 before 98"},
        {1, {1, 5, 10, 50, 25, 75, 90, 95, 99}, "the nine, two of them in each other's place"},
        {1, {1, 2, 5, 10, 25, 50, 75, 90, 95, 99, 100}, "eleven entries"},
        {1, {50}, "one entry"},
        {1, {}, "no entry"},
        {1, {10, 20, 30, 40, 50, 60, 70, 80, 90}, "nine entries of other percentages"},
    };
    for (const auto& c : cases)
    {
      const auto p = Make(Distribution(c.version, c.percentages));
      Check(!p, std::string(c.what) + ": no InfoFrame: " + Hex(p));
    }
  }
  {
    // the rest is as it was: no window, or a version above 1
    AVDynamicHDRPlus m = Fate();
    m.num_windows = 0;
    const char* why = nullptr;
    Check(!Make(m, &why), "no window: no InfoFrame");
    m = Fate();
    m.application_version = 2;
    Check(!Make(m, &why), "an application version above 1: no InfoFrame");
  }
  {
    // a tone curve of more Bezier curve anchors than the nine places of the InfoFrame (ST 2094-40 allows 15 in
    // version 0): the curve of nine closest to it (its first nine are the anchors of another curve), or none
    using KODI::UTILS::HDR10PLUS::Describe;
    // nine anchors, multiples of 11 (so that the curve raised to ten has whole anchors), and their InfoFrame
    const std::vector<int> curveOfNine = {253, 462, 616, 737, 825, 891, 946, 979, 1012};
    const char* why = "x";
    const auto ofNine = Make(Curve(curveOfNine), &why);
    Check(ofNine && !why && Describe(*ofNine).anchors == 9,
          "a curve of nine: the InfoFrame, anchors " + Hex(ofNine, 17, 26));
    bool whole = false;
    const std::vector<int> ten = RaisedTo(curveOfNine, 10, whole);
    why = "x";
    const auto ofTen = Make(Curve(ten), &why);
    Check(whole && ofTen == ofNine && !why,
          "the same curve as ten anchors (" + List(ten) + "): the InfoFrame of the nine, byte for byte, anchors " +
              Hex(ofTen, 17, 26));
    // the same curve as fifteen anchors, each rounded to 10 bits: the nine of the InfoFrame, within a code
    const std::vector<int> fifteen = RaisedTo(curveOfNine, 15, whole);
    why = "x";
    const auto ofFifteen = Make(Curve(fifteen), &why);
    bool close = ofFifteen.has_value() && !why;
    for (int i = 17; close && i < 26; ++i)
      close = std::abs((*ofFifteen)[i] - (*ofNine)[i]) <= 1 && (i == 17 || (*ofFifteen)[i] >= (*ofFifteen)[i - 1]);
    for (int i = 0; close && i < 27; ++i)
      close = (i >= 17 && i < 26) || (*ofFifteen)[i] == (*ofNine)[i];
    Check(close, "the same curve as fifteen anchors (" + List(fifteen) +
                     "): the nine anchors within a code of the nine's, never going down, the rest the same: " +
                     Hex(ofFifteen, 17, 26));

    // each reason not to send the curve of nine, each where only it holds
    struct
    {
      std::vector<int> anchors;
      const char* reason;
      const char* what;
    } refused[] = {
        // a step: the closest curve of nine starts below 0
        {{0, 0, 0, 0, 0, 0, 0, 1023, 1023, 1023, 1023, 1023, 1023, 1023, 1023},
         "has an anchor out of range",
         "fifteen anchors, a step from 0 to 1023"},
        // anchors that go up and down: no curve of nine comes within the bound (3.013 / 1023 at most from it)
        {{564, 395, 495, 711, 24, 1008, 15, 664, 398, 208, 863, 140, 658, 534},
         "is further from it than the InfoFrame's own coding moves a curve",
         "fourteen anchors that go up and down, a curve of nine at best 3.013 / 1023 from it"},
        // a curve of nine that goes down in its middle, raised to ten: the curve of nine is that one
        {RaisedTo({660, 660, 660, 330, 330, 330, 660, 803, 902}, 10, whole),
         "goes down",
         "ten anchors, a curve of nine that goes down raised"},
        // a curve that starts steep (a power of 0.3): its curve of nine never goes down, 0.42 / 1023 from it at
        // most, but its anchors go down and up again
        {{398, 507, 584, 645, 698, 743, 784, 822, 856, 888, 918, 946, 973, 999},
         "has anchors that go down",
         "fourteen anchors of a curve that starts steep"},
    };
    for (const auto& c : refused)
    {
      why = nullptr;
      const auto m = Curve(c.anchors);
      const bool orderOnly = std::strcmp(c.reason, "has anchors that go down") == 0;
      const bool none = orderOnly
          ? !KODI::UTILS::HDR10PLUS::FitNineAnchors(m.params[0], &why)
          : !Make(m, &why);
      Check(none && why && std::strstr(why, "Bezier curve anchors") && std::strstr(why, c.reason),
            std::string(c.what) + " (" + List(c.anchors) + "): the unrestricted fit refuses it, as its "
                "curve of nine " + c.reason + "; why: " + (why ? why : "(none)"));
      if (orderOnly)
      {
        why = nullptr;
        const auto p = Make(m, &why);
        Check(p && !why && std::is_sorted(p->begin() + 17, p->begin() + 26) &&
                  CurveError(m, *p) <= 3.0 / 1023.0,
              "the steep curve is sent with ordered anchors and its error within 3/1023");
      }
    }
    // more anchors than ST 2094-40 allows: none, and nothing read past the 15 of the metadata
    AVDynamicHDRPlus many = Curve(fifteen);
    many.params[0].num_bezier_curve_anchors = 16;
    why = nullptr;
    const auto ofMany = Make(many, &why);
    Check(!ofMany && why && std::strstr(why, "than SMPTE ST 2094-40 allows"),
          std::string("sixteen anchors: no InfoFrame; why: ") + (why ? why : "(none)"));

    // nine anchors or fewer, or no tone curve: the bytes as before (a digest of the InfoFrames of random
    // metadata, the one that the HDR10PlusVsif.h before the curve of nine gives, Kodi 8d51c87)
    uint64_t digest = 1469598103934665603ull; // FNV-1a
    const auto Eat = [&digest](uint8_t b)
    {
      digest ^= b;
      digest *= 1099511628211ull;
    };
    int sent = 0, curves = 0;
    for (int i = 0; i < 20000; ++i)
    {
      AVDynamicHDRPlus r = Fate();
      r.application_version = static_cast<uint8_t>(Below(2));
      r.targeted_system_display_maximum_luminance = {Below(5000), 1};
      AVHDRPlusColorTransformParams& w = r.params[0];
      w.average_maxrgb = {Below(100001), 100000};
      w.tone_mapping_flag = static_cast<uint8_t>(Below(4) != 0);
      w.num_bezier_curve_anchors = static_cast<uint8_t>(w.tone_mapping_flag ? Below(10) : Below(16));
      w.knee_point_x = {Below(4200), 4095};
      w.knee_point_y = {Below(4200), 4095};
      for (int k = 0; k < 15; ++k)
      {
        const int den = Below(4) ? 1023 : 1 + Below(5000);
        w.bezier_curve_anchors[k] = {Below(1100) - 20, den};
      }
      const auto p = Make(r);
      Eat(p.has_value());
      if (p)
      {
        ++sent;
        curves += w.tone_mapping_flag && w.num_bezier_curve_anchors > 0;
        for (uint8_t b : *p)
          Eat(b);
      }
    }
    char text[160];
    std::snprintf(text, sizeof(text),
                  "nine anchors or fewer, or no curve: 20000 random metadata, %d InfoFrames (%d with a curve), "
                  "digest %016llX",
                  sent, curves, static_cast<unsigned long long>(digest));
    Check(digest == 0x6BFDD1C987667917ull && sent == 20000 && curves > 13000, text);

    // and random curves of nine (multiples of 11, never going down) given as ten anchors: each the
    // InfoFrame of the nine, byte for byte
    int same = 0;
    for (int i = 0; i < 2000; ++i)
    {
      std::vector<int> q;
      for (int k = 0; k < 9; ++k)
        q.push_back(11 * Below(94));
      std::sort(q.begin(), q.end());
      const auto own = Make(Curve(q));
      const auto asTen = Make(Curve(RaisedTo(q, 10, whole)));
      same += whole && own && asTen == own;
    }
    Check(same == 2000, "2000 random curves of nine given as ten anchors: the InfoFrame of the nine, byte for "
                        "byte: " + std::to_string(same));

    AVDynamicHDRPlus m = Fate();
    m.application_version = 0;
    const auto nine = Make(m);
    Check(nine && KODI::UTILS::HDR10PLUS::Describe(*nine).anchors == 9, "nine anchors: the InfoFrame, with nine");
    m.params[0].tone_mapping_flag = 0;
    m.params[0].num_bezier_curve_anchors = 12;
    const auto flat = Make(m);
    Check(flat && KODI::UTILS::HDR10PLUS::Describe(*flat).anchors == 0, "no tone curve (its anchors not used): the InfoFrame, with none");
  }

  ConstrainedCurves();

  // ---------------------------------------------------------------- the log, once a stream
  {
    const Payload a = *Make(Fate());
    CGap g;
    const char* why = "a distribution of maxRGB that is not the one its InfoFrame carries";
    int told = 0;
    std::string first;
    // the first pictures with metadata it can carry, then pictures whose metadata it cannot
    for (int i = 0; i < 5; ++i)
      Picture(g, a, nullptr);
    for (int i = 0; i < 30; ++i)
    {
      const auto sent = Picture(g, std::nullopt, why);
      if (g.Message().find("cannot go in its InfoFrame") != std::string::npos)
      {
        if (!told++)
          first = g.Message();
      }
      // (a picture whose metadata cannot be carried counts as one without, but the last InfoFrame is not held
      // over it: its own metadata are not those)
      if (i == 3)
        Check(!sent, "a picture whose metadata cannot be carried: no InfoFrame, the last one is not held over it");
    }
    Check(told == 1 && first.find(why) != std::string::npos,
          "the log says once a stream that the metadata cannot be carried, and why: \"" + first + "\"");
    g.Flush();
    told = 0;
    for (int i = 0; i < 3; ++i)
    {
      Picture(g, std::nullopt, why);
      told += g.Message().find("cannot go in its InfoFrame") != std::string::npos;
    }
    Check(told == 0, "... not again after a seek");
    g.Reset();
    Picture(g, std::nullopt, why);
    Check(g.Message().find(why) != std::string::npos, "... and again in a new stream");
    CGap h;
    int said = 0;
    for (int i = 0; i < 20; ++i)
    {
      Picture(h, std::nullopt, nullptr);
      said += h.Message().find("cannot go in its InfoFrame") != std::string::npos;
    }
    Check(said == 0, "pictures that have no metadata say nothing of it");
  }

  // ---------------------------------------------------------------- what the display is sent
  {
    using KODI::UTILS::HDR10PLUS::Describe;
    const Payload a = *Make(Fate());
    // PB4 0x5A: version 1, target 13 x 32 = 416; PB5 3 x 16 = 48; PB14 0x12 x 16 = 288; 9 anchors
    const auto s = Describe(a);
    Check(s.version == 1 && s.target == 416 && s.average == 48 && s.p99 == 288 && s.anchors == 9 && !s.overlay,
          "what the FATE payload says: version " + std::to_string(s.version) + ", target " +
              std::to_string(s.target) + ", average " + std::to_string(s.average) + ", 99th " +
              std::to_string(s.p99) + ", " + std::to_string(s.anchors) + " anchors");
    Check(Describe(KODI::UTILS::HDR10PLUS::WithGraphicsOverlay(a, true)).overlay, "... and its overlay flag");
    AVDynamicHDRPlus m = Fate();
    m.targeted_system_display_maximum_luminance = {0, 1};
    m.params[0].tone_mapping_flag = 0;
    const auto profileA = Describe(*Make(m));
    Check(profileA.target == 0 && profileA.anchors == 0, "no target display and no curve (profile A): 0 and 0");
    m.targeted_system_display_maximum_luminance = {4000, 1};
    Check(Describe(*Make(m)).target == 992, "a target of 4000: the most the InfoFrame codes, 992 (976 or more)");

    using KODI::WINDOWING::GBM::CHDR10PlusOutput;
    Payload b = a;
    b[4] = 0x09;
    CHDR10PlusOutput o;
    Check(!o.Sent(std::nullopt) && !o.Sent(0) && !o.Sent(100), "nothing queued: nothing is sent");
    o.Queued(100, a);
    Check(o.Sent(100) == a, "the kernel keeps the blob queued: its payload is the one sent");
    Check(!o.Sent(0) && !o.Sent(std::nullopt), "the kernel keeps 0, or nothing: none is sent");
    Check(!o.Sent(77), "a value that was not queued here: none is known to be sent");
    o.Queued(101, b);
    Check(o.Sent(101) == b && o.Sent(100) == a,
          "two queued: the one that the kernel keeps (a commit may not have taken the last)");
    o.Queued(0, std::nullopt);
    Check(!o.Sent(0), "a clear queued and kept: none is sent");
    o.Queued(100, b); // (a blob id that comes back once its blob is gone)
    Check(o.Sent(100) == b, "a blob id queued again with another payload: the newest");
    for (uint64_t v = 200; v < 204; ++v)
      o.Queued(v, a);
    Check(!o.Sent(101), "a value older than the last four queued: not known any more");
    o.NewVideo();
    Check(!o.Sent(203), "a new video: nothing known from the one before");
  }

  std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "ALL PASSED");
  return g_failures ? 1 : 0;
}
