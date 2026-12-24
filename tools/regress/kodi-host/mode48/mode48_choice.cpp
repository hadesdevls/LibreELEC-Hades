/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades (2.0): host test of "Try 48 Hz on this display" (windowing/Mode48Trial.h) in Kodi's whole choice of a mode
 * for a video: the real CResolutionUtils::ChooseBestResolution() of the tree (windowing/Resolution.cpp), the real
 * CMode48, and the functions of CDisplaySettings and CGraphicContext that it goes through, taken whole from the tree
 * (prep.py), on the modes that Linux makes of 13 real EDIDs and 15 written for the test (mode48/kernel_modes.py:
 * displays.h), with what the driver does with a mode made for a video transcribed from the tree (mode48_src.py reads
 * each piece there).
 *   t <kodi tree> off <file>: every choice of the grid with the setting off, one line each (the mode, what was kept as
 *     a whole-number multiple, what VRR was asked, how often the list of modes, the clocks, the settings were read,
 *     and the whole log); built from the code before the setting (prep.py before) and from the tree, the two files
 *     must be the same. The tree's, besides: nothing made, nothing of a mode made read, no answer read; and where
 *     Kodi takes a mode as wide as the menus, one of their height too if there is one at that rate (3.0).
 *   t <kodi tree> on-none|on-kept|on-kept-60|on-refused|on-refused-60|on-unknown: the grid with the setting on, each
 *     display with no answer, having kept the mode made of its 24 Hz one (as before there was the other one), having
 *     kept the one made of its 60 Hz one, having refused both, having refused the one of 60 Hz, and not known: each
 *     choice against what the rules give from what Kodi chose with the setting off (the mode it would have, its rate,
 *     the modes that the display lists, the 60 and the 24 Hz mode that the kernel's tables make a 48 Hz one of, what
 *     its EDID says of its limits, whether it is told of a 3D video, the override and the whole-number multiple of
 *     Kodi's log): the mode, what it is made of, where it is (no list, no string, no other choice meets it), and what
 *     the log says;
 *     from inside a mode made, the next choice is the one from Kodi's own choice.
 *   t <kodi tree> flow: the question on the LG C5 of the tests: kept, refused, no answer, closed by something else,
 *     the other mode asked about with the next video and not in the same one, a 3D video,
 *     refused by the driver, never on the output, the change not made, the video over before it was seen, another
 *     dialog open, another question open, the setting turned off while a question is open and during the dialog, a
 *     display not known, a list made again, the file of the answers.
 */
#include "displays.h"
#include "kernel_tables.h"
#include "mode48_world.h"

#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"
#ifdef MODE48_NOW
#include "windowing/Mode48Trial.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <sstream>

using KODI::WINDOWING::WholeMultipleVideo;
namespace MODE48 = KODI::WINDOWING::MODE48;
using KODI::MESSAGING::HELPERS::DialogResponse;

CApplication g_application;

namespace
{
// ------------------------------------------------------------------------------------------------- the world
constexpr const char* ANSWERS = "special://profile/hades-48hz.txt";

struct Dialog
{
  std::string heading, text, no, yes;
  uint32_t timeout;
};

struct World
{
  const Display* display = nullptr;
  // counted
  int allowed = 0, clocks = 0, doubled = 0, outcomes = 0, fileOps = 0, fileReads = 0;
  // the display is told of the 3D of the video under way, in the mode of Kodi's choice
  bool told3D = false;
  std::vector<std::string> toasts;
  // VRR: what it was asked, whether it took the video
  bool vrrTook = false, vrrGivenMade = false;
  // a mode made for a video asked of the graphic context before the choice of "Try 48 Hz on this display" read its
  // setting (by a place that walks the modes: none may meet one), in the choice of the test under way
  bool read48 = false, madeBefore48 = false;
  // the driver
  bool switchOk = true;
  int outcome = MODE48::OUTCOME_PENDING;
  int outcomeAfterSet = MODE48::OUTCOME_SHOWN;
  std::vector<std::string> set;
  // the question
  bool dialogRunning = false;
  DialogResponse answer = DialogResponse::CHOICE_NO;
  std::function<void()> duringDialog;
  std::vector<Dialog> dialogs;
  std::vector<std::pair<uint32_t, uint32_t>> strings;
  std::deque<std::function<void()>> jobs;
  std::map<std::string, std::string> files;
  std::map<uint32_t, std::string> enGb;
};
World g;
CGraphicContext g_gfx;
CGUIComponent g_gui;
const auto g_settingsComponent = std::make_shared<CSettingsComponent>();
const auto g_jobManager = std::make_shared<CJobManager>();
CSettings& S()
{
  return *g_settingsComponent->m_settings;
}

// CDRMUtils::GetResolutionInfo() of a mode of the connector: no 3D layout (Kodi lists none) and no limit of the GUI's
// size (videoscreen.limitguisize at its default)
RESOLUTION_INFO InfoOf(const DMode& m)
{
  RESOLUTION_INFO res;
  res.iScreenWidth = m.hd;
  res.iScreenHeight = m.vd;
  res.iWidth = res.iScreenWidth;
  res.iHeight = res.iScreenHeight;
  if (m.ht > 0 && m.vt > 0)
  {
    double numerator = m.clock * 1000.0;
    double denominator = static_cast<double>(m.vt) * m.ht;
    if (m.flags & K_INTERLACE)
      denominator /= 2;
    if (m.flags & K_DBLSCAN)
      denominator *= 2;
    if (m.vscan > 1)
      denominator *= m.vscan;
    res.fRefreshRate = numerator / denominator;
  }
  res.iSubtitles = res.iHeight;
  res.fPixelRatio = 1.0f;
  res.bFullScreen = true;
  res.dwFlags = (m.flags & K_INTERLACE) ? D3DPRESENTFLAG_INTERLACED : D3DPRESENTFLAG_PROGRESSIVE;
  res.strMode = StringUtils::Format("{}x{}{} @ {:.6f} Hz", res.iScreenWidth, res.iScreenHeight,
                                    res.dwFlags & D3DPRESENTFLAG_INTERLACED ? "i" : "", res.fRefreshRate);
  return res;
}

// MakeDoubled() of DRMUtils.cpp
bool MakeDoubled(const DMode& base, bool ntsc, DMode& made)
{
  MODE48::Timing timing;
  timing.clock = base.clock;
  timing.hdisplay = base.hd;
  timing.hsyncStart = base.hss;
  timing.hsyncEnd = base.hse;
  timing.htotal = base.ht;
  timing.vdisplay = base.vd;
  timing.vsyncStart = base.vss;
  timing.vsyncEnd = base.vse;
  timing.vtotal = base.vt;
  timing.flags = base.flags;
  const std::optional<MODE48::Timing> timing48 = MODE48::Made(timing, ntsc);
  if (!timing48)
    return false;
  made = base;
  made.clock = timing48->clock;
  made.preferred = false;
  return true;
}

// CDRMUtils::DoubledModeInfo()
bool DoubledModeInfo(int place, bool ntsc, RESOLUTION_INFO& info)
{
  const std::vector<DMode>& modes = g.display->modes;
  if (place < 0 || place >= static_cast<int>(modes.size()))
    return false;
  DMode made;
  if (!MakeDoubled(modes[static_cast<size_t>(place)], ntsc, made))
    return false;
  info = InfoOf(made);
  info.strDoubledFrom = MODE48::DoubledFrom(place, modes[static_cast<size_t>(place)].clock, ntsc);
  return true;
}

bool DisplayHasRate(float fps)
{
  const CDisplaySettings& ds = CDisplaySettings::GetInstance();
  for (size_t r = RES_CUSTOM; r < ds.ResolutionInfoSize(); ++r)
  {
    const float hz = ds.GetResolutionInfo(r).fRefreshRate;
    if (std::fabs(hz - fps) < 0.01f || std::fabs(hz - 2 * fps) < 0.01f)
      return true;
  }
  return false;
}

class CWorldWinSystem : public KODI::WINDOWING::GBM::CWinSystemGbm
{
public:
  // A stand-in of VRR_VIDEO (VRR is not what is tested here; that it never takes a mode made for a video, and that
  // the setting does nothing where it took the video, are): "Always" (1) takes each 2D video that is not for native
  // Dolby Vision before Kodi's choice, "Where the display has no mode at the video's rate" (2) after it, where the
  // display has none at its rate or twice it
  bool TakeVideoAtOwnRate(float fps,
                          bool is3D,
                          bool nativeDV,
                          bool,
                          WholeMultipleVideo,
                          RESOLUTION& gui,
                          bool automatic,
                          RESOLUTION sized) override
  {
    if (MODE48::CDoubledModes<int>::Is(gui) || MODE48::CDoubledModes<int>::Is(sized))
      g.vrrGivenMade = true;
    const int mode = S().ints["videoscreen.hadesvrrvideomode"];
    bool take = false;
    if (!is3D && !nativeDV)
      take = (mode == 1 && !automatic) || (mode == 2 && automatic && !DisplayHasRate(fps));
    if (take)
    {
      if (sized > RES_INVALID)
        gui = sized;
      g.vrrTook = true;
    }
    return take;
  }
  void ForgetVideoAtOwnRate() override {}
  int64_t ResolutionClockKHz(RESOLUTION res) const override
  {
    ++g.clocks;
    const RESOLUTION_INFO& info = CDisplaySettings::GetInstance().GetResolutionInfo(res);
    if (info.strId.empty())
      return 0;
    const size_t place = std::strtoul(info.strId.c_str(), nullptr, 10);
    return place < g.display->modes.size() ? g.display->modes[place].clock : 0;
  }
  KODI::WINDOWING::VIDEO_SIZE::VrrLink VideoModeLink() const override
  {
    KODI::WINDOWING::VIDEO_SIZE::VrrLink link;
    if (S().ints["videoscreen.hadesvrrvideomode"] != 0)
    {
      link.vrrMin = 48;
      link.vrrMax = 120;
    }
    return link;
  }
  // CWinSystemGbm::DoubledMode() (CDisplaySettings::IsDoubled() is CDoubledModes::Is(): extracted.cpp)
  bool DoubledMode(RESOLUTION base, bool ntsc, RESOLUTION_INFO& made) const override
  {
    ++g.doubled;
    if (base < RES_DESKTOP || MODE48::CDoubledModes<RESOLUTION_INFO>::Is(base))
      return false;
    const RESOLUTION_INFO info = CDisplaySettings::GetInstance().GetResolutionInfo(base);
    if (info.strId.empty())
      return false;
    char* end = nullptr;
    const long place = std::strtol(info.strId.c_str(), &end, 10);
    if (!end || *end != '\0' || place < 0 || place > 4096)
      return false;
    RESOLUTION_INFO mode;
    if (!DoubledModeInfo(static_cast<int>(place), ntsc, mode) || mode.iScreenWidth != info.iScreenWidth ||
        mode.iScreenHeight != info.iScreenHeight)
      return false;
    made = info;
    made.fRefreshRate = mode.fRefreshRate;
    made.strMode = mode.strMode;
    made.strId.clear();
    made.strDoubledFrom = mode.strDoubledFrom;
    return true;
  }
  bool StereoIsTold(RESOLUTION) const override { return g.told3D; }
  int DoubledModeOutcome() const override
  {
    ++g.outcomes;
    return g.outcome;
  }
  // CWinSystemGbm::SetFullScreen() as far as CDRMUtils::SetMode(): a mode made for a video is made again of the
  // mode it was made of, which must still be at its place; its outcome is not known until the driver tells
  bool SetFullScreen(const RESOLUTION_INFO& res)
  {
    g.set.push_back(res.strMode);
    if (!res.strDoubledFrom.empty())
    {
      int place = -1;
      int clock = 0;
      bool ntsc = false;
      const std::vector<DMode>& modes = g.display->modes;
      DMode made;
      if (!MODE48::ParseDoubledFrom(res.strDoubledFrom, place, clock, ntsc) ||
          place >= static_cast<int>(modes.size()) || modes[static_cast<size_t>(place)].clock != clock ||
          modes[static_cast<size_t>(place)].hd != res.iScreenWidth ||
          modes[static_cast<size_t>(place)].vd != res.iScreenHeight ||
          !MakeDoubled(modes[static_cast<size_t>(place)], ntsc, made))
        return false;
      if (!g.switchOk)
        return false;
      g.outcome = g.outcomeAfterSet;
      return true;
    }
    return g.switchOk;
  }
};
CWorldWinSystem g_winSystem;

uint64_t Fnv(const std::string& text, uint64_t h = 1469598103934665603ULL)
{
  for (const unsigned char c : text)
  {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

std::vector<std::pair<int, std::string>> TakeLog()
{
  std::lock_guard<std::mutex> lock(TestLog().lock);
  std::vector<std::pair<int, std::string>> lines;
  lines.swap(TestLog().lines);
  return lines;
}
} // namespace

// ------------------------------------------------------------------------------------------------- what the world is
CGraphicContext& CWinSystemBase::GetGfxContext() const
{
  return g_gfx;
}
CWinSystemBase* CServiceBroker::GetWinSystem()
{
  return &g_winSystem;
}
std::shared_ptr<CSettingsComponent> CServiceBroker::GetSettingsComponent()
{
  return g_settingsComponent;
}
CGUIComponent* CServiceBroker::GetGUI()
{
  return &g_gui;
}
std::shared_ptr<CJobManager> CServiceBroker::GetJobManager()
{
  return g_jobManager;
}
unsigned int CJobManager::Submit(std::function<void()> job)
{
  g.jobs.push_back(std::move(job));
  return static_cast<unsigned int>(g.jobs.size());
}
bool CGUIDialogYesNo::IsDialogRunning() const
{
  return g.dialogRunning;
}
std::string CGUIUtils::GetHadesString(uint32_t coreId, uint32_t estuaryId)
{
  g.strings.emplace_back(coreId, estuaryId);
  return g.enGb[coreId];
}
CResourcesComponent& CServiceBroker::GetResourcesComponent()
{
  static CResourcesComponent resources;
  return resources;
}
std::string CLocalizeStrings::Get(uint32_t id) const
{
  g.strings.emplace_back(id, 0);
  return g.enGb[id];
}
void CGUIDialogKaiToast::QueueNotification(eMessageType, const std::string& caption, const std::string& description)
{
  g.toasts.push_back(caption + ": " + description);
}
DialogResponse KODI::MESSAGING::HELPERS::ShowYesNoDialogText(
    CVariant heading, CVariant text, CVariant noLabel, CVariant yesLabel, uint32_t autoCloseTimeout)
{
  g.dialogs.push_back(
      {heading.asString(), text.asString(), noLabel.asString(), yesLabel.asString(), autoCloseTimeout});
  if (g.duringDialog)
    g.duringDialog();
  return g.answer;
}
std::string KODI::UTILITY::CDigest::Calculate(Type, const void* data, std::size_t size)
{
  const std::string bytes(static_cast<const char*>(data), size);
  std::string hex;
  for (uint64_t seed = 1; seed <= 4; ++seed)
    hex += fmt::format("{:016x}", Fnv(bytes, 1469598103934665603ULL ^ seed));
  return hex;
}
bool XFILE::CFile::Exists(const std::string& path, bool)
{
  ++g.fileOps;
  return g.files.count(path) > 0;
}
bool XFILE::CFile::Delete(const std::string& path)
{
  ++g.fileOps;
  return g.files.erase(path) > 0;
}
bool XFILE::CFile::Rename(const std::string& from, const std::string& to)
{
  ++g.fileOps;
  const auto it = g.files.find(from);
  if (it == g.files.end())
    return false;
  g.files[to] = it->second;
  g.files.erase(from);
  return true;
}
bool XFILE::CFile::Open(const std::string& path, unsigned int)
{
  ++g.fileOps;
  ++g.fileReads;
  m_path = path;
  m_at = 0;
  return g.files.count(path) > 0;
}
int64_t XFILE::CFile::GetLength()
{
  return static_cast<int64_t>(g.files.at(m_path).size());
}
ssize_t XFILE::CFile::Read(void* data, size_t size)
{
  const size_t got = g.files.at(m_path).copy(static_cast<char*>(data), size, m_at);
  m_at += got;
  return static_cast<ssize_t>(got);
}
bool XFILE::CFile::OpenForWrite(const std::string& path, bool)
{
  ++g.fileOps;
  m_path = path;
  m_open = true;
  g.files[path].clear();
  return true;
}
ssize_t XFILE::CFile::Write(const void* data, size_t size)
{
  if (!m_open)
    return -1;
  g.files[m_path].append(static_cast<const char*>(data), size);
  return static_cast<ssize_t>(size);
}
void XFILE::CFile::Close()
{
  m_open = false;
}

[[noreturn]] static void Unknown(const std::string& id)
{
  std::printf("FAIL: the code read a setting that the test does not know: %s\n", id.c_str());
  std::exit(4);
}
bool CSettings::GetBool(const std::string& id) const
{
  ++reads[id];
  if (id == "videoscreen.hadestry48hz")
    g.read48 = true;
  const auto it = bools.find(id);
  if (it == bools.end())
    Unknown(id);
  return it->second;
}
int CSettings::GetInt(const std::string& id) const
{
  ++reads[id];
  const auto it = ints.find(id);
  if (it == ints.end())
    Unknown(id);
  return it->second;
}
std::vector<CVariant> CSettings::GetList(const std::string& id) const
{
  ++reads[id];
  if (id != SETTING_VIDEOSCREEN_WHITELIST)
    Unknown(id);
  return std::vector<CVariant>(whitelist.begin(), whitelist.end());
}
const void* CSettings::GetSetting(const std::string& id) const
{
  ++reads[id];
  const auto it = ints.find(id);
  if (it == ints.end())
    Unknown(id);
  return &it->second;
}

CDisplaySettings& CDisplaySettings::GetInstance()
{
  static CDisplaySettings settings;
  return settings;
}
// RESOLUTION_LIST::Replace() of CDisplaySettings::ReplaceCustomResolutions() without calibrations, and what it tells
// the resolutions made for a video (mode48_src.py reads both in the tree)
void CDisplaySettings::Replace(const std::vector<RESOLUTION_INFO>& resolutions, size_t desktop)
{
  std::unique_lock lock(m_critical);
  m_resolutions.resize(RES_CUSTOM);
  m_resolutions[RES_DESKTOP] = resolutions[desktop];
  m_resolutions.insert(m_resolutions.end(), resolutions.begin(), resolutions.end());
#ifdef MODE48_NOW
  m_doubled.NewList();
#endif
}

void CGraphicContext::GetAllowedResolutions(std::vector<RESOLUTION>& res)
{
  ++g.allowed;
  AllowedResolutionsOfTree(res);
}
// SetVideoResolution() and SetVideoResolutionInternal() on the thread of the application: no 3D output here, and
// the change in place of a list's mode left out, as it never applies to a resolution made for a video (it has no
// strId, which ResolutionInPlaceFacts() needs: mode48_src.py) and the world takes any other change
const RESOLUTION_INFO CGraphicContext::GetResInfo(RESOLUTION res) const
{
  if (MODE48::CDoubledModes<int>::Is(res) && !g.read48)
    g.madeBefore48 = true;
  return CDisplaySettings::GetInstance().GetResolutionInfo(res);
}

void CGraphicContext::SetVideoResolution(RESOLUTION res, bool forceUpdate)
{
  RESOLUTION lastRes = m_Resolution;
  if (!IsValidResolution(res))
    res = RES_DESKTOP;
  if (!forceUpdate && res == lastRes)
    return;
  m_Resolution = res;
  const RESOLUTION_INFO info_org = CDisplaySettings::GetInstance().GetResolutionInfo(res);
  const bool switched = g_winSystem.SetFullScreen(info_org);
  if (!switched)
    m_Resolution = IsValidResolution(lastRes) ? lastRes : RES_DESKTOP;
#ifdef MODE48_NOW
  if (CDisplaySettings::IsDoubled(res))
    KODI::WINDOWING::MODE48::CMode48::Changed(res, switched);
#endif
}

bool DVBRIDGE::DisplayTakesRate(double)
{
  return true;
}
// (native Dolby Vision at 3840x2160 only, as on a display with a mode of that size at the video's rate)
DVBRIDGE::Rasters DVBRIDGE::RastersNow()
{
  return Rasters::ONLY_2160;
}

namespace
{
// ------------------------------------------------------------------------------------------------- the checks
int g_checks = 0, g_failures = 0;
[[maybe_unused]] void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
//! Checks of the grid: one line for each kind that fails, with how often and the first
struct Tally
{
  std::map<std::string, std::pair<int, std::string>> failed;
  int checks = 0;
  void operator()(bool ok, const std::string& kind, const std::function<std::string()>& what)
  {
    ++checks;
    if (ok)
      return;
    auto& f = failed[kind];
    if (f.first++ == 0)
      f.second = what();
  }
  void Report(const char* run)
  {
    for (const auto& [kind, f] : failed)
      std::printf("FAIL: %s: %s: %d times; the first: %s\n", run, kind.c_str(), f.first, f.second.c_str());
    g_checks += checks;
    g_failures += static_cast<int>(failed.size());
  }
};

// ------------------------------------------------------------------------------------------------- the displays
std::vector<RESOLUTION_INFO> g_list;
std::vector<RESOLUTION> g_allowed;

void UseDisplay(const Display& d)
{
  g.display = &d;
  std::vector<RESOLUTION_INFO> list;
  for (size_t i = 0; i < d.modes.size(); ++i)
  {
    RESOLUTION_INFO r = InfoOf(d.modes[i]);
    r.strId = std::to_string(i);
    list.push_back(r);
  }
  // the mode a start takes (CDRMUtils::FindPreferredMode()), and the last resolution of its size, rate and flags
  // (CWinSystemGbm::MakeResolutions())
  size_t preferred = 0;
  for (size_t i = 0; i < d.modes.size(); ++i)
    if (d.modes[i].preferred)
    {
      preferred = i;
      break;
    }
  size_t desktop = preferred;
  for (size_t i = 0; i < list.size(); ++i)
    if (list[i].iScreenWidth == list[preferred].iScreenWidth &&
        list[i].iScreenHeight == list[preferred].iScreenHeight && list[i].iWidth == list[preferred].iWidth &&
        list[i].iHeight == list[preferred].iHeight && list[i].fRefreshRate == list[preferred].fRefreshRate &&
        list[i].dwFlags == list[preferred].dwFlags)
      desktop = i;
  CDisplaySettings::GetInstance().Replace(list, desktop);
#ifdef MODE48_NOW
  MODE48::CMode48::SetDisplay(d.edid);
#endif
  g_list = CDisplaySettings::GetInstance().m_resolutions;
  g_allowed.clear();
  g_gfx.AllowedResolutionsOfTree(g_allowed);
}

[[maybe_unused]] bool SameInfo(const RESOLUTION_INFO& a, const RESOLUTION_INFO& b)
{
  return a.iWidth == b.iWidth && a.iHeight == b.iHeight && a.iScreenWidth == b.iScreenWidth &&
         a.iScreenHeight == b.iScreenHeight && a.dwFlags == b.dwFlags && a.fRefreshRate == b.fRefreshRate &&
         a.strMode == b.strMode && a.strId == b.strId && a.strDoubledFrom == b.strDoubledFrom &&
         a.iSubtitles == b.iSubtitles && a.fPixelRatio == b.fPixelRatio;
}

[[maybe_unused]] bool ListAsMade()
{
  const CDisplaySettings& ds = CDisplaySettings::GetInstance();
  if (ds.ResolutionInfoSize() != g_list.size())
    return false;
  for (size_t i = 0; i < g_list.size(); ++i)
    if (!SameInfo(ds.GetResolutionInfo(i), g_list[i]))
      return false;
  std::vector<RESOLUTION> allowed;
  g_gfx.AllowedResolutionsOfTree(allowed);
  return allowed == g_allowed;
}

RESOLUTION PlaceOf(int w, int h, float hz)
{
  for (size_t r = RES_CUSTOM; r < g_list.size(); ++r)
    if (g_list[r].iScreenWidth == w && g_list[r].iScreenHeight == h &&
        std::fabs(g_list[r].fRefreshRate - hz) < 0.001f && !(g_list[r].dwFlags & D3DPRESENTFLAG_INTERLACED))
      return static_cast<RESOLUTION>(r);
  return RES_INVALID;
}

// ------------------------------------------------------------------------------------------------- the grid
struct Setup
{
  const char* name;
  bool adjust = false, pulldown = false, twice = false, whole = false;
  int vrr = 0;
  enum
  {
    NONE,
    ALL,
    NO24,
    NO48,
    ONLY24,
    FOREIGN48
  } whitelist = NONE;
  std::vector<RefreshOverride> overrides;
};
std::vector<Setup> Setups()
{
  std::vector<Setup> s(15);
  s[0].name = "default";
  s[1].name = "adjust";
  s[1].adjust = true;
  s[2].name = "whitelist";
  s[2].whitelist = Setup::ALL;
  s[2].pulldown = s[2].twice = true;
  s[3].name = "whitelist-alone";
  s[3].whitelist = Setup::ALL;
  s[4].name = "whole-multiple";
  s[4].whitelist = Setup::ALL;
  s[4].whole = s[4].twice = true;
  s[5].name = "whitelist-no-24";
  s[5].whitelist = Setup::NO24;
  s[5].pulldown = s[5].twice = true;
  s[6].name = "whitelist-no-48";
  s[6].whitelist = Setup::NO48;
  s[6].pulldown = s[6].twice = true;
  s[7].name = "whitelist-24-only";
  s[7].whitelist = Setup::ONLY24;
  s[8].name = "whitelist-of-another-48";
  s[8].whitelist = Setup::FOREIGN48;
  s[8].pulldown = s[8].twice = true;
  s[9].name = "override-48";
  s[9].overrides = {{47.5f, 48.5f, 47.5f, 48.5f, false}};
  s[10].name = "override-fallback-60";
  s[10].overrides = {{0.0f, 0.0f, 59.5f, 60.5f, true}};
  s[11].name = "vrr-always";
  s[11].vrr = 1;
  s[12].name = "vrr-where-none";
  s[12].vrr = 2;
  s[13].name = "adjust-whitelist";
  s[13].adjust = s[13].pulldown = s[13].twice = true;
  s[13].whitelist = Setup::ALL;
  // (VRR of video takes the mode of the video's size only with "Adjust display resolution")
  s[14].name = "adjust-vrr-always";
  s[14].adjust = true;
  s[14].vrr = 1;
  return s;
}

void Apply(const Setup& s, RESOLUTION menus)
{
  CSettings& st = S();
  st.bools["videoscreen.whitelistpulldown"] = s.pulldown;
  st.bools["videoscreen.whitelistdoublerefreshrate"] = s.twice;
  st.bools["videoplayer.hadesadjustresolution"] = s.adjust;
  st.bools["videoscreen.hadeswholemultiple"] = s.whole;
  st.ints["videoscreen.hadesvrrvideomode"] = s.vrr;
  g_settingsComponent->m_advanced->m_videoAdjustRefreshOverrides = s.overrides;
  st.whitelist.clear();
  if (s.whitelist != Setup::NONE)
  {
    // the modes that a user picks: the progressive ones at the rates of video, at the size of each 24 Hz mode of
    // the display and of the menus (and less of them, or another's, as the setup says)
    const CDisplaySettings& ds = CDisplaySettings::GetInstance();
    std::set<std::pair<int, int>> sizes{
        {ds.GetResolutionInfo(menus).iScreenWidth, ds.GetResolutionInfo(menus).iScreenHeight}};
    for (size_t r = RES_CUSTOM; r < g_list.size(); ++r)
      if (std::fabs(g_list[r].fRefreshRate - 24.0f) < 0.01f)
        sizes.insert({g_list[r].iScreenWidth, g_list[r].iScreenHeight});
    for (size_t r = RES_CUSTOM; r < g_list.size(); ++r)
    {
      const float hz = g_list[r].fRefreshRate;
      const bool film = std::fabs(hz - 24.0f) < 0.01f || std::fabs(hz - 24000.0f / 1001) < 0.01f;
      const bool at48 = std::fabs(hz - 48.0f) < 0.01f || std::fabs(hz - 48000.0f / 1001) < 0.01f;
      const bool video = film || at48 || std::fabs(hz - 50.0f) < 0.01f || std::fabs(hz - 60.0f) < 0.01f ||
                         std::fabs(hz - 60000.0f / 1001) < 0.01f;
      if (!video || (g_list[r].dwFlags & D3DPRESENTFLAG_INTERLACED) ||
          !sizes.count({g_list[r].iScreenWidth, g_list[r].iScreenHeight}))
        continue;
      if ((s.whitelist == Setup::NO24 && film) || (s.whitelist == Setup::NO48 && at48) ||
          (s.whitelist == Setup::ONLY24 && !film && static_cast<RESOLUTION>(r) != menus))
        continue;
      const std::string name = ds.GetStringFromRes(static_cast<RESOLUTION>(r));
      if (std::find(st.whitelist.begin(), st.whitelist.end(), name) == st.whitelist.end())
        st.whitelist.push_back(name);
    }
    if (s.whitelist == Setup::FOREIGN48)
    {
      st.whitelist.push_back("0384002160048.00000pstd");
      st.whitelist.push_back("0192001080048.00000pstd");
    }
  }
}

struct Video
{
  float fps;
  int w, h;
  bool is3D, progressive, nativeDV;
  WholeMultipleVideo kind;
  bool told3D = false; // the display is told of its 3D in the mode of Kodi's choice
};
const char* KindName(WholeMultipleVideo k)
{
  switch (k)
  {
    case WholeMultipleVideo::SDR:
      return "SDR";
    case WholeMultipleVideo::HDR10:
      return "HDR10";
    case WholeMultipleVideo::DOLBY_VISION:
      return "DV";
    default:
      return "other";
  }
}
std::vector<Video> Videos(bool all)
{
  const std::vector<float> rates =
      all ? std::vector<float>{24000.0f / 1001, 24.0f, 25.0f, 30000.0f / 1001, 48000.0f / 1001, 48.0f, 50.0f,
                               60000.0f / 1001, 60.0f}
          : std::vector<float>{24.0f, 48000.0f / 1001, 48.0f, 60.0f};
  // each size: SDR (progressive, not known to be, 3D that the display is told of and not), HDR10, Dolby Vision, and for
  // native Dolby Vision
  std::vector<Video> v;
  for (const float fps : rates)
    for (const auto& [w, h] : std::vector<std::pair<int, int>>{{1280, 720}, {1920, 1080}, {3840, 2160}})
    {
      v.push_back({fps, w, h, false, true, false, WholeMultipleVideo::SDR});
      v.push_back({fps, w, h, false, false, false, WholeMultipleVideo::SDR});
      v.push_back({fps, w, h, true, true, false, WholeMultipleVideo::SDR, true});
      v.push_back({fps, w, h, true, true, false, WholeMultipleVideo::SDR, false});
      v.push_back({fps, w, h, false, true, false, WholeMultipleVideo::HDR10});
      v.push_back({fps, w, h, false, true, false, WholeMultipleVideo::DOLBY_VISION});
      v.push_back({fps, w, h, false, true, true, WholeMultipleVideo::DOLBY_VISION});
    }
  return v;
}

std::string Name(const Video& v)
{
  return fmt::format("{:.3f} fps {}x{}{}{} {}{}", v.fps, v.w, v.h, v.is3D ? (v.told3D ? " 3D" : " 3D not told") : "",
                     v.progressive ? "" : " (not known progressive)", KindName(v.kind),
                     v.nativeDV ? " (native Dolby Vision)" : "");
}

[[maybe_unused]] bool For48(float fps)
{
  return MODE48::Is48(fps) || MODE48::Is47952(fps);
}

RESOLUTION Choose(const Video& v, RESOLUTION current, bool setting)
{
  S().bools["videoscreen.hadestry48hz"] = setting;
  g_gfx.m_Resolution = current;
  g.vrrTook = false;
  g.read48 = false;
  g.told3D = v.told3D;
  return CResolutionUtils::ChooseBestResolution(v.fps, v.w, v.h, v.is3D, v.nativeDV, v.progressive, v.kind);
}

std::string ModeOf(RESOLUTION r)
{
  return fmt::format("{} ({})", CDisplaySettings::GetInstance().GetResolutionInfo(r).strMode, static_cast<int>(r));
}

#ifdef MODE48_NOW
// the answers of every display at every size, for SDR and HDR (the text of the file of the answers): about the mode made
// of its 24 Hz one and about the one made of its 60 Hz one
std::string AnswersOfEvery(MODE48::Answer of24, MODE48::Answer of60)
{
  std::string text;
  for (const Display& d : Displays())
  {
    const std::string sha =
        KODI::UTILITY::CDigest::Calculate(KODI::UTILITY::CDigest::Type::SHA256, d.edid.data(), d.edid.size());
    std::set<std::pair<int, int>> sizes;
    for (const DMode& m : d.modes)
      sizes.insert({m.hd, m.vd});
    for (const auto& [w, h] : sizes)
      // (the sizes of a 48 Hz mode of CTA-861: with every size, both answers were more text than Kodi reads)
      for (const bool hdr : h == 720 || h == 1080 || h == 2160 ? std::vector<bool>{false, true} : std::vector<bool>{})
        for (const auto& [shape, answer] : {std::make_pair(MODE48::Shape::OF_24HZ, of24),
                                            std::make_pair(MODE48::Shape::OF_60HZ, of60)})
          if (answer != MODE48::Answer::NONE)
            text += MODE48::KeyOf(sha, w, h, hdr, shape) +
                    (answer == MODE48::Answer::KEPT ? "\tkept\n" : "\trefused\n");
  }
  Check(text.size() < 64 * 1024, "the answers fit in what Kodi reads of their file");
  return text;
}
#endif

#ifdef MODE48_NOW
// A mode as wide as the menus that Kodi took: whether it is of their height, and whether the display (or the whitelist)
// has one of their height, and one of another, at that width and at the rate of the one taken
struct Heights
{
  bool taken, own = false, other = false;
};
Heights HeightsAtTheWidth(RESOLUTION menus, RESOLUTION chosen)
{
  const CDisplaySettings& ds = CDisplaySettings::GetInstance();
  const RESOLUTION_INFO m = ds.GetResolutionInfo(menus), c = ds.GetResolutionInfo(chosen);
  // (another choice after it, of Dolby Vision or of "Adjust display resolution", may have gone to another width)
  Heights h{c.iScreenHeight == m.iScreenHeight || c.iScreenWidth != m.iScreenWidth};
  const auto& listed = S().whitelist;
  for (size_t r = RES_CUSTOM; r < g_list.size(); ++r)
  {
    const RESOLUTION_INFO& i = g_list[r];
    if (i.iScreenWidth != c.iScreenWidth || std::fabs(i.fRefreshRate - c.fRefreshRate) >= 0.01f ||
        (i.dwFlags & D3DPRESENTFLAG_MODEMASK) != (c.dwFlags & D3DPRESENTFLAG_MODEMASK) ||
        (!listed.empty() && std::find(listed.begin(), listed.end(),
                                      ds.GetStringFromRes(static_cast<RESOLUTION>(r))) == listed.end()))
      continue;
    (i.iScreenHeight == m.iScreenHeight ? h.own : h.other) = true;
  }
  return h;
}
#endif

// ------------------------------------------------------------------------------------------------- off
// The choices of the grid with the setting off, into out. made (the tree's only): first, for each display, every mode
// that the setting makes with every answer kept, as after a user turned it on, played such videos and turned it off:
// the made ones stay in their places, and no choice may meet them
int RunOff(const char* out, [[maybe_unused]] bool made)
{
  std::FILE* f = std::fopen(out, "w");
  if (!f)
  {
    std::printf("ERROR: %s cannot be written\n", out);
    return 1;
  }
  Tally tally;
  int choices = 0;
#ifdef MODE48_NOW
  int madeFirst = 0, twoHeights = 0;
  if (made)
    g.files[ANSWERS] = AnswersOfEvery(MODE48::Answer::KEPT, MODE48::Answer::NONE);
#endif
  for (const Display& d : Displays())
  {
    UseDisplay(d);
    const RESOLUTION p1080 = PlaceOf(1920, 1080, 60.0f);
#ifdef MODE48_NOW
    if (made)
    {
      for (const RESOLUTION menus : {p1080, RES_DESKTOP})
      {
        if (menus == RES_INVALID)
          continue;
        CDisplaySettings::GetInstance().m_currentResolution = menus;
        for (const Setup& s : Setups())
        {
          Apply(s, menus);
          for (const Video& v : Videos(true))
            if (For48(v.fps) && CDisplaySettings::IsDoubled(Choose(v, menus, true)))
              ++madeFirst;
        }
      }
      TakeLog();
    }
#endif
    for (const RESOLUTION menus : {p1080, RES_DESKTOP})
    {
      if (menus == RES_INVALID)
        continue;
      CDisplaySettings::GetInstance().m_currentResolution = menus;
      for (const Setup& s : Setups())
      {
        Apply(s, menus);
        for (const Video& v : Videos(true))
        {
          S().reads.clear();
          g.allowed = g.clocks = g.doubled = g.outcomes = g.fileOps = 0;
          g.vrrGivenMade = false;
#ifdef MODE48_NOW
          const size_t madeBefore = CDisplaySettings::GetInstance().m_doubled.Size();
#endif
          TakeLog();
          const RESOLUTION r = Choose(v, menus, false);
          const auto log = TakeLog();
          uint64_t h = 1469598103934665603ULL;
          bool said48 = false;
          for (const auto& [level, line] : log)
          {
            h = Fnv(std::to_string(level) + ' ' + line + '\n', h);
            said48 = said48 || line.rfind("48 Hz", 0) == 0;
          }
          std::string reads;
          int try48 = 0;
          for (const auto& [id, n] : S().reads)
            if (id == CSettings::SETTING_VIDEOSCREEN_HADESTRY48HZ)
              try48 = n;
            else
              reads += fmt::format(" {}={}", id, n);
          std::fprintf(f, "%s|%s|%s|%s -> %s kept=%d vrr=%d allowed=%d clocks=%d%s log=%016llx\n", d.name,
                       menus == RES_DESKTOP ? "desktop" : "1080p60", s.name, Name(v).c_str(), ModeOf(r).c_str(),
                       static_cast<int>(CResolutionUtils::WholeMultipleKept()), g.vrrTook ? 1 : 0, g.allowed,
                       g.clocks, reads.c_str(), static_cast<unsigned long long>(h));
          ++choices;
#ifdef MODE48_NOW
          const auto where = [&] { return fmt::format("{} ({}, {}): {}", d.name, s.name, Name(v), ModeOf(r)); };
          // (once at the end of Kodi's choice; never where VRR took the video, which returns before it)
          tally(try48 == (g.vrrTook ? 0 : 1),
                g.vrrTook ? "the setting is read in a choice that VRR took"
                          : "the setting is not read once in a choice",
                where);
          tally(g.doubled == 0 && g.outcomes == 0, "the window system is asked of a mode made for a video", where);
          tally(g.fileOps == 0, "the answers are read", where);
          tally(!said48, "the log speaks of 48 Hz", where);
          tally(!CDisplaySettings::IsDoubled(r) && CDisplaySettings::GetInstance().m_doubled.Size() == madeBefore &&
                    (made || madeBefore == 0),
                "a mode is made, or chosen", where);
          tally(!g.vrrGivenMade, "VRR is given a mode made for a video", where);
          if (std::any_of(log.begin(), log.end(), [](const auto& l) {
                return l.second.rfind("[WHITELIST] Matched a desktop resolution", 0) == 0;
              }))
          {
            const Heights heights = HeightsAtTheWidth(menus, r);
            twoHeights += heights.other && heights.own;
            tally(heights.taken || !heights.own, "another height than the menus' is taken", where);
          }
#else
          (void)try48;
          (void)said48;
#endif
        }
      }
    }
  }
  const bool writeError = std::ferror(f) != 0;
  if (std::fclose(f) != 0 || writeError || choices == 0)
  {
    std::printf("ERROR: no complete choice list in %s\n", out);
    return 1;
  }
#ifdef MODE48_NOW
  if (made)
  {
    // (else nothing was in place to be met)
    tally(madeFirst > 0, "no mode was made before the choices", [] { return std::string("(none)"); });
    std::printf("off-made: %d modes made first, then the setting turned off\n", madeFirst);
  }
  tally(twoHeights > 0, "no choice had two heights at the width of the menus", [] { return std::string("(none)"); });
  std::printf("%d choices had two heights at the width of the menus\n", twoHeights);
  tally.Report(made ? "off-made" : "off");
#endif
  std::printf("off: %d choices of %zu displays written to %s\n", choices, Displays().size(), out);
  return 0;
}

#ifdef MODE48_NOW
// ------------------------------------------------------------------------------------------------- on
// The kernel's 48 Hz mode of the same timing at twice the clock of a mode of the display (kernel_tables.h), and its
// clock at 48 or 47.952 Hz: what the rules make, from Linux's tables and not from Mode48.h
std::optional<int> KernelClock48(const DMode& m, bool ntsc)
{
  constexpr unsigned TIMING = K_PHSYNC | K_NHSYNC | K_PVSYNC | K_NVSYNC | K_INTERLACE | K_DBLSCAN;
  if (static_cast<long long>(m.clock) * 1000 != 24LL * m.ht * m.vt || (m.flags & (K_INTERLACE | K_DBLSCAN)))
    return std::nullopt;
  for (const KMode& k : KernelCta())
    if (k.vrefresh == 48 && k.clock == 2 * m.clock && k.hd == m.hd && k.hss == m.hss && k.hse == m.hse &&
        k.ht == m.ht && k.vd == m.vd && k.vss == m.vss && k.vse == m.vse && k.vt == m.vt &&
        (k.flags & TIMING) == (m.flags & TIMING))
      return ntsc ? k.alternateClock : k.clock;
  return std::nullopt;
}

// The clock of a 60 Hz mode of CTA-861 of the display (of a size that the setting takes) at 48 or 47.952 Hz, from Linux's
// tables, the clock from the totals
std::optional<int> KernelClockOf60(const DMode& m, bool ntsc)
{
  constexpr unsigned TIMING = K_PHSYNC | K_NHSYNC | K_PVSYNC | K_NVSYNC | K_INTERLACE | K_DBLSCAN;
  const bool size = (m.hd == 1920 && m.vd == 1080) || ((m.hd == 3840 || m.hd == 4096) && m.vd == 2160);
  for (const KMode& k : KernelCta())
    if (size && k.vrefresh == 60 && k.clock == m.clock && k.hd == m.hd && k.hss == m.hss && k.hse == m.hse &&
        k.ht == m.ht && k.vd == m.vd && k.vss == m.vss && k.vse == m.vse && k.vt == m.vt &&
        (k.flags & TIMING) == (m.flags & TIMING) && !(k.flags & (K_INTERLACE | K_DBLSCAN)))
      return static_cast<int>(std::lround(48.0 * m.ht * m.vt / (ntsc ? 1001.0 : 1000.0)));
  return std::nullopt;
}

// Why the display does not take a mode of that clock by what its EDID says (displays.h: kernel_modes.py); nullptr: it does
const char* Outside(const DMode& m, int clock)
{
  const Display& d = *g.display;
  if (d.hdmi && !d.frl && clock > d.tmdsKHz)
    return "the display says a lower TMDS clock than that mode needs";
  if (48.0 < d.minHz * 0.99)
    return "the display says that its refresh rates begin above 48 Hz";
  if (48.0 * m.vt / 1000.0 < d.minLineKHz * 0.99)
    return "the display says that its line rates begin above the one of that mode";
  return nullptr;
}

struct Oracle
{
  MODE48::Query q;
  RESOLUTION_INFO made60, made24;
};

Oracle Expect(const Video& v,
              RESOLUTION k,
              RESOLUTION sized,
              const std::vector<std::pair<int, std::string>>& logOff,
              RESOLUTION keptOff,
              bool known,
              MODE48::Answer answer24,
              MODE48::Answer answer60,
              const std::vector<RESOLUTION>& candidates)
{
  const CDisplaySettings& ds = CDisplaySettings::GetInstance();
  Oracle o;
  MODE48::Query& q = o.q;
  q.setting = true;
  q.fps = v.fps;
  q.is3D = v.is3D;
  q.told3D = v.told3D;
  for (const auto& [level, line] : logOff)
    q.byOverride = q.byOverride || line.find(") from override of fps ") != std::string::npos ||
                   line.find(") from fallback (") != std::string::npos;
  q.wholeMultipleKept = keptOff != RES_INVALID;
  if (k >= RES_DESKTOP && sized >= RES_DESKTOP)
  {
    const RESOLUTION_INFO s = ds.GetResolutionInfo(sized);
    q.progressive2D = !s.strId.empty() && (s.dwFlags & D3DPRESENTFLAG_MODEMASK) == 0;
    q.refresh = s.fRefreshRate;
    for (size_t r = RES_DESKTOP; r < g_list.size(); ++r)
      if (g_list[r].iScreenWidth == s.iScreenWidth && g_list[r].iScreenHeight == s.iScreenHeight &&
          (g_list[r].dwFlags & D3DPRESENTFLAG_MODEMASK) == 0 && std::fabs(g_list[r].fRefreshRate - v.fps) < 0.01f)
        q.announced = true;
    const bool ntsc = MODE48::Is47952(v.fps);
    for (const RESOLUTION c : candidates)
    {
      if (c < RES_DESKTOP)
        continue;
      const RESOLUTION_INFO& b = ds.GetResolutionInfo(c);
      const bool of60 = std::fabs(b.fRefreshRate - 60.0f) < 0.001f;
      if (b.iScreenWidth != s.iScreenWidth || b.iScreenHeight != s.iScreenHeight ||
          (b.dwFlags & D3DPRESENTFLAG_MODEMASK) != 0 || (!of60 && std::fabs(b.fRefreshRate - 24.0f) >= 0.001f))
        continue;
      MODE48::Candidate& shape = of60 ? q.of60 : q.of24;
      if (shape.base)
        continue;
      const size_t place = std::strtoul(b.strId.c_str(), nullptr, 10);
      const DMode& m = g.display->modes[place];
      const std::optional<int> clock = of60 ? KernelClockOf60(m, ntsc) : KernelClock48(m, ntsc);
      if (!clock)
        continue;
      shape.base = true;
      if (of60)
        shape.limit = Outside(m, *clock);
      RESOLUTION_INFO& made = of60 ? o.made60 : o.made24;
      made = b;
      made.fRefreshRate = static_cast<float>(*clock * 1000.0 / (static_cast<double>(m.vt) * m.ht));
      made.strMode = fmt::format("{}x{} @ {:.6f} Hz", b.iScreenWidth, b.iScreenHeight, made.fRefreshRate);
      made.strId.clear();
      made.strDoubledFrom = fmt::format("{}/{}/{}", place, m.clock, ntsc ? 1001 : 1000);
    }
  }
  q.known = known;
  q.of60.answer = q.known && q.of60.base ? answer60 : MODE48::Answer::NONE;
  q.of24.answer = q.known && q.of24.base ? answer24 : MODE48::Answer::NONE;
  return o;
}

int RunOn(const std::string& run)
{
  const bool known = run != "on-unknown";
  const MODE48::Answer answer24 = run == "on-kept"      ? MODE48::Answer::KEPT
                                  : run == "on-refused" ? MODE48::Answer::REFUSED
                                                        : MODE48::Answer::NONE;
  const MODE48::Answer answer60 = run == "on-kept-60"                              ? MODE48::Answer::KEPT
                                  : run == "on-refused" || run == "on-refused-60" ? MODE48::Answer::REFUSED
                                                                                  : MODE48::Answer::NONE;
  // the answers of every display at every size, for SDR and HDR, before the first choice reads them
  if (answer24 != MODE48::Answer::NONE || answer60 != MODE48::Answer::NONE)
    g.files[ANSWERS] = AnswersOfEvery(answer24, answer60);

  Tally tally;
  std::map<std::string, int> whys;
  int choices = 0, of48 = 0, made = 0, second = 0, shapes[2] = {0, 0}, in3D = 0;
  std::string told;
  for (const Display& d : Displays())
  {
    UseDisplay(d);
    if (!known)
      MODE48::CMode48::SetDisplay({});
    const RESOLUTION p1080 = PlaceOf(1920, 1080, 60.0f);
    for (const RESOLUTION menus : {p1080, RES_DESKTOP})
    {
      if (menus == RES_INVALID)
        continue;
      CDisplaySettings::GetInstance().m_currentResolution = menus;
      for (const Setup& s : Setups())
      {
        Apply(s, menus);
        // where the 60 and the 24 Hz mode are looked for: the whitelist's modes, else the display's
        std::vector<RESOLUTION> candidates;
        if (S().whitelist.empty())
          candidates = g_allowed;
        else
          for (const std::string& w : S().whitelist)
            candidates.push_back(CDisplaySettings::GetInstance().GetResFromString(w));
        for (const Video& v : Videos(false))
        {
          ++choices;
          const auto where = [&] { return fmt::format("{} ({}, menus {}): {}", d.name, s.name, ModeOf(menus), Name(v)); };
          g.vrrGivenMade = false;
          TakeLog();
          const RESOLUTION k = Choose(v, menus, false);
          const auto logOff = TakeLog();
          const RESOLUTION keptOff = CResolutionUtils::WholeMultipleKept();
          const bool vrrTookOff = g.vrrTook;
          RESOLUTION sized = k;
          if (v.nativeDV)
          {
            // the mode that the video gets without native Dolby Vision, VRR off
            Video without = v;
            without.nativeDV = false;
            const int vrr = S().ints["videoscreen.hadesvrrvideomode"];
            S().ints["videoscreen.hadesvrrvideomode"] = 0;
            sized = Choose(without, menus, false);
            S().ints["videoscreen.hadesvrrvideomode"] = vrr;
            TakeLog();
          }
          const RESOLUTION r = Choose(v, menus, true);
          const auto logOn = TakeLog();

          // what the setting may change: the log before Kodi's last line, without its own
          std::vector<std::pair<int, std::string>> offKodi = logOff, onKodi;
          std::vector<std::string> said;
          for (const auto& l : logOn)
            if (l.second.rfind("48 Hz", 0) == 0)
              said.push_back(l.second);
            else
              onKodi.push_back(l);
          const bool lastOff = !offKodi.empty() && offKodi.back().second.rfind("Display resolution ADJUST", 0) == 0;
          const bool lastOn = !onKodi.empty() && onKodi.back().second.rfind("Display resolution ADJUST", 0) == 0;
          if (lastOff && lastOn)
          {
            offKodi.pop_back();
            onKodi.pop_back();
          }
          tally(offKodi == onKodi, "Kodi's choice is not the same with the setting on",
                [&] { return where() + ": " + (onKodi.empty() ? std::string("(nothing)") : onKodi.back().second); });
          tally(!g.vrrGivenMade, "VRR is given a mode made for a video", where);
          tally(ListAsMade(), "the list of modes or the allowed resolutions changed", where);

          if (!For48(v.fps) || (vrrTookOff && g.vrrTook))
          {
            tally(r == k && said.empty() && logOn == logOff, "not for the mode, and not as with the setting off",
                  [&] { return where() + ": " + ModeOf(r) + " for " + ModeOf(k); });
            continue;
          }
          ++of48;
          const Oracle o = Expect(v, k, sized, logOff, keptOff, known, answer24, answer60, candidates);
          const MODE48::Decision decision = MODE48::Decide(o.q);
          const bool of60 = decision.shape == MODE48::Shape::OF_60HZ;
          const RESOLUTION_INFO& expected = of60 ? o.made60 : o.made24;
          ++whys[decision.why];
          const std::string kodis = CDisplaySettings::GetInstance().GetResolutionInfo(k).strMode;
          const std::string text =
              decision.verdict == MODE48::Verdict::NO
                  ? fmt::format("48 Hz (\"Try 48 Hz on this display\"): Kodi's choice{} stays: {}",
                                kodis.empty() ? "" : " " + kodis, decision.why)
                  : fmt::format("48 Hz (\"Try 48 Hz on this display\"): {}, made of the display's {} Hz mode ({}), "
                                "instead of Kodi's choice {}: {}{}",
                                expected.strMode, of60 ? 60 : 24,
                                of60 ? "the same timing at four fifths of its clock"
                                     : "at twice its clock, the 48 Hz mode of CTA-861",
                                kodis, decision.why,
                                v.is3D ? "; its two halves go out as they are, and the display is switched to 3D by "
                                         "hand"
                                       : "");
          // the log, once for each choice: a choice said as the one before is not said again; for native Dolby
          // Vision, what becomes of it is said too
          if (v.nativeDV && decision.verdict != MODE48::Verdict::NO)
          {
            const std::string prefix = text + "; native Dolby Vision goes in no 48 Hz mode";
            tally((said.size() == 1 && said[0].rfind(prefix, 0) == 0) || (said.empty() && told.rfind(prefix, 0) == 0),
                  "the log does not say the choice",
                  [&] { return where() + ": " + (said.empty() ? std::string("(nothing)") : said.back()) +
                               " for " + prefix; });
            if (!said.empty())
              told = said.back();
          }
          else
          {
            tally((said.size() == 1 && said[0] == text) || (said.empty() && told == text),
                  "the log does not say the choice",
                  [&] { return where() + ": " + (said.empty() ? std::string("(nothing)") : said.back()) +
                               " for " + text; });
            told = text;
          }
          if (decision.verdict == MODE48::Verdict::NO)
            tally(r == k, "a mode where the rules give none",
                  [&] { return where() + ": " + ModeOf(r) + " for " + ModeOf(k) + ": " + decision.why; });
          else
          {
            ++made;
            ++shapes[of60 ? 0 : 1];
            in3D += v.is3D;
            const CDisplaySettings& ds = CDisplaySettings::GetInstance();
            tally(CDisplaySettings::IsDoubled(r), "no mode where the rules give one",
                  [&] { return where() + ": " + ModeOf(r) + ": " + decision.why; });
            if (!CDisplaySettings::IsDoubled(r))
              continue;
            const RESOLUTION_INFO info = ds.GetResolutionInfo(r);
            tally(SameInfo(info, expected), "the mode made is not the one that the kernel's tables give",
                  [&] { return where() + ": " + info.strMode + " of " + info.strDoubledFrom + " for " +
                               expected.strMode + " of " + expected.strDoubledFrom; });
            tally(ds.DoubledFallback(r) == k, "Kodi's own choice is not the one it stands in for",
                  [&] { return where() + ": " + ModeOf(ds.DoubledFallback(r)) + " for " + ModeOf(k); });
            // (for native Dolby Vision, Kodi's choice without it; else Kodi's own)
            tally(ds.DoubledStart(r) == sized && (v.nativeDV || sized == k),
                  "the choice it was made for is not the one it goes on from",
                  [&] { return where() + ": " + ModeOf(ds.DoubledStart(r)) + " for " + ModeOf(sized); });
            tally(ds.IsLiveDoubled(r) && g_gfx.IsValidResolution(r), "the mode made cannot be set", where);
            tally(!CResolutionUtils::IsDVTransportResolution(r), "the mode made carries native Dolby Vision", where);
            tally(ds.GetStringFromRes(r) == "DESKTOP" && ds.GetResFromString(ds.GetStringFromRes(r)) == RES_DESKTOP,
                  "the mode made has a string of its own (a whitelist or a setting could name it)", where);

            // from inside the mode made: Kodi's own choice, as from the one it was made for
            ++second;
            const auto from = [&](const Video& w, RESOLUTION current, bool setting)
            {
              TakeLog();
              const RESOLUTION c = Choose(w, current, setting);
              auto lines = TakeLog();
              for (auto& l : lines)
                if (l.second.rfind("48 Hz", 0) == 0)
                  l.second.clear();
              return std::make_pair(c, lines);
            };
            Video film = v, sixty = v;
            film.fps = 24.0f;
            sixty.fps = 60.0f;
            for (const Video& w : {v, film, sixty})
            {
              const auto inside = from(w, r, false), outside = from(w, sized, false);
              tally(inside == outside, "Kodi's choice from inside a mode made is not the one from the choice it was made for",
                    [&] { return where() + ": then " + Name(w) + ": " + ModeOf(inside.first) + " for " +
                                 ModeOf(outside.first); });
            }
            // the same video again: from inside the mode made, the display stays in it, which stands in
            // now for the choice from the one it was made for (Kodi's own choice goes on from the mode
            // the display is in: from there it may be another one), as the same mode chosen from there
            const RESOLUTION again = from(v, r, true).first;
            tally(again == r, "the same video from inside the mode made gets another",
                  [&] { return where() + ": " + ModeOf(again) + " for " + ModeOf(r); });
            const RESOLUTION outside = from(v, sized, true).first, own = from(v, sized, false).first;
            tally(CDisplaySettings::IsDoubled(outside) && SameInfo(ds.GetResolutionInfo(outside), info) &&
                      ds.DoubledFallback(outside) == own && ds.DoubledFallback(r) == own &&
                      ds.DoubledStart(r) == ds.DoubledStart(outside),
                  "chosen again from inside it, the mode made does not stand in for the choice from the one it was made for",
                  [&] { return where() + ": " + ModeOf(r) + " for " + ModeOf(ds.DoubledFallback(r)) + " from " +
                               ModeOf(ds.DoubledStart(r)) + "; " + ModeOf(outside) + " for " +
                               ModeOf(ds.DoubledFallback(outside)) + " from " + ModeOf(ds.DoubledStart(outside)) +
                               "; Kodi's own from there " + ModeOf(own); });
            tally(!g.vrrGivenMade, "VRR is given a mode made for a video, from inside it", where);
            tally(!g.madeBefore48, "a place that walks the modes before the 48 Hz choice meets a mode made for a video",
                  where);
            g.madeBefore48 = false;
            tally(ListAsMade(), "the list of modes or the allowed resolutions changed, from inside it", where);
          }
        }
      }
    }
  }
  tally.Report(run.c_str());
  std::printf("%s: %d choices, %d of 47.952 or 48 fps, %d of them in a mode made (%d of a 60 Hz one, %d of a 24 Hz one; "
              "%d of a 3D video; and %d chosen again from inside it); why:\n",
              run.c_str(), choices, of48, made, shapes[0], shapes[1], in3D, second);
  for (const auto& [why, n] : whys)
    std::printf("  %6d  %s\n", n, why.c_str());
  return 0;
}
#endif

// ------------------------------------------------------------------------------------------------- strings
void ReadStrings(const std::string& tree)
{
  std::ifstream f(tree + "/addons/resource.language.en_gb/resources/strings.po");
  std::string line;
  uint32_t id = 0;
  while (std::getline(f, line))
  {
    if (line.rfind("msgctxt \"#", 0) == 0)
      id = static_cast<uint32_t>(std::strtoul(line.c_str() + 10, nullptr, 10));
    else if (id && line.rfind("msgid \"", 0) == 0 && line.size() >= 8)
    {
      g.enGb[id] = line.substr(7, line.size() - 8);
      id = 0;
    }
  }
}
} // namespace

#ifdef MODE48_NOW
namespace
{
// ------------------------------------------------------------------------------------------------- flow
const Display* g_c5 = nullptr;
RESOLUTION g_desktop = RES_DESKTOP;

void Fresh()
{
  // the setting off and on again: every answer forgotten, a video in a mode made back in Kodi's own choice
  MODE48::CMode48::Forget();
  g.jobs.clear();
  g.dialogs.clear();
  g.strings.clear();
  g.toasts.clear();
  g.set.clear();
  g.switchOk = true;
  g.outcomeAfterSet = MODE48::OUTCOME_SHOWN;
  g.outcome = MODE48::OUTCOME_PENDING;
  g.dialogRunning = false;
  g.answer = DialogResponse::CHOICE_NO;
  g.duringDialog = nullptr;
  g_gfx.SetVideoResolution(g_desktop, false);
  TakeLog();
}

RESOLUTION Choose48(float fps, bool hdr = false)
{
  Video v{fps, 3840, 2160, false, true, false, hdr ? WholeMultipleVideo::HDR10 : WholeMultipleVideo::SDR};
  return Choose(v, g_gfx.GetVideoResolution(), true);
}

void RunJobs()
{
  while (!g.jobs.empty())
  {
    auto job = std::move(g.jobs.front());
    g.jobs.pop_front();
    job();
  }
}

bool Logged(const std::string& part)
{
  std::lock_guard<std::mutex> lock(TestLog().lock);
  for (const auto& l : TestLog().lines)
    if (l.second.find(part) != std::string::npos)
      return true;
  return false;
}

std::string Answers()
{
  const auto it = g.files.find(ANSWERS);
  return it == g.files.end() ? "(none)" : it->second;
}

int RunFlow()
{
  for (const Display& d : Displays())
    if (std::string(d.name) == "lg-c5-direct")
      g_c5 = &d;
  if (!g_c5)
  {
    std::printf("ERROR: flow: the LG C5 of the tests is not among the displays\n");
    return 1;
  }
  UseDisplay(*g_c5);
  Apply(Setups()[0], RES_DESKTOP);
  CDisplaySettings::GetInstance().m_currentResolution = RES_DESKTOP;
  const CDisplaySettings& ds = CDisplaySettings::GetInstance();
  const std::string sha =
      KODI::UTILITY::CDigest::Calculate(KODI::UTILITY::CDigest::Type::SHA256, g_c5->edid.data(), g_c5->edid.size());
  const std::string key24 = MODE48::KeyOf(sha, 3840, 2160, false, MODE48::Shape::OF_24HZ);
  const std::string key = MODE48::KeyOf(sha, 3840, 2160, false, MODE48::Shape::OF_60HZ);
  const auto of = [&ds](RESOLUTION made) // the clock of the mode that it is made of
  {
    const std::string from = ds.GetResolutionInfo(made).strDoubledFrom;
    const size_t slash = from.find('/');
    return slash == std::string::npos ? std::string("none") : from.substr(slash + 1);
  };
  // the answers, read once while Kodi runs, at the first choice that needs them (a line that is not one left out)
  g.files[ANSWERS] = "not\tone\n";
  g_gfx.SetVideoResolution(g_desktop, false);
  for (int i = 0; i < 3; ++i)
    Choose48(48.0f);
  Check(g.fileReads == 1, "the answers are read once: " + std::to_string(g.fileReads));
  Fresh();
  const RESOLUTION kodis = Choose(Video{48.0f, 3840, 2160, false, true, false, WholeMultipleVideo::SDR},
                                  RES_DESKTOP, false);
  Check(ds.GetResolutionInfo(kodis).strMode == "3840x2160 @ 120.000000 Hz",
        "flow: Kodi's choice for 48 fps on the LG C5 is 3840x2160 at 120 Hz (3:2): " + ModeOf(kodis));

  // kept
  Fresh();
  RESOLUTION r = Choose48(48.0f);
  Check(CDisplaySettings::IsDoubled(r) && ds.GetResolutionInfo(r).strMode == "3840x2160 @ 48.000000 Hz" &&
            ds.DoubledFallback(r) == kodis && of(r) == "594000/1000",
        "kept: 48 fps gets 3840x2160 at 48 Hz, made of the 60 Hz mode, in place of Kodi's choice: " + ModeOf(r));
  Check(Logged("the first time on this display at this size: it is asked"), "kept: the log says it is asked");
  g.answer = DialogResponse::CHOICE_YES;
  g_gfx.SetVideoResolution(r, false);
  Check(g_gfx.GetVideoResolution() == r && g.jobs.size() == 1, "kept: the mode is set and followed by a job");
  Check(g.dialogs.empty(), "kept: nothing is asked before the job (the change of mode never waits for it)");
  RunJobs();
  Check(g.dialogs.size() == 1, "kept: asked once");
  if (g.dialogs.size() == 1)
  {
    const Dialog& q = g.dialogs[0];
    Check(q.heading == g.enGb[63204] && q.heading == "48 Hz" && q.no == g.enGb[63206] && q.no == "Go back" &&
              q.yes == g.enGb[63207] && q.yes == "Keep 48 Hz",
          "kept: the heading and the buttons are those of en_gb: " + q.heading + " / " + q.no + " / " + q.yes);
    std::string text = g.enGb[66955];
    StringUtils::Replace(text, "{0}", "15");
    Check(q.text == text && q.text.find("in 15 seconds") != std::string::npos &&
              q.text.find("{") == std::string::npos && q.timeout == 15000,
          "kept: the question says 15 seconds and closes by itself after them: " + q.text + " (" +
              std::to_string(q.timeout) + " ms)");
  }
  std::sort(g.strings.begin(), g.strings.end());
  Check(g.strings == std::vector<std::pair<uint32_t, uint32_t>>{{63204, 57824}, {63206, 57826}, {63207, 57827},
                                                                {66955, 0}} &&
            g.toasts.empty(),
        "kept: the strings and their Estuary ids");
  Check(Answers() == key + "\tkept\n", "kept: the answer is kept for the display at the size: " + Answers());
  Check(g_gfx.GetVideoResolution() == r && Logged("48 Hz: kept: the display takes the mode at this size"),
        "kept: the display stays in the mode");
  g_gfx.SetVideoResolution(g_desktop, false);
  TakeLog();
  const RESOLUTION again = Choose48(48.0f);
  Check(again == r && Logged("the display kept it"), "kept: the next video gets it at once: " + ModeOf(again));
  g_gfx.SetVideoResolution(again, false);
  RunJobs();
  Check(g.dialogs.size() == 1 && Logged("the mode is on the output; the display kept it before"),
        "kept: not asked again");
  g_gfx.SetVideoResolution(g_desktop, false);
  const RESOLUTION ntsc = Choose48(48000.0f / 1001);
  const std::string ntscFrom = ds.GetResolutionInfo(ntsc).strDoubledFrom;
  Check(CDisplaySettings::IsDoubled(ntsc) && ds.GetResolutionInfo(ntsc).strMode.rfind("3840x2160 @ 47.952", 0) == 0 &&
            ntscFrom.size() > 12 && ntscFrom.substr(ntscFrom.size() - 12) == "/594000/1001",
        "kept: 47.952 fps gets 3840x2160 at 47.952 Hz, kept at the same size: " + ModeOf(ntsc));
  TakeLog();
  const RESOLUTION hdr = Choose48(48.0f, true);
  Check(CDisplaySettings::IsDoubled(hdr) && Logged("it is asked"), "kept: HDR at the same size is asked apart");
  // from inside the mode kept: the same video stays in it; HDR gets the same mode at a place of its own, so that
  // the change to it has the display asked; 47.952 fps gets its own mode
  g_gfx.SetVideoResolution(g_desktop, false);
  r = Choose48(48.0f);
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  const std::size_t asked = g.dialogs.size();
  Check(Choose48(48.0f) == r, "inside: the same video chosen again from inside its mode: the display stays in it");
  const RESOLUTION ntscInside = Choose48(48000.0f / 1001), hdrInside = Choose48(48.0f, true);
  Check(CDisplaySettings::IsDoubled(ntscInside) && ntscInside != r &&
            ds.GetResolutionInfo(ntscInside).strMode.rfind("3840x2160 @ 47.952", 0) == 0,
        "inside: 47.952 fps gets its own mode: " + ModeOf(ntscInside));
  Check(CDisplaySettings::IsDoubled(hdrInside) && hdrInside != r &&
            SameInfo(ds.GetResolutionInfo(hdrInside), ds.GetResolutionInfo(r)),
        "inside: HDR gets the same mode at a place of its own: " + ModeOf(hdrInside) + " for " + ModeOf(r));
  g_gfx.SetVideoResolution(hdrInside, false);
  RunJobs();
  Check(g.dialogs.size() == asked + 1 && Answers().find("/HDR/of-60-Hz\tkept\n") != std::string::npos,
        "inside: HDR is asked apart, from inside the mode of SDR: " + Answers());

  // refused, and the time that ran out
  Fresh();
  r = Choose48(48.0f);
  g.answer = DialogResponse::CHOICE_NO;
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(Answers() == key + "\trefused\n" && g_gfx.GetVideoResolution() == kodis &&
            Logged("not kept (\"Go back\", Back, or the time ran out)"),
        "refused: kept as refused, and back to Kodi's own choice: " + ModeOf(g_gfx.GetVideoResolution()));
  Check(g.toasts == std::vector<std::string>{"48 Hz: " + g.enGb[66956]} && !g.enGb[66956].empty(),
        "refused: a notification says that there is another mode for the next video: " +
            (g.toasts.empty() ? std::string("(none)") : g.toasts[0]));
  // the other one is not asked about in the same video, and is with the next one
  g_gfx.SetVideoResolution(g_desktop, false);
  TakeLog();
  r = Choose48(48.0f);
  Check(r == kodis && Logged("the other one is asked with the next video"),
        "refused: the same video chosen again stays in Kodi's own choice: " + ModeOf(r));
  MODE48::CMode48::NewVideo();
  TakeLog();
  r = Choose48(48.0f);
  Check(CDisplaySettings::IsDoubled(r) && of(r) == "297000/1000" && Logged("made of the display's 24 Hz mode") &&
            Logged("it is asked"),
        "refused: the next video is asked about the one made of the 24 Hz mode: " + ModeOf(r) + " " + of(r));
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(Answers() == key24 + "\trefused\n" + key + "\trefused\n" && g.dialogs.size() == 2 && g.toasts.size() == 1 &&
            g_gfx.GetVideoResolution() == kodis,
        "refused: both, each asked once; no other one is announced after the second: " + Answers());
  MODE48::CMode48::NewVideo();
  g_gfx.SetVideoResolution(g_desktop, false);
  TakeLog();
  r = Choose48(48.0f);
  Check(r == kodis && Logged("the display did not keep it"), "refused: neither tried again: " + ModeOf(r));
  Fresh();
  // ... the second one kept
  r = Choose48(48.0f);
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  g_gfx.SetVideoResolution(g_desktop, false);
  MODE48::CMode48::NewVideo();
  g.answer = DialogResponse::CHOICE_YES;
  r = Choose48(48.0f);
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(Answers() == key24 + "\tkept\n" + key + "\trefused\n" && g_gfx.GetVideoResolution() == r,
        "refused, then the other one kept: " + Answers());
  g_gfx.SetVideoResolution(g_desktop, false);
  r = Choose48(48.0f);
  Check(of(r) == "297000/1000", "... and it is the one used from then on: " + of(r));
  g_gfx.SetVideoResolution(g_desktop, false);
  Fresh();
  // a 3D video: told of its 3D, Kodi's own choice; not told, the mode, and the log says who switches the display
  {
    Video film{48.0f, 3840, 2160, true, true, false, WholeMultipleVideo::SDR, true};
    TakeLog();
    const RESOLUTION told = Choose(film, g_desktop, true);
    Check(!CDisplaySettings::IsDoubled(told) && Logged("the display switches to 3D by itself"),
          "3D that the display is told of: Kodi's own choice: " + ModeOf(told));
    film.told3D = false;
    const RESOLUTION byHand = Choose(film, g_desktop, true);
    Check(CDisplaySettings::IsDoubled(byHand) && Logged("the display is switched to 3D by hand"),
          "3D that it is not told of: the mode: " + ModeOf(byHand));
  }
  Fresh();
  r = Choose48(48.0f);
  Check(CDisplaySettings::IsDoubled(r) && Answers() == "(none)",
        "refused: the setting off and on, every answer is forgotten and it is asked again");

  // closed by something else
  Fresh();
  r = Choose48(48.0f);
  g.answer = DialogResponse::CHOICE_CANCELLED;
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(Answers() == key + "\trefused\n" && g_gfx.GetVideoResolution() == kodis &&
            Logged("the dialog was closed by something else"),
        "closed: as refused");

  // refused by the driver
  Fresh();
  r = Choose48(48.0f);
  g.outcomeAfterSet = MODE48::OUTCOME_REFUSED;
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(g.dialogs.empty() && Answers() == key + "\trefused\n" && g_gfx.GetVideoResolution() == kodis &&
            Logged("the driver refused the mode"),
        "driver: nothing asked, refused, back to Kodi's own choice");

  // never on the output
  Fresh();
  r = Choose48(48.0f);
  g.outcomeAfterSet = MODE48::OUTCOME_PENDING;
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(g.dialogs.empty() && Answers() == key + "\trefused\n" && g_gfx.GetVideoResolution() == kodis &&
            Logged("the mode did not reach the output in"),
        "never shown: nothing asked, refused, back to Kodi's own choice");

  // the change not made
  Fresh();
  r = Choose48(48.0f);
  g.switchOk = false;
  g_gfx.SetVideoResolution(r, false);
  Check(g.jobs.empty() && g.dialogs.empty() && Answers() == key + "\trefused\n" &&
            g_gfx.GetVideoResolution() == g_desktop && Logged("the change to the mode was not made"),
        "not made: refused at once, no job, the display stays where it was");

  // the video over before the mode was seen
  Fresh();
  r = Choose48(48.0f);
  g_gfx.SetVideoResolution(r, false);
  g_gfx.SetVideoResolution(g_desktop, false);
  RunJobs();
  Check(g.dialogs.empty() && Answers() == "(none)", "over: nothing asked, no answer");
  TakeLog();
  r = Choose48(48.0f);
  Check(CDisplaySettings::IsDoubled(r) && Logged("it is asked"), "over: asked the next time");

  // another dialog open
  Fresh();
  r = Choose48(48.0f);
  g.dialogRunning = true;
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(g.dialogs.empty() && Answers() == "(none)" && g_gfx.GetVideoResolution() == kodis &&
            Logged("another question is open"),
        "busy: nothing asked, no answer, back to Kodi's own choice");
  g.dialogRunning = false;
  g_gfx.SetVideoResolution(g_desktop, false);
  r = Choose48(48.0f);
  Check(CDisplaySettings::IsDoubled(r), "busy: asked the next time");

  // another question open
  Fresh();
  r = Choose48(48.0f);
  g_gfx.SetVideoResolution(r, false);
  TakeLog();
  RESOLUTION other = Choose48(48.0f, true);
  Check(!CDisplaySettings::IsDoubled(other) && Logged("a question about another mode is open"),
        "another question: HDR at the same size waits: " + ModeOf(other));
  const RESOLUTION same = Choose48(48.0f);
  Check(same == r, "another question: the same video joins its question");
  g.answer = DialogResponse::CHOICE_YES;
  RunJobs();
  Check(g.dialogs.size() == 1 && Answers() == key + "\tkept\n", "another question: answered once");
  g_gfx.SetVideoResolution(g_desktop, false);
  other = Choose48(48.0f, true);
  Check(CDisplaySettings::IsDoubled(other), "another question: HDR is asked once the first is answered");

  // the setting off while the question waits for the mode on the output
  Fresh();
  r = Choose48(48.0f);
  g_gfx.SetVideoResolution(r, false);
  MODE48::CMode48::Forget();
  Check(g_gfx.GetVideoResolution() == kodis && Logged("every display's answer is forgotten"),
        "off while a question waits: back to Kodi's own choice at once");
  RunJobs();
  Check(g.dialogs.empty() && Answers() == "(none)", "off while a question waits: nothing asked, no answer");

  // the setting off during the dialog
  Fresh();
  r = Choose48(48.0f);
  g.answer = DialogResponse::CHOICE_YES;
  g.duringDialog = [] { MODE48::CMode48::Forget(); };
  g_gfx.SetVideoResolution(r, false);
  RunJobs();
  Check(g.dialogs.size() == 1 && Answers() == "(none)" && g_gfx.GetVideoResolution() == kodis &&
            Logged("the setting was turned off meanwhile: the answer is not kept"),
        "off during the dialog: the answer is not kept: " + Answers());
  g.duringDialog = nullptr;

  // a display not known
  Fresh();
  MODE48::CMode48::SetDisplay({});
  r = Choose48(48.0f);
  Check(r == kodis && Logged("the display is not known by its EDID"), "unknown: Kodi's choice stays");
  MODE48::CMode48::SetDisplay(g_c5->edid);

  // the list made again
  Fresh();
  r = Choose48(48.0f);
  const RESOLUTION_INFO before = ds.GetResolutionInfo(r);
  UseDisplay(*g_c5);
  Check(!ds.IsLiveDoubled(r) && !g_gfx.IsValidResolution(r) && SameInfo(ds.GetResolutionInfo(r), before) &&
            ds.DoubledFallback(r) == kodis,
        "list again: the mode made before is stale, and as it was");
  g_gfx.SetVideoResolution(r, false);
  Check(g_gfx.GetVideoResolution() == RES_DESKTOP && g.jobs.empty(),
        "list again: a stale mode is not set (Kodi's desktop instead, as for any resolution not valid)");
  const RESOLUTION fresh = Choose48(48.0f);
  Check(CDisplaySettings::IsDoubled(fresh) && fresh != r && ds.IsLiveDoubled(fresh),
        "list again: made again, at a place of its own");

  // ... and not again after the setting went off (its answers are none)
  Fresh();
  g.fileReads = 0;
  for (int i = 0; i < 3; ++i)
    Choose48(48.0f);
  Check(g.fileReads == 0, "the answers are not read again after the setting went off");
  Fresh();
  return 0;
}
} // namespace
#endif

int main(int argc, char** argv)
{
  if (argc < 3)
  {
    std::printf("FAIL: t <kodi tree> off <file>|off-made <file>|on-none|on-kept|on-kept-60|on-refused|on-refused-60|"
                "on-unknown|flow\n");
    return 2;
  }
  ReadStrings(argv[1]);
  const std::string run = argv[2];
  S().bools["videoscreen.hadestry48hz"] = false;
  Apply(Setups()[0], RES_DESKTOP);
  int status;
  if (run == "off" && argc >= 4)
    status = RunOff(argv[3], false);
#ifdef MODE48_NOW
  else if (run == "off-made" && argc >= 4)
    status = RunOff(argv[3], true);
  else if (run.rfind("on-", 0) == 0)
    status = RunOn(run);
  else if (run == "flow")
    status = RunFlow();
#endif
  else
  {
    std::printf("FAIL: no run %s\n", run.c_str());
    return 2;
  }
  if (status != 0)
    return 2;
#ifdef MODE48_NOW
  if (g_checks == 0)
  {
    std::printf("ERROR: no checks for %s\n", run.c_str());
    return 2;
  }
#else
  // The reference writes choices for comparison. It runs no assertions of its own.
  if (!g_failures)
  {
    std::printf("REFERENCE %s written\n", run.c_str());
    return 0;
  }
#endif
  if (g_failures)
    std::printf("FAILED %s (%d of %d)\n", run.c_str(), g_failures, g_checks);
  else
    std::printf("PASSED %s: %d of %d\n", run.c_str(), g_checks, g_checks);
  return g_failures ? 1 : 0;
}
