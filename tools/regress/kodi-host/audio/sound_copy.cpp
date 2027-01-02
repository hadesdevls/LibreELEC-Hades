// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The sound that the analyser takes to look at (xbmc/cores/VideoPlayer/HadesSound.cpp), in real time: what Hades
// decodes, by way of the tap of the engine; and the copy of a track that is passed through, which this file makes with
// FFmpeg's encoder of AC-3. With the file of Kodi as it is: what it calls is in sound_stubs.
#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

extern "C"
{
#include <libavutil/opt.h>
}

#include "ServiceBroker.h"
#include "threads/Event.h"
#include "threads/Thread.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAE.h"
#define private public // (what waits, and the decoder)
#include "cores/VideoPlayer/HadesSound.cpp"
#undef private

using namespace HADES_SOUND;

namespace
{
int checks = 0, failed = 0;
void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// 5.1 in AC-3: a tone in some speakers
std::vector<std::vector<uint8_t>> Encode(double seconds, const std::function<float(int speaker, double t)>& sound)
{
  std::vector<std::vector<uint8_t>> packets;
  const AVCodec* codec = avcodec_find_encoder(AV_CODEC_ID_AC3);
  if (!codec)
    return packets;
  AVCodecContext* c = avcodec_alloc_context3(codec);
  c->sample_rate = 48000;
  c->bit_rate = 640000;
  c->sample_fmt = AV_SAMPLE_FMT_FLTP;
  c->ch_layout = AV_CHANNEL_LAYOUT_5POINT1;
  if (avcodec_open2(c, codec, nullptr) < 0)
    return packets;
  AVFrame* f = av_frame_alloc();
  AVPacket* p = av_packet_alloc();
  int64_t at = 0;
  while (static_cast<double>(at) < seconds * 48000)
  {
    f->nb_samples = c->frame_size;
    f->format = c->sample_fmt;
    f->ch_layout = c->ch_layout;
    f->sample_rate = 48000;
    f->pts = at;
    av_frame_get_buffer(f, 0);
    for (int s = 0; s < 6; ++s)
      for (int i = 0; i < f->nb_samples; ++i)
        reinterpret_cast<float*>(f->extended_data[s])[i] = sound(s, static_cast<double>(at + i) / 48000);
    at += f->nb_samples;
    avcodec_send_frame(c, f);
    av_frame_unref(f);
    while (avcodec_receive_packet(c, p) >= 0)
    {
      packets.emplace_back(p->data, p->data + p->size);
      av_packet_unref(p);
    }
  }
  av_packet_free(&p);
  av_frame_free(&f);
  avcodec_free_context(&c);
  return packets;
}

float Tone(double t, double hz, double db)
{
  return static_cast<float>(std::pow(10, db / 20) * std::sin(2 * std::numbers::pi * hz * t));
}

Shown Wait(double seconds, const std::function<bool(const Shown&)>& until)
{
  const double end = Now() + seconds;
  Shown shown = Take();
  while (Now() < end && !until(shown))
  {
    std::this_thread::sleep_for(5ms);
    shown = Take();
  }
  return shown;
}

std::string Levels(const Shown& shown)
{
  std::string all;
  for (size_t s = 0; s < shown.speakers.size(); ++s)
    all += (all.empty() ? "" : " ") + std::to_string(static_cast<int>(std::lround(shown.now.level[s])));
  return all;
}

void TestClosed()
{
  Check(Take().from == From::NOTHING && !WantsPackets() && !g_engine.SoundTap().Wanted(), "closed, there is nothing of it");
  const uint8_t byte = 0;
  Packet(AV_CODEC_ID_AC3, &byte, 1, 0);
  Flush();
  Restart();
  Check(!g_service, "... and nothing that the player calls makes it");
}

void TestOutput()
{
  Open(); // (the playback information, and the analyser over it)
  Open();
  Check(g_engine.SoundTap().Wanted(), "open, the engine is asked for its sound");
  g_engine.SoundTap().Format({AE_CH_FL, AE_CH_FR}, 48000);
  std::vector<float> l(480), r(480);
  const double start = Now();
  // heard half a second after it leaves
  for (int block = 0; block < 60; ++block)
  {
    for (size_t i = 0; i < 480; ++i)
    {
      const double t = (block * 480.0 + static_cast<double>(i)) / 48000;
      l[i] = Tone(t, 1000, -20);
      r[i] = 0;
    }
    const float* planes[2] = {l.data(), r.data()};
    g_engine.SoundTap().Put<float>(planes, 480, start + 0.5 + block * 0.01, block == 30 ? 3.0f : 0.0f);
    std::this_thread::sleep_for(2ms);
  }
  std::this_thread::sleep_for(50ms);
  Check(Now() < start + 0.45 && Take().from == From::NOTHING, "nothing is shown before it is heard");
  // (told by the time of what is shown, on a computer that is busy)
  Shown shown = Wait(3, [](const Shown& s) { return s.from == From::OUTPUT && s.loweredDb > 0; });
  Check(shown.from == From::OUTPUT && shown.speakers == std::vector{AE_CH_FL, AE_CH_FR}, "then, the speakers of the output");
  Check(std::abs(shown.now.peak[0] + 20) < 0.5f && shown.now.peak[1] == SILENT_DB,
        "the tone of the left one: " + std::to_string(shown.now.peak[0]) + " and " + std::to_string(shown.now.peak[1]));
  Check(shown.loweredDb == 3.0f, "what the limiter took: " + std::to_string(shown.loweredDb));
  shown = Wait(3, [](const Shown& s) { return s.now.level[0] == SILENT_DB; });
  Check(shown.from == From::OUTPUT && shown.now.level[0] == SILENT_DB && Now() > start + 1.4,
        "half a second after the last of it nothing is heard, and its speakers stay");
  Close();
  Check(g_engine.SoundTap().Wanted() && Take().from == From::OUTPUT, "one of the two that look closed, the other one goes on");
  Close();
  Check(!g_engine.SoundTap().Wanted() && !g_service, "closed again, the engine copies nothing");
}

void TestTrack()
{
  // the order of FFmpeg: FL FR FC LFE BL BR
  const auto film = Encode(2.5, [](int s, double t) { return s == 2 ? Tone(t, 1000, -12) : s == 4 ? Tone(t, 700, -30) : 0.0f; });
  Check(film.size() > 70, "the encoder made " + std::to_string(film.size()) + " packets");
  // the same with the voice 10 dB lower
  const auto other = Encode(1, [](int s, double t) { return s == 2 ? Tone(t, 1000, -22) : 0.0f; });
  Open();
  const uint8_t junk[5] = {1, 2, 3, 4, 5};
  Packet(AV_CODEC_ID_NONE, junk, sizeof junk, 0.1); // what no decoder knows
  Packet(AV_CODEC_ID_AC3, junk, sizeof junk, 0.1); // and a packet that is broken
  const double start = Now();
  for (size_t i = 0; i < 70; ++i)
    Packet(AV_CODEC_ID_AC3, film[i].data(), film[i].size(), 0.3 + static_cast<double>(i) * 0.032 - (Now() - start));
  Shown shown = Wait(3, [](const Shown& s) { return s.from == From::TRACK && s.now.measured > 0.5; });
  Check(shown.from == From::TRACK && shown.speakers == std::vector{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR},
        "a track passed through: its six speakers");
  Check(std::abs(shown.now.peak[2] + 12) < 0.5f && std::abs(shown.now.peak[4] + 30) < 0.7f && shown.now.peak[0] < -70,
        "each at its level: " + Levels(shown));
  const double measured = shown.now.measured;
  // a seek: more than a second that was to be heard is not
  Flush();
  const double seek = Now();
  for (size_t i = 1; i < 20; ++i)
    Packet(AV_CODEC_ID_AC3, other[i].data(), other[i].size(), 0.05 + static_cast<double>(i) * 0.032 - (Now() - seek));
  shown = Wait(3, [&](const Shown& s) { return s.now.at > seek + 0.3; });
  Check(shown.from == From::TRACK && shown.now.measured > measured && shown.now.measured < 2.5,
        "after a seek the loudness goes on: " + std::to_string(shown.now.measured) + " s");
  Check(std::abs(shown.now.peak[2] + 22) < 0.5f, "... and what is shown is from after it: " + Levels(shown));
  const auto before = std::ranges::count_if(shown.past, [&](const Moment& m) { return m.at > seek && m.level[2] > -20; });
  Check(before < 5, "... with nothing of what was to be heard: " + std::to_string(before));
  // another film: it starts again
  Flush();
  Restart();
  std::this_thread::sleep_for(60ms);
  const double again = Now();
  for (size_t i = 0; i < 20; ++i)
    Packet(AV_CODEC_ID_AC3, film[i].data(), film[i].size(), 0.05 + static_cast<double>(i) * 0.032 - (Now() - again));
  shown = Wait(3, [&](const Shown& s) { return s.now.at > again + 0.3; });
  Check(shown.now.measured < 0.7, "another film starts from nothing: " + std::to_string(shown.now.measured) + " s");
  // packets that come after their time are not decoded, and the next good one is
  Flush();
  for (size_t i = 0; i < 20; ++i)
    Packet(AV_CODEC_ID_AC3, film[i].data(), film[i].size(), -1);
  Packet(AV_CODEC_ID_AC3, film[21].data(), film[21].size(), 0.1);
  const double late = Now();
  shown = Wait(2, [&](const Shown& s) { return s.now.at > late + 0.09; });
  Check(shown.now.at > late + 0.09, "a computer that is late goes on with what is still to be heard");
  // more than a disc can bring in a second, and nobody to decode it: it is left out, never kept
  g_service->StopThread();
  const std::vector<uint8_t> big(64 * 1024);
  for (int i = 0; i < 400; ++i)
    Packet(AV_CODEC_ID_PCM_S16LE, big.data(), big.size(), 100);
  {
    std::lock_guard lock(g_service->m_packetsLock);
    Check(g_service->m_bytes <= Service::MOST_BYTES, "never more than " + std::to_string(Service::MOST_BYTES) + " bytes waiting");
  }
  Close();
  Open();
  Check(Take().from == From::NOTHING, "open again, nothing of before");
  Close();
}

// what the track had beside what leaves of it, the last seconds of both, and how loud the film has been
void TestTrackBeside()
{
  Restart();
  Open();
  Check(g_engine.TrackTap().Wanted(), "open, the engine is asked for the sound of the track too");
  const std::vector five{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR};
  g_engine.SoundTap().Format({AE_CH_FL, AE_CH_FR}, 48000);
  g_engine.TrackTap().Format(five, 48000);
  double start = Now();
  const auto play = [&](int from, int to, double db)
  {
    std::vector<float> tone(480), none(480);
    std::vector<int16_t> whole(480), nothing(480);
    for (int block = from; block < to; ++block)
    {
      for (size_t i = 0; i < 480; ++i)
      {
        tone[i] = Tone((block * 480.0 + static_cast<double>(i)) / 48000, 1000, db);
        whole[i] = static_cast<int16_t>(std::lround(Tone((block * 480.0 + static_cast<double>(i)) / 48000, 1000, db - 6) * 32767));
      }
      const double at = start + 0.1 + block * 0.01;
      const float* out[2] = {tone.data(), none.data()};
      g_engine.SoundTap().Put(std::span<const float* const>(out), 480, at, 0);
      // (whole numbers of 16 bits, as a file of PCM has them)
      const int16_t* in[6] = {nothing.data(), nothing.data(), nothing.data(), nothing.data(), whole.data(), nothing.data()};
      g_engine.TrackTap().Put(std::span<const int16_t* const>(in), 480, at, 0);
      g_data.time = 60000 + static_cast<int64_t>((Now() - start) * 1000);
      if (g_service)
        Take();
      std::this_thread::sleep_until(std::chrono::steady_clock::time_point(
          std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(at))));
    }
  };
  play(0, 150, -20);
  Shown shown = Take();
  Check(shown.from == From::OUTPUT && shown.speakers.size() == 2 && shown.carried.speakers == five, "what leaves, and what the track had");
  Check(std::abs(shown.now.peak[0] + 20) < 0.5f && std::abs(shown.carried.now.peak[4] + 26) < 0.5f && shown.carried.now.peak[0] == SILENT_DB,
        "each with its own levels: " + std::to_string(shown.carried.now.peak[4]));
  Check(!shown.headphones, "two speakers are no headphones");
  g_engine.binaural = true;
  Check(Take().headphones, "with what is played around the listener, they are");
  g_engine.binaural = false;
  Check(shown.past.size() > 20 && shown.carried.past.size() > 20 && shown.past.back().at - shown.past.front().at > 1 && shown.past.back().at - shown.past.front().at <= REMEMBERS &&
            std::ranges::is_sorted(shown.past, {}, &Moment::at) && std::abs(shown.past.back().level[0] - shown.now.level[0]) < 0.01f,
        "the last seconds of each: " + std::to_string(shown.past.size()));
  play(150, 260, -40);
  shown = Take();
  Check(shown.past.size() > 20 && shown.past.back().at - shown.past.front().at <= REMEMBERS + 0.01, "... and no more than those");
  std::vector<Second> film = Film();
  std::vector<Second> kept = film;
  Check(film.size() >= 62 && film.size() <= 63 && !std::isfinite(film[30].loud) && film[30].peak == SILENT_DB, "the film, by the second, where it was heard");
  film.resize(std::max<size_t>(film.size(), 62));
  Check(std::abs(film[60].peak + 20) < 0.5f && std::isfinite(film[61].loud) && film[60].loud > film.back().loud + 5,
        "... with its loudest: " + std::to_string(film[61].loud) + " and " + std::to_string(film.back().loud));
  // what of the track is still to be heard
  {
    const std::vector<float> loud(480 * 6, 0.5f);
    const float* one[1] = {loud.data()};
    const double ahead = Now() + 1.5;
    for (int block = 0; block < 30; ++block)
      g_engine.TrackTap().Put(std::span<const float* const>(one), 480, ahead + block * 0.01, 0);
    std::this_thread::sleep_for(120ms);
    shown = Take();
    Check(shown.carried.now.at < ahead && shown.carried.now.peak[1] < -8, "nothing of the track is shown before it is heard");
  }
  kept = Film();
  Close();
  Check(std::ranges::equal(Film(), kept, [](const Second& a, const Second& b)
                           { return a.peak == b.peak && (a.loud == b.loud || (!std::isfinite(a.loud) && !std::isfinite(b.loud))); }),
        "closed, what was heard of it stays");
  // the same moments again, quieter: they are what they are now, and the others what they were
  Open();
  start = Now();
  play(0, 60, -46);
  Close();
  film = Film();
  Check(film.size() == kept.size() && std::abs(film[60].peak + 46) < 0.5f && film[61].peak == kept[61].peak, "heard again: " + std::to_string(film[60].peak));
  Restart();
  Check(Film().empty(), "another film: nothing has been heard of it");
  // ... and one without sound, that the player opens nothing for
  Open();
  start = Now();
  play(0, 60, -20);
  Check(Take().speakers.size() == 2 && Take().film == 1 && !Film().empty(), "a film that is heard");
  ++HADES_SCOPES::g_video;
  shown = Take();
  Check(shown.from == From::NOTHING && shown.speakers.empty() && shown.carried.speakers.empty() && shown.past.empty() && shown.film == 2,
        "another one without sound: nothing of the one before is of it");
  Check(Film().empty(), "... nor how loud that one was");
  Close();
  // nothing decoded leaves (it is encoded again for the receiver): what the track has is what there is
  g_engine.SoundTap().Format({}, 0);
  Open();
  const double again = Now();
  std::vector<float> tone(480 * 6, 0.1f);
  const float* one[1] = {tone.data()};
  for (int block = 0; block < 40; ++block)
    g_engine.TrackTap().Put(std::span<const float* const>(one), 480, again + 0.05 + block * 0.01, 0);
  shown = Wait(2, [](const Shown& s) { return s.from != From::NOTHING; });
  Check(shown.from == From::TRACK && shown.speakers == five, "encoded again for the receiver, the track is what is shown");
  Close();
}

// (3.1) what is said of all of a film: the highest peak and the bass of what leaves, and the samples that are cut in the track
void TestSoFar()
{
  Restart();
  Open();
  g_engine.SoundTap().Format({AE_CH_FL, AE_CH_FR}, 48000);
  g_engine.TrackTap().Format({AE_CH_FL, AE_CH_FR}, 48000);
  const double start = Now();
  SoFar early;
  for (int block = 0; block < 300; ++block)
  {
    std::vector<float> tone(480);
    std::vector<int16_t> whole(480);
    for (size_t i = 0; i < 480; ++i)
      tone[i] = Tone((block * 480.0 + static_cast<double>(i)) / 48000, 25, -10);
    if (block % 5 == 0 && block < 250)
      std::fill_n(whole.begin() + 100, 5, int16_t{32767});
    const double at = start + 0.1 + block * 0.01;
    // (an output that holds a third of a second, and that now and then says it is less)
    const double heard = at + 0.35 - (block / 20 % 2) * 0.15;
    const float* out[2] = {tone.data(), tone.data()};
    const int16_t* in[2] = {whole.data(), whole.data()};
    g_engine.TrackTap().Put(std::span<const int16_t* const>(in), 480, heard, 0);
    g_engine.SoundTap().Put(std::span<const float* const>(out), 480, heard, 0);
    // (four seconds of the film in each one, and a player that says now and then that it is where it was a moment ago)
    g_data.time = 10000 + static_cast<int64_t>((Now() - start) * 4000) - (block / 7 % 2) * 400;
    const Shown shown = Take();
    if (block < 150)
      early = shown.soFar;
    std::this_thread::sleep_until(std::chrono::steady_clock::time_point(
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(at))));
  }
  std::this_thread::sleep_for(400ms);
  const Shown last = Take();
  Check(last.past.size() > 20 && std::ranges::is_sorted(last.past, {}, &Moment::at), "the last seconds of it go forward");
  g_data.time += 1000;
  const SoFar soFar = Take().soFar;
  Check(early.deepest == 0, "nothing is said of the bass before it lasts");
  Check(std::abs(soFar.deepest - 25) < 0.5f, "how deep the bass of the film goes: " + std::to_string(soFar.deepest));
  Check(std::abs(soFar.highest + 10) < 0.1f, "its highest peak: " + std::to_string(soFar.highest));
  Check(soFar.clipped == 500, "the samples that are cut in the track, of its two speakers, none of them lost: " + std::to_string(soFar.clipped));
  Close();
  ++HADES_SCOPES::g_video;
  Open();
  const SoFar other = Take().soFar;
  Check(other.highest == SILENT_DB && other.deepest == 0 && other.clipped == 0, "nothing of it is of another film");
  Close();
  g_engine.SoundTap().Format({}, 0);
}

// nothing to show, and why
void TestWhy()
{
  Open();
  Check(Take().why == Why::WAITING, "just open, it waits");
  const uint8_t some[64] = {};
  Packet(AV_CODEC_ID_AC4, some, sizeof some, 0.2);
  const Shown shown = Wait(2, [](const Shown& s) { return s.why == Why::UNREAD; });
  Check(shown.why == Why::UNREAD && shown.codec == "Dolby AC-4", "a track that nothing here reads: " + shown.codec);
  const auto film = Encode(1, [](int, double t) { return Tone(t, 1000, -20); });
  for (size_t i = 0; i < 20; ++i)
    Packet(AV_CODEC_ID_AC3, film[i].data(), film[i].size(), 0.1 + static_cast<double>(i) * 0.032);
  Check(Wait(2, [](const Shown& s) { return s.from == From::TRACK; }).why == Why::NONE, "... and another one that it does");
  Close();
}

// a phone looks at it too: it asks now and then, and goes away without a word
void TestPhones()
{
  const auto wanted = [] { return g_engine.SoundTap().Wanted() && WantsPackets(); };
  const auto gone = [&](double seconds)
  {
    const double end = Now() + seconds;
    while (Now() < end && (g_engine.SoundTap().Wanted() || WantsPackets()))
      std::this_thread::sleep_for(5ms);
    return !g_engine.SoundTap().Wanted() && !WantsPackets();
  };
  double asked = Now();
  Check(Listen().from == From::NOTHING && wanted(), "a phone that asks has it measured, with the window closed");
  std::this_thread::sleep_for(1500ms);
  Check(wanted(), "... and it goes on until the phone asks again");
  asked = Now();
  Listen();
  Check(gone(LISTENS + 2) && Now() - asked >= LISTENS - 0.05, "a phone that went away: it ends by itself after a while");
  Listen();
  Check(wanted(), "another one that comes later has it again");
  Open();
  Close();
  Check(wanted(), "the window closed, the phone goes on looking");
  Check(gone(LISTENS + 2), "... and nobody is left when it goes");
  Open();
  Listen();
  std::this_thread::sleep_for(std::chrono::duration<double>(LISTENS + 0.3));
  Check(wanted(), "the window goes on without the phone");
  Close();
  Check(gone(0) && !g_service, "closed, there is nothing of it again");
}

// the objects that the headphones play from where they are: each time that they were seen, when it is heard
void TestObjects()
{
  const auto seen = [](float x, float level) { return AE::OBJECTS::Seen{x, 0.5f, 0, 0, level}; };
  g_engine.binaural = true;
  Seen(std::array{seen(0, -20)}, 0);
  Open();
  Check(Take().objects.all.empty(), "with the window closed nobody keeps them");
  const double start = Now();
  Seen(std::array{seen(0.1f, -20), seen(0.9f, -30)}, 0.15);
  Seen(std::array{seen(0.2f, -21), seen(0.8f, -31)}, 0.20);
  Check(Take().objects.all.empty(), "what is not heard yet is not seen");
  Shown shown = Wait(1, [](const Shown& is) { return !is.objects.all.empty(); });
  Check(Now() - start >= 0.15 && shown.objects.all.size() == 2 && shown.objects.all[0].x == 0.1f && shown.objects.all[1].level == -30,
        "both, when they are heard");
  shown = Wait(1, [](const Shown& is) { return is.objects.all.size() == 2 && is.objects.all[0].x == 0.2f; });
  Check(Now() - start >= 0.20 && shown.objectsBefore.all.size() == 2 && shown.objectsBefore.all[0].x == 0.1f, "and where they were before");
  Seen({}, 0.1);
  shown = Wait(1, [](const Shown& is) { return is.objects.all.empty(); });
  Check(Now() - start >= 0.3 && shown.objects.all.empty(), "the mix is heard again: there are none");
  Seen(std::array{seen(0.5f, -20)}, 0);
  Take();
  Seen(std::array{seen(0.6f, -20)}, 0.2);
  Flush();
  std::this_thread::sleep_for(300ms);
  shown = Take();
  Check(shown.objects.all.size() == 1 && shown.objects.all[0].x == 0.5f, "what was to be heard after a seek is not");
  std::this_thread::sleep_for(300ms);
  shown = Take();
  Check(shown.objects.all.size() == 1 && shown.objects.all[0].level == SILENT_DB, "in a pause they are where they were, and silent");
  g_engine.binaural = false;
  Check(Take().objects.all.empty(), "without the headphones there are none");
  g_engine.binaural = true;
  Seen(std::array{seen(0.5f, -20)}, 0);
  Check(Take().objects.all.size() == 1, "one more");
  ++HADES_SCOPES::g_video;
  Check(Take().objects.all.empty(), "nothing of the video before is seen in this one");
  Close();
  g_engine.binaural = false;
}

// what the stream asks to be compressed is in the track: it is measured as it was recorded
void TestCompression()
{
  auto film = Encode(1, [](int s, double t) { return s == 2 ? Tone(t, 1000, -30) : 0.0f; });
  Track copy;
  std::vector<AEChannel> speakers;
  std::vector<float> samples;
  unsigned int rate = 0;
  copy.Decode(AV_CODEC_ID_AC3, film[0]);
  double drc = -1;
  Check(av_opt_get_double(copy.m_context.get(), "drc_scale", AV_OPT_SEARCH_CHILDREN, &drc) >= 0 && drc == 0,
        "the compression that the stream asks for is not applied: " + std::to_string(drc));
  Check(copy.Next(speakers, rate, samples) && rate == 48000 && samples.size() == 6 * 1536, "a frame of it");
}
} // namespace

int main()
{
  setvbuf(stdout, nullptr, _IOLBF, 0); // (what failed is said, even if the next one falls over)
  av_log_set_level(AV_LOG_QUIET);
  TestClosed();
  TestOutput();
  TestTrack();
  TestTrackBeside();
  TestSoFar();
  TestWhy();
  TestPhones();
  TestObjects();
  TestCompression();
  std::printf("SOUND COPY %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
