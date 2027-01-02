// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// What the headphones hear of the objects of a track (xbmc/cores/AudioEngine/Utils/AEObjectEars.cpp, AEObjectSound.h), by
// what comes out of it, beside the speakers of a mix (AEBinaural.h):
//  - an object that is where a speaker stands is heard as that speaker, sample for sample, of a 9.1.6;
//  - one that goes around the listener is never further from a side than it should: what comes first at which ear, and how
//    much louder, goes from one measured direction to the next without a step, and its power is between theirs;
//  - a sound that moves has no clicks, its place is the one that the track gives at each sample, whatever the size of what
//    is asked for at a time, and it ends there;
//  - its gain, its size, its zone, one that wants a single speaker, one in the middle of the room;
//  - how much of the sound is played from the objects, and that the speakers play what is left;
//  - without objects, the same bytes as before.
#include "cores/AudioEngine/Utils/AEBinaural.h"
#include "cores/AudioEngine/Utils/AEObjectEars.h"
#include "cores/AudioEngine/Utils/AEObjectSound.h"

#include <complex>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <random>
#include <string>
#include <vector>

using ActiveAE::CBinaural;
using namespace AE::OBJECTS;
using AE::EARS::Filters;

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
std::string N(double value)
{
  char text[32];
  std::snprintf(text, sizeof text, "%.3f", value);
  return text;
}
double dB(double power) { return 10 * std::log10(power + 1e-30); }

using Plane = std::vector<float>;
struct Stereo
{
  Plane left, right;
};

std::shared_ptr<const Filters> Head(unsigned int rate)
{
  static std::map<unsigned int, std::shared_ptr<const Filters>> all;
  auto& one = all[rate];
  if (!one)
    one = AE::EARS::Make({nullptr, 1.0}, rate);
  return one;
}
std::shared_ptr<CDirections> Directions(unsigned int rate = 48000)
{
  static std::map<unsigned int, std::shared_ptr<CDirections>> all;
  auto& one = all[rate];
  if (!one)
    one = std::make_shared<CDirections>(*Head(rate));
  return one;
}

Plane Noise(size_t frames, unsigned int seed, float level = 0.1f)
{
  std::minstd_rand random(seed);
  std::normal_distribution<float> normal(0.0f, level);
  Plane out(frames);
  for (float& value : out)
    value = normal(random);
  return out;
}
Plane Tone(size_t frames, double hz, double rate = 48000, double level = 0.1)
{
  Plane out(frames);
  for (size_t i = 0; i < frames; ++i)
    out[i] = static_cast<float>(level * std::sin(2 * std::numbers::pi * hz * i / rate));
  return out;
}

Place At(float x, float y, float z = 0.0f)
{
  Place place;
  place.x = x;
  place.y = y;
  place.z = z;
  place.gain = 1.0f;
  return place;
}
Metadata One(const Place& place, int start = 0, int ramp = 0)
{
  Metadata metadata;
  metadata.count = 1;
  Update update;
  update.start = start;
  update.ramp = ramp;
  update.places[0] = place;
  metadata.updates.push_back(update);
  return metadata;
}

// some samples at a time, and the changes of place before the ones that they are for
Stereo Hear(CEars& ears, const std::vector<Plane>& objects, const std::vector<std::pair<size_t, Metadata>>& changes,
            size_t block, const Plane* share = nullptr)
{
  Stereo out{Plane(objects[0].size()), Plane(objects[0].size())};
  size_t change = 0;
  for (size_t at = 0; at < objects[0].size(); at += block)
  {
    const size_t some = std::min(block, objects[0].size() - at);
    for (; change < changes.size() && changes[change].first < at + some; ++change)
      ears.Move(changes[change].second, static_cast<int>(changes[change].first - at));
    std::vector<const float*> from;
    for (const Plane& object : objects)
      from.push_back(object.data() + at);
    ears.Render(from.data(), static_cast<int>(from.size()), share ? share->data() + at : nullptr,
                static_cast<int>(some), out.left.data() + at, out.right.data() + at);
  }
  return out;
}
Stereo HearStill(const Place& place, const Plane& sound, size_t block = 1024, unsigned int rate = 48000)
{
  CEars ears(Directions(rate));
  return Hear(ears, {sound}, {{0, One(place)}}, block);
}

// the speakers of a mix with what is heard of the objects beside them
Stereo Play(uint64_t bed, unsigned int rate, const std::vector<Plane>& speakers, const Sound& objects, size_t block = 480)
{
  CBinaural binaural(bed, rate, static_cast<unsigned int>(block), Head(rate));
  const size_t frames = speakers[0].size();
  Stereo out{Plane(frames), Plane(frames)};
  for (size_t at = 0; at < frames; at += block)
  {
    const size_t some = std::min(block, frames - at);
    for (size_t c = 0; c < speakers.size(); ++c)
      std::copy_n(speakers[c].begin() + at, some, reinterpret_cast<float*>(binaural.Input()[c]));
    uint8_t* to[2] = {reinterpret_cast<uint8_t*>(out.left.data() + at), reinterpret_cast<uint8_t*>(out.right.data() + at)};
    Sound now = objects;
    if (now)
      for (auto& plane : now.planes)
        plane += at;
    binaural.Render(to, true, some, now);
  }
  return out;
}
double Apart(const Stereo& a, const Stereo& b)
{
  double most = 0;
  for (size_t i = 0; i < a.left.size(); ++i)
    most = std::max({most, std::abs(static_cast<double>(a.left[i]) - b.left[i]), std::abs(static_cast<double>(a.right[i]) - b.right[i])});
  return most;
}
double Power(const Plane& plane, size_t from = 0, size_t to = SIZE_MAX)
{
  to = std::min(to, plane.size());
  double sum = 0;
  for (size_t i = from; i < to; ++i)
    sum += static_cast<double>(plane[i]) * plane[i];
  return sum / static_cast<double>(to - from);
}

// What a response says of where it comes from: microseconds that the left ear hears it after the right one (the highest
// correlation under 1.5 kHz), how much louder the right one is, and how loud it is
struct Cues
{
  double itd, ild, power;
};
Cues Measure(const Place& place, unsigned int rate = 48000)
{
  Plane click(2048);
  click[0] = 1.0f;
  const Stereo heard = HearStill(place, click, 2048, rate);
  constexpr int FINE = 8;
  const int length = 400 * FINE;
  const auto low = [&](const Plane& ear)
  {
    std::vector<double> out(length);
    double a = 0, b = 0;
    const double k = 1 - std::exp(-2 * std::numbers::pi * 1500 / (rate * FINE));
    for (int i = 0; i < length; ++i)
    {
      a += k * ((i % FINE == 0 ? FINE * ear[i / FINE] : 0.0) - a);
      out[i] = b += k * (a - b);
    }
    return out;
  };
  const auto left = low(heard.left), right = low(heard.right);
  double best = -1;
  int late = 0;
  for (int d = -50 * FINE; d <= 50 * FINE; ++d)
  {
    double sum = 0;
    for (int i = std::max(0, -d); i < length - std::max(0, d); ++i)
      sum += left[i + d] * right[i];
    if (sum > best)
      best = sum, late = d;
  }
  const double l = Power(heard.left), r = Power(heard.right);
  return {late * 1e6 / (static_cast<double>(rate) * FINE), dB(r) - dB(l), dB((l + r) * 2048)};
}

// Around the listener along the walls, from the front (0) by the right side to the back (1)
Place Around(double way)
{
  const double s = 2 * way;
  return s < 0.5 ? At(static_cast<float>(0.5 + s), 0) : s < 1.5 ? At(1, static_cast<float>(s - 0.5)) : At(static_cast<float>(2.5 - s), 1);
}

void Speakers()
{
  // of a 9.1.6, and where the norm puts them in the room
  const std::vector<std::pair<uint64_t, Place>> where = {
      {AV_CH_FRONT_LEFT, At(0, 0)},          {AV_CH_FRONT_RIGHT, At(1, 0)},
      {AV_CH_FRONT_CENTER, At(0.5f, 0)},     {AV_CH_BACK_LEFT, At(0, 1)},
      {AV_CH_BACK_RIGHT, At(1, 1)},          {AV_CH_FRONT_LEFT_OF_CENTER, At(0, 0.16129f)},
      {AV_CH_FRONT_RIGHT_OF_CENTER, At(1, 0.16129f)}, {AV_CH_SIDE_LEFT, At(0, 0.5f)},
      {AV_CH_SIDE_RIGHT, At(1, 0.5f)},       {AV_CH_TOP_FRONT_LEFT, At(0, 0, 1)},
      {AV_CH_TOP_FRONT_RIGHT, At(1, 0, 1)},  {AV_CH_TOP_BACK_LEFT, At(0, 1, 1)},
      {AV_CH_TOP_BACK_RIGHT, At(1, 1, 1)},   {AV_CH_TOP_SIDE_LEFT, At(0, 0.5f, 1)},
      {AV_CH_TOP_SIDE_RIGHT, At(1, 0.5f, 1)}};
  uint64_t bed = AV_CH_LOW_FREQUENCY;
  for (const auto& [speaker, place] : where)
    bed |= speaker;
  for (const unsigned int rate : {48000U, 44100U})
    for (const auto& [speaker, place] : where)
    {
      const Plane sound = Noise(4800, static_cast<unsigned int>(speaker), 0.05f);
      std::vector<Plane> speakers(std::popcount(bed), Plane(sound.size()));
      const Plane all(sound.size(), 1.0f);
      speakers[std::popcount(bed & (speaker - 1))] = sound;
      const Stereo speakerHeard = Play(bed, rate, speakers, {});
      // (what the speakers have is the same sound: none of it may be left beside the object)
      const Stereo object = HearStill(place, sound, 777, rate);
      const Stereo objectHeard =
          Play(bed, rate, speakers, {{object.left.data(), object.right.data(), all.data()}, Directions(rate)->Delay() / rate});
      const double apart = dB(std::pow(Apart(speakerHeard, objectHeard), 2)) - dB(Power(speakerHeard.left) + Power(speakerHeard.right));
      Check(apart < -75, "at " + std::to_string(rate) + ", an object at the speaker " + std::to_string(speaker) +
                             " is " + N(apart) + " dB from it");
    }
}

void Turn()
{
  constexpr int STEPS = 180;
  std::vector<Cues> cues;
  for (int i = 0; i <= STEPS; ++i)
    cues.push_back(Measure(Around(static_cast<double>(i) / STEPS)));
  double step = 0, louder = 0, least = 1e9, most = -1e9, back = 0;
  for (int i = 1; i <= STEPS; ++i)
  {
    step = std::max(step, std::abs(cues[i].itd - cues[i - 1].itd));
    louder = std::max(louder, std::abs(cues[i].ild - cues[i - 1].ild));
    // (up to the side it only grows, and only falls after it)
    if (const double less = i <= STEPS / 2 ? cues[i - 1].itd - cues[i].itd : cues[i].itd - cues[i - 1].itd; less > back)
      back = less;
    least = std::min(least, cues[i].power);
    most = std::max(most, cues[i].power);
  }
  Check(std::abs(cues[0].itd) < 30 && std::abs(cues[0].ild) < 1.0, "in front: " + N(cues[0].itd) + " us, " + N(cues[0].ild) + " dB");
  Check(std::abs(cues[STEPS].itd) < 30 && std::abs(cues[STEPS].ild) < 1.0, "behind: " + N(cues[STEPS].itd) + " us, " + N(cues[STEPS].ild) + " dB");
  Check(cues[STEPS / 2].itd > 600 && cues[STEPS / 2].itd < 850, "at the side: " + N(cues[STEPS / 2].itd) + " us");
  Check(step <= 25, "one ear hears it " + N(step) + " us later from one of 180 steps to the next");
  Check(back <= 12, "it goes back " + N(back) + " us on its way");
  Check(louder < 1.5, "one ear hears it " + N(louder) + " dB louder from one step to the next");
  // (the power of the directions themselves goes from -3.6 to 3.3 dB: that is a head, and not a hole)
  Check(least > -3.9 && most < 3.6, "its power goes from " + N(least) + " to " + N(most) + " dB");
  // the two sides are alike
  double unlike = 0;
  for (int i = 1; i < STEPS; i += 7)
  {
    Place left = Around(static_cast<double>(i) / STEPS);
    left.x = 1 - left.x;
    const Cues other = Measure(left);
    unlike = std::max(unlike, std::abs(other.itd + cues[i].itd));
  }
  Check(unlike < 30, "to the left it is " + N(unlike) + " us from what it is to the right");

  // from the side of the listener up to over the head, and across the room
  double up = 0, across = 0;
  Cues before = Measure(At(1, 0.5f));
  for (int i = 1; i <= 60; ++i)
  {
    const Cues now = Measure(i <= 30 ? At(1, 0.5f, i / 30.0f) : At(1 - (i - 30) / 60.0f, 0.5f, 1));
    up = std::max(up, std::abs(now.power - before.power));
    before = now;
  }
  Check(up < 1.2, "on its way over the head it is " + N(up) + " dB louder from one step to the next");
  Check(std::abs(before.itd) < 30, "over the head: " + N(before.itd) + " us");
  before = Measure(At(0, 0.5f));
  for (int i = 1; i <= 60; ++i)
  {
    const Cues now = Measure(At(i / 60.0f, 0.5f));
    across = std::max(across, std::abs(now.power - before.power));
    before = now;
  }
  Check(across < 1.0, "across the room it is " + N(across) + " dB louder from one step to the next");
}

void Moving()
{
  // Half a turn in a second, as the tracks say it: a place each 32 ms and as long to get there
  const size_t length = 48000;
  const Plane tone = Tone(length, 500);
  std::vector<std::pair<size_t, Metadata>> changes{{0, One(Around(0))}};
  for (size_t at = 0; at < length; at += 1536)
    changes.emplace_back(at, One(Around(std::min(1.0, static_cast<double>(at + 1536) / length)), 0, 1536));
  CEars ears(Directions());
  const Stereo moved = Hear(ears, {tone}, changes, 40);
  // (a step has all the frequencies, and this has one: what is left over 4 kHz, in the loudest millisecond)
  const auto clicks = [](const Plane& ear)
  {
    std::vector<double> state(4);
    const double k = 1 - std::exp(-2 * std::numbers::pi * 4000 / 48000);
    double most = 0, sum = 0;
    for (size_t i = 0; i < ear.size(); ++i)
    {
      double x = ear[i];
      for (double& low : state)
      {
        low += k * (x - low);
        x -= low;
      }
      if (i < 2000)
        continue;
      sum += x * x;
      if (i % 48 == 0)
        most = std::max(most, sum / 48), sum = 0;
    }
    return dB(most / Power(ear));
  };
  const double still = clicks(HearStill(Around(0.3), tone).right);
  const double left = clicks(moved.left), right = clicks(moved.right);
  Check(std::max(left, right) < still + 3, "what moves has clicks of " + N(std::max(left, right)) + " dB, and what does not, " + N(still));

  // the same whatever is asked for at a time, and the same as if the places had been known before
  const Plane noise = Noise(length, 3);
  const auto all = [&](size_t block)
  {
    CEars one(Directions());
    return Hear(one, {noise}, changes, block);
  };
  const Stereo whole = all(length);
  for (const size_t block : {40UL, 64UL, 577UL, 1536UL, 4801UL})
    Check(Apart(whole, all(block)) < 2e-7, "in blocks of " + std::to_string(block) + " it is not the same");

  // at each sample it is where the track says: from a place to another along 1536 samples that begin at the 1000th
  CEars slow(Directions());
  slow.Move(One(At(0, 0)), 0);
  slow.Move(One(At(1, 0.5f, 1), 0, 1536), 1000);
  Plane out(4096);
  const float* from[1] = {noise.data()};
  const auto play = [&](int samples) { slow.Render(from, 1, nullptr, samples, out.data(), out.data()); };
  play(960);
  Check(slow.Now(0).x == 0.0f, "it moves before it should");
  play(1000 + 768 - 960);
  Check(std::abs(slow.Now(0).x - 0.5f) < 1e-4f && std::abs(slow.Now(0).y - 0.25f) < 1e-4f && std::abs(slow.Now(0).z - 0.5f) < 1e-4f,
        "halfway it is at " + N(slow.Now(0).x) + ", " + N(slow.Now(0).y) + ", " + N(slow.Now(0).z));
  play(768);
  Check(slow.Now(0).x == 1.0f && slow.Now(0).z == 1.0f, "it does not get there");
  // another place before it got to the last one: from where it is then
  slow.Move(One(At(0, 0.5f, 1), 0, 1000), 0);
  play(500);
  slow.Move(One(At(0.5f, 0.5f, 1), 0, 100), 0);
  Check(std::abs(slow.Now(0).x - 0.5f) < 1e-4f, "where it turned, it is at " + N(slow.Now(0).x));
  play(64);
  Check(std::abs(slow.Now(0).x - 0.5f) < 1e-4f, "after it turned, it is at " + N(slow.Now(0).x));

  // and it is heard from where it ends, to the last sample
  CEars arrives(Directions());
  const Stereo there = Hear(arrives, {noise}, {{0, One(At(0, 0))}, {5000, One(At(1, 0.5f), 0, 1536)}}, 1024);
  const Stereo always = HearStill(At(1, 0.5f), noise);
  double late = 0;
  for (size_t i = 8000; i < length; ++i)
    late = std::max(late, static_cast<double>(std::abs(there.right[i] - always.right[i])));
  Check(late < 1e-6, "where it ends it is not heard from there: " + N(dB(late * late)));

  // a seek leaves nothing
  arrives.Reset();
  const Plane nothing(2000);
  const Stereo after = Hear(arrives, {nothing}, {}, 500);
  Check(Power(after.left) == 0 && Power(after.right) == 0, "a seek leaves something");

  // another head as it plays: no click, and then that one
  CEars changed(Directions());
  Stereo one = Hear(changed, {Tone(4800, 500)}, {{0, One(At(1, 0))}}, 480);
  changed.Use(std::make_shared<CDirections>(*AE::EARS::Make({nullptr, 1.15}, 48000)));
  Plane rest = Tone(9600, 500);
  rest.erase(rest.begin(), rest.begin() + 4800);
  const Stereo two = Hear(changed, {rest}, {}, 480);
  one.right.insert(one.right.end(), two.right.begin(), two.right.end());
  const double head = clicks(one.right);
  Check(head < -55, "another head clicks: " + N(head) + " dB");
}

void Places()
{
  const Plane noise = Noise(24000, 5);
  const auto loud = [&](const Place& place)
  {
    const Stereo heard = HearStill(place, noise);
    return std::array{dB(Power(heard.left) / Power(noise)), dB(Power(heard.right) / Power(noise))};
  };
  const auto sum = [](const std::array<double, 2>& ears) { return dB(std::pow(10, ears[0] / 10) + std::pow(10, ears[1] / 10)); };
  Place place = At(1, 0);
  const double full = sum(loud(place));
  place.gain = 0.25f;
  Check(std::abs(sum(loud(place)) - full + 12.041) < 0.01, "a gain of 1/4 is " + N(sum(loud(place)) - full) + " dB");
  place.gain = 0.0f;
  Check(sum(loud(place)) < -200, "one without gain is heard");

  // in the middle of the room it is at both sides, and as loud
  const auto middle = loud(At(0.5f, 0.5f));
  Check(std::abs(middle[0] - middle[1]) < 1.0 && std::abs(sum(middle) - full) < 3.5, "in the middle: " + N(middle[0]) + ", " + N(middle[1]) + " dB");
  // a size makes it wide: the two ears are less unlike each time, and it is as loud
  double apart = 100;
  for (const float size : {0.0f, 0.25f, 0.5f, 1.0f})
  {
    Place wide = At(1, 0.5f);
    wide.width = wide.depth = wide.height = size;
    const auto heard = loud(wide);
    const double now = heard[1] - heard[0];
    Check(now < apart - 0.3, "with a size of " + N(size) + " one ear hears it " + N(now) + " dB louder, and with less, " + N(apart));
    Check(std::abs(sum(heard) - full) < 3.0, "with a size of " + N(size) + " its power is " + N(sum(heard) - full) + " dB from a small one");
    apart = now;
  }
  // One that wants a single speaker is not shared, with a size or in the middle of the room
  Place snap = At(0.9f, 0.5f);
  snap.snap = true;
  snap.width = 0.5f;
  Check(HeardFrom(snap).there == 1.0f, "one for a single speaker is shared");
  const Stereo single = HearStill(snap, noise), wall = HearStill(At(1, 0.5f), noise);
  Check(Apart(single, wall) < 1e-7, "one for a single speaker is not heard from it");

  // the zones, and what has no elevation
  Place zone = At(1, 1);
  const float want[] = {150, 90, 150, 150, 30, 90};
  for (int i = 0; i < 6; ++i)
  {
    zone.zones = i;
    Check(std::abs(HeardFrom(zone).azimuth - want[i]) < 0.01f, "behind, of zone " + std::to_string(i) + ": " + N(HeardFrom(zone).azimuth));
  }
  Place flat = At(1, 0.5f, 1);
  flat.overhead = false;
  Check(HeardFrom(flat).elevation == 0.0f && std::abs(HeardFrom(flat).azimuth - 90) < 0.01f, "one that may not be overhead is");
  Check(std::abs(HeardFrom(At(1, 0.5f, 1)).elevation - 40) < 0.01f && std::abs(HeardFrom(At(0.5f, 0.5f, 1)).elevation - 90) < 0.1f,
        "the ceiling is at " + N(HeardFrom(At(1, 0.5f, 1)).elevation));
  Check(HeardFrom(At(1, 0.5f, -0.5f)).elevation == 0.0f, "what is under the ears is not at their height");
}

void Beside()
{
  const size_t length = 9600;
  const uint64_t bed = AV_CH_LAYOUT_7POINT1;
  std::vector<Plane> speakers;
  for (int c = 0; c < 8; ++c)
    speakers.push_back(Noise(length, 20 + c, 0.03f));
  const Stereo mix = Play(bed, 48000, speakers, {});
  const Plane none(length);
  const double late = Directions()->Delay() / 48000;
  const auto bytes = [](const Stereo& a, const Stereo& b)
  { return std::memcmp(a.left.data(), b.left.data(), a.left.size() * 4) == 0 && std::memcmp(a.right.data(), b.right.data(), a.right.size() * 4) == 0; };
  Check(bytes(mix, Play(bed, 48000, speakers, {{none.data(), none.data(), none.data()}, late})), "with nothing of the objects, the mix is not the same");

  // From the one to the other and back, of the same sound in both: nobody hears it
  Plane share(length);
  for (size_t i = 0; i < length; ++i)
    share[i] = std::clamp(std::min((static_cast<float>(i) - 2000) / 960, (7000 - static_cast<float>(i)) / 240), 0.0f, 1.0f);
  const std::vector<Plane> objects{speakers[0], speakers[1], speakers[2], speakers[4], speakers[5], speakers[6], speakers[7]};
  Metadata metadata;
  metadata.count = 7;
  metadata.updates.emplace_back();
  const Place places[] = {At(0, 0), At(1, 0), At(0.5f, 0), At(0, 1), At(1, 1), At(0, 0.5f), At(1, 0.5f)};
  std::copy(std::begin(places), std::end(places), metadata.updates[0].places.begin());
  CEars ears(Directions());
  const Stereo heard = Hear(ears, objects, {{0, metadata}}, 1536, &share);
  const Stereo both = Play(bed, 48000, speakers, {{heard.left.data(), heard.right.data(), share.data()}, late});
  const double apart = dB(std::pow(Apart(mix, both), 2) / (Power(mix.left) + Power(mix.right)));
  Check(apart < -70, "from the mix to the objects and back there are " + N(apart) + " dB");
  // (the LFE is in no object, and plays on)
  std::vector<Plane> bass(8, none);
  bass[3] = Tone(length, 50);
  const Plane all(length, 1.0f);
  Check(bytes(Play(bed, 48000, bass, {}), Play(bed, 48000, bass, {{none.data(), none.data(), all.data()}, late})), "the LFE is not as it was");

  // kept with a buffer, in pieces
  CHeldSound held;
  Check(!held.Any(), "a buffer has objects before it was given any");
  held.Add({{heard.left.data(), heard.right.data(), share.data()}, late}, 100, 10, 20, 64);
  held.Add({{heard.left.data(), heard.right.data(), share.data()}, late}, 120, 40, 8, 64);
  const auto& planes = held.Planes(64);
  bool right = true;
  for (size_t i = 0; i < 64; ++i)
    for (size_t p = 0; p < 2; ++p)
    {
      const Plane& from = p ? heard.right : heard.left;
      const float has = i >= 10 && i < 30 ? from[90 + i] : i >= 40 && i < 48 ? from[80 + i] : 0.0f;
      right = right && planes[p][i] == has;
    }
  Check(right && held.Late() == late, "a buffer does not keep what it was given, in its place");
  held.Clear();
  Check(!held.Any() && held.Planes(64)[0] == Plane(64), "a buffer keeps the objects of the last time");
}
} // namespace

int main(int argc, char**)
{
  if (argc > 1)
  {
    // what it costs, without a sanitizer: 16 objects that move all the time, and that stay
    for (const bool moves : {true, false})
    {
      constexpr size_t LENGTH = 480000;
      const std::vector<Plane> objects(16, Noise(LENGTH, 9));
      std::vector<std::pair<size_t, Metadata>> changes;
      for (size_t at = 0; at < LENGTH; at += 1536)
      {
        Metadata metadata;
        metadata.count = 16;
        metadata.updates.emplace_back();
        metadata.updates[0].ramp = 1536;
        for (int i = 0; i < 16; ++i)
          metadata.updates[0].places[i] = moves ? Around(std::fmod(static_cast<double>(at) / LENGTH + i / 16.0, 1.0)) : Around(i / 16.0);
        changes.emplace_back(at, metadata);
      }
      // (the quickest of some times: the others were waiting for the host)
      double took = 1e9;
      for (int i = 0; i < 5; ++i)
      {
        CEars ears(Directions());
        const std::clock_t begin = std::clock();
        Hear(ears, objects, changes, 1536);
        took = std::min(took, static_cast<double>(std::clock() - begin) / CLOCKS_PER_SEC);
      }
      std::printf("16 objects that %s: %.2f %% of one thread\n", moves ? "move" : "stay", took * 10);
    }
    return 0;
  }
  Speakers();
  Turn();
  Moving();
  Places();
  Beside();
  std::printf("OBJECT-EARS %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
