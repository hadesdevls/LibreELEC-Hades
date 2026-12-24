/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (1.0 RC4): the callers of what lets go of the reads of the connector and
 * of the lists of resolutions (utils/RetiredKept.h), compiled and run on the host as the tree has them
 * (pieces_gen.py takes them out of it): CDRMUtils::SetMode() and CDRMUtils::TakeConnectorModes() with the real
 * CDRMConnector (DRMConnector.cpp, DRMObject.cpp) over the libdrm of a script, and
 * CDisplaySettings::ReplaceCustomResolutions(). Built with AddressSanitizer.
 *  - the selected mode stays a mode of the read it was selected in while reads after it come (the display took
 *    other modes and the mode on the screen is none of them: TakeConnectorModes() with -1), also once those reads
 *    are a minute old and more than sixteen: it is read after them;
 *  - once another mode is selected (SetMode()), that read goes with the others;
 *  - the lists of resolutions and their times stay side by side;
 *  - a 48 Hz mode made for a video (windowing/Mode48.h): SetMode() makes it again of the 24 Hz mode at its place,
 *    into the slot that is not on the screen, at 48 or 47.952 Hz; not where the mode at that place now is another
 *    one; and one made with a list of resolutions is stale once the list is replaced.
 * Waits a minute. Usage: pieces_test
 */
#include "DRMConnector.h"
#include "settings/ResolutionListReplace.h"
#include "utils/RetiredKept.h"
#include "windowing/Mode48.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace KODI::WINDOWING::GBM;

int g_sleeps = 0; // (utils/XTimeUtils.h of the stubs)

namespace
{
int g_freed = 0, g_failures = 0, g_width = 3840;
bool g_cta24 = false; // (MakeRead(): its third mode is CTA-861's 1080p24, VIC 32 of drm_edid.c, its fourth 1080p60, VIC 16)
void Check(bool ok, const std::string& what)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  if (!ok)
    ++g_failures;
}
drmModeConnectorPtr MakeRead(uint32_t id, int modes, unsigned short width)
{
  auto* c = static_cast<drmModeConnectorPtr>(std::calloc(1, sizeof(drmModeConnector)));
  c->connector_id = id;
  c->connector_type = DRM_MODE_CONNECTOR_HDMIA;
  c->connection = DRM_MODE_CONNECTED;
  c->count_modes = modes;
  c->modes = static_cast<drmModeModeInfoPtr>(std::calloc(modes, sizeof(drmModeModeInfo)));
  for (int i = 0; i < modes; ++i)
  {
    c->modes[i].hdisplay = width;
    c->modes[i].clock = static_cast<uint32_t>(297000 * (i + 1));
  }
  if (g_cta24 && modes > 2)
  {
    drmModeModeInfo& m = c->modes[2];
    m.clock = 74250;
    m.hdisplay = 1920;
    m.hsync_start = 2558;
    m.hsync_end = 2602;
    m.htotal = 2750;
    m.vdisplay = 1080;
    m.vsync_start = 1084;
    m.vsync_end = 1089;
    m.vtotal = 1125;
    m.flags = DRM_MODE_FLAG_PHSYNC | DRM_MODE_FLAG_PVSYNC;
    m.vrefresh = 24;
  }
  if (g_cta24 && modes > 3)
  {
    drmModeModeInfo& m = c->modes[3];
    m.clock = 148500;
    m.hdisplay = 1920;
    m.hsync_start = 2008;
    m.hsync_end = 2052;
    m.htotal = 2200;
    m.vdisplay = 1080;
    m.vsync_start = 1084;
    m.vsync_end = 1089;
    m.vtotal = 1125;
    m.flags = DRM_MODE_FLAG_PHSYNC | DRM_MODE_FLAG_PVSYNC;
    m.vrefresh = 60;
  }
  return c;
}
} // namespace

extern "C"
{
drmModeConnectorPtr drmModeGetConnector(int, uint32_t connectorId)
{
  return MakeRead(connectorId, g_cta24 ? 4 : 3, static_cast<unsigned short>(g_width));
}
void drmModeFreeConnector(drmModeConnectorPtr c)
{
  if (!c)
    return;
  ++g_freed;
  std::free(c->modes);
  std::free(c);
}
drmModeObjectPropertiesPtr drmModeObjectGetProperties(int, uint32_t, uint32_t)
{
  auto* p = static_cast<drmModeObjectPropertiesPtr>(std::calloc(1, sizeof(drmModeObjectProperties)));
  return p;
}
void drmModeFreeObjectProperties(drmModeObjectPropertiesPtr p)
{
  std::free(p);
}
drmModePropertyPtr drmModeGetProperty(int, uint32_t)
{
  return nullptr;
}
void drmModeFreeProperty(drmModePropertyPtr p)
{
  std::free(p);
}
int drmModeObjectSetProperty(int, uint32_t, uint32_t, uint32_t, uint64_t)
{
  return 0;
}
drmModePropertyBlobPtr drmModeGetPropertyBlob(int, uint32_t)
{
  return nullptr;
}
void drmModeFreePropertyBlob(drmModePropertyBlobPtr)
{
}
int drmModeAtomicCommit(int, drmModeAtomicReqPtr, uint32_t, void*)
{
  return 0;
}
int drmModeCreatePropertyBlob(int, const void*, size_t, uint32_t* id)
{
  *id = 1;
  return 0;
}
int drmModeDestroyPropertyBlob(int, uint32_t)
{
  return 0;
}
}

struct RESOLUTION_INFO
{
  int iWidth = 0, iHeight = 0, iScreenWidth = 0, iScreenHeight = 0;
  std::string strMode, strId, strDoubledFrom;
};

namespace
{
bool MakeDoubled(const drmModeModeInfo& base, bool ntsc, drmModeModeInfo& made)
{
#include "makedoubled.inc"
}
} // namespace

// (CDRMUtils, as far as these two go)
class CDRMUtils
{
public:
  bool SetMode(const RESOLUTION_INFO& res)
  {
#include "setmode.inc"
  }
  bool DoubledModeOf(const RESOLUTION_INFO& res, drmModeModeInfo& made) const
  {
#include "doubledof.inc"
  }
  void TakeConnectorModes(drmModeConnector* probed, int screenPlace)
  {
#include "take.inc"
  }
  CDRMConnector* m_connector = nullptr;
  drmModeModeInfo* m_mode = nullptr;
  int m_width = 0, m_height = 0;
  drmModeModeInfo m_doubled[2]{};
  std::atomic<int> m_doubledOutcome{0};
};

constexpr std::size_t RES_DESKTOP = 16;
constexpr std::size_t RES_CUSTOM = 17;
RESOLUTION_INFO ListEntryOf(const RESOLUTION_INFO& r)
{
  return r;
}
// (CDisplaySettings, as far as this goes)
class CDisplaySettings
{
public:
  void ReplaceCustomResolutions(const std::vector<RESOLUTION_INFO>& resolutions, std::optional<size_t> desktop)
  {
#include "replace.inc"
  }
  void ApplyCalibrations() { ++m_calibrated; }
  std::mutex m_critical;
  std::vector<RESOLUTION_INFO> m_resolutions = std::vector<RESOLUTION_INFO>(RES_CUSTOM);
  std::vector<std::vector<RESOLUTION_INFO>> m_retired;
  std::vector<int64_t> m_retiredSince;
  int m_calibrated = 0;
  KODI::WINDOWING::MODE48::CDoubledModes<RESOLUTION_INFO> m_doubled;
};

int main()
{
  CDRMConnector connector(3, 42);
  CDRMUtils utils;
  utils.m_connector = &connector;
  // the mode on the screen, of the read of the start
  RESOLUTION_INFO res;
  res.iWidth = 3840;
  res.iHeight = 2160;
  res.strId = "1";
  Check(utils.SetMode(res) && utils.m_mode == connector.GetModeForIndex(1), "SetMode(): the mode selected");
  const drmModeModeInfo* selected = utils.m_mode;
  // the display comes with other modes 30 times, none of them the one on the screen
  for (int i = 0; i < 30; ++i)
    utils.TakeConnectorModes(MakeRead(42, 3, static_cast<unsigned short>(1000 + i)), -1);
  Check(utils.m_mode == selected && g_freed == 0, "right after: the selected mode stays, nothing goes");
  std::this_thread::sleep_for(std::chrono::milliseconds(RETIRED_KEPT::KEPT_MS + 500));
  utils.TakeConnectorModes(MakeRead(42, 3, 2000), -1);
  // 31 reads before: the 16 newest stay, and the start's, which the selected mode is a mode of
  Check(g_freed == 31 - 16 - 1, "a minute later: all but the 16 newest and the selected mode's went (" +
                                    std::to_string(g_freed) + " of 14)");
  Check(utils.m_mode == selected && utils.m_mode->hdisplay == 3840 && utils.m_mode->clock == 594000,
        "the selected mode is still read as it was");
  // another mode selected: the read of the start is held no more once the call that selected it is over
  res.strId = "0";
  int before = g_freed;
  Check(utils.SetMode(res) && utils.m_mode == connector.GetModeForIndex(0) && utils.m_mode->hdisplay == 2000,
        "SetMode(): another mode selected, of the read now");
  Check(g_freed == before, "... the read of the mode it had kept while it selects another one");
  // the display comes with other modes once more, the mode on the screen among them (place 0): the read of the
  // start goes, and the oldest of the 16 kept (more than a minute old, and no longer among the 16 newest)
  before = g_freed;
  utils.TakeConnectorModes(MakeRead(42, 3, 2000), 0);
  Check(g_freed == before + 2 && utils.m_mode == connector.GetModeForIndex(0) && utils.m_mode->hdisplay == 2000,
        "the next reading of the modes: the read of the start went, and the oldest one (" +
            std::to_string(g_freed - before) + " of 2)");

  CDisplaySettings ds;
  std::vector<RESOLUTION_INFO> resolutions(30);
  for (int i = 0; i < 30; ++i)
    resolutions[i].strMode = "a resolution named with more than fifteen characters " + std::to_string(i);
  ds.ReplaceCustomResolutions(resolutions, 0);
  const RESOLUTION_INFO& kept = ds.m_resolutions[RES_CUSTOM + 3];
  const std::string was = kept.strMode;
  for (int i = 0; i < 40; ++i)
    ds.ReplaceCustomResolutions(resolutions, 0);
  Check(ds.m_retired.size() == 41 && ds.m_retiredSince.size() == 41 && ds.m_calibrated == 41,
        "ReplaceCustomResolutions(): 41 lists retired in a moment, all kept, each with its time, calibrated");
  Check(kept.strMode == was, "a reference into the first list still reads it");

  // a 48 Hz mode made for a video, of the display's 1080p24 (place 2 of a read of its own)
  using namespace KODI::WINDOWING;
  g_cta24 = true;
  CDRMConnector connector48(4, 43);
  CDRMUtils utils48;
  utils48.m_connector = &connector48;
  const drmModeModeInfo base = *connector48.GetModeForIndex(2);
  RESOLUTION_INFO made;
  made.iWidth = made.iScreenWidth = 1920;
  made.iHeight = made.iScreenHeight = 1080;
  made.strDoubledFrom = MODE48::DoubledFrom(2, 74250, false);
  const auto timing = [&base](const drmModeModeInfo* m)
  {
    return m && m->hdisplay == base.hdisplay && m->hsync_start == base.hsync_start &&
           m->hsync_end == base.hsync_end && m->htotal == base.htotal && m->vdisplay == base.vdisplay &&
           m->vsync_start == base.vsync_start && m->vsync_end == base.vsync_end && m->vtotal == base.vtotal &&
           m->flags == base.flags;
  };
  Check(utils48.SetMode(made) && utils48.m_mode == &utils48.m_doubled[0] && utils48.m_mode->clock == 148500 &&
            utils48.m_mode->vrefresh == 48 && utils48.m_mode->type == DRM_MODE_TYPE_USERDEF &&
            timing(utils48.m_mode) && connector48.GetModeForIndex(2)->clock == 74250,
        "SetMode(): a 48 Hz mode made of the 24 Hz mode at its place, at twice its clock (VIC 111), into a slot");
  Check(utils48.SetMode(made) && utils48.m_mode == &utils48.m_doubled[1] && timing(utils48.m_mode),
        "... made again, into the other slot: the one on the screen stays as it is");
  made.strDoubledFrom = MODE48::DoubledFrom(2, 74250, true);
  const bool ntsc = utils48.SetMode(made);
  Check(ntsc && utils48.m_mode == &utils48.m_doubled[0] && utils48.m_mode->clock == 148352 &&
            timing(utils48.m_mode),
        "... at 47.952 Hz: the clock times 1000/1001, rounded as the kernel rounds it (" +
            std::to_string(utils48.m_mode->clock) + ")");
  const drmModeModeInfo* shown = utils48.m_mode;
  made.strDoubledFrom = MODE48::DoubledFrom(2, 74176, false);
  Check(!utils48.SetMode(made) && utils48.m_mode == shown,
        "... not where the mode at its place has another clock now: refused, the mode on the screen kept");
  made.strDoubledFrom = MODE48::DoubledFrom(2, 74250, false);
  made.iScreenWidth = 3840;
  made.iScreenHeight = 2160;
  shown = utils48.m_mode;
  Check(!utils48.SetMode(made) && utils48.m_mode == shown,
        "... nor where the mode at its place is of another size: refused, the mode on the screen kept");
  made.iScreenWidth = 1920;
  made.iScreenHeight = 1080;
  // ... and of its 60 Hz mode (place 3), at four fifths of its clock
  made.strDoubledFrom = MODE48::DoubledFrom(3, 148500, false);
  const drmModeModeInfo* of60 = connector48.GetModeForIndex(3);
  const auto timing60 = [of60](const drmModeModeInfo* m)
  {
    return m && m->hdisplay == 1920 && m->hsync_start == of60->hsync_start && m->hsync_end == of60->hsync_end &&
           m->htotal == 2200 && m->vdisplay == 1080 && m->vsync_start == of60->vsync_start &&
           m->vsync_end == of60->vsync_end && m->vtotal == 1125 && m->flags == of60->flags && m->vrefresh == 48;
  };
  Check(utils48.SetMode(made) && utils48.m_mode != shown && utils48.m_mode->clock == 118800 && timing60(utils48.m_mode),
        "SetMode(): a 48 Hz mode made of the 60 Hz mode at its place, at four fifths of its clock");
  made.strDoubledFrom = MODE48::DoubledFrom(3, 148500, true);
  drmModeModeInfo again{};
  Check(utils48.SetMode(made) && utils48.m_mode->clock == 118681 && timing60(utils48.m_mode) &&
            utils48.DoubledModeOf(made, again) && again.clock == 118681 && timing60(&again),
        "... at 47.952 Hz, and the same one again to compare it (" + std::to_string(utils48.m_mode->clock) + ")");
  const int place = ds.m_doubled.Add(made, made.strDoubledFrom + "\nq", 20, 20, -1);
  const bool live = ds.m_doubled.Live(place);
  ds.ReplaceCustomResolutions(resolutions, 0);
  Check(live && !ds.m_doubled.Live(place),
        "ReplaceCustomResolutions(): a mode made for a video with the list before is stale with the new one");
  std::printf("%s (%d failed)\n", g_failures ? "PIECES FAILED" : "PIECES PASSED", g_failures);
  return g_failures != 0;
}
