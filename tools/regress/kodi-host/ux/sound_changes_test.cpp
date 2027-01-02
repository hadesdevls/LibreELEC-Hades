// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// sound_changes_test.cpp: which settings of the user change the sound that plays, and the line that says it in the
// player information (xbmc/settings/SoundChanges.h of the Kodi tree). Prints a line per failed check and PASSED or
// FAILED (n) last.
#include "settings/SoundChanges.h"

#include <cstdio>
#include <string>

using namespace KODI::SETTINGS::SOUND;

static int failed = 0;
static void is(const std::string& got, const std::string& wanted, const char* what)
{
  if (got != wanted)
  {
    std::printf("FAIL: %s: \"%s\", not \"%s\"\n", what, got.c_str(), wanted.c_str());
    ++failed;
  }
}

// (the number of the string and its value: what each one says is checked by po_check.py)
static std::string Of(const Now& now)
{
  std::string all;
  for (const std::string& change :
       Changes(now, [](uint32_t id, const std::string& value)
               { return std::to_string(id) + (value.empty() ? "" : "=" + value); }))
    all += (all.empty() ? "" : " | ") + change;
  return all;
}

// a 5.1 track of Dolby Digital that Hades decodes, on two speakers
static Now Folded()
{
  Now now;
  now.decoded = now.dolbyDigital = now.front = now.centre = now.lfe = now.trackCentre = true;
  now.channels = 6;
  now.speakers = 2;
  return now;
}
// ... on speakers of its own
static Now Whole()
{
  Now now = Folded();
  now.speakers = 6;
  now.centreSpeaker = now.lfeSpeaker = true;
  return now;
}
// every setting away from its default
static Now Touched(Now now)
{
  now.amplification = 6.0f;
  now.videoCentre = 2;
  now.centreLevel = 1.5;
  now.useTrackCentre = false;
  now.lfeLevel = 50;
  now.compression = 0;
  now.upmix = now.dialogueSent = now.equalizer = now.room = now.tuned = true;
  now.delay = -0.125f;
  return now;
}

int main()
{
  // nothing of the user: nothing said, whatever plays
  is(Of(Now{}), "", "no sound, no setting");
  is(Of(Folded()), "", "a downmix as it is by default");
  is(Of(Whole()), "", "sound as it is by default");

  // what each sound goes through
  is(Of(Touched(Folded())), "67411 | 67412 | 67413 | 67414=+6 dB | 67415=+3.5 dB | 67416 | 67418=50 % | 67417=0 % | 67421=0.125",
     "a downmix with every setting");
  is(Of(Touched(Whole())), "67411 | 67412 | 67413 | 67414=+6 dB | 67417=0 % | 67421=0.125",
     "with a speaker of its own, the levels of a downmix change nothing");
  Now passed = Touched(Folded());
  passed.decoded = false;
  is(Of(passed), "67420 | 67421=0.125", "passthrough: the dialogue and the delay alone");
  passed.dialogueSent = false;
  passed.delay = 0.0f;
  is(Of(passed), "", "passthrough as the stream is");

  // the centre
  Now now = Folded();
  now.videoCentre = 3;
  now.centreLevel = -3.0;
  is(Of(now), "", "two levels that cancel each other");
  now.videoCentre = -1;
  now.centreLevel = -0.5;
  is(Of(now), "67415=-1.5 dB", "both levels together");
  now.front = false;
  now.channels = 1;
  is(Of(now), "", "a mono centre keeps its own level");
  now = Folded();
  now.useTrackCentre = false;
  is(Of(now), "67416", "the level of the track set aside");
  now.trackCentre = false;
  is(Of(now), "", "a track that asks for no level");
  now = Folded();
  now.centreLevel = 3.0;
  now.useTrackCentre = false;
  is(Of(now), "67415=+3 dB | 67416", "the centre in a downmix");
  now.headphones = true;
  is(Of(now), "", "the centre in its place, on headphones");
  now.headphoneRoom = 1;
  is(Of(now), "66549=66544", "the soft room around them");
  now.headphoneRoom = 2;
  is(Of(now), "66549=66545", "the wide one");
  now.headphones = false;
  now.centreLevel = 0.0;
  now.useTrackCentre = true;
  is(Of(now), "", "none of it without headphones");

  // the LFE, the compression, stereo on every speaker
  now = Folded();
  now.lfeLevel = 300;
  is(Of(now), "67418=300 %", "the LFE in a downmix");
  now.lfeSpeaker = true;
  is(Of(now), "", "an LFE with its speaker");
  now = Folded();
  now.compression = 35;
  is(Of(now), "67417=35 %", "the compression of Dolby Digital");
  now.dolbyDigital = false;
  is(Of(now), "", "no compression in another codec");
  now = {};
  now.decoded = now.front = now.upmix = true;
  now.channels = 2;
  now.speakers = 6;
  is(Of(now), "67419", "stereo on six speakers");
  now.speakers = 2;
  is(Of(now), "", "stereo on two");
  now.speakers = 8;
  now.channels = 6;
  is(Of(now), "", "more than stereo is not upmixed");

  // the delay, both ways
  now = Whole();
  now.delay = 1.0f;
  is(Of(now), "67422=1.000", "the sound ahead");
  now.delay = -0.025f;
  is(Of(now), "67421=0.025", "the sound behind");
  now.delay = 0.0004f;
  is(Of(now), "", "less than a millisecond");

  // the numbers
  is(Decibels(0.5), "+0.5 dB", "half a decibel");
  is(Decibels(-10), "-10 dB", "whole decibels");
  is(Decibels(-0.5), "-0.5 dB", "less than one decibel down");
  is(Seconds(-12.05), "12.050", "tens of seconds");

  // the line
  is(Line({}), "", "an empty line");
  is(Line({"a"}), "a", "one");
  is(Line({"a", "b", "c"}), "a, b, c", "three");
  is(Line({"a", "b", "c", "d", "e"}), "a, b, c +2", "five");

  std::printf(failed ? "FAILED (%d)\n" : "PASSED\n", failed);
  return failed ? 1 : 0;
}
