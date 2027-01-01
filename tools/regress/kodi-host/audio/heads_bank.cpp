// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// From the measurements of a person to what the headphones play with, by the code of Kodi that does it for the file that
// a user brings (AESofa.cpp). heads_choose.py chooses with it, and heads_bank.py writes HadesHeads.h.
//   heads_bank measured <out> <file>...   <out>/<name>.raw: what the file says, for the ears of the person themselves
//   heads_bank plays <out> <file>...      <out>/<name>L.fir and R.fir: each ear of that person on both sides, as it plays
//   heads_bank ours <out>                 <out>/ours100.fir, 92 and 108: the head that was here first, in its three sizes
//   heads_bank head <file> <L|R> <size>   the numbers of one of them, as text
#include "cores/AudioEngine/Utils/AEFourier.h"
#include "cores/AudioEngine/Utils/AESofa.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

using namespace AE;
using namespace AE::EARS;

namespace
{
constexpr size_t SIZE = 2048;
constexpr unsigned int RATE = Head::RATE;
constexpr size_t TAPS = 128; //!< of what is kept: no longer than the head that was here first, once it plays
constexpr double WIDE = std::numbers::sqrt2; //!< half an octave to each side

[[noreturn]] void Fail(const std::string& why)
{
  std::fprintf(stderr, "heads_bank: %s\n", why.c_str());
  std::exit(1);
}

double Rise(double value, double from, double to)
{
  const double x = std::clamp((value - from) / (to - from), 0.0, 1.0);
  return 0.5 - 0.5 * std::cos(std::numbers::pi * x);
}

Measurements ReadFile(const std::string& name)
{
  std::ifstream in(name, std::ios::binary);
  const std::string file((std::istreambuf_iterator<char>(in)), {});
  auto read = ReadSofa({file.size(), [&file](uint64_t at, uint8_t* to, size_t count)
                        {
                          if (at > file.size() || count > file.size() - at)
                            return false;
                          std::memcpy(to, file.data() + at, count);
                          return true;
                        }});
  if (const auto* trouble = std::get_if<SofaTrouble>(&read))
    Fail(name + ": trouble " + std::to_string(static_cast<int>(*trouble)));
  return std::move(std::get<Measurements>(read));
}

Head HeadOf(const std::string& name)
{
  auto made = MakeHead(ReadFile(name));
  if (const auto* trouble = std::get_if<SofaTrouble>(&made))
    Fail(name + ": not a head, " + std::to_string(static_cast<int>(*trouble)));
  if (!std::get<Head>(made).heights)
    Fail(name + ": not measured above");
  return std::move(std::get<Head>(made));
}

std::vector<double> Powers(const auto& response, size_t step)
{
  FOURIER::Bins bins(SIZE);
  for (size_t i = 0; i * step < response.size() && i < SIZE; ++i)
    bins[i] = static_cast<double>(response[i * step]);
  FOURIER::Turn(bins, false);
  std::vector<double> powers(SIZE / 2 + 1);
  for (size_t i = 0; i < powers.size(); ++i)
    powers[i] = std::norm(bins[i]);
  return powers;
}

// What both ears hear of the same sound from all around, at their height: the sound that a film has with it.
std::vector<double> Colour(const Filters& filters)
{
  std::vector<double> all(SIZE / 2 + 1);
  for (size_t c = 0; c < DIRECTIONS.size(); ++c)
    if (DIRECTIONS[c].elevation == 0)
      for (size_t ear = 0; ear < 2; ++ear)
      {
        const auto powers = Powers(std::vector<double>(filters.from[c].begin() + Filters::BEFORE + ear, filters.from[c].end()), 2);
        for (size_t i = 0; i < all.size(); ++i)
          all[i] += powers[i];
      }
  return all;
}

// How loud the speakers of 5.1 are, as AESofa.cpp has it: as much for each octave from 300 Hz to 8 kHz.
double Loudness(const Filters& filters)
{
  double sum = 0;
  for (const int azimuth : {0, 30, -30, 110, -110})
    for (size_t ear = 0; ear < 2; ++ear)
    {
      const auto& from = filters.from[Where(azimuth)];
      const auto powers = Powers(std::vector<double>(from.begin() + Filters::BEFORE + ear, from.end()), 2);
      for (double hz = 300.0; hz < 8000.0; hz *= 1.06)
        sum += powers[static_cast<size_t>(std::lround(hz * SIZE / RATE))];
    }
  return sum;
}

std::shared_ptr<const Filters> Plays(const Head& head)
{
  return Make({std::make_shared<const Head>(head), 1.0}, RATE);
}

// One ear of a person on both sides: another person has no use for what tells apart the two ears of this one, and a voice
// in the middle of the screen stays in the middle. `size`: how much later the far ear hears, beside as it was measured.
Head Mirrored(const Head& person, size_t ear, double size)
{
  Head head;
  head.heights = true;
  head.responses.resize(DIRECTIONS.size());
  const auto apart = [&](size_t c) { return static_cast<double>(person.responses[c].late[0] - person.responses[c].late[1]); };
  const auto both = [&](size_t c) { return static_cast<double>(person.responses[c].late[0] + person.responses[c].late[1]); };
  for (size_t c = 0; c < DIRECTIONS.size(); ++c)
  {
    const size_t other = Other(c);
    // (`c` as the left ear hears it: with the right one, that is what it hears from the other side)
    const auto& from = person.responses[ear == 0 ? c : other].ears[ear];
    head.responses[c].ears[0] = from;
    head.responses[other].ears[1] = from;
    const double middle = 0.25 * (both(c) + both(other));
    const double side = 0.25 * size * (apart(c) - apart(other));
    head.responses[c].late = {static_cast<float>(middle + side), static_cast<float>(middle - side)};
  }

  // The same colour as the head that was here first, over an octave: to go from one to another changes the place of a sound,
  // and not the sound. It is one filter for all of the directions, so that none of them moves with it, and no narrower than
  // that: what an ear has of its own is narrower, and it tells where a sound is. (What a response this short loses of the
  // bass is a part of that colour, and a few times over is enough for both.)
  const auto ours = Colour(*Make({}, RATE));
  std::vector<std::vector<double>> levels;
  for (const auto& response : head.responses)
  {
    levels.push_back(Powers(response.ears[0], 1));
    for (double& level : levels.back())
      level = std::sqrt(level) + 1e-9;
  }
  for (int time = 0; time < 3; ++time)
  {
    const auto theirs = Colour(*Plays(head));
    std::vector<double> even(ours.size());
    for (size_t i = 0; i < even.size(); ++i)
    {
      const double bin = std::min(static_cast<double>(i), 16000.0 * SIZE / RATE);
      const auto low = static_cast<size_t>(bin / WIDE), high = std::min(static_cast<size_t>(std::ceil(bin * WIDE)), even.size() - 1);
      double a = 0, b = 0;
      for (size_t n = low; n <= high; ++n)
        a += ours[n], b += theirs[n];
      even[i] = std::sqrt(a / b);
    }
    for (size_t c = 0; c < DIRECTIONS.size(); ++c)
    {
      for (size_t i = 0; i < even.size(); ++i)
        levels[c][i] *= even[i];
      const auto filter = FOURIER::MinimumPhase(levels[c]);
      std::vector<float> made(TAPS);
      for (size_t i = 0; i < TAPS; ++i)
        made[i] = static_cast<float>(filter[i] * Rise(static_cast<double>(TAPS - i), 0.0, TAPS / 4.0));
      head.responses[c].ears[0] = made;
      head.responses[Other(c)].ears[1] = made;
    }
  }
  const double louder = std::sqrt(Loudness(*Make({}, RATE)) / Loudness(*Plays(head)));
  for (auto& response : head.responses)
    for (auto& one : response.ears)
      for (float& value : one)
        value = static_cast<float>(static_cast<double>(value) * louder);
  return head;
}

void WriteFilters(const Filters& filters, const std::string& name)
{
  std::ofstream out(name, std::ios::binary);
  const std::array<uint32_t, 2> head{static_cast<uint32_t>(filters.taps), static_cast<uint32_t>(DIRECTIONS.size())};
  out.write(reinterpret_cast<const char*>(head.data()), sizeof(head));
  for (const auto& from : filters.from)
    out.write(reinterpret_cast<const char*>(from.data() + Filters::BEFORE), static_cast<std::streamsize>(2 * filters.taps * sizeof(double)));
}

std::string NameOf(const std::string& file)
{
  const size_t from = file.rfind('/') + 1;
  return file.substr(from, file.rfind('.') - from);
}
} // namespace

int main(int count, char** words)
{
  const std::string what = count > 1 ? words[1] : "";
  if (what == "ours" && count == 3)
  {
    for (const double size : {1.0, 0.92, 1.08})
      WriteFilters(*Make({nullptr, size}, RATE), std::string(words[2]) + "/ours" + std::to_string(std::lround(size * 100)) + ".fir");
  }
  else if (what == "measured" && count > 3)
  {
    for (int i = 3; i < count; ++i)
    {
      const auto measured = ReadFile(words[i]);
      std::ofstream out(std::string(words[2]) + "/" + NameOf(words[i]) + ".raw", std::ios::binary);
      const std::array<double, 3> head{measured.rate, static_cast<double>(measured.taps), static_cast<double>(measured.places.size())};
      out.write(reinterpret_cast<const char*>(head.data()), sizeof(head));
      for (const auto& place : measured.places)
      {
        const std::array<double, 4> one{place.azimuth, place.elevation, place.delay[0], place.delay[1]};
        out.write(reinterpret_cast<const char*>(one.data()), sizeof(one));
      }
      out.write(reinterpret_cast<const char*>(measured.responses.data()), static_cast<std::streamsize>(measured.responses.size() * sizeof(float)));
    }
  }
  else if (what == "plays" && count > 3)
  {
    for (int i = 3; i < count; ++i)
    {
      const auto person = HeadOf(words[i]);
      const std::string name = std::string(words[2]) + "/" + NameOf(words[i]);
      WriteFilters(*Plays(person), name + ".fir");
      for (size_t ear = 0; ear < 2; ++ear)
        WriteFilters(*Plays(Mirrored(person, ear, 1.0)), name + (ear ? "R.fir" : "L.fir"));
    }
  }
  else if (what == "head" && count == 5)
  {
    const auto head = Mirrored(HeadOf(words[2]), words[3][0] == 'R' ? 1 : 0, std::atof(words[4]));
    for (size_t c = 0; c < DIRECTIONS.size(); ++c)
    {
      // (thousandths of a millisecond are enough of the one, and a sixteen thousandth of full scale of the others)
      std::printf("%ld", std::lround(static_cast<double>(head.responses[c].late[0]) * 1e7));
      for (const float value : head.responses[c].ears[0])
      {
        const long number = std::lround(static_cast<double>(value) * 16384.0);
        if (std::abs(number) > 32767)
          Fail("louder than a number of 16 bits can say");
        std::printf(" %ld", number);
      }
      std::printf("\n");
    }
  }
  else
    Fail("measured <out> <file>... | plays <out> <file>... | ours <out> | head <file> <L|R> <size>");
}
