// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// The head that a person brings for the headphones (xbmc/cores/AudioEngine/Utils/AEHdf.cpp, AESofa.cpp, AEHead.cpp):
//  - a file of any of the three ways that HDF5 is written in says the same (hdf_writer.h), and one with some bytes
//    changed or cut, thousands of them, is read or refused, never anything else (this runs with ASan and UBSan);
//  - the measurements of a head that is known by its formula give that head: the time between the ears within a sample of
//    48 kHz, their levels within half a dB in each third of an octave, and within 0.7 dB in between two measurements;
//  - it is the same with the ears the other way round, the listener turned, places in metres, the waits apart, another
//    rate, the walls of a room at the end, and microphones and a loudspeaker with a sound of their own; and the time
//    between the ears is that of the sound, and not that of the shoulder that the far ear hears after it, and louder;
//  - each file that is of no use says why, also one that says that a chunk was packed into much more than it is, that is
//    never read, and one that there is not enough memory for;
//  - it is kept and read again as it was, and what plays takes it at once, ready for the usual rates;
//  - the files of a profile (AEHeadStore.cpp): up to twelve, the same one once, one of the same name with a number, one
//    that is damaged or gone is the head that is here, and what a file says never goes out of its folder;
//  - the sound to try it goes around by the right, and a bigger head hears the sides later;
//  - the heads that Hades has (HadesHeads.h): as loud as the first one and with its colour, alike in both ears, each one
//    another, no longer to play than that one; and that one sounds as it always did;
//  - the questions that find the one of somebody (AEHeadGuide.cpp): each way through them ends in a head, in four at the
//    most, and back is back; their sound is as long and as loud with any head, and is where it says.
#include "cores/AudioEngine/Utils/AEFourier.h"
#include "cores/AudioEngine/Utils/AEHead.h"
#include "cores/AudioEngine/Utils/AEHeadGuide.h"
#include "cores/AudioEngine/Utils/AEHeadStore.h"
#include "cores/AudioEngine/Utils/AEPcmFile.h"
#include "cores/AudioEngine/Utils/AESofa.h"
#include "cores/AudioEngine/Utils/HadesHeads.h"

#include "hdf_writer.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <new>
#include <random>
#include <set>

#include <unistd.h>

using namespace AE;
using namespace AE::EARS;
using Value = std::complex<double>;

// A computer that has no more than this left for any one thing
size_t g_most = std::numeric_limits<size_t>::max();
[[gnu::noinline]] void* operator new(size_t size)
{
  if (void* const place = size <= g_most ? std::malloc(size ? size : 1) : nullptr)
    return place;
  throw std::bad_alloc();
}
[[gnu::noinline]] void* operator new(size_t size, const std::nothrow_t&) noexcept
{
  return size <= g_most ? std::malloc(size ? size : 1) : nullptr;
}
[[gnu::noinline]] void operator delete(void* place) noexcept
{
  std::free(place);
}
[[gnu::noinline]] void operator delete(void* place, size_t) noexcept
{
  std::free(place);
}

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

HDF::Source Of(const std::string& file)
{
  return {file.size(), [&file](uint64_t at, uint8_t* to, size_t count)
          {
            // (thousands of these: only one that goes wrong is counted)
            if (at > file.size() || count > file.size() - at)
            {
              Check(false, "asked for more than the file has");
              return false;
            }
            std::memcpy(to, file.data() + at, count);
            return true;
          }};
}

// ---- a head by its formula: a shadow that grows with the angle between the sound and the ear (Brown and Duda, "A
// structural model for binaural sound synthesis", 1998), what the outside of the ear adds, and the way around a sphere

constexpr double RADIUS = 0.0875, SPEED = 343.0;

double AngleToEar(double azimuth, double elevation, int ear)
{
  const double rad = std::numbers::pi / 180;
  const double side = std::sin(azimuth * rad) * std::cos(elevation * rad);
  return std::acos(std::clamp(ear ? side : -side, -1.0, 1.0));
}
double Wait(double azimuth, double elevation, int ear)
{
  const double angle = AngleToEar(azimuth, elevation, ear);
  return RADIUS / SPEED * (angle < std::numbers::pi / 2 ? -std::cos(angle) : angle - std::numbers::pi / 2);
}
Value Level(double hz, double azimuth, double elevation, int ear)
{
  const double angle = AngleToEar(azimuth, elevation, ear);
  const Value s{0, 2 * std::numbers::pi * hz};
  const double b = 2 * SPEED / RADIUS;
  const double a = 1.05 + 0.95 * std::cos(angle * 180.0 / 150.0);
  // (a dip that goes up with the sound, from 6 to 10 kHz)
  const double dip = 2 * std::numbers::pi * (7000 + 45 * elevation);
  return (a * s + b) / (s + b) * (s * s + 0.5 * dip * s + dip * dip) / (s * s + 0.9 * dip * s + dip * dip);
}

struct How
{
  double rate{48000};
  size_t taps{384};
  bool swapped{false}; //!< the first one is the right ear
  bool metres{false};
  bool delays{false}; //!< the waits are apart
  double turned{0}; //!< the listener looks that much to the right
  bool walls{false};
  bool coloured{false}; //!< the loudspeaker and the microphones, one 4 dB louder
  bool shoulder{false}; //!< which the ear behind the head hears 0.8 ms later, and louder than the sound itself
  bool close{false}; //!< and others from 20 cm, that are not to be used
  int lowest{-45}, highest{90};
  double from{0}, to{360};
  writer::Way way{writer::Way::NEW};
  std::string convention{"SimpleFreeFieldHRIR"};
  std::function<void(std::vector<writer::Data>&)> change{};
};

std::string Sofa(const How& how)
{
  std::vector<double> ir, places, delays;
  size_t count = 0;
  const size_t size = 1024;
  const auto add = [&](double azimuth, double elevation, double away)
  {
    ++count;
    const double rad = std::numbers::pi / 180;
    const double said = -(azimuth + how.turned);
    if (how.metres)
      for (const double one : {std::cos(said * rad) * std::cos(elevation * rad), std::sin(said * rad) * std::cos(elevation * rad),
                               std::sin(elevation * rad)})
        places.push_back(one * away);
    else
      places.insert(places.end(), {said < 0 ? said + 360 : said, elevation, away});
    for (int n = 0; n < 2; ++n)
    {
      const int ear = how.swapped ? 1 - n : n;
      const double wait = 0.002 + Wait(azimuth, elevation, ear);
      delays.push_back(how.delays ? wait * how.rate : 0);
      FOURIER::Bins bins(size);
      for (size_t i = 0; i <= size / 2; ++i)
      {
        const double hz = static_cast<double>(i) * how.rate / size;
        Value value = Level(hz, azimuth, elevation, ear);
        if (away < 0.5)
          value = 5.0;
        if (how.coloured)
        {
          const Value s{0, hz};
          value *= s / (s + 90.0) * (1.0 + 2.0 * s * 800.0 / (s * s + s * 800.0 + 3000.0 * 3000.0)) * (ear ? 1.6 : 1.0);
        }
        if (how.shoulder && AngleToEar(azimuth, elevation, ear) > 1.7)
        {
          const Value s{0, hz / 300.0};
          value *= 1.0 + 3.0 * s * s / ((1.0 + s) * (1.0 + s)) * std::polar(1.0, -2 * std::numbers::pi * hz * 0.0008);
        }
        // (nothing at the end, as a converter leaves it)
        value *= 1 - std::clamp((hz / how.rate - 0.42) / 0.07, 0.0, 1.0);
        value *= std::polar(1.0, -2 * std::numbers::pi * hz * (how.delays ? 0.001 : wait));
        bins[i] = value;
        if (i > 0 && i < size / 2)
          bins[size - i] = std::conj(value);
      }
      FOURIER::Turn(bins, true);
      for (size_t i = 0; i < how.taps; ++i)
      {
        double value = i < size ? bins[i].real() : 0.0;
        if (how.walls && i > 0.014 * how.rate)
          value += 0.15 * std::sin(static_cast<double>(i * i)) * std::exp(-static_cast<double>(i) / how.rate / 0.05);
        ir.push_back(value);
      }
    }
  };
  for (int elevation = how.lowest; elevation <= how.highest; elevation += 15)
    for (double azimuth = how.from; azimuth < how.to; azimuth += elevation >= 75 ? 45 : 10)
    {
      add(azimuth, elevation, 1.5);
      if (how.close && elevation == 0)
        add(azimuth, elevation, 0.2);
      if (elevation == 90)
        break;
    }
  std::vector<writer::Data> all{
      {"Data.IR", {count, 2, how.taps}, ir, {}},
      {"SourcePosition", {count, 3}, places,
       {{"Type", how.metres ? "cartesian" : "spherical"}, {"Units", how.metres ? "metre" : "degree, degree, metre"}}},
      {"Data.SamplingRate", {1}, {how.rate}, {{"Units", "hertz"}}},
      {"Data.Delay", {how.delays ? count : 1, 2}, how.delays ? delays : std::vector<double>{0, 0}, {}},
      {"ReceiverPosition", {2, 3, 1}, {0, 0.09, 0, 0, -0.09, 0}, {{"Type", "cartesian"}, {"Units", "metre"}}},
      {"ListenerPosition", {1, 3}, {0, 0, 0}, {{"Type", "cartesian"}, {"Units", "metre"}}},
      {"ListenerView", {1, 3},
       {std::cos(how.turned * std::numbers::pi / 180), -std::sin(how.turned * std::numbers::pi / 180), 0},
       {{"Type", "cartesian"}, {"Units", "metre"}}},
      {"ListenerUp", {1, 3}, {0, 0, 1}, {}},
      {"M", {count}, std::vector<double>(count), {{"CLASS", "DIMENSION_SCALE"}, {"NAME", "not a netCDF variable"}}},
      {"C", {3}, {0, 0, 0}, {}},
  };
  if (how.change)
    how.change(all);
  const writer::File file(how.way,
                          {{"Conventions", "SOFA"}, {"Version", "1.0"}, {"SOFAConventions", how.convention},
                           {"DataType", "FIR"}, {"DatabaseName", "A [head] by its\nformula"}, {"ListenerShortName", "sphere"},
                           {"RoomType", "free field"}, {"Title", "HRTF"}, {"Organization", "Hades"}},
                          all);
  return file.Get();
}

std::variant<SofaTrouble, Head> HeadOf(const std::string& file)
{
  const auto measured = ReadSofa(Of(file));
  if (const auto* trouble = std::get_if<SofaTrouble>(&measured))
    return *trouble;
  return MakeHead(std::get<Measurements>(measured));
}

FOURIER::Bins Turned(const std::vector<double>& values, size_t size = 4096)
{
  FOURIER::Bins bins(values.begin(), values.end());
  bins.resize(size);
  FOURIER::Turn(bins, false);
  return bins;
}

// by how many seconds the first one is later, as the ears tell it: up to 1.5 kHz
double Later(const std::function<Value(double)>& a, const std::function<Value(double)>& b)
{
  double best = 0, most = -1e300;
  for (double wait = -0.0012; wait <= 0.0012; wait += 0.000002)
  {
    double sum = 0;
    for (double hz = 200; hz < 1500; hz += 50)
      sum += (a(hz) * std::conj(b(hz)) * std::polar(1.0, 2 * std::numbers::pi * hz * wait)).real();
    if (sum > most)
      most = sum, best = wait;
  }
  return best;
}

// what comes out beside the formula, for all the directions that are played
void Compare(const Head& head, const std::string& who, double hearsDb, double hearsSeconds)
{
  const auto filters = Make({std::make_shared<const Head>(head), 1.0}, 48000);
  double worstDb = 0, worstTime = 0, between = 0;
  std::string atDb, atTime, atBetween;
  for (size_t c = 0; c < DIRECTIONS.size(); ++c)
  {
    const double azimuth = DIRECTIONS[c].azimuth, elevation = DIRECTIONS[c].elevation;
    std::array<FOURIER::Bins, 2> got;
    for (int ear = 0; ear < 2; ++ear)
    {
      std::vector<double> response;
      for (size_t i = 0; i < filters->taps; ++i)
        response.push_back(filters->from[c][Filters::BEFORE + 2 * i + ear]);
      got[ear] = Turned(response);
    }
    const auto bin = [&](int ear, double hz) { return got[ear][static_cast<size_t>(std::lround(hz * 4096 / 48000))]; };
    const auto was = [&](int ear, double hz)
    { return Level(hz, azimuth, elevation, ear) * std::polar(1.0, -2 * std::numbers::pi * hz * Wait(azimuth, elevation, ear)); };
    const double time = Later([&](double hz) { return bin(1, hz); }, [&](double hz) { return bin(0, hz); }) -
                        Later([&](double hz) { return was(1, hz); }, [&](double hz) { return was(0, hz); });
    const std::string where = std::to_string(DIRECTIONS[c].azimuth) + "," + std::to_string(DIRECTIONS[c].elevation);
    if (std::abs(time) > worstTime)
      worstTime = std::abs(time), atTime = where;
    for (double middle = 400; middle < 15000; middle *= 1.26)
    {
      std::array<double, 2> is{}, should{};
      for (double hz = middle / 1.12; hz < middle * 1.12; hz += 12)
        for (int ear = 0; ear < 2; ++ear)
        {
          is[ear] += std::norm(bin(ear, hz));
          should[ear] += std::norm(was(ear, hz));
        }
      const double db = std::abs(10 * std::log10(is[1] / is[0] * should[0] / should[1]));
      // (what Sofa() measured is each 10 degrees around and each 15 up)
      const bool measured = DIRECTIONS[c].azimuth % 10 == 0 && DIRECTIONS[c].elevation % 15 == 0;
      if (measured && db > worstDb)
        worstDb = db, atDb = where + " at " + std::to_string(static_cast<int>(middle)) + " Hz";
      if (!measured && db > between)
        between = db, atBetween = where + " at " + std::to_string(static_cast<int>(middle)) + " Hz";
    }
  }
  Check(worstDb < hearsDb, who + ": the levels of the ears " + std::to_string(worstDb) + " dB off at " + atDb);
  Check(between < hearsDb + 0.2, who + ": between two measurements " + std::to_string(between) + " dB off at " + atBetween);
  Check(worstTime < hearsSeconds, who + ": the time between the ears " + std::to_string(worstTime * 1e6) + " us off at " + atTime);
}

void TestHead()
{
  const std::vector<std::pair<std::string, How>> all{
      {"48 kHz", {}},
      {"44.1 kHz, the old way, the ears the other way round",
       {.rate = 44100, .swapped = true, .way = writer::Way::OLD}},
      {"96 kHz, in metres, dense", {.rate = 96000, .taps = 700, .metres = true, .way = writer::Way::DENSE}},
      {"the waits apart, from two distances", {.delays = true, .close = true}},
      {"the listener turned, with walls", {.taps = 1024, .turned = 50, .walls = true}},
      {"with the sound of a loudspeaker and of two microphones", {.taps = 768, .coloured = true}},
  };
  std::optional<Head> first;
  for (const auto& [who, how] : all)
  {
    auto made = HeadOf(Sofa(how));
    auto* head = std::get_if<Head>(&made);
    Check(head != nullptr, who + ": it is a head");
    if (!head)
      continue;
    Check(head->heights && head->responses.size() == DIRECTIONS.size(), who + ": measured above");
    Check(head->about == "A (head) by its formula, sphere. Hades", who + ": its name is \"" + head->about + "\"");
    Compare(*head, who, 0.5, 1.0 / 48000);

    // as loud as the head that is here, and with a bass that the same shelf puts right
    const auto mine = Make({}, 48000), theirs = Make({std::make_shared<const Head>(*head), 1.0}, 48000);
    const auto shelf = BassShelf(48000);
    double power[2]{}, low = 1e9, high = -1e9;
    for (const int azimuth : {0, 30, -30, 110, -110})
      for (int ear = 0; ear < 2; ++ear)
        for (const auto* one : {mine.get(), theirs.get()})
        {
          std::vector<double> response;
          for (size_t i = 0; i < one->taps; ++i)
            response.push_back(one->from[Where(azimuth)][Filters::BEFORE + 2 * i + ear]);
          const auto bins = Turned(response, 8192);
          for (double hz = 300; hz < 8000; hz *= 1.06)
            power[one == theirs.get()] += std::norm(bins[std::lround(hz * 8192 / 48000)]);
          if (one == mine.get())
            continue;
          for (const double hz : {25., 40., 63., 100., 125.})
          {
            const Value z = std::polar(1.0, -2 * std::numbers::pi * hz / 48000);
            const double db = 20 * std::log10(std::abs(bins[std::lround(hz * 8192 / 48000)] *
                                                       (shelf[0] + z * (shelf[1] + z * shelf[2])) / (1.0 + z * (shelf[3] + z * shelf[4]))));
            low = std::min(low, db), high = std::max(high, db);
          }
        }
    const double louder = 10 * std::log10(power[1] / power[0]);
    Check(std::abs(louder) < 0.1, who + ": " + std::to_string(louder) + " dB louder than the one that is here");
    Check(high - low < 2.0, who + ": the bass from " + std::to_string(low) + " to " + std::to_string(high) + " dB");
    if (!first)
      first = *head;
  }

  // (the levels are those of both sounds)
  auto shoulder = HeadOf(Sofa({.shoulder = true}));
  if (const auto* head = std::get_if<Head>(&shoulder))
    Compare(*head, "with a shoulder", 100, 0.00006);
  else
    Check(false, "with a shoulder it is a head");

  // Only around: overhead sounds from the same side, below.
  auto flat = HeadOf(Sofa({.lowest = 0, .highest = 0}));
  const auto* around = std::get_if<Head>(&flat);
  Check(around && !around->heights, "measured only around the listener");
  if (around && first)
  {
    Check(around->responses[Where(45, 40)].ears == around->responses[Where(45)].ears, "overhead from the same side");
    double apart = 0;
    for (size_t ear = 0; ear < 2; ++ear)
      apart = std::max(apart, std::abs(static_cast<double>(around->responses[Where(90)].late[ear] - first->responses[Where(90)].late[ear])));
    Check(apart < 1.0 / 48000, "the side is the same without what is above");
  }

  if (!first)
    return;
  // Kept, and read again.
  first->name = "mine";
  const auto bytes = Pack(*first);
  const auto again = Unpack(bytes);
  Check(again && again->name == "mine" && again->about == first->about && again->heights && Pack(*again) == bytes, "kept as it was");
  for (const size_t cut : {size_t{0}, size_t{3}, size_t{40}, bytes.size() / 2, bytes.size() - 1})
    Check(!Unpack(std::string_view(bytes).substr(0, cut)), "a piece of " + std::to_string(cut) + " bytes is not a head");
  Check(!Unpack(bytes + "x"), "nor one with more after it");
  for (size_t at = 0; at < bytes.size(); at += 997)
  {
    auto other = bytes;
    other[at] = static_cast<char>(other[at] ^ 0xff);
    if (const auto read = Unpack(other))
      Check(read->responses.size() == DIRECTIONS.size(), "a changed one is whole");
  }

  // What plays.
  auto& inUse = InUse::Get();
  const auto version = inUse.Version();
  const auto rare = inUse.For(32000);
  Check(rare == inUse.For(32000) && rare->sampleRate == 32000, "a rate that is not ready is made once");
  inUse.Use({std::make_shared<const Head>(*first), 1.0});
  Check(inUse.Version() != version && inUse.Now().head && inUse.Now().head->name == "mine", "the head goes in");
  const auto ready = inUse.For(48000);
  Check(ready == inUse.For(48000) && ready->from == Make(inUse.Now(), 48000)->from, "and it is ready for 48 kHz");
  Check(inUse.For(32000) != rare, "nothing is left of the one before");
  inUse.Use({});
  Check(!inUse.Now().head && inUse.For(48000)->from == Make({}, 48000)->from, "the one that is here again");
}

// by how many seconds the left ear hears a sound later than the right one
double Apart(const Filters& filters, int azimuth)
{
  std::array<FOURIER::Bins, 2> bins;
  for (int ear = 0; ear < 2; ++ear)
  {
    std::vector<double> response;
    for (size_t i = 0; i < filters.taps; ++i)
      response.push_back(filters.from[Where(azimuth)][Filters::BEFORE + 2 * i + ear]);
    bins[ear] = Turned(response, 8192);
  }
  const auto at = [&](int ear, double hz) { return bins[ear][std::lround(hz * 8192 / filters.sampleRate)]; };
  return Later([&](double hz) { return at(0, hz); }, [&](double hz) { return at(1, hz); });
}

void TestSize()
{
  const auto later = [](double size, unsigned int rate, int azimuth) { return Apart(*Make({nullptr, size}, rate), azimuth); };
  for (const unsigned int rate : {44100u, 48000u})
  {
    const double as = later(1.0, rate, 90);
    Check(as > 0.0006 && as < 0.0008, "the side is " + std::to_string(as * 1e6) + " us later in the other ear");
    for (const double size : {SMALLEST, BIGGEST})
      Check(std::abs(later(size, rate, 90) / as - size) < 0.02,
            "a head of " + std::to_string(size) + " hears it " + std::to_string(later(size, rate, 90) / as) + " times as late");
    Check(std::abs(later(BIGGEST, rate, 0)) < 0.00002, "the front stays in the middle");
  }
  Check(Make({nullptr, 9.0}, 48000)->from == Make({nullptr, BIGGEST}, 48000)->from, "no head is bigger than the biggest");
}

void TestWalk()
{
  for (const unsigned int rate : {44100u, 48000u})
  {
    const auto walk = MakeWalk({}, rate);
    int highest = 0;
    for (const auto sample : walk.samples)
      highest = std::max(highest, std::abs(static_cast<int>(sample)));
    Check(walk.sampleRate == rate && highest > 8000 && highest < 8400, "the sound to try it is not loud");
    bool sides = true, tells = true, even = true;
    double least = 1e30, most = 0;
    for (const auto& step : walk.steps)
    {
      double energy[2]{};
      for (size_t i = step.first - rate / 10; i < step.first + rate / 10; ++i)
        for (int ear = 0; ear < 2; ++ear)
          energy[ear] += static_cast<double>(walk.samples[2 * i + ear]) * walk.samples[2 * i + ear];
      const double side = 10 * std::log10(energy[1] / energy[0]);
      const int azimuth = step.at.azimuth;
      if (std::abs(azimuth) >= 30 && std::abs(azimuth) <= 150)
        sides &= (azimuth > 0) == (side > 0) && std::abs(side) > 2;
      if (step.at.elevation == 0)
        least = std::min(least, energy[0] + energy[1]), most = std::max(most, energy[0] + energy[1]);
      tells &= WalkAt(static_cast<double>(step.first) / rate) == step.at;
    }
    even = 10 * std::log10(most / least) < 6;
    Check(sides && walk.steps.size() == 32 && walk.steps[6].at.azimuth == 90, "it goes around, by the right first");
    Check(tells, "and says where it is");
    Check(even, "as loud all the way: " + std::to_string(10 * std::log10(most / least)) + " dB");
  }
  Check(!WalkAt(-1) && !WalkAt(9) && WalkAt(0) == Direction{0, 0}, "before and after it is nowhere");
}

// how loud a head is, from some places and in some bands: dB
double Loud(const Filters& filters, const std::vector<Direction>& from, double low, double high)
{
  double power = 0;
  int count = 0;
  for (const auto& at : from)
    for (int ear = 0; ear < 2; ++ear)
    {
      std::vector<double> response;
      for (size_t i = 0; i < filters.taps; ++i)
        response.push_back(filters.from[Where(at.azimuth, at.elevation)][Filters::BEFORE + 2 * i + ear]);
      const auto bins = Turned(response, 8192);
      for (double hz = low; hz < high; hz *= 1.03, ++count)
        power += std::norm(bins[std::lround(hz * 8192 / filters.sampleRate)]);
    }
  return 10 * std::log10(power / count);
}

// numbers of which one is another
uint64_t Marks(const auto& values, double fine)
{
  uint64_t mark = 14695981039346656037u;
  for (const auto value : values)
    mark = (mark ^ static_cast<uint64_t>(std::llround(static_cast<double>(value) * fine))) * 1099511628211u;
  return mark;
}

void TestOurs()
{
  // The one that was here first, as it always sounded.
  const auto first = Make({}, 48000);
  uint64_t mark = 0;
  for (const auto& from : first->from)
    mark = mark * 31 + Marks(from, 1e6);
  Check(mark == 1960286122700417805u, "the first head is another one: " + std::to_string(mark));
  auto goes = MakeWalk({}, 48000).samples;
  Check(goes.size() == 2 * (33 * 12000 + 480), "it is as long with any head: " + std::to_string(goes.size()));
  goes.resize(2 * (33 * 12000 + first->taps));
  const uint64_t walk = Marks(goes, 0.25);
  Check(walk == 9129490110685974743u, "it goes around in another way: " + std::to_string(walk));

  std::vector<Direction> around;
  for (const auto& at : DIRECTIONS)
    if (at.elevation == 0)
      around.push_back(at);
  const std::vector<Direction> speakers{{0, 0}, {30, 0}, {-30, 0}, {110, 0}, {-110, 0}};
  Check(!Ours(0) && !Ours(OURS + 1), "no head has that number");
  std::vector<std::shared_ptr<const Filters>> all;
  for (size_t number = 1; number <= OURS; ++number)
  {
    const std::string who = "head " + std::to_string(number);
    const auto head = Ours(number);
    Check(head && head->number == number && head->heights && head->responses.size() == DIRECTIONS.size() && !head->about.empty(), who);
    if (!head)
      continue;
    bool same = true;
    for (size_t c = 0; c < DIRECTIONS.size(); ++c)
      for (size_t i = 0; i < head->responses[c].ears[0].size(); ++i)
        same &= std::lround(head->responses[c].ears[0][i] * 16384) == HADES::HEADS::kHeads[number - 1].left[c][i];
    Check(same, who + ": it has the number that it was chosen with");
    const auto filters = Make({head, 1.0}, 48000);
    all.push_back(filters);
    Check(filters->taps <= first->taps, who + ": " + std::to_string(filters->taps) + " samples to play");
    const double louder = Loud(*filters, speakers, 300, 8000) - Loud(*first, speakers, 300, 8000);
    Check(std::abs(louder) < 0.15, who + ": " + std::to_string(louder) + " dB louder");
    for (const double middle : {40., 80., 160., 315., 630., 1250., 2500., 5000., 10000.})
    {
      const double low = middle / 1.414, high = middle * 1.414;
      const double apart = Loud(*filters, around, low, high) - Loud(*first, around, low, high);
      Check(std::abs(apart) < 0.7, who + ": another colour at " + std::to_string(static_cast<int>(middle)) + " Hz, " + std::to_string(apart) + " dB");
    }
    bool alike = true;
    for (size_t c = 0; c < DIRECTIONS.size(); ++c)
      alike &= head->responses[c].ears[0] == head->responses[Other(c)].ears[1] && head->responses[c].late[0] == head->responses[Other(c)].late[1];
    Check(alike, who + ": both ears are alike, and the middle is in the middle");
    // (that of the middle one of the people who were measured: heads_choose.py)
    const double side = Apart(*filters, 90);
    Check(side > 0.00072 && side < 0.00077, who + ": the side is " + std::to_string(side * 1e6) + " us later in the other ear");
    // (what tells them apart is how the levels change with the place)
    for (size_t other = 0; other + 1 < number && other < all.size(); ++other)
    {
      double sum = 0;
      int count = 0;
      for (double low = 1000; low < 15000; low *= 1.26)
      {
        std::vector<double> apart;
        for (const auto& at : around)
          apart.push_back(Loud(*filters, {at}, low, low * 1.26) - Loud(*all[other], {at}, low, low * 1.26));
        double middle = 0;
        for (const double one : apart)
          middle += one / static_cast<double>(apart.size());
        for (const double one : apart)
          sum += (one - middle) * (one - middle), ++count;
      }
      Check(std::sqrt(sum / count) > 1.2, who + " is " + std::to_string(std::sqrt(sum / count)) + " dB from head " + std::to_string(other + 1));
    }
  }
}

void TestGuide()
{
  // Every way through them.
  size_t ways = 0, longest = 0;
  std::set<size_t> heads;
  const std::function<void(CHeadGuide, std::set<std::vector<int>>)> go = [&](CHeadGuide guide, std::set<std::vector<int>> asked)
  {
    const Question* const asks = guide.Asks();
    if (!asks)
    {
      ++ways;
      longest = std::max(longest, asked.size());
      heads.insert(guide.Found());
      Check(guide.Found() >= 1 && guide.Found() <= OURS, "it ends in a head");
      auto after = guide;
      after.Say(Answer::FIRST);
      Check(after.Found() == guide.Found() && !after.Asks(), "and nothing is said after the end");
      return;
    }
    Check(guide.Found() == 0 && guide.Number() == asked.size() + 1, "the question that it is");
    Check(asks->heads[0] >= 1 && asks->heads[0] <= OURS && asks->heads[1] >= 1 && asks->heads[1] <= OURS && asks->heads[0] != asks->heads[1],
          "about two heads");
    Check(asked.insert({asks->heads[0], asks->heads[1], static_cast<int>(asks->way)}).second, "that was not asked before");
    if (asked.size() > CHeadGuide::MOST)
      return;
    for (const auto answer : {Answer::FIRST, Answer::SECOND, Answer::SAME})
    {
      auto next = guide;
      next.Say(answer);
      auto back = next;
      Check(back.Back() && back.Asks() == asks && back.Number() == guide.Number(), "back is back");
      go(next, asked);
    }
  };
  go({}, {});
  Check(longest <= CHeadGuide::MOST && ways > 20, std::to_string(ways) + " ways, of " + std::to_string(longest) + " questions at the most");
  Check(heads.size() == OURS, "each head is at the end of some");
  // Whoever hears with one of them, and says so each time that it is one of the two, ends with it.
  for (size_t own = 1; own <= OURS; ++own)
  {
    CHeadGuide his;
    while (const Question* asks = his.Asks())
      his.Say(asks->heads[0] == own ? Answer::FIRST : asks->heads[1] == own ? Answer::SECOND : Answer::SAME);
    Check(his.Found() == own, "head " + std::to_string(own) + " is found by its own ears, and not " + std::to_string(his.Found()));
  }
  CHeadGuide guide;
  Check(!guide.Back() && guide.Number() == 1 && !guide.NoDifference(), "there is nothing before the first one");
  while (guide.Asks())
    guide.Say(Answer::SAME);
  Check(guide.NoDifference() && guide.Found() == 1, "who hears no difference has the one that suits the most people");
  Check(guide.Back() && !guide.Found(), "and may think again");
  guide.Say(Answer::FIRST);
  Check(!guide.NoDifference(), "or hear one");

  // Their sound.
  for (const auto way : {Way::FRONT, Way::AROUND, Way::UP})
    for (const unsigned int rate : {44100u, 48000u})
    {
      const std::string who = "the sound " + std::to_string(static_cast<int>(way)) + " at " + std::to_string(rate);
      const auto places = PlacesOf(way);
      const auto first = MakeLoop({}, way, rate);
      double loud = 0;
      for (size_t number = 0; number <= OURS; ++number)
      {
        const auto loop = MakeLoop({Ours(number), 1.0}, way, rate);
        Check(loop.samples.size() == first.samples.size() && loop.steps.size() == places.size(), who + ": as long with any head");
        // (over 300 Hz, by the difference of one sample and the next: what is loud in the bass is no louder)
        double power = 0;
        int highest = 0;
        std::array<double, 2> low{}, before{};
        const double fall = std::exp(-2 * std::numbers::pi * 300.0 / rate);
        for (size_t i = 0; i < loop.samples.size(); ++i)
        {
          const double value = loop.samples[i];
          low[i % 2] = fall * (low[i % 2] + value - before[i % 2]);
          before[i % 2] = value;
          power += low[i % 2] * low[i % 2];
          highest = std::max(highest, std::abs(static_cast<int>(loop.samples[i])));
        }
        const double db = 10 * std::log10(power);
        loud = number == 0 ? db : loud;
        Check(std::abs(db - loud) < 0.6, who + ": head " + std::to_string(number) + " is " + std::to_string(db - loud) + " dB louder");
        Check(highest > 3000 && highest < 16500, who + ": the highest is " + std::to_string(highest));
        bool sides = true, tells = true;
        for (size_t n = 0; n < loop.steps.size(); ++n)
        {
          const auto& step = loop.steps[n];
          double energy[2]{};
          for (size_t i = step.first; i < step.first + rate / 5; ++i)
            for (int ear = 0; ear < 2; ++ear)
              energy[ear] += static_cast<double>(loop.samples[2 * i + ear]) * loop.samples[2 * i + ear];
          const double side = 10 * std::log10(energy[1] / energy[0]);
          sides &= step.at == places[n] && (step.at.azimuth == 0 ? std::abs(side) < 0.01 : (step.at.azimuth > 0) == (side > 1.5));
          tells &= LoopAt(way, static_cast<double>(step.first) / rate + 0.01) == step.at;
        }
        Check(sides && tells, who + ": it is where it says");
        int last = 0;
        for (size_t i = loop.samples.size() - rate / 10; i < loop.samples.size(); ++i)
          last = std::max(last, std::abs(static_cast<int>(loop.samples[i])));
        Check(last < 20, who + ": it ends in silence, " + std::to_string(last));
      }
      const double ends = static_cast<double>(first.samples.size()) / 2 / rate;
      Check(!LoopAt(way, -0.1) && !LoopAt(way, ends - 0.1), who + ": between one time and the next it is nowhere");
    }
}

void TestTrouble()
{
  const auto trouble = [](const std::string& file)
  {
    const auto made = HeadOf(file);
    const auto* why = std::get_if<SofaTrouble>(&made);
    return why ? static_cast<int>(*why) : -1;
  };
  const auto change = [](std::function<void(std::vector<writer::Data>&)> what) { return Sofa({.change = std::move(what)}); };
  const auto good = Sofa({});
  using enum SofaTrouble;
  const std::vector<std::tuple<std::string, std::string, SofaTrouble>> all{
      {"nothing", "", NOT_SOFA},
      {"a text", std::string(5000, 'a'), NOT_SOFA},
      {"half of a file", good.substr(0, good.size() / 2), NOT_SOFA},
      {"a room", Sofa({.convention = "SingleRoomDRIR"}), NOT_A_HEAD},
      {"one ear", change([](auto& of) { of[0].shape = {of[0].shape[0] * 2, 1, of[0].shape[2]}; }), NOT_A_HEAD},
      {"only in front", Sofa({.from = -60, .to = 60}), FEW},
      {"only behind", Sofa({.from = 95, .to = 265}), FEW},
      {"a few places", change(
                           [](auto& of)
                           {
                             of[0].shape[0] = 3, of[0].values.resize(3 * 2 * 384);
                             of[1].shape[0] = 3, of[1].values.resize(9);
                           }),
       FEW},
      {"no numbers", change([](auto& of) { of[0].values[1000] = std::nan(""); }), WRONG},
      {"silence", change([](auto& of) { std::fill(of[0].values.begin(), of[0].values.end(), 0.0); }), WRONG},
      {"the same in both ears", change(
                                    [](auto& of)
                                    {
                                      for (size_t i = 0; i < of[0].values.size(); ++i)
                                        if (i / 384 % 2)
                                          of[0].values[i] = of[0].values[i - 384];
                                    }),
       WRONG},
      {"a rate of 8 kHz", change([](auto& of) { of[2].values = {8000}; }), WRONG},
      {"places without a rate", change([](auto& of) { of.erase(of.begin() + 2); }), NOT_SOFA},
      {"places of others", change([](auto& of) { of[1].shape[0] -= 1, of[1].values.resize(of[1].values.size() - 3); }), NOT_SOFA},
  };
  for (const auto& [who, file, why] : all)
    Check(trouble(file) == static_cast<int>(why), who + " is trouble " + std::to_string(static_cast<int>(why)) + ", not " + std::to_string(trouble(file)));
  HDF::Source huge{HDF::MAX_FILE + 1, [](uint64_t, uint8_t*, size_t) { return false; }};
  const auto much = ReadSofa(huge);
  Check(std::holds_alternative<SofaTrouble>(much) && std::get<SofaTrouble>(much) == TOO_LARGE, "a file that is too large");
  HDF::Source gone{good.size(), [](uint64_t, uint8_t*, size_t) { return false; }};
  Check(std::holds_alternative<SofaTrouble>(ReadSofa(gone)), "a file that cannot be read any more");
}

void TestFormat()
{
  std::mt19937 random(7);
  std::vector<writer::Data> all;
  const auto add = [&](const std::string& name, std::vector<uint64_t> shape, writer::Texts texts)
  {
    size_t count = 1;
    for (const auto one : shape)
      count *= one;
    writer::Data data{name, std::move(shape), {}, std::move(texts)};
    for (size_t i = 0; i < count; ++i)
      data.values.push_back(static_cast<float>(random() % 100000) / 128.0f - 300.0f);
    all.push_back(std::move(data));
  };
  add("many", {13, 2, 37}, {{"Units", "hertz"}});
  add("rows", {9, 5}, {{"Type", "spherical"}, {"Units", "degree, degree, metre"}, {"Far", std::string(70, 'z')}});
  add("few", {3}, {});
  add("one", {1}, {{"empty", ""}});
  for (int i = 0; i < 40; ++i)
    add("another variable, number " + std::to_string(i), {2, 3}, {{"n", std::to_string(i)}});
  writer::Texts texts;
  for (int i = 0; i < 60; ++i)
    texts.emplace_back("text " + std::to_string(i), "value of " + std::string(i, '.') + std::to_string(i));
  for (const auto way : {writer::Way::OLD, writer::Way::NEW, writer::Way::DENSE})
  {
    const std::string who = way == writer::Way::OLD ? "old" : way == writer::Way::NEW ? "new" : "dense";
    // (a reader looks for the start of the format at 512 bytes and at twice that, too)
    const std::string file = writer::File(way, texts, all).Get();
    const auto read = HDF::Read(Of(file));
    const auto* contents = std::get_if<HDF::Contents>(&read);
    Check(contents != nullptr, who + ": it is read");
    if (!contents)
    {
      std::printf("fault %d\n", static_cast<int>(std::get<HDF::Fault>(read)));
      continue;
    }
    bool same = contents->texts.size() == texts.size() && contents->variables.size() == all.size();
    for (const auto& [name, text] : texts)
      same &= contents->texts.contains(name) && contents->texts.at(name) == text;
    Check(same, who + ": its texts");
    for (const auto& data : all)
    {
      const auto found = contents->variables.find(data.name);
      bool right = found != contents->variables.end() && found->second.shape == data.shape && found->second.texts.size() == data.texts.size();
      if (right)
      {
        for (const auto& [name, text] : data.texts)
          right &= found->second.texts.contains(name) && found->second.texts.at(name) == text;
        const auto numbers = HDF::ReadNumbers(Of(file), found->second);
        const auto* got = std::get_if<HDF::Numbers>(&numbers);
        right &= got && got->shape == data.shape && std::equal(got->values.begin(), got->values.end(), data.values.begin(), data.values.end());
        const auto less = HDF::ReadNumbers(Of(file), found->second, data.values.size() - 1);
        right &= std::holds_alternative<HDF::Fault>(less) && std::get<HDF::Fault>(less) == HDF::Fault::TOO_LARGE;
      }
      Check(right, who + ": " + data.name);
    }

    // Some bytes of the format changed, or its end cut.
    const auto start = std::chrono::steady_clock::now();
    size_t good = 0;
    double longest = 0;
    for (int i = 0; i < 4000; ++i)
    {
      std::string other = file;
      const int changes = 1 + static_cast<int>(random() % 4);
      for (int n = 0; n < changes; ++n)
      {
        const uint32_t to = random();
        const size_t at = random() % other.size();
        other[at] = static_cast<char>(to % 3 == 0 ? 0xff : to % 3 == 1 ? to >> 8 : other[at] ^ (1 << (to >> 8 & 7)));
      }
      if (i % 8 == 0)
        other.resize(random() % other.size());
      const auto one = std::chrono::steady_clock::now();
      const auto what = HDF::Read(Of(other));
      if (const auto* has = std::get_if<HDF::Contents>(&what))
      {
        ++good;
        for (const auto& [name, variable] : has->variables)
          (void)HDF::ReadNumbers(Of(other), variable, 1 << 20);
      }
      longest = std::max(longest, std::chrono::duration<double>(std::chrono::steady_clock::now() - one).count());
      if (std::chrono::steady_clock::now() - start > std::chrono::seconds(40))
        break;
    }
    std::printf("%s: %zu of the changed ones are read, the longest in %.3f s\n", who.c_str(), good, longest);
    Check(longest < 2.0, who + ": a changed one does not take long");
  }
}
std::string Contents(const std::filesystem::path& file)
{
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

void TestStore()
{
  namespace fs = std::filesystem;
  std::string name = (fs::temp_directory_path() / "hades-ears-XXXXXX").string();
  if (!mkdtemp(name.data()))
  {
    Check(false, "no folder to try in");
    return;
  }
  const fs::path folder = name;
  const auto head = [](const std::string& called, int number)
  {
    Head one;
    one.name = called;
    one.about = "of a test";
    one.heights = number % 2 == 0;
    for (size_t i = 0; i < DIRECTIONS.size(); ++i)
      one.responses.push_back({{std::vector<float>(Head::TAPS, 0.001f * static_cast<float>(number)), std::vector<float>(Head::TAPS, 0.5f)}, {0.0f, 0.0001f}});
    return one;
  };
  const CHeadStore store(folder.string());
  Check(store.List().empty() && store.Now() == Chosen{} && !store.Open({}).head, "nothing yet: the head that is here");
  const auto first = store.Add(head("mine", 1)), second = store.Add(head("mine", 2));
  Check(first && second && first != second, "two are kept");
  Check(store.Add(head("another name", 1)) == first && store.List().size() == 2, "the same one is kept once");
  const auto list = store.List();
  Check(list.size() == 2 && list[0].name == "mine" && list[1].name == "mine (2)" && list[0].id == first && !list[0].heights &&
            list[1].heights && list[0].about == "of a test",
        "by name, with a number for the second of the same one");
  Check(store.Choose({*second, 1.0}) && CHeadStore(folder.string()).Now() == Chosen{*second, 1.0}, "the one that is chosen stays");
  const auto open = store.Open(store.Now());
  Check(open.head && open.head->name == "mine (2)" && Pack(*open.head) == Pack(*store.Load(*second)), "and it is that one");
  Check(store.Choose({{}, 0.92}) && store.Now() == Chosen{{}, 0.92} && store.Open(store.Now()).size == 0.92, "a smaller one of ours");
  Check(store.Choose({{}, 7.0}) && store.Now().size == BIGGEST, "never bigger than there is");
  Check(store.Choose({}) && store.Now() == Chosen{} && !fs::exists(folder / "hades-ears.txt"), "back to the one that is here: no file is left");

  // Those that Hades has are not files.
  for (size_t number = 1; number <= OURS; ++number)
  {
    const auto id = IdOf(number);
    Check(NumberOf(id) == number && store.Choose({id, 1.0}) && store.Now() == Chosen{id, 1.0}, "the head " + id + " stays");
    const auto one = store.Open(store.Now());
    Check(one.head && one.head->number == number && one.size == 1.0 && !store.Remove(id) && store.List().size() == 2, "and it is always there");
  }
  Check(IdOf(0).empty() && IdOf(OURS + 1).empty() && NumberOf("") == 0 && NumberOf(*first) == 0 && NumberOf("hades-01") == 0 && !store.Load("hades-0"),
        "no other name is one of them");
  Check(store.Choose({}) && store.Now() == Chosen{}, "and back");

  // Eleven more: the twelfth is the last one.
  for (int i = 3; i <= 12; ++i)
    Check(store.Add(head("number " + std::to_string(i), i)).has_value(), "the head " + std::to_string(i));
  Check(!store.Add(head("one too many", 13)) && store.List().size() == CHeadStore::MOST, "twelve are the most");
  Check(store.Remove(*first) && !store.Load(*first) && store.List().size() == 11 && store.Add(head("one more", 13)), "one goes, and there is a place");

  // What a file can say, that nobody here wrote.
  store.Choose({*second, 1.0});
  const fs::path chosen = folder / "hades-ears.txt";
  const std::string good = Contents(chosen);
  const auto say = [&](const std::string& text) { std::ofstream(chosen, std::ios::binary) << text; return store.Now(); };
  Check(say(good) == Chosen{*second, 1.0}, "as it was written");
  std::mt19937 random(11);
  bool ours = true;
  for (int i = 0; i < 3000; ++i)
  {
    std::string other = good;
    for (int n = 0; n <= i % 3; ++n)
      other[random() % other.size()] = static_cast<char>(random());
    if (i % 5 == 0)
      other.resize(random() % other.size());
    const Chosen now = say(other);
    ours &= now.size >= SMALLEST && now.size <= BIGGEST && (now.id.empty() || now.id.find_first_not_of("0123456789abcdef") == std::string::npos);
  }
  Check(ours, "a changed one says nothing that is not a head and a size");
  // (whole, as somebody could write it who knows how, and not what we would)
  const auto writes = [&](const std::string& text)
  {
    const bool saved = AE::SOUND::SaveFile(chosen.string(), "LibreELEC Hades: the head that headphones play with, 1\n", text, false);
    return saved ? store.Now() : Chosen{"not saved", 0};
  };
  Check(writes("1080\n") == Chosen{"", 1.08}, "written by another, and good");
  Check(writes("1000\nhades-1") == Chosen{IdOf(1), 1.0}, "and one of ours");
  for (const char* text : {"5000\n", "0\n", "-1000\n", "1000", "x\n", "\n", "1000\n../../../etc/passwd", "1000\n0123456789ABCDEF", "1000\nhades-9", "1000\nhades-1 "})
    Check(writes(text) == Chosen{}, std::string("nobody has the head ") + text);
  for (const char* id : {"../../../etc/passwd", "0123456789abcde/", "0123456789ABCDEF", "0123456789abcdef0", "", ".", "*"})
    Check(!store.Load(id) && !store.Remove(id), std::string("no head has the name ") + id);
  say(good);
  const fs::path file = folder / ("hades-ears-" + *second + ".bin");
  const std::string whole = Contents(file);
  Check(whole.size() > 1000, "the file of a head is where it says");
  for (const size_t at : {size_t{5}, whole.size() / 2, whole.size() - 1})
  {
    std::string other = whole;
    other[at] = static_cast<char>(other[at] ^ 1);
    std::ofstream(file, std::ios::binary) << other;
    Check(!store.Load(*second) && !store.Open(store.Now()).head && store.List().size() == 11, "one bit of byte " + std::to_string(at) + " is a damaged one");
  }
  const auto again = store.Add(head("mine", 2));
  Check(again == second && store.Open(store.Now()).head, "brought again, it is well again");
  fs::remove(file);
  Check(!store.Open(store.Now()).head, "one that is not there any more: the head that is here");
  fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
  const bool written = store.Add(head("mine", 20)).has_value() || store.Choose({{}, 0.92});
  Check(!written || geteuid() == 0, "a folder that cannot be written says so");
  fs::permissions(folder, fs::perms::owner_all);
  fs::remove_all(folder);
}
} // namespace

void TestMemory()
{
  // What a chunk was packed into is never much more than what is in it.
  writer::Data numbers{"numbers", {40, 5}, {}, {}};
  for (int i = 0; i < 200; ++i)
    numbers.values.push_back(i);
  for (const auto way : {writer::Way::NEW, writer::Way::DENSE})
    for (const size_t more : {size_t{0}, size_t{5'000'000}})
    {
      writer::filling = more;
      const std::string file = writer::File(way, {}, {numbers}).Get();
      writer::filling = 0;
      size_t largest = 0;
      const auto plain = Of(file);
      const HDF::Source source{plain.size, [&](uint64_t at, uint8_t* to, size_t count)
                               {
                                 largest = std::max(largest, count);
                                 return plain.read(at, to, count);
                               }};
      const auto read = HDF::Read(source);
      const auto* contents = std::get_if<HDF::Contents>(&read);
      Check(contents && contents->variables.contains("numbers"), "a file with chunks is read");
      if (!contents)
        continue;
      const auto got = HDF::ReadNumbers(source, contents->variables.at("numbers"));
      if (more == 0)
        Check(std::holds_alternative<HDF::Numbers>(got), "and its numbers");
      else
        Check(std::holds_alternative<HDF::Fault>(got) && std::get<HDF::Fault>(got) == HDF::Fault::DAMAGED && largest < 1'000'000,
              "a chunk packed into millions of bytes is not read: " + std::to_string(largest));
    }

  // Without enough memory it says so, wherever it runs out of it.
  const auto good = Sofa({});
  const auto source = Of(good);
  size_t times = 0;
  bool right = true;
  bool made = false;
  for (size_t most = 256; most < size_t{1} << 30 && !made; most += most / 2)
  {
    g_most = most;
    try
    {
      const auto measured = ReadSofa(source);
      const auto* why = std::get_if<SofaTrouble>(&measured);
      const auto head = why ? std::variant<SofaTrouble, Head>(*why) : MakeHead(std::get<Measurements>(measured));
      made = std::holds_alternative<Head>(head);
      if (!made)
        right &= std::get<SofaTrouble>(head) == SofaTrouble::TOO_LARGE;
      times += !made;
    }
    catch (const std::bad_alloc&)
    {
      right = false;
    }
    g_most = std::numeric_limits<size_t>::max();
  }
  Check(right && made && times > 5, "without enough memory it is too large, " + std::to_string(times) + " times, and then a head");
}

int main()
{
  TestFormat();
  TestMemory();
  TestTrouble();
  TestHead();
  TestSize();
  TestWalk();
  TestOurs();
  TestGuide();
  TestStore();
  std::printf(failed ? "EARS FAILED: %d checks, %d failed\n" : "EARS PASSED: %d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
