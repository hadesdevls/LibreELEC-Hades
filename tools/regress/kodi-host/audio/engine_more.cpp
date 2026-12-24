// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// More of the engine's tables, GUI sounds and streams, before and after the changes
#include "engine.h"

#include <mutex>
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESound.h"

#include <cstdio>
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}
using More = EngineTest;

static void Print(IAESound* sound)
{
  auto* made = static_cast<ActiveAE::CActiveAESound*>(sound);
  printf("  sound: %s\n", !made                    ? "not made"
                          : !made->GetSound(true) ? "empty"
                                                  : (std::to_string(made->GetSound(true)->nb_samples) + " samples, " +
                                                     std::to_string(made->GetSound(true)->planes) + " planes")
                                                        .c_str());
}

namespace
{
std::vector<uint8_t> Ac3(uint64_t mask, int count, std::vector<std::vector<uint8_t>>* packets = nullptr)
{
  std::vector<uint8_t> out;
  AVCodecContext* c = avcodec_alloc_context3(avcodec_find_encoder(AV_CODEC_ID_AC3));
  c->sample_rate = 48000;
  c->sample_fmt = AV_SAMPLE_FMT_FLTP;
  c->bit_rate = 640000;
  c->time_base = {1, 48000};
  av_channel_layout_from_mask(&c->ch_layout, mask);
  EXPECT_GE(avcodec_open2(c, c->codec, nullptr), 0);
  AVFrame* f = av_frame_alloc();
  AVPacket* p = av_packet_alloc();
  for (int n = 0; n < count; ++n)
  {
    f->nb_samples = c->frame_size;
    f->format = c->sample_fmt;
    av_channel_layout_copy(&f->ch_layout, &c->ch_layout);
    av_frame_get_buffer(f, 0);
    for (int ch = 0; ch < c->ch_layout.nb_channels; ++ch)
      for (int s = 0; s < f->nb_samples; ++s)
        reinterpret_cast<float*>(f->extended_data[ch])[s] = 0.3f * std::sin((n * 1536 + s) * 0.02f);
    f->pts = n * 1536;
    avcodec_send_frame(c, f);
    av_frame_unref(f);
    while (avcodec_receive_packet(c, p) == 0)
    {
      out.insert(out.end(), p->data, p->data + p->size);
      if (packets)
        packets->emplace_back(p->data, p->data + p->size);
      av_packet_unref(p);
    }
  }
  av_frame_free(&f);
  av_packet_free(&p);
  avcodec_free_context(&c);
  return out;
}
} // namespace

namespace
{
std::string Mux(const std::vector<std::vector<uint8_t>>& packets, int channels, const std::string& name)
{
  const std::string path = TestFile(name);
  AVFormatContext* out = nullptr;
  avformat_alloc_output_context2(&out, nullptr, "matroska", path.c_str());
  AVStream* st = avformat_new_stream(out, nullptr);
  st->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
  st->codecpar->codec_id = AV_CODEC_ID_AC3;
  st->codecpar->sample_rate = 48000;
  av_channel_layout_default(&st->codecpar->ch_layout, channels);
  st->time_base = {1, 1000};
  avio_open(&out->pb, path.c_str(), AVIO_FLAG_WRITE);
  EXPECT_GE(avformat_write_header(out, nullptr), 0);
  AVPacket* p = av_packet_alloc();
  for (size_t i = 0; i < packets.size(); ++i)
  {
    av_new_packet(p, packets[i].size());
    memcpy(p->data, packets[i].data(), packets[i].size());
    p->pts = p->dts = i * 32;
    p->duration = 32;
    av_write_frame(out, p);
    av_packet_unref(p);
  }
  av_write_trailer(out);
  avio_closep(&out->pb);
  avformat_free_context(out);
  av_packet_free(&p);
  return path;
}
} // namespace

// a GUI sound whose frames have fewer channels from the second on
TEST_F(More, SoundWhoseFramesChange)
{
  std::vector<std::vector<uint8_t>> six, two;
  Ac3(AV_CH_LAYOUT_5POINT1, 4, &six);
  Ac3(AV_CH_LAYOUT_STEREO, 60, &two);
  six.resize(1);
  six.insert(six.end(), two.begin(), two.end());
  auto sound = m_ae->MakeSound(Mux(six, 6, "changes.mka"));
  Print(sound.get());
  if (sound)
    sound->Play();
  std::this_thread::sleep_for(300ms);
}

// and one that the file says has more channels than its frames
TEST_F(More, SoundWithFewerChannelsThanItsFileSays)
{
  std::vector<std::vector<uint8_t>> two;
  Ac3(AV_CH_LAYOUT_STEREO, 60, &two);
  auto sound = m_ae->MakeSound(Mux(two, 6, "fewer.mka"));
  Print(sound.get());
  if (sound)
    sound->Play();
  std::this_thread::sleep_for(300ms);
}

// a GUI sound of a file of which no length is known
TEST_F(More, SoundOfAFileWithoutALength)
{
  std::vector<std::vector<uint8_t>> two;
  Ac3(AV_CH_LAYOUT_STEREO, 10, &two);
  const std::string path = Mux(two, 2, "nolength.mka");
  for (int i = 0; i < 4; ++i)
  {
    for (int k = 0; k < 8; ++k) // (dirties the memory that the planes are made in)
      delete[] new uint64_t[2]{0x4141414141414141, 0x4141414141414141};
    auto sound = m_ae->MakeSound(path);
    Print(sound.get());
    if (sound)
      sound->Play();
    std::this_thread::sleep_for(100ms);
  }
}

// and samples that come for a sound that was not set up
TEST_F(More, SoundThatWasNotSetUp)
{
  ActiveAE::CActiveAESound sound("x", m_ae.get());
  float samples[64]{};
  uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(samples)};
  EXPECT_FALSE(sound.StoreSound(true, planes, 8, 64));
}

// A passthrough stream: every packet that goes out, with a pause and a resume in the middle. It prints which ones do.
TEST_F(More, PassthroughPausedAndResumed)
{
  std::vector<std::vector<uint8_t>> packets;
  Ac3(AV_CH_LAYOUT_5POINT1, 130, &packets);
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  f.m_channelLayout += AE_CH_RAW;
  f.m_channelLayout += AE_CH_RAW;
  f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_AC3;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = 2;
  f.m_streamInfo.m_repeat = 1;
  FakeClock clock;
  clock.Set(1000, false);
  m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, &clock);
  ASSERT_TRUE(m_stream);

  std::atomic<bool> stop{false};
  // The player calls its stream only under CAudioSinkAE::m_critSection (AddPackets(), Pause(),
  // Resume(), Flush()); the test does the same, or TSan reports the two threads that the player never has
  std::mutex player;
  std::thread feeder(
      [&]()
      {
        for (size_t i = 0; i < packets.size() && !stop; ++i)
        {
          const uint8_t* planes[1] = {packets[i].data()};
          IAEStream::ExtData ext;
          ext.pts = 1200 + i * 32.0;
          unsigned done = 0;
          while (done < packets[i].size() && !stop)
          {
            std::unique_lock l(player);
            done += m_stream->AddData(planes, done, packets[i].size() - done, &ext);
            l.unlock();
            std::this_thread::sleep_for(1ms); // as CAudioSinkAE::AddPackets()
          }
        }
      });
  std::this_thread::sleep_for(400ms);
  auto asPlayer = [&](auto what)
  {
    std::lock_guard l(player);
    what();
  };
  // (the clock with its order, once the stream is free: a feeder that waits for room holds it for 200 ms at a time, and
  // may take it again first. With the clock running for the 349 ms of that, 4 packets that the picture was past were left
  // out at the resume, as they must be)
  asPlayer([&] { clock.Run(true), m_stream->Resume(); });
  std::this_thread::sleep_for(1500ms);
  asPlayer([&] { clock.Run(false), m_stream->Pause(); });
  std::this_thread::sleep_for(700ms);
  asPlayer([&] { clock.Run(true), m_stream->Resume(); });
  std::this_thread::sleep_for(1300ms);
  stop = true;
  asPlayer([&] { m_stream->Flush(); });
  feeder.join();

  // which packets went out, whole and in order
  std::vector<uint8_t> all;
  for (const Piece& p : Device::Get().Pieces())
    all.insert(all.end(), p.data.begin(), p.data.end());
  std::vector<int> out;
  for (size_t at = 0; at + 8 < all.size(); at += 4)
  {
    if (!(all[at] == 0x72 && all[at + 1] == 0xF8 && all[at + 2] == 0x1F && all[at + 3] == 0x4E && all[at + 4] == 1))
      continue;
    for (size_t i = 0; i < packets.size(); ++i)
    {
      std::vector<uint8_t> swapped = packets[i];
      for (size_t k = 0; k + 1 < swapped.size(); k += 2)
        std::swap(swapped[k], swapped[k + 1]);
      if (at + 8 + swapped.size() <= all.size() && !memcmp(&all[at + 8], swapped.data(), swapped.size()))
      {
        out.push_back(i);
        break;
      }
    }
  }
  ASSERT_GT(out.size(), 40u);
  size_t gaps = 0;
  for (size_t i = 1; i < out.size(); ++i)
    gaps += out[i] != out[i - 1] + 1;
  printf("  %zu packets went out, from %d to %d, %zu gaps; held: %zu, resumed where it stopped: %zu\n", out.size(),
         out.front(), out.back(), gaps, Logged("are kept for the resume"), Logged("where it stopped"));
  EXPECT_EQ(0u, gaps);
}
