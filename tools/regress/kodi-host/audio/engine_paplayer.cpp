// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The music player of the tree (PAPlayer.cpp) on the real engine and its simulated device (engine.h). Its decoder
// is the test's: the methods of CAudioDecoder, of the tree's header, give numbered frames at once. The services that
// it asks for and that are not under test are in pstubs/ (run-kodi-host.sh, audio-paplayer).
#include "engine.h"
#include "engine_source.h"

#include "FileItem.h"
#include "ServiceBroker.h"
#include "cores/DataCacheCore.h"
#include "cores/paplayer/AudioDecoder.h"
#include "cores/paplayer/ICodec.h"
#include "cores/paplayer/PAPlayer.h"
#include "jobs/JobManager.h"
#include "messaging/ApplicationMessenger.h"

#include <algorithm>

extern IAE* g_testActiveAE;

namespace
{
// every frame carries its number, as those of engine_pause_pcm.cpp, so that it says it at any volume: left / right =
// 2 (n + 1) / SCALE
constexpr double SCALE = 524288.0;
constexpr unsigned int RATE = 48000;
constexpr double FADE_MS = 80; // PAPlayer's FAST_XFADE_TIME

// where the decoder is
class TestCodec : public ICodec
{
public:
  bool Init(const CFileItem&, unsigned int) override { return true; }
  bool Seek(int64_t ms) override
  {
    next = ms * RATE / 1000;
    return true;
  }
  int ReadPCM(uint8_t*, size_t, size_t* actualsize) override
  {
    *actualsize = 0;
    return READ_SUCCESS;
  }
  bool CanInit() override { return true; }
  long next = 0;
};

// The player's thread held at the end of a turn of its loop (GetTimeInternal(): the data cache's play times), from
// when the test asks for it until a pause sets the player's speed (SetSpeed(): the data cache's speed is set right
// after the player's), as a thread that comes late on a loaded host
struct Hold
{
  std::mutex lock;
  std::condition_variable wake;
  bool asked = false;
  bool held = false;
} g_hold;

// the engine of the test, through which the player makes its stream: the last one made is kept
class RecordingAE : public IAE
{
public:
  explicit RecordingAE(IAE& ae) : m_ae(ae) {}
  void Start() override {}
  bool Suspend() override { return m_ae.Suspend(); }
  bool Resume() override { return m_ae.Resume(); }
  bool IsSuspended() override { return m_ae.IsSuspended(); }
  float GetVolume() override { return m_ae.GetVolume(); }
  void SetVolume(const float volume) override { m_ae.SetVolume(volume); }
  void SetMute(const bool enabled) override { m_ae.SetMute(enabled); }
  bool IsMuted() override { return m_ae.IsMuted(); }
  StreamPtr MakeStream(AEAudioFormat& format, unsigned int options, IAEClockCallback* clock) override
  {
    StreamPtr s = m_ae.MakeStream(format, options, clock);
    made = s.get();
    return s;
  }
  SoundPtr MakeSound(const std::string& file) override { return m_ae.MakeSound(file); }
  void EnumerateOutputDevices(AEDeviceList& devices, bool passthrough) override
  {
    m_ae.EnumerateOutputDevices(devices, passthrough);
  }
  void KeepConfiguration(unsigned int millis) override { m_ae.KeepConfiguration(millis); }
  std::atomic<IAEStream*> made{nullptr};

private:
  // (its streams and sounds are the engine's, freed through it)
  bool FreeStream(IAEStream*, bool) override { return false; }
  void FreeSound(IAESound*) override {}
  IAE& m_ae;
};

class Callback : public IPlayerCallback
{
public:
  void OnPlayBackEnded() override {}
  void OnPlayBackStarted(const CFileItem&) override {}
  void OnPlayBackStopped() override {}
  void OnPlayBackError() override {}
  void OnQueueNextItem() override {}
};

// a frame of the stream that the device played at any volume over 1/5000: when, which, how loud (as
// engine_pause_pcm.cpp)
struct MusicFrame
{
  double at;
  double n;
  double volume;
};
std::vector<MusicFrame> MusicPlayed(std::vector<Piece> pieces, unsigned int& outRate)
{
  std::sort(pieces.begin(), pieces.end(), [](const Piece& a, const Piece& b) { return a.playsAt < b.playsAt; });
  std::vector<MusicFrame> h;
  for (const Piece& p : pieces)
  {
    if (p.raw || p.frameSize < 8)
      continue;
    outRate = p.rate;
    const size_t frames = p.data.size() / p.frameSize;
    for (size_t j = 0; j < frames; ++j)
    {
      float l, r;
      memcpy(&l, &p.data[j * p.frameSize], 4);
      memcpy(&r, &p.data[j * p.frameSize + 4], 4);
      if (r > 0.0001f)
        h.push_back({p.playsAt + j * 1000.0 / p.rate, l / r * SCALE / 2 - 1, r / 0.5});
    }
  }
  return h;
}
} // namespace

std::shared_ptr<CJobManager> CServiceBroker::GetJobManager()
{
  static auto jobs = std::make_shared<CJobManager>();
  return jobs;
}
std::shared_ptr<KODI::MESSAGING::CApplicationMessenger> CServiceBroker::GetAppMessenger()
{
  static auto messenger = std::make_shared<KODI::MESSAGING::CApplicationMessenger>();
  return messenger;
}
CDataCacheCore& CDataCacheCore::GetInstance()
{
  return CServiceBroker::GetDataCacheCore();
}
void CDataCacheCore::SetPlayTimes(time_t, int64_t, int64_t, int64_t)
{
  std::unique_lock<std::mutex> l(g_hold.lock);
  if (!g_hold.asked)
    return;
  g_hold.held = true;
  g_hold.wake.notify_all();
  g_hold.wake.wait(l, [] { return !g_hold.asked; });
  g_hold.held = false;
}
void CDataCacheCore::SetSpeed(float, float speed)
{
  if (speed != 0)
    return;
  std::lock_guard<std::mutex> l(g_hold.lock);
  g_hold.asked = false;
  g_hold.wake.notify_all();
}

// the decoder: float stereo at 48 kHz, ten minutes, as many frames as asked for at once
CAudioDecoder::CAudioDecoder()
  : m_rawBuffer(nullptr),
    m_rawBufferSize(0),
    m_eof(false),
    m_status(STATUS_NO_FILE),
    m_canPlay(false),
    m_startThresholdBytes(0),
    m_codec(nullptr)
{
}
CAudioDecoder::~CAudioDecoder()
{
  Destroy();
}
bool CAudioDecoder::Create(const CFileItem& item, int64_t seekOffset, int, const std::atomic<bool>*)
{
  auto* codec = new TestCodec;
  codec->m_format.m_dataFormat = AE_FMT_FLOAT;
  codec->m_format.m_sampleRate = RATE;
  if (item.GetPath() == "high-dsd.test" || item.GetPath() == "high-pcm.test")
  {
    codec->m_format.m_sampleRate = 352800;
    const auto id = item.GetPath() == "high-dsd.test" ? AV_CODEC_ID_DSD_LSBF : AV_CODEC_ID_PCM_F32LE;
    codec->m_format.m_streamInfo.m_pcmSource = PcmSourceForRate(id, 352800);
  }
  codec->m_format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  codec->m_bitsPerSample = 32;
  codec->m_TotalTime = 600000;
  codec->Seek(seekOffset);
  m_codec = codec;
  m_status = STATUS_QUEUED;
  return true;
}
void CAudioDecoder::Destroy()
{
  delete m_codec;
  m_codec = nullptr;
  m_status = STATUS_NO_FILE;
}
int CAudioDecoder::ReadSamples(int)
{
  if (!m_codec)
    return RET_SLEEP;
  if (m_status == STATUS_QUEUED && m_canPlay)
    m_status = STATUS_PLAYING;
  return RET_SUCCESS;
}
bool CAudioDecoder::CanSeek()
{
  return true;
}
int64_t CAudioDecoder::Seek(int64_t time)
{
  if (m_codec)
    m_codec->Seek(time);
  return time;
}
int64_t CAudioDecoder::TotalTime()
{
  return m_codec ? m_codec->m_TotalTime : 0;
}
void CAudioDecoder::SetTotalTime(int64_t)
{
}
AEAudioFormat CAudioDecoder::GetFormat()
{
  return m_codec ? m_codec->m_format : AEAudioFormat();
}
unsigned int CAudioDecoder::GetChannels()
{
  return 2;
}
unsigned int CAudioDecoder::GetDataSize(bool)
{
  return m_codec ? OUTPUT_SAMPLES : 0;
}
void* CAudioDecoder::GetData(unsigned int samples)
{
  if (!m_codec || samples > OUTPUT_SAMPLES)
    return nullptr;
  auto* codec = static_cast<TestCodec*>(m_codec);
  for (unsigned int i = 0; i + 1 < samples; i += 2, ++codec->next)
  {
    m_outputBuffer[i] = static_cast<float>((codec->next + 1) / SCALE);
    m_outputBuffer[i + 1] = 0.5f;
  }
  return m_outputBuffer;
}
uint8_t* CAudioDecoder::GetRawData(int& size)
{
  size = 0;
  return nullptr;
}
float CAudioDecoder::GetReplayGain(float& peakVal)
{
  peakVal = 1.0f;
  return 1.0f;
}
int CAudioDecoder::GetStreamCount() const
{
  return 1;
}
int CAudioDecoder::GetStreamIndex() const
{
  return 0;
}
bool CAudioDecoder::IsUsable() const
{
  return m_codec != nullptr;
}
bool CAudioDecoder::SetStream(int)
{
  return false;
}
void CAudioDecoder::GetStreamInfo(int, AudioStreamInfo& info) const
{
  info.valid = false;
}

struct MusicPlayerTest : EngineTest
{
  void SetUp() override
  {
    // (an output kept alive, as the pause tests of PCM)
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 1);
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      TestLog().clear();
    }
    EngineTest::SetUp();
    m_recording = std::make_unique<RecordingAE>(*m_ae);
    g_testActiveAE = m_recording.get();
  }
  void TearDown() override
  {
    g_testActiveAE = nullptr;
    m_recording.reset();
    EngineTest::TearDown();
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(CSettings::SETTING_AUDIOOUTPUT_STREAMSILENCE, 0);
  }
  std::unique_ptr<RecordingAE> m_recording;
};

using HighRateMusic = SourceOutput<MusicPlayerTest>;

TEST_F(HighRateMusic, MusicUsesTheDecoderSource)
{
  Callback callback;
  PAPlayer player(callback);
  ASSERT_TRUE(player.OpenFile(CFileItem("high-dsd.test"), CPlayerOptions{}));
  RequireSound(176400);
  player.CloseFile();
}

TEST_F(HighRateMusic, SamePcmRateFromANativeTrack)
{
  Callback callback;
  PAPlayer player(callback);
  ASSERT_TRUE(player.OpenFile(CFileItem("high-pcm.test"), CPlayerOptions{}));
  RequireSound(192000);
  player.CloseFile();
}

// A pause of the music player while its stream holds less than the fade: from when the engine takes a period of it
// until the player's thread has caught up. The thread is held there, as on a loaded host, until the pause sets the
// player's speed. The player fades the stream out with what it feeds it meanwhile: the whole fade is heard, the
// pause is back in about the fade, the engine plays out what it mixed, and the resume goes on from what the stream
// has. It fed the stream nothing once the speed was 0: the fade went only as far as the sound did, the pause waited
// for the player's fail-safe of a second (the GUI's thread, which asks for it), and the engine flushed the stream, as
// it does with one still fading.
TEST_F(MusicPlayerTest, APauseWhileTheStreamHoldsLessThanTheFade)
{
  Callback callback;
  bool held = false, low = false;
  double heldMs = -1, tPause = 0, pauseTookMs = 0, tResume = 0;
  {
    PAPlayer player(callback);
    CFileItem item("music.test");
    CPlayerOptions options;
    ASSERT_TRUE(player.OpenFile(item, options));
    std::this_thread::sleep_for(1500ms);
    IAEStream* s = m_recording->made;
    ASSERT_TRUE(s) << "the player made no stream";
    {
      std::unique_lock<std::mutex> l(g_hold.lock);
      g_hold.asked = true;
      held = g_hold.wake.wait_for(l, 2s, [] { return g_hold.held; });
    }
    for (const double by = NowMs() + 2000; held && NowMs() < by; std::this_thread::sleep_for(100us))
    {
      heldMs = s->GetCacheTime() * 1000;
      if ((low = heldMs < FADE_MS - 10))
        break;
    }
    if (low)
    {
      tPause = NowMs();
      player.Pause();
      pauseTookMs = NowMs() - tPause;
      std::this_thread::sleep_for(1000ms);
      tResume = NowMs();
      player.Pause();
      std::this_thread::sleep_for(1000ms);
    }
    {
      // (the thread let go, also where no pause came)
      std::lock_guard<std::mutex> l(g_hold.lock);
      g_hold.asked = false;
      g_hold.wake.notify_all();
    }
    player.CloseFile();
  }
  ASSERT_TRUE(held) << "the player's thread came to no end of a turn of its loop in 2 s";
  ASSERT_TRUE(low) << "the stream held " << heldMs << " ms, never less than the fade by 10 ms, in 2 s";
  unsigned int outRate = RATE;
  const auto h = MusicPlayed(Device::Get().Pieces(), outRate);
  const MusicFrame* last = nullptr;
  const MusicFrame* first = nullptr;
  double fadeMs = 0;
  long twice = 0;
  double highest = -1;
  for (const MusicFrame& x : h)
  {
    if (x.n < highest - 0.5)
      ++twice;
    highest = std::max(highest, x.n);
    if (x.at < tResume)
    {
      last = &x;
      if (x.at >= tPause && x.volume > 0.05 && x.volume < 0.95)
        fadeMs += 1000.0 / outRate;
    }
    else if (!first)
      first = &x;
  }
  ASSERT_TRUE(last && first) << "no sound before or after the pause";
  const double lostMs = (first->n - last->n - 1) * 1000.0 / outRate;
  printf("PAPLAYER pause: the stream held %.2f ms of its sound at the pause, which took %.2f ms; the fade-out heard "
         "%.2f ms, the last frame before the resume %.2f ms after the pause; lost at the resume %.2f ms; played "
         "twice %ld; device flushes %d\n",
         heldMs, pauseTookMs, fadeMs, last->at - tPause, lostMs, twice, Device::Get().flushes);
  EXPECT_GE(fadeMs, 0.75 * FADE_MS);
  EXPECT_LT(pauseTookMs, 500.0) << "the pause waited for the player's fail-safe";
  EXPECT_LE(lostMs, Device::Get().periodMs + 5.0);
  EXPECT_EQ(twice, 0);
  EXPECT_EQ(Logged("faded itself out before its pause"), 1u);
}
