/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A room with speakers and a microphone that do not exist: what a microphone would record in it is
// worked out from what is known of them, so that a test can compare what is measured with the truth.

#pragma once

#include "AEFourier.h"
#include "AERoomDesign.h"
#include "AERoomSweep.h"
#include "AESpeakers.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <vector>

namespace SIM
{
using namespace AE;
using Value = std::complex<double>;
constexpr double TURN = 2 * std::numbers::pi;
constexpr unsigned int RATE = 48000;

struct Echo
{
  double ms;
  double gain;
};
// A note that the room keeps: two walls as far from each other as half of its wave.
struct Mode
{
  double hertz;
  double seconds; //!< until it is 60 dB lower
  double gain; //!< at its top, over the direct sound (1)
};
struct Bell
{
  double hertz;
  double db;
  double q;
};
struct Speaker
{
  double metres{3};
  double db{0};
  double low{40};
  double high{40000};
  bool inverted{false};
  std::vector<Echo> echoes{};
  std::vector<Mode> modes{};
  std::vector<Bell> bells{};

  // What it makes of a frequency where the microphone is.
  Value At(double hertz) const
  {
    if (hertz <= 0)
      return 0;
    const Value s(0, hertz);
    // (Butterworth: second order down there, twice, and once up there)
    const auto high_pass = [&](double f) { return s * s / (s * s + std::numbers::sqrt2 * f * s + f * f); };
    Value value = high_pass(low) * high_pass(low);
    value *= high * high / (s * s + std::numbers::sqrt2 * high * s + high * high);
    for (const auto& bell : bells)
    {
      const double a = std::pow(10., bell.db / 40);
      value *= (s * s + s * a * bell.hertz / bell.q + bell.hertz * bell.hertz) /
               (s * s + s * bell.hertz / (a * bell.q) + bell.hertz * bell.hertz);
    }
    Value room = 1;
    for (const auto& echo : echoes)
      room += echo.gain * std::polar(1., -TURN * hertz * echo.ms / 1000);
    for (const auto& mode : modes)
    {
      const double wide = 6.91 / (std::numbers::pi * mode.seconds); // Hz
      room += mode.gain * wide * s / (s * s + wide * s + mode.hertz * mode.hertz);
    }
    return value * room * std::pow(10., db / 20) * (inverted ? -1. : 1.) *
           std::polar(1., -TURN * hertz * metres / SPEAKERS::METRES_PER_SECOND);
  }
  double DbAt(double hertz) const { return 20 * std::log10(std::abs(At(hertz))); }
};
using Room = std::map<AEChannel, Speaker>;

struct Mic
{
  unsigned int rate{48000};
  double ppm{0}; //!< its clock beside the one of the output
  double late{0.137}; //!< seconds, between what is asked for and what is heard
  double noiseDb{-75}; //!< of all that it hears, RMS
  double humDb{-200}; //!< and of a fridge, at 50 Hz and up
  std::function<double(double)> curve{}; //!< dB that it adds
  double clip{1};
  double gainDb{0};
  double knock{0}; //!< the second when a door closes
  double knockDb{-20};
  double skip{0}; //!< the second when a part is lost
  double skipMs{0};
  unsigned int seed{1};
};

// What was put in the way of the sound, played by the code that plays it in Kodi.
struct Way
{
  const SPEAKERS::SpeakerSet* set{nullptr};
  const ROOM::Room* room{nullptr};
};

inline std::vector<std::vector<double>> Play(const MEASURE::Take& take,
                                             const std::vector<AEChannel>& speakers,
                                             const Way& way)
{
  const auto frames = static_cast<size_t>(take.Seconds() * RATE);
  const size_t count = speakers.size();
  std::vector<std::vector<double>> feeds(count);
  const SOUND::Output output{RATE, speakers};
  const auto levels = SPEAKERS::Trimmed::Make(way.set, output);
  const auto filters = ROOM::Correction::Make(way.room, output);
  std::vector<float> block;
  std::mt19937 any(3);
  // (as many frames as the engine happens to ask for, and the end that the filters still have)
  for (size_t done = 0; done < frames + RATE / 2;)
  {
    const size_t part = 1 + any() % 4000;
    block.resize(part * count);
    if (done < frames)
      take.Fill(done, block, count, RATE);
    else
      std::ranges::fill(block, 0.f);
    std::vector<std::vector<float>> planes(count, std::vector<float>(part));
    std::vector<float*> to;
    for (size_t c = 0; c < count; ++c)
    {
      for (size_t n = 0; n < part; ++n)
        planes[c][n] = block[n * count + c];
      to.push_back(planes[c].data());
    }
    levels->MoveBass(to, part);
    const size_t given = filters->Process(to, part);
    levels->Trim(to, given);
    for (size_t c = 0; c < count; ++c)
      feeds[c].insert(feeds[c].end(), planes[c].begin(),
                      planes[c].begin() + static_cast<std::ptrdiff_t>(given));
    done += part;
  }
  return feeds;
}

inline MEASURE::Recording Hear(const std::vector<std::vector<double>>& feeds,
                               const std::vector<AEChannel>& speakers,
                               const Room& room,
                               const Mic& mic,
                               double seconds)
{
  const auto late = static_cast<size_t>(mic.late * RATE);
  const auto length = static_cast<size_t>(seconds * RATE);
  const size_t size = FOURIER::PowerOver(length + late + RATE);
  FOURIER::Bins sum(size);
  for (size_t c = 0; c < feeds.size(); ++c)
  {
    if (std::ranges::all_of(feeds[c], [](double one) { return one == 0; }))
      continue;
    const auto found = room.find(speakers[c]);
    if (found == room.end())
      continue;
    FOURIER::Bins bins(size);
    for (size_t i = 0; i < std::min(feeds[c].size(), size - late); ++i)
      bins[i + late] = feeds[c][i];
    FOURIER::Turn(bins, false);
    for (size_t i = 1; i < size / 2; ++i)
      sum[i] += bins[i] * found->second.At(static_cast<double>(i) * RATE / static_cast<double>(size));
  }
  for (size_t i = 1; i < size / 2; ++i)
  {
    const double hertz = static_cast<double>(i) * RATE / static_cast<double>(size);
    sum[i] *= std::pow(10., (mic.gainDb + (mic.curve ? mic.curve(hertz) : 0)) / 20);
    sum[size - i] = std::conj(sum[i]);
  }
  FOURIER::Turn(sum, true);

  // The samples of the clock of the microphone.
  MEASURE::Recording heard{mic.rate, {}};
  const double rate = mic.rate * (1 + mic.ppm * 1e-6);
  std::mt19937 any(mic.seed);
  std::normal_distribution<double> noise(0, std::pow(10., mic.noiseDb / 20) / 1.6);
  double slow = 0;
  const auto count = static_cast<size_t>(seconds * rate);
  for (size_t n = 0; n < count; ++n)
  {
    double t = static_cast<double>(n) / rate;
    if (mic.skipMs > 0 && t > mic.skip)
      t += mic.skipMs / 1000;
    const double at = t * RATE;
    const auto middle = static_cast<int64_t>(at);
    double value = 0;
    constexpr int WING = 24;
    const double narrow = std::min(1., 0.96 * rate / RATE);
    for (int64_t i = middle - WING + 1; i <= middle + WING; ++i)
    {
      if (i < 0 || i >= static_cast<int64_t>(length))
        continue;
      const double x = at - static_cast<double>(i);
      const double window = 0.5 + 0.5 * std::cos(std::numbers::pi * x / WING);
      const double y = std::numbers::pi * x * narrow;
      value += sum[static_cast<size_t>(i)].real() * window * narrow * (std::abs(y) < 1e-9 ? 1 : std::sin(y) / y);
    }
    // (that of a room: more of it in the bass)
    const double fresh = noise(any);
    slow = 0.98 * slow + 0.2 * fresh;
    value += fresh + slow;
    if (mic.humDb > -150)
      for (const double hum : {50., 100., 150., 250.})
        value += std::pow(10., mic.humDb / 20) * std::sin(TURN * hum * t + hum) * 50 / hum;
    if (mic.knock > 0 && t >= mic.knock)
      value += std::pow(10., mic.knockDb / 20) * std::exp(-(t - mic.knock) / 0.03) *
               std::sin(TURN * 180 * (t - mic.knock));
    value = std::clamp(value, -mic.clip, mic.clip);
    heard.samples.push_back(static_cast<float>(std::round(value * 32768) / 32768));
  }
  return heard;
}

inline MEASURE::Recording Quiet(const Mic& mic, double seconds)
{
  Mic other = mic;
  other.knock = other.skipMs = 0;
  other.seed += 1000;
  return Hear({}, {}, {}, other, seconds);
}

inline MEASURE::Recording Record(const MEASURE::Take& take,
                                 const std::vector<AEChannel>& speakers,
                                 const Room& room,
                                 const Mic& mic,
                                 const Way& way = {})
{
  return Hear(Play(take, speakers, way), speakers, room, mic, take.Seconds() + mic.late + 0.1);
}
} // namespace SIM
