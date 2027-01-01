// The sound meter of the analyser (AESoundMeter.h), against the signals of EBU Tech 3341 and 3342
// and the ones that this file makes, and the tap that brings the sound to it.
#include "cores/AudioEngine/Utils/AESoundMeter.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <random>
#include <string>
#include <thread>

using namespace AE::SOUND;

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
bool Near(double a, double b, double by)
{
  return std::abs(a - b) <= by;
}
double Amplitude(double db)
{
  return std::pow(10, db / 20);
}

const std::vector<AEChannel> STEREO{AE_CH_FL, AE_CH_FR};
const std::vector<AEChannel> SURROUND{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_SL, AE_CH_SR};
const std::vector<AEChannel> SEVEN{AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_SL, AE_CH_SR};

struct Player
{
  Player(std::vector<AEChannel> speakers, unsigned int rate) : meter(speakers, rate), count(speakers.size()), hz(rate) {}
  // Blocks of a length that divides nothing, as an engine gives them.
  void Play(double seconds, const std::function<float(size_t speaker, double t)>& sound)
  {
    size_t frames = static_cast<size_t>(std::llround(seconds * hz));
    std::vector<float> block;
    while (frames > 0)
    {
      const size_t now = std::min<size_t>(frames, 1013);
      block.resize(now * count);
      for (size_t i = 0; i < now; ++i)
        for (size_t s = 0; s < count; ++s)
          block[i * count + s] = sound(s, static_cast<double>(at + i) / hz);
      meter.Add(block, 100 + static_cast<double>(at) / hz, [this](const Reading& r) { last = r; ++readings; if (each) each(r); });
      at += now;
      frames -= now;
    }
  }
  // A sine of 1 kHz at a level in each speaker.
  void Tone(double seconds, std::vector<double> db)
  {
    std::vector<double> a;
    for (const double d : db)
      a.push_back(d < -200 ? 0 : Amplitude(d));
    Play(seconds, [&](size_t s, double t) { return static_cast<float>(a[s] * std::sin(2 * std::numbers::pi * 1000 * t)); });
  }
  Meter meter;
  size_t count;
  unsigned int hz;
  size_t at{0};
  size_t readings{0};
  Reading last;
  std::function<void(const Reading&)> each;
};
constexpr double NONE = -999;

std::string Say(const Reading& r)
{
  char text[200];
  std::snprintf(text, sizeof text, "M %.2f S %.2f I %.2f LRA %.2f", r.momentary, r.shortTerm, r.whole, r.range);
  return text;
}

void Loudness()
{
  for (const unsigned int rate : {32000u, 44100u, 48000u, 96000u, 192000u})
  {
    const std::string at = " at " + std::to_string(rate);
    {
      Player p(STEREO, rate);
      p.Tone(20, {-23, -23});
      Check(Near(p.last.momentary, -23, .1) && Near(p.last.shortTerm, -23, .1) && Near(p.last.whole, -23, .1),
            "Tech 3341, 1" + at + ": " + Say(p.last));
      Check(p.readings == 400 && Near(p.last.at, 120, 1e-6), "twenty readings each second, each at its time" + at);
      Check(Near(p.last.peak[0], -23, .05) && Near(p.last.level[1], -26.01, .05), "the level and the peak of a tone" + at);
    }
    if (rate != 48000)
      continue;
    {
      Player p(STEREO, rate);
      p.Tone(20, {-33, -33});
      Check(Near(p.last.whole, -33, .1), "Tech 3341, 2: " + Say(p.last));
    }
    {
      Player p(STEREO, rate);
      p.Tone(10, {-36, -36});
      p.Tone(60, {-23, -23});
      p.Tone(10, {-36, -36});
      Check(Near(p.last.whole, -23, .1), "Tech 3341, 3: " + Say(p.last));
    }
    {
      Player p(STEREO, rate);
      p.Tone(10, {-72, -72});
      p.Tone(10, {-36, -36});
      p.Tone(60, {-23, -23});
      p.Tone(10, {-36, -36});
      p.Tone(10, {-72, -72});
      Check(Near(p.last.whole, -23, .1), "Tech 3341, 4: " + Say(p.last));
    }
    {
      Player p(STEREO, rate);
      p.Tone(20, {-26, -26});
      p.Tone(20.1, {-20, -20});
      p.Tone(20, {-26, -26});
      Check(Near(p.last.whole, -23, .1), "Tech 3341, 5: " + Say(p.last));
    }
    {
      Player p(SURROUND, rate);
      p.Tone(20, {-28, -28, -24, NONE, -30, -30});
      Check(Near(p.last.whole, -23, .1), "Tech 3341, 6: " + Say(p.last));
      Player back({AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR}, rate);
      back.Tone(20, {-28, -28, -24, NONE, -30, -30});
      Check(Near(back.last.whole, -23, .1), "... with the pair of 5.1 by its other name: " + Say(back.last));
      p.meter.Restart();
      p.Tone(20, {-28, -28, -24, -3, -30, -30});
      Check(Near(p.last.whole, -23, .1), "the subwoofer does not count: " + Say(p.last));
      Check(Near(p.last.measured, 19.7, .11), "after another film starts, what it measured is of that one");
    }
    {
      Player p(SEVEN, rate);
      p.Tone(20, {NONE, NONE, NONE, NONE, -23, -23, NONE, NONE});
      const float back = p.last.whole;
      p.meter.Restart();
      p.Tone(20, {NONE, NONE, NONE, NONE, NONE, NONE, -23, -23});
      Check(Near(back, -23, .1) && Near(p.last.whole, -21.51, .1), "of 7.1, the sides count more than the backs");
    }
    const std::vector<std::pair<std::vector<double>, double>> RANGES{
        {{-20, -30}, 10}, {{-20, -15}, 5}, {{-40, -20}, 20}, {{-50, -35, -20, -35, -50}, 15}};
    for (const auto& [levels, want] : RANGES)
    {
      Player p(STEREO, rate);
      for (const double db : levels)
        p.Tone(20, {db, db});
      Check(Near(p.last.range, want, 1), "Tech 3342, a range of " + std::to_string(static_cast<int>(want)) + ": " + Say(p.last));
    }
  }
  {
    // the places of 22.2 that Kodi has no name for: the bass counts for nothing, those at the sides of the listener as the sides
    Player p({AE_CH_FL, AE_CH_FR, PLACE::LFE_2, PLACE::BESIDE_LEFT, PLACE::BESIDE_RIGHT, PLACE::TOP_SIDE_LEFT, PLACE::LOW_FRONT_LEFT,
              PLACE::WIDE_RIGHT}, 48000);
    const auto loud = [&](size_t one)
    {
      std::vector<double> db(8, NONE);
      db[one] = -20;
      if (one == 2)
        db[0] = -40;
      p.meter.Restart();
      p.Tone(5, db);
      return p.last.whole;
    };
    const float front = loud(0);
    Check(Near(loud(2), front - 20, .1) && Near(loud(3), front + 1.49, .1) && Near(loud(4), front + 1.49, .1) && Near(loud(5), front, .1) &&
              Near(loud(6), front, .1) && Near(loud(7), front + 1.49, .1),
          "each of the places of the largest tracks counts as it should");
  }
  Player p(STEREO, 48000);
  p.Tone(5, {NONE, NONE});
  Check(std::isnan(p.last.whole) && p.last.level[0] == SILENT_DB && p.last.peak[0] == SILENT_DB,
        "silence has no loudness, and is not less than the lowest: " + Say(p.last));
  p.Tone(.3, {-20, -20});
  p.meter.Discontinuity();
  p.Tone(.3, {-20, -20});
  Check(std::isnan(p.last.momentary), "what is on both sides of a gap is not measured as one");
  Player bad(STEREO, 48000);
  bad.Play(2, [](size_t, double) { return std::nanf(""); });
  bad.Tone(20, {-23, -23});
  Check(Near(bad.last.whole, -23, .1), "a sample that is no number spoils nothing after it: " + Say(bad.last));
}

// Something like speech (a noise that comes in syllables) in the centre, and something like
// music (a steady one) in the others.
void Speech()
{
  const auto run = [](const std::vector<AEChannel>& speakers, double voice, double music, double seconds, bool syllables,
                      std::function<void(const Reading&)> each = {}, Player* on = nullptr)
  {
    static std::unique_ptr<Player> own;
    if (!on)
    {
      own = std::make_unique<Player>(speakers, 48000);
      on = own.get();
    }
    on->each = std::move(each);
    std::mt19937 random(7);
    std::normal_distribution<float> noise;
    std::vector<float> low(speakers.size());
    const size_t others = speakers.size() - (speakers.size() > 2 ? 2 : 0);
    on->Play(seconds, [&](size_t s, double t)
             {
               // (as loud in each octave less as speech is, more or less)
               low[s] += 0.15f * (noise(random) - low[s]);
               const float sound = low[s] * 3.5f;
               if (speakers[s] == AE_CH_LFE)
                 return 0.0f;
               if (speakers[s] != AE_CH_FC)
                 return static_cast<float>(sound * Amplitude(music) / std::sqrt(others));
               const double shape = syllables ? std::pow(std::max(0.0, std::sin(2 * std::numbers::pi * 2 * t)), 0.7) : 0.5;
               return static_cast<float>(sound * Amplitude(voice) * shape);
             });
    return on->last;
  };
  const Reading clear = run(SURROUND, -25, -50, 6, true);
  Check(clear.voices == Voices::CLEAR && clear.understood > .7f, "voices with little around them are clear: " + std::to_string(clear.understood));
  const Reading level = run(SURROUND, -25, -28, 6, true);
  Check(level.voices == Voices::LEVEL, "as loud as the rest: " + std::to_string(level.understood));
  const Reading covered = run(SURROUND, -30, -20, 6, true);
  Check(covered.voices == Voices::COVERED && covered.understood < .35f, "voices under the music are covered: " + std::to_string(covered.understood));
  Check(run(SEVEN, -30, -20, 6, true).voices == Voices::COVERED, "the same in 7.1");
  Check(run(SURROUND, -25, -28, 6, false).voices == Voices::UNKNOWN, "a steady sound in the centre is no voice");
  Check(run(SURROUND, -70, -28, 6, true).voices == Voices::UNKNOWN, "nor one that nobody hears");
  Check(run(STEREO, -25, -28, 6, true).voices == Voices::UNKNOWN, "without a centre nothing is said of the voices");
  Check(run({AE_CH_FC}, -25, -28, 6, true).voices == Voices::UNKNOWN, "nor with nothing beside it");
  // Music that swells is as far from steady as a voice, and slower.
  {
    Player p(SURROUND, 48000);
    std::mt19937 random(7);
    std::normal_distribution<float> noise;
    p.Play(8, [&](size_t s, double t)
           { return s == 2 ? noise(random) * static_cast<float>(Amplitude(-30 + 12 * std::sin(2 * std::numbers::pi * 0.4 * t))) : 0.0f; });
    Check(p.last.voices == Voices::UNKNOWN, "a swell of music in the centre is no voice");
  }
  // A horn: one note over the voices covers little of what is said.
  {
    Player p(SURROUND, 48000);
    std::mt19937 random(7);
    std::normal_distribution<float> noise;
    p.Play(6, [&](size_t s, double t)
           {
             if (s == 2)
               return noise(random) * static_cast<float>(Amplitude(-35) * std::pow(std::max(0.0, std::sin(4 * std::numbers::pi * t)), 0.7));
             return s < 2 ? static_cast<float>(Amplitude(-20) * std::sin(2 * std::numbers::pi * 1000 * t)) : 0.0f;
           });
    Check(p.last.voices == Voices::CLEAR, "a single note over the voices does not cover them: " + std::to_string(p.last.understood));
  }
  // The words wait a second, and then stay.
  Player both(SURROUND, 48000);
  run(SURROUND, -25, -50, 6, true, {}, &both);
  double when = 0;
  size_t changes = 0;
  Voices was = Voices::CLEAR;
  const double start = 106;
  run(SURROUND, -30, -20, 8, true, [&](const Reading& r)
      {
        changes += r.voices != was;
        was = r.voices;
        if (when == 0 && r.voices == Voices::COVERED)
          when = r.at - start;
      }, &both);
  Check(when >= 1 && when <= 4 && changes <= 2, "it says so after a moment, once: " + std::to_string(when) + " s, " + std::to_string(changes) + " changes");
}

// (3.1) The peak between the samples (BS.1770-5, annex 2), and the samples that were cut.
struct Most
{
  double peak{SILENT_DB};
  uint64_t cut{0};
};
Most MostOf(Player& p, double seconds, const std::function<double(size_t sample)>& sound)
{
  Most most;
  const size_t from = p.at;
  p.each = [&](const Reading& r)
  {
    most.peak = std::max(most.peak, static_cast<double>(r.peak[0]));
    most.cut += r.clipped;
  };
  p.Play(seconds, [&](size_t, double t) { return static_cast<float>(sound(static_cast<size_t>(std::llround(t * p.hz)) - from)); });
  p.each = {};
  return most;
}
Most MostOf(unsigned int rate, double seconds, const std::function<double(size_t sample)>& sound)
{
  Player p({AE_CH_FC}, rate);
  return MostOf(p, seconds, sound);
}

void ThePeaks()
{
  constexpr double TURN = 2 * std::numbers::pi;
  // a sine of so many samples, that starts slowly
  const auto sine = [](double part, double degrees, double level)
  {
    return [=](size_t i) { return std::min(1.0, static_cast<double>(i) / 480) * level * std::sin(TURN * (static_cast<double>(i) / part + degrees / 360)); };
  };
  struct Case
  {
    int number;
    double part, degrees, level, want;
  };
  for (const Case& c : {Case{15, 4, 0, .5, -6}, {16, 4, 45, .5, -6}, {17, 6, 60, .5, -6}, {18, 8, 67.5, .5, -6}, {19, 4, 45, 1.41, 3}})
    for (const unsigned int rate : {44100u, 48000u, 88200u, 96000u})
    {
      const double got = MostOf(rate, 1, sine(c.part, c.degrees, c.level)).peak;
      Check(got <= c.want + .2 && got >= c.want - .4,
            "Tech 3341, " + std::to_string(c.number) + " at " + std::to_string(rate) + ": " + std::to_string(got));
    }
  // Whatever the phase, no less than what four places for each sample can miss, and hardly more than there is.
  for (const double f : {.02, .1, .25, .35, .4, .45})
  {
    double least = 9, most = -9;
    for (int degrees = 0; degrees < 180; degrees += 5)
    {
      const double got = MostOf(48000, .2, sine(1 / f, degrees, 1)).peak;
      least = std::min(least, got);
      most = std::max(most, got);
    }
    Check(least >= 20 * std::log10(std::cos(std::numbers::pi * f / 4)) - .02 && most <= .03,
          "a sine at " + std::to_string(f) + " of the rate, whatever its phase: " + std::to_string(least) + " to " + std::to_string(most));
  }
  Check(Near(MostOf(192000, .5, sine(9.6, 11, 1)).peak, 0, .2), "20 kHz at 192 kHz, where the samples are close enough");
  // Two samples at full scale beside each other have more between them, also where a step ends and the next one begins.
  const auto two = [](size_t where) { return [=](size_t i) { return i == where || i == where + 1 ? .9 : 0.0; }; };
  const double inside = MostOf(48000, .2, two(1000)).peak, across = MostOf(48000, .2, two(2399)).peak;
  Check(inside > 20 * std::log10(.9) + 1 && Near(inside, across, 1e-4), "between two samples, and between two steps: " + std::to_string(inside));
  {
    Player p({AE_CH_FC}, 48000);
    const double before = MostOf(p, .05, two(2399)).peak;
    p.meter.Discontinuity();
    const double after = MostOf(p, .05, [](size_t i) { return i == 0 ? .9 : 0.0; }).peak;
    Check(std::max(before, after) <= 20 * std::log10(.9) + .01, "... and not between what is on both sides of a gap");
  }
  // A sample can be the highest of all, whatever the filter makes of its neighbours.
  Check(Near(MostOf(48000, .1, [](size_t i) { return i == 1234 ? .5 : 0.0; }).peak, -6.02, .01), "never less than a sample");

  const auto whole = [](double v) { return std::clamp(std::round(v * 32767), -32768.0, 32767.0) / 32768; };
  const auto tone = [&](double hz, double db) { return [=](size_t i) { return i < 48000 ? whole(Amplitude(db) * std::sin(TURN * hz * static_cast<double>(i) / 48000)) : 0.0; }; };
  for (const double hz : {20.0, 40.0, 1000.0, 7000.0})
    Check(MostOf(48000, 1.1, tone(hz, 0)).cut == 0, "a tone that just fits is not cut: " + std::to_string(hz));
  // (14 of the 48 samples of a period of 1 kHz are past the limit when it is a decibel over it)
  Check(MostOf(48000, 1.1, tone(1000, 1)).cut == 14000, "a tone a decibel over it is, and by how much is told");
  Check(MostOf(48000, 1.1, tone(40, 1)).cut > 10000, "a deep one too");
  const auto run = [](size_t from, size_t count, float level = 1) { return [=](size_t i) { return i >= from && i < from + count ? static_cast<double>(level) : 0.0; }; };
  Check(MostOf(48000, .2, run(500, 2)).cut == 0 && MostOf(48000, .2, run(500, 3)).cut == 3, "from three samples in a row");
  Check(MostOf(48000, .2, run(2398, 5)).cut == 5, "between two steps, once");
  Check(MostOf(48000, .2, [](size_t i) { return i >= 500 && i < 504 ? 1.0 : i >= 504 && i < 507 ? -1.0 : 0.0; }).cut == 7, "from one side to the other");
  Check(MostOf(48000, .2, run(500, 100, 1.1f)).cut == 0, "past full scale nothing was cut there: a decoder has room for it");
  Check(MostOf(48000, .2, run(500, 100, .999f)).cut == 0, "nor under it");
  {
    Player p({AE_CH_FC}, 48000);
    const uint64_t before = MostOf(p, .05, run(2398, 2)).cut;
    p.meter.Discontinuity();
    Check(before + MostOf(p, .05, run(0, 2)).cut == 0, "two before a gap and two after it are not four");
  }
  Player six(SURROUND, 48000);
  six.Play(.05, [](size_t s, double t) { return s % 2 && t > .02 && t < .02 + 9.5 / 48000 ? -1.0f : 0.0f; });
  Check(six.last.clipped == 27, "those of all the speakers: " + std::to_string(six.last.clipped));
}

// (3.1) How deep the bass goes.
void TheBass()
{
  constexpr double TURN = 2 * std::numbers::pi;
  struct Heard
  {
    double least{1e9}, most{0};
    size_t none{0}, readings{0};
    bool Is(double hz, double by = .3) const { return most > 0 && least >= hz - by && most <= hz + by; }
    std::string Words() const { return std::to_string(least) + " to " + std::to_string(most) + ", none in " + std::to_string(none) + " of " + std::to_string(readings); }
  };
  const auto hear = [](Player& p, double seconds, const std::function<double(size_t speaker, double t)>& sound)
  {
    Heard heard;
    p.each = [&](const Reading& r)
    {
      ++heard.readings;
      heard.none += r.deepest == 0;
      if (r.deepest > 0)
      {
        heard.least = std::min(heard.least, static_cast<double>(r.deepest));
        heard.most = std::max(heard.most, static_cast<double>(r.deepest));
      }
    };
    p.Play(seconds, [&](size_t s, double t) { return static_cast<float>(sound(s, t)); });
    p.each = {};
    return heard;
  };
  const auto of = [&](const std::vector<AEChannel>& speakers, double seconds, const std::function<double(size_t speaker, double t)>& sound, unsigned int rate = 48000)
  {
    Player p(speakers, rate);
    return hear(p, seconds, sound);
  };
  const auto tone = [](double hz, double db) { return [=](size_t, double t) { return Amplitude(db) * std::sin(TURN * hz * t); }; };
  const auto in = [](size_t one, const std::function<double(size_t, double)>& sound) { return [=](size_t s, double t) { return s == one ? sound(s, t) : 0.0; }; };

  for (const unsigned int rate : {32000u, 44100u, 48000u, 96000u, 192000u})
    for (const double hz : {12.0, 18.0, 25.0, 40.0, 60.0})
    {
      const Heard heard = of(STEREO, 3, tone(hz, -10), rate);
      Check(heard.Is(hz) && heard.none <= 36, "a tone of " + std::to_string(hz) + " at " + std::to_string(rate) + ": " + heard.Words());
    }
  Check(of(SURROUND, 3, in(3, tone(18, -20))).Is(18) && of(SURROUND, 3, in(3, tone(25, -30))).Is(25), "in the subwoofer alone");
  Check(of(SURROUND, 3, in(0, tone(18, -20))).most == 0, "... which plays ten decibels louder than the others: there nobody would hear it");
  Check(of(STEREO, 3, tone(18, -40)).most == 0 && of(STEREO, 3, tone(50, -75)).most == 0, "a deep one that is weak, and a hum");
  const auto both = [&](double under) { return [=](size_t, double t) { return .3 * std::sin(TURN * 40 * t) + .3 * Amplitude(-under) * std::sin(TURN * 18 * t); }; };
  Check(of(STEREO, 3, both(8)).Is(18) && of(STEREO, 3, both(14)).Is(40), "it counts until ten decibels under the loudest");
  Check(of(STEREO, 6, [](size_t, double t) { return .3 * std::min(1.0, t / 5) * std::sin(TURN * 40 * t); }).Is(40), "coming in slowly");
  Check(of(STEREO, 4, [](size_t, double t) { return .5 * std::clamp((2 - t) / .1, 0.0, 1.0) * std::sin(TURN * 60 * t); }).Is(60, 1), "going out in a tenth of a second");
  for (const double length : {.6, 1.0})
  {
    // (over a murmur, as there is in a film: it is what shows there)
    std::mt19937 random(3);
    double murmur = 0;
    const Heard hits = of({AE_CH_FC}, 24, [&](size_t, double t)
                          { murmur += (static_cast<double>(random()) / 2147483648.0 - 1 - murmur) * .01;
                            return .1 * murmur + (std::fmod(t, 3.1) < length ? .5 * std::sin(TURN * 55 * t) : 0.0); });
    Check(hits.least > 50 && hits.least < 56, "a tone that comes and goes, no deeper where it begins and ends: " + hits.Words());
  }
  // What moves the cone, and is no bass.
  Check(of(STEREO, 5, [](size_t, double t) { return t > 2.03 ? .9 : 0.0; }).most == 0, "a step from one level to another");
  Check(of(STEREO, 5, [](size_t, double) { return .5; }).most == 0, "a level that is not zero");
  Check(of(STEREO, 5, [](size_t, double t) { return std::abs(t - 2) < 3e-3 ? 1.0 : 0.0; }).most == 0, "a click");
  Check(of(STEREO, 5, [](size_t, double t) { return (t > 2.03 ? .5 : 0.0) + .1 * std::sin(TURN * 60 * t); }).Is(60), "a step under a tone");
  Check(of(STEREO, 5, tone(5, -6)).most == 0, "under 8 Hz");
  // What there is in a film.
  {
    std::mt19937 random(7);
    std::uniform_real_distribution<double> any(0, TURN);
    std::vector<double> phases(400);
    for (double& phase : phases)
      phase = any(random);
    const auto noise = [&](double from, double to)
    {
      return [=, &phases](size_t, double t)
      {
        double sum = 0;
        size_t i = 0;
        for (double hz = from; hz < to; hz += .37)
          sum += std::sin(TURN * hz * t + phases[i++ % phases.size()]);
        return .02 * sum;
      };
    };
    const Heard rumble = of({AE_CH_FL}, 12, noise(30, 60));
    Check(rumble.least > 27 && rumble.most < 40 && rumble.none <= 36, "a rumble from 30 Hz up: " + rumble.Words());
    Check(of({AE_CH_FL}, 3, noise(300, 400)).most == 0, "a noise with no bass");
  }
  const Heard kick = of(STEREO, 9, [](size_t, double t)
                        { const double y = std::fmod(t, .5); return .7 * std::exp(-y / .12) * std::sin(TURN * (50 * y + 3 * (1 - std::exp(-y / .03)))); });
  Check(kick.least > 47 && kick.most < 55 && kick.none <= 36, "a drum of 50 Hz, two of them each second: " + kick.Words());
  const Heard boom = of(STEREO, 9, [](size_t, double t) { const double y = std::fmod(t, 3); return .7 * std::exp(-y / .4) * std::sin(TURN * 30 * y); });
  Check(boom.least > 28 && boom.most < 33, "an explosion: " + boom.Words());
  {
    Player p(STEREO, 48000);
    hear(p, 3, tone(25, -10));
    p.meter.Discontinuity();
    const Heard after = hear(p, 1, tone(60, -10));
    Check(after.most == 0, "nothing of before a gap stays after it");
    Check(hear(p, 2, tone(60, -10)).Is(60), "and what comes then is heard");
  }
}

void TheTap()
{
  Tap tap;
  Tap::Heard heard;
  std::vector<float> left(480, .25f), right(480, -.5f), mixed(960, .125f);
  const float* planes[] = {left.data(), right.data()};
  const float* one[] = {mixed.data()};
  tap.Format(STEREO, 48000);
  tap.Put<float>(planes, 480, 1, 0);
  Check(!tap.Take(heard), "nothing is kept while nobody wants it");
  tap.Want(true);
  tap.Put<float>(planes, 480, 1, 0);
  tap.Put<float>(one, 480, 1.01, 3);
  Check(tap.Take(heard) && heard.pieces.size() == 2 && heard.samples.size() == 1920 && heard.sampleRate == 48000 &&
            heard.speakers == STEREO,
        "two blocks, in planes or in one");
  Check(heard.samples[0] == .25f && heard.samples[1] == -.5f && heard.samples[960] == .125f && heard.pieces[1].first == 960,
        "each sample in its place");
  Check(!heard.pieces[0].follows && heard.pieces[1].follows && heard.pieces[1].at == 1.01 && heard.loweredDb == 3,
        "with its time, and what the limiter took");
  Check(!tap.Take(heard), "once");
  tap.Put<float>(one, 480, 1.02, 0);
  tap.Discontinuity();
  tap.Put<float>(one, 480, 9, 0);
  Check(tap.Take(heard) && heard.pieces[0].follows && !heard.pieces[1].follows && heard.loweredDb == 0, "a seek is a gap");
  for (int i = 0; i < 60; ++i)
    tap.Put<float>(one, 480, 10 + i / 100.0, 0);
  Check(tap.Take(heard) && heard.samples.size() == 48000, "it holds half a second and no more");
  tap.Put<float>(one, 480, 11, 0);
  Check(tap.Take(heard) && !heard.pieces[0].follows, "and says that something was left out");
  const uint32_t before = heard.format;
  tap.Format(SURROUND, 96000);
  std::vector<float> six(480 * 6);
  const float* wide[] = {six.data()};
  tap.Put<float>(wide, 480, 12, 0);
  Check(tap.Take(heard) && heard.format != before && heard.speakers.size() == 6, "other speakers have another number");
  // (a track as it is in its file: whole numbers, or double)
  tap.Format(STEREO, 48000);
  tap.Take(heard);
  const std::array<int16_t, 4> sixteen{-32768, 16384, 0, 8192};
  const std::array<int32_t, 2> l32{-2147483647 - 1, 1 << 30}, r32{0, 1 << 29};
  const std::array<double, 4> twice{-1, .5, 0, .25};
  const int16_t* a[] = {sixteen.data()};
  const int32_t* b[] = {l32.data(), r32.data()};
  const double* c[] = {twice.data()};
  tap.Put<int16_t>(a, 2, 12.1, 0);
  tap.Put<int32_t>(b, 2, 12.2, 0);
  tap.Put<double>(c, 2, 12.3, 0);
  bool same = tap.Take(heard) && heard.samples.size() == 12;
  for (size_t i = 0; same && i < 12; ++i)
    same = heard.samples[i] == std::array{-1.0f, .5f, 0.0f, .25f}[i % 4];
  // (the second is in planes)
  Check(!same && heard.samples.size() == 12 && heard.samples[4] == -1 && heard.samples[5] == 0 && heard.samples[6] == .5f && heard.samples[7] == .25f &&
            std::equal(heard.samples.begin(), heard.samples.begin() + 4, heard.samples.begin() + 8) && heard.samples[0] == -1 && heard.samples[1] == .5f,
        "whole numbers of 16 and 32 bits, and double, give the same");
  tap.Format({}, 0);
  tap.Put<float>(wide, 480, 13, 0);
  Check(!tap.Take(heard), "an output without decoded sound gives none");

  // The audio thread and the reader at once: nothing out of order, and never a wait.
  tap.Format(STEREO, 48000);
  std::atomic<bool> stop{false};
  double longest = 0;
  std::thread engine([&]
                     {
                       std::vector<float> block(960);
                       const float* p[] = {block.data()};
                       for (int n = 0; n < 40000; ++n)
                       {
                         std::fill(block.begin(), block.end(), static_cast<float>(n));
                         const auto from = std::chrono::steady_clock::now();
                         tap.Put<float>(p, 480, n, 0);
                         longest = std::max(longest, std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
                         if (n % 64 == 0)
                           std::this_thread::yield();
                       }
                       stop = true;
                     });
  bool right_ = true;
  double last = -1;
  size_t got = 0;
  while (!stop)
  {
    if (!tap.Take(heard))
      continue;
    for (const auto& piece : heard.pieces)
    {
      right_ = right_ && piece.at > last && heard.samples[piece.first] == static_cast<float>(piece.at) &&
               heard.samples[piece.first + piece.count - 1] == static_cast<float>(piece.at) &&
               (!piece.follows || piece.at == last + 1);
      last = piece.at;
      ++got;
    }
  }
  engine.join();
  Check(right_ && got > 0, "two threads: each block whole, in order, and every gap told");
  tap.Want(false);
  Check(!tap.Take(heard), "and nothing once nobody wants it");
}
} // namespace

int main()
{
  Loudness();
  Speech();
  ThePeaks();
  TheBass();
  TheTap();
  std::printf("SOUND METER %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
