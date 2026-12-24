// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The codec, parser, IEC packer, routing and EOF dispatch of the tree.
// The HD tests exercise transport with synthetic headers and payloads.
// The DTS core tests also encode and decode tones with FFmpeg in memory.
// No output device, media files or network are involved.
#include "DVDStreamInfo.h"
#include "cores/AudioEngine/Utils/AEBitstreamPacker.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecs.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using Info = CAEStreamInfo;
using Bytes = std::vector<uint8_t>;
constexpr auto MA = Info::STREAM_TYPE_DTSHD_MA;
constexpr auto HRA = Info::STREAM_TYPE_DTSHD;
constexpr auto CORE = Info::STREAM_TYPE_DTSHD_CORE;
constexpr double NA = DVD_NOPTS_VALUE;
constexpr int X = AV_PROFILE_DTS_HD_MA_X;
constexpr int IMAX = AV_PROFILE_DTS_HD_MA_X_IMAX;
constexpr int PLAIN = AV_PROFILE_DTS;
constexpr int DTMA = AV_PROFILE_DTS_HD_MA;
constexpr int DTHRA = AV_PROFILE_DTS_HD_HRA;
namespace RouteTest
{
Info::DataType Choose(
    unsigned rate, int profile, bool iec, bool hd, bool core, bool fallback, unsigned mask);
bool End(CDVDAudioCodec* codec, AVCodecID id);
} // namespace RouteTest

namespace
{
static int errors, groups, assertions;
static void require(bool x, const std::string& msg)
{
  ++assertions;
  if (!x)
    throw std::runtime_error(msg);
}
static void eq(double x, double y, const std::string& msg)
{
  require(std::abs(x - y) < 0.000001,
          msg + " got " + std::to_string(x) + " expected " + std::to_string(y));
}
template<class F>
static void check(const std::string& name, F f)
{
  ++groups;
  try
  {
    f();
    std::printf("PASS\t%s\n", name.c_str());
  }
  catch (const std::exception& e)
  {
    ++errors;
    std::printf("FAIL\t%s\t%s\n", name.c_str(), e.what());
  }
}
struct Frame
{
  Bytes bytes;
  unsigned hz, samples, core;
  bool little = false;
};
static Frame synthetic(unsigned id,
                       unsigned hz,
                       unsigned samples,
                       unsigned core,
                       unsigned extension,
                       bool master = true,
                       bool longHeader = false)
{
  const unsigned freq = hz == 44100    ? 8
                        : hz == 48000  ? 13
                        : hz == 88200  ? 9
                        : hz == 96000  ? 14
                        : hz == 176400 ? 10
                        : hz == 192000 ? 15
                                       : 0;
  require(freq && core >= 96 && core <= 16384 && (!extension || extension > 20), "fixture");
  Bytes b(core + extension, id);
  // Normal frame, 32 samples per block, 16-bit big-endian words.
  unsigned bit = 0;
  auto put = [&](unsigned count, unsigned value)
  {
    for (unsigned i = 0; i < count; ++i, ++bit)
    {
      const uint8_t mask = 0x80 >> (bit % 8);
      b.at(bit / 8) = (b.at(bit / 8) & ~mask) | (value >> (count - 1 - i) & 1 ? mask : 0);
    }
  };
  put(32, 0x7ffe8001);
  put(1, 1);
  put(5, 31);
  put(1, 0);
  put(7, samples / 32 - 1);
  put(14, core - 1);
  put(6, 9);
  put(4, freq);
  put(5, 22);
  put(10, 0);
  put(2, 2);
  put(1, 1);
  put(1, 0);
  put(4, 7);
  put(11, 0);
  if (extension)
  {
    bit = core * 8;
    put(32, 0x64582025);
    put(10, 0);
    put(1, longHeader);
    put(longHeader ? 12 : 8, 15);
    put(longHeader ? 20 : 16, extension - 1);
    bit = (core + 16) * 8;
    put(32, master ? 0x41a29547 : 0x655e315e);
  }
  return {std::move(b), hz, samples, core};
}
struct Burst
{
  Bytes frame;
  Info info;
  double pts, duration;
};
struct Session
{
  CProcessInfo process;
  CDVDAudioCodecPassthrough codec;
  std::vector<Burst> captured;
  CAEBitstreamPacker pack;
  Session(Info::DataType type, int profile) : codec(process, type)
  {
    CDVDStreamInfo hints;
    CDVDCodecOptions opts;
    hints.codec = AV_CODEC_ID_DTS;
    hints.profile = profile;
    require(codec.Open(hints, opts), "open");
  }
  void next()
  {
    DVDAudioFrame f{};
    codec.GetData(f);
    if (f.nb_frames)
    {
      require(f.passthrough && f.format.m_dataFormat == AE_FMT_RAW && f.planes == 1,
              "output format");
      captured.push_back(
          {Bytes(f.data[0], f.data[0] + f.nb_frames), f.format.m_streamInfo, f.pts, f.duration});
    }
  }
  void drain()
  {
    for (int i = 0; i < 1000; ++i)
    {
      const auto before = captured.size();
      next();
      if (captured.size() == before)
        return;
    }
    require(false, "no progress");
  }
  void send(const Bytes& b, double pts, bool read = true)
  {
    DemuxPacket p;
    p.iSize = b.size();
    p.pData = const_cast<uint8_t*>(b.data());
    p.pts = pts;
    if (!codec.AddData(p))
    {
      const auto before = captured.size();
      drain();
      require(captured.size() > before && codec.AddData(p), "retry");
    }
    if (read)
      drain();
  }
  void end()
  {
    require(RouteTest::End(&codec, AV_CODEC_ID_DTS), "end dispatch");
    drain();
    const auto count = captured.size();
    codec.EndOfStream();
    drain();
    eq(captured.size(), count, "EOF replay");
  }
  void checkFrame(
      unsigned index, const Frame& ref, Info::DataType type, double pts, bool payload = true)
  {
    require(index < captured.size(), "missing frame " + std::to_string(index));
    Burst& f = captured[index];
    auto& info = f.info;
    const bool hd = type == MA || type == HRA;
    const unsigned n = hd ? ref.bytes.size() : ref.core;
    eq(f.frame.size(), n, "length");
    require(std::equal(f.frame.begin(), f.frame.end(), ref.bytes.begin()), "frame bytes");
    eq(f.pts, pts, "PTS");
    eq(info.m_type, type, "type");
    eq(info.m_sampleRate, ref.hz, "core rate");
    require(info.m_dataIsLE == ref.little, "byte order");
    eq(f.duration, 1e6 * ref.samples / ref.hz, "duration");
    eq(info.m_frameSize, n, "announced size");
    if (!payload)
      return;
    const unsigned carrier = !hd ? ref.hz : ref.hz % 44100 == 0 ? 176400 : 192000;
    const unsigned channels = type == MA ? 8 : 2;
    const unsigned int length = carrier / ref.hz * ref.samples * channels * 2;
    pack.Pack(info, f.frame.data(), f.frame.size());
    eq(pack.GetSize(), length, "wire bytes");
    eq(pack.GetOutputRate(info), carrier, "carrier");
    eq(pack.GetOutputChannelMap(info).Count(), channels, "wire channels");
    eq(info.m_dtsPeriod, length / 4, "IEC period");
    const auto* wire = pack.GetBuffer();
    auto word = [&](unsigned i) { return (wire[i] | (wire[i + 1] << 8)); };
    eq(word(0), 0xf872, "sync A");
    eq(word(2), 0x4e1f, "sync B");
    const int dt = hd ? (0x11 | (std::countr_zero(length / 2048) << 8))
                      : (0x0b + std::countr_zero(ref.samples / 512));
    eq(word(4), dt, "burst type");
    eq(word(6), hd ? ((n + 12 + 8 + 15) / 16) * 16 - 8 : n * 8, "length code");
    if (hd)
    {
      eq(word(8), 0x0100, "HD tag");
      eq(word(16), 0xfefe, "HD marker");
      eq(word(18), n, "HD size field");
    }
    const unsigned offset = hd ? 20 : 8;
    for (unsigned i = 0; i < n; ++i)
      if (wire[offset + (ref.little ? i : (i ^ 1))] != f.frame[i])
        require(false, "word swap");
    if (n & 1)
      eq(wire[offset + n - 1], 0, "odd padding");
    require(std::all_of(wire + offset + n + (n & 1), wire + length, [](uint8_t x) { return !x; }),
            "padding");
  }
};
static Bytes join(const Bytes& a, const Bytes& b)
{
  Bytes out(a);
  out.insert(out.end(), b.begin(), b.end());
  return out;
}
static Info::DataType bare(unsigned n)
{
  return n == 512    ? Info::STREAM_TYPE_DTS_512
         : n == 1024 ? Info::STREAM_TYPE_DTS_1024
                     : Info::STREAM_TYPE_DTS_2048;
}
static void basics()
{
  for (auto type : {MA, HRA, CORE})
    for (auto rate : {44100u, 48000u})
      for (auto samples : {512u, 1024u, 2048u})
      {
        if (type == MA && samples == 2048)
          continue;
        check("transport type=" + std::to_string(type) + " rate=" + std::to_string(rate) +
                  " samples=" + std::to_string(samples),
              [&]
              {
                auto data = synthetic(18, rate, samples, 1008, 1001, type != HRA, true);
                Session s(type, type == HRA ? DTHRA : DTMA);
                s.send(data.bytes, 1000000);
                s.end();
                eq(s.captured.size(), 1, "frames");
                s.checkFrame(0, data, type, 1000000);
              });
      }
  for (auto count : {1u, 2u, 12u})
    for (auto samples : {512u, 1024u, 2048u})
      check("bare count=" + std::to_string(count) + " samples=" + std::to_string(samples),
            [&]
            {
              Session s(CORE, PLAIN);
              std::vector<Frame> wanted;
              for (unsigned i = 0; i < count; ++i)
              {
                wanted.push_back(synthetic(18 + i, 48000, samples, 1008, 0));
                s.send(wanted.back().bytes, 1000 + i * 30000);
              }
              for (int k = 0; k < 4; ++k)
                s.drain();
              eq(s.captured.size(), count - 1, "pause must keep the last core");
              s.end();
              eq(s.captured.size(), count, "EOF");
              eq(s.codec.GetBufferSize(), 0, "after EOF");
              for (unsigned i = 0; i < count; ++i)
                s.checkFrame(i, wanted[i], bare(samples), 1000 + i * 30000);
            });
  check("variable HD payload",
        [&]
        {
          Session s(MA, X);
          unsigned i = 0;
          for (unsigned ext : {1000, 6308, 1001, 348})
          {
            const auto a = synthetic(i + 1, 48000, 512, 2012, ext);
            s.send(a.bytes, 1000 + i * 11000);
            s.checkFrame(i, a, MA, 1000 + i * 11000);
            ++i;
          }
        });
  check("coalesced HD and EOF",
        [&]
        {
          Session s(MA, IMAX);
          auto a = synthetic(2, 48000, 512, 1008, 1040), b = synthetic(3, 48000, 512, 1008, 1040);
          s.send(join(a.bytes, b.bytes), 987000);
          s.end();
          eq(s.captured.size(), 2, "count");
          s.checkFrame(0, a, MA, 987000);
          s.checkFrame(1, b, MA, NA);
        });
  check("fragment PTS cannot date the next frame",
        [&]
        {
          Session s(MA, X);
          auto a = synthetic(6, 48000, 512, 1008, 1040), b = synthetic(7, 48000, 512, 1008, 1040);
          s.send({a.bytes.begin(), a.bytes.begin() + 512}, 5000);
          s.send({a.bytes.begin() + 512, a.bytes.end()}, 6000);
          s.send(b.bytes, 15000);
          s.end();
          s.checkFrame(0, a, MA, 5000);
          s.checkFrame(1, b, MA, 15000);
        });
  check("after seek ignore an incomplete extension",
        [&]
        {
          Session s(MA, X);
          auto a = synthetic(9, 48000, 512, 1008, 1040), b = synthetic(10, 48000, 512, 1008, 1040);
          s.send({a.bytes.begin(), a.bytes.begin() + 1200}, 5000);
          s.codec.Reset();
          s.send({a.bytes.begin() + 1200, a.bytes.end()}, 6000);
          s.send(b.bytes, 500000);
          s.end();
          eq(s.captured.size(), 1, "seek count");
          s.checkFrame(0, b, MA, 500000);
        });
  check("partial source cannot be completed by EOF",
        [&]
        {
          auto a = synthetic(10, 48000, 512, 1008, 1040);
          for (unsigned cut : {1, 13, 1007, 1008, 1009, 1017, 1018, 1027, 1028, 2047})
            for (auto type : {MA, CORE})
            {
              Session s(type, X);
              s.send({a.bytes.begin(), a.bytes.begin() + cut}, 55000);
              s.end();
              eq(s.captured.size(), 0, "truncated MA");
            }
        });
  check("different tracks, no pause",
        [&]
        {
          struct Probe : CDVDAudioCodecPassthrough
          {
            Probe(CProcessInfo& p) : CDVDAudioCodecPassthrough(p, CORE) {}
            int calls = 0;
            bool pass = true;
            bool NeedPassthrough() override { return pass; }
            void EndOfStream() override { ++calls; }
          };
          CProcessInfo process;
          Probe codec(process);
          for (bool pass : {true, false})
            for (auto id : {AV_CODEC_ID_DTS, AV_CODEC_ID_EAC3, AV_CODEC_ID_TRUEHD, AV_CODEC_ID_AC3,
                            AV_CODEC_ID_FLAC})
            {
              codec.pass = pass;
              codec.calls = 0;
              const bool send = pass && (id == AV_CODEC_ID_DTS || id == AV_CODEC_ID_EAC3 ||
                                         id == AV_CODEC_ID_TRUEHD);
              require(RouteTest::End(&codec, id) == send, "end routing");
              eq(codec.calls, send ? 1 : 0, "end calls");
              require(!RouteTest::End(nullptr, id), "empty output");
            }
          for (int p : {IMAX, DTHRA, PLAIN, X})
          {
            auto t = p == DTHRA ? HRA : p == PLAIN ? CORE : MA;
            Session s(t, p);
            auto f = synthetic(p, 48000, 512, 1008, p == PLAIN ? 0 : 1040, p != DTHRA);
            s.send(f.bytes, 1230000);
            s.end();
            eq(s.captured.size(), 1, "track count");
            s.checkFrame(0, f, t == CORE ? bare(512) : t, 1230000);
          }
        });
  check("coalesced output interrupted by control",
        [&]
        {
          Session s(MA, DTMA);
          Bytes all;
          std::vector<Frame> expected;
          for (int i = 0; i < 41; ++i)
          {
            expected.push_back(synthetic(i + 20, 48000, 512, 1008, 1040));
            if (i < 40)
              all = join(all, expected.back().bytes);
          }
          s.send(all, 440000, false);
          s.next();
          s.send(expected.back().bytes, 900000);
          s.end();
          eq(s.captured.size(), 41, "coalesced count");
          for (unsigned i = 0; i < expected.size(); ++i)
            s.checkFrame(i, expected[i], MA, !i ? 440000 : i == 40 ? 900000 : NA);
        });
}
static void capabilities()
{
  for (bool iec : {false, true})
    for (int profile : {PLAIN, DTMA, DTHRA, X, IMAX})
      check("output IEC=" + std::to_string(iec) + " profile=" + std::to_string(profile),
            [&]
            {
              const auto type = profile == PLAIN ? CORE : profile == DTHRA ? HRA : MA;
              for (unsigned rate : {44100u, 48000u, 88200u, 96000u, 176400u, 192000u})
                for (bool hasHd : {false, true})
                  for (bool hasDts : {false, true})
                    for (bool fallback : {false, true})
                      for (unsigned mask = 0; mask < 16; ++mask)
                      {
                        const auto has = [&](unsigned value)
                        {
                          switch (value)
                          {
                            case 44100:
                              return mask & 1;
                            case 48000:
                              return mask & 2;
                            case 176400:
                              return mask & 4;
                            case 192000:
                              return mask & 8;
                            default:
                              return 0u;
                          }
                        };
                        const bool coreAvailable = hasDts && has(iec ? rate : 48000);
                        const bool hdAvailable = hasHd && has(!iec                ? 48000
                                                              : rate % 44100 == 0 ? 176400
                                                                                  : 192000);
                        const auto want = type != CORE && hdAvailable ? type
                                          : (type == CORE || fallback) && coreAvailable
                                              ? CORE
                                              : Info::STREAM_TYPE_NULL;
                        eq(RouteTest::Choose(rate, profile, iec, hasHd, hasDts, fallback, mask),
                           want,
                           "routing at " + std::to_string(rate) + " mask=" + std::to_string(mask));
                      }
            });
}
static void boundaries()
{
  for (auto type : {HRA, MA, CORE})
    for (auto blown : {false, true})
      check("all cuts type=" + std::to_string(type) + " expanded=" + std::to_string(blown),
            [&]
            {
              const int profile = type == HRA ? DTHRA : IMAX;
              const auto a = synthetic(22, 48000, 512, 1008, 1040, type != HRA, blown);
              const auto b = synthetic(32, 48000, 512, 1008, 1040, type != HRA, blown);
              Session s(type, profile);
              unsigned firstFailure = 0, failed = 0;
              std::string why;
              for (unsigned cut = 1; cut < a.bytes.size(); ++cut)
              {
                s.codec.Reset();
                s.captured.clear();
                try
                {
                  s.send({a.bytes.begin(), a.bytes.begin() + cut}, 1000);
                  eq(s.captured.size(), 0, "incomplete");
                  s.send({a.bytes.begin() + cut, a.bytes.end()}, 2000);
                  s.send(b.bytes, 12000);
                  eq(s.captured.size(), 2, "split count");
                  s.checkFrame(0, a, type, 1000, false);
                  s.checkFrame(1, b, type, 12000, false);
                }
                catch (const std::exception& e)
                {
                  ++failed;
                  if (!firstFailure)
                  {
                    firstFailure = cut;
                    why = e.what();
                  }
                }
              }
              require(!failed, std::to_string(failed) + " failed, first at " +
                                   std::to_string(firstFailure) + " " + why);
            });
  for (auto type : {HRA, MA, CORE})
    check("seek all cuts type=" + std::to_string(type),
          [&]
          {
            const auto a = synthetic(22, 48000, 512, 1008, 1040, type != HRA);
            const auto b = synthetic(32, 48000, 512, 1008, 1040, type != HRA);
            Session s(type, type == HRA ? DTHRA : X);
            unsigned failed = 0;
            std::string first;
            for (unsigned cut = 1; cut < a.bytes.size(); ++cut)
            {
              s.codec.Reset();
              s.captured.clear();
              try
              {
                s.send({a.bytes.begin(), a.bytes.begin() + cut}, 1100);
                eq(s.captured.size(), 0, "partial");
                s.codec.Reset();
                s.send({a.bytes.begin() + cut, a.bytes.end()}, 2200);
                s.send(b.bytes, 99000);
                s.end();
                eq(s.captured.size(), 1, "seek");
                s.checkFrame(0, b, type, 99000, false);
              }
              catch (const std::exception& e)
              {
                if (++failed == 1)
                  first = std::to_string(cut) + " " + e.what();
              }
            }
            require(!failed, std::to_string(failed) + " failed, first at " + first);
          });
  check("pause, seek and reset before a final bare core",
        [&]
        {
          const auto a = synthetic(31, 48000, 512, 1008, 0);
          const auto b = synthetic(32, 48000, 512, 1008, 0);
          Session s(CORE, PLAIN);
          for (size_t i = 1; i <= a.bytes.size(); ++i)
          {
            s.codec.Reset();
            s.captured.clear();
            s.send({a.bytes.begin(), a.bytes.begin() + i}, 1000);
            eq(s.captured.size(), 0, "premature EOF");
            s.codec.Reset();
            s.send(b.bytes, 80000);
            s.end();
            eq(s.captured.size(), 1, "lost final core");
            s.checkFrame(0, b, bare(512), 80000, false);
          }
        });
  check("one-byte chunks keep the first and last PTS",
        [&]
        {
          Session s(MA, X);
          const auto a = synthetic(37, 48000, 512, 2012, 6308);
          for (unsigned i = 0; i < a.bytes.size(); ++i)
            s.send({a.bytes[i]}, 5000 + i);
          s.send(a.bytes, 55555);
          s.end();
          eq(s.captured.size(), 2, "single bytes");
          s.checkFrame(0, a, MA, 5000);
          s.checkFrame(1, a, MA, 55555);
        });
  check("core only after prior HD and incomplete tail",
        [&]
        {
          for (auto type : {MA, CORE})
          {
            auto a = synthetic(14, 48000, 512, 1008, 1040);
            for (size_t cut = 1; cut < a.bytes.size(); ++cut)
            {
              Session s(type, X);
              s.send(a.bytes, 11000);
              s.send({a.bytes.begin(), a.bytes.begin() + cut}, 22000);
              s.end();
              eq(s.captured.size(), 1, "broken trailing HD");
            }
          }
        });
  check("coalesced bare EOF following an interruption",
        [&]
        {
          Session s(CORE, PLAIN);
          Bytes data;
          for (unsigned i = 0; i < 66; ++i)
            data = join(data, synthetic(i + 1, 48000, 512, 1024, 0).bytes);
          s.send(data, 33000, false);
          s.next();
          s.end();
          eq(s.captured.size(), 66, "pending backlog at EOF");
          for (unsigned i = 0; i < 66; ++i)
            s.checkFrame(i, synthetic(i + 1, 48000, 512, 1024, 0), bare(512), i ? NA : 33000,
                         false);
        });
  check("44.1/48 change and changing sample counts",
        [&]
        {
          Session s(HRA, DTHRA);
          unsigned i = 0;
          for (auto r : {48000u, 44100u, 88200u, 96000u, 176400u, 192000u, 48000u})
            for (auto n : {512u, 1024u, 2048u, 512u})
            {
              auto frame = synthetic(i + 1, r, n, 1008, 1000, false);
              s.send(frame.bytes, 10000 + i * 50000);
              s.checkFrame(i, frame, HRA, 10000 + i * 50000);
              ++i;
            }
        });
  check("HD maximum fitting payload and following frame",
        [&]
        {
          for (auto rate : {88200u, 96000u, 176400u, 192000u})
            for (auto count : {512u, 1024u, 2048u})
            {
              Session s(MA, X);
              const auto frame = synthetic(31, rate, count, 1008, 1000);
              s.send(frame.bytes, 6000);
              s.checkFrame(0, frame, MA, 6000);
            }
          for (auto type : {HRA, MA})
          {
            Session s(type, type == MA ? X : DTHRA);
            const unsigned max = type == MA ? 32768 : 8192;
            const auto a = synthetic(21, 48000, 512, 2012, max - 20 - 2012, type == MA);
            const auto b = synthetic(22, 48000, 512, 2012, max - 20 - 2012 + 1, type == MA);
            s.send(a.bytes, 5000);
            s.checkFrame(0, a, type, 5000);
            s.send(b.bytes, 16000);
            require(s.captured.size() == 2, "oversized frame not observed");
            auto& f = s.captured.back();
            s.pack.Pack(f.info, f.frame.data(), f.frame.size());
            eq(s.pack.GetSize(), 0, "oversize rejection");
            s.send(a.bytes, 27000);
            s.checkFrame(2, a, type, 27000);
          }
        });
  check("unsupported MA period remains rejected",
        [&]
        {
          Session s(MA, X);
          auto bad = synthetic(7, 48000, 2048, 1008, 1040);
          s.send(bad.bytes, 1000);
          auto& f = s.captured.at(0);
          eq(f.info.m_dtsPeriod, 32768, "period");
          s.pack.Pack(f.info, f.frame.data(), f.frame.size());
          eq(s.pack.GetSize(), 0, "invalid IEC");
          auto ok = synthetic(8, 48000, 512, 1008, 1040);
          s.send(ok.bytes, 46000);
          s.checkFrame(1, ok, MA, 46000);
        });
}

static void coded()
{
  // Encode actual two- and six-channel tones in memory, then compare
  // the direct decode with the decode of the recovered carrier payload.
  for (auto rate : {44100u, 48000u})
    for (auto channels : {2, 6})
      check("encoded tones rate=" + std::to_string(rate) + " channels=" + std::to_string(channels),
            [&]
            {
              const auto freeContext = [](AVCodecContext* c) { avcodec_free_context(&c); };
              const auto freeFrame = [](AVFrame* f) { av_frame_free(&f); };
              const auto freePacket = [](AVPacket* p) { av_packet_free(&p); };
              using Context = std::unique_ptr<AVCodecContext, decltype(freeContext)>;
              using Image = std::unique_ptr<AVFrame, decltype(freeFrame)>;
              using Packet = std::unique_ptr<AVPacket, decltype(freePacket)>;
              auto enc = avcodec_find_encoder(AV_CODEC_ID_DTS);
              auto dec = avcodec_find_decoder(AV_CODEC_ID_DTS);
              require(enc && dec, "DCA libraries");
              Context cx(avcodec_alloc_context3(enc));
              require(cx != nullptr, "encoder allocation");
              cx->sample_rate = rate;
              cx->sample_fmt = AV_SAMPLE_FMT_S32;
              cx->ch_layout = channels == 2 ? AVChannelLayout AV_CHANNEL_LAYOUT_STEREO
                                            : AVChannelLayout AV_CHANNEL_LAYOUT_5POINT1;
              cx->bit_rate = 1024000;
              cx->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
              cx->thread_count = 1;
              require(avcodec_open2(cx.get(), enc, nullptr) == 0, "encoder");
              eq(cx->frame_size, 512, "encoded block");
              Image frame(av_frame_alloc());
              require(frame != nullptr, "frame");
              frame->nb_samples = cx->frame_size;
              frame->format = cx->sample_fmt;
              frame->sample_rate = rate;
              require(!av_channel_layout_copy(&frame->ch_layout, &cx->ch_layout), "layout");
              require(!av_frame_get_buffer(frame.get(), 0), "samples");
              Packet packet(av_packet_alloc());
              require(packet != nullptr, "packet");
              Session session(CORE, PLAIN);
              std::vector<Frame> coded;
              for (int n = 0; n < 12; ++n)
              {
                require(!av_frame_make_writable(frame.get()), "writable");
                frame->pts = n * 512;
                auto* dst = reinterpret_cast<int32_t*>(frame->data[0]);
                for (int i = 0; i < 512; ++i)
                  for (int ch = 0; ch < channels; ++ch)
                  {
                    const int freq = ch == 3 ? 75 : 523 + ch * 97;
                    *dst++ = static_cast<int32_t>(
                        1e8 * std::sin(6.283185307179586 * freq * (n * 512 + i) / rate));
                  }
                require(!avcodec_send_frame(cx.get(), frame.get()), "encode");
                require(!avcodec_receive_packet(cx.get(), packet.get()), "encoded packet");
                coded.push_back({Bytes(packet->data, packet->data + packet->size), rate, 512,
                                 static_cast<unsigned>(packet->size)});
                session.send(coded.back().bytes, 1e6 * n * 512 / rate);
                av_packet_unref(packet.get());
              }
              session.end();
              eq(session.captured.size(), coded.size(), "encoded EOF");
              Context direct(avcodec_alloc_context3(dec)), returned(avcodec_alloc_context3(dec));
              require(direct && returned, "decoder allocation");
              direct->thread_count = returned->thread_count = 1;
              require(!avcodec_open2(direct.get(), dec, nullptr) &&
                          !avcodec_open2(returned.get(), dec, nullptr),
                      "decoders");
              Image left(av_frame_alloc()), right(av_frame_alloc());
              require(left && right, "decoder frames");
              std::vector<uint64_t> values(channels, 0);
              for (unsigned n = 0; n < coded.size(); ++n)
              {
                auto& expected = coded[n];
                session.checkFrame(n, expected, bare(512), 1e6 * n * 512 / rate);
                const auto* wire = session.pack.GetBuffer();
                const auto decode = [&](AVCodecContext* decoder, AVFrame* out, bool fromWire)
                {
                  require(av_new_packet(packet.get(), expected.bytes.size()) == 0, "decode packet");
                  for (unsigned i = 0; i < expected.bytes.size(); ++i)
                    packet->data[i] = fromWire ? wire[8 + (i ^ 1)] : expected.bytes[i];
                  require(!avcodec_send_packet(decoder, packet.get()), "feed decoder");
                  require(!avcodec_receive_frame(decoder, out), "decode frame");
                  av_packet_unref(packet.get());
                };
                decode(direct.get(), left.get(), false);
                decode(returned.get(), right.get(), true);
                eq(left->format, right->format, "decoded format");
                eq(left->nb_samples, 512, "direct sample count");
                eq(right->nb_samples, 512, "IEC sample count");
                eq(left->ch_layout.nb_channels, channels, "direct channels");
                require(!av_channel_layout_compare(&left->ch_layout, &right->ch_layout),
                        "channel layout");
                const auto fmt = static_cast<AVSampleFormat>(left->format);
                require(av_sample_fmt_is_planar(fmt) != 0, "expected separate output channels");
                const unsigned bytes = 512 * av_get_bytes_per_sample(fmt);
                for (int ch = 0; ch < channels; ++ch)
                {
                  require(std::equal(left->data[ch], left->data[ch] + bytes, right->data[ch]),
                          "PCM samples");
                  for (unsigned i = 0; i < bytes; ++i)
                    values[ch] += right->data[ch][i];
                }
                av_frame_unref(left.get());
                av_frame_unref(right.get());
              }
              require(std::all_of(values.begin(), values.end(), [](auto v) { return v > 0; }),
                      "non-silent channels");
            });
}
static void edge()
{
  check("exact 13-byte header split",
        [&]
        {
          Session s(MA, X);
          auto f = synthetic(15, 48000, 512, 1008, 1040);
          s.send({f.bytes.begin(), f.bytes.begin() + 13}, 40000);
          s.send({f.bytes.begin() + 13, f.bytes.end()}, NA);
          s.end();
          eq(s.captured.size(), 1, "13-byte cut");
          s.checkFrame(0, f, MA, 40000);
        });
  check("no HD profile may supply a truncated extension as a core",
        [&]
        {
          auto f = synthetic(15, 48000, 512, 1008, 1040);
          for (int p : {DTHRA, X, DTMA, IMAX, AV_PROFILE_UNKNOWN})
          {
            Session s(CORE, p);
            s.send({f.bytes.begin(), f.bytes.begin() + 1008}, 40000);
            s.end();
            eq(s.captured.size(), 0, "fallback");
          }
        });
  check("an unknown profile is safe after two confirmed consecutive cores",
        [&]
        {
          Session s(CORE, AV_PROFILE_UNKNOWN);
          auto f = synthetic(15, 48000, 512, 1008, 0);
          s.send(f.bytes, 40000);
          s.send(f.bytes, 51000);
          s.end();
          eq(s.captured.size(), 2, "synced EOF");
        });
  check("pause length agrees with sound length",
        [&]
        {
          for (auto t : {HRA, MA, CORE})
            for (auto rate : {44100u, 48000u})
              for (unsigned n : {512, 1024})
              {
                Session s(t, t == HRA ? DTHRA : X);
                auto f = synthetic(16, rate, n, 1008, 1040, t != HRA);
                s.send(f.bytes, 1000);
                auto& b = s.captured.at(0);
                auto& info = b.info;
                s.pack.Pack(info, b.frame.data(), b.frame.size());
                const unsigned sound = s.pack.GetSize();
                require(sound > 0, "no data");
                s.pack.PackPause(info, b.duration / 1000, true);
                eq(s.pack.GetSize(), sound, "pause length");
                eq(s.pack.GetBuffer()[8] | (s.pack.GetBuffer()[9] << 8), n, "gap samples");
              }
        });
}

static void gaps()
{
  check("packed pause can fill the last transport frame",
        [&]
        {
          for (unsigned size : {4u, 16u})
            for (unsigned hz : {44100u, 48000u, 176400u, 192000u})
              for (unsigned period : {3u, 4u})
              {
                const unsigned max = 65536 / size;
                for (unsigned requested :
                     {0u, 1u, 2u, 3u, 4u, max - 3, max - 2, max - 1, max, max + 1, max + 2})
                {
                  Bytes scratch(65536 + 32, 0x5a);
                  const int result = CAEPackIEC61937::PackPause(
                      scratch.data(), 1000.0 * requested / hz, size, hz, period, hz);
                  const unsigned frames = std::min(max, requested);
                  eq(result, frames * size, "gap size");
                  require(std::all_of(scratch.begin() + result, scratch.end(),
                                      [](auto b) { return b == 0x5a; }),
                          "guard");
                  const unsigned full = frames / period;
                  for (unsigned block = 0; block < full; ++block)
                  {
                    const uint8_t* b = scratch.data() + block * period * size;
                    if (b[0] != 0x72 || b[1] != 0xf8 || b[2] != 0x1f || b[3] != 0x4e || b[4] != 3 ||
                        b[5] != 0 || b[6] != 32 || b[7] != 0 ||
                        unsigned(b[8] + 256 * b[9]) != (block ? 0 : requested))
                      require(false, "pause header");
                  }
                  require(std::all_of(scratch.begin() + full * period * size,
                                      scratch.begin() + result, [](auto b) { return b == 0; }),
                          "zero tail");
                }
              }
        });
}

// Convert an integral number of 14-byte groups to sign-extended 14-bit words.
static Frame coreWords(bool packed, bool little, unsigned n)
{
  auto f = synthetic(7, 48000, n, 1008, 0);
  if (packed)
  {
    Bytes words;
    for (unsigned at = 0; at < f.bytes.size() * 8; at += 14)
    {
      unsigned w = 0;
      for (unsigned i = at; i < at + 14; ++i)
        w = (w << 1) | ((f.bytes.at(i / 8) >> (7 - i % 8)) & 1);
      if (w & 0x2000)
        w |= 0xc000;
      words.push_back(w >> 8);
      words.push_back(w & 255);
    }
    f.bytes = std::move(words);
    f.core = f.bytes.size();
  }
  if (little)
    for (unsigned i = 0; i < f.bytes.size(); i += 2)
      std::swap(f.bytes[i], f.bytes[i + 1]);
  f.little = little;
  return f;
}

static void steady()
{
  // Keep the first 14 bytes equal and vary the payload and timing.
  auto a = synthetic(1, 48000, 512, 1008, 0);
  auto b = a, c = a;
  std::fill(b.bytes.begin() + 14, b.bytes.end(), 2);
  std::fill(c.bytes.begin() + 14, c.bytes.end(), 3);
  auto feed = [&](Session& s)
  {
    s.send(a.bytes, 10000);
    s.send(b.bytes, 20000);
    s.send(c.bytes, 30000);
    for (int i = 0; i < 3; ++i)
      s.drain();
    eq(s.captured.size(), 2, "paused");
    s.checkFrame(0, a, bare(512), 10000);
    s.checkFrame(1, b, bare(512), 20000);
    eq(s.codec.GetBufferSize(), 1008, "held");
  };
  check("unchanged core header with new payload and EOF",
        [&]
        {
          for (bool little : {false, true})
            for (bool packed : {false, true})
              for (unsigned n : {512u, 1024u, 2048u})
              {
                const auto f = coreWords(packed, little, n);
                Session part(CORE, PLAIN);
                for (int i = 0; i < 4; ++i)
                  part.send(f.bytes, 5000 + i * 50000);
                eq(part.captured.size(), 3, "core wait");
                part.end();
                eq(part.captured.size(), 4, "core end");
                for (unsigned i = 0; i < 4; ++i)
                  part.checkFrame(i, f, bare(n), 5000 + i * 50000);
              }
          Session s(CORE, PLAIN);
          feed(s);
          s.end();
          eq(s.captured.size(), 3, "EOF");
          s.checkFrame(2, c, bare(512), 30000);
        });
  check("same packet length but different rate and sample count",
        [&]
        {
          Session s(CORE, PLAIN);
          feed(s);
          auto next = synthetic(19, 44100, 1024, 1008, 0);
          s.send(next.bytes, 40000);
          s.end();
          eq(s.captured.size(), 4, "frames");
          s.checkFrame(2, c, bare(512), 30000);
          s.checkFrame(3, next, bare(1024), 40000);
        });
  check("same header followed by a split packet",
        [&]
        {
          for (unsigned cut : {1u, 9u, 10u, 13u, 14u, 15u, 1007u})
          {
            Session s(CORE, PLAIN);
            feed(s);
            s.send({a.bytes.begin(), a.bytes.begin() + cut}, 40000);
            s.send({a.bytes.begin() + cut, a.bytes.end()}, 50000);
            s.end();
            eq(s.captured.size(), 4, "frames");
            s.checkFrame(2, c, bare(512), 30000);
            s.checkFrame(3, a, bare(512), 40000);
          }
        });
  check("an equal sized extension belongs to the pending packet",
        [&]
        {
          auto ext = synthetic(5, 48000, 512, 1008, 1008);
          Session s(CORE, PLAIN);
          feed(s);
          s.send({ext.bytes.begin() + 1008, ext.bytes.end()}, 40000);
          s.end();
          eq(s.captured.size(), 3, "frames");
          s.checkFrame(2, c, CORE, 30000);
        });
  check("no output from an incomplete extension after repeated headers",
        [&]
        {
          auto ext = synthetic(5, 48000, 512, 1008, 1008);
          for (unsigned cut = 1; cut < 1008; ++cut)
          {
            Session s(CORE, PLAIN);
            feed(s);
            s.send({ext.bytes.begin() + 1008, ext.bytes.begin() + 1008 + cut}, 40000);
            s.end();
            eq(s.captured.size(), 2, "partial extension");
          }
        });
  check("reset discards the held packet and its timestamp",
        [&]
        {
          Session s(CORE, PLAIN);
          feed(s);
          s.codec.Reset();
          s.send(b.bytes, 610000);
          s.end();
          eq(s.captured.size(), 3, "reset");
          s.checkFrame(2, b, bare(512), 610000);
        });
}

} // namespace

int main()
{
  basics();
  capabilities();
  boundaries();
  coded();
  edge();
  gaps();
  steady();
  std::printf("groups=%d failures=%d assertions=%d\n", groups, errors, assertions);
  return errors || groups != 73 ? 1 : 0;
}
