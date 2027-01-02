// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
/* The objects of an E-AC-3 stream (AEObjectAudio.h), from ETSI TS 103 420 V1.2.1:
 * - against a second reading of the standard, in this file: its pseudocodes 2 to 17 written as they are there, in double
 *   and with the sums in full, over side information that this file writes in every form that the syntax has;
 * - with objects that this file mixes, which have to come back;
 * - with the one real stream there is here (the_great_wall_7.1.eac3 of FATE, given as the first argument): every frame is
 *   read to its last bit, and its objects, which are the channels of a 7.1.4, rebuild the 7.1 that FFmpeg decodes;
 * - and with damage, where nothing may be read out of its place.
 * With a second argument, the time that it takes. */
#include "cores/AudioEngine/Utils/AEObjectAudio.cpp"

#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <string>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

using namespace AE::OBJECTS;

namespace
{
int g_checks = 0, g_failed = 0;
void Need(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok && ++g_failed <= 40)
    std::printf("FAIL: %s\n", what.c_str());
}
std::mt19937 g_random(3);
int Any(int low, int high)
{
  return std::uniform_int_distribution<int>(low, high)(g_random);
}
double Db(double power)
{
  return 10 * std::log10(power + 1e-30);
}

struct Writer
{
  std::vector<uint8_t> d;
  size_t pos = 0;
  void Put(unsigned n, uint32_t value)
  {
    for (; n-- > 0; ++pos)
    {
      if ((pos >> 3) >= d.size())
        d.push_back(0);
      d[pos >> 3] = static_cast<uint8_t>(d[pos >> 3] | (((value >> n) & 1) << (7 - (pos & 7))));
    }
  }
};

// ---- a second reading of the standard

constexpr double PI = std::numbers::pi;
using Bank = std::vector<std::complex<double>>;

// pseudocodes 8 to 12
struct SlowAnalysis
{
  std::vector<double> state = std::vector<double>(640);
  Bank operator()(const float* pcm)
  {
    for (int j = 639; j >= 64; --j)
      state[j] = state[j - 64];
    for (int j = 63; j >= 0; --j)
      state[j] = static_cast<double>(pcm[63 - j]);
    Bank q(64);
    for (int sb = 0; sb < 64; ++sb)
      for (int j = 0; j < 128; ++j)
      {
        double u = 0;
        for (int k = 0; k <= 4; ++k)
          u += state[j + k * 128] * static_cast<double>(TABLES::WINDOW[j + k * 128]);
        q[sb] += u * std::polar(1.0, PI * (sb + 0.5) * (j - 0.5) / 64);
      }
    return q;
  }
};
// the formula of step 2 of 7.3, and pseudocodes 13 and 15 to 17
struct SlowSynthesis
{
  std::vector<double> state = std::vector<double>(1280);
  void operator()(const Bank& q, double* pcm)
  {
    for (int j = 1279; j >= 128; --j)
      state[j] = state[j - 128];
    for (int j = 0; j < 128; ++j)
    {
      state[j] = 0;
      for (int sb = 0; sb < 64; ++sb)
        state[j] += (q[sb] / 64.0 * std::polar(1.0, PI / 64 * (sb + 0.5) * (j - 128 + 0.5))).real();
    }
    std::vector<double> g(640);
    for (int j = 0; j < 5; ++j)
      for (int sb = 0; sb < 64; ++sb)
      {
        g[128 * j + sb] = state[256 * j + sb];
        g[128 * j + 64 + sb] = state[256 * j + 192 + sb];
      }
    for (int ts = 0; ts < 64; ++ts)
    {
      pcm[ts] = 0;
      for (int j = 0; j < 10; ++j)
        pcm[ts] += g[64 * j + ts] * static_cast<double>(TABLES::WINDOW[64 * j + ts]);
    }
  }
};

// table 54, as it is printed: the first subband of each row, and its band for 23, 15, 12, 9, 7, 5, 3 and 1 bands
constexpr int TABLE54[][9] = {
    {0, 0, 0, 0, 0, 0, 0, 0, 0},       {1, 1, 1, 1, 1, 1, 1, 0, 0},       {2, 2, 2, 2, 2, 2, 1, 0, 0},
    {3, 3, 3, 3, 3, 2, 2, 1, 0},       {4, 4, 4, 4, 3, 3, 2, 1, 0},       {5, 5, 5, 4, 4, 3, 2, 1, 0},
    {6, 6, 6, 5, 4, 3, 2, 1, 0},       {7, 7, 7, 5, 5, 3, 2, 1, 0},       {8, 8, 8, 6, 5, 4, 2, 1, 0},
    {9, 9, 9, 6, 6, 4, 3, 1, 0},       {10, 10, 9, 6, 6, 4, 3, 1, 0},     {11, 11, 10, 7, 6, 4, 3, 1, 0},
    {12, 12, 10, 7, 6, 4, 3, 1, 0},    {14, 13, 11, 8, 7, 5, 3, 2, 0},    {16, 14, 11, 8, 7, 5, 3, 2, 0},
    {18, 15, 12, 9, 7, 5, 3, 2, 0},    {20, 16, 12, 9, 7, 5, 3, 2, 0},    {23, 17, 13, 10, 8, 6, 4, 2, 0},
    {26, 18, 13, 10, 8, 6, 4, 2, 0},   {30, 19, 13, 10, 8, 6, 4, 2, 0},   {35, 20, 14, 11, 8, 6, 4, 2, 0},
    {41, 21, 14, 11, 8, 6, 4, 2, 0},   {48, 22, 14, 11, 8, 6, 4, 2, 0}};
constexpr int NUM_BANDS[8] = {1, 3, 5, 7, 9, 12, 15, 23};
int SbToPb(int bandsIdx, int sb)
{
  int row = 0;
  while (row + 1 < static_cast<int>(std::size(TABLE54)) && TABLE54[row + 1][0] <= sb)
    ++row;
  return TABLE54[row][8 - bandsIdx];
}

// what joc_data() says of an object
struct Side
{
  bool present = true;
  int bandsIdx = 6, fine = 1;
  bool sparse = false, steep = false;
  int points = 1;
  int slot[2] = {1, 1};
  int channel[2][23] = {}; // sparse: the channel of each band
  int value[2][7][23] = {}; // the steps of each value from the middle, -48 to 47 or -96 to 95; sparse: in [0]
  double At(int dp, int ch, int sb) const
  {
    const int pb = SbToPb(bandsIdx, sb);
    if (!present || (sparse && channel[dp][pb] != ch))
      return 0;
    return value[dp][sparse ? 0 : ch][pb] * 820 / (4096.0 * (1 + fine));
  }
};
struct Frame
{
  int config = 0, x = 4, y = 0, sequence = 0;
  std::vector<Side> objects;
  int Channels() const { return config == 0 ? 5 : 7; }
};

// the codes of a tree, its branches followed from the root
std::map<int, std::vector<int>> Codes(const TABLES::Branches* tree)
{
  std::map<int, std::vector<int>> codes;
  std::vector<int> way;
  const std::function<void(int)> walk = [&](int node)
  {
    for (int bit = 0; bit < 2; ++bit)
    {
      way.push_back(bit);
      if (tree[node][bit] > 0)
        walk(tree[node][bit]);
      else
        codes[-tree[node][bit] - 1] = way;
      way.pop_back();
    }
  };
  walk(0);
  return codes;
}
void PutCode(Writer& w, const TABLES::Branches* tree, int value)
{
  static std::map<const void*, std::map<int, std::vector<int>>> all;
  auto& codes = all[tree];
  if (codes.empty())
    codes = Codes(tree);
  for (const int bit : codes.at(value))
    w.Put(1, static_cast<uint32_t>(bit));
}

// joc() (6.2)
std::vector<uint8_t> Write(const Frame& f, size_t* bits = nullptr)
{
  Writer w;
  w.Put(3, static_cast<uint32_t>(f.config));
  w.Put(6, static_cast<uint32_t>(f.objects.size()) - 1);
  w.Put(3, 0);
  w.Put(3, static_cast<uint32_t>(f.x));
  w.Put(5, static_cast<uint32_t>(f.y));
  w.Put(10, static_cast<uint32_t>(f.sequence));
  for (const Side& o : f.objects)
  {
    w.Put(1, o.present);
    if (!o.present)
      continue;
    w.Put(3, static_cast<uint32_t>(o.bandsIdx));
    w.Put(1, o.sparse);
    w.Put(1, static_cast<uint32_t>(o.fine));
    w.Put(1, o.steep);
    w.Put(1, static_cast<uint32_t>(o.points) - 1);
    for (int dp = 0; o.steep && dp < o.points; ++dp)
      w.Put(5, static_cast<uint32_t>(o.slot[dp]) - 1);
  }
  const int channels = f.Channels();
  for (const Side& o : f.objects)
  {
    if (!o.present)
      continue;
    const int steps = o.fine ? 192 : 96, bands = NUM_BANDS[o.bandsIdx];
    const auto put = [&](const TABLES::Branches* tree, const int* values)
    {
      for (int pb = 0, before = 0; pb < bands; before = values[pb++])
        PutCode(w, tree, (values[pb] - before + steps) % steps);
    };
    for (int dp = 0; dp < o.points; ++dp)
    {
      if (o.sparse)
      {
        w.Put(3, static_cast<uint32_t>(o.channel[dp][0]));
        for (int pb = 1; pb < bands; ++pb)
          PutCode(w, channels == 5 ? TABLES::CHANNEL_5 : TABLES::CHANNEL_7,
                  (o.channel[dp][pb] - o.channel[dp][pb - 1] + channels) % channels);
        put(o.fine ? TABLES::FINE_SPARSE : TABLES::COARSE_SPARSE, o.value[dp][0]);
      }
      else
        for (int ch = 0; ch < channels; ++ch)
          put(o.fine ? TABLES::FINE : TABLES::COARSE, o.value[dp][ch]);
    }
  }
  if (bits)
    *bits = w.pos;
  return w.d;
}

Frame AnyFrame(int config, int objects, int sequence)
{
  Frame f{.config = config, .x = Any(0, 7), .y = Any(0, 31), .sequence = sequence, .objects = {}};
  for (int i = 0; i < objects; ++i)
  {
    Side o;
    o.present = Any(0, 9) > 0;
    o.bandsIdx = Any(0, 7);
    o.fine = Any(0, 1);
    o.sparse = Any(0, 1);
    o.steep = Any(0, 1);
    o.points = Any(1, 2);
    for (int dp = 0; dp < 2; ++dp)
    {
      o.slot[dp] = Any(1, 32);
      for (int pb = 0; pb < 23; ++pb)
      {
        o.channel[dp][pb] = Any(0, f.Channels() - 1);
        for (int ch = 0; ch < 7; ++ch)
          o.value[dp][ch][pb] = Any(0, 2) ? 0 : Any(o.fine ? -96 : -48, o.fine ? 95 : 47);
      }
    }
    f.objects.push_back(o);
  }
  return f;
}

// ---- the filter banks

void Banks()
{
  std::normal_distribution<float> noise(0, 0.1f);
  const int slots = 300;
  std::vector<float> in(slots * 64), out(slots * 64);
  for (float& v : in)
    v = noise(g_random);
  CFilterBank a, s;
  SlowAnalysis slowA;
  SlowSynthesis slowS;
  double analysis = 0, synthesis = 0;
  for (int t = 0; t < slots; ++t)
  {
    CFilterBank::Slot slot;
    a.Analyze(&in[t * 64], slot);
    s.Synthesize(slot, &out[t * 64]);
    if (t >= 40)
      continue;
    const Bank q = slowA(&in[t * 64]);
    Bank same(64);
    for (int k = 0; k < 64; ++k)
    {
      same[k] = {slot.re[k], slot.im[k]};
      analysis = std::max(analysis, std::abs(q[k] - same[k]));
    }
    double pcm[64];
    slowS(same, pcm);
    for (int j = 0; j < 64; ++j)
      synthesis = std::max(synthesis, std::abs(pcm[j] - static_cast<double>(out[t * 64 + j])));
  }
  Need(analysis < 3e-6, "analysis as pseudocode 12: off by " + std::to_string(analysis * 1e6) + "e-6");
  Need(synthesis < 3e-7, "synthesis as clause 7.3: off by " + std::to_string(synthesis * 1e6) + "e-6");
  double error = 0, power = 0;
  for (size_t i = 0; i + DELAY < in.size(); ++i)
  {
    error += std::pow(static_cast<double>(out[i + DELAY] - in[i]), 2);
    power += std::pow(static_cast<double>(in[i]), 2);
  }
  Need(Db(error / power) < -77, "what goes in comes out 577 samples later: " + std::to_string(Db(error / power)) + " dB");
}

// ---- the side information

bool SameMatrices(const Sides& read, const Frame& f)
{
  if (read.objects.size() != f.objects.size() || read.channels != f.Channels() || read.overhead != (f.config == 2) ||
      read.sequence != f.sequence)
    return false;
  for (size_t i = 0; i < f.objects.size(); ++i)
  {
    const Side& o = f.objects[i];
    const Sides::Object& r = read.objects[i];
    if (r.present != o.present)
      return false;
    if (!o.present)
      continue;
    if (r.steep != o.steep || r.points != o.points)
      return false;
    for (int dp = 0; dp < o.points; ++dp)
    {
      if (o.steep && r.slot[dp] != o.slot[dp])
        return false;
      for (int ch = 0; ch < f.Channels(); ++ch)
        for (int sb = 0; sb < 64; ++sb)
          if (std::abs(static_cast<double>(r.matrix[dp][ch][sb]) - o.At(dp, ch, sb)) > 1e-5)
            return false;
    }
  }
  return true;
}

void SideInformation()
{
  for (const auto& [tree, count, name] :
       {std::tuple{TABLES::COARSE, 96, "coarse"}, {TABLES::FINE, 192, "fine"}, {TABLES::COARSE_SPARSE, 96, "coarse sparse"},
        {TABLES::FINE_SPARSE, 192, "fine sparse"}, {TABLES::CHANNEL_5, 5, "channel of 5"}, {TABLES::CHANNEL_7, 7, "channel of 7"}})
  {
    // every value has a code, and the codes fill all that there is: nothing else can be read
    const auto codes = Codes(tree);
    double room = 0;
    for (const auto& [value, code] : codes)
      room += std::pow(0.5, code.size());
    Need(static_cast<int>(codes.size()) == count && codes.begin()->first == 0 && codes.rbegin()->first == count - 1 &&
             room == 1.0,
         std::string("the code of ") + name);
  }
  int wrong = 0, refused = 0, longer = 0, shorter = 0;
  const int frames = 600;
  for (int n = 0; n < frames; ++n)
  {
    const Frame f = AnyFrame(n % 3, 1 + n % MAX_OBJECTS, n);
    size_t bits;
    std::vector<uint8_t> d = Write(f, &bits);
    const std::optional<Sides> read = ReadSides(d.data(), 0, d.size() * 8);
    refused += !read;
    wrong += read && (!SameMatrices(*read, f) ||
                      std::abs(static_cast<double>(read->gain) - (1 + f.y / 32.0 * std::pow(2.0, f.x - 4))) > 1e-6);
    shorter += bits > 8 && !ReadSides(d.data(), 0, bits - 1);
    d.push_back(0);
    longer += !ReadSides(d.data(), 0, d.size() * 8);
  }
  Need(refused == 0, "side information refused: " + std::to_string(refused));
  Need(wrong == 0, "side information read otherwise: " + std::to_string(wrong));
  Need(shorter == frames, "one that ends before its end is refused");
  Need(longer == frames, "one with a byte more is refused");
  for (const int config : {3, 4, 5, 6, 7})
  {
    Frame f = AnyFrame(0, 3, 1);
    f.config = config;
    const std::vector<uint8_t> d = Write(f);
    Need(!ReadSides(d.data(), 0, d.size() * 8), "a mix of kind " + std::to_string(config) + " is refused");
  }
  const std::vector<uint8_t> d = Write(AnyFrame(0, 17, 1));
  Need(!ReadSides(d.data(), 0, d.size() * 8), "17 objects are refused");
  Frame f;
  f.objects.push_back({.bandsIdx = 0, .sparse = true, .channel = {{5}}});
  const std::vector<uint8_t> sixth = Write(f);
  Need(!ReadSides(sixth.data(), 0, sixth.size() * 8), "the sixth channel of a mix of five is refused");
}

// ---- the objects: pseudocodes 6 and 7

void Objects()
{
  double worst = 0;
  for (int config = 0; config < 3; ++config)
  {
    const int objects = 4, frames = 9;
    std::normal_distribution<float> noise(0, 0.05f);
    CDecoder decoder;
    std::vector<SlowAnalysis> in(7);
    std::vector<SlowSynthesis> out(objects);
    std::vector<std::vector<std::vector<double>>> prev(objects, std::vector(7, std::vector<double>(64)));
    for (int n = 0; n < frames; ++n)
    {
      // (the seventh comes after one that is missing, and the last before is of no use)
      Frame f = AnyFrame(config, objects, n < 6 ? n : n + 1);
      f.x = Any(0, 4);
      if (n == 6)
        prev.assign(objects, std::vector(7, std::vector<double>(64)));
      const std::vector<uint8_t> d = Write(f);
      const std::optional<Sides> sides = ReadSides(d.data(), 0, d.size() * 8);
      if (!sides)
      {
        Need(false, "side information of the objects");
        return;
      }
      std::vector<std::vector<float>> mix(7, std::vector<float>(FRAME)), got(objects, std::vector<float>(FRAME));
      std::vector<const float*> mixes;
      std::vector<float*> gots;
      for (auto& channel : mix)
      {
        for (float& v : channel)
          v = noise(g_random);
        mixes.push_back(channel.data());
      }
      for (auto& object : got)
        gots.push_back(object.data());
      decoder.Decode(*sides, mixes.data(), gots.data());

      std::vector<std::vector<Bank>> x(7);
      for (int ch = 0; ch < f.Channels(); ++ch)
        for (int ts = 0; ts < 24; ++ts)
          x[ch].push_back(in[ch](&mix[ch][ts * 64]));
      for (int obj = 0; obj < objects; ++obj)
      {
        Side o = f.objects[obj];
        if (!o.present)
        {
          o.points = 1;
          o.steep = false;
        }
        for (int ts = 0; ts < 24; ++ts)
        {
          Bank z(64);
          for (int ch = 0; ch < f.Channels(); ++ch)
            for (int sb = 0; sb < 64; ++sb)
            {
              const double p = prev[obj][ch][sb], d0 = o.At(0, ch, sb), d1 = o.At(1, ch, sb);
              double value;
              if (!o.steep && o.points == 1)
                value = p + (ts + 1) * (d0 - p) / 24;
              else if (!o.steep)
                value = ts < 12 ? p + (ts + 1) * (d0 - p) / 12 : d0 + (ts - 12 + 1) * (d1 - d0) / 12;
              else if (ts < o.slot[0])
                value = p;
              else if (o.points == 1 || ts < o.slot[1])
                value = d0;
              else
                value = d1;
              z[sb] += x[ch][ts][sb] * value * (1 + f.y / 32.0 * std::pow(2.0, f.x - 4));
            }
          double pcm[64];
          out[obj](z, pcm);
          for (int j = 0; j < 64; ++j)
            worst = std::max(worst, std::abs(pcm[j] - static_cast<double>(got[obj][ts * 64 + j])));
        }
        for (int ch = 0; ch < 7; ++ch)
          for (int sb = 0; sb < 64; ++sb)
            prev[obj][ch][sb] = o.At(o.points - 1, ch, sb);
      }
    }
  }
  Need(worst < 2e-5, "the objects as pseudocodes 2 to 17 give them: off by " + std::to_string(worst * 1e6) + "e-6");
}

// Four objects that share the five channels of a mix, each one in frequencies of its own: what each is made of, from how they
// were mixed, and they come back alone
void MixedAndBack()
{
  struct Source
  {
    double hz;
    double into[5]; // L R C Ls Rs
  };
  const Source sources[4] = {{300, {0.7, 0, 0.7, 0, 0}}, {1300, {0.7, 0.7, 0, 0, 0}}, {4300, {0.5, 0, 0, 0.9, 0}}, {12300, {0, 0, 0.3, 0, 0.9}}};
  CDecoder decoder;
  std::vector<double> error(4), power(4);
  const int frames = 40;
  const auto sample = [&](int i, int n) { return 0.2 * std::sin(2 * PI * sources[i].hz * n / 48000 + i); };
  for (int n = 0; n < frames; ++n)
  {
    Frame f{.sequence = n, .objects = {}};
    for (int i = 0; i < 4; ++i)
    {
      Side o;
      o.bandsIdx = 7;
      double sum = 0;
      for (const double v : sources[i].into)
        sum += v * v;
      const int pb = SbToPb(7, static_cast<int>(sources[i].hz / 375));
      for (int ch = 0; ch < 5; ++ch)
        for (int k = std::max(0, pb - 1); k <= std::min(22, pb + 1); ++k)
          o.value[0][ch][k] = static_cast<int>(std::lround(sources[i].into[ch] / sum * 8192 / 820));
      f.objects.push_back(o);
    }
    std::vector<std::vector<float>> mix(5, std::vector<float>(FRAME)), got(4, std::vector<float>(FRAME));
    std::vector<const float*> mixes;
    std::vector<float*> gots;
    for (int ch = 0; ch < 5; ++ch)
    {
      for (int j = 0; j < FRAME; ++j)
        for (int i = 0; i < 4; ++i)
          mix[ch][j] += static_cast<float>(sample(i, n * FRAME + j) * sources[i].into[ch]);
      mixes.push_back(mix[ch].data());
    }
    for (auto& object : got)
      gots.push_back(object.data());
    const std::vector<uint8_t> d = Write(f);
    const std::optional<Sides> sides = ReadSides(d.data(), 0, d.size() * 8);
    if (!sides)
      break;
    decoder.Decode(*sides, mixes.data(), gots.data());
    for (int i = 0; n > 2 && i < 4; ++i)
      for (int j = 0; j < FRAME; ++j)
      {
        // (each value is a step of 0.1 or less away from the one it should have)
        double gain = 0;
        for (int ch = 0; ch < 5; ++ch)
          gain += f.objects[i].At(0, ch, static_cast<int>(sources[i].hz / 375)) * sources[i].into[ch];
        const double want = sample(i, n * FRAME + j - DELAY) * gain;
        error[i] += std::pow(static_cast<double>(got[i][j]) - want, 2);
        power[i] += want * want;
      }
  }
  for (int i = 0; i < 4; ++i)
    Need(power[i] > 0 && Db(error[i] / power[i]) < -60,
         "object " + std::to_string(i) + " comes back alone: " + std::to_string(Db(error[i] / power[i])) + " dB");
}

// ---- the metadata (5.5): written in every form, and what an object is after each update worked out here

struct Object
{
  int x = 31, y = 31, z = 0, size[3] = {}, zones = 0;
  bool overhead = true, snap = false;
  double db = -1000;
  int fine[3] = {}; // fifths of a step
};

struct Written5
{
  std::vector<uint8_t> d;
  size_t bits = 0;
  std::vector<int> start, ramp;
  std::vector<std::vector<Object>> objects; // [update][object], the LFE the first where there is one
};

Written5 WriteMetadata(int count, bool lfe, bool content, bool alternate, int updates, bool extended, bool others)
{
  Written5 m;
  Writer w;
  const int total = count + (lfe ? 1 : 0);
  w.Put(2, 0);
  w.Put(5, static_cast<uint32_t>(total) - 1);
  w.Put(1, !content);
  if (!content)
    w.Put(1, lfe);
  else
  {
    w.Put(4, lfe ? 5 : 4); // the objects with a place, and a bed
    if (lfe)
      w.Put(3, 1); // not spread, one, of an LFE
    w.Put(5, static_cast<uint32_t>(count) - 1);
  }
  w.Put(1, alternate);
  w.Put(4, 1u + (extended ? 1 : 0) + (others ? 2 : 0));
  const auto element = [&](uint32_t id, const std::function<void(Writer&)>& write)
  {
    Writer e;
    if (alternate)
      e.Put(4, 0);
    e.Put(1, 0);
    write(e);
    e.Put((8 - e.pos % 8) % 8, 0);
    w.Put(4, id);
    uint32_t size = static_cast<uint32_t>(e.d.size()) - 1;
    // variable_bits_max(4, 4)
    int groups = 1;
    uint32_t low = 0, room = 16;
    while (size - low >= room)
    {
      low += room;
      room *= 16;
      ++groups;
    }
    for (int g = groups - 1; g >= 0; --g)
    {
      w.Put(4, ((size - low) >> (4 * g)) & 15);
      w.Put(1, g > 0);
    }
    for (const uint8_t byte : e.d)
      w.Put(8, byte);
  };
  if (others)
    element(2, [](Writer& e) { e.Put(8, 0x40); }); // a trim
  m.objects.assign(updates, std::vector<Object>(total));
  std::vector<std::vector<bool>> active(updates, std::vector<bool>(total));
  element(1, [&](Writer& e) {
    int offset = 0;
    const int kind = Any(0, 2);
    e.Put(2, static_cast<uint32_t>(kind));
    if (kind == 1)
    {
      const int i = Any(0, 3);
      e.Put(2, static_cast<uint32_t>(i));
      offset = std::array{8, 16, 18, 24}[i];
    }
    else if (kind == 2)
      e.Put(5, static_cast<uint32_t>(offset = Any(0, 31)));
    e.Put(3, static_cast<uint32_t>(updates) - 1);
    for (int u = 0; u < updates; ++u)
    {
      const int at = Any(0, 47), code = Any(0, 3);
      e.Put(6, static_cast<uint32_t>(at));
      e.Put(2, static_cast<uint32_t>(code));
      int ramp = std::array{0, 512, 1536, 0}[code];
      if (code == 3)
      {
        const bool listed = Any(0, 1);
        e.Put(1, listed);
        if (listed)
        {
          const int i = Any(0, 15);
          e.Put(4, static_cast<uint32_t>(i));
          ramp = std::array{32, 64, 128, 256, 320, 480, 1000, 1001, 1024, 1600, 1601, 1602, 1920, 2000, 2002, 2048}[i];
        }
        else
          e.Put(11, static_cast<uint32_t>(ramp = Any(0, 2047)));
      }
      m.start.push_back(offset + 32 * at);
      m.ramp.push_back(ramp);
    }
    const bool reserved = Any(0, 1);
    e.Put(1, !reserved);
    if (reserved)
      e.Put(5, 21);
    for (int j = 0; j < total; ++j)
      for (int u = 0; u < updates; ++u)
      {
        Object& o = m.objects[u][j];
        if (u > 0)
          o = m.objects[u - 1][j];
        const bool on = Any(0, 7) > 0, isLfe = lfe && j == 0;
        active[u][j] = on;
        e.Put(1, !on);
        int status = !on ? 0 : u == 0 ? 1 : Any(0, 3);
        if (on && u > 0)
          e.Put(2, static_cast<uint32_t>(status));
        if (status == 0)
          o.db = -1000;
        if (status & 1)
        {
          const int given = status == 1 ? 3 : Any(0, 3);
          if (status == 3)
            e.Put(2, static_cast<uint32_t>(given));
          if (given & 2)
          {
            const int gain = Any(0, 3);
            e.Put(2, static_cast<uint32_t>(gain));
            o.db = gain == 0 ? 0 : gain == 1 ? -1000 : j > 0 ? m.objects[u][j - 1].db : 0;
            if (gain == 2)
            {
              const int code = Any(0, 63);
              e.Put(6, static_cast<uint32_t>(code));
              o.db = code <= 14 ? 15 - code : 14 - code;
            }
          }
          if (given & 1)
          {
            const bool usual = Any(0, 1);
            e.Put(1, usual);
            if (!usual)
              e.Put(5, 9);
          }
        }
        status = !on || isLfe ? 0 : u == 0 ? 1 : Any(0, 3);
        if (on && !isLfe && u > 0)
          e.Put(2, static_cast<uint32_t>(status));
        if (status == 0)
        {
          const double db = o.db;
          o = Object{};
          o.db = db;
        }
        if (status & 1)
        {
          const int given = status == 1 ? 15 : Any(0, 15);
          if (status == 3)
            e.Put(4, static_cast<uint32_t>(given));
          if (given & 8)
          {
            const bool differs = u > 0 && Any(0, 1);
            if (u > 0)
              e.Put(1, differs);
            if (differs)
            {
              const int dx = Any(-4, 3), dy = Any(-4, 3), dz = Any(-4, 3);
              e.Put(3, static_cast<uint32_t>(dx) & 7);
              e.Put(3, static_cast<uint32_t>(dy) & 7);
              e.Put(3, static_cast<uint32_t>(dz) & 7);
              o.x = std::clamp(o.x + dx, 0, 62);
              o.y = std::clamp(o.y + dy, 0, 62);
              o.z = std::clamp(o.z + dz, -15, 15);
            }
            else
            {
              const bool above = Any(0, 3) > 0;
              o.x = Any(0, 62);
              o.y = Any(0, 62);
              o.z = Any(0, 15) * (above ? 1 : -1);
              e.Put(6, static_cast<uint32_t>(o.x));
              e.Put(6, static_cast<uint32_t>(o.y));
              e.Put(1, above);
              e.Put(4, static_cast<uint32_t>(std::abs(o.z)));
            }
            const int far = Any(0, 2);
            e.Put(1, far > 0);
            if (far > 0)
              e.Put(1, far == 1);
            if (far == 2)
              e.Put(4, 7);
          }
          if (given & 4)
          {
            o.zones = Any(0, 5);
            o.overhead = Any(0, 1);
            e.Put(3, static_cast<uint32_t>(o.zones));
            e.Put(1, o.overhead);
          }
          if (given & 2)
          {
            const int kind2 = Any(0, 2);
            e.Put(2, static_cast<uint32_t>(kind2));
            const int all = Any(0, 31);
            for (int& size : o.size)
              size = kind2 == 0 ? 0 : kind2 == 1 ? all : Any(0, 31);
            for (int i = 0; i < (kind2 == 2 ? 3 : kind2); ++i)
              e.Put(5, static_cast<uint32_t>(o.size[i]));
          }
          if (given & 1)
          {
            const bool screen = Any(0, 1);
            e.Put(1, screen);
            if (screen)
              e.Put(5, 13);
          }
          o.snap = Any(0, 1);
          e.Put(1, o.snap);
        }
        const int more = Any(0, 5) ? 0 : Any(1, 16);
        e.Put(1, more > 0);
        if (more)
        {
          e.Put(4, static_cast<uint32_t>(more) - 1);
          for (int i = 0; i < more; ++i)
            e.Put(8, 0x5A);
        }
      }
  });
  if (extended)
    element(5, [&](Writer& e) {
      const bool spread = Any(0, 1);
      e.Put(1, spread);
      for (int j = lfe ? 1 : 0; spread && j < total; ++j)
        for (int u = 0; u < updates; ++u)
        {
          if (!active[u][j])
            continue;
          const int mode = Any(-1, 2);
          e.Put(1, mode >= 0);
          if (mode < 0)
            continue;
          e.Put(2, static_cast<uint32_t>(mode));
          e.Put(mode == 0 ? 2 : mode == 1 ? 0 : 6, 1);
        }
      const bool precise = Any(0, 3) > 0;
      e.Put(1, precise);
      for (int j = lfe ? 1 : 0; precise && j < total; ++j)
        for (int u = 0; u < updates; ++u)
        {
          if (!active[u][j])
            continue;
          const int given = Any(0, 7);
          const bool any = given > 0 || Any(0, 1);
          e.Put(1, any);
          if (!any)
            continue;
          e.Put(3, static_cast<uint32_t>(given));
          for (int axis = 0; axis < 3; ++axis)
            if (given & (4 >> axis))
            {
              const int i = Any(0, 3);
              e.Put(2, static_cast<uint32_t>(i));
              m.objects[u][j].fine[axis] = std::array{1, 2, -1, -2}[i];
            }
        }
    });
  if (others)
    element(9, [](Writer& e) { // one that nobody knows, of more than 16 bytes
      for (int i = 0; i < 40; ++i)
        e.Put(8, static_cast<uint32_t>(i));
    });
  m.bits = w.pos;
  m.d = w.d;
  return m;
}

void ObjectMetadata()
{
  int refused = 0, wrong = 0, cut = 0;
  const int payloads = 800;
  for (int n = 0; n < payloads; ++n)
  {
    const bool lfe = n & 1;
    const int count = 1 + n % (lfe ? 15 : 16);
    const Written5 m = WriteMetadata(count, lfe, n & 2, n & 4, 1 + (n / 8) % 8, n & 64, n & 128);
    const std::optional<Metadata> read = ReadMetadata(m.d.data(), 0, m.d.size() * 8);
    cut += !ReadMetadata(m.d.data(), 0, m.bits - 9);
    if (!read)
    {
      ++refused;
      continue;
    }
    bool same = read->count == count && read->lfe == lfe && read->updates.size() == m.start.size();
    for (size_t u = 0; same && u < m.start.size(); ++u)
    {
      const Update& update = read->updates[u];
      same = update.start == m.start[u] && update.ramp == m.ramp[u];
      const auto gain = [](const Object& o) { return o.db < -900 ? 0.0 : std::pow(10.0, o.db / 20); };
      const auto near = [](float a, double b) { return std::abs(static_cast<double>(a) - b) < 1e-5; };
      if (lfe)
        same = same && near(update.lfe, gain(m.objects[u][0]));
      for (int j = 0; same && j < count; ++j)
      {
        const Object& o = m.objects[u][j + (lfe ? 1 : 0)];
        const Place& p = update.places[j];
        same = near(p.x, std::clamp(o.x / 62.0 + o.fine[0] / 310.0, 0.0, 1.0)) &&
               near(p.y, std::clamp(o.y / 62.0 + o.fine[1] / 310.0, 0.0, 1.0)) &&
               near(p.z, std::clamp(o.z / 15.0 + o.fine[2] / 75.0, -1.0, 1.0)) && near(p.width, o.size[0] / 31.0) &&
               near(p.depth, o.size[1] / 31.0) && near(p.height, o.size[2] / 31.0) && near(p.gain, gain(o)) &&
               p.zones == o.zones && p.overhead == o.overhead && p.snap == o.snap;
      }
    }
    wrong += !same;
  }
  Need(refused == 0, "metadata refused: " + std::to_string(refused));
  Need(wrong == 0, "metadata read otherwise: " + std::to_string(wrong));
  Need(cut == payloads, "metadata that ends before its end is refused: " + std::to_string(cut));
  const auto refuses = [](const std::function<void(Writer&)>& write)
  {
    Writer w;
    write(w);
    w.d.resize(60); // (zeros after it)
    return !ReadMetadata(w.d.data(), 0, w.d.size() * 8);
  };
  Need(refuses([](Writer& w) { w.Put(2, 1); }), "metadata of another version is refused");
  Need(refuses([](Writer& w) { w.Put(8, 9 << 0); w.Put(4, 5); w.Put(4, 2); }), "a bed of more than an LFE is refused");
  Need(refuses([](Writer& w) { w.Put(8, 5 << 1); w.Put(4, 2); }), "an intermediate spatial format is refused");
}

// ---- the containers (ETSI TS 102 366, H.2.1), anywhere in a syncframe, with all that they may say of a payload

void Containers()
{
  struct Payload
  {
    uint32_t id;
    int form; // 0, as the real stream has them; 1, as TS 103 420 table 56 says; 2, to be discarded; 3, for another moment
    size_t size;
  };
  const auto write = [](const std::vector<Payload>& payloads, int version, int key, int protection, size_t* at)
  {
    Writer w;
    for (int i = Any(0, 300); i > 0; --i)
      w.Put(1, Any(0, 9) == 0);
    Writer c;
    c.Put(2, static_cast<uint32_t>(version));
    c.Put(3, static_cast<uint32_t>(key));
    if (key == 7)
      c.Put(8, 0b10110010); // variable_bits(3), two groups
    for (const Payload& p : payloads)
    {
      c.Put(5, p.id);
      c.Put(1, p.form == 3);
      if (p.form == 3)
        c.Put(12, 64 << 1);
      c.Put(1, 0);
      c.Put(1, p.form != 2);
      if (p.form != 2)
        c.Put(3, 1 << 1);
      c.Put(1, p.form == 1);
      if (p.form == 1)
        c.Put(8, 0xC3);
      c.Put(1, p.form == 2);
      if (p.form < 2)
        c.Put(3, 4);
      if (p.form != 2)
        c.Put(7, 0);
      if (p.size < 256)
        c.Put(9, static_cast<uint32_t>(p.size) << 1);
      else
      {
        c.Put(9, (static_cast<uint32_t>(p.size - 256) >> 8 << 1) | 1);
        c.Put(9, (static_cast<uint32_t>(p.size - 256) & 255) << 1);
      }
      at[p.id == 11 ? 0 : p.id == 14 ? 1 : 2] = c.pos;
      for (size_t i = 0; i < p.size; ++i)
        c.Put(8, static_cast<uint32_t>(Any(0, 255)));
    }
    c.Put(5, 0);
    c.Put(2, static_cast<uint32_t>(protection));
    c.Put(2, 1);
    for (int i = std::array{0, 8, 32, 128}[protection] + 8; i > 0; --i)
      c.Put(1, 1);
    w.Put(16, 0x5838);
    w.Put(16, static_cast<uint32_t>(c.d.size()));
    for (int i = 0; i < 2; ++i)
      at[i] += w.pos;
    for (const uint8_t byte : c.d)
      w.Put(8, byte);
    w.Put(24, 0);
    return w.d;
  };
  int found = 0;
  const int tries = 200;
  for (int n = 0; n < tries; ++n)
  {
    size_t at[3] = {};
    const size_t first = static_cast<size_t>(Any(1, 400)), second = static_cast<size_t>(Any(1, 400));
    std::vector<Payload> payloads = {{11, n % 3, first}, {14, (n / 3) % 3, second}};
    if (n & 16)
      std::swap(payloads[0], payloads[1]);
    if (n & 32)
      payloads.insert(payloads.begin() + Any(0, 2), {7, Any(0, 3), 9});
    const std::vector<uint8_t> d = write(payloads, 0, n & 8 ? 7 : 0, 1 + n % 3, at);
    const auto p = FindPayloads(d.data(), d.size());
    found += p && p->metadata == at[0] && p->metadataEnd == at[0] + first * 8 && p->sides == at[1] &&
             p->sidesEnd == at[1] + second * 8;
  }
  Need(found == tries, "the payloads of a container: " + std::to_string(found));
  size_t at[3] = {};
  const auto refused = [&](const std::vector<Payload>& payloads, int version, int protection)
  {
    const std::vector<uint8_t> d = write(payloads, version, 0, protection, at);
    return !FindPayloads(d.data(), d.size());
  };
  Need(refused({{11, 0, 9}}, 0, 1) && refused({{14, 0, 9}}, 0, 1), "one payload without the other is nothing");
  Need(refused({{11, 0, 9}, {14, 3, 9}}, 0, 1), "nor is one for another moment");
  Need(refused({{11, 0, 9}, {14, 0, 9}}, 1, 1), "nor a container of another version");
  Need(refused({{11, 0, 9}, {14, 0, 9}}, 0, 0), "nor one without what protects it");
}

// ---- the speakers

void Speakers()
{
  const auto at = [](float x, float y, float z) { return Place{.x = x, .y = y, .z = z, .gain = 1}; };
  for (int s = 0; s < SPEAKERS; ++s)
  {
    if (s == LFE)
      continue;
    const auto g = Pan(at(SPEAKER[s].x, SPEAKER[s].y, SPEAKER[s].z));
    double rest = 0;
    for (int i = 0; i < SPEAKERS; ++i)
      rest += i == s ? 0 : static_cast<double>(g[i] * g[i]);
    Need(g[s] > 0.9999f && rest < 1e-6, "an object where speaker " + std::to_string(s) + " is, is in it alone");
  }
  const auto power = [](const std::array<float, SPEAKERS>& g)
  {
    double sum = 0;
    for (const float v : g)
      sum += static_cast<double>(v) * static_cast<double>(v);
    return sum;
  };
  const auto any = [] { return static_cast<float>(Any(0, 1000)) / 1000; };
  double worst = 0, jump = 0;
  int outside = 0;
  for (int n = 0; n < 4000; ++n)
  {
    Place p = at(any(), any(), any());
    const auto before = Pan(p);
    Place q = p;
    q.x = std::min(1.0f, q.x + 0.001f);
    q.y = std::min(1.0f, q.y + 0.001f);
    q.z = std::min(1.0f, q.z + 0.001f);
    const auto after = Pan(q);
    for (int s = 0; s < SPEAKERS; ++s)
      jump = std::max(jump, std::abs(static_cast<double>(before[s] - after[s])));
    worst = std::max(worst, std::abs(power(before) - 1));
    p.width = any();
    p.depth = any();
    p.height = any();
    p.zones = static_cast<uint8_t>(Any(0, 5));
    p.overhead = Any(0, 1);
    p.snap = Any(0, 3) == 0;
    const auto g = Pan(p);
    worst = std::max(worst, std::abs(power(g) - 1));
    for (int s = 0; s < SPEAKERS; ++s)
      outside += g[s] > 0 && !Allowed(s, p);
    if (p.snap)
      outside += std::count_if(g.begin(), g.end(), [](float v) { return v > 0; }) != 1;
  }
  Need(worst < 1e-5, "an object is as loud wherever it is: off by " + std::to_string(worst));
  Need(jump < 0.02, "it moves without jumps: " + std::to_string(jump));
  Need(outside == 0, "and it is in no speaker that its metadata leaves out: " + std::to_string(outside));
  const auto high = Pan(at(0.5f, 0.5f, 1)), low = Pan(at(0.5f, 0.5f, 0));
  Need(std::abs(high[TSL] - high[TSR]) < 1e-6f && high[TSL] > 0.7f && low[LS] > 0.7f && low[TSL] == 0,
       "above is above, and beside is beside");
  Place large = at(0.5f, 0, 0);
  large.width = large.depth = large.height = 1;
  const auto g = Pan(large);
  Need(std::abs(g[L] - g[R]) < 1e-5f && g[L] > 0 && g[C] > 0 && g[LS] > 0 && g[TFL] > 0 && g[LB] == 0,
       "a large one is around the place it is in");
  Place quiet = at(0, 0, 0);
  quiet.gain = 0.25f;
  Need(std::abs(Pan(quiet)[L] - 0.25f) < 1e-6f, "its gain");
}

struct Sheet
{
  std::vector<std::vector<float>> rows;
  std::vector<float*> out;
  std::vector<const float*> in;
  explicit Sheet(int n, float value = 0) : rows(n, std::vector<float>(FRAME, value))
  {
    for (auto& row : rows)
    {
      out.push_back(row.data());
      in.push_back(row.data());
    }
  }
};

void Moves()
{
  // an object that is always 1, in the left speaker and then in the right one; and the LFE, a count of its samples
  Metadata m;
  m.count = 1;
  m.lfe = true;
  Sheet object(1, 1.0f), lfe(1), speakers(SPEAKERS);
  CRenderer renderer;
  std::vector<float> left, right, low;
  const auto frame = [&](int n, std::vector<Update> updates)
  {
    m.updates = std::move(updates);
    for (int i = 0; i < FRAME; ++i)
      lfe.rows[0][i] = static_cast<float>(n * FRAME + i);
    renderer.Render(m, object.in.data(), lfe.in[0], speakers.out.data());
    left.insert(left.end(), speakers.rows[L].begin(), speakers.rows[L].end());
    right.insert(right.end(), speakers.rows[R].begin(), speakers.rows[R].end());
    low.insert(low.end(), speakers.rows[LFE].begin(), speakers.rows[LFE].end());
  };
  const auto update = [](int start, int ramp, float x)
  {
    Update u{.start = start, .ramp = ramp, .places = {}, .lfe = 1};
    u.places[0] = Place{.x = x, .y = 0, .z = 0, .gain = 1};
    return u;
  };
  frame(0, {update(0, 1536, 0)});
  frame(1, {update(64, 128, 1), update(1408, 512, 0)}); // (the second ends in the frame after the next one)
  frame(2, {update(1024, 0, 1)});
  frame(3, {update(0, 0, 1)});
  bool ok = true, lows = true;
  for (int n = 0; n < 4 * FRAME; ++n)
  {
    const int t = n - DELAY; // in the time of the metadata
    double r = 0;
    const auto ramp = [t](int start, int length) { return std::clamp((t - start) / static_cast<double>(length), 0.0, 1.0); };
    r = ramp(FRAME + 64, 128) - ramp(FRAME + 1408, 512) + (t >= 2 * FRAME + 1024 ? 1 : 0);
    const double l = t < 0 ? 0 : 1 - r;
    ok = ok && std::abs(static_cast<double>(left[n]) - l) < 1e-4 && std::abs(static_cast<double>(right[n]) - r) < 1e-4;
    lows = lows && low[n] == static_cast<float>(t < 0 ? 0 : t);
  }
  Need(ok, "an object moves when its metadata says, as late as the filters make its sound");
  Need(lows, "the LFE goes past, as late as the objects");
}

// ---- the real stream

struct Real
{
  std::vector<std::vector<uint8_t>> frames; //!< each with the syncframe that has the payloads
  std::vector<std::vector<float>> mix; //!< [L R C LFE Ls Rs Lb Rb], as FFmpeg decodes it
};

Real Load(const char* name)
{
  Real real;
  real.mix.resize(8);
  AVFormatContext* fc = nullptr;
  if (avformat_open_input(&fc, name, nullptr, nullptr) < 0 || avformat_find_stream_info(fc, nullptr) < 0)
    return real;
  const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_EAC3);
  AVCodecContext* cc = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(cc, fc->streams[0]->codecpar);
  AVDictionary* options = nullptr;
  av_dict_set(&options, "drc_scale", "0", 0);
  avcodec_open2(cc, codec, &options);
  av_dict_free(&options);
  AVPacket* p = av_packet_alloc();
  AVFrame* f = av_frame_alloc();
  while (av_read_frame(fc, p) >= 0)
  {
    real.frames.emplace_back(p->data, p->data + p->size);
    avcodec_send_packet(cc, p);
    while (avcodec_receive_frame(cc, f) >= 0)
    {
      static constexpr AVChannel order[8] = {AV_CHAN_FRONT_LEFT, AV_CHAN_FRONT_RIGHT, AV_CHAN_FRONT_CENTER, AV_CHAN_LOW_FREQUENCY,
                                             AV_CHAN_SIDE_LEFT,  AV_CHAN_SIDE_RIGHT,  AV_CHAN_BACK_LEFT,    AV_CHAN_BACK_RIGHT};
      for (int i = 0; i < 8; ++i)
      {
        const int at = av_channel_layout_index_from_channel(&f->ch_layout, order[i]);
        const float* in = reinterpret_cast<const float*>(f->extended_data[std::max(0, at)]);
        real.mix[i].insert(real.mix[i].end(), in, in + f->nb_samples);
      }
    }
    av_packet_unref(p);
  }
  av_frame_free(&f);
  av_packet_free(&p);
  avcodec_free_context(&cc);
  avformat_close_input(&fc);
  return real;
}

//! The payloads of a unit: those of its last syncframe that has them
std::optional<std::pair<Metadata, Sides>> ReadUnit(const std::vector<uint8_t>& d)
{
  std::optional<std::pair<Metadata, Sides>> found;
  for (size_t at = 0; at + 8 <= d.size();)
  {
    const auto frame = KODI::AE::PRESENTATION::DETAIL::ReadAC3Frame(d.data() + at, d.size() - at);
    if (!frame.bytes)
      return found;
    if (frame.eac3)
      if (const auto p = FindPayloads(d.data() + at, frame.bytes))
      {
        const auto m = ReadMetadata(d.data() + at, p->metadata, p->metadataEnd);
        const auto s = ReadSides(d.data() + at, p->sides, p->sidesEnd);
        if (m && s)
          found = {*m, *s};
      }
    at += frame.bytes;
  }
  return found;
}

void RealStream(const Real& real, bool time)
{
  Need(real.frames.size() == 157 && real.mix[0].size() == 157 * static_cast<size_t>(FRAME), "the real stream: 157 frames");
  CDecoder decoder;
  CRenderer renderer;
  Sheet objects(MAX_OBJECTS), speakers(SPEAKERS);
  std::vector<std::vector<float>> objectsOut(MAX_OBJECTS), out(SPEAKERS);
  int read = 0, places = 0, follows = 0, last = -1;
  const auto began = std::chrono::steady_clock::now();
  for (size_t n = 0; n < real.frames.size(); ++n)
  {
    const auto unit = ReadUnit(real.frames[n]);
    if (!unit)
      continue;
    const auto& [metadata, sides] = *unit;
    ++read;
    follows += last < 0 || sides.sequence == last + 1;
    last = sides.sequence;
    // its objects are the channels of a 7.1.4, each in the place that table B.10 gives its speaker
    static constexpr int speaker[11] = {L, R, C, LB, RB, LS, RS, TFL, TFR, TBL, TBR};
    bool same = metadata.count == 11 && metadata.lfe && sides.objects.size() == 11 && sides.channels == 7 &&
                !sides.overhead && sides.gain == 1.0f && metadata.updates.size() == 1;
    for (int i = 0; same && i < 11; ++i)
    {
      const Place& p = metadata.updates[0].places[i];
      const At& s = SPEAKER[speaker[i]];
      same = p.x == s.x && p.y == s.y && p.z == s.z && p.gain == 1.0f;
    }
    places += same;
    std::vector<const float*> mix;
    for (const int i : {0, 1, 2, 4, 5, 6, 7})
      mix.push_back(real.mix[i].data() + n * FRAME);
    decoder.Decode(sides, mix.data(), objects.out.data());
    renderer.Render(metadata, objects.in.data(), real.mix[3].data() + n * FRAME, speakers.out.data());
    for (int i = 0; i < 11; ++i)
      objectsOut[i].insert(objectsOut[i].end(), objects.rows[i].begin(), objects.rows[i].end());
    for (int i = 0; i < SPEAKERS; ++i)
      out[i].insert(out[i].end(), speakers.rows[i].begin(), speakers.rows[i].end());
  }
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  if (time)
    std::printf("TIME: %.1f ms for each second of sound\n", took * 1000 / (157 * FRAME / 48000.0));
  Need(read == 157, "the payloads of every frame are read to their last bit: " + std::to_string(read));
  Need(follows == read, "and their count of frames goes on");
  Need(places == read, "its objects are where the speakers of a 7.1.4 are: " + std::to_string(places));
  if (read != 157)
    return;
  const auto error = [&](const std::vector<float>& made, const std::vector<float>& mixed, double gain)
  {
    double e = 0, p = 0;
    for (size_t i = 0; i + DELAY < mixed.size(); ++i)
    {
      e += std::pow(static_cast<double>(made[i + DELAY]) * gain - static_cast<double>(mixed[i]), 2);
      p += std::pow(static_cast<double>(mixed[i]), 2);
    }
    return Db(e / p);
  };
  // the mix has its surround channels 1.5 dB lower than they are in the objects. The values come in steps of 0.1: 1.001
  // and 1.201, and its sides are less exact, for what the back has of them
  const double surround = std::pow(10, -1.5 / 20);
  const struct
  {
    int speaker, channel;
    double gain, most;
  } rebuilt[] = {{L, 0, 1, -59}, {R, 1, 1, -59}, {C, 2, 1, -59}, {LS, 4, surround, -34}, {RS, 5, surround, -34}, {LB, 6, surround, -39}, {RB, 7, surround, -39}};
  for (const auto& r : rebuilt)
  {
    const double e = error(out[r.speaker], real.mix[r.channel], r.gain);
    Need(e < r.most, "the objects rebuild channel " + std::to_string(r.channel) + " of the mix: " + std::to_string(e) + " dB");
  }
  Need(error(out[LFE], real.mix[3], 1) < -200, "the LFE is the one of the mix");
  for (const int s : {TFL, TFR, TSL, TSR, TBL, TBR, LW, RW})
    Need(std::all_of(out[s].begin(), out[s].end(), [](float v) { return v == 0; }),
         "nothing in speaker " + std::to_string(s) + ", where the film has nothing");
}

//! The most that there can be: 16 objects, all of them of seven channels and in seven places, moving eight times a frame
void TimeOfTheMost()
{
  CDecoder decoder;
  CRenderer renderer;
  Sheet objects(MAX_OBJECTS), speakers(SPEAKERS), mix(MAX_CHANNELS, 0.1f);
  Metadata m;
  m.count = MAX_OBJECTS;
  m.updates.resize(8);
  std::vector<Sides> sides;
  for (int n = 0; n < 32; ++n)
  {
    Frame f = AnyFrame(1, MAX_OBJECTS, n);
    for (Side& o : f.objects)
      o.present = true, o.sparse = false;
    const std::vector<uint8_t> d = Write(f);
    sides.push_back(*ReadSides(d.data(), 0, d.size() * 8));
  }
  const auto began = std::chrono::steady_clock::now();
  const int frames = 640;
  for (int n = 0; n < frames; ++n)
  {
    for (int u = 0; u < 8; ++u)
    {
      m.updates[u].start = u * 192;
      m.updates[u].ramp = 192;
      for (Place& p : m.updates[u].places)
        p = {.x = static_cast<float>(Any(0, 62)) / 62, .y = static_cast<float>(Any(0, 62)) / 62, .z = 0.5f, .width = 0.3f,
             .depth = 0.3f, .height = 0.3f, .gain = 1};
    }
    decoder.Decode(sides[n % 32], mix.in.data(), objects.out.data());
    renderer.Render(m, objects.in.data(), mix.in[0], speakers.out.data());
  }
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  std::printf("TIME: %.1f ms for each second of sound at the most\n", took * 1000 / (frames * FRAME / 48000.0));
}

void Damage(const Real& real)
{
  CDecoder decoder;
  Sheet objects(MAX_OBJECTS), mix(MAX_CHANNELS, 0.1f);
  int refused = 0;
  const int tries = 30000;
  for (int n = 0; n < tries; ++n)
  {
    // the payloads alone, in a memory of their size
    const std::vector<uint8_t>& unit = real.frames[n % real.frames.size()];
    const size_t at = KODI::AE::PRESENTATION::DETAIL::ReadAC3Frame(unit.data(), unit.size()).bytes;
    std::vector<uint8_t> d(unit.begin() + static_cast<ptrdiff_t>(at), unit.end());
    const auto p = FindPayloads(d.data(), d.size());
    if (!p)
      continue;
    for (int i = Any(1, 6); i > 0; --i)
    {
      const size_t bit = static_cast<size_t>(Any(static_cast<int>(p->metadata) - 70, static_cast<int>(p->sidesEnd)));
      d[bit >> 3] ^= static_cast<uint8_t>(0x80 >> (bit & 7));
    }
    const auto q = FindPayloads(d.data(), d.size());
    const auto m = ReadMetadata(d.data(), p->metadata, p->metadataEnd);
    const auto s = ReadSides(d.data(), p->sides, p->sidesEnd);
    refused += !q || !m || !s;
    if (s && n % 50 == 0)
      decoder.Decode(*s, mix.in.data(), objects.out.data());
    if (m)
      for (const Update& u : m->updates)
        for (int i = 0; i < m->count; ++i)
          for (const float g : Pan(u.places[i]))
            if (!(g >= 0 && g < 6))
              Need(false, "a gain of damaged metadata");
  }
  Need(refused > tries / 2, "damage is seen in most of them: " + std::to_string(refused));
}
} // namespace

int main(int argc, char** argv)
{
  if (argc < 2)
    return 2;
  av_log_set_level(AV_LOG_QUIET);
  const Real real = Load(argv[1]);
  if (argc > 2)
  {
    RealStream(real, true);
    TimeOfTheMost();
    return 0;
  }
  Banks();
  SideInformation();
  Objects();
  MixedAndBack();
  Containers();
  ObjectMetadata();
  Speakers();
  Moves();
  if (real.frames.empty())
    Need(false, "the real stream is not there");
  else
  {
    RealStream(real, false);
    Damage(real);
  }
  if (g_failed)
    std::printf("NOT ALL PASSED: %d of %d failed\n", g_failed, g_checks);
  else
    std::printf("ALL PASSED: %d of %d\n", g_checks, g_checks);
  return g_failed ? 1 : 0;
}
