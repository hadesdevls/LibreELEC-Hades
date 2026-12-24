// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The filters that the user chose, in the whole engine: what the device gets each time that it opens
#include "engine.h"
#include "cores/AudioEngine/Utils/AEPeqOutput.h"
#include "cores/AudioEngine/Utils/AEPeqStore.h"

#include <algorithm>
#include <map>

struct Equalizer : EngineTest
{
  // As when the user applies the filters of a file.
  void Apply(const std::string& text)
  {
    using namespace AE::PEQ;
    auto file = Import(text);
    ASSERT_TRUE(std::holds_alternative<Filters>(file));
    auto& control = Engine().Equalizer();
    ASSERT_TRUE(control.Set(control.Get().session,
                            {std::make_shared<const Filters>(std::move(std::get<Filters>(file))), true}));
  }
  ActiveAE::CActiveAE& Engine() { return *m_ae; }

  void Play(unsigned int rate, AEStdChLayout layout, int ms)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = rate;
    f.m_channelLayout = CAEChannelInfo(layout);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    const unsigned int channels = f.m_channelLayout.Count(), frames = rate / 100;
    std::vector<float> data(frames * channels, 0.5f);
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < data.size() * sizeof(float))
        std::this_thread::sleep_for(5ms);
      else
        m_stream->AddData(planes, 0, frames, nullptr);
    }
  }
  void Stop()
  {
    m_stream->Flush();
    m_stream.reset();
    Device::Get().Clear();
  }
  struct Levels
  {
    float loudest{0}, first{0}, last{0}; // the first and the last sample that sound
  };
  static Levels Level(unsigned int rate)
  {
    Levels heard;
    for (const Piece& p : Device::Get().Pieces())
      if (!p.raw && p.rate == rate)
        for (size_t i = 0; i + 4 <= p.data.size(); i += 4)
        {
          float value;
          memcpy(&value, &p.data[i], 4);
          heard.loudest = std::max(heard.loudest, std::abs(value));
          if (std::abs(value) <= 0.01f)
            continue;
          if (heard.first == 0)
            heard.first = value;
          heard.last = value;
        }
    return heard;
  }
  // The largest step between two samples of the first speaker, where the sound
  // is continuous. The engine can add silence on a loaded computer.
  static double LargestStep()
  {
    double largest = 0;
    bool joined = false;
    float last = 0;
    for (const Piece& p : Device::Get().Pieces())
    {
      if (!Sounds(p))
      {
        joined = false;
        continue;
      }
      for (size_t i = 0; i + 4 <= p.data.size(); i += p.frameSize)
      {
        float value;
        memcpy(&value, &p.data[i], 4);
        if (joined)
          largest = std::max(largest, std::abs(static_cast<double>(value) - last));
        joined = true;
        last = value;
      }
    }
    return largest;
  }
  static constexpr float LOWERED = 0.250594f; // 0.5 at -6 dB
};

// The choice outlives every output: it is made before any, and it is there at
// another rate, with other speakers, after the device closed and after sleep.
TEST_F(Equalizer, EveryOpeningPlaysTheFilters)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB\nFilter: ON PK Fc 8000 Hz Gain -3 dB Q 1"));
  auto& control = Engine().Equalizer();
  for (const auto& [rate, layout] :
       {std::pair{48000u, AE_CH_LAYOUT_2_0}, std::pair{96000u, AE_CH_LAYOUT_5_1},
        std::pair{44100u, AE_CH_LAYOUT_2_0}, std::pair{48000u, AE_CH_LAYOUT_7_1}})
  {
    SCOPED_TRACE(rate);
    ASSERT_NO_FATAL_FAILURE(Play(rate, layout, 400));
    EXPECT_NEAR(LOWERED, Level(rate).last, 0.001);
    const auto state = control.Get();
    ASSERT_TRUE(state.output);
    EXPECT_EQ(rate, state.output->sampleRate);
    EXPECT_EQ(CAEChannelInfo(layout).Count(), state.output->speakers.size());
    Stop();
  }
  MakePcm(false);
  FeedPcm(300);
  m_ae->Suspend();
  std::this_thread::sleep_for(100ms);
  m_ae->Resume();
  Device::Get().Clear();
  FeedPcm(600);
  EXPECT_NEAR(LOWERED, Level(48000).last, 0.001);
  EXPECT_LT(Level(48000).loudest, 0.3f);
}

// The sink opens the device again by itself after a pause that closed it.
TEST_F(Equalizer, ADeviceClosedWhileIdleComesBackWithTheFilters)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB"));
  MakePcm(true);
  FeedPcm(200);
  auto& device = Device::Get();
  ASSERT_TRUE(WaitFor(
      [&] {
        std::lock_guard<std::mutex> lock(device.lock);
        return device.opens > 0 && !device.open;
      },
      2500));
  m_stream->Resume();
  ASSERT_TRUE(WaitFor([&] { return Heard(); }, 2500));
  FeedPcm(300);
  EXPECT_LT(Level(48000).loudest, 0.3f);
  EXPECT_NEAR(LOWERED, Level(48000).last, 0.001);
}

// On, another file, off and undo, one after another, in the middle of a tone of
// 101 Hz. Its own largest step is 0.0033, and such a change at once is 0.1.
TEST_F(Equalizer, ChangesWhileItPlaysDoNotClick)
{
  MakePcm(false);
  auto& control = Engine().Equalizer();
  const auto session = control.Get().session;
  size_t frame = 0;
  std::vector<float> data(480 * 2);
  const double end = NowMs() + 1500;
  int changes = 0;
  double next = NowMs() + 200;
  while (NowMs() < end)
  {
    if (NowMs() >= next && changes < 4)
    {
      next += 200;
      if (changes == 0)
        ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB\nFilter: ON LSC Fc 105 Hz Gain -3 dB Q 0.7"));
      else if (changes == 1)
        ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -20 dB"));
      else if (changes == 2)
        ASSERT_TRUE(control.Set(session, {control.Get().choice.filters, false}));
      else
        ASSERT_TRUE(control.Undo(session));
      ++changes;
    }
    if (m_stream->GetSpace() < data.size() * sizeof(float))
    {
      std::this_thread::sleep_for(5ms);
      continue;
    }
    for (size_t i = 0; i < 480; ++i, ++frame)
      data[2 * i] = data[2 * i + 1] =
          static_cast<float>(0.25 * std::sin(2 * M_PI * 101 * static_cast<double>(frame) / 48000));
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
    m_stream->AddData(planes, 0, 480, nullptr);
  }
  EXPECT_EQ(4, changes);
  const double step = LargestStep();
  EXPECT_GT(step, 0.0032);
  EXPECT_LT(step, 0.0034);
}

// After a restart, the engine is a new one and the file with the filters may be gone.
TEST_F(Equalizer, ARestartPlaysTheSavedFilters)
{
  using namespace AE::PEQ;
  const auto file = TestFile("equalizer.txt");
  ASSERT_TRUE(SaveChoice(file, {}));
  ASSERT_NO_FATAL_FAILURE(Apply("Filter: ON LSC Fc 105 Hz Gain 6 dB Q 0.7"));
  const auto chosen = Engine().Equalizer().Get().choice;
  ASSERT_TRUE(SaveChoice(file, chosen));
  ASSERT_NO_FATAL_FAILURE(Play(48000, AE_CH_LAYOUT_2_0, 400));
  const auto before = Level(48000);
  Stop();
  EngineTest::TearDown();
  EngineTest::SetUp();
  auto saved = LoadChoice(file);
  ASSERT_TRUE(saved.choice.filters);
  EXPECT_DOUBLE_EQ(chosen.filters->loweredDb, saved.choice.filters->loweredDb);
  auto& control = Engine().Equalizer();
  ASSERT_TRUE(control.Restore(control.Get().session, std::move(saved.choice)));
  ASSERT_NO_FATAL_FAILURE(Play(48000, AE_CH_LAYOUT_2_0, 400));
  const auto after = Level(48000);
  EXPECT_LT(after.first, 0.3f);
  EXPECT_NEAR(before.last, after.last, 1.e-4);
  EXPECT_NEAR(0.5f, after.last, 0.01);
  EXPECT_TRUE(SaveChoice(file, {}));
}

// A user who signs out takes the filters along.
TEST_F(Equalizer, TheNextUserStartsWithoutFilters)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB"));
  ASSERT_NO_FATAL_FAILURE(Play(48000, AE_CH_LAYOUT_2_0, 400));
  EXPECT_NEAR(LOWERED, Level(48000).last, 0.001);
  Stop();
  Engine().Equalizer().Leave();
  ASSERT_NO_FATAL_FAILURE(Play(48000, AE_CH_LAYOUT_2_0, 400));
  EXPECT_NEAR(0.5f, Level(48000).first, 0.001);
  EXPECT_NEAR(0.5f, Level(48000).last, 0.001);
}

TEST_F(Equalizer, PassthroughKeepsItsBytes)
{
  ASSERT_NO_FATAL_FAILURE(Apply("Preamp: -6 dB"));
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_EAC3;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = 6;
  f.m_streamInfo.m_repeat = 1;
  m_stream = m_ae->MakeStream(f, 0);
  ASSERT_TRUE(m_stream);
  std::vector<uint8_t> packet(1792, 0x55);
  const double end = NowMs() + 500;
  while (NowMs() < end)
  {
    const uint8_t* planes[1] = {packet.data()};
    IAEStream::ExtData ext;
    if (!m_stream->AddData(planes, 0, packet.size(), &ext))
      std::this_thread::sleep_for(1ms);
  }
  EXPECT_FALSE(Engine().Equalizer().Get().output);
  size_t bursts = 0;
  for (const Piece& p : Device::Get().Pieces())
    if (p.raw && Sounds(p))
    {
      ++bursts;
      const auto payload = std::count(p.data.begin(), p.data.end(), 0x55);
      EXPECT_GE(payload, 1792);
      EXPECT_EQ(0, payload % 1792);
    }
  EXPECT_GT(bursts, 1u);
}

// Two outputs, a television on HDMI and a USB sound card, and a third one that is
// only "the default one" and that says who plays, as PulseAudio.
namespace
{
const KODI::UTILS::DisplayIdentity LG{0x1E6D, 0xC0A0, "LG TV SSCR2", ""};
std::atomic<bool> g_tvOn{true};
std::mutex g_lock;
AEPlayedOutput g_played;
std::map<std::string, double> g_opened; // when each one last opened

struct SinkOfOutputs : FakeSink
{
  bool Initialize(AEAudioFormat& format, std::string& device) override
  {
    const std::string name = device;
    if (!FakeSink::Initialize(format, device))
      return false;
    std::lock_guard<std::mutex> l(g_lock);
    g_opened[name] = NowMs();
    m_played = name == "Default" ? g_played : AEPlayedOutput{};
    return true;
  }
  AEPlayedOutput GetPlayedOutput() const override { return m_played; }
  AEPlayedOutput m_played;
};

void ListOutputs(AEDeviceInfoList& list, bool force)
{
  for (const std::string name : {"hdmi", "usb", "Default"})
  {
    AEDeviceInfoList one;
    FillDevice(one, force);
    one[0].m_deviceName = name;
    one[0].m_displayName = name == "Default" ? name : name + " sound";
    one[0].m_displayNameExtra = "Bluetooth Audio";
    if (name == "hdmi")
    {
      one[0].m_deviceType = AE_DEVTYPE_HDMI;
      one[0].m_display = g_tvOn ? CAEDeviceInfo::Display::PRESENT : CAEDeviceInfo::Display::ABSENT;
      if (g_tvOn)
        one[0].m_displayIdentity = LG;
    }
    list.push_back(one[0]);
  }
}
} // namespace

struct EqualizerOutputs : Equalizer
{
  void SetUp() override
  {
    EngineTest::SetUp();
    m_ae->Shutdown();
    g_tvOn = true;
    g_played = {};
    g_opened.clear();
    Use("hdmi");
    AE::CAESinkFactory::ClearSinks();
    AE::AESinkRegEntry entry;
    entry.sinkName = "FAKE";
    entry.createFunc = [](std::string& device, AEAudioFormat& format) -> std::unique_ptr<IAESink>
    {
      auto sink = std::make_unique<SinkOfOutputs>();
      if (!sink->Initialize(format, device))
        return nullptr;
      return sink;
    };
    entry.enumerateFunc = ListOutputs;
    AE::CAESinkFactory::RegisterSink(entry);
  }
  // (an output is chosen before the engine starts, or with a change of the settings)
  void Start()
  {
    m_ae = std::make_unique<ActiveAE::CActiveAE>();
    m_ae->Start();
  }
  static void Use(const std::string& name)
  {
    auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, "FAKE:" + name);
    s->SetString(CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE, "FAKE:" + name);
  }
  void Restore(AE::PEQ::Control::Own own)
  {
    auto& control = Engine().Equalizer();
    ASSERT_TRUE(control.Restore(control.Get().session, Lower(6), std::move(own)));
  }
  static AE::PEQ::Choice Lower(int db)
  {
    using namespace AE::PEQ;
    return {std::make_shared<const Filters>(
                std::get<Filters>(Import("Preamp: -" + std::to_string(db) + " dB"))),
            true};
  }
  // The loudest sample that an output was given since a time.
  static float Loudest(double since)
  {
    float loudest = 0;
    for (const Piece& p : Device::Get().Pieces())
      if (!p.raw && p.writtenAt >= since)
        for (size_t i = 0; i + 4 <= p.data.size(); i += 4)
        {
          float value;
          memcpy(&value, &p.data[i], 4);
          loudest = std::max(loudest, std::abs(value));
        }
    return loudest;
  }
  static double Opened(const std::string& name)
  {
    std::lock_guard<std::mutex> l(g_lock);
    const auto at = g_opened.find(name);
    return at == g_opened.end() ? 0 : at->second;
  }
  static AE::PEQ::Place Tv() { return AE::PEQ::PlaceOf("FAKE:hdmi", "", LG); }
};

// A film goes from the television to the sound card and back. No output gets a
// single sample with the filters of the other one, which are the loud ones here.
TEST_F(EqualizerOutputs, EachOutputPlaysItsOwnWhileAFilmChangesOutput)
{
  Start();
  const auto usb = AE::PEQ::PlaceOf("FAKE:usb", "", {});
  ASSERT_NO_FATAL_FAILURE(Restore({{usb.key, Lower(20)}}));
  MakePcm(false);
  FeedPcm(400);
  auto& control = Engine().Equalizer();
  EXPECT_EQ("LG TV SSCR2", control.Get().place.name);
  EXPECT_FALSE(control.Get().own);
  EXPECT_NEAR(LOWERED, Loudest(0), 0.001);

  for (const std::string name : {"usb", "hdmi", "usb"})
  {
    SCOPED_TRACE(name);
    const double before = NowMs();
    Use(name);
    m_ae->DeviceChange();
    FeedPcm(900);
    const double opened = Opened(name);
    ASSERT_GT(opened, before);
    EXPECT_NEAR(name == "usb" ? 0.05f : LOWERED, Loudest(opened), 0.001);
    EXPECT_EQ(name == "usb", control.Get().own);
  }
  EXPECT_EQ("usb sound", control.Get().place.name);
}

// The television turns on, or says who it is, with the output already open and a
// tone playing: it stays open, and the filters change in a short fade.
TEST_F(EqualizerOutputs, ADisplayThatIsKnownLaterGetsItsOwnWithoutAClick)
{
  g_tvOn = false;
  Start();
  ASSERT_NO_FATAL_FAILURE(Restore({{Tv().key, Lower(20)}}));
  MakePcm(false);
  size_t frame = 0;
  std::vector<float> data(480 * 2);
  const double start = NowMs();
  bool on = false;
  int opens = 0;
  while (NowMs() < start + 1400)
  {
    if (!on && NowMs() >= start + 500)
    {
      on = true;
      opens = Device::Get().Opens();
      EXPECT_FALSE(Engine().Equalizer().Get().own);
      g_tvOn = true;
      m_ae->DeviceCountChange("FAKE");
    }
    if (m_stream->GetSpace() < data.size() * sizeof(float))
    {
      std::this_thread::sleep_for(5ms);
      continue;
    }
    for (size_t i = 0; i < 480; ++i, ++frame)
      data[2 * i] = data[2 * i + 1] =
          static_cast<float>(0.25 * std::sin(2 * M_PI * 101 * static_cast<double>(frame) / 48000));
    const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
    m_stream->AddData(planes, 0, 480, nullptr);
  }
  EXPECT_EQ(opens, Device::Get().Opens());
  EXPECT_TRUE(Engine().Equalizer().Get().own);
  EXPECT_NEAR(0.25f * 0.501187f, Loudest(0), 0.001);
  EXPECT_NEAR(0.025f, Loudest(start + 1200), 0.001);
  // (the largest step of the tone at -6 dB is 0.00166)
  EXPECT_LT(LargestStep(), 0.0018);
}

// Bluetooth is always the same device: the filters are of the headphones that play.
TEST_F(EqualizerOutputs, TheDefaultOneIsWhoeverPlays)
{
  Use("Default");
  g_played = {"sink.phones", "Headphones"};
  Start();
  const auto phones = AE::PEQ::PlaceOf("FAKE:Default", "", {}, "sink.phones", "Headphones");
  ASSERT_NO_FATAL_FAILURE(Restore({{phones.key, Lower(20)}}));
  MakePcm(false);
  FeedPcm(400);
  auto& control = Engine().Equalizer();
  EXPECT_EQ(phones, control.Get().place);
  EXPECT_NEAR(0.05f, Loudest(0), 0.001);
  {
    std::lock_guard<std::mutex> l(g_lock);
    g_played = {"sink.speaker", "Speaker"};
  }
  m_ae->DeviceChange();
  FeedPcm(900);
  EXPECT_EQ("Speaker", control.Get().place.name);
  EXPECT_FALSE(control.Get().own);
  EXPECT_NEAR(LOWERED, Loudest(Opened("Default")), 0.001);
}

// During passthrough the menu still shows the filters of the output for PCM, also
// where the bursts go to another one.
TEST_F(EqualizerOutputs, PassthroughOnAnotherOutputDoesNotChangeWhoseTheyAre)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetString(
      CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE, "FAKE:usb");
  Start();
  ASSERT_NO_FATAL_FAILURE(Restore({{Tv().key, Lower(20)}}));
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = 48000;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  f.m_streamInfo.m_type = CAEStreamInfo::STREAM_TYPE_EAC3;
  f.m_streamInfo.m_sampleRate = 48000;
  f.m_streamInfo.m_channels = 6;
  f.m_streamInfo.m_repeat = 1;
  m_stream = m_ae->MakeStream(f, 0);
  ASSERT_TRUE(m_stream);
  ASSERT_TRUE(WaitFor([] { return Opened("usb") > 0; }, 2500));
  std::this_thread::sleep_for(100ms);
  const auto state = Engine().Equalizer().Get();
  EXPECT_FALSE(state.output);
  EXPECT_EQ(Tv(), state.place);
  EXPECT_TRUE(state.own);
}
