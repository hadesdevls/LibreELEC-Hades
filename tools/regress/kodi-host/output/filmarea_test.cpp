// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
//
// The active area of a film that has none in its metadata (videoscreen.hadesdvl5form at 5): Kodi's own functions
// (filmarea_gen.py) with the bridge and the GPU in place of the real ones. For which pictures it is asked, what the
// bridge is given for each, and which are measured: none at all with any other form. When the bars go out is checked in
// the group dvbridge-meta (filmarea_test.c), what the display is then sent in its stage serializer.
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "DVEngineSettings.h"
#include "dvbridge_filmarea.h"

namespace
{
int checks{}, failures{};
void Check(bool ok, const char* what)
{
  ++checks;
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  failures += !ok;
}
} // namespace

using namespace KODI::WINDOWING::GBM;
#include "order.inc"

constexpr double DVD_NOPTS_VALUE = -1.0, DVD_TIME_BASE = 1000000.0;
constexpr int LOGINFO = 1;
struct CLog
{
  template<typename... A>
  static void Log(int, const char*, A&&...)
  {
    ++lines;
  }
  static inline int lines = 0;
};
namespace KODI::UTILS::STEREO3D
{
enum class Role { NONE, LEFT };
}
// the metadata of a picture: whether it has a level 5 block, whether it can be read, and its cut
struct AVDOVIMetadata
{
  bool block, readable;
  struct Color { int scene_refresh_flag; } color;
};
const AVDOVIMetadata::Color* av_dovi_get_color(const AVDOVIMetadata* m) { return &m->color; }
struct CDVMetadataBuffer
{
  AVDOVIMetadata m{};
  const uint8_t* Data() const { return reinterpret_cast<const uint8_t*>(&m); }
  size_t Size() const { return sizeof m; }
};
const char dvbridge_l5_no_block[] = "none", dvbridge_l5_unreadable[] = "unreadable";
const char* dvbridge_l5_area(const void* metadata, size_t, int w, int h, bool, int area[4], bool*, unsigned offsets[4])
{
  const auto* m = static_cast<const AVDOVIMetadata*>(metadata);
  if (!m->readable)
    return dvbridge_l5_unreadable;
  if (!m->block)
    return dvbridge_l5_no_block;
  area[0] = 0, area[1] = 200, area[2] = w, area[3] = h - 200;
  if (offsets)
    offsets[0] = offsets[1] = 0, offsets[2] = offsets[3] = 200;
  return nullptr;
}
struct CDVBridgeGLES
{
  struct Layer
  {
    unsigned int video{7};
    int stereo{0}, width{3840}, height{2160};
    double pts{0};
  };
  static bool L5LeftAside(unsigned int, const unsigned int*) { return leftAside; }
  void SetMeasuredArea(const unsigned int* b)
  {
    ++areas;
    area = b ? std::optional(std::vector<unsigned int>(b, b + 4)) : std::nullopt;
  }
  void SetDarkBars(const unsigned int* b) { dark = b ? std::optional(std::vector<unsigned int>(b, b + 4)) : std::nullopt; }
  bool LowLatency() const { return ll; }
  bool Tunnel() const { return tunnel; }
  static inline bool leftAside = false;
  bool ll{false}, tunnel{false};
  std::optional<std::vector<unsigned int>> area, dark;
  int areas{0};
};

struct CWinSystemGbmGLESContext
{
  CDVEngineSettings m_dvEngine;
  CDVBridgeGLES drawer;
  CDVBridgeGLES* m_dvBridge{&drawer};
  KODI::UTILS::STEREO3D::Role m_stereoRole{KODI::UTILS::STEREO3D::Role::NONE};
  dvbridge_darkbars m_dvDarkBars{};
  dvbridge_filmarea m_dvFilmArea{};
  bool m_dvFilmAreaAsked{false};
  double m_dvL5SubmittedPts{DVD_NOPTS_VALUE};
  int collected{0}, submitted{0};
  bool measures{true}; // the GPU takes the picture

  bool DVDarkBarsAsked(const CDVBridgeGLES::Layer& layer, float black) const;
  void DVDarkBars(CDVBridgeGLES& b, const CDVBridgeGLES::Layer& layer, const CDVMetadataBuffer* m, float black);
  void DVDarkBarsMeasure(const CDVBridgeGLES::Layer& layer, const CDVMetadataBuffer* m, float black, bool hlg);
  bool DVFilmArea(const CDVBridgeGLES::Layer& layer, const CDVMetadataBuffer& metadata, bool own);
  void DVL5Collect() { ++collected; }
  bool DVL5Submit(const CDVBridgeGLES::Layer& layer, bool)
  {
    if (!measures)
      return false;
    ++submitted;
    m_dvL5SubmittedPts = layer.pts;
    return true;
  }
};
#include "filmarea.inc"

using Form = CDVEngineSettings::L5Form;
namespace
{
//! a picture, as RenderDVBridge() has it: whether bars went to the display
bool Picture(CWinSystemGbmGLESContext& w, const CDVBridgeGLES::Layer& layer, const CDVMetadataBuffer& m, bool own = false, float black = 0.0f)
{
  const bool bars = w.DVFilmArea(layer, m, own);
  w.DVDarkBars(w.drawer, layer, &m, black);
  w.DVDarkBarsMeasure(layer, &m, black, false);
  return bars;
}
CDVMetadataBuffer Rpu(bool block, bool cut = false, bool readable = true)
{
  CDVMetadataBuffer m;
  m.m = {block, readable, {cut}};
  return m;
}
//! bars of 276 rows, measured in the video
void Seen(CWinSystemGbmGLESContext& w, unsigned int video = 7)
{
  dvbridge_darkbars_video(&w.m_dvDarkBars, video);
  w.m_dvDarkBars.pair[1].bars[0] = w.m_dvDarkBars.pair[1].bars[1] = 138;
}
} // namespace

int main()
{
  Check(ORDER, "RenderDVBridge() gives the area after a seek is told and before anything reads the picture's metadata, does not "
               "keep a paused picture that has it, and measures the picture after it is drawn");
  const std::vector<unsigned int> none(4, 0), bars{0, 0, 276, 276};
  CDVBridgeGLES::Layer layer;

  // every form of before: nothing is given, nothing is measured, nothing is looked for in the GPU
  bool quiet = true;
  for (const Form form : {Form::PLACED, Form::AS_GIVEN, Form::NONE, Form::UNMADE, Form::ZERO})
  {
    CWinSystemGbmGLESContext w;
    w.m_dvEngine.l5Form = form;
    Seen(w);
    for (int i = 0; i < 240; ++i)
    {
      layer.pts = i * DVD_TIME_BASE / 24;
      quiet = quiet && !Picture(w, layer, Rpu(false, i % 24 == 0)) && !w.drawer.area;
    }
    quiet = quiet && !w.submitted && !w.collected && !w.m_dvFilmAreaAsked;
  }
  Check(quiet, "the five forms of before: no area given, no picture measured");

  // measured: the whole picture, and its bars from the next cut
  CWinSystemGbmGLESContext w;
  w.m_dvEngine.l5Form = Form::MEASURED;
  layer.pts = 0;
  Check(!Picture(w, layer, Rpu(false, true)) && w.drawer.area == none && w.submitted == 1,
        "a film without an active area: the whole picture given, and its first picture measured");
  Seen(w);
  layer.pts = DVD_TIME_BASE / 24;
  Check(!Picture(w, layer, Rpu(false)) && w.drawer.area == none, "its bars, once measured, wait for the end of the scene");
  layer.pts = 2 * DVD_TIME_BASE / 24;
  Check(Picture(w, layer, Rpu(false, true)) && w.drawer.area == bars && CLog::lines == 1, "a cut: they go, and the log says so");
  Check(Picture(w, layer, Rpu(false, true)) && w.drawer.area == bars && CLog::lines == 1, "the same picture again: as it was");
  Check(!w.drawer.dark, "nothing of it is taken for the black of a display (that is for a picture that Hades maps)");

  // a frame of the film with a level 5 block: its own
  int before = w.submitted;
  layer.pts = 10 * DVD_TIME_BASE;
  Check(!Picture(w, layer, Rpu(true)) && !w.drawer.area && w.submitted == before, "a frame with a level 5 block: nothing given, not measured");
  Check(!Picture(w, layer, Rpu(false, false, false)) && !w.drawer.area && w.submitted == before, "metadata that cannot be read: nothing");
  layer.pts += DVD_TIME_BASE;
  Check(Picture(w, layer, Rpu(false)) && w.drawer.area == bars, "the next one without it: the bars");
  Check(!Picture(w, layer, Rpu(false), true) && !w.drawer.area, "metadata that Hades made: nothing given");
  w.drawer.ll = true;
  before = w.submitted;
  layer.pts += 20 * DVD_TIME_BASE;
  Check(!Picture(w, layer, Rpu(false)) && !w.drawer.area && w.submitted == before, "Low-Latency: no metadata, nothing given nor measured for them");
  Picture(w, layer, Rpu(false), false, 0.05f);
  Check(w.drawer.dark == bars && w.submitted == before + 1, "... on a display with a black of its own, the bars of before");
  w.drawer.ll = false;
  w.drawer.tunnel = true;
  Check(!Picture(w, layer, Rpu(false)) && !w.drawer.area, "HDR10 over the tunnel: nothing");
  w.drawer.tunnel = false;
  layer.stereo = 1;
  Check(!Picture(w, layer, Rpu(false)) && !w.drawer.area, "3D: nothing");
  layer.stereo = 0;
  w.m_stereoRole = KODI::UTILS::STEREO3D::Role::LEFT;
  Check(!Picture(w, layer, Rpu(false)) && !w.drawer.area, "... in two streams too");
  w.m_stereoRole = KODI::UTILS::STEREO3D::Role::NONE;
  layer.video = 0;
  Check(!Picture(w, layer, Rpu(false)) && !w.drawer.area, "a picture of no video: nothing");
  layer.video = 7;
  layer.pts = DVD_NOPTS_VALUE;
  Check(!Picture(w, layer, Rpu(false)) && !w.drawer.area, "a picture without a time: nothing");

  // a GPU that measures nothing: the whole picture, and no error
  CWinSystemGbmGLESContext weak;
  weak.m_dvEngine.l5Form = Form::MEASURED;
  weak.measures = false;
  bool whole = true;
  for (int i = 0; i < 2400; ++i)
  {
    layer.pts = i * DVD_TIME_BASE / 24;
    whole = whole && !Picture(weak, layer, Rpu(false, i % 48 == 0)) && weak.drawer.area == none;
  }
  Check(whole && weak.collected && !weak.m_dvDarkBars.asked, "a GPU that measures nothing: the whole picture to the end");

  std::printf("FILMAREA %s (%d checks, %d failures)\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures ? 1 : 0;
}
