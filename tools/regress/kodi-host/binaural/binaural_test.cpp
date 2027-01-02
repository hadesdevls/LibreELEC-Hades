// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The surround of headphones (xbmc/cores/AudioEngine/Utils/AEBinaural.h), by what comes out of it:
//  - the bass of every speaker reaches both ears as loud as the rest (the responses that were measured are 2.9 ms long
//    and fall 10 dB there), at every rate;
//  - what tells the sides apart, the ratio of the two ears at each frequency, is that of the measurement;
//  - the LFE is played at the level asked for, and nothing else is: 10 dB over the others as in a room if nobody asks, up to
//    120 Hz, in step with the bass of the others, and to its end;
//  - what comes out is as late as the engine is told;
//  - the size of the blocks changes nothing, a seek leaves nothing, silence ends in zeros, no sample passes full scale;
//  - what is over full scale comes down to it between the samples too, which is what a converter plays;
//  - every layout of a track goes to the speakers that it has, overhead ones too, each where it is; one with others or
//    with no surround is left alone, and a high rate is rendered at 44.1 or 48 kHz;
//  - another head while it plays: no gap and no step, and after 50 ms it is that one.
// And in the source (KODI_TREE): what the mode puts aside, it does for its own output alone, also for one that takes the
// place of another later.
#include "cores/AudioEngine/Utils/AEBinaural.h"
#include "cores/AudioEngine/Utils/HadesHrir.h"

#include <complex>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using ActiveAE::CBinaural;
using Value = std::complex<double>;

constexpr uint64_t FIVE = AV_CH_LAYOUT_5POINT1_BACK, SEVEN = AV_CH_LAYOUT_7POINT1;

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

struct Ears
{
  std::vector<float> ear[2];
};

// the head that is here, ready for a rate
std::shared_ptr<const AE::EARS::Filters> Here(unsigned int rate, double size = 1.0)
{
  static std::map<std::pair<unsigned int, double>, std::shared_ptr<const AE::EARS::Filters>> all;
  auto& one = all[{rate, size}];
  if (!one)
    one = AE::EARS::Make({nullptr, size}, rate);
  return one;
}

struct Phones : CBinaural
{
  Phones(uint64_t bed, unsigned int rate) : CBinaural(bed, rate, rate / 100, Here(rate)) {}
};

// a block at a time, as the engine gives them: fill(channel, frame) is the sample of a speaker
template<class Fill>
Ears Play(CBinaural& b, unsigned int channels, size_t frames, size_t block, Fill&& fill, size_t from = 0)
{
  Ears out;
  std::vector<float> l(block), r(block);
  uint8_t* dst[2] = {reinterpret_cast<uint8_t*>(l.data()), reinterpret_cast<uint8_t*>(r.data())};
  for (size_t at = 0; at < frames; at += block)
  {
    const size_t n = std::min(block, frames - at);
    for (unsigned int c = 0; c < channels; ++c)
      for (size_t i = 0; i < n; ++i)
        reinterpret_cast<float*>(b.Input()[c])[i] = fill(c, from + at + i);
    b.Render(dst, true, n);
    out.ear[0].insert(out.ear[0].end(), l.begin(), l.begin() + n);
    out.ear[1].insert(out.ear[1].end(), r.begin(), r.begin() + n);
  }
  return out;
}

Value At(const std::vector<float>& h, double hz, double rate)
{
  Value sum = 0, turn = 1;
  const Value step = std::polar(1.0, -2 * std::numbers::pi * hz / rate);
  for (const float x : h)
  {
    sum += static_cast<double>(x) * turn;
    turn *= step;
  }
  return sum;
}

double Db(double x)
{
  return 20 * std::log10(x);
}

const char* const NAMES[8] = {"FL", "FR", "FC", "LFE", "BL", "BR", "SL", "SR"};

// where a speaker of a bed is heard from, to the right and up, by the layouts that are written down (BS.775, BS.2051)
constexpr std::pair<int, int> PLACES[8] = {{-30, 0}, {30, 0}, {0, 0}, {0, 0}, {-110, 0}, {110, 0}, {-90, 0}, {90, 0}};

// what was measured from there, of an ear
std::vector<float> Measured(std::pair<int, int> at, int ear)
{
  const size_t n = AE::EARS::Where(std::abs(at.first), at.second);
  std::vector<float> h;
  for (size_t i = 0; i < 128; ++i)
    h.push_back(HADES::HRIR::kRightSide[n][2 * i + (at.first < 0 ? 1 - ear : ear)] / 32768.0f);
  return h;
}
std::vector<float> Measured(unsigned int c, bool seven, int ear)
{
  return Measured(seven && (c == 4 || c == 5) ? std::pair{c == 4 ? -150 : 150, 0} : PLACES[c], ear);
}

void TestSpeakers()
{
  for (const unsigned int rate : {32000u, 44100u, 48000u, 96000u, 192000u})
    for (const bool seven : {false, true})
    {
      const unsigned int channels = seven ? 8 : 6;
      for (unsigned int c = 0; c < channels; ++c)
      {
        Phones b(seven ? SEVEN : FIVE, rate);
        // (60 ms: the shelf has gone below -100 dB)
        const Ears out = Play(b, channels, rate * 6 / 100, rate / 100,
                              [c](unsigned int of, size_t i) { return of == c && i == 0 ? 1.0f : 0.0f; });
        const std::string who = std::to_string(rate) + " Hz, " + (seven ? "7.1 " : "5.1 ") + NAMES[c];
        double low = 1e9, high = -1e9, apart = 0, treble = 0;
        for (const double hz : {20., 25., 31.5, 40., 50., 63., 80.})
          for (const auto& ear : out.ear)
          {
            // (half of full scale is the room left for the sum of the speakers)
            const double db = Db(std::abs(At(ear, hz, rate)) / 0.5);
            low = std::min(low, db);
            high = std::max(high, db);
          }
        // (the LFE has its own: TestLfe())
        if (c != 3)
          Check(low > -1.6 && high < 1.6, who + ": the bass from " + std::to_string(low) + " to " + std::to_string(high) + " dB");
        for (const double hz : {31.5, 63., 125., 250., 500., 1000., 2000., 4000., 6000., 8000.})
        {
          const Value l = At(Measured(c, seven, 0), hz, 44100), r = At(Measured(c, seven, 1), hz, 44100);
          const Value gl = At(out.ear[0], hz, rate), gr = At(out.ear[1], hz, rate);
          // (each ear by the other's: no division by a notch)
          apart = std::max(apart, std::abs(gl * r - gr * l) / (std::abs(l) * std::abs(r)));
          if (hz >= 2000)
            for (const auto& [got, was] : {std::pair{gl, l}, std::pair{gr, r}})
              treble = std::max(treble, std::fabs(Db(std::abs(got) / std::abs(was) / 0.5)));
        }
        Check(apart < 0.01, who + ": the two ears " + std::to_string(apart) + " from the measurement");
        if (c != 3)
          Check(treble < 0.1, who + ": above 2 kHz " + std::to_string(treble) + " dB from the measurement");
      }
    }
}

void TestLfe()
{
  const auto impulse = [](unsigned int c) {
    return [c](unsigned int of, size_t i) { return of == c && i == 0 ? 0.25f : 0.0f; };
  };
  for (const unsigned int c : {0u, 2u, 3u, 5u})
  {
    Phones plain(FIVE, 48000), more(FIVE, 48000);
    plain.SetLfe(1.0);
    more.SetLfe(3.0);
    const Ears a = Play(plain, 6, 2880, 480, impulse(c)), b = Play(more, 6, 2880, 480, impulse(c));
    double off = 0;
    for (int e = 0; e < 2; ++e)
      for (size_t i = 0; i < a.ear[e].size(); ++i)
        off = std::max(off, std::fabs(static_cast<double>(b.ear[e][i]) - static_cast<double>(a.ear[e][i]) * (c == 3 ? 3.0 : 1.0)));
    Check(off < 1e-6, std::string(NAMES[c]) + " with the LFE at 300 %: " + std::to_string(off) + " from what it is to be");
  }
  for (const unsigned int rate : {32000u, 44100u, 48000u, 96000u, 192000u})
  {
    const std::string at = std::to_string(rate) + " Hz: ";
    const auto heard = [&](bool centre, bool lfe) {
      Phones b(FIVE, rate);
      return Play(b, 6, rate / 5, rate / 100,
                  [=](unsigned int of, size_t i) { return i == 0 && ((of == 2 && centre) || (of == 3 && lfe)) ? 0.1f : 0.0f; });
    };
    const Ears centre = heard(true, false), lfe = heard(false, true), both = heard(true, true);
    double level = 0, sum = 0;
    for (const double hz : {20., 30., 40., 60., 80.})
    {
      const double of = std::abs(At(centre.ear[0], hz, rate)), low = std::abs(At(lfe.ear[0], hz, rate));
      // (what is left of 10 dB by a crossover at 120 Hz)
      level = std::max(level, std::fabs(Db(low / of) - 10 + Db(1 + std::pow(hz / 120, 4))));
      sum = std::max(sum, std::fabs(Db(std::abs(At(both.ear[0], hz, rate)) / (of + low))));
    }
    Check(level < 0.05, at + "the LFE is " + std::to_string(level) + " dB from 10 dB over the center");
    Check(sum < 0.05, at + "the bass of both together loses " + std::to_string(sum) + " dB");
    const double above = Db(std::abs(At(lfe.ear[0], 1000, rate)) / std::abs(At(centre.ear[0], 1000, rate)));
    Check(above < -60, at + "at 1 kHz the LFE is at " + std::to_string(above) + " dB");
    // the highest sample of the center, which is what the voices are heard by
    Phones b(FIVE, rate);
    const auto highest = std::ranges::max_element(centre.ear[0], {}, [](float x) { return std::fabs(x); });
    const double late = static_cast<double>(highest - centre.ear[0].begin());
    Check(std::fabs(late - b.Delay()) < 1.5 * rate / 44100, at + "it comes after " + std::to_string(late) + " samples, and says " +
                                                      std::to_string(b.Delay()));
    // an LFE that stops at once: all of it is heard, and then nothing is left
    const auto stops = [](unsigned int of, size_t) { return of == 3 ? 0.25f : 0.0f; };
    Phones whole(FIVE, rate), cut(FIVE, rate);
    const Ears all = Play(whole, 6, rate / 4, rate / 100, [&](unsigned int of, size_t i) { return i < rate / 10 ? stops(of, i) : 0.0f; });
    Ears end = Play(cut, 6, rate / 10, rate / 100, stops);
    std::vector<float> l(rate / 100), r(rate / 100);
    uint8_t* dst[2] = {reinterpret_cast<uint8_t*>(l.data()), reinterpret_cast<uint8_t*>(r.data())};
    for (size_t n; end.ear[0].size() < rate / 4 && (n = cut.Drain(dst, true, rate / 100)) > 0;)
      end.ear[0].insert(end.ear[0].end(), l.begin(), l.begin() + n);
    double off = 0;
    for (size_t i = 0; i < std::min(all.ear[0].size(), end.ear[0].size()); ++i)
      off = std::max(off, std::fabs(static_cast<double>(all.ear[0][i] - end.ear[0][i])));
    Check(off < 1e-6 && end.ear[0].size() > rate * 14 / 100 && cut.Tail() == 0,
          at + "the end of an LFE is " + std::to_string(off) + " from whole");
  }
}

void TestStream()
{
  // a tone of 40 Hz, noise and an edge in every speaker
  const auto film = [](unsigned int c, size_t i) {
    const uint32_t noise = (static_cast<uint32_t>(i) * 2654435761u) ^ (c * 40503u);
    return static_cast<float>(0.1 * std::sin(i * 2 * std::numbers::pi * 40 / 48000 + c) +
                              0.05 * ((noise >> 12 & 1023) / 511.5 - 1) + (i > 3000 ? 0.02 : 0));
  };
  Phones a(SEVEN, 48000), b(SEVEN, 48000);
  const Ears one = Play(a, 8, 9600, 11, film), other = Play(b, 8, 9600, 257, film);
  Check(one.ear[0] == other.ear[0] && one.ear[1] == other.ear[1], "blocks of 11 and of 257 give the same samples");

  // a seek: nothing of before, in either ear
  a.Reset();
  Phones fresh(SEVEN, 48000);
  const Ears after = Play(a, 8, 960, 480, film, 5000), clean = Play(fresh, 8, 960, 480, film, 5000);
  Check(after.ear[0] == clean.ear[0] && after.ear[1] == clean.ear[1], "after a seek, as one just made");

  // the end: what is left of the response once, and silence is silence
  Check(a.Tail() > 0, "a response is still to come at the end");
  std::vector<float> l(480), r(480);
  uint8_t* dst[2] = {reinterpret_cast<uint8_t*>(l.data()), reinterpret_cast<uint8_t*>(r.data())};
  const size_t tail = a.Tail();
  size_t drained = 0;
  for (size_t n = 0; drained <= tail && (n = a.Drain(dst, true, 100)) > 0;)
    drained += n;
  Check(drained == tail && a.Tail() == 0, "the end of the response comes once");
  const Ears silence = Play(b, 8, 48000, 480, [](unsigned int, size_t) { return 0.0f; });
  bool zeros = true;
  for (int e = 0; e < 2; ++e)
    for (size_t i = 24000; i < 48000; ++i)
      zeros &= silence.ear[e][i] == 0.0f;
  Check(zeros, "half a second into a silence, zeros");

  // full scale in every speaker, the LFE at its most
  Phones loud(SEVEN, 48000);
  loud.SetLfe(3.0);
  const Ears full = Play(loud, 8, 48000, 480, [](unsigned int c, size_t i) {
    return static_cast<float>((c & 1 ? 0.7 : 1.0) * std::sin(i * 2 * std::numbers::pi * 40 / 48000));
  });
  float most = 0;
  for (int e = 0; e < 2; ++e)
    for (const float x : full.ear[e])
      most = std::max(most, std::fabs(x));
  Check(most <= 1.0f && most > 0.9f, "full scale in every speaker comes to " + std::to_string(most));
}

void TestLayouts()
{
  constexpr uint64_t TOP_FRONT = AV_CH_TOP_FRONT_LEFT | AV_CH_TOP_FRONT_RIGHT;
  struct
  {
    const char* name;
    uint64_t layout, bed;
  } const cases[] = {{"mono", AV_CH_LAYOUT_MONO, 0},
                     {"stereo", AV_CH_LAYOUT_STEREO, 0},
                     {"2.1", AV_CH_LAYOUT_2POINT1, 0},
                     {"3.0", AV_CH_LAYOUT_SURROUND, AV_CH_LAYOUT_5POINT1},
                     {"3.1", AV_CH_LAYOUT_3POINT1, AV_CH_LAYOUT_5POINT1},
                     {"3.0 with a back center", AV_CH_LAYOUT_2_1, AV_CH_LAYOUT_7POINT1},
                     {"4.0", AV_CH_LAYOUT_4POINT0, AV_CH_LAYOUT_7POINT1},
                     {"4.1", AV_CH_LAYOUT_4POINT1, AV_CH_LAYOUT_7POINT1},
                     {"quad", AV_CH_LAYOUT_QUAD, AV_CH_LAYOUT_5POINT1_BACK},
                     {"quad (side)", AV_CH_LAYOUT_2_2, AV_CH_LAYOUT_5POINT1},
                     {"5.0", AV_CH_LAYOUT_5POINT0_BACK, AV_CH_LAYOUT_5POINT1_BACK},
                     {"5.0 (side)", AV_CH_LAYOUT_5POINT0, AV_CH_LAYOUT_5POINT1},
                     {"5.1", AV_CH_LAYOUT_5POINT1_BACK, AV_CH_LAYOUT_5POINT1_BACK},
                     {"5.1 (side)", AV_CH_LAYOUT_5POINT1, AV_CH_LAYOUT_5POINT1},
                     {"6.0", AV_CH_LAYOUT_6POINT0, AV_CH_LAYOUT_7POINT1},
                     {"6.1", AV_CH_LAYOUT_6POINT1, AV_CH_LAYOUT_7POINT1},
                     {"6.1 (back)", AV_CH_LAYOUT_6POINT1_BACK, AV_CH_LAYOUT_7POINT1},
                     {"7.0", AV_CH_LAYOUT_7POINT0, AV_CH_LAYOUT_7POINT1},
                     {"7.1", AV_CH_LAYOUT_7POINT1, AV_CH_LAYOUT_7POINT1},
                     {"6.1 (front)", AV_CH_LAYOUT_6POINT1_FRONT, AV_CH_LAYOUT_5POINT1 | CBinaural::WIDE},
                     {"7.1 (wide)", AV_CH_LAYOUT_7POINT1_WIDE, AV_CH_LAYOUT_7POINT1_WIDE},
                     {"5.1.2", AV_CH_LAYOUT_5POINT1POINT2_BACK, AV_CH_LAYOUT_5POINT1POINT2_BACK},
                     {"5.1.4", AV_CH_LAYOUT_5POINT1POINT4_BACK, AV_CH_LAYOUT_5POINT1POINT4_BACK},
                     {"5.0.2 (side)", AV_CH_LAYOUT_5POINT0 | TOP_FRONT, AV_CH_LAYOUT_5POINT1 | TOP_FRONT},
                     {"7.1.4", AV_CH_LAYOUT_7POINT1POINT4_BACK, AV_CH_LAYOUT_7POINT1POINT4_BACK},
                     {"9.1.6", AV_CH_LAYOUT_9POINT1POINT6, AV_CH_LAYOUT_9POINT1POINT6},
                     {"stereo with two overhead", AV_CH_LAYOUT_STEREO | TOP_FRONT, AV_CH_LAYOUT_5POINT1 | TOP_FRONT},
                     {"half of the pair overhead", AV_CH_LAYOUT_5POINT1 | AV_CH_TOP_FRONT_LEFT, 0},
                     {"half of the wide pair", AV_CH_LAYOUT_7POINT1 | AV_CH_FRONT_LEFT_OF_CENTER, 0},
                     {"22.2", AV_CH_LAYOUT_22POINT2, 0},
                     {"a front pair and one surround", AV_CH_LAYOUT_STEREO | AV_CH_SIDE_LEFT, 0},
                     {"no front pair", AV_CH_LAYOUT_5POINT1 & ~static_cast<uint64_t>(AV_CH_FRONT_RIGHT), 0},
                     {"none", 0, 0}};
  for (const auto& c : cases)
    Check(CBinaural::BedOf(c.layout) == c.bed, std::string("the speakers of ") + c.name);
  const std::pair<unsigned int, unsigned int> rates[] = {{32000, 32000}, {44100, 44100}, {48000, 48000}, {88200, 44100},
                                                         {96000, 48000}, {176400, 44100}, {192000, 48000}, {352800, 44100}};
  for (const auto& [rate, at] : rates)
    Check(CBinaural::RenderRate(rate) == at, std::to_string(rate) + " Hz is rendered at " + std::to_string(at));
}

// Each speaker of the layouts with others than 7.1, from where it is: the ratio of the ears, and the level, of what was
// measured there and nowhere else.
void TestPlaces()
{
  using Places = std::map<uint64_t, std::pair<int, int>>;
  const Places above{{AV_CH_TOP_FRONT_LEFT, {-45, 40}},  {AV_CH_TOP_FRONT_RIGHT, {45, 40}}, {AV_CH_TOP_SIDE_LEFT, {-90, 40}},
                     {AV_CH_TOP_SIDE_RIGHT, {90, 40}},   {AV_CH_TOP_BACK_LEFT, {-135, 40}}, {AV_CH_TOP_BACK_RIGHT, {135, 40}},
                     {AV_CH_TOP_FRONT_CENTER, {0, 40}},  {AV_CH_TOP_BACK_CENTER, {180, 40}}, {AV_CH_TOP_CENTER, {0, 90}},
                     {AV_CH_FRONT_LEFT, {-30, 0}},       {AV_CH_FRONT_RIGHT, {30, 0}},      {AV_CH_FRONT_CENTER, {0, 0}},
                     {AV_CH_LOW_FREQUENCY, {0, 0}}};
  const auto with = [&](Places more)
  {
    more.insert(above.begin(), above.end());
    return more;
  };
  const Places five = with({{AV_CH_BACK_LEFT, {-110, 0}}, {AV_CH_BACK_RIGHT, {110, 0}}, {AV_CH_SIDE_LEFT, {-110, 0}},
                            {AV_CH_SIDE_RIGHT, {110, 0}}, {AV_CH_FRONT_LEFT_OF_CENTER, {-15, 0}},
                            {AV_CH_FRONT_RIGHT_OF_CENTER, {15, 0}}});
  const Places seven = with({{AV_CH_BACK_LEFT, {-150, 0}}, {AV_CH_BACK_RIGHT, {150, 0}}, {AV_CH_SIDE_LEFT, {-90, 0}},
                             {AV_CH_SIDE_RIGHT, {90, 0}}, {AV_CH_FRONT_LEFT_OF_CENTER, {-60, 0}},
                             {AV_CH_FRONT_RIGHT_OF_CENTER, {60, 0}}});
  const std::tuple<const char*, uint64_t, const Places&> all[] = {
      {"5.1.2", AV_CH_LAYOUT_5POINT1POINT2_BACK, five}, {"5.1.4", AV_CH_LAYOUT_5POINT1POINT4_BACK, five},
      {"7.1 (wide)", AV_CH_LAYOUT_7POINT1_WIDE, five},  {"7.1.4", AV_CH_LAYOUT_7POINT1POINT4_BACK, seven},
      {"9.1.6", AV_CH_LAYOUT_9POINT1POINT6, seven},     {"all that there is a place for", SEVEN | CBinaural::OVERHEAD | CBinaural::WIDE, seven}};
  for (const auto& [name, layout, places] : all)
  {
    const uint64_t bed = CBinaural::BedOf(layout);
    const auto channels = static_cast<unsigned int>(std::popcount(bed));
    unsigned int c = 0;
    for (int bit = 0; bit < 64; ++bit)
    {
      const uint64_t speaker = uint64_t{1} << bit;
      if (!(bed & speaker))
        continue;
      const unsigned int mine = c++;
      if (speaker == AV_CH_LOW_FREQUENCY)
        continue;
      const std::string who = std::string(name) + ", speaker " + std::to_string(bit);
      const auto at = places.at(speaker);
      Phones b(bed, 48000);
      const Ears out = Play(b, channels, 2880, 480, [mine](unsigned int of, size_t i) { return of == mine && i == 0 ? 1.0f : 0.0f; });
      double apart = 0, treble = 0;
      for (const double hz : {250., 500., 1000., 2000., 4000., 6000., 8000.})
      {
        const Value l = At(Measured(at, 0), hz, 44100), r = At(Measured(at, 1), hz, 44100);
        const Value gl = At(out.ear[0], hz, 48000), gr = At(out.ear[1], hz, 48000);
        apart = std::max(apart, std::abs(gl * r - gr * l) / (std::abs(l) * std::abs(r)));
        if (hz >= 2000)
          for (const auto& [got, was] : {std::pair{gl, l}, std::pair{gr, r}})
            treble = std::max(treble, std::fabs(Db(std::abs(got) / std::abs(was) / 0.5)));
      }
      Check(apart < 0.01 && treble < 0.1, who + ": " + std::to_string(apart) + " and " + std::to_string(treble) +
                                              " dB from what was measured at " + std::to_string(at.first) + ", " + std::to_string(at.second));
    }
  }
}

// how high a wave goes, by eight times the samples and a window much longer than what plays uses
double TruePeak(const std::vector<float>& of)
{
  constexpr int REACH = 48;
  double most = 0;
  for (size_t at = REACH; at + REACH < of.size(); ++at)
    for (int p = 0; p < 8; ++p)
    {
      double sum = p == 0 ? static_cast<double>(of[at]) : 0;
      for (int i = 1 - REACH; p > 0 && i <= REACH; ++i)
      {
        const double x = std::numbers::pi * (p / 8.0 - i);
        const double window = std::cos(x / (2 * REACH + 1));
        sum += static_cast<double>(of[at + i]) * std::sin(x) / x * window * window;
      }
      most = std::max(most, std::fabs(sum));
    }
  return most;
}

void TestPeaks()
{
  // Quarter of the rate, where the samples miss the top of the wave by 3 dB, noise and bass, all of them too loud.
  const std::pair<const char*, float (*)(unsigned int, size_t)> sounds[] = {
      {"a tone at a quarter of the rate", [](unsigned int, size_t i) { return static_cast<float>(std::sin(i * std::numbers::pi / 2 + std::numbers::pi / 4)); }},
      {"a tone near it", [](unsigned int, size_t i) { return static_cast<float>(std::sin(i * 2 * std::numbers::pi * 11025 / 48000)); }},
      {"noise", [](unsigned int c, size_t i)
       {
         uint32_t x = static_cast<uint32_t>(i) * 2654435761u ^ c * 40503u;
         x ^= x >> 15, x *= 2246822519u, x ^= x >> 13;
         return static_cast<float>(static_cast<int32_t>(x)) / 2147483648.0f;
       }},
      {"bass in all", [](unsigned int, size_t i) { return static_cast<float>(std::sin(i * 2 * std::numbers::pi * 45 / 48000)); }}};
  for (const auto& [name, sound] : sounds)
  {
    Phones b(SEVEN, 48000);
    const Ears out = Play(b, 8, 24000, 480, sound);
    const double most = std::max(TruePeak(out.ear[0]), TruePeak(out.ear[1]));
    Check(Db(most) < 0.1 && Db(most) > -1.5, std::string(name) + " goes up to " + std::to_string(Db(most)) + " dB");
    // and what does not reach it is as it was: half of it is half
    Phones quiet(SEVEN, 48000), quieter(SEVEN, 48000);
    const Ears low = Play(quiet, 8, 4800, 480, [&](unsigned int c, size_t i) { return sound(c, i) / 16; });
    const Ears lower = Play(quieter, 8, 4800, 480, [&](unsigned int c, size_t i) { return sound(c, i) / 32; });
    double off = 0;
    for (int e = 0; e < 2; ++e)
      for (size_t i = 0; i < low.ear[e].size(); ++i)
        off = std::max(off, std::fabs(static_cast<double>(low.ear[e][i]) - 2.0 * lower.ear[e][i]));
    Check(off < 1e-6, std::string(name) + " under full scale is not changed: " + std::to_string(off));
  }
}

void TestAnotherHead()
{
  const auto film = [](unsigned int c, size_t i) { return static_cast<float>(0.2 * std::sin(i * 2 * std::numbers::pi * (300 + 100 * c) / 48000)); };
  const auto small = Here(48000, 0.92);
  Phones changes(SEVEN, 48000), one(SEVEN, 48000);
  CBinaural other(SEVEN, 48000, 480, small);
  Ears got = Play(changes, 8, 4800, 480, film);
  Check(changes.Change(small), "another head is taken");
  Check(!changes.Change(Here(48000)), "one at a time");
  const Ears rest = Play(changes, 8, 9600, 480, film, 4800);
  Check(changes.Change(small), "and it has gone over to it");
  const Ears first = Play(one, 8, 14400, 480, film), second = Play(other, 8, 14400, 480, film);
  double before = 0, after = 0, step = 0, usual = 0;
  for (int e = 0; e < 2; ++e)
  {
    got.ear[e].insert(got.ear[e].end(), rest.ear[e].begin(), rest.ear[e].end());
    for (size_t i = 1; i < got.ear[e].size(); ++i)
    {
      const double now = got.ear[e][i];
      if (i < 4800)
        before = std::max(before, std::fabs(now - first.ear[e][i]));
      // (50 ms, and the longest of the two responses, with the wait for the subwoofer)
      if (i >= 4800 + 2400 + 700)
        after = std::max(after, std::fabs(now - second.ear[e][i]));
      step = std::max(step, std::fabs(now - got.ear[e][i - 1]));
      usual = std::max({usual, std::fabs(static_cast<double>(first.ear[e][i]) - first.ear[e][i - 1]),
                        std::fabs(static_cast<double>(second.ear[e][i]) - second.ear[e][i - 1])});
    }
  }
  Check(before == 0 && after < 1e-6, "the one before until then, and the new one after: " + std::to_string(before) + ", " + std::to_string(after));
  Check(step < usual * 1.02, "no step on the way: " + std::to_string(step) + " beside " + std::to_string(usual));
  // Before anything plays, and at a jump, at once.
  Phones still(SEVEN, 48000), jumped(SEVEN, 48000);
  CBinaural fresh(SEVEN, 48000, 480, small);
  still.Change(small);
  Play(jumped, 8, 960, 480, film);
  jumped.Change(small);
  jumped.Reset();
  const Ears clean = Play(fresh, 8, 960, 480, film);
  for (CBinaural* that : {static_cast<CBinaural*>(&still), static_cast<CBinaural*>(&jumped)})
  {
    const Ears now = Play(*that, 8, 960, 480, film);
    Check(now.ear[0] == clean.ear[0] && now.ear[1] == clean.ear[1], "with nothing playing, the new one from the first sample");
  }
}

std::string Source(const char* file)
{
  std::ifstream in(std::string(KODI_TREE) + "/xbmc/cores/AudioEngine/Engines/ActiveAE/" + file);
  std::string text;
  for (char c; in.get(c);)
    if (c != ' ' && c != '\n')
      text += c;
  return text;
}

void TestPolicy()
{
  const std::string engine = Source("ActiveAE.cpp"), settings = Source("ActiveAESettings.cpp");
  const auto has = [&](const char* text) { return engine.find(text) != std::string::npos; };
  const size_t load = engine.find("voidCActiveAE::LoadForOutput(){");
  const size_t off = engine.find("if(!m_settings.headphonesAway){m_settings.headphoneDevice=m_settings.device;m_settings."
                                 "passthrough=false;m_settings.ac3transcode=false;m_settings.stereoupmix=false;}}", load);
  Check(load < off && off != std::string::npos &&
            has("m_settings.headphonesAway=!m_headphonesRefused.empty()||(!IsSameDevice(wanted.driver,wanted.name,"
                "CAESinkFactory::ParseDevice(m_settings.device))&&"
                "!(IsDefaultDevice(wanted)&&m_sink.ValidateOuputDevice(chosen,false)==m_settings.device));"),
        "passthrough, transcoding and the upmix are put aside only while the output in use is that of the mode");
  Check(has("if(m_settings.device+'|'+m_settings.passthroughdevice!=loadedFor)LoadForOutput();}"),
        "... which is asked again for an output that takes the place of another");
  Check(has("(settings->GetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL)&&!m_headphonesAway))returnfalse;") &&
            has("if(m_headphonesAway.exchange(m_settings.headphonesAway)!=m_settings.headphonesAway)LIVEAUDIO::SETTINGS::CWatch::"
                "Get().OutputChanged();"),
        "a stream may pass through to an output in place of the headphones, and asks again when they go or come back");
  Check(has("if(!INTERNAL::ShouldReconfigure(decision)&&!headphonesBack)"),
        "headphones that come back while sound is passed through are used again");
  Check(settings.find("std::stringbefore=std::exchange(m_audioOutput,value);if(m_audioEngine.KeyOfOutput(before)!="
                      "m_audioEngine.KeyOfOutput(value)&&settings->GetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL))") !=
            std::string::npos,
        "another output turns the mode off, another name of the same one does not");
}
} // namespace

int main()
{
  TestLayouts();
  TestPolicy();
  TestSpeakers();
  TestLfe();
  TestStream();
  TestPlaces();
  TestPeaks();
  TestAnotherHead();
  std::printf("BINAURAL %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
