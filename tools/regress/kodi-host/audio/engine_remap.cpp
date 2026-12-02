// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// A stream whose channels are not in the order of FFmpeg is put in that order before the engine has it
// (CActiveAEStream::RemapBuffer()). Every frame that the player gives has to go out once, with each channel where
// it belongs: the first buffer of the stream, the full ones and a last one that is only part full (Drain()).
#include "engine.h"
using Remap = EngineTest;

namespace
{
struct Out
{
  size_t sounding = 0; // frames with sound
  size_t wrong = 0; // of those, frames whose left is not 0.25 and right 0.75
};

Out Count()
{
  Out o;
  Device& d = Device::Get();
  int left = -1, right = -1;
  {
    std::lock_guard<std::mutex> l(d.lock);
    for (unsigned i = 0; i < d.format.m_channelLayout.Count(); ++i)
    {
      if (d.format.m_channelLayout[i] == AE_CH_FL)
        left = i;
      if (d.format.m_channelLayout[i] == AE_CH_FR)
        right = i;
    }
  }
  if (left < 0 || right < 0)
    return o;
  for (const Piece& p : d.Pieces())
  {
    if (p.raw || p.frameSize < 8)
      continue;
    for (size_t at = 0; at + p.frameSize <= p.data.size(); at += p.frameSize)
    {
      float l, r;
      memcpy(&l, &p.data[at + 4 * left], 4);
      memcpy(&r, &p.data[at + 4 * right], 4);
      if (std::fabs(l) > 0.01f || std::fabs(r) > 0.01f)
      {
        ++o.sounding;
        if (std::fabs(l - 0.25f) > 0.01f || std::fabs(r - 0.75f) > 0.01f)
          ++o.wrong;
      }
    }
  }
  return o;
}

// frames of 0.75 on the right and 0.25 on the left, right first or left first, given to the stream and drained
void Play(IAE::StreamPtr& stream, std::unique_ptr<ActiveAE::CActiveAE>& ae, bool rightFirst, unsigned total)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_sampleRate = 48000;
  f.m_channelLayout.Reset();
  f.m_channelLayout += rightFirst ? AE_CH_FR : AE_CH_FL;
  f.m_channelLayout += rightFirst ? AE_CH_FL : AE_CH_FR;
  stream = ae->MakeStream(f, 0, nullptr);
  ASSERT_TRUE(stream);
  std::vector<float> data(total * 2);
  for (unsigned i = 0; i < total; ++i)
  {
    data[2 * i] = rightFirst ? 0.75f : 0.25f;
    data[2 * i + 1] = rightFirst ? 0.25f : 0.75f;
  }
  const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
  unsigned done = 0;
  const double end = NowMs() + 8000;
  while (done < total && NowMs() < end)
    done += stream->AddData(planes, done, std::min(480u, total - done), nullptr);
  ASSERT_EQ(done, total);
  stream->Drain(true);
  std::this_thread::sleep_for(1000ms);
}
} // namespace

// the channels in the order of FFmpeg: no remapping, the reference for the test below
TEST_F(Remap, InOrderEveryFrameGoesOut)
{
  const unsigned total = 48 * 300 + 100;
  Play(m_stream, m_ae, false, total);
  const Out o = Count();
  printf("REMAP in order: fed %u, out %zu, with a channel out of place %zu\n", total, o.sounding, o.wrong);
  EXPECT_EQ(o.sounding, total);
  EXPECT_EQ(o.wrong, 0u);
}

// right before left: remapped
TEST_F(Remap, RemappedEveryFrameGoesOut)
{
  const unsigned total = 48 * 300 + 100;
  Play(m_stream, m_ae, true, total);
  const Out o = Count();
  printf("REMAP remapped: fed %u, out %zu, with a channel out of place %zu, remapper %zu\n", total, o.sounding,
         o.wrong, Logged("initialize remapper"));
  EXPECT_EQ(Logged("initialize remapper"), 1u);
  EXPECT_EQ(o.sounding, total);
  EXPECT_EQ(o.wrong, 0u);
}
