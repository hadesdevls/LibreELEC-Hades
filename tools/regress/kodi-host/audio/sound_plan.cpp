// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// What the analyser says and draws of the sound (xbmc/cores/VideoPlayer/HadesSoundPlan.h): the place of every speaker
// of the usual rooms, their order, the sentence and how long it stays, and what OK does to the voices.
#include "cores/VideoPlayer/HadesSoundPlan.h"

#include <cstdio>
#include <set>
#include <string>

using namespace HADES_SOUND;

namespace
{
int checks = 0, failed = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

using Speakers = std::vector<AEChannel>;
const Speakers STEREO{AE_CH_FL, AE_CH_FR};
const Speakers FIVE{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR};
const Speakers BACK{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR};
const Speakers SEVEN{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR};
const Speakers FOUR_ABOVE{AE_CH_FL, AE_CH_FR, AE_CH_FC,  AE_CH_LFE, AE_CH_BL,  AE_CH_BR,
                          AE_CH_SL, AE_CH_SR, AE_CH_TFL, AE_CH_TFR, AE_CH_TBL, AE_CH_TBR};
const Speakers WIDE{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_FLOC, AE_CH_FROC};
const Speakers EVERY{AE_CH_FL, AE_CH_FR,  AE_CH_FC,  AE_CH_LFE, AE_CH_BL, AE_CH_BR,  AE_CH_SL,  AE_CH_SR, AE_CH_BC,
                     AE_CH_TFL, AE_CH_TFR, AE_CH_TFC, AE_CH_TC,  AE_CH_TBL, AE_CH_TBR, AE_CH_TBC};

std::string Names(const Speakers& all)
{
  std::string names;
  for (const size_t s : InOrder(all))
    names += (names.empty() ? "" : " ") + std::string(SpotOf(all[s], all)->name);
  return names;
}

// the plan of the smallest window, which is the least wide of the three (232 by 172), as the discs are given for 242
float Apart(const Spot& one, float x, float y)
{
  const float edge = 0.105f * 242;
  return std::hypot((one.x - x) * (242 * 232 / 172.0f / 2 - edge), (one.y - y) * (242 / 2.0f - edge));
}
float Half(const Spot& spot)
{
  return spot.above ? 14.0f : 17.0f;
}

void TestPlaces()
{
  Check(Names(STEREO) == "L R", "stereo: " + Names(STEREO));
  Check(Names(FIVE) == "L C R SUB SL SR", "5.1: " + Names(FIVE));
  Check(Names(BACK) == "L C R SUB SL SR", "5.1 by its other name: " + Names(BACK));
  Check(Names(SEVEN) == "L C R SUB SL SR BL BR", "7.1: " + Names(SEVEN));
  Check(Names(WIDE) == "L LC C RC R SUB SL SR", "7.1 with two more in front: " + Names(WIDE));
  Check(Names(FOUR_ABOVE) == "L C R SUB SL SR BL BR TFL TFR TBL TBR", "7.1.4: " + Names(FOUR_ABOVE));
  for (const auto& all : {STEREO, FIVE, BACK, SEVEN, FOUR_ABOVE, WIDE, EVERY})
    for (size_t a = 0; a < all.size(); ++a)
    {
      const auto one = SpotOf(all[a], all);
      Check(one && std::abs(one->x) <= 1 && std::abs(one->y) <= 1, "a speaker of the plan is inside of it");
      for (size_t b = 0; one && b < a; ++b)
      {
        const auto other = SpotOf(all[b], all);
        // (as DrawSound() draws them)
        Check(Apart(*one, other->x, other->y) > Half(*one) + Half(*other),
              std::string(one->name) + " and " + other->name + " do not cover each other");
      }
      Check(one && Apart(*one, 0, LISTENER) > Half(*one) + 12, std::string(one->name) + " is not over who listens");
      if (one && one->x != 0 && all[a] != AE_CH_LFE)
      {
        bool pair = false;
        for (const AEChannel of : all)
          if (const auto other = SpotOf(of, all))
            pair |= of != AE_CH_LFE && other->x == -one->x && other->y == one->y && other->above == one->above;
        Check(pair, std::string(one->name) + " has the one of the other side opposite");
      }
    }
  Check(SpotOf(AE_CH_SL, FIVE)->y > LISTENER && SpotOf(AE_CH_SL, SEVEN)->y == LISTENER,
        "the sides are behind the listener in 5.1 and beside in 7.1");
  const Speakers odd{AE_CH_FL, AE_CH_RAW, AE_CH_FR};
  Check(!SpotOf(AE_CH_RAW, odd) && InOrder(odd) == std::vector<size_t>{0, 2, 1}, "one without a place is the last, and nowhere in the room");
  Check(InOrder({}).empty(), "no speakers");
  Check(Across(0) == 1 && Across(6) == 1 && Across(-60) == 0 && Across(-200) == 0 && Across(-30) == 0.5f &&
            Across(-INFINITY) == 0 && Across(NAN) == 0,
        "from 60 dB under full scale to full scale");
}

// the names that the player information and the page have for them, and what is told of many at once
void TestTogether()
{
  std::set<std::string> ids, names;
  std::set<AEChannel> speakers;
  for (const Place& place : PLACES)
  {
    ids.insert(place.id), names.insert(place.spot.name), speakers.insert(place.speaker);
    Check(PlaceOf(std::string_view(place.id)) == &place && PlaceOf(place.speaker) == &place, std::string("found by its name: ") + place.id);
    Check(place.spot.above == (place.spot.zone == Zone::ABOVE) && place.spot.above == (place.spot.kind == Kind::ABOVE) &&
              (place.spot.kind == Kind::BASS) == (place.spot.zone == Zone::BASS) && place.spot.zone != Zone::OTHER,
          std::string("what it looks like is where it is: ") + place.id);
  }
  Check(ids.size() == PLACES.size() && names.size() == PLACES.size() && speakers.size() == PLACES.size(), "no two places are the same");
  Check(!PlaceOf(AE_CH_RAW) && !PlaceOf(std::string_view("XX")), "what is not there is not found");
  for (const auto& [all, layout] : {std::pair{STEREO, "2.0"}, {FIVE, "5.1"}, {BACK, "5.1"}, {SEVEN, "7.1"}, {FOUR_ABOVE, "7.1.4"}, {Speakers{AE_CH_FC}, "1.0"}})
    Check(LayoutOf(all) == layout, std::string(layout) + ": " + LayoutOf(all));

  Check(TrackOf(SEVEN, 8) == "7.1" && TrackOf(SEVEN, 24) == "24 ch" && TrackOf(SEVEN, 0) == "7.1" && TrackOf(STEREO, 1) == "2.0" && !ComesMixed({}, 6),
        "a track that came mixed to fewer is called by how many it has");

  const auto said = [](const Speakers& all, std::optional<Zone> open = {})
  {
    std::string rows;
    for (const Bar& bar : Bars(all, open))
    {
      rows += rows.empty() ? "" : " ";
      if (bar.whole)
        rows += std::to_string(static_cast<int>(bar.zone)) + "x" + std::to_string(bar.speakers.size());
      else
        rows += ShortName(bar.speakers.front(), all);
    }
    return rows;
  };
  Check(said(FOUR_ABOVE) == "L C R SUB SL SR BL BR TFL TFR TBL TBR", "twelve, one by one: " + said(FOUR_ABOVE));
  // 22.2, as FFmpeg gives it
  using namespace AE::SOUND::PLACE;
  const Speakers most{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_FLOC, AE_CH_FROC, AE_CH_BC, AE_CH_SL, AE_CH_SR, AE_CH_TC,
                      AE_CH_TFL, AE_CH_TFC, AE_CH_TFR, AE_CH_TBL, AE_CH_TBC, AE_CH_TBR, LFE_2, TOP_SIDE_LEFT, TOP_SIDE_RIGHT, LOW_FRONT_CENTRE, LOW_FRONT_LEFT, LOW_FRONT_RIGHT};
  Check(LayoutOf(most) == "13.2.9", "twenty-four: " + LayoutOf(most));
  Check(said(most) == "0x8 4x2 1x2 2x3 3x9", "each part of the room together: " + said(most));
  Check(said(most, Zone::BASS) == "0x8 SUB SUB2 1x2 2x3 3x9", "and one of them open: " + said(most, Zone::BASS));
  Speakers odd = most;
  odd.push_back(AE_CH_RAW);
  Check(said(odd) == "0x8 4x2 1x2 2x3 3x9 #25" && ZoneOf(24, odd) == Zone::OTHER, "one with no place has its number: " + said(odd));
  Check(Bars({}).empty() && ZoneOf(3, STEREO) == Zone::OTHER && ShortName(3, STEREO) == "#4", "no speakers");
}

// how loud the film has been, by the second
void TestFilm()
{
  std::vector<Second> film(7200);
  for (size_t i = 0; i < 5000; ++i)
    film[i].loud = -30.0f + 2.0f * std::sin(static_cast<float>(i));
  film[1000].loud = -9, film[1100].loud = -10, film[1361].loud = -12, film[3000].loud = -19, film[4000].loud = -22;
  Check(Loudest(film) == std::vector<size_t>{1000, 1361, 3000}, "its loudest moments, apart from each other");
  Check(Loudest(film, 9) == std::vector<size_t>{1000, 1361, 3000}, "one that is far from the loudest is no moment");
  Check(Loudest(std::vector<Second>(100)).empty() && Loudest({}).empty(), "nothing heard, nothing marked");
  Check(Loudness(-50) == 0 && Loudness(-5) == 1 && Loudness(-27.5f) == 0.5f && Loudness(3) == 1 && Loudness(NAN) == 0 && Loudness(-INFINITY) == 0,
        "from a room at rest to the loudest");
}

Shown Of(const Speakers& all, std::initializer_list<std::pair<AEChannel, float>> loud, From from = From::OUTPUT)
{
  Shown shown;
  shown.from = from;
  shown.speakers = all;
  shown.now.level.fill(AE::SOUND::SILENT_DB);
  shown.now.peak.fill(AE::SOUND::SILENT_DB);
  for (const auto& [speaker, db] : loud)
    for (size_t s = 0; s < all.size(); ++s)
      if (all[s] == speaker)
        shown.now.level[s] = db, shown.now.peak[s] = db + 6;
  return shown;
}

// (3.1) The highest peak of a film, how deep its bass goes and what was cut.
void TestSum()
{
  const auto second = [](float loud, float peak, float deepest, uint32_t clipped = 0)
  { Second s; s.loud = loud; s.peak = peak; s.deepest = deepest; s.clipped = clipped; return s; };
  const SoFar none = SumOf({});
  Check(none.highest == AE::SOUND::SILENT_DB && none.deepest == 0 && none.clipped == 0, "nothing heard, nothing said");
  std::vector<Second> film(100);
  film[40] = second(-20, -3, 12);
  film[41] = second(-20, 1.2f, 18, 5);
  Check(SumOf(film).deepest == 0 && SumOf(film).highest == 1.2f, "the bass of two seconds is not that of a film yet");
  film[70] = second(-30, -9, 25, 4);
  film[71] = second(-30, -9, 0);
  Check(SumOf(film).deepest == 25 && SumOf(film).clipped == 9, "three seconds of it, and all that was cut");
  film[72] = second(-30, -9, 60);
  Check(SumOf(film).deepest == 25, "what comes higher does not raise it");
  // two hours with a rumble that goes from 25 to 40 Hz, and in four of its seconds one falls to 10
  std::vector<Second> hours(7200);
  for (size_t i = 0; i < hours.size(); ++i)
    hours[i] = second(-25, -6, i % 1800 == 7 ? 10.0f : i % 10 ? 0.0f : 25.0f + static_cast<float>(i % 160) / 10.0f);
  Check(SumOf(hours).deepest == 25, "of a long film, one second in a thousand");
}

void TestSentence()
{
  Check(WhyNothing(Why::WAITING, 0, false, false) == "none" && WhyNothing(Why::WAITING, 0, true, true) == "none", "a video without sound");
  Check(WhyNothing(Why::WAITING, 2, false, false) == "unplayed" && WhyNothing(Why::WAITING, 1, false, true) == "unplayed", "a track that nothing here opens");
  Check(WhyNothing(Why::UNREAD, 1, true, false) == "unread" && WhyNothing(Why::UNREAD, 1, true, true) == "unread", "one that goes as it is and nobody reads");
  Check(WhyNothing(Why::WAITING, 1, true, true) == "paused" && WhyNothing(Why::WAITING, 1, true, false) == "waiting", "a pause, and the start");
  Check(Tell({}) == Told::NOTHING && Tell(Of({}, {})) == Told::NOTHING, "without sound there is nothing to tell");
  Check(Tell(Of(FIVE, {})) == Told::SILENCE && Tell(Of(FIVE, {{AE_CH_FL, -80}})) == Told::SILENCE, "a silence");
  Check(Tell(Of(STEREO, {{AE_CH_FL, -20}, {AE_CH_FR, -20}})) == Told::TWO, "two speakers");
  Check(Tell(Of(FIVE, {{AE_CH_FL, -20}, {AE_CH_FR, -20}, {AE_CH_SL, -25}, {AE_CH_SR, -25}})) == Told::FRONT, "in front");
  Check(Tell(Of(FIVE, {{AE_CH_FL, -30}, {AE_CH_FR, -30}, {AE_CH_SL, -25}, {AE_CH_SR, -25}})) == Told::AROUND, "around");
  Check(Tell(Of(BACK, {{AE_CH_FL, -30}, {AE_CH_BL, -25}})) == Told::AROUND, "around, by its other name");
  Check(Tell(Of(FOUR_ABOVE, {{AE_CH_FL, -30}, {AE_CH_TFL, -25}, {AE_CH_TBR, -25}})) == Told::ABOVE, "above");
  // (10 dB more in a room)
  Check(Tell(Of(FIVE, {{AE_CH_FL, -24}, {AE_CH_LFE, -20}})) == Told::BASS, "deep bass");
  Check(Tell(Of(FIVE, {{AE_CH_FL, -20}, {AE_CH_LFE, -26}})) == Told::FRONT, "some deep bass under the front");
  for (const auto& [voices, told] : {std::pair{AE::SOUND::Voices::CLEAR, Told::CLEAR}, {AE::SOUND::Voices::LEVEL, Told::LEVEL},
                                     {AE::SOUND::Voices::COVERED, Told::COVERED}})
  {
    Shown shown = Of(FIVE, {{AE_CH_FC, -20}, {AE_CH_SL, -10}});
    shown.now.voices = voices;
    Check(Tell(shown) == told, "while somebody speaks, it is about the voices");
    Check(Tell([&] { Shown quiet = shown; quiet.now.peak.fill(-90); return quiet; }()) == Told::SILENCE, "... and not in a silence");
  }
  {
    // with headphones, what is told is where it is heard, around the listener, and not the two ears
    Shown shown = Of(STEREO, {{AE_CH_FL, -20}, {AE_CH_FR, -20}});
    const Shown track = Of(FIVE, {{AE_CH_FL, -30}, {AE_CH_FR, -30}, {AE_CH_SL, -25}, {AE_CH_SR, -25}});
    shown.carried.speakers = track.speakers;
    shown.carried.now = track.now;
    Check(Tell(shown) == Told::TWO, "a track of six mixed to two speakers");
    shown.headphones = true;
    Check(Tell(shown) == Told::AROUND, "the same with headphones: around");
    shown.carried.now.voices = AE::SOUND::Voices::COVERED;
    Check(Tell(shown) == Told::COVERED, "... and the voices, that two ears do not tell");
  }

  Sentence s;
  Check(s.Next(Told::NOTHING, 10) == Told::NOTHING && s.Next(Told::FRONT, 10.05) == Told::FRONT, "the first sentence at once");
  bool stays = true;
  double t = 10.1;
  for (int i = 0; i < 100; ++i, t += 0.05)
    stays &= s.Next(i % 10 < 5 ? Told::AROUND : Told::FRONT, t) == Told::FRONT;
  Check(stays, "a sentence does not change with every quarter of a second");
  // two others that take turns: neither has been true for long
  for (int i = 0; i < 100; ++i, t += 0.05)
    stays &= s.Next(i % 10 < 5 ? Told::AROUND : Told::BASS, t) == Told::FRONT;
  Check(stays, "... nor when two others take turns");
  double changed = 0;
  const double since = t;
  for (int i = 0; i < 100 && changed == 0; ++i, t += 0.05)
    if (s.Next(Told::AROUND, t) == Told::AROUND)
      changed = t - since;
  Check(changed > 1.1 && changed < 1.35, "another that stays is told after " + std::to_string(changed) + " s");
  Check(s.Next(Told::NOTHING, t) == Told::NOTHING, "that there is no sound, at once");
  // the clock goes back (another film): nothing is stuck
  s.Next(Told::FRONT, t);
  for (int i = 0; i < 60; ++i)
    s.Next(Told::COVERED, 1 + i * 0.05);
  Check(s.Next(Told::COVERED, 5) == Told::COVERED, "a clock that goes back holds nothing");
}

void TestLouder()
{
  std::string steps;
  double db = 0;
  for (int i = 0; i < 8; ++i)
    steps += std::to_string(static_cast<int>(db = Louder(db, 0))) + " ";
  Check(steps == "1 2 3 4 5 6 0 1 ", "a step with each press, and back: " + steps);
  Check(Louder(4, -2) == -2 && Louder(3, -2) == 4 && Louder(-2, -2) == -1, "from what the user had, six more at most");
  Check(Louder(12, 9) == 9 && Louder(11, 9) == 12, "never above 12 dB");
  Check(Louder(8, 0) == 0, "one that was changed elsewhere goes back too");
}
} // namespace

int main()
{
  TestPlaces();
  TestTogether();
  TestFilm();
  TestSum();
  TestSentence();
  TestLouder();
  std::printf("SOUND PLAN %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
