/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (2.0): host test of what "Try 48 Hz on this display" decides (windowing/Mode48.h, the real header of the
 * tree), against the modes of CTA-861 as Linux has them (kernel_tables.h, made by mode48/kernel_modes.py from the
 * kernel source of the build folder):
 *  - CTA_48HZ is every 48 Hz timing of the kernel's tables, one of each, and nothing else;
 *  - Doubled() of each mode of the tables: the kernel's 48 Hz mode of the same totals at twice the clock where there
 *    is one, else nothing; at 47.952 Hz, the clock that the kernel gives the 1/1.001 variant of that 48 Hz mode
 *    (cea_mode_alternate_clock()); nothing for a 23.976 Hz variant, an interlaced mode, or a mode of another rate;
 *  - what a resolution of the mode says it is made of, written and read back; what is not one;
 *  - the frame rates that the mode is for;
 *  - Decide(): with the setting off, "no" whatever else is asked (every combination); each rule alone, in its order;
 *  - the answers of the displays, kept as text and read back (lines of Windows, lines that are not one);
 *  - the resolutions made: each at a place of its own after every place of a list, the same one for the same mode
 *    and choice of Kodi with the same list, never changed, stale once the list is made again, at most MAX_DOUBLED.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -I <kernel_tables.h> mode48_test.cpp
 */
#include "kernel_tables.h"
#include "windowing/Mode48.h"

#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace KODI::WINDOWING::MODE48;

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

static Timing TimingOf(const KMode& k)
{
  return {k.clock, k.hd, k.hss, k.hse, k.ht, k.vd, k.vss, k.vse, k.vt, k.flags};
}
static std::string Name(const KMode& k)
{
  return "VIC " + std::to_string(k.vic) + " (" + std::to_string(k.hd) + "x" + std::to_string(k.vd) +
         ((k.flags & K_INTERLACE) ? "i" : "") + "@" + std::to_string(k.vrefresh) + ")";
}
static bool Same(const Timing& a, const KMode& b)
{
  return a.clock == b.clock && a.hdisplay == b.hd && a.hsyncStart == b.hss && a.hsyncEnd == b.hse &&
         a.htotal == b.ht && a.vdisplay == b.vd && a.vsyncStart == b.vss && a.vsyncEnd == b.vse &&
         a.vtotal == b.vt && (a.flags & TIMING_FLAGS) == (b.flags & TIMING_FLAGS);
}
// The kernel's 48 Hz mode that is base at twice its clock, with the same totals, porches and syncs (from the tables)
static const KMode* Kernel48Of(const KMode& base)
{
  if (base.vrefresh != 24 || (base.flags & (K_INTERLACE | K_DBLSCAN)) != 0 ||
      static_cast<long long>(base.clock) * 1000 != 24LL * base.ht * base.vt)
    return nullptr;
  for (const KMode& k : KernelCta())
    if (k.vrefresh == 48 && k.clock == 2 * base.clock && k.hd == base.hd && k.hss == base.hss &&
        k.hse == base.hse && k.ht == base.ht && k.vd == base.vd && k.vss == base.vss && k.vse == base.vse &&
        k.vt == base.vt && k.flags == base.flags && k.aspect == base.aspect)
      return &k;
  return nullptr;
}

int main()
{
  // The flags of DRM as Mode48.h has them (drm_mode.h, which it does not include)
  Check(FLAG_PHSYNC == K_PHSYNC && FLAG_NHSYNC == K_NHSYNC && FLAG_PVSYNC == K_PVSYNC && FLAG_NVSYNC == K_NVSYNC &&
            FLAG_INTERLACE == K_INTERLACE && FLAG_DBLSCAN == K_DBLSCAN,
        "the flags of a timing are those of drm_mode.h");

  // CTA_48HZ: the 48 Hz timings of the kernel, one of each
  std::vector<KMode> modes = KernelCta();
  for (const KMode& h : KernelHdmi())
    modes.push_back(h);
  std::vector<const KMode*> kernel48;
  for (const KMode& k : KernelCta())
    if (k.vrefresh == 48)
    {
      bool seen = false;
      for (const KMode* o : kernel48)
        seen = seen || Same(TimingOf(*o), k);
      if (!seen)
        kernel48.push_back(&k);
    }
  Check(kernel48.size() == std::size(CTA_48HZ),
        "CTA_48HZ has " + std::to_string(std::size(CTA_48HZ)) + " timings, the kernel " +
            std::to_string(kernel48.size()));
  for (const KMode* k : kernel48)
  {
    bool in = false;
    for (const Timing& t : CTA_48HZ)
      in = in || Same(t, *k);
    Check(in, "CTA_48HZ has the kernel's " + Name(*k));
  }
  for (const Timing& t : CTA_48HZ)
  {
    bool in = false;
    for (const KMode* k : kernel48)
      in = in || Same(t, *k);
    Check(in, "a timing of CTA_48HZ of " + std::to_string(t.hdisplay) + "x" + std::to_string(t.vdisplay) +
                  " at " + std::to_string(t.clock) + " kHz is one of the kernel's 48 Hz modes");
  }

  // Doubled() of each mode of the tables
  int doubled = 0;
  std::set<int> made;
  for (const KMode& k : modes)
  {
    const KMode* k48 = Kernel48Of(k);
    for (const bool ntsc : {false, true})
    {
      const std::optional<Timing> d = Doubled(TimingOf(k), ntsc);
      if (!k48)
      {
        Check(!d, "nothing is made of " + Name(k) + (ntsc ? " at 47.952 Hz" : " at 48 Hz"));
        continue;
      }
      if (!d)
      {
        Check(false, "the 48 Hz mode is made of " + Name(k) + (ntsc ? " at 47.952 Hz" : ""));
        continue;
      }
      KMode want = *k48;
      if (ntsc)
        want.clock = k48->alternateClock;
      Check(Same(*d, want),
            Name(k) + " gives " + Name(*k48) + " at " + std::to_string(want.clock) + " kHz: " +
                std::to_string(d->clock) + " kHz");
      if (ntsc)
        Check(k48->alternateClock != k48->clock && std::abs(d->clock * 1001.0 / 1000.0 - k48->clock) < 1.0,
              Name(*k48) + " at 47.952 Hz is its clock divided by 1.001");
      ++doubled;
      made.insert(k48->vic);
    }
    // the 23.976 Hz variant of a 24 Hz mode (its clock as the kernel makes it) makes nothing
    if (k.vrefresh == 24 && k.alternateClock != k.clock)
    {
      Timing variant = TimingOf(k);
      variant.clock = k.alternateClock;
      Check(!Doubled(variant, false) && !Doubled(variant, true),
            "nothing is made of the 23.976 Hz variant of " + Name(k));
    }
  }
  // VICs 32 and 72 (1920x1080), 86 (2560x1080), 93 and 103 (3840x2160), 98 (4096x2160), 194 and 202 (7680x4320),
  // 210 (10240x4320), and HDMI VICs 3 and 4, double; 60, 65 and 79 (1280x720, 1680x720) and 121 (5120x2160) do not
  Check(made == std::set<int>{111, 112, 113, 114, 115, 116, 197, 205, 213},
        "the 48 Hz modes made of the 24 Hz modes of the tables: VICs 111 to 116, 197, 205, 213");
  for (const int vic : {32, 93, 98, 86, 194})
  {
    const KMode& k = KernelCta()[vic <= 127 ? vic - 1 : 127 + (vic - 193)];
    Check(k.vic == vic && Doubled(TimingOf(k), false).has_value(), "VIC " + std::to_string(vic) + " doubles");
  }
  for (const int vic : {60, 65, 79, 121, 5, 20, 31, 16, 34, 95})
  {
    const KMode& k = KernelCta()[vic - 1];
    Check(k.vic == vic && !Doubled(TimingOf(k), false) && !Doubled(TimingOf(k), true),
          "VIC " + std::to_string(vic) + " does not double");
  }
  Check(doubled == 22, "11 modes double, at 48 and at 47.952 Hz: " + std::to_string(doubled));
  // VIC 93 at 47.952 Hz: 593407 kHz, as the kernel gives VIC 114 at 1/1.001
  {
    const std::optional<Timing> d = Doubled(TimingOf(KernelCta()[93 - 1]), true);
    Check(d && d->clock == 593407, "VIC 93 at 47.952 Hz: 593407 kHz");
  }
  // a timing that is not a mode: nothing
  Check(!Doubled({}, false) && !Doubled({74250, 1920, 2558, 2602, 2750, 1080, 1084, 1089, 0, 5}, false),
        "nothing is made of a timing without totals");
  {
    Timing t = TimingOf(KernelCta()[32 - 1]);
    t.flags |= FLAG_DBLSCAN;
    Check(!Doubled(t, false), "nothing is made of a doubled scan");
    t = TimingOf(KernelCta()[32 - 1]);
    t.flags = FLAG_NHSYNC | FLAG_NVSYNC;
    Check(!Doubled(t, false), "nothing is made of a 24 Hz mode of other syncs than CTA-861's");
    t = TimingOf(KernelCta()[32 - 1]);
    t.flags |= 1u << 14;
    Check(Doubled(t, false).has_value(), "the 3D layout or aspect ratio bits are not part of the timing");
  }

  // What a resolution of the mode is made of
  for (const auto& [place, clock, ntsc] : std::vector<std::tuple<int, int, bool>>{
           {0, 74250, false}, {17, 297000, true}, {4096, 1, false}, {999999999, 999999999, true}})
  {
    const std::string text = DoubledFrom(place, clock, ntsc);
    int p = -1, c = -1;
    bool n = !ntsc;
    Check(ParseDoubledFrom(text, p, c, n) && p == place && c == clock && n == ntsc, "read back: " + text);
  }
  Check(DoubledFrom(3, 74250, true) == "3/74250/1001" && DoubledFrom(3, 74250, false) == "3/74250/1000",
        "written: place/clock/1000 or 1001");
  for (const char* bad : {"", "1/2", "a/1/1000", "1/0/1000", "1/1/999", "1/1/1002", "1/1/1000/", "-1/1/1000",
                          "1/1/1000x", "1234567890/1/1000", " 1/1/1000", "1//1000", "/1/1000", "1/1/", "1/+1/1000"})
  {
    int p = 7, c = 7;
    bool n = false;
    Check(!ParseDoubledFrom(bad, p, c, n), std::string("not one: \"") + bad + "\"");
  }

  // The frame rates
  for (const float fps : {48.0f, 47.999f, 48.009f})
    Check(Is48(fps) && !Is47952(fps), "48 fps: " + std::to_string(fps));
  for (const float fps : {48000.0f / 1001.0f, 47.952f, 47.96f, 47.943f})
    Check(Is47952(fps) && !Is48(fps), "47.952 fps: " + std::to_string(fps));
  for (const float fps : {24.0f, 23.976f, 25.0f, 29.97f, 47.94f, 48.011f, 50.0f, 59.94f, 60.0f, 96.0f, 0.0f})
    Check(!Is48(fps) && !Is47952(fps), "not for the mode: " + std::to_string(fps));

  // Decide(): with the setting off, no whatever else is asked
  {
    int combinations = 0;
    bool allNo = true;
    for (int bits = 0; bits < (1 << 9); ++bits)
      for (const float fps : {24.0f, 47.952f, 48.0f, 60.0f})
        for (const float refresh : {0.0f, 48.0f, 60.0f, 120.0f})
          for (const Answer answer : {Answer::NONE, Answer::KEPT, Answer::REFUSED})
          {
            Query q;
            q.setting = false;
            q.fps = fps;
            q.refresh = refresh;
            q.answer = answer;
            q.is3D = bits & 1;
            q.byOverride = bits & 2;
            q.wholeMultipleKept = bits & 4;
            q.progressive2D = bits & 8;
            q.announced = bits & 16;
            q.base = bits & 32;
            q.known = bits & 64;
            q.otherAsked = bits & 128;
            const Decision d = Decide(q);
            allNo = allNo && d.verdict == Verdict::NO && std::string(d.why) == "off";
            ++combinations;
          }
    Check(allNo, "with the setting off, no (\"off\") in each of " + std::to_string(combinations) + " combinations");
  }
  // ... each rule alone, from a video that is asked about
  const auto asked = []
  {
    Query q;
    q.setting = true;
    q.fps = 48.0f;
    q.progressive2D = true;
    q.refresh = 60.0f;
    q.base = true;
    q.known = true;
    return q;
  };
  {
    const Decision d = Decide(asked());
    Check(d.verdict == Verdict::ASK, "a 48 fps video in 60 Hz, a 24 Hz mode of CTA-861, a known display: asked");
    Query q = asked();
    q.fps = 47.952f;
    Check(Decide(q).verdict == Verdict::ASK, "... and at 47.952 fps");
  }
  struct Rule
  {
    const char* name;
    void (*set)(Query&);
    Verdict verdict;
    const char* why;
  };
  const Rule rules[] = {
      {"a video of 24 fps", [](Query& q) { q.fps = 24.0f; }, Verdict::NO, "the video is not of 47.952 or 48 fps"},
      {"a 3D video", [](Query& q) { q.is3D = true; }, Verdict::NO,
       "a 3D video: 3D goes in the modes that the display announces for it"},
      {"an override", [](Query& q) { q.byOverride = true; }, Verdict::NO,
       "a refresh rate override of advancedsettings.xml chose the mode"},
      {"a whole-number multiple kept", [](Query& q) { q.wholeMultipleKept = true; }, Verdict::NO,
       "the mode the display is in is kept as a whole-number multiple"},
      {"Kodi's choice interlaced or 3D or no mode of the list", [](Query& q) { q.progressive2D = false; },
       Verdict::NO, "Kodi's choice is not a progressive 2D mode of the display"},
      {"Kodi's choice at 48 Hz", [](Query& q) { q.refresh = 48.0f; }, Verdict::NO,
       "Kodi's choice shows each picture the same number of times already"},
      {"Kodi's choice at 96 Hz", [](Query& q) { q.refresh = 96.0f; }, Verdict::NO,
       "Kodi's choice shows each picture the same number of times already"},
      {"Kodi's choice at 144 Hz", [](Query& q) { q.refresh = 144.0f; }, Verdict::NO,
       "Kodi's choice shows each picture the same number of times already"},
      {"announced", [](Query& q) { q.announced = true; }, Verdict::NO,
       "the display announces a mode at the video's rate at that size"},
      {"no 24 Hz mode of CTA-861", [](Query& q) { q.base = false; }, Verdict::NO,
       "the display has no 24 Hz mode of CTA-861 at that size whose 48 Hz mode CTA-861 has (in the whitelist, "
       "where there is one)"},
      {"a display not known", [](Query& q) { q.known = false; }, Verdict::NO,
       "the display is not known by its EDID"},
      {"refused", [](Query& q) { q.answer = Answer::REFUSED; }, Verdict::NO,
       "the display did not keep it (refused, no answer, or the driver did not take it); turn the setting off and "
       "on to ask again"},
      {"kept", [](Query& q) { q.answer = Answer::KEPT; }, Verdict::USE, "the display kept it"},
      {"another question open", [](Query& q) { q.otherAsked = true; }, Verdict::NO,
       "a question about another mode is open"},
      {"kept, with another question open", [](Query& q) { q.answer = Answer::KEPT; q.otherAsked = true; },
       Verdict::USE, "the display kept it"},
      {"Kodi's choice at 120 Hz (2.5 times)", [](Query& q) { q.refresh = 120.0f; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
      {"Kodi's choice at 50 Hz", [](Query& q) { q.refresh = 50.0f; }, Verdict::ASK,
       "the first time on this display at this size: it is asked"},
  };
  for (const Rule& r : rules)
  {
    Query q = asked();
    r.set(q);
    const Decision d = Decide(q);
    Check(d.verdict == r.verdict && std::string(d.why) == r.why,
          std::string(r.name) + ": " + std::to_string(static_cast<int>(d.verdict)) + " \"" + d.why + "\"");
  }
  // ... in their order: each rule before the next ones
  {
    Query q = asked();
    q.is3D = true;
    q.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "a 3D video is not given a mode that the display kept");
    q = asked();
    q.byOverride = true;
    q.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "an override is not replaced by a mode that the display kept");
    q = asked();
    q.wholeMultipleKept = true;
    q.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "a mode kept as a multiple is not replaced by one the display kept");
    q = asked();
    q.announced = true;
    q.answer = Answer::KEPT;
    Check(Decide(q).verdict == Verdict::NO, "an announced mode is not replaced by one the display kept");
    q = asked();
    q.fps = 47.952f;
    q.refresh = 47.952f * 2;
    Check(Decide(q).verdict == Verdict::NO, "47.952 fps in 95.904 Hz: each picture twice already");
  }

  // The answers
  {
    const std::string a = KeyOf("abc", 3840, 2160, false), b = KeyOf("abc", 3840, 2160, true);
    Check(a == "abc/3840x2160/SDR" && b == "abc/3840x2160/HDR", "the key: display/WxH/SDR or HDR");
    CAnswers answers;
    Check(answers.Empty() && answers.Of(a) == Answer::NONE && answers.Text().empty(), "no answers at first");
    Check(!answers.Set("", Answer::KEPT) && !answers.Set(a, Answer::NONE), "no answer without a key or a value");
    Check(answers.Set(a, Answer::KEPT) && !answers.Set(a, Answer::KEPT) && answers.Set(b, Answer::REFUSED),
          "an answer kept (changed once)");
    Check(answers.Of(a) == Answer::KEPT && answers.Of(b) == Answer::REFUSED && answers.Of("x") == Answer::NONE,
          "each key has its answer");
    const std::string text = answers.Text();
    // (in the order of the keys)
    Check(text == b + "\trefused\n" + a + "\tkept\n", "kept as text: " + text);
    CAnswers back;
    back.Parse(text);
    Check(back.Text() == text, "read back");
    CAnswers windows;
    windows.Parse(a + "\tkept\r\n" + b + "\trefused\r\n");
    Check(windows.Of(a) == Answer::KEPT && windows.Of(b) == Answer::REFUSED, "lines of Windows read");
    CAnswers bad;
    bad.Parse("no tab\n\tkept\nk\tmaybe\nk\tkept\textra\n" + a + "\tkept");
    Check(bad.Text() == a + "\tkept\n", "lines that are not one are left out: " + bad.Text());
    CAnswers again;
    again.Parse(text);
    again.Parse("");
    Check(again.Empty(), "a text read again replaces the answers");
    Check(answers.Forget() && answers.Empty() && !answers.Forget(), "forgotten, once");
  }

  // The resolutions made
  {
    Check(FIRST_DOUBLED > 0x10000 && !CDoubledModes<int>::Is(FIRST_DOUBLED - 1) && CDoubledModes<int>::Is(FIRST_DOUBLED),
          "a place of a resolution made is beyond every place of a list");
    CDoubledModes<std::string> m;
    const int a = m.Add("A", "1/74250/1000", 20, 20, -1);
    const int b = m.Add("B", "1/74250/1001", 20, 20, -1);
    const int c = m.Add("C", "1/74250/1000", 21, 21, -1);
    const int d = m.Add("D", "1/74250/1000", 21, 30, -1);
    Check(a == FIRST_DOUBLED && b == FIRST_DOUBLED + 1 && c == FIRST_DOUBLED + 2 && d == FIRST_DOUBLED + 3,
          "each one at a place of its own (another choice it was made for, too)");
    Check(m.Add("A2", "1/74250/1000", 20, 20, -1) == a && *m.Of(a) == "A" && m.Add("D2", "1/74250/1000", 21, 30, -1) == d,
          "the same mode and choices: the same place, unchanged");
    Check(m.FallbackOf(a) == 20 && m.FallbackOf(c) == 21 && m.FallbackOf(d) == 21 && m.FallbackOf(17) == 17 &&
              m.FallbackOf(FIRST_DOUBLED + 99) == FIRST_DOUBLED + 99,
          "Kodi's own choice of each; any other place is itself");
    Check(m.StartOf(a) == 20 && m.StartOf(c) == 21 && m.StartOf(d) == 30 && m.StartOf(17) == 17 &&
              m.StartOf(FIRST_DOUBLED + 99) == FIRST_DOUBLED + 99,
          "the choice that each was made for; any other place is itself");
    Check(m.Live(a) && !m.Live(17) && !m.Live(FIRST_DOUBLED + 99) && m.Of(FIRST_DOUBLED + 99) == nullptr &&
              m.Of(17) == nullptr,
          "live: only those made");
    const std::string* kept = m.Of(a);
    m.NewList();
    Check(!m.Live(a) && m.Of(a) == kept && *m.Of(a) == "A" && m.FallbackOf(a) == 20 && m.StartOf(a) == 20,
          "with a new list: stale, and unchanged where it is");
    const int a2 = m.Add("A'", "1/74250/1000", 20, 20, -1);
    Check(a2 == FIRST_DOUBLED + 4 && m.Live(a2) && *m.Of(a) == "A", "made again with the new list: a new place");
    CDoubledModes<int> full;
    bool ok = true;
    for (std::size_t i = 0; i < MAX_DOUBLED; ++i)
      ok = ok && full.Add(static_cast<int>(i), std::to_string(i), 0, 0, -1) == FIRST_DOUBLED + static_cast<int>(i);
    Check(ok && full.Add(0, "more", 0, 0, -1) == -1 && full.Add(0, "0", 0, 0, -1) == FIRST_DOUBLED,
          "at most MAX_DOUBLED made; one made is found again");
    // chosen again while the display is in one made: the same one keeps its place, which stands in for the new choice
    CDoubledModes<std::string> n;
    const int x = n.Add("X", "x", 20, 20, -1);
    const int y = n.Add("Y", "y", 20, 20, x);
    Check(x == FIRST_DOUBLED && y == x + 1 && n.FallbackOf(x) == 20 && n.StartOf(x) == 20,
          "another one, from inside one made: a place of its own, the one the display is in unchanged");
    Check(n.Add("X2", "x", 34, 36, x) == x && *n.Of(x) == "X" && n.FallbackOf(x) == 34 && n.StartOf(x) == 36 &&
              n.Size() == 2,
          "the same one, from inside it: its place, which stands in for the new choice");
    Check(n.Add("X3", "x", 20, 20, y) == x + 2 && n.FallbackOf(x) == 34 && n.Add("X4", "x", 34, 36, 17) == x,
          "the same one, from inside another or from a mode of the list: as ever");
    n.NewList();
    Check(n.Add("X5", "x", 34, 36, x) == x + 3 && n.Live(x + 3) && n.FallbackOf(x) == 34 && n.StartOf(x) == 36,
          "the same one, from inside one made with the list before: a new place, the one before unchanged");
  }

  if (g_failures)
    std::printf("FAILED (%d of %d)\n", g_failures, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failures ? 1 : 0;
}
