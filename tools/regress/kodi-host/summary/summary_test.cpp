/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  summary_test.cpp: the playback summary (xbmc/utils/PlaybackSummary.h), run: its keys (the page's, none of
 *  those that change at every frame); when it is published (once the facts of a video have settled, again
 *  once each change settles, as they are after GIVE_UP_MS, never twice for the same facts however often it
 *  is looked at); when its keys are emptied (the video ends, another begins); its states; a clock that wraps;
 *  and what one look costs. Built against the Kodi tree under test (-I <tree>/xbmc). Prints FAIL lines,
 *  SUMMARY-COST, and "ALL PASSED: n of n" last.
 */

#include "utils/AudioPlaybackTime.h"
#include "utils/PlaybackSummary.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <cstdio>
#include <set>
#include <string>

namespace S = KODI::UTILS::PLAYBACK_SUMMARY;

static int g_checks = 0;
static int g_failed = 0;

static void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static S::Facts Playing(unsigned int video, const std::string& picture, const std::string& sound)
{
  S::Facts f;
  f.playing = true;
  f.video = video;
  f.picture = picture;
  f.sound = sound;
  return f;
}

static bool Is(const S::Step& s, S::State state, bool publish, bool clear)
{
  return s.state == state && s.publish == publish && s.clear == clear;
}

int main()
{
  // A track can be in progress before the first packet reaches the player.
  // The sender's clock wraps. The receiving player reports whole milliseconds
  // of audible music and counts frames at the source rate, including the queue.
  {
    namespace T = KODI::UTILS::AUDIO_TIME;
    constexpr uint32_t start = 0xfffffc00u;
    Need(T::RtpMilliseconds(start, start + 77175, 44100) == 1750,
         "the clock wraps within a track, preserving fractions of a second");
    Need(T::RtpMilliseconds(0, 0xffff0000u, 44100) == 97390062,
         "the full unsigned interval is scaled before division");
    Need(T::RtpMilliseconds(1, 2, 0) == -1 && T::FrameForPosition(1, 0) == -1,
         "no conversion without a sample rate");
    Need(T::FrameForPosition(std::numeric_limits<double>::infinity(), 48000) == -1 &&
             T::FrameForPosition(std::numeric_limits<int64_t>::max(), 192000) == -1,
         "an unrepresentable position cannot wrap the frame counter");
    Need(T::WholeFrames(1, 44100) == 44 && T::FrameForPosition(1, 44100) == 45,
         "a boundary counts complete samples, a seek must reach its millisecond");
    Need(T::WholeFrames(18000987, 192000) == 3456189504LL &&
             T::WholeFrames(std::numeric_limits<int64_t>::max(), 192000) ==
                 std::numeric_limits<int64_t>::max(),
         "preparation and crossfade markers stay wide on a long track");

    unsigned int mismatches = 0;
    for (const unsigned int rate : {8000u, 44100u, 48000u, 192000u, 352800u, 768000u})
      for (const double delay : {0.0, 0.0031746222, 0.125})
        for (const int64_t base : {0LL, 50000000LL})
          for (int n = 0; n < 1000; ++n)
          {
            const int64_t time = base + n;
            const int64_t frames = T::FrameForPosition(time, rate, delay);
            const double ideal = (static_cast<double>(time) / 1000.0 + delay) * rate;
            if (static_cast<int64_t>(T::Milliseconds(frames, rate, delay)) != time ||
                std::abs(frames - ideal) > 1.00001)
              ++mismatches;
          }
    Need(mismatches == 0, "36,000 playback positions round trip with at most one sample of error");
  }

  {
    namespace T = KODI::UTILS::AUDIO_TIME;
    constexpr int64_t origin = 90000;
    constexpr int64_t length = T::TrackDuration(origin, 150000);
    const int64_t seek = T::CuePosition(origin, 150000, 50);
    const int64_t first = T::TrackPosition(seek - origin, length);
    Need(seek == 120000 && first == 30000 && first * 100 / length == 50 &&
             origin + T::TrackPosition(first + 10000, length) == 130000,
         "CUE: expose the song position between two seeks and add the file offset once");
    Need(T::CuePosition(90111, 150162, 12.5) == 97617 &&
             T::CuePosition(origin, 410000, 25) == 170000,
         "CUE: a fraction of the segment and a final song ending at file duration");
    Need(T::CuePosition(origin, 150000, 0) == origin &&
             T::CuePosition(origin, 150000, 100) == 150000 &&
             T::CuePosition(origin, 0, 50) == origin &&
             T::CuePosition(origin, 150000, std::numeric_limits<double>::quiet_NaN()) == origin,
         "CUE: handle endpoints and do not invent an unknown end");
    Need(length == 60000 && T::TrackDuration(origin, 0) == 0 &&
             T::TrackPosition(-1000, length) == 0 &&
             T::TrackPosition(65000, length) == length && T::TrackPosition(65000, 0) == 65000,
         "CUE: stay inside the song and keep streams of unknown duration seekable");

    int errors = 0;
    for (const unsigned int rate : {44100u, 48000u, 88200u, 96000u, 176400u, 192000u})
    {
      const unsigned int carrier = rate % 44100 == 0 ? 176400u : 192000u;
      const double duration = 3840.0 / carrier * 1000.0;
      if (T::PacketFrames(duration, rate) != 3840u * rate / carrier)
        ++errors;
    }
    Need(errors == 0 && T::PacketFrames(32.0, 48000) == 1536 &&
             T::PacketFrames(1024.0 / 44100 * 1000, 44100) == 1024,
         "one whole TrueHD burst in either family, E-AC-3 and DTS");
  }

  {
    namespace T = KODI::UTILS::AUDIO_TIME;
    Need(T::RelativeSeek(30000, 60000, true, 60, 60, 10) == 36000 &&
             T::RelativeSeek(30000, 60000, true, 60, -60, -10) == 24000 &&
             T::RelativeSeek(30000, 60000, true, 60, 10, 1) == 30600,
         "music: the default skips on a one-minute track use percentage points");
    Need(T::RelativeSeek(60000, 120000, true, 60, 60, 10) == 72000 &&
             T::RelativeSeek(60000, 120001, true, 60, 60, 10) == 120000 &&
             T::RelativeSeek(60000, 120001, false, 60, 60, 10) == 72000 &&
             T::RelativeSeek(30000, 60000, true, 20, 10, 1) == 40000,
         "music: use seconds only above twice the configured large step");
    Need(T::RelativeSeek(660, 60000, false, 60, 10, 1) == 1260 &&
             T::RelativeSeek(780, 60000, false, 60, -10, -1) == 180 &&
             T::RelativeSeek(5999999, 11999999, false, 6000, -6000, -10) == 4799999,
         "music: truncate the final target once, including backward fractional skips");
    Need(T::CuePosition(0, 60000, 1.25) == 750 && T::CuePosition(0, 60020, 5) == 3001 &&
             T::CuePosition(0, 7777777, 15.25) == 1186110,
         "music: a requested percentage reaches the same millisecond as on open");
    constexpr int64_t end = std::numeric_limits<int64_t>::max();
    Need(T::RelativeSeek(end - 1, end, true, 60, 10, 1) == end &&
             T::RelativeSeek(end, end, false, 60, -60, -100) == 0 &&
             T::RelativeSeek(0, end, false, 60, 60, 100) == end &&
             T::RelativeSeek(1234, 0, true, 60, 60, 10) == 0,
         "music: stop at track bounds without overflowing or inventing a duration");
  }

  // ---- the keys
  {
    std::set<std::string> keys;
    bool prefixed = true;
    for (const std::string_view k : S::KEYS)
    {
      keys.insert(std::string(k));
      prefixed = prefixed && k.compare(0, 6, "hades.") == 0 && k.size() > 6;
    }
    Need(keys.size() == S::KEYS.size() && prefixed, "the keys of the summary: distinct, hades.*");
    for (const char* k : {"hades.sum.vbadge", "hades.sum.abadge", "hades.sum.abadge.en", "hades.audio.path", "hades.audio.format",
                          "hades.audio.channels", "hades.audio.objects", "hades.out.mode", "hades.out.signal",
                          "hades.out.depth"})
      Need(S::IsKey(k), std::string("asked for, and a key of the summary: ") + k);
    for (const char* k : {"hades.audio.spkobj", "hades.out.linkformat", "hades.out.adapt", "hades.video.size",
                          "hades.out.stereo", "hades.audio.why"})
      Need(S::IsKey(k), std::string("what Hades does, a key of the summary too: ") + k);
    // what changes at every frame or is read from the card stays with the page
    for (const char* k : {"hades.play.dropped", "hades.play.skipped", "hades.video.bitrate", "hades.audio.bitrate",
                          "hades.sys.gpu", "hades.sys.cpu", "hades.dv.l1", "hades.out.hdr10plus.average",
                          "hades.sum.state", "hades.sum.head", "hades.play.state", "hades.play.id", "", "hades."})
      Need(!S::IsKey(k), std::string("not a key of the summary: ") + k);
    Need(std::string(S::STATE_PROPERTY) == "hades.play.state" && std::string(S::ID_PROPERTY) == "hades.play.id",
         "the state and the video are hades.play.state and hades.play.id");
    Need(std::string(S::StateName(S::State::NONE)).empty() &&
             std::string(S::StateName(S::State::STARTING)) == "starting" &&
             std::string(S::StateName(S::State::CHANGING)) == "changing" &&
             std::string(S::StateName(S::State::READY)) == "ready",
         "the states: empty, starting, changing, ready");
    Need(S::Join(std::string("a"), std::string("bc")) != S::Join(std::string("ab"), std::string("c")),
         "joined facts keep their parts apart");
  }

  // ---- no video, then a video that settles
  {
    S::CSummary s;
    Need(Is(s.Update(0, S::Facts{}), S::State::NONE, false, false), "no video: nothing, nothing to empty");
    const S::Facts f = Playing(1, "Dolby Vision, FEL|dolbyvision|", "pcm 8 48000|0");
    Need(Is(s.Update(1000, f), S::State::STARTING, false, false), "a video begins: starting, nothing published");
    Need(Is(s.Update(1500, f), S::State::STARTING, false, false), "500 ms after: not yet");
    Need(Is(s.Update(2499, f), S::State::STARTING, false, false), "1499 ms after: not yet");
    Need(Is(s.Update(2500, f), S::State::READY, true, false), "1500 ms of the same facts: published, ready");
    Need(Is(s.Update(3000, f), S::State::READY, false, false), "published once");
    // looked at at every frame for an hour: never again
    int again = 0;
    for (uint32_t t = 3001; t < 3001 + 3600u * 60; t += 16)
      again += s.Update(t, f).publish ? 1 : 0;
    Need(again == 0, "the same facts looked at 60 times a second for an hour: published no more (" +
                         std::to_string(again) + ")");

    // another audio track
    const S::Facts g = Playing(1, f.picture, "bitstream 8 192000 3|1");
    Need(Is(s.Update(300000, g), S::State::CHANGING, false, false), "the sound changes: changing, values kept");
    Need(Is(s.Update(301000, g), S::State::CHANGING, false, false), "1 s after: not yet");
    Need(Is(s.Update(301500, g), S::State::READY, true, false), "settled: published again, ready");
    Need(Is(s.Update(302000, g), S::State::READY, false, false), "and once");
    // another mode
    const S::Facts h = Playing(1, "Dolby Vision, FEL|hdr10|", g.sound);
    Need(Is(s.Update(400000, h), S::State::CHANGING, false, false), "the picture sent changes: changing");
    Need(Is(s.Update(401500, h), S::State::READY, true, false), "settled: published");

    // the video ends
    Need(Is(s.Update(500000, S::Facts{}), S::State::NONE, false, true), "the video ends: its values emptied");
    Need(Is(s.Update(500500, S::Facts{}), S::State::NONE, false, false), "emptied once");
    Need(s.GetState() == S::State::NONE, "no video: none");
  }

  // ---- a change while it settles starts the wait again; facts that never settle are published as they are
  {
    S::CSummary s;
    S::Facts f = Playing(7, "SDR|sdr|", "none|-1");
    s.Update(0, f);
    f.sound = "pcm 2 48000|0";
    Need(Is(s.Update(1000, f), S::State::STARTING, false, false), "the sink opens while it starts: still starting");
    Need(Is(s.Update(1500, f), S::State::STARTING, false, false), "1500 ms from the start, 500 from the change: not yet");
    Need(Is(s.Update(2500, f), S::State::READY, true, false), "1500 ms from the change: published");

    S::CSummary n;
    n.Update(0, Playing(8, "p0", "s"));
    bool early = false;
    for (uint32_t t = 500; t < 8000; t += 500)
      early = early || n.Update(t, Playing(8, "p" + std::to_string(t), "s")).publish;
    Need(!early, "facts that change every 500 ms: not published before 8 s");
    Need(Is(n.Update(8000, Playing(8, "p8000", "s")), S::State::READY, true, false),
         "8 s after the start: published as they are");
    // after it was ready, facts that keep changing: again after 8 s from the first change
    for (uint32_t t = 10000; t < 18000; t += 500)
      early = early || n.Update(t, Playing(8, "q" + std::to_string(t), "s")).publish;
    Need(!early && Is(n.Update(18000, Playing(8, "q18000", "s")), S::State::READY, true, false),
         "a change that never settles: published 8 s after it began, not before");
  }

  // ---- another video: the next one of a playlist (the player plays on), and one while the first starts
  {
    S::CSummary s;
    const S::Facts a = Playing(3, "HDR10|hdr10|pq|", "bitstream 8 192000 3|0");
    s.Update(0, a);
    s.Update(1500, a);
    const S::Facts b = Playing(4, a.picture, a.sound);
    Need(Is(s.Update(2000, b), S::State::STARTING, false, true),
         "the next video, with the same facts: the values of the one before emptied, starting");
    Need(Is(s.Update(3500, b), S::State::READY, true, false), "its own published once settled");
    Need(Is(s.Update(4000, Playing(5, "x", "y")), S::State::STARTING, false, true), "another again: emptied");
    Need(Is(s.Update(4500, Playing(6, "x", "y")), S::State::STARTING, false, true),
         "another while it starts: emptied too (whatever was there is not this one's)");
    Need(Is(s.Update(6000, Playing(6, "x", "y")), S::State::READY, true, false), "and published once settled");
  }

  // ---- a clock that wraps
  {
    S::CSummary s;
    const S::Facts f = Playing(9, "p", "s");
    const uint32_t start = 0xFFFFFFFFu - 600;
    s.Update(start, f);
    Need(Is(s.Update(start + 1000, f), S::State::STARTING, false, false), "across the wrap, 1000 ms: not yet");
    Need(Is(s.Update(start + 1500, f), S::State::READY, true, false), "across the wrap, 1500 ms: published");
  }

  // ---- what one look costs (it runs twice a second, with what is published of Dolby Vision)
  {
    S::CSummary s;
    const std::string picture = S::Join(std::string("Dolby Vision, FEL"), std::string("dolbyvision"),
                                        std::string("pq"), std::string("native"),
                                        std::string("3840x2160 297000 5500x2250 5"), std::string("0"));
    const std::string sound = S::Join(std::string("8 8 192000 5"), std::string("1"));
    const int n = 1000000;
    int published = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i)
      published += s.Update(static_cast<uint32_t>(i) * 500u, Playing(2, picture, sound)).publish ? 1 : 0;
    const double ns =
        std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / n;
    std::printf("SUMMARY-COST %.0f ns per look, with the facts made (%d published in %d looks)\n", ns, published, n);
    Need(published == 1, "a million looks at the same facts: published once");
  }

  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
