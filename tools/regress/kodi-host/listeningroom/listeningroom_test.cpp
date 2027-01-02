// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The room that the speakers of the headphones stand in (xbmc/cores/AudioEngine/Utils/AEListeningRoom.cpp), by what comes
// out of the headphones (AEBinaural.h) with it and without it:
//  - each speaker is as loud and sounds the same: in every third of an octave, and all of them together;
//  - the dialog stays clear (C50), and the center is drier than the others;
//  - the sound of a speaker comes when it did, and nothing of the room before 7.5 ms; what comes first is far under it
//    (ITU-R BS.1116: 10 dB in the first 15 ms), and the room is quiet when a room of that size has to be;
//  - what comes after has in both ears what a sound from everywhere has, as 440 directions of four heads say, and it is
//    dense as noise, with no note of its own;
//  - the LFE is not in the room; without a room, or after it is gone, every bit is as if there was no such thing;
//  - the size of the packets changes nothing, a seek leaves nothing, the end is whole, nothing goes over full scale, and one
//    damaged sample does not stay;
//  - another room, another head or none while it plays: no step and no gap;
//  - what comes from the objects of a track is heard in it as a speaker in the same place;
//  - who makes it is not the thread that plays (RoomInUse), and it comes in when it is ready.
// With "cost" as an argument: what it costs, and nothing else. With "short": what plays and who makes it, for the sanitizers.
#include "cores/AudioEngine/Utils/AEBinaural.h"
#include "cores/AudioEngine/Utils/AEHeadGuide.h"

#include <chrono>
#include <complex>
#include <cstdio>
#include <ctime>
#include <limits>
#include <map>
#include <random>
#include <string>
#include <thread>
#include <vector>

using ActiveAE::CBinaural;
using AE::EARS::CRoomSound;
using AE::EARS::DIRECTIONS;
using AE::EARS::Filters;
using AE::EARS::Room;
using AE::EARS::RoomFilters;
using AE::EARS::RoomInUse;
using Value = std::complex<double>;

namespace
{
constexpr uint64_t FIVE = AV_CH_LAYOUT_5POINT1_BACK, SEVEN = AV_CH_LAYOUT_7POINT1;
// 9.1.6: the largest that a film has
constexpr uint64_t MOST = SEVEN | AV_CH_FRONT_LEFT_OF_CENTER | AV_CH_FRONT_RIGHT_OF_CENTER | AV_CH_TOP_FRONT_LEFT |
                          AV_CH_TOP_FRONT_RIGHT | AV_CH_TOP_BACK_LEFT | AV_CH_TOP_BACK_RIGHT | AV_CH_TOP_SIDE_LEFT |
                          AV_CH_TOP_SIDE_RIGHT;
constexpr size_t LFE = 3;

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
std::string Say(const char* format, double a = 0, double b = 0, double c = 0)
{
  char text[200];
  std::snprintf(text, sizeof(text), format, a, b, c);
  return text;
}

std::shared_ptr<const Filters> Head(unsigned int rate, size_t ours = 0)
{
  static std::map<std::pair<unsigned int, size_t>, std::shared_ptr<const Filters>> all;
  auto& one = all[{rate, ours}];
  if (!one)
    one = AE::EARS::Make({ours ? AE::EARS::Ours(ours) : nullptr, 1.0}, rate);
  return one;
}
std::shared_ptr<const RoomFilters> RoomFor(Room room, unsigned int rate, size_t ours = 0)
{
  static std::map<std::tuple<Room, unsigned int, size_t>, std::shared_ptr<const RoomFilters>> all;
  auto& one = all[{room, rate, ours}];
  if (!one && room != Room::NONE)
    one = AE::EARS::MakeRoom(*Head(rate, ours), room);
  return one;
}

// What both ears hear, left and right in turns
using Sound = std::vector<float>;

// Every speaker of a bed plays what Fill says: fill(channel, frame). `block`: frames in a packet, 0 for some of every size
template<class Fill>
void Play(CBinaural& b, size_t channels, size_t frames, size_t block, Fill&& fill, Sound& out, size_t from = 0)
{
  static std::mt19937 dice(5);
  for (size_t at = 0; at < frames;)
  {
    const size_t n = std::min(block ? block : 1 + dice() % 480, frames - at);
    for (size_t c = 0; c < channels; ++c)
      for (size_t i = 0; i < n; ++i)
        reinterpret_cast<float*>(b.Input()[c])[i] = fill(c, from + at + i);
    const size_t had = out.size();
    out.resize(had + 2 * n);
    uint8_t* dst[1] = {reinterpret_cast<uint8_t*>(&out[had])};
    b.Render(dst, false, n);
    at += n;
  }
}

// What the ears hear of one sample of a speaker
Sound Response(uint64_t bed, size_t channel, unsigned int rate, size_t ours, Room room, size_t frames)
{
  CBinaural b(bed, rate, rate / 100, Head(rate, ours));
  Check(b.ChangeRoom(RoomFor(room, rate, ours)), "a room, before anything plays, is there at once");
  Sound out;
  Play(b, std::popcount(bed), frames, rate / 100,
       [&](size_t c, size_t i) { return c == channel && i == 0 ? 0.5f : 0.0f; }, out);
  return out;
}

// A transform of its own, to measure: 2^n
void Turn(std::vector<Value>& x)
{
  const size_t size = x.size();
  for (size_t i = 1, j = 0; i < size; ++i)
  {
    size_t bit = size >> 1;
    for (; j & bit; bit >>= 1)
      j ^= bit;
    j ^= bit;
    if (i < j)
      std::swap(x[i], x[j]);
  }
  for (size_t half = 1; half < size; half *= 2)
  {
    std::vector<Value> turns(half);
    for (size_t i = 0; i < half; ++i)
      turns[i] = std::polar(1.0, -std::numbers::pi * static_cast<double>(i) / static_cast<double>(half));
    for (size_t first = 0; first < size; first += 2 * half)
      for (size_t i = 0; i < half; ++i)
      {
        const Value a = x[first + i], b = x[first + i + half], &t = turns[i];
        const Value c{b.real() * t.real() - b.imag() * t.imag(), b.real() * t.imag() + b.imag() * t.real()};
        x[first + i] = a + c;
        x[first + i + half] = a - c;
      }
  }
}

// Of both ears: the power of each, and what they have in common, at each frequency
struct Spectrum
{
  static constexpr size_t SIZE = 32768;
  std::vector<double> left, right;
  std::vector<Value> both;
};
Spectrum SpectrumOf(const Sound& sound)
{
  std::vector<Value> x(Spectrum::SIZE);
  for (size_t i = 0; i < std::min(x.size(), sound.size() / 2); ++i)
    x[i] = {sound[2 * i], sound[2 * i + 1]};
  Turn(x);
  Spectrum s;
  for (size_t i = 0; i <= Spectrum::SIZE / 2; ++i)
  {
    const Value a = x[i], b = std::conj(x[(Spectrum::SIZE - i) % Spectrum::SIZE]);
    const Value l = 0.5 * (a + b), r = Value{0, -0.5} * (a - b);
    s.left.push_back(std::norm(l));
    s.right.push_back(std::norm(r));
    s.both.push_back(l * std::conj(r));
  }
  return s;
}

std::vector<double> Thirds(double from, double to)
{
  std::vector<double> all;
  for (int i = -13; i < 13; ++i)
    if (const double f = 1000 * std::exp2(i / 3.0); f >= from && f <= to)
      all.push_back(f);
  return all;
}
template<class T>
T Band(const std::vector<T>& of, double f, unsigned int rate)
{
  T sum{};
  for (size_t i = 0; i < of.size(); ++i)
    if (const double at = static_cast<double>(i) * rate / Spectrum::SIZE;
        at >= f * std::exp2(-1 / 6.0) && at < f * std::exp2(1 / 6.0))
      sum += of[i];
  return sum;
}
std::vector<double> Power(const Sound& sound, const std::vector<double>& thirds, unsigned int rate)
{
  const Spectrum s = SpectrumOf(sound);
  std::vector<double> power;
  for (const double f : thirds)
    power.push_back(Band(s.left, f, rate) + Band(s.right, f, rate));
  return power;
}

double Energy(const Sound& sound, size_t from, size_t to)
{
  double e = 0;
  for (size_t i = 2 * from; i < std::min(2 * to, sound.size()); ++i)
    e += static_cast<double>(sound[i]) * static_cast<double>(sound[i]);
  return e;
}
double Db(double power)
{
  return 10 * std::log10(power);
}

// One octave of a sound, both ears
Sound Octave(const Sound& sound, double f, unsigned int rate)
{
  Sound out = sound;
  const double w = 2 * std::numbers::pi * f / rate, a = std::sin(w) / (2 * 1.4142), d = 1 + a;
  for (int again = 0; again < 2; ++again)
    for (size_t ear = 0; ear < 2; ++ear)
    {
      double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
      for (size_t i = ear; i < out.size(); i += 2)
      {
        const double x = static_cast<double>(out[i]);
        const double y = (a * x - a * x2 + 2 * std::cos(w) * y1 - (1 - a) * y2) / d;
        x2 = x1, x1 = x, y2 = y1, y1 = y;
        out[i] = static_cast<float>(y);
      }
    }
  return out;
}

// 440 directions around four heads (HUTUBS, those of audio/inputs-heads.tsv), each with the part of a sphere that it stands
// for: what a sound from everywhere has in common in both ears, from 250 Hz on, in thirds
constexpr double EVERYWHERE[] = {0.66, 0.51, 0.29, 0.03, -0.14, -0.14, -0.00, 0.05, -0.01,
                                 -0.02, 0.00, -0.00, 0.01, 0.01, 0.01, 0.01, 0.04};

void TestEverySpeaker()
{
  struct Case
  {
    unsigned int rate;
    size_t ours;
    uint64_t bed;
  };
  for (const Case& now : {Case{48000, 0, MOST}, Case{48000, 2, MOST}, Case{44100, 0, MOST}, Case{48000, 0, FIVE}, Case{32000, 0, SEVEN}})
    for (const Room room : {Room::SOFT, Room::WIDE})
    {
      const auto [rate, ours, bed] = now;
      const bool soft = room == Room::SOFT;
      const std::string of = (soft ? "soft, " : "wide, ") + std::to_string(rate) + " Hz, head " + std::to_string(ours) + ", ";
      const auto thirds = Thirds(90, std::min(16000.0, rate * 0.38));
      std::vector<double> allWith(thirds.size()), allWithout(thirds.size());
      double worst = 0, quietest = 99, loudest = -99;
      std::vector<Value> same(std::size(EVERYWHERE));
      std::vector<double> lefts(same.size()), rights(same.size());
      size_t c = 0;
      for (int bit = 0; bit < 64; ++bit)
      {
        const uint64_t speaker = uint64_t{1} << bit;
        if ((bed & speaker) == 0)
          continue;
        const size_t channel = c++;
        if (channel == LFE)
          continue;
        const std::string who = of + "speaker " + std::to_string(channel) + ": ";
        const size_t frames = rate * 45 / 100;
        const Sound without = Response(bed, channel, rate, ours, Room::NONE, frames);
        const Sound with = Response(bed, channel, rate, ours, room, frames);
        Sound only(with.size());
        // what the speaker gives in the room is what it gave, through the same filters in both ears: until the room answers
        // there is nothing else, so that the first one that is not explained by them is of the room
        const auto a = Power(without, thirds, rate), b = Power(with, thirds, rate);
        for (size_t i = 0; i < thirds.size(); ++i)
        {
          allWithout[i] += a[i];
          allWith[i] += b[i];
          const double change = Db(b[i] / a[i]);
          worst = std::max(worst, std::abs(change));
        }
        double all[2]{};
        for (size_t i = 0; i < thirds.size(); ++i)
          all[0] += a[i] / thirds[i], all[1] += b[i] / thirds[i];
        quietest = std::min(quietest, Db(all[1] / all[0]));
        loudest = std::max(loudest, Db(all[1] / all[0]));

        size_t loud = 0;
        for (size_t i = 0; i < without.size(); ++i)
          if (std::abs(without[i]) > std::abs(without[loud]))
            loud = i;
        size_t loudWith = 0;
        for (size_t i = 0; i < with.size(); ++i)
          if (std::abs(with[i]) > std::abs(with[loudWith]))
            loudWith = i;
        Check(loud / 2 == loudWith / 2, who + Say("the speaker is heard at frame %.0f, and without the room at %.0f", loudWith / 2, loud / 2));
        const size_t zero = loud / 2;

        // C50: what comes in the first 50 ms after the speaker, against what comes later
        const double c50 = Db(Energy(with, 0, zero + rate / 20) / Energy(with, zero + rate / 20, frames));
        const double needs = soft ? (channel == 2 ? 20.0 : 15.0) : (channel == 2 ? 13.5 : 9.5);
        Check(c50 >= needs, who + Say("C50 is %.1f dB, and %.1f at least", c50, needs));
        const Sound octave = Octave(with, 2000, rate);
        const double c502 = Db(Energy(octave, 0, zero + rate / 20) / Energy(octave, zero + rate / 20, frames));
        const double needs2 = soft ? (channel == 2 ? 15.5 : 11.5) : (channel == 2 ? 9.0 : 6.0);
        Check(c502 >= needs2, who + Say("C50 at 2 kHz is %.1f dB, and %.1f at least", c502, needs2));
        // quiet, where a room of that size is: 60 dB in 0.24 and 0.36 s, and 0.05 s more or less (BS.1116)
        const Sound middle = Octave(with, 1000, rate);
        const size_t after = zero + rate / 50;
        double left = Energy(middle, after, frames);
        const double whole = left;
        size_t five = 0, twenty = 0;
        for (size_t i = after; i < frames && !twenty; i += rate / 1000)
        {
          left = Energy(middle, i, frames);
          if (!five && Db(left / whole) < -5)
            five = i;
          if (Db(left / whole) < -25)
            twenty = i;
        }
        const double lasts = 3.0 * static_cast<double>(twenty - five) / rate, should = soft ? 0.24 : 0.36;
        Check(std::abs(lasts - should) < 0.075, who + Say("it is quiet in %.2f s, and %.2f in a room of that size", lasts, should));

        for (size_t i = 0; i < with.size(); ++i)
        {
          const double x = std::clamp((static_cast<double>(i / 2) - static_cast<double>(zero) - 0.02 * rate) / (0.04 * rate), 0.0, 1.0);
          only[i] = static_cast<float>(static_cast<double>(with[i]) * (0.5 - 0.5 * std::cos(std::numbers::pi * x)));
        }
        const Spectrum tail = SpectrumOf(only);
        for (size_t i = 0; i < same.size(); ++i)
        {
          const double f = 250 * std::exp2(static_cast<double>(i) / 3);
          const double l = Band(tail.left, f, rate), r = Band(tail.right, f, rate);
          same[i] += Band(tail.both, f, rate) / (l + r);
          lefts[i] += l / (l + r);
          rights[i] += r / (l + r);
        }
      }
      Check(worst < (ours ? 2.0 : 1.35), of + Say("no speaker changes more than %.2f dB in a third of an octave", worst));
      Check(quietest > -0.15 && loudest < 0.15, of + Say("as loud: from %.2f to %.2f dB", quietest, loudest));
      double most = 0;
      for (size_t i = 0; i < thirds.size(); ++i)
        most = std::max(most, std::abs(Db(allWith[i] / allWithout[i])));
      Check(most < 0.35, of + Say("all of them together change %.2f dB at most", most));
      double off = 0;
      size_t count = 0;
      for (size_t i = 0; i < same.size(); ++i)
        if (250 * std::exp2(static_cast<double>(i) / 3) < 0.38 * rate)
        {
          const double has = (same[i] / std::sqrt(lefts[i] * rights[i])).real();
          off += (has - EVERYWHERE[i]) * (has - EVERYWHERE[i]);
          ++count;
        }
      off = std::sqrt(off / static_cast<double>(count));
      Check(off < 0.14, of + Say("both ears have in common what a sound from everywhere has: %.2f off", off));
      if (rate == 48000 && bed == MOST)
        std::printf("  %sworst third %.2f dB, together %.2f dB, level %.2f to %.2f dB, coherence %.3f off\n", of.c_str(), worst, most, quietest,
                    loudest, off);
    }
}

// The same through the responses that are measured (MakeRoomResponse): where the room begins, how far under the speaker it
// does, how dense it is, and that what plays is that
void TestTheRoomItself()
{
  for (const unsigned int rate : {48000u, 44100u})
    for (const Room room : {Room::SOFT, Room::WIDE})
      for (const size_t place : {AE::EARS::Where(0), AE::EARS::Where(-30), AE::EARS::Where(90), AE::EARS::Where(135, 40)})
      {
        const std::string of = (room == Room::SOFT ? "soft, " : "wide, ") + std::to_string(rate) + " Hz, at " +
                               std::to_string(DIRECTIONS[place].azimuth) + " degrees: ";
        const auto head = Head(rate);
        const auto response = AE::EARS::MakeRoomResponse(*head, room, place);
        const auto& r = response.room;
        const size_t frames = r.size() / 2;
        const auto zero = static_cast<size_t>(std::lround(static_cast<double>(AE::EARS::SpeakersWait(rate)) + head->delay));
        double direct = 0, strongest = 0, before = 0;
        for (const double x : response.direct)
          direct += x * x;
        const size_t ms = rate / 1000;
        for (size_t i = 0; i < 2 * (zero + 13 * ms / 2); ++i)
          before = std::max(before, std::abs(r[i]));
        for (size_t i = zero; i < zero + 15 * ms; ++i)
        {
          double e = 0;
          for (size_t k = 2 * i; k < 2 * (i + ms); ++k)
            e += r[k] * r[k];
          strongest = std::max(strongest, e);
        }
        Check(before * before < 1e-7 * direct, of + Say("nothing in the first 6.5 ms: %.1e", before));
        Check(Db(strongest / direct) < -12, of + Say("what comes in the first 15 ms is %.1f dB under the speaker", Db(strongest / direct)));
        // as many samples of each 20 ms are over the mean as noise has (Abel and Huang): from 15 ms after the first ones on
        for (size_t at = zero + 23 * ms; at + 20 * ms < zero + 130 * ms; at += 10 * ms)
        {
          double e = 0;
          for (size_t i = at; i < at + 20 * ms; ++i)
            e += r[2 * i] * r[2 * i];
          const double mean = std::sqrt(e / static_cast<double>(20 * ms));
          double over = 0;
          for (size_t i = at; i < at + 20 * ms; ++i)
            over += std::abs(r[2 * i]) > mean;
          over /= 0.3173 * static_cast<double>(20 * ms);
          Check(over > 0.75, of + Say("as dense as noise %.0f ms after the speaker: %.2f", static_cast<double>((at - zero) / ms), over));
        }
        // no note of its own: the response is not like itself some time later
        double most = 0, itself = 0;
        const size_t from = zero + 30 * ms;
        for (size_t i = from; i + 30 * ms < frames; ++i)
          itself += r[2 * i] * r[2 * i];
        for (size_t lag = 3 * ms; lag < 25 * ms; ++lag)
        {
          double like = 0;
          for (size_t i = from; i + 30 * ms < frames; ++i)
            like += r[2 * i] * r[2 * (i + lag)];
          most = std::max(most, std::abs(like) / itself);
        }
        Check(most < 0.3, of + Say("no note of its own: %.2f", most));

        // what plays, in packets of every size
        const auto filters = RoomFor(room, rate);
        const size_t places[] = {place, CRoomSound::NOWHERE};
        CRoomSound sound(places, rate);
        sound.Change(filters, true);
        std::vector<double> mix(2 * (frames + 64));
        std::vector<float> in(frames), other(frames, 1.0f);
        in[0] = 1;
        std::mt19937 dice(3);
        for (size_t at = 0; at < frames;)
        {
          const size_t n = std::min<size_t>(1 + dice() % 900, frames - at);
          float* planes[] = {&in[at], &other[at]};
          sound.Play(planes, n, &mix[2 * at], 1.0);
          at += n;
        }
        double worst = 0;
        for (size_t i = 0; i < 2 * frames; ++i)
          worst = std::max(worst, std::abs(mix[i] - r[i]));
        Check(worst < 2e-4 * std::sqrt(direct), of + Say("what plays is that room: %.1e off", worst));
      }
}

float Noise(size_t c, size_t i)
{
  // (the same one for the same frame)
  uint64_t x = (i * 64 + c + 1) * 0x9E3779B97F4A7C15u;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9u;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBu;
  return static_cast<float>(static_cast<double>((x ^ (x >> 31)) >> 11) * 0x1p-53 - 0.5) * 0.1f;
}

bool Same(const Sound& a, const Sound& b, size_t from = 0)
{
  return a.size() == b.size() && std::equal(a.begin() + static_cast<std::ptrdiff_t>(2 * from), a.end(), b.begin() + static_cast<std::ptrdiff_t>(2 * from));
}
double Apart(const Sound& a, const Sound& b, size_t from = 0)
{
  double most = a.size() == b.size() ? 0 : 99;
  for (size_t i = 2 * from; i < std::min(a.size(), b.size()); ++i)
    most = std::max(most, static_cast<double>(std::abs(a[i] - b[i])));
  return most;
}

void TestStream()
{
  constexpr unsigned int RATE = 48000;
  constexpr size_t SECOND = RATE;
  const auto head = Head(RATE);
  const auto soft = RoomFor(Room::SOFT, RATE), wide = RoomFor(Room::WIDE, RATE);
  const auto lfe = [](size_t c, size_t i) { return c == LFE ? 0.3f * std::sin(static_cast<float>(i) * 0.006f) : 0.0f; };
  {
    CBinaural a(SEVEN, RATE, 480, head), b(SEVEN, RATE, 480, head), c(SEVEN, RATE, 480, head);
    Sound plain, none, roomed;
    Check(b.ChangeRoom(nullptr) && b.Room() == Room::NONE, "no room is no room");
    c.ChangeRoom(wide);
    Check(c.Room() == Room::WIDE, "it says which one it is");
    Play(a, 8, SECOND, 480, Noise, plain);
    Play(b, 8, SECOND, 480, Noise, none);
    Play(c, 8, SECOND, 480, Noise, roomed);
    Check(Same(plain, none), "without a room every bit is as it was");
    Check(Apart(plain, roomed) > 0.01, "with one it is heard");
  }
  {
    CBinaural a(SEVEN, RATE, 480, head), b(SEVEN, RATE, 480, head);
    b.ChangeRoom(wide);
    Sound plain, roomed;
    Play(a, 8, SECOND / 2, 480, lfe, plain);
    Play(b, 8, SECOND / 2, 480, lfe, roomed);
    Check(Same(plain, roomed), "the LFE is not in the room");
  }
  {
    CBinaural a(SEVEN, RATE, 480, head), b(SEVEN, RATE, 480, head);
    a.ChangeRoom(wide);
    b.ChangeRoom(wide);
    Sound even, odd;
    Play(a, 8, SECOND, 480, Noise, even);
    Play(b, 8, SECOND, 0, Noise, odd);
    Check(Apart(even, odd) < 1e-6, Say("the size of the packets changes nothing: %.1e", Apart(even, odd)));
  }
  {
    // on, another one, another head, and off, while it plays
    CBinaural a(SEVEN, RATE, 480, head), b(SEVEN, RATE, 480, head);
    Sound plain, changed;
    Play(a, 8, 4 * SECOND, 480, Noise, plain);
    Play(b, 8, SECOND / 2, 480, Noise, changed);
    Check(b.ChangeRoom(soft), "on while it plays");
    Check(!b.ChangeRoom(wide), "one after another");
    Play(b, 8, SECOND / 2, 480, Noise, changed, SECOND / 2);
    Check(b.Room() == Room::SOFT && b.ChangeRoom(wide), "the next one");
    Play(b, 8, SECOND / 2, 480, Noise, changed, SECOND);
    Check(b.ChangeRoom(nullptr) && b.Room() == Room::NONE, "off while it plays");
    Play(b, 8, SECOND / 2, 480, Noise, changed, 3 * SECOND / 2);
    const Sound before(plain.begin(), plain.begin() + SECOND), now(changed.begin(), changed.begin() + SECOND);
    Check(Same(before, now), "until it is turned on every bit is as it was");
    const Sound end(plain.begin() + 2 * (3 * SECOND / 2), plain.begin() + 4 * SECOND);
    const Sound ends(changed.begin() + 2 * (3 * SECOND / 2), changed.end());
    Check(Apart(end, ends) > 0.005 && Apart(end, ends, SECOND / 12) < 1e-7 && Same(end, ends, SECOND / 4),
          "after it is turned off nothing of it is left, and every bit is as it was");
  }
  {
    // a tone, which shows every step: what one frame changes, and what that changes
    const auto tone = [](size_t c, size_t i) { return c == LFE ? 0.0f : 0.05f * std::sin(static_cast<float>(i) * 0.02f + static_cast<float>(c)); };
    const auto rough = [](const Sound& s, size_t from)
    {
      double most = 0;
      for (size_t i = 2 * from + 4; i < s.size(); ++i)
        most = std::max(most, std::abs(static_cast<double>(s[i]) - 2 * static_cast<double>(s[i - 2]) + static_cast<double>(s[i - 4])));
      return most;
    };
    CBinaural a(SEVEN, RATE, 480, head);
    Sound sound;
    Play(a, 8, SECOND, 480, tone, sound);
    const double usual = rough(sound, SECOND / 2);
    size_t at = SECOND;
    for (const auto& to : {soft, wide, std::shared_ptr<const RoomFilters>{}, wide, soft, std::shared_ptr<const RoomFilters>{}})
    {
      a.ChangeRoom(to);
      Play(a, 8, SECOND / 2, 480, tone, sound, at);
      at += SECOND / 2;
    }
    Check(rough(sound, SECOND / 2) < 1.6 * usual, Say("no step from one to another: %.1e, where the tone has %.1e", rough(sound, SECOND / 2), usual));
  }
  {
    // a seek
    CBinaural a(SEVEN, RATE, 480, head), b(SEVEN, RATE, 480, head);
    a.ChangeRoom(wide);
    b.ChangeRoom(wide);
    Sound first, again;
    Play(a, 8, SECOND / 2, 480, Noise, first);
    Sound other;
    Play(b, 8, SECOND / 2, 480, [](size_t c, size_t i) { return 4 * Noise(c, i + 99999); }, other);
    b.Reset();
    Check(b.Tail() == 0, "after a seek nothing is left");
    Check(b.Room() == Room::WIDE, "after a seek the room is there");
    Play(b, 8, SECOND / 2, 480, Noise, again);
    Check(Same(first, again), "after a seek nothing of before is heard");
    b.ChangeRoom(soft);
    b.Reset();
    Check(b.Room() == Room::SOFT && b.ChangeRoom(wide), "a seek ends a change");
  }
  {
    // the end: the same as with silence after it, whole, and then nothing
    CBinaural a(SEVEN, RATE, 480, head), b(SEVEN, RATE, 480, head);
    a.ChangeRoom(wide);
    b.ChangeRoom(wide);
    Sound silence, drained;
    Play(a, 8, SECOND / 4 + 77, 480, Noise, silence);
    Play(a, 8, SECOND / 2, 480, [](size_t, size_t) { return 0.0f; }, silence);
    Play(b, 8, SECOND / 4 + 77, 480, Noise, drained);
    const size_t played = drained.size() / 2;
    Check(b.Tail() > SECOND / 4 && b.Tail() < SECOND / 2, Say("the end lasts %.0f frames", static_cast<double>(b.Tail())));
    size_t gave = 0;
    while (b.Tail() > 0 && gave < SECOND)
    {
      const size_t had = drained.size();
      drained.resize(had + 2 * 333);
      uint8_t* dst[1] = {reinterpret_cast<uint8_t*>(&drained[had])};
      const size_t n = b.Drain(dst, false, 333);
      drained.resize(had + 2 * n);
      gave += n;
      Check(b.Drained() == gave, "it says how much of the end went out");
    }
    Check(gave < SECOND / 2, "the end has an end");
    Check(Energy(drained, played + SECOND / 10, played + gave) > 0, "the room goes on after the last sound");
    silence.resize(drained.size());
    Check(Apart(silence, drained) < 1e-6, Say("the end is whole: %.1e", Apart(silence, drained)));
    Check(Energy(drained, played + gave - 48, played + gave) < 1e-10, "and it ends in silence");
  }
  {
    // one damaged sample, and everything at full scale
    CBinaural a(MOST, RATE, 480, head);
    a.ChangeRoom(wide);
    Sound out;
    Play(a, 16, SECOND / 10, 480, [](size_t c, size_t i) { return c == 5 && i == 1000 ? std::numeric_limits<float>::quiet_NaN() : c == 7 && i == 2000 ? std::numeric_limits<float>::infinity() : 0.0f; }, out);
    Check(std::ranges::all_of(out, [](float x) { return x == 0.0f; }), "a damaged sample is silence");
    Sound loud;
    Play(a, 16, SECOND, 480, [](size_t c, size_t i) { return i / 200 % 2 ? 1.0f : Noise(c, i) * 20; }, loud);
    Check(std::ranges::all_of(loud, [](float x) { return std::abs(x) <= 1.0f; }), "nothing goes over full scale");
  }
}

void TestInUse()
{
  auto& inUse = RoomInUse::Get();
  const auto head = Head(48000), other = Head(48000, 2);
  std::shared_ptr<const RoomFilters> room = RoomFor(Room::SOFT, 48000);
  Check(inUse.Now() == Room::NONE && inUse.For(head, room) && !room, "nobody has asked for a room: none, at once");
  const auto before = inUse.Version();
  inUse.Use(Room::SOFT);
  Check(inUse.Version() != before, "who plays is told");
  const auto now = std::chrono::steady_clock::now();
  const bool ready = inUse.For(head, room);
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - now).count();
  Check(!ready && took < 0.02, Say("who plays does not make it: %.3f s", took));
  // (how long it takes is not what this looks at: a loaded PC, or the sanitizers, take seconds)
  bool told = true;
  const auto wait = [&](const std::shared_ptr<const Filters>& which)
  {
    while (told)
    {
      const auto version = inUse.Version();
      if (inUse.For(which, room))
        return true;
      for (int k = 0; k < 3000 && inUse.Version() == version; ++k)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      if (inUse.Version() == version)
        told = false; // nobody says that it is ready
    }
    return false;
  };
  Check(wait(head) && room && room->room == Room::SOFT && room->sampleRate == 48000, "it is ready later, and who plays is told");
  const auto first = room;
  Check(wait(other) && room && room != first, "another head has a room of its own");
  Check(inUse.For(head, room) && room == first, "the one of before is there at once");
  inUse.Use(Room::WIDE);
  Check(wait(head) && room && room->room == Room::WIDE, "the other room");
  inUse.Use(Room::NONE);
  Check(inUse.For(head, room) && !room, "none, at once");
  Check(!AE::EARS::MakeRoom(*Head(48000), Room::NONE), "no room is nothing");
  Check(AE::EARS::RoomOf(0) == Room::NONE && AE::EARS::RoomOf(1) == Room::SOFT && AE::EARS::RoomOf(2) == Room::WIDE &&
            AE::EARS::RoomOf(3) == Room::NONE && AE::EARS::RoomOf(-1) == Room::NONE,
        "what the setting keeps");
}

// The sound that goes around the listener ("Listening profile"): in a room as well
void TestWalk()
{
  const auto dry = AE::EARS::MakeWalk({}, 48000);
  const auto power = [](const AE::EARS::Walk& walk)
  {
    double sum = 0;
    for (const int16_t x : walk.samples)
      sum += static_cast<double>(x) * x;
    return sum;
  };
  for (const Room room : {Room::SOFT, Room::WIDE})
  {
    const auto walk = AE::EARS::MakeWalk({}, 48000, RoomFor(room, 48000));
    Check(walk.samples.size() == dry.samples.size() && walk.steps.size() == dry.steps.size(), "as long as the other one, to take its place");
    Check(walk.samples != dry.samples && std::abs(Db(power(walk) / power(dry))) < 0.3, Say("as loud: %.2f dB", Db(power(walk) / power(dry))));
    Check(std::ranges::all_of(walk.samples, [](int16_t x) { return std::abs(x) < 24000; }), "far from full scale");
    // each place is where it was: what one ear has against the other goes the same way
    size_t same = 0;
    for (const auto& step : dry.steps)
    {
      const auto side = [&step](const AE::EARS::Walk& of)
      {
        double ears[2]{};
        for (size_t i = step.first - 2400; i < std::min(step.first + 2400, of.samples.size() / 2); ++i)
          for (size_t ear = 0; ear < 2; ++ear)
            ears[ear] += static_cast<double>(of.samples[2 * i + ear]) * of.samples[2 * i + ear];
        return Db(ears[1] / ears[0]);
      };
      const double was = side(dry), is = side(walk);
      same += std::abs(was) < 2 ? std::abs(is) < 2.5 : was * is > 0 && std::abs(is) < std::abs(was) + 1;
    }
    Check(same == dry.steps.size(), Say("each place on its side: %.0f of %.0f", static_cast<double>(same), static_cast<double>(dry.steps.size())));
  }
}

double Now()
{
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return static_cast<double>(t.tv_sec) + 1e-9 * static_cast<double>(t.tv_nsec);
}
void Cost()
{
  constexpr unsigned int RATE = 48000;
  constexpr size_t PACKET = 1024;
  double costs[3];
  for (const Room room : {Room::NONE, Room::SOFT, Room::WIDE})
  {
    const double made = Now();
    const auto filters = RoomFor(room, RATE);
    const double making = Now() - made;
    CBinaural b(MOST, RATE, PACKET, Head(RATE));
    b.ChangeRoom(filters);
    Sound out(2 * PACKET);
    uint8_t* dst[1] = {reinterpret_cast<uint8_t*>(out.data())};
    double spent = 0, worst = 0;
    size_t packets = 0;
    for (; packets < 20 * RATE / PACKET; ++packets)
    {
      for (size_t c = 0; c < 16; ++c)
        for (size_t i = 0; i < PACKET; ++i)
          reinterpret_cast<float*>(b.Input()[c])[i] = Noise(c, packets * PACKET + i);
      const double from = Now();
      b.Render(dst, false, PACKET);
      spent += Now() - from;
      worst = std::max(worst, Now() - from);
    }
    costs[static_cast<int>(room)] = 100 * spent * RATE / static_cast<double>(packets * PACKET);
    std::printf("room %d, 9.1.6 at 48 kHz: %.2f %% of a core, the slowest packet of 21.3 ms in %.2f ms, made in %.0f ms\n", static_cast<int>(room),
                costs[static_cast<int>(room)], 1000 * worst, 1000 * making);
  }
  std::printf("a room costs %.2f and %.2f times what the speakers do\n", costs[1] / costs[0] - 1, costs[2] / costs[0] - 1);
}
} // namespace

// What is heard of the objects of a track (AEObjectEars.h) comes here as both ears hear it, in place of some of the mix. One
// where a speaker stands is heard as that speaker is, in a room too: the room answers to the mix, which has it in it
void TestTheObjects()
{
  constexpr unsigned int RATE = 48000;
  constexpr size_t FRAMES = RATE * 45 / 100;
  const auto head = Head(RATE);
  const auto thirds = Thirds(90, 16000);
  const auto play = [&](size_t channel, size_t place, Room room, size_t block, float share, bool whileItPlays = false)
  {
    CBinaural b(SEVEN, RATE, 480, head);
    if (!whileItPlays)
      b.ChangeRoom(RoomFor(room, RATE));
    Sound out, left(FRAMES), right(FRAMES);
    const size_t at = whileItPlays ? RATE / 10 : 0;
    for (size_t i = 0; i < head->taps; ++i)
    {
      left[at + i] = static_cast<float>(0.5 * static_cast<double>(share) * head->from[place][Filters::BEFORE + 2 * i]);
      right[at + i] = static_cast<float>(0.5 * static_cast<double>(share) * head->from[place][Filters::BEFORE + 2 * i + 1]);
    }
    const Sound shares(FRAMES, share);
    for (size_t from = 0; from < FRAMES; from += block)
    {
      if (whileItPlays && from == 480)
        b.ChangeRoom(RoomFor(room, RATE));
      const size_t n = std::min(block, FRAMES - from);
      for (size_t c = 0; c < 8; ++c)
        for (size_t i = 0; i < n; ++i)
          reinterpret_cast<float*>(b.Input()[c])[i] = c == channel && from + i == at ? 0.5f : 0.0f;
      out.resize(2 * (from + n));
      uint8_t* dst[1] = {reinterpret_cast<uint8_t*>(&out[2 * from])};
      AE::OBJECTS::Sound objects{{&left[from], &right[from], &shares[from]}, head->delay / RATE, share > 0, share >= 1};
      b.Render(dst, false, n, share < 0 ? AE::OBJECTS::Sound{} : objects);
    }
    return out;
  };
  double most = 0;
  for (const auto& [channel, azimuth] : {std::pair<size_t, int>{0, -30}, {2, 0}, {7, 90}})
  {
    const size_t place = AE::EARS::Where(azimuth);
    const std::string who = "an object at " + std::to_string(azimuth) + " degrees";
    Check(Apart(play(channel, place, Room::NONE, 480, 1), play(channel, place, Room::NONE, 480, -1)) < 1e-6,
          who + " is its speaker, without a room");
    for (const Room room : {Room::SOFT, Room::WIDE})
    {
      const std::string where = who + (room == Room::SOFT ? ", soft" : ", wide");
      const Sound speaker = play(channel, place, room, 480, -1), object = play(channel, place, room, 480, 1);
      const auto a = Power(speaker, thirds, RATE), b = Power(object, thirds, RATE);
      double worst = 0;
      for (size_t i = 0; i < thirds.size(); ++i)
        worst = std::max(worst, std::abs(Db(b[i] / a[i])));
      most = std::max(most, worst);
      Check(worst < 0.4, where + Say(": %.2f dB from its speaker in a third of an octave", worst));
      const double later20 = Apart(speaker, object, head->taps + RATE / 50);
      Check(later20 < 1e-5, where + Say(": the room is the same, %.1e off", later20));
      Check(Apart(object, play(channel, place, room, 111, 1)) < 1e-6, where + ": the size of the packets changes nothing");
      const auto half = Power(play(channel, place, room, 480, 0.5f), thirds, RATE);
      double between = 0;
      for (size_t i = 0; i < thirds.size(); ++i)
        between = std::max(between, std::abs(Db(half[i] / a[i])));
      Check(between <= worst + 0.01, where + Say(": half from each, %.2f dB", between));
      Check(Same(play(channel, place, room, 480, 0), speaker), where + ": with nothing from it every bit is of the speaker");
      const Sound later = play(channel, place, room, 480, 1, true);
      const Sound cut(later.begin() + 2 * (RATE / 10), later.end()), had(object.begin(), object.begin() + static_cast<std::ptrdiff_t>(cut.size()));
      Check(Apart(cut, had) < 2e-3, where + Say(": the same in a room that came while it played: %.1e", Apart(cut, had)));
    }
  }
  std::printf("  an object where a speaker is: %.2f dB from it at the most, in a room\n", most);
}

int main(int argc, char** argv)
{
  if (argc > 1 && std::string(argv[1]) == "cost")
  {
    Cost();
    return 0;
  }
  if (argc == 1)
  {
    TestEverySpeaker();
    TestTheRoomItself();
  }
  TestStream();
  TestTheObjects();
  TestInUse();
  TestWalk();
  std::printf("LISTENINGROOM %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
