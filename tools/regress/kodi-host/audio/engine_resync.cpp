// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#include "cores/VideoPlayer/AudioResync.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

namespace
{
struct Player
{
  struct
  {
    double delay{400000};
    int flushes{0};
    double GetDelay() const { return delay; }
    void Flush()
    {
      ++flushes;
      delay = 40000; // only the device delay remains
    }
  } m_audioSink;
  bool m_hasAudioTimestamp{true};
  double m_audioClock{10400000};

  void Resync(DVDAudioFrame& audioframe, double pts)
  {
    m_audioClock = KODI::VIDEOPLAYER::AUDIO::ResyncClock(
        audioframe, pts, m_audioClock, m_hasAudioTimestamp, m_audioSink);
  }
};

DVDAudioFrame Pending(std::vector<uint8_t>& bytes, unsigned int planes, unsigned int count)
{
  DVDAudioFrame f{};
  f.planes = planes;
  f.framesize = 4;
  bytes.resize(count * f.framesize);
  for (unsigned int i = 0; i < planes; ++i)
    f.data[i] = bytes.data() + i * bytes.size() / planes;
  f.format.m_sampleRate = 48000;
  f.nb_frames = count;
  f.framesOut = 19200;
  f.hasTimestamp = true;
  f.pts = 10000000;
  f.duration = static_cast<double>(count) * DVD_TIME_BASE / 48000;
  return f;
}

TEST(AudioResync, PackedAndPlanar)
{
  for (unsigned int planes : {1u, 2u})
  {
    std::vector<uint8_t> bytes;
    auto frame = Pending(bytes, planes, 65535);
    const auto original = frame;
    Player player;
    for (unsigned int first : {26400u, 55200u})
    {
      const double pts = original.pts + static_cast<double>(first) * DVD_TIME_BASE / 48000;
      player.Resync(frame, pts);
      ASSERT_EQ(frame.framesOut, 0u); // the next AddPackets must send a timestamp
      ASSERT_EQ(frame.nb_frames, original.nb_frames - first);
      for (unsigned int i = 0; i < planes; ++i)
        EXPECT_EQ(frame.data[i], original.data[i] + first * 4 / planes);
      EXPECT_DOUBLE_EQ(frame.pts, pts);
      EXPECT_DOUBLE_EQ(player.m_audioClock, pts);
      EXPECT_DOUBLE_EQ(frame.pts + frame.duration, original.pts + original.duration);
      frame.framesOut = 1200;
      player.m_audioClock += 25000;
      player.m_audioSink.delay = 25000;
    }
    EXPECT_EQ(player.m_audioSink.flushes, 2);
  }
}

TEST(AudioResync, ClockAndBoundaries)
{
  std::vector<uint8_t> bytes;
  const auto original = Pending(bytes, 1, 24048);
  // At 48 kHz the last sample ends at 10.501 s. Keep it even for one microsecond.
  struct Case
  {
    int target;
    unsigned int count;
  };
  for (const auto [target, count] : {Case{10499999, 24048}, Case{10500000, 24048},
                                     Case{10500001, 48}, Case{10500999, 1}, Case{10501000, 0}})
  {
    Player player;
    auto frame = original;
    player.Resync(frame, target);
    EXPECT_EQ(player.m_audioSink.flushes, target > 10500000 ? 1 : 0);
    EXPECT_EQ(frame.framesOut, target > 10500000 ? 0u : 19200u);
    EXPECT_EQ(frame.nb_frames, count);
    if (target == 10501000)
      EXPECT_DOUBLE_EQ(player.m_audioClock, 10541000); // next untimed frame
  }
  // A larger device delay can trigger the flush before the next unsent sample.
  {
    Player player;
    auto frame = original;
    player.m_audioSink.delay = 600000;
    player.Resync(frame, 10350000);
    EXPECT_EQ(frame.data[0], original.data[0] + 19200 * 4);
    EXPECT_EQ(frame.nb_frames, 4848u);
    EXPECT_EQ(frame.framesOut, 0u);
    EXPECT_DOUBLE_EQ(frame.pts, 10400000);
  }
  enum class Keep
  {
    RAW,
    NO_TIMESTAMP,
    AFTER_RESET
  };
  for (const auto reason : {Keep::RAW, Keep::NO_TIMESTAMP, Keep::AFTER_RESET})
  {
    Player player;
    auto frame = original;
    frame.passthrough = reason == Keep::RAW;
    frame.hasTimestamp = reason != Keep::NO_TIMESTAMP;
    player.m_hasAudioTimestamp = reason != Keep::AFTER_RESET;
    frame.framesOut = 0;
    player.Resync(frame, 10900000);
    EXPECT_EQ(player.m_audioSink.flushes, 1);
    EXPECT_EQ(frame.nb_frames, original.nb_frames);
    EXPECT_EQ(frame.framesOut, 0u);
    EXPECT_EQ(frame.data[0], original.data[0]);
    EXPECT_EQ(frame.pts, original.pts);
  }
}
} // namespace
