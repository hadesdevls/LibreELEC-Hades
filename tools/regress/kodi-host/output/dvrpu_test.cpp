// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: what the decoder says of the pictures of a Dolby Vision stream whose RPUs are missing,
// the previous one again or back (CDVDVideoCodecFFmpeg::CheckNativeDVPicture(), out of DVDVideoCodecFFmpeg.cpp by
// dvrpu_gen.py): a base layer that is no picture by itself (profiles 5, 10.0 and 20.0: green and purple as it is) is
// never told to be one, whatever happens to its RPUs. A stream that goes on without them plays on: composed as the last
// picture that had them without what they say of its scene, or as IPT-PQ-c2 where none had, and after two seconds
// rebuilt for its ordinary output until they are back, which the person is told. Any other base layer goes to the
// ordinary output and back, as before; and profile 20.4 is told of as 8.4.
#include "DVPlaybackPolicy.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

// ---- what the function uses of Kodi and of FFmpeg
enum { AVCOL_SPC_BT709 = 1, AVCOL_SPC_UNSPECIFIED = 2, AVCOL_SPC_BT2020_NCL = 9 };
enum { AVCOL_TRC_UNSPECIFIED = 2, AVCOL_TRC_SMPTE2084 = 16, AVCOL_TRC_ARIB_STD_B67 = 18 };
enum { LOGINFO = 1, LOGWARNING = 2 };
enum class StreamHdrType { HDR_TYPE_NONE, HDR_TYPE_HDR10, HDR_TYPE_DOLBYVISION, HDR_TYPE_HLG };
// (metadata here say of which picture they are, and what the bridge made of them)
struct AVDOVIMetadata
{
  enum What { OWN, WITHOUT_SCENE, PLACEHOLDER, PLACEHOLDER_NARROW } what;
  int picture;
};
struct AVMasteringDisplayMetadata {};
struct AVContentLightMetadata {};
static int g_made; // what the bridge was asked to make, in all
static AVDOVIMetadata* dvbridge_without_scene(const AVDOVIMetadata* last, size_t size)
{
  ++g_made;
  return size == sizeof(*last) ? new AVDOVIMetadata{AVDOVIMetadata::WITHOUT_SCENE, last->picture} : nullptr;
}
static AVDOVIMetadata* dvbridge_ipt_placeholder(const AVMasteringDisplayMetadata* mastering, const AVContentLightMetadata*,
                                                bool narrow, size_t* size)
{
  ++g_made;
  *size = sizeof(AVDOVIMetadata);
  return new AVDOVIMetadata{narrow ? AVDOVIMetadata::PLACEHOLDER_NARROW : AVDOVIMetadata::PLACEHOLDER, mastering ? 1 : 0};
}
static void av_free(AVDOVIMetadata* m) { delete m; }
class CDVMetadataBuffer
{
public:
  const uint8_t* Data() const { return m_bytes.empty() ? nullptr : m_bytes.data(); }
  size_t Size() const { return m_bytes.size(); }
  void Reset() { m_bytes.clear(); }
  void Assign(const uint8_t* data, size_t size) { m_bytes.assign(data, data + size); }
  AVDOVIMetadata Is() const { return *reinterpret_cast<const AVDOVIMetadata*>(m_bytes.data()); }

private:
  std::vector<uint8_t> m_bytes;
};
struct VideoPicture
{
  StreamHdrType hdrType = StreamHdrType::HDR_TYPE_DOLBYVISION;
  CDVMetadataBuffer doviMetadata;
  std::optional<int> doviEnhancement;
  bool doviMeasured = false, doviFromCpu = false, doviRpuRepeated = false, doviLayerNotDecoded = false;
  bool doviBaseNever = false, doviNoNative = false;
  bool hasDisplayMetadata = false, hasLightMetadata = false;
  AVMasteringDisplayMetadata displayMetadata;
  AVContentLightMetadata lightMetadata;
  uint8_t doviBaseTransfer = DVBRIDGE::BASE_LAYER_PQ;
  int color_space = AVCOL_SPC_BT2020_NCL, color_transfer = AVCOL_TRC_SMPTE2084, color_range = 0;
};
struct CDVDStreamInfo
{
  struct { uint8_t dv_profile = 0, dv_bl_signal_compatibility_id = 0; } dovi;
};
struct CLog
{
  template<class... A>
  static void Log(int, const char*, A&&...) {}
};
struct StringUtils
{
  template<class... A>
  static std::string Format(const char* text, A&&...) { return text; }
};
// what the player information and the person were told: missing or back, and whether the colours are approximate
struct Told
{
  bool missing, approximate;
  bool operator==(const Told&) const = default;
};
static std::vector<Told> g_told;
void DVBRIDGE::MetadataMissing(bool missing, bool approximate) { g_told.push_back({missing, approximate}); }
void DVBRIDGE::DecoderTook(bool, bool, const CDVDStreamInfo&) {}
struct CDVDVideoCodecFFmpeg
{
  bool m_dvHlg = false, m_dvNativeOutput = false, m_dvConvert = false, m_dvConvertSdr = false, m_dvDecoderTold = false;
  bool m_dvOrdinary = false, m_dvRpuRead = false, m_dvBackAfterReset = false;
  unsigned int m_dvMissingRpu = 0, m_dvPresentRpu = 0, m_dvRpuBack = 48, m_dvRpuReturns = 0;
  void* m_pHardware = this;
  CDVMetadataBuffer m_dvLastOwn, m_dvWithoutOwn;
  CDVDStreamInfo m_hints;
  void ComposeWithoutOwnMetadata(VideoPicture* picture);
  void CheckNativeDVPicture(VideoPicture* picture);
};
#include "dvrpu_methods.inc"

static int g_failed;
static void Check(bool ok, const std::string& what)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what.c_str());
  g_failed += !ok;
}

enum class Rpu { OWN, AGAIN, NONE }; // of a picture: its own, the previous one's, none
struct Colours
{
  int space, transfer;
};
constexpr Colours HDR10{AVCOL_SPC_BT2020_NCL, AVCOL_TRC_SMPTE2084}, HLG{AVCOL_SPC_BT2020_NCL, AVCOL_TRC_ARIB_STD_B67},
    UNSAID{AVCOL_SPC_UNSPECIFIED, AVCOL_TRC_UNSPECIFIED};

// a stream as it plays: natively, or rebuilt
struct Stream
{
  CDVDVideoCodecFFmpeg codec;
  Colours colours;
  int n = 0, last = 0; // the pictures so far, and the last one with metadata of its own
  Stream(int profile, int compatibility, bool native, Colours c) : colours(c)
  {
    codec.m_hints.dovi.dv_profile = profile;
    codec.m_hints.dovi.dv_bl_signal_compatibility_id = compatibility;
    codec.m_dvNativeOutput = native;
    // (an HLG base layer is rebuilt only where the user asks for it: DVPlaybackPolicy.h)
    codec.m_dvHlg = DVBRIDGE::BaseLayerTransferOf(profile, compatibility) == DVBRIDGE::BASE_LAYER_HLG;
    // (what is sent natively is rebuilt where native output is not to be had, but with that setting off)
    codec.m_dvConvert = !codec.m_dvHlg;
    g_told.clear();
  }
  VideoPicture Next(Rpu rpu)
  {
    VideoPicture p;
    p.color_space = colours.space;
    p.color_transfer = colours.transfer;
    ++n;
    if (rpu == Rpu::OWN)
      last = n;
    if (rpu != Rpu::NONE)
    {
      const AVDOVIMetadata m{AVDOVIMetadata::OWN, last};
      p.doviMetadata.Assign(reinterpret_cast<const uint8_t*>(&m), sizeof(m));
    }
    p.doviRpuRepeated = rpu == Rpu::AGAIN;
    if (codec.m_dvHlg)
      p.doviBaseTransfer = DVBRIDGE::BASE_LAYER_HLG;
    codec.CheckNativeDVPicture(&p);
    return p;
  }
  // n pictures; whether every one is as this says
  template<class F>
  bool All(int many, Rpu rpu, F&& as)
  {
    bool ok = true;
    for (int i = 0; i < many; ++i)
      ok &= as(Next(rpu), i);
    return ok;
  }
};

static bool Dolby(const VideoPicture& p) { return p.hdrType == StreamHdrType::HDR_TYPE_DOLBYVISION; }
// nothing that Kodi may take for a picture: Dolby Vision still, its base layer never to be drawn as it is
static bool Never(const VideoPicture& p) { return Dolby(p) && p.doviBaseNever; }
// ... with these metadata, and on its way to native output or to the ordinary one
static bool With(const VideoPicture& p, AVDOVIMetadata::What what, int picture, bool ordinary)
{
  return Never(p) && p.doviNoNative == ordinary && p.doviMetadata.Data() && p.doviMetadata.Is().what == what &&
         p.doviMetadata.Is().picture == picture && p.doviRpuRepeated == (what != AVDOVIMetadata::OWN);
}

int main()
{
  const auto name = [](int profile, int compatibility, bool native) {
    return std::to_string(profile) + "." + std::to_string(compatibility) + (native ? " sent natively" : " rebuilt");
  };
  using M = AVDOVIMetadata;
  for (const bool native : {true, false})
    for (const int profile : {5, 10, 20})
    {
      const std::string of = name(profile, 0, native) + ": ";
      const M::What placeholder = profile == 20 ? M::PLACEHOLDER_NARROW : M::PLACEHOLDER;
      for (const Colours c : {HDR10, UNSAID})
      {
        const std::string says = c.transfer == AVCOL_TRC_SMPTE2084 ? " (its pictures say HDR10)" : "";
        Stream s(profile, 0, native, c);
        const auto own = [&](const VideoPicture& p, int) { return With(p, M::OWN, s.n, false); };
        Check(s.All(200, Rpu::OWN, own) && g_told.empty(), of + "with its RPUs, Dolby Vision" + says);
        // the last picture's again, as the decoder gives them, or none
        for (const Rpu gap : {Rpu::AGAIN, Rpu::NONE})
        {
          const std::string how = gap == Rpu::AGAIN ? "with the previous RPU again, " : "without theirs, ";
          const auto within = [&](const VideoPicture& p, int i) {
            return gap == Rpu::AGAIN && i < 11 ? Never(p) && !p.doviNoNative && p.doviMetadata.Is().what == M::OWN &&
                                                     p.doviMetadata.Is().picture == s.last && p.doviRpuRepeated
                                               : With(p, M::WITHOUT_SCENE, s.last, false);
          };
          Check(s.All(47, gap, within) && s.All(30, Rpu::OWN, own) && s.All(47, gap, within) && s.All(5, Rpu::OWN, own) &&
                    g_told.empty(),
                of + "47 pictures " + how + "twice: it goes on, composed as the last one, its scene left out from the 12th" +
                    says);
        }
        // for good, and back
        const int made = g_made;
        Check(s.All(500, Rpu::NONE, [&](const VideoPicture& p, int i) { return With(p, M::WITHOUT_SCENE, s.last, i >= 47); }) &&
                  g_told == std::vector{Told{true, true}} && g_made == made + 1,
              of + "without them for good: rebuilt for the ordinary output from the 48th on, told once, made once" + says);
        Check(s.All(200, Rpu::OWN, [&](const VideoPicture& p, int i) { return With(p, M::OWN, s.n, i < 47); }) &&
                  g_told == std::vector{Told{true, true}, Told{false, true}},
              of + "and as before 48 pictures after they are back, each with its own meanwhile" + says);
        Check(s.All(48, Rpu::NONE, [&](const VideoPicture& p, int i) { return With(p, M::WITHOUT_SCENE, s.last, i >= 47); }),
              of + "gone again: with those of the last picture that had them, not of the first time" + says);
      }
      // none at all
      Stream none(profile, 0, native, UNSAID);
      Check(none.All(100, Rpu::NONE,
                     [&](const VideoPicture& p, int i) {
                       return i < 11 ? Never(p) && !p.doviMetadata.Data() : With(p, placeholder, 0, true);
                     }) &&
                g_told == std::vector{Told{true, true}},
            of + "without an RPU from the first picture: nothing drawn for 11, then composed as IPT-PQ-c2" +
                (profile == 20 ? " in narrow range" : "") + ", rebuilt, told once");
      // (the setting that rebuilds nothing: it stays as it goes out)
      Stream kept(profile, 0, native, UNSAID);
      kept.codec.m_dvConvert = false;
      if (native)
        Check(kept.All(10, Rpu::OWN, [&](const VideoPicture& p, int) { return With(p, M::OWN, kept.n, false); }) &&
                  kept.All(100, Rpu::NONE,
                           [&](const VideoPicture& p, int) { return With(p, M::WITHOUT_SCENE, kept.last, false); }),
              of + "with nothing to rebuild it: native still, composed as the last one");
      Stream hdr10(profile, 0, native, HDR10);
      if (profile == 20)
        Check(hdr10.All(100, Rpu::NONE,
                        [&](const VideoPicture& p, int i) {
                          return i < 11 ? Never(p) && !p.doviMetadata.Data() : With(p, placeholder, 0, true);
                        }),
              of + "the same though its pictures say HDR10");
      else
        // (a file coded again as HDR10 with the record of its source left in: it played before)
        Check(hdr10.All(100, Rpu::NONE,
                        [](const VideoPicture& p, int i) {
                          return !p.doviBaseNever && !p.doviNoNative &&
                                 (i < 11 ? Dolby(p) : p.hdrType == StreamHdrType::HDR_TYPE_HDR10);
                        }) && g_told == std::vector{Told{true, false}},
              of + "coded again as HDR10, no RPU in it: HDR10 from the 12th picture, as before");
    }
  // base layers that are pictures: the ordinary output while the RPUs are missing, as before, 20.4 as 8.4
  struct Kind
  {
    int profile, compatibility;
    Colours colours;
    StreamHdrType plain;
  };
  for (const Kind k : {Kind{7, 6, HDR10, StreamHdrType::HDR_TYPE_HDR10}, Kind{8, 1, HDR10, StreamHdrType::HDR_TYPE_HDR10},
                       Kind{8, 4, HLG, StreamHdrType::HDR_TYPE_HLG}, Kind{10, 4, HLG, StreamHdrType::HDR_TYPE_HLG},
                       Kind{20, 4, HLG, StreamHdrType::HDR_TYPE_HLG}})
    for (const Rpu missing : {Rpu::NONE, Rpu::AGAIN})
    {
      const std::string of = name(k.profile, k.compatibility, true) + (missing == Rpu::NONE ? ", no RPU: " : ", the previous RPU: ");
      Stream s(k.profile, k.compatibility, true, k.colours);
      const auto plain = [&](const VideoPicture& p) {
        return p.hdrType == k.plain && !p.doviMetadata.Data() && p.doviBaseTransfer == DVBRIDGE::BASE_LAYER_PQ;
      };
      bool ok = s.All(100, Rpu::OWN, [](const VideoPicture& p, int) { return Dolby(p) && !p.doviBaseNever; });
      ok &= s.All(100, missing, [&](const VideoPicture& p, int i) { return !p.doviBaseNever && (i < 11 ? Dolby(p) : plain(p)); });
      ok &= s.All(100, Rpu::OWN, [&](const VideoPicture& p, int i) { return !p.doviBaseNever && (i < 47 ? plain(p) : Dolby(p)); });
      Check(ok && g_told == std::vector{Told{true, false}, Told{false, false}},
            of + "its base layer from the 12th, and Dolby Vision again 48 pictures after they are back");
    }
  for (const int profile : {8, 10, 20})
  {
    Stream s(profile, 4, false, HLG);
    Check(s.All(60, Rpu::OWN, [](const VideoPicture& p, int) {
            return p.hdrType == StreamHdrType::HDR_TYPE_HLG && !p.doviMetadata.Data() && !p.doviBaseNever;
          }), name(profile, 4, false).substr(0, name(profile, 4, false).find(' ')) + " without native output: HLG at once");
  }
  std::printf("DVRPU-TEST %s\n", g_failed ? "FAILED" : "PASSED");
  return g_failed != 0;
}
