/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The measurement of a room with a microphone (AERoomSweep, AERoomStudy), in rooms that are made up.

#include "room_sim.h"

#include "AERoomSession.h"
#include "AERoomStudy.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>

using namespace AE;
using namespace AE::MEASURE;

namespace
{
int checks = 0;
int failed = 0;
void Check(bool good, const std::string& what)
{
  ++checks;
  if (good)
    return;
  ++failed;
  std::printf("FAIL  %s\n", what.c_str());
}
void Near(double value, double wanted, double off, const std::string& what)
{
  Check(std::abs(value - wanted) <= off, std::format("{}: {:.4f}, and it is {:.4f}", what, value, wanted));
}

const std::vector<AEChannel> STEREO{AE_CH_FL, AE_CH_FR};
const std::vector<AEChannel> SURROUND{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR};

Take TakeOf(const std::vector<AEChannel>& speakers, AEChannel which, double db = -27)
{
  return MEASURE::TakeOf(speakers, which, AE_CH_FL, true, db);
}

const char* Name(Trouble trouble)
{
  switch (trouble)
  {
    case Trouble::NO_SOUND: return "no sound";
    case Trouble::NOT_HEARD: return "not heard";
    case Trouble::CLIPPED: return "clipped";
    case Trouble::NOISE: return "noise";
    case Trouble::KNOCK: return "knock";
    case Trouble::SKIPPED: return "skipped";
  }
  return "?";
}

std::map<AEChannel, Answer> Measure(const std::vector<AEChannel>& speakers,
                                    const SIM::Room& room,
                                    const SIM::Mic& mic,
                                    const std::string& what,
                                    const SIM::Way& way = {})
{
  std::map<AEChannel, Answer> all;
  const auto quiet = SIM::Quiet(mic, 5);
  for (const auto speaker : speakers)
  {
    if (!room.contains(speaker))
      continue;
    const auto take = TakeOf(speakers, speaker);
    auto got = Listen(take, SIM::Record(take, speakers, room, mic, way), quiet);
    if (const auto* trouble = std::get_if<Trouble>(&got))
      Check(false, std::format("{}: speaker {} gives an answer, and not \"{}\"", what,
                               static_cast<int>(speaker), Name(*trouble)));
    else
    {
      Check(true, what);
      all.emplace(speaker, std::move(std::get<Answer>(got)));
    }
  }
  return all;
}

// How level a part of a curve is.
double Uneven(const std::vector<double>& db, double low, double high)
{
  double least = 1000;
  double most = -1000;
  for (size_t i = 0; i < db.size(); ++i)
    if (Hertz()[i] >= low && Hertz()[i] <= high)
    {
      least = std::min(least, db[i]);
      most = std::max(most, db[i]);
    }
  return (most - least) / 2;
}
double At(const std::vector<double>& db, double hertz)
{
  size_t best = 0;
  for (size_t i = 0; i < Hertz().size(); ++i)
    if (std::abs(std::log(Hertz()[i] / hertz)) < std::abs(std::log(Hertz()[best] / hertz)))
      best = i;
  return db[best];
}

const std::vector<SIM::Echo> WALLS{{6.1, 0.45}, {9.3, -0.35}, {14.7, 0.4}, {23.1, 0.3}, {37.9, -0.22}, {61, 0.12}};

SIM::Room Living()
{
  SIM::Room room;
  room[AE_CH_FL] = {.metres = 3.1, .low = 45, .echoes = WALLS};
  room[AE_CH_FR] = {.metres = 3.24, .db = 1.4, .low = 45, .echoes = WALLS};
  room[AE_CH_FC] = {.metres = 2.87, .db = -2.2, .low = 70, .echoes = WALLS};
  room[AE_CH_BL] = {.metres = 1.52, .db = 4.5, .low = 90, .echoes = WALLS};
  room[AE_CH_BR] = {.metres = 1.71, .db = 3.8, .low = 90, .echoes = WALLS};
  room[AE_CH_LFE] = {.metres = 4.0, .db = 10, .low = 22, .high = 200, .echoes = {{11, 0.3}}, .modes = {{45, 0.9, 2.2}}};
  return room;
}

void TestClocks()
{
  // The clock of a USB microphone is not the one of the sound card. A sweep of four seconds that
  // is compared with one that is 200 millionths longer is out by a whole wave at 2 kHz.
  SIM::Room room;
  room[AE_CH_FL] = {.metres = 3, .low = 40};
  room[AE_CH_FR] = {.metres = 2.5, .low = 40};
  for (const unsigned int rate : {48000u, 44100u, 96000u, 16000u})
    for (const double ppm : {-200., 0., 35., 200.})
    {
      if (rate != 48000 && ppm != 200)
        continue;
      SIM::Mic mic{.rate = rate, .ppm = ppm};
      const auto what = std::format("{} Hz and {} ppm", rate, ppm);
      const auto heard = Measure(STEREO, room, mic, what);
      if (heard.size() < 2)
        continue;
      const auto& answer = heard.at(AE_CH_FR);
      Near(answer.drift, ppm, 1, what + ": the clock");
      Near((Arrival(answer) - Arrival(heard.at(AE_CH_FL))) * 343, -0.5, 0.01, what + ": the metres between them");
      const auto db = LevelsOf(answer, {});
      const double top = std::min(18000., rate * 0.37); // (the microphone that is made up falls there)
      double worst = 0;
      double where = 0;
      for (size_t i = 0; i < db.size(); ++i)
        if (Hertz()[i] > 30 && Hertz()[i] < top)
          if (const double off = std::abs(db[i] - room[AE_CH_FR].DbAt(Hertz()[i])); off > worst)
          {
            worst = off;
            where = Hertz()[i];
          }
      Check(worst < 0.35, std::format("{}: {:.3f} dB off at {:.0f} Hz", what, worst, where));
    }
}

void TestDistances()
{
  const auto room = Living();
  SIM::Mic mic{.ppm = 80, .noiseDb = -70};
  Heard heard{SURROUND, {Measure(SURROUND, room, mic, "a living room")}, {}, AE_CH_FL};
  const auto study = Work(heard, {.before = {.speakers = {{AE_CH_FL, {.metres = 3.1}}}}}, "Room");
  for (const auto& [speaker, how] : room)
  {
    if (speaker == AE_CH_LFE)
      continue;
    Near(study.set.Of(speaker).metres, how.metres, 0.015, std::format("the distance of {}", static_cast<int>(speaker)));
    // (as loud as the mean of the front ones)
    Near(study.set.Of(speaker).db, 0.7 - how.db, 0.4, std::format("the level of {}", static_cast<int>(speaker)));
  }
}

void TestLevels()
{
  // Without walls there is one truth: 0.2 dB.
  SIM::Room room;
  double db = -6;
  for (const auto speaker : SURROUND)
    room[speaker] = {.metres = 2 + db / 10, .db = db += 2.3, .low = 20};
  room[AE_CH_LFE] = {.metres = 3, .db = 7, .low = 15, .high = 400};
  Heard heard{SURROUND, {Measure(SURROUND, room, {.ppm = -50}, "no walls")}, {}, AE_CH_FL};
  const auto study = Work(heard, {.filters = false}, "Room");
  const double front = (room[AE_CH_FL].db + room[AE_CH_FR].db) / 2;
  for (const auto& [speaker, how] : room)
    Near(study.set.Of(speaker).db, speaker == AE_CH_LFE ? front + 10 - 7 : front - how.db, 0.21,
         std::format("without walls, the level of {}", static_cast<int>(speaker)));
  Check(!study.room, "nobody asked for a filter");
}

void TestCorrection()
{
  // A bump of 7 dB at 90 Hz goes away, and nothing else changes.
  SIM::Room room;
  for (const auto speaker : STEREO)
    room[speaker] = {.metres = 3, .low = 30, .bells = {{90, 7, 1.4}}};
  const MicCurve flat{{{20, 0}, {20000, 0}}};
  Heard heard{STEREO, {Measure(STEREO, room, {}, "a bump")}, flat, AE_CH_FL};
  const auto study = Work(heard, {}, "Room");
  const auto& left = study.speakers.at(AE_CH_FL);
  Check(Uneven(left.before, 55, 1000) > 3.2, std::format("the bump is there: {:.2f}", Uneven(left.before, 55, 1000)));
  Check(Uneven(left.after, 60, 10000) < 1, std::format("and is worked out to leave {:.2f}", Uneven(left.after, 60, 10000)));
  Check(study.room && study.room->loweredDb < 3, "with little of the volume");
  Check(study.room && study.room->loweredDb == ROOM::MissingDb(*study.room), "and it is what the engine would say");
  if (!study.room)
    return;
  // What is missing is given back with care: 11 dB less over two octaves get 6 at the most.
  SIM::Room weak;
  for (const auto speaker : STEREO)
    weak[speaker] = {.metres = 3, .low = 25, .bells = {{150, -11, 0.5}}};
  const auto given = Work({STEREO, {Measure(STEREO, weak, {}, "a weak part")}, flat, AE_CH_FL}, {}, "Room").speakers.at(AE_CH_FL).filter;
  const double most = *std::ranges::max_element(given);
  Check(most > 4 && most < 6.05, std::format("what is given is {:.2f} dB at the most", most));
  // Played by the code that plays it, and heard again.
  const auto again = Measure(STEREO, room, {.ppm = 20}, "a bump, corrected", {&study.set, study.room.get()});
  if (!again.contains(AE_CH_FL))
    return;
  const auto db = LevelsOf(again.at(AE_CH_FL), flat);
  Check(Uneven(db, 60, 10000) < 1, std::format("the room with it: {:.2f}", Uneven(db, 60, 10000)));
  const auto verdict = Judge(Predict(heard, 0, AE_CH_FL, study.set, study.room.get()), db, 40, 10000);
  Check(verdict.Good() && verdict.worstDb < 1, std::format("as it was worked out: {:.2f} dB at {:.0f} Hz, usually {:.2f}", verdict.worstDb, verdict.hertz, verdict.usualDb));
  // One that is wrong is found: the filter of another speaker, or of another room.
  auto wrong = *study.room;
  for (auto& filter : wrong.versions[0].filters)
    for (float& tap : filter)
      tap = -tap * 0.4f;
  for (auto& filter : wrong.versions[0].filters)
    filter[0] += 1;
  const auto other = Measure(STEREO, room, {}, "a wrong filter", {&study.set, &wrong});
  Check(!Judge(Predict(heard, 0, AE_CH_FL, study.set, study.room.get()), LevelsOf(other.at(AE_CH_FL), flat), 40, 10000).Good(),
        "a filter that does something else is found");
}

void TestHole()
{
  // Two sounds that arrive against each other take 80 Hz away: no filter gives it back.
  SIM::Room room;
  for (const auto speaker : STEREO)
    room[speaker] = {.metres = 3, .low = 30, .echoes = {{6.25, 0.9}}};
  Heard heard{STEREO, {Measure(STEREO, room, {}, "a hole")}, {}, AE_CH_FL};
  const auto left = Work(heard, {}, "Room").speakers.at(AE_CH_FL);
  Check(At(left.before, 80) < -8, std::format("the hole is there: {:.1f}", At(left.before, 80)));
  Check(At(left.filter, 80) < 1, std::format("and is left as it is: {:.2f}", At(left.filter, 80)));
}

void TestGaps()
{
  // The room takes from each one just the part where one would look for it first: 50 Hz from a subwoofer, 400 Hz from
  // one speaker and 1 kHz from another. All of them play on at both sides of it, and what is done to them there is done.
  auto room = Living();
  room[AE_CH_LFE] = {.metres = 4.0, .db = 10, .low = 20, .high = 160, .bells = {{50, -26, 2.2}}};
  room[AE_CH_FR].bells = {{400, -26, 2.2}};
  room[AE_CH_FC].bells = {{1000, -26, 2.2}};
  Heard heard{SURROUND, {Measure(SURROUND, room, {.noiseDb = -75}, "with a gap")}, {}, AE_CH_FL};
  const auto study = Work(heard, {}, "Room");
  Check(study.Usable(), "every number of it is one that a speaker can be given");
  const auto from = [&](AEChannel speaker) { return study.speakers.at(speaker).low; };
  const auto to = [&](AEChannel speaker) { return study.speakers.at(speaker).high; };
  const auto between = [](double value, double least, double most, const char* what)
  { Check(value >= least && value <= most, std::format("{}: {:.0f} Hz", what, value)); };
  between(from(AE_CH_LFE), 12, 26, "the subwoofer plays from");
  between(to(AE_CH_LFE), 130, 400, "the subwoofer plays to");
  between(from(AE_CH_FR), 28, 60, "the right one plays from");
  between(to(AE_CH_FR), 15000, 25000, "the right one plays to");
  between(from(AE_CH_FC), 45, 90, "the one in the middle plays from");
  between(to(AE_CH_FC), 15000, 25000, "the one in the middle plays to");
  // What is drawn ends where the subwoofer was not heard any more, and does not go on at zero
  const auto& deep = study.speakers.at(AE_CH_LFE);
  const auto line = ToDraw(deep.after, deep.known);
  const auto at = [&](double hertz) { return line.at(static_cast<size_t>(std::lround(12 * std::log2(hertz / DRAWN_FROM)))); };
  Check(line.size() == 121 && std::isfinite(at(40)) && std::isfinite(at(80)) && std::isnan(at(3000)) && std::isnan(at(12000)),
        std::format("a drawing of the subwoofer: {:.1f} dB at 40 Hz and {:.1f} at 3 kHz", at(40), at(3000)));
  std::vector<double> flat(Hertz().size(), 6.);
  std::vector<bool> known(flat.size(), true);
  for (size_t i = 0; i < flat.size(); ++i)
    if (Hertz()[i] > 1000)
      flat[i] = 0, known[i] = false;
  const auto edge = ToDraw(flat, known);
  Check(std::ranges::all_of(edge, [](double db) { return std::isnan(db) || std::abs(db - 6) < 1e-6; }) &&
            std::ranges::count_if(edge, [](double db) { return !std::isnan(db); }) == 68,
        "and up to its end it is what was heard, without what was not");
  const auto cut = [&](SPEAKERS::Group group) { return study.set.cuts[static_cast<size_t>(group)]; };
  Check(cut(SPEAKERS::Group::FRONT) <= 80 && cut(SPEAKERS::Group::CENTRE) <= 120,
        std::format("their bass goes to the subwoofer from {} and {} Hz", cut(SPEAKERS::Group::FRONT), cut(SPEAKERS::Group::CENTRE)));
}

void TestUsable()
{
  const auto room = Living();
  auto answers = Measure(STEREO, room, {}, "two");
  const Heard heard{STEREO, {answers}, {}, AE_CH_FL};
  const auto good = Work(heard, {}, "Room");
  Check(good.Usable(), "what was worked out can be used");
  Check(!Study{}.Usable(), "and what was not, no");
  const auto spoilt = [&](const char* what, const std::function<void(Study&)>& spoil)
  {
    auto study = good;
    spoil(study);
    Check(!study.Usable(), std::format("{} is not used", what));
  };
  const double none = std::nan("");
  const auto put = [&](Study& study, double db, double metres)
  {
    auto how = study.set.Of(AE_CH_FR);
    how.db = db;
    how.metres = metres;
    study.set.Put(AE_CH_FR, how);
  };
  spoilt("a level that is no number", [&](Study& study) { put(study, none, 3); });
  spoilt("a level that is too much", [&](Study& study) { put(study, 40, 3); });
  spoilt("a distance that is no number", [&](Study& study) { put(study, 0, none); });
  spoilt("a distance without an end", [&](Study& study) { put(study, 0, HUGE_VAL); });
  spoilt("a filter with one that is no number",
         [&](Study& study)
         {
           auto other = std::make_shared<ROOM::Room>(*study.room);
           other->versions[0].filters[1][700] = std::nanf("");
           study.room = other;
         });
  spoilt("a curve with one that is no number", [&](Study& study) { study.speakers.at(AE_CH_FL).filter[30] = none; });
  spoilt("a knob that is no number", [&](Study& study) { study.knobDb = none; });

  // One that was heard, and has nothing where it says how loud it is: it takes nothing from the others.
  for (float& sample : answers.at(AE_CH_FR).samples)
    sample = 0;
  const auto alone = Work({STEREO, {answers}, {}, AE_CH_FL}, {}, "Room");
  Check(alone.Usable(), "without one of them it is still good");
  Check(alone.unclear == std::vector{AE_CH_FR} && !alone.speakers.contains(AE_CH_FR), "it is said which one");
  Near(alone.set.Of(AE_CH_FL).db, 0, 0.05, "the other one is as loud as itself");
  Check(alone.set.Of(AE_CH_FR) == SPEAKERS::SpeakerSet{}.Of(AE_CH_FR), "and that one is left as it was");
}

void TestStops()
{
  // Whoever changes the profile waits until this ends: it does at once, whenever it is told to.
  const auto room = Living();
  const Heard heard{SURROUND, {Measure(SURROUND, room, {}, "to stop")}, {}, AE_CH_FL};
  using Clock = std::chrono::steady_clock;
  size_t asked = 0;
  Clock::time_point last;
  double longest = 0;
  const auto count = [&]
  {
    const auto now = Clock::now();
    if (asked++)
      longest = std::max(longest, std::chrono::duration<double>(now - last).count());
    last = now;
    return false;
  };
  const auto whole = Clock::now();
  Check(Work(heard, {}, "Room", count).Usable(), "nobody stops it");
  const double all = std::chrono::duration<double>(Clock::now() - whole).count();
  Check(longest < all / 15, std::format("it asks often: {} times, the longest without it {:.3f} of {:.3f} s", asked, longest, all));
  const size_t times = asked;
  for (const size_t when : {size_t{0}, times / 3, times - 1})
  {
    size_t left = when;
    bool said = false;
    size_t more = 0;
    const auto study = Work(heard, {}, "Room", [&] { more += said; return said = said || left-- == 0; });
    Check(!study.Usable() && more == 0, std::format("after {} times it stops, and there is no result", when));
  }
  const auto take = TakeOf(SURROUND, AE_CH_FL);
  const auto sound = SIM::Record(take, SURROUND, room, {}, {});
  size_t left = 2;
  Check(std::holds_alternative<Trouble>(Listen(take, sound, SIM::Quiet({}, 5), [&] { return left-- == 0; })),
        "and so does what is made of a recording");
}

void TestPlaces()
{
  // What is only in one of the places is not of the speaker.
  std::vector<std::map<AEChannel, Answer>> places;
  for (const double hertz : {100., 0., 0.})
  {
    SIM::Room room;
    for (const auto speaker : STEREO)
    {
      room[speaker] = {.metres = 3, .low = 30};
      if (hertz > 0)
        room[speaker].bells = {{hertz, -5, 1}};
    }
    places.push_back(Measure(STEREO, room, {}, "three places"));
  }
  const Heard one{STEREO, {places[0]}, {}, AE_CH_FL};
  const Heard three{STEREO, places, {}, AE_CH_FL};
  const auto alone = At(Work(one, {}, "Room").speakers.at(AE_CH_FL).filter, 100);
  const auto all = At(Work(three, {}, "Room").speakers.at(AE_CH_FL).filter, 100);
  Check(alone > 2.5 && alone <= 6.01, std::format("with one place it is raised: {:.2f}", alone));
  Check(all < 1.5, std::format("with three, hardly: {:.2f}", all));
}

void TestSeat()
{
  const MicCurve flat{{{20, 0}, {20000, 0}}};
  const auto pair = [](SIM::Speaker left, SIM::Speaker right) { return SIM::Room{{AE_CH_FL, left}, {AE_CH_FR, right}}; };
  // The place of who measures counts twice. In the other one the right speaker is 6 dB louder.
  {
    const Heard heard{STEREO, {Measure(STEREO, pair({.low = 30}, {.low = 30}), {}, "the seat"),
                               Measure(STEREO, pair({.low = 30}, {.db = 6, .low = 30}), {}, "another one")}, flat, AE_CH_FL};
    const auto study = Work(heard, {}, "Room");
    Near(study.speakers.at(AE_CH_FR).db - study.speakers.at(AE_CH_FL).db, 10 * std::log10((2 + std::pow(10., 0.6)) / 3), 0.05, "twice the seat");
  }
  // A wall 1.7 m further away. In the bass it is one sound with the speaker; over it, another one that comes later.
  {
    const Heard heard{STEREO, {Measure(STEREO, pair({.low = 30, .echoes = {{5, 0.6}}}, {.low = 30}), {}, "a wall")}, flat, AE_CH_FL};
    const auto left = Work(heard, {}, "Room").speakers.at(AE_CH_FL);
    Check(At(left.before, 100) < -5, std::format("the bass is of the room: {:.1f} dB", At(left.before, 100)));
    Check(Uneven(left.filter, 1000, 15000) < 0.3, std::format("the treble is of the speaker: {:.2f} dB of filter", Uneven(left.filter, 1000, 15000)));
  }
  // A bump of 8 dB at 50 Hz, and a machine that hums there as loud: nobody can tell one from the other.
  {
    auto all = Measure(STEREO, pair({.low = 25, .bells = {{50, 8, 2}}}, {.low = 25}), {}, "a bump");
    const auto at = [&]
    {
      const auto left = Work({STEREO, {all}, flat, AE_CH_FL}, {}, "Room").speakers.at(AE_CH_FL);
      return std::pair<double, bool>(At(left.filter, 50), left.known[static_cast<size_t>(std::lround(48 * std::log2(50 / Hertz().front())))]);
    };
    const auto [without, clear] = at();
    Check(without < -4 && clear, std::format("without it the bump goes: {:.2f} dB", without));
    auto& left = all.at(AE_CH_FL);
    double loudest = 0;
    for (const float one : left.samples)
      loudest = std::max(loudest, std::abs(static_cast<double>(one)));
    for (size_t n = 0; n < left.noise.size(); ++n)
      left.noise[n] += static_cast<float>(loudest * std::sin(2 * std::numbers::pi * 50 * static_cast<double>(n) / left.rate));
    const auto [with, heard] = at();
    Check(std::abs(with) < 1 && !heard, std::format("with it, it is left alone: {:.2f} dB", with));
  }
}

void TestSmall()
{
  // Small speakers with a subwoofer: what they cannot play goes to it, and nothing raises it in them.
  auto room = Living();
  Heard heard{SURROUND, {Measure(SURROUND, room, {.ppm = 80, .noiseDb = -70}, "small ones")}, {}, AE_CH_FL};
  const auto study = Work(heard, {}, "Room");
  const auto cut = [&](SPEAKERS::Group group) { return study.set.cuts[static_cast<size_t>(group)]; };
  Check(cut(SPEAKERS::Group::FRONT) >= 60 && cut(SPEAKERS::Group::FRONT) <= 80, std::format("the front ones: {}", cut(SPEAKERS::Group::FRONT)));
  Check(cut(SPEAKERS::Group::CENTRE) >= 80 && cut(SPEAKERS::Group::CENTRE) <= 110, std::format("the one in the middle: {}", cut(SPEAKERS::Group::CENTRE)));
  Check(cut(SPEAKERS::Group::BACK) >= 110 && cut(SPEAKERS::Group::BACK) <= 150, std::format("the back ones: {}", cut(SPEAKERS::Group::BACK)));
  for (const auto& [speaker, curves] : study.speakers)
  {
    const double low = room.at(speaker).low;
    Check(At(curves.filter, low * 0.8) < 0.3,
          std::format("speaker {} is not asked for {:.0f} Hz: {:.2f}", static_cast<int>(speaker), low * 0.8, At(curves.filter, low * 0.8)));
    double most = 0;
    double hertz = 0;
    for (size_t i = 0; i < curves.filter.size(); ++i)
      if (curves.filter[i] > most)
      {
        most = curves.filter[i];
        hertz = Hertz()[i];
      }
    Check(most <= 6.01, std::format("speaker {}: {:.2f} dB more at {:.0f} Hz", static_cast<int>(speaker), most, hertz));
  }
  // The note that the room keeps ends sooner.
  const auto note = [&](const Decay& decay)
  {
    size_t best = 0;
    for (size_t i = 0; i < decay.hertz.size(); ++i)
      if (std::abs(decay.hertz[i] - 45) < std::abs(decay.hertz[best] - 45))
        best = i;
    return decay.Lasts(best);
  };
  Check(note(study.before) > 0.2, std::format("45 Hz lasts {:.3f} s", note(study.before)));
  Check(note(study.after) < 0.7 * note(study.before), std::format("and with the filter {:.3f}", note(study.after)));

  // All of it, played and heard again.
  const auto again = Measure(SURROUND, room, {.ppm = 80, .noiseDb = -70}, "corrected", {&study.set, study.room.get()});
  for (const auto& [speaker, answer] : again)
  {
    const auto db = LevelsOf(answer, {});
    const auto verdict = Judge(Predict(heard, 0, speaker, study.set, study.room.get()), db,
                               speaker == AE_CH_LFE ? 30 : 40, speaker == AE_CH_LFE ? 120 : 10000);
    Check(verdict.Good() && verdict.worstDb < 1.5,
          std::format("speaker {} as it was worked out: {:.2f} dB at {:.0f} Hz, usually {:.2f}",
                      static_cast<int>(speaker), verdict.worstDb, verdict.hertz, verdict.usualDb));
    // They all arrive at once.
    if (speaker != AE_CH_LFE)
      Near(Arrival(answer) * 1000, Arrival(again.at(AE_CH_FL)) * 1000, 0.06, std::format("speaker {} arrives", static_cast<int>(speaker)));
  }
}

void TestMeeting()
{
  // A subwoofer 6 ms behind the others, and one with its wires changed: where they both play, the
  // sum is what two that agree give.
  std::vector<SPEAKERS::SpeakerSet::Speaker> found;
  for (const bool inverted : {false, true})
    for (const double late : {6., 0., -4.})
    {
      const auto what = std::format("a subwoofer {} ms late{}", late, inverted ? " and turned" : "");
      SIM::Room room;
      for (const auto speaker : SURROUND)
        room[speaker] = {.metres = 3, .low = 55};
      room[AE_CH_LFE] = {.metres = 3 + late * 0.343, .db = 10, .low = 20, .high = 300, .inverted = inverted};
      Heard heard{SURROUND, {Measure(SURROUND, room, {}, what)}, {}, AE_CH_FL};
      const auto study = Work(heard, {.filters = false}, "Room");
      const unsigned int cut = study.set.cuts[0];
      Check(cut == 80, std::format("{}: the cut is {}", what, cut));
      const auto db = Predict(heard, 0, AE_CH_FL, study.set, nullptr);
      const double deep = At(db, 45);
      const double middle = At(db, 300);
      double worst = 0;
      for (const double hertz : {60., 70., 80., 90., 105.})
        worst = std::max({worst, std::abs(At(db, hertz) - deep), std::abs(At(db, hertz) - middle)});
      Check(worst < 1.5, std::format("{}: {:.2f} dB off where they meet ({:.2f} m{})", what, worst,
                                     study.set.Of(AE_CH_LFE).metres, study.set.Of(AE_CH_LFE).inverted ? ", turned" : ""));
      if (late < 0)
        found.push_back(study.set.Of(AE_CH_LFE));
    }
  // (the wires are what is wrong with the second one: it is turned, and not made to wait)
  Check(found[0].metres == found[1].metres && !found[0].inverted && found[1].inverted,
        std::format("the one that is turned is turned again: {:.2f} and {:.2f} m", found[0].metres, found[1].metres));
}

void TestTroubles()
{
  SIM::Room room;
  for (const auto speaker : SURROUND)
    room[speaker] = {.metres = 3, .low = 45, .echoes = WALLS};
  room[AE_CH_LFE] = {.metres = 3, .db = 10, .low = 25, .high = 200};
  const auto say = [&](const SIM::Mic& mic, AEChannel which, const SIM::Room& where) -> std::string
  {
    const auto take = TakeOf(SURROUND, which);
    const auto got = Listen(take, SIM::Record(take, SURROUND, where, mic), SIM::Quiet(mic, 5));
    const auto* trouble = std::get_if<Trouble>(&got);
    return trouble ? Name(*trouble) : "good";
  };
  const auto expect = [&](const std::string& what, const std::string& wanted, const std::string& got)
  { Check(got == wanted, std::format("{}: \"{}\", and not \"{}\"", what, wanted, got)); };
  expect("a quiet room", "good", say({}, AE_CH_FC, room));
  expect("the subwoofer", "good", say({}, AE_CH_LFE, room));
  expect("a fan", "good", say({.noiseDb = -60}, AE_CH_FC, room));
  expect("a fridge", "good", say({.noiseDb = -70, .humDb = -65}, AE_CH_FC, room));
  expect("a noisy room", "noise", say({.noiseDb = -30}, AE_CH_FC, room));
  expect("a door that closes", "knock", say({.knock = 2.6, .knockDb = -20}, AE_CH_FC, room));
  expect("a door that closes with the subwoofer", "knock", say({.knock = 3.6, .knockDb = -20}, AE_CH_LFE, room));
  // Whenever it closes, it is found, or it does no harm.
  {
    const auto take = TakeOf(SURROUND, AE_CH_FC);
    const auto heard = [&](const SIM::Mic& mic) { return Listen(take, SIM::Record(take, SURROUND, room, mic), SIM::Quiet(mic, 5)); };
    const auto clean = LevelsOf(std::get<Answer>(heard({})), {});
    int found = 0;
    for (const double db : {-40., -30., -20.})
      for (double at = 0.7; at < 4.6; at += 0.35)
      {
        const auto got = heard({.knock = at, .knockDb = db});
        const auto* answer = std::get_if<Answer>(&got);
        found += !answer;
        double worst = 0;
        if (answer)
        {
          const auto now = LevelsOf(*answer, {});
          for (size_t i = 0; i < now.size(); ++i)
            if (Hertz()[i] > 50 && Hertz()[i] < 10000)
              worst = std::max(worst, std::abs(now[i] - clean[i]));
        }
        Check(worst < 1, std::format("a door at {:.2f} s, {} dB: {:.1f} dB away", at, db, worst));
      }
    Check(found > 20, std::format("{} of 36 doors were found", found));
  }
  expect("a microphone that is too close", "clipped", say({.clip = 0.3, .gainDb = 18}, AE_CH_FC, room));
  expect("a microphone at the top of its scale", "clipped", say({.gainDb = 32}, AE_CH_FC, room));
  expect("ten milliseconds that are missing", "skipped", say({.skip = 2, .skipMs = 10}, AE_CH_FC, room));
  auto without = room;
  without.erase(AE_CH_BL);
  expect("a speaker that is not there", "not heard", say({}, AE_CH_BL, without));
  expect("a speaker with its cable out, in noise", "not heard", say({.noiseDb = -55}, AE_CH_BL, without));
  const auto take = TakeOf(SURROUND, AE_CH_FL);
  const auto nothing = Listen(take, {48000, std::vector<float>(400000)}, {48000, std::vector<float>(400000)});
  Check(std::get_if<Trouble>(&nothing) && std::get<Trouble>(nothing) == Trouble::NO_SOUND, "a microphone that is off");
  const auto none = Listen(take, {48000, {}}, {});
  Check(std::get_if<Trouble>(&none) && std::get<Trouble>(none) == Trouble::NO_SOUND, "no recording at all");
  // One that is cut at any point is never taken for a whole one, and nothing reads past its end.
  auto whole = SIM::Record(take, SURROUND, room, {});
  const auto quiet = SIM::Quiet({}, 5);
  for (const size_t left : {1ul, 100ul, 20000ul, 100000ul, 250000ul})
  {
    const Recording part{48000, {whole.samples.begin(), whole.samples.begin() + static_cast<std::ptrdiff_t>(left)}};
    Check(std::holds_alternative<Trouble>(Listen(take, part, quiet)), std::format("{} samples are not a recording", left));
  }
}

void TestMicrophone()
{
  // What the microphone adds is taken away, and one without its file changes nothing up there.
  SIM::Room room;
  for (const auto speaker : STEREO)
    room[speaker] = {.metres = 3, .low = 30};
  const auto wrong = [](double hertz) { return 6 / (1 + std::pow(7000 / hertz, 4)) - 4 / (1 + std::pow(hertz / 60, 4)); };
  SIM::Mic mic{.curve = wrong};
  std::string file = "\"Sens Factor =-1.2dB, SERNO: 1234567\"\r\n* a comment\r\n";
  for (double hertz = 10; hertz < 21000; hertz *= 1.03)
    file += std::format("{:.3f}\t{:.3f}\r\n", hertz, wrong(hertz) - 1.2);
  const auto curve = ReadMicCurve(file);
  Check(curve.has_value(), "the file of a microphone");
  if (!curve)
    return;
  Near(curve->At(20000), 6, 0.1, "20 kHz of it");
  Near(curve->At(20), -4, 0.1, "20 Hz of it");
  const auto places = std::vector{Measure(STEREO, room, mic, "a bad microphone")};
  const auto with = Work({STEREO, places, curve, AE_CH_FL}, {}, "Room").speakers.at(AE_CH_FL);
  const auto without = Work({STEREO, places, {}, AE_CH_FL}, {}, "Room").speakers.at(AE_CH_FL);
  Check(Uneven(with.before, 70, 15000) < 0.4, std::format("with its file it says the truth: {:.2f}", Uneven(with.before, 70, 15000)));
  Check(Uneven(with.filter, 70, 15000) < 0.4, std::format("and nothing is corrected: {:.2f}", Uneven(with.filter, 70, 15000)));
  Check(Uneven(without.filter, 350, 20000) < 0.05, std::format("without it, its treble is not corrected: {:.2f}", Uneven(without.filter, 350, 20000)));

  // The files of others.
  const auto bad = [](std::string_view text, const char* what) { Check(!ReadMicCurve(text), what); };
  const std::string good = "20 1\n100 2\n1000 3\n5000 3\n10000 5\n";
  Check(ReadMicCurve(good).has_value(), "five lines are enough");
  Check(ReadMicCurve("\xef\xbb\xbf" + good).has_value(), "with a mark at the start");
  Check(ReadMicCurve("20;1,5\n100;2\n1000;3\n5000;3,1\n10000;5\n") && std::abs(ReadMicCurve("20;1,5\n100;2\n1000;3\n5000;3,1\n10000;5\n")->At(20) + 1.5) < 1e-9, "with commas");
  Check(ReadMicCurve("20,1.5\n100,2.0\n1000,3.0\n5000,3.1\n10000,5.0\n") && std::abs(ReadMicCurve("20,1.5\n100,2.0\n1000,3.0\n5000,3.1\n10000,5.0\n")->At(20) + 1.5) < 1e-9, "between commas");
  Check(ReadMicCurve("20 1 0\n100 2 10\n1000 3 20\n5000 3 0\n10000 5 -90\n").has_value(), "with a phase");
  bad("", "an empty file");
  bad("hello\n", "a text");
  bad("20 1\n100 2\n", "two lines");
  bad("20 1\n100 2\n90 3\n5000 3\n10000 5\n", "one that goes back");
  bad("20 1\n100 nan\n1000 3\n5000 3\n10000 5\n12000 5\n", "one without a number");
  bad("20 1\n100 2\n1000 99\n5000 3\n10000 5\n", "one with 99 dB");
  bad("0 1\n100 2\n1000 9\n5000 3\n10000 5\n12000 5\n", "one from 0 Hz");
  bad("200 1\n300 2\n1000 3\n5000 3\n10000 5\n", "one without bass");
  bad("20 1\n30 2\n100 3\n500 3\n1000 5\n", "one without treble");
  bad(good + std::string("\0", 1), "one with a zero in it");
  bad(good + std::string(1024 * 1024, ' '), "one that is too large");
  std::string many;
  for (int i = 1; i < 30000; ++i)
    many += std::format("{} 0\n", i);
  bad(many, "one with thirty thousand lines");
}

void TestAims()
{
  SIM::Room room;
  for (const auto speaker : STEREO)
    room[speaker] = {.metres = 3, .low = 20};
  const MicCurve flat{{{20, 0}, {20000, 0}}};
  const Heard heard{STEREO, {Measure(STEREO, room, {}, "aims")}, flat, AE_CH_FL};
  const auto cinema = Work(heard, {.aim = Aim::CINEMA}, "Room").speakers.at(AE_CH_FL);
  Near(At(cinema.after, 45) - At(cinema.after, 1000), 4, 0.5, "with a little more bass");
  Near(At(cinema.after, 10000) - At(cinema.after, 1000), -1.6, 0.5, "and a little less treble");
  const auto own = Work(heard, {.aim = Aim::OWN, .own = {{20, 2}, {100, 2}, {400, 0}, {20000, 0}}}, "Room").speakers.at(AE_CH_FL);
  Near(At(own.after, 60) - At(own.after, 1000), 2, 0.4, "as somebody drew it");
}

void TestPolarity()
{
  // Kept in the file, played as it says, and read by what does not know of it.
  SPEAKERS::SpeakerSet set;
  set.Put(AE_CH_LFE, {.db = -3, .metres = 4, .inverted = true});
  set.Put(AE_CH_TFL, {.db = 1, .metres = 2});
  const SPEAKERS::Choice choice{std::make_shared<const SPEAKERS::SpeakerSet>(set), true};
  const auto text = SPEAKERS::Trimmed::Write(choice);
  Check(text.find("inverted LFE 1\n") != text.npos, "the file says it");
  const auto back = SPEAKERS::Trimmed::Parse(text);
  Check(back && back->filters && *back->filters == set, "and it is read back");
  Check(!SPEAKERS::Trimmed::Parse(" on\ninverted LFE 2\n"), "nothing else is that");
  const std::vector<AEChannel> speakers{AE_CH_FL, AE_CH_LFE};
  SPEAKERS::SpeakerSet only;
  only.Put(AE_CH_LFE, {.inverted = true});
  const auto processor = SPEAKERS::Trimmed::Make(&only, {48000, speakers});
  float samples[]{0.5f, 0.25f};
  float* planes[]{samples};
  processor->Trim(planes, 1);
  Check(samples[0] == 0.5f && samples[1] == -0.25f, "and it is played");
}
// Who plays and who listens, in a room that is made up.
class Pretended : public Stage
{
public:
  std::vector<AEChannel> speakers;
  SIM::Room room;
  std::function<SIM::Mic(int)> mic{[](int) { return SIM::Mic{}; }}; //!< each time
  std::function<End(int)> end{[](int) { return End::DONE; }};
  int times{0};
  double loudest[AE_CH_MAX]{}; //!< dB, RMS in a tenth of a second
  std::vector<double> levels; //!< of the last one, each tenth of a second

  Performed Perform(double seconds, const Fill& fill, const Watch& watch) override
  {
    const int now = times++;
    if (const End why = end(now); why != End::DONE)
      return {why, {}};
    const auto how = mic(now);
    const size_t count = speakers.size();
    constexpr size_t BLOCK = RATE / 100;
    std::vector<std::vector<double>> feeds(count);
    std::vector<float> block(BLOCK * count);
    std::vector<double> powers(count);
    std::mt19937 any(9);
    std::normal_distribution<double> noise(0, std::pow(10., how.noiseDb / 20));
    const auto late = static_cast<size_t>(how.late * RATE);
    levels.clear();
    std::vector<float> simple;
    for (size_t done = 0; done < static_cast<size_t>(seconds * RATE); done += BLOCK)
    {
      fill(block);
      std::vector<float> heard(BLOCK);
      for (size_t c = 0; c < count; ++c)
      {
        const auto found = room.find(speakers[c]);
        const double gain = found == room.end() ? 0 : std::pow(10., (found->second.DbAt(1000) + how.gainDb) / 20);
        for (size_t n = 0; n < BLOCK; ++n)
        {
          feeds[c].push_back(static_cast<double>(block[n * count + c]));
          powers[c] += feeds[c].back() * feeds[c].back();
          if (const size_t at = done + n; at >= late)
            heard[n] += static_cast<float>(gain * feeds[c][at - late]);
        }
      }
      if ((done / BLOCK) % 10 == 9)
      {
        double most = 0;
        for (size_t c = 0; c < count; ++c)
        {
          const double db = 10 * std::log10(std::exchange(powers[c], 0) / (10 * BLOCK) + 1e-12);
          loudest[c] = done == 9 * BLOCK && now == 0 ? db : std::max(loudest[c], db);
          most = std::max(most, std::pow(10., db / 10));
        }
        levels.push_back(10 * std::log10(most));
      }
      if (how.noiseDb > -150)
        for (float& one : heard)
          one += static_cast<float>(noise(any));
      simple.insert(simple.end(), heard.begin(), heard.end());
      if (!watch(heard, RATE))
        return {End::DONE, {RATE, simple}};
    }
    return {End::DONE, SIM::Hear(feeds, speakers, room, how, seconds + how.late + 0.3)};
  }
};

void TestSession()
{
  Pretended stage;
  stage.speakers = SURROUND;
  stage.room = Living();
  std::vector<Session::Progress> told;
  const auto tell = [&](const Session::Progress& progress) { told.push_back(progress); };
  const auto again = [&](AEChannel speaker)
  {
    std::string all;
    for (const auto& one : told)
      if (one.speaker == speaker)
        all += one.again ? std::string(" ") + Name(*one.again) : " first";
    return all;
  };
  const Heard about{SURROUND, {}, {}, AE_CH_FL};

  // The one that goes well, with a door that closes once.
  {
    std::vector<double> rising;
    stage.mic = [&](int time)
    {
      if (time == 2)
        rising = stage.levels;
      return SIM::Mic{.ppm = 60, .noiseDb = -62, .knock = time == 4 ? 2.0 : 0., .knockDb = -25};
    };
    Session session(stage, about, true, FIRST_DB, tell);
    const auto outcome = session.Measure();
    Check(outcome.Good() && outcome.missed.empty() && session.All().places.size() == 1 && session.All().places[0].size() == 6, "all of them");
    Check(told[0].step == Session::Step::QUIET && told[1].step == Session::Step::LEVEL && told[2].speaker == AE_CH_FL && told[2].of == 6, "in its order");
    Check(again(AE_CH_FR) == " first" && again(AE_CH_FC) == " first knock" && again(AE_CH_BR) == " first", "only that one again:" + again(AE_CH_FR) + "," + again(AE_CH_FC));
    Check(rising.size() > 5 && rising[5] < -46 && rising[9] < -46, "it starts as a whisper");
    double fastest = 0;
    for (size_t i = 10; i + 10 < rising.size(); ++i)
      fastest = std::max(fastest, rising[i + 10] - rising[i]);
    Check(fastest > 3 && fastest < 9, std::format("and goes up by {:.1f} dB a second", fastest));
    Check(session.Level() > -42 && session.Level() < -30, std::format("no more than what the room needs: {:.1f} dB", session.Level()));

    // With what was worked out, it is as it was worked out. Where the receiver does something else
    // of its own by then, it is not, and only there.
    const auto study = Work(session.All(), {}, "Room");
    std::map<AEChannel, Session::Check> each;
    const auto after = session.Verify({study.set, study.room}, each);
    Check(after.Good() && each.size() == 6, "all of them once more");
    for (const auto& [speaker, check] : each)
      Check(check.verdict.Good(), std::format("speaker {} does what it should: {:.2f} dB at {:.0f} Hz, usually {:.2f}", static_cast<int>(speaker),
                                              check.verdict.worstDb, check.verdict.hertz, check.verdict.usualDb));
    const double low = std::exchange(stage.room.at(AE_CH_BL).low, 220);
    const auto wrong = session.Verify({study.set, study.room}, each);
    stage.room.at(AE_CH_BL).low = low;
    Check(wrong.Good() && !each.at(AE_CH_BL).verdict.Good() && each.at(AE_CH_BL).verdict.hertz < 200 && each.at(AE_CH_FR).verdict.Good(),
          std::format("bass that is taken out is found: {:.1f} dB at {:.0f} Hz", each.at(AE_CH_BL).verdict.worstDb, each.at(AE_CH_BL).verdict.hertz));
  }

  // A speaker that is not there, in a room where the others are: three times, and the rest goes on.
  {
    told.clear();
    stage.times = 0;
    stage.room.erase(AE_CH_BL);
    stage.mic = [](int) { return SIM::Mic{.noiseDb = -50}; };
    std::ranges::fill(stage.loudest, -200.);
    Session session(stage, about, true, FIRST_DB, tell);
    const auto outcome = session.Measure();
    Check(outcome.Good() && outcome.missed.size() == 1 && outcome.missed[0].speaker == AE_CH_BL && outcome.missed[0].trouble == Trouble::NOT_HEARD, "the one that is not there");
    Check(again(AE_CH_BL) == " first not heard not heard", "it was looked for:" + again(AE_CH_BL));
    Check(!session.All().places.empty() && session.All().places[0].size() == 5, "and the others are");
    for (size_t c = 0; c < SURROUND.size(); ++c)
      Check(stage.loudest[c] < (SURROUND[c] == AE_CH_LFE ? LAST_DB - 5 : LAST_DB + 3.5), std::format("channel {} is never loud: {:.1f} dB", c, stage.loudest[c]));
    const auto study = Work(session.All(), {.before = {.speakers = {{AE_CH_BL, {.db = -3, .metres = 2}}}}}, "Room");
    Check(study.set.Of(AE_CH_BL).db == -3 && study.set.Of(AE_CH_BL).metres == 2, "what was said of it stays");
    stage.room = Living();
  }

  // The computer stands still while the third one plays: that one again. For ever, and it is one that is missing.
  for (const bool always : {false, true})
  {
    told.clear();
    stage.times = 0;
    stage.end = [always](int now) { return now == 4 || (always && now > 4 && now < 7) ? End::CUT : End::DONE; };
    Session session(stage, about, true, FIRST_DB, tell);
    const auto outcome = session.Measure();
    Check(outcome.Good() && outcome.missed.size() == (always ? 1 : 0) && session.All().places[0].size() == (always ? 5 : 6),
          std::format("a computer that stands still {}: {} missed", always ? "each time" : "once", outcome.missed.size()));
    Check(again(AE_CH_FC) == (always ? " first skipped skipped" : " first skipped"), "and that one is heard again:" + again(AE_CH_FC));
  }
  stage.end = [](int) { return End::DONE; };

  const auto trouble = [&](const char* what, std::optional<Trouble> wanted, End end)
  {
    told.clear();
    stage.times = 0;
    Session session(stage, about, true, FIRST_DB, tell);
    const auto outcome = session.Measure();
    Check(!outcome.Good() && outcome.end == end && outcome.trouble == wanted && session.All().places.empty(),
          std::format("{}: {} and {}", what, static_cast<int>(outcome.end), outcome.trouble ? Name(*outcome.trouble) : "nothing"));
  };
  stage.mic = [](int) { return SIM::Mic{.noiseDb = -200, .gainDb = -300}; };
  trouble("a microphone that gives nothing", Trouble::NO_SOUND, End::DONE);
  stage.mic = [](int) { return SIM::Mic{.noiseDb = -50, .gainDb = -80}; };
  trouble("one in another room", Trouble::NOT_HEARD, End::DONE);
  stage.mic = [](int) { return SIM::Mic{.noiseDb = -60}; };
  for (const int time : {0, 1})
  {
    stage.end = [=](int now) { return now == time ? End::CUT : End::DONE; };
    trouble("it stands still before the speakers", Trouble::SKIPPED, End::DONE);
  }
  for (const End why : {End::STOPPED, End::NO_MICROPHONE, End::CHANGED, End::NO_OUTPUT})
    for (const int time : {0, 1, 4})
    {
      stage.end = [=](int now) { return now == time ? why : End::DONE; };
      trouble("it ends in the middle", {}, why);
      Check(stage.times == time + 1, "and nothing more is played");
    }
}

void TestProgram()
{
  // All at once, for a phone: it starts some time before, at another rate, and may put its own hand on the level.
  const Program program(SURROUND, AE_CH_FL, true, -30);
  const size_t count = SURROUND.size();
  std::vector<std::vector<double>> feeds(count);
  std::mt19937 any(5);
  for (size_t done = 0; done < static_cast<size_t>(program.Seconds() * SIM::RATE);)
  {
    std::vector<float> block((1 + any() % 5000) * count);
    program.Fill(done, block);
    for (size_t i = 0; i < block.size(); ++i)
      feeds[i % count].push_back(static_cast<double>(block[i]));
    done += block.size() / count;
  }
  const auto room = Living();
  const auto phone = SIM::Hear(feeds, SURROUND, room, {.rate = 44100, .ppm = -120, .late = 9.3, .noiseDb = -65}, program.Seconds() + 12);
  Check(program.At(7.6) == AE_CH_FL && !program.At(3), "which one is heard");
  auto result = program.Find(phone);
  Check(result && result->answers.size() == 6 && result->missed.empty() && !result->uneven, "the phone heard all of them");
  if (result)
  {
    const auto study = Work({SURROUND, {result->answers}, {}, AE_CH_FL}, {.bass = false, .before = {.speakers = {{AE_CH_FL, {.metres = 3.1}}, {AE_CH_LFE, {.db = 2, .metres = 4}}}, .cuts = {80, 0, 0, 0}}}, "Room");
    for (const auto& [speaker, how] : room)
      if (speaker != AE_CH_LFE)
        Near(study.set.Of(speaker).metres, how.metres, 0.02, std::format("by phone, the distance of {}", static_cast<int>(speaker)));
    Check(!study.room && study.set.cuts[0] == 80 && study.set.cuts[3] == 0 && study.set.Of(AE_CH_LFE).db == 2 && study.set.Of(AE_CH_LFE).metres == 4, "nothing of the bass changes");
    Near(study.set.Of(AE_CH_BL).db, 0.7 - 4.5, 0.4, "by phone, a level");
  }
  // (a recorder that turns itself down when it is loud, little by little)
  auto pumped = phone;
  for (size_t i = 0; i < pumped.samples.size(); ++i)
    pumped.samples[i] *= static_cast<float>(1 - 0.35 * std::sin(static_cast<double>(i) / 44100 / 5));
  result = program.Find(pumped);
  Check(result && result->uneven, "one that changes the level is found");
  auto part = phone;
  part.samples.resize(part.samples.size() * 2 / 3);
  result = program.Find(part);
  Check(result && result->answers.size() < 6 && result->answers.size() + result->missed.size() == 6, "a part of it is of some");
  Check(!program.Find(SIM::Quiet({.noiseDb = -40}, 50)), "a recording of something else is of none");
  Check(!program.Find({44100, {}}) && !program.Find({0, std::vector<float>(100)}), "nor an empty one");
}
} // namespace

int main(int argc, char** argv)
{
  const std::pair<const char*, void (*)()> ALL[]{
      {"clocks", TestClocks}, {"distances", TestDistances}, {"levels", TestLevels}, {"correction", TestCorrection},
      {"hole", TestHole}, {"gaps", TestGaps}, {"usable", TestUsable}, {"stops", TestStops}, {"places", TestPlaces}, {"seat", TestSeat}, {"small", TestSmall}, {"meeting", TestMeeting},
      {"troubles", TestTroubles}, {"microphone", TestMicrophone}, {"aims", TestAims}, {"polarity", TestPolarity}, {"session", TestSession}, {"program", TestProgram}};
  for (const auto& [name, test] : ALL)
    if (argc < 2 || !std::strcmp(argv[1], name))
    {
      const int before = failed;
      test();
      std::printf("%-12s %s\n", name, failed == before ? "ok" : "FAILED");
      std::fflush(stdout);
    }
  std::printf("MEASURE %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed != 0;
}
