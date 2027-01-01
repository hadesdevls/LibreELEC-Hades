/* SPDX-License-Identifier: GPL-2.0-or-later
 * Hades. Driver-free dependencies of peak_route.inc. The sample queue, the decision to use a
 * measurement, scene map and redraw rules are built from the player. No textures are allocated.
 */
#pragma once
#include "dvbridge_scene_map.h"
#include "dvbridge_measured.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

enum { VS_TONEMAPMETHOD_OFF, VS_TONEMAPMETHOD_REINHARD, VS_TONEMAPMETHOD_ACES,
       VS_TONEMAPMETHOD_HABLE, VS_TONEMAPMETHOD_BT2390, VS_TONEMAPMETHOD_BT2390_LIBPLACEBO };
#include "peak_policy.inc"

enum class StreamHdrType { HDR_TYPE_NONE, HDR_TYPE_HDR10, HDR_TYPE_DOLBYVISION, HDR_TYPE_HLG,
                           HDR_TYPE_HDR10PLUS };
constexpr double DVD_TIME_BASE = 1000000.0, DVD_NOPTS_VALUE = 0xFFF0000000000000;
enum { VA_INVALID_ID = -1, VA_FOURCC_NV12, VA_FOURCC_P010, VA_FOURCC_P012, VA_FOURCC_P016 };
enum { DVBRIDGE_NV12, DVBRIDGE_P010, DVBRIDGE_P012, DVBRIDGE_P016 };
enum { FIELD_FULL, GL_TEXTURE_2D, LOGINFO, DVBRIDGE_PLAIN_HDR, AVCOL_TRC_SMPTE2084,
       AVCOL_TRC_ARIB_STD_B67, AVCOL_PRI_BT2020, AVCOL_SPC_BT2020_NCL };
constexpr unsigned DVP_FLAG_INTERLACED = 1;
using AVChromaLocation = int;
struct Q { int num = 0, den = 1; };
double av_q2d(Q q) { return double(q.num) / q.den; }
struct Tags
{
  bool hasLightMetadata{}, hasDisplayMetadata{}, hdr10PlusDynamic{};
  struct { bool has_luminance{}; Q min_luminance{}, max_luminance{}; } displayMetadata;
  struct { unsigned MaxCLL{}, MaxFALL{}; } lightMetadata;
};
struct CVideoBuffer { virtual ~CVideoBuffer() = default; };
struct CVaapiRenderPicture final : CVideoBuffer
{
  struct { int videoSurface = 88, fourcc = VA_FOURCC_P010; } procPic;
};
struct VideoPicture : Tags
{
  CVideoBuffer* videoBuffer{};
  int iWidth{3840}, iHeight{2160}, color_range{}, stereoMode{};
  int color_transfer{AVCOL_TRC_SMPTE2084}, color_space{AVCOL_SPC_BT2020_NCL};
  int color_primaries{AVCOL_PRI_BT2020};
  unsigned iFlags{}, doviVideo{5};
  StreamHdrType hdrType{StreamHdrType::HDR_TYPE_HDR10};
  bool doviBaseIsPicture{};
  double pts{40000};
  struct { bool has{}; bool Data() const { return has; } } doviMetadata;
};
struct PictureBuffer : Tags
{
  struct Plane { unsigned id{}, texwidth{}, texheight{}; };
  Plane fields[1][2]{};
  int doviChroma{}, m_srcColTransfer{AVCOL_TRC_SMPTE2084};
  bool m_srcFullRange{}, sceneMeasured{true};
  unsigned doviVideo{5}, doviSerial{1};
  double scenePts{40000}, doviDuration{40000};
};
struct dvbridge_plain
{
  int sdr{DVBRIDGE_PLAIN_HDR};
  bool hlg{}, full_range{};
  float min_luma{}, max_luma{}, max_cll{}, max_fall{};
  struct { bool present{}, at_peak{}; float max_pq{}, avg_pq{}; } scene;
  struct { bool present{}; } hdr10plus;
};
struct CDVBridgeGLES
{
  struct Layer
  {
    int layout{}, stereo{}, chroma{};
    unsigned width{}, height{}, video{};
    double pts{}, duration{};
    struct { unsigned id{}; int width{}, height{}; } planes[2];
  };
};
struct CLog { template<class... Args> static void Log(Args&&...) {} };
float PqToNits(float) { return 0; } // Logging only.
namespace KODI::UTILS::STEREO3D
{
bool IsStereo(int mode) { return mode != 0; }
}
namespace DVBRIDGE
{
bool WantsPlainMapping(const VideoPicture*, int, bool = false);
}

struct Samples
{
  bool available{}, current{true};
  unsigned code{};
  float grid{};
  double pts{};
  bool finishing{}; // The GPU has it soon after the draw asks for it.
};
void dvbridge_measure_reset(Samples* s) { *s = {}; }
bool dvbridge_measure_wait(Samples* s, double pts, uint64_t tag, uint64_t ns);
unsigned dvbridge_measure_collect(Samples* s,
    void (*give)(const dvbridge_measured_raw*, uint64_t, void*), void* context);
extern "C" bool dvbridge_measured_reduce(dvbridge_measured*, const dvbridge_measured_raw* raw,
                                           dvbridge_measured_picture* p)
{
  *p = {};
  p->pts = raw->pts;
  p->max = raw->rows[0];
  p->content = p->max > 0;
  p->avg = raw->rows[1];
  std::fill_n(p->grid, DVBRIDGE_MEASURED_GRID, p->avg);
  return true;
}
struct Win { virtual ~Win() = default; };
struct CServiceBroker
{
  inline static Win* win{};
  static Win* GetWinSystem() { return win; }
};
namespace KODI::WINDOWING::GBM
{
namespace BY_HAND
{
inline float peak{};
inline unsigned reads{};
float FilmPeak(unsigned) { ++reads; return peak; }
}
struct CWinSystemGbmGLESContext final : Win
{
  bool sdr{true}, forced{}, wanted{true}, ready{true}, takeStereo{};
  bool restart{};
  int result{1};
  uint64_t m_sceneEpoch{2};
  unsigned discards{}, draws{}, asked{}, m_sceneFrames{}, m_sceneLate{}, m_handMeasured{}, m_handHdr10{};
  bool m_sceneBurntTold{}, m_sceneTold{};
  float m_sceneOwnLight{-1};
  double m_scenePts{DVD_NOPTS_VALUE};
  std::vector<double> m_sceneSubmitted;
  std::optional<uint64_t> m_sceneDrainEpoch;
  std::optional<uint64_t> m_sceneWaitedEpoch;
  unsigned waits{}; // How many draws waited for the GPU
  std::optional<unsigned> soon; // What the GPU will say of the pictures asked for from now on
  dvbridge_scene_map m_sceneMap{};
  std::unique_ptr<Samples> m_sceneMeasure = std::make_unique<Samples>();
  std::unique_ptr<dvbridge_measured, decltype(&dvbridge_measured_destroy)> m_sceneMeasured{
      nullptr, dvbridge_measured_destroy};
  struct FilmByHand
  {
    float peak{};
    struct { float rise{}, fall{}; } speeds;
  } byHand;
  dvbridge_plain drawn{};
  CWinSystemGbmGLESContext()
  {
    auto params = dvbridge_measured_default_params;
    params.avg_floor = 0;
    m_sceneMeasured.reset(dvbridge_measured_create(&params));
    if (!m_sceneMeasured)
      std::abort();
    CServiceBroker::win = this;
    BY_HAND::peak = 0;
    BY_HAND::reads = 0;
  }
  ~CWinSystemGbmGLESContext() override { CServiceBroker::win = nullptr; }
  bool SupportsPlainMapping() const { return sdr; }
  bool PlainMappingChosen(const VideoPicture&) const { return forced; }
  bool StereoPictureTaken(const VideoPicture&, bool) const { return takeStereo; }
  bool SceneMappingWanted() const { return wanted; }
  uint64_t SceneMeasurementEpoch() const { return m_sceneEpoch; }
  const FilmByHand& FilmNow(unsigned) { byHand.peak = BY_HAND::peak; return byHand; }
  void FilmBlackSeen(unsigned, double, float, bool) {}
  void FilmPeakInto(unsigned video, dvbridge_plain& plain);
  void SceneOf(const CDVBridgeGLES::Layer&, dvbridge_plain&, bool* = nullptr);
  void SceneCollectMeasurements();
  bool SceneMeasureReady()
  {
    if (std::exchange(restart, false))
    {
      ++m_sceneEpoch;
      m_scenePts = DVD_NOPTS_VALUE;
      dvbridge_measure_reset(m_sceneMeasure.get());
      dvbridge_measured_reset(m_sceneMeasured.get(), false);
      dvbridge_scene_map_reset(&m_sceneMap);
    }
    return ready;
  }
  bool SceneMeasurePicture(const CDVBridgeGLES::Layer& layer, bool atDraw = false)
  {
    ++asked;
    if (soon)
      *m_sceneMeasure = Samples{false, true, *soon, 0.1f, layer.pts, true};
    return atDraw;
  }
#include "peak_timing.inc"
#include "peak_discard.inc"
  void DiscardConvertedPicture() { ++discards; drawn = {}; }
  int RenderPlainMapping(const CDVBridgeGLES::Layer&, const dvbridge_plain& p, int, int, unsigned)
  {
    ++draws;
    drawn = p;
    return result;
  }
  void Offer(double pts, unsigned code, float grid = 0.1f, bool current = true)
  {
    *m_sceneMeasure = Samples{true, current, code, grid, pts};
  }
};
}
using KODI::WINDOWING::GBM::CWinSystemGbmGLESContext;
unsigned dvbridge_measure_collect(Samples* s,
    void (*give)(const dvbridge_measured_raw*, uint64_t, void*), void* context)
{
  if (!std::exchange(s->available, false))
    return 0;
  auto* w = static_cast<CWinSystemGbmGLESContext*>(context);
  dvbridge_measured_raw raw{};
  const float rows[] = {float(s->code) / 4095.0f, s->grid};
  raw.pts = s->pts;
  raw.rows = rows;
  give(&raw, w->m_sceneEpoch - !s->current, context);
  return 0;
}
bool dvbridge_measure_wait(Samples* s, double pts, uint64_t tag, uint64_t ns)
{
  auto* w = static_cast<CWinSystemGbmGLESContext*>(CServiceBroker::win);
  ++w->waits;
  // Never more than a picture at 24 Hz: the first draw after a seek is not to be late.
  if (tag != w->m_sceneEpoch || pts != s->pts || ns > 41'000'000 || !s->finishing)
    return false;
  s->finishing = false;
  s->available = true;
  return true;
}
struct CLinuxRendererGLES
{
  virtual ~CLinuxRendererGLES() = default;
  virtual bool CanMeasureScene(const VideoPicture&) const { return false; }
  virtual bool CanConvertDV(const VideoPicture&) const { return true; }
  bool WantsPlainMapping(const VideoPicture&) const;
  bool convert{};
  bool WantsDVConversion(const VideoPicture&) const { return convert; }
  struct { int m_ToneMapMethod{VS_TONEMAPMETHOD_BT2390}; } m_videoSettings;
};
struct CRendererVAAPIGLES : CLinuxRendererGLES
{
  int m_vaapiFourcc{VA_FOURCC_P010}, m_textureTarget{GL_TEXTURE_2D}, m_renderOrientation{};
  unsigned m_sourceWidth{3840}, m_sourceHeight{2160};
  int m_sourceRect{}, m_destRect{}, stereo{};
  bool m_isVAAPIBuffer{true}, m_plainAdapt{};
  std::atomic<bool> m_plainMap{true};
  PictureBuffer m_buffers[1];
  DVBRIDGE::MeasuredFilmPeak m_measuredPeak;
#include "peak_decisions.inc"
  bool CanMeasureScene(const VideoPicture&) const override;
  bool CanConvertDV(const VideoPicture&) const override;
  int RenderPlainMapping(int idx);
  int StereoPacking() const { return stereo; }
  void PlainHdr10Plus(bool present, int, dvbridge_plain& p) { p.hdr10plus.present = present; }
};
#include "peak_route.inc"
