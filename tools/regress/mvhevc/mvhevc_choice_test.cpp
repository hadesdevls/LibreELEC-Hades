// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What Kodi decides of an HEVC track of two views (MV-HEVC), xbmc/cores/VideoPlayer/MultiviewChoice.h, against
// the ITU-T MV-HEVC conformance streams (H.265.1) and records made of them:
//   - MvHevcSecondLayer() on each stream as it is (units behind start codes) and on an 'hvcC' record made of its
//     parameter sets (with those of the second layer appended, as FFmpeg appends 'lhvC'): the layer of the second
//     view for the streams of two views (A to F), nothing for those of three views and more (G, H, I), nothing
//     where the record lacks the second layer's SPS or PPS, nothing for a set of one layer, of another scalability,
//     or cut short;
//   - the eye of the base view by the container and by the stream, Dolby Vision profile 20 kept to one view,
//     TwoViews() as a whole, and Paced(): the processor that does not keep up; Worked(): the same, found sooner by
//     the work of the decoder (two windows in a row under nine tenths of the rate of the video, after a skip);
//     WhoHoldsBack(): whether it is the decoder, the copies or the drawing that a playback waits for, and only the
//     decoder is left for it; PaceAfterFlush(): found also where the sound jumps before two whole windows, as WorkAfterFlush();
//     CPairPace: one of every so many pictures, always at the same distance, where the graphics card does not come to
//     draw them all, and every one of them wherever else;
//   - the private data of files that FFmpeg wrote and read back (an MP4 with 'lhvC', a Matroska file made of it):
//     the layer of the second view, or nothing;
//   - the parameter sets of the second view looked for in packets (LookInPacket(), HvccWithSets()), the choice of
//     NVIDIA's decoder (NvidiaDriverSeries(), NvdecForTwoViews()) and the disparity adjustment (LeftEyeShift());
//   - the graphics card's decoder for the base view (HybridBaseForTwoViews(), by default only where the
//     processor alone does not keep up, the processor's path of 1.2.2 everywhere else), how a stream that does not keep
//     up goes on by what a pair took with it and without (AfterSlow()), and what Kodi does with what each picture of the decoder says of its base view (HybridSaw());
//   - a track of which one eye is decoded: a 2D video where the container says that its eyes are laced (OneViewIs2D()).
// usage: mvhevc_choice_test <folder of MVHEVCS_*.bit> [<private data file> <layer|none>]...
// Prints FAIL lines and "N checks, M failed".
#include "MultiviewChoice.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace KODI::MULTIVIEW;

static int checks = 0, failed = 0;
#define CHECK(cond, ...) \
  do \
  { \
    ++checks; \
    if (!(cond)) \
    { \
      ++failed; \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__); \
      std::printf("\n"); \
    } \
  } while (0)

using Bytes = std::vector<uint8_t>;

static Bytes Read(const std::string& path)
{
  std::ifstream f(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

//! the NAL units of an Annex B stream, without their start codes
static std::vector<Bytes> Units(const Bytes& s)
{
  std::vector<Bytes> out;
  DETAIL::ForEachHevcNal(s.data(), s.size(),
                         [&](const uint8_t* nal, size_t size) { out.emplace_back(nal, nal + size); });
  return out;
}

//! an 'hvcC' record of the parameter sets (VPS, SPS, PPS in three arrays, every layer), as FFmpeg's mov demuxer
//! gives it once it appended 'lhvC'; keep(type, layer) says which units go in
template<typename Keep>
static Bytes Record(const std::vector<Bytes>& units, Keep keep)
{
  Bytes r(23, 0);
  r[0] = 1;
  r[21] = 0x0f; // lengthSizeMinusOne 3
  uint8_t arrays = 0;
  for (int type : {32, 33, 34})
  {
    std::vector<const Bytes*> sel;
    for (const Bytes& u : units)
    {
      const auto h = DETAIL::HevcNalHeader(u.data(), u.size());
      if (h.type == type && keep(h.type, h.layer))
        sel.push_back(&u);
    }
    if (sel.empty())
      continue;
    ++arrays;
    r.push_back(static_cast<uint8_t>(0x80 | type));
    r.push_back(static_cast<uint8_t>(sel.size() >> 8));
    r.push_back(static_cast<uint8_t>(sel.size()));
    for (const Bytes* u : sel)
    {
      r.push_back(static_cast<uint8_t>(u->size() >> 8));
      r.push_back(static_cast<uint8_t>(u->size()));
      r.insert(r.end(), u->begin(), u->end());
    }
  }
  r[22] = arrays;
  return r;
}

static const Bytes* FirstOf(const std::vector<Bytes>& units, int type, int layer)
{
  for (const Bytes& u : units)
  {
    const auto h = DETAIL::HevcNalHeader(u.data(), u.size());
    if (h.type == type && h.layer == layer)
      return &u;
  }
  return nullptr;
}

//! a VPS changed at a bit of its RBSP (the header of two bytes left as it is), with the emulation prevention of
//! the result written again
static Bytes WithBit(const Bytes& vps, size_t bit, int value)
{
  // the RBSP bytes
  Bytes rbsp;
  {
    unsigned int zeros = 0;
    for (size_t i = 2; i < vps.size(); ++i)
    {
      if (zeros >= 2 && vps[i] == 3)
      {
        zeros = 0;
        continue;
      }
      rbsp.push_back(vps[i]);
      zeros = vps[i] == 0 ? zeros + 1 : 0;
    }
  }
  if (value)
    rbsp[bit / 8] |= static_cast<uint8_t>(0x80 >> (bit % 8));
  else
    rbsp[bit / 8] &= static_cast<uint8_t>(~(0x80 >> (bit % 8)));
  Bytes out(vps.begin(), vps.begin() + 2);
  unsigned int zeros = 0;
  for (uint8_t b : rbsp)
  {
    if (zeros >= 2 && b <= 3)
    {
      out.push_back(3);
      zeros = 0;
    }
    out.push_back(b);
    zeros = b == 0 ? zeros + 1 : 0;
  }
  return out;
}

static void Streams(const std::string& dir)
{
  struct Case
  {
    const char* name;
    std::optional<int> layer;
  };
  const Case cases[] = {{"A", 1}, {"B", 1}, {"C", 1}, {"D", 1}, {"E", 1}, {"F", 1},
                        {"G", std::nullopt}, {"H", std::nullopt}, {"I", std::nullopt}};
  for (const Case& c : cases)
  {
    const Bytes s = Read(dir + "/MVHEVCS_" + c.name + ".bit");
    CHECK(!s.empty(), "MVHEVCS_%s.bit not read", c.name);
    if (s.empty())
      continue;
    const auto annexB = MvHevcSecondLayer(s.data(), s.size());
    CHECK(annexB == c.layer, "%s as a stream: layer %d, expected %d", c.name, annexB ? *annexB : -1,
          c.layer ? *c.layer : -1);
    const auto units = Units(s);
    const Bytes all = Record(units, [](int, int) { return true; });
    const auto rec = MvHevcSecondLayer(all.data(), all.size());
    CHECK(rec == c.layer, "%s as a record: layer %d, expected %d", c.name, rec ? *rec : -1,
          c.layer ? *c.layer : -1);
    CHECK(MvHevcDeclared(all.data(), all.size()) == c.layer.has_value(), "%s: declared", c.name);
    if (!c.layer)
      continue;
    // the base layer's sets alone (a Matroska file of a muxer that keeps those only): declared, not decodable
    const Bytes base = Record(units, [](int type, int layer) { return type == 32 || layer == 0; });
    CHECK(!MvHevcSecondLayer(base.data(), base.size()), "%s: base sets only taken", c.name);
    CHECK(MvHevcDeclared(base.data(), base.size()), "%s: base sets only, not declared", c.name);
    const Bytes noPps = Record(units, [](int type, int layer) { return type != 34 || layer == 0; });
    CHECK(!MvHevcSecondLayer(noPps.data(), noPps.size()), "%s: without the second PPS taken", c.name);
    const Bytes noSps = Record(units, [](int type, int layer) { return type != 33 || layer == 0; });
    CHECK(!MvHevcSecondLayer(noSps.data(), noSps.size()), "%s: without the second SPS taken", c.name);
    // cut short anywhere: never more than the whole says, never a read beyond
    for (size_t n = 0; n < all.size(); n += 7)
    {
      const auto cut = MvHevcSecondLayer(all.data(), n);
      CHECK(!cut, "%s: a record cut at %zu taken", c.name, n);
    }
    // the VPS: one layer; another scalability; no extension
    const Bytes* vps = FirstOf(units, 32, 0);
    CHECK(vps != nullptr, "%s: no VPS", c.name);
    if (!vps)
      continue;
    CHECK(DETAIL::SecondViewLayerOfVps(vps->data(), vps->size()) == 1, "%s: VPS", c.name);
    // vps_max_layers_minus1 is bits 6..11 of the RBSP: 1 -> 0
    const Bytes oneLayer = WithBit(*vps, 11, 0);
    CHECK(!DETAIL::SecondViewLayerOfVps(oneLayer.data(), oneLayer.size()), "%s: one layer taken", c.name);
    // ... 1 -> 2: three layers (FFmpeg decodes two at most)
    const Bytes threeLayers = WithBit(WithBit(*vps, 11, 0), 10, 1);
    CHECK(!DETAIL::SecondViewLayerOfVps(threeLayers.data(), threeLayers.size()), "%s: three layers taken",
          c.name);
    // vps_base_layer_internal_flag (bit 4) off
    const Bytes external = WithBit(*vps, 4, 0);
    CHECK(!DETAIL::SecondViewLayerOfVps(external.data(), external.size()), "%s: external base taken",
          c.name);
    // the whole VPS cut short
    for (size_t n = 2; n < vps->size(); ++n)
      CHECK(!DETAIL::SecondViewLayerOfVps(vps->data(), n) ||
                DETAIL::SecondViewLayerOfVps(vps->data(), n) == 1,
            "%s: a VPS cut at %zu read as another layer", c.name, n);
  }
}

//! the bit of scalability_mask_flag[1] in the VPS of A, found by reading it as SecondViewLayerOfVps() does
static void Scalability(const std::string& dir)
{
  const Bytes s = Read(dir + "/MVHEVCS_A.bit");
  const auto units = Units(s);
  const Bytes* vps = FirstOf(units, 32, 0);
  if (!vps)
    return;
  // every single bit of the RBSP flipped in turn: whatever the set then says, the answer is the layer 1 or
  // nothing (never another layer from a field read wrong), and a flip of a mask bit other than multiview
  // gives nothing
  int answers1 = 0, nothing = 0;
  DETAIL::Rbsp all(vps->data(), vps->size(), 2);
  size_t bits = 0;
  while (true)
  {
    all.Bits(1);
    if (!all.Ok())
      break;
    ++bits;
  }
  for (size_t b = 0; b < bits; ++b)
  {
    DETAIL::Rbsp at(vps->data(), vps->size(), 2);
    at.Skip(b);
    const int was = static_cast<int>(at.Bits(1));
    const Bytes v = WithBit(*vps, b, !was);
    const auto r = DETAIL::SecondViewLayerOfVps(v.data(), v.size());
    if (!r)
      ++nothing;
    else if (*r == 1)
      ++answers1;
  }
  CHECK(nothing > 0, "no single flipped bit of the VPS refuses it");
  CHECK(answers1 + nothing <= static_cast<int>(bits), "count");
  std::printf("vps of A: %zu bits; a flip of one gives layer 1 %d times, nothing %d times, another layer %d "
              "times\n",
              bits, answers1, nothing, static_cast<int>(bits) - answers1 - nothing);
}

static void Eyes()
{
  using CL = ContainerLayout;
  CHECK(BaseEyeOfHevcContainer(CL::NONE, false, "") == BaseEye::LEFT, "nothing: left");
  CHECK(BaseEyeOfHevcContainer(CL::NONE, false, "block_rl") == BaseEye::RIGHT, "block_rl: right");
  CHECK(!BaseEyeOfHevcContainer(CL::NONE, false, "left_right"), "a layout in the picture taken");
  CHECK(BaseEyeOfHevcContainer(CL::TWO_VIEWS, false, "") == BaseEye::LEFT, "stri both: left");
  CHECK(BaseEyeOfHevcContainer(CL::TWO_VIEWS, true, "") == BaseEye::RIGHT, "stri reversed: right");
  CHECK(!BaseEyeOfHevcContainer(CL::ONE_EYE, false, ""), "one eye taken");
  CHECK(!BaseEyeOfHevcContainer(CL::OTHER, false, ""), "side by side taken");
  CHECK(EyeOfBaseView(BaseEye::LEFT, PictureEye::RIGHT) == BaseEye::RIGHT, "the stream not believed");
  CHECK(EyeOfBaseView(BaseEye::RIGHT, PictureEye::LEFT) == BaseEye::LEFT, "the stream not believed");
  CHECK(EyeOfBaseView(BaseEye::RIGHT, PictureEye::UNSAID) == BaseEye::RIGHT, "the container not kept");
  CHECK(EyeOfBaseView(BaseEye::LEFT, PictureEye::UNSAID) == BaseEye::LEFT, "the container not kept");
  CHECK(KeptToOneView(20, 0), "profile 20.0 not kept to one view");
  CHECK(!KeptToOneView(20, 0, true), "profile 20.0 kept to one view where it is rebuilt in 3D");
  CHECK(!KeptToOneView(20, 4, true) && !KeptToOneView(5, 0, true), "rebuilt in 3D: another kept");
  CHECK(!KeptToOneView(20, 4), "profile 20.4 kept to one view");
  CHECK(!KeptToOneView(5, 0), "profile 5 kept");
  CHECK(!KeptToOneView(0, 0), "no Dolby Vision kept");
}

static void Tracks(const std::string& dir)
{
  const Bytes s = Read(dir + "/MVHEVCS_A.bit");
  const Bytes rec = Record(Units(s), [](int, int) { return true; });
  Track t;
  t.hevc = true;
  t.allowed = true;
  t.decoder = true;
  t.extradata = rec.data();
  t.extradataSize = rec.size();
  CHECK(TwoViews(t) == BaseEye::LEFT, "A: not two views");
  t.layout = ContainerLayout::TWO_VIEWS;
  t.inverted = true;
  CHECK(TwoViews(t) == BaseEye::RIGHT, "A reversed");
  t.inverted = false;
  Track u = t;
  u.allowed = false;
  CHECK(!TwoViews(u), "not allowed, taken");
  u = t;
  u.decoder = false;
  CHECK(!TwoViews(u), "no decoder, taken");
  u = t;
  u.hevc = false;
  CHECK(!TwoViews(u), "not HEVC, taken");
  u = t;
  u.dvProfile = 20;
  u.dvCompatibility = 0;
  CHECK(!TwoViews(u), "profile 20.0 taken as two views");
  u.rebuiltIn3D = true;
  CHECK(TwoViews(u) == BaseEye::LEFT, "profile 20.0 not two views where it is rebuilt in 3D");
  u.rebuiltIn3D = false;
  u.dvCompatibility = 4;
  CHECK(TwoViews(u) == BaseEye::LEFT, "profile 20.4 not two views");
  u = t;
  u.layout = ContainerLayout::OTHER;
  CHECK(!TwoViews(u), "a layout in the picture taken");
  // an H.264 track with this data is not MVC
  u = t;
  u.hevc = false;
  u.h264 = true;
  CHECK(!TwoViews(u), "HEVC data taken as MVC");
}

static void Pacing()
{
  // a processor that keeps up: never
  {
    Pace p;
    bool gave = false;
    for (int i = 0; i < 100000; ++i)
      gave = gave || Paced(p, false, true);
    CHECK(!gave, "given up while keeping up");
  }
  // always late: after the grace and two windows, not before
  {
    Pace p;
    int at = -1;
    for (int i = 0; i < 1000 && at < 0; ++i)
      if (Paced(p, true, true))
        at = i;
    CHECK(at == static_cast<int>(PACE_GRACE + 2 * PACE_WINDOW - 1), "always late: given up at %d", at);
  }
  // one picture in eight late: given up; one fewer in each window: never
  {
    Pace p;
    int at = -1;
    for (int i = 0; i < 2000 && at < 0; ++i)
      if (Paced(p, i >= static_cast<int>(PACE_GRACE) && (i - PACE_GRACE) % 8 == 0, true))
        at = i;
    CHECK(at > 0, "one in eight late: not given up");
    Pace q;
    bool gave = false;
    for (int i = 0; i < 20000; ++i)
    {
      const int inWindow = (i - static_cast<int>(PACE_GRACE)) % static_cast<int>(PACE_WINDOW);
      gave = gave || Paced(q, i >= static_cast<int>(PACE_GRACE) &&
                                  inWindow < static_cast<int>(PACE_LATE_IN_WINDOW) - 1,
                           true);
    }
    CHECK(!gave, "eleven late in a window: given up");
  }
  // slow windows that are not in a row: never
  {
    Pace p;
    bool gave = false;
    for (int w = 0; w < 200; ++w)
      for (unsigned int i = 0; i < PACE_WINDOW + (w == 0 ? PACE_GRACE : 0); ++i)
        gave = gave || Paced(p, w % 2 == 0, true);
    CHECK(!gave, "slow windows apart: given up");
  }
  // late during the grace only (a start, a seek): never
  {
    Pace p;
    bool gave = false;
    for (unsigned int i = 0; i < 100000; ++i)
      gave = gave || Paced(p, i < PACE_GRACE, true);
    CHECK(!gave, "late in the grace: given up");
  }
  // not judged (another speed, a seek): never, however late
  {
    Pace p;
    bool gave = false;
    for (int i = 0; i < 100000; ++i)
      gave = gave || Paced(p, true, false);
    CHECK(!gave, "not judged: given up");
  }
}

// WhoHoldsBack(), Paced() with the times, PaceAfterFlush(): only a decoder that holds the playback back is left
static void HeldBack()
{
  struct Case
  {
    const char* what;
    PairTimes times;
    HeldBy by;
  };
  const Case cases[] = {
      {"not measured", {}, HeldBy::DECODER},
      // a processor that is short: the player waits for the decoder and for nothing else
      {"the processor alone, 40 pairs a second", {24.6, 0.0, 25.0}, HeldBy::DECODER},
      {"the processor, the views joined by it too", {15.0, 9.5, 25.0}, HeldBy::DECODER},
      // a Radeon 780M, 3D of 4K at 48 (its log): drawing at its lowest clock
      {"the drawing, the decoder ahead", {0.12, 0.0, 28.0}, HeldBy::DRAW},
      {"the drawing, the views joined", {0.12, 12.0, 28.0}, HeldBy::DRAW},
      // the base view by the graphics card, one picture at a time, and a drawing slower than that
      {"the drawing, a decoder that takes half of the time", {17.0, 0.0, 31.0}, HeldBy::DRAW},
      {"the graphics card's decoder", {19.5, 0.0, 21.5}, HeldBy::DECODER},
      // a memory kept busy: joining the two views takes all the time
      {"the copies", {0.2, 25.0, 29.0}, HeldBy::COPY},
      {"NVDEC: the copies out of the card", {1.0, 23.0, 25.0}, HeldBy::COPY},
      {"NVDEC: the decoder", {18.0, 5.0, 25.0}, HeldBy::DECODER},
      // late still for something that is over, and faster than the video: 48 pictures a second
      {"catching up, the decoder the slowest", {14.0, 0.0, 15.0, 20.85}, HeldBy::NOTHING},
      {"catching up, the drawing the slowest", {0.2, 0.1, 15.4, 20.85}, HeldBy::NOTHING},
      {"as fast as the video and late: the drawing", {0.2, 0.1, 20.85, 20.85}, HeldBy::DRAW},
      {"slower than the video: the decoder", {24.6, 0.0, 25.0, 20.85}, HeldBy::DECODER},
  };
  // the time of the video between two pictures, by theirs: 48 a second, in a file that keeps milliseconds
  CHECK(VideoMs(1000000, 1021000) == 21.0 && VideoMs(-21000, 0) == 21.0, "the video between two pictures");
  CHECK(VideoMs(INT64_MIN, 21000) == 0.0 && VideoMs(21000, INT64_MIN) == 0.0, "a picture without its time");
  CHECK(VideoMs(21000, 21000) == 0.0 && VideoMs(42000, 21000) == 0.0 && VideoMs(0, 1000000) == 0.0,
        "a time repeated, before, or after a jump");
  for (const Case& c : cases)
  {
    CHECK(WhoHoldsBack(c.times) == c.by, "%s: %d", c.what, static_cast<int>(WhoHoldsBack(c.times)));
    Pace p;
    int at = -1;
    for (int i = 0; i < 5000 && at < 0; ++i)
      if (Paced(p, true, true, c.times))
        at = i;
    if (c.by == HeldBy::DECODER)
      CHECK(at == static_cast<int>(PACE_GRACE + 2 * PACE_WINDOW - 1), "%s: given up at %d, not as ever", c.what, at);
    else
      CHECK(at < 0, "%s: the decoder left at %d", c.what, at);
    CHECK(p.heldBy == c.by || at >= 0, "%s: held by %d", c.what, static_cast<int>(p.heldBy));
  }
  // what a window says: its pictures late and its times a picture; nothing where it keeps up
  {
    Pace p;
    for (unsigned int i = 0; i < PACE_GRACE + PACE_WINDOW; ++i)
      Paced(p, i % 2 == 0, true, {1.0, 2.0, 30.0});
    CHECK(p.saidLate == PACE_WINDOW / 2 && p.said.elapsedMs > 29.99 && p.said.elapsedMs < 30.01 &&
              p.said.decoderMs > 0.99 && p.said.decoderMs < 1.01 && p.said.copyMs > 1.99 && p.said.copyMs < 2.01,
          "said: %u late, %.2f %.2f %.2f ms", p.saidLate, p.said.decoderMs, p.said.copyMs, p.said.elapsedMs);
    CHECK(p.heldBy == HeldBy::DRAW, "held by %d", static_cast<int>(p.heldBy));
    for (unsigned int i = 0; i < PACE_WINDOW; ++i)
      Paced(p, false, true, {1.0, 2.0, 20.8});
    CHECK(p.heldBy == HeldBy::NOTHING, "keeping up, held by %d", static_cast<int>(p.heldBy));
  }
  // a pause in a window of a short processor does not hide it: the picture after it does not count
  {
    Pace p;
    int at = -1;
    for (int i = 0; i < 1000 && at < 0; ++i)
      if (Paced(p, true, true, {24.0, 0.0, i % 50 == 0 ? 60000.0 : 25.0}))
        at = i;
    CHECK(at == static_cast<int>(PACE_GRACE + 2 * PACE_WINDOW - 1), "with pauses: given up at %d", at);
  }
  // the decoder in one window and the drawing in the next: not two in a row
  {
    Pace p;
    bool gave = false;
    for (unsigned int i = 0; i < 20000; ++i)
      gave = gave || Paced(p, true, true, i / PACE_WINDOW % 2 ? PairTimes{24.0, 0.0, 25.0} : PairTimes{0.1, 0.0, 28.0});
    CHECK(!gave, "held by the decoder in one window of two: given up");
  }
  // the sound jumps every 190 pictures (one window and a half), as on that Radeon: found after the first jump where
  // the player was behind, never where it was not (a user who moves about in a video that keeps up between); and
  // every 60, of which 12 count: found all the same, when there are two windows of them
  for (const int every : {190, 60})
  for (const bool behind : {true, false})
  {
    const int counted = every - static_cast<int>(PACE_GRACE), all = 2 * static_cast<int>(PACE_WINDOW);
    const int jumps = (all - 1) / counted;
    Pace p;
    int at = -1;
    for (int i = 0; i < 20000 && at < 0; ++i)
    {
      if (i && i % every == 0)
        p = PaceAfterFlush(p, behind);
      if (Paced(p, true, true, {24.0, 0.0, 25.0}))
        at = i;
    }
    if (behind)
      CHECK(at == jumps * every + static_cast<int>(PACE_GRACE) + all - jumps * counted - 1,
            "jumps of the sound every %d: given up at %d", every, at);
    else
      CHECK(at < 0, "seeks: given up at %d", at);
  }
  // what was found goes through a flush, and the first pictures after it are left out as after any other
  {
    Pace p;
    for (unsigned int i = 0; i < PACE_GRACE + PACE_WINDOW + 20; ++i)
      Paced(p, true, true, {24.0, 0.0, 25.0});
    const Pace after = PaceAfterFlush(p, true);
    CHECK(after.slowWindows == 1 && after.seen == 0 && after.inWindow == 20 && after.lateInWindow == 20 &&
              after.timed == 20 && after.window.elapsedMs == 20 * 25.0 && after.heldBy == HeldBy::DECODER,
          "after a flush: %u windows, %u seen, %u in the window, %u late", after.slowWindows, after.seen,
          after.inWindow, after.lateInWindow);
  }
}

// Worked(): the processor that cannot keep up found by the work of the decoder, sooner than Paced()
static void Working()
{
  const double fps = 24000.0 / 1001.0;
  const double frameMs = 1000.0 / fps;
  // a decoder that needs 25 % more than a picture's time: given up after its skip and two windows, about four
  // seconds of film, long before Paced() could
  {
    Work w;
    int at = -1;
    for (int i = 0; i < 2000 && at < 0; ++i)
      if (Worked(w, 1.25 * frameMs, fps, true))
        at = i;
    CHECK(at == static_cast<int>(WORK_SKIP + 2 * WORK_WINDOW - 1), "too slow: given up at %d", at);
    CHECK(at < static_cast<int>(PACE_GRACE + 2 * PACE_WINDOW - 1), "too slow: not sooner than Paced()");
    CHECK(w.rate > 0.79 * fps && w.rate < 0.81 * fps, "the rate measured: %.3f", w.rate);
  }
  // nearly in time (5 % more than a picture's time), in time, or waiting for nothing: never by the work
  for (const double share : {1.05, 1.0, 0.5, 0.0})
  {
    Work w;
    bool gave = false;
    for (int i = 0; i < 20000; ++i)
      gave = gave || Worked(w, share * frameMs, fps, true);
    CHECK(!gave, "given up at %.2f of a picture's time", share);
  }
  // a slow window between quick ones (a start, a moment of load): never; two in a row: given up
  {
    Work w;
    bool gave = false;
    for (unsigned int win = 0; win < 200; ++win)
      for (unsigned int i = 0; i < WORK_WINDOW + (win == 0 ? WORK_SKIP : 0); ++i)
        gave = gave || Worked(w, (win % 2 == 0 ? 2.0 : 0.5) * frameMs, fps, true);
    CHECK(!gave, "slow windows apart: given up");
  }
  // the first pictures after a start or a seek cost more (the threads fill): not counted
  {
    Work w;
    bool gave = false;
    for (unsigned int i = 0; i < 20000; ++i)
      gave = gave || Worked(w, (i < WORK_SKIP ? 100.0 : 0.8) * frameMs, fps, true);
    CHECK(!gave, "the skipped pictures counted");
  }
  // the sound jumps every window and a half, for a processor that needs 50 ms for a picture of 48 a second: found
  // after the first jump; and every half a window, after the third. A decoder that keeps up and is slow only for a
  // while before each jump, never; and where the user moves in a video that keeps up, all starts again
  {
    const double fast = 48000.0 / 1001.0;
    const auto play = [fast](unsigned int pictures, double first, double rest, bool behind)
    {
      Work w;
      for (int jump = 0; jump < 50; ++jump)
      {
        for (unsigned int i = 0; i < WORK_SKIP + pictures; ++i)
          if (Worked(w, i < WORK_SKIP ? 500.0 : i < WORK_SKIP + WORK_WINDOW ? first : rest, fast, true))
            return jump;
        const Work before = w;
        w = WorkAfterFlush(w, behind);
        if (w.skipped || w.inWindow != (behind ? before.inWindow : 0) || w.busyMs != (behind ? before.busyMs : 0.0) ||
            w.slowWindows != (behind ? before.slowWindows : 0))
          return -2;
      }
      return -1;
    };
    constexpr unsigned int more = WORK_WINDOW * 3 / 2, half = WORK_WINDOW / 2;
    CHECK(play(more, 50.0, 50.0, true) == 1, "a slow decoder between jumps: %d", play(more, 50.0, 50.0, true));
    CHECK(play(half, 150.0, 150.0, true) == 3, "a very slow one: %d", play(half, 150.0, 150.0, true));
    CHECK(play(more, 0.2, 30.0, true) == -1, "a decoder that keeps up: %d", play(more, 0.2, 30.0, true));
    CHECK(play(more, 50.0, 50.0, false) == -1 && play(half, 150.0, 150.0, false) == -1, "seeks of the user: given up");
  }
  // not judged (another speed, before the target of a seek), or the rate of the video not known: never
  {
    Work w, u;
    bool gave = false;
    for (int i = 0; i < 20000; ++i)
      gave = gave || Worked(w, 3.0 * frameMs, fps, false) || Worked(u, 3.0 * frameMs, 0.0, true);
    CHECK(!gave, "not judged or no rate: given up");
  }
  // the stream given up for slowness, opened again while the same file plays: its base view at once
  const SlowStream slow{"/storage/videos/a.mp4", 3840, 2160};
  CHECK(StillSlow(slow, "/storage/videos/a.mp4", 3840, 2160), "the same stream of the same file: not kept");
  CHECK(!StillSlow(slow, "/storage/videos/b.mp4", 3840, 2160), "another file: kept");
  CHECK(!StillSlow(slow, "/storage/videos/a.mp4", 1920, 1080), "another stream of the file: kept");
  CHECK(!StillSlow(SlowStream{}, "", 0, 0), "a stream of no file: kept as slow");
}

//! units into one packet of a Matroska or MP4 sample: each behind its length in lengthSize bytes
static Bytes Packet(const std::vector<const Bytes*>& units, unsigned int lengthSize = 4)
{
  Bytes p;
  for (const Bytes* u : units)
  {
    for (unsigned int i = lengthSize; i > 0; --i)
      p.push_back(static_cast<uint8_t>(u->size() >> (8 * (i - 1))));
    p.insert(p.end(), u->begin(), u->end());
  }
  return p;
}

// The parameter sets of the second view in the packets (LookInPacket(), HvccWithSets()), on the units of A
static void InBandSets(const std::string& dir)
{
  const std::vector<Bytes> units = Units(Read(dir + "/MVHEVCS_A.bit"));
  const Bytes base = Record(units, [](int, int layer) { return layer == 0; });
  CHECK(!MvHevcSecondLayer(base.data(), base.size()), "A without the second layer's sets: two views");
  CHECK(MvHevcDeclaredLayer(base.data(), base.size()) == 1, "A: no second layer declared");
  CHECK(HvccLengthSize(base.data(), base.size()) == 4u, "lengthSizeMinusOne 3: not 4");
  {
    Bytes two = base;
    two[21] = 0xfd;
    CHECK(HvccLengthSize(two.data(), two.size()) == 2u, "lengthSizeMinusOne 1: not 2");
    two[21] = 0xfe;
    CHECK(!HvccLengthSize(two.data(), two.size()), "a length of 3 bytes taken");
    CHECK(!HvccLengthSize(nullptr, 0) && !HvccLengthSize(base.data(), 22), "no record taken");
  }
  // the units up to the first slice of the second layer, in the order of the stream
  std::vector<const Bytes*> first;
  for (const Bytes& u : units)
  {
    first.push_back(&u);
    const auto h = DETAIL::HevcNalHeader(u.data(), u.size());
    if (h.layer == 1 && h.type < 32)
      break;
  }
  const auto search = [](const Bytes& packet, unsigned int lengthSize = 4)
  {
    InBandSearch s;
    s.layer = 1;
    s.lengthSize = lengthSize;
    const InBand found = LookInPacket(s, packet.data(), packet.size());
    return std::pair{found, s};
  };
  for (unsigned int lengthSize : {2u, 4u})
  {
    const auto [found, s] = search(Packet(first, lengthSize), lengthSize);
    CHECK(found == InBand::FOUND && s.sps.size() == 1 && s.pps.size() == 1,
          "lengths of %u bytes: the sets before the first picture of the layer not found (%d, %zu, %zu)",
          lengthSize, static_cast<int>(found), s.sps.size(), s.pps.size());
    const Bytes record = HvccWithSets(base.data(), base.size(), s);
    CHECK(MvHevcSecondLayer(record.data(), record.size()) == 1,
          "the record with the sets found: not two views");
    CHECK(record.size() > base.size() && record[22] == base[22] + 2 &&
              std::equal(base.begin() + 23, base.end(), record.begin() + 23),
          "the record is not the old one with two arrays appended");
  }
  // without the second layer's SPS, or with its sets after its first picture: not there
  {
    std::vector<const Bytes*> noSps;
    for (const Bytes* u : first)
    {
      const auto h = DETAIL::HevcNalHeader(u->data(), u->size());
      if (!(h.layer == 1 && h.type == 33))
        noSps.push_back(u);
    }
    CHECK(search(Packet(noSps)).first == InBand::NOT_THERE, "no SPS of the layer: found");
    std::vector<const Bytes*> late;
    std::vector<const Bytes*> sets;
    for (const Bytes* u : first)
    {
      const auto h = DETAIL::HevcNalHeader(u->data(), u->size());
      (h.layer == 1 && (h.type == 33 || h.type == 34) ? sets : late).push_back(u);
    }
    late.insert(late.end(), sets.begin(), sets.end());
    CHECK(search(Packet(late)).first == InBand::NOT_THERE, "sets after the first picture: found");
  }
  // a packet that does not hold together ends it
  {
    Bytes cut = Packet(first);
    cut.resize(cut.size() - 1);
    CHECK(search(cut).first == InBand::NOT_THERE, "a cut packet: not ended");
  }
  // packets without the second layer: looked through IN_BAND_PACKETS of them, then not there
  {
    std::vector<const Bytes*> baseOnly;
    for (const Bytes* u : first)
      if (DETAIL::HevcNalHeader(u->data(), u->size()).layer == 0)
        baseOnly.push_back(u);
    const Bytes p = Packet(baseOnly);
    InBandSearch s;
    unsigned int at = 0;
    for (unsigned int i = 1; i <= 2 * IN_BAND_PACKETS && !at; ++i)
      if (LookInPacket(s, p.data(), p.size()) != InBand::LOOKING)
        at = i;
    CHECK(at == IN_BAND_PACKETS, "given up after %u packets, not %u", at, IN_BAND_PACKETS);
    // the same sets again are kept once
    InBandSearch twice;
    const Bytes* sps1 = FirstOf(units, 33, 1);
    const Bytes again = Packet({sps1, sps1});
    LookInPacket(twice, again.data(), again.size());
    CHECK(twice.sps.size() == 1, "an SPS kept %zu times", twice.sps.size());
    // a record of 254 arrays takes no more
    InBandSearch full = search(Packet(first)).second;
    Bytes many = base;
    many[22] = 254;
    CHECK(HvccWithSets(many.data(), many.size(), full).empty(), "255 arrays and more made");
    CHECK(HvccWithSets(base.data(), base.size(), InBandSearch{}).empty(), "a record without sets made");
  }
  std::printf("in band: the sets of the second view found before its first picture, and nowhere else\n");
}

static void NvdecChoice()
{
  CHECK(NvidiaDriverSeries("620.73.04\n") == 620, "620.73.04");
  CHECK(NvidiaDriverSeries("580.196.11") == 580, "580.196.11");
  CHECK(NvidiaDriverSeries("615") == 615, "615");
  CHECK(!NvidiaDriverSeries("") && !NvidiaDriverSeries("abc") && !NvidiaDriverSeries("62a.1") &&
            !NvidiaDriverSeries("1234567.1"),
        "a version that is none taken");
  using N = KODI::MULTIVIEW::Nvdec;
  CHECK(NvdecForTwoViews(true, false, true, false, 620) == N::ASKED, "620: not asked");
  CHECK(NvdecForTwoViews(true, false, true, false, NVDEC_TWO_VIEWS_DRIVER) == N::ASKED, "610: not asked");
  CHECK(NvdecForTwoViews(true, false, true, false, 609) == N::OLD_DRIVER, "609: asked");
  CHECK(NvdecForTwoViews(true, false, true, false, 580) == N::OLD_DRIVER, "580: asked");
  CHECK(NvdecForTwoViews(true, false, true, false, std::nullopt) == N::NO_DRIVER, "no driver: asked");
  CHECK(NvdecForTwoViews(false, false, true, false, 620) == N::NOT_HEVC, "MVC: asked");
  CHECK(NvdecForTwoViews(true, true, true, false, 620) == N::SOFTWARE, "software asked: asked");
  CHECK(NvdecForTwoViews(true, false, false, false, 620) == N::NOT_ALLOWED, "hardware off: asked");
  CHECK(NvdecForTwoViews(true, false, true, true, 620) == N::FAILED_BEFORE, "failed before: asked");
  for (N n : {N::ASKED, N::NOT_HEVC, N::SOFTWARE, N::NOT_ALLOWED, N::FAILED_BEFORE, N::NO_DRIVER,
              N::OLD_DRIVER})
    CHECK(NvdecWhyNot(n)[0] != '\0', "a reason without words");
  std::printf("NVDEC: asked with a 610 driver or later only, never against the user or for MVC\n");
}

static void HybridChoice()
{
  using H = KODI::MULTIVIEW::HybridBase;
  const auto f = [](int setting, bool slow, bool device = true, bool nvdec = false, bool allowed = true,
                    bool failed = false, bool software = false, bool hevc = true, bool slower = false) {
    return HybridBaseForTwoViews(hevc, software, allowed, failed, nvdec, setting, slow, device, slower);
  };
  // by default the processor decodes both views of a stream it keeps up with, as before the card's decoder came
  CHECK(HYBRID_DEFAULT == HYBRID_WHERE_SLOW, "the default is not where the processor does not keep up");
  CHECK(f(HYBRID_DEFAULT, false) == H::PROCESSOR_KEEPS_UP, "default, the processor keeps up: asked");
  CHECK(f(HYBRID_DEFAULT, true) == H::ASKED, "default, the processor does not keep up: not asked");
  CHECK(f(HYBRID_ALWAYS, false) == H::ASKED, "always: not asked");
  CHECK(f(HYBRID_NEVER, true) == H::TURNED_OFF && f(HYBRID_NEVER, false) == H::TURNED_OFF, "never: asked");
  CHECK(f(7, false) == H::PROCESSOR_KEEPS_UP && f(-1, true) == H::ASKED, "a value that is none not the default");
  CHECK(f(HYBRID_ALWAYS, true, true, true) == H::NVDEC, "NVDEC for both: asked");
  CHECK(f(HYBRID_ALWAYS, true, true, false, false) == H::NOT_ALLOWED, "hardware off: asked");
  CHECK(f(HYBRID_ALWAYS, true, true, false, true, true) == H::FAILED_BEFORE, "failed before: asked");
  CHECK(f(HYBRID_ALWAYS, true, true, false, true, false, true) == H::SOFTWARE, "software asked: asked");
  CHECK(f(HYBRID_ALWAYS, true, true, false, true, false, false, false) == H::NOT_HEVC, "MVC: asked");
  CHECK(f(HYBRID_ALWAYS, true, false) == H::NO_DEVICE, "no device: asked");
  CHECK(f(HYBRID_ALWAYS, true, true, false, true, false, false, true, true) == H::SLOWER, "slower before: asked");
  // the first reason that holds is the one said
  CHECK(f(HYBRID_NEVER, false, false, false, false, true) == H::NOT_ALLOWED, "order of the reasons");
  CHECK(f(HYBRID_DEFAULT, false, false) == H::PROCESSOR_KEEPS_UP, "order of the reasons");
  for (H h : {H::ASKED, H::NOT_HEVC, H::SOFTWARE, H::NOT_ALLOWED, H::FAILED_BEFORE, H::SLOWER, H::NVDEC, H::TURNED_OFF,
              H::PROCESSOR_KEEPS_UP, H::NO_DEVICE})
    CHECK(HybridBaseWhyNot(h)[0] != '\0', "a reason without words");
  // not in time with the processor alone: the card for the base view once; not in time with it either: what a pair
  // took with each decides, and each is taken up again once at most
  using W = KODI::MULTIVIEW::WhenSlow;
  {
    HybridTimes t; // the card helps, not enough: 2D
    CHECK(AfterSlow(t, false, 31.0, H::ASKED) == W::WITH_CARD && t.tried && !t.slower, "slow: not the card");
    CHECK(AfterSlow(t, true, 24.0, H::FAILED_BEFORE) == W::BASE_VIEW && !t.slower, "less with the card: not 2D");
    CHECK(t.processorMs == 31.0 && t.cardMs == 24.0, "the times: %.1f, %.1f", t.processorMs, t.cardMs);
  }
  {
    HybridTimes t; // the card takes longer: the processor alone again, never the card again, then 2D
    CHECK(AfterSlow(t, false, 21.5, H::ASKED) == W::WITH_CARD, "slow: not the card");
    CHECK(AfterSlow(t, true, 38.0, H::FAILED_BEFORE) == W::WITHOUT_CARD && t.slower, "more with the card: kept, or 2D");
    CHECK(f(HYBRID_WHERE_SLOW, t.tried, true, false, true, false, false, true, t.slower) == H::SLOWER,
          "opened with the card again");
    CHECK(AfterSlow(t, false, 21.5, H::ASKED) == W::BASE_VIEW, "slow a third time: not 2D");
  }
  {
    HybridTimes t; // the setting has the card asked from the start: the processor was never measured
    CHECK(AfterSlow(t, true, 30.0, H::FAILED_BEFORE) == W::WITHOUT_CARD && t.slower && !t.tried,
          "always, slow: the processor alone not tried");
    CHECK(AfterSlow(t, false, 33.0, H::ASKED) == W::BASE_VIEW, "slow without the card too: not 2D");
  }
  for (H h : {H::TURNED_OFF, H::NO_DEVICE, H::FAILED_BEFORE, H::SLOWER, H::NOT_ALLOWED})
  {
    HybridTimes t;
    CHECK(AfterSlow(t, false, 31.0, h) == W::BASE_VIEW && !t.tried, "slow, the card not to be asked: asked");
  }
  // whatever the times, no stream is opened again more than twice before 2D
  for (int always = 0; always < 2; always++)
    for (double processor : {0.0, 20.0, 40.0})
      for (double card : {0.0, 20.0, 40.0})
      {
        HybridTimes t;
        bool with = always;
        int again = 0;
        for (W w = W::WITH_CARD; again < 9; again++)
        {
          w = AfterSlow(t, with, with ? card : processor, with || t.tried ? H::FAILED_BEFORE : H::ASKED);
          if (w == W::BASE_VIEW)
            break;
          CHECK(with != (w == W::WITH_CARD), "opened again as it was");
          with = w == W::WITH_CARD;
        }
        CHECK(again <= 2, "%.0f and %.0f ms: opened again %d times", processor, card, again);
      }

  using S = KODI::MULTIVIEW::HybridStep;
  // checked, then used, then given up: the stream is opened again, once
  HybridState a;
  CHECK(HybridSaw(a, "checking", "") == S::NONE, "checking: a step");
  CHECK(HybridSaw(a, "separate", "") == S::FIRST_SEPARATE, "the first used picture not said");
  CHECK(HybridSaw(a, "separate", "") == S::NONE, "said twice");
  CHECK(HybridSaw(a, "internal", "its picture of POC 9 is not this decoder's") == S::REOPEN, "given up after use: kept");
  CHECK(HybridSaw(a, "internal", "its picture of POC 9 is not this decoder's") == S::NONE, "opened again twice");
  // given up while it was checked: the processor goes on, said once
  HybridState b;
  CHECK(HybridSaw(b, "checking", "") == S::NONE, "checking: a step");
  CHECK(HybridSaw(b, "internal", "the hardware device does not decode this stream's base layer (yuv420p)") ==
            S::GIVEN_UP,
        "given up before use: not said, or opened again");
  CHECK(HybridSaw(b, "internal", "the same") == S::NONE, "said twice");
  CHECK(HybridSaw(b, "separate", "") == S::NONE, "used after it was given up");
  // a picture of the card returned after its decoder was given up (FFmpeg marks it so as it is returned), the first of
  // the card that Kodi sees (set up while frame threads still decoded the picture that found the card wrong): not
  // shown, the stream opened again
  HybridState d;
  CHECK(HybridSaw(d, "checking", "") == S::NONE, "checking: a step");
  CHECK(HybridSaw(d, "separate", "its picture of POC 9 is not this decoder's") == S::REOPEN,
        "a picture of the card given up, the first one seen: shown");
  CHECK(HybridSaw(d, "internal", "its picture of POC 9 is not this decoder's") == S::NONE, "opened again twice");
  // pictures that say nothing (an FFmpeg without the option): nothing
  HybridState c;
  CHECK(HybridSaw(c, "", "") == S::NONE && !c.separate && !c.givenUp, "nothing said: a step");
  std::printf("graphics card for the base view: by default only where the processor alone does not keep up, once, "
              "never against the user or NVDEC; the stream opened again where it was given up after use\n");
}

static void Disparity()
{
  // 0.02 of 1920 (a value of iPhone's spatial video): 38.4 pixels between the eyes, 19.2 each, in steps of
  // 2: 20, the left eye to the left for a positive value
  CHECK(LeftEyeShift(200, 1920, 2) == -20, "+0.02 of 1920: %d", LeftEyeShift(200, 1920, 2));
  CHECK(LeftEyeShift(-200, 1920, 2) == 20, "-0.02 of 1920: %d", LeftEyeShift(-200, 1920, 2));
  CHECK(LeftEyeShift(200, 3840, 2) == -38, "+0.02 of 3840: %d", LeftEyeShift(200, 3840, 2));
  CHECK(LeftEyeShift(10000, 1920, 2) == -960, "+1 of 1920: %d", LeftEyeShift(10000, 1920, 2));
  CHECK(LeftEyeShift(10, 2000, 2) == -2 && LeftEyeShift(-10, 2000, 2) == 2, "a half step not away from 0");
  CHECK(LeftEyeShift(9, 2000, 2) == 0, "less than half a step moved");
  CHECK(LeftEyeShift(0, 1920, 2) == 0 && LeftEyeShift(10001, 1920, 2) == 0 &&
            LeftEyeShift(-10001, 1920, 2) == 0 && LeftEyeShift(200, 0, 2) == 0 &&
            LeftEyeShift(200, 1920, 0) == 0,
        "nothing, or out of its range, moved");
  CHECK(LeftEyeShift(200, 1920, 1) == -19, "steps of 1: %d", LeftEyeShift(200, 1920, 1));
  CHECK(LeftEyeShift(200, 1920, 2) == -LeftEyeShift(-200, 1920, 2), "the sign is not the only difference");
  std::printf("disparity: positive moves the left eye left and the scene back, in whole chroma steps\n");
}

// CPairPace: one of every so many pictures of two views, at the same distance, where the graphics card does not come
// to draw them all. The video thread, a render manager that skips what is not drawn in time, and its card.
struct Drawing
{
  CPairPace pace;
  double fps;
  double step = 0.0; // of the timestamps, where it is not 1 / fps
  double now = 100.0, pts = 0.0;
  double free = 1.0; // what the card has the time to draw
  int skipped = 0; // of the render manager, since the start
  int shown = 0, drawn = 0, letGo = 0, apart = 0, uneven = 0, since = 0;

  explicit Drawing(double f) : fps(f) {}

  //! \param card the pictures a second that the card draws; \param waiting those that wait for it
  void Play(double seconds, double card, int waiting = 3)
  {
    shown = drawn = letGo = apart = uneven = 0;
    const double period = step > 0.0 ? step : 1.0 / fps;
    for (int i = 0, n = static_cast<int>(std::lround(seconds / period)); i < n; ++i)
    {
      now += period;
      pts += period;
      free = std::min(2.0, free + card * period);
      ++since;
      if (!pace.Show(now, pts, fps, skipped, waiting))
      {
        ++letGo;
        continue;
      }
      if (shown++)
      {
        uneven += apart && since != apart;
        apart = since;
      }
      since = 0;
      if (free >= 1.0)
      {
        free -= 1.0;
        ++drawn;
      }
      else
        ++skipped;
    }
  }
  void Seek(double to)
  {
    pts = to;
    now += 0.4;
    pace.Flushed(now);
  }
};

static void OneOfEvery()
{
  // a playback that keeps up, or that misses a few, or for a while: every picture goes out as before
  for (const double fps : {23.976, 24.0, 47.952, 48.0, 59.94})
  {
    Drawing d(fps);
    d.Play(120.0, 2.0 * fps);
    CHECK(d.letGo == 0 && d.pace.Every() == 1, "%.3f: %d let go of a playback that keeps up", fps, d.letGo);
    d.Play(120.0, 0.85 * fps);
    CHECK(d.letGo == 0 && d.pace.Every() == 1, "%.3f: %d let go with one of seven skipped", fps, d.letGo);
    for (int i = 0; i < 4; ++i)
    {
      d.Play(10.0, 0.5 * fps);
      d.Play(20.0, 2.0 * fps);
      CHECK(d.letGo == 0 && d.pace.Every() == 1, "%.3f: %d let go for ten seconds behind", fps, d.letGo);
    }
  }
  // what the card draws, and what is shown of it
  struct Case
  {
    double fps, card;
    int every;
  };
  for (const Case& c : {Case{48.0, 30.0, 2}, Case{47.952, 26.0, 2}, Case{47.952, 22.0, 2}, Case{47.952, 20.0, 3},
                        Case{59.94, 33.0, 2}, Case{59.94, 22.0, 3}, Case{23.976, 13.0, 2}, Case{47.952, 6.0, 8},
                        // (12 pictures a second for the 18 that are drawn: worse)
                        Case{23.976, 18.0, 1}, Case{24.0, 16.5, 1}})
  {
    Drawing d(c.fps);
    d.Play(14.0, c.card);
    CHECK(d.letGo == 0, "%.3f, %.0f drawn: let go before it was seen for long", c.fps, c.card);
    d.Play(6.0, c.card);
    CHECK(d.pace.Every() == c.every, "%.3f, %.0f drawn: one of every %d, not %d", c.fps, c.card, d.pace.Every(), c.every);
    if (c.every == 1)
      continue;
    CHECK(std::abs(d.pace.Drawn() - c.card) < 1.5, "%.3f: %.1f drawn, not %.0f", c.fps, d.pace.Drawn(), c.card);
    const int before = d.skipped;
    d.Play(600.0, c.card);
    CHECK(d.pace.Every() == c.every && d.uneven == 0, "%.3f, %.0f drawn: %d at another distance", c.fps, c.card, d.uneven);
    CHECK(d.skipped - before <= 0.1 * d.shown, "%.3f, %.0f drawn: %d of %d still skipped", c.fps, c.card,
          d.skipped - before, d.shown);
  }
  // the decoder is what is slow (nothing waits to be drawn): never
  {
    Drawing d(48.0);
    d.Play(120.0, 24.0, 0);
    CHECK(d.letGo == 0, "%d let go for a slow decoder", d.letGo);
  }
  // the card gets slower still
  {
    Drawing d(48.0);
    d.Play(30.0, 30.0);
    d.Play(30.0, 15.0);
    CHECK(d.pace.Every() == 3, "one of every %d where the card draws 15 of 48", d.pace.Every());
  }
  // the sound runs out every nine seconds, and the player lets the pictures go: it is found all the same
  {
    Drawing d(48.0);
    for (int i = 0; i < 3; ++i)
    {
      d.Play(9.0, 30.0);
      d.Seek(d.pts + 1.0);
    }
    CHECK(d.pace.Every() == 2, "never found where the sound jumps");
    d.Play(5.0, 30.0);
    CHECK(d.pace.Every() == 2 && d.letGo > 100, "forgotten with a jump");
  }
  // a seek and a pause: tried again, not more often than that
  {
    Drawing d(48.0);
    d.Play(20.0, 30.0);
    d.Seek(10.0);
    d.Play(5.0, 30.0);
    CHECK(d.pace.Every() == 2 && d.uneven == 0 && d.shown >= 119 && d.shown <= 121, "tried again at once: %d shown", d.shown);
    d.Play(60.0, 30.0);
    d.Seek(300.0);
    CHECK(d.pace.Every() == 1, "not tried again a minute later");
    d.Play(7.0, 30.0);
    CHECK(d.pace.Every() == 2, "not found again within seconds");
    d.Play(70.0, 30.0);
    d.now += 5.0;
    d.Play(1.0, 30.0);
    CHECK(d.pace.Every() == 2, "the second time, tried as soon as the first");
    d.Play(60.0, 30.0);
    d.now += 5.0;
    d.Play(1.0, 100.0);
    CHECK(d.pace.Every() == 1, "a pause is not used to try again");
    d.Play(600.0, 100.0);
    CHECK(d.letGo == 0, "%d let go once they are all drawn", d.letGo);
  }
  // a rate that is not quite the one of the timestamps moves nothing, in the length of a film
  {
    Drawing d(47.952);
    d.step = 1.0 / 48.0;
    d.Play(30.0, 30.0);
    d.Play(9000.0, 30.0);
    CHECK(d.pace.Every() == 2 && d.uneven == 0, "%d at another distance in a film", d.uneven);
  }
  // the render manager counts from 0 again; no rate
  {
    Drawing d(48.0);
    d.Play(9.0, 30.0);
    d.skipped = 0;
    d.Play(9.0, 30.0);
    CHECK(d.letGo == 0, "%d let go by the count of another renderer", d.letGo);
    Drawing n(0.0);
    n.step = 1.0 / 48.0;
    n.Play(60.0, 20.0);
    CHECK(n.letGo == 0, "%d let go of a video whose rate is not known", n.letGo);
  }
  std::printf("one of every: at the same distance, only where the graphics card is what is slow\n");
}

// (3.0) one eye alone: of the names that Matroska's demuxer of FFmpeg gives a track, those whose eyes are not in the picture
static void OneEyeAlone()
{
  for (const char* name : {"block_lr", "block_rl"})
    CHECK(OneViewIs2D(name), "%s: one eye alone is not taken for 2D", name);
  for (const char* name :
       {"", "mono", "left_right", "right_left", "bottom_top", "top_bottom", "checkerboard_rl", "checkerboard_lr",
        "row_interleaved_rl", "row_interleaved_lr", "col_interleaved_rl", "col_interleaved_lr", "anaglyph_cyan_red",
        "anaglyph_green_magenta", "block", "block_lr_"})
    CHECK(!OneViewIs2D(name), "%s: taken for 2D", name);
}

int main(int argc, char** argv)
{
  if (argc < 2)
  {
    std::printf("usage: %s <folder of MVHEVCS_*.bit>\n", argv[0]);
    return 2;
  }
  Streams(argv[1]);
  Scalability(argv[1]);
  Eyes();
  OneEyeAlone();
  Tracks(argv[1]);
  Pacing();
  HeldBack();
  OneOfEvery();
  Working();
  InBandSets(argv[1]);
  NvdecChoice();
  HybridChoice();
  Disparity();
  for (int i = 2; i + 1 < argc; i += 2)
  {
    const Bytes data = Read(argv[i]);
    const auto layer = MvHevcSecondLayer(data.data(), data.size());
    const std::string want = argv[i + 1];
    CHECK(!data.empty() && (want == "none" ? !layer : layer && *layer == std::stoi(want)),
          "%s: layer %d, expected %s", argv[i], layer ? *layer : -1, want.c_str());
    if (layer)
      std::printf("%s (%zu bytes): two views, the second in layer %d\n", argv[i], data.size(), *layer);
    else
      std::printf("%s (%zu bytes): not two views\n", argv[i], data.size());
  }
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
