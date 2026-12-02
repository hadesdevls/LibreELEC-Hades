// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The start of a passthrough stream: when each packet really plays on the simulated device against the clock, and
// what the engine says of it
#include "engine.h"
using Start = EngineTest;

namespace
{
AEAudioFormat Raw(CAEStreamInfo::DataType type, int channels)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  for (int i = 0; i < channels; ++i)
    f.m_channelLayout += AE_CH_RAW;
  f.m_streamInfo.m_type = type;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = channels;
  f.m_streamInfo.m_repeat = 1;
  return f;
}

// the number of a packet, in words that read the same either way round
void Mark(std::vector<uint8_t>& packet, int number)
{
  packet[4] = packet[5] = number & 0xff;
  packet[6] = packet[7] = (number >> 8) & 0xff;
}

// the number of the packet in an IEC 61937 burst that is not a pause, or -1
int Number(const Piece& p)
{
  for (size_t i = 0; i + 16 <= p.data.size(); i += 2)
    if (p.data[i] == 0x72 && p.data[i + 1] == 0xF8 && p.data[i + 2] == 0x1F && p.data[i + 3] == 0x4E)
    {
      if ((p.data[i + 4] & 0x1F) == 3)
        return -1;
      return p.data[i + 8 + 4] | p.data[i + 8 + 6] << 8;
    }
  return -1;
}
} // namespace

class MarkedFeeder
{
public:
  MarkedFeeder(IAEStream* stream, std::mutex& mutex, size_t size, double ms, double pts)
  {
    m_thread = std::thread(
        [=, this, &mutex]()
        {
          std::vector<uint8_t> packet(size, 0x55);
          for (int i = 0; !m_stop; ++i)
          {
            Mark(packet, i);
            const uint8_t* planes[1] = {packet.data()};
            IAEStream::ExtData ext;
            ext.pts = pts + i * ms;
            unsigned done = 0;
            while (done < size && !m_stop)
            {
              std::unique_lock lock(mutex);
              done += stream->AddData(planes, done, size - done, &ext);
              lock.unlock();
              if (done < size)
                std::this_thread::sleep_for(1ms);
            }
          }
        });
  }
  ~MarkedFeeder()
  {
    m_stop = true;
    m_thread.join();
  }

private:
  std::atomic<bool> m_stop{false};
  std::thread m_thread;
};

// AC-3 from a paused start: the packets that play, and how far each is from the clock when it plays
TEST_F(Start, WhereEachPacketPlays)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const int period = getenv("PERIOD") ? atoi(getenv("PERIOD")) : 50;
  {
    Device::Get().periodMs = period;
    Device::Get().Clear();
    AEAudioFormat f = Raw(CAEStreamInfo::STREAM_TYPE_AC3, 2);
    FakeClock clock;
    clock.Set(1000, false);
    std::mutex mutex;
    m_stream = m_ae->MakeStream(f, AESTREAM_PAUSED, &clock);
    ASSERT_TRUE(m_stream);
    double said = 0;
    {
      MarkedFeeder feeder(m_stream.get(), mutex, 2560, 32, 1200);
      std::this_thread::sleep_for(500ms);
      clock.Run(true);
      m_stream->Resume();
      ASSERT_TRUE(WaitFor([&] { return m_stream->GetSyncInfo().state == CAESyncInfo::SYNC_INSYNC; }, 4000));
      std::this_thread::sleep_for(2500ms);
      said = m_stream->GetSyncInfo().error;
      printf("  (measured)\n");
    }
    printf("  (fed)\n");
    m_stream->Flush();
    m_stream.reset();
    printf("  (freed)\n");
    int first = -1, count = 0;
    double firstError = 0, last = 0, low = 1e9, high = -1e9;
    for (const Piece& p : Device::Get().Pieces())
    {
      const int n = Number(p);
      if (n < 0)
        continue;
      const double error = 1200 + n * 32 - clock.At(p.playsAt); // positive: the sound ahead
      if (first < 0)
      {
        first = n;
        firstError = error;
      }
      ++count;
      last = error;
      if (count > 5)
      {
        low = std::min(low, error);
        high = std::max(high, error);
      }
    }
    printf("  period %d ms: the first packet that plays is %d, %+.1f ms; after it %+.1f to %+.1f ms, the last "
           "%+.1f ms; the engine says %+.1f ms\n",
           period, first, firstError, low, high, last, said);
  }
}
