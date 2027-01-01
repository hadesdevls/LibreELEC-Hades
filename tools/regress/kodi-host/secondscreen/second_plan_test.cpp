// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// second_plan_test.cpp: what the second screen decides (xbmc/windowing/gbm/SecondScreenPlan.h): its mode beside that of
// the first screen, HDR10 or not, where the picture lies on it, which eye of a 3D picture, which buffer is drawn and
// which goes out, what it gives up where the card has no time for both, when it goes on and off, and, with the menus on
// it, where the film is in them and when the first screen has the film alone. Prints a line per
// failed check and PASSED or FAILED (n) last.
#include "windowing/gbm/SecondScreenPlan.h"

#include <cstdio>
#include <string>

using namespace KODI::WINDOWING::GBM::SECOND_SCREEN;

static int failed = 0, checks = 0;
static void expect(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failed;
  }
}

static const std::vector<Mode> PROJECTOR{{1920, 1080, 60.0, true},     {1920, 1080, 59.94, false}, {1920, 1080, 50.0, false},
                                         {1920, 1080, 24.0, false},    {1920, 1080, 23.976, false}, {1280, 720, 60.0, false},
                                         {3840, 2160, 30.0, false},    {3840, 2160, 23.976, false}};
static const std::vector<Mode> TV{{3840, 2160, 60.0, true},   {3840, 2160, 119.88, false}, {3840, 2160, 120.0, false},
                                  {3840, 2160, 144.0, false}, {3840, 2160, 59.94, false},  {3840, 2160, 24.0, false},
                                  {3840, 2160, 23.976, false}, {4096, 2160, 24.0, false},  {1920, 1080, 60.0, false},
                                  {1920, 1080, 23.976, false}, {1280, 1024, 60.0, false},  {720, 480, 59.94, false}};
static const std::vector<Mode> MONITOR{{2560, 1440, 59.951, true}, {2560, 1440, 143.97, false}, {2560, 1440, 119.998, false},
                                       {1920, 1080, 60.0, false}};

static void is(const std::vector<Mode>& modes, double first, int lines, int w, int h, double hz, const char* what)
{
  const int at = ChooseMode(modes, first, lines);
  char say[200];
  std::snprintf(say, sizeof(say), "%s: %d x %d at %.3f, wanted %d x %d at %.3f", what, at < 0 ? 0 : modes[at].width,
                at < 0 ? 0 : modes[at].height, at < 0 ? 0.0 : modes[at].hz, w, h, hz);
  expect(at >= 0 && modes[at].width == w && modes[at].height == h && modes[at].hz == hz, say);
}

static void Modes()
{
  is(PROJECTOR, 23.976, 0, 1920, 1080, 23.976, "a film on a projector: its own size, the film's rate");
  is(PROJECTOR, 24.0, 0, 1920, 1080, 24.0, "a film of 24, and not of 23.976");
  is(PROJECTOR, 119.88, 0, 1920, 1080, 60.0, "a rate it has nothing for: the fastest");
  is(PROJECTOR, 25.0, 0, 1920, 1080, 50.0, "a film of 25: each picture twice");
  is(PROJECTOR, 0.0, 0, 1920, 1080, 60.0, "the menus: the mode it prefers");
  is(TV, 23.976, 0, 3840, 2160, 23.976, "a film on a TV: not the wider size, and not five times");
  is(TV, 59.94, 0, 3840, 2160, 59.94, "sixty, less one in a thousand");
  is(TV, 60.0, 0, 3840, 2160, 60.0, "sixty");
  is(TV, 23.976, SMALLER_LINES, 1920, 1080, 23.976, "smaller: the same shape, 1080 lines");
  is(TV, 59.94, SMALLER_LINES, 1920, 1080, 60.0, "smaller, near the rate");
  is(TV, 144.0, 0, 3840, 2160, 120.0, "nothing beyond 120, whatever the first one has");
  is(MONITOR, 23.976, 0, 2560, 1440, 119.998, "a monitor without the rate of the film: five times, near enough, and not 144");
  is(MONITOR, 24.0, 0, 2560, 1440, 119.998, "five times to the point");
  is(MONITOR, 60.0, 0, 2560, 1440, 119.998, "twice to the point before once and near enough");
  is(MONITOR, 59.951, 0, 2560, 1440, 59.951, "once to the point");
  expect(ChooseMode({}, 24.0, 0) == -1, "a display without modes");
  expect(ChooseMode({{1920, 1080, 165.0, true}, {1920, 1080, 144.0, false}}, 24.0, 0) == 1, "only faster ones: the slowest");
  expect(ChooseMode({{800, 600, 60.0, false}, {1920, 1080, 60.0, false}}, 60.0, 0) == 1, "none preferred: the largest");
  expect(ChooseMode({{1280, 1024, 60.0, true}, {640, 480, 60.0, false}}, 60.0, 720) == 0, "smaller of another shape is not taken");

  expect(CadenceOf(23.976, 23.976).kind == 0 && CadenceOf(23.976, 23.976).times == 1, "the same rate");
  expect(CadenceOf(119.88, 23.976).kind == 0 && CadenceOf(119.88, 23.976).times == 5, "five times");
  expect(CadenceOf(24.0, 23.976).kind == 1, "one in a thousand away");
  expect(CadenceOf(60.0, 24.0).kind == 2, "two and a half times");
  expect(CadenceOf(24.0, 60.0).kind == 2 && CadenceOf(24.0, 60.0).times == 0, "slower than the first one");
  expect(CadenceOf(0.0, 60.0).kind == 2 && CadenceOf(60.0, 0.0).kind == 2, "no rate");
}

static void Signal()
{
  const Sink hdr{true, true, true, 1000.0};
  expect(Hdr(true, hdr), "HDR on a display that takes it");
  expect(!Hdr(false, hdr), "a picture of SDR is not made HDR");
  expect(!Hdr(true, {false, true, true, 0.0}), "without PQ: SDR");
  expect(!Hdr(true, {true, false, true, 0.0}), "without BT.2020: SDR");
  expect(!Hdr(true, {true, true, false, 0.0}), "without ten bits: SDR");
  expect(ShowOf(0) == Show::OFF && ShowOf(1) == Show::SAME && ShowOf(2) == Show::MENUS && ShowOf(7) == Show::OFF, "the setting");
}

static void Places()
{
  expect(Fit(16.0 / 9.0, 1920, 1080) == Box{0, 0, 1920, 1080}, "the same shape: all of it");
  expect(Fit(16.0 / 9.0, 1920, 1200) == Box{0, 60, 1920, 1140}, "a taller screen: black above and below");
  expect(Fit(16.0 / 9.0, 2560, 1080) == Box{320, 0, 2240, 1080}, "a wider one: at the sides");
  expect(Fit(21.0 / 9.0, 1920, 1080) == Box{0, 128, 1920, 951}, "a wide first screen");
  expect(Fit(16.0 / 9.0, 1366, 768) == Box{0, 0, 1366, 768}, "a line or two away is filled");
  expect(Fit(4.0 / 3.0, 1920, 1080) == Box{240, 0, 1680, 1080}, "4:3");
  expect(Fit(0.0, 100, 50) == Box{0, 0, 100, 50} && Fit(1.0, 0, 0) == Box{0, 0, 0, 0}, "no shape, no screen");

  expect(PartOf(Eyes::ONE, 3840, 2160, 0) == Box{0, 0, 3840, 2160}, "a picture for both eyes: whole");
  expect(PartOf(Eyes::SIDE_BY_SIDE, 3840, 2160, 0) == Box{0, 0, 1920, 2160}, "side by side: the left half");
  expect(PartOf(Eyes::TOP_AND_BOTTOM, 3840, 2160, 0) == Box{0, 0, 3840, 1080}, "one over the other: the upper half");
  expect(PartOf(Eyes::FRAME_PACKED, 1920, 2205, 1080) == Box{0, 0, 1920, 1080}, "packed in a frame: the first 1080 lines");
  expect(PartOf(Eyes::FRAME_PACKED, 1920, 1080, 2205) == Box{0, 0, 1920, 1080}, "... never more than there is");
  expect(PartOf(Eyes::ROWS, 1920, 1080, 0) == Box{0, 0, 1920, 1080}, "a line for each: whole");
}

// the film in the menus: a place of theirs, and in it the picture of the first screen, whole
static void InTheMenus()
{
  const Box all{0, 0, 1920, 1080};
  expect(Inside(all, 0.0, 0.0, 1.0, 1.0, 16.0 / 9.0) == all, "a film in full screen: all of them");
  expect(Inside(all, 0.0, 0.0, 1.0, 1.0, 4.0 / 3.0) == Box{240, 0, 1680, 1080}, "... of another shape: whole, in the middle");
  expect(Inside(all, 0.5, 0.25, 0.75, 0.5, 16.0 / 9.0) == Box{960, 270, 1440, 540}, "a window of a skin: where it is");
  expect(Inside(all, 0.5, 0.0, 1.0, 1.0, 16.0 / 9.0) == Box{960, 270, 1920, 810}, "a taller one: the film whole in its middle");
  expect(Inside({0, 60, 1920, 1140}, 0.0, 0.0, 0.5, 0.5, 16.0 / 9.0) == Box{0, 60, 960, 600}, "menus with black above them: with them");
  expect(Inside({320, 0, 2240, 1080}, 0.25, 0.25, 0.75, 0.75, 16.0 / 9.0) == Box{800, 270, 1760, 810}, "... and at their sides");
  expect(Inside(all, -0.5, -0.5, 1.5, 1.5, 16.0 / 9.0) == all, "never outside of them");
  expect(Inside(all, 0.4, 0.4, 0.4, 0.9, 16.0 / 9.0) == Box{} && Inside(all, 0.6, 0.1, 0.4, 0.9, 16.0 / 9.0) == Box{}, "a window that closes: nothing");
}

static void Buffers()
{
  using B = CBuffers<3>;
  B b;
  expect(b.ToSend() == -1 && b.Shown() == -1, "nothing drawn: nothing goes out");
  const int first = b.ToDraw();
  expect(first == 0 && b.At(0) == B::Is::DRAWING && b.ToSend() == -1, "the first one drawn, and not sent before it is");
  b.Drawn(first);
  expect(b.ToSend() == first && b.At(first) == B::Is::SENT, "... then sent");
  const int second = b.ToDraw();
  b.Drawn(second);
  expect(second == 1 && b.ToSend() == -1, "the next waits for the flip of the first");
  // the display is slower: a newer picture takes the place of the one that waits
  const int third = b.ToDraw();
  expect(third == 2, "a third buffer to draw into while one is sent and one waits");
  b.Drawn(third);
  expect(b.At(second) == B::Is::FREE && b.At(third) == B::Is::DRAWN, "the newest is the one that waits");
  const int fourth = b.ToDraw();
  expect(fourth == second, "the buffer of the one left out is drawn into again");
  b.Flipped();
  expect(b.Shown() == first && b.ToSend() == third, "the flip came: the newest goes out");
  b.Flipped();
  expect(b.Shown() == third && b.At(first) == B::Is::FREE, "... and the one before is free");
  b.Drawn(fourth);
  expect(b.ToSend() == fourth, "the next");
  b.Refused();
  expect(b.Shown() == third && b.At(fourth) == B::Is::FREE, "refused: what the screen has stays");
  const int fifth = b.ToDraw();
  b.Dropped(fifth);
  expect(b.At(fifth) == B::Is::FREE && b.ToSend() == -1, "nothing came of a drawing");
  b.Drawn(fifth);
  expect(b.At(fifth) == B::Is::FREE, "what was not being drawn is not drawn");
  const int sixth = b.ToDraw();
  b.Off();
  expect(b.Shown() == -1 && b.At(sixth) == B::Is::DRAWING, "off: nothing is shown, what is drawn into stays so");
  // never the one on the screen or on its way to it
  B c;
  for (int i = 0; i < 200; ++i)
  {
    const int at = c.ToDraw();
    if (at >= 0)
    {
      expect(at != c.Shown() && c.At(at) == B::Is::DRAWING, "never drawn into while it is shown");
      c.Drawn(at);
    }
    c.ToSend();
    if (i % 3)
      c.Flipped();
  }
  // no fourth one: where all are taken a picture is left out
  CBuffers<2> d;
  d.Drawn(d.ToDraw());
  d.ToSend();
  d.Flipped();
  d.Drawn(d.ToDraw());
  d.ToSend();
  expect(d.ToDraw() == -1, "all taken: the picture is left out, and nothing waits");
}

static bool Feed(CSteps& s, double ms, double film, double period, int frames)
{
  bool changed = false;
  for (int i = 0; i < frames; ++i)
    changed = s.Took(ms, film, period) || changed;
  return changed;
}

static void Steps()
{
  using S = CSteps::Step;
  const int look = CSteps::FRAMES * CSteps::TIMES;
  {
    CSteps s;
    expect(!Feed(s, 2.0, 5.0, 16.7, 20 * look) && s.Now() == S::WHOLE, "there is time for both: whole, for ever");
    expect(s.Average() > 1.99 && s.Average() < 2.01 && s.FilmAverage() > 4.99 && s.FilmAverage() < 5.01, "the averages");
  }
  {
    CSteps s;
    expect(!Feed(s, 5.0, 12.0, 16.7, CSteps::FRAMES), "once is not enough");
    expect(Feed(s, 5.0, 12.0, 16.7, CSteps::FRAMES) && s.Now() == S::SMALLER, "no time for both, twice in a row: smaller");
    expect(!Feed(s, 1.5, 12.0, 16.7, 4 * look) && s.Now() == S::SMALLER, "that fits, and it does not go back");
  }
  {
    CSteps s;
    Feed(s, 5.0, 12.0, 16.7, CSteps::FRAMES);
    Feed(s, 1.0, 12.0, 16.7, CSteps::FRAMES);
    expect(!Feed(s, 5.0, 12.0, 16.7, CSteps::FRAMES) && s.Now() == S::WHOLE, "a moment without time now and then: whole");
  }
  {
    CSteps s;
    Feed(s, 5.0, 12.0, 16.7, look);
    Feed(s, 3.0, 12.0, 16.7, look);
    expect(s.Now() == S::HALF, "smaller is not enough: one of two pictures");
    int taken = 0;
    for (int i = 0; i < 10; ++i)
      taken += s.Takes();
    expect(taken == 5, "five of ten pictures");
    expect(!Feed(s, 3.0, 12.0, 16.7, 4 * look) && s.Now() == S::HALF, "half of 3 ms is within 2.2");
    Feed(s, 6.0, 12.0, 16.7, look);
    expect(s.Now() == S::OFF && !s.Takes(), "not even so: off");
    expect(!Feed(s, 6.0, 12.0, 16.7, 4 * look), "and that is all");
  }
  {
    // with the menus: before they go off, they are without the film, which is the one that takes time
    CSteps s(true);
    expect(s.Film() && s.Turn(), "the menus with the film in them");
    Feed(s, 6.0, 12.0, 16.7, look);
    expect(s.Now() == S::SMALLER && s.Film() && s.Turn() && s.Turn(), "smaller: in every frame");
    Feed(s, 6.0, 12.0, 16.7, look);
    int turns = 0;
    for (int i = 0; i < 10; ++i)
      turns += s.Turn();
    expect(s.Now() == S::HALF && s.Film() && turns == 5, "one of two pictures, of the menus and of the film in them");
    Feed(s, 6.0, 12.0, 16.7, look);
    expect(s.Now() == S::BARE && !s.Film() && s.Turn() && s.Turn(), "then without the film, and each change of the menus");
    int taken = 0;
    for (int i = 0; i < 10; ++i)
      taken += s.Takes();
    expect(taken == 5, "... with the menus on both, one of two pictures of the first screen");
    expect(!Feed(s, 3.0, 12.0, 16.7, 4 * look) && s.Now() == S::BARE, "... which are half of its time there too");
    s.Turn();
    Feed(s, 3.0, 12.0, 16.7, look);
    expect(s.Now() == S::OFF && !s.Film() && !s.Turn() && !s.Takes(), "not even so: off");
  }
  {
    CSteps s;
    Feed(s, 6.0, 12.0, 16.7, look);
    Feed(s, 6.0, 12.0, 16.7, look);
    Feed(s, 6.0, 12.0, 16.7, look);
    expect(s.Now() == S::OFF, "the same picture is never one without the film");
  }
  {
    CSteps s;
    expect(!Feed(s, 0.3, 40.0, 16.7, 4 * look) && s.Now() == S::WHOLE,
           "a film with no time of its own is not helped by turning off what takes next to nothing");
    expect(Feed(s, 0.5, 40.0, 16.7, look), "... but what takes more of it is");
  }
  {
    CSteps s;
    expect(!Feed(s, 6.0, -1.0, 16.7, 4 * look) && s.Now() == S::WHOLE, "the film's time not known: up to two fifths");
    expect(Feed(s, 7.0, -1.0, 16.7, look), "... and no more");
  }
  {
    CSteps s;
    Feed(s, 5.0, 12.0, 16.7, CSteps::FRAMES - 1);
    s.Forget();
    expect(!Feed(s, 5.0, 12.0, 16.7, 1) && !Feed(s, -1.0, 12.0, 16.7, 4 * look) && !Feed(s, 5.0, 12.0, 0.0, 4 * look),
           "another film begins again, and what is not known does not count");
  }
}

static void When()
{
  using W = CWhen;
  using D = CWhen::Do;
  const auto facts = [](int64_t now, bool wanted = true, bool first = true, bool moving = false, uint64_t display = 1)
  { return W::Facts{now, wanted, first, moving, display}; };
  {
    W w;
    expect(w.Tick(facts(0)) == D::NOTHING && w.Tick(facts(W::SETTLED - 1)) == D::NOTHING, "not before the first screen has settled");
    expect(w.Tick(facts(W::SETTLED)) == D::ON && w.On() && w.Tick(facts(W::SETTLED + 1)) == D::NOTHING, "then on, once");
    expect(w.Tick(facts(9000, false)) == D::OFF && !w.On() && w.Tick(facts(9001, false)) == D::NOTHING, "off when it is not wanted");
    expect(w.Tick(facts(9002)) == D::ON, "on again at once: the first screen has been on all along");
    expect(w.Tick(facts(9100, true, true, true)) == D::OFF, "off before the picture goes to another display");
    expect(w.Tick(facts(9200)) == D::NOTHING && w.Tick(facts(9200 + W::SETTLED)) == D::ON, "... and on once it is there");
  }
  {
    W w;
    w.Tick(facts(0));
    w.Tick(facts(1000, true, false));
    expect(w.Tick(facts(2000)) == D::NOTHING && w.Tick(facts(2000 + W::SETTLED)) == D::ON, "a first screen that goes off begins again");
    expect(w.Tick(facts(5000, true, false)) == D::NOTHING && w.On(), "one that is on stays while the first one is off for a moment");
  }
  {
    W w;
    w.Tick(facts(0));
    int64_t now = W::SETTLED;
    for (int i = 0; i < 3; ++i)
    {
      expect(w.Tick(facts(now)) == D::ON, "tried");
      expect(w.Failed(now) == (i < 2), "... again after the first times, not after the last");
      expect(w.Tick(facts(now + W::AGAIN - 1)) == D::NOTHING, "not before some seconds");
      now += W::AGAIN;
    }
    expect(w.GivenUp() && w.Tick(facts(now + 100000)) == D::NOTHING, "given up");
    expect(w.Tick(facts(now + 100001, true, true, false, 2)) == D::ON && !w.GivenUp(), "another display, or another setting: tried again");
    w.Failed(now + 100001);
    w.Tick(facts(now + 200000, true, true, false, 2));
    w.Shows();
    expect(w.Failed(now + 200001) && w.Failed(now + 200002), "once it showed pictures, what went wrong before does not count");
    w.GiveUp();
    expect(w.Tick(facts(now + 900000, true, true, false, 2)) == D::NOTHING, "given up at once");
  }
}

// when the first screen has the film alone
static void Alone()
{
  const auto facts = [](int64_t now, bool menus = true, bool plays = true, bool picture = true, bool other = false, bool changing = false)
  {
    CAlone::Facts f;
    f.now = now;
    f.menus = menus;
    f.changing = changing;
    f.plays = plays;
    f.picture = picture;
    f.other = other;
    return f;
  };
  {
    CAlone a;
    expect(!a.Tick(facts(0, false)) && !a.On(), "not without the menus on the second one");
    expect(!a.Tick(facts(1, false, true, true, false, true)), "... nor while they are on their way there");
    expect(!a.Tick(facts(2, true, false, false)), "nor without a film");
    expect(!a.Tick(facts(3, true, true, false)), "nor before its first picture");
    expect(!a.Tick(facts(4, true, true, true, true)), "nor under a screensaver or its like");
    expect(a.Tick(facts(5)) && a.On(), "with its first picture");
    expect(a.Tick(facts(6, true, true, false)), "and on, also with no picture for a moment (a screen of the disc)");
    expect(!a.Tick(facts(7, false)) && !a.On(), "the second one has the menus no longer: they are on the first one in that frame");
    expect(a.Tick(facts(8)), "... and back there once it has them");
    expect(!a.Tick(facts(9, true, true, true, true)), "something else to be seen on the first one: at once");
  }
  {
    CAlone a;
    a.Tick(facts(1000));
    expect(a.Tick(facts(1100, false, true, true, false, true)) && a.Tick(facts(1000 + CAlone::ANOTHER_MODE, false, true, true, false, true)),
           "another mode of the second one: a moment without menus");
    expect(a.Tick(facts(1200 + CAlone::ANOTHER_MODE)) && a.Tick(facts(1300 + CAlone::ANOTHER_MODE, false, true, true, false, true)),
           "... counted from when it had them last");
    expect(!a.Tick(facts(1201 + 2 * CAlone::ANOTHER_MODE, false, true, true, false, true)), "... and no longer than that");
  }
  {
    CAlone a;
    a.Tick(facts(0));
    expect(a.Tick(facts(CAlone::NEXT_FILM, true, false, false)), "between a film and the next one: alone");
    expect(a.Tick(facts(CAlone::NEXT_FILM + 10)) && a.Tick(facts(2 * CAlone::NEXT_FILM, true, false, false)), "... which begins the count again");
    expect(!a.Tick(facts(2 * CAlone::NEXT_FILM + 11, true, false, false)), "... and no longer than that");
    a.Tick(facts(50000));
    a.End();
    expect(!a.On() && !a.Tick(facts(50001, true, false, false)), "the playback ended: at once");
  }
}

static void Layouts()
{
  expect(PlainLayout(0), "lines");
  expect(!PlainLayout(0x00ffffffffffffffULL), "a layout that is not said");
  expect(PlainLayout(0x0100000000000001ULL) && PlainLayout(0x0100000000000002ULL) && PlainLayout(0x0100000000000009ULL), "Intel X, Y and 4");
  expect(!PlainLayout(0x0100000000000004ULL) && !PlainLayout(0x0100000000000006ULL) && !PlainLayout(0x010000000000000dULL),
         "Intel's compressed ones");
  // (AMD_FMT_MOD of GFX10.3: a swizzle of 64K R_X, and the same with DCC)
  expect(PlainLayout(0x0200000000001b03ULL) && !PlainLayout(0x0200000000003b03ULL), "AMD without and with DCC");
  expect(PlainLayout(0x0300000000606014ULL) && !PlainLayout(0x0300000000e06014ULL) && !PlainLayout(0x0300000001606014ULL),
         "NVIDIA's blocks without and with compression");
  expect(PlainLayouts({0, 0x0100000000000004ULL, 0x0100000000000009ULL}) == std::vector<uint64_t>({0, 0x0100000000000009ULL}), "of a list");
}

int main()
{
  Modes();
  Signal();
  Places();
  InTheMenus();
  Buffers();
  Steps();
  When();
  Alone();
  Layouts();
  if (failed)
    std::printf("FAILED (%d of %d)\n", failed, checks);
  else
    std::printf("PASSED\n");
  return failed != 0;
}
