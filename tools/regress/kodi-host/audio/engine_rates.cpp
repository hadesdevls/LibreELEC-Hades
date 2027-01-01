// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Point 30 (issue #39), Kodi's half: PCM at a rate that the display declares for LPCM, on an HDMI
// output whose device offers more rates (the HDA HDMI codec offers those of every declared format,
// and, with linux-9870, the rates of the link of E-AC-3, TrueHD and DTS-HD). The simulated device
// opens at any rate it is asked for, as ALSA does at a rate the codec offers. Built with the code
// before and after the change (the field of the display's rates is set only where it exists).
#include "engine.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/AudioPcmSource.h"

#include <algorithm>
#include <iterator>

namespace
{
template<class T>
void SetPcmRates(T& info, unsigned int rates)
{
  if constexpr (requires { info.m_maxPcmRates; })
    info.m_maxPcmRates = rates;
}
} // namespace

struct Rates : EngineTest
{
  Rates() { m_hdmi = true; }

  // a display that is there, with audio data: LPCM 2 channels of 24 bits at these rates
  static void Display(unsigned int rates)
  {
    DeviceExtra() = [rates](CAEDeviceInfo& info)
    {
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 8;
      info.m_maxPcmBits = 24;
      info.m_maxAc3Channels = 6;
      info.m_maxEac3Channels = 8;
      SetPcmRates(info, rates);
    };
  }
  // each test: the display's LPCM rates and "Limit PCM to what the display declares", before the
  // engine starts and lists the device
  void SetUp() override
  {
    const std::string name = testing::UnitTest::GetInstance()->current_test_info()->name();
    const unsigned int rates = name.find("Of96k") != std::string::npos            ? 0x7f
                               : name.find("WithoutAudioData") != std::string::npos ? 0
                                                                                    : HISENSE;
    Display(rates);
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, name.find("LimitOff") == std::string::npos);
    EngineTest::SetUp();
  }
  void TearDown() override
  {
    EngineTest::TearDown();
    DeviceExtra() = nullptr;
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  }
  // a Hisense TV of the reports (2026-10-17): LPCM at 32, 44.1 and 48 kHz; DTS-HD at 44.1 to 192 kHz
  static constexpr unsigned int HISENSE = 0x07;
  void Pcm(unsigned int rate,
           int ms,
           AEStdChLayout layout = AE_CH_LAYOUT_2_0,
           CAEStreamInfo::PcmSource source = CAEStreamInfo::PcmSource::OTHER)
  {
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = rate;
    f.m_streamInfo.m_pcmSource = source;
    f.m_channelLayout = CAEChannelInfo(layout);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    FeedRate(rate, f.m_channelLayout.Count(), ms);
  }
  void FeedRate(unsigned int rate, unsigned int channels, int ms, float sample = 0.5f)
  {
    const unsigned int frames = rate / 100;
    std::vector<float> data(frames * channels, sample);
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {reinterpret_cast<uint8_t*>(data.data())};
      if (m_stream->GetSpace() < data.size() * sizeof(float))
      {
        std::this_thread::sleep_for(5ms);
        continue;
      }
      m_stream->AddData(planes, 0, frames, nullptr);
    }
  }
  void Eac3(int ms)
  {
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
    const double end = NowMs() + ms;
    while (NowMs() < end)
    {
      const uint8_t* planes[1] = {packet.data()};
      IAEStream::ExtData ext;
      unsigned done = 0;
      while (done < packet.size() && NowMs() < end)
      {
        done += m_stream->AddData(planes, done, packet.size() - done, &ext);
        if (done < packet.size())
          std::this_thread::sleep_for(1ms);
      }
    }
  }
  static AEAudioFormat Opened()
  {
    Device& d = Device::Get();
    std::lock_guard<std::mutex> l(d.lock);
    return d.format;
  }
  void Report(const char* what)
  {
    const AEAudioFormat f = Opened();
    printf("RATES %s: the output is open for %s at %u Hz in %u channels; heard %d\n", what,
           f.m_dataFormat == AE_FMT_RAW || (f.m_channelLayout.Count() > 0 &&
                                            f.m_channelLayout[0] == AE_CH_RAW)
               ? "RAW"
               : "PCM",
           f.m_sampleRate, f.m_channelLayout.Count(), Heard() ? 1 : 0);
  }
};

TEST_F(Rates, Pcm96kToADisplayOf48k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(48000u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

TEST_F(Rates, Pcm192kToADisplayOf48k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(192000, 800);
  Report("192 kHz, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(48000u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

// what does not change
TEST_F(Rates, Pcm44kAsItIs)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(44100, 800);
  Report("44.1 kHz, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(44100u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

// an LG C5 that declares LPCM at 32 to 192 kHz
TEST_F(Rates, Pcm96kToADisplayOf96k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display of LPCM up to 192 kHz, limit on");
  EXPECT_EQ(96000u, Opened().m_sampleRate);
}

TEST_F(Rates, Pcm96kWithLimitOff)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display of LPCM up to 48 kHz, limit off");
  EXPECT_EQ(96000u, Opened().m_sampleRate);
}

TEST_F(Rates, Pcm96kWithoutAudioData)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Pcm(96000, 800);
  Report("96 kHz, display without audio data, limit on");
  EXPECT_EQ(96000u, Opened().m_sampleRate);
}

TEST_F(Rates, Eac3PassthroughAt192k)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  Eac3(800);
  Report("E-AC-3 passthrough, display of LPCM up to 48 kHz, limit on");
  EXPECT_EQ(192000u, Opened().m_sampleRate);
  EXPECT_TRUE(Heard());
}

// Issue #72. The same setting requests a PCM rate in Fixed and limits the rate
// on S/PDIF in other modes. Observe the bytes played by the device as well as
// the format negotiated when it opened. The link can carry 192 kHz for E-AC-3
// even when the receiver does not declare it for PCM.
struct SelectedRate : Rates
{
  std::atomic<unsigned int> rates{0x7f};
  bool offers176{true};

  void SetUp() override
  {
    DeviceExtra() = [this](CAEDeviceInfo& info)
    {
      if (!m_hdmi)
      {
        info.m_deviceType = AE_DEVTYPE_IEC958;
        info.m_channels = CAEChannelInfo(AE_CH_LAYOUT_2_0);
        return;
      }
      const auto mask = rates.load();
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 8;
      info.m_maxPcmBits = 24;
      info.m_maxEac3Channels = 8;
      SetPcmRates(info, mask);
      if (!offers176)
        std::erase(info.m_sampleRates, 176400u);
    };
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    EngineTest::SetUp();
  }

  void Select(int mode, AEStdChLayout layout = AE_CH_LAYOUT_2_0)
  {
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CHANNELS, layout);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 176400);
    s->SetInt(CSettings::SETTING_AUDIOOUTPUT_CONFIG, mode);
    m_ae->OnSettingsChange();
    EXPECT_EQ(!m_hdmi || mode == AE_CONFIG_FIXED,
              m_ae->IsSettingVisible(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE));
    EXPECT_EQ(mode != AE_CONFIG_FIXED,
              m_ae->IsSettingVisible(CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGH));
  }

  // A drain finishes at the stream, while the sink can still have PCM
  // queued. Check the tail as PCM until the first IEC write (even a pause).
  // Require real sound after that boundary and no return to PCM.
  void CheckPlayed(double since, unsigned int rate, unsigned int channels, bool raw)
  {
    const auto f = Opened();
    EXPECT_EQ(rate, f.m_sampleRate);
    EXPECT_EQ(channels, f.m_channelLayout.Count());
    const auto now = NowMs();
    unsigned int heard = 0;
    bool switched = false;
    double pcmEnd = 0;
    for (const Piece& p : Device::Get().Pieces())
    {
      if (p.writtenAt < since)
        continue;
      if (raw && !switched && !p.raw)
      {
        ASSERT_EQ(176400u, p.rate);
        ASSERT_EQ(8u, p.frameSize);
        if (Sounds(p))
          pcmEnd = p.playsAt + p.ms;
        continue;
      }
      switched |= p.raw;
      ASSERT_EQ(raw, p.raw);
      if (!Sounds(p))
        continue;
      ASSERT_EQ(rate, p.rate);
      ASSERT_EQ(channels * (raw ? 2u : 4u), p.frameSize);
      if (raw)
      {
        ASSERT_GE(p.playsAt, pcmEnd);
        ASSERT_GE(p.data.size(), 6u);
        ASSERT_EQ(0x15, p.data[4] & 0x1f); // IEC 61937 E-AC-3
      }
      if (p.playsAt <= now)
        ++heard;
    }
    EXPECT_GT(heard, 0u);
    EXPECT_EQ(176400, CServiceBroker::GetSettingsComponent()->GetSettings()->GetInt(
                          CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE));
    printf("Selected 176400, opened %u Hz, %u channels, %u audible %s buffers\n",
           f.m_sampleRate, f.m_channelLayout.Count(), heard, raw ? "IEC" : "PCM");
  }

  void CheckPcm(unsigned int input, unsigned int output, AEStdChLayout layout = AE_CH_LAYOUT_2_0)
  {
    const double since = NowMs();
    ASSERT_NO_FATAL_FAILURE(Pcm(input, 800, layout));
    CheckPlayed(since, output, CAEChannelInfo(layout).Count(), false);
  }
};

TEST_F(SelectedRate, FixedHalves352kAndAutoAllowsPassthroughAgain)
{
  Select(AE_CONFIG_FIXED);
  ASSERT_NO_FATAL_FAILURE(CheckPcm(352800, 176400));
  m_stream->Drain(true);
  m_stream.reset();
  Select(AE_CONFIG_AUTO);
  const double since = NowMs();
  ASSERT_NO_FATAL_FAILURE(Eac3(800));
  CheckPlayed(since, 192000, 2, true);
}

TEST_F(SelectedRate, FixedRaises44k)
{
  Select(AE_CONFIG_FIXED);
  CheckPcm(44100, 176400);
}

TEST_F(SelectedRate, FixedKeepsSixChannels)
{
  Select(AE_CONFIG_FIXED, AE_CH_LAYOUT_5_1);
  CheckPcm(352800, 176400, AE_CH_LAYOUT_5_1);
}

TEST_F(SelectedRate, AutoUsesTheSourceRateOnHdmi)
{
  Select(AE_CONFIG_AUTO);
  CheckPcm(44100, 44100);
}

struct Receiver48 : SelectedRate
{
  Receiver48()
  {
    rates = HISENSE;
    offers176 = false;
  }
};

TEST_F(Receiver48, FixedFollowsTheReceiverAndKeepsTheSelection)
{
  Select(AE_CONFIG_FIXED);
  CheckPcm(352800, 48000);
}

struct Receiver192 : SelectedRate
{
  Receiver192()
  {
    rates = 0x5f; // 192 but no 176.4 kHz
    offers176 = false;
  }
};

TEST_F(Receiver192, FixedUsesNearestDeclaredRate)
{
  Select(AE_CONFIG_FIXED);
  CheckPcm(352800, 192000);
}

struct OpticalRate : SelectedRate
{
  OpticalRate() { m_hdmi = false; }
};

TEST_F(OpticalRate, AutoCaps352k)
{
  Select(AE_CONFIG_AUTO);
  CheckPcm(352800, 176400);
}

TEST_F(OpticalRate, AutoLeaves44kAlone)
{
  Select(AE_CONFIG_AUTO);
  CheckPcm(44100, 44100);
}

TEST_F(OpticalRate, FixedRaises44k)
{
  Select(AE_CONFIG_FIXED);
  CheckPcm(44100, 176400);
}

// Change the receiver's PCM declaration while leaving the link capable
// of 176.4 kHz. Use the same stream throughout, including when toggling
// the display limit. The saved value must survive all four transitions.
TEST_F(SelectedRate, ReceiverAndLimitChangeDuringPcm)
{
  Select(AE_CONFIG_FIXED);
  ASSERT_NO_FATAL_FAILURE(CheckPcm(352800, 176400));
  const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  auto check = [&](unsigned int rate)
  {
    ASSERT_TRUE(WaitFor([&] { return Opened().m_sampleRate == rate; }, 4000));
    const double since = NowMs();
    FeedRate(352800, 2, 800);
    CheckPlayed(since, rate, 2, false);
  };
  rates = HISENSE;
  m_ae->EldChange(false, false);
  ASSERT_NO_FATAL_FAILURE(check(48000));
  s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  m_ae->OnSettingsChange();
  ASSERT_NO_FATAL_FAILURE(check(176400));
  s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
  m_ae->OnSettingsChange();
  ASSERT_NO_FATAL_FAILURE(check(48000));
  rates = 0x7f;
  m_ae->EldChange(false, false);
  ASSERT_NO_FATAL_FAILURE(check(176400));
}

// A rate for stereo or 16 bits does not also apply to every multichannel mix.
// Keep the link capable of all seven rates unless a test removes one explicitly.
struct PcmProfile : SelectedRate
{
  enum class Profile
  {
    STEREO_HIGH,
    NARROW_HIGH,
    BOTH,
    NARROW_SURROUND,
    ALL,
    LIMITED_LINK,
    AWAY
  };
  explicit PcmProfile(Profile initial = Profile::STEREO_HIGH) : profile(initial) {}
  std::atomic<Profile> profile;
  std::atomic<Profile> listed{Profile::AWAY};

  void SetUp() override
  {
    DeviceExtra() = [this](CAEDeviceInfo& info)
    {
      const auto current = profile.load();
      listed = current;
      if (current == Profile::AWAY)
      {
        info.m_display = CAEDeviceInfo::Display::ABSENT;
        return;
      }
      info.m_display = CAEDeviceInfo::Display::PRESENT;
      info.m_maxPcmChannels = 8;
      info.m_maxPcmBits = 24;
      SetPcmRates(info, 0x7f);
      std::vector<uint8_t> sads{0x0f, 0x07, 0x07, 0x09, 0x78, 0x07};
      if (current == Profile::NARROW_HIGH)
        sads = {0x0f, 0x07, 0x07, 0x0f, 0x78, 0x01};
      else if (current == Profile::BOTH)
        sads = {0x0f, 0x07, 0x07, 0x0f, 0x78, 0x01, 0x09, 0x78, 0x07};
      else if (current == Profile::NARROW_SURROUND)
        sads = {0x0f, 0x07, 0x01, 0x09, 0x7f, 0x07};
      else if (current == Profile::ALL || current == Profile::LIMITED_LINK)
        sads = {0x0f, 0x7f, 0x07};
      if (current == Profile::LIMITED_LINK)
        std::erase(info.m_sampleRates, 176400u);

      info.m_eld.assign(20, 0);
      info.m_eld[0] = 2 << 3;
      info.m_eld[5] = static_cast<uint8_t>((sads.size() / 3) << 4);
      info.m_eld.insert(info.m_eld.end(), sads.begin(), sads.end());
      info.m_eld.resize((info.m_eld.size() + 3) & ~size_t{3});
      info.m_eld[2] = static_cast<uint8_t>((info.m_eld.size() - 4) / 4);
    };
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, true);
    EngineTest::SetUp();
  }
};

TEST_F(PcmProfile, StereoRatesDoNotExtendSurround)
{
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  CheckPcm(352800, 48000, AE_CH_LAYOUT_5_1);
}

TEST_F(PcmProfile, StereoKeepsItsOwnRates)
{
  Select(AE_CONFIG_AUTO);
  CheckPcm(176400, 176400);
}

struct HighIn16 : PcmProfile
{
  HighIn16() : PcmProfile(Profile::NARROW_HIGH) {}
};

TEST_F(HighIn16, KeepThePrecisionOfTheMix)
{
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  CheckPcm(352800, 48000, AE_CH_LAYOUT_5_1);
}

struct SplitPcm : PcmProfile
{
  SplitPcm() : PcmProfile(Profile::BOTH) {}
};

TEST_F(SplitPcm, SeparateChannelAndDepthMatchesDoNotCount)
{
  Select(AE_CONFIG_MATCH, AE_CH_LAYOUT_5_1);
  CheckPcm(192000, 48000, AE_CH_LAYOUT_5_1);
}

TEST_F(SplitPcm, FixedStillChecksTheWholeProfile)
{
  Select(AE_CONFIG_FIXED, AE_CH_LAYOUT_5_1);
  CheckPcm(352800, 48000, AE_CH_LAYOUT_5_1);
}

TEST_F(SplitPcm, LimitOffKeepsTheRequestedFormat)
{
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
      CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  Select(AE_CONFIG_FIXED, AE_CH_LAYOUT_5_1);
  CheckPcm(352800, 176400, AE_CH_LAYOUT_5_1);
}

TEST_F(SplitPcm, PassthroughKeepsItsLinkRate)
{
  Select(AE_CONFIG_AUTO);
  const double since = NowMs();
  ASSERT_NO_FATAL_FAILURE(Eac3(800));
  CheckPlayed(since, 192000, 2, true);
}

struct AllPcm : PcmProfile
{
  AllPcm() : PcmProfile(Profile::ALL) {}
};

TEST_F(AllPcm, AutomaticKeepsTheNearestSupportedRate)
{
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  CheckPcm(352800, 192000, AE_CH_LAYOUT_5_1);
}

TEST_F(AllPcm, ReceiverChangesWithoutAnyChangeInAggregateCapabilities)
{
  Select(AE_CONFIG_FIXED, AE_CH_LAYOUT_5_1);
  ASSERT_NO_FATAL_FAILURE(CheckPcm(352800, 176400, AE_CH_LAYOUT_5_1));
  auto change = [&](Profile next, unsigned int rate)
  {
    profile = next;
    m_ae->EldChange(false, false);
    // While away the expected rate is unchanged. Still require a new listing.
    ASSERT_TRUE(WaitFor([&] { return listed == next && Opened().m_sampleRate == rate; }, 4000));
    const double since = NowMs();
    FeedRate(352800, 6, 800);
    CheckPlayed(since, rate, 6, false);
  };
  ASSERT_NO_FATAL_FAILURE(change(Profile::BOTH, 48000));
  ASSERT_NO_FATAL_FAILURE(change(Profile::AWAY, 48000));
  ASSERT_NO_FATAL_FAILURE(change(Profile::LIMITED_LINK, 192000));
  ASSERT_NO_FATAL_FAILURE(change(Profile::ALL, 176400));
}

struct Surround16 : PcmProfile
{
  Surround16() : PcmProfile(Profile::NARROW_SURROUND) {}
};

TEST_F(Surround16, WideStereoDoesNotPromoteSixChannelsTo24Bits)
{
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  {
    auto& device = Device::Get();
    std::lock_guard<std::mutex> lock(device.lock);
    device.acceptPcm16 = true;
  }
  const double since = NowMs();
  ASSERT_NO_FATAL_FAILURE(Pcm(192000, 800, AE_CH_LAYOUT_5_1));
  const auto f = Opened();
  ASSERT_EQ(48000u, f.m_sampleRate);
  ASSERT_EQ(6u, f.m_channelLayout.Count());
  const auto now = NowMs();
  unsigned int frames = 0;
  for (const auto& piece : Device::Get().Pieces())
  {
    if (piece.writtenAt < since || piece.playsAt > now)
      continue;
    ASSERT_FALSE(piece.raw);
    ASSERT_EQ(48000u, piece.rate);
    ASSERT_EQ(12u, piece.frameSize);
    for (size_t i = 0; i + 12 <= piece.data.size(); i += 12)
    {
      int16_t samples[6];
      std::memcpy(samples, piece.data.data() + i, sizeof(samples));
      if (std::all_of(std::begin(samples), std::end(samples), [](int16_t s) { return s > 8000; }))
        ++frames;
    }
  }
  EXPECT_GT(frames, 4800u);
  EXPECT_EQ(AE_FMT_S16NE, f.m_dataFormat);
}

// What the information of the player says of a stream: its own bits, not those of the words that
// the decoder gives.
TEST(StreamBits, AreThoseOfTheStream)
{
  EXPECT_EQ(24, SourceBits(true, 24, 32)); // TrueHD, DTS-HD MA, FLAC of 24 bits
  EXPECT_EQ(16, SourceBits(true, 16, 32)); // the same in 16
  EXPECT_EQ(16, SourceBits(true, 0, 16)); // the decoder says nothing: whole numbers of 16
  EXPECT_EQ(0, SourceBits(true, 0, 0)); // DSD, given in floating point
  EXPECT_EQ(0, SourceBits(false, 0, 0)); // Dolby Digital, AAC
  EXPECT_EQ(0, SourceBits(false, 24, 32)); // a lossy stream has none, whatever its decoder says
}

// ... and a compressed sound has none, though the container or the decoder says a number: a Matroska
// file says 32 of a Dolby Digital+ track, and the decoder of MP3 gives words of 32.
TEST(StreamBits, OnlyOfACodecThatKeepsSamples)
{
  for (const auto id : {AV_CODEC_ID_TRUEHD, AV_CODEC_ID_MLP, AV_CODEC_ID_FLAC, AV_CODEC_ID_ALAC, AV_CODEC_ID_DTS,
                        AV_CODEC_ID_PCM_S16LE, AV_CODEC_ID_PCM_BLURAY, AV_CODEC_ID_NONE})
    EXPECT_TRUE(KeepsSamples(id)) << id;
  for (const auto id : {AV_CODEC_ID_AC3, AV_CODEC_ID_EAC3, AV_CODEC_ID_AAC, AV_CODEC_ID_MP3, AV_CODEC_ID_OPUS,
                        AV_CODEC_ID_VORBIS})
    EXPECT_FALSE(KeepsSamples(id)) << id;
  // DSD comes as other samples than its own, of one bit, and FFmpeg counts them by eight: no number to tell
  for (const auto id : {AV_CODEC_ID_DSD_LSBF, AV_CODEC_ID_DSD_MSBF, AV_CODEC_ID_DSD_LSBF_PLANAR,
                        AV_CODEC_ID_DSD_MSBF_PLANAR})
  {
    EXPECT_FALSE(KeepsSamples(id)) << id;
    EXPECT_EQ(8, av_get_bits_per_sample(id)) << id;
    EXPECT_EQ(0, SourceBits(KeepsSamples(id), av_get_bits_per_sample(id), 0)) << id;
  }
}

// Audio of the same rate and layout can come from two different sources.
// The option follows the original codec, even across tracks with the same
// decoded format, and remains independent of the rate stored for Fixed.
TEST(PcmIdentity, DecoderAndRateMustBothMatch)
{
  using Source = CAEStreamInfo::PcmSource;
  for (const auto id : {AV_CODEC_ID_DSD_LSBF, AV_CODEC_ID_DSD_MSBF,
                        AV_CODEC_ID_DSD_LSBF_PLANAR, AV_CODEC_ID_DSD_MSBF_PLANAR})
  {
    EXPECT_EQ(Source::DSD64, PcmSourceForRate(id, 352800));
    EXPECT_EQ(Source::OTHER, PcmSourceForRate(id, 705600));
    EXPECT_EQ(Source::OTHER, PcmSourceForRate(id, 0));
  }
  for (const auto id : {AV_CODEC_ID_PCM_S16BE, AV_CODEC_ID_PCM_S24LE, AV_CODEC_ID_PCM_F32LE,
                        AV_CODEC_ID_PCM_S32LE_PLANAR, AV_CODEC_ID_FLAC, AV_CODEC_ID_ALAC})
  {
    EXPECT_EQ(Source::PCM_352, PcmSourceForRate(id, 352800));
    EXPECT_EQ(Source::OTHER, PcmSourceForRate(id, 384000));
    EXPECT_EQ(Source::OTHER, PcmSourceForRate(id, 176400));
  }
  for (const auto id : {AV_CODEC_ID_NONE, AV_CODEC_ID_AAC, AV_CODEC_ID_EAC3,
                        AV_CODEC_ID_PCM_ALAW, AV_CODEC_ID_DTS, AV_CODEC_ID_WAVPACK})
    EXPECT_EQ(Source::OTHER, PcmSourceForRate(id, 352800));
  EXPECT_EQ(Source::OTHER, AEAudioFormat{}.m_streamInfo.m_pcmSource);
}

struct DividedPcm : AllPcm
{
  void TearDown() override
  {
    AllPcm::TearDown();
    SetPreference(0);
  }

  static void SetPreference(int value)
  {
    CServiceBroker::GetSettingsComponent()->GetSettings()->SetInt(
        CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, value);
  }

  unsigned int previousRate{0};
  float signal{0.5f};

  void Play(AVCodecID id, unsigned int expected, unsigned int input = 352800)
  {
    SCOPED_TRACE(testing::Message() << "codec " << id << " at " << input);
    const double since = NowMs();
    AEAudioFormat f;
    f.m_dataFormat = AE_FMT_FLOAT;
    f.m_sampleRate = input;
    f.m_streamInfo.m_pcmSource = PcmSourceForRate(id, input);
    f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_5_1);
    m_stream = m_ae->MakeStream(f, 0);
    ASSERT_TRUE(m_stream);
    FeedRate(input, 6, 500, signal);
    m_stream->Drain(true);
    const auto opened = Opened();
    ASSERT_EQ(expected, opened.m_sampleRate);
    ASSERT_EQ(6u, opened.m_channelLayout.Count());

    // Drain finishes before the device receives the tail. Alternate polarity
    // to identify each track, including when both play at the same rate.
    // The stream can finish while the sink still owns part of the track.
    // Wait for the device clock, keeping the first track's tail in the check.
    ASSERT_TRUE(WaitFor([&] {
      auto& device = Device::Get();
      std::lock_guard<std::mutex> lock(device.lock);
      for (const Piece& p : device.pieces)
      {
        if (p.writtenAt < since || p.raw || p.data.size() < sizeof(float))
          continue;
        float sample;
        std::memcpy(&sample, p.data.data(), sizeof(sample));
        if (sample * signal > 0.05f)
          return p.playsAt + 125.0 <= NowMs();
      }
      return false;
    }, 2000));
    unsigned int current = 0, tail = 0;
    bool reached = false;
    const auto now = NowMs();
    for (const Piece& p : Device::Get().Pieces())
    {
      if (p.writtenAt < since)
        continue;
      ASSERT_FALSE(p.raw);
      if (!Sounds(p))
        continue;
      ASSERT_EQ(6u * sizeof(float), p.frameSize);
      ASSERT_EQ(0u, p.data.size() % p.frameSize);
      for (size_t i = 0; i < p.data.size(); i += p.frameSize)
      {
        float samples[6];
        std::memcpy(samples, &p.data[i], sizeof(samples));
        if (std::fabs(samples[0]) <= 0.01f)
          continue;
        for (float x : samples)
          ASSERT_NEAR(samples[0], x, 0.001f);
        if (samples[0] * signal > 0)
        {
          reached = true;
          ASSERT_EQ(expected, p.rate);
          if (p.playsAt + 1000.0 * (i / p.frameSize) / p.rate <= now)
            ++current;
        }
        else
        {
          ASSERT_FALSE(reached);
          ASSERT_EQ(previousRate, p.rate);
          ++tail;
        }
      }
    }
    printf("Previous track at %u Hz: %u frames. Current track at %u Hz: %u played.\n",
           previousRate, tail, expected, current);
    ASSERT_GT(current, expected / 10);
    EXPECT_EQ(176400, CServiceBroker::GetSettingsComponent()->GetSettings()->GetInt(
                          CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE));
    signal = -signal;
    previousRate = expected;
    m_stream.reset();
  }
};

TEST_F(DividedPcm, OffLeavesBothAtTheNearestRate)
{
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  EXPECT_TRUE(m_ae->IsSettingVisible(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE));
  Play(AV_CODEC_ID_DSD_LSBF_PLANAR, 192000);
  Play(AV_CODEC_ID_PCM_S24LE, 192000);
}

TEST_F(DividedPcm, DsdOnlyAndThenPcmAtTheSameRate)
{
  SetPreference(1);
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  Play(AV_CODEC_ID_DSD_LSBF_PLANAR, 176400);
  Play(AV_CODEC_ID_PCM_S24LE, 192000);
}

TEST_F(DividedPcm, PcmOnlyAndThenDsdAtTheSameRate)
{
  SetPreference(2);
  Select(AE_CONFIG_MATCH, AE_CH_LAYOUT_5_1);
  Play(AV_CODEC_ID_PCM_S24LE, 176400);
  Play(AV_CODEC_ID_DSD_MSBF, 192000);
}

TEST_F(DividedPcm, BothPreserveOtherSourcesAndRates)
{
  SetPreference(3);
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  Play(AV_CODEC_ID_FLAC, 176400);
  Play(AV_CODEC_ID_DSD_MSBF_PLANAR, 176400);
  Play(AV_CODEC_ID_NONE, 192000);
  Play(AV_CODEC_ID_PCM_S32LE, 192000, 384000);
  Play(AV_CODEC_ID_PCM_S32LE, 192000, 192000);
}

TEST_F(DividedPcm, LinkWithout176Uses88ThenFallsBackAfterAReceiverChange)
{
  profile = Profile::LIMITED_LINK;
  SetPreference(3);
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  m_ae->EldChange(false, false);
  ASSERT_TRUE(WaitFor([&] { return listed == Profile::LIMITED_LINK; }, 4000));
  Play(AV_CODEC_ID_DSD_LSBF, 88200);
  profile = Profile::BOTH;
  m_ae->EldChange(false, false);
  ASSERT_TRUE(WaitFor([&] { return listed == Profile::BOTH; }, 4000));
  Play(AV_CODEC_ID_PCM_F32LE, 48000);
}

TEST_F(DividedPcm, ChangingThePreferenceDuringPlaybackAndResuming)
{
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  const auto since = NowMs();
  ASSERT_NO_FATAL_FAILURE(Pcm(352800, 500, AE_CH_LAYOUT_5_1, CAEStreamInfo::PcmSource::DSD64));
  ASSERT_NO_FATAL_FAILURE(CheckPlayed(since, 192000, 6, false));
  auto change = [&](int setting, unsigned int expected)
  {
    SetPreference(setting);
    m_ae->OnSettingsChange();
    ASSERT_TRUE(WaitFor([&] { return Opened().m_sampleRate == expected; }, 4000));
    m_stream->Pause();
    m_stream->Resume();
    const double start = NowMs();
    FeedRate(352800, 6, 700);
    CheckPlayed(start, expected, 6, false);
  };
  ASSERT_NO_FATAL_FAILURE(change(1, 176400));
  ASSERT_NO_FATAL_FAILURE(change(0, 192000));
}

TEST_F(DividedPcm, DoesNotOverrideFixedOrPassthrough)
{
  SetPreference(3);
  Select(AE_CONFIG_FIXED, AE_CH_LAYOUT_5_1);
  const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
  s->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 96000);
  m_ae->OnSettingsChange();
  ASSERT_NO_FATAL_FAILURE(Pcm(352800, 500, AE_CH_LAYOUT_5_1, CAEStreamInfo::PcmSource::PCM_352));
  ASSERT_EQ(96000u, Opened().m_sampleRate);
  m_stream->Drain(true);
  m_stream.reset();
  Select(AE_CONFIG_AUTO);
  ASSERT_NO_FATAL_FAILURE(Pcm(352800, 500, AE_CH_LAYOUT_2_0, CAEStreamInfo::PcmSource::DSD64));
  ASSERT_EQ(176400u, Opened().m_sampleRate);
  m_stream->Drain(true);
  m_stream.reset();
  const double since = NowMs();
  ASSERT_NO_FATAL_FAILURE(Eac3(800));
  CheckPlayed(since, 192000, 2, true);
}

TEST_F(DividedPcm, InvalidPreferenceIsOff)
{
  SetPreference(-1);
  Select(AE_CONFIG_MATCH, AE_CH_LAYOUT_5_1);
  Play(AV_CODEC_ID_DSD_LSBF, 192000);
  SetPreference(7);
  m_ae->OnSettingsChange();
  Play(AV_CODEC_ID_PCM_S24LE, 192000);
}

TEST_F(OpticalRate, NoHdmiPreferenceOnOptical)
{
  const auto prefs = CServiceBroker::GetSettingsComponent()->GetSettings();
  prefs->SetInt(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, 3);
  Select(AE_CONFIG_AUTO);
  EXPECT_FALSE(m_ae->IsSettingVisible(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE));
  prefs->SetInt(CSettings::SETTING_AUDIOOUTPUT_SAMPLERATE, 96000);
  m_ae->OnSettingsChange();
  ASSERT_NO_FATAL_FAILURE(Pcm(352800, 500, AE_CH_LAYOUT_2_0, CAEStreamInfo::PcmSource::DSD64));
  EXPECT_EQ(96000u, Opened().m_sampleRate);
  prefs->SetInt(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, 0);
}

TEST_F(SelectedRate, NoPreferredRateFromAnAggregateMaskAlone)
{
  const auto prefs = CServiceBroker::GetSettingsComponent()->GetSettings();
  prefs->SetInt(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, 3);
  Select(AE_CONFIG_AUTO);
  ASSERT_NO_FATAL_FAILURE(Pcm(352800, 500, AE_CH_LAYOUT_2_0, CAEStreamInfo::PcmSource::PCM_352));
  EXPECT_EQ(192000u, Opened().m_sampleRate);
  prefs->SetInt(CSettings::SETTING_AUDIOOUTPUT_HADESPCMDIVIDE, 0);
}

TEST_F(DividedPcm, NeverForceADivisorWithDisplayLimitsOff)
{
  SetPreference(3);
  CServiceBroker::GetSettingsComponent()->GetSettings()->SetBool(
      CSettings::SETTING_AUDIOOUTPUT_HADESPCMLIMIT, false);
  Select(AE_CONFIG_AUTO, AE_CH_LAYOUT_5_1);
  Play(AV_CODEC_ID_DSD_LSBF, 352800);
}

// Use a different stereo channel for each song. A fade must pass through
// the mixed signal before the second channel is heard alone.
TEST_F(DividedPcm, ASharedOutputStaysAtOneRateDuringACrossfade)
{
  SetPreference(1);
  Select(AE_CONFIG_AUTO);
  AEAudioFormat f;
  f.m_sampleRate = 352800;
  f.m_dataFormat = AE_FMT_FLOAT;
  f.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
  f.m_streamInfo.m_pcmSource = CAEStreamInfo::PcmSource::DSD64;
  m_stream = m_ae->MakeStream(f, 0);
  ASSERT_TRUE(m_stream);
  std::vector<float> left(3528 * 2), right(3528 * 2);
  for (unsigned int n = 0; n < 3528; ++n)
    left[n * 2] = right[n * 2 + 1] = 0.375f;
  auto write = [&](IAEStream& stream, const std::vector<float>& samples)
  {
    if (stream.GetSpace() < samples.size() * sizeof(float))
      return 0u;
    const uint8_t* plane[] = {reinterpret_cast<const uint8_t*>(samples.data())};
    return stream.AddData(plane, 0, 3528, nullptr);
  };
  const auto since = NowMs();
  unsigned int fed = 0;
  ASSERT_TRUE(WaitFor([&] {
    fed += write(*m_stream, left);
    return Heard() && fed >= 105840;
  }, 2500));
  ASSERT_EQ(176400u, Opened().m_sampleRate);
  f.m_streamInfo.m_pcmSource = CAEStreamInfo::PcmSource::PCM_352;
  auto next = m_ae->MakeStream(f, AESTREAM_PAUSED);
  ASSERT_TRUE(next);
  next->SetVolume(0.0f);
  next->Resume();
  next->FadeVolume(0.0f, 1.0f, 400);
  m_stream->FadeVolume(1.0f, 0.0f, 400);
  const auto until = NowMs() + 1400;
  while (NowMs() < until)
  {
    const auto a = write(*m_stream, left);
    const auto b = write(*next, right);
    if (!a && !b)
      std::this_thread::sleep_for(2ms);
  }
  const auto now = NowMs();
  unsigned int first = 0, mixed = 0, last = 0;
  for (const Piece& p : Device::Get().Pieces())
  {
    if (p.writtenAt < since || p.playsAt + p.ms > now || !Sounds(p))
      continue;
    ASSERT_FALSE(p.raw);
    ASSERT_EQ(176400u, p.rate);
    ASSERT_EQ(8u, p.frameSize);
    for (size_t i = 0; i + 8 <= p.data.size(); i += 8)
    {
      float channels[2];
      std::memcpy(channels, &p.data[i], 8);
      if (channels[0] > 0.25f && std::fabs(channels[1]) < 0.01f)
      {
        ASSERT_EQ(0u, last);
        ++first;
      }
      if (channels[0] > 0.05f && channels[1] > 0.05f)
      {
        ASSERT_GT(first, 0u);
        ASSERT_EQ(0u, last);
        ++mixed;
      }
      if (channels[1] > 0.25f && std::fabs(channels[0]) < 0.01f)
      {
        ASSERT_GT(mixed, 0u);
        ++last;
      }
    }
  }
  printf("Crossfade at 176400 Hz, left %u, mixed %u, right %u\n", first, mixed, last);
  EXPECT_GT(first, 8820u);
  EXPECT_GT(mixed, 8820u);
  EXPECT_GT(last, 8820u);
}

// A crossover on an absent speaker must not change the HDMI layout or
// exclude the stereo rates in the display's PCM profile.
TEST_F(DividedPcm, StereoWithSurroundCrossovers)
{
  using namespace AE::SPEAKERS;
  SetPreference(3);
  Select(AE_CONFIG_MATCH, AE_CH_LAYOUT_7_1);
  auto& control = m_ae->Speakers();
  for (const auto group : {Group::COUNT, Group::CENTRE, Group::SIDE, Group::BACK, Group::FRONT})
  {
    SCOPED_TRACE(static_cast<int>(group));
    SpeakerSet set;
    if (group != Group::COUNT)
      set.cuts[static_cast<size_t>(group)] = 80;
    if (group == Group::COUNT)
    {
      ASSERT_TRUE(control.Set(control.Get().session, {}));
    }
    else
    {
      ASSERT_TRUE(control.Set(control.Get().session,
                              {std::make_shared<const SpeakerSet>(set), true}));
    }
    m_ae->OnSettingsChange();
    Device::Get().Clear();
    const auto codec = group == Group::SIDE ? AV_CODEC_ID_PCM_S24LE : AV_CODEC_ID_DSD_LSBF_PLANAR;
    ASSERT_NO_FATAL_FAILURE(Pcm(352800, 600, AE_CH_LAYOUT_2_0, PcmSourceForRate(codec, 352800)));
    const bool sub = group == Group::FRONT;
    const auto output = Opened();
    EXPECT_EQ(176400u, output.m_sampleRate);
    EXPECT_EQ(sub ? 3u : 2u, output.m_channelLayout.Count());
    EXPECT_EQ(sub, output.m_channelLayout.HasChannel(AE_CH_LFE));
    const auto mix = control.Get().output;
    ASSERT_TRUE(mix);
    EXPECT_EQ(sub ? 3u : 2u, mix->speakers.size());
    EXPECT_EQ(AE_CH_FL, mix->speakers.at(0));
    EXPECT_EQ(AE_CH_FR, mix->speakers.at(1));
    if (sub)
      EXPECT_EQ(AE_CH_LFE, mix->speakers.at(2));
    EXPECT_TRUE(Heard());
    m_stream->Flush();
    m_stream.reset();
  }
  ASSERT_TRUE(control.Set(control.Get().session, {}));
  m_ae->OnSettingsChange();
}

TEST_F(PcmProfile, SurroundCrossoverKeepsTheStereoRate)
{
  AE::SPEAKERS::SpeakerSet set;
  set.cuts[static_cast<size_t>(AE::SPEAKERS::Group::CENTRE)] = 80;
  auto& control = m_ae->Speakers();
  ASSERT_TRUE(control.Set(control.Get().session,
                          {std::make_shared<const AE::SPEAKERS::SpeakerSet>(set), true}));
  Select(AE_CONFIG_MATCH, AE_CH_LAYOUT_5_1);

  // Only stereo can go above 48 kHz. The center crossover should be
  // active with 5.0, then inactive for a stereo track on the same output.
  ASSERT_NO_FATAL_FAILURE(Pcm(48000, 600, AE_CH_LAYOUT_5_0));
  EXPECT_TRUE(Opened().m_channelLayout.HasChannel(AE_CH_LFE));
  EXPECT_EQ(6u, Opened().m_channelLayout.Count());
  m_stream->Drain(true);
  m_stream.reset();
  ASSERT_NO_FATAL_FAILURE(Pcm(176400, 600, AE_CH_LAYOUT_2_0));
  EXPECT_EQ(176400u, Opened().m_sampleRate);
  EXPECT_EQ(2u, Opened().m_channelLayout.Count());
  EXPECT_FALSE(Opened().m_channelLayout.HasChannel(AE_CH_LFE));
  EXPECT_TRUE(Heard());
  ASSERT_TRUE(control.Set(control.Get().session, {}));
  m_ae->OnSettingsChange();
}
