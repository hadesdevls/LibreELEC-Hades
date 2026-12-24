// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The settings service, frame metadata decoder and last GPU step are stand-ins.
// The settings reads, detector ownership and overlay delivery come from Kodi.
#include "cores/VideoPlayer/VideoRenderers/SubtitleBars.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <map>
#include <string>

#define HAVE_DVBRIDGE 1

struct UserSettings
{
  std::map<std::string, int> store;
  bool GetBool(const char* name) const { return GetInt(name) != 0; }
  int GetInt(const char* name) const
  {
    const auto it = store.find(name);
    return it == store.end() ? 0 : it->second;
  }
  void SetBool(const char* name, bool value) { store[name] = value; }
};

struct CApplicationPlayer
{
  int calls{0};
  bool menu{false};
  bool IsInMenu()
  {
    ++calls;
    return menu;
  }
};

struct CGraphicContext
{
  struct
  {
    bool set{false};
    bool Any() const { return set; }
  } shape;
  const auto& GetScreenShape() const { return shape; }
};

namespace PROJECTOR
{
bool on{false};
bool BarsWanted() { return on; }
} // namespace PROJECTOR
namespace HADES_SCOPES
{
bool on{false};
bool IsActive() { return on; }
} // namespace HADES_SCOPES

struct VideoPicture
{
  struct
  {
    bool available{true};
    const char* Data() const { return available ? "picture" : nullptr; }
    int Size() const { return 7; }
  } doviMetadata;
  bool doviMeasured{false}, doviFromHdr10Plus{false}, doviVideo{true};
  unsigned int iWidth{1920}, iHeight{1080};
  double pts{0};
};

constexpr double DVD_NOPTS_VALUE = -1e10;
constexpr double DVD_TIME_BASE = 1e6;
namespace ACTIVEAREA
{
constexpr int OFF_NO_METADATA = 1;
constexpr int OFF_MEASURED = 2;
struct Decision
{
  int frame{0};
  bool byShape{false};
};
struct Picture
{
  int width{0}, height{0}, noArea{0};
  struct { int x1, y1, x2, y2; } area{};
  bool timed{false}, sceneCut{false};
  double seconds{0};
};
} // namespace ACTIVEAREA

struct Active
{
  int frames{0};
  void Reset() {}
  ACTIVEAREA::Decision Next(const ACTIVEAREA::Picture&) { return {++frames}; }
};

struct CDVBridgeGLES
{
  static bool L5OfPicture(bool original) { return original; }
  static bool L5LeftAside(bool original, const unsigned int*) { return !original; }
};

int reads{0};
int dvbridge_l5_area(const char*, int, int width, int height, bool, int* area, bool*, unsigned int*)
{
  ++reads;
  area[1] = 154;
  area[2] = width;
  area[3] = height - 112;
  return 0;
}

#include "bitmaplive_fixture.h"

namespace
{
int failed{0};

void Check(bool ok, const char* label)
{
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", label);
  if (!ok)
    ++failed;
}

void Changes()
{
  auto& service = CServiceBroker::GetAppComponents();
  auto& values = service.values.store;
  values["subtitles.align"] = static_cast<int>(Align::BOTTOM_OUTSIDE);
  CRenderManager m;
  auto& o = m.m_overlays;
  auto& r = m.renderer;
  const auto change = [&]
  {
    o.LoadBitmapOptions(service.subtitles, service.subtitles.GetAlignment());
  };
  o.SetStereoMode("");
  m.Frame();
  Check(!o.BitmapAreaWanted() && !r.BarsMeasured() && !r.SubtitleBarsOn() && reads == 0 &&
            service.player.calls == 0 && r.m_barsMeasure.count == 0,
        "an old disabled profile needs neither measurements nor menu polling");
  service.Toggle();
  change();
  m.Frame();
  Check(o.m_bitmapPosition && !o.BitmapAreaWanted() && reads == 0 && !r.BarsMeasured(),
        "an old enabled profile still uses ordinary positioning alone");

  values["subtitles.hadesbitmapwhen"] = 1;
  o.SetStereoMode("mono");
  m.Frame();
  Check(o.BitmapAreaWanted() && o.m_bitmapWhen == 1 && r.BarsMeasured() &&
            !r.SubtitleBarsOn() && !o.m_barsOn && !o.m_barsMenu && !o.m_barsInPicture &&
            reads == 1 && service.player.calls == 1,
        "conditional placement alone shares the measurement without switching on bar placement");
  Check(o.m_bars.rows == 112 && o.m_barsTop.rows == 154 && o.m_bars.height == 1080 &&
            o.m_barsTop.height == 1080 && o.m_bars.how == BARS::HOW_L5,
        "the first presentation keeps the original upper and lower level five offsets");

  values["subtitles.hadesbitmapwhen"] = 2;
  values["subtitles.hadesbitmapedge"] = 1;
  change();
  service.player.menu = true;
  m.Frame();
  Check(o.m_bitmapWhen == 2 && o.m_bitmapEdge == 1 && o.m_barsMenu && !o.m_barsOn,
        "the overlay receives menu state even when only the bitmap controls need it");
  service.player.menu = false;
  service.connected = false;
  m.Frame();
  Check(o.m_barsMenu, "a missing player cannot vouch for a menu-free picture");
  service.connected = true;
  m.Frame();
  Check(!o.m_barsMenu && o.m_barsTop.rows == 154 && o.m_bars.rows == 112,
        "returning from the disc menu restores access to the edges");

  const int lookup = reads;
  service.Toggle();
  change();
  m.Frame();
  Check(!o.m_bitmapPosition && !o.BitmapAreaWanted() && !r.BarsMeasured() && lookup == reads &&
            o.m_bars.rows == 0 && o.m_barsTop.rows == 0 && r.m_barsMeasure.count == 1,
        "turning the switch off releases the last consumer and both edges on the next frame");
  m.Frame();
  Check(o.m_bitmapWhen == 0 && o.m_bitmapEdge == 0 && r.m_barsMeasure.count == 1 &&
            values.at("subtitles.hadesbitmapwhen") == 2 && values.at("subtitles.hadesbitmapedge") == 1,
        "the existing shortcut keeps both choices and releases only once");
  service.Toggle();
  change();
  m.Frame();
  Check(o.m_bitmapWhen == 2 && o.m_bitmapEdge == 1 && o.m_bars.rows == 112 && o.m_barsTop.rows == 154,
        "the shortcut restores both saved choices on the first subsequent frame");
  o.SetStereoMode("left_right");
  m.Frame();
  Check(!o.BitmapAreaWanted() && !r.BarsMeasured() && r.m_barsMeasure.count == 2 &&
            o.m_bars.height == 0 && o.m_barsTop.height == 0,
        "a stereoscopic stream drops the two dimensional area request");
  o.SetStereoMode("");
  values["subtitles.hadesbitmapwhen"] = 0;
  values["subtitles.hadesbitmapedge"] = 2;
  change();
  m.Frame();
  Check(o.BitmapAreaWanted() && r.BarsMeasured() && !o.m_barsOn && o.m_bars.rows == 112 &&
            o.m_bitmapWhen == 0 && o.m_bitmapEdge == 2,
        "a special anchor alone requests the picture edges");
  values["subtitles.align"] = static_cast<int>(Align::MANUAL);
  change();
  m.Frame();
  Check(!o.BitmapAreaWanted() && !r.BarsMeasured() && !o.m_bitmapEdge &&
            values.at("subtitles.hadesbitmapedge") == 2,
        "manual calibration suspends the anchor and keeps its stored choice");
  values["subtitles.hadesbitmapwhen"] = 1;
  change();
  m.Frame();
  Check(o.BitmapAreaWanted() && r.BarsMeasured() && !o.m_bitmapEdge && o.m_bitmapWhen == 1,
        "manual calibration can still use the inside condition");
  values["subtitles.align"] = static_cast<int>(Align::TOP_INSIDE);
  values["subtitles.hadesbitmapwhen"] = 0;
  values["subtitles.hadesbars"] = 2;
  r.m_barsSettingRead = {};
  change();
  m.Frame();
  Check(!o.BitmapAreaWanted() && !o.m_bitmapEdge && r.BarsMeasured() && o.m_barsInPicture &&
            o.m_barsOn && o.m_bars.rows == 112,
        "an explicit bar preference takes ownership without interrupting measurement");
  values["subtitles.hadesbars"] = 0;
  r.m_barsSettingRead = {};
  change();
  m.Frame();
  Check(o.BitmapAreaWanted() && o.m_bitmapEdge == 2 && r.BarsMeasured() && !o.m_barsOn,
        "returning from explicit bar placement restores the saved outer anchor");
  values["subtitles.hadesbitmapwhen"] = 4;
  change();
  m.Frame();
  Check(!o.BitmapAreaWanted() && !r.BarsMeasured(),
        "an unknown condition cannot start the detector even with a saved outer anchor");
  values.clear();
}

void Sharing()
{
  auto& service = CServiceBroker::GetAppComponents();
  auto& values = service.values.store;
  values["subtitles.bitmapposition"] = 1;
  values["subtitles.hadesbitmapwhen"] = 2;
  CRenderManager m;
  auto& r = m.renderer;
  auto& o = m.m_overlays;
  const auto invoke = [&]
  {
    o.LoadBitmapOptions(service.subtitles, service.subtitles.GetAlignment());
    m.Frame();
  };
  HADES_SCOPES::on = true;
  invoke();
  service.Toggle();
  invoke();
  Check(!o.BitmapAreaWanted() && r.BarsMeasured() && !r.SubtitleBarsOn() &&
            r.m_barsMeasure.count == 0 && o.m_barsTop.rows == 154,
        "the analyzer keeps its own measurement when the bitmap request ends");
  PROJECTOR::on = true;
  HADES_SCOPES::on = false;
  r.m_barsSettingRead = {};
  invoke();
  Check(!o.BitmapAreaWanted() && r.BarsMeasured() && !r.SubtitleBarsOn() &&
            r.m_barsMeasure.count == 0 && o.m_bars.rows == 112,
        "the projector takes over without enabling subtitle placement");
  PROJECTOR::on = false;
  service.screen.shape.set = true;
  r.m_barsSettingRead = {};
  invoke();
  Check(!o.BitmapAreaWanted() && r.BarsMeasured() && !r.SubtitleBarsOn() && r.m_barsMeasure.count == 0 &&
            r.m_barsMeasure.period == BARS::CBarsMeasureGLES::PERIOD_SHAPE && m.m_Queue[0].zoom.byShape,
        "the shape of the screen takes over, measures more often and asks for the zoom on its own");
  service.screen.shape.set = false;
  service.Toggle();
  r.m_barsSettingRead = {};
  invoke();
  Check(o.BitmapAreaWanted() && r.BarsMeasured() && r.m_barsMeasure.count == 0 &&
            r.m_barsMeasure.period == BARS::CBarsMeasureGLES::PERIOD && !m.m_Queue[0].zoom.byShape,
        "an active bitmap request keeps the detector after the projector and the shape let go");
  service.Toggle();
  invoke();
  Check(!r.BarsMeasured() && !o.BitmapAreaWanted() && r.m_barsMeasure.count == 1,
        "the detector closes once the last of four independent users lets go");
  values.clear();
}

void Metadata()
{
  auto& settings = CServiceBroker::GetAppComponents().values.store;
  settings["subtitles.bitmapposition"] = 1;
  settings["subtitles.hadesbitmapwhen"] = 1;
  CRenderManager m;
  m.m_overlays.SetStereoMode("");
  VideoPicture input;
  reads = 0;
  input.doviMeasured = true;
  m.Frame(input);
  input.doviMeasured = false;
  input.doviFromHdr10Plus = true;
  m.Frame(input);
  input.doviFromHdr10Plus = false;
  input.doviMetadata.available = false;
  m.Frame(input);
  Check(reads == 0 && !m.m_Queue[0].l5Height && !m.m_overlays.m_barsTop.height &&
            !m.m_overlays.m_bars.height && m.renderer.BarsMeasured(),
        "synthesized and missing metadata leave the edges to the measurement");
  input.doviMetadata.available = true;
  input.doviVideo = false;
  m.Frame(input);
  Check(reads == 1 && !m.m_Queue[0].l5Height && !m.m_overlays.m_bars.height,
        "level five explicitly set aside supplies no edge");
  input.doviVideo = true;
  settings["videoplayer.hadesactiveareazoom"] = 1;
  m.Frame(input);
  Check(reads == 2 && m.m_Queue[0].zoom.frame == 1 && !m.m_Queue[0].zoom.byShape && m.m_Queue[0].l5Height == 1080 &&
            m.m_Queue[0].l5Bottom == 112 && m.m_Queue[0].l5Top == 154,
        "zoom and bitmap placement use one accepted metadata read for both edges");
  input.doviMetadata.available = false;
  m.Frame(input);
  Check(reads == 2 && m.m_Queue[0].zoom.frame == 2 && m.m_Queue[0].l5Height == 0 &&
            m.m_Queue[0].l5Top == 0 && m.m_Queue[0].l5Bottom == 0,
        "the next picture cannot inherit a previous slot's metadata");
}
} // unnamed namespace

int main()
{
  Changes();
  Sharing();
  Metadata();
  std::printf("BITMAPLIVE %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
