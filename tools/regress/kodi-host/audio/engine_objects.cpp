// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// The objects of Dolby Atmos in the headphones: the decoder of Kodi (CDVDAudioCodecFFmpeg with CAudioObjects) and the
// engine, with the tracks of object_scene.py, whose objects are known, and the only two of FATE that have them. Whoever has
// speakers, or did not ask for it, gets the sound of the track to the last bit, as before
#include "engine.h"

#include "DVDCodecs/Audio/DVDAudioCodecFFmpeg.h"
#include "DVDCodecs/DVDCodecs.h"
#include "DVDStreamInfo.h"
#include "cores/FFmpeg.h"
#include "cores/VideoPlayer/HadesSound.h"

#include <complex>
#include <fstream>
#include <optional>
#include <random>

extern "C"
{
#include <libavformat/avformat.h>
}

extern IAE* g_testActiveAE;

// What CDVDStreamInfo asks of cores/FFmpeg.cpp: the extra data of a stream, which these do not have
FFmpegExtraData::~FFmpegExtraData() = default;
FFmpegExtraData& FFmpegExtraData::operator=(const FFmpegExtraData&)
{
  return *this;
}
FFmpegExtraData& FFmpegExtraData::operator=(FFmpegExtraData&&) noexcept
{
  return *this;
}
bool FFmpegExtraData::operator==(const FFmpegExtraData&) const
{
  return true;
}
bool FFmpegExtraData::operator!=(const FFmpegExtraData&) const
{
  return false;
}

namespace
{
constexpr int RATE = 48000;
constexpr int LATE = AE::OBJECTS::DELAY;

struct Packet
{
  std::vector<uint8_t> data;
  double time; // s
};
using Packets = std::vector<Packet>;

// What came out of the decoder: the samples of each channel, and what the headphones hear of the objects beside each one
struct Sound
{
  std::vector<std::vector<uint8_t>> mix;
  std::array<std::vector<float>, 3> heard;
  std::vector<double> late; // of each time that there were objects
  std::vector<std::pair<size_t, std::vector<AE::OBJECTS::Seen>>> seen; // and the samples until then
  double apart = 0; // how far its times are from the samples that came before, s
  size_t frames = 0, sample = 4;
  std::optional<double> first;
};

struct Objects : EngineTest
{
  CProcessInfo m_info;

  void SetUp() override
  {
    EngineTest::SetUp();
    Device::Get().onlyListed = true;
    g_testActiveAE = m_ae.get();
  }
  void TearDown() override
  {
    g_testActiveAE = nullptr;
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL, false);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESOBJECTS, false);
    EngineTest::TearDown();
    Device::Get().onlyListed = false;
    if (HasFailure())
    {
      std::lock_guard<std::mutex> l(TestLogLock());
      for (const auto& [level, line] : TestLog())
        if (line.find("objects") != std::string::npos)
          printf("  log: %s\n", line.c_str());
    }
  }
  void Choose(bool headphones, bool objects)
  {
    const auto s = CServiceBroker::GetSettingsComponent()->GetSettings();
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL, headphones);
    s->SetBool(CSettings::SETTING_AUDIOOUTPUT_HADESOBJECTS, objects);
    m_ae->OnSettingsChange();
    std::this_thread::sleep_for(300ms);
    EXPECT_EQ(headphones && objects, m_ae->PlaysObjects());
  }
  std::unique_ptr<CDVDAudioCodecFFmpeg> Open(AVCodecID id, bool takes = true)
  {
    CDVDStreamInfo hints;
    hints.codec = id;
    hints.channels = 8;
    hints.channellayout = AV_CH_LAYOUT_7POINT1;
    hints.samplerate = RATE;
    CDVDCodecOptions options;
    if (takes)
      options.m_keys.emplace_back("objects", "1");
    auto codec = std::make_unique<CDVDAudioCodecFFmpeg>(m_info);
    return codec->Open(hints, options) ? std::move(codec) : nullptr;
  }
  static Packets TrueHD(const std::string& file)
  {
    std::ifstream f(file, std::ios::binary);
    const std::vector<uint8_t> all((std::istreambuf_iterator<char>(f)), {});
    Packets packets;
    for (size_t at = 0; at + 4 <= all.size();)
    {
      const size_t bytes = ((all[at] & 15U) << 8 | all[at + 1]) * size_t{2};
      if (bytes < 4 || at + bytes > all.size())
        break;
      packets.push_back({{all.begin() + at, all.begin() + at + bytes}, 10 + packets.size() * 40.0 / RATE});
      at += bytes;
    }
    EXPECT_FALSE(packets.empty()) << file;
    return packets;
  }
  static Packets Eac3()
  {
    Packets packets;
    AVFormatContext* fc = nullptr;
    EXPECT_EQ(0, avformat_open_input(&fc, getenv("HADES_EAC3"), nullptr, nullptr));
    AVPacket* p = av_packet_alloc();
    for (; fc && av_read_frame(fc, p) >= 0; av_packet_unref(p))
      packets.push_back({{p->data, p->data + p->size}, 10 + packets.size() * 1536.0 / RATE});
    av_packet_free(&p);
    avformat_close_input(&fc);
    EXPECT_FALSE(packets.empty());
    return packets;
  }
  // Decodes, and plays it where it is asked to
  Sound Decode(CDVDAudioCodecFFmpeg& codec, const Packets& packets, bool play = false, bool ends = true)
  {
    Sound sound;
    const auto take = [&]
    {
      DVDAudioFrame frame{};
      for (codec.GetData(frame); frame.nb_frames > 0; codec.GetData(frame))
      {
        sound.mix.resize(frame.planes);
        sound.sample = static_cast<size_t>(frame.framesize) / (frame.planes > 1 ? 1 : frame.format.m_channelLayout.Count());
        const size_t bytes = frame.nb_frames * static_cast<size_t>(frame.framesize) / frame.planes;
        for (unsigned int i = 0; i < frame.planes; ++i)
          sound.mix[i].insert(sound.mix[i].end(), frame.data[i], frame.data[i] + bytes);
        const double pts = frame.pts / DVD_TIME_BASE;
        if (!sound.first)
          sound.first = pts;
        sound.apart = std::max(sound.apart, std::abs(pts - *sound.first - static_cast<double>(sound.frames) / RATE));
        for (size_t p = 0; p < 3; ++p)
          if (frame.objects)
            sound.heard[p].insert(sound.heard[p].end(), frame.objects.planes[p], frame.objects.planes[p] + frame.nb_frames);
          else
            sound.heard[p].resize(sound.heard[p].size() + frame.nb_frames);
        if (frame.objects)
          sound.late.push_back(frame.objects.late);
        sound.frames += frame.nb_frames;
        if (!frame.objects.seen.empty())
          sound.seen.emplace_back(sound.frames, std::vector(frame.objects.seen.begin(), frame.objects.seen.end()));
        if (play)
          Play(frame);
      }
    };
    for (const Packet& from : packets)
    {
      std::vector<uint8_t> data = from.data;
      data.resize(data.size() + AV_INPUT_BUFFER_PADDING_SIZE);
      DemuxPacket packet;
      packet.pData = data.data();
      packet.iSize = static_cast<int>(from.data.size());
      packet.pts = packet.dts = from.time * DVD_TIME_BASE;
      codec.AddData(packet);
      take();
    }
    if (ends)
    {
      codec.EndOfStream();
      take();
    }
    return sound;
  }
  void Play(DVDAudioFrame& frame)
  {
    if (!m_stream)
    {
      AEAudioFormat format = frame.format;
      format.m_frameSize = frame.framesize;
      m_stream = m_ae->MakeStream(format, 0);
      ASSERT_TRUE(m_stream);
      if (m_ratio != 1.0)
      {
        m_stream->SetResampleMode(1);
        m_stream->SetResampleRatio(m_ratio);
      }
    }
    IAEStream::ExtData ext;
    if (!m_without)
      ext.objects = frame.objects; // (CAudioSinkAE)
    for (unsigned done = 0; done < frame.nb_frames;)
    {
      const unsigned took = m_stream->AddData(frame.data, done, frame.nb_frames - done, &ext);
      done += took;
      if (!took)
        std::this_thread::sleep_for(2ms);
    }
  }
  // What the device plays of a track, from its first sound. `more`: and after it, in the same stream, as many times with
  // no objects
  std::array<std::vector<float>, 2> Output(const Packets& packets, AVCodecID id, bool objects, bool headphones = true, int more = 0)
  {
    Choose(headphones, objects);
    Device::Get().Clear();
    const auto codec = Open(id);
    Decode(*codec, packets, true);
    m_without = true;
    for (int i = 0; i < more; ++i)
      Decode(*Open(id), packets, true);
    m_without = false;
    m_stream->Drain(true);
    std::this_thread::sleep_for(500ms); // (what the device holds)
    m_stream.reset();
    std::array<std::vector<float>, 2> ears;
    bool begun = false;
    for (const Piece& piece : Device::Get().Pieces())
    {
      const size_t channels = piece.frameSize / 4;
      for (size_t i = 0; i + piece.frameSize <= piece.data.size(); i += channels * 4)
      {
        float both[2];
        memcpy(both, &piece.data[i], 8);
        begun = begun || std::abs(both[0]) > 1e-7f || std::abs(both[1]) > 1e-7f;
        if (begun)
          for (int ear = 0; ear < 2; ++ear)
            ears[ear].push_back(both[ear]);
      }
    }
    return ears;
  }
  static double Power(const std::vector<float>& sound, size_t from = 0, size_t to = SIZE_MAX)
  {
    to = std::min(to, sound.size());
    double sum = 0;
    for (size_t i = from; i < to; ++i)
      sum += static_cast<double>(sound[i]) * sound[i];
    return to > from ? sum / static_cast<double>(to - from) : 0;
  }
  static double dB(double power) { return 10 * std::log10(power + 1e-30); }
  static double Tone(const std::vector<float>& ear, double hz, size_t from)
  {
    std::complex<double> sum = 0;
    for (size_t i = from; i < std::min(from + 4800, ear.size()); ++i)
      sum += static_cast<double>(ear[i]) * std::polar(1.0, -2 * M_PI * hz * i / RATE);
    return dB(std::norm(sum) / (2400.0 * 2400.0));
  }
  // what they differ in, beside what there is, where they are the most unlike of some parts; with up to `shift` samples
  // from one to the other, in each part
  static double Apart(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to, double shift = 0)
  {
    double most = -300;
    const size_t some = shift > 0 ? 480 : 2400;
    for (size_t at = from + 32; at + some + 32 <= std::min({to, a.size(), b.size()}); at += some)
    {
      double least = 1e9;
      for (double later = -shift; later <= shift + 1e-9; later += 0.01)
      {
        std::array<double, 32> taps{};
        for (int k = 0; k < 32; ++k)
        {
          const double x = k - 16 - later;
          taps[k] = std::abs(x) < 1e-9 ? 1 : std::abs(x) >= 16 ? 0 : std::sin(M_PI * x) / (M_PI * x) * (0.5 + 0.5 * std::cos(M_PI * x / 16));
        }
        double sum = 0;
        for (size_t i = at; i < at + some; ++i)
        {
          double value = 0;
          for (int k = 0; k < 32; ++k)
            value += taps[k] * b[i + k - 16];
          sum += (a[i] - value) * (a[i] - value);
        }
        least = std::min(least, sum / static_cast<double>(some));
      }
      most = std::max(most, dB(least) - dB(Power(a)));
    }
    return most;
  }
  // how long it takes, in samples, until all is played from the objects
  static size_t Until(const Sound& sound, float share, size_t from = 0)
  {
    const auto& plane = sound.heard[2];
    return std::find_if(plane.begin() + std::min(from, plane.size()), plane.end(), [share](float is) { return share > 0 ? is >= share : is == 0; }) - plane.begin();
  }
  // the largest change of the share from a sample to the next
  static double Step(const Sound& sound)
  {
    double most = 0;
    for (size_t i = 1; i < sound.heard[2].size(); ++i)
      most = std::max(most, std::abs(static_cast<double>(sound.heard[2][i]) - sound.heard[2][i - 1]));
    return most;
  }
  double m_ratio = 1.0;
  bool m_without = false;
};
const AVCodecID THD = AV_CODEC_ID_TRUEHD, DDP = AV_CODEC_ID_EAC3;

std::vector<uint8_t> Want(const std::string& name)
{
  std::ifstream f(TestFile(name), std::ios::binary);
  return {(std::istreambuf_iterator<char>(f)), {}};
}
std::vector<uint8_t> Interleaved(const Sound& sound)
{
  std::vector<uint8_t> all;
  if (sound.mix.size() == 1)
    return sound.mix[0];
  for (size_t at = 0; !sound.mix.empty() && at + 4 <= sound.mix[0].size(); at += 4)
    for (const auto& plane : sound.mix)
      all.insert(all.end(), plane.begin() + at, plane.begin() + at + 4);
  return all;
}
} // namespace

// Speakers, headphones without this, and a player that does not take them: the sound of the track, when it was
TEST_F(Objects, NobodyElseNoticesThem)
{
  const Packets thd = TrueHD(TestFile("places.thd")), ddp = Eac3();
  const auto want = Want("places.bed");
  Sound plain;
  for (const auto& [headphones, setting, takes] : {std::tuple{false, false, false}, std::tuple{false, true, true},
                                                   std::tuple{true, false, true}, std::tuple{true, true, false}})
  {
    Choose(headphones, setting);
    const Sound one = Decode(*Open(THD, takes), thd);
    EXPECT_TRUE(Interleaved(one) == want) << headphones << setting << takes;
    EXPECT_TRUE(one.late.empty());
    const Sound two = Decode(*Open(DDP, takes), ddp);
    EXPECT_TRUE(two.late.empty());
    EXPECT_NEAR(10.0, two.first.value_or(0), 1e-6);
    EXPECT_LT(two.apart, 1e-4);
    if (plain.mix.empty())
      plain = two;
    EXPECT_TRUE(plain.mix == two.mix) << headphones << setting << takes;
    EXPECT_EQ(ddp.size() * 1536, two.frames);
  }
}

// TrueHD: beside the mix, which is the same. They are heard once the track has said that they came out right
TEST_F(Objects, OfTrueHd)
{
  Choose(true, true);
  const auto codec = Open(THD);
  const Sound sound = Decode(*codec, TrueHD(TestFile("places.thd")));
  EXPECT_TRUE(Interleaved(sound) == Want("places.bed"));
  EXPECT_FALSE(codec->OpensOtherwise());
  // (a check each 16 access units of 40 samples, and then 20 ms)
  EXPECT_NEAR(640 + 960, Until(sound, 1.0f), 2);
  EXPECT_EQ(sound.frames, Until(sound, 0.0f, 2000)) << "it goes back to the mix";
  EXPECT_LT(Step(sound), 1.01 / 960);
  // (each speaker for 0.2 s, and with it the ear of its side: FL FR FC SL SR BL BR)
  const auto louder = [&](int speaker)
  {
    const size_t from = speaker * 9600 + 2000, to = from + 7000;
    return dB(Power(sound.heard[1], from, to)) - dB(Power(sound.heard[0], from, to));
  };
  EXPECT_LT(louder(0), -4);
  EXPECT_GT(louder(1), 4);
  EXPECT_LT(std::abs(louder(2)), 1);
  EXPECT_LT(louder(3), -10);
  EXPECT_GT(louder(4), 10);
  EXPECT_LT(louder(5), -3);
  EXPECT_GT(louder(6), 3);

  // whoever looks sees each one where it is, and how loud, twenty times a second. Otherwise nobody works for it
  EXPECT_TRUE(sound.seen.empty());
  HADES_SOUND::g_testLooks = true;
  const Sound looked = Decode(*Open(THD), TrueHD(TestFile("places.thd")));
  HADES_SOUND::g_testLooks = false;
  EXPECT_TRUE(looked.heard == sound.heard);
  ASSERT_EQ(sound.frames / 2400, looked.seen.size());
  constexpr std::array<std::array<float, 2>, 7> SPEAKERS{{{0, 0}, {1, 0}, {0.5f, 0}, {0, 0.5f}, {1, 0.5f}, {0, 1}, {1, 1}}};
  for (size_t i = 0; i < looked.seen.size() && i < 28; ++i)
  {
    const auto& [until, all] = looked.seen[i];
    EXPECT_EQ((i + 1) * 2400, until);
    ASSERT_EQ(11U, all.size());
    // (the objects are in no order)
    const auto louder = [](const auto& a, const auto& b) { return a.level < b.level; };
    const auto it = std::max_element(all.begin(), all.end(), louder);
    EXPECT_NEAR(SPEAKERS[i / 4][0], it->x, 1e-3) << i;
    EXPECT_NEAR(SPEAKERS[i / 4][1], it->y, 1e-3) << i;
    EXPECT_NEAR(-26.5, it->level, 1.5) << i;
    for (const auto& one : all)
      EXPECT_TRUE(&one == &*it || one.level < -100) << i << ": the object " << &one - all.data() << " does not sound now";
  }

  Choose(true, false);
  EXPECT_TRUE(codec->OpensOtherwise()) << "turned off as it plays";
  Choose(false, true);
  EXPECT_TRUE(codec->OpensOtherwise()) << "other speakers as it plays";
  const auto without = Open(THD);
  Decode(*without, TrueHD(TestFile("places.thd")), false, false);
  EXPECT_FALSE(without->OpensOtherwise());
  Choose(true, true);
  EXPECT_TRUE(without->OpensOtherwise()) << "turned on as it plays";
}

// The real one: 0.085 s of a film
TEST_F(Objects, OfAFilmInTrueHd)
{
  const Packets packets = TrueHD(getenv("HADES_THD"));
  Choose(true, false);
  const Sound mix = Decode(*Open(THD), packets);
  Choose(true, true);
  const Sound sound = Decode(*Open(THD), packets);
  EXPECT_TRUE(mix.mix == sound.mix);
  ASSERT_EQ(packets.size() * 40, sound.frames);
  // (it is so short that it does not come to say how they came out: no more is heard of them)
  EXPECT_EQ(sound.frames, Until(sound, 0.01f)) << "what nobody has checked is heard";
  EXPECT_EQ(0, Power(sound.heard[0]));
}

// An object where a speaker stands is heard as the speaker: with them and without them the device gets the same. Also with
// the clock of the picture, which makes the sound a little longer
TEST_F(Objects, AreHeardWhereTheyAre)
{
  const Packets packets = TrueHD(TestFile("places.thd"));
  for (const double ratio : {1.0, 1.002})
  {
    m_ratio = ratio;
    const auto mix = Output(packets, THD, false);
    const size_t before = Logged("objects are played from where they are");
    const auto sound = Output(packets, THD, true);
    EXPECT_LT(before, Logged("objects are played from where they are"));
    EXPECT_EQ(0U, Logged("the mix is heard"));
    ASSERT_GT(mix[0].size(), 70000U);
    for (int ear = 0; ear < 2; ++ear)
      // (what one comes later than the other is as much longer: a tenth of a sample. And what is almost at the half of
      // the rate is not moved well by Apart())
      EXPECT_LT(Apart(mix[ear], sound[ear], 0, 74000, ratio == 1.0 ? 0 : 0.2), ratio == 1.0 ? -60 : -30)
          << "ear " << ear << " at " << ratio;
  }
}

// ... and it is the object that is heard: the mix of this one has a sound that no object has, and the other way around
TEST_F(Objects, TakeThePlaceOfTheMix)
{
  const Packets packets = TrueHD(TestFile("across.thd"));
  const auto mix = Output(packets, THD, false);
  const auto sound = Output(packets, THD, true);
  ASSERT_GT(mix[0].size(), 46000U);
  ASSERT_GT(sound[0].size(), 46000U);
  for (const size_t at : {4800, 24000, 40000})
  {
    EXPECT_GT(Tone(mix[0], 400, at), -40);
    EXPECT_LT(Tone(mix[0], 3000, at), -90);
    EXPECT_LT(Tone(sound[0], 400, at), -90) << "the mix is played as well, at " << at;
    EXPECT_GT(std::max(Tone(sound[0], 3000, at), Tone(sound[1], 3000, at)), -40);
  }
  EXPECT_GT(Tone(sound[0], 3000, 4800), Tone(sound[1], 3000, 4800) + 4) << "it does not begin at the left";
  EXPECT_LT(std::abs(Tone(sound[0], 3000, 21600) - Tone(sound[1], 3000, 21600)), 4) << "it is not in the middle halfway";
  EXPECT_LT(Tone(sound[0], 3000, 41000), Tone(sound[1], 3000, 41000) - 4) << "it does not end at the right";
}

// What comes next in the same stream has none: nothing of theirs is left in the buffers, which are used again
TEST_F(Objects, EndWithTheirTrack)
{
  const auto sound = Output(TrueHD(TestFile("across.thd")), THD, true, true, 2);
  ASSERT_GT(sound[0].size(), 142000U);
  EXPECT_LT(Tone(sound[0], 400, 24000), -90);
  for (size_t at = 52800; at < 139000; at += 4800)
  {
    EXPECT_GT(Tone(sound[0], 400, at), -40) << "the mix is not heard, at " << at;
    EXPECT_LT(std::max(Tone(sound[0], 3000, at), Tone(sound[1], 3000, at)), -90) << "the objects of before are heard, at " << at;
  }
}

// One of its checks fails: the mix in 5 ms, and the objects again after eight of them are right
TEST_F(Objects, ThatDidNotComeOutRight)
{
  Choose(true, true);
  const Sound sound = Decode(*Open(THD), TrueHD(TestFile("wrong.thd")));
  EXPECT_TRUE(Interleaved(sound) == Want("wrong.bed"));
  const size_t one = Until(sound, 1.0f), none = Until(sound, 0.0f, one), again = Until(sound, 1.0f, none);
  EXPECT_NEAR(400 * 40 + 240, none, 2);
  EXPECT_NEAR(400 * 40 + 8 * 640 + 960, again, 2);
  EXPECT_LT(Step(sound), 1.01 / 240);
  EXPECT_EQ(1U, Logged("did not come out right"));
}

// The commentary of a disc is added to the samples of the mix: it is heard, and the objects come back after it
TEST_F(Objects, LeaveTheMixAlone)
{
  Choose(true, true);
  const Packets all = TrueHD(TestFile("places.thd"));
  const auto codec = Open(THD);
  Decode(*codec, {all.begin(), all.begin() + 400}, false, false);
  codec->PlayMix(true);
  const Sound during = Decode(*codec, {all.begin() + 400, all.begin() + 800}, false, false);
  codec->PlayMix(false);
  const Sound after = Decode(*codec, {all.begin() + 800, all.end()});
  EXPECT_NEAR(1 - 1.0 / 240, during.heard[2].front(), 1e-3);
  EXPECT_NEAR(240, Until(during, 0.0f), 2);
  EXPECT_EQ(during.frames, Until(during, 1.0f)) << "what is added is not heard";
  EXPECT_NEAR(960, Until(after, 1.0f), 2);
  EXPECT_LT(std::max(Step(during), Step(after)), 1.01 / 240);
}

// E-AC-3: they are made from the mix, which waits for them, and all of it is played
TEST_F(Objects, OfEac3)
{
  const Packets packets = Eac3();
  Choose(true, false);
  const Sound mix = Decode(*Open(DDP), packets);
  Choose(true, true);
  const auto codec = Open(DDP);
  Decode(*codec, packets, false, false);
  EXPECT_TRUE(codec->HasRest()) << "nobody asks for the last samples";
  codec->Reset();
  EXPECT_FALSE(codec->HasRest()) << "something of before a seek is left";
  const Sound sound = Decode(*codec, packets);
  EXPECT_FALSE(codec->HasRest());
  EXPECT_FALSE(codec->OpensOtherwise());
  EXPECT_EQ(mix.frames, sound.frames);
  EXPECT_TRUE(mix.mix == sound.mix) << "what waits is not what the track has";
  EXPECT_NEAR(10.0, sound.first.value_or(0), 1e-5) << "a sample is not played at its time";
  EXPECT_LT(sound.apart, 1e-4);
  const size_t from = Until(sound, 1.0f);
  EXPECT_LT(from, 3U * 1536);
  EXPECT_EQ(sound.frames, Until(sound, 0.0f, from)) << "it goes back to the mix";

  // as loud as the speakers of the mix, in each half second (the first one is silent)
  Choose(true, false);
  const auto speakers = Output(packets, DDP, false);
  const auto objects = Output(packets, DDP, true);
  ASSERT_GT(speakers[0].size(), 200000U);
  for (size_t at = 48000; at + 24000 < 230000; at += 24000)
    EXPECT_LT(std::abs(dB(Power(objects[0], at, at + 24000) + Power(objects[1], at, at + 24000)) -
                       dB(Power(speakers[0], at, at + 24000) + Power(speakers[1], at, at + 24000))), 1.0) << "at " << at;
}

// Another place of the track, as the player goes to it: nothing of the last one is heard, and the objects are there again
TEST_F(Objects, AfterASeek)
{
  Choose(true, true);
  for (const AVCodecID id : {THD, DDP})
  {
    const Packets all = id == THD ? TrueHD(TestFile("places.thd")) : Eac3();
    const size_t middle = id == THD ? 960 : 80, end = id == THD ? 500 : 40;
    Packets after(all.begin() + middle, all.end());
    const Sound want = Decode(*Open(id), after);
    const auto codec = Open(id);
    Decode(*codec, {all.begin(), all.begin() + end}, false, false);
    codec->Reset();
    const Sound got = Decode(*codec, after);
    EXPECT_TRUE(want.mix == got.mix) << id;
    EXPECT_TRUE(want.heard == got.heard) << id << ": something of before the seek is heard";
    EXPECT_NEAR(want.first.value_or(0), got.first.value_or(1), 1e-9) << id;
    // and where packets are missing, and nobody says it, they start again too
    const auto cut = Open(id);
    Decode(*cut, {all.begin(), all.begin() + end}, false, false);
    const Sound rest = Decode(*cut, after);
    EXPECT_LT(Until(rest, 1.0f), 6000U) << id;
    EXPECT_LT(rest.apart, 0.05) << id;
  }
}

// Damage: the mix is heard as without them, and there is no step from the one to the other
TEST_F(Objects, OfADamagedTrack)
{
  for (const AVCodecID id : {THD, DDP})
  {
    Packets packets = id == THD ? TrueHD(TestFile("places.thd")) : Eac3();
    std::minstd_rand random(7);
    for (size_t i = id == THD ? 100 : 20; i < packets.size(); i += id == THD ? 210 : 30)
      for (int n = 0; n < 3; ++n)
        packets[i].data[packets[i].data.size() * 3 / 4 + random() % (packets[i].data.size() / 4)] ^= 1 << random() % 8;
    Choose(true, false);
    const Sound mix = Decode(*Open(id), packets);
    Choose(true, true);
    const Sound sound = Decode(*Open(id), packets);
    if (id == THD)
      EXPECT_TRUE(mix.mix == sound.mix);
    EXPECT_LT(Step(sound), 1.01 / 32) << id;
    const size_t once = Until(sound, 1.0f);
    EXPECT_LT(Until(sound, 0.0f, once), sound.frames) << id << ": the damage is heard";
    EXPECT_LT(Until(sound, 1.0f, Until(sound, 0.0f, once)), sound.frames) << id << ": they do not come back";
    for (const auto& plane : sound.heard)
      for (const float value : plane)
        ASSERT_TRUE(std::isfinite(value) && std::abs(value) < 4) << id;
  }
}
