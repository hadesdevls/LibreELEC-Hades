/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The playback page of the player information, its logic without Kodi: what arrives from the source against what the
 * video takes (utils/ConnectionMeter.h), what happened since the video began (utils/PlaybackLedger.h), what can be
 * changed about it (utils/PlaybackRemedy.h), where it is read from (utils/SourceOrigin.h), the line that stays over
 * the video (utils/MiniInfo.h), the report of it (utils/PlaybackReport.h) and the QR code of that report
 * (utils/QrCode.h), read back here by a reader of its own from the tables of ISO/IEC 18004 and compared with its
 * published vectors.
 */
#include "utils/ConnectionMeter.h"
#include "utils/MiniInfo.h"
#include "utils/PlaybackLedger.h"
#include "utils/PlaybackRemedy.h"
#include "utils/PlaybackReport.h"
#include "utils/QrCode.h"
#include "utils/SourceOrigin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace
{
int g_failed = 0, g_run = 0;
void Check(bool ok, const char* what)
{
  ++g_run;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAILED: %s\n", what);
  }
}

// ---- the source
namespace C = KODI::UTILS::CONNECTION;
constexpr uint32_t FILM = 7'500'000; // 60 Mbit/s

struct Source
{
  C::CMeter meter;
  C::Sample s;
  Source()
  {
    s.counted = true;
    s.filmRate = FILM;
    s.steady = true;
    s.forward = 100'000'000;
    s.left = 40'000'000'000;
  }
  //! seconds of a source that gives `rate` bytes a second, the cache waiting `waited` of the time
  void Run(double seconds, double rate, double waited)
  {
    for (double t = 0; t < seconds; t += 0.5)
    {
      s.now += 0.5;
      s.film += 500;
      s.bytes += static_cast<uint64_t>(rate / 2);
      s.waitMs += static_cast<uint64_t>(500 * waited);
      if (s.forward >= 0)
        s.forward = std::max<int64_t>(0, s.forward + static_cast<int64_t>((rate - FILM) / 2));
      if (s.left > 0)
        s.left = std::max<int64_t>(0, s.left - static_cast<int64_t>(rate / 2));
      meter.Take(s);
    }
  }
};
bool Near(const std::optional<double>& v, double want, double off) { return v && std::fabs(*v - want) <= off; }

void SourceTests()
{
  {
    Source f;
    f.Run(1, FILM, 1.0);
    Check(f.meter.Now() == C::State::UNKNOWN && !f.meter.Arriving(), "a second says nothing of a source");
    f.Run(9, FILM * 4.0, 1.0);
    Check(f.meter.Now() == C::State::PLENTY && f.meter.Fastest(), "four times what the video takes is plenty");
    f.Run(20, FILM, 0.1);
    Check(f.meter.Now() == C::State::PLENTY && Near(f.meter.Arriving(), FILM, FILM * 0.02),
          "a full cache that takes only what is played: the source still gives more than enough");
    Check(f.meter.RoomLeft(), "and what arrives is only what was asked for (3.0.1)");
    Check(Near(f.meter.Fastest(), FILM * 4.0, FILM * 0.6), "and the most it gave is remembered");
  }
  {
    Source f;
    f.Run(20, FILM * 1.1, 1.0);
    Check(f.meter.Now() == C::State::TIGHT && !f.meter.EmptyIn(), "a tenth more than the video takes is just enough");
    Check(!f.meter.RoomLeft(), "and it is all that the source gives: no room is said (3.0.1)");
  }
  {
    Source f;
    f.s.forward = 750'000'000; // 100 s
    f.Run(20, FILM * 0.5, 1.0);
    Check(f.meter.Now() == C::State::SHORT, "half of what the video takes is not enough");
    Check(Near(f.meter.Ahead(), 90.0, 1.0), "what is held ahead, in seconds of the video");
    Check(Near(f.meter.EmptyIn(), 180.0, 4.0), "and it lasts twice as long as it plays while half arrives");
    f.Run(2, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::SHORT, "a burst does not change what is said at once");
    f.Run(14, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::PLENTY, "a source that recovers does");
  }
  {
    Source f;
    f.s.forward = 750'000'000;
    f.s.left = 100'000'000; // the end arrives before the cache is empty
    f.Run(8, FILM * 0.5, 1.0);
    Check(f.meter.Now() == C::State::TIGHT && !f.meter.EmptyIn(), "a slow source that still sends the end in time");
    f.Run(40, FILM * 0.5, 1.0);
    Check(f.meter.Now() == C::State::COMPLETE, "all of it is here");
  }
  {
    Source f;
    f.s.counted = false;
    f.s.forward = -1;
    f.Run(20, FILM, 0.0);
    Check(f.meter.Now() == C::State::UNKNOWN && !f.meter.Arriving() && !f.meter.Ahead() && !f.meter.RoomLeft(),
          "nothing is said of a source that does not count");
  }
  {
    Source f;
    f.s.filmRate = 0;
    f.Run(20, FILM, 1.0);
    Check(f.meter.Now() == C::State::UNKNOWN && f.meter.Arriving() && !f.meter.Ahead(),
          "without the rate of the video there is nothing to compare what arrives with");
  }
  {
    Source f;
    f.s.forward = 15'000'000; // 2 s, a start
    f.Run(3, FILM * 6.0, 1.0);
    f.Run(20, FILM * 1.5, 1.0);
    const double early = f.meter.LeastAhead() ? f.meter.LeastAhead()->seconds : 0.0;
    Check(early > 10.0, "the first seconds of a video are not its least margin");
    f.s.seeks++;
    f.s.forward = 1'000'000;
    f.Run(4, FILM * 6.0, 1.0);
    f.Run(20, FILM * 1.5, 1.0);
    Check(f.meter.LeastAhead() && f.meter.LeastAhead()->seconds == early, "nor are those after a seek");
    f.Run(40, FILM * 0.4, 1.0);
    Check(f.meter.LeastAhead() && f.meter.LeastAhead()->seconds < early && f.meter.LeastAhead()->film > 60'000,
          "a cache that empties is, with its time");
  }
  {
    Source f;
    f.Run(20, FILM * 0.5, 1.0);
    f.s.bytes = 0; // another file
    f.s.waitMs = 0;
    f.Run(1, FILM, 1.0);
    Check(!f.meter.Arriving(), "counters that went back begin another measure");
  }
  {
    Source f;
    f.s.waiting = true;
    f.Run(2, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::UNKNOWN, "a video that opens waits, and that is not told");
  }
  {
    Source f;
    f.Run(20, FILM * 3.0, 1.0);
    f.s.waiting = true;
    f.Run(2, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::PLENTY, "a short wait after a seek is not told");
    f.Run(2, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::WAITING, "one that goes on is");
    f.s.waiting = false;
    f.Run(0.5, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::PLENTY, "and its end, at once");
    f.Run(20, FILM * 0.5, 1.0);
    f.s.waiting = true;
    f.Run(20, FILM * 0.5, 1.0);
    Check(f.meter.Now() == C::State::SHORT, "a source that gives too little is that, waiting too");
  }
  {
    Source f;
    f.Run(20, FILM * 3.0, 1.0);
    f.s.looked = false; // a seek that the source does not answer holds the player
    f.s.waiting = true;
    f.Run(1.5, 0, 0.0);
    Check(f.meter.Arriving() && f.meter.Ahead(), "a player that did not look for a moment");
    f.Run(3, 0, 0.0);
    Check(!f.meter.Arriving() && !f.meter.Ahead() && f.meter.Now() == C::State::WAITING,
          "what it saw before it was held is not what is now");
    f.s.looked = true;
    f.s.waiting = false;
    f.Run(10, FILM * 3.0, 1.0);
    Check(f.meter.Now() == C::State::PLENTY && f.meter.Arriving(), "and it is measured again as it goes on");
  }
}

// ---- what happened
namespace L = KODI::UTILS::LEDGER;
struct Film
{
  L::CLedger ledger;
  L::Sample s;
  Film()
  {
    s.video = 1;
    s.steady = true;
    s.output = "Dolby Vision";
  }
  void Run(double seconds)
  {
    for (double t = 0; t < seconds; t += 0.5)
      Step();
  }
  void Step()
  {
    s.now += 0.5;
    s.film += 500;
    ledger.Take(s);
  }
};

bool Clean(const Film& f) { return f.ledger.Lost() == 0 && f.ledger.OutOfData() == 0; }

void LedgerTests()
{
  {
    Film f;
    f.s.dropped = 3;
    f.Run(2);
    f.s.dropped = 9;
    f.Run(3600);
    Check(Clean(f) && f.ledger.Entries().empty(), "what a start loses is not an event");
    Check(f.ledger.Early() == 6 && f.ledger.LostInAll() == 6, "but it is counted, apart");
    Check(std::fabs(f.ledger.Played() - 3600) < 5, "the time played");
    f.s.dropped += 2;
    f.Step();
    f.Run(3);
    f.s.skipped += 1;
    f.Step();
    Check(f.ledger.Lost() == 3 && f.ledger.Entries().size() == 1 && f.ledger.Entries()[0].count == 3 &&
              f.ledger.Entries()[0].film >= 3600'000,
          "pictures lost close together are one event, at its time");
    Check(f.ledger.Early() == 6 && f.ledger.LostInAll() == 9, "those of the video under way are not of its start");
    f.Run(20);
    f.s.skipped += 1;
    f.Step();
    Check(f.ledger.Entries().size() == 2, "and later another one");
    f.s.video = 2;
    f.s.dropped = f.s.skipped = 0;
    f.Step();
    Check(Clean(f) && f.ledger.Entries().empty() && f.ledger.Played() == 0 && f.ledger.LostInAll() == 0,
          "another video begins again");
  }
  {
    Film f;
    f.Run(1);
    f.s.outOfData++;
    f.s.resyncs++;
    f.s.layerMissing = true;
    f.Step();
    f.Run(60);
    Check(Clean(f) && f.ledger.Entries().empty(), "what the player catches up with at a start is not an event");
  }
  {
    // the display changes its mode after the first pictures, and the queues fill
    Film f;
    f.Run(9);
    f.s.dropped += 2;
    f.Step();
    Check(Clean(f) && f.ledger.Entries().empty() && f.ledger.Early() == 2, "the start is more than what settles");
    f.Run(9);
    f.s.dropped += 1;
    f.Step();
    Check(f.ledger.Lost() == 1 && f.ledger.Entries().size() == 1 && f.ledger.Early() == 2, "and it ends");
  }
  {
    Film f;
    f.Run(60);
    f.s.seeks++;
    f.s.film += 600'000;
    f.s.dropped += 30;
    f.s.outOfData++;
    f.Step();
    f.Run(1);
    f.s.skipped += 5;
    f.Run(60);
    Check(Clean(f) && f.ledger.Lost() == 0, "a seek is no fault, nor what it loses");
    Check(f.ledger.Early() == 5, "what the video loses after it is told apart, and what the seek left out is not lost");
    f.s.steady = false;
    f.Run(30);
    f.s.dropped += 4;
    f.s.steady = true;
    f.Run(60);
    Check(Clean(f), "nor is a pause");
    f.s.now += 60; // the interface was not drawn
    f.s.dropped += 4;
    f.Run(20);
    Check(Clean(f), "nor what nobody looked at");
  }
  {
    Film f;
    f.Run(60);
    f.s.outOfData++;
    f.s.buffering = true;
    f.s.dropped += 7;
    f.Step();
    f.Run(5);
    f.s.buffering = false;
    f.s.dropped += 7;
    f.Run(30);
    Check(f.ledger.OutOfData() == 1 && f.ledger.Lost() == 0 && f.ledger.Entries().size() == 1 && !Clean(f),
          "it ran out of data: one event, and what it loses meanwhile is not another");
    f.s.resyncs++;
    f.s.seeks++;
    f.Run(1);
    Check(f.ledger.Entries().size() == 2 && f.ledger.Entries()[1].what == L::What::RESYNC,
          "a new synchronisation, which seeks inside, is told");
  }
  {
    Film f;
    f.Run(60);
    f.s.output = "HDR10";
    f.Run(3);
    f.s.output = "Dolby Vision";
    f.Run(20);
    Check(f.ledger.Entries().empty(), "an output that comes back at once is no change");
    f.s.output = "";
    f.Run(20);
    f.s.output = "HDR10";
    f.Run(20);
    Check(f.ledger.Entries().size() == 1 && f.ledger.Entries()[0].what == L::What::OUTPUT &&
              f.ledger.Entries()[0].text == "HDR10",
          "one that stays is");
    f.s.layerMissing = true;
    f.Run(5);
    f.s.layerMissing = false;
    f.Run(5);
    Check(f.ledger.Entries().size() == 2 && f.ledger.Entries()[1].what == L::What::LAYER, "a layer that is missing, once");
  }
  {
    Film f;
    f.Run(60);
    for (int i = 0; i < 300; ++i)
    {
      f.s.outOfData++;
      f.Run(1);
      f.Run(10);
    }
    Check(f.ledger.Entries().size() == L::CLedger::MAX_ENTRIES && f.ledger.OutOfData() == 300,
          "the list has an end, the counts do not");
  }
}

// ... and why
// ---- the shape of the film
struct Shapes
{
  L::CShapes shapes;
  L::Shaped s;
  Shapes()
  {
    s.video = 1;
    s.now = 50.0;
  }
  //! seconds of a film of that ratio, that is known since `late` seconds after it began
  void Run(double seconds, double ratio, double late = 0.0)
  {
    const double began = s.now;
    for (double t = 0; t < seconds; t += 0.5)
    {
      s.now += 0.5;
      s.film += 500;
      if (s.now - began > late)
      {
        s.ratio = ratio;
        s.since = began;
      }
      shapes.Take(s);
    }
  }
  std::vector<int> Told() const
  {
    std::vector<int> all;
    for (const L::Entry& e : shapes.Entries())
      all.push_back(e.count);
    return all;
  }
};

void ShapeTests()
{
  using V = std::vector<int>;
  {
    Shapes f;
    f.Run(60, 2.39);
    Check(f.Told().empty(), "the shape that a film begins with is no change");
    f.Run(120, 1.90, 2.0);
    Check(f.Told() == V{190} && f.shapes.Entries()[0].what == L::What::SHAPE &&
              std::llabs(f.shapes.Entries()[0].film - 60'000) <= 500 && std::fabs(f.shapes.Entries()[0].at - 110.0) <= 0.5,
          "the film opens its picture: told at the time that it does, and not when it was known");
    f.Run(20, 2.39);
    Check(f.Told() == V{190, 239} && std::llabs(f.shapes.Entries()[1].film - 180'000) <= 500, "and that it closes it again");
    f.Run(60, 2.40);
    Check(f.Told().size() == 2, "a row more or less is the same shape");
    f.s.video = 2;
    f.Run(20, 1.85);
    Check(f.Told().empty(), "another video begins again");
  }
  {
    Shapes f;
    f.Run(30, 2.39);
    f.Run(5, 1.90);
    f.Run(30, 2.39);
    Check(f.Told().empty(), "a cut of a few seconds is not told");
    f.Run(4, 1.90);
    f.Run(2, 2.39);
    f.Run(4, 1.90);
    f.Run(2, 2.39);
    f.Run(30, 1.90);
    Check(f.Told() == V{190} && std::llabs(f.shapes.Entries()[0].film - 65'000) <= 500,
          "one that goes back and forth is one, from its beginning");
    for (int i = 0; i < 20; ++i)
    {
      f.Run(4, 2.39);
      f.Run(4, 1.90);
    }
    Check(f.Told() == V{190}, "and does not fill the list");
  }
  {
    Shapes f;
    f.Run(30, 2.39);
    f.s.film += 600'000;
    f.Run(60, 1.90);
    Check(f.Told().empty(), "after a jump it is another place of the film, and no change");
    f.Run(20, 2.39);
    Check(f.Told() == V{239}, "a change from there on is one");
    f.s.film -= 40'000;
    f.Run(20, 1.90);
    f.Run(20, 2.39);
    Check(f.Told() == V{239}, "a scene that is seen again is not told twice");
    f.Run(20, 0.0);
    f.Run(20, 1.90);
    Check(f.Told() == V{239}, "nor what changed while nobody looked");
  }
  {
    Shapes f;
    f.Run(30, 2.39);
    const double began = f.s.now;
    f.Run(12, -1.0);
    Check(f.Told().empty(), "while it is found out nothing is told");
    for (int i = 0; i < 4; ++i)
    {
      f.s.now += 0.5;
      f.s.film += 500;
      f.s.ratio = 1.33;
      f.s.since = began;
      f.shapes.Take(f.s);
    }
    Check(f.Told() == V{133} && std::llabs(f.shapes.Entries()[0].film - 30'000) <= 500,
          "and then with the time that it began");
  }
  {
    Shapes f;
    for (int i = 0; i < 400; ++i)
      f.Run(10, i % 2 ? 1.90 : 2.39);
    Check(f.Told().size() == L::CShapes::MOST && f.shapes.Entries().back().film > 3'900'000,
          "a list with an end, and the last ones are kept");
  }
  {
    const auto at = [](L::What what, double when) { return L::Entry{what, 0, 1, {}, {}, when}; };
    const std::vector<L::Entry> faults{at(L::What::LOST, 5), at(L::What::LOST, 20), at(L::What::LOST, 40)};
    std::vector<L::Entry> shapes;
    for (int i = 0; i < 50; ++i)
      shapes.push_back(at(L::What::SHAPE, 10 + i));
    const std::vector<L::Entry> told = L::Told(faults, shapes, 8);
    Check(told.size() == 8 && std::ranges::count(told, L::What::LOST, &L::Entry::what) == 3 &&
              std::ranges::is_sorted(told, {}, &L::Entry::at) && told.front().at == 5 && told.back().at == 59,
          "what the film does with its picture takes no place from a fault");
    Check(L::Told(faults, shapes, 2).back().at == 40 && L::Told(faults, {}, 8).size() == 3 &&
              L::Told({}, shapes, 8).size() == 8,
          "with room for a few, the last faults; with none of the ones, the others");
  }
}

void LedgerWhyTests()
{
  {
    Film f;
    f.s.step = 0;
    f.Run(60);
    f.s.step = 1;
    f.s.cause.lowered = "step";
    f.s.cause.drawMs = 47;
    f.s.cause.periodMs = 41.7;
    const int64_t film = f.s.film + 500;
    f.Run(20);
    Check(f.ledger.Entries().size() == 1 && f.ledger.Entries()[0].what == L::What::STEP &&
              f.ledger.Entries()[0].count == 1 && f.ledger.Entries()[0].film == film &&
              f.ledger.Entries()[0].cause.lowered == "step" && f.ledger.Entries()[0].cause.drawMs == 47,
          "a drawing that is simplified is told, when, and with its reason");
    f.s.step = 2;
    f.s.layerMissing = true;
    f.s.cause.lowered = "felgap";
    f.Run(20);
    Check(f.ledger.Entries().size() == 3 && f.ledger.Entries()[1].what == L::What::LAYER &&
              f.ledger.Entries()[1].cause.lowered == "felgap" && f.ledger.Entries()[2].what == L::What::STEP &&
              f.ledger.Entries()[2].cause.lowered == "step",
          "a layer that is missing meanwhile has its own");
    f.s.step = 0;
    f.s.layerMissing = false;
    f.s.cause = {};
    f.Run(20);
    Check(f.ledger.Entries().size() == 4 && f.ledger.Entries()[3].count == 0 &&
              f.ledger.Entries()[3].cause.Empty(),
          "and that it is faithful again, which needs none");
    f.s.step = 1;
    f.Run(2);
    f.s.step = 0;
    f.Run(20);
    f.s.step = -1;
    f.Run(20);
    f.s.step = 0;
    f.Run(20);
    Check(f.ledger.Entries().size() == 4, "a moment is none, nor what is not known");
  }
  {
    // the drawing is simplified because pictures are lost, and is told once it stays: its place is where it began
    Film f;
    f.s.step = 0;
    f.s.output = "HDR10";
    f.Run(60);
    f.s.skipped += 3;
    f.Run(20);
    f.s.step = 1;
    f.s.cause.lowered = "step";
    f.Run(2);
    f.s.skipped += 5;
    f.Run(1);
    f.s.skipped += 2;
    f.Run(20);
    const auto& e = f.ledger.Entries();
    Check(e.size() == 3 && e[0].what == L::What::LOST && e[1].what == L::What::STEP && e[2].what == L::What::LOST && e[2].count == 7 &&
              e[0].film < e[1].film && e[1].film < e[2].film && e[2].cause.other == "late",
          "the list is in the order in which things happened, and what is lost together stays together");
    f.s.output = "SDR";
    f.Run(1);
    f.s.outOfData++;
    f.Run(20);
    Check(e.size() == 5 && e[3].what == L::What::OUTPUT && e[4].what == L::What::OUT_OF_DATA && e[3].film < e[4].film,
          "... also a change of what goes out");
  }
  {
    Film f;
    f.s.step = 1;
    f.s.cause.lowered = "step";
    f.Run(60);
    Check(f.ledger.Entries().empty(), "a video that begins so has not changed");
    f.s.output = "HDR10";
    f.s.step = 0;
    f.s.cause = {};
    f.s.cause.other = "rpu";
    f.Run(60);
    Check(f.ledger.Entries().size() == 1 && f.ledger.Entries()[0].what == L::What::OUTPUT &&
              f.ledger.Entries()[0].cause.other == "rpu",
          "another output is told with its reason, and the level that comes with it is no other change");
    f.s.output = "Dolby Vision";
    f.s.cause.other = "display";
    f.s.cause.lowered = "step";
    f.Run(60);
    Check(f.ledger.Entries().size() == 2 && f.ledger.Entries()[1].cause.lowered.empty(),
          "nor what its drawing was lowered to");
  }
  {
    Film f;
    f.Run(60);
    f.s.outOfData++;
    f.s.sourceShort = true;
    f.Step();
    f.s.sourceShort = false;
    f.s.outOfData++;
    f.Step();
    Check(f.ledger.Entries().size() == 2 && f.ledger.Entries()[0].cause.other == "slow" &&
              f.ledger.Entries()[1].cause.Empty(),
          "it ran out of data: of a slow source, where that was seen");
    f.Run(20);
    f.s.dropped += 3;
    f.Step();
    Check(f.ledger.Entries()[2].cause.other == "behind", "what the player drops was not ready");
    f.s.skipped += 4;
    f.Step();
    Check(f.ledger.Entries()[2].count == 7 && f.ledger.Entries()[2].cause.other == "late",
          "what is left out later came late, and the most of them say why");
    f.Run(20);
    f.s.dropped += 1;
    f.Step();
    f.Run(20);
    f.s.skipped += 1;
    f.Step();
    Check(f.ledger.Entries().size() == 5 && f.ledger.Entries()[3].cause.other == "behind" &&
              f.ledger.Entries()[4].cause.other == "late",
          "each event has its own");
  }
}

// ---- what can be changed
namespace R = KODI::UTILS::REMEDY;
void RemedyTests()
{
  const auto is = [](const R::Remedy& r, const char* id) { return r.kind == R::Kind::SETTING && r.setting == id; };
  Check(is(R::For("dv_not_native", "settings", "choice", "", false), "videoscreen.hadesdvnative"), "Dolby Vision off");
  Check(is(R::For("dv_not_native", "lloff", "tv", "", false), "videoscreen.hadesdvlowlatency"), "Low-Latency off");
  Check(is(R::For("dv_not_native", "legacy", "tv", "", false), "videoscreen.hadesdvhdmi14b"), "HDMI 1.4b");
  Check(is(R::For("dv_not_native", "lltarget", "llpeak", "", false), "videoscreen.hadesdvllmanual"), "a display that gives no peak for Low-Latency");
  Check(is(R::For("dv_not_native", "converteroff", "converteron", "", false), "videoscreen.hadesdvconverter"), "converter");
  Check(is(R::For("rate_mismatch", "", "rate", "", false), "videoplayer.adjustrefreshrate"), "refresh rate");
  Check(is(R::For("audio_decoded", "syncdisplay", "sync", "truehd", false), "videoplayer.usedisplayasclock"), "sync");
  Check(is(R::For("audio_decoded", "passthroughoff", "passthrough", "truehd", false), "audiooutput.passthrough"), "passthrough");
  Check(is(R::For("audio_decoded", "codecoff", "codec", "truehd_atmos", false), "audiooutput.truehdpassthrough"), "TrueHD");
  Check(is(R::For("audio_decoded", "codecoff", "codec", "dtshd_ma", false), "audiooutput.dtshdpassthrough"), "DTS-HD");
  Check(is(R::For("audio_decoded", "codecoff", "codec", "eac3_ddp_atmos", false), "audiooutput.eac3passthrough"), "E-AC-3");
  Check(R::For("audio_decoded", "codecoff", "codec", "flac", false).kind == R::Kind::NONE, "a codec without a setting");
  Check(R::For("dv_not_native", "choice", "choice", "", false).kind == R::Kind::OUTPUT, "the output of the video");
  Check(R::For("dv_not_native", "view", "choice", "", false).kind == R::Kind::NONE, "a zoom is no output");
  Check(R::For("dv_not_native", "nodv", "tv", "", false).kind == R::Kind::NONE, "the TV is not a setting");
  Check(R::For("rate_mismatch", "", "ratemode", "", false).kind == R::Kind::NONE, "nor is a mode it does not have");
  Check(R::For("frames_gpu", "97", "system", "", true).kind == R::Kind::UPSCALER, "a busy card that upscales");
  Check(R::For("frames_gpu", "97", "system", "", false).kind == R::Kind::NONE, "a busy card that does not");
}

// ---- where it is read from
void OriginTests()
{
  using O = C::Origin;
  bool same = true;
  for (const auto& [protocol, host, want] : std::vector<std::tuple<const char*, const char*, O>>{
           {"", "", O::DEVICE},
           {"dvd", "", O::DEVICE},
           {"smb", "nas", O::HOME},
           {"nfs", "8.8.8.8", O::HOME},
           {"http", "nas", O::HOME},
           {"http", "nas.local", O::HOME},
           {"https", "media.home.arpa", O::HOME},
           {"http", "10.0.0.2", O::HOME},
           {"http", "172.16.0.2", O::HOME},
           {"http", "172.31.255.1", O::HOME},
           {"http", "192.168.1.20", O::HOME},
           {"http", "169.254.3.4", O::HOME},
           {"http", "fe80::1", O::HOME},
           {"http", "fd12:3456::1", O::HOME},
           {"http", "172.15.0.2", O::INTERNET},
           {"http", "172.32.0.2", O::INTERNET},
           {"http", "192.169.1.20", O::INTERNET},
           {"http", "2001:db8::1", O::INTERNET},
           {"https", "cdn.example.org", O::INTERNET},
           {"https", "10.0.0.2.example.org", O::INTERNET},
           {"http", "127.0.0.1", O::UNKNOWN},
           {"http", "localhost", O::UNKNOWN},
           {"http", "::1", O::UNKNOWN},
           {"http", "", O::UNKNOWN},
           {"plugin", "plugin.video.one", O::UNKNOWN},
           {"pvr", "channels", O::UNKNOWN}})
    if (C::OriginOf(protocol, host) != want)
    {
      std::printf("  %s://%s\n", protocol, host);
      same = false;
    }
  Check(same, "where an address points");
}

// ---- the line over the video
namespace M = KODI::UTILS::MINI_INFO;
void LineTests()
{
  M::CLine line;
  const M::Parts parts{"Dolby Vision FEL", "TrueHD Atmos", 61.7, "0 lost"};
  line.Look(0.0, 0, parts);
  Check(!line.Shows() && line.Text().empty(), "nothing plays: no line");
  line.Look(0.5, 1, parts);
  Check(line.Shows() && line.Text() == "Dolby Vision FEL    TrueHD Atmos    62 Mb/s    0 lost", "the line");
  // what it draws: the rate at its own pace, the rest at once
  int drawn = 0;
  std::string before = line.Text();
  M::Parts p = parts;
  for (int i = 1; i <= 120; ++i) // a minute
  {
    p.mbits = 40.0 + i % 37;
    line.Look(0.5 + i * 0.5, 1, p);
    drawn += line.Text() != before;
    before = line.Text();
  }
  Check(drawn >= 8 && drawn <= 12, "the rate changes the line every five seconds, not twice a second");
  p.lost = "1 lost";
  line.Look(61.0, 1, p);
  Check(line.Text().ends_with("1 lost"), "a picture that is lost, at once");
  p.mbits.reset();
  p.sound.clear();
  line.Look(61.5, 1, p);
  Check(line.Text() == "Dolby Vision FEL    1 lost", "what is not known is not in it");
  // inside the picture
  const auto at = [&line](M::Corner corner) { return line.Place(corner, 1920.0f, 1080.0f, 40.0f, 24.0f); };
  Check(at(M::Corner::TOP_LEFT) == std::array{24.0f, 24.0f} && at(M::Corner::BOTTOM_RIGHT) == std::array{1896.0f, 1016.0f},
        "the corners of a picture without bars");
  const float bar = 140.0f / 1080.0f;
  Check(line.Inset({0.0f, bar, 0.0f, bar}) && std::fabs(at(M::Corner::TOP_RIGHT)[1] - 164.0f) < 0.1f &&
            std::fabs(at(M::Corner::BOTTOM_LEFT)[1] - 876.0f) < 0.1f,
        "and of one with them: never over a bar");
  Check(!line.Inset({}) && !line.Inset({0.0f, bar / 2, 0.0f, bar}) && std::fabs(at(M::Corner::TOP_LEFT)[1] - 164.0f) < 0.1f,
        "it does not move back with each change of the bars");
  Check(line.Inset({0.9f, 0.0f, 0.0f, 0.0f}) && at(M::Corner::TOP_LEFT)[0] < 700.0f, "what says too much is no bar");
  // it gives way
  Check(line.GiveWay() && !line.GiveWay() && line.GaveWay() && !line.Shows(), "it gives way, and says it once");
  line.Look(90.0, 1, parts);
  Check(!line.Shows(), "for the rest of the video");
  line.Look(90.5, 2, parts);
  Check(line.Shows() && !line.GaveWay() && at(M::Corner::TOP_LEFT) == std::array{24.0f, 24.0f},
        "another video begins again, with its own bars");
}

// ---- the report
void ReportTests()
{
  std::map<std::string, std::string, std::less<>> values;
  std::vector<std::string> asked;
  const auto get = [&](std::string_view key) -> std::string
  {
    asked.emplace_back(key);
    const auto it = values.find(key);
    return it == values.end() ? "" : it->second;
  };
  namespace P = KODI::UTILS::PLAYBACK_REPORT;
  Check(P::Compose(get, {}, 900).empty(), "nothing known, nothing said");
  // every value that it asks for, and a mark in those that would say whose it is
  const std::vector<std::string> keys = asked;
  for (const std::string& key : keys)
    values[key] = "v(" + key + ")";
  for (const char* key : {"title", "path", "hades.play.file", "hades.src.host", "hades.sys.host", "hades.sys.ip",
                          "hades.dv.profile", "hades.profile.name", "hades.share.file", "user"})
    values[key] = "PRIVATE";
  const std::string all = P::Compose(get, {}, 10'000);
  bool there = !keys.empty();
  for (const std::string& key : keys)
    there = there && all.find("v(" + key + ")") != std::string::npos;
  Check(there, "it says every value that it asks for");
  Check(all.find("PRIVATE") == std::string::npos, "and none of those that would say whose it is");
  bool plain = true;
  for (const std::string& key : keys)
    for (const char* word : {"title", "path/", "file", "host", "address", "url", "user", "profile", "serial", "mac"})
      plain = plain && key.find(word) == std::string::npos;
  Check(plain, "nor does it ask for a name, a place or a person");
  values.clear();
  values["hades.out.signal"] = "Dolby Vision";
  values["lost"] = "3";
  Check(P::Compose(get, {"0:12:01 3 pictures lost"}, 900) ==
            "Sent: Dolby Vision\nSince it began: lost 3\n- 0:12:01 3 pictures lost\n",
        "what does not apply is left out");
  std::vector<std::string> events;
  for (int i = 0; i < 60; ++i)
    events.push_back("event " + std::to_string(1000 + i));
  const std::string cut = P::Compose(get, events, 200);
  Check(cut.size() <= 200 && cut.ends_with("- event 1059\n") && cut.find("event 1000\n") == std::string::npos &&
            cut.starts_with("Sent: Dolby Vision\n") && cut.find("- event 1058\n- event 1059") != std::string::npos,
        "what does not fit goes, the oldest event first");
  values["hades.sum.state"] = std::string(500, 'x');
  const std::string whole = P::Compose(get, events, 200);
  Check(whole.size() <= 200 && whole.ends_with("\n"), "a line that does not fit goes whole");
}

// ---- the QR code
namespace Q = KODI::UTILS::QR;
// a reader: the codewords in the order of 7.7.3, the mask and the level from the format, the blocks, the text
std::string Read(const Q::Code& c, bool& ok)
{
  ok = false;
  static const char* const FORMATS[8] = {"101010000010010", "101000100100101", "101111001111100", "101101101001011",
                                         "100010111111001", "100000011001110", "100111110010111", "100101010100000"};
  // (figure 25: bit 14 first)
  std::string first, second;
  for (const auto& p : {std::pair{0, 8}, {1, 8}, {2, 8}, {3, 8}, {4, 8}, {5, 8}, {7, 8}, {8, 8}, {8, 7}, {8, 5},
                        {8, 4}, {8, 3}, {8, 2}, {8, 1}, {8, 0}})
    first += c.At(p.first, p.second) ? '1' : '0';
  for (int i = 0; i < 7; ++i)
    second += c.At(8, c.size - 1 - i) ? '1' : '0';
  for (int i = 0; i < 8; ++i)
    second += c.At(c.size - 8 + i, 8) ? '1' : '0';
  int mask = -1;
  for (int m = 0; m < 8; ++m)
    if (first == FORMATS[m])
      mask = m;
  if (mask < 0 || first != second || !c.At(8, c.size - 8))
    return "format " + first + " " + second;
  static const std::vector<int> CENTRES[26] = {
      {}, {}, {6, 18}, {6, 22}, {6, 26}, {6, 30}, {6, 34}, {6, 22, 38}, {6, 24, 42}, {6, 26, 46}, {6, 28, 50},
      {6, 30, 54}, {6, 32, 58}, {6, 34, 62}, {6, 26, 46, 66}, {6, 26, 48, 70}, {6, 26, 50, 74}, {6, 30, 54, 78},
      {6, 30, 56, 82}, {6, 30, 58, 86}, {6, 34, 62, 90}, {6, 28, 50, 72, 94}, {6, 26, 50, 74, 98},
      {6, 30, 54, 78, 102}, {6, 28, 54, 80, 106}, {6, 32, 58, 84, 110}};
  const auto fixed = [&c](int x, int y)
  {
    const int n = c.size;
    if ((x < 9 && y < 9) || (x >= n - 8 && y < 9) || (x < 9 && y >= n - 8) || x == 6 || y == 6)
      return true;
    if (c.version >= 7 && ((x >= n - 11 && y < 6) || (y >= n - 11 && x < 6)))
      return true;
    const auto& a = CENTRES[c.version];
    for (const int cx : a)
      for (const int cy : a)
      {
        const bool corner = (cx < 9 && cy < 9) || (cx > n - 9 && cy < 9) || (cx < 9 && cy > n - 9);
        if (!corner && std::abs(x - cx) <= 2 && std::abs(y - cy) <= 2)
          return true;
      }
    return false;
  };
  const auto masked = [mask](int i, int j) // (Table 10: i the row, j the column)
  {
    switch (mask)
    {
      case 0: return (i + j) % 2 == 0;
      case 1: return i % 2 == 0;
      case 2: return j % 3 == 0;
      case 3: return (i + j) % 3 == 0;
      case 4: return (i / 2 + j / 3) % 2 == 0;
      case 5: return (i * j) % 2 + (i * j) % 3 == 0;
      case 6: return ((i * j) % 2 + (i * j) % 3) % 2 == 0;
      default: return ((i + j) % 2 + (i * j) % 3) % 2 == 0;
    }
  };
  std::vector<int> bits;
  int row = c.size - 1, step = -1;
  for (int column = c.size - 1; column > 0; column -= 2)
  {
    if (column == 6)
      --column;
    for (;;)
    {
      for (const int x : {column, column - 1})
        if (!fixed(x, row))
          bits.push_back(c.At(x, row) != masked(row, x));
      row += step;
      if (row < 0 || row >= c.size)
      {
        row -= step;
        step = -step;
        break;
      }
    }
  }
  std::vector<int> words;
  for (size_t i = 0; i + 8 <= bits.size(); i += 8)
  {
    int w = 0;
    for (int k = 0; k < 8; ++k)
      w = w * 2 + bits[i + k];
    words.push_back(w);
  }
  // Table 9, level M: blocks of {count, data codewords}, and the correction codewords of each
  struct Row { int ecc, n1, d1, n2, d2; };
  static const Row ROWS[26] = {
      {}, {10, 1, 16, 0, 0}, {16, 1, 28, 0, 0}, {26, 1, 44, 0, 0}, {18, 2, 32, 0, 0}, {24, 2, 43, 0, 0},
      {16, 4, 27, 0, 0}, {18, 4, 31, 0, 0}, {22, 2, 38, 2, 39}, {22, 3, 36, 2, 37}, {26, 4, 43, 1, 44},
      {30, 1, 50, 4, 51}, {22, 6, 36, 2, 37}, {22, 8, 37, 1, 38}, {24, 4, 40, 5, 41}, {24, 5, 41, 5, 42},
      {28, 7, 45, 3, 46}, {28, 10, 46, 1, 47}, {26, 9, 43, 4, 44}, {26, 3, 44, 11, 45}, {26, 3, 41, 13, 42},
      {26, 17, 42, 0, 0}, {28, 17, 46, 0, 0}, {28, 4, 47, 14, 48}, {28, 6, 45, 14, 46}, {28, 8, 47, 13, 48}};
  const Row& r = ROWS[c.version];
  const int blocks = r.n1 + r.n2;
  const int longest = std::max(r.d1, r.d2);
  std::vector<std::vector<int>> block(blocks);
  size_t at = 0;
  for (int i = 0; i < longest; ++i)
    for (int b = 0; b < blocks; ++b)
      if (i < (b < r.n1 ? r.d1 : r.d2))
        block[b].push_back(words.at(at++));
  for (int i = 0; i < r.ecc; ++i)
    for (int b = 0; b < blocks; ++b)
      block[b].push_back(words.at(at++));
  if (at != words.size())
    return "codewords left over";
  // every syndrome is zero: logarithms of GF(256), 0x11D
  int exp[512], log[256] = {};
  for (int i = 0, x = 1; i < 255; ++i, x = x * 2 > 255 ? (x * 2) ^ 0x11D : x * 2)
    exp[i] = exp[i + 255] = x, log[x] = i;
  for (const auto& b : block)
    for (int k = 0; k < r.ecc; ++k)
    {
      int s = 0;
      for (const int w : b)
        s = (s ? exp[log[s] + k] : 0) ^ w;
      if (s)
        return "a syndrome is not zero";
    }
  std::vector<int> data;
  for (int b = 0; b < blocks; ++b)
    data.insert(data.end(), block[b].begin(), block[b].end() - r.ecc);
  size_t bit = 0;
  const auto take = [&data, &bit](int n)
  {
    int v = 0;
    for (; n > 0; --n, ++bit)
      v = v * 2 + (bit / 8 < data.size() ? data[bit / 8] >> (7 - bit % 8) & 1 : 0);
    return v;
  };
  if (take(4) != 4)
    return "not byte mode";
  const int length = take(c.version < 10 ? 8 : 16);
  std::string text;
  for (int i = 0; i < length; ++i)
    text += static_cast<char>(take(8));
  ok = true;
  return text;
}

void QrTests()
{
  // the example of the standard's literature: "HELLO WORLD", 1-M
  const std::vector<uint8_t> hello{32, 91, 11, 120, 209, 114, 220, 77, 67, 64, 236, 17, 236, 17, 236, 17};
  Check(Q::DETAIL::Correction(hello, 10) == std::vector<uint8_t>({196, 35, 39, 119, 235, 215, 231, 226, 93, 23}),
        "the correction codewords of a known block");
  const int formats[8] = {0b101010000010010, 0b101000100100101, 0b101111001111100, 0b101101101001011,
                          0b100010111111001, 0b100000011001110, 0b100111110010111, 0b100101010100000};
  bool same = true;
  for (int m = 0; m < 8; ++m)
    same = same && Q::DETAIL::Format(m) == formats[m];
  Check(same, "the format of level M (Table C.1)");
  Check(Q::DETAIL::Version(7) == 0x07C94 && Q::DETAIL::Version(8) == 0x085BC && Q::DETAIL::Version(21) == 0x15683,
        "the version (Table D.1)");
  const int capacity[26] = {0,   14,  26,  42,  62,  84,  106, 122, 152, 180, 213, 251, 287,
                            331, 362, 412, 450, 504, 560, 624, 666, 711, 779, 857, 911, 997};
  same = true;
  for (int v = 1; v <= 25; ++v)
    same = same && Q::Capacity(v) == capacity[v];
  Check(same, "the bytes that each version holds (Table 7)");
  int read = 0, versions = 0;
  for (int v = 1; v <= 25; ++v)
    for (const int length : {capacity[v - 1] + 1, capacity[v]})
    {
      std::string text;
      for (int i = 0; i < length; ++i)
        text += static_cast<char>((i * 37 + v * 11) % 251 + 1);
      const Q::Code code = Q::Encode(text);
      bool ok = false;
      const std::string back = code.version ? Read(code, ok) : "";
      if (ok && back == text)
        ++read;
      else
        std::printf("  version %d, %d bytes: %s\n", v, length, ok ? "another text" : back.c_str());
      versions += code.version == v;
    }
  Check(read == 50, "every version, at its least and its most, is read back");
  Check(versions == 50, "the smallest version that holds the text");
  Check(Q::Encode(std::string(998, 'a')).version == 0, "a text that does not fit has no code");
  Check(Q::Encode("").version == 1, "an empty one does");
}
} // namespace

int main()
{
  SourceTests();
  LedgerTests();
  LedgerWhyTests();
  ShapeTests();
  RemedyTests();
  OriginTests();
  LineTests();
  ReportTests();
  QrTests();
  if (g_failed)
    std::printf("FAILED: %d of %d\n", g_failed, g_run);
  else
    std::printf("ALL PASSED: %d of %d\n", g_run, g_run);
  return g_failed ? 1 : 0;
}
