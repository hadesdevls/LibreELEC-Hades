// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Feed Hades the demuxer packets in memory. Check the IEC words, MAT payload,
// timing and channel samples through the actual TrueHD codec and packer.
#include "DVDStreamInfo.h"
#include "cores/AudioEngine/Utils/AEBitstreamPacker.h"
#include "cores/AudioEngine/Utils/PackerMAT.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.h"
#include "cores/VideoPlayer/DVDCodecs/DVDCodecs.h"
#include "utils/log.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavutil/crc.h>
}
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using Bytes = std::vector<uint8_t>;
constexpr auto TYPE = CAEStreamInfo::STREAM_TYPE_TRUEHD;
static bool endMessage(CDVDAudioCodec* m_pAudioCodec, AVCodecID id)
{
  CDVDStreamInfo m_streaminfo;
  m_streaminfo.codec = id;
  bool onlyPrioMsgs = false;
  (void)m_pAudioCodec;
  (void)m_streaminfo;
#include "end.inc"
  return onlyPrioMsgs;
}

struct Device : CProcessInfo
{
  bool raw = false;
  bool WantsRawPassthrough() override { return raw; }
  explicit Device(bool raw) : raw(raw) {}
};

struct Burst
{
  Bytes bytes;
  CAEStreamInfo info;
  double pts;
  double duration;
};
struct Sink
{
  Device device;
  CDVDAudioCodecPassthrough codec;
  std::vector<Burst> out;
  explicit Sink(bool raw = false) : device(raw), codec(device, TYPE)
  {
    CDVDStreamInfo hints;
    hints.codec = AV_CODEC_ID_TRUEHD;
    CDVDCodecOptions options;
    if (!codec.Open(hints, options))
      throw std::runtime_error("open");
  }
  bool next()
  {
    DVDAudioFrame f{};
    codec.GetData(f);
    if (!f.nb_frames)
      return false;
    out.push_back(
        {Bytes(f.data[0], f.data[0] + f.nb_frames), f.format.m_streamInfo, f.pts, f.duration});
    return true;
  }
  void drain()
  {
    for (size_t n = 0; n < 2000; ++n)
      if (!next())
        return;
    throw std::runtime_error("drain");
  }
  bool add(const Bytes& data, double pts)
  {
    DemuxPacket p;
    p.pData = const_cast<uint8_t*>(data.data());
    p.iSize = data.size();
    p.pts = pts;
    return codec.AddData(p);
  }
  void send(const Bytes& data, double pts)
  {
    if (!add(data, pts))
    {
      drain();
      if (!add(data, pts))
        throw std::runtime_error("retry");
    }
    drain();
  }
  bool end()
  {
    auto called = endMessage(&codec, AV_CODEC_ID_TRUEHD);
    drain();
    return called;
  }
};

static Bytes unit(unsigned id,
                  unsigned t,
                  unsigned bits = 0,
                  unsigned size = 128,
                  bool major = true,
                  int output = -1)
{
  static const auto table = []
  {
    std::array<AVCRC, 257> crc;
    if (av_crc_init(crc.data(), 0, 16, 0x2d, sizeof(crc)))
      throw std::runtime_error("crc");
    return crc;
  }();
  if ((size & 1) || size < 64 || size > 8190)
    throw std::runtime_error("input size");
  Bytes data(size, 0);
  data[0] = size >> 9;
  data[1] = size >> 1;
  data[2] = t >> 8;
  data[3] = t;
  if (major)
  {
    data[4] = 0xf8;
    data[5] = 0x72;
    data[6] = 0x6f;
    data[7] = 0xba;
    data[8] = bits << 4;
    data[11] = 1;
    data[20] = 0x10;
    auto checksum = av_crc(table.data(), 0, data.data() + 4, 24);
    data[30] = checksum;
    data[31] = checksum >> 8;
    if (output >= 0)
    {
      data[34] = 0xf1;
      data[35] = 0xea;
      data[36] = output >> 8;
      data[37] = output;
    }
  }
  else
  {
    uint8_t check = data[0] ^ data[1] ^ data[2] ^ data[3];
    data[0] |= (((check >> 4) ^ check ^ 0x0f) & 0x0f) << 4;
  }
  data[40] = 0xc9;
  data[41] = 0x4e;
  data[42] = 0x58;
  data[43] = 0x0c;
  data[44] = id >> 8;
  data[45] = id;
  std::fill(data.begin() + 46, data.end(), 0x81 + (id % 62));
  return data;
}

static std::vector<unsigned> ids(const Sink& s)
{
  static constexpr std::array<uint8_t, 4> marker{0xc9, 0x4e, 0x58, 0x0c};
  std::vector<unsigned> answer;
  for (const auto& frame : s.out)
  {
    const auto& b = frame.bytes;
    auto i = b.begin();
    while ((i = std::search(i, b.end(), marker.begin(), marker.end())) != b.end())
    {
      if (b.end() - i < 6)
        throw std::runtime_error("marker");
      answer.push_back(256 * i[4] + i[5]);
      i += 6;
    }
  }
  return answer;
}

static Bytes sequence(
    unsigned first, unsigned n, unsigned time = 0, unsigned bits = 0, unsigned size = 128)
{
  Bytes bytes;
  for (unsigned i = 0; i < n; ++i)
  {
    auto u = unit(first + i, time + i * (40 << (bits & 7)), bits, size, i % 16 == 0);
    bytes.insert(bytes.end(), u.begin(), u.end());
  }
  return bytes;
}

int groups = 0, failed = 0, checks = 0;
void require(bool cond, const std::string& what)
{
  ++checks;
  if (!cond)
    throw std::runtime_error(what);
}
template<typename F>
void run(const std::string& name, F f)
{
  ++groups;
  try
  {
    f();
    std::printf("PASS\t%s\n", name.c_str());
  }
  catch (const std::exception& e)
  {
    ++failed;
    std::printf("FAIL\t%s\t%s\n", name.c_str(), e.what());
  }
}
void closeTo(double got, double expected, const std::string& what)
{
  require(std::abs(got - expected) < 1e-5,
          what + " got " + std::to_string(got) + " expected " + std::to_string(expected));
}
void compareCount(size_t got, size_t want, const std::string& what)
{
  require(got == want, what + " got " + std::to_string(got) + " expected " + std::to_string(want));
}
std::vector<unsigned> range(unsigned first, unsigned n)
{
  std::vector<unsigned> v;
  for (unsigned i = 0; i < n; ++i)
    v.push_back(first + i);
  return v;
}

Bytes wirePayload(const Sink& s, unsigned rate)
{
  CAEBitstreamPacker pack;
  Bytes payload;
  for (const auto& frame : s.out)
  {
    auto packet = frame.bytes;
    auto info = frame.info;
    require(packet.size() == 61440 && info.m_type == TYPE && info.m_sampleRate == rate &&
                info.m_frameSize == 61440,
            "MAT format");
    pack.Pack(info, packet.data(), packet.size());
    const auto* wire = pack.GetBuffer();
    auto word = [&](size_t n) { return wire[n] + 256 * wire[n + 1]; };
    const unsigned carrier = rate % 44100 == 0 ? 176400 : 192000;
    require(pack.GetSize() == 61440 && pack.GetOutputRate(info) == carrier &&
                pack.GetOutputChannelMap(info).Count() == 8,
            "carrier");
    closeTo(frame.duration, 3840e6 / carrier, "burst duration");
    require(word(0) == 0xf872 && word(2) == 0x4e1f && word(4) == 0x16 && word(6) == 61424,
            "IEC header");
    for (unsigned i = 8; i < 61440; ++i)
    {
      if (packet[i] != wire[i ^ 1])
        throw std::runtime_error("word order");
      if ((i >= 28 && i < 30716) || (i >= 30728 && i < 61416))
        payload.push_back(wire[i ^ 1]);
    }
    require(packet[8] == 7 && packet[9] == 0x9e && packet[30716] == 0xc3 && packet[30717] == 0xc1 &&
                packet[61416] == 0xc3 && packet[61417] == 0xc2 && packet[61430] == 0x97 &&
                packet[61431] == 0x11,
            "MAT markers");
  }
  return payload;
}

std::vector<Bytes> recovered(const Bytes& payload, const std::vector<Bytes>& input)
{
  std::vector<Bytes> output;
  auto at = payload.begin();
  for (const auto& bytes : input)
  {
    auto start = std::search(at, payload.end(), bytes.begin(), bytes.end());
    require(start != payload.end(), "missing unit " + std::to_string(output.size()));
    require(std::all_of(at, start, [](uint8_t x) { return !x; }), "foreign bytes");
    at = start + bytes.size();
    output.emplace_back(start, at);
  }
  require(std::all_of(at, payload.end(), [](uint8_t x) { return !x; }), "tail");
  return output;
}

void ordinary()
{
  for (unsigned bits : {0u, 1u, 2u, 8u, 9u, 10u})
  {
    const unsigned base = (bits & 8) ? 44100 : 48000;
    const unsigned rate = base << (bits & 7);
    const double period = 40e6 / base;
    for (unsigned n : {1u, 23u, 24u, 25u, 48u, 49u})
      run("EOF " + std::to_string(rate) + " units=" + std::to_string(n),
          [&]
          {
            Sink s;
            std::vector<Bytes> units;
            for (unsigned i = 0; i < n; ++i)
            {
              units.push_back(unit(i, 65520 + i * (40 << (bits & 7)), bits, 128, i % 16 == 0));
              s.send(units.back(), 200000 + i * period);
            }
            for (int i = 0; i < 4; ++i)
              s.drain();
            compareCount(s.out.size(), (n - 1) / 24, "before EOF");
            s.end();
            compareCount(s.out.size(), (n + 23) / 24, "EOF");
            s.end();
            compareCount(s.out.size(), (n + 23) / 24, "second EOF");
            for (unsigned i = 0; i < s.out.size(); ++i)
              closeTo(s.out[i].pts, 200000 + i * 24 * period, "burst time");
            recovered(wirePayload(s, rate), units);
          });
  }
  for (unsigned n : {24u, 49u, 621u})
    run("joined " + std::to_string(n),
        [=]
        {
          Sink s;
          s.send(sequence(1, n), 600000);
          s.end();
          compareCount(s.out.size(), (n + 23) / 24, "joined frames");
          require(ids(s) == range(1, n), "joined units");
          for (unsigned i = 0; i < s.out.size(); ++i)
            closeTo(s.out[i].pts, 600000 + i * 20000, "joined time");
          require(s.codec.GetBufferSize() == 0, "joined leftovers");
        });
  run("groups after priority event",
      []
      {
        Sink s;
        require(s.add(sequence(1, 621), 34000), "first block");
        require(s.next(), "first burst");
        auto last = sequence(622, 3, 621 * 40);
        require(!s.add(last, 464000), "overwrite");
        s.drain();
        s.send(last, 464000);
        s.end();
        require(ids(s) == range(1, 624), "retry order");
      });
  run("incomplete final unit",
      []
      {
        auto a = sequence(9, 1, 960);
        for (unsigned i = 1; i < a.size(); ++i)
        {
          Sink s;
          s.send(sequence(100, 24), 100000);
          s.send({a.begin(), a.begin() + i}, 120000);
          s.end();
          require(ids(s) == range(100, 24), "partial " + std::to_string(i));
        }
      });
  run("last large unit split",
      []
      {
        auto first = sequence(1, 23);
        auto a = unit(24, 23 * 40, 0, 3584);
        auto all = first;
        all.insert(all.end(), a.begin(), a.end());
        std::vector<Bytes> units;
        for (unsigned i = 0; i < 23; ++i)
          units.push_back(unit(i + 1, i * 40, 0, 128, i % 16 == 0));
        units.push_back(a);
        for (unsigned cut : {1u, 8u, 31u, 32u, 100u, 2943u, 2944u, 2945u, 4000u, 6527u})
        {
          Sink s;
          s.send({all.begin(), all.begin() + cut}, 0);
          s.send({all.begin() + cut, all.end()}, DVD_NOPTS_VALUE);
          s.end();
          compareCount(s.out.size(), 2, "final split");
          recovered(wirePayload(s, 48000), units);
          closeTo(s.out[1].pts, 20000, "continuation");
        }
      });
}

void jumps()
{
  run("three periods before next input",
      []
      {
        Sink s;
        s.send(unit(1, 0), 1e6);
        require(s.add(unit(2, 3000), 1062500), "input");
        require(s.next(), "first");
        require(!s.add(unit(3, 3040), 1063333), "take pending first");
        s.drain();
        compareCount(s.out.size(), 3, "full periods");
        for (unsigned i = 0; i < 3; ++i)
          closeTo(s.out[i].pts, 1e6 + i * 20000, "padding time");
        s.send(unit(3, 3040), 1063333);
        s.end();
        compareCount(s.out.size(), 4, "with end");
        require(ids(s) == range(1, 3), "period order");
        recovered(wirePayload(s, 48000), {unit(1, 0), unit(2, 3000), unit(3, 3040)});
      });
  run("bounded fill and drain",
      []
      {
        Sink s;
        for (unsigned i = 0; i < 257; ++i)
        {
          s.send(unit(i, i * 3840), 1e6 + i * 80000);
          compareCount(s.out.size(), i * 4, "ready");
        }
        s.end();
        compareCount(s.out.size(), 1025, "finish");
        require(ids(s) == range(0, 257), "drain order");
      });
  for (unsigned bits : {0u, 1u, 2u, 8u, 9u, 10u})
    run("new major bits=" + std::to_string(bits),
        [=]
        {
          Sink s;
          const unsigned step = 40 << (bits & 7);
          const double duration = 40e6 / ((bits & 8) ? 44100 : 48000);
          s.send(unit(1, 0, bits), 1e6);
          for (unsigned i = 0; i < 25; ++i)
            s.send(unit(500 + i, (150 + i) * step, bits, 128, i % 16 == 0), 3e6 + i * duration);
          compareCount(s.out.size(), 1, "first burst");
          require(ids(s) == range(500, 24), "first major");
          closeTo(s.out.front().pts, 3e6, "new time");
        });
  run("unstamped after internal reset",
      []
      {
        Sink s;
        s.send(unit(1, 0), 123000);
        for (unsigned i = 0; i < 25; ++i)
          s.send(unit(500 + i, 6000 + i * 40), DVD_NOPTS_VALUE);
        compareCount(s.out.size(), 1, "first without time");
        require(ids(s) == range(500, 24), "new units");
        require(s.out[0].pts == DVD_NOPTS_VALUE, "old clock");
      });
  run("new minor waits for major",
      []
      {
        Sink s;
        s.send(unit(1, 0), 123000);
        for (unsigned i = 0; i < 12; ++i)
          s.send(unit(400 + i, 6000 + i * 40, 0, 128, false), DVD_NOPTS_VALUE);
        for (unsigned i = 0; i < 25; ++i)
          s.send(unit(500 + i, 6480 + i * 40, 0, 128, i % 16 == 0), 800000 + i * 1e6 / 1200);
        require(ids(s) == range(500, 24), "resync");
        closeTo(s.out[0].pts, 800000, "new major");
      });
  run("explicit flush",
      []
      {
        for (unsigned pending : {0u, 1u, 23u, 24u, 25u})
        {
          Sink s;
          if (pending)
            s.add(sequence(10, pending), 1e6);
          s.codec.Reset();
          for (unsigned i = 0; i < 25; ++i)
            s.send(unit(500 + i, 6000 + i * 40, 0, 128, i % 16 == 0), 2e6 + i * 1e6 / 1200);
          require(ids(s) == range(500, 24), "flush first");
          closeTo(s.out[0].pts, 2e6, "flush time");
        }
      });
  run("pause and unconfirmed end",
      []
      {
        Sink s;
        s.send(sequence(99, 23), 1e6);
        for (int i = 0; i < 12; ++i)
          s.drain();
        require(s.out.empty(), "pause");
        s.send(unit(122, 920), 1e6 + 23e6 / 1200);
        require(s.out.empty(), "wait for next");
        s.send(unit(123, 960), 1020000);
        require(ids(s) == range(99, 24), "resume");
        s.codec.Reset();
        s.end();
        require(ids(s) == range(99, 24), "no stale tail");
      });
  run("RAW remains in complete groups of 24",
      []
      {
        Sink s(true);
        for (unsigned i = 0; i < 49; ++i)
          s.send(unit(i, 40 * i), 13000 + i * 1e6 / 1200);
        s.end();
        compareCount(s.out.size(), 2, "RAW count");
        require(ids(s) == range(0, 48), "RAW sequence");
        closeTo(s.out[1].pts, 33000, "RAW time");
      });
}

void direct()
{
  run("retry after reading without loss",
      []
      {
        CPackerMAT pack;
        auto first = unit(1, 0);
        auto next = unit(2, 3840);
        auto third = unit(3, 3880);
        require(pack.TryPackTrueHD(first.data(), first.size(), 1), "first");
        require(pack.TryPackTrueHD(next.data(), next.size(), 2), "second");
        for (unsigned i = 0; i < 4; ++i)
        {
          require(pack.HasOutput(), "ready");
          require(!pack.TryPackTrueHD(third.data(), third.size(), 3), "must retry");
          CPackerMAT::SFrameStart start;
          auto bytes = pack.GetOutputFrame(&start);
          require(bytes.size() == 61440 && start.unit == (i ? -1 : 1), "period");
        }
        require(!pack.HasOutput(), "drained");
        require(pack.TryPackTrueHD(third.data(), third.size(), 3), "retry");
        pack.Finish();
        pack.Finish();
        CPackerMAT::SFrameStart start;
        auto bytes = pack.GetOutputFrame(&start);
        require(start.unit == 2 && !pack.HasOutput(), "only once");
        require(std::search(bytes.begin(), bytes.end(), third.begin(), third.end()) != bytes.end(),
                "retried unit");
      });
  run("clear pending bursts on reset",
      []
      {
        CPackerMAT pack;
        for (unsigned i = 0; i < 2; ++i)
        {
          auto u = unit(i, i * 3840);
          require(pack.TryPackTrueHD(u.data(), u.size(), i), "accepted");
        }
        require(pack.HasOutput(), "ready");
        pack.Reset();
        pack.Finish();
        require(!pack.HasOutput() && pack.GetOutputFrame().empty(), "discard");
      });
  run("time window and skipped bytes",
      []
      {
        AE::CTrueHDTimes t;
        t.AddPacket(128 * 1000, 0.42);
        for (int i = 0; i < 450; ++i)
        {
          auto u = t.AddUnit(i * 128, 128, 1.0 / 1200);
          closeTo(t.TimeOf(u).value_or(-1), 0.42 + i / 1200.0, "anchor");
        }
        for (int i = 451; i < 850; ++i)
        {
          auto u = t.AddUnit(i * 128, 128, 1.0 / 1200);
          require(!t.TimeOf(u), "skipped bytes");
        }
      });
  for (unsigned bits : {0u, 1u, 2u, 8u, 9u, 10u})
    run("seamless branch bits=" + std::to_string(bits),
        [=]
        {
          Sink s;
          unsigned step = 40 << (bits & 7);
          auto a = unit(1, 0, bits, 128, true, step * 2);
          auto b = unit(2, step, bits, 128, true, step * 2);
          s.send(a, 1e6);
          s.send(b, DVD_NOPTS_VALUE);
          s.end();
          compareCount(s.out.size(), 1, "branch");
          require(ids(s) == range(1, 2), "branch tags");
          const auto& mat = s.out[0].bytes;
          auto start = std::search(mat.begin(), mat.end(), b.begin(), b.end());
          compareCount(start - mat.begin(), 5128, "one slot carried");
        });
}

void edges()
{
  for (unsigned bits : {0u, 1u, 2u, 8u, 9u, 10u})
    run("five-period boundary bits=" + std::to_string(bits),
        [=]
        {
          for (unsigned over : {0u, 1u})
          {
            Sink s;
            const unsigned tick = (4802 << (bits & 7)) + over;
            auto a = unit(1, 0, bits, 108);
            auto b = unit(2, tick, bits);
            s.send(a, 1e6);
            s.send(b, 2e6);
            compareCount(s.out.size(), over ? 0 : 5, "before end");
            s.end();
            compareCount(s.out.size(), over ? 1 : 6, "padding limit");
            require(ids(s) == (over ? range(2, 1) : range(1, 2)), "carry or restart");
            if (over)
              closeTo(s.out[0].pts, 2e6, "first after reset");
          }
        });
  run("six bursts and a continuation",
      []
      {
        Sink s;
        std::vector<Bytes> units;
        for (unsigned i = 0; i < 24; ++i)
        {
          units.push_back(unit(i, 40 * i, 0, i == 23 ? 2496 : 128));
          s.send(units.back(), i * 1e6 / 1200);
        }
        units.push_back(unit(24, 23 * 40 + 4839));
        s.send(units.back(), 120000);
        compareCount(s.out.size(), 6, "ready");
        s.end();
        compareCount(s.out.size(), 7, "continuation");
        recovered(wirePayload(s, 48000), units);
      });
  run("end with pending complete bursts",
      []
      {
        Sink s;
        require(s.add(sequence(1, 621), 100000), "large input");
        require(s.next(), "first before EOF");
        s.end();
        compareCount(s.out.size(), 26, "EOF with backlog");
        require(ids(s) == range(1, 621), "backlog order");
        s.end();
        compareCount(s.out.size(), 26, "no second tail");
      });
  run("end interrupted by priority event",
      []
      {
        Sink s;
        s.send(sequence(1, 23), 1e6);
        require(endMessage(&s.codec, AV_CODEC_ID_TRUEHD), "end");
        auto next = sequence(100, 24);
        require(!s.add(next, 2e6), "pending tail");
        s.drain();
        require(ids(s) == range(1, 23), "old tail");
        s.send(next, 2e6);
        s.end();
        compareCount(s.out.size(), 2, "two tracks");
        closeTo(s.out[1].pts, 2e6, "next time");
      });
  run("old partial prefix at end",
      []
      {
        Sink s;
        s.send(sequence(1, 23), 1e6);
        auto truncated = unit(24, 23 * 40);
        truncated.resize(49);
        s.send(truncated, 1e6 + 23e6 / 1200);
        s.end();
        compareCount(s.out.size(), 1, "first");
        require(s.codec.GetBufferSize() == 0, "partial bytes");
        s.send(sequence(300, 24), DVD_NOPTS_VALUE);
        s.end();
        compareCount(s.out.size(), 2, "second");
        require(s.out[1].pts == DVD_NOPTS_VALUE, "stale time");
        auto expected = range(1, 23);
        auto another = range(300, 24);
        expected.insert(expected.end(), another.begin(), another.end());
        require(ids(s) == expected, "both tracks");
      });
  run("unstamped next track",
      []
      {
        Sink s;
        s.send(sequence(1, 23), 1e6);
        s.end();
        s.send(sequence(500, 24), DVD_NOPTS_VALUE);
        s.end();
        compareCount(s.out.size(), 2, "second");
        require(s.out[1].pts == DVD_NOPTS_VALUE, "stale time");
      });
}

template<typename T, void (*free)(T**)>
struct Owner
{
  void operator()(T* p) const { free(&p); }
};
using Context = std::unique_ptr<AVCodecContext, Owner<AVCodecContext, avcodec_free_context>>;
using Frame = std::unique_ptr<AVFrame, Owner<AVFrame, av_frame_free>>;
using Packet = std::unique_ptr<AVPacket, Owner<AVPacket, av_packet_free>>;

int16_t voice(int i, int c, int rate)
{
  const double angle = 6.283185307179586 * (240 + 137 * c) * i / rate;
  return static_cast<int16_t>(std::lround(15000 * std::sin(angle) + 400 * std::cos(0.77 * angle)));
}

std::vector<Bytes> encode(int rate, int channels, int units)
{
  auto codec = avcodec_find_encoder(AV_CODEC_ID_TRUEHD);
  require(codec, "encoder");
  Context cx(avcodec_alloc_context3(codec));
  Frame f(av_frame_alloc());
  Packet p(av_packet_alloc());
  require(cx && f && p, "encoder storage");
  cx->thread_count = 1;
  cx->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
  cx->sample_rate = rate;
  cx->sample_fmt = AV_SAMPLE_FMT_S16P;
  if (channels == 2)
    cx->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
  else
    cx->ch_layout = AV_CHANNEL_LAYOUT_5POINT1;
  cx->time_base = {1, rate};
  require(avcodec_open2(cx.get(), codec, nullptr) == 0, "open encoder");
  f->format = cx->sample_fmt;
  f->sample_rate = rate;
  f->nb_samples = cx->frame_size;
  require(av_channel_layout_copy(&f->ch_layout, &cx->ch_layout) == 0 &&
              av_frame_get_buffer(f.get(), 0) == 0,
          "frame");
  std::vector<Bytes> encoded;
  for (int k = 0; k <= units; ++k)
  {
    if (k < units)
    {
      require(av_frame_make_writable(f.get()) == 0, "writable");
      for (int c = 0; c < channels; ++c)
      {
        auto* samples = reinterpret_cast<int16_t*>(f->data[c]);
        for (int i = 0; i < f->nb_samples; ++i)
          samples[i] = voice(k * f->nb_samples + i, c, rate);
      }
      f->pts = k * f->nb_samples;
    }
    require(avcodec_send_frame(cx.get(), k < units ? f.get() : nullptr) == 0, "encode");
    int r;
    while ((r = avcodec_receive_packet(cx.get(), p.get())) == 0)
    {
      encoded.emplace_back(p->data, p->data + p->size);
      av_packet_unref(p.get());
    }
    require(r == (k < units ? AVERROR(EAGAIN) : AVERROR_EOF), "output");
  }
  compareCount(encoded.size(), units, "encoded count");
  return encoded;
}

void decode(int rate, int channels, const std::vector<Bytes>& units)
{
  auto codec = avcodec_find_decoder(AV_CODEC_ID_TRUEHD);
  require(codec, "decoder");
  Context cx(avcodec_alloc_context3(codec));
  Frame f(av_frame_alloc());
  Packet p(av_packet_alloc());
  require(cx && f && p, "decoder storage");
  cx->thread_count = 1;
  require(avcodec_open2(cx.get(), codec, nullptr) == 0, "open decoder");
  int n = 0;
  for (size_t k = 0; k <= units.size(); ++k)
  {
    if (k < units.size())
    {
      require(av_new_packet(p.get(), units[k].size()) == 0, "allocate");
      std::copy(units[k].begin(), units[k].end(), p->data);
    }
    require(avcodec_send_packet(cx.get(), k < units.size() ? p.get() : nullptr) == 0, "decode");
    av_packet_unref(p.get());
    int r;
    while ((r = avcodec_receive_frame(cx.get(), f.get())) == 0)
    {
      const auto format = static_cast<AVSampleFormat>(f->format);
      bool planar = av_sample_fmt_is_planar(format);
      auto packed = av_get_packed_sample_fmt(format);
      require((packed == AV_SAMPLE_FMT_S16 || packed == AV_SAMPLE_FMT_S32) &&
                  f->sample_rate == rate && f->ch_layout.nb_channels == channels,
              "PCM");
      for (int c = 0; c < channels; ++c)
      {
        auto* data = f->data[planar ? c : 0];
        for (int i = 0; i < f->nb_samples; ++i)
        {
          int offset = planar ? i : i * channels + c;
          int sample = packed == AV_SAMPLE_FMT_S16 ? reinterpret_cast<int16_t*>(data)[offset]
                                                   : reinterpret_cast<int32_t*>(data)[offset];
          const int scale = packed == AV_SAMPLE_FMT_S16 ? 1 : 65536;
          if (sample != voice(n + i, c, rate) * scale)
            throw std::runtime_error("sample " + std::to_string(n + i) + " channel " +
                                     std::to_string(c));
        }
      }
      n += f->nb_samples;
      av_frame_unref(f.get());
    }
    require(r == (k < units.size() ? AVERROR(EAGAIN) : AVERROR_EOF), "samples");
  }
  compareCount(n, units.size() * 40 * rate / (rate % 48000 == 0 ? 48000 : 44100), "PCM samples");
}

void tones()
{
  for (int rate : {44100, 48000, 88200, 96000, 176400, 192000})
    for (int channels : {2, 6})
      run("lossless " + std::to_string(rate) + " channels=" + std::to_string(channels),
          [=]
          {
            auto input = encode(rate, channels, 64);
            Sink s;
            const double tick = 40e6 / (rate % 48000 == 0 ? 48000 : 44100);
            for (size_t i = 0; i < input.size(); ++i)
              s.send(input[i], 1e6 + tick * i);
            compareCount(s.out.size(), 2, "lossless before end");
            s.end();
            compareCount(s.out.size(), 3, "lossless finish");
            for (unsigned i = 0; i < 3; ++i)
              closeTo(s.out[i].pts, 1e6 + tick * 24 * i, "lossless time");
            decode(rate, channels, recovered(wirePayload(s, rate), input));
          });
}
} // namespace
int main()
{
  ordinary();
  jumps();
  direct();
  edges();
  tones();
  std::printf("groups=%d failures=%d checks=%d\n", groups, failed, checks);
  return failed ? 1 : 0;
}
