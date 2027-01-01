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
#include "video/Bookmark.h"

#include <algorithm>
#include <optional>
#include <utility>

extern IAE* g_testActiveAE;

namespace
{
// every frame carries its number, as those of engine_pause_pcm.cpp, so that it says it at any volume: left / right =
// 2 (n + 1) / SCALE, with reversed left polarity on the second disc.
constexpr double SCALE = 524288.0;
constexpr unsigned int RATE = 48000;
constexpr double FADE_MS = 80; // PAPlayer's FAST_XFADE_TIME

// The servers have the same share and file name. The decoder records its
// source once, at open, so a later playlist notification cannot change it.
constexpr char FIRST_DISC[] = "smb://one.invalid/music/album.flac";
constexpr char SECOND_DISC[] = "smb://two.invalid/music/album.flac";
std::atomic<unsigned int> g_discOpens{0};
std::atomic<unsigned int> g_switches{0};
std::atomic<bool> g_slowSource{false}; // a song with test_slow gives nothing yet
std::atomic<unsigned int> g_decodersClosed{0};

// A test may stop the job with its actual paused stream, before the decoder
// has filled it, or after AddData took the last frame of a short CUE track.
struct FillProbe
{
  explicit FillProbe(bool last) : afterLastPacket(last) {}
  bool afterLastPacket;
  std::atomic<bool> reached{false}, release{false}, expired{false};
  std::atomic<unsigned int> stalled{0}, delivered{0};
  IAEStream* stream{nullptr}; // touched only by the thread running the fill
  void Hold()
  {
    reached = true;
    const auto end = std::chrono::steady_clock::now() + 5s;
    while (!release && std::chrono::steady_clock::now() < end)
      std::this_thread::sleep_for(1ms);
    expired = !release;
  }
  bool Waiting()
  {
    if (stream->IsBuffering() && !stream->GetSpace())
    {
      ++stalled;
      return true;
    }
    stalled = 0;
    return false;
  }
};
thread_local FillProbe* filling = nullptr;

enum class Switch
{
  Normal,
  Lost,
  Restored,
  Selected
};

// where the decoder is
class TestCodec : public ICodec
{
public:
  bool Init(const CFileItem&, unsigned int) override { return true; }
  bool Seek(int64_t ms) override
  {
    next = ms * m_format.m_sampleRate / 1000;
    return true;
  }
  int ReadPCM(uint8_t*, size_t, size_t* actualsize) override
  {
    *actualsize = 0;
    return READ_SUCCESS;
  }
  bool CanInit() override { return true; }
  float packet[OUTPUT_SAMPLES]{};
  long next = 0;
  int polarity = 1;
  bool alternate{false};
  int stream{0};
  Switch change{Switch::Normal};
  long end{0}; // where the sound ends, short of the duration that the file tells
  bool slow{false};
  bool finalPacket{false};
  float gain{1.0f}; // its ReplayGain, and the peak of the song
  float peak{1.0f};
};

float NumberOr1(const CFileItem& item, const char* name)
{
  return item.HasProperty(name) ? static_cast<float>(item.GetProperty(name).asDouble()) : 1.0f;
}

// The player's thread held at the end of a turn of its loop (GetTimeInternal(): the data cache's play times), from
// when the test asks for it until a pause sets the player's speed (SetSpeed(): the data cache's speed is set right
// after the player's), as a thread that comes late on a loaded host
struct Hold
{
  std::mutex lock;
  std::condition_variable wake;
  bool asked = false;
  int nextTrack = 0; // ask for it this many turns after the clock goes back to the start of another track
  bool changed = false;
  bool held = false;
} g_hold;

std::atomic<int64_t> g_trackTime{-1};
std::atomic<float> g_trackSpeed{1.0f};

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
    if (!first)
      first = s.get();
    if (s && afterMake)
      afterMake(s.get());
    return s;
  }
  SoundPtr MakeSound(const std::string& file) override { return m_ae.MakeSound(file); }
  void EnumerateOutputDevices(AEDeviceList& devices, bool passthrough) override
  {
    m_ae.EnumerateOutputDevices(devices, passthrough);
  }
  void KeepConfiguration(unsigned int millis) override { m_ae.KeepConfiguration(millis); }
  std::function<void(IAEStream*)> afterMake;
  std::atomic<IAEStream*> made{nullptr};
  std::atomic<IAEStream*> first{nullptr};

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
void CDataCacheCore::SetPlayTimes(time_t, int64_t position, int64_t, int64_t)
{
  const int64_t before = g_trackTime.exchange(position);
  std::unique_lock<std::mutex> l(g_hold.lock);
  g_hold.changed = g_hold.nextTrack && (g_hold.changed || position < before - 1000);
  if (g_hold.changed && --g_hold.nextTrack == 0)
  {
    g_hold.changed = false;
    g_hold.asked = true;
  }
  if (!g_hold.asked)
    return;
  g_hold.held = true;
  g_hold.wake.notify_all();
  g_hold.wake.wait(l, [] { return !g_hold.asked; });
  g_hold.held = false;
}
void CDataCacheCore::SetSpeed(float, float speed)
{
  g_trackSpeed = speed;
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
  if (item.GetDynPath() == FIRST_DISC || item.GetDynPath() == SECOND_DISC)
    ++g_discOpens;
  if (item.HasProperty("test_fail_open"))
    return false;
  auto* codec = new TestCodec;
  codec->alternate = item.GetPath() == "alternate.test";
  if (item.HasProperty("test_switch"))
    codec->change = static_cast<Switch>(item.GetProperty("test_switch").asInteger());
  if (item.GetDynPath() == SECOND_DISC)
    codec->polarity = -1;
  codec->m_format.m_dataFormat = AE_FMT_FLOAT;
  codec->m_format.m_sampleRate = RATE;
  if (item.HasProperty("test_rate"))
    codec->m_format.m_sampleRate = static_cast<unsigned int>(item.GetProperty("test_rate").asInteger());
  if (item.GetPath() == "high-dsd.test" || item.GetPath() == "high-pcm.test")
  {
    codec->m_format.m_sampleRate = 352800;
    const auto id = item.GetPath() == "high-dsd.test" ? AV_CODEC_ID_DSD_LSBF : AV_CODEC_ID_PCM_F32LE;
    codec->m_format.m_streamInfo.m_pcmSource = PcmSourceForRate(id, 352800);
  }
  codec->m_format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  codec->m_bitsPerSample = 32;
  codec->slow = item.HasProperty("test_slow");
  codec->finalPacket = item.HasProperty("test_eof");
  codec->gain = NumberOr1(item, "test_gain");
  codec->peak = NumberOr1(item, "test_peak");
  codec->m_TotalTime = 600000;
  if (item.HasProperty("test_ends"))
  {
    codec->end = item.GetProperty("test_ends").asInteger() * RATE / 1000;
    codec->m_TotalTime = item.GetProperty("test_ends").asInteger() + 100;
  }
  codec->Seek(seekOffset);
  m_codec = codec;
  m_status = STATUS_QUEUED;
  return true;
}
void CAudioDecoder::Destroy()
{
  if (m_codec)
    ++g_decodersClosed;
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
  const auto* codec = static_cast<TestCodec*>(m_codec);
  // A full PCM ring has more samples but needs no further codec read.
  if (filling && filling->Waiting())
    return RET_SLEEP;
  while (codec->slow && g_slowSource.load())
    std::this_thread::sleep_for(1ms);
  if (codec->end && codec->next >= codec->end)
  {
    m_status = STATUS_ENDED;
    return RET_ERROR;
  }
  return RET_SUCCESS;
}
// The synthetic tracks carry no CUE sheet.
void CAudioDecoder::PrepareCue(const CFileItem&, int64_t)
{
}
void CAudioDecoder::ContinueCue(const CFileItem&, int64_t&)
{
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
unsigned int CAudioDecoder::GetDataSize()
{
  return m_codec ? OUTPUT_SAMPLES : 0;
}
const uint8_t* CAudioDecoder::PeekData(unsigned int samples)
{
  if (!m_codec || samples > OUTPUT_SAMPLES)
    return nullptr;
  auto* codec = static_cast<TestCodec*>(m_codec);
  for (unsigned int i = 0; i + 1 < samples; i += 2)
  {
    const long frame = codec->next + i / 2;
    codec->packet[i] = static_cast<float>(codec->polarity * (frame + 1) / SCALE);
    codec->packet[i + 1] = 0.5f;
  }
  return reinterpret_cast<const uint8_t*>(codec->packet);
}
bool CAudioDecoder::ConsumeData(unsigned int samples)
{
  if (!m_codec || samples > OUTPUT_SAMPLES || samples % 2)
    return false;
  auto* codec = static_cast<TestCodec*>(m_codec);
  codec->next += samples / 2;
  if (codec->finalPacket)
    m_status = STATUS_ENDED;
  if (filling)
  {
    filling->delivered += samples;
    if (filling->afterLastPacket)
      filling->Hold();
  }
  return true;
}
uint8_t* CAudioDecoder::GetRawData(int& size)
{
  size = 0;
  return nullptr;
}
float CAudioDecoder::GetReplayGain(float& peakVal)
{
  const auto* codec = static_cast<TestCodec*>(m_codec);
  peakVal = codec ? codec->peak : 1.0f;
  return codec ? codec->gain : 1.0f;
}
bool CAudioDecoder::HasSameReplayGain(const CFileItem& item) const
{
  return m_codec && static_cast<TestCodec*>(m_codec)->gain == NumberOr1(item, "test_gain");
}
int CAudioDecoder::GetStreamCount() const
{
  if (!m_codec)
    return 0;
  return static_cast<TestCodec*>(m_codec)->alternate ? 2 : 1;
}
int CAudioDecoder::GetStreamIndex() const
{
  return m_codec ? static_cast<TestCodec*>(m_codec)->stream : 0;
}
bool CAudioDecoder::IsUsable() const
{
  return m_codec != nullptr;
}
bool CAudioDecoder::SetStream(int stream)
{
  if (!m_codec || stream < 0 || stream >= GetStreamCount() || GetStreamCount() < 2)
    return false;
  auto* codec = static_cast<TestCodec*>(m_codec);
  ++g_switches;
  if (codec->change == Switch::Lost)
  {
    Destroy();
    return false;
  }
  if (codec->change == Switch::Restored)
  {
    codec->next = 0; // The probe moved the decoder.
    return false;
  }
  if (codec->change == Switch::Selected)
    codec->polarity = -1;
  codec->stream = stream;
  return true;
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
  void CheckMusicPause(bool queued);
  struct SeekListener;
  void PauseMusic(PAPlayer& player, const CFileItem& song);
  void ResumeMusic(PAPlayer& player, const SeekListener& cb, int64_t fileTime);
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
void MusicPlayerTest::CheckMusicPause(bool queued)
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
    if (queued)
    {
      ASSERT_TRUE(player.QueueNextFile(CFileItem("next.test")));
      ASSERT_NE(m_recording->made.load(), s);
    }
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
  double jump = 0;
  double highest = -1;
  for (const MusicFrame& x : h)
  {
    if (x.n < highest - 0.5)
      ++twice;
    if (highest >= 0 && (x.at < tResume || first))
      jump = std::max(jump, std::abs(x.n - highest - 1));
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
  if (!queued)
    EXPECT_EQ(Logged("faded itself out before its pause"), 1u);
  ASSERT_EQ(outRate, RATE);
  // The last frame in the 80 ms ramp is silent. Every frame after
  // it belongs to the resume, even in the middle of an output period.
  EXPECT_NEAR(first->n - last->n - 1, 1.0, 0.125);
  EXPECT_LE(jump, 0.125);
  EXPECT_NEAR(first->volume, 1000.0 / (FADE_MS * RATE), 0.00001);
  // The primed stream would play on top of the current song.
  if (queued)
    EXPECT_TRUE(std::ranges::all_of(h, [](const MusicFrame& frame) { return frame.volume <= 1.001; }));
  EXPECT_NEAR(fadeMs, 0.9 * FADE_MS, 0.1);
  EXPECT_EQ(Device::Get().flushes, 0);
}

// The bits of a sample that the music player tells: those of the file, those it was decoded in where the
// file says nothing, and none of a compressed sound.
TEST(MusicBits, AreThoseOfTheFile)
{
  TestCodec codec;
  EXPECT_EQ(32, codec.ToldBits(4));
  codec.m_bitsPerCodedSample = 24;
  EXPECT_EQ(24, codec.ToldBits(4));
  codec.m_keepsSamples = false;
  EXPECT_EQ(0, codec.ToldBits(4));
}

TEST_F(MusicPlayerTest, APauseWhileTheStreamHoldsLessThanTheFade)
{
  CheckMusicPause(false);
}

TEST_F(MusicPlayerTest, PauseWithTheNextTrackReady)
{
  CheckMusicPause(true);
}

// A CUE sheet describes consecutive intervals in one file. The decoder
// supplies samples on both sides of each boundary in a single read.
class CuePlayback : public MusicPlayerTest
{
protected:
  void ReusePausedPlayer(bool closeFirst);
  enum class NextCut
  {
    Ready,
    Missing,
    Delayed
  };
  void SwitchWithNextCut(Switch result, NextCut nextCut = NextCut::Ready);
  void OverlappingSeeks(bool paused, bool changeStream = false);

  static CFileItem Track(int start, int end, unsigned int rate = RATE,
                         const std::string& path = "album.test")
  {
    CFileItem track(path);
    track.SetStartOffset(start);
    track.SetEndOffset(end);
    track.SetProperty("item_start", start);
    track.SetProperty("test_rate", rate);
    return track;
  }

  struct Playlist : Callback
  {
    PAPlayer* player{nullptr};
    std::vector<CFileItem> next;
    std::vector<int64_t> started;
    std::vector<std::string> sources;
    bool deferred{false};
    std::atomic<unsigned int> pending{0};
    unsigned int requests{0};
    std::atomic<bool> ended{false};

    void OnAVStarted(const CFileItem& item) override
    {
      started.push_back(item.GetStartOffset());
      sources.push_back(item.GetDynPath());
    }
    void OnPlayBackEnded() override { ended = true; }
    void OnQueueNextItem() override
    {
      if (deferred)
        ++pending;
      else
        Reply();
    }
    void Reply()
    {
      const auto index = requests++;
      if (index < next.size())
        player->QueueNextFile(next[index]);
      else
        player->OnNothingToQueueNotify();
    }
  };

  void Play(CFileItem item,
            std::vector<CFileItem> next,
            long first,
            long end,
            bool deferred = false,
            std::pair<long, long> secondDisc = {})
  {
    Playlist queue;
    queue.deferred = deferred;
    queue.next = std::move(next);
    std::vector<int64_t> starts{item.GetStartOffset()};
    std::vector<std::string> sources{item.GetDynPath()};
    for (const auto& track : queue.next)
    {
      starts.push_back(track.GetStartOffset());
      sources.push_back(track.GetDynPath());
    }
    {
      PAPlayer player(queue);
      queue.player = &player;
      ASSERT_TRUE(player.OpenFile(item, CPlayerOptions{}));
      EXPECT_TRUE(WaitFor([&] {
        if (queue.pending.load())
        {
          --queue.pending;
          queue.Reply();
        }
        return queue.ended.load();
      }, 4000));
      // A drain releases the stream before all mixed periods reach the
      // device. Keep the output alive until the mixed tail has passed.
      EXPECT_TRUE(WaitFor([] {
        Device& device = Device::Get();
        std::lock_guard<std::mutex> lock(device.lock);
        const auto& pieces = device.pieces;
        const auto last = std::find_if(pieces.rbegin(), pieces.rend(), Sounds);
        return last != pieces.rend() && last - pieces.rbegin() >= 3;
      }, 2000));
      player.CloseFile();
    }
    EXPECT_EQ(queue.started, starts);
    EXPECT_EQ(queue.sources, sources);
    EXPECT_EQ(queue.requests, starts.size());

    // Check the samples in device order. A leading or trailing silent
    // period is allowed on the idle device, silence inside a song is not.
    const auto expectedRate = item.GetProperty("test_rate").asInteger();
    long cursor = first;
    size_t quiet = 0;
    size_t gaps = 0;
    size_t wrongSource = 0;
    double error = 0;
    for (const auto& piece : Device::Get().Pieces())
    {
      ASSERT_FALSE(piece.raw);
      ASSERT_GE(piece.frameSize, 2 * sizeof(float));
      ASSERT_EQ(piece.data.size() % piece.frameSize, 0u);
      for (size_t offset = 0; offset < piece.data.size(); offset += piece.frameSize)
      {
        float l, r;
        memcpy(&l, &piece.data[offset], sizeof(l));
        memcpy(&r, &piece.data[offset + sizeof(l)], sizeof(r));
        if (!l && !r)
        {
          if (cursor > first)
            ++quiet;
          continue;
        }
        ASSERT_EQ(piece.rate, expectedRate);
        ASSERT_GT(r, 0.0001f);
        ASSERT_TRUE(std::isfinite(l));
        gaps += quiet;
        quiet = 0;
        // Check the sign against the requested interval independently of the
        // decoder and the callbacks. Its magnitude still identifies each frame.
        const bool other = cursor >= secondDisc.first && cursor < secondDisc.second;
        if (std::signbit(l) != other)
          ++wrongSource;
        const double n = (other ? -l : l) / r * SCALE / 2 - 1;
        error = std::max(error, std::abs(n - cursor));
        ++cursor;
      }
    }
    printf("CUE expected [%ld,%ld), received %ld frames, largest error %.4f, silent frames %zu\n",
           first, end, cursor - first, error, gaps);
    EXPECT_EQ(cursor, end);
    EXPECT_EQ(gaps, 0u);
    printf("CUE frames from another source %zu\n", wrongSource);
    EXPECT_EQ(wrongSource, 0u);
    EXPECT_LE(error, 0.125);
  }
};

// The playlist can supply the next cut before or after a stream switch.
// Only a decoder that survived the switch can play both cuts.
void CuePlayback::SwitchWithNextCut(Switch result, NextCut nextCut)
{
  struct Listener : Playlist
  {
    void OnQueueNextItem() override
    {
      Playlist::OnQueueNextItem();
      if (requests == 1)
        player->SetAudioStream(1);
    }
    void OnPlayBackStarted(const CFileItem& item) override
    {
      if (item.GetStartOffset() == 2200)
        ++secondStarts;
    }
    void OnAVStarted(const CFileItem& item) override
    {
      Playlist::OnAVStarted(item);
      if (item.GetStartOffset() == 2200)
      {
        opensAtStart = g_discOpens.load();
        streams = player->GetAudioStreamCount();
        selected = player->GetAudioStream();
      }
    }
    void OnPlayBackStopped() override { stopped = true; }
    void OnPlayBackError() override { error = true; }

    std::atomic<bool> stopped{false};
    std::atomic<bool> error{false};
    unsigned int secondStarts{0};
    unsigned int opensAtStart{0};
    int streams{-1};
    int selected{-1};
  } queue;

  // With a delayed playlist, the cut arrives after the failed switch.
  queue.deferred = nextCut == NextCut::Delayed;
  const bool failOpen = nextCut == NextCut::Missing;
  auto first = Track(1000, 2200, RATE, "alternate.test");
  auto second = Track(2200, 2600, RATE, "alternate.test");
  first.SetDynPath(FIRST_DISC);
  second.SetDynPath(FIRST_DISC);
  first.SetProperty("test_switch", static_cast<int>(result));
  if (failOpen)
    second.SetProperty("test_fail_open", 1);
  queue.next.push_back(second);

  const auto opens = g_discOpens.load();
  const auto switches = g_switches.load();
  {
    PAPlayer player(queue);
    queue.player = &player;
    ASSERT_TRUE(player.OpenFile(first, CPlayerOptions{}));
    if (nextCut == NextCut::Delayed)
    {
      ASSERT_TRUE(WaitFor([&] { return queue.pending.load() == 1 && Heard(); }, 2500));
      player.Pause();
      ASSERT_EQ(player.GetAudioStreamCount(), 2);
      player.SetAudioStream(1);
      ASSERT_TRUE(WaitFor([&] { return player.GetAudioStreamCount() == 0; }, 1500));
      --queue.pending;
      queue.deferred = false;
      queue.Reply();
      player.Pause();
    }
    EXPECT_TRUE(WaitFor([&] { return queue.ended || queue.stopped || queue.error; }, 4000));
    if (!failOpen)
    {
      EXPECT_TRUE(WaitFor([] {
        Device& device = Device::Get();
        std::lock_guard lock(device.lock);
        const auto& pieces = device.pieces;
        const auto last = std::find_if(pieces.rbegin(), pieces.rend(), Sounds);
        return last != pieces.rend() && last - pieces.rbegin() >= 3;
      }, 2000));
    }
    player.CloseFile();
  }

  const unsigned int attempts = result == Switch::Lost ? 2 : 1;
  EXPECT_EQ(g_switches.load() - switches, 1u);
  EXPECT_EQ(g_discOpens.load() - opens, attempts);
  EXPECT_EQ(queue.requests, failOpen ? 1u : 2u);
  EXPECT_EQ(queue.secondStarts, failOpen ? 0u : 1u);
  EXPECT_EQ(queue.ended.load(), !failOpen);
  EXPECT_EQ(queue.stopped || queue.error, failOpen);
  if (failOpen)
    EXPECT_EQ(queue.started, (std::vector<int64_t>{1000}));
  else
  {
    EXPECT_EQ(queue.started, (std::vector<int64_t>{1000, 2200}));
    EXPECT_EQ(queue.opensAtStart - opens, attempts);
    EXPECT_EQ(queue.streams, 2);
    EXPECT_EQ(queue.selected, result == Switch::Selected ? 1 : 0);
  }

  // The new stream reverses polarity. Every frame of the second cut
  // must be heard once from the selected stream, including its first.
  unsigned int rate = 0;
  long count = 0;
  double error = 0;
  constexpr long boundary = 2200 * RATE / 1000;
  for (const auto& f : MusicPlayed(Device::Get().Pieces(), rate))
  {
    ASSERT_TRUE(std::isfinite(f.n));
    const double n = std::abs(f.n + 1) - 1;
    if (n < boundary - 0.5)
      continue;
    const double fromSelected = result == Switch::Selected ? -f.n - 2 : f.n;
    error = std::max(error, std::abs(fromSelected - (boundary + count)));
    ++count;
  }
  printf("CUE switch %d, reopen failure %d: opens %u, next starts %u, streams %d, "
         "selected %d, next frames %ld, max error %.4f\n",
         static_cast<int>(result), failOpen, g_discOpens.load() - opens, queue.secondStarts,
         queue.streams, queue.selected, count, error);
  EXPECT_EQ(count, failOpen ? 0 : 400 * RATE / 1000);
  EXPECT_LE(error, 0.125);
  if (!failOpen)
    EXPECT_EQ(rate, RATE);
}

TEST_F(CuePlayback, LostDecoderReopensNextCut)
{
  SwitchWithNextCut(Switch::Lost);
}

TEST_F(CuePlayback, FailedReopenStopsWithoutStartingNextCut)
{
  SwitchWithNextCut(Switch::Lost, NextCut::Missing);
}

TEST_F(CuePlayback, LostDecoderBeforePlaylistSuppliesNextCut)
{
  SwitchWithNextCut(Switch::Lost, NextCut::Delayed);
}

TEST_F(CuePlayback, RestoredDecoderKeepsNextCut)
{
  SwitchWithNextCut(Switch::Restored);
}

TEST_F(CuePlayback, SelectedStreamKeepsNextCut)
{
  SwitchWithNextCut(Switch::Selected);
}

TEST_F(CuePlayback, ShorterThanTheInitialBuffer)
{
  Play(Track(1003, 1040), {}, 1003 * 48, 1040 * 48);
}

TEST_F(CuePlayback, StopInsideADecoderPacket)
{
  Play(Track(1003, 1746), {}, 1003 * 48, 1746 * 48);
}

TEST_F(CuePlayback, AdjacentTracksShareAPacket)
{
  auto first = Track(1000, 6333);
  first.SetProperty("StartPercent", 93);
  Play(first, {Track(6333, 6551)}, 5959 * 48, 6551 * 48);
}

TEST_F(CuePlayback, CompleteDevicePeriods)
{
  Play(Track(0, 1000), {}, 0, 48000);
}

TEST_F(CuePlayback, ShortSuccessiveSongs)
{
  Play(Track(1000, 1040), {Track(1040, 1120), Track(1120, 1173)}, 48000, 1173 * 48);
}

TEST_F(CuePlayback, AtTheEnd)
{
  auto track = Track(1000, 1333);
  track.SetProperty("StartPercent", 100);
  Playlist queue;
  PAPlayer player(queue);
  queue.player = &player;
  ASSERT_TRUE(player.OpenFile(track, CPlayerOptions{}));
  EXPECT_TRUE(WaitFor([&] { return queue.ended.load(); }, 4000));
  player.CloseFile();
  EXPECT_EQ(queue.requests, 1u);
  unsigned int rate = 0;
  EXPECT_TRUE(MusicPlayed(Device::Get().Pieces(), rate).empty());
}

TEST_F(CuePlayback, PlaylistAnswersOnAnotherThread)
{
  Play(Track(1000, 1740), {Track(1740, 2213), Track(2213, 2280)}, 48000, 2280 * 48, true);
}

TEST_F(CuePlayback, SamePathOnAnotherServerAndBack)
{
  auto first = Track(1000, 1700, RATE, FIRST_DISC);
  auto middle = Track(1700, 2250, RATE, "musicdb://songs/2.flac");
  middle.SetDynPath(SECOND_DISC);
  auto last = Track(2250, 2650, RATE, FIRST_DISC);
  ASSERT_EQ(first.GetDynURL().GetFileName(), middle.GetDynURL().GetFileName());
  ASSERT_NE(first.GetDynPath(), middle.GetDynPath());

  // The test thread supplies each next song while the player is running.
  // Only frames [81600, 108000) should carry the second decoder's polarity.
  const auto before = g_discOpens.load();
  Play(first, {middle, last}, 48000, 127200, true, {81600, 108000});
  EXPECT_EQ(g_discOpens.load() - before, 3u);
}

TEST_F(CuePlayback, LibraryTracksShareTheSameSource)
{
  auto first = Track(1000, 1740, RATE, "musicdb://songs/1.flac");
  auto next = Track(1740, 2213, RATE, "musicdb://songs/2.flac");
  first.SetDynPath(FIRST_DISC);
  next.SetDynPath(FIRST_DISC);
  ASSERT_NE(first.GetPath(), next.GetPath());
  ASSERT_EQ(first.GetDynPath(), next.GetDynPath());

  // Reopening at the right position could give identical samples. Count
  // actual decoder opens to verify that one decoder served both tracks.
  const auto before = g_discOpens.load();
  Play(first, {next}, 48000, 106224);
  EXPECT_EQ(g_discOpens.load() - before, 1u);
}

TEST_F(CuePlayback, AdjacentTracksWithAGainOfTheirOwn)
{
  auto first = Track(1000, 1740, RATE, FIRST_DISC);
  auto second = Track(1740, 2213, RATE, FIRST_DISC);
  auto third = Track(2213, 2400, RATE, FIRST_DISC);
  second.SetProperty("test_gain", 0.5);
  third.SetProperty("test_gain", 0.5);

  // Every frame once and in order, each at the volume of its own song, also beside the boundary and with the fade
  // of a second between songs that are not of one file. Two songs with the same gain still share a decoder.
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  settings->SetInt(CSettings::SETTING_MUSICPLAYER_CROSSFADE, 1);
  const auto before = g_discOpens.load();
  Play(first, {second, third}, 48000, 2400 * 48);
  settings->SetInt(CSettings::SETTING_MUSICPLAYER_CROSSFADE, 0);
  EXPECT_EQ(g_discOpens.load() - before, 2u);
  unsigned int rate = 0;
  size_t wrong = 0;
  for (const auto& f : MusicPlayed(Device::Get().Pieces(), rate))
    wrong += std::abs(f.volume - (f.n < 1740 * 48 - 0.5 ? 1.0 : 0.5)) > 0.01;
  printf("CUE frames at the volume of another song %zu\n", wrong);
  EXPECT_EQ(wrong, 0u);
}

TEST_F(CuePlayback, GainThatWouldClip)
{
  // A song is raised as asked while its peak fits. Where it does not, it is raised up to its peak, or all the same
  // with the limiter of the engine, as the setting says.
  struct
  {
    double peak;
    bool avoid;
    double volume;
  } const cases[]{{0.5, true, 1.6}, {0.8, true, 1.25}, {0.8, false, 1.6}};
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  const bool before = settings->GetBool(CSettings::SETTING_MUSICPLAYER_REPLAYGAINAVOIDCLIPPING);
  for (const auto& test : cases)
  {
    auto song = Track(1000, 1200);
    song.SetProperty("test_gain", 1.6);
    song.SetProperty("test_peak", test.peak);
    settings->SetBool(CSettings::SETTING_MUSICPLAYER_REPLAYGAINAVOIDCLIPPING, test.avoid);
    {
      std::lock_guard<std::mutex> lock(Device::Get().lock);
      Device::Get().pieces.clear();
    }
    Play(song, {}, 48000, 57600);
    unsigned int rate = 0;
    double error = 0;
    for (const auto& f : MusicPlayed(Device::Get().Pieces(), rate))
      error = std::max(error, std::abs(f.volume - test.volume));
    printf("ReplayGain 1.6, peak %.1f, no clipping %d: largest error of the volume %.4f\n", test.peak, test.avoid,
           error);
    EXPECT_LT(error, 0.01);
  }
  settings->SetBool(CSettings::SETTING_MUSICPLAYER_REPLAYGAINAVOIDCLIPPING, before);
}

TEST_F(CuePlayback, SongsOfAnAlbumDoNotFade)
{
  // With a fade of a second between songs, those that follow each other in an album still play whole, one right after
  // the other.
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  settings->SetInt(CSettings::SETTING_MUSICPLAYER_CROSSFADE, 1);
  settings->SetBool(CSettings::SETTING_MUSICPLAYER_CROSSFADEALBUMTRACKS, false);
  const auto song = [](int number, int start)
  {
    auto item = Track(start, start + 1500, RATE, std::to_string(number) + ".test");
    item.GetMusicInfoTag()->SetAlbum("Album");
    item.GetMusicInfoTag()->SetTrackNumber(number);
    return item;
  };
  Play(song(1, 1000), {song(2, 2500)}, 48000, 4000 * 48);
  settings->SetInt(CSettings::SETTING_MUSICPLAYER_CROSSFADE, 0);
}

TEST_F(CuePlayback, AdjacentTracksAtCdRate)
{
  // 44.1 frames per ms. The shared boundary falls between samples.
  Play(Track(1013, 1746, 44100), {Track(1746, 2213, 44100)}, 44673, 97593);
}

TEST_F(CuePlayback, PercentAtCdRate)
{
  auto first = Track(1000, 1746, 44100);
  first.SetProperty("StartPercent", 50);
  Play(first, {}, 1373 * 441 / 10, 1746 * 441 / 10);
}

TEST_F(CuePlayback, HighResolutionEnd)
{
  Play(Track(413, 813, 192000), {}, 413 * 192, 813 * 192);
}

TEST_F(CuePlayback, ShortSongOnASeparateStreamWaitsForItsTurn)
{
  Play(Track(1000, 1740), {Track(1740, 1780, RATE, "disc-two.test")}, 48000, 1780 * 48);
}

// A pause beside the change to a song with a stream of its own. The listener
// hears nothing until playback resumes, and then both songs run to their end.
class PauseAtHandoff : public CuePlayback
{
protected:
  enum class When
  {
    Playing, // both songs of a crossfade are heard
    Reached, // the fade of the pause feeds the last samples before the change
    Handed, // the second song is the current one, the first has not left the player yet
    Leaving, // the first song drains, and the engine holds the second until it has
    Short, // the same, after a song shorter than its file says: the second has not started
    Drained, // the playlist answers during the pause
    Read, // the first song drains and the second is still read, ready before the first has drained
    ReadLate, // the same, ready after it
  };
  void Check(When when, unsigned int crossfade);
};

void PauseAtHandoff::Check(When when, unsigned int crossfade)
{
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  settings->SetInt(CSettings::SETTING_MUSICPLAYER_CROSSFADE, crossfade);
  g_trackTime = -1;
  Playlist queue;
  const bool slow = when == When::Read || when == When::ReadLate;
  queue.deferred = when == When::Drained || slow;
  // Frame numbers tell the songs apart, the second one starts at 10 s.
  queue.next.push_back(Track(10000, 12500, RATE, "disc-two.test"));
  if (slow)
    queue.next.back().SetProperty("test_slow", true);
  g_slowSource = slow;
  constexpr double SECOND = 9.5 * RATE;
  bool ready = false, ended = false;
  double asked = 0, tookMs = 0, resumed = 0, fed = 0;
  {
    PAPlayer player(queue);
    queue.player = &player;
    CFileItem song = when == When::Short ? CFileItem("short.test") : Track(0, 3000);
    if (when == When::Short)
      song.SetProperty("test_ends", 3000);
    ASSERT_TRUE(player.OpenFile(song, CPlayerOptions{}));
    ASSERT_TRUE(WaitFor([&] { return g_trackTime.load() > 0; }, 2000));
    IAEStream* const first = m_recording->first;
    const unsigned int closed = g_decodersClosed.load();
    // The jobs of this test run in the thread that asks for them.
    std::jthread reader;
    if (slow)
    {
      EXPECT_TRUE(WaitFor([&] { return queue.pending.load() == 1; }, 2000));
      queue.deferred = false;
      reader = std::jthread([&] { queue.Reply(); });
    }
    switch (when)
    {
      case When::Playing:
        ready = WaitFor([] {
          unsigned int rate = 0;
          // Two frames mixed give a number that neither song has.
          return std::ranges::any_of(MusicPlayed(Device::Get().Pieces(), rate), [](const auto& f) {
            return f.n > 3.5 * RATE && f.n < 9.5 * RATE;
          });
        }, 5000);
        break;
      case When::Reached:
      {
        // The thread waits short of the change. The speed of the pause
        // releases it, with more room in the stream than is left to feed.
        const auto position = [&] { return g_trackTime.load() + first->GetDelay() * 1000; };
        const double change = 3000 - crossfade * 1000.0;
        ASSERT_TRUE(WaitFor([&] { return position() >= change - 230; }, 5000));
        std::unique_lock lock(g_hold.lock);
        g_hold.asked = true;
        ready = g_hold.wake.wait_for(lock, 2s, [] { return g_hold.held; });
        lock.unlock();
        fed = position();
        EXPECT_LT(fed, change);
        EXPECT_GT(fed, change - 280);
        std::this_thread::sleep_for(300ms);
        break;
      }
      case When::Handed:
      case When::Leaving:
      case When::Short:
      {
        std::unique_lock lock(g_hold.lock);
        g_hold.nextTrack = when == When::Leaving ? 2 : 1;
        ready = g_hold.wake.wait_for(lock, 5s, [] { return g_hold.held; });
        break;
      }
      case When::Read:
      case When::ReadLate:
        ready = WaitFor([&] { return g_decodersClosed.load() > closed; }, 5000);
        break;
      case When::Drained:
        ready = WaitFor([&] {
          Device& device = Device::Get();
          std::lock_guard lock(device.lock);
          const auto last = std::find_if(device.pieces.rbegin(), device.pieces.rend(), Sounds);
          return queue.pending.load() == 1 && last != device.pieces.rend() &&
                 last - device.pieces.rbegin() >= 3;
        }, 5000);
        break;
    }
    asked = NowMs();
    if (ready)
    {
      player.Pause();
      tookMs = NowMs() - asked;
      if (when == When::Drained)
      {
        queue.deferred = false;
        queue.Reply();
      }
      std::this_thread::sleep_for(when == When::ReadLate ? 700ms : 0ms);
      g_slowSource = false;
      std::this_thread::sleep_for(1200ms);
      resumed = NowMs();
      player.Pause();
      ended = WaitFor([&] { return queue.ended.load(); }, 6000) && WaitFor([] {
        Device& device = Device::Get();
        std::lock_guard lock(device.lock);
        const auto last = std::find_if(device.pieces.rbegin(), device.pieces.rend(), Sounds);
        return last != device.pieces.rend() && last - device.pieces.rbegin() >= 3;
      }, 2000);
    }
    {
      std::lock_guard lock(g_hold.lock);
      g_hold.asked = g_hold.changed = false;
      g_hold.nextTrack = 0;
      g_hold.wake.notify_all();
    }
    g_slowSource = false;
    player.CloseFile();
  }
  settings->SetInt(CSettings::SETTING_MUSICPLAYER_CROSSFADE, 0);
  ASSERT_TRUE(ready);

  const bool draining = when == When::Leaving || when == When::Short;
  unsigned int rate = 0;
  double during = 0, step = 0, last = -1;
  long second = 0;
  for (const auto& frame : MusicPlayed(Device::Get().Pieces(), rate))
  {
    // The first song may end after the pause, with what was mixed or left
    // to drain. The second one adds nothing of its own once both faded out,
    // and no more than its fade where it follows a song that is draining.
    if (frame.at < resumed &&
        (crossfade ? frame.at > asked + tookMs + 700 : frame.n >= SECOND))
      during += 1000.0 / RATE;
    if ((frame.at < resumed && !draining) || crossfade || frame.n < SECOND)
      continue;
    if (last >= 0)
      step = std::max(step, std::abs(frame.n - last - 1));
    last = frame.n;
    ++second;
  }
  printf("PAPLAYER handoff %d, crossfade %u s: the pause took %.2f ms, %.2f ms heard during it, "
         "the second song sounded with %ld frames up to %.1f, largest step %.4f, ended %d, "
         "fed %.1f ms before it\n",
         static_cast<int>(when), crossfade, tookMs, during, second, last, step, ended, fed);
  EXPECT_TRUE(ended);
  EXPECT_EQ(queue.started, (std::vector<int64_t>{0, 10000}));
  EXPECT_LE(during, draining ? 80.1 : 0.0);
  EXPECT_LT(tookMs, draining ? 900.0 : 500.0);
  if (!crossfade)
  {
    // The last sample of a fade is silent and tells no number.
    EXPECT_LE(step, draining ? 1.0 : 0.125);
    EXPECT_NEAR(last, 12500.0 * RATE / 1000 - 1, 0.125);
    EXPECT_NEAR(second, 2500L * RATE / 1000, 2);
  }
}

TEST_F(PauseAtHandoff, WhileTwoSongsAreHeard)
{
  Check(When::Playing, 1);
}

TEST_F(PauseAtHandoff, AsTheCrossfadeIsDue)
{
  Check(When::Reached, 1);
}

TEST_F(PauseAtHandoff, AsTheSongEnds)
{
  Check(When::Reached, 0);
}

TEST_F(PauseAtHandoff, WithTheNextSongAlreadyCurrent)
{
  Check(When::Handed, 0);
}

TEST_F(PauseAtHandoff, WhileTheSongDrains)
{
  Check(When::Leaving, 0);
}

TEST_F(PauseAtHandoff, WhileAShortSongDrains)
{
  Check(When::Short, 0);
}

TEST_F(PauseAtHandoff, NextSongOpensDuringPause)
{
  Check(When::Drained, 0);
}

TEST_F(PauseAtHandoff, NextSongReadyWhileTheSongDrains)
{
  Check(When::Read, 0);
}

TEST_F(PauseAtHandoff, NextSongReadyAfterTheSongDrained)
{
  Check(When::ReadLate, 0);
}

// Slow to read, the next song is not there yet as the first one ends: it is played as soon as it is, and the player
// knows it (it was taken for one still filling its buffer, for as long as it lasted).
TEST_F(CuePlayback, NextSongReadAfterTheEnd)
{
  g_trackTime = -1;
  Playlist queue;
  queue.deferred = true;
  queue.next.push_back(Track(10000, 11500, RATE, "disc-two.test"));
  queue.next.back().SetProperty("test_slow", true);
  g_slowSource = true;
  bool left = false, known = false, ended = false;
  {
    PAPlayer player(queue);
    queue.player = &player;
    ASSERT_TRUE(player.OpenFile(Track(0, 2000), CPlayerOptions{}));
    EXPECT_TRUE(WaitFor([&] { return queue.pending.load() == 1; }, 2000));
    const unsigned int closed = g_decodersClosed.load();
    queue.deferred = false;
    std::jthread reader([&] { queue.Reply(); });
    left = WaitFor([&] { return g_decodersClosed.load() > closed; }, 5000);
    std::this_thread::sleep_for(700ms);
    const int64_t before = g_trackTime.load();
    g_slowSource = false;
    known = WaitFor([&] { return g_trackTime.load() < before; }, 500);
    ended = WaitFor([&] { return queue.ended.load(); }, 5000) && WaitFor([] {
      Device& device = Device::Get();
      std::lock_guard lock(device.lock);
      const auto last = std::find_if(device.pieces.rbegin(), device.pieces.rend(), Sounds);
      return last != device.pieces.rend() && last - device.pieces.rbegin() >= 3;
    }, 2000);
    player.CloseFile();
  }
  unsigned int rate = 0;
  long second = 0;
  double step = 0, last = -1;
  for (const auto& frame : MusicPlayed(Device::Get().Pieces(), rate))
  {
    if (frame.n < 9.5 * RATE)
      continue;
    if (last >= 0)
      step = std::max(step, std::abs(frame.n - last - 1));
    last = frame.n;
    ++second;
  }
  printf("PAPLAYER next song read after the end: known %d, %ld of 72000 frames heard, largest step %.4f\n", known,
         second, step);
  EXPECT_TRUE(left);
  EXPECT_TRUE(known);
  EXPECT_TRUE(ended);
  EXPECT_EQ(queue.started, (std::vector<int64_t>{0, 10000}));
  EXPECT_NEAR(second, 1500L * RATE / 1000, 2);
  EXPECT_LE(step, 0.125);
}

struct MusicPlayerTest::SeekListener : Callback
{
  void OnPlayBackPaused() override { ++pauses; }
  void OnPlayBackResumed() override { ++resumes; }
  void OnPlayBackSeek(int64_t time, int64_t delta) override
  {
    last = time;
    offset = delta;
  }
  void OnPlayerCloseFile(const CFileItem&, const CBookmark& bookmark) override
  {
    saved = bookmark.timeInSeconds;
  }
  unsigned int pauses{0};
  unsigned int resumes{0};
  int64_t last{-1};
  int64_t offset{0};
  double saved{-1};
};

void MusicPlayerTest::PauseMusic(PAPlayer& player, const CFileItem& song)
{
  ASSERT_TRUE(player.OpenFile(song, CPlayerOptions{}));
  ASSERT_TRUE(WaitFor([&] {
    return player.CanSeek() && std::ranges::any_of(Device::Get().Pieces(), Sounds);
  }, 3000));
  player.Pause();
  // The sink can still be playing the fade. Wait for three silent periods.
  ASSERT_TRUE(WaitFor([] {
    Device& device = Device::Get();
    std::lock_guard<std::mutex> lock(device.lock);
    const auto& pieces = device.pieces;
    const auto last = std::find_if(pieces.rbegin(), pieces.rend(), Sounds);
    return last != pieces.rend() && last - pieces.rbegin() >= 3;
  }, 2000));
  Device::Get().Clear();
}

void MusicPlayerTest::ResumeMusic(PAPlayer& player, const SeekListener& cb, int64_t fileTime)
{
  EXPECT_EQ(cb.pauses, 1u);
  EXPECT_EQ(cb.resumes, 0u);
  ASSERT_TRUE(WaitFor([] { return Device::Get().Pieces().size() >= 6; }, 2000));
  EXPECT_FALSE(std::ranges::any_of(Device::Get().Pieces(), Sounds));
  EXPECT_EQ(g_trackTime.load(), cb.last);
  Device::Get().Clear();
  player.Pause();
  EXPECT_EQ(cb.resumes, 1u);
  ASSERT_TRUE(WaitFor([] {
    const auto pieces = Device::Get().Pieces();
    return std::ranges::count_if(pieces, Sounds) >= 5;
  }, 2500));
  unsigned int rate = 0;
  const auto played = MusicPlayed(Device::Get().Pieces(), rate);
  ASSERT_GT(played.size(), 4800u);
  EXPECT_EQ(rate, RATE);
  const auto first = fileTime * RATE / 1000;
  double maxError = 0;
  for (size_t i = 0; i < played.size(); ++i)
    maxError = std::max(maxError, std::abs(played[i].n - (first + i)));
  EXPECT_LE(maxError, 0.125);
  printf("After paused seek: first %.4f, expected %lld, %zu frames, max error %.4f\n",
         played.front().n, static_cast<long long>(first), played.size(), maxError);
}

TEST_F(MusicPlayerTest, SeekTwiceWhilePaused)
{
  SeekListener cb;
  PAPlayer player(cb);
  ASSERT_NO_FATAL_FAILURE(PauseMusic(player, CFileItem("music.test")));
  player.SeekTime(2800);
  EXPECT_EQ(g_trackTime.load(), 2800);
  player.SeekTime(4010);
  EXPECT_EQ(cb.last, 4010);
  EXPECT_EQ(cb.offset, 1210);
  ResumeMusic(player, cb, 4010);
  player.CloseFile();
}

TEST_F(CuePlayback, SeekWhilePausedThenChangeAudioStream)
{
  SeekListener cb;
  PAPlayer player(cb);
  ASSERT_NO_FATAL_FAILURE(PauseMusic(player, Track(840, 8840, RATE, "alternate.test")));
  player.SeekPercentage(50);
  EXPECT_EQ(cb.last, 4000);
  player.Seek(false, false, false);
  EXPECT_EQ(cb.offset, -80);
  EXPECT_EQ(cb.last, 3920);
  ASSERT_EQ(player.GetAudioStreamCount(), 2);
  player.SetAudioStream(1);
  ASSERT_TRUE(WaitFor([&] { return player.GetAudioStream() == 1; }, 1500));
  ResumeMusic(player, cb, 840 + 3920);
  player.CloseFile();
}

TEST_F(CuePlayback, CloseAfterSeekWhilePaused)
{
  SeekListener cb;
  PAPlayer player(cb);
  ASSERT_NO_FATAL_FAILURE(PauseMusic(player, Track(1200, 9200)));
  player.SeekTime(2800);
  player.CloseFile();
  EXPECT_EQ(cb.resumes, 0u);
  EXPECT_NEAR(cb.saved, 2.8, 0.001);
  EXPECT_FALSE(std::ranges::any_of(Device::Get().Pieces(), Sounds));
}

// Nothing can seek without a decoder. The song has to end on the resume.
TEST_F(CuePlayback, LostDecoderAfterSeekWhilePaused)
{
  struct Listener : SeekListener
  {
    PAPlayer* player{nullptr};
    std::atomic<bool> ended{false};
    void OnQueueNextItem() override { player->OnNothingToQueueNotify(); }
    void OnPlayBackEnded() override { ended = true; }
  } cb;
  PAPlayer player(cb);
  cb.player = &player;
  auto song = Track(840, 8840, RATE, "alternate.test");
  song.SetProperty("test_switch", static_cast<int>(Switch::Lost));
  ASSERT_NO_FATAL_FAILURE(PauseMusic(player, song));
  player.SeekTime(4000);
  player.SetAudioStream(1);
  ASSERT_TRUE(WaitFor([&] { return player.GetAudioStreamCount() == 0; }, 1500));
  player.Pause();
  EXPECT_TRUE(WaitFor([&] { return cb.ended.load(); }, 2000));
  player.CloseFile();
  EXPECT_FALSE(std::ranges::any_of(Device::Get().Pieces(), Sounds));
}

TEST_F(CuePlayback, SeekAgainDuringPausedSeekNotification)
{
  struct Nested : SeekListener
  {
    PAPlayer* player{nullptr};
    void OnPlayBackSeek(int64_t time, int64_t delta) override
    {
      SeekListener::OnPlayBackSeek(time, delta);
      if (time == 1600)
        player->SeekTime(0);
    }
  } cb;
  PAPlayer player(cb);
  cb.player = &player;
  ASSERT_NO_FATAL_FAILURE(PauseMusic(player, Track(1000, 9000)));
  player.SeekTime(1600);
  EXPECT_EQ(cb.last, 0);
  EXPECT_EQ(cb.offset, -1600);
  ResumeMusic(player, cb, 1000);
  player.CloseFile();
}

TEST_F(MusicPlayerTest, SpeedChangesDuringNotification)
{
  struct Listener : Callback
  {
    PAPlayer* player{nullptr};
    std::vector<int> reported;
    std::atomic<bool> done{false};
    void OnPlayBackSpeedChanged(int speed) override
    {
      reported.push_back(speed);
      if (speed == 2 && reported.size() == 1)
        player->SetSpeed(1);
      else
        done = true;
    }
  } cb;
  PAPlayer player(cb);
  cb.player = &player;
  ASSERT_TRUE(player.OpenFile(CFileItem("music.test"), CPlayerOptions{}));
  ASSERT_TRUE(WaitFor([&] { return player.CanSeek() && Heard(); }, 3000));
  player.SetSpeed(2);
  EXPECT_TRUE(WaitFor([&] { return cb.done.load(); }, 1000));
  player.CloseFile();
  EXPECT_EQ(cb.reported, (std::vector<int>{2, 1}));
}

void CuePlayback::ReusePausedPlayer(bool closeFirst)
{
  SeekListener cb;
  PAPlayer player(cb);
  ASSERT_NO_FATAL_FAILURE(PauseMusic(player, Track(800, 8800)));
  if (closeFirst)
    ASSERT_TRUE(player.CloseFile());
  else
    player.SeekTime(2050);
  EXPECT_EQ(g_trackSpeed.load(), 0.0f);
  ASSERT_TRUE(player.OpenFile(Track(1200, 9200, RATE, "other.test"), CPlayerOptions{}));
  EXPECT_TRUE(WaitFor([] {
    return std::ranges::count_if(Device::Get().Pieces(), Sounds) >= 14;
  }, 2200));
  unsigned int rate = 0;
  const auto played = MusicPlayed(Device::Get().Pieces(), rate);
  player.CloseFile();
  ASSERT_GT(played.size(), 24000u);
  EXPECT_EQ(rate, RATE);
  double maxError = 0;
  for (size_t i = 0; i < played.size(); ++i)
    maxError = std::max(maxError, std::abs(played[i].n - (57600 + i)));
  EXPECT_LE(maxError, 0.125);
  printf("New song after pause: %zu frames, max error %.4f\n", played.size(), maxError);
  EXPECT_GT(g_trackTime.load(), 300);
  EXPECT_EQ(g_trackSpeed.load(), 1.0f);
  EXPECT_EQ(cb.resumes, 0u);
}

TEST_F(CuePlayback, OpenNextSongDuringPause)
{
  ReusePausedPlayer(false);
}

TEST_F(CuePlayback, ReopenAfterCloseDuringPause)
{
  ReusePausedPlayer(true);
}

// Make the second caller enter while the notification for the first
// seek is still in progress. Both requests precede the next refill.
void CuePlayback::OverlappingSeeks(bool paused, bool changeStream)
{
  struct Listener : SeekListener
  {
    PAPlayer* player{nullptr};
    std::mutex mutex;
    std::condition_variable wake;
    bool waiting{false};
    bool second{false};
    bool done{false};
    bool timedOut{false};
    unsigned int calls{0};
    std::thread::id first;
    bool differentThreads{false};

    void OnPlayBackSeek(int64_t time, int64_t delta) override
    {
      std::unique_lock lock(mutex);
      SeekListener::OnPlayBackSeek(time, delta);
      if (++calls == 1)
      {
        first = std::this_thread::get_id();
        waiting = true;
        wake.notify_all();
        if (!wake.wait_for(lock, 2s, [&] { return second; }))
          timedOut = true;
      }
      else
        differentThreads = first != std::this_thread::get_id();
    }

    void OnPlayBackSpeedChanged(int speed) override
    {
      if (speed != 2)
        return;
      // Between iterations of the playback loop, use ordinary playback
      // speed for both calls and defer the next refill until both return.
      player->SetSpeed(1);
      player->SeekPercentage(50);
      std::unique_lock lock(mutex);
      if (!wake.wait_for(lock, 2s, [&] { return done; }))
        timedOut = true;
    }
  } cb;
  PAPlayer player(cb);
  cb.player = &player;
  const auto song = Track(840, 8840, RATE, changeStream ? "alternate.test" : "album.test");
  if (paused)
  {
    ASSERT_NO_FATAL_FAILURE(PauseMusic(player, song));
  }
  else
  {
    ASSERT_TRUE(player.OpenFile(song, CPlayerOptions{}));
    ASSERT_TRUE(WaitFor([&] { return player.CanSeek() && Heard(); }, 3000));
  }

  std::thread first;
  if (paused)
    first = std::thread([&] { player.SeekPercentage(50); });
  else
    player.SetSpeed(2);

  {
    std::unique_lock lock(cb.mutex);
    EXPECT_TRUE(cb.wake.wait_for(lock, 2s, [&] { return cb.waiting; }));
    EXPECT_EQ(cb.last, 4000);
    cb.second = true;
    cb.wake.notify_all();
  }
  player.Seek(false, false, false);
  if (changeStream)
  {
    EXPECT_EQ(player.GetAudioStreamCount(), 2);
    player.SetAudioStream(1);
  }
  if (first.joinable())
    first.join();
  {
    std::lock_guard lock(cb.mutex);
    cb.done = true;
    cb.wake.notify_all();
    EXPECT_FALSE(cb.timedOut);
    EXPECT_EQ(cb.calls, 2u);
    EXPECT_TRUE(cb.differentThreads);
    EXPECT_EQ(cb.offset, -80);
    EXPECT_EQ(cb.last, 3920);
    printf("Two callers: paused %d, target %lld, step %lld ms\n", paused,
           static_cast<long long>(cb.last), static_cast<long long>(cb.offset));
  }

  if (changeStream)
    EXPECT_TRUE(WaitFor([&] { return player.GetAudioStream() == 1; }, 1500));
  if (paused)
    ResumeMusic(player, cb, 4760);
  else
  {
    // Audio already at the device can finish. The first frame of the
    // next interval must belong to the last request and include the cue.
    unsigned int rate = 0;
    constexpr long expected = 4760 * RATE / 1000;
    ASSERT_TRUE(WaitFor([&] {
      const auto played = MusicPlayed(Device::Get().Pieces(), rate);
      return !played.empty() && played.back().n > expected + 4800;
    }, 2000));
    const auto played = MusicPlayed(Device::Get().Pieces(), rate);
    const auto start = std::find_if(played.begin(), played.end(),
                                    [](const auto& f) { return f.n > 3 * RATE; });
    ASSERT_NE(start, played.end());
    EXPECT_EQ(rate, RATE);
    EXPECT_GT(played.end() - start, 4800);
    double maxError = 0;
    for (auto it = start; it != played.end(); ++it)
      maxError = std::max(maxError, std::abs(it->n - (expected + (it - start))));
    EXPECT_LE(maxError, 0.125);
    printf("After two callers: first %.4f, expected %ld, %td frames, max error %.4f\n",
           start->n, expected, played.end() - start, maxError);
  }
  player.CloseFile();
}

TEST_F(CuePlayback, OverlappingSeeksDuringPause)
{
  OverlappingSeeks(true);
}

TEST_F(CuePlayback, OverlappingSeeksDuringPlayback)
{
  OverlappingSeeks(false);
}

TEST_F(CuePlayback, OverlappingSeeksBeforeStreamChange)
{
  OverlappingSeeks(false, true);
}

// A real PAPlayer and ActiveAE, with only the sink and the source simulated.
// Never wait for a timeout to trigger the stop. First prove that the job has
// been starved of output space through several turns of PrepareStream.
class MusicFill : public CuePlayback
{
protected:
  MusicFill() { m_hdmi = true; }

  struct Player : PAPlayer
  {
    using PAPlayer::PAPlayer;
    bool Stopping() const { return m_bStop.load(); }
  };
  struct Listener : Callback
  {
    PAPlayer* player{nullptr};
    std::optional<CFileItem> following;
    std::atomic<unsigned int> queue{0}, started{0}, saved{0}, ended{0}, errors{0};
    void OnAVStarted(const CFileItem&) override { ++started; }
    void OnPlayerCloseFile(const CFileItem&, const CBookmark&) override { ++saved; }
    void OnPlayBackEnded() override { ++ended; }
    void OnPlayBackError() override { ++errors; }
    void OnQueueNextItem() override
    {
      if (++queue == 1 && following)
      {
        player->QueueNextFile(*following);
        player->SetAudioStream(1);
      }
      else
        player->OnNothingToQueueNotify();
    }
  };

  enum class Case { Start, Next, Cue, LastPacket, Back };
  void DuringFill(Case test)
  {
    const bool next = test == Case::Next, cue = test == Case::Cue;
    const bool back = test == Case::Back, late = test == Case::LastPacket;
    const auto closedBefore = g_decodersClosed.load();
    const auto deletesBefore = Logged("audio stream deleted");
    const auto freedBefore = Logged("the stream is freed when it is back");
    const auto readyBefore = Logged("PAPlayer::PrepareStream - Ready");
    const auto switchesBefore = g_switches.load();
    FillProbe probe(late);
    Listener callback;
    Player player(callback);
    callback.player = &player;
    if (next)
    {
      PauseMusic(player, CFileItem("playing.test"));
      ASSERT_FALSE(HasFatalFailure());
      ASSERT_EQ(callback.started.load(), 1u);
    }
    unsigned int requests = 0;
    m_recording->afterMake = [&](IAEStream* s)
    {
      if (++requests != (cue ? 2u : 1u))
        return;
      filling = &probe;
      probe.stream = s;
      if (!late)
        probe.Hold();
    };

    // The host normally submits inline. Only this one open runs on a job
    // thread, so the test can call CloseFile after OpenFile has returned.
    std::jthread reader;
    if (cue)
    {
      auto first = Track(1000, 2200, RATE, "alternate.test");
      callback.following = Track(2200, 32200, RATE, "alternate.test");
      first.SetProperty("test_switch", static_cast<int>(Switch::Lost));
      EXPECT_TRUE(player.OpenFile(first, CPlayerOptions{}));
    }
    else
    {
      CJobManager::next = &reader;
      if (next)
        EXPECT_TRUE(player.QueueNextFile(CFileItem("next.test")));
      else
        EXPECT_TRUE(player.OpenFile(late ? Track(0, 1) : CFileItem("start.test"), CPlayerOptions{}));
      CJobManager::next = nullptr;
      EXPECT_TRUE(reader.joinable());
    }
    EXPECT_TRUE(WaitFor([&] { return probe.reached.load(); }, 4500));
    EXPECT_FALSE(player.Stopping());
    if (cue)
    {
      EXPECT_EQ(g_switches.load() - switchesBefore, 1u);
      EXPECT_EQ(callback.started.load(), 1u);
      EXPECT_EQ(callback.queue.load(), 1u);
    }
    unsigned int stalled = 0, samples = 0;
    if (!late)
    {
      // A stream made after suspension would be refused, missing the wait.
      m_ae->OnLostDisplay();
      EXPECT_TRUE(WaitFor([&] { return m_ae->IsSuspended(); }, 2000));
      probe.release = true;
      EXPECT_TRUE(WaitFor([&] { return probe.stalled.load() >= 5; }, 2000));
      stalled = probe.stalled.load();
      samples = probe.delivered.load();
      EXPECT_TRUE(WaitFor([&] { return probe.stalled.load() >= stalled + 5; }, 500));
      EXPECT_EQ(probe.delivered.load(), samples);
      EXPECT_TRUE(m_ae->IsSuspended());
      EXPECT_EQ(Logged("PAPlayer::PrepareStream - Ready") - readyBefore, next || cue ? 1u : 0u);
      printf("  buffering, no space for %u turns, accepted %u samples before the stall\n",
             probe.stalled.load(), samples);
    }
    else
      EXPECT_EQ(probe.delivered.load(), 96u); // 1 ms at 48 kHz, two channels

    std::jthread closer;
    std::atomic<bool> closed{false};
    bool beforeReset = false;
    if (!back)
    {
      const double begin = NowMs();
      closer = std::jthread([&] { player.CloseFile(); closed = true; });
      if (late)
      {
        // After StopThread, CloseAllStreams has already emptied the lists.
        EXPECT_TRUE(WaitFor([&] { return player.Stopping(); }, 1000));
        EXPECT_FALSE(closed.load());
        probe.release = true;
      }
      beforeReset = WaitFor([&] { return closed.load(); }, 1000);
      printf("  closed %d after %.1f ms, suspended %d, decoder releases %u, saved %u\n",
             beforeReset, NowMs() - begin, m_ae->IsSuspended(),
             g_decodersClosed.load() - closedBefore, callback.saved.load());
      EXPECT_TRUE(beforeReset);
      if (!late)
      {
        EXPECT_TRUE(m_ae->IsSuspended());
        EXPECT_EQ(probe.delivered.load(), samples);
        EXPECT_GE(Logged("the stream is freed when it is back") - freedBefore, 1u);
      }
      EXPECT_EQ(g_decodersClosed.load() - closedBefore, next || cue ? 2u : 1u);
      EXPECT_EQ(callback.saved.load(), next || cue ? 1u : 0u);
      EXPECT_EQ(callback.started.load(), next || cue ? 1u : 0u);
      EXPECT_EQ(callback.queue.load(), cue ? 1u : 0u);
      EXPECT_EQ(callback.ended.load(), 0u);
    }

    // Always give the display back, including on the failing implementation.
    // A failed expectation above must not leave a blocked worker behind.
    probe.release = true;
    if (!late)
    {
      m_ae->OnResetDisplay();
      EXPECT_TRUE(WaitFor([&] { return !m_ae->IsSuspended(); }, 3000));
    }
    if (reader.joinable())
      reader.join();
    if (closer.joinable())
      closer.join();
    EXPECT_FALSE(probe.expired.load());
    EXPECT_EQ(requests, cue ? 2u : 1u);
    m_recording->afterMake = {};
    if (back)
    {
      EXPECT_TRUE(WaitFor([&] { return Heard(); }, 3000));
      EXPECT_EQ(callback.started.load(), 1u);
      EXPECT_EQ(callback.queue.load(), 0u);
      EXPECT_EQ(g_decodersClosed.load(), closedBefore);
      unsigned int rate = 0;
      const auto heard = MusicPlayed(Device::Get().Pieces(), rate);
      EXPECT_EQ(rate, RATE);
      EXPECT_GE(heard.size(), 128u);
      double error = 0;
      for (size_t n = 0; n < std::min<size_t>(128, heard.size()); ++n)
        error = std::max(error, std::abs(heard[n].n - n));
      printf("  first frames after display reset: %zu, largest error %.4f\n", heard.size(), error);
      EXPECT_LE(error, 0.125);
      EXPECT_TRUE(player.CloseFile());
    }
    EXPECT_EQ(callback.errors.load(), 0u);
    EXPECT_EQ(g_decodersClosed.load() - closedBefore, next || cue ? 2u : 1u);
    if (!HasFailure())
    {
      const unsigned int streams = next || cue ? 2 : 1;
      EXPECT_TRUE(WaitFor([&] { return Logged("audio stream deleted") >= deletesBefore + streams; }, 3000));
      EXPECT_EQ(Logged("audio stream deleted") - deletesBefore, streams);
      Device::Get().Clear();
      const auto started = callback.started.load();
      ASSERT_TRUE(player.OpenFile(CFileItem("after.test"), CPlayerOptions{}));
      EXPECT_TRUE(WaitFor([&] { return Heard(); }, 3000));
      EXPECT_EQ(callback.started.load(), started + 1);
      EXPECT_TRUE(player.CloseFile());
      EXPECT_EQ(g_decodersClosed.load() - closedBefore, streams + 1);
    }
  }
};

TEST_F(MusicFill, CloseDuringOpenWithDisplayAway)
{
  DuringFill(Case::Start);
}

TEST_F(MusicFill, CloseWhilePrimingNextSong)
{
  DuringFill(Case::Next);
}

TEST_F(MusicFill, CloseWhileReopeningCueOnPlayerThread)
{
  DuringFill(Case::Cue);
}

TEST_F(MusicFill, CloseAfterLastPacketBeforePublication)
{
  DuringFill(Case::LastPacket);
}

TEST_F(MusicFill, DisplayReturnsWithoutClose)
{
  DuringFill(Case::Back);
}

TEST_F(MusicFill, NaturalEndOfShortSource)
{
  Listener callback;
  Player player(callback);
  callback.player = &player;
  CFileItem item("eof.test");
  item.SetProperty("test_eof", true);
  ASSERT_TRUE(player.OpenFile(item, CPlayerOptions{}));
  EXPECT_TRUE(WaitFor([&] { return callback.ended.load() && Heard(); }, 4000));
  EXPECT_TRUE(player.CloseFile());
  EXPECT_EQ(callback.queue.load(), 1u);
  EXPECT_EQ(callback.started.load(), 1u);
  EXPECT_EQ(callback.saved.load(), 1u);
  EXPECT_EQ(callback.ended.load(), 1u);
  EXPECT_EQ(callback.errors.load(), 0u);
}
