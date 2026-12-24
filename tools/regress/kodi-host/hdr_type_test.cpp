/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the HDR type of a video whose container or manifest says nothing of HDR
 * (utils/HdrColour.h, KODI::UTILS::HdrTypeOfPicture(), and TakeHdrOfParameterSets() of DVDDemuxClient.cpp, whose
 * text take_hdr.inc has, run on parameter sets made here bit by bit and read by utils/ProgressiveVideo.cpp):
 *  - none said, and the pictures are PQ or HLG: HDR10 or HLG; an add-on's stream has it from its HEVC parameter sets
 *    before it opens, with their transfer, and their primaries and matrix where it says none;
 *  - a type that the stream says is never changed (Dolby Vision, HDR10, HLG), nor a stream that says an SDR transfer,
 *    nor one that is Dolby Vision by its configuration; pictures of SDR stay without a type;
 *  - parameter sets that say nothing, or a stream without them or of another codec: nothing taken.
 * With -DOLD_RULE the rule before (the type that the stream says, and nothing more).
 */
#include "utils/HdrColour.h"
#include "utils/ProgressiveVideo.h"

extern "C"
{
#include <libavcodec/codec_id.h>
#include <libavutil/pixdesc.h>
}

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

extern "C" const char* av_color_primaries_name(enum AVColorPrimaries)
{
  return "p";
}
extern "C" const char* av_color_transfer_name(enum AVColorTransferCharacteristic)
{
  return "t";
}
extern "C" const char* av_color_space_name(enum AVColorSpace)
{
  return "s";
}

// what TakeHdrOfParameterSets() has of Kodi
constexpr int LOGINFO = 1;
struct CLog
{
  template<typename... Args>
  static void Log(int, const char*, Args&&...)
  {
    ++lines;
  }
  static inline int lines = 0;
};
struct CExtra
{
  std::vector<uint8_t> bytes;
  const uint8_t* GetData() const { return bytes.data(); }
  size_t GetSize() const { return bytes.size(); }
  explicit operator bool() const { return !bytes.empty(); }
};
struct CDemuxStreamVideo
{
  int uniqueId = 1;
  AVCodecID codec = AV_CODEC_ID_HEVC;
  CExtra extraData;
  StreamHdrType hdr_type = StreamHdrType::HDR_TYPE_NONE;
  AVColorTransferCharacteristic colorTransferCharacteristic = AVCOL_TRC_UNSPECIFIED;
  AVColorPrimaries colorPrimaries = AVCOL_PRI_UNSPECIFIED;
  AVColorSpace colorSpace = AVCOL_SPC_UNSPECIFIED;
  struct
  {
    uint8_t dv_profile = 0;
  } dovi;
};
#ifdef OLD_RULE
static StreamHdrType HdrTypeOfPicture(StreamHdrType type, AVColorTransferCharacteristic, unsigned int,
                                      AVColorTransferCharacteristic)
{
  return type;
}
static void TakeHdrOfParameterSets(CDemuxStreamVideo&)
{
}
#else
using KODI::UTILS::HdrTypeOfPicture;
#include "take_hdr.inc"
#endif

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
    ++g_failures;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
}

class CBits
{
public:
  void U(uint32_t value, int bits)
  {
    for (int i = bits - 1; i >= 0; --i)
    {
      if (m_n % 8 == 0)
        m_bytes.push_back(0);
      if ((value >> i) & 1)
        m_bytes.back() |= static_cast<uint8_t>(0x80 >> (m_n % 8));
      ++m_n;
    }
  }
  void UE(uint32_t value)
  {
    int len = 0;
    while (((value + 1) >> len) > 1)
      ++len;
    U(0, len);
    U(value + 1, len + 1);
  }
  std::vector<uint8_t> Finish()
  {
    U(1, 1);
    while (m_n % 8)
      U(0, 1);
    return m_bytes;
  }

private:
  std::vector<uint8_t> m_bytes;
  size_t m_n = 0;
};

// Annex B, one HEVC SPS of 3840x2160 and 10 bits; transfer 0: without a colour description
static CExtra Sps(int primaries, int transfer, int matrix)
{
  CBits b;
  b.U(1, 8); // VPS 0, one sub-layer, temporal id nesting
  b.U(0x22000000, 32); // Main 10
  b.U(0, 32);
  b.U(0, 24);
  b.U(153, 8);
  b.UE(0);
  b.UE(1);
  b.UE(3840);
  b.UE(2160);
  b.U(0, 1);
  b.UE(2);
  b.UE(2);
  b.UE(4);
  b.U(1, 1);
  for (const uint32_t v : {4, 2, 0, 0, 3, 0, 3, 0, 0})
    b.UE(v);
  b.U(2, 4); // scaling lists, AMP, SAO, PCM
  b.UE(0);
  b.U(3, 3); // long-term pictures, temporal MVP, strong intra smoothing
  b.U(1, 1); // VUI
  b.U(0, 2);
  b.U(transfer ? 1 : 0, 1); // video_signal_type_present_flag
  if (transfer)
  {
    b.U(5, 3);
    b.U(0, 1);
    b.U(1, 1);
    b.U(static_cast<uint32_t>(primaries), 8);
    b.U(static_cast<uint32_t>(transfer), 8);
    b.U(static_cast<uint32_t>(matrix), 8);
  }
  b.U(0, 8); // the rest of the VUI, and no extension
  b.U(0, 1);
  CExtra out;
  out.bytes = {0, 0, 0, 1, 0x42, 0x01};
  int zeros = 0;
  for (const uint8_t v : b.Finish())
  {
    if (zeros >= 2 && v <= 3)
    {
      out.bytes.push_back(3);
      zeros = 0;
    }
    out.bytes.push_back(v);
    zeros = v == 0 ? zeros + 1 : 0;
  }
  return out;
}

int main()
{
  using T = StreamHdrType;
  const T NONE = T::HDR_TYPE_NONE, HDR10 = T::HDR_TYPE_HDR10, HLG = T::HDR_TYPE_HLG, DV = T::HDR_TYPE_DOLBYVISION;
  const auto UNSAID = AVCOL_TRC_UNSPECIFIED, PQ = AVCOL_TRC_SMPTE2084, B67 = AVCOL_TRC_ARIB_STD_B67;

  // ---- the pictures
  Check(HdrTypeOfPicture(NONE, UNSAID, 0, PQ) == HDR10, "nothing said, PQ pictures: HDR10");
  Check(HdrTypeOfPicture(NONE, UNSAID, 0, B67) == HLG, "nothing said, HLG pictures: HLG");
  Check(HdrTypeOfPicture(NONE, AVCOL_TRC_RESERVED0, 0, PQ) == HDR10, "transfer 0 (reserved), PQ pictures: HDR10");
  Check(HdrTypeOfPicture(NONE, UNSAID, 0, AVCOL_TRC_BT709) == NONE, "nothing said, SDR pictures: none");
  Check(HdrTypeOfPicture(NONE, UNSAID, 0, UNSAID) == NONE, "nothing said by either: none");
  Check(HdrTypeOfPicture(NONE, AVCOL_TRC_BT709, 0, PQ) == NONE, "SDR said (BT.709): kept");
  Check(HdrTypeOfPicture(NONE, AVCOL_TRC_BT2020_10, 0, B67) == NONE, "SDR said (BT.2020): kept");
  Check(HdrTypeOfPicture(NONE, UNSAID, 5, PQ) == NONE, "Dolby Vision by its configuration: kept");
  for (const T type : {DV, HDR10, HLG, T::HDR_TYPE_HDR10PLUS})
    Check(HdrTypeOfPicture(type, UNSAID, 0, type == HLG ? PQ : B67) == type, "a type that is said is kept");

  // ---- a stream of an add-on, before it opens
  {
    CDemuxStreamVideo s;
    s.extraData = Sps(9, 16, 9);
    TakeHdrOfParameterSets(s);
    Check(s.hdr_type == HDR10 && s.colorTransferCharacteristic == PQ && s.colorPrimaries == AVCOL_PRI_BT2020 &&
              s.colorSpace == AVCOL_SPC_BT2020_NCL,
          "parameter sets of PQ: HDR10, with their colour");
#ifndef OLD_RULE
    const int lines = CLog::lines;
    TakeHdrOfParameterSets(s);
    Check(s.hdr_type == HDR10 && lines == 1 && CLog::lines == 1, "... taken and told once");
#endif
  }
  {
    CDemuxStreamVideo s;
    s.extraData = Sps(9, 18, 9);
    s.colorPrimaries = AVCOL_PRI_SMPTE432;
    TakeHdrOfParameterSets(s);
    Check(s.hdr_type == HLG && s.colorTransferCharacteristic == B67 && s.colorPrimaries == AVCOL_PRI_SMPTE432 &&
              s.colorSpace == AVCOL_SPC_BT2020_NCL,
          "parameter sets of HLG: HLG; the primaries that the add-on says are kept");
  }
  const auto same = [](CDemuxStreamVideo s, const std::string& what)
  {
    const CDemuxStreamVideo before = s;
    TakeHdrOfParameterSets(s);
    Check(s.hdr_type == before.hdr_type && s.colorTransferCharacteristic == before.colorTransferCharacteristic &&
              s.colorPrimaries == before.colorPrimaries && s.colorSpace == before.colorSpace,
          what);
  };
  CDemuxStreamVideo s;
  s.extraData = Sps(1, 1, 1);
  same(s, "parameter sets of SDR: nothing taken");
  s.extraData = Sps(0, 0, 0);
  same(s, "parameter sets without a colour: nothing taken");
  s.extraData = {};
  same(s, "no parameter sets: nothing taken");
  s.extraData = Sps(9, 16, 9);
  s.codec = AV_CODEC_ID_H264;
  same(s, "another codec: nothing taken");
  s.codec = AV_CODEC_ID_HEVC;
  s.colorTransferCharacteristic = AVCOL_TRC_BT709;
  same(s, "the add-on says SDR: kept");
  s.colorTransferCharacteristic = UNSAID;
  s.hdr_type = DV;
  same(s, "the add-on says Dolby Vision: kept");
  s.hdr_type = NONE;
  s.dovi.dv_profile = 8;
  same(s, "Dolby Vision by its configuration: kept");

  std::printf("%d checks, %d failed\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "PASSED");
  return g_failures != 0;
}
