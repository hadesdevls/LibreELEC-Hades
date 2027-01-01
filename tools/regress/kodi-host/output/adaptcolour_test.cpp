// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// adaptcolour_test.cpp: a stream whose pictures go from HDR10 to HLG or SDR and back, as live television and joined
// files do, with what the tree has (adaptcolour_gen.py):
//  - HDR10 adapted to the display (videoscreen.hadeshdr10adapt): what each picture is drawn as is what the display is
//    told; only a picture of PQ in BT.2020 is adapted, and one of another colour takes nothing from the decision of the
//    video nor decides for the others; what the player information says of it;
//  - Dolby Vision made from HDR10, HDR10+ or HLG: only of pictures of the transfer that the stream was opened with.
#include "utils/HdrColour.h"
#include "windowing/gbm/HDR10Adapt.h"

extern "C"
{
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/rational.h>
}

#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <string>

constexpr int LOGINFO = 1, EGL_OPENGL_ES3_BIT = 1, DVP_FLAG_INTERLACED = 1;
struct CLog
{
  template<typename... A>
  static void Log(int, const char*, A&&...)
  {
    ++lines;
  }
  static inline int lines = 0;
};
namespace StringUtils
{
template<typename... A>
std::string Format(const char*, A&&...)
{
  return "shown";
}
} // namespace StringUtils
struct VideoPicture
{
  AVColorTransferCharacteristic color_transfer = AVCOL_TRC_SMPTE2084;
  AVColorPrimaries color_primaries = AVCOL_PRI_BT2020;
  AVColorSpace color_space = AVCOL_SPC_BT2020_NCL;
  StreamHdrType hdrType = StreamHdrType::HDR_TYPE_HDR10, hdrTypeAlt = StreamHdrType::HDR_TYPE_NONE;
  unsigned int iFlags = 0;
  std::string stereoMode, strDVELType;
  bool hasDisplayMetadata = false, hasLightMetadata = false;
  AVMasteringDisplayMetadata displayMetadata{};
  AVContentLightMetadata lightMetadata{};
  std::optional<int> hdr10PlusVsif;
  int doviBaseTransfer = 0;
  void SetParams(const VideoPicture& other) { *this = other; }
};
struct CSettings
{
  static constexpr int SETTING_VIDEOSCREEN_HADESHDR10ADAPT = 1, SETTING_VIDEOSCREEN_HADESDVHDR10MAP = 2,
                       SETTING_VIDEOSCREEN_HADESDVHDR10PEAK = 3;
  bool GetSetting(int) const { return true; }
  int GetInt(int id) const { return id == SETTING_VIDEOSCREEN_HADESHDR10ADAPT ? adapt : 0; }
  static inline int adapt = 1;
};
namespace KODI::UTILS::STEREO3D
{
bool IsStereo(const std::string& mode)
{
  return !mode.empty();
}
} // namespace KODI::UTILS::STEREO3D

using namespace KODI::WINDOWING::GBM;
struct dvbridge_hdr10_mapping
{
  bool enabled;
  int target;
  float peak;
  int gamut;
};
constexpr int DVBRIDGE_HDR10_TARGET_HDR10 = 0;
bool dvbridge_hdr10_gamut_xy(int, float* xy)
{
  for (int i = 0; i < 8; ++i)
    xy[i] = 0.3f;
  return true;
}
bool dvbridge_hdr10_custom_xy(const dvbridge_hdr10_mapping*, float*)
{
  return false;
}
struct CWindow
{
  std::shared_ptr<CSettings> SettingsNow() const { return std::make_shared<CSettings>(); }
  bool HdrAsSdr(const VideoPicture&) const { return false; }
  double DisplayHdrPeak() const { return 1000; }
  struct Colour
  {
    int transfer = 0;
  };
  Colour GetSourceColour() const { return {source.color_transfer}; }
  void Hdr10AdaptTell(const HDR10_ADAPT::CState::Snapshot& s, bool, bool)
  {
    if (s.decision.verdict != HDR10_ADAPT::Verdict::OFF && s.decision.verdict != HDR10_ADAPT::Verdict::NOT_HDR10)
      ++told;
  }
  dvbridge_hdr10_mapping TakeHdr10AdaptMapping(const VideoPicture&) { return {true, DVBRIDGE_HDR10_TARGET_HDR10, 1000, 0}; }
  void DVConversionAhead(bool) {}
#include "window.inc"
  HDR10_ADAPT::CState m_hdr10Adapt;
  std::atomic<int64_t> m_hdr10AdaptShownNs{0};
  std::atomic<uint32_t> m_hdr10AdaptColourTold{UINT32_MAX};
  bool m_measuringHdr = false, m_dvConvertDisplay = true, m_plainDisabled = false;
  int m_renderableType = EGL_OPENGL_ES3_BIT, told = 0;
  VideoPicture source;
};
struct CDVBridgeGLES
{
  static bool ConversionOutputAdapted(const VideoPicture&, VideoPicture&, const dvbridge_hdr10_mapping&);
};
#include "adapted.inc"
namespace DVBRIDGE
{
void PlainMappingFailed(const char*)
{
}
constexpr int BASE_LAYER_PQ = 0, BASE_LAYER_HLG_TO_PQ = 3;
int BaseLayerTransferOf(unsigned int, unsigned int)
{
  return BASE_LAYER_PQ;
}
} // namespace DVBRIDGE

//! The renderer, as far as the choice goes: what a picture is drawn as, and what the display is told
struct Shown
{
  bool adapted = false;
  VideoPicture told;
};
Shown Show(CWindow& window, const VideoPicture& picture)
{
  CWindow* dvWindow = &window;
  const bool convert = false, plain = false;
  const auto WantsDVBridge = [](const VideoPicture&) { return false; };
  const auto WantsHdr10Adapt = [&](const VideoPicture& p) { return window.Hdr10AdaptWanted(p); };
  VideoPicture hdr10;
#include "configure.inc"
  window.source = picture;
  if (adapt)
    window.m_hdr10AdaptShownNs = std::chrono::steady_clock::now().time_since_epoch().count();
  else
    window.m_hdr10AdaptShownNs = 0;
  return {adapt, adapt ? hdr10 : picture};
}

//! The decoder, as far as the type of its pictures goes
struct CCodec
{
  struct
  {
    StreamHdrType hdrType = StreamHdrType::HDR_TYPE_DOLBYVISION;
    AVColorTransferCharacteristic colorTransferCharacteristic = AVCOL_TRC_SMPTE2084;
    struct
    {
      unsigned int dv_profile = 0, dv_bl_signal_compatibility_id = 0;
    } dovi;
  } m_hints;
  bool m_dvFromHdr10Plus = false, m_dvMeasured = true, m_dvHlg = false, m_dvNativeOutput = true;
  bool m_dvColourSeen = false, m_dvColourOther = false;
  VideoPicture Decode(AVColorTransferCharacteristic transfer)
  {
    VideoPicture picture;
    VideoPicture* pVideoPicture = &picture;
    picture.color_transfer = transfer;
#define HAVE_DVBRIDGE
#include "codec.inc"
    return picture;
  }
};

static int checks = 0, failures = 0;
static void Check(bool ok, const char* what)
{
  ++checks;
  if (!ok)
    ++failures;
  std::printf("%s%s\n", ok ? "ok: " : "FAIL: ", what);
}

static VideoPicture Picture(AVColorTransferCharacteristic transfer, int peak = 4000)
{
  VideoPicture p;
  p.color_transfer = transfer;
  if (transfer == AVCOL_TRC_BT709)
  {
    p.color_primaries = AVCOL_PRI_BT709;
    p.color_space = AVCOL_SPC_BT709;
  }
  if (transfer == AVCOL_TRC_SMPTE2084 && peak)
  {
    p.hasDisplayMetadata = true;
    p.displayMetadata.has_luminance = 1;
    p.displayMetadata.max_luminance = av_make_q(peak, 1);
    p.displayMetadata.min_luminance = av_make_q(1, 10000);
  }
  return p;
}

//! What is drawn (PQ where it is adapted, else the picture as it is) is what the display is told
static bool Right(const Shown& shown, const VideoPicture& picture, bool adapted)
{
  return shown.adapted == adapted && shown.told.color_transfer == picture.color_transfer &&
         shown.told.color_primaries == picture.color_primaries && shown.told.color_space == picture.color_space &&
         (!adapted || (picture.color_transfer == AVCOL_TRC_SMPTE2084 && !shown.told.hdr10PlusVsif &&
                       av_q2d(shown.told.displayMetadata.max_luminance) == 1000));
}

int main()
{
  const VideoPicture pq = Picture(AVCOL_TRC_SMPTE2084), hlg = Picture(AVCOL_TRC_ARIB_STD_B67),
                     sdr = Picture(AVCOL_TRC_BT709);
  const auto adapt = [](CWindow& w)
  {
    std::map<std::string, std::string> info;
    w.PlayerInformation(info);
    return info["hades.out.adapt"] + "|" + info["hades.out.adaptpeaks"];
  };
  {
    CWindow w;
    Check(Right(Show(w, pq), pq, true) && w.told == 1 && adapt(w) == "always|shown", "an HDR10 video is adapted to the display");
    Check(Right(Show(w, hlg), hlg, false), "... and what goes on in HLG goes out as HLG");
    Check(adapt(w) == "|", "... of which the player information says nothing of adapting it");
    Check(Right(Show(w, sdr), sdr, false), "... in SDR, as SDR");
    Check(Right(Show(w, pq), pq, true) && w.told == 1 && adapt(w) == "always|shown", "... and in HDR10 again, adapted again");
  }
  for (const auto* first : {&hlg, &sdr})
  {
    CWindow w;
    Check(Right(Show(w, *first), *first, false) && w.told == 0 && Right(Show(w, pq), pq, true) && w.told == 1,
          first == &hlg ? "a video that begins in HLG: its HDR10 is adapted" : "one that begins in SDR: its HDR10 is adapted");
  }
  {
    CWindow w;
    VideoPicture other = pq;
    other.color_space = AVCOL_SPC_BT709;
    Check(!Show(w, other).adapted && !Show(w, other).adapted && w.told == 1 && Right(Show(w, pq), pq, true),
          "PQ with another matrix is not adapted, and that is told once");
  }
  {
    CWindow w;
    CSettings::adapt = 2;
    const VideoPicture dark = Picture(AVCOL_TRC_SMPTE2084, 600);
    Check(!Show(w, dark).adapted && adapt(w) == "notbrighter|shown" && !Show(w, hlg).adapted && !Show(w, pq).adapted,
          "automatic: the decision of the video stays the one of its first HDR10 picture");
    w.m_hdr10Adapt.Reset();
    Check(Show(w, pq).adapted, "... and the next video decides again");
    CSettings::adapt = 1;
  }
  {
    VideoPicture plus = pq, out;
    plus.hdr10PlusVsif = 1;
    const dvbridge_hdr10_mapping mapping{true, DVBRIDGE_HDR10_TARGET_HDR10, 1000, 0};
    VideoPicture p709 = pq;
    p709.color_primaries = AVCOL_PRI_BT709;
    Check(CDVBridgeGLES::ConversionOutputAdapted(plus, out, mapping) && !out.hdr10PlusVsif &&
              !CDVBridgeGLES::ConversionOutputAdapted(hlg, out, mapping) &&
              !CDVBridgeGLES::ConversionOutputAdapted(sdr, out, mapping) &&
              !CDVBridgeGLES::ConversionOutputAdapted(p709, out, mapping),
          "nothing is told of an adapted picture that is not PQ in BT.2020");
  }

  using T = StreamHdrType;
  const auto type = [](CCodec& codec, AVColorTransferCharacteristic transfer) { return codec.Decode(transfer).hdrType; };
  for (const bool plus : {false, true})
  {
    CCodec codec;
    codec.m_dvFromHdr10Plus = plus;
    codec.m_dvMeasured = !plus;
    Check(type(codec, AVCOL_TRC_BT709) == T::HDR_TYPE_DOLBYVISION &&
              type(codec, AVCOL_TRC_SMPTE2084) == T::HDR_TYPE_DOLBYVISION &&
              type(codec, AVCOL_TRC_UNSPECIFIED) == T::HDR_TYPE_DOLBYVISION,
          plus ? "Dolby Vision made from HDR10+ of the pictures of the stream" : "Dolby Vision made from HDR10 of the pictures of the stream");
    Check(type(codec, AVCOL_TRC_ARIB_STD_B67) == T::HDR_TYPE_HLG && type(codec, AVCOL_TRC_BT709) == T::HDR_TYPE_NONE &&
              type(codec, AVCOL_TRC_BT2020_10) == T::HDR_TYPE_NONE,
          "... and those that are HLG or SDR after them go out as that");
    Check(type(codec, AVCOL_TRC_SMPTE2084) == T::HDR_TYPE_DOLBYVISION, "... until HDR10 comes back");
    codec.m_dvNativeOutput = false;
    Check(type(codec, AVCOL_TRC_SMPTE2084) == T::HDR_TYPE_HDR10, "... and HDR10 where there is no native output");
  }
  {
    CCodec codec;
    codec.m_dvHlg = true;
    const VideoPicture first = codec.Decode(AVCOL_TRC_BT2020_10), next = codec.Decode(AVCOL_TRC_ARIB_STD_B67);
    Check(first.hdrType == T::HDR_TYPE_DOLBYVISION && next.hdrType == T::HDR_TYPE_DOLBYVISION &&
              next.doviBaseTransfer == DVBRIDGE::BASE_LAYER_HLG_TO_PQ,
          "Dolby Vision made from HLG, converted to PQ");
    const VideoPicture other = codec.Decode(AVCOL_TRC_SMPTE2084);
    Check(other.hdrType == T::HDR_TYPE_HDR10 && other.doviBaseTransfer == DVBRIDGE::BASE_LAYER_PQ,
          "... but HDR10 that comes in it is HDR10, converted from nothing");
    codec.m_dvNativeOutput = false;
    const VideoPicture plain = codec.Decode(AVCOL_TRC_ARIB_STD_B67);
    Check(plain.hdrType == T::HDR_TYPE_HLG && plain.doviBaseTransfer == DVBRIDGE::BASE_LAYER_PQ,
          "... and HLG where there is no native output");
  }
  std::printf("ADAPT COLOUR %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures ? 1 : 0;
}
